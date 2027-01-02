/* SPDX-License-Identifier: MIT */
/*
 * proven/fs_ops.h (RFC-0078 phase 4): copy, copy a tree, move, replace keeping a backup, remove a
 * tree, free names, and the operation receipt. The trash is in fs_trash.c (D-101 Q5-a).
 *
 * Built on the directory-handle calls of fs.h: a tree is walked by handles with links reported and
 * never followed, names are created with CREATE_NEW or a no-replace rename, and a file is written
 * under a staging name and renamed into place only when it is complete.
 */
#include "fs_ops_internal.h"
#include "fs_scope_internal.h"
#include "proven/path.h"
#include "proven/random.h"
#include "proven/time.h"
#include "proven/utf.h"
#include <stdatomic.h>

#define OPS_CHUNK ((proven_size_t)1u << 20)       /* copy_file_range step and progress interval */
#define OPS_BUF ((proven_size_t)64u * 1024u)       /* user-space copy buffer */
#define OPS_DEPTH_LIMIT ((proven_size_t)256)       /* PROVEN_FS_WALK_DEPTH_LIMIT */
#define OPS_FREE_MAX 9999u
#define OPS_TMP_SUFFIX 19u                         /* ".pvtmp" + 13 */
#define OPS_STAGE_TRIES 16

static const proven_fs_op_opts_t ops_default_opts;

/* ------------------------------------------------------------------------------------------ */
/* shared helpers                                                                              */
/* ------------------------------------------------------------------------------------------ */

const proven_fs_op_opts_t *proven_internal_ops_opts(const proven_fs_op_opts_t *opts) {
    return opts ? opts : &ops_default_opts;
}

proven_err_t proven_internal_ops_check(const proven_fs_op_opts_t *o) {
    if (o->out_rec && !proven_alloc_is_valid(o->rec_alloc)) return PROVEN_ERR_INVALID_ARG;
    if ((unsigned)o->clash > (unsigned)PROVEN_FS_CLASH_RENAME_FREE) return PROVEN_ERR_INVALID_ARG;
    if ((unsigned)o->links > (unsigned)PROVEN_FS_LINKS_COPY_OR_SKIP) return PROVEN_ERR_INVALID_ARG;
    if (o->flags & ~0x1Fu) return PROVEN_ERR_INVALID_ARG;
    return PROVEN_OK;
}

static bool ops_is_sep(proven_byte_t c) {
    return proven_path_is_sep(c, PROVEN_PATH_STYLE_HOST);
}

proven_err_t proven_internal_ops_split(proven_u8str_view_t path, proven_u8str_view_t *dir, proven_u8str_view_t *name) {
    if (!path.ptr || path.size == 0) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < path.size; ++i) if (path.ptr[i] == 0) return PROVEN_ERR_INVALID_ARG;
    proven_size_t end = path.size;
    while (end > 0 && ops_is_sep(path.ptr[end - 1])) --end;
    proven_size_t start = end;
    while (start > 0 && !ops_is_sep(path.ptr[start - 1])) --start;
    proven_u8str_view_t nm = { .ptr = path.ptr + start, .size = end - start };
#if defined(_WIN32) || defined(_WIN64)
    /* "C:name" is a name relative to the drive's directory; "C:" alone has no name. */
    if (start == 0 && nm.size >= 2 && nm.ptr[1] == ':') {
        nm.ptr += 2; nm.size -= 2; start = 2;
        if (nm.size == 0) return PROVEN_ERR_INVALID_ARG;
        *dir = (proven_u8str_view_t){ .ptr = path.ptr, .size = 2 };
        *name = nm;
        return PROVEN_OK;
    }
#endif
    if (nm.size == 0) return PROVEN_ERR_INVALID_ARG;
    if ((nm.size == 1 && nm.ptr[0] == '.') || (nm.size == 2 && nm.ptr[0] == '.' && nm.ptr[1] == '.'))
        return PROVEN_ERR_INVALID_ARG;
    proven_size_t dend = start;
    while (dend > 0 && ops_is_sep(path.ptr[dend - 1])) --dend;
    if (start == 0) {
        *dir = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)".", .size = 1 };
    } else if (dend == 0) {
        *dir = (proven_u8str_view_t){ .ptr = path.ptr, .size = 1 };   /* "/name" */
    } else {
#if defined(_WIN32) || defined(_WIN64)
        if (dend == 2 && path.ptr[1] == ':') dend = 3;                /* "C:\name": the drive's root */
#endif
        *dir = (proven_u8str_view_t){ .ptr = path.ptr, .size = dend };
    }
    *name = nm;
    return PROVEN_OK;
}

proven_err_t proven_internal_ops_join(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t name,
                                      proven_u8str_t *out) {
    proven_result_u8str_t r = proven_u8str_create(alloc, 0);
    if (!proven_is_ok(r.err)) return r.err;
    proven_err_t err = PROVEN_OK;
    bool dot = dir.size == 1 && dir.ptr[0] == '.';
    if (!dot && dir.size > 0) {
        err = proven_u8str_append_grow(alloc, &r.value, dir);
        if (proven_is_ok(err) && !ops_is_sep(dir.ptr[dir.size - 1])
#if defined(_WIN32) || defined(_WIN64)
            && !(dir.size == 2 && dir.ptr[1] == ':')
#endif
        ) {
            err = proven_u8str_append_byte(alloc, &r.value, (proven_u8)FSI_PATH_SEP);
        }
    }
    if (proven_is_ok(err)) err = proven_u8str_append_grow(alloc, &r.value, name);
    if (!proven_is_ok(err)) { proven_u8str_destroy(alloc, &r.value); return err; }
    *out = r.value;
    return PROVEN_OK;
}

static bool ops_same_stat(const proven_fs_stat_t *a, const proven_fs_stat_t *b) {
    return a->dev == b->dev && a->ino == b->ino && (a->ino != 0 || a->dev != 0);
}

/* A file the caller marked as not to be written: owner-write clear, or read-only on Windows. */
static bool ops_readonly(const proven_fs_stat_t *st) {
    if (st->is_link) return false;
    if ((st->attrs_supported & PROVEN_FS_ATTR_READONLY) && (st->attrs & PROVEN_FS_ATTR_READONLY)) return true;
    return (st->perms & 0200u) == 0u;
}

/* Lift that mark from `name` in `dir`, so it can be replaced or removed. */
static proven_err_t ops_make_writable(proven_fs_dirh_t dir, proven_u8str_view_t name, const proven_fs_stat_t *st) {
#if defined(_WIN32) || defined(_WIN64)
    (void)st;
    return proven_fs_set_attrs_at(dir, name, PROVEN_FS_ATTR_READONLY, 0u);
#else
    proven_u32 add = st->type == PROVEN_FS_TYPE_DIR ? 0700u : 0200u;
    return proven_fs_chmod_at(dir, name, (proven_fs_perms_t)((proven_u32)st->perms | add));
#endif
}

static proven_err_t ops_stat_at(proven_fs_dirh_t dir, proven_u8str_view_t name, proven_fs_stat_t *st, bool *exists) {
    *st = (proven_fs_stat_t){0};
    proven_err_t err = proven_fs_stat_at(dir, name, st);
    if (err == PROVEN_ERR_NOT_FOUND) { *exists = false; return PROVEN_OK; }
    *exists = proven_is_ok(err);
    return err;
}

/* ------------------------------------------------------------------------------------------ */
/* endpoints: a parent directory handle and a last name, from a path or from a scope           */
/* ------------------------------------------------------------------------------------------ */

typedef struct {
    proven_fs_dirh_t          dir;
    bool                      open;
    proven_u8str_view_t       name;      /* into `buf` (a scope) or the caller's path */
    proven_byte_t             buf[PROVEN_FS_NAME_MAX + 1];
    proven_u8str_view_t       shown;     /* the path or scope-relative path as given: the receipt's */
    proven_u8str_view_t       dir_path;  /* a path's directory part, for joins; empty for a scope */
    const proven_fs_scope_t  *scope;     /* NULL for a path */
} ops_ep_t;

static proven_err_t ops_ep_path(proven_allocator_t a, proven_u8str_view_t path, ops_ep_t *ep) {
    ep->open = false;
    ep->scope = NULL;
    ep->shown = path;
    ep->name = ep->dir_path = (proven_u8str_view_t){0};
    proven_u8str_view_t dir;
    proven_err_t err = proven_internal_ops_split(path, &dir, &ep->name);
    if (!proven_is_ok(err)) return err;
    if (ep->name.size > PROVEN_FS_NAME_MAX) return PROVEN_ERR_INVALID_ARG;
    ep->dir_path = dir;
    proven_result_dirh_t d = proven_fs_dirh_open(a, dir);
    if (!proven_is_ok(d.err)) return d.err;
    ep->dir = d.value;
    ep->open = true;
    return PROVEN_OK;
}

static proven_err_t ops_ep_scope(const proven_fs_scope_t *scope, proven_u8str_view_t rel, proven_u32 caps,
                                 ops_ep_t *ep, proven_fs_deny_reason_t *deny) {
    ep->open = false;
    ep->scope = scope;
    ep->shown = rel;
    ep->name = ep->dir_path = (proven_u8str_view_t){0};
    proven_size_t len = 0;
    proven_err_t err = proven_internal_scope_parent(scope, rel, caps, &ep->dir, ep->buf, &len, deny);
    if (!proven_is_ok(err)) return err;
    ep->open = true;
    ep->name = (proven_u8str_view_t){ .ptr = ep->buf, .size = len };
    return PROVEN_OK;
}

static void ops_ep_close(ops_ep_t *ep) {
    if (ep->open) proven_fs_dirh_close(ep->dir);
    ep->open = false;
}

static proven_u32 ops_ep_rules(const ops_ep_t *ep) {
    return ep->scope ? ep->scope->policy.rules : 0u;
}

/* The capabilities `caps` on the endpoint's scope; a path has them all. */
static proven_err_t ops_ep_caps(const ops_ep_t *ep, proven_u32 caps, proven_fs_deny_reason_t *deny) {
    return ep->scope ? proven_internal_scope_caps(ep->scope, caps, deny) : PROVEN_OK;
}

static void ops_deny_clear(proven_fs_deny_reason_t *deny) {
    if (deny) *deny = (proven_fs_deny_reason_t){ .kind = PROVEN_FS_DENY_NONE, .err = PROVEN_OK };
}

/* A refusal not already explained: the deny carries the error. */
static proven_err_t ops_deny_err(proven_fs_deny_reason_t *deny, proven_err_t err) {
    if (deny && !proven_is_ok(err) && proven_is_ok(deny->err)) deny->err = err;
    return err;
}

/* ------------------------------------------------------------------------------------------ */
/* the receipt                                                                                 */
/* ------------------------------------------------------------------------------------------ */

void proven_internal_ops_emit(const proven_fs_op_opts_t *o, const proven_fs_op_record_t *r) {
    if (!o->out_rec) return;
    proven_fs_op_record_t out = *r;
    out.storage = NULL;
    out.src_path = out.dst_path = out.backup_or_trash_path = (proven_u8str_view_t){0};
    out.timestamp_ns = (proven_i64)proven_time_now();
    proven_size_t total = 0;
    bool ok = !PROVEN_CKD_ADD(&total, r->src_path.size, r->dst_path.size) &&
              !PROVEN_CKD_ADD(&total, total, r->backup_or_trash_path.size);
    if (ok && total > 0) {
        proven_result_mem_mut_t m = o->rec_alloc.alloc_fn(o->rec_alloc.ctx, total, 1u);
        if (proven_is_ok(m.err)) {
            proven_byte_t *p = m.value.ptr;
            const proven_u8str_view_t *src[3] = { &r->src_path, &r->dst_path, &r->backup_or_trash_path };
            proven_u8str_view_t *dst[3] = { &out.src_path, &out.dst_path, &out.backup_or_trash_path };
            for (int k = 0; k < 3; ++k) {
                for (proven_size_t i = 0; i < src[k]->size; ++i) p[i] = src[k]->ptr[i];
                *dst[k] = (proven_u8str_view_t){ .ptr = src[k]->size ? p : NULL, .size = src[k]->size };
                p += src[k]->size;
            }
            out.storage = m.value.ptr;
        } else {
            out.reversible = false;   /* no path for the inverse to act on */
            out.inverse_op = PROVEN_FS_OP_NONE;
        }
    }
    *o->out_rec = out;
}

void proven_fs_op_record_release(proven_allocator_t alloc, proven_fs_op_record_t *rec) {
    if (!rec) return;
    if (rec->storage && proven_alloc_is_valid(alloc)) alloc.free_fn(alloc.ctx, rec->storage);
    *rec = (proven_fs_op_record_t){0};
}

const char *proven_fs_op_kind_name(proven_fs_op_kind_t kind) {
    switch (kind) {
        case PROVEN_FS_OP_NONE:            return "none";
        case PROVEN_FS_OP_MKDIR:           return "mkdir";
        case PROVEN_FS_OP_COPY_FILE:       return "copy_file";
        case PROVEN_FS_OP_COPY_TREE:       return "copy_tree";
        case PROVEN_FS_OP_MOVE:            return "move";
        case PROVEN_FS_OP_RENAME:          return "rename";
        case PROVEN_FS_OP_REPLACE_KEEPING: return "replace_keeping";
        case PROVEN_FS_OP_REMOVE_TREE:     return "remove_tree";
        case PROVEN_FS_OP_TRASH:           return "trash";
        case PROVEN_FS_OP_CHMOD:           return "chmod";
        case PROVEN_FS_OP_SET_ATTRS:       return "set_attrs";
        default:                           return "unknown";
    }
}

/* A writer that counts what it could not store, so one pass gives the length needed. */
typedef struct {
    proven_byte_t *out;
    proven_size_t  cap;
    proven_size_t  len;
} ops_w_t;

static void w_byte(ops_w_t *w, proven_byte_t b) {
    if (w->out && w->len < w->cap) w->out[w->len] = b;
    w->len++;
}

static void w_str(ops_w_t *w, const char *s) {
    while (*s) w_byte(w, (proven_byte_t)*s++);
}

