/* SPDX-License-Identifier: MIT */
/*
 * The OS trash for proven/fs_ops.h (RFC-0078 phase 4; its own translation unit, D-101 Q5-a).
 *
 * Windows: the shell's Recycle Bin through IFileOperation, loaded at run time (fs/platform); an item
 * the shell would delete for good instead is refused and left in place (D-103).
 * Elsewhere: the freedesktop.org Trash Specification 1.0 home trash, $XDG_DATA_HOME/Trash:
 *   - the `info/<name>.trashinfo` is created first with CREATE_NEW, which reserves the name;
 *   - then the item is renamed into `files/<name>` (never copied: another file system is refused);
 *   - Path= is the absolute original path, escaped as in URLs (RFC 2396 section 2);
 *   - DeletionDate= is local time, YYYY-MM-DDThh:mm:ss.
 * An item on another file system than the home trash goes to the trash at its mount point
 * ($topdir, D-106 T1-a): `$topdir/.Trash/$uid` when `.Trash` is a directory, not a link, with the
 * sticky bit, else `$topdir/.Trash-$uid`; each must be the caller's own, owner-only, and its Path=
 * is relative to $topdir. Neither, or no home at all, is PROVEN_ERR_UNSUPPORTED with the item left
 * where it was: nothing is copied. A trashed directory gets its line in that trash's
 * `directorysizes` (D-106 T2-a).
 */
#include "fs_ops_internal.h"
#include "fs_scope_internal.h"
#include "proven/env.h"
#include "proven/fs_walk.h"

#define TRASH_INFO_EXT ".trashinfo"
#define TRASH_INFO_EXT_LEN 10u
#define TRASH_TRIES 1000u

#if defined(_WIN32) || defined(_WIN64)

static proven_err_t trash_has(proven_allocator_t a, proven_u8str_view_t path, bool *out) {
    char *p = NULL;
    proven_err_t err = fsi_cstr(a, path, &p);
    if (!proven_is_ok(err)) return err;
    err = fsi_err(proven_sys_fs_trash_supported(p, out));
    fsi_cstr_free(a, p);
    return err;
}

/* One item; `trash_path` is left empty (the shell does not say where it went). `allow_rename`: a path the
 * shell cannot take may be renamed for it (the path form only - a scoped call keeps to its 8.3 form, as a
 * rename by path could step outside the scope; D-103 (2), D-106 T3-a). */
static proven_err_t trash_one_ex(proven_allocator_t a, proven_u8str_view_t path, bool allow_rename, proven_u8str_t *trash_path) {
    proven_u8str_view_t dir, name;
    proven_err_t err = proven_internal_ops_split(path, &dir, &name);
    if (!proven_is_ok(err)) return err;
    bool has = false;
    err = trash_has(a, path, &has);
    if (!proven_is_ok(err)) return err;
    if (!has) return PROVEN_ERR_UNSUPPORTED;
    char *p = NULL;
    err = fsi_cstr(a, path, &p);
    if (!proven_is_ok(err)) return err;
    char left[1024];
    err = fsi_err(proven_sys_fs_trash_path(p, allow_rename, left, sizeof left));
    fsi_cstr_free(a, p);
    if (!proven_is_ok(err) && left[0] && trash_path)   /* renamed for the shell and not put back: where it is */
        (void)proven_internal_ops_join(a, PROVEN_LIT(""), proven_u8str_view_from_cstr(left), trash_path);
    return err;
}

static proven_err_t trash_one(proven_allocator_t a, proven_u8str_view_t path, proven_u8str_t *trash_path) {
    return trash_one_ex(a, path, true, trash_path);
}

/* proven_fs_trash_each on Windows: the plain paths in batched shell runs, the others alone. The first
 * item left renamed for the shell is named in `*left`. */
static void trash_each_sys(proven_allocator_t a, const proven_u8str_view_t *paths, proven_size_t count, proven_err_t *errs,
                           proven_u8str_t *left) {
    proven_size_t bytes = 0;
    proven_err_t err = PROVEN_CKD_MUL(&bytes, count, sizeof(char *) + sizeof(proven_size_t) + sizeof(proven_sys_fs_open_result_t) + sizeof(bool))
        ? PROVEN_ERR_OVERFLOW : PROVEN_OK;
    proven_result_mem_mut_t m = {0};
    if (proven_is_ok(err)) { m = a.alloc_fn(a.ctx, bytes, _Alignof(char *)); err = m.err; }
    if (!proven_is_ok(err)) { for (proven_size_t i = 0; i < count; ++i) errs[i] = err; return; }
    char **cs = (char **)m.value.ptr;
    proven_size_t *at = (proven_size_t *)(cs + count);
    proven_sys_fs_open_result_t *res = (proven_sys_fs_open_result_t *)(at + count);
    bool *lit = (bool *)(res + count);
    proven_size_t k = 0;
    for (proven_size_t i = 0; i < count; ++i) {
        proven_u8str_view_t dir, name;
        bool has = false;
        errs[i] = proven_internal_ops_split(paths[i], &dir, &name);
        if (proven_is_ok(errs[i])) errs[i] = trash_has(a, paths[i], &has);
        if (proven_is_ok(errs[i]) && !has) errs[i] = PROVEN_ERR_UNSUPPORTED;
        if (proven_is_ok(errs[i])) errs[i] = fsi_cstr(a, paths[i], &cs[k]);
        if (proven_is_ok(errs[i])) at[k++] = i;
    }
    proven_sys_fs_trash_paths((const char *const *)cs, k, res, lit);
    for (proven_size_t j = 0; j < k; ++j) {
        const proven_size_t i = at[j];
        if (lit[j]) {
            char where[1024];
            errs[i] = fsi_err(proven_sys_fs_trash_path(cs[j], true, where, sizeof where));
            if (!proven_is_ok(errs[i]) && where[0] && proven_u8str_as_view(left).size == 0)
                (void)proven_internal_ops_join(a, PROVEN_LIT(""), proven_u8str_view_from_cstr(where), left);
        } else {
            errs[i] = fsi_err(res[j]);
        }
        fsi_cstr_free(a, cs[j]);
    }
    a.free_fn(a.ctx, m.value.ptr);
}

