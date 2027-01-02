/* SPDX-License-Identifier: MIT */
#include "proven/fs_walk.h"
#include "fs_internal.h"
#include "proven/time.h"
#include "proven/utf.h"
#include "proven/memory.h"
#include <string.h>

/* fsi_cstr, for text that must be UTF-8 too. */
static proven_err_t text_to_cstr(proven_allocator_t alloc, proven_u8str_view_t v, char **out) {
    *out = NULL;
    if (v.size > 0 && v.ptr && proven_utf8_validate(v, NULL) != PROVEN_OK) return PROVEN_ERR_INVALID_ENCODING;
    return fsi_cstr(alloc, v, out);
}

/* --- 1. OS Discovery, Remote Predicate & Absolute Paths ------------------ */

typedef struct {
    proven_allocator_t alloc;
    proven_fs_root_t  *items;
    proven_size_t      count;
    proven_size_t      cap;
    proven_size_t     *path_offs;
    proven_size_t     *label_offs;
    proven_byte_t     *slab;
    proven_size_t      slab_len;
    proven_size_t      slab_cap;
    proven_err_t       err;
} roots_build_t;

static proven_err_t roots_append_bytes(roots_build_t *b, const char *s, proven_size_t n, proven_size_t *out_off) {
    proven_size_t need = 0;
    proven_size_t n1 = 0;
    if (PROVEN_CKD_ADD(&n1, n, 1u) || PROVEN_CKD_ADD(&need, b->slab_len, n1)) return PROVEN_ERR_OVERFLOW;
    if (need > b->slab_cap) {
        proven_size_t ncap = b->slab_cap ? b->slab_cap : 512u;
        while (ncap < need) {
            if (ncap > PROVEN_SIZE_MAX / 2u) { ncap = need; break; }
            ncap *= 2u;
        }
        proven_result_mem_mut_t mr = b->alloc.realloc_fn(b->alloc.ctx, b->slab, b->slab_cap, ncap, 1u);
        if (!proven_is_ok(mr.err)) return mr.err;
        b->slab = (proven_byte_t *)mr.value.ptr;
        b->slab_cap = ncap;
    }
    *out_off = b->slab_len;
    if (n > 0) memcpy(b->slab + b->slab_len, s, n);
    b->slab[b->slab_len + n] = '\0';
    b->slab_len += n1;
    return PROVEN_OK;
}

static bool roots_cb(void *ctx, const proven_sys_fs_root_entry_t *e) {
    roots_build_t *b = (roots_build_t *)ctx;
    if (b->count == b->cap) {
        proven_size_t ncap = b->cap ? b->cap * 2u : 16u;
        proven_size_t item_bytes = 0, off_bytes = 0;
        if (PROVEN_CKD_MUL(&item_bytes, ncap, sizeof(proven_fs_root_t)) ||
            PROVEN_CKD_MUL(&off_bytes, ncap, sizeof(proven_size_t))) {
            b->err = PROVEN_ERR_OVERFLOW;
            return false;
        }
        proven_result_mem_mut_t r1 = b->alloc.realloc_fn(b->alloc.ctx, b->items, b->cap * sizeof(proven_fs_root_t),
                                                         item_bytes, _Alignof(proven_fs_root_t));
        if (!proven_is_ok(r1.err)) { b->err = r1.err; return false; }
        b->items = (proven_fs_root_t *)(void *)r1.value.ptr;

        proven_result_mem_mut_t r2 = b->alloc.realloc_fn(b->alloc.ctx, b->path_offs, b->cap * sizeof(proven_size_t),
                                                         off_bytes, _Alignof(proven_size_t));
        if (!proven_is_ok(r2.err)) { b->err = r2.err; return false; }
        b->path_offs = (proven_size_t *)(void *)r2.value.ptr;

        proven_result_mem_mut_t r3 = b->alloc.realloc_fn(b->alloc.ctx, b->label_offs, b->cap * sizeof(proven_size_t),
                                                         off_bytes, _Alignof(proven_size_t));
        if (!proven_is_ok(r3.err)) { b->err = r3.err; return false; }
        b->label_offs = (proven_size_t *)(void *)r3.value.ptr;
        b->cap = ncap;
    }

    proven_size_t poff = 0, loff = 0;
    b->err = roots_append_bytes(b, e->path, (proven_size_t)e->path_len, &poff);
    if (!proven_is_ok(b->err)) return false;
    b->err = roots_append_bytes(b, e->label, (proven_size_t)e->label_len, &loff);
    if (!proven_is_ok(b->err)) return false;

    b->path_offs[b->count] = poff;
    b->label_offs[b->count] = loff;
    b->items[b->count] = (proven_fs_root_t){
        .path = { .ptr = NULL, .size = (proven_size_t)e->path_len },
        .label = { .ptr = NULL, .size = (proven_size_t)e->label_len },
        .kind = (proven_fs_root_kind_t)e->kind,
        .writable = e->writable
    };
    b->count++;
    return true;
}

proven_err_t proven_fs_roots(proven_allocator_t alloc, proven_fs_root_list_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_root_list_t){0};

    roots_build_t b = { .alloc = alloc, .err = PROVEN_OK };
    proven_sys_fs_open_result_t why = proven_sys_fs_roots(roots_cb, &b);
    if (b.err != PROVEN_OK || why != PROVEN_SYS_FS_OPEN_OK) {
        if (b.items) alloc.free_fn(alloc.ctx, b.items);
        if (b.slab) alloc.free_fn(alloc.ctx, b.slab);
        if (b.path_offs) alloc.free_fn(alloc.ctx, b.path_offs);
        if (b.label_offs) alloc.free_fn(alloc.ctx, b.label_offs);
        return b.err != PROVEN_OK ? b.err : fsi_err(why);
    }

    for (proven_size_t i = 0; i < b.count; ++i) {
        b.items[i].path.ptr = b.slab + b.path_offs[i];
        b.items[i].label.ptr = b.slab + b.label_offs[i];
    }
    if (b.path_offs) alloc.free_fn(alloc.ctx, b.path_offs);
    if (b.label_offs) alloc.free_fn(alloc.ctx, b.label_offs);

    out->items = b.items;
    out->count = b.count;
    out->internal = b.slab;
    return PROVEN_OK;
}

void proven_fs_roots_destroy(proven_allocator_t alloc, proven_fs_root_list_t *list) {
    if (!list) return;
    if (proven_alloc_is_valid(alloc)) {
        if (list->items) alloc.free_fn(alloc.ctx, list->items);
        if (list->internal) alloc.free_fn(alloc.ctx, list->internal);
    }
    *list = (proven_fs_root_list_t){0};
}