static void w_u64(ops_w_t *w, proven_u64 v, unsigned base) {
    char tmp[24];
    int n = 0;
    do { unsigned d = (unsigned)(v % base); tmp[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
    while (n) w_byte(w, (proven_byte_t)tmp[--n]);
}

static void w_hex2(ops_w_t *w, proven_byte_t b) {
    static const char hx[] = "0123456789abcdef";
    w_byte(w, (proven_byte_t)hx[b >> 4]);
    w_byte(w, (proven_byte_t)hx[b & 15]);
}

static void w_quoted(ops_w_t *w, proven_u8str_view_t s) {
    w_byte(w, '"');
    proven_size_t pos = 0;
    while (pos < s.size) {
        proven_utf8_char_t c = proven_utf8_decode_next(s, pos);
        if (c.err != PROVEN_OK || c.len == 0) {
            proven_size_t n = c.len ? c.len : 1;
            for (proven_size_t i = 0; i < n && pos + i < s.size; ++i) { w_str(w, "\\x"); w_hex2(w, s.ptr[pos + i]); }
            pos += n;
            continue;
        }
        if (c.len == 1) {
            proven_byte_t b = s.ptr[pos];
            if (b == '"' || b == '\\') { w_byte(w, '\\'); w_byte(w, b); }
            else if (b == '\t') w_str(w, "\\t");
            else if (b == '\n') w_str(w, "\\n");
            else if (b == '\r') w_str(w, "\\r");
            else if (b < 0x20 || b == 0x7F) { w_str(w, "\\x"); w_hex2(w, b); }
            else w_byte(w, b);
        } else {
            for (proven_size_t i = 0; i < c.len; ++i) w_byte(w, s.ptr[pos + i]);
        }
        pos += c.len;
    }
    w_byte(w, '"');
}

static void w_id(ops_w_t *w, proven_fs_obj_id_t id) {
    w_u64(w, id.volume_id, 16); w_byte(w, ':');
    w_u64(w, id.file_id_hi, 16); w_byte(w, ':');
    w_u64(w, id.file_id_lo, 16);
}

proven_err_t proven_fs_op_record_format(const proven_fs_op_record_t *rec, proven_byte_t *out, proven_size_t cap,
                                        proven_size_t *len) {
    if (!rec || !len || (cap > 0 && !out)) return PROVEN_ERR_INVALID_ARG;
    ops_w_t w = { .out = out, .cap = cap, .len = 0 };
    proven_byte_t ts[48];
    proven_size_t tsl = 0;
    if (proven_is_ok(proven_time_rfc3339_format((proven_time_t)rec->timestamp_ns, 0, 9, ts, sizeof ts, &tsl))) {
        for (proven_size_t i = 0; i < tsl; ++i) w_byte(&w, ts[i]);
    } else {
        w_str(&w, "-");
    }
    w_str(&w, " op="); w_str(&w, proven_fs_op_kind_name(rec->op));
    w_str(&w, " result="); w_str(&w, rec->err == PROVEN_OK ? "PROVEN_OK" : proven_err_name(rec->err));
    w_str(&w, " reversible="); w_byte(&w, rec->reversible ? '1' : '0');
    w_str(&w, " inverse="); w_str(&w, proven_fs_op_kind_name(rec->inverse_op));
    w_str(&w, " cross_volume="); w_byte(&w, rec->cross_volume ? '1' : '0');
    w_str(&w, " src="); w_quoted(&w, rec->src_path);
    w_str(&w, " dst="); w_quoted(&w, rec->dst_path);
    w_str(&w, " backup="); w_quoted(&w, rec->backup_or_trash_path);
    w_str(&w, " src_id="); w_id(&w, rec->src_id);
    w_str(&w, " dst_id="); w_id(&w, rec->dst_id);
    w_str(&w, " bytes="); w_u64(&w, rec->bytes_transferred, 10);
    w_str(&w, " items="); w_u64(&w, (proven_u64)rec->items_affected, 10);
    w_str(&w, " skipped="); w_u64(&w, (proven_u64)rec->items_skipped, 10);
    w_str(&w, " prev_perms="); w_byte(&w, '0'); w_u64(&w, (proven_u64)rec->prev_perms, 8);
    w_str(&w, " prev_attrs=0x"); w_u64(&w, (proven_u64)rec->prev_attrs, 16);
    if (rec->links_left_out) { w_str(&w, " links_left_out="); w_u64(&w, (proven_u64)rec->links_left_out, 10); }
    *len = w.len;
    return w.len <= cap ? PROVEN_OK : PROVEN_ERR_OUT_OF_BOUNDS;
}

proven_err_t proven_fs_op_record_append_log(proven_allocator_t alloc, proven_u8str_t *log,
                                            const proven_fs_op_record_t *rec) {
    if (!proven_alloc_is_valid(alloc) || !log || !rec) return PROVEN_ERR_INVALID_ARG;
    proven_size_t need = 0;
    proven_err_t err = proven_fs_op_record_format(rec, NULL, 0, &need);
    if (err != PROVEN_OK && err != PROVEN_ERR_OUT_OF_BOUNDS) return err;
    proven_size_t cap;
    if (PROVEN_CKD_ADD(&cap, need, 1u)) return PROVEN_ERR_OVERFLOW;
    proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, cap, 1u);
    if (!proven_is_ok(m.err)) return m.err;
    proven_size_t got = 0;
    err = proven_fs_op_record_format(rec, m.value.ptr, need, &got);
    if (proven_is_ok(err)) {
        m.value.ptr[got] = '\n';
        err = proven_u8str_append_grow(alloc, log, (proven_u8str_view_t){ .ptr = m.value.ptr, .size = got + 1 });
    }
    alloc.free_fn(alloc.ctx, m.value.ptr);
    return err;
}

/* ------------------------------------------------------------------------------------------ */
/* free names                                                                                  */
/* ------------------------------------------------------------------------------------------ */

/* `<stem> (n)<ext>` into out (n == 1: `name` itself). The extension starts at the last '.' that is
 * not the first byte; the stem is shortened on a UTF-8 boundary so the result fits NAME_MAX. */
static proven_err_t ops_name_variant(proven_u8str_view_t name, unsigned n, proven_byte_t *out, proven_size_t cap,
                                     proven_size_t *len) {
    if (n <= 1) {
        if (name.size > cap) return PROVEN_ERR_LIMIT;
        for (proven_size_t i = 0; i < name.size; ++i) out[i] = name.ptr[i];
        *len = name.size;
        return PROVEN_OK;
    }
    proven_size_t dot = name.size;
    for (proven_size_t i = name.size; i > 1; --i) {
        if (name.ptr[i - 1] == '.') { dot = i - 1; break; }
    }
    char suf[16];
    int sl = 0;
    {
        char tmp[8]; int t = 0; unsigned v = n;
        do { tmp[t++] = (char)('0' + v % 10u); v /= 10u; } while (v);
        suf[sl++] = ' '; suf[sl++] = '(';
        while (t) suf[sl++] = tmp[--t];
        suf[sl++] = ')';
    }
    proven_size_t ext = name.size - dot;
    proven_size_t limit = PROVEN_PATH_NAME_MAX < cap ? PROVEN_PATH_NAME_MAX : cap;
    if (ext + (proven_size_t)sl >= limit) return PROVEN_ERR_LIMIT;
    proven_size_t stem = dot;
    if (stem + (proven_size_t)sl + ext > limit) {
        stem = limit - (proven_size_t)sl - ext;
        while (stem > 0 && (name.ptr[stem] & 0xC0u) == 0x80u) --stem;   /* not inside a character */
    }
    if (stem == 0) return PROVEN_ERR_LIMIT;
    proven_size_t k = 0;
    for (proven_size_t i = 0; i < stem; ++i) out[k++] = name.ptr[i];
    for (int i = 0; i < sl; ++i) out[k++] = (proven_byte_t)suf[i];
    for (proven_size_t i = 0; i < ext; ++i) out[k++] = name.ptr[dot + i];
    *len = k;
    return PROVEN_OK;
}

/* The first free variant of `name` in `dir` from number `*n` on; `*n` is left at the one used. */
static proven_err_t ops_free_name_at(proven_fs_dirh_t dir, proven_u8str_view_t name, unsigned *n,
                                     proven_byte_t *out, proven_size_t cap, proven_size_t *len) {
    for (; *n <= OPS_FREE_MAX; ++*n) {
        proven_err_t err = ops_name_variant(name, *n, out, cap, len);
        if (!proven_is_ok(err)) return err;
        proven_fs_stat_t st;
        bool exists = false;
        err = ops_stat_at(dir, (proven_u8str_view_t){ .ptr = out, .size = *len }, &st, &exists);
        if (!proven_is_ok(err)) return err;
        if (!exists) return PROVEN_OK;
    }
    return PROVEN_ERR_LIMIT;
}

proven_result_u8str_t proven_fs_free_name(proven_allocator_t alloc, proven_u8str_view_t dir, proven_u8str_view_t name) {
    proven_result_u8str_t res = { .err = PROVEN_ERR_INVALID_ARG };
    if (!proven_alloc_is_valid(alloc) || !dir.ptr || dir.size == 0) return res;
    if (!proven_path_name_ok(name, PROVEN_PATH_STYLE_HOST)) return res;
    proven_result_dirh_t d = proven_fs_dirh_open(alloc, dir);
    if (!proven_is_ok(d.err)) { res.err = d.err; return res; }
    proven_byte_t buf[PROVEN_PATH_NAME_MAX + 1];
    proven_size_t len = 0;
    unsigned n = 1;
    res.err = ops_free_name_at(d.value, name, &n, buf, sizeof buf, &len);
    proven_fs_dirh_close(d.value);
    if (proven_is_ok(res.err)) res = proven_u8str_create_from_view(alloc, (proven_u8str_view_t){ .ptr = buf, .size = len });
    return res;
}

proven_result_u8str_t proven_fs_scope_free_name(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                                proven_u8str_view_t dir_rel, proven_u8str_view_t name,
                                                proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    proven_result_u8str_t res = { .err = PROVEN_ERR_INVALID_ARG };
    if (!proven_alloc_is_valid(alloc) || !proven_path_name_ok(name, PROVEN_PATH_STYLE_HOST)) {
        (void)ops_deny_err(deny, res.err);
        return res;
    }
    res.err = proven_internal_scope_caps(scope, PROVEN_FS_ALLOW_READ, deny);
    if (!proven_is_ok(res.err)) return res;
    proven_result_dirh_t d = proven_fs_scope_open_dir(scope, dir_rel, deny);
    if (!proven_is_ok(d.err)) { res.err = d.err; (void)ops_deny_err(deny, res.err); return res; }
    proven_byte_t buf[PROVEN_PATH_NAME_MAX + 1];
    proven_size_t len = 0;
    unsigned n = 1;
    res.err = ops_free_name_at(d.value, name, &n, buf, sizeof buf, &len);
    proven_fs_dirh_close(d.value);
    if (proven_is_ok(res.err)) res = proven_u8str_create_from_view(alloc, (proven_u8str_view_t){ .ptr = buf, .size = len });
    (void)ops_deny_err(deny, res.err);
    return res;
}

/* ------------------------------------------------------------------------------------------ */
/* copying one file                                                                            */
/* ------------------------------------------------------------------------------------------ */

typedef struct {
    proven_allocator_t          alloc;
    const proven_fs_op_opts_t  *o;
    proven_u64                  done;
    proven_u64                  total;
    proven_u64                  reported;
    proven_size_t               items;
    proven_size_t               skipped;
    proven_size_t               links_left; /* links COPY_OR_SKIP could not make */
    bool                        sync;
    bool                        move_mode; /* a cross-volume move: copy everything, links as links */
    bool                        no_links;  /* a scoped destination: no link is made (one would count as skipped) */
    proven_u32                  rules;     /* the source scope's rules, 0 for a path */
    bool                        native;    /* copy_file given two paths: the system's copy (Windows CopyFileExW) */
    void                       *buf;       /* OPS_BUF, allocated on first use */
    bool                        rescan;    /* a removal that must finish (a rollback, a moved source): when the
                                              allocator refuses the list of names, one name at a time */
} ops_t;

static bool ops_progress(ops_t *c, bool final) {
    if (!c->o->progress) return true;
    /* `done` goes back when a file is left out after its bytes were copied; what is reported does not. */
    if (!final && (c->done <= c->reported || c->done - c->reported < OPS_CHUNK)) return true;
    if (c->done > c->reported) c->reported = c->done;
    return c->o->progress(c->o->progress_ctx, c->reported, c->total);
}

static void ops_release(ops_t *c) {
    if (c->buf) c->alloc.free_fn(c->alloc.ctx, c->buf);
    c->buf = NULL;
}

static proven_u64 ops_rand_bits(const void *salt) {
    static _Atomic proven_u64 counter;
    proven_u64 r = 0;
    if (!proven_random_bytes(&r, sizeof r)) r = 0;
    proven_u64 x = atomic_fetch_add_explicit(&counter, 1, memory_order_relaxed)
                 ^ ((proven_u64)proven_time_monotonic_now() << 20)
                 ^ (proven_u64)(proven_uintptr_t)salt;
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    x ^= x >> 31;
    return r ^ x;
}

/* `<name>.pvtmp<13 chars>` (proven_fs_is_staging_name), the name shortened to fit NAME_MAX. */
static proven_size_t ops_staging_name(proven_u8str_view_t name, proven_byte_t *out) {
    static const char alpha[] = "0123456789abcdefghijklmnopqrstuv";
    const proven_size_t keep = fsi_cut_utf8(name, PROVEN_PATH_NAME_MAX - OPS_TMP_SUFFIX);
    proven_size_t k = 0;
    for (proven_size_t i = 0; i < keep; ++i) out[k++] = name.ptr[i];
    const char *tag = ".pvtmp";
    while (*tag) out[k++] = (proven_byte_t)*tag++;
    proven_u64 bits = ops_rand_bits(out);
    for (int i = 0; i < 13; ++i) { out[k++] = (proven_byte_t)alpha[bits & 31u]; bits >>= 5; }
    return k;
}

static proven_err_t ops_rename_at(proven_fs_dirh_t from, proven_u8str_view_t from_name, proven_fs_dirh_t to,
                                  proven_u8str_view_t to_name, bool replace, proven_allocator_t a) {
    /* Names, not paths: on the stack, so that a rename that finishes an operation (a swap's last
     * step, a rollback) never fails for want of memory. */
    (void)a;
    char f[PROVEN_FS_NAME_MAX + 1], t[PROVEN_FS_NAME_MAX + 1];
    if (from_name.size == 0 || from_name.size > PROVEN_FS_NAME_MAX || to_name.size == 0 || to_name.size > PROVEN_FS_NAME_MAX)
        return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < from_name.size; ++i) {
        if (from_name.ptr[i] == 0) return PROVEN_ERR_INVALID_ARG;
        f[i] = (char)from_name.ptr[i];
    }
    for (proven_size_t i = 0; i < to_name.size; ++i) {
        if (to_name.ptr[i] == 0) return PROVEN_ERR_INVALID_ARG;
        t[i] = (char)to_name.ptr[i];
    }
    f[from_name.size] = 0;
    t[to_name.size] = 0;
    proven_sys_fs_open_result_t why = proven_sys_fs_rename_at(FSI_DIRH_SYS(from), f, FSI_DIRH_SYS(to), t, replace);
    if (why == PROVEN_SYS_FS_OPEN_CROSS_DEVICE) return PROVEN_ERR_RESERVED_END;   /* told apart below */
    return fsi_err(why);
}
#define OPS_ERR_XDEV PROVEN_ERR_RESERVED_END   /* private: "different file systems" from ops_rename_at */

