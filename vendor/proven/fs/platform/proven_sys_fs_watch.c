/* SPDX-License-Identifier: MIT */
#if !defined(_WIN32) && !defined(_WIN64)
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ < 8 && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64           /* off_t of 64 bits on 32-bit systems too */
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "proven_sys_fs_watch.h"

#ifndef PROVEN_FREESTANDING

#include <stddef.h>
#include <string.h>

static void *sw_alloc(proven_allocator_t a, proven_size_t n, proven_size_t align) {
    if (n == 0) n = 1;
    proven_result_mem_mut_t r = a.alloc_fn(a.ctx, n, align);
    return PROVEN_IS_OK(r.err) ? r.value.ptr : (void *)0;
}

static void sw_free(proven_allocator_t a, void *p) {
    if (p) a.free_fn(a.ctx, p);
}

static bool sw_buf_ensure(proven_allocator_t a, char **buf, proven_size_t *cap, proven_size_t need) {
    if (need <= *cap && *buf) return true;
    proven_size_t ncap = *cap ? *cap : 256;
    while (ncap < need) {
        if (ncap > ((proven_size_t)-1) / 2) { ncap = need; break; }
        ncap *= 2;
    }
    char *nb = (char *)sw_alloc(a, ncap, 1);
    if (!nb) return false;
    if (*buf && *cap > 0) {
        memcpy(nb, *buf, *cap < ncap ? *cap : ncap);
        sw_free(a, *buf);
    }
    *buf = nb;
    *cap = ncap;
    return true;
}

static bool sw_buf_set(proven_allocator_t a, char **buf, proven_size_t *cap, proven_size_t *len,
                       const char *src, proven_size_t n) {
    if (*buf && src == *buf && n + 1 <= *cap) {
        (*buf)[n] = '\0';
        *len = n;
        return true;
    }
    const bool same = *buf && src == *buf;             /* growing copies the old bytes, and frees `src` */
    if (!sw_buf_ensure(a, buf, cap, n + 1)) return false;
    if (n > 0 && !same) memmove(*buf, src, n);
    (*buf)[n] = '\0';
    *len = n;
    return true;
}

static int sw_ms_left(proven_time_t until) {
    if (until == INT64_MAX) return -1;
    if (until == INT64_MIN) return 0;
    proven_time_t now = proven_time_monotonic_now();
    if (until <= now) return 0;
    proven_time_t left = until - now;
    proven_i64 ms = (left + 999999) / 1000000;
    return ms > 0x7FFFFFF0LL ? 0x7FFFFFF0 : (int)ms;
}

#if defined(__linux__)
/* ============================================================================
 * Linux (inotify)
 * ========================================================================== */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#define SW_MAX_DEPTH 256
#define SW_WATCH_MASK (IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | \
                       IN_MODIFY | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF | \
                       IN_ONLYDIR | IN_EXCL_UNLINK)

typedef struct {
    int wd;
    char *rel;
    proven_size_t rel_len;
} sw_wd_entry_t;

typedef struct {
    proven_fs_watch_kind_t kind;
    char *path;
    proven_size_t path_len;
} sw_synth_t;

struct proven_sys_fs_watch {
    proven_allocator_t alloc;
    int ifd;
    int root_fd;
    int root_wd;
    bool subtree;
    proven_size_t max_watches;

    sw_wd_entry_t *wds;
    proven_size_t wd_count;
    proven_size_t wd_cap;

    proven_byte_t *raw;
    proven_size_t raw_cap;
    proven_size_t raw_pos;
    proven_size_t raw_len;

    bool has_pending_move;
    bool pending_is_dir;
    uint32_t pending_cookie;
    char *pending_old;
    proven_size_t pending_old_cap;
    proven_size_t pending_old_len;

    sw_synth_t *synth;
    proven_size_t synth_head;
    proven_size_t synth_count;
    proven_size_t synth_cap;

    char *out_path;
    proven_size_t out_path_cap;
    char *out_old;
    proven_size_t out_old_cap;
};

static proven_err_t sw_errno_err(int e) {
    switch (e) {
    case ENOENT: return PROVEN_ERR_NOT_FOUND;
    case EACCES:
    case EPERM:  return PROVEN_ERR_PERMISSION;
    case ENOTDIR:
    case EINVAL: return PROVEN_ERR_INVALID_ARG;
    case ENOSPC:
    case EMFILE:
    case ENFILE: return PROVEN_ERR_NO_SPACE;
    case ENOMEM: return PROVEN_ERR_NOMEM;
    default:     return PROVEN_ERR_IO;
    }
}