proven_result_u8str_t proven_fs_known_dir(proven_allocator_t alloc, proven_fs_known_dir_kind_t kind) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    char probe[1] = {0};
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    size_t need = proven_sys_fs_known_dir((proven_sys_fs_known_dir_t)kind, probe, 0, &why);
    if (need == 0 || why != PROVEN_SYS_FS_OPEN_OK) {
        res.err = why != PROVEN_SYS_FS_OPEN_OK ? fsi_err(why) : PROVEN_ERR_NOT_FOUND;
        return res;
    }
    proven_size_t cap = (proven_size_t)need + 1u;
    proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, cap, 1u);
    if (!proven_is_ok(m.err)) { res.err = m.err; return res; }
    char *buf = (char *)m.value.ptr;
    size_t got = proven_sys_fs_known_dir((proven_sys_fs_known_dir_t)kind, buf, (size_t)need, &why);
    if (got == 0 || got > need || why != PROVEN_SYS_FS_OPEN_OK) {
        alloc.free_fn(alloc.ctx, buf);
        res.err = why != PROVEN_SYS_FS_OPEN_OK ? fsi_err(why) : PROVEN_ERR_IO;
        return res;
    }
    buf[got] = '\0';
    proven_u8str_view_t v = { .ptr = (const proven_byte_t *)buf, .size = (proven_size_t)got };
    proven_result_u8str_t u = (proven_utf8_validate(v, NULL) == PROVEN_OK)
        ? proven_u8str_create_from_view(alloc, v)
        : (proven_result_u8str_t){ .err = PROVEN_ERR_INVALID_ENCODING };
    alloc.free_fn(alloc.ctx, buf);
    return u;
}

proven_err_t proven_fs_is_remote(proven_allocator_t scratch, proven_u8str_view_t path, bool *out_remote) {
    if (!out_remote) return PROVEN_ERR_INVALID_ARG;
    *out_remote = false;
    char *cpath = NULL;
    proven_err_t e = text_to_cstr(scratch, path, &cpath);
    if (!proven_is_ok(e)) return e;
    proven_sys_fs_open_result_t why = proven_sys_fs_is_remote(cpath, out_remote);
    fsi_cstr_free(scratch, cpath);
    return fsi_err(why);
}

proven_result_u8str_t proven_fs_absolute(proven_allocator_t alloc, proven_u8str_view_t path) {
    proven_result_u8str_t res = {0};
    char *cpath = NULL;
    proven_err_t e = text_to_cstr(alloc, path, &cpath);
    if (!proven_is_ok(e)) { res.err = e; return res; }

    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    char probe[1] = {0};
    size_t need = proven_sys_fs_absolute(cpath, probe, 0, &why);
    if (need == 0 || why != PROVEN_SYS_FS_OPEN_OK) {
        fsi_cstr_free(alloc, cpath);
        res.err = why != PROVEN_SYS_FS_OPEN_OK ? fsi_err(why) : PROVEN_ERR_IO;
        return res;
    }
    proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, (proven_size_t)need + 1u, 1u);
    if (!proven_is_ok(m.err)) {
        fsi_cstr_free(alloc, cpath);
        res.err = m.err;
        return res;
    }
    char *raw = (char *)m.value.ptr;
    size_t got = proven_sys_fs_absolute(cpath, raw, (size_t)need, &why);
    fsi_cstr_free(alloc, cpath);
    if (got == 0 || got > need || why != PROVEN_SYS_FS_OPEN_OK) {
        alloc.free_fn(alloc.ctx, raw);
        res.err = why != PROVEN_SYS_FS_OPEN_OK ? fsi_err(why) : PROVEN_ERR_IO;
        return res;
    }
    raw[got] = '\0';
    proven_u8str_t norm = {0};
    e = proven_path_normalize(alloc, (proven_u8str_view_t){ (const proven_byte_t *)raw, (proven_size_t)got },
                              FSI_PATH_STYLE, 0u, &norm);
    alloc.free_fn(alloc.ctx, raw);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &norm);
        res.err = e;
        return res;
    }
    res.err = PROVEN_OK;
    res.value = norm;
    return res;
}

/* --- 2. Single-Pass Listings & Index Sort / Filter ------------------------ */

typedef struct {
    proven_byte_t *slab;
    proven_size_t  len;
    proven_size_t  cap;
    proven_size_t *name_offs;
    proven_size_t  offs_cap;
} listing_slab_t;

static unsigned int sys_dir_flags_from_pub(proven_u32 f) {
    unsigned int out = 0u;
    if (f & PROVEN_FS_DIR_OPT_TIMES)   out |= PROVEN_SYS_FS_DIR_OPT_TIMES;
    if (f & PROVEN_FS_DIR_OPT_SIZE)    out |= PROVEN_SYS_FS_DIR_OPT_SIZE;
    if (f & PROVEN_FS_DIR_OPT_ATTRS)   out |= PROVEN_SYS_FS_DIR_OPT_ATTRS;
    if (f & PROVEN_FS_DIR_OPT_OBJ_ID)  out |= PROVEN_SYS_FS_DIR_OPT_OBJ_ID;
    if (f & PROVEN_FS_DIR_OPT_FOLLOW)  out |= PROVEN_SYS_FS_DIR_OPT_FOLLOW;
    if (f & PROVEN_FS_DIR_OPT_ON_DISK) out |= PROVEN_SYS_FS_DIR_OPT_ON_DISK;
    return out;
}

static void fill_item_from_sys(proven_fs_item_t *it, const proven_sys_dir_entry_t *e, proven_u32 flags,
                               proven_size_t depth) {
    *it = (proven_fs_item_t){0};
    it->type = e->is_dir ? PROVEN_FS_TYPE_DIR : (e->is_regular ? PROVEN_FS_TYPE_FILE : PROVEN_FS_TYPE_OTHER);
    it->is_symlink = e->is_symlink;
    it->depth = depth;
    if ((flags & PROVEN_FS_DIR_OPT_SIZE) && it->type == PROVEN_FS_TYPE_FILE) {
        it->present |= PROVEN_FS_ITEM_HAS_SIZE;
        it->size = e->file_size ? (proven_u64)e->file_size : (proven_u64)e->size;
    }
    if ((flags & PROVEN_FS_DIR_OPT_TIMES) && e->has_times) {
        it->present |= PROVEN_FS_ITEM_HAS_TIMES;
        it->mtime = (proven_i64)e->mtime;
        it->ctime = (proven_i64)e->ctime;
        it->atime = (proven_i64)e->atime;
        it->mtime_ns = (proven_u32)e->mtime_ns;
        it->ctime_ns = (proven_u32)e->ctime_ns;
        it->atime_ns = (proven_u32)e->atime_ns;
    }
    if (flags & PROVEN_FS_DIR_OPT_ATTRS) {
        it->present |= PROVEN_FS_ITEM_HAS_ATTRS;
        it->attrs = (proven_u32)e->attrs;
        it->attrs_supported = (proven_u32)e->attrs_supported;
    }
    if ((flags & PROVEN_FS_DIR_OPT_ON_DISK) && e->has_on_disk) {
        it->present |= PROVEN_FS_ITEM_HAS_ON_DISK;
        it->on_disk_bytes = (proven_u64)e->on_disk_bytes;
    }
    if (flags & PROVEN_FS_DIR_OPT_OBJ_ID) {
        it->present |= PROVEN_FS_ITEM_HAS_OBJ_ID;
        it->id.volume_id = (proven_u64)e->dev;
        it->id.file_id_lo = (proven_u64)e->ino;
        it->id.file_id_hi = (proven_u64)e->file_id_hi;
        it->id.nlink = 0u;
        it->id.reliable = e->obj_id_reliable;
    }
}