/* The bytes of `in` (from its position) into `out`, kernel-side where possible. */
static proven_err_t ops_pump(ops_t *c, proven_file_t in, proven_file_t out, proven_u64 size_hint) {
    bool kernel = true;
    proven_u64 copied_here = 0;
    while (kernel && copied_here < size_hint) {
        proven_size_t got = 0;
        proven_sys_fs_open_result_t why = proven_sys_fs_copy_range(FSI_FILE_SYS(in), FSI_FILE_SYS(out), OPS_CHUNK, &got);
        if (why == PROVEN_SYS_FS_OPEN_UNSUPPORTED) break;
        if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
        if (got == 0) { kernel = false; break; }   /* short source, or a file system that says 0: read it */
        copied_here += got;
        c->done += got;
        if (!ops_progress(c, false)) return PROVEN_ERR_CANCELLED;
    }
    if (!c->buf) {
        proven_result_mem_mut_t m = c->alloc.alloc_fn(c->alloc.ctx, OPS_BUF, 16u);
        if (!proven_is_ok(m.err)) return m.err;
        c->buf = m.value.ptr;
    }
    for (;;) {
        proven_result_size_t r = proven_fs_read(in, (proven_mem_mut_t){ .ptr = c->buf, .size = OPS_BUF });
        if (r.err == PROVEN_ERR_EOF || (proven_is_ok(r.err) && r.value == 0)) break;
        if (!proven_is_ok(r.err)) return r.err;
        proven_err_t err = proven_fs_write_all(out, (proven_mem_view_t){ .ptr = c->buf, .size = r.value });
        if (!proven_is_ok(err)) return err;
        c->done += r.value;
        if (!ops_progress(c, false)) return PROVEN_ERR_CANCELLED;
    }
    return PROVEN_OK;
}

typedef struct {
    proven_byte_t       name[PROVEN_FS_NAME_MAX + 1];   /* the name used, after RENAME_FREE */
    proven_size_t       name_len;
    bool                skipped;
    bool                replaced;
    proven_fs_perms_t   prev_perms;
    proven_u32          prev_attrs;
    proven_fs_obj_id_t  src_id;
    proven_fs_obj_id_t  dst_id;
} ops_copy_out_t;

typedef struct { ops_t *c; proven_u64 before; proven_u64 size; } ops_native_t;

/* The system counts every stream; the call counts the file's own bytes, so done stops at its size. */
static bool ops_native_progress(void *ctx, uint64_t copied) {
    ops_native_t *n = ctx;
    n->c->done = n->before + (copied < n->size ? copied : n->size);
    return ops_progress(n->c, false);
}

/*
 * The system's copy of `in` into a fresh staging name for `res->name` in `dst` (Windows CopyFileExW,
 * failing if the name exists, so no other file is written). `*used` false with PROVEN_OK: the system
 * would not, nothing was made, and the caller copies through its loop.
 */
static proven_err_t ops_copy_native(ops_t *c, proven_file_t in, const proven_fs_stat_t *ist, proven_fs_dirh_t dst,
                                    const ops_copy_out_t *res, proven_byte_t *stage, proven_size_t *stage_len,
                                    bool *used) {
    *used = false;
    ops_native_t n = { .c = c, .before = c->done, .size = (proven_u64)ist->size };
    for (int t = 0; t < OPS_STAGE_TRIES; ++t) {
        *stage_len = ops_staging_name((proven_u8str_view_t){ .ptr = res->name, .size = res->name_len }, stage);
        stage[*stage_len] = 0;
        bool cancelled = false;
        proven_sys_fs_open_result_t why = proven_sys_fs_copy_native(FSI_FILE_SYS(in), FSI_DIRH_SYS(dst),
                                                                    (const char *)stage, ops_native_progress, &n,
                                                                    &cancelled);
        if (why == PROVEN_SYS_FS_OPEN_OK) { c->done = n.before + n.size; *used = true; return PROVEN_OK; }
        if (why == PROVEN_SYS_FS_OPEN_EXISTS && !cancelled) continue;   /* someone's name: another */
        /* Not ours to keep: whatever a failed or cancelled copy left under our fresh name goes. */
        proven_u8str_view_t sv = { .ptr = stage, .size = *stage_len };
        (void)proven_fs_set_attrs_at(dst, sv, PROVEN_FS_ATTR_READONLY, 0u);
        (void)proven_fs_remove_at(dst, sv, PROVEN_FS_TYPE_FILE);
        if (cancelled) return PROVEN_ERR_CANCELLED;
        /* It reopens the source with its own sharing: a file another process holds open for
         * writing is BUSY there, while the loop reads it through `in`, which shares everything. */
        if (why == PROVEN_SYS_FS_OPEN_UNSUPPORTED || why == PROVEN_SYS_FS_OPEN_BUSY) { c->done = n.before; return PROVEN_OK; }
        return fsi_err(why);
    }
    return PROVEN_ERR_EXISTS;
}

/*
 * Copy the open file `in` (stat `ist`) to `dst_name` in `dst`: staging sibling, bytes, mode and
 * times, then a rename into place - no-replace unless CLASH_OVERWRITE found a file to replace.
 */
static proven_err_t ops_copy_into(ops_t *c, proven_file_t in, const proven_fs_stat_t *ist, proven_fs_dirh_t dst,
                                  proven_u8str_view_t dst_name, proven_fs_clash_t clash, ops_copy_out_t *res) {
    *res = (ops_copy_out_t){0};
    if (dst_name.size > PROVEN_FS_NAME_MAX) return PROVEN_ERR_INVALID_ARG;
    (void)proven_fs_obj_id_file(in, &res->src_id);
    for (proven_size_t i = 0; i < dst_name.size; ++i) res->name[i] = dst_name.ptr[i];
    res->name_len = dst_name.size;

    proven_fs_stat_t dst_st;
    bool exists = false;
    proven_err_t err = ops_stat_at(dst, dst_name, &dst_st, &exists);
    if (!proven_is_ok(err)) return err;
    bool replace = false;
    unsigned free_n = 1;
    if (exists) {
        /* Itself: refused, except that a free name makes a copy beside it (a paste into its own folder). */
        if (!dst_st.is_link && ops_same_stat(ist, &dst_st) && clash != PROVEN_FS_CLASH_RENAME_FREE) return PROVEN_ERR_INVALID_ARG;
        switch (clash) {
            case PROVEN_FS_CLASH_FAIL: return PROVEN_ERR_EXISTS;
            case PROVEN_FS_CLASH_SKIP: res->skipped = true; c->skipped++; return PROVEN_OK;
            case PROVEN_FS_CLASH_OVERWRITE:
                if (dst_st.type == PROVEN_FS_TYPE_DIR && !dst_st.is_link) return PROVEN_ERR_INVALID_STATE;
                if (ops_readonly(&dst_st) && !(c->o->flags & PROVEN_FS_OP_OVERWRITE_READONLY)) return PROVEN_ERR_PERMISSION;
                res->prev_perms = dst_st.perms;
                res->prev_attrs = dst_st.attrs;
                replace = true;
                break;
            case PROVEN_FS_CLASH_RENAME_FREE:
                err = ops_free_name_at(dst, dst_name, &free_n, res->name, PROVEN_PATH_NAME_MAX + 1, &res->name_len);
                if (!proven_is_ok(err)) return err;
                break;
        }
    }

    /* The staging file: created new, owner-only on POSIX until it is complete. */
    proven_byte_t stage[PROVEN_PATH_NAME_MAX + 1];
    proven_size_t stage_len = 0;
    proven_u64 before = c->done;
    proven_sys_file_handle_t sh = {0};
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    bool opened = false;
    bool native = false;
    if (c->native) {
        err = ops_copy_native(c, in, ist, dst, res, stage, &stage_len, &native);
        if (!proven_is_ok(err)) return err;
    }
    if (native) {
        /* The bytes are there; times, sync and identity through a handle of our own. */
        if (ops_readonly(ist)) (void)proven_fs_set_attrs_at(dst, (proven_u8str_view_t){ .ptr = stage, .size = stage_len },
                                                            PROVEN_FS_ATTR_READONLY, 0u);   /* copied with the file */
        sh = proven_sys_fs_open_at(FSI_DIRH_SYS(dst), (const char *)stage, PROVEN_SYS_FS_WRITE, &why);
        opened = why == PROVEN_SYS_FS_OPEN_OK;
        if (!opened) {
            (void)proven_fs_remove_at(dst, (proven_u8str_view_t){ .ptr = stage, .size = stage_len }, PROVEN_FS_TYPE_FILE);
            return fsi_err(why);
        }
    }
    for (int t = 0; t < OPS_STAGE_TRIES && !opened; ++t) {
        stage_len = ops_staging_name((proven_u8str_view_t){ .ptr = res->name, .size = res->name_len }, stage);
        stage[stage_len] = 0;
        sh = proven_sys_fs_open_at(FSI_DIRH_SYS(dst), (const char *)stage,
                                   PROVEN_SYS_FS_WRITE | PROVEN_SYS_FS_CREATE_NEW | PROVEN_SYS_FS_PRIVATE, &why);
        opened = why == PROVEN_SYS_FS_OPEN_OK;
        if (!opened && why != PROVEN_SYS_FS_OPEN_EXISTS) return fsi_err(why);
    }
    if (!opened) return PROVEN_ERR_EXISTS;
    proven_file_t out = fsi_file(sh);
    proven_u8str_view_t stage_v = { .ptr = stage, .size = stage_len };

    if (!native) err = ops_pump(c, in, out, (proven_u64)ist->size);
    if (proven_is_ok(err) && !ops_progress(c, true)) err = PROVEN_ERR_CANCELLED;
    if (proven_is_ok(err)) {
        proven_err_t terr = proven_fs_set_times(out, ist->accessed_at, ist->accessed_ns, ist->modified_at, ist->modified_ns);
        if (!proven_is_ok(terr) && terr != PROVEN_ERR_UNSUPPORTED) err = terr;
    }
    if (proven_is_ok(err) && c->sync) err = proven_fs_sync(out);
    if (proven_is_ok(err)) (void)proven_fs_obj_id_file(out, &res->dst_id);
    {
        proven_err_t cerr = proven_fs_close(out);   /* the close can be where a full disk shows */
        if (proven_is_ok(err)) err = cerr;
    }
    if (proven_is_ok(err)) {
        proven_err_t merr = proven_fs_chmod_at(dst, stage_v, ist->perms);
        if (!proven_is_ok(merr) && merr != PROVEN_ERR_UNSUPPORTED) err = merr;
    }

    /* Into place. */
    bool cleared_ro = false;
    while (proven_is_ok(err)) {
#if defined(_WIN32) || defined(_WIN64)
        if (replace && !cleared_ro && ops_readonly(&dst_st)) {
            err = ops_make_writable(dst, dst_name, &dst_st);   /* Windows will not rename over it */
            if (!proven_is_ok(err)) break;
            cleared_ro = true;
        }
#endif
        proven_u8str_view_t final = { .ptr = res->name, .size = res->name_len };
        err = ops_rename_at(dst, stage_v, dst, final, replace, c->alloc);
        if (err == PROVEN_ERR_EXISTS && clash == PROVEN_FS_CLASH_RENAME_FREE) {
            ++free_n;   /* taken since we looked: the next one */
            err = ops_free_name_at(dst, dst_name, &free_n, res->name, PROVEN_PATH_NAME_MAX + 1, &res->name_len);
            continue;
        }
        if (err == PROVEN_ERR_EXISTS && clash == PROVEN_FS_CLASH_SKIP) {
            err = PROVEN_OK;
            res->skipped = true;
            c->skipped++;
            (void)proven_fs_remove_at(dst, stage_v, PROVEN_FS_TYPE_FILE);
            c->done = before;
            return PROVEN_OK;
        }
        if (err == OPS_ERR_XDEV) err = PROVEN_ERR_UNSUPPORTED;
        break;
    }
    if (!proven_is_ok(err)) {
        if (cleared_ro) (void)proven_fs_set_attrs_at(dst, dst_name, PROVEN_FS_ATTR_READONLY, PROVEN_FS_ATTR_READONLY);
#if defined(_WIN32) || defined(_WIN64)
        (void)proven_fs_set_attrs_at(dst, stage_v, PROVEN_FS_ATTR_READONLY, 0u);   /* a read-only source's mode */
#endif
        (void)proven_fs_remove_at(dst, stage_v, PROVEN_FS_TYPE_FILE);   /* never a partial file left */
        return err;
    }
    res->replaced = replace;
    c->items++;
    return PROVEN_OK;
}

/* The receipt's dst: `path` as the caller spelled it, its last name replaced by the name used - so
 * "a/f.txt" gives "a/f (2).txt" on Windows too, not a path joined with '\\'. */
static proven_err_t ops_path_with_name(proven_allocator_t a, proven_u8str_view_t path, const proven_byte_t *name,
                                       proven_size_t len, proven_u8str_t *out) {
    proven_u8str_view_t dir, old;
    proven_err_t err = proven_internal_ops_split(path, &dir, &old);
    if (!proven_is_ok(err)) return err;
    const proven_u8str_view_t nv = { .ptr = name, .size = len };
    if (dir.size == 1 && dir.ptr[0] == '.' && !(path.size >= 2 && path.ptr[0] == '.' && ops_is_sep(path.ptr[1])))
        return proven_internal_ops_join(a, (proven_u8str_view_t){0}, nv, out);
    if (old.size > 0 && old.ptr > path.ptr && old.ptr + old.size <= path.ptr + path.size) {
        const proven_u8str_view_t head = { .ptr = path.ptr, .size = (proven_size_t)(old.ptr - path.ptr) };
        proven_result_u8str_t r = proven_u8str_create(a, 0);
        if (!proven_is_ok(r.err)) return r.err;
        err = proven_u8str_append_grow(a, &r.value, head);
        if (proven_is_ok(err)) err = proven_u8str_append_grow(a, &r.value, nv);
        if (!proven_is_ok(err)) { proven_u8str_destroy(a, &r.value); return err; }
        *out = r.value;
        return PROVEN_OK;
    }
    return proven_internal_ops_join(a, dir, nv, out);
}