static char *sw_dup(proven_allocator_t a, const char *s, proven_size_t n) {
    char *p = (char *)sw_alloc(a, n + 1, 1);
    if (!p) return (void *)0;
    if (n > 0) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static sw_wd_entry_t *sw_wd_find(proven_sys_fs_watch_t *w, int wd) {
    for (proven_size_t i = 0; i < w->wd_count; ++i) {
        if (w->wds[i].wd == wd) return &w->wds[i];
    }
    return (void *)0;
}

static void sw_wd_remove(proven_sys_fs_watch_t *w, int wd) {
    for (proven_size_t i = 0; i < w->wd_count; ++i) {
        if (w->wds[i].wd == wd) {
            sw_free(w->alloc, w->wds[i].rel);
            w->wds[i] = w->wds[w->wd_count - 1];
            w->wd_count--;
            return;
        }
    }
}

static bool sw_wd_add_entry(proven_sys_fs_watch_t *w, int wd, const char *rel, proven_size_t rel_len) {
    sw_wd_entry_t *existing = sw_wd_find(w, wd);
    if (existing) {
        char *nr = sw_dup(w->alloc, rel, rel_len);
        if (!nr) return false;
        sw_free(w->alloc, existing->rel);
        existing->rel = nr;
        existing->rel_len = rel_len;
        return true;
    }
    if (w->wd_count == w->wd_cap) {
        proven_size_t ncap = w->wd_cap ? w->wd_cap * 2 : 16;
        sw_wd_entry_t *nt = (sw_wd_entry_t *)sw_alloc(w->alloc, ncap * sizeof(sw_wd_entry_t), alignof(sw_wd_entry_t));
        if (!nt) return false;
        if (w->wds && w->wd_count > 0) memcpy(nt, w->wds, w->wd_count * sizeof(sw_wd_entry_t));
        sw_free(w->alloc, w->wds);
        w->wds = nt;
        w->wd_cap = ncap;
    }
    char *copy = sw_dup(w->alloc, rel, rel_len);
    if (!copy) return false;
    w->wds[w->wd_count].wd = wd;
    w->wds[w->wd_count].rel = copy;
    w->wds[w->wd_count].rel_len = rel_len;
    w->wd_count++;
    return true;
}

static void sw_wd_remove_prefix(proven_sys_fs_watch_t *w, const char *old_rel, proven_size_t old_len) {
    proven_size_t i = 0;
    while (i < w->wd_count) {
        sw_wd_entry_t *e = &w->wds[i];
        bool match_exact = (e->rel_len == old_len && memcmp(e->rel, old_rel, old_len) == 0);
        bool match_sub = (e->rel_len > old_len && memcmp(e->rel, old_rel, old_len) == 0 && e->rel[old_len] == '/');
        if (!match_exact && !match_sub) {
            ++i;
            continue;
        }
        (void)inotify_rm_watch(w->ifd, e->wd);
        sw_free(w->alloc, e->rel);
        w->wds[i] = w->wds[w->wd_count - 1];
        w->wd_count--;
    }
}

/* False when memory ran out: the watches that could not be given their new path are dropped. */
static bool sw_wd_rename_prefix(proven_sys_fs_watch_t *w, const char *old_rel, proven_size_t old_len,
                                const char *new_rel, proven_size_t new_len) {
    bool all = true;
    for (proven_size_t i = 0; i < w->wd_count; ++i) {
        sw_wd_entry_t *e = &w->wds[i];
        bool match_exact = (e->rel_len == old_len && memcmp(e->rel, old_rel, old_len) == 0);
        bool match_sub = (e->rel_len > old_len && memcmp(e->rel, old_rel, old_len) == 0 && e->rel[old_len] == '/');
        if (!match_exact && !match_sub) continue;
        proven_size_t tail_len = e->rel_len - old_len;
        proven_size_t total = new_len + tail_len;
        char *nr = (char *)sw_alloc(w->alloc, total + 1, 1);
        if (!nr) {
            (void)inotify_rm_watch(w->ifd, e->wd);
            sw_free(w->alloc, e->rel);
            w->wds[i] = w->wds[--w->wd_count];
            --i;                                       /* the entry that took its place */
            all = false;
            continue;
        }
        if (new_len > 0) memcpy(nr, new_rel, new_len);
        if (tail_len > 0) memcpy(nr + new_len, e->rel + old_len, tail_len);
        nr[total] = '\0';
        sw_free(w->alloc, e->rel);
        e->rel = nr;
        e->rel_len = total;
    }
    return all;
}

static bool sw_synth_push(proven_sys_fs_watch_t *w, proven_fs_watch_kind_t kind, const char *path, proven_size_t len) {
    if (w->synth_count == w->synth_cap) {
        proven_size_t ncap = w->synth_cap ? w->synth_cap * 2 : 8;
        sw_synth_t *nq = (sw_synth_t *)sw_alloc(w->alloc, ncap * sizeof(sw_synth_t), alignof(sw_synth_t));
        if (!nq) return false;
        for (proven_size_t i = 0; i < w->synth_count; ++i) {
            nq[i] = w->synth[(w->synth_head + i) % w->synth_cap];
        }
        sw_free(w->alloc, w->synth);
        w->synth = nq;
        w->synth_head = 0;
        w->synth_cap = ncap;
    }
    char *copy = sw_dup(w->alloc, path, len);
    if (!copy) return false;
    proven_size_t idx = (w->synth_head + w->synth_count) % w->synth_cap;
    w->synth[idx].kind = kind;
    w->synth[idx].path = copy;
    w->synth[idx].path_len = len;
    w->synth_count++;
    return true;
}

static proven_err_t sw_add_dir_fd(proven_sys_fs_watch_t *w, int fd, const char *rel, proven_size_t rel_len,
                                  const char *fallback_path, bool is_root, int *out_wd) {
    if (w->max_watches > 0 && w->wd_count >= w->max_watches) return PROVEN_ERR_NO_SPACE;
    char proc_path[64];
    int n = snprintf(proc_path, sizeof proc_path, "/proc/self/fd/%d", fd);
    int wd = -1;
    if (n > 0 && (size_t)n < sizeof proc_path) {
        wd = inotify_add_watch(w->ifd, proc_path, SW_WATCH_MASK);
    }
    if (wd < 0 && fallback_path && (errno == ENOENT || errno == EACCES)) {
        uint32_t m = is_root ? SW_WATCH_MASK : (SW_WATCH_MASK | IN_DONT_FOLLOW);
        wd = inotify_add_watch(w->ifd, fallback_path, m);
    }
    if (wd < 0) return sw_errno_err(errno);
    if (!sw_wd_add_entry(w, wd, rel, rel_len)) {
        (void)inotify_rm_watch(w->ifd, wd);
        return PROVEN_ERR_NOMEM;
    }
    if (out_wd) *out_wd = wd;
    return PROVEN_OK;
}

static int sw_open_rel_dir_nofollow(int root_fd, const char *rel, proven_size_t rel_len) {
    int cur = openat(root_fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (cur < 0) return -1;
    proven_size_t i = 0;
    while (i < rel_len) {
        while (i < rel_len && rel[i] == '/') ++i;
        if (i >= rel_len) break;
        proven_size_t j = i;
        while (j < rel_len && rel[j] != '/') ++j;
        proven_size_t slen = j - i;
        if (slen == 0 || slen > 255 || (slen == 1 && rel[i] == '.') ||
            (slen == 2 && rel[i] == '.' && rel[i + 1] == '.')) {
            close(cur);
            errno = ENOENT;
            return -1;
        }
        char seg[256];
        memcpy(seg, rel + i, slen);
        seg[slen] = '\0';
        int next = openat(cur, seg, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        const int e = errno;
        close(cur);
        if (next < 0) { errno = e; return -1; }
        cur = next;
        i = j;
    }
    return cur;
}

typedef struct {
    int fd;                 /* the start's; -1: opened when it is visited, so that a wide tree holds one */
    char *rel;
    proven_size_t rel_len;
    proven_size_t depth;
} sw_walk_item_t;

static proven_err_t sw_walk_add_watches(proven_sys_fs_watch_t *w, int start_fd,
                                        const char *start_rel, proven_size_t start_len,
                                        bool is_open) {
    sw_walk_item_t *stack = (sw_walk_item_t *)sw_alloc(w->alloc, 16 * sizeof(sw_walk_item_t), alignof(sw_walk_item_t));
    if (!stack) {
        close(start_fd);
        return PROVEN_ERR_NOMEM;
    }
    proven_size_t sp = 0, scap = 16;
    char *root_copy = sw_dup(w->alloc, start_rel, start_len);
    if (!root_copy) {
        close(start_fd);
        sw_free(w->alloc, stack);
        return PROVEN_ERR_NOMEM;
    }
    stack[sp++] = (sw_walk_item_t){ .fd = start_fd, .rel = root_copy, .rel_len = start_len, .depth = 0 };

    proven_err_t ret = PROVEN_OK;
    while (sp > 0) {
        sw_walk_item_t cur = stack[--sp];
        int wd = -1;
        if (cur.fd < 0) {
            cur.fd = sw_open_rel_dir_nofollow(w->root_fd, cur.rel, cur.rel_len);
            if (cur.fd < 0) {
                const int e = errno;
                sw_free(w->alloc, cur.rel);
                /* Gone, not a directory any more, or not ours to read: nothing to watch. Out of
                 * descriptors or memory: the tree would be watched in part. */
                if (e == EMFILE || e == ENFILE || e == ENOMEM) { ret = sw_errno_err(e); break; }
                continue;
            }
        }
        proven_err_t ae = sw_add_dir_fd(w, cur.fd, cur.rel, cur.rel_len, (void *)0, is_open && cur.depth == 0 && start_len == 0, &wd);
        if (ae != PROVEN_OK) {
            close(cur.fd);
            sw_free(w->alloc, cur.rel);
            if (is_open) { ret = ae; break; }
            if (ae == PROVEN_ERR_NOMEM) { ret = ae; break; }
            continue;
        }
        if (is_open && cur.depth == 0 && start_len == 0) w->root_wd = wd;

        if (!w->subtree || cur.depth >= SW_MAX_DEPTH) {
            close(cur.fd);
            sw_free(w->alloc, cur.rel);
            continue;
        }

        DIR *dp = fdopendir(cur.fd);
        if (!dp) {
            close(cur.fd);
            sw_free(w->alloc, cur.rel);
            continue;
        }
        struct dirent *ent;
        while ((ent = readdir(dp)) != (void *)0) {
            const char *name = ent->d_name;
            if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) continue;
            if (ent->d_type != DT_DIR) {
                struct stat st;
                if (ent->d_type != DT_UNKNOWN || fstatat(dirfd(dp), name, &st, AT_SYMLINK_NOFOLLOW) != 0 ||
                    !S_ISDIR(st.st_mode)) continue;
            }
            proven_size_t nlen = strlen(name);
            proven_size_t clen = cur.rel_len ? (cur.rel_len + 1 + nlen) : nlen;
            char *crel = (char *)sw_alloc(w->alloc, clen + 1, 1);
            if (!crel) {
                ret = PROVEN_ERR_NOMEM;
                break;
            }
            if (cur.rel_len > 0) {
                memcpy(crel, cur.rel, cur.rel_len);
                crel[cur.rel_len] = '/';
                memcpy(crel + cur.rel_len + 1, name, nlen);
            } else {
                memcpy(crel, name, nlen);
            }
            crel[clen] = '\0';

            if (sp == scap) {
                proven_size_t nscap = scap * 2;
                sw_walk_item_t *ns = (sw_walk_item_t *)sw_alloc(w->alloc, nscap * sizeof(sw_walk_item_t), alignof(sw_walk_item_t));
                if (!ns) {
                    sw_free(w->alloc, crel);
                    ret = PROVEN_ERR_NOMEM;
                    break;
                }
                memcpy(ns, stack, sp * sizeof(sw_walk_item_t));
                sw_free(w->alloc, stack);
                stack = ns;
                scap = nscap;
            }
            stack[sp++] = (sw_walk_item_t){ .fd = -1, .rel = crel, .rel_len = clen, .depth = cur.depth + 1 };
        }
        closedir(dp); /* closes cur.fd */
        sw_free(w->alloc, cur.rel);
        if (ret != PROVEN_OK) break;
    }

    while (sp > 0) {
        --sp;
        if (stack[sp].fd >= 0) close(stack[sp].fd);
        sw_free(w->alloc, stack[sp].rel);
    }
    sw_free(w->alloc, stack);
    return ret;
}

static void sw_join_rel(char *dst, const char *dir_rel, proven_size_t dir_len,
                        const char *name, proven_size_t name_len) {
    if (dir_len > 0 && name_len > 0) {
        memcpy(dst, dir_rel, dir_len);
        dst[dir_len] = '/';
        memcpy(dst + dir_len + 1, name, name_len);
        dst[dir_len + 1 + name_len] = '\0';
    } else if (dir_len > 0) {
        memcpy(dst, dir_rel, dir_len);
        dst[dir_len] = '\0';
    } else if (name_len > 0) {
        memcpy(dst, name, name_len);
        dst[name_len] = '\0';
    } else {
        dst[0] = '\0';
    }
}

static proven_err_t sw_read_more(proven_sys_fs_watch_t *w) {
    for (;;) {
        ssize_t n = read(w->ifd, w->raw, w->raw_cap);
        if (n > 0) {
            w->raw_pos = 0;
            w->raw_len = (proven_size_t)n;
            return PROVEN_OK;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return PROVEN_ERR_AGAIN;
        if (n == 0) return PROVEN_ERR_AGAIN;
        return sw_errno_err(errno);
    }
}

void proven_sys_fs_watch_close(proven_sys_fs_watch_t *w) {
    if (!w) return;
    proven_allocator_t a = w->alloc;
    for (proven_size_t i = 0; i < w->wd_count; ++i) sw_free(a, w->wds[i].rel);
    sw_free(a, w->wds);
    for (proven_size_t i = 0; i < w->synth_count; ++i) {
        sw_free(a, w->synth[(w->synth_head + i) % w->synth_cap].path);
    }
    sw_free(a, w->synth);
    sw_free(a, w->raw);
    sw_free(a, w->pending_old);
    sw_free(a, w->out_path);
    sw_free(a, w->out_old);
    if (w->ifd >= 0) close(w->ifd);
    if (w->root_fd >= 0) close(w->root_fd);
    sw_free(a, w);
}

proven_err_t proven_sys_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir,
                                      bool subtree, proven_size_t buffer_bytes,
                                      proven_size_t max_watches, proven_sys_fs_watch_t **out) {
    *out = (void *)0;
    proven_sys_fs_watch_t *w = (proven_sys_fs_watch_t *)sw_alloc(alloc, sizeof *w, alignof(proven_sys_fs_watch_t));
    if (!w) return PROVEN_ERR_NOMEM;
    memset(w, 0, sizeof *w);
    w->alloc = alloc;
    w->ifd = -1;
    w->root_fd = -1;
    w->root_wd = -1;
    w->subtree = subtree;
    w->max_watches = max_watches;

    char *dir_z = sw_dup(alloc, (const char *)dir.ptr, dir.size);
    if (!dir_z) { proven_sys_fs_watch_close(w); return PROVEN_ERR_NOMEM; }
    w->root_fd = open(dir_z, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int open_err = errno;
    sw_free(alloc, dir_z);
    if (w->root_fd < 0) {
        proven_sys_fs_watch_close(w);
        return sw_errno_err(open_err);
    }

    w->ifd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (w->ifd < 0) {
        int ie = errno;
        proven_sys_fs_watch_close(w);
        return sw_errno_err(ie);
    }

    proven_size_t min_read = sizeof(struct inotify_event) + 256 + 1;
    w->raw_cap = buffer_bytes > min_read ? buffer_bytes : min_read;
    w->raw = (proven_byte_t *)sw_alloc(alloc, w->raw_cap, alignof(struct inotify_event));
    if (!w->raw) { proven_sys_fs_watch_close(w); return PROVEN_ERR_NOMEM; }

    int start_fd = openat(w->root_fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (start_fd < 0) {
        int oe = errno;
        proven_sys_fs_watch_close(w);
        return sw_errno_err(oe);
    }
    proven_err_t e = sw_walk_add_watches(w, start_fd, "", 0, true);
    if (e != PROVEN_OK) {
        proven_sys_fs_watch_close(w);
        return e;
    }

    *out = w;
    return PROVEN_OK;
}

static proven_err_t sw_emit(proven_sys_fs_watch_t *w, proven_fs_watch_event_t *out,
                            proven_fs_watch_kind_t kind,
                            const char *path, proven_size_t path_len,
                            const char *old_path, proven_size_t old_len) {
    proven_size_t dummy = 0;
    if (path == w->out_path) {
        if (w->out_path && path_len < w->out_path_cap) w->out_path[path_len] = '\0';
    } else if (!sw_buf_set(w->alloc, &w->out_path, &w->out_path_cap, &dummy, path, path_len)) {
        return PROVEN_ERR_NOMEM;
    }
    if (old_path == w->out_old) {
        if (w->out_old && old_len < w->out_old_cap) w->out_old[old_len] = '\0';
    } else if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, old_path, old_len)) {
        return PROVEN_ERR_NOMEM;
    }
    out->kind = kind;
    out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = path_len };
    out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = old_len };
    return PROVEN_OK;
}