static proven_err_t read_listing_handle_slab(proven_allocator_t alloc, proven_sys_dir_handle_t dh,
                                             proven_u32 dir_flags, proven_fs_listing_t *out) {
    proven_size_t cap = 0, count = 0, bad = 0;
    proven_fs_item_t *items = NULL;
    listing_slab_t *meta = NULL;

    proven_result_mem_mut_t mm = alloc.alloc_fn(alloc.ctx, sizeof(listing_slab_t), _Alignof(listing_slab_t));
    if (!proven_is_ok(mm.err)) return mm.err;
    meta = (listing_slab_t *)(void *)mm.value.ptr;
    *meta = (listing_slab_t){0};

    unsigned int sys_flags = sys_dir_flags_from_pub(dir_flags);
    proven_sys_dir_entry_t de;
    int step = 0;
    proven_err_t err = PROVEN_OK;
    while ((step = proven_sys_fs_dir_step_ex(dh, sys_flags, &de)) > 0) {
        proven_u8str_view_t nv = {0};
        if (step != 2 && de.name) nv = (proven_u8str_view_t){ .ptr = (const proven_byte_t *)de.name, .size = (proven_size_t)de.name_len };
        if (!nv.ptr || proven_utf8_validate(nv, NULL) != PROVEN_OK) {
            if (dir_flags & PROVEN_FS_DIR_OPT_SKIP_BAD_NAMES) { ++bad; continue; }
            err = PROVEN_ERR_INVALID_ENCODING;
            goto fail;
        }

        if (count == cap) {
            proven_size_t ncap = cap ? cap * 2u : 32u;
            proven_size_t ibytes = 0, obytes = 0;
            if (PROVEN_CKD_MUL(&ibytes, ncap, sizeof(proven_fs_item_t)) ||
                PROVEN_CKD_MUL(&obytes, ncap, sizeof(proven_size_t))) {
                err = PROVEN_ERR_OVERFLOW; goto fail;
            }
            proven_result_mem_mut_t ri = alloc.realloc_fn(alloc.ctx, items, cap * sizeof(proven_fs_item_t),
                                                          ibytes, _Alignof(proven_fs_item_t));
            if (!proven_is_ok(ri.err)) { err = ri.err; goto fail; }
            items = (proven_fs_item_t *)(void *)ri.value.ptr;

            proven_result_mem_mut_t ro = alloc.realloc_fn(alloc.ctx, meta->name_offs, meta->offs_cap * sizeof(proven_size_t),
                                                          obytes, _Alignof(proven_size_t));
            if (!proven_is_ok(ro.err)) { err = ro.err; goto fail; }
            meta->name_offs = (proven_size_t *)(void *)ro.value.ptr;
            meta->offs_cap = ncap;
            cap = ncap;
        }

        proven_size_t n1 = 0, need = 0;
        if (PROVEN_CKD_ADD(&n1, nv.size, 1u) || PROVEN_CKD_ADD(&need, meta->len, n1)) {
            err = PROVEN_ERR_OVERFLOW; goto fail;
        }
        if (need > meta->cap) {
            proven_size_t scap = meta->cap ? meta->cap : 1024u;
            while (scap < need) {
                if (scap > PROVEN_SIZE_MAX / 2u) { scap = need; break; }
                scap *= 2u;
            }
            proven_result_mem_mut_t rs = alloc.realloc_fn(alloc.ctx, meta->slab, meta->cap, scap, 1u);
            if (!proven_is_ok(rs.err)) { err = rs.err; goto fail; }
            meta->slab = (proven_byte_t *)rs.value.ptr;
            meta->cap = scap;
        }

        meta->name_offs[count] = meta->len;
        if (nv.size > 0) memcpy(meta->slab + meta->len, nv.ptr, nv.size);
        meta->slab[meta->len + nv.size] = '\0';
        meta->len += n1;

        fill_item_from_sys(&items[count], &de, dir_flags, 0u);
        items[count].name.size = nv.size;
        count++;
    }
    if (step < 0) { err = PROVEN_ERR_IO; goto fail; }

    for (proven_size_t i = 0; i < count; ++i) {
        items[i].name.ptr = meta->slab + meta->name_offs[i];
    }
    if (meta->name_offs) { alloc.free_fn(alloc.ctx, meta->name_offs); meta->name_offs = NULL; meta->offs_cap = 0; }
    out->items = items;
    out->count = count;
    out->cap = cap;
    out->bad_names = bad;
    out->internal = meta;
    out->arena_backed = false;
    return PROVEN_OK;

fail:
    if (items) alloc.free_fn(alloc.ctx, items);
    if (meta) {
        if (meta->slab) alloc.free_fn(alloc.ctx, meta->slab);
        if (meta->name_offs) alloc.free_fn(alloc.ctx, meta->name_offs);
        alloc.free_fn(alloc.ctx, meta);
    }
    return err;
}

proven_err_t proven_fs_listing_read(proven_allocator_t alloc, proven_u8str_view_t dir_path,
                                    proven_u32 dir_flags, proven_fs_listing_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_listing_t){0};
    proven_result_dirh_t dr = proven_fs_dirh_open(alloc, dir_path);
    if (!proven_is_ok(dr.err)) return dr.err;
    proven_err_t e = proven_fs_listing_read_dirh(alloc, dr.value, dir_flags, out);
    proven_fs_dirh_close(dr.value);
    return e;
}

proven_err_t proven_fs_listing_read_dirh(proven_allocator_t alloc, proven_fs_dirh_t dir,
                                         proven_u32 dir_flags, proven_fs_listing_t *out) {
    if (!proven_alloc_is_valid(alloc) || !FSI_DIRH_OK(dir) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_listing_t){0};
    proven_sys_dir_handle_t dh = proven_sys_fs_dir_open_dirh(FSI_DIRH_SYS(dir));
    if (!dh.internal) return PROVEN_ERR_IO;
    proven_err_t e = read_listing_handle_slab(alloc, dh, dir_flags, out);
    proven_sys_fs_dir_close(dh);
    return e;
}

proven_err_t proven_fs_listing_read_scoped(proven_allocator_t alloc, const proven_fs_scope_t *scope,
                                           proven_u8str_view_t rel_dir, proven_u32 dir_flags,
                                           proven_fs_listing_t *out, proven_fs_deny_reason_t *deny) {
    if (deny) *deny = (proven_fs_deny_reason_t){0};
    if (!proven_alloc_is_valid(alloc) || !scope || !FSI_DIRH_OK(scope->root) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_listing_t){0};
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_READ)) {
        if (deny) *deny = (proven_fs_deny_reason_t){ PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION };
        return PROVEN_ERR_PERMISSION;
    }
    bool is_self = (rel_dir.size == 0) || (rel_dir.size == 1u && rel_dir.ptr && rel_dir.ptr[0] == '.');
    if (is_self) {
        return proven_fs_listing_read_dirh(alloc, scope->root, dir_flags, out);
    }
    proven_result_dirh_t dr = proven_fs_scope_open_dir(scope, rel_dir, deny);
    if (!proven_is_ok(dr.err)) return dr.err;
    proven_err_t e = proven_fs_listing_read_dirh(alloc, dr.value, dir_flags, out);
    proven_fs_dirh_close(dr.value);
    if (!proven_is_ok(e) && deny && deny->err == PROVEN_OK) deny->err = e;
    return e;
}

proven_err_t proven_fs_listing_read_arena(proven_arena_t *arena, proven_u8str_view_t dir_path,
                                          proven_u32 dir_flags, proven_fs_listing_t *out) {
    if (!arena || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_listing_t){0};
    if (dir_path.size > 0 && dir_path.ptr && proven_utf8_validate(dir_path, NULL) != PROVEN_OK) return PROVEN_ERR_INVALID_ENCODING;
    const proven_err_t e = proven_fs_listing_read(proven_arena_as_allocator(arena), dir_path, dir_flags, out);
    if (!proven_is_ok(e)) return e;
    out->internal = NULL;                             /* the arena's to free, with all the rest */
    out->arena_backed = true;
    return PROVEN_OK;
}