/* A copy's source, opened without waiting on a FIFO, and a regular file or INVALID_STATE. Under `dir`,
 * or a path when `dir` is NULL. */
static proven_result_file_t ops_open_source(proven_allocator_t a, const proven_fs_dirh_t *dir, proven_u8str_view_t name) {
    proven_result_file_t r = {0};
    char *cn = NULL;
    r.err = fsi_cstr(a, name, &cn);
    if (!proven_is_ok(r.err)) return r;
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_ERROR;
    const int flags = PROVEN_SYS_FS_READ | PROVEN_SYS_FS_PROBE;
    const proven_sys_file_handle_t h = dir ? proven_sys_fs_open_at(FSI_DIRH_SYS(*dir), cn, flags, &why)
                                           : proven_sys_fs_open_checked(cn, flags, &why);
    fsi_cstr_free(a, cn);
    r.err = fsi_err(why);
    if (!proven_is_ok(r.err)) return r;
    r.value = fsi_file(h);
    proven_fs_stat_t st;
    r.err = proven_fs_fstat(r.value, &st);
    if (proven_is_ok(r.err) && st.type != PROVEN_FS_TYPE_FILE) r.err = PROVEN_ERR_INVALID_STATE;
    if (!proven_is_ok(r.err)) {
        (void)proven_fs_close(r.value);
        r.value = (proven_file_t){0};
    }
    return r;
}

/* With the source open (or its error) and the destination's parent open: the copy and the receipt. */
static proven_err_t ops_copy_file_run(proven_allocator_t alloc, const proven_fs_op_opts_t *o, proven_err_t err,
                                      proven_file_t in, bool have_in, ops_ep_t *d, proven_u8str_view_t src_shown,
                                      bool native) {
    proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_COPY_FILE, .src_path = src_shown, .dst_path = d->shown };
    ops_t c = { .alloc = alloc, .o = o, .sync = (o->flags & PROVEN_FS_OP_SYNC) != 0, .native = native };
    ops_copy_out_t res = {0};
    proven_u8str_t final_path = {0};
    bool have_final = false;
    proven_fs_stat_t ist = {0};
    if (proven_is_ok(err)) err = proven_fs_fstat(in, &ist);
    if (proven_is_ok(err) && ist.type != PROVEN_FS_TYPE_FILE) err = PROVEN_ERR_INVALID_STATE;
    if (proven_is_ok(err)) {
        c.total = (proven_u64)ist.size;
        err = ops_copy_into(&c, in, &ist, d->dir, d->name, o->clash, &res);
    }
    if (have_in) (void)proven_fs_close(in);
    ops_release(&c);

    if (o->out_rec) {
        rec.err = err;
        rec.src_id = res.src_id;
        rec.dst_id = res.dst_id;
        rec.prev_perms = res.prev_perms;
        rec.prev_attrs = res.prev_attrs;
        rec.bytes_transferred = c.done;
        rec.items_affected = c.items;
        rec.items_skipped = c.skipped;
        if (proven_is_ok(err) && !res.skipped) {
            rec.reversible = !res.replaced;
            if (proven_is_ok(ops_path_with_name(o->rec_alloc, d->shown, res.name, res.name_len, &final_path))) {
                have_final = true;
                rec.dst_path = proven_u8str_as_view(&final_path);
            } else {
                rec.reversible = false;   /* the receipt could not name what was made */
            }
            rec.inverse_op = rec.reversible ? PROVEN_FS_OP_REMOVE_TREE : PROVEN_FS_OP_NONE;
        }
        proven_internal_ops_emit(o, &rec);
        if (have_final) proven_u8str_destroy(o->rec_alloc, &final_path);
    }
    return err;
}

proven_err_t proven_fs_copy_file(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                                 const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    proven_err_t err = proven_internal_ops_check(o);
    if (!proven_is_ok(err)) return err;
    ops_ep_t d;
    proven_file_t in = {0};
    bool have_in = false;
    err = ops_ep_path(alloc, dst, &d);
    if (proven_is_ok(err) && (!src.ptr || src.size == 0)) err = PROVEN_ERR_INVALID_ARG;
    if (proven_is_ok(err)) {
        proven_result_file_t r = ops_open_source(alloc, NULL, src);
        err = r.err;
        if (proven_is_ok(err)) { in = r.value; have_in = true; }
        else if (err != PROVEN_ERR_NOT_FOUND) {
            /* Windows opens no directory as a file (ACCESS_DENIED): a directory is still INVALID_STATE. */
            proven_fs_stat_t sst;
            if (proven_fs_stat(alloc, src, &sst) == PROVEN_OK && sst.type == PROVEN_FS_TYPE_DIR) err = PROVEN_ERR_INVALID_STATE;
        }
    }
    /* Two paths: the system may copy (it reopens them by name - nothing a path did not already allow). */
    err = ops_copy_file_run(alloc, o, err, in, have_in, &d, src, true);
    ops_ep_close(&d);
    return err;
}

proven_err_t proven_fs_scope_copy_file(proven_allocator_t alloc, const proven_fs_scope_t *src_scope,
                                       proven_u8str_view_t src_rel, const proven_fs_scope_t *dst_scope,
                                       proven_u8str_view_t dst_rel, const proven_fs_op_opts_t *opts,
                                       proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_alloc_is_valid(alloc)) return ops_deny_err(deny, PROVEN_ERR_INVALID_ARG);
    proven_err_t err = proven_internal_ops_check(o);
    if (!proven_is_ok(err)) return ops_deny_err(deny, err);
    proven_u32 dcaps = PROVEN_FS_ALLOW_CREATE | PROVEN_FS_ALLOW_WRITE |
                       (o->clash == PROVEN_FS_CLASH_OVERWRITE ? PROVEN_FS_ALLOW_DELETE : 0u);
    ops_ep_t d;
    proven_file_t in = {0};
    bool have_in = false;
    err = ops_ep_scope(dst_scope, dst_rel, dcaps, &d, deny);
    if (proven_is_ok(err)) {
        proven_result_file_t r = proven_fs_scope_open_file(src_scope, src_rel, PROVEN_FS_READ, deny);
        err = r.err;
        if (proven_is_ok(err)) { in = r.value; have_in = true; }
    }
    /* Scopes: the copy stays under the handles (a name reopened could lead out of the scope). */
    err = ops_copy_file_run(alloc, o, err, in, have_in, &d, src_rel, false);
    ops_ep_close(&d);
    return ops_deny_err(deny, err);
}

/* ------------------------------------------------------------------------------------------ */
/* removing a tree                                                                             */
/* ------------------------------------------------------------------------------------------ */

/* The names in `dir`, read before anything is changed, as one block of `len,name` records. */
typedef struct {
    proven_byte_t *data;
    proven_size_t  size;
    proven_size_t  cap;
} ops_names_t;

static void ops_names_free(proven_allocator_t a, ops_names_t *n) {
    if (n->data) a.free_fn(a.ctx, n->data);
    *n = (ops_names_t){0};
}

static proven_err_t ops_names_read(proven_allocator_t a, proven_fs_dirh_t dir, ops_names_t *out) {
    *out = (ops_names_t){0};
    proven_result_dir_t it = proven_fs_dir_open_dirh(dir);
    if (!proven_is_ok(it.err)) return it.err;
    proven_err_t err = PROVEN_OK;
    for (;;) {
        proven_fs_dir_entry_t e;
        err = proven_fs_dir_next(&it.value, &e);
        if (err == PROVEN_ERR_EOF) { err = PROVEN_OK; break; }
        if (!proven_is_ok(err)) break;
        if ((e.name.size == 1 && e.name.ptr[0] == '.') || (e.name.size == 2 && e.name.ptr[0] == '.' && e.name.ptr[1] == '.'))
            continue;
        proven_size_t need = out->size + sizeof(proven_size_t) + e.name.size;
        if (need < out->size) { err = PROVEN_ERR_OVERFLOW; break; }
        if (need > out->cap) {
            proven_size_t ncap = out->cap ? out->cap : 256u;
            while (ncap < need) {
                if (ncap > ((proven_size_t)-1) / 2u) { err = PROVEN_ERR_OVERFLOW; break; }
                ncap *= 2u;
            }
            if (!proven_is_ok(err)) break;
            proven_result_mem_mut_t m = a.alloc_fn(a.ctx, ncap, 16u);
            if (!proven_is_ok(m.err)) { err = m.err; break; }
            for (proven_size_t i = 0; i < out->size; ++i) m.value.ptr[i] = out->data[i];
            if (out->data) a.free_fn(a.ctx, out->data);
            out->data = m.value.ptr;
            out->cap = ncap;
        }
        proven_size_t l = e.name.size;
        proven_byte_t *p = out->data + out->size;
        for (proven_size_t i = 0; i < sizeof l; ++i) p[i] = ((const proven_byte_t *)&l)[i];
        for (proven_size_t i = 0; i < l; ++i) p[sizeof l + i] = e.name.ptr[i];
        out->size = need;
    }
    proven_fs_dir_close(&it.value);
    if (!proven_is_ok(err)) ops_names_free(a, out);
    return err;
}

static bool ops_names_next(const ops_names_t *n, proven_size_t *pos, proven_u8str_view_t *name) {
    if (*pos >= n->size) return false;
    proven_size_t l;
    for (proven_size_t i = 0; i < sizeof l; ++i) ((proven_byte_t *)&l)[i] = n->data[*pos + i];
    *name = (proven_u8str_view_t){ .ptr = n->data + *pos + sizeof l, .size = l };
    *pos += sizeof l + l;
    return true;
}

/* Remove `name` from `parent` (stat `st`), children first. */
static proven_err_t ops_remove_entry(ops_t *c, proven_fs_dirh_t parent, proven_u8str_view_t name,
                                     const proven_fs_stat_t *st, bool force, proven_size_t depth) {
    if (st->is_link || st->type != PROVEN_FS_TYPE_DIR) {
        if ((c->rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && !st->is_link && st->type == PROVEN_FS_TYPE_FILE && st->links > 1u)
            return PROVEN_ERR_PERMISSION;   /* the scope's rule, as proven_fs_scope_remove applies it */
        if (ops_readonly(st)) {
            if (!force) return PROVEN_ERR_PERMISSION;
            proven_err_t err = ops_make_writable(parent, name, st);
            if (!proven_is_ok(err)) return err;
        }
        proven_err_t err = proven_fs_remove_at(parent, name, PROVEN_FS_TYPE_FILE);
        if (proven_is_ok(err)) c->items++;
        return err;
    }
    if (depth >= OPS_DEPTH_LIMIT) return PROVEN_ERR_LIMIT;
    if (ops_readonly(st)) {
        if (!force) return PROVEN_ERR_PERMISSION;
        proven_err_t err = ops_make_writable(parent, name, st);
        if (!proven_is_ok(err)) return err;
    }
    proven_result_dirh_t d = proven_fs_dirh_open_at(parent, name);   /* a link here now: IS_LINK, not entered */
    if (!proven_is_ok(d.err)) return d.err;
    proven_fs_stat_t pst, dst;
    proven_err_t err = proven_fs_dirh_stat(parent, &pst);
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(d.value, &dst);
    if (proven_is_ok(err) && pst.dev != dst.dev) err = PROVEN_ERR_INVALID_STATE;   /* a mount point: not entered */
    ops_names_t names = {0};
    if (proven_is_ok(err)) err = ops_names_read(c->alloc, d.value, &names);
    if (err == PROVEN_ERR_NOMEM && c->rescan) {
        /* No memory for the list: the first name, removed, then the listing read again - nothing held
         * but one name on this frame. A name the listing gives that is no longer there ends it (IO). */
        ops_names_free(c->alloc, &names);
        err = PROVEN_OK;
        for (;;) {
            proven_byte_t nb[PROVEN_FS_NAME_MAX + 1];
            proven_size_t nl = 0;
            bool found = false;
            proven_result_dir_t it = proven_fs_dir_open_dirh(d.value);
            err = it.err;
            while (proven_is_ok(err)) {
                proven_fs_dir_entry_t e;
                err = proven_fs_dir_next(&it.value, &e);
                if (err == PROVEN_ERR_EOF) { err = PROVEN_OK; break; }
                if (!proven_is_ok(err)) break;
                if ((e.name.size == 1 && e.name.ptr[0] == '.') || (e.name.size == 2 && e.name.ptr[0] == '.' && e.name.ptr[1] == '.'))
                    continue;
                if (e.name.size > PROVEN_FS_NAME_MAX) { err = PROVEN_ERR_OVERFLOW; break; }
                for (proven_size_t i = 0; i < e.name.size; ++i) nb[i] = e.name.ptr[i];
                nl = e.name.size;
                found = true;
                break;
            }
            if (proven_is_ok(it.err)) proven_fs_dir_close(&it.value);
            if (!proven_is_ok(err) || !found) break;
            proven_u8str_view_t cv = { .ptr = nb, .size = nl };
            proven_fs_stat_t cst;
            bool exists = false;
            err = ops_stat_at(d.value, cv, &cst, &exists);
            if (proven_is_ok(err) && !exists) err = PROVEN_ERR_IO;
            if (proven_is_ok(err)) err = ops_remove_entry(c, d.value, cv, &cst, force, depth + 1);
            if (!proven_is_ok(err)) break;
        }
    }
    proven_size_t pos = 0;
    proven_u8str_view_t child;
    while (proven_is_ok(err) && ops_names_next(&names, &pos, &child)) {
        proven_fs_stat_t cst;
        bool exists = false;
        err = ops_stat_at(d.value, child, &cst, &exists);
        if (proven_is_ok(err) && exists) err = ops_remove_entry(c, d.value, child, &cst, force, depth + 1);
    }
    ops_names_free(c->alloc, &names);
    proven_fs_dirh_close(d.value);
    if (proven_is_ok(err)) {
        err = proven_fs_remove_at(parent, name, PROVEN_FS_TYPE_DIR);
        if (proven_is_ok(err)) c->items++;
    }
    return err;
}

static proven_err_t ops_remove_tree_run(proven_allocator_t alloc, const proven_fs_op_opts_t *o, proven_err_t err,
                                        ops_ep_t *ep, proven_fs_deny_reason_t *deny) {
    ops_t c = { .alloc = alloc, .o = o, .rules = ops_ep_rules(ep) };
    proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_REMOVE_TREE, .src_path = ep->shown };
    if (proven_is_ok(err)) {
        proven_fs_stat_t st;
        bool exists = false;
        err = ops_stat_at(ep->dir, ep->name, &st, &exists);
        if (proven_is_ok(err) && !exists) err = PROVEN_ERR_NOT_FOUND;
        if (proven_is_ok(err) && !st.is_link && st.type == PROVEN_FS_TYPE_DIR)
            err = ops_ep_caps(ep, PROVEN_FS_ALLOW_TRAVERSE, deny);   /* a scope must let it go inside */
        if (proven_is_ok(err)) {
            rec.prev_perms = st.perms;
            rec.prev_attrs = st.attrs;
            err = ops_remove_entry(&c, ep->dir, ep->name, &st, (o->flags & PROVEN_FS_OP_FORCE_READONLY) != 0, 0);
        }
    }
    rec.err = err;
    rec.items_affected = c.items;
    proven_internal_ops_emit(o, &rec);
    return err;
}