proven_err_t proven_sys_fs_watch_next(proven_sys_fs_watch_t *w, proven_fs_watch_event_t *out) {
    if (w->synth_count > 0) {
        sw_synth_t ev = w->synth[w->synth_head];
        w->synth_head = (w->synth_head + 1) % w->synth_cap;
        w->synth_count--;
        proven_err_t e = sw_emit(w, out, ev.kind, ev.path, ev.path_len, "", 0);
        sw_free(w->alloc, ev.path);
        return e;
    }

    for (;;) {
        if (w->raw_pos >= w->raw_len) {
            proven_err_t re = sw_read_more(w);
            if (re == PROVEN_ERR_AGAIN) {
                if (w->has_pending_move) {
                    w->has_pending_move = false;
                    if (w->pending_is_dir && w->subtree) {
                        sw_wd_remove_prefix(w, w->pending_old, w->pending_old_len);
                    }
                    return sw_emit(w, out, PROVEN_FS_WATCH_REMOVED,
                                   w->pending_old, w->pending_old_len, "", 0);
                }
                return PROVEN_ERR_AGAIN;
            }
            if (re != PROVEN_OK) return re;
        }

        if (w->raw_len - w->raw_pos < sizeof(struct inotify_event)) {
            w->raw_pos = w->raw_len;
            continue;
        }
        struct inotify_event iev;
        memcpy(&iev, w->raw + w->raw_pos, sizeof iev);
        if (iev.len > w->raw_len - w->raw_pos - sizeof(struct inotify_event)) {
            w->raw_pos = w->raw_len;
            continue;
        }

        const char *name = (const char *)(w->raw + w->raw_pos + sizeof(struct inotify_event));
        proven_size_t name_len = 0;
        if (iev.len > 0) {
            const void *nul = memchr(name, '\0', iev.len);
            name_len = nul ? (proven_size_t)((const char *)nul - name) : iev.len;
        }

        if (w->has_pending_move) {
            bool is_pair = ((iev.mask & IN_MOVED_TO) != 0) && iev.cookie == w->pending_cookie &&
                           !(iev.mask & IN_Q_OVERFLOW);
            if (!is_pair) {
                w->has_pending_move = false;
                if (w->pending_is_dir && w->subtree) {
                    sw_wd_remove_prefix(w, w->pending_old, w->pending_old_len);
                }
                return sw_emit(w, out, PROVEN_FS_WATCH_REMOVED,
                               w->pending_old, w->pending_old_len, "", 0);
            }
        }

        w->raw_pos += sizeof(struct inotify_event) + iev.len;

        if (iev.mask & IN_Q_OVERFLOW) {
            return sw_emit(w, out, PROVEN_FS_WATCH_OVERFLOW, "", 0, "", 0);
        }
        if (iev.mask & IN_IGNORED) {
            sw_wd_remove(w, iev.wd);
            continue;
        }
        if (iev.mask & (IN_DELETE_SELF | IN_MOVE_SELF)) {
            if (iev.wd == w->root_wd) {
                sw_wd_remove(w, iev.wd);
                return sw_emit(w, out, PROVEN_FS_WATCH_OVERFLOW, "", 0, "", 0);
            }
            continue;
        }

        sw_wd_entry_t *ent = sw_wd_find(w, iev.wd);
        if (!ent) continue;

        proven_size_t rel_len = ent->rel_len + (ent->rel_len > 0 && name_len > 0 ? 1 : 0) + name_len;
        if (!sw_buf_ensure(w->alloc, &w->out_path, &w->out_path_cap, rel_len + 1)) return PROVEN_ERR_NOMEM;
        sw_join_rel(w->out_path, ent->rel, ent->rel_len, name, name_len);

        if (iev.mask & IN_MOVED_FROM) {
            if (!sw_buf_set(w->alloc, &w->pending_old, &w->pending_old_cap, &w->pending_old_len,
                            w->out_path, rel_len)) {
                return PROVEN_ERR_NOMEM;
            }
            w->pending_cookie = iev.cookie;
            w->pending_is_dir = (iev.mask & IN_ISDIR) != 0;
            w->has_pending_move = true;
            continue;
        }

        if (iev.mask & IN_MOVED_TO) {
            if (w->has_pending_move) {
                w->has_pending_move = false;
                if (w->pending_is_dir && w->subtree) {
                    if (!sw_wd_rename_prefix(w, w->pending_old, w->pending_old_len, w->out_path, rel_len) &&
                        !sw_synth_push(w, PROVEN_FS_WATCH_OVERFLOW, w->out_path, rel_len)) return PROVEN_ERR_NOMEM;
                }
                proven_size_t dummy = 0;
                if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy,
                                w->pending_old, w->pending_old_len)) {
                    return PROVEN_ERR_NOMEM;
                }
                out->kind = PROVEN_FS_WATCH_RENAMED;
                out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = rel_len };
                out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = w->pending_old_len };
                return PROVEN_OK;
            }
            if ((iev.mask & IN_ISDIR) && w->subtree) {
                int sub_fd = sw_open_rel_dir_nofollow(w->root_fd, w->out_path, rel_len);
                if (sub_fd >= 0) (void)sw_walk_add_watches(w, sub_fd, w->out_path, rel_len, false);
                (void)sw_synth_push(w, PROVEN_FS_WATCH_OVERFLOW, w->out_path, rel_len);
            }
            return sw_emit(w, out, PROVEN_FS_WATCH_CREATED, w->out_path, rel_len, "", 0);
        }

        if (iev.mask & IN_CREATE) {
            if ((iev.mask & IN_ISDIR) && w->subtree) {
                int sub_fd = sw_open_rel_dir_nofollow(w->root_fd, w->out_path, rel_len);
                if (sub_fd >= 0) (void)sw_walk_add_watches(w, sub_fd, w->out_path, rel_len, false);
                (void)sw_synth_push(w, PROVEN_FS_WATCH_OVERFLOW, w->out_path, rel_len);
            }
            return sw_emit(w, out, PROVEN_FS_WATCH_CREATED, w->out_path, rel_len, "", 0);
        }
        if (iev.mask & IN_DELETE) {
            return sw_emit(w, out, PROVEN_FS_WATCH_REMOVED, w->out_path, rel_len, "", 0);
        }
        if (iev.mask & IN_MODIFY) {
            return sw_emit(w, out, PROVEN_FS_WATCH_MODIFIED, w->out_path, rel_len, "", 0);
        }
        if (iev.mask & IN_ATTRIB) {
            return sw_emit(w, out, PROVEN_FS_WATCH_ATTRIBUTES, w->out_path, rel_len, "", 0);
        }
    }
}