void proven_fs_listing_destroy(proven_allocator_t alloc, proven_fs_listing_t *listing) {
    if (!listing) return;
    if (!listing->arena_backed && proven_alloc_is_valid(alloc)) {
        if (listing->items) alloc.free_fn(alloc.ctx, listing->items);
        if (listing->internal) {
            listing_slab_t *meta = (listing_slab_t *)listing->internal;
            if (meta->slab) alloc.free_fn(alloc.ctx, meta->slab);
            if (meta->name_offs) alloc.free_fn(alloc.ctx, meta->name_offs);
            alloc.free_fn(alloc.ctx, meta);
        }
    }
    *listing = (proven_fs_listing_t){0};
}

/* --- Index sorting & filtering ------------------------------------------- */

static proven_byte_t ascii_lower(proven_byte_t b) {
    return (b >= 'A' && b <= 'Z') ? (proven_byte_t)(b - 'A' + 'a') : b;
}

static int cmp_u8_lex(proven_u8str_view_t a, proven_u8str_view_t b, bool ci) {
    proven_size_t m = a.size < b.size ? a.size : b.size;
    for (proven_size_t i = 0; i < m; ++i) {
        proven_byte_t ca = ci ? ascii_lower(a.ptr[i]) : a.ptr[i];
        proven_byte_t cb = ci ? ascii_lower(b.ptr[i]) : b.ptr[i];
        if (ca < cb) return -1;
        if (ca > cb) return 1;
    }
    if (a.size < b.size) return -1;
    if (a.size > b.size) return 1;
    return 0;
}

static proven_u8str_view_t name_ext_view(proven_u8str_view_t name, proven_fs_type_t type) {
    if (type == PROVEN_FS_TYPE_DIR || name.size == 0) return (proven_u8str_view_t){0};
    for (proven_size_t i = name.size; i > 0; --i) {
        proven_byte_t c = name.ptr[i - 1u];
        if (c == '.') {
            if (i - 1u == 0u) return (proven_u8str_view_t){0};
            return (proven_u8str_view_t){ .ptr = name.ptr + i, .size = name.size - i };
        }
    }
    return (proven_u8str_view_t){0};
}

static int cmp_listing_indices(const proven_fs_listing_t *listing, proven_fs_sort_opts_t opts,
                               proven_size_t ia, proven_size_t ib) {
    if (ia == ib) return 0;
    const proven_fs_item_t *a = &listing->items[ia];
    const proven_fs_item_t *b = &listing->items[ib];
    if (opts.folders_first) {
        bool da = (a->type == PROVEN_FS_TYPE_DIR);
        bool db = (b->type == PROVEN_FS_TYPE_DIR);
        if (da != db) return da ? -1 : 1;
    }
    int r = 0;
    switch (opts.key) {
        case PROVEN_FS_SORT_NAME:
            r = cmp_u8_lex(a->name, b->name, false);
            break;
        case PROVEN_FS_SORT_NAME_CI:
            r = cmp_u8_lex(a->name, b->name, true);
            break;
        case PROVEN_FS_SORT_SIZE:
            r = (a->size < b->size) ? -1 : (a->size > b->size ? 1 : 0);
            break;
        case PROVEN_FS_SORT_MTIME:
            if (a->mtime != b->mtime) r = (a->mtime < b->mtime) ? -1 : 1;
            else r = (a->mtime_ns < b->mtime_ns) ? -1 : (a->mtime_ns > b->mtime_ns ? 1 : 0);
            break;
        case PROVEN_FS_SORT_CTIME:
            if (a->ctime != b->ctime) r = (a->ctime < b->ctime) ? -1 : 1;
            else r = (a->ctime_ns < b->ctime_ns) ? -1 : (a->ctime_ns > b->ctime_ns ? 1 : 0);
            break;
        case PROVEN_FS_SORT_EXT: {
            proven_u8str_view_t ea = name_ext_view(a->name, a->type);
            proven_u8str_view_t eb = name_ext_view(b->name, b->type);
            r = cmp_u8_lex(ea, eb, true);
            break;
        }
        case PROVEN_FS_SORT_TYPE:
            r = ((int)a->type < (int)b->type) ? -1 : ((int)a->type > (int)b->type ? 1 : 0);
            break;
        default:
            r = 0;
            break;
    }
    if (r == 0) r = cmp_u8_lex(a->name, b->name, false);
    if (opts.descending) r = -r;
    if (r == 0) r = (ia < ib) ? -1 : 1;
    return r;
}

static void idx_swap(proven_size_t *a, proven_size_t *b) {
    proven_size_t t = *a;
    *a = *b;
    *b = t;
}

static void idx_insert_sort(const proven_fs_listing_t *l, proven_fs_sort_opts_t opts,
                            proven_size_t *arr, proven_size_t lo, proven_size_t hi) {
    for (proven_size_t i = lo + 1u; i < hi; ++i) {
        proven_size_t key = arr[i];
        proven_size_t j = i;
        while (j > lo && cmp_listing_indices(l, opts, arr[j - 1u], key) > 0) {
            arr[j] = arr[j - 1u];
            --j;
        }
        arr[j] = key;
    }
}

static void idx_sift_down(const proven_fs_listing_t *l, proven_fs_sort_opts_t opts,
                          proven_size_t *arr, proven_size_t base, proven_size_t n, proven_size_t i) {
    for (;;) {
        proven_size_t left = 2u * i + 1u;
        if (left >= n) break;
        proven_size_t best = left;
        proven_size_t right = left + 1u;
        if (right < n && cmp_listing_indices(l, opts, arr[base + right], arr[base + left]) > 0) {
            best = right;
        }
        if (cmp_listing_indices(l, opts, arr[base + i], arr[base + best]) >= 0) break;
        idx_swap(&arr[base + i], &arr[base + best]);
        i = best;
    }
}

static void idx_heapsort(const proven_fs_listing_t *l, proven_fs_sort_opts_t opts,
                         proven_size_t *arr, proven_size_t lo, proven_size_t hi) {
    proven_size_t n = hi - lo;
    for (proven_size_t i = n / 2u; i > 0; --i) {
        idx_sift_down(l, opts, arr, lo, n, i - 1u);
    }
    for (proven_size_t end = n; end > 1u; --end) {
        idx_swap(&arr[lo], &arr[lo + end - 1u]);
        idx_sift_down(l, opts, arr, lo, end - 1u, 0u);
    }
}

static void idx_introsort(const proven_fs_listing_t *l, proven_fs_sort_opts_t opts,
                          proven_size_t *arr, proven_size_t lo, proven_size_t hi, proven_size_t depth) {
    while (hi - lo > 16u) {
        if (depth == 0u) {
            idx_heapsort(l, opts, arr, lo, hi);
            return;
        }
        --depth;
        proven_size_t mid = lo + (hi - lo) / 2u;
        proven_size_t last = hi - 1u;
        if (cmp_listing_indices(l, opts, arr[mid], arr[lo]) < 0) idx_swap(&arr[lo], &arr[mid]);
        if (cmp_listing_indices(l, opts, arr[last], arr[lo]) < 0) idx_swap(&arr[lo], &arr[last]);
        if (cmp_listing_indices(l, opts, arr[last], arr[mid]) < 0) idx_swap(&arr[mid], &arr[last]);
        proven_size_t pivot = arr[mid];
        proven_size_t lt = lo, i = lo, gt = hi;
        while (i < gt) {
            int c = cmp_listing_indices(l, opts, arr[i], pivot);
            if (c < 0) idx_swap(&arr[lt++], &arr[i++]);
            else if (c > 0) idx_swap(&arr[i], &arr[--gt]);
            else ++i;
        }
        if ((lt - lo) < (hi - gt)) {
            idx_introsort(l, opts, arr, lo, lt, depth);
            lo = gt;
        } else {
            idx_introsort(l, opts, arr, gt, hi, depth);
            hi = lt;
        }
    }
    idx_insert_sort(l, opts, arr, lo, hi);
}