#else /* freedesktop.org */

/* The home trash directory: $XDG_DATA_HOME/Trash, or $HOME/.local/share/Trash. */
static proven_err_t trash_dir(proven_allocator_t a, proven_u8str_t *out) {
    proven_result_u8str_t x = proven_env_get(a, PROVEN_LIT("XDG_DATA_HOME"));
    if (proven_is_ok(x.err)) {
        proven_u8str_view_t v = proven_u8str_as_view(&x.value);
        if (v.size > 0 && v.ptr[0] == '/') {   /* a relative value is invalid (Base Directory spec) */
            proven_err_t err = proven_internal_ops_join(a, v, PROVEN_LIT("Trash"), out);
            proven_u8str_destroy(a, &x.value);
            return err;
        }
        proven_u8str_destroy(a, &x.value);
    } else if (x.err != PROVEN_ERR_NOT_FOUND) {
        return x.err;
    }
    proven_result_u8str_t h = proven_env_get(a, PROVEN_LIT("HOME"));
    if (!proven_is_ok(h.err)) return h.err == PROVEN_ERR_NOT_FOUND ? PROVEN_ERR_UNSUPPORTED : h.err;
    proven_u8str_view_t hv = proven_u8str_as_view(&h.value);
    proven_err_t err = (hv.size > 0 && hv.ptr[0] == '/')
        ? proven_internal_ops_join(a, hv, PROVEN_LIT(".local/share/Trash"), out)
        : PROVEN_ERR_UNSUPPORTED;
    proven_u8str_destroy(a, &h.value);
    return err;
}

/* The device of `path` (followed), with NOT_FOUND told apart: proven_fs_stat answers IO for both. */
static proven_err_t trash_stat_dev(proven_allocator_t a, proven_u8str_view_t path, unsigned long long *dev) {
    char *c = NULL;
    proven_err_t err = fsi_cstr(a, path, &c);
    if (!proven_is_ok(err)) return err;
    proven_sys_fs_stat_t st = {0};
    proven_sys_fs_stat_result_t r = proven_sys_fs_stat_checked(c, &st);
    fsi_cstr_free(a, c);
    if (r == PROVEN_SYS_FS_STAT_NOT_FOUND) return PROVEN_ERR_NOT_FOUND;
    if (r != PROVEN_SYS_FS_STAT_OK) return PROVEN_ERR_IO;
    *dev = st.dev;
    return PROVEN_OK;
}

/* The device of `path`, or of its nearest existing ancestor (the trash may not exist yet). */
static proven_err_t trash_dev(proven_allocator_t a, proven_u8str_view_t path, unsigned long long *dev) {
    proven_size_t end = path.size;
    for (;;) {
        proven_err_t err = trash_stat_dev(a, (proven_u8str_view_t){ .ptr = path.ptr, .size = end }, dev);
        if (err != PROVEN_ERR_NOT_FOUND || end <= 1) return err;
        while (end > 1 && path.ptr[end - 1] != '/') --end;
        while (end > 1 && path.ptr[end - 1] == '/') --end;
    }
}

static bool url_plain(proven_byte_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' ||
           c == '-' || c == '_' || c == '.' || c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')';
}

static proven_err_t trash_info_text(proven_allocator_t a, proven_u8str_view_t abs_path, proven_u8str_t *out) {
    static const char hx[] = "0123456789ABCDEF";
    char date[20];
    if (!proven_sys_fs_local_time_text(date)) return PROVEN_ERR_IO;
    proven_result_u8str_t r = proven_u8str_create(a, 0);
    if (!proven_is_ok(r.err)) return r.err;
    proven_err_t err = proven_u8str_append_grow(a, &r.value, PROVEN_LIT("[Trash Info]\nPath="));
    for (proven_size_t i = 0; proven_is_ok(err) && i < abs_path.size; ++i) {
        proven_byte_t c = abs_path.ptr[i];
        if (url_plain(c)) {
            err = proven_u8str_append_byte(a, &r.value, c);
        } else {
            proven_byte_t e[3] = { '%', (proven_byte_t)hx[c >> 4], (proven_byte_t)hx[c & 15] };
            err = proven_u8str_append_grow(a, &r.value, (proven_u8str_view_t){ .ptr = e, .size = 3 });
        }
    }
    if (proven_is_ok(err)) err = proven_u8str_append_grow(a, &r.value, PROVEN_LIT("\nDeletionDate="));
    if (proven_is_ok(err)) err = proven_u8str_append_grow(a, &r.value, (proven_u8str_view_t){ .ptr = (const proven_byte_t *)date, .size = 19 });
    if (proven_is_ok(err)) err = proven_u8str_append_byte(a, &r.value, '\n');
    if (!proven_is_ok(err)) { proven_u8str_destroy(a, &r.value); return err; }
    *out = r.value;
    return PROVEN_OK;
}