proven_err_t proven_fs_remove_tree(proven_allocator_t alloc, proven_u8str_view_t path, const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    ops_ep_t ep;
    proven_err_t err = ops_ep_path(alloc, path, &ep);
    err = ops_remove_tree_run(alloc, o, err, &ep, NULL);
    ops_ep_close(&ep);
    return err;
}

proven_err_t proven_fs_scope_remove_tree(proven_allocator_t alloc, const proven_fs_scope_t *scope, proven_u8str_view_t rel,
                                         const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc))
        return ops_deny_err(deny, PROVEN_ERR_INVALID_ARG);
    ops_ep_t ep;
    proven_err_t err = ops_ep_scope(scope, rel, PROVEN_FS_ALLOW_DELETE, &ep, deny);
    err = ops_remove_tree_run(alloc, o, err, &ep, deny);
    ops_ep_close(&ep);
    return ops_deny_err(deny, err);
}

/* ------------------------------------------------------------------------------------------ */
/* copying a tree                                                                              */
/* ------------------------------------------------------------------------------------------ */

typedef struct {
    proven_fs_stat_t st[OPS_DEPTH_LIMIT + 1];   /* the directories being copied, for loops */
    proven_size_t    n;
} ops_ancestors_t;

/* A directory this call made stays owner-only until its contents are in and it takes the source's
 * mode: a 0700 source must not sit open at the umask default while its files are written. */
static void ops_dir_private(proven_fs_dirh_t dir, proven_u8str_view_t name) {
#if defined(_WIN32) || defined(_WIN64)
    (void)dir; (void)name;
#else
    (void)proven_fs_chmod_at(dir, name, (proven_fs_perms_t)0700);
#endif
}

/* The link `name` of `sdir` made again as `new_name` in `ddir` (whose path is `ddir_path`). One the
 * system will not make is left out and counted when the policy says so, and `*left_out` is set. */
static proven_err_t ops_make_link(ops_t *c, proven_fs_dirh_t sdir, proven_u8str_view_t name, proven_fs_dirh_t ddir,
                                  proven_u8str_view_t ddir_path, proven_u8str_view_t new_name, bool *left_out) {
    *left_out = false;
    proven_result_u8str_t target = proven_fs_readlink_at(c->alloc, sdir, name);
    if (!proven_is_ok(target.err)) return target.err;
    proven_u8str_t lp = {0};
    char *ct = NULL, *cp = NULL, *cn = NULL, *cnn = NULL;
    proven_err_t err = proven_internal_ops_join(c->alloc, ddir_path, new_name, &lp);
    if (proven_is_ok(err)) err = fsi_cstr(c->alloc, proven_u8str_as_view(&target.value), &ct);
    if (proven_is_ok(err)) err = fsi_cstr(c->alloc, proven_u8str_as_view(&lp), &cp);
    if (proven_is_ok(err)) err = fsi_cstr(c->alloc, name, &cn);
    if (proven_is_ok(err)) err = fsi_cstr(c->alloc, new_name, &cnn);
    if (proven_is_ok(err)) {
        const proven_sys_fs_open_result_t why = proven_sys_fs_copy_link_at(FSI_DIRH_SYS(sdir), cn, ct, FSI_DIRH_SYS(ddir), cnn, cp);
        if (why == PROVEN_SYS_FS_OPEN_OK) {
            c->items++;
        } else if (!c->move_mode && c->o->links == PROVEN_FS_LINKS_COPY_OR_SKIP &&
                   (why == PROVEN_SYS_FS_OPEN_DENIED || why == PROVEN_SYS_FS_OPEN_UNSUPPORTED)) {
            c->links_left++;
            *left_out = true;
        } else {
            err = fsi_err(why);
        }
    }
    fsi_cstr_free(c->alloc, ct);
    fsi_cstr_free(c->alloc, cp);
    fsi_cstr_free(c->alloc, cn);
    fsi_cstr_free(c->alloc, cnn);
    proven_u8str_destroy(c->alloc, &lp);
    proven_u8str_destroy(c->alloc, &target.value);
    return err;
}

static proven_err_t ops_copy_link(ops_t *c, proven_fs_dirh_t sdir, proven_fs_dirh_t ddir, proven_u8str_view_t name,
                                  const proven_u8str_t *dst_dir_path, proven_fs_clash_t clash) {
    proven_fs_stat_t dst_st;
    bool exists = false;
    proven_err_t err = ops_stat_at(ddir, name, &dst_st, &exists);
    if (!proven_is_ok(err)) return err;
    if (exists) {
        if (clash == PROVEN_FS_CLASH_SKIP || clash == PROVEN_FS_CLASH_OVERWRITE) { c->skipped++; return PROVEN_OK; }
        return PROVEN_ERR_EXISTS;
    }
    bool left_out = false;
    return ops_make_link(c, sdir, name, ddir, proven_u8str_as_view(dst_dir_path), name, &left_out);
}

static proven_err_t ops_copy_dir(ops_t *c, proven_fs_dirh_t sdir, proven_fs_dirh_t ddir, const proven_u8str_t *dst_path,
                                 proven_fs_clash_t clash, ops_ancestors_t *anc) {
    ops_names_t names = {0};
    proven_err_t err = ops_names_read(c->alloc, sdir, &names);
    proven_size_t pos = 0;
    proven_u8str_view_t name;
    while (proven_is_ok(err) && ops_names_next(&names, &pos, &name)) {
        if (!c->move_mode && proven_fs_is_staging_name(name)) continue;   /* someone's half-written file */
        proven_fs_stat_t st;
        bool exists = false;
        err = ops_stat_at(sdir, name, &st, &exists);
        if (!proven_is_ok(err)) break;
        if (!exists) continue;
        if (st.is_link) {
            proven_fs_link_policy_t lp = c->move_mode ? PROVEN_FS_LINKS_COPY : c->o->links;
            if (lp == PROVEN_FS_LINKS_SKIP || (lp == PROVEN_FS_LINKS_COPY && c->no_links)) { c->skipped++; continue; }
            if (lp == PROVEN_FS_LINKS_REFUSE) { err = PROVEN_ERR_IS_LINK; break; }
            err = ops_copy_link(c, sdir, ddir, name, dst_path, clash);
            continue;
        }
        if (st.type == PROVEN_FS_TYPE_FILE) {
            if ((c->rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && st.links > 1u) { err = PROVEN_ERR_PERMISSION; break; }
            proven_result_file_t f = ops_open_source(c->alloc, &sdir, name);
            if (!proven_is_ok(f.err)) { err = f.err; break; }
            proven_fs_stat_t fst;
            err = proven_fs_fstat(f.value, &fst);
            ops_copy_out_t res;
            if (proven_is_ok(err)) err = ops_copy_into(c, f.value, &fst, ddir, name, clash, &res);
            (void)proven_fs_close(f.value);
            continue;
        }
        if (st.type != PROVEN_FS_TYPE_DIR) { c->skipped++; continue; }

        if (anc->n >= OPS_DEPTH_LIMIT) { err = PROVEN_ERR_LIMIT; break; }
        proven_result_dirh_t sd = proven_fs_dirh_open_at(sdir, name);
        if (!proven_is_ok(sd.err)) { err = sd.err; break; }
        proven_fs_stat_t sdst;
        err = proven_fs_dirh_stat(sd.value, &sdst);
        for (proven_size_t i = 0; proven_is_ok(err) && i < anc->n; ++i)
            if (ops_same_stat(&anc->st[i], &sdst)) err = PROVEN_ERR_INVALID_STATE;   /* a loop (bind mount) */
        if (proven_is_ok(err) && (c->rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) && sdst.dev != anc->st[anc->n - 1].dev)
            err = PROVEN_ERR_PERMISSION;   /* the scope's rule: another file system is not entered */
        proven_fs_stat_t dexist;
        bool dex = false;
        if (proven_is_ok(err)) err = ops_stat_at(ddir, name, &dexist, &dex);
        if (proven_is_ok(err)) {
            if (!dex) {
                err = proven_fs_mkdir_at(ddir, name);
                if (proven_is_ok(err)) { ops_dir_private(ddir, name); c->items++; }
            } else if (dexist.is_link || dexist.type != PROVEN_FS_TYPE_DIR) {
                if (clash == PROVEN_FS_CLASH_SKIP) { c->skipped++; proven_fs_dirh_close(sd.value); continue; }
                err = clash == PROVEN_FS_CLASH_OVERWRITE ? PROVEN_ERR_INVALID_STATE : PROVEN_ERR_EXISTS;
            } else if (clash != PROVEN_FS_CLASH_SKIP && clash != PROVEN_FS_CLASH_OVERWRITE) {
                err = PROVEN_ERR_EXISTS;
            }
        }
        proven_result_dirh_t dd = { .err = err };
        if (proven_is_ok(err)) dd = proven_fs_dirh_open_at(ddir, name);
        err = dd.err;
        proven_u8str_t sub = {0};
        if (proven_is_ok(err)) err = proven_internal_ops_join(c->alloc, proven_u8str_as_view(dst_path), name, &sub);
        if (proven_is_ok(err)) {
            anc->st[anc->n++] = sdst;
            err = ops_copy_dir(c, sd.value, dd.value, &sub, clash, anc);
            anc->n--;
        }
        proven_u8str_destroy(c->alloc, &sub);
        if (proven_is_ok(dd.err)) proven_fs_dirh_close(dd.value);
        proven_fs_dirh_close(sd.value);
        if (proven_is_ok(err)) {
            (void)proven_fs_set_times_at(ddir, name, sdst.accessed_at, sdst.accessed_ns, sdst.modified_at, sdst.modified_ns);
            proven_err_t merr = proven_fs_chmod_at(ddir, name, sdst.perms);
            if (!proven_is_ok(merr) && merr != PROVEN_ERR_UNSUPPORTED) err = merr;
        }
    }
    ops_names_free(c->alloc, &names);
    return err;
}

/* PROVEN_ERR_INVALID_ARG when the directory `dst_parent` is `src_root` or below it: by on-disk name
 * prefix and by the object identity of every ancestor (which also catches bind mounts). */
static proven_err_t ops_refuse_inside(proven_allocator_t a, proven_fs_dirh_t src_root, proven_fs_dirh_t dst_parent) {
    proven_fs_obj_id_t sid = {0};
    proven_err_t err = proven_fs_obj_id_dirh(src_root, &sid);
    if (!proven_is_ok(err)) return err;
    proven_result_u8str_t sp = proven_fs_dirh_final_name(a, src_root);
    proven_result_u8str_t dp = proven_fs_dirh_final_name(a, dst_parent);
    if (proven_is_ok(sp.err) && proven_is_ok(dp.err)) {
        proven_u8str_view_t s = proven_u8str_as_view(&sp.value), d = proven_u8str_as_view(&dp.value);
        if (d.size >= s.size && proven_u8str_view_starts_with(d, s) &&
            (d.size == s.size || ops_is_sep(d.ptr[s.size]) || (s.size > 0 && ops_is_sep(s.ptr[s.size - 1]))))
            err = PROVEN_ERR_INVALID_ARG;
        /* Each ancestor of dst, by identity. */
        for (proven_size_t end = d.size; proven_is_ok(err) && end > 0;) {
            proven_fs_obj_id_t id;
            if (proven_is_ok(proven_fs_obj_id_path(a, (proven_u8str_view_t){ .ptr = d.ptr, .size = end }, &id)) &&
                proven_fs_obj_id_eq(id, sid))
                err = PROVEN_ERR_INVALID_ARG;
            proven_size_t cut = end;
            while (cut > 0 && !ops_is_sep(d.ptr[cut - 1])) --cut;
            while (cut > 1 && ops_is_sep(d.ptr[cut - 1])) --cut;
            if (cut == end || cut == 0) break;
            end = cut;
        }
    } else {
        proven_fs_obj_id_t did;   /* no on-disk names here: at least the parent itself */
        if (proven_is_ok(proven_fs_obj_id_dirh(dst_parent, &did)) && proven_fs_obj_id_eq(did, sid)) err = PROVEN_ERR_INVALID_ARG;
    }
    if (proven_is_ok(sp.err)) proven_u8str_destroy(a, &sp.value);
    if (proven_is_ok(dp.err)) proven_u8str_destroy(a, &dp.value);
    return err;
}

/* The tree copy, for proven_fs_copy_tree and a cross-volume move: the directory `sd` into a
 * new (or, merging, an existing) `dname` in `pd` - both handles stay the caller's. `dst_dir_path`
 * is `pd`'s path for the links a copy makes; empty when no link is made. `res_name` gets the name used. */
static proven_err_t ops_copy_tree_impl(ops_t *c, proven_fs_dirh_t sd, proven_fs_dirh_t pd, proven_u8str_view_t dname,
                                       proven_u8str_view_t dst_dir_path, proven_byte_t *res_name, proven_size_t *res_len,
                                       bool *created_top) {
    *created_top = false;
    if (dname.size == 0 || dname.size > PROVEN_PATH_NAME_MAX) return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < dname.size; ++i) res_name[i] = dname.ptr[i];
    *res_len = dname.size;
    proven_err_t err = ops_refuse_inside(c->alloc, sd, pd);

    proven_fs_stat_t sst = {0};
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(sd, &sst);
    proven_fs_clash_t inner = PROVEN_FS_CLASH_FAIL;
    if (proven_is_ok(err)) {
        proven_fs_stat_t ex;
        bool exists = false;
        err = ops_stat_at(pd, dname, &ex, &exists);
        unsigned n = 1;
        if (proven_is_ok(err) && exists) {
            /* Itself: refused, except that a free name makes a copy beside it, as for a file. */
            if (!ex.is_link && ops_same_stat(&ex, &sst) && c->o->clash != PROVEN_FS_CLASH_RENAME_FREE) err = PROVEN_ERR_INVALID_ARG;
            else if (c->o->clash == PROVEN_FS_CLASH_FAIL) err = PROVEN_ERR_EXISTS;
            else if (c->o->clash == PROVEN_FS_CLASH_RENAME_FREE) err = ops_free_name_at(pd, dname, &n, res_name, PROVEN_PATH_NAME_MAX + 1, res_len);
            else if (ex.is_link || ex.type != PROVEN_FS_TYPE_DIR) err = PROVEN_ERR_INVALID_STATE;
            else inner = c->o->clash;   /* merge */
        }
        while (proven_is_ok(err) && inner == PROVEN_FS_CLASH_FAIL) {
            err = proven_fs_mkdir_at(pd, (proven_u8str_view_t){ .ptr = res_name, .size = *res_len });
            if (err == PROVEN_ERR_EXISTS && c->o->clash == PROVEN_FS_CLASH_RENAME_FREE) {
                ++n;
                err = ops_free_name_at(pd, dname, &n, res_name, PROVEN_PATH_NAME_MAX + 1, res_len);
                continue;
            }
            if (proven_is_ok(err)) {
                ops_dir_private(pd, (proven_u8str_view_t){ .ptr = res_name, .size = *res_len });
                *created_top = true;
                c->items++;
            }
            break;
        }
    }
    proven_u8str_view_t top = { .ptr = res_name, .size = *res_len };
    proven_result_dirh_t dd = { .err = err };
    if (proven_is_ok(err)) dd = proven_fs_dirh_open_at(pd, top);
    err = dd.err;
    proven_u8str_t top_path = {0};
    if (proven_is_ok(err) && !c->no_links) err = proven_internal_ops_join(c->alloc, dst_dir_path, top, &top_path);
    if (proven_is_ok(err)) {
        ops_ancestors_t *anc = NULL;
        proven_result_mem_mut_t m = c->alloc.alloc_fn(c->alloc.ctx, sizeof *anc, 16u);
        err = m.err;
        if (proven_is_ok(err)) {
            anc = (ops_ancestors_t *)(void *)m.value.ptr;
            anc->n = 1;
            anc->st[0] = sst;
            err = ops_copy_dir(c, sd, dd.value, &top_path, inner, anc);
            c->alloc.free_fn(c->alloc.ctx, anc);
        }
    }
    proven_u8str_destroy(c->alloc, &top_path);
    if (proven_is_ok(dd.err)) proven_fs_dirh_close(dd.value);
    if (proven_is_ok(err) && *created_top) {
        (void)proven_fs_set_times_at(pd, top, sst.accessed_at, sst.accessed_ns, sst.modified_at, sst.modified_ns);
        proven_err_t merr = proven_fs_chmod_at(pd, top, sst.perms);
        if (!proven_is_ok(merr) && merr != PROVEN_ERR_UNSUPPORTED) err = merr;
    }
    if (!proven_is_ok(err) && *created_top && !(c->o->flags & PROVEN_FS_OP_KEEP_PARTIAL)) {
        /* Ours alone: take it away again, read-only marks we copied included. */
        ops_t rc = { .alloc = c->alloc, .o = c->o, .rescan = true };
        proven_fs_stat_t tst;
        bool exists = false;
        if (proven_is_ok(ops_stat_at(pd, top, &tst, &exists)) && exists && !tst.is_link)
            (void)ops_remove_entry(&rc, pd, top, &tst, true, 0);
    }
    return err;
}