proven_err_t proven_fs_listing_sort_indices(const proven_fs_listing_t *listing, proven_fs_sort_opts_t opts,
                                            proven_size_t *order, proven_size_t order_cap,
                                            proven_size_t *out_count) {
    if (!listing || !out_count) return PROVEN_ERR_INVALID_ARG;
    *out_count = 0;
    if (listing->count == 0) return PROVEN_OK;
    if (!order || order_cap < listing->count) return PROVEN_ERR_OUT_OF_BOUNDS;
    for (proven_size_t i = 0; i < listing->count; ++i) order[i] = i;
    proven_size_t d = 0, n = listing->count;
    while (n > 1u) { n >>= 1u; d += 2u; }
    idx_introsort(listing, opts, order, 0u, listing->count, d);
    *out_count = listing->count;
    return PROVEN_OK;
}

proven_err_t proven_fs_listing_filter_indices(const proven_fs_listing_t *listing,
                                              proven_fs_item_filter_fn pred, void *ctx,
                                              proven_size_t *order, proven_size_t order_cap,
                                              proven_size_t *out_count) {
    if (!listing || !out_count) return PROVEN_ERR_INVALID_ARG;
    *out_count = 0;
    if (listing->count == 0) return PROVEN_OK;
    proven_size_t matched = 0;
    for (proven_size_t i = 0; i < listing->count; ++i) {
        if (!pred || pred(ctx, &listing->items[i])) {
            if (!order || matched >= order_cap) {
                *out_count = matched;
                return PROVEN_ERR_OUT_OF_BOUNDS;
            }
            order[matched++] = i;
        }
    }
    *out_count = matched;
    return PROVEN_OK;
}

/* --- 3. Scoped Recursive Walker & Subtree Usage --------------------------- */

typedef struct {
    proven_fs_dirh_t        dirh;
    proven_sys_dir_handle_t dh;
    proven_fs_obj_id_t      id;
    proven_size_t           rel_prefix_len;
} walk_frame_t;

typedef struct {
    proven_allocator_t          alloc;
    const proven_fs_scope_t    *scope;
    proven_fs_tree_walk_opts_t  opts;
    proven_fs_deny_reason_t    *deny;
    walk_frame_t                frames[PROVEN_FS_WALK_DEPTH_LIMIT + 1u];
    proven_size_t               top;
    proven_byte_t              *rel_buf;
    proven_size_t               rel_cap;
    proven_size_t               pending_rel_len;
    proven_size_t               pending_name_off;
    proven_size_t               pending_name_len;
    bool                        pending_enter;
    bool                        pending_is_symlink;
    proven_time_t               start_ns;
    bool                        done;
} tree_walk_impl_t;

static proven_err_t tw_ensure_rel_cap(tree_walk_impl_t *w, proven_size_t need) {
    if (need <= w->rel_cap) return PROVEN_OK;
    proven_size_t ncap = w->rel_cap ? w->rel_cap : 1024u;
    while (ncap < need) {
        if (ncap > PROVEN_SIZE_MAX / 2u) { ncap = need; break; }
        ncap *= 2u;
    }
    proven_result_mem_mut_t mr = w->alloc.realloc_fn(w->alloc.ctx, w->rel_buf, w->rel_cap, ncap, 1u);
    if (!proven_is_ok(mr.err)) return mr.err;
    w->rel_buf = (proven_byte_t *)mr.value.ptr;
    w->rel_cap = ncap;
    return PROVEN_OK;
}

static bool tw_cycle_seen(const tree_walk_impl_t *w, proven_fs_obj_id_t id) {
    if (!id.reliable) return false;
    for (proven_size_t i = 0; i <= w->top; ++i) {
        if (proven_fs_obj_id_eq(w->frames[i].id, id)) return true;
    }
    return false;
}

proven_fs_tree_walk_opts_t proven_fs_tree_walk_opts_default(void) {
    return (proven_fs_tree_walk_opts_t){
        .max_depth = PROVEN_FS_WALK_UNLIMITED,
        .dir_flags = PROVEN_FS_DIR_OPT_TIMES | PROVEN_FS_DIR_OPT_SIZE |
                     PROVEN_FS_DIR_OPT_ATTRS | PROVEN_FS_DIR_OPT_OBJ_ID,
        .stay_on_device = true,
        .follow_symlinks = false,
        .budget_ms = 0u,
        .cancel = NULL
    };
}

proven_result_tree_walk_t proven_fs_tree_walk_open_scoped(proven_allocator_t alloc,
                                                          const proven_fs_scope_t *scope,
                                                          proven_u8str_view_t rel_root,
                                                          const proven_fs_tree_walk_opts_t *opts,
                                                          proven_fs_deny_reason_t *deny) {
    proven_result_tree_walk_t res = {0};
    if (deny) *deny = (proven_fs_deny_reason_t){0};
    if (!proven_alloc_is_valid(alloc) || !scope || !FSI_DIRH_OK(scope->root)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_READ)) {
        if (deny) *deny = (proven_fs_deny_reason_t){ PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION };
        res.err = PROVEN_ERR_PERMISSION;
        return res;
    }

    proven_fs_tree_walk_opts_t eff = opts ? *opts : proven_fs_tree_walk_opts_default();
    if (scope->policy.rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) eff.stay_on_device = true;
    if (scope->policy.rules & PROVEN_FS_RULE_NO_SYMLINKS) eff.follow_symlinks = false;

    proven_result_mem_mut_t wm = alloc.alloc_fn(alloc.ctx, sizeof(tree_walk_impl_t), _Alignof(tree_walk_impl_t));
    if (!proven_is_ok(wm.err)) { res.err = wm.err; return res; }
    tree_walk_impl_t *w = (tree_walk_impl_t *)(void *)wm.value.ptr;
    *w = (tree_walk_impl_t){
        .alloc = alloc,
        .scope = scope,
        .opts = eff,
        .deny = deny,
        .top = 0u,
        .start_ns = proven_time_monotonic_now()
    };

    bool self_root = (rel_root.size == 0u) || (rel_root.size == 1u && rel_root.ptr && rel_root.ptr[0] == '.');
    proven_fs_dirh_t root_dh = {0};
    proven_u8str_t norm_rel = {0};
    if (self_root) {
        proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
        proven_sys_dirh_t d = proven_sys_fs_dirh_dup(FSI_DIRH_SYS(scope->root), &why);
        if (!proven_sys_fs_dirh_valid(d)) {
            alloc.free_fn(alloc.ctx, w);
            res.err = fsi_err(why);
            return res;
        }
        root_dh = fsi_dirh(d);
    } else {
        proven_result_dirh_t dr = proven_fs_scope_open_dir(scope, rel_root, deny);
        if (!proven_is_ok(dr.err)) {
            alloc.free_fn(alloc.ctx, w);
            res.err = dr.err;
            return res;
        }
        root_dh = dr.value;
        if (!proven_is_ok(proven_path_normalize(alloc, rel_root, PROVEN_PATH_STYLE_POSIX, 0u, &norm_rel))) {
            proven_fs_dirh_close(root_dh);
            alloc.free_fn(alloc.ctx, w);
            res.err = PROVEN_ERR_INVALID_ARG;
            return res;
        }
    }

    proven_fs_obj_id_t rid = {0};
    proven_err_t ie = proven_fs_obj_id_dirh(root_dh, &rid);
    if (!proven_is_ok(ie)) {
        proven_u8str_destroy(alloc, &norm_rel);
        proven_fs_dirh_close(root_dh);
        alloc.free_fn(alloc.ctx, w);
        res.err = ie;
        return res;
    }

    proven_sys_dir_handle_t iter = proven_sys_fs_dir_open_dirh(FSI_DIRH_SYS(root_dh));
    if (!iter.internal) {
        proven_u8str_destroy(alloc, &norm_rel);
        proven_fs_dirh_close(root_dh);
        alloc.free_fn(alloc.ctx, w);
        res.err = PROVEN_ERR_IO;
        return res;
    }

    proven_u8str_view_t nrv = proven_u8str_as_view(&norm_rel);
    proven_err_t ce = tw_ensure_rel_cap(w, nrv.size + 256u);
    if (!proven_is_ok(ce)) {
        proven_u8str_destroy(alloc, &norm_rel);
        proven_sys_fs_dir_close(iter);
        proven_fs_dirh_close(root_dh);
        alloc.free_fn(alloc.ctx, w);
        res.err = ce;
        return res;
    }
    if (nrv.size > 0u) memcpy(w->rel_buf, nrv.ptr, nrv.size);
    w->rel_buf[nrv.size] = '\0';
    proven_u8str_destroy(alloc, &norm_rel);

    w->frames[0] = (walk_frame_t){
        .dirh = root_dh,
        .dh = iter,
        .id = rid,
        .rel_prefix_len = nrv.size
    };
    res.err = PROVEN_OK;
    res.value.internal = w;
    return res;
}