/* `name` (n == 1) or `name.n`, shortened on a UTF-8 boundary so `<it>.trashinfo` fits NAME_MAX. */
static proven_size_t trash_candidate(proven_u8str_view_t name, unsigned n, proven_byte_t *out) {
    char suf[12];
    int sl = 0;
    if (n > 1) {
        char tmp[10]; int t = 0; unsigned v = n;
        do { tmp[t++] = (char)('0' + v % 10u); v /= 10u; } while (v);
        suf[sl++] = '.';
        while (t) suf[sl++] = tmp[--t];
    }
    proven_size_t room = 255u - TRASH_INFO_EXT_LEN - (proven_size_t)sl;
    proven_size_t keep = name.size;
    if (keep > room) {
        keep = room;
        while (keep > 0 && (name.ptr[keep] & 0xC0u) == 0x80u) --keep;
    }
    proven_size_t k = 0;
    for (proven_size_t i = 0; i < keep; ++i) out[k++] = name.ptr[i];
    for (int i = 0; i < sl; ++i) out[k++] = (proven_byte_t)suf[i];
    return k;
}

static proven_err_t trash_subdir(proven_allocator_t a, proven_fs_dirh_t trash, proven_u8str_view_t name,
                                 proven_fs_dirh_t *out) {
    proven_err_t err = proven_fs_mkdir_owner_only_at(trash, name);
    if (!proven_is_ok(err) && err != PROVEN_ERR_EXISTS) return err;
    (void)a;
    proven_result_dirh_t d = proven_fs_dirh_open_at(trash, name);
    if (proven_is_ok(d.err)) *out = d.value;
    return d.err;
}

/* `name` in the open directory `parent` into the home trash. */
/* --- Which trash takes an item (D-106 T1-a) ------------------------------------------------------ */

/* The trash chosen for one item: its open directory, its path, and the $topdir Path= is relative
 * to (empty for the home trash, whose Path= is absolute). */
typedef struct {
    proven_fs_dirh_t dir;
    bool open;
    proven_u8str_t path;
    proven_u8str_t top;
} trash_where_t;

static void trash_where_free(proven_allocator_t a, trash_where_t *w) {
    if (w->open) proven_fs_dirh_close(w->dir);
    proven_u8str_destroy(a, &w->path);
    proven_u8str_destroy(a, &w->top);
    *w = (trash_where_t){0};
}

/* The effective user's id in decimal, after `prefix`. */
static bool trash_uid_name(const char *prefix, proven_byte_t out[40], proven_size_t *len) {
    unsigned long long uid = 0;
    if (!proven_sys_fs_user_id(&uid)) return false;
    char tmp[24];
    int t = 0;
    do { tmp[t++] = (char)('0' + (int)(uid % 10u)); uid /= 10u; } while (uid);
    proven_size_t k = 0;
    while (*prefix) out[k++] = (proven_byte_t)*prefix++;
    while (t) out[k++] = (proven_byte_t)tmp[--t];
    *len = k;
    return true;
}

/* The home trash, made when missing (its parents too; itself owner-only), and opened. */
static proven_err_t trash_home_open(proven_allocator_t a, proven_u8str_view_t tv, proven_fs_dirh_t *out) {
    proven_u8str_view_t tdir, tname;
    proven_err_t err = proven_internal_ops_split(tv, &tdir, &tname);
    if (proven_is_ok(err)) err = proven_fs_mkdir_all(a, tdir);
    if (proven_is_ok(err)) {
        err = proven_fs_mkdir_owner_only(a, tv);
        if (err == PROVEN_ERR_EXISTS) err = PROVEN_OK;
    }
    if (!proven_is_ok(err)) return err;
    proven_result_dirh_t d = proven_fs_dirh_open(a, tv);
    if (proven_is_ok(d.err)) *out = d.value;
    return d.err;
}

/* The mount point of the file system holding the directory `dir_abs` (device `dev`): its highest
 * ancestor still on that device. */
static proven_err_t trash_topdir(proven_allocator_t a, proven_u8str_view_t dir_abs, unsigned long long dev,
                                 proven_u8str_view_t *top) {
    proven_size_t best = dir_abs.size;
    while (best > 1) {
        proven_size_t up = best;
        while (up > 1 && dir_abs.ptr[up - 1] != '/') --up;   /* past the last name */
        while (up > 1 && dir_abs.ptr[up - 1] == '/') --up;   /* and the separators before it */
        unsigned long long d = 0;
        proven_err_t err = trash_stat_dev(a, (proven_u8str_view_t){ .ptr = dir_abs.ptr, .size = up }, &d);
        if (!proven_is_ok(err)) return err;
        if (d != dev) break;
        best = up;
    }
    *top = (proven_u8str_view_t){ .ptr = dir_abs.ptr, .size = best };
    return PROVEN_OK;
}

/*
 * `name` in `in` as a trash of the caller's: a directory, not a link, owned by the caller with no
 * access for anyone else (our rule: the spec names no check for these). With `create` it is made
 * owner-only when missing and opened into `*out`; without, nothing is made, and a missing one
 * counts when the caller could make it.
 */