bool proven_sys_fs_watch_has_buffered(const proven_sys_fs_watch_t *w) {
    return w && (w->synth_count > 0 || w->raw_pos < w->raw_len || w->has_pending_move);
}

int proven_sys_fs_watch_fd(const proven_sys_fs_watch_t *w) {
    return w ? w->ifd : -1;
}

proven_err_t proven_sys_fs_watch_wait(proven_sys_fs_watch_t *w, proven_time_t until) {
    if (proven_sys_fs_watch_has_buffered(w)) return PROVEN_OK;
    for (;;) {
        int ms = sw_ms_left(until);
        struct pollfd pfd = { .fd = w->ifd, .events = POLLIN, .revents = 0 };
        int rc = poll(&pfd, 1, ms);
        if (rc > 0) return PROVEN_OK;
        if (rc == 0) return PROVEN_ERR_TIMEOUT;
        if (errno == EINTR) {
            if (until != INT64_MAX && proven_time_monotonic_now() >= until) return PROVEN_ERR_TIMEOUT;
            continue;
        }
        return sw_errno_err(errno);
    }
}

proven_uintptr_t proven_sys_fs_watch_win_handle(const proven_sys_fs_watch_t *w) { (void)w; return 0; }
proven_err_t proven_sys_fs_watch_win_take_initial(proven_sys_fs_watch_t *w) { (void)w; return PROVEN_ERR_UNSUPPORTED; }
int proven_sys_fs_watch_win_arm(proven_sys_fs_watch_t *w) { (void)w; return -1; }
void proven_sys_fs_watch_win_complete(proven_sys_fs_watch_t *w, proven_u32 bytes, bool failed) { (void)w; (void)bytes; (void)failed; }
void proven_sys_fs_watch_win_cancel(proven_sys_fs_watch_t *w) { (void)w; }