static proven_err_t tw_try_enter_pending(tree_walk_impl_t *w, proven_fs_item_t *out_item) {
    w->pending_enter = false;
    if (w->top >= PROVEN_FS_WALK_DEPTH_LIMIT) {
        *out_item = (proven_fs_item_t){
            .name = { .ptr = w->rel_buf + w->pending_name_off, .size = w->pending_name_len },
            .rel_path = { .ptr = w->rel_buf, .size = w->pending_rel_len },
            .type = PROVEN_FS_TYPE_DIR,
            .present = PROVEN_FS_ITEM_HAS_REL_PATH,
            .depth = w->top,
            .is_symlink = w->pending_is_symlink
        };
        return PROVEN_ERR_OUT_OF_BOUNDS;
    }

    proven_fs_scope_t step_scope = {
        .root = w->frames[w->top].dirh,
        .policy = w->scope->policy,
        .root_id = w->scope->root_id
    };
    if (w->opts.stay_on_device) step_scope.policy.rules |= PROVEN_FS_RULE_NO_CROSS_MOUNT;
    if (w->opts.follow_symlinks && !(w->scope->policy.rules & PROVEN_FS_RULE_NO_SYMLINKS)) {
        step_scope.policy.rules &= ~(PROVEN_FS_RULE_NO_SYMLINKS | PROVEN_FS_RULE_NO_REPARSE_ALL);
    }

    proven_u8str_view_t cname = {
        .ptr = w->rel_buf + w->pending_name_off,
        .size = w->pending_name_len
    };
    proven_result_dirh_t dr = proven_fs_scope_open_dir(&step_scope, cname, w->deny);
    if (!proven_is_ok(dr.err)) {
        *out_item = (proven_fs_item_t){
            .name = cname,
            .rel_path = { .ptr = w->rel_buf, .size = w->pending_rel_len },
            .type = PROVEN_FS_TYPE_DIR,
            .present = PROVEN_FS_ITEM_HAS_REL_PATH,
            .depth = w->top,
            .is_symlink = w->pending_is_symlink
        };
        return dr.err;
    }

    proven_fs_obj_id_t cid = {0};
    proven_err_t ie = proven_fs_obj_id_dirh(dr.value, &cid);
    if (!proven_is_ok(ie)) {
        proven_fs_dirh_close(dr.value);
        *out_item = (proven_fs_item_t){
            .name = cname,
            .rel_path = { .ptr = w->rel_buf, .size = w->pending_rel_len },
            .type = PROVEN_FS_TYPE_DIR,
            .present = PROVEN_FS_ITEM_HAS_REL_PATH,
            .depth = w->top,
            .is_symlink = w->pending_is_symlink
        };
        return ie;
    }
    if (tw_cycle_seen(w, cid)) {
        proven_fs_dirh_close(dr.value);
        return PROVEN_OK;
    }

    proven_sys_dir_handle_t iter = proven_sys_fs_dir_open_dirh(FSI_DIRH_SYS(dr.value));
    if (!iter.internal) {
        proven_fs_dirh_close(dr.value);
        *out_item = (proven_fs_item_t){
            .name = cname,
            .rel_path = { .ptr = w->rel_buf, .size = w->pending_rel_len },
            .type = PROVEN_FS_TYPE_DIR,
            .present = PROVEN_FS_ITEM_HAS_REL_PATH,
            .depth = w->top,
            .is_symlink = w->pending_is_symlink
        };
        return PROVEN_ERR_IO;
    }

    w->top++;
    w->frames[w->top] = (walk_frame_t){
        .dirh = dr.value,
        .dh = iter,
        .id = cid,
        .rel_prefix_len = w->pending_rel_len
    };
    return PROVEN_OK;
}