static proven_err_t trash_own_dir(proven_fs_dirh_t in, proven_u8str_view_t name, bool create, proven_fs_dirh_t *out) {
    if (create) {
        proven_err_t m = proven_fs_mkdir_owner_only_at(in, name);
        if (!proven_is_ok(m) && m != PROVEN_ERR_EXISTS) return PROVEN_ERR_UNSUPPORTED;
    }
    proven_fs_stat_t st;
    proven_err_t err = proven_fs_stat_at(in, name, &st);
    if (err == PROVEN_ERR_NOT_FOUND && !create)
        return proven_sys_fs_dirh_writable(FSI_DIRH_SYS(in)) ? PROVEN_OK : PROVEN_ERR_UNSUPPORTED;
    bool own = false;
    if (!proven_is_ok(err) || st.is_link || st.type != PROVEN_FS_TYPE_DIR ||
        !proven_is_ok(proven_fs_is_owner_only_at(in, name, &own)) || !own)
        return PROVEN_ERR_UNSUPPORTED;
    if (!create) return PROVEN_OK;
    proven_result_dirh_t d = proven_fs_dirh_open_at(in, name);   /* not followed */
    if (!proven_is_ok(d.err)) return PROVEN_ERR_UNSUPPORTED;
    proven_fs_stat_t ost;
    if (!proven_is_ok(proven_fs_dirh_stat(d.value, &ost)) || ost.dev != st.dev || ost.ino != st.ino) {
        proven_fs_dirh_close(d.value);   /* not the one checked */
        return PROVEN_ERR_UNSUPPORTED;
    }
    *out = d.value;
    return PROVEN_OK;
}

/*
 * The trash at the mount point `top` (device `dev`), spec "Trash directories at $topdir":
 * (1) `$topdir/.Trash/$uid` when `$topdir/.Trash` is a directory, not a link, with the sticky bit
 *     (failing that it is not used, and nothing is reported);
 * (2) else `$topdir/.Trash-$uid`.
 * Neither -> UNSUPPORTED. With `w` NULL nothing is made: only whether one could be used.
 */
static proven_err_t trash_at_top(proven_allocator_t a, proven_u8str_view_t top, unsigned long long dev, trash_where_t *w) {
    proven_byte_t uid[40], dotted[40];
    proven_size_t ul = 0, dl = 0;
    if (!trash_uid_name("", uid, &ul) || !trash_uid_name(".Trash-", dotted, &dl)) return PROVEN_ERR_UNSUPPORTED;
    const proven_u8str_view_t uidv = { .ptr = uid, .size = ul }, dottedv = { .ptr = dotted, .size = dl };
    proven_result_dirh_t t = proven_fs_dirh_open(a, top);
    if (!proven_is_ok(t.err)) return PROVEN_ERR_UNSUPPORTED;
    proven_fs_stat_t tst;
    if (!proven_is_ok(proven_fs_dirh_stat(t.value, &tst)) || tst.dev != dev) {
        proven_fs_dirh_close(t.value);
        return PROVEN_ERR_UNSUPPORTED;
    }
    const bool create = w != NULL;
    proven_fs_dirh_t got = {0};
    proven_err_t err = PROVEN_ERR_UNSUPPORTED;
    bool admin = false;
    proven_sys_fs_stat_t ss = {0};
    if (proven_sys_fs_stat_at(FSI_DIRH_SYS(t.value), ".Trash", &ss) == PROVEN_SYS_FS_STAT_OK &&
        ss.is_dir && !ss.is_link && (ss.mode & 01000u)) {
        proven_result_dirh_t s = proven_fs_dirh_open_at(t.value, PROVEN_LIT(".Trash"));
        if (proven_is_ok(s.err)) {
            proven_fs_stat_t sst;
            if (proven_is_ok(proven_fs_dirh_stat(s.value, &sst)) && sst.dev == ss.dev && sst.ino == ss.ino) {
                err = trash_own_dir(s.value, uidv, create, create ? &got : NULL);
                admin = proven_is_ok(err);
            }
            proven_fs_dirh_close(s.value);
        }
    }
    if (!admin) err = trash_own_dir(t.value, dottedv, create, create ? &got : NULL);
    proven_fs_dirh_close(t.value);
    if (!proven_is_ok(err) || !w) return err;

    w->dir = got;
    w->open = true;
    proven_result_u8str_t tc = proven_u8str_create(a, 0);
    err = tc.err;
    if (proven_is_ok(err)) {
        w->top = tc.value;
        err = proven_u8str_append_grow(a, &w->top, top);
    }
    if (proven_is_ok(err)) {
        if (admin) {
            proven_u8str_t mid = {0};
            err = proven_internal_ops_join(a, top, PROVEN_LIT(".Trash"), &mid);
            if (proven_is_ok(err)) err = proven_internal_ops_join(a, proven_u8str_as_view(&mid), uidv, &w->path);
            proven_u8str_destroy(a, &mid);
        } else {
            err = proven_internal_ops_join(a, top, dottedv, &w->path);
        }
    }
    return err;
}

/* The trash for an item in `parent`: the home trash when it is on the item's file system, else the
 * trash at the item's $topdir. No home -> UNSUPPORTED. With `w` NULL nothing is made. */