/* With the source directory open (or its error) and the destination's parent open: the copy and the receipt. */
static proven_err_t ops_copy_tree_run(proven_allocator_t alloc, const proven_fs_op_opts_t *o, proven_err_t err,
                                      proven_result_dirh_t sd, ops_ep_t *d, proven_u8str_view_t src_shown, proven_u32 src_rules) {
    ops_t c = { .alloc = alloc, .o = o, .sync = (o->flags & PROVEN_FS_OP_SYNC) != 0,
                .no_links = d->scope != NULL, .rules = src_rules };
    proven_byte_t name[PROVEN_PATH_NAME_MAX + 1];
    proven_size_t len = 0;
    bool created = false;
    if (proven_is_ok(err)) err = sd.err;
    if (proven_is_ok(err)) err = ops_copy_tree_impl(&c, sd.value, d->dir, d->name, d->dir_path, name, &len, &created);
    if (proven_is_ok(sd.err)) proven_fs_dirh_close(sd.value);
    ops_release(&c);
    if (o->out_rec) {
        proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_COPY_TREE, .err = err, .src_path = src_shown, .dst_path = d->shown,
                                      .bytes_transferred = c.done, .items_affected = c.items, .items_skipped = c.skipped,
                                      .links_left_out = c.links_left };
        rec.reversible = proven_is_ok(err) && created;
        proven_u8str_t fp = {0};
        bool have = false;
        if (proven_is_ok(err) && len > 0 && proven_is_ok(ops_path_with_name(o->rec_alloc, d->shown, name, len, &fp))) {
            have = true;
            rec.dst_path = proven_u8str_as_view(&fp);
        } else {
            rec.reversible = false;
        }
        rec.inverse_op = rec.reversible ? PROVEN_FS_OP_REMOVE_TREE : PROVEN_FS_OP_NONE;
        proven_internal_ops_emit(o, &rec);
        if (have) proven_u8str_destroy(o->rec_alloc, &fp);
    }
    return err;
}

proven_err_t proven_fs_copy_tree(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                                 const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    ops_ep_t d;
    proven_err_t err = ops_ep_path(alloc, dst, &d);
    if (proven_is_ok(err) && (!src.ptr || src.size == 0)) err = PROVEN_ERR_INVALID_ARG;
    proven_result_dirh_t sd = { .err = err };
    if (proven_is_ok(err)) sd = proven_fs_dirh_open(alloc, src);
    err = ops_copy_tree_run(alloc, o, err, sd, &d, src, 0u);
    ops_ep_close(&d);
    return err;
}

proven_err_t proven_fs_scope_copy_tree(proven_allocator_t alloc, const proven_fs_scope_t *src_scope,
                                       proven_u8str_view_t src_rel, const proven_fs_scope_t *dst_scope,
                                       proven_u8str_view_t dst_rel, const proven_fs_op_opts_t *opts,
                                       proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc) ||
        o->links == PROVEN_FS_LINKS_COPY || o->links == PROVEN_FS_LINKS_COPY_OR_SKIP)
        return ops_deny_err(deny, PROVEN_ERR_INVALID_ARG);   /* a scope makes no link: it could point anywhere */
    proven_u32 dcaps = PROVEN_FS_ALLOW_CREATE | PROVEN_FS_ALLOW_WRITE | PROVEN_FS_ALLOW_TRAVERSE |
                       (o->clash == PROVEN_FS_CLASH_OVERWRITE ? PROVEN_FS_ALLOW_DELETE : 0u);
    ops_ep_t d;
    proven_err_t err = ops_ep_scope(dst_scope, dst_rel, dcaps, &d, deny);
    if (proven_is_ok(err)) err = proven_internal_scope_caps(src_scope, PROVEN_FS_ALLOW_READ | PROVEN_FS_ALLOW_TRAVERSE, deny);
    proven_result_dirh_t sd = { .err = err };
    if (proven_is_ok(err)) {
        if (src_rel.size == 0) sd.err = PROVEN_ERR_INVALID_ARG;   /* the scope's root is not copied whole */
        else sd = proven_fs_scope_open_dir(src_scope, src_rel, deny);
    }
    err = ops_copy_tree_run(alloc, o, err, sd, &d, src_rel, src_scope ? src_scope->policy.rules : 0u);
    ops_ep_close(&d);
    return ops_deny_err(deny, err);
}

/* ------------------------------------------------------------------------------------------ */
/* moving                                                                                      */
/* ------------------------------------------------------------------------------------------ */

/* With both parents open (or the error): the move and the receipt. */
static proven_err_t ops_move_run(proven_allocator_t alloc, const proven_fs_op_opts_t *o, proven_err_t err,
                                 ops_ep_t *s, ops_ep_t *d, proven_fs_deny_reason_t *deny) {
    ops_t c = { .alloc = alloc, .o = o, .sync = true };
    proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_MOVE, .src_path = s->shown, .dst_path = d->shown };
    proven_byte_t name[PROVEN_FS_NAME_MAX + 1];
    proven_size_t name_len = 0;
    bool replaced = false, skipped = false, cross = false;
    const proven_u8str_view_t sname = s->name, dname = d->name;
    const proven_fs_dirh_t sdh = s->dir, ddh = d->dir;
    proven_fs_stat_t sst = {0}, dst_st = {0};
    bool sexists = false, dexists = false;
    if (proven_is_ok(err)) err = ops_stat_at(sdh, sname, &sst, &sexists);
    if (proven_is_ok(err) && !sexists) err = PROVEN_ERR_NOT_FOUND;
    if (proven_is_ok(err)) {
        for (proven_size_t i = 0; i < dname.size; ++i) name[i] = dname.ptr[i];
        name_len = dname.size;
        rec.prev_perms = 0;
        err = ops_stat_at(ddh, dname, &dst_st, &dexists);
    }
    bool replace = false;
    unsigned free_n = 1;
    if (proven_is_ok(err) && dexists) {
        if (ops_same_stat(&sst, &dst_st) && sst.is_link == dst_st.is_link) {
            /* The same entry under another spelling: only a case change in one directory is a move. */
            proven_fs_stat_t a, b;
            bool same_dir = proven_is_ok(proven_fs_dirh_stat(sdh, &a)) &&
                            proven_is_ok(proven_fs_dirh_stat(ddh, &b)) && ops_same_stat(&a, &b);
            if (!(same_dir && proven_u8str_view_eq_ascii_ci(sname, dname) && !proven_u8str_view_eq(sname, dname)))
                err = PROVEN_ERR_INVALID_ARG;
        } else {
            switch (o->clash) {
                case PROVEN_FS_CLASH_FAIL: err = PROVEN_ERR_EXISTS; break;
                case PROVEN_FS_CLASH_SKIP: skipped = true; break;
                case PROVEN_FS_CLASH_OVERWRITE:
                    if (ops_readonly(&dst_st) && !(o->flags & PROVEN_FS_OP_OVERWRITE_READONLY)) { err = PROVEN_ERR_PERMISSION; break; }
                    rec.prev_perms = dst_st.perms;
                    rec.prev_attrs = dst_st.attrs;
                    replace = true;
                    break;
                case PROVEN_FS_CLASH_RENAME_FREE:
                    err = ops_free_name_at(ddh, dname, &free_n, name, PROVEN_PATH_NAME_MAX + 1, &name_len);
                    break;
            }
        }
    }
    if (proven_is_ok(err) && !skipped) {
        bool cleared_ro = false;
        for (;;) {
#if defined(_WIN32) || defined(_WIN64)
            if (replace && !cleared_ro && ops_readonly(&dst_st)) {
                err = ops_make_writable(ddh, dname, &dst_st);
                if (!proven_is_ok(err)) break;
                cleared_ro = true;
            }
#endif
            err = ops_rename_at(sdh, sname, ddh, (proven_u8str_view_t){ .ptr = name, .size = name_len }, replace, alloc);
            if (err == PROVEN_ERR_EXISTS && o->clash == PROVEN_FS_CLASH_RENAME_FREE) {
                ++free_n;
                err = ops_free_name_at(ddh, dname, &free_n, name, PROVEN_PATH_NAME_MAX + 1, &name_len);
                if (proven_is_ok(err)) continue;
            }
            if (err == PROVEN_ERR_EXISTS && o->clash == PROVEN_FS_CLASH_SKIP) { err = PROVEN_OK; skipped = true; }
            break;
        }
        if (!proven_is_ok(err) && cleared_ro)
            (void)proven_fs_set_attrs_at(ddh, dname, PROVEN_FS_ATTR_READONLY, PROVEN_FS_ATTR_READONLY);
        if (!proven_is_ok(err) && err != OPS_ERR_XDEV && sst.type == PROVEN_FS_TYPE_DIR && !sst.is_link) {
            /* Below itself: the systems answer that in ways that read as something else. */
            proven_result_dirh_t sd = proven_fs_dirh_open_at(sdh, sname);
            if (proven_is_ok(sd.err)) {
                if (ops_refuse_inside(alloc, sd.value, ddh) == PROVEN_ERR_INVALID_ARG) err = PROVEN_ERR_INVALID_ARG;
                proven_fs_dirh_close(sd.value);
            }
        }
        if (proven_is_ok(err) && !skipped) { replaced = replace; c.items = 1; }
    }

    if (err == OPS_ERR_XDEV) {
        err = PROVEN_ERR_UNSUPPORTED;
        if (o->flags & PROVEN_FS_OP_ALLOW_CROSS_VOLUME) {
            cross = true;
            proven_fs_op_opts_t inner = *o;
            inner.out_rec = NULL;
            inner.flags |= PROVEN_FS_OP_SYNC;
            c.o = &inner;
            /* Across volumes a scope must allow the copy and the removal too. */
            err = ops_ep_caps(s, PROVEN_FS_ALLOW_READ | PROVEN_FS_ALLOW_TRAVERSE | PROVEN_FS_ALLOW_DELETE, deny);
            if (proven_is_ok(err)) err = ops_ep_caps(d, PROVEN_FS_ALLOW_CREATE | PROVEN_FS_ALLOW_WRITE | PROVEN_FS_ALLOW_TRAVERSE, deny);
            c.no_links = d->scope != NULL;
            c.rules = ops_ep_rules(s);
            if (proven_is_ok(err)) {
                if (sst.is_link) {
                    err = PROVEN_ERR_IS_LINK;
                } else if (sst.type == PROVEN_FS_TYPE_DIR) {
                    /* Everything is copied - links as links, staging-named files too - and the source
                     * goes only when nothing was left out: an entry that cannot be copied (a FIFO, a
                     * device) or that a merge skipped would otherwise be lost with it. */
                    bool created = false;
                    c.move_mode = true;
                    proven_byte_t first[PROVEN_FS_NAME_MAX + 1];
                    proven_size_t first_len = name_len;
                    for (proven_size_t i = 0; i < name_len; ++i) first[i] = name[i];
                    proven_result_dirh_t sdir = proven_fs_dirh_open_at(sdh, sname);   /* not a link: stat said so */
                    err = sdir.err;
                    if (proven_is_ok(err)) {
                        err = ops_copy_tree_impl(&c, sdir.value, ddh, (proven_u8str_view_t){ .ptr = first, .size = first_len },
                                                 d->dir_path, name, &name_len, &created);
                        proven_fs_dirh_close(sdir.value);
                    }
                    if (proven_is_ok(err) && c.skipped > 0) {
                        err = PROVEN_ERR_INVALID_STATE;
                        if (created) {
                            ops_t rc = { .alloc = alloc, .o = &inner, .rescan = true };
                            proven_fs_stat_t tst;
                            bool texists = false;
                            proven_u8str_view_t top = { .ptr = name, .size = name_len };
                            if (proven_is_ok(ops_stat_at(ddh, top, &tst, &texists)) && texists && !tst.is_link)
                                (void)ops_remove_entry(&rc, ddh, top, &tst, true, 0);
                        }
                    }
                    if (proven_is_ok(err)) {
                        /* The copy is complete: the source goes whole, read-only marks included. */
                        ops_t rc = { .alloc = alloc, .o = &inner, .rescan = true };
                        err = ops_remove_entry(&rc, sdh, sname, &sst, true, 0);
                    }
                } else {
                    proven_result_file_t f = ops_open_source(alloc, &sdh, sname);
                    err = f.err;
                    ops_copy_out_t res;
                    if (proven_is_ok(err)) {
                        proven_fs_stat_t fst;
                        err = proven_fs_fstat(f.value, &fst);
                        c.total = (proven_u64)fst.size;
                        if (proven_is_ok(err)) err = ops_copy_into(&c, f.value, &fst, ddh,
                                                                  (proven_u8str_view_t){ .ptr = name, .size = name_len },
                                                                  replace ? PROVEN_FS_CLASH_OVERWRITE : PROVEN_FS_CLASH_FAIL, &res);
                        (void)proven_fs_close(f.value);
                    }
                    if (proven_is_ok(err)) {
                        replaced = res.replaced;
                        if (ops_readonly(&sst)) (void)ops_make_writable(sdh, sname, &sst);   /* copied: it goes */
                        err = proven_fs_remove_at(sdh, sname, PROVEN_FS_TYPE_FILE);
                    }
                }
            }
            c.o = o;
        }
    }
    ops_release(&c);

    if (o->out_rec) {
        rec.err = err;
        rec.cross_volume = cross;
        rec.bytes_transferred = c.done;
        rec.items_affected = skipped ? 0 : (c.items ? c.items : (proven_is_ok(err) ? 1u : 0u));
        rec.items_skipped = skipped ? 1u : 0u;
        rec.reversible = proven_is_ok(err) && !skipped && !replaced;
        proven_u8str_t fp = {0};
        bool have = false;
        if (proven_is_ok(err) && !skipped) {
            if (proven_is_ok(ops_path_with_name(o->rec_alloc, d->shown, name, name_len, &fp))) {
                have = true;
                rec.dst_path = proven_u8str_as_view(&fp);
            } else {
                rec.reversible = false;
            }
        }
        rec.inverse_op = rec.reversible ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_NONE;
        proven_internal_ops_emit(o, &rec);
        if (have) proven_u8str_destroy(o->rec_alloc, &fp);
    }
    return err;
}