#elif defined(_WIN32) || defined(_WIN64)
/* ============================================================================
 * Windows (ReadDirectoryChangesW)
 * ========================================================================== */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "proven_sys_fs.h"

#define SW_WIN_FILTER (FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | \
                       FILE_NOTIFY_CHANGE_ATTRIBUTES | FILE_NOTIFY_CHANGE_SIZE | \
                       FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SECURITY)

struct proven_sys_fs_watch {
    proven_allocator_t alloc;
    HANDLE dir_h;
    HANDLE event_h;
    OVERLAPPED ov;
    bool subtree;
    bool pending;
    bool iocp_attached;
    DWORD arm_err;                                    /* attached: why the last arm failed; what _next answers */
    bool overflow;

    proven_byte_t *raw;
    proven_size_t raw_cap;
    proven_size_t raw_pos;
    proven_size_t raw_len;

    bool has_pending_move;
    char *pending_old;
    proven_size_t pending_old_cap;
    proven_size_t pending_old_len;

    char *out_path;
    proven_size_t out_path_cap;
    char *out_old;
    proven_size_t out_old_cap;
};

static proven_err_t sw_win_err(DWORD e) {
    switch (e) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND: return PROVEN_ERR_NOT_FOUND;
    case ERROR_ACCESS_DENIED:  return PROVEN_ERR_PERMISSION;
    case ERROR_DIRECTORY:
    case ERROR_INVALID_NAME:   return PROVEN_ERR_INVALID_ARG;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:    return PROVEN_ERR_NOMEM;
    case ERROR_NOTIFY_ENUM_DIR: return PROVEN_ERR_NO_SPACE;
    default:                   return PROVEN_ERR_IO;
    }
}