proven_err_t proven_fs_tree_walk_next(proven_fs_tree_walk_t *walk, proven_fs_item_t *out_item) {
    if (!walk || !walk->internal || !out_item) return PROVEN_ERR_INVALID_ARG;
    *out_item = (proven_fs_item_t){0};
    tree_walk_impl_t *w = (tree_walk_impl_t *)walk->internal;
    if (w->done) return PROVEN_ERR_EOF;

    if (w->opts.cancel && *w->opts.cancel) {
        w->done = true;
        return PROVEN_ERR_CANCELLED;
    }
    if (w->opts.budget_ms > 0u) {
        proven_time_t now = proven_time_monotonic_now();
        proven_u64 elapsed_ns = (now > w->start_ns) ? (proven_u64)(now - w->start_ns) : 0u;
        if (elapsed_ns / 1000000u >= w->opts.budget_ms) {
            w->done = true;
            return PROVEN_ERR_TIMEOUT;
        }
    }

    if (w->pending_enter) {
        proven_err_t ee = tw_try_enter_pending(w, out_item);
        if (!proven_is_ok(ee)) return ee;
    }

    unsigned int sys_flags = sys_dir_flags_from_pub(w->opts.dir_flags);
    if (w->opts.follow_symlinks && !(w->scope->policy.rules & PROVEN_FS_RULE_NO_SYMLINKS)) {
        sys_flags |= PROVEN_SYS_FS_DIR_OPT_FOLLOW;
    } else {
        sys_flags &= ~(unsigned int)PROVEN_SYS_FS_DIR_OPT_FOLLOW;
    }

    for (;;) {
        if (w->opts.cancel && *w->opts.cancel) {
            w->done = true;
            return PROVEN_ERR_CANCELLED;
        }
        walk_frame_t *fr = &w->frames[w->top];
        proven_sys_dir_entry_t de;
        int rc = proven_sys_fs_dir_step_ex(fr->dh, sys_flags, &de);
        if (rc == 0) {
            proven_sys_fs_dir_close(fr->dh);
            proven_fs_dirh_close(fr->dirh);
            fr->dh.internal = NULL;
            fr->dirh = (proven_fs_dirh_t){0};
            if (w->top == 0u) {
                w->done = true;
                return PROVEN_ERR_EOF;
            }
            w->top--;
            continue;
        }
        if (rc < 0) {
            w->rel_buf[fr->rel_prefix_len] = '\0';
            *out_item = (proven_fs_item_t){
                .rel_path = { .ptr = w->rel_buf, .size = fr->rel_prefix_len },
                .type = PROVEN_FS_TYPE_DIR,
                .present = PROVEN_FS_ITEM_HAS_REL_PATH,
                .depth = w->top
            };
            proven_sys_fs_dir_close(fr->dh);
            proven_fs_dirh_close(fr->dirh);
            fr->dh.internal = NULL;
            fr->dirh = (proven_fs_dirh_t){0};
            if (w->top == 0u) w->done = true;
            else w->top--;
            return PROVEN_ERR_IO;
        }
        if (rc == 2 || !de.name ||
            proven_utf8_validate((proven_u8str_view_t){ (const proven_byte_t *)de.name, (proven_size_t)de.name_len }, NULL) != PROVEN_OK) {
            w->rel_buf[fr->rel_prefix_len] = '\0';
            *out_item = (proven_fs_item_t){
                .rel_path = { .ptr = w->rel_buf, .size = fr->rel_prefix_len },
                .type = PROVEN_FS_TYPE_OTHER,
                .present = PROVEN_FS_ITEM_HAS_REL_PATH,
                .depth = w->top
            };
            return PROVEN_ERR_INVALID_ENCODING;
        }

        proven_size_t pfx = fr->rel_prefix_len;
        proven_size_t sep = (pfx > 0u) ? 1u : 0u;
        proven_size_t nlen = (proven_size_t)de.name_len;
        proven_size_t need = 0, full_len = 0;
        if (PROVEN_CKD_ADD(&full_len, pfx + sep, nlen) || PROVEN_CKD_ADD(&need, full_len, 1u)) {
            return PROVEN_ERR_OVERFLOW;
        }
        proven_err_t ce = tw_ensure_rel_cap(w, need);
        if (!proven_is_ok(ce)) return ce;
        if (sep) w->rel_buf[pfx] = '/';
        memcpy(w->rel_buf + pfx + sep, de.name, nlen);
        w->rel_buf[full_len] = '\0';

        fill_item_from_sys(out_item, &de, w->opts.dir_flags, w->top);
        out_item->name = (proven_u8str_view_t){ .ptr = w->rel_buf + pfx + sep, .size = nlen };
        out_item->rel_path = (proven_u8str_view_t){ .ptr = w->rel_buf, .size = full_len };
        out_item->present |= PROVEN_FS_ITEM_HAS_REL_PATH;

        bool can_descend = (out_item->type == PROVEN_FS_TYPE_DIR) &&
                           (!de.is_symlink || (w->opts.follow_symlinks && !(w->scope->policy.rules & PROVEN_FS_RULE_NO_SYMLINKS))) &&
                           (w->opts.max_depth == PROVEN_FS_WALK_UNLIMITED || w->top < w->opts.max_depth);
        if (can_descend) {
            w->pending_enter = true;
            w->pending_rel_len = full_len;
            w->pending_name_off = pfx + sep;
            w->pending_name_len = nlen;
            w->pending_is_symlink = de.is_symlink;
        }
        return PROVEN_OK;
    }
}

void proven_fs_tree_walk_skip_subtree(proven_fs_tree_walk_t *walk) {
    if (!walk || !walk->internal) return;
    tree_walk_impl_t *w = (tree_walk_impl_t *)walk->internal;
    w->pending_enter = false;
}

void proven_fs_tree_walk_close(proven_fs_tree_walk_t *walk) {
    if (!walk || !walk->internal) return;
    tree_walk_impl_t *w = (tree_walk_impl_t *)walk->internal;
    for (proven_size_t i = w->top + 1u; i > 0u; --i) {
        walk_frame_t *fr = &w->frames[i - 1u];
        if (fr->dh.internal) { proven_sys_fs_dir_close(fr->dh); fr->dh.internal = NULL; }
        if (FSI_DIRH_OK(fr->dirh)) { proven_fs_dirh_close(fr->dirh); fr->dirh = (proven_fs_dirh_t){0}; }
    }
    if (w->rel_buf) w->alloc.free_fn(w->alloc.ctx, w->rel_buf);
    w->alloc.free_fn(w->alloc.ctx, w);
    walk->internal = NULL;
}

/* --- 4. Subtree Usage & Hardlink-Dedup Set -------------------------------- */

typedef struct {
    proven_u64 vol;
    proven_u64 lo;
    proven_u64 hi;
    bool       used;
} seen_slot_t;

typedef struct {
    proven_allocator_t alloc;
    seen_slot_t       *slots;
    proven_size_t      cap;
    proven_size_t      count;
} id_set_t;

static proven_u64 mix_u64(proven_u64 x) {
    x ^= x >> 33u;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33u;
    x *= 0xc4ceb9fe1a85ec53ULL;
    x ^= x >> 33u;
    return x;
}

static proven_err_t id_set_rehash(id_set_t *s, proven_size_t ncap) {
    proven_size_t bytes = 0;
    if (PROVEN_CKD_MUL(&bytes, ncap, sizeof(seen_slot_t))) return PROVEN_ERR_OVERFLOW;
    proven_result_mem_mut_t mr = s->alloc.alloc_fn(s->alloc.ctx, bytes, _Alignof(seen_slot_t));
    if (!proven_is_ok(mr.err)) return mr.err;
    seen_slot_t *ns = (seen_slot_t *)(void *)mr.value.ptr;
    memset(ns, 0, bytes);
    for (proven_size_t i = 0; i < s->cap; ++i) {
        if (!s->slots[i].used) continue;
        proven_u64 h = mix_u64(s->slots[i].vol ^ (s->slots[i].lo * 0x9e3779b97f4a7c15ULL) ^ s->slots[i].hi);
        proven_size_t idx = (proven_size_t)(h & (proven_u64)(ncap - 1u));
        while (ns[idx].used) idx = (idx + 1u) & (ncap - 1u);
        ns[idx] = s->slots[i];
    }
    if (s->slots) s->alloc.free_fn(s->alloc.ctx, s->slots);
    s->slots = ns;
    s->cap = ncap;
    return PROVEN_OK;
}