proven_err_t proven_fs_move(proven_allocator_t alloc, proven_u8str_view_t src, proven_u8str_view_t dst,
                            const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    ops_ep_t s = {0}, d = {0};
    d.shown = dst;
    proven_err_t err = ops_ep_path(alloc, src, &s);
    if (proven_is_ok(err)) err = ops_ep_path(alloc, dst, &d);
    err = ops_move_run(alloc, o, err, &s, &d, NULL);
    ops_ep_close(&s);
    ops_ep_close(&d);
    return err;
}

proven_err_t proven_fs_scope_move(proven_allocator_t alloc, const proven_fs_scope_t *src_scope, proven_u8str_view_t src_rel,
                                  const proven_fs_scope_t *dst_scope, proven_u8str_view_t dst_rel,
                                  const proven_fs_op_opts_t *opts, proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc))
        return ops_deny_err(deny, PROVEN_ERR_INVALID_ARG);
    proven_u32 dcaps = PROVEN_FS_ALLOW_RENAME | PROVEN_FS_ALLOW_CREATE |
                       (o->clash == PROVEN_FS_CLASH_OVERWRITE ? PROVEN_FS_ALLOW_DELETE : 0u);
    ops_ep_t s = {0}, d = {0};
    d.shown = dst_rel;
    d.scope = dst_scope;
    proven_err_t err = ops_ep_scope(src_scope, src_rel, PROVEN_FS_ALLOW_RENAME, &s, deny);
    if (proven_is_ok(err)) err = ops_ep_scope(dst_scope, dst_rel, dcaps, &d, deny);
    err = ops_move_run(alloc, o, err, &s, &d, deny);
    ops_ep_close(&s);
    ops_ep_close(&d);
    return ops_deny_err(deny, err);
}

/* ------------------------------------------------------------------------------------------ */
/* many items into one directory                                                               */
/* ------------------------------------------------------------------------------------------ */

typedef struct { unsigned long long dev, ino; } ops_made_t;

typedef struct {
    proven_allocator_t          alloc;
    const proven_fs_op_opts_t  *o;          /* the caller's */
    bool                        move;
    proven_fs_dirh_t            dst;
    proven_u8str_view_t         dst_path;
    proven_u64                  base;       /* bytes of the items before this one */
    proven_u64                  last;       /* this item's, as last reported */
    bool                        cancelled;
    ops_made_t                 *made;       /* CLASH_OVERWRITE: what this call put in place */
    proven_size_t               made_n;
} ops_each_t;

static bool ops_each_progress(void *ctx, proven_u64 done, proven_u64 total) {
    (void)total;
    ops_each_t *e = ctx;
    e->last = done;
    if (!e->o->progress(e->o->progress_ctx, e->base + done, 0)) e->cancelled = true;
    return !e->cancelled;
}

/* An item that is a link, for a copy: the policy's say, then a link under its name or a free one. */
static proven_err_t ops_each_link(ops_each_t *e, const proven_fs_op_opts_t *o, const ops_ep_t *s, const ops_ep_t *d, bool taken) {
    ops_t c = { .alloc = e->alloc, .o = o };
    proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_COPY_FILE, .src_path = s->shown, .dst_path = d->shown };
    proven_byte_t name[PROVEN_FS_NAME_MAX + 1];
    proven_size_t len = s->name.size;
    for (proven_size_t i = 0; i < len; ++i) name[i] = s->name.ptr[i];
    proven_err_t err = PROVEN_OK;
    bool left_out = false;
    if (o->links == PROVEN_FS_LINKS_REFUSE) err = PROVEN_ERR_IS_LINK;
    else if (o->links == PROVEN_FS_LINKS_SKIP) { c.skipped = 1; left_out = true; }
    else if (taken && o->clash != PROVEN_FS_CLASH_RENAME_FREE) err = PROVEN_ERR_EXISTS;
    unsigned n = 1;
    while (proven_is_ok(err) && !left_out) {
        if (o->clash == PROVEN_FS_CLASH_RENAME_FREE) err = ops_free_name_at(d->dir, s->name, &n, name, PROVEN_PATH_NAME_MAX + 1, &len);
        if (proven_is_ok(err))
            err = ops_make_link(&c, s->dir, s->name, d->dir, d->dir_path, (proven_u8str_view_t){ .ptr = name, .size = len }, &left_out);
        if (err == PROVEN_ERR_EXISTS && o->clash == PROVEN_FS_CLASH_RENAME_FREE) { ++n; err = PROVEN_OK; continue; }   /* taken since */
        if (err == PROVEN_ERR_EXISTS && o->clash == PROVEN_FS_CLASH_SKIP) { err = PROVEN_OK; c.skipped = 1; left_out = true; }
        break;
    }
    rec.err = err;
    rec.items_affected = c.items;
    rec.items_skipped = c.skipped;
    rec.links_left_out = c.links_left;
    proven_u8str_t fp = {0};
    if (proven_is_ok(err) && !left_out && proven_is_ok(ops_path_with_name(e->alloc, d->shown, name, len, &fp))) {
        rec.dst_path = proven_u8str_as_view(&fp);
        rec.reversible = true;
        rec.inverse_op = PROVEN_FS_OP_REMOVE_TREE;
    }
    proven_internal_ops_emit(o, &rec);
    proven_u8str_destroy(e->alloc, &fp);
    return err;
}

/* One item. `o` has a receipt to fill, and every way out of here fills it. */
static proven_err_t ops_each_one(ops_each_t *e, const proven_fs_op_opts_t *o, proven_u8str_view_t src, bool *skipped) {
    proven_fs_op_record_t rec = { .op = e->move ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_COPY_FILE, .src_path = src, .dst_path = e->dst_path };
    proven_u8str_t shown = {0};
    ops_ep_t s = {0};
    ops_ep_t d = { .dir = e->dst, .dir_path = e->dst_path };
    proven_fs_stat_t sst = {0}, dst_st = {0};
    bool there = false, taken = false;
    proven_err_t err = ops_ep_path(e->alloc, src, &s);
    if (proven_is_ok(err)) err = proven_internal_ops_join(e->alloc, e->dst_path, s.name, &shown);
    if (proven_is_ok(err)) {
        d.name = s.name;
        d.shown = rec.dst_path = proven_u8str_as_view(&shown);
        err = ops_stat_at(s.dir, s.name, &sst, &there);
        if (proven_is_ok(err) && !there) err = PROVEN_ERR_NOT_FOUND;
    }
    if (proven_is_ok(err)) err = ops_stat_at(d.dir, d.name, &dst_st, &taken);
    const bool sdir = sst.type == PROVEN_FS_TYPE_DIR && !sst.is_link;
    const bool ddir = dst_st.type == PROVEN_FS_TYPE_DIR && !dst_st.is_link;
    if (sdir && !e->move) rec.op = PROVEN_FS_OP_COPY_TREE;
    const bool itself = taken && ops_same_stat(&sst, &dst_st) && sst.is_link == dst_st.is_link;
    bool ran = false;
    if (proven_is_ok(err) && taken) {
        if (o->clash == PROVEN_FS_CLASH_SKIP && (e->move || itself || !sdir || !ddir)) {
            *skipped = true;
        } else if (o->clash == PROVEN_FS_CLASH_OVERWRITE && !itself) {
            if ((sdir != ddir && (e->move || !sst.is_link)) || (e->move && sdir)) err = PROVEN_ERR_INVALID_STATE;
            for (proven_size_t i = 0; proven_is_ok(err) && i < e->made_n; ++i)
                if (e->made[i].dev == dst_st.dev && e->made[i].ino == dst_st.ino) err = PROVEN_ERR_EXISTS;
        }
    }
    if (proven_is_ok(err) && !*skipped) {
        if (e->move) {
            ran = true;
            err = ops_move_run(e->alloc, o, PROVEN_OK, &s, &d, NULL);
        } else if (sst.is_link) {
            ran = true;
            err = ops_each_link(e, o, &s, &d, taken);
        } else if (sdir) {
            ran = true;
            err = ops_copy_tree_run(e->alloc, o, PROVEN_OK, proven_fs_dirh_open_at(s.dir, s.name), &d, src, 0u);
        } else if (sst.type == PROVEN_FS_TYPE_FILE) {
            ran = true;
            proven_result_file_t f = ops_open_source(e->alloc, &s.dir, s.name);
            err = ops_copy_file_run(e->alloc, o, f.err, f.value, proven_is_ok(f.err), &d, src, true);
        } else {
            err = PROVEN_ERR_INVALID_STATE;   /* a FIFO, a device */
        }
    }
    if (!ran) {
        rec.err = err;
        rec.items_skipped = *skipped ? 1u : 0u;
        proven_internal_ops_emit(o, &rec);
    } else if (proven_is_ok(err) && (e->move || !sdir)) {
        *skipped = o->out_rec->items_affected == 0;
    }
    if (e->made && proven_is_ok(err) && !*skipped && proven_is_ok(ops_stat_at(d.dir, d.name, &dst_st, &taken)) && taken)
        e->made[e->made_n++] = (ops_made_t){ .dev = dst_st.dev, .ino = dst_st.ino };
    ops_ep_close(&s);
    proven_u8str_destroy(e->alloc, &shown);
    return err;
}

static proven_err_t ops_each_run(proven_allocator_t alloc, const proven_u8str_view_t *srcs, proven_size_t count,
                                 proven_u8str_view_t dst_dir, const proven_fs_op_opts_t *opts,
                                 proven_fs_each_t *results, proven_size_t *out_done, bool move) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (out_done) *out_done = 0;
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc) || !dst_dir.ptr || dst_dir.size == 0 ||
        (count > 0 && (!srcs || !results)))
        return PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < count; ++i) results[i] = (proven_fs_each_t){0};

    ops_each_t e = { .alloc = alloc, .o = o, .move = move, .dst_path = dst_dir };
    proven_result_dirh_t dd = proven_fs_dirh_open(alloc, dst_dir);
    proven_err_t whole = dd.err;
    e.dst = dd.value;
    if (proven_is_ok(whole) && o->clash == PROVEN_FS_CLASH_OVERWRITE && count > 1) {
        proven_size_t bytes = 0;
        if (PROVEN_CKD_MUL(&bytes, count, sizeof *e.made)) whole = PROVEN_ERR_OVERFLOW;
        else {
            proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, bytes, _Alignof(ops_made_t));
            whole = m.err;
            if (proven_is_ok(whole)) e.made = (ops_made_t *)(void *)m.value.ptr;
        }
    }

    const bool keep = proven_alloc_is_valid(o->rec_alloc);
    proven_fs_op_opts_t inner = *o;
    inner.rec_alloc = keep ? o->rec_alloc : alloc;
    if (o->progress) { inner.progress = ops_each_progress; inner.progress_ctx = &e; }
    proven_fs_op_record_t sum = { .op = move ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_COPY_TREE, .dst_path = dst_dir };
    proven_err_t first = PROVEN_OK;
    proven_size_t done = 0;
    for (proven_size_t i = 0; i < count; ++i) {
        proven_fs_each_t *r = &results[i];
        proven_fs_op_record_t *rec = &r->rec;
        if (proven_is_ok(whole) && !e.cancelled && o->item && !o->item(o->progress_ctx, i, count)) e.cancelled = true;
        inner.out_rec = rec;
        if (!proven_is_ok(whole) || e.cancelled) {
            r->err = proven_is_ok(whole) ? PROVEN_ERR_CANCELLED : whole;
            const proven_fs_op_record_t none = { .op = move ? PROVEN_FS_OP_MOVE : PROVEN_FS_OP_COPY_FILE, .err = r->err,
                                                 .src_path = srcs[i], .dst_path = dst_dir };
            proven_internal_ops_emit(&inner, &none);
        } else {
            e.last = 0;
            r->err = ops_each_one(&e, &inner, srcs[i], &r->skipped);
            e.base += e.last;
        }
        if (!keep) {   /* the numbers stay; the paths were the scratch allocator's */
            if (rec->storage) alloc.free_fn(alloc.ctx, rec->storage);
            rec->storage = NULL;
            rec->src_path = rec->dst_path = rec->backup_or_trash_path = (proven_u8str_view_t){0};
            rec->reversible = false;
            rec->inverse_op = PROVEN_FS_OP_NONE;
        }
        if (proven_is_ok(r->err)) { if (!r->skipped) ++done; }
        else if (proven_is_ok(first)) { first = r->err; sum.src_path = srcs[i]; }
        sum.bytes_transferred += rec->bytes_transferred;
        sum.items_affected += rec->items_affected;
        sum.items_skipped += rec->items_skipped;
        sum.links_left_out += rec->links_left_out;
        if (rec->cross_volume) sum.cross_volume = true;
    }
    if (count == 0) first = whole;
    if (e.cancelled) first = PROVEN_ERR_CANCELLED;
    if (e.made) alloc.free_fn(alloc.ctx, e.made);
    if (proven_is_ok(dd.err)) proven_fs_dirh_close(dd.value);
    if (out_done) *out_done = done;
    sum.err = first;
    proven_internal_ops_emit(o, &sum);
    return first;
}