static bool sw_win_arm_internal(proven_sys_fs_watch_t *w, bool use_event) {
    if (w->pending) return true;
    memset(&w->ov, 0, sizeof w->ov);
    if (use_event) {
        ResetEvent(w->event_h);
        w->ov.hEvent = w->event_h;
    }
    DWORD dummy = 0;
    BOOL ok = ReadDirectoryChangesW(w->dir_h, w->raw, (DWORD)w->raw_cap,
                                    w->subtree ? TRUE : FALSE, SW_WIN_FILTER,
                                    &dummy, &w->ov, NULL);
    if (ok) {
        w->pending = true;
        return true;
    }
    DWORD e = GetLastError();
    if (e == ERROR_NOTIFY_ENUM_DIR) {
        w->overflow = true;
        return true;
    }
    return false;
}

static bool sw_win_utf16_to_utf8(proven_allocator_t a, const WCHAR *wsrc, DWORD bytes,
                                 char **buf, proven_size_t *cap, proven_size_t *len) {
    int wcount = (int)(bytes / sizeof(WCHAR));
    if (wcount == 0) return sw_buf_set(a, buf, cap, len, "", 0);
    int need = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wsrc, wcount, NULL, 0, NULL, NULL);
    DWORD flags = WC_ERR_INVALID_CHARS;
    if (need <= 0) {
        flags = 0;
        need = WideCharToMultiByte(CP_UTF8, 0, wsrc, wcount, NULL, 0, NULL, NULL);
        if (need <= 0) return false;
    }
    if (!sw_buf_ensure(a, buf, cap, (proven_size_t)need + 1)) return false;
    int got = WideCharToMultiByte(CP_UTF8, flags, wsrc, wcount, *buf, need, NULL, NULL);
    if (got <= 0) return false;
    for (int i = 0; i < got; ++i) {
        if ((*buf)[i] == '\\') (*buf)[i] = '/';
    }
    (*buf)[got] = '\0';
    *len = (proven_size_t)got;
    return true;
}

void proven_sys_fs_watch_close(proven_sys_fs_watch_t *w) {
    if (!w) return;
    proven_allocator_t a = w->alloc;
    if (w->pending && w->dir_h != INVALID_HANDLE_VALUE) {
        CancelIoEx(w->dir_h, &w->ov);
        DWORD bytes = 0;
        (void)GetOverlappedResult(w->dir_h, &w->ov, &bytes, TRUE);
        w->pending = false;
    }
    if (w->event_h) CloseHandle(w->event_h);
    if (w->dir_h != INVALID_HANDLE_VALUE) CloseHandle(w->dir_h);
    sw_free(a, w->raw);
    sw_free(a, w->pending_old);
    sw_free(a, w->out_path);
    sw_free(a, w->out_old);
    sw_free(a, w);
}

proven_err_t proven_sys_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir,
                                      bool subtree, proven_size_t buffer_bytes,
                                      proven_size_t max_watches, proven_sys_fs_watch_t **out) {
    (void)max_watches;
    *out = (void *)0;
    proven_sys_fs_watch_t *w = (proven_sys_fs_watch_t *)sw_alloc(alloc, sizeof *w, alignof(proven_sys_fs_watch_t));
    if (!w) return PROVEN_ERR_NOMEM;
    memset(w, 0, sizeof *w);
    w->alloc = alloc;
    w->dir_h = INVALID_HANDLE_VALUE;
    w->subtree = subtree;

    char *dir_z = (char *)sw_alloc(alloc, dir.size + 1, 1);
    if (!dir_z) { proven_sys_fs_watch_close(w); return PROVEN_ERR_NOMEM; }
    memcpy(dir_z, dir.ptr, dir.size);
    dir_z[dir.size] = '\0';
    const bool text_ok = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, dir_z, -1, NULL, 0) > 0;
    WCHAR *wpath = text_ok ? proven_sys_fs_win_path(dir_z) : NULL;
    sw_free(alloc, dir_z);
    if (!wpath) {
        proven_sys_fs_watch_close(w);
        return text_ok ? PROVEN_ERR_NOMEM : PROVEN_ERR_INVALID_ARG;
    }

    w->dir_h = CreateFileW(wpath, FILE_LIST_DIRECTORY,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    DWORD ce = GetLastError();
    HeapFree(GetProcessHeap(), 0, wpath);
    if (w->dir_h == INVALID_HANDLE_VALUE) {
        proven_sys_fs_watch_close(w);
        return sw_win_err(ce);
    }

    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(w->dir_h, &info) || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        proven_sys_fs_watch_close(w);
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_size_t cap = (buffer_bytes + 3u) & ~(proven_size_t)3u;
    if (cap > 0x7FFFFFFCu) cap = 0x7FFFFFFCu;
    w->raw_cap = cap;
    w->raw = (proven_byte_t *)sw_alloc(alloc, w->raw_cap, alignof(proven_u64));
    if (!w->raw) { proven_sys_fs_watch_close(w); return PROVEN_ERR_NOMEM; }

    w->event_h = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!w->event_h) {
        proven_sys_fs_watch_close(w);
        return PROVEN_ERR_NOMEM;
    }

    if (!sw_win_arm_internal(w, true)) {
        DWORD ae = GetLastError();
        proven_sys_fs_watch_close(w);
        return sw_win_err(ae);
    }

    *out = w;
    return PROVEN_OK;
}