static proven_err_t trash_where(proven_allocator_t a, proven_fs_dirh_t parent, trash_where_t *w) {
    proven_u8str_t home = {0};
    proven_err_t err = trash_dir(a, &home);
    if (!proven_is_ok(err)) return err;
    proven_fs_stat_t pst;
    unsigned long long hdev = 0;
    err = proven_fs_dirh_stat(parent, &pst);
    if (proven_is_ok(err)) err = trash_dev(a, proven_u8str_as_view(&home), &hdev);
    if (proven_is_ok(err) && pst.dev == hdev) {
        if (w) {
            err = trash_home_open(a, proven_u8str_as_view(&home), &w->dir);
            if (proven_is_ok(err)) {
                w->open = true;
                w->path = home;
                return PROVEN_OK;
            }
        }
        proven_u8str_destroy(a, &home);
        return err;
    }
    proven_u8str_destroy(a, &home);
    if (!proven_is_ok(err)) return err;
    proven_result_u8str_t pd = proven_fs_dirh_final_name(a, parent);
    if (!proven_is_ok(pd.err)) return pd.err;
    proven_u8str_view_t top;
    err = trash_topdir(a, proven_u8str_as_view(&pd.value), pst.dev, &top);
    if (proven_is_ok(err)) err = trash_at_top(a, top, pst.dev, w);
    proven_u8str_destroy(a, &pd.value);
    return err;
}

static proven_err_t trash_has(proven_allocator_t a, proven_u8str_view_t path, bool *out) {
    *out = false;
    proven_u8str_view_t dir, name;
    proven_err_t err = proven_internal_ops_split(path, &dir, &name);
    if (!proven_is_ok(err)) return err;
    proven_result_dirh_t d = proven_fs_dirh_open(a, dir);
    if (!proven_is_ok(d.err)) return d.err;
    err = trash_where(a, d.value, NULL);
    proven_fs_dirh_close(d.value);
    if (err == PROVEN_ERR_UNSUPPORTED) return PROVEN_OK;
    if (proven_is_ok(err)) *out = true;
    return err;
}

/* --- directorysizes (spec 1.0 "Directory size cache"; D-106 T2-a) -------------------------------- */