proven_err_t proven_fs_copy_each(proven_allocator_t alloc, const proven_u8str_view_t *srcs, proven_size_t count,
                                 proven_u8str_view_t dst_dir, const proven_fs_op_opts_t *opts,
                                 proven_fs_each_t *results, proven_size_t *out_done) {
    return ops_each_run(alloc, srcs, count, dst_dir, opts, results, out_done, false);
}

proven_err_t proven_fs_move_each(proven_allocator_t alloc, const proven_u8str_view_t *srcs, proven_size_t count,
                                 proven_u8str_view_t dst_dir, const proven_fs_op_opts_t *opts,
                                 proven_fs_each_t *results, proven_size_t *out_done) {
    return ops_each_run(alloc, srcs, count, dst_dir, opts, results, out_done, true);
}

void proven_fs_each_release(proven_allocator_t rec_alloc, proven_fs_each_t *results, proven_size_t count) {
    for (proven_size_t i = 0; results && i < count; ++i) {
        proven_fs_op_record_release(rec_alloc, &results[i].rec);
        results[i] = (proven_fs_each_t){0};
    }
}

/* ------------------------------------------------------------------------------------------ */
/* replacing while keeping a backup                                                            */
/* ------------------------------------------------------------------------------------------ */

#if defined(_WIN32) || defined(_WIN64)
/* The endpoint as a NUL-terminated path for a call that takes one (ReplaceFileW): the caller's
 * path, or for a scope the on-disk name of the opened parent and the last name. */
static proven_err_t ops_ep_cstr(proven_allocator_t a, const ops_ep_t *ep, char **out) {
    *out = NULL;
    if (!ep->scope) return fsi_cstr(a, ep->shown, out);
    proven_result_u8str_t dp = proven_fs_dirh_final_name(a, ep->dir);
    if (!proven_is_ok(dp.err)) return dp.err;
    proven_u8str_t full = {0};
    proven_err_t err = proven_internal_ops_join(a, proven_u8str_as_view(&dp.value), ep->name, &full);
    proven_u8str_destroy(a, &dp.value);
    if (proven_is_ok(err)) err = fsi_cstr(a, proven_u8str_as_view(&full), out);
    proven_u8str_destroy(a, &full);
    return err;
}
#endif

/* With the three parents open (`b` NULL: nothing kept) or the error: the swap and the receipt. */
static proven_err_t ops_replace_run(proven_allocator_t alloc, const proven_fs_op_opts_t *o, proven_err_t err,
                                    ops_ep_t *t, ops_ep_t *r, ops_ep_t *b) {
    proven_fs_op_record_t rec = { .op = PROVEN_FS_OP_REPLACE_KEEPING, .src_path = r->shown, .dst_path = t->shown };
    const bool keep = b != NULL;
    bool kept = false;
    bool stranded = false;        /* the old file left under the staging name: the last rename failed */
    proven_byte_t sbuf[PROVEN_PATH_NAME_MAX + 1];
    proven_u8str_view_t sname = {0};   /* the staging name beside the backup (POSIX) */
    const proven_u8str_view_t tname = t->name, rname = r->name;
    const proven_u8str_view_t bname = keep ? b->name : (proven_u8str_view_t){0};

    proven_fs_stat_t tst = {0}, rst = {0}, bst = {0}, da = {0}, db = {0};
    bool texists = false, rexists = false, bexists = false;
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(t->dir, &da);
    if (proven_is_ok(err)) err = proven_fs_dirh_stat(r->dir, &db);
    if (proven_is_ok(err) && da.dev != db.dev) err = PROVEN_ERR_UNSUPPORTED;
    if (proven_is_ok(err) && keep) {
        err = proven_fs_dirh_stat(b->dir, &db);
        if (proven_is_ok(err) && da.dev != db.dev) err = PROVEN_ERR_UNSUPPORTED;
    }
    if (proven_is_ok(err)) err = ops_stat_at(r->dir, rname, &rst, &rexists);
    if (proven_is_ok(err) && !rexists) err = PROVEN_ERR_NOT_FOUND;
    if (proven_is_ok(err) && (rst.is_link || rst.type != PROVEN_FS_TYPE_FILE)) err = PROVEN_ERR_INVALID_STATE;
    if (proven_is_ok(err)) err = ops_stat_at(t->dir, tname, &tst, &texists);
    if (proven_is_ok(err) && texists) {
        if (tst.is_link || tst.type != PROVEN_FS_TYPE_FILE) err = PROVEN_ERR_INVALID_STATE;
        else if (ops_same_stat(&tst, &rst)) err = PROVEN_ERR_INVALID_ARG;
        else if (ops_readonly(&tst) && !(o->flags & PROVEN_FS_OP_OVERWRITE_READONLY)) err = PROVEN_ERR_PERMISSION;
        rec.prev_perms = tst.perms;
        rec.prev_attrs = tst.attrs;
    }
    if (proven_is_ok(err) && texists && keep) {
        err = ops_stat_at(b->dir, bname, &bst, &bexists);
        if (proven_is_ok(err) && bexists) {
            /* An older backup gives way - unless it is a directory, the target itself, or protected.
             * It is replaced only once the new backup exists: a swap that fails keeps it. */
            if (!bst.is_link && bst.type == PROVEN_FS_TYPE_DIR) err = PROVEN_ERR_INVALID_STATE;
            else if (!bst.is_link && (ops_same_stat(&bst, &tst) || ops_same_stat(&bst, &rst))) err = PROVEN_ERR_INVALID_ARG;
            else if (ops_readonly(&bst)) {
                if (!(o->flags & PROVEN_FS_OP_OVERWRITE_READONLY)) err = PROVEN_ERR_PERMISSION;
                else err = ops_make_writable(b->dir, bname, &bst);
            }
        }
    }

    if (proven_is_ok(err) && !texists) {
        err = ops_rename_at(r->dir, rname, t->dir, tname, false, alloc);   /* nothing to keep */
    } else if (proven_is_ok(err) && !keep) {
        bool cleared = false;
#if defined(_WIN32) || defined(_WIN64)
        if (ops_readonly(&tst)) { err = ops_make_writable(t->dir, tname, &tst); cleared = proven_is_ok(err); }
#endif
        if (proven_is_ok(err)) err = ops_rename_at(r->dir, rname, t->dir, tname, true, alloc);
        if (!proven_is_ok(err) && cleared)
            (void)proven_fs_set_attrs_at(t->dir, tname, PROVEN_FS_ATTR_READONLY, PROVEN_FS_ATTR_READONLY);
    } else if (proven_is_ok(err)) {
        proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_UNSUPPORTED;
        bool cleared = false;
#if defined(_WIN32) || defined(_WIN64)
        char *ct = NULL, *cr = NULL, *cb = NULL;
        err = ops_ep_cstr(alloc, t, &ct);
        if (proven_is_ok(err)) err = ops_ep_cstr(alloc, r, &cr);
        if (proven_is_ok(err)) err = ops_ep_cstr(alloc, b, &cb);
        if (proven_is_ok(err) && ops_readonly(&tst)) { err = ops_make_writable(t->dir, tname, &tst); cleared = proven_is_ok(err); }
        if (proven_is_ok(err)) why = proven_sys_fs_replace_keeping(ct, cr, cb);
        fsi_cstr_free(alloc, ct);
        fsi_cstr_free(alloc, cr);
        fsi_cstr_free(alloc, cb);
#endif
        if (proven_is_ok(err) && why != PROVEN_SYS_FS_OPEN_UNSUPPORTED) {
            err = fsi_err(why);
            kept = proven_is_ok(err);
        } else if (proven_is_ok(err)) {
            /* POSIX: a staging name in the backup's directory becomes a second name of the old file,
             * the new one is renamed over the target - which therefore never goes missing - and only
             * then does the staging name replace any older backup. A failed swap leaves the target
             * and the older backup as they were. All through the open directory handles. */
            sname = (proven_u8str_view_t){ .ptr = sbuf, .size = ops_staging_name(bname, sbuf) };
            sbuf[sname.size] = 0;
            char *ctn = NULL;
            err = fsi_cstr(alloc, tname, &ctn);
            bool linked = false;
            if (proven_is_ok(err)) {
                err = fsi_err(proven_sys_fs_link_at(FSI_DIRH_SYS(t->dir), ctn, FSI_DIRH_SYS(b->dir),
                                                                    (const char *)sbuf));
                linked = proven_is_ok(err);
                if (linked) {
                    err = ops_rename_at(r->dir, rname, t->dir, tname, true, alloc);
                    if (!proven_is_ok(err)) (void)proven_fs_remove_at(b->dir, sname, PROVEN_FS_TYPE_FILE);
                } else if (err != PROVEN_ERR_NOT_FOUND) {
                    /* No hard links here: the old file moves to the staging name, the new one takes
                     * its place, and the first rename is undone if the second fails. */
                    err = ops_rename_at(t->dir, tname, b->dir, sname, false, alloc);
                    if (proven_is_ok(err)) {
                        err = ops_rename_at(r->dir, rname, t->dir, tname, false, alloc);
                        if (!proven_is_ok(err)) (void)ops_rename_at(b->dir, sname, t->dir, tname, false, alloc);
                        else linked = true;
                    }
                }
                if (proven_is_ok(err) && linked) {
                    /* The target is replaced; the old file is kept under the staging name if this
                     * last rename fails, and the error says so. */
                    err = ops_rename_at(b->dir, sname, b->dir, bname, true, alloc);
                    kept = proven_is_ok(err);
                    stranded = !kept;
                }
            }
            fsi_cstr_free(alloc, ctn);
        }
        if (!proven_is_ok(err) && cleared)
            (void)proven_fs_set_attrs_at(t->dir, tname, PROVEN_FS_ATTR_READONLY, PROVEN_FS_ATTR_READONLY);
    }
    if (err == OPS_ERR_XDEV) err = PROVEN_ERR_UNSUPPORTED;

    if (o->out_rec) {
        proven_u8str_t spath = {0};
        bool have_spath = false;
        rec.err = err;
        rec.items_affected = proven_is_ok(err) || stranded ? 1u : 0u;
        rec.reversible = proven_is_ok(err) && kept;
        rec.inverse_op = rec.reversible ? PROVEN_FS_OP_REPLACE_KEEPING : PROVEN_FS_OP_NONE;
        if (kept) rec.backup_or_trash_path = b->shown;
        if (stranded && proven_is_ok(ops_path_with_name(alloc, b->shown, sname.ptr, sname.size, &spath))) {
            have_spath = true;
            rec.backup_or_trash_path = proven_u8str_as_view(&spath);   /* where the old file is */
        }
        proven_internal_ops_emit(o, &rec);
        if (have_spath) proven_u8str_destroy(alloc, &spath);
    }
    return err;
}

proven_err_t proven_fs_replace_keeping(proven_allocator_t alloc, proven_u8str_view_t target,
                                       proven_u8str_view_t replacement, proven_u8str_view_t backup,
                                       const proven_fs_op_opts_t *opts) {
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    ops_ep_t t = {0}, r = {0}, b = {0};
    t.shown = target;
    r.shown = replacement;
    b.shown = backup;
    const bool keep = backup.size > 0;
    proven_err_t err = ops_ep_path(alloc, target, &t);
    if (proven_is_ok(err)) err = ops_ep_path(alloc, replacement, &r);
    if (proven_is_ok(err) && keep) err = ops_ep_path(alloc, backup, &b);
    err = ops_replace_run(alloc, o, err, &t, &r, keep ? &b : NULL);
    ops_ep_close(&t);
    ops_ep_close(&r);
    ops_ep_close(&b);
    return err;
}

proven_err_t proven_fs_scope_replace_keeping(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                             proven_u8str_view_t target_rel, proven_u8str_view_t replacement_rel,
                                             proven_u8str_view_t backup_rel, const proven_fs_op_opts_t *opts,
                                             proven_fs_deny_reason_t *deny) {
    ops_deny_clear(deny);
    const proven_fs_op_opts_t *o = proven_internal_ops_opts(opts);
    if (!proven_is_ok(proven_internal_ops_check(o)) || !proven_alloc_is_valid(alloc))
        return ops_deny_err(deny, PROVEN_ERR_INVALID_ARG);
    ops_ep_t t = {0}, r = {0}, b = {0};
    t.shown = target_rel;
    r.shown = replacement_rel;
    b.shown = backup_rel;
    const bool keep = backup_rel.size > 0;
    const proven_u32 caps = PROVEN_FS_ALLOW_RENAME | PROVEN_FS_ALLOW_CREATE | PROVEN_FS_ALLOW_DELETE;
    proven_err_t err = ops_ep_scope(scope, target_rel, caps, &t, deny);
    if (proven_is_ok(err)) err = ops_ep_scope(scope, replacement_rel, caps, &r, deny);
    if (proven_is_ok(err) && keep) err = ops_ep_scope(scope, backup_rel, caps, &b, deny);
    err = ops_replace_run(alloc, o, err, &t, &r, keep ? &b : NULL);
    ops_ep_close(&t);
    ops_ep_close(&r);
    ops_ep_close(&b);
    return ops_deny_err(deny, err);
}