static proven_err_t sw_win_poll_done(proven_sys_fs_watch_t *w) {
    if (!w->pending || w->iocp_attached) return PROVEN_ERR_AGAIN;
    DWORD bytes = 0;
    BOOL ok = GetOverlappedResult(w->dir_h, &w->ov, &bytes, FALSE);
    if (ok) {
        w->pending = false;
        if (bytes == 0) w->overflow = true;
        else { w->raw_pos = 0; w->raw_len = (proven_size_t)bytes; }
        return PROVEN_OK;
    }
    DWORD e = GetLastError();
    if (e == ERROR_IO_INCOMPLETE) return PROVEN_ERR_AGAIN;
    w->pending = false;
    if (e == ERROR_NOTIFY_ENUM_DIR) { w->overflow = true; return PROVEN_OK; }
    return sw_win_err(e);
}

proven_err_t proven_sys_fs_watch_next(proven_sys_fs_watch_t *w, proven_fs_watch_event_t *out) {
    for (;;) {
        if (w->overflow) {
            w->overflow = false;
            proven_size_t dummy = 0;
            if (!sw_buf_set(w->alloc, &w->out_path, &w->out_path_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
            if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
            out->kind = PROVEN_FS_WATCH_OVERFLOW;
            out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = 0 };
            out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = 0 };
            if (!w->iocp_attached && !w->pending) (void)sw_win_arm_internal(w, true);
            return PROVEN_OK;
        }

        if (w->raw_pos < w->raw_len) {
            if (w->raw_len - w->raw_pos < 12) {
                w->raw_pos = w->raw_len;
                continue;
            }
            DWORD next_off = 0, action = 0, name_bytes = 0;
            memcpy(&next_off, w->raw + w->raw_pos, 4);
            memcpy(&action, w->raw + w->raw_pos + 4, 4);
            memcpy(&name_bytes, w->raw + w->raw_pos + 8, 4);
            if ((name_bytes & 1u) != 0 || name_bytes > w->raw_len - w->raw_pos - 12 ||
                (next_off != 0 && (next_off < 12 || (next_off & 3u) != 0 || next_off > w->raw_len - w->raw_pos))) {
                w->raw_pos = w->raw_len;
                w->overflow = true;
                continue;
            }

            if (w->has_pending_move && action != FILE_ACTION_RENAMED_NEW_NAME) {
                w->has_pending_move = false;
                proven_size_t dummy = 0;
                if (!sw_buf_set(w->alloc, &w->out_path, &w->out_path_cap, &dummy,
                                w->pending_old, w->pending_old_len)) return PROVEN_ERR_NOMEM;
                if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
                out->kind = PROVEN_FS_WATCH_REMOVED;
                out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = w->pending_old_len };
                out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = 0 };
                return PROVEN_OK;
            }

            const WCHAR *wname = (const WCHAR *)(const void *)(w->raw + w->raw_pos + 12);
            proven_size_t cur_pos = w->raw_pos;
            w->raw_pos = (next_off == 0) ? w->raw_len : (cur_pos + next_off);

            proven_size_t plen = 0;
            if (!sw_win_utf16_to_utf8(w->alloc, wname, name_bytes, &w->out_path, &w->out_path_cap, &plen)) {
                return PROVEN_ERR_NOMEM;
            }

            if (action == FILE_ACTION_RENAMED_OLD_NAME) {
                if (!sw_buf_set(w->alloc, &w->pending_old, &w->pending_old_cap, &w->pending_old_len,
                                w->out_path, plen)) return PROVEN_ERR_NOMEM;
                w->has_pending_move = true;
                continue;
            }
            if (action == FILE_ACTION_RENAMED_NEW_NAME) {
                if (w->has_pending_move) {
                    w->has_pending_move = false;
                    proven_size_t dummy = 0;
                    if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy,
                                    w->pending_old, w->pending_old_len)) return PROVEN_ERR_NOMEM;
                    out->kind = PROVEN_FS_WATCH_RENAMED;
                    out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = plen };
                    out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = w->pending_old_len };
                    return PROVEN_OK;
                }
                proven_size_t dummy = 0;
                if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
                out->kind = PROVEN_FS_WATCH_CREATED;
                out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = plen };
                out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = 0 };
                return PROVEN_OK;
            }
            proven_fs_watch_kind_t kind = PROVEN_FS_WATCH_MODIFIED;
            if (action == FILE_ACTION_ADDED) kind = PROVEN_FS_WATCH_CREATED;
            else if (action == FILE_ACTION_REMOVED) kind = PROVEN_FS_WATCH_REMOVED;
            else kind = PROVEN_FS_WATCH_MODIFIED;

            proven_size_t dummy = 0;
            if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
            out->kind = kind;
            out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = plen };
            out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = 0 };
            return PROVEN_OK;
        }

        if (w->has_pending_move) {
            w->has_pending_move = false;
            proven_size_t dummy = 0;
            if (!sw_buf_set(w->alloc, &w->out_path, &w->out_path_cap, &dummy,
                            w->pending_old, w->pending_old_len)) return PROVEN_ERR_NOMEM;
            if (!sw_buf_set(w->alloc, &w->out_old, &w->out_old_cap, &dummy, "", 0)) return PROVEN_ERR_NOMEM;
            out->kind = PROVEN_FS_WATCH_REMOVED;
            out->path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_path, .size = w->pending_old_len };
            out->old_path = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)w->out_old, .size = 0 };
            return PROVEN_OK;
        }

        if (w->iocp_attached) return w->arm_err ? sw_win_err(w->arm_err) : PROVEN_ERR_AGAIN;

        if (w->pending) {
            proven_err_t pe = sw_win_poll_done(w);
            if (pe == PROVEN_OK) continue;
            return pe;
        }
        if (!sw_win_arm_internal(w, true)) return sw_win_err(GetLastError());
        if (w->overflow) continue;
        return PROVEN_ERR_AGAIN;
    }
}