static void trash_dec(proven_u8str_t *s, proven_allocator_t a, unsigned long long v, proven_err_t *err) {
    char tmp[24];
    int t = 0;
    do { tmp[t++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
    while (t && proven_is_ok(*err)) *err = proven_u8str_append_byte(a, s, (proven_byte_t)tmp[--t]);
}

static int trash_hex(proven_byte_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* A name of the cache, percent-decoded into `out`; false when it is not a valid one. */
static bool trash_undo_pct(proven_u8str_view_t in, proven_byte_t out[256], proven_size_t *len) {
    proven_size_t k = 0;
    for (proven_size_t i = 0; i < in.size; ++i) {
        proven_byte_t c = in.ptr[i];
        if (c == '%') {
            if (i + 2 >= in.size) return false;
            int h = trash_hex(in.ptr[i + 1]), l = trash_hex(in.ptr[i + 2]);
            if (h < 0 || l < 0) return false;
            c = (proven_byte_t)(h * 16 + l);
            i += 2;
        }
        if (c == '/' || c == 0 || k >= 255) return false;
        out[k++] = c;
    }
    *len = k;
    return k > 0;
}

/*
 * One line `size mtime name` for the directory `cand` just trashed: the size is the disk space it
 * uses (du -B1), the mtime the .trashinfo's. The old lines are kept for the directories still in
 * files/. The file is written whole under a new name and renamed over the old one. This is a
 * cache: a failure here leaves it as it was, and the item is in the trash all the same.
 */
static void trash_dirsizes(proven_allocator_t a, const trash_where_t *w, proven_fs_dirh_t files, proven_fs_dirh_t infos,
                           proven_u8str_view_t cand, proven_u8str_view_t iname) {
    static const char hx[] = "0123456789ABCDEF";
    proven_u8str_t fdir = {0}, item = {0}, cache = {0}, text = {0};
    proven_fs_usage_t use = {0};
    proven_fs_stat_t ist;
    proven_err_t err = proven_fs_stat_at(infos, iname, &ist);
    if (proven_is_ok(err)) err = proven_internal_ops_join(a, proven_u8str_as_view(&w->path), PROVEN_LIT("files"), &fdir);
    if (proven_is_ok(err)) err = proven_internal_ops_join(a, proven_u8str_as_view(&fdir), cand, &item);
    if (proven_is_ok(err)) {
        proven_fs_usage_opts_t uo = proven_fs_usage_opts_default();
        uo.flags |= PROVEN_FS_USAGE_STAY_ON_DEVICE;
        err = proven_fs_measure_usage(a, proven_u8str_as_view(&item), &uo, &use);
        if (proven_is_ok(err) && (use.timed_out || use.canceled)) err = PROVEN_ERR_LIMIT;
    }
    if (proven_is_ok(err)) err = proven_internal_ops_join(a, proven_u8str_as_view(&w->path), PROVEN_LIT("directorysizes"), &cache);
    if (proven_is_ok(err)) {
        proven_result_u8str_t r = proven_u8str_create(a, 0);
        err = r.err;
        if (proven_is_ok(err)) text = r.value;
    }
    if (proven_is_ok(err)) {
        proven_result_u8str_t old = proven_fs_read_all_u8str(a, proven_u8str_as_view(&cache));
        if (proven_is_ok(old.err)) {
            proven_u8str_view_t ov = proven_u8str_as_view(&old.value);
            proven_size_t at = 0;
            while (proven_is_ok(err) && at < ov.size) {
                proven_size_t end = at;
                while (end < ov.size && ov.ptr[end] != '\n') ++end;
                proven_u8str_view_t line = { .ptr = ov.ptr + at, .size = end - at };
                proven_size_t sp = 0, spaces = 0;
                for (proven_size_t i = 0; i < line.size && spaces < 2; ++i)
                    if (line.ptr[i] == ' ') { ++spaces; sp = i; }
                proven_byte_t dn[256];
                proven_size_t dl = 0;
                proven_fs_stat_t dst;
                if (spaces == 2 && trash_undo_pct((proven_u8str_view_t){ .ptr = line.ptr + sp + 1, .size = line.size - sp - 1 }, dn, &dl)) {
                    proven_u8str_view_t dv = { .ptr = dn, .size = dl };
                    bool same = dl == cand.size;
                    for (proven_size_t i = 0; same && i < dl; ++i) same = dn[i] == cand.ptr[i];
                    if (!same && proven_is_ok(proven_fs_stat_at(files, dv, &dst)) && dst.type == PROVEN_FS_TYPE_DIR) {
                        err = proven_u8str_append_grow(a, &text, line);
                        if (proven_is_ok(err)) err = proven_u8str_append_byte(a, &text, '\n');
                    }
                }
                at = end + 1;
            }
            proven_u8str_destroy(a, &old.value);
        } else if (old.err != PROVEN_ERR_NOT_FOUND) {
            err = old.err;
        }
    }
    if (proven_is_ok(err)) {
        trash_dec(&text, a, use.on_disk_bytes, &err);
        if (proven_is_ok(err)) err = proven_u8str_append_byte(a, &text, ' ');
        trash_dec(&text, a, ist.modified_at > 0 ? (unsigned long long)ist.modified_at : 0u, &err);
        if (proven_is_ok(err)) err = proven_u8str_append_byte(a, &text, ' ');
        for (proven_size_t i = 0; proven_is_ok(err) && i < cand.size; ++i) {
            proven_byte_t c = cand.ptr[i];
            if (url_plain(c) && c != '/') {
                err = proven_u8str_append_byte(a, &text, c);
            } else {
                proven_byte_t e[3] = { '%', (proven_byte_t)hx[c >> 4], (proven_byte_t)hx[c & 15] };
                err = proven_u8str_append_grow(a, &text, (proven_u8str_view_t){ .ptr = e, .size = 3 });
            }
        }
        if (proven_is_ok(err)) err = proven_u8str_append_byte(a, &text, '\n');
    }
    for (unsigned n = 1; proven_is_ok(err) && n <= 16u; ++n) {
        proven_byte_t tn[32] = "directorysizes.tmp.";
        proven_size_t tl = 19;
        if (n >= 10u) tn[tl++] = (proven_byte_t)('0' + n / 10u);
        tn[tl++] = (proven_byte_t)('0' + n % 10u);
        proven_u8str_view_t tv = { .ptr = tn, .size = tl };
        proven_result_file_t f = proven_fs_open_at(w->dir, tv,
            (proven_fs_mode_t)(PROVEN_FS_WRITE | PROVEN_FS_CREATE_NEW | PROVEN_FS_OWNER_ONLY));
        if (f.err == PROVEN_ERR_EXISTS || f.err == PROVEN_ERR_IS_LINK) continue;   /* another writer's */
        if (!proven_is_ok(f.err)) break;
        proven_u8str_view_t txv = proven_u8str_as_view(&text);
        proven_err_t werr = proven_fs_write_all(f.value, (proven_mem_view_t){ .ptr = txv.ptr, .size = txv.size });
        proven_err_t cerr = proven_fs_close(f.value);
        if (proven_is_ok(werr)) werr = cerr;
        if (proven_is_ok(werr)) werr = proven_fs_rename_at(w->dir, tv, w->dir, PROVEN_LIT("directorysizes"), true);
        if (!proven_is_ok(werr)) (void)proven_fs_remove_at(w->dir, tv, PROVEN_FS_TYPE_FILE);
        break;
    }
    proven_u8str_destroy(a, &text);
    proven_u8str_destroy(a, &cache);
    proven_u8str_destroy(a, &item);
    proven_u8str_destroy(a, &fdir);
}

/* `name` in the open directory `parent` into its trash. */
static proven_err_t trash_one_at(proven_allocator_t a, proven_fs_dirh_t parent, proven_u8str_view_t name,
                                 proven_u8str_t *trash_path) {
    trash_where_t w = {0};
    proven_u8str_t abs = {0}, info = {0};
    proven_err_t err = trash_where(a, parent, &w);
    if (!proven_is_ok(err)) { trash_where_free(a, &w); return err; }

    proven_fs_dirh_t files = {0}, infos = {0};
    bool hf = false, hi = false;
    { err = trash_subdir(a, w.dir, PROVEN_LIT("files"), &files); hf = proven_is_ok(err); }
    if (proven_is_ok(err)) { err = trash_subdir(a, w.dir, PROVEN_LIT("info"), &infos); hi = proven_is_ok(err); }
    proven_fs_stat_t pst, fst, ist;
    if (proven_is_ok(err)) err = proven_fs_stat_at(parent, name, &ist);   /* there, and not followed */
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(parent, &pst);
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(files, &fst);
    if (proven_is_ok(err) && pst.dev != fst.dev) err = PROVEN_ERR_UNSUPPORTED;
    if (proven_is_ok(err)) {
        proven_result_u8str_t pd = proven_fs_dirh_final_name(a, parent);
        err = pd.err;
        if (proven_is_ok(err)) {
            err = proven_internal_ops_join(a, proven_u8str_as_view(&pd.value), name, &abs);
            proven_u8str_destroy(a, &pd.value);
        }
    }
    if (proven_is_ok(err)) {
        /* Path=: absolute in the home trash; at a $topdir, relative to it (spec: no "..") */
        proven_u8str_view_t pv = proven_u8str_as_view(&abs), tv = proven_u8str_as_view(&w.top);
        if (tv.size > 0) {
            bool under = pv.size > tv.size;
            for (proven_size_t i = 0; under && i < tv.size; ++i) under = pv.ptr[i] == tv.ptr[i];
            proven_size_t skip = tv.size == 1 ? 1u : tv.size + 1u;
            if (under && (tv.size == 1 || pv.ptr[tv.size] == '/') && pv.size > skip)
                pv = (proven_u8str_view_t){ .ptr = pv.ptr + skip, .size = pv.size - skip };
        }
        err = trash_info_text(a, pv, &info);
    }

    bool done = false;
    proven_byte_t cand[256];
    proven_byte_t iname[256 + TRASH_INFO_EXT_LEN];
    proven_size_t cl = 0;
    for (unsigned n = 1; proven_is_ok(err) && !done && n <= TRASH_TRIES; ++n) {
        cl = trash_candidate(name, n, cand);
        for (proven_size_t i = 0; i < cl; ++i) iname[i] = cand[i];
        for (proven_size_t i = 0; i < TRASH_INFO_EXT_LEN; ++i) iname[cl + i] = (proven_byte_t)TRASH_INFO_EXT[i];
        proven_u8str_view_t iv = { .ptr = iname, .size = cl + TRASH_INFO_EXT_LEN };
        proven_u8str_view_t cv = { .ptr = cand, .size = cl };
        proven_result_file_t f = proven_fs_open_at(infos, iv,
            (proven_fs_mode_t)(PROVEN_FS_WRITE | PROVEN_FS_CREATE_NEW | PROVEN_FS_OWNER_ONLY));
        if (f.err == PROVEN_ERR_EXISTS || f.err == PROVEN_ERR_IS_LINK) continue;   /* reserved by someone */
        if (!proven_is_ok(f.err)) { err = f.err; break; }
        proven_err_t werr = proven_fs_write_all(f.value, (proven_mem_view_t){ .ptr = proven_u8str_as_view(&info).ptr, .size = proven_u8str_as_view(&info).size });
        proven_err_t cerr = proven_fs_close(f.value);
        if (proven_is_ok(werr)) werr = cerr;
        if (!proven_is_ok(werr)) { (void)proven_fs_remove_at(infos, iv, PROVEN_FS_TYPE_FILE); err = werr; break; }
        proven_fs_stat_t stale;
        if (proven_is_ok(proven_fs_stat_at(files, cv, &stale))) {   /* an item with no info: leave it */
            (void)proven_fs_remove_at(infos, iv, PROVEN_FS_TYPE_FILE);
            continue;
        }
        proven_err_t rerr = proven_fs_rename_at(parent, name, files, cv, false);
        if (proven_is_ok(rerr)) {
            done = true;
            if (ist.type == PROVEN_FS_TYPE_DIR && !ist.is_link) trash_dirsizes(a, &w, files, infos, cv, iv);
            break;
        }
        (void)proven_fs_remove_at(infos, iv, PROVEN_FS_TYPE_FILE);
        if (rerr == PROVEN_ERR_EXISTS) continue;
        err = rerr;
    }
    if (proven_is_ok(err) && !done) err = PROVEN_ERR_LIMIT;
    if (proven_is_ok(err) && trash_path) {
        proven_u8str_t fdir = {0};
        err = proven_internal_ops_join(a, proven_u8str_as_view(&w.path), PROVEN_LIT("files"), &fdir);
        if (proven_is_ok(err)) err = proven_internal_ops_join(a, proven_u8str_as_view(&fdir), (proven_u8str_view_t){ .ptr = cand, .size = cl }, trash_path);
        proven_u8str_destroy(a, &fdir);
        if (!proven_is_ok(err)) err = PROVEN_OK;   /* the item is in the trash; only its receipt path is missing */
    }
    if (hf) proven_fs_dirh_close(files);
    if (hi) proven_fs_dirh_close(infos);
    trash_where_free(a, &w);
    proven_u8str_destroy(a, &info);
    proven_u8str_destroy(a, &abs);
    return err;
}

static proven_err_t trash_one(proven_allocator_t a, proven_u8str_view_t path, proven_u8str_t *trash_path) {
    proven_u8str_view_t dir, name;
    proven_err_t err = proven_internal_ops_split(path, &dir, &name);
    if (!proven_is_ok(err)) return err;
    proven_result_dirh_t d = proven_fs_dirh_open(a, dir);
    if (!proven_is_ok(d.err)) return d.err;
    err = trash_one_at(a, d.value, name, trash_path);
    proven_fs_dirh_close(d.value);
    return err;
}

static void trash_each_sys(proven_allocator_t a, const proven_u8str_view_t *paths, proven_size_t count, proven_err_t *errs,
                           proven_u8str_t *left) {
    (void)left;
    for (proven_size_t i = 0; i < count; ++i) errs[i] = trash_one(a, paths[i], NULL);
}

#endif

proven_err_t proven_fs_has_trash(proven_allocator_t scratch, proven_u8str_view_t path, bool *out) {
    if (!out || !proven_alloc_is_valid(scratch)) return PROVEN_ERR_INVALID_ARG;
    *out = false;
    proven_u8str_view_t dir, name;
    proven_err_t err = proven_internal_ops_split(path, &dir, &name);
    if (!proven_is_ok(err)) return err;
    return trash_has(scratch, path, out);
}

proven_err_t proven_fs_trash(proven_allocator_t alloc, proven_u8str_view_t path, const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    proven_u8str_t where = {0};
    proven_err_t err = trash_one(alloc, path, o->out_rec ? &where : NULL);
    if (o->out_rec) {
        proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_TRASH, .err = err, .src_path = path };
        rec.backup_or_trash_path = proven_u8str_as_view(&where);
        rec.items_affected = proven_is_ok(err) ? 1u : 0u;
        rec.reversible = proven_is_ok(err) && rec.backup_or_trash_path.size > 0;
        rec.inverse_op = rec.reversible ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_NONE;
        proven_internal_ops_emit(o, &rec);
    }
    proven_u8str_destroy(alloc, &where);
    return err;
}

proven_err_t proven_fs_trash_many(proven_allocator_t alloc, const proven_u8str_view_t *paths, proven_size_t count,
                                  const proven_fs_op_opts_t *opts, proven_size_t *out_done) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (out_done) *out_done = 0;
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc) || (count > 0 && !paths))
        return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = PROVEN_OK;
    proven_size_t done = 0;
    for (; done < count; ++done) {
        err = trash_one(alloc, paths[done], NULL);
        if (!proven_is_ok(err)) break;
    }
    if (out_done) *out_done = done;
    if (o->out_rec) {
        proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_TRASH, .err = err, .items_affected = done };
        if (!proven_is_ok(err) && done < count) rec.src_path = paths[done];
        proven_internal_ops_emit(o, &rec);
    }
    return err;
}