static proven_err_t id_set_insert(id_set_t *s, proven_fs_obj_id_t id, bool *out_inserted) {
    *out_inserted = true;
    if (!id.reliable || (id.file_id_lo == 0u && id.file_id_hi == 0u)) return PROVEN_OK;
    if (s->cap == 0u || (s->count + 1u) * 10u >= s->cap * 7u) {
        proven_size_t ncap = s->cap ? s->cap * 2u : 256u;
        proven_err_t e = id_set_rehash(s, ncap);
        if (!proven_is_ok(e)) return e;
    }
    proven_u64 h = mix_u64(id.volume_id ^ (id.file_id_lo * 0x9e3779b97f4a7c15ULL) ^ id.file_id_hi);
    proven_size_t idx = (proven_size_t)(h & (proven_u64)(s->cap - 1u));
    while (s->slots[idx].used) {
        if (s->slots[idx].vol == id.volume_id && s->slots[idx].lo == id.file_id_lo && s->slots[idx].hi == id.file_id_hi) {
            *out_inserted = false;
            return PROVEN_OK;
        }
        idx = (idx + 1u) & (s->cap - 1u);
    }
    s->slots[idx] = (seen_slot_t){ .vol = id.volume_id, .lo = id.file_id_lo, .hi = id.file_id_hi, .used = true };
    s->count++;
    return PROVEN_OK;
}

static void id_set_destroy(id_set_t *s) {
    if (s->slots && proven_alloc_is_valid(s->alloc)) s->alloc.free_fn(s->alloc.ctx, s->slots);
    *s = (id_set_t){0};
}

proven_fs_usage_opts_t proven_fs_usage_opts_default(void) {
    return (proven_fs_usage_opts_t){
        .max_depth = PROVEN_FS_WALK_UNLIMITED,
        .budget_ms = 0u,
        .flags = PROVEN_FS_USAGE_COUNT_HARDLINKS_ONCE,
        .cancel = NULL
    };
}

proven_err_t proven_fs_measure_usage_scoped(proven_allocator_t scratch, const proven_fs_scope_t *scope,
                                            proven_u8str_view_t rel_path,
                                            const proven_fs_usage_opts_t *opts,
                                            proven_fs_usage_t *out, proven_fs_deny_reason_t *deny) {
    if (deny) *deny = (proven_fs_deny_reason_t){0};
    if (!proven_alloc_is_valid(scratch) || !scope || !FSI_DIRH_OK(scope->root) || !out) {
        return PROVEN_ERR_INVALID_ARG;
    }
    *out = (proven_fs_usage_t){0};
    proven_fs_usage_opts_t eff = opts ? *opts : proven_fs_usage_opts_default();

    bool is_self = (rel_path.size == 0u) || (rel_path.size == 1u && rel_path.ptr && rel_path.ptr[0] == '.');
    if (!is_self) {
        proven_fs_stat_t st = {0};
        proven_err_t se = proven_fs_scope_stat(scope, rel_path, &st, deny);
        if (!proven_is_ok(se)) return se;
        if (st.type == PROVEN_FS_TYPE_FILE) {
            out->file_count = 1u;
            out->logical_bytes = (proven_u64)st.size;
            out->on_disk_bytes = (proven_u64)st.size;
            return PROVEN_OK;
        }
        if (st.type != PROVEN_FS_TYPE_DIR) {
            if (st.is_link) out->link_count = 1u;
            return PROVEN_OK;
        }
    }

    proven_fs_tree_walk_opts_t wopts = {
        .max_depth = eff.max_depth,
        .dir_flags = PROVEN_FS_DIR_OPT_SIZE | PROVEN_FS_DIR_OPT_ON_DISK | PROVEN_FS_DIR_OPT_OBJ_ID,
        .stay_on_device = (eff.flags & PROVEN_FS_USAGE_STAY_ON_DEVICE) != 0u,
        .follow_symlinks = false,
        .budget_ms = eff.budget_ms,
        .cancel = eff.cancel
    };
    proven_result_tree_walk_t wr = proven_fs_tree_walk_open_scoped(scratch, scope, rel_path, &wopts, deny);
    if (!proven_is_ok(wr.err)) return wr.err;

    id_set_t seen = { .alloc = scratch };
    proven_fs_item_t item;
    for (;;) {
        proven_err_t ne = proven_fs_tree_walk_next(&wr.value, &item);
        if (ne == PROVEN_ERR_EOF) break;
        if (ne == PROVEN_ERR_TIMEOUT) { out->timed_out = true; break; }
        if (ne == PROVEN_ERR_CANCELLED) { out->canceled = true; break; }
        if (!proven_is_ok(ne)) {
            out->error_count++;
            continue;
        }
        if (item.is_symlink) out->link_count++;
        if (item.type == PROVEN_FS_TYPE_DIR) {
            out->dir_count++;
        } else if (item.type == PROVEN_FS_TYPE_FILE && !item.is_symlink) {
            bool count_it = true;
            if ((eff.flags & PROVEN_FS_USAGE_COUNT_HARDLINKS_ONCE) && (item.present & PROVEN_FS_ITEM_HAS_OBJ_ID)) {
                proven_err_t ie = id_set_insert(&seen, item.id, &count_it);
                if (!proven_is_ok(ie)) {
                    id_set_destroy(&seen);
                    proven_fs_tree_walk_close(&wr.value);
                    return ie;
                }
            }
            if (count_it) {
                out->file_count++;
                out->logical_bytes += item.size;
                out->on_disk_bytes += (item.present & PROVEN_FS_ITEM_HAS_ON_DISK) ? item.on_disk_bytes : item.size;
            }
        }
    }
    id_set_destroy(&seen);
    proven_fs_tree_walk_close(&wr.value);
    return PROVEN_OK;
}

proven_err_t proven_fs_measure_usage(proven_allocator_t scratch, proven_u8str_view_t path,
                                     const proven_fs_usage_opts_t *opts, proven_fs_usage_t *out) {
    if (!proven_alloc_is_valid(scratch) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_usage_t){0};

    proven_fs_stat_t st = {0};
    proven_err_t se = proven_fs_stat(scratch, path, &st);
    if (!proven_is_ok(se)) return se;
    if (st.type == PROVEN_FS_TYPE_FILE) {
        out->file_count = 1u;
        out->logical_bytes = (proven_u64)st.size;
        char *cpath = NULL;
        if (proven_is_ok(text_to_cstr(scratch, path, &cpath))) {
            uint64_t od = 0u;
            if (proven_sys_fs_on_disk_size(cpath, &od) == PROVEN_SYS_FS_OPEN_OK) {
                out->on_disk_bytes = (proven_u64)od;
            } else {
                out->on_disk_bytes = (proven_u64)st.size;
            }
            fsi_cstr_free(scratch, cpath);
        } else {
            out->on_disk_bytes = (proven_u64)st.size;
        }
        return PROVEN_OK;
    }
    if (st.type != PROVEN_FS_TYPE_DIR) return PROVEN_OK;

    proven_fs_usage_opts_t eff = opts ? *opts : proven_fs_usage_opts_default();
    proven_fs_policy_t pol = {
        .allow_caps = PROVEN_FS_ALLOW_READ | PROVEN_FS_ALLOW_TRAVERSE,
        .rules = PROVEN_FS_RULE_NO_SYMLINKS |
                 ((eff.flags & PROVEN_FS_USAGE_STAY_ON_DEVICE) ? PROVEN_FS_RULE_NO_CROSS_MOUNT : 0u)
    };
    proven_result_scope_t sr = proven_fs_scope_open(scratch, path, pol);
    if (!proven_is_ok(sr.err)) return sr.err;
    proven_err_t e = proven_fs_measure_usage_scoped(scratch, &sr.value, (proven_u8str_view_t){0}, &eff, out, NULL);
    proven_fs_scope_close(&sr.value);
    return e;
}