bool proven_sys_fs_watch_has_buffered(const proven_sys_fs_watch_t *w) {
    return w && (w->overflow || w->raw_pos < w->raw_len || w->has_pending_move);
}

int proven_sys_fs_watch_fd(const proven_sys_fs_watch_t *w) { (void)w; return -1; }

proven_err_t proven_sys_fs_watch_wait(proven_sys_fs_watch_t *w, proven_time_t until) {
    if (proven_sys_fs_watch_has_buffered(w)) return PROVEN_OK;
    if (!w->pending && !sw_win_arm_internal(w, true)) return sw_win_err(GetLastError());
    if (w->overflow) return PROVEN_OK;
    int ms = sw_ms_left(until);
    DWORD wr = WaitForSingleObject(w->event_h, ms < 0 ? INFINITE : (DWORD)ms);
    if (wr == WAIT_OBJECT_0) return PROVEN_OK;
    if (wr == WAIT_TIMEOUT) return PROVEN_ERR_TIMEOUT;
    return PROVEN_ERR_IO;
}

proven_uintptr_t proven_sys_fs_watch_win_handle(const proven_sys_fs_watch_t *w) {
    return w ? (proven_uintptr_t)w->dir_h : 0;
}

proven_err_t proven_sys_fs_watch_win_take_initial(proven_sys_fs_watch_t *w) {
    if (!w) return PROVEN_ERR_INVALID_ARG;
    if (w->iocp_attached) return PROVEN_ERR_INVALID_STATE;
    if (w->pending) {
        DWORD bytes = 0;
        BOOL ok = GetOverlappedResult(w->dir_h, &w->ov, &bytes, FALSE);
        if (!ok) {
            DWORD e = GetLastError();
            if (e == ERROR_IO_INCOMPLETE) {
                CancelIoEx(w->dir_h, &w->ov);
                ok = GetOverlappedResult(w->dir_h, &w->ov, &bytes, TRUE);
                e = ok ? 0 : GetLastError();
            }
            if (ok) {
                if (bytes == 0) w->overflow = true;
                else { w->raw_pos = 0; w->raw_len = (proven_size_t)bytes; }
            } else if (e == ERROR_NOTIFY_ENUM_DIR) {
                w->overflow = true;
            } else if (e != ERROR_OPERATION_ABORTED) {
                w->pending = false;
                return sw_win_err(e);
            }
        } else {
            if (bytes == 0) w->overflow = true;
            else { w->raw_pos = 0; w->raw_len = (proven_size_t)bytes; }
        }
        w->pending = false;
    }
    w->ov.hEvent = NULL;
    w->iocp_attached = true;
    return PROVEN_OK;
}

int proven_sys_fs_watch_win_arm(proven_sys_fs_watch_t *w) {
    if (!w || !w->iocp_attached) return -1;
    if (w->pending) return 1;
    if (proven_sys_fs_watch_has_buffered(w)) return 0;
    w->arm_err = 0;
    if (!sw_win_arm_internal(w, false)) {
        w->arm_err = GetLastError();
        return -1;
    }
    return w->overflow ? 0 : 1;
}

void proven_sys_fs_watch_win_complete(proven_sys_fs_watch_t *w, proven_u32 bytes, bool failed) {
    if (!w) return;
    w->pending = false;
    if (failed || bytes == 0) {
        w->overflow = true;
    } else {
        w->raw_pos = 0;
        w->raw_len = (proven_size_t)bytes;
    }
}

void proven_sys_fs_watch_win_cancel(proven_sys_fs_watch_t *w) {
    if (w && w->pending && w->dir_h != INVALID_HANDLE_VALUE) {
        CancelIoEx(w->dir_h, &w->ov);
    }
}

#else
/* ============================================================================
 * Unsupported targets (macOS, BSDs, etc. - RFC-0070 Q8-a / D-74)
 * ========================================================================== */
proven_err_t proven_sys_fs_watch_open(proven_allocator_t alloc, proven_u8str_view_t dir,
                                      bool subtree, proven_size_t buffer_bytes,
                                      proven_size_t max_watches, proven_sys_fs_watch_t **out) {
    (void)alloc; (void)dir; (void)subtree; (void)buffer_bytes; (void)max_watches;
    *out = (void *)0;
    return PROVEN_ERR_UNSUPPORTED;
}
proven_err_t proven_sys_fs_watch_next(proven_sys_fs_watch_t *w, proven_fs_watch_event_t *out) { (void)w; (void)out; return PROVEN_ERR_UNSUPPORTED; }
proven_err_t proven_sys_fs_watch_wait(proven_sys_fs_watch_t *w, proven_time_t until) { (void)w; (void)until; return PROVEN_ERR_UNSUPPORTED; }
void proven_sys_fs_watch_close(proven_sys_fs_watch_t *w) { (void)w; }
bool proven_sys_fs_watch_has_buffered(const proven_sys_fs_watch_t *w) { (void)w; return false; }
int proven_sys_fs_watch_fd(const proven_sys_fs_watch_t *w) { (void)w; return -1; }
proven_uintptr_t proven_sys_fs_watch_win_handle(const proven_sys_fs_watch_t *w) { (void)w; return 0; }
proven_err_t proven_sys_fs_watch_win_take_initial(proven_sys_fs_watch_t *w) { (void)w; return PROVEN_ERR_UNSUPPORTED; }
int proven_sys_fs_watch_win_arm(proven_sys_fs_watch_t *w) { (void)w; return -1; }
void proven_sys_fs_watch_win_complete(proven_sys_fs_watch_t *w, proven_u32 bytes, bool failed) { (void)w; (void)bytes; (void)failed; }
void proven_sys_fs_watch_win_cancel(proven_sys_fs_watch_t *w) { (void)w; }
#endif

#endif /* PROVEN_FREESTANDING */