proven_err_t proven_fs_trash_each(proven_allocator_t alloc, const proven_u8str_view_t *paths, proven_size_t count,
                                  const proven_fs_op_opts_t *opts, proven_err_t *errs, proven_size_t *out_done) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (out_done) *out_done = 0;
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc) || (count > 0 && (!paths || !errs)))
        return PROVEN_ERR_INVALID_ARG;
    proven_u8str_t left = {0};
    trash_each_sys(alloc, paths, count, errs, &left);
    proven_err_t first = PROVEN_OK;
    proven_size_t done = 0, first_at = 0;
    for (proven_size_t i = 0; i < count; ++i) {
        if (proven_is_ok(errs[i])) ++done;
        else if (proven_is_ok(first)) { first = errs[i]; first_at = i; }
    }
    if (out_done) *out_done = done;
    if (o->out_rec) {
        proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_TRASH, .err = first, .items_affected = done };
        if (!proven_is_ok(first)) rec.src_path = paths[first_at];
        rec.backup_or_trash_path = proven_u8str_as_view(&left);
        proven_internal_ops_emit(o, &rec);
    }
    proven_u8str_destroy(alloc, &left);
    return first;
}

proven_err_t proven_fs_scope_trash(proven_allocator_t alloc, const proven_fs_scope_t *scope, proven_u8str_view_t rel,
                                   const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny) {
    if (deny) *deny = (proven_fs_deny_reason_t){ .kind = PROVEN_FS_DENY_NONE, .err = PROVEN_OK };
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) {
        if (deny) deny->err = PROVEN_ERR_INVALID_ARG;
        return PROVEN_ERR_INVALID_ARG;
    }
    proven_fs_dirh_t parent = {0};
    proven_byte_t leaf[PROVEN_FS_NAME_MAX + 1];
    proven_size_t len = 0;
    proven_u8str_t where = {0};
    proven_err_t err = proven_internal_scope_parent(scope, rel, PROVEN_FS_ALLOW_DELETE, &parent, leaf, &len, deny);
    if (proven_is_ok(err)) {
        proven_u8str_view_t name = { .ptr = leaf, .size = len };
        proven_fs_stat_t st;
        err = proven_fs_stat_at(parent, name, &st);   /* there, not followed */
#if defined(_WIN32) || defined(_WIN64)
        /* The shell takes a path: the on-disk name of the opened parent and the last name. */
        proven_u8str_t full = {0};
        if (proven_is_ok(err)) {
            proven_result_u8str_t dp = proven_fs_dirh_final_name(alloc, parent);
            err = dp.err;
            if (proven_is_ok(err)) {
                err = proven_internal_ops_join(alloc, proven_u8str_as_view(&dp.value), name, &full);
                proven_u8str_destroy(alloc, &dp.value);
            }
        }
        if (proven_is_ok(err)) err = trash_one_ex(alloc, proven_u8str_as_view(&full), false, NULL);
        proven_u8str_destroy(alloc, &full);
#else
        if (proven_is_ok(err)) err = trash_one_at(alloc, parent, name, o->out_rec ? &where : NULL);
#endif
        proven_fs_dirh_close(parent);
    }
    if (deny && !proven_is_ok(err) && proven_is_ok(deny->err)) deny->err = err;
    if (o->out_rec) {
        proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_TRASH, .err = err, .src_path = rel };
        rec.backup_or_trash_path = proven_u8str_as_view(&where);
        rec.items_affected = proven_is_ok(err) ? 1u : 0u;
        rec.reversible = proven_is_ok(err) && rec.backup_or_trash_path.size > 0;
        rec.inverse_op = rec.reversible ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_NONE;
        proven_internal_ops_emit(o, &rec);
    }
    proven_u8str_destroy(alloc, &where);
    return err;
}
