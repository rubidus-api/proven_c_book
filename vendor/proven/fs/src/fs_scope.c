/* SPDX-License-Identifier: MIT */
#include "proven/fs_scope.h"
#include "fs_scope_internal.h"
#include "fs_internal.h"
#include "proven/utf.h"
#include "proven/memory.h"
#include <stdatomic.h>

#define SCOPE_DEPTH_LIMIT 128u

static void set_deny(proven_fs_deny_reason_t *deny, proven_fs_deny_kind_t kind, proven_err_t err) {
    if (deny) {
        deny->kind = kind;
        deny->err = err;
    }
}

static void obj_id_from_sys(const proven_sys_fs_obj_id_t *s, proven_fs_obj_id_t *out) {
    out->volume_id = s->volume_id;
    out->file_id_lo = s->file_id_lo;
    out->file_id_hi = s->file_id_hi;
    out->nlink = s->nlink;
    out->reliable = s->reliable;
}

/* --- Object identity & canonical paths ------------------------------------ */

proven_err_t proven_fs_obj_id_file(proven_file_t file, proven_fs_obj_id_t *out) {
    if (!FSI_FILE_OK(file) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_obj_id_t){0};
    proven_sys_fs_obj_id_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_obj_id_file(FSI_FILE_SYS(file), &s);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    obj_id_from_sys(&s, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_obj_id_dirh(proven_fs_dirh_t dir, proven_fs_obj_id_t *out) {
    if (!FSI_DIRH_OK(dir) || !out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_obj_id_t){0};
    proven_sys_fs_obj_id_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_obj_id_dirh(FSI_DIRH_SYS(dir), &s);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    obj_id_from_sys(&s, out);
    return PROVEN_OK;
}

proven_err_t proven_fs_obj_id_path(proven_allocator_t scratch, proven_u8str_view_t path, proven_fs_obj_id_t *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = (proven_fs_obj_id_t){0};
    char *cpath = NULL;
    proven_err_t e = fsi_cstr(scratch, path, &cpath);
    if (!proven_is_ok(e)) return e;
    proven_sys_fs_obj_id_t s = {0};
    proven_sys_fs_open_result_t why = proven_sys_fs_obj_id_path(cpath, &s);
    fsi_cstr_free(scratch, cpath);
    if (why != PROVEN_SYS_FS_OPEN_OK) return fsi_err(why);
    obj_id_from_sys(&s, out);
    return PROVEN_OK;
}

bool proven_fs_obj_id_eq(proven_fs_obj_id_t a, proven_fs_obj_id_t b) {
    return a.reliable && b.reliable &&
           a.volume_id == b.volume_id &&
           a.file_id_lo == b.file_id_lo &&
           a.file_id_hi == b.file_id_hi;
}

proven_result_u8str_t proven_fs_dirh_final_name(proven_allocator_t alloc, proven_fs_dirh_t dir) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc) || !FSI_DIRH_OK(dir)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    bool unsupported = false;
    char small[1];
    size_t need = proven_sys_fs_dirh_final_name(FSI_DIRH_SYS(dir), small, 0, &unsupported);
    if (need == 0) {
        res.err = unsupported ? PROVEN_ERR_UNSUPPORTED : PROVEN_ERR_IO;
        return res;
    }
    for (int tries = 0; tries < 4; ++tries) {
        proven_result_u8str_t s = proven_u8str_create(alloc, need);
        if (!proven_is_ok(s.err)) return s;
        size_t got = proven_sys_fs_dirh_final_name(FSI_DIRH_SYS(dir), (char *)s.value.internal.ptr, need, &unsupported);
        if (got == 0) {
            proven_u8str_destroy(alloc, &s.value);
            res.err = PROVEN_ERR_IO;
            return res;
        }
        if (got <= need) {
            s.value.internal.len = got;
            return s;
        }
        proven_u8str_destroy(alloc, &s.value);
        need = got;
    }
    res.err = PROVEN_ERR_IO;
    return res;
}

proven_err_t proven_fs_same_object(proven_allocator_t scratch, proven_file_t a, proven_file_t b, bool *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = false;
    if (!FSI_FILE_OK(a) || !FSI_FILE_OK(b)) return PROVEN_ERR_INVALID_ARG;

    proven_fs_obj_id_t ida = {0}, idb = {0};
    proven_err_t ea = proven_fs_obj_id_file(a, &ida);
    if (!proven_is_ok(ea)) return ea;
    proven_err_t eb = proven_fs_obj_id_file(b, &idb);
    if (!proven_is_ok(eb)) return eb;

    if (ida.reliable && idb.reliable) {
        *out = proven_fs_obj_id_eq(ida, idb);
        return PROVEN_OK;
    }

    if (!proven_alloc_is_valid(scratch)) return PROVEN_ERR_INVALID_ARG;
    proven_result_u8str_t fa = proven_fs_final_name(scratch, a);
    if (!proven_is_ok(fa.err)) return fa.err;
    proven_result_u8str_t fb = proven_fs_final_name(scratch, b);
    if (!proven_is_ok(fb.err)) {
        proven_u8str_destroy(scratch, &fa.value);
        return fb.err;
    }
    *out = proven_path_same_lexical(proven_u8str_as_view(&fa.value), proven_u8str_as_view(&fb.value), FSI_PATH_STYLE);
    proven_u8str_destroy(scratch, &fa.value);
    proven_u8str_destroy(scratch, &fb.value);
    return PROVEN_OK;
}

proven_err_t proven_fs_same_path_object(proven_allocator_t scratch, proven_u8str_view_t a,
                                        proven_u8str_view_t b, bool *out) {
    if (!out) return PROVEN_ERR_INVALID_ARG;
    *out = false;
    if (!proven_alloc_is_valid(scratch) || a.size == 0 || b.size == 0) return PROVEN_ERR_INVALID_ARG;

    char *ca = NULL, *cb = NULL;
    proven_err_t e = fsi_cstr(scratch, a, &ca);
    if (!proven_is_ok(e)) return e;
    e = fsi_cstr(scratch, b, &cb);
    if (!proven_is_ok(e)) { fsi_cstr_free(scratch, ca); return e; }

    proven_sys_fs_obj_id_t ia = {0}, ib = {0};
    proven_sys_fs_open_result_t wa = proven_sys_fs_obj_id_path(ca, &ia);
    proven_sys_fs_open_result_t wb = (wa == PROVEN_SYS_FS_OPEN_OK)
        ? proven_sys_fs_obj_id_path(cb, &ib) : PROVEN_SYS_FS_OPEN_OK;
    if (wa == PROVEN_SYS_FS_OPEN_OK && wb == PROVEN_SYS_FS_OPEN_OK && ia.reliable && ib.reliable) {
        fsi_cstr_free(scratch, ca);
        fsi_cstr_free(scratch, cb);
        *out = ia.volume_id == ib.volume_id && ia.file_id_lo == ib.file_id_lo && ia.file_id_hi == ib.file_id_hi;
        return PROVEN_OK;
    }
    fsi_cstr_free(scratch, ca);
    fsi_cstr_free(scratch, cb);
    if (wa != PROVEN_SYS_FS_OPEN_OK) return fsi_err(wa);
    if (wb != PROVEN_SYS_FS_OPEN_OK) return fsi_err(wb);

    proven_result_u8str_t pcanon_a = proven_fs_canonical(scratch, NULL, a);
    if (!proven_is_ok(pcanon_a.err)) return pcanon_a.err;
    proven_result_u8str_t pcanon_b = proven_fs_canonical(scratch, NULL, b);
    if (!proven_is_ok(pcanon_b.err)) {
        proven_u8str_destroy(scratch, &pcanon_a.value);
        return pcanon_b.err;
    }
    *out = proven_path_same_lexical(proven_u8str_as_view(&pcanon_a.value),
                                    proven_u8str_as_view(&pcanon_b.value), FSI_PATH_STYLE);
    proven_u8str_destroy(scratch, &pcanon_a.value);
    proven_u8str_destroy(scratch, &pcanon_b.value);
    return PROVEN_OK;
}

/* --- Scope policy & descent engine ---------------------------------------- */

static bool seg_validate_component(proven_u8str_view_t seg, proven_u32 rules,
                                   proven_fs_deny_reason_t *deny) {
    if (seg.size == 0 || seg.size > PROVEN_FS_NAME_MAX) {
        set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_INVALID_ARG);
        return false;
    }
    if (rules & PROVEN_FS_RULE_NO_TRAILING_DOT_SP) {
        if (seg.ptr[seg.size - 1] == '.' || seg.ptr[seg.size - 1] == ' ') {
            set_deny(deny, PROVEN_FS_DENY_TRAILING_DOT_SPACE, PROVEN_ERR_INVALID_ARG);
            return false;
        }
    }
    for (proven_size_t i = 0; i < seg.size; ++i) {
        const proven_byte_t c = seg.ptr[i];
        if (c == '\0' || c < 0x20u) {
            set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_INVALID_ARG);
            return false;
        }
        if ((rules & PROVEN_FS_RULE_NO_ADS) && c == ':') {
            set_deny(deny, PROVEN_FS_DENY_ADS, PROVEN_ERR_INVALID_ARG);
            return false;
        }
#if defined(_WIN32) || defined(_WIN64)
        if (c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_INVALID_ARG);
            return false;
        }
#endif
    }
    if ((rules & PROVEN_FS_RULE_NO_RESERVED_DOS) && proven_internal_path_dos_reserved(seg)) {
        set_deny(deny, PROVEN_FS_DENY_RESERVED_DOS, PROVEN_ERR_INVALID_ARG);
        return false;
    }
    return true;
}

/* One name of a relative path, NUL-terminated for the platform. A path's names are kept as views of
 * the caller's text (scope_names_t) and copied here one at a time: 128 of these are 33 KiB of stack. */
typedef struct {
    char c[PROVEN_FS_NAME_MAX + 1];
    proven_size_t len;
} scope_seg_t;

typedef struct {
    proven_u8str_view_t name[SCOPE_DEPTH_LIMIT];
} scope_names_t;

static scope_seg_t seg_at(const scope_names_t *names, proven_size_t i) {
    scope_seg_t s;
    const proven_u8str_view_t v = names->name[i];
    for (proven_size_t k = 0; k < v.size; ++k) s.c[k] = (char)v.ptr[k];
    s.c[v.size] = '\0';
    s.len = v.size;
    return s;
}

static proven_err_t parse_rel_segments(proven_u8str_view_t rel, proven_u32 rules,
                                       scope_names_t *segs, proven_size_t *out_count,
                                       proven_fs_deny_reason_t *deny) {
    *out_count = 0;
    if (!rel.ptr && rel.size > 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (rel.size == 0) return PROVEN_OK;
    for (proven_size_t i = 0; i < rel.size; ++i) {
        if (rel.ptr[i] == '\0') {
            set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_INVALID_ARG);
            return PROVEN_ERR_INVALID_ARG;
        }
    }
    if (proven_utf8_validate(rel, NULL) != PROVEN_OK) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ENCODING);
        return PROVEN_ERR_INVALID_ENCODING;
    }

    const proven_path_parts_t parts = proven_path_classify(rel, FSI_PATH_STYLE);
    if (parts.kind != PROVEN_PATH_KIND_RELATIVE) {
        if (parts.kind == PROVEN_PATH_KIND_WIN_UNC || parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED_UNC) {
            set_deny(deny, (rules & PROVEN_FS_RULE_NO_UNC_REMOTE) ? PROVEN_FS_DENY_UNC_OR_REMOTE : PROVEN_FS_DENY_ESCAPE_OR_DOTDOT,
                     PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
        if (parts.kind == PROVEN_PATH_KIND_WIN_DEVICE || parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED) {
            set_deny(deny, (rules & PROVEN_FS_RULE_NO_DEVICE_NAMESPACE) ? PROVEN_FS_DENY_DEVICE_NAMESPACE : PROVEN_FS_DENY_ESCAPE_OR_DOTDOT,
                     PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
        if (parts.kind == PROVEN_PATH_KIND_INVALID) {
            set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
            return PROVEN_ERR_INVALID_ARG;
        }
        set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    if ((rules & PROVEN_FS_RULE_NO_ADS) && parts.has_stream) {
        set_deny(deny, PROVEN_FS_DENY_ADS, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_size_t depth = 0, pos = 0;
    while (pos < rel.size) {
        while (pos < rel.size && proven_path_is_sep(rel.ptr[pos], FSI_PATH_STYLE)) ++pos;
        if (pos >= rel.size) break;
        proven_size_t start = pos;
        while (pos < rel.size && !proven_path_is_sep(rel.ptr[pos], FSI_PATH_STYLE)) ++pos;
        const proven_u8str_view_t s = { rel.ptr + start, pos - start };
        if (s.size == 1 && s.ptr[0] == '.') {
            continue;
        }
        if (s.size == 2 && s.ptr[0] == '.' && s.ptr[1] == '.') {
            if (rules & PROVEN_FS_RULE_NO_PARENT_DOTDOT) {
                set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_PERMISSION);
                return PROVEN_ERR_PERMISSION;
            }
            if (depth == 0) {
                set_deny(deny, PROVEN_FS_DENY_ESCAPE_OR_DOTDOT, PROVEN_ERR_PERMISSION);
                return PROVEN_ERR_PERMISSION;
            }
            --depth;
            continue;
        }
        if (!seg_validate_component(s, rules, deny)) {
            return deny ? deny->err : PROVEN_ERR_INVALID_ARG;
        }
        if (depth >= SCOPE_DEPTH_LIMIT) {
            set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_LIMIT);
            return PROVEN_ERR_LIMIT;
        }
        segs->name[depth++] = s;
    }
    *out_count = depth;
    return PROVEN_OK;
}

static bool scope_follow_symlinks(proven_u32 rules) {
    return (rules & (PROVEN_FS_RULE_NO_SYMLINKS | PROVEN_FS_RULE_NO_REPARSE_ALL)) == 0u;
}

static bool scope_allow_non_link_reparse(proven_u32 rules) {
    return (rules & PROVEN_FS_RULE_NO_REPARSE_ALL) == 0u &&
           (rules & PROVEN_FS_RULE_ALLOW_NON_LINK_REPARSE) != 0u;
}

static proven_err_t map_pal_open_deny(proven_sys_fs_open_result_t why, proven_fs_deny_reason_t *deny) {
    proven_err_t e = fsi_err(why);
    if (why == PROVEN_SYS_FS_OPEN_IS_LINK) {
        set_deny(deny, PROVEN_FS_DENY_SYMLINK_OR_REPARSE, e);
    } else if (why == PROVEN_SYS_FS_OPEN_CROSS_DEVICE) {
        set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, e);
    } else {
        set_deny(deny, PROVEN_FS_DENY_NONE, e);
    }
    return e;
}

/* Whether the object's name on the disk ends in exactly `expected`: `*d` or, with d NULL, `*f`. A name
 * that cannot be read, or has no room here, is refused; one the system does not tell at all is not
 * a failure (such systems have neither 8.3 names nor a second spelling to find). */
static bool final_name_is(const proven_sys_dirh_t *d, const proven_sys_file_handle_t *f, const scope_seg_t *expected) {
    char buf[4096];
    bool unsup = false;
    const size_t got = d ? proven_sys_fs_dirh_final_name(*d, buf, sizeof buf, &unsup)
                         : proven_sys_fs_final_name(*f, buf, sizeof buf, &unsup);
    if (unsup) return true;
    if (got == 0 || got > sizeof buf) return false;
    const proven_u8str_view_t base = proven_path_basename((proven_u8str_view_t){ (const proven_byte_t *)buf, got }, FSI_PATH_STYLE);
    return proven_u8str_view_eq(base, (proven_u8str_view_t){ (const proven_byte_t *)expected->c, expected->len });
}

static proven_err_t check_dirh_rules(const proven_fs_scope_t *scope, proven_sys_dirh_t d,
                                     const scope_seg_t *seg_or_null, proven_fs_deny_reason_t *deny) {
    const proven_u32 rules = scope->policy.rules;
    if (rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) {
        proven_sys_fs_obj_id_t id = {0};
        proven_sys_fs_open_result_t why = proven_sys_fs_obj_id_dirh(d, &id);
        if (why != PROVEN_SYS_FS_OPEN_OK) return map_pal_open_deny(why, deny);
        if (id.volume_id != scope->root_id.volume_id) {
            set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
    }
    if (seg_or_null && (rules & (PROVEN_FS_RULE_NO_SHORT_8_3 | PROVEN_FS_RULE_EXACT_CASE))) {
        if (!final_name_is(&d, NULL, seg_or_null)) {
            set_deny(deny, PROVEN_FS_DENY_SHORT_8_3_OR_CASE, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
    }
    if (rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) {
        bool oo = false;
        proven_sys_fs_open_result_t why = proven_sys_fs_is_owner_only_dirh(d, &oo);
        if (why != PROVEN_SYS_FS_OPEN_OK) return map_pal_open_deny(why, deny);
        if (!oo) {
            set_deny(deny, PROVEN_FS_DENY_NOT_OWNER_ONLY, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
    }
    return PROVEN_OK;
}

static proven_err_t descend_to_parent(const proven_fs_scope_t *scope, const scope_names_t *segs,
                                      proven_size_t dir_count, proven_sys_dirh_t *out_parent,
                                      proven_fs_deny_reason_t *deny) {
    if (dir_count > 0 && !(scope->policy.allow_caps & PROVEN_FS_ALLOW_TRAVERSE)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_dirh_t cur = proven_sys_fs_dirh_dup(FSI_DIRH_SYS(scope->root), &why);
    if (!proven_sys_fs_dirh_valid(cur)) return map_pal_open_deny(why, deny);

    const bool follow = scope_follow_symlinks(scope->policy.rules);
    const bool allow_nlr = scope_allow_non_link_reparse(scope->policy.rules);
    for (proven_size_t i = 0; i < dir_count; ++i) {
        why = PROVEN_SYS_FS_OPEN_OK;
        const scope_seg_t seg = seg_at(segs, i);
        proven_sys_dirh_t next = proven_sys_fs_dirh_open_at_ex(cur, seg.c, follow, allow_nlr, &why);
        proven_sys_fs_dirh_close(cur);
        if (!proven_sys_fs_dirh_valid(next)) return map_pal_open_deny(why, deny);
        cur = next;
        proven_err_t ce = check_dirh_rules(scope, cur, &seg, deny);
        if (!proven_is_ok(ce)) {
            proven_sys_fs_dirh_close(cur);
            return ce;
        }
    }
    *out_parent = cur;
    return PROVEN_OK;
}

proven_fs_policy_t proven_fs_policy_strict(proven_u32 allow_caps) {
    return (proven_fs_policy_t){
        .allow_caps = allow_caps & PROVEN_FS_ALLOW_ALL,
        .rules = PROVEN_FS_RULE_NO_SYMLINKS |
                 PROVEN_FS_RULE_NO_REPARSE_ALL |
                 PROVEN_FS_RULE_NO_CROSS_MOUNT |
                 PROVEN_FS_RULE_NO_PARENT_DOTDOT |
                 PROVEN_FS_RULE_NO_HARDLINKED_FILES |
                 PROVEN_FS_RULE_NO_ADS |
                 PROVEN_FS_RULE_NO_SHORT_8_3 |
                 PROVEN_FS_RULE_NO_TRAILING_DOT_SP |
                 PROVEN_FS_RULE_NO_RESERVED_DOS |
                 PROVEN_FS_RULE_NO_UNC_REMOTE |
                 PROVEN_FS_RULE_NO_DEVICE_NAMESPACE |
                 PROVEN_FS_RULE_EXACT_CASE
    };
}

proven_result_scope_t proven_fs_scope_open(proven_allocator_t scratch, proven_u8str_view_t root_path,
                                           proven_fs_policy_t policy) {
    proven_result_scope_t res = {0};
    proven_result_dirh_t dr = proven_fs_dirh_open(scratch, root_path);
    if (!proven_is_ok(dr.err)) {
        res.err = dr.err;
        return res;
    }
    proven_fs_obj_id_t rid = {0};
    proven_err_t e = proven_fs_obj_id_dirh(dr.value, &rid);
    if (!proven_is_ok(e)) {
        proven_fs_dirh_close(dr.value);
        res.err = e;
        return res;
    }
    res.value.root = dr.value;
    res.value.policy = policy;
    res.value.root_id = rid;
    return res;
}

proven_result_scope_t proven_fs_scope_from_dirh(proven_fs_dirh_t root, proven_fs_policy_t policy) {
    proven_result_scope_t res = {0};
    if (!FSI_DIRH_OK(root)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_dirh_t dup = proven_sys_fs_dirh_dup(FSI_DIRH_SYS(root), &why);
    if (!proven_sys_fs_dirh_valid(dup)) {
        res.err = fsi_err(why);
        return res;
    }
    proven_fs_dirh_t pub = fsi_dirh(dup);
    proven_fs_obj_id_t rid = {0};
    proven_err_t e = proven_fs_obj_id_dirh(pub, &rid);
    if (!proven_is_ok(e)) {
        proven_fs_dirh_close(pub);
        res.err = e;
        return res;
    }
    res.value.root = pub;
    res.value.policy = policy;
    res.value.root_id = rid;
    return res;
}

void proven_fs_scope_close(proven_fs_scope_t *scope) {
    if (!scope) return;
    if (FSI_DIRH_OK(scope->root)) proven_fs_dirh_close(scope->root);
    *scope = (proven_fs_scope_t){0};
}

proven_fs_obj_id_t proven_fs_scope_root_id(const proven_fs_scope_t *scope) {
    if (!scope) return (proven_fs_obj_id_t){0};
    return scope->root_id;
}

proven_fs_policy_t proven_fs_scope_policy(const proven_fs_scope_t *scope) {
    if (!scope) return (proven_fs_policy_t){0};
    return scope->policy;
}

static int translate_open_flags(int mode, proven_u32 *needed_caps) {
    int sys_flags = 0;
    proven_u32 caps = 0u;
    const int allowed = PROVEN_FS_READ | PROVEN_FS_WRITE | PROVEN_FS_APPEND |
                        PROVEN_FS_CREATE | PROVEN_FS_TRUNC | PROVEN_FS_CREATE_NEW |
                        PROVEN_FS_OWNER_ONLY;
    if (mode == 0 || (mode & ~allowed) != 0) return -1;
    if (mode & PROVEN_FS_READ) { sys_flags |= PROVEN_SYS_FS_READ; caps |= PROVEN_FS_ALLOW_READ; }
    if (mode & PROVEN_FS_WRITE) { sys_flags |= PROVEN_SYS_FS_WRITE; caps |= PROVEN_FS_ALLOW_WRITE; }
    if (mode & PROVEN_FS_APPEND) { sys_flags |= PROVEN_SYS_FS_APPEND; caps |= PROVEN_FS_ALLOW_WRITE; }
    if (mode & PROVEN_FS_CREATE) { sys_flags |= PROVEN_SYS_FS_CREATE; caps |= PROVEN_FS_ALLOW_CREATE; }
    if (mode & PROVEN_FS_TRUNC) { sys_flags |= PROVEN_SYS_FS_TRUNC; caps |= PROVEN_FS_ALLOW_WRITE; }
    if (mode & PROVEN_FS_CREATE_NEW) { sys_flags |= PROVEN_SYS_FS_CREATE_NEW; caps |= PROVEN_FS_ALLOW_CREATE; }
    if (mode & PROVEN_FS_OWNER_ONLY) {
        if (!(mode & (PROVEN_FS_CREATE | PROVEN_FS_CREATE_NEW))) return -1;
        sys_flags |= PROVEN_SYS_FS_OWNER_ONLY;
    }
    *needed_caps = caps;
    return sys_flags;
}

/* A leaf is on the scope's volume when it is on its parent's: the parent was reached through
 * check_dirh_rules, which compared its object identity with the root's. The leaf's stat `dev`
 * is compared with the parent's stat `dev`, never with an obj_id volume_id: on Windows stat
 * carries the 32-bit volume serial and obj_id the 64-bit one from FileIdInfo. */
static bool leaf_on_parent_volume(proven_sys_dirh_t parent, const proven_sys_fs_stat_t *leaf) {
    proven_sys_fs_stat_t ps = {0};
    if (!proven_sys_fs_dirh_stat(parent, &ps)) return false;
    return ps.dev == leaf->dev;
}

static proven_err_t precheck_leaf_stat(const proven_fs_scope_t *scope, proven_sys_dirh_t parent,
                                       const scope_seg_t *leaf, bool check_link,
                                       proven_fs_deny_reason_t *deny) {
    proven_sys_fs_stat_t st = {0};
    proven_sys_fs_stat_result_t k = proven_sys_fs_stat_at(parent, leaf->c, &st);
    if (k == PROVEN_SYS_FS_STAT_NOT_FOUND) return PROVEN_OK;
    if (k != PROVEN_SYS_FS_STAT_OK) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_IO);
        return PROVEN_ERR_IO;
    }
    if (check_link && st.is_link) {
        set_deny(deny, PROVEN_FS_DENY_SYMLINK_OR_REPARSE, PROVEN_ERR_IS_LINK);
        return PROVEN_ERR_IS_LINK;
    }
    if ((scope->policy.rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && st.is_regular && st.nlink > 1u) {
        set_deny(deny, PROVEN_FS_DENY_MULTI_HARDLINK, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    return PROVEN_OK;
}

proven_result_file_t proven_fs_scope_open_file(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                               int mode, proven_fs_deny_reason_t *deny) {
    proven_result_file_t res = {0};
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    proven_u32 need_caps = 0u;
    int sys_flags = translate_open_flags(mode, &need_caps);
    if (!scope || !FSI_DIRH_OK(scope->root) || sys_flags < 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if ((scope->policy.allow_caps & need_caps) != need_caps) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        res.err = PROVEN_ERR_PERMISSION;
        return res;
    }

    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) { res.err = e; return res; }
    if (nseg == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }

    proven_sys_dirh_t parent = {0};
    e = descend_to_parent(scope, &segs, nseg - 1u, &parent, deny);
    if (!proven_is_ok(e)) { res.err = e; return res; }

    const scope_seg_t leaf_name = seg_at(&segs, nseg - 1u), *leaf = &leaf_name;
    const bool follow = scope_follow_symlinks(scope->policy.rules);
    const bool allow_nlr = scope_allow_non_link_reparse(scope->policy.rules);

    /* Guard against truncating/opening a hardlinked target before O_TRUNC can touch it. */
    if ((scope->policy.rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && !(mode & PROVEN_FS_CREATE_NEW)) {
        e = precheck_leaf_stat(scope, parent, leaf, !follow && !allow_nlr, deny);
        if (!proven_is_ok(e)) {
            proven_sys_fs_dirh_close(parent);
            res.err = e;
            return res;
        }
    }

    /* Truncated through the handle once every rule has passed: a file the scope refuses keeps its bytes. */
    const bool trunc = (sys_flags & PROVEN_SYS_FS_TRUNC) != 0;
    if (trunc) {
        sys_flags &= ~PROVEN_SYS_FS_TRUNC;
        if (!(sys_flags & PROVEN_SYS_FS_APPEND)) sys_flags |= PROVEN_SYS_FS_WRITE;
    }
    /* A file made under the owner-only rule is made so; otherwise the rule below would refuse it, and leave it. */
    if ((scope->policy.rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) && (mode & (PROVEN_FS_CREATE | PROVEN_FS_CREATE_NEW)))
        sys_flags |= PROVEN_SYS_FS_OWNER_ONLY;

    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_file_handle_t fh = proven_sys_fs_open_at_ex(parent, leaf->c, sys_flags, follow, allow_nlr, &why);
    proven_sys_fs_dirh_close(parent);
    if (why != PROVEN_SYS_FS_OPEN_OK) {
        res.err = map_pal_open_deny(why, deny);
        return res;
    }

    /* Post-open object identity, case/8.3, and owner-only verification on the live handle. */
    const proven_u32 rules = scope->policy.rules;
    if (rules & (PROVEN_FS_RULE_NO_CROSS_MOUNT | PROVEN_FS_RULE_NO_HARDLINKED_FILES)) {
        proven_sys_fs_obj_id_t fid = {0};
        proven_sys_fs_open_result_t iw = proven_sys_fs_obj_id_file(fh, &fid);
        if (iw != PROVEN_SYS_FS_OPEN_OK) {
            (void)proven_sys_fs_close(fh);
            res.err = map_pal_open_deny(iw, deny);
            return res;
        }
        if ((rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) && fid.volume_id != scope->root_id.volume_id) {
            (void)proven_sys_fs_close(fh);
            set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, PROVEN_ERR_PERMISSION);
            res.err = PROVEN_ERR_PERMISSION;
            return res;
        }
        if ((rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && fid.nlink > 1u) {
            (void)proven_sys_fs_close(fh);
            set_deny(deny, PROVEN_FS_DENY_MULTI_HARDLINK, PROVEN_ERR_PERMISSION);
            res.err = PROVEN_ERR_PERMISSION;
            return res;
        }
    }
    if (rules & (PROVEN_FS_RULE_NO_SHORT_8_3 | PROVEN_FS_RULE_EXACT_CASE)) {
        if (!final_name_is(NULL, &fh, leaf)) {
            (void)proven_sys_fs_close(fh);
            set_deny(deny, PROVEN_FS_DENY_SHORT_8_3_OR_CASE, PROVEN_ERR_PERMISSION);
            res.err = PROVEN_ERR_PERMISSION;
            return res;
        }
    }
    if (rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) {
        bool oo = false;
        proven_sys_fs_open_result_t ow = proven_sys_fs_is_owner_only(fh, &oo);
        if (ow != PROVEN_SYS_FS_OPEN_OK) {
            (void)proven_sys_fs_close(fh);
            res.err = map_pal_open_deny(ow, deny);
            return res;
        }
        if (!oo) {
            (void)proven_sys_fs_close(fh);
            set_deny(deny, PROVEN_FS_DENY_NOT_OWNER_ONLY, PROVEN_ERR_PERMISSION);
            res.err = PROVEN_ERR_PERMISSION;
            return res;
        }
    }

    if (trunc) {
        proven_sys_fs_stat_t fst = {0};
        if (!proven_sys_fs_fstat(fh, &fst)) e = PROVEN_ERR_IO;
        else if (fst.is_regular && fst.size > 0) e = proven_fs_truncate(fsi_file(fh), 0);   /* a device or a FIFO has no length */
        if (!proven_is_ok(e)) {
            (void)proven_sys_fs_close(fh);
            set_deny(deny, PROVEN_FS_DENY_NONE, e);
            res.err = e;
            return res;
        }
    }
    res.value = fsi_file(fh);
    return res;
}

proven_result_dirh_t proven_fs_scope_open_dir(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                              proven_fs_deny_reason_t *deny) {
    proven_result_dirh_t res = {0};
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_TRAVERSE)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        res.err = PROVEN_ERR_PERMISSION;
        return res;
    }
    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) { res.err = e; return res; }

    proven_sys_dirh_t d = {0};
    e = descend_to_parent(scope, &segs, nseg, &d, deny);
    if (!proven_is_ok(e)) { res.err = e; return res; }
    if (nseg == 0) {
        e = check_dirh_rules(scope, d, NULL, deny);
        if (!proven_is_ok(e)) {
            proven_sys_fs_dirh_close(d);
            res.err = e;
            return res;
        }
    }
    res.value = fsi_dirh(d);
    return res;
}

proven_err_t proven_fs_scope_stat(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                  proven_fs_stat_t *out, proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root) || !out) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_READ)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 0) {
        proven_err_t se = proven_fs_dirh_stat(scope->root, out);
        if (!proven_is_ok(se)) set_deny(deny, PROVEN_FS_DENY_NONE, se);
        return se;
    }

    proven_sys_dirh_t parent = {0};
    e = descend_to_parent(scope, &segs, nseg - 1u, &parent, deny);
    if (!proven_is_ok(e)) return e;

    const scope_seg_t leaf_name = seg_at(&segs, nseg - 1u), *leaf = &leaf_name;
    const proven_u32 rules = scope->policy.rules;
    proven_sys_fs_stat_t sse = {0};
    proven_sys_fs_stat_result_t sk = proven_sys_fs_stat_at(parent, leaf->c, &sse);
    if (sk == PROVEN_SYS_FS_STAT_NOT_FOUND) {
        proven_sys_fs_dirh_close(parent);
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_NOT_FOUND);
        return PROVEN_ERR_NOT_FOUND;
    }
    if (sk != PROVEN_SYS_FS_STAT_OK) {
        proven_sys_fs_dirh_close(parent);
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_IO);
        return PROVEN_ERR_IO;
    }
    if (sse.is_link && !scope_follow_symlinks(rules) && !scope_allow_non_link_reparse(rules)) {
        proven_sys_fs_dirh_close(parent);
        set_deny(deny, PROVEN_FS_DENY_SYMLINK_OR_REPARSE, PROVEN_ERR_IS_LINK);
        return PROVEN_ERR_IS_LINK;
    }
    if ((rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) && !leaf_on_parent_volume(parent, &sse)) {
        proven_sys_fs_dirh_close(parent);
        set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    if ((rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && sse.is_regular && sse.nlink > 1u) {
        proven_sys_fs_dirh_close(parent);
        set_deny(deny, PROVEN_FS_DENY_MULTI_HARDLINK, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    if (rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) {
        bool oo = false;
        proven_sys_fs_open_result_t ow = proven_sys_fs_is_owner_only_at(parent, leaf->c, &oo);
        if (ow != PROVEN_SYS_FS_OPEN_OK) {
            proven_sys_fs_dirh_close(parent);
            return map_pal_open_deny(ow, deny);
        }
        if (!oo) {
            proven_sys_fs_dirh_close(parent);
            set_deny(deny, PROVEN_FS_DENY_NOT_OWNER_ONLY, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
    }
    if ((rules & (PROVEN_FS_RULE_NO_SHORT_8_3 | PROVEN_FS_RULE_EXACT_CASE)) && !sse.is_link) {
        if (sse.is_dir) {
            proven_sys_fs_open_result_t dw = PROVEN_SYS_FS_OPEN_OK;
            proven_sys_dirh_t d = proven_sys_fs_dirh_open_at_ex(parent, leaf->c, false, scope_allow_non_link_reparse(rules), &dw);
            if (proven_sys_fs_dirh_valid(d)) {
                bool ok = final_name_is(&d, NULL, leaf);
                proven_sys_fs_dirh_close(d);
                if (!ok) {
                    proven_sys_fs_dirh_close(parent);
                    set_deny(deny, PROVEN_FS_DENY_SHORT_8_3_OR_CASE, PROVEN_ERR_PERMISSION);
                    return PROVEN_ERR_PERMISSION;
                }
            }
        } else {
            proven_sys_fs_open_result_t fw = PROVEN_SYS_FS_OPEN_OK;
            proven_sys_file_handle_t f = proven_sys_fs_open_at_ex(parent, leaf->c, PROVEN_SYS_FS_PROBE, false, scope_allow_non_link_reparse(rules), &fw);
            if (fw == PROVEN_SYS_FS_OPEN_OK) {
                bool ok = final_name_is(NULL, &f, leaf);
                (void)proven_sys_fs_close(f);
                if (!ok) {
                    proven_sys_fs_dirh_close(parent);
                    set_deny(deny, PROVEN_FS_DENY_SHORT_8_3_OR_CASE, PROVEN_ERR_PERMISSION);
                    return PROVEN_ERR_PERMISSION;
                }
            }
        }
    }

    proven_err_t r = proven_fs_stat_at(fsi_dirh(parent), (proven_u8str_view_t){ (const proven_byte_t *)leaf->c, leaf->len }, out);
    proven_sys_fs_dirh_close(parent);
    if (!proven_is_ok(r)) set_deny(deny, PROVEN_FS_DENY_NONE, r);
    return r;
}

proven_err_t proven_fs_scope_mkdir(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                   bool recursive, proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_CREATE)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 0) {
        if (recursive) return PROVEN_OK;
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }

    const bool owner_only = (scope->policy.rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) != 0u;
    if (!recursive) {
        proven_sys_dirh_t parent = {0};
        e = descend_to_parent(scope, &segs, nseg - 1u, &parent, deny);
        if (!proven_is_ok(e)) return e;
        proven_sys_fs_open_result_t why = proven_sys_fs_mkdir_at(parent, seg_at(&segs, nseg - 1u).c, owner_only);
        proven_sys_fs_dirh_close(parent);
        if (why != PROVEN_SYS_FS_OPEN_OK) return map_pal_open_deny(why, deny);
        return PROVEN_OK;
    }

    if (nseg > 1u && !(scope->policy.allow_caps & PROVEN_FS_ALLOW_TRAVERSE)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_dirh_t cur = proven_sys_fs_dirh_dup(FSI_DIRH_SYS(scope->root), &why);
    if (!proven_sys_fs_dirh_valid(cur)) return map_pal_open_deny(why, deny);

    const bool follow = scope_follow_symlinks(scope->policy.rules);
    const bool allow_nlr = scope_allow_non_link_reparse(scope->policy.rules);
    for (proven_size_t i = 0; i < nseg; ++i) {
        const scope_seg_t seg = seg_at(&segs, i);
        proven_sys_fs_open_result_t mw = proven_sys_fs_mkdir_at(cur, seg.c, owner_only);
        if (mw != PROVEN_SYS_FS_OPEN_OK && mw != PROVEN_SYS_FS_OPEN_EXISTS) {
            proven_sys_fs_dirh_close(cur);
            return map_pal_open_deny(mw, deny);
        }
        proven_sys_dirh_t next = proven_sys_fs_dirh_open_at_ex(cur, seg.c, follow, allow_nlr, &why);
        proven_sys_fs_dirh_close(cur);
        if (!proven_sys_fs_dirh_valid(next)) return map_pal_open_deny(why, deny);
        cur = next;
        e = check_dirh_rules(scope, cur, &seg, deny);
        if (!proven_is_ok(e)) {
            proven_sys_fs_dirh_close(cur);
            return e;
        }
    }
    proven_sys_fs_dirh_close(cur);
    return PROVEN_OK;
}

proven_err_t proven_fs_scope_remove(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                    proven_fs_type_t kind, proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root) ||
        (kind != PROVEN_FS_TYPE_FILE && kind != PROVEN_FS_TYPE_DIR)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_DELETE)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_sys_dirh_t parent = {0};
    e = descend_to_parent(scope, &segs, nseg - 1u, &parent, deny);
    if (!proven_is_ok(e)) return e;

    const scope_seg_t leaf_name = seg_at(&segs, nseg - 1u), *leaf = &leaf_name;
    const proven_u32 rules = scope->policy.rules;
    proven_sys_fs_stat_t sse = {0};
    proven_sys_fs_stat_result_t sk = proven_sys_fs_stat_at(parent, leaf->c, &sse);
    if (sk == PROVEN_SYS_FS_STAT_OK) {
        if ((rules & PROVEN_FS_RULE_NO_HARDLINKED_FILES) && sse.is_regular && sse.nlink > 1u) {
            proven_sys_fs_dirh_close(parent);
            set_deny(deny, PROVEN_FS_DENY_MULTI_HARDLINK, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
        if ((rules & PROVEN_FS_RULE_NO_CROSS_MOUNT) && !leaf_on_parent_volume(parent, &sse)) {
            proven_sys_fs_dirh_close(parent);
            set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
        if (rules & PROVEN_FS_RULE_REQUIRE_OWNER_ONLY) {
            bool oo = false;
            proven_sys_fs_open_result_t ow = proven_sys_fs_is_owner_only_at(parent, leaf->c, &oo);
            if (ow != PROVEN_SYS_FS_OPEN_OK) {
                proven_sys_fs_dirh_close(parent);
                return map_pal_open_deny(ow, deny);
            }
            if (!oo) {
                proven_sys_fs_dirh_close(parent);
                set_deny(deny, PROVEN_FS_DENY_NOT_OWNER_ONLY, PROVEN_ERR_PERMISSION);
                return PROVEN_ERR_PERMISSION;
            }
        }
    }

    proven_sys_fs_open_result_t why = proven_sys_fs_remove_at(parent, leaf->c, kind == PROVEN_FS_TYPE_DIR);
    proven_sys_fs_dirh_close(parent);
    if (why != PROVEN_SYS_FS_OPEN_OK) return map_pal_open_deny(why, deny);
    return PROVEN_OK;
}

proven_err_t proven_fs_scope_rename(const proven_fs_scope_t *scope, proven_u8str_view_t from_rel,
                                    proven_u8str_view_t to_rel, bool replace,
                                    proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_RENAME)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    scope_names_t fsegs, tsegs;
    proven_size_t fn = 0, tn = 0;
    proven_err_t e = parse_rel_segments(from_rel, scope->policy.rules, &fsegs, &fn, deny);
    if (!proven_is_ok(e)) return e;
    e = parse_rel_segments(to_rel, scope->policy.rules, &tsegs, &tn, deny);
    if (!proven_is_ok(e)) return e;
    if (fn == 0 || tn == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_sys_dirh_t fdir = {0}, tdir = {0};
    e = descend_to_parent(scope, &fsegs, fn - 1u, &fdir, deny);
    if (!proven_is_ok(e)) return e;
    e = descend_to_parent(scope, &tsegs, tn - 1u, &tdir, deny);
    if (!proven_is_ok(e)) {
        proven_sys_fs_dirh_close(fdir);
        return e;
    }

    const scope_seg_t fleaf_name = seg_at(&fsegs, fn - 1u), *fleaf = &fleaf_name;
    const scope_seg_t tleaf_name = seg_at(&tsegs, tn - 1u), *tleaf = &tleaf_name;
    proven_err_t r = precheck_leaf_stat(scope, fdir, fleaf, false, deny);
    if (proven_is_ok(r) && replace) {
        r = precheck_leaf_stat(scope, tdir, tleaf, false, deny);
    }
    if (proven_is_ok(r)) {
        r = proven_fs_rename_at(fsi_dirh(fdir),
                                (proven_u8str_view_t){ (const proven_byte_t *)fleaf->c, fleaf->len },
                                fsi_dirh(tdir),
                                (proven_u8str_view_t){ (const proven_byte_t *)tleaf->c, tleaf->len },
                                replace);
        if (!proven_is_ok(r)) {
            set_deny(deny, (r == PROVEN_ERR_IS_LINK) ? PROVEN_FS_DENY_SYMLINK_OR_REPARSE : PROVEN_FS_DENY_NONE, r);
        }
    }
    proven_sys_fs_dirh_close(fdir);
    proven_sys_fs_dirh_close(tdir);
    return r;
}

proven_err_t proven_fs_scope_chmod(const proven_fs_scope_t *scope, proven_u8str_view_t rel_path,
                                   proven_fs_perms_t perms, proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!scope || !FSI_DIRH_OK(scope->root)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!(scope->policy.allow_caps & PROVEN_FS_ALLOW_CHMOD)) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    scope_names_t segs;
    proven_size_t nseg = 0;
    proven_err_t e = parse_rel_segments(rel_path, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }

    proven_sys_dirh_t parent = {0};
    e = descend_to_parent(scope, &segs, nseg - 1u, &parent, deny);
    if (!proven_is_ok(e)) return e;

    const scope_seg_t leaf_name = seg_at(&segs, nseg - 1u), *leaf = &leaf_name;
    e = precheck_leaf_stat(scope, parent, leaf, true, deny);
    if (proven_is_ok(e)) {
        e = proven_fs_chmod_at(fsi_dirh(parent),
                               (proven_u8str_view_t){ (const proven_byte_t *)leaf->c, leaf->len },
                               perms);
        if (!proven_is_ok(e)) {
            set_deny(deny, (e == PROVEN_ERR_IS_LINK) ? PROVEN_FS_DENY_SYMLINK_OR_REPARSE : PROVEN_FS_DENY_NONE, e);
        }
    }
    proven_sys_fs_dirh_close(parent);
    return e;
}

proven_result_u8str_t proven_fs_canonical(proven_allocator_t alloc, const proven_fs_scope_t *scope_or_null,
                                          proven_u8str_view_t path) {
    proven_result_u8str_t res = {0};
    if (!proven_alloc_is_valid(alloc)) {
        res.err = PROVEN_ERR_INVALID_ARG;
        return res;
    }
    if (scope_or_null) {
        if (!FSI_DIRH_OK(scope_or_null->root)) {
            res.err = PROVEN_ERR_INVALID_ARG;
            return res;
        }
        scope_names_t segs;
        proven_size_t nseg = 0;
        proven_err_t e = parse_rel_segments(path, scope_or_null->policy.rules, &segs, &nseg, NULL);
        if (!proven_is_ok(e)) { res.err = e; return res; }
        if (nseg == 0) return proven_fs_dirh_final_name(alloc, scope_or_null->root);

        proven_fs_scope_t probe = *scope_or_null;
        probe.policy.allow_caps |= PROVEN_FS_ALLOW_READ | PROVEN_FS_ALLOW_TRAVERSE;

        proven_sys_dirh_t parent = {0};
        e = descend_to_parent(&probe, &segs, nseg - 1u, &parent, NULL);
        if (!proven_is_ok(e)) { res.err = e; return res; }
        const scope_seg_t leaf_name = seg_at(&segs, nseg - 1u), *leaf = &leaf_name;
        const bool follow = scope_follow_symlinks(probe.policy.rules);
        const bool allow_nlr = scope_allow_non_link_reparse(probe.policy.rules);

        proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
        proven_sys_dirh_t dh = proven_sys_fs_dirh_open_at_ex(parent, leaf->c, follow, allow_nlr, &why);
        if (proven_sys_fs_dirh_valid(dh)) {
            proven_sys_fs_dirh_close(parent);
            e = check_dirh_rules(&probe, dh, leaf, NULL);
            if (!proven_is_ok(e)) {
                proven_sys_fs_dirh_close(dh);
                res.err = e;
                return res;
            }
            res = proven_fs_dirh_final_name(alloc, fsi_dirh(dh));
            proven_sys_fs_dirh_close(dh);
            return res;
        }
        if (why != PROVEN_SYS_FS_OPEN_NOT_DIR) {
            proven_sys_fs_dirh_close(parent);
            res.err = fsi_err(why);
            return res;
        }
        proven_sys_file_handle_t fh = proven_sys_fs_open_at_ex(parent, leaf->c, PROVEN_SYS_FS_PROBE, follow, allow_nlr, &why);
        proven_sys_fs_dirh_close(parent);
        if (why != PROVEN_SYS_FS_OPEN_OK) {
            res.err = fsi_err(why);
            return res;
        }
        if ((probe.policy.rules & (PROVEN_FS_RULE_NO_SHORT_8_3 | PROVEN_FS_RULE_EXACT_CASE)) &&
            !final_name_is(NULL, &fh, leaf)) {
            (void)proven_sys_fs_close(fh);
            res.err = PROVEN_ERR_PERMISSION;
            return res;
        }
        res = proven_fs_final_name(alloc, fsi_file(fh));
        (void)proven_sys_fs_close(fh);
        return res;
    }

    char *cpath = NULL;
    proven_err_t e = fsi_cstr(alloc, path, &cpath);
    if (!proven_is_ok(e)) { res.err = e; return res; }
    proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
    proven_sys_dirh_t dh = proven_sys_fs_dirh_open(cpath, &why);
    if (proven_sys_fs_dirh_valid(dh)) {
        fsi_cstr_free(alloc, cpath);
        res = proven_fs_dirh_final_name(alloc, fsi_dirh(dh));
        proven_sys_fs_dirh_close(dh);
        return res;
    }
    if (why != PROVEN_SYS_FS_OPEN_NOT_DIR) {
        fsi_cstr_free(alloc, cpath);
        res.err = fsi_err(why);
        return res;
    }
    proven_sys_file_handle_t fh = proven_sys_fs_open_checked(cpath, PROVEN_SYS_FS_PROBE, &why);
    fsi_cstr_free(alloc, cpath);
    if (why != PROVEN_SYS_FS_OPEN_OK) {
        res.err = fsi_err(why);
        return res;
    }
    res = proven_fs_final_name(alloc, fsi_file(fh));
    (void)proven_sys_fs_close(fh);
    return res;
}

/* --- Multi-root allow/deny sandbox ---------------------------------------- */

typedef struct {
    proven_fs_scope_t scope;
    proven_u8str_t    root_canon;
} sb_allow_t;

typedef struct {
    proven_u8str_t     path_canon;
    proven_fs_obj_id_t obj_id;
    bool               has_id;
} sb_deny_t;

typedef struct {
    sb_allow_t   *allows;
    proven_size_t n_allow, cap_allow;
    sb_deny_t    *denies;
    proven_size_t n_deny, cap_deny;
} sb_state_t;

static proven_err_t sb_grow_allows(proven_allocator_t alloc, sb_state_t *st) {
    if (st->n_allow < st->cap_allow) return PROVEN_OK;
    proven_size_t ncap = st->cap_allow ? st->cap_allow * 2u : 4u;
    proven_size_t bytes = 0;
    if (PROVEN_CKD_MUL(&bytes, ncap, (proven_size_t)sizeof(sb_allow_t))) return PROVEN_ERR_OVERFLOW;
    proven_size_t old_bytes = st->cap_allow * (proven_size_t)sizeof(sb_allow_t);
    proven_result_mem_mut_t m = st->allows
        ? alloc.realloc_fn(alloc.ctx, st->allows, old_bytes, bytes, _Alignof(sb_allow_t))
        : alloc.alloc_fn(alloc.ctx, bytes, _Alignof(sb_allow_t));
    if (!proven_is_ok(m.err)) return m.err;
    st->allows = (sb_allow_t *)m.value.ptr;
    st->cap_allow = ncap;
    return PROVEN_OK;
}

static proven_err_t sb_grow_denies(proven_allocator_t alloc, sb_state_t *st) {
    if (st->n_deny < st->cap_deny) return PROVEN_OK;
    proven_size_t ncap = st->cap_deny ? st->cap_deny * 2u : 4u;
    proven_size_t bytes = 0;
    if (PROVEN_CKD_MUL(&bytes, ncap, (proven_size_t)sizeof(sb_deny_t))) return PROVEN_ERR_OVERFLOW;
    proven_size_t old_bytes = st->cap_deny * (proven_size_t)sizeof(sb_deny_t);
    proven_result_mem_mut_t m = st->denies
        ? alloc.realloc_fn(alloc.ctx, st->denies, old_bytes, bytes, _Alignof(sb_deny_t))
        : alloc.alloc_fn(alloc.ctx, bytes, _Alignof(sb_deny_t));
    if (!proven_is_ok(m.err)) return m.err;
    st->denies = (sb_deny_t *)m.value.ptr;
    st->cap_deny = ncap;
    return PROVEN_OK;
}

proven_err_t proven_fs_sandbox_init(proven_fs_sandbox_t *sb, proven_allocator_t alloc) {
    if (!sb || !proven_alloc_is_valid(alloc)) return PROVEN_ERR_INVALID_ARG;
    *sb = (proven_fs_sandbox_t){0};
    proven_result_mem_mut_t m = alloc.alloc_fn(alloc.ctx, sizeof(sb_state_t), _Alignof(sb_state_t));
    if (!proven_is_ok(m.err)) return m.err;
    sb_state_t *st = (sb_state_t *)m.value.ptr;
    *st = (sb_state_t){0};
    sb->alloc = alloc;
    sb->internal = st;
    return PROVEN_OK;
}

void proven_fs_sandbox_destroy(proven_fs_sandbox_t *sb) {
    if (!sb || !sb->internal) return;
    sb_state_t *st = (sb_state_t *)sb->internal;
    proven_allocator_t a = sb->alloc;
    for (proven_size_t i = 0; i < st->n_allow; ++i) {
        proven_fs_scope_close(&st->allows[i].scope);
        proven_u8str_destroy(a, &st->allows[i].root_canon);
    }
    for (proven_size_t i = 0; i < st->n_deny; ++i) {
        proven_u8str_destroy(a, &st->denies[i].path_canon);
    }
    if (st->allows) a.free_fn(a.ctx, st->allows);
    if (st->denies) a.free_fn(a.ctx, st->denies);
    a.free_fn(a.ctx, st);
    *sb = (proven_fs_sandbox_t){0};
}

proven_err_t proven_fs_sandbox_allow(proven_fs_sandbox_t *sb, proven_u8str_view_t root_path,
                                     proven_fs_policy_t policy) {
    if (!sb || !sb->internal || !proven_alloc_is_valid(sb->alloc)) return PROVEN_ERR_INVALID_ARG;
    sb_state_t *st = (sb_state_t *)sb->internal;
    proven_err_t e = sb_grow_allows(sb->alloc, st);
    if (!proven_is_ok(e)) return e;

    proven_result_scope_t sr = proven_fs_scope_open(sb->alloc, root_path, policy);
    if (!proven_is_ok(sr.err)) return sr.err;
    proven_result_u8str_t rc = proven_fs_dirh_final_name(sb->alloc, sr.value.root);
    if (!proven_is_ok(rc.err)) {
        proven_fs_scope_close(&sr.value);
        return rc.err;
    }
    st->allows[st->n_allow++] = (sb_allow_t){ .scope = sr.value, .root_canon = rc.value };
    return PROVEN_OK;
}

/* Where `cand` leads, absolute: the real name of what is there, and for what is not, of its nearest
 * directory that is, with the rest behind it. */
static proven_err_t sb_resolve_candidate_abs(proven_allocator_t alloc, proven_u8str_view_t cand,
                                             proven_u8str_t *out_abs) {
    *out_abs = (proven_u8str_t){0};
    proven_result_u8str_t c = proven_fs_canonical(alloc, NULL, cand);
    if (proven_is_ok(c.err)) {
        *out_abs = c.value;
        return PROVEN_OK;
    }
    if (c.err != PROVEN_ERR_NOT_FOUND) return c.err;

    /* Walk up lexical parents until an existing ancestor yields its canonical path. */
    proven_u8str_t norm = {0};
    proven_err_t e = proven_path_normalize(alloc, cand, FSI_PATH_STYLE, PROVEN_PATH_NORM_REJECT_ESCAPE, &norm);
    if (!proven_is_ok(e)) return e;
    proven_u8str_view_t cur = proven_u8str_as_view(&norm);
    proven_u8str_view_t parent = cur;
    proven_u8str_t base_canon = {0};
    while (parent.size > 0) {
        parent = proven_path_dirname(parent, FSI_PATH_STYLE);
        if (parent.size == 0) break;
        proven_result_u8str_t pc = proven_fs_canonical(alloc, NULL, parent);
        if (proven_is_ok(pc.err)) {
            base_canon = pc.value;
            break;
        }
        if (pc.err != PROVEN_ERR_NOT_FOUND) {
            proven_u8str_destroy(alloc, &norm);
            return pc.err;
        }
    }
    if (base_canon.internal.len == 0) {
        if (proven_path_classify(cur, FSI_PATH_STYLE).kind != PROVEN_PATH_KIND_RELATIVE) {
            *out_abs = norm;
            return PROVEN_OK;
        }
        /* No name of a relative path is there: it is under the current directory. */
        const proven_result_u8str_t here = proven_fs_canonical(alloc, NULL, PROVEN_LIT("."));
        if (!proven_is_ok(here.err)) {
            proven_u8str_destroy(alloc, &norm);
            return here.err;
        }
        base_canon = here.value;
        parent = (proven_u8str_view_t){ cur.ptr, 0 };
    }
    proven_size_t off = parent.size;
    while (off < cur.size && proven_path_is_sep(cur.ptr[off], FSI_PATH_STYLE)) ++off;
    proven_u8str_view_t tail = { cur.ptr + off, cur.size - off };
    e = proven_path_join(alloc, proven_u8str_as_view(&base_canon), tail, FSI_PATH_STYLE, out_abs);
    proven_u8str_destroy(alloc, &base_canon);
    proven_u8str_destroy(alloc, &norm);
    return e;
}

proven_err_t proven_fs_sandbox_deny(proven_fs_sandbox_t *sb, proven_u8str_view_t deny_path) {
    if (!sb || !sb->internal || !proven_alloc_is_valid(sb->alloc) || deny_path.size == 0) {
        return PROVEN_ERR_INVALID_ARG;
    }
    sb_state_t *st = (sb_state_t *)sb->internal;
    proven_err_t e = sb_grow_denies(sb->alloc, st);
    if (!proven_is_ok(e)) return e;

    sb_deny_t entry = {0};
    proven_result_u8str_t dc = proven_fs_canonical(sb->alloc, NULL, deny_path);
    if (proven_is_ok(dc.err)) {
        entry.path_canon = dc.value;
        proven_fs_obj_id_t oid = {0};
        if (proven_fs_obj_id_path(sb->alloc, proven_u8str_as_view(&entry.path_canon), &oid) == PROVEN_OK) {
            entry.obj_id = oid;
            entry.has_id = true;
        }
    } else if (dc.err == PROVEN_ERR_NOT_FOUND) {
        /* Not there yet: kept as a candidate would be resolved, or the two would never meet. */
        e = sb_resolve_candidate_abs(sb->alloc, deny_path, &entry.path_canon);
        if (!proven_is_ok(e)) return e;
    } else {
        return dc.err;
    }

    st->denies[st->n_deny++] = entry;
    return PROVEN_OK;
}

const proven_fs_scope_t *proven_fs_sandbox_scope(const proven_fs_sandbox_t *sb, proven_size_t index) {
    if (!sb || !sb->internal) return NULL;
    const sb_state_t *st = (const sb_state_t *)sb->internal;
    if (index >= st->n_allow) return NULL;
    return &st->allows[index].scope;
}

static bool path_is_prefix_or_eq(proven_u8str_view_t root, proven_u8str_view_t cand, proven_u8str_view_t *out_rel) {
    proven_size_t rlen = root.size;
    while (rlen > 1u && proven_path_is_sep(root.ptr[rlen - 1u], FSI_PATH_STYLE)) --rlen;
    if (cand.size < rlen) return false;
    const proven_u8str_view_t rslice = { root.ptr, rlen };
    const proven_u8str_view_t cslice = { cand.ptr, rlen };
    if (!proven_path_same_lexical(rslice, cslice, FSI_PATH_STYLE)) return false;
    if (cand.size == rlen) {
        if (out_rel) *out_rel = (proven_u8str_view_t){ cand.ptr, 0 };
        return true;
    }
    if (rlen == 1u && proven_path_is_sep(root.ptr[0], FSI_PATH_STYLE)) {
        if (out_rel) *out_rel = (proven_u8str_view_t){ cand.ptr + 1u, cand.size - 1u };
        return true;
    }
    if (!proven_path_is_sep(cand.ptr[rlen], FSI_PATH_STYLE)) return false;
    proven_size_t off = rlen + 1u;
    while (off < cand.size && proven_path_is_sep(cand.ptr[off], FSI_PATH_STYLE)) ++off;
    if (out_rel) *out_rel = (proven_u8str_view_t){ cand.ptr + off, cand.size - off };
    return true;
}

static bool obj_id_hits_deny(const sb_state_t *st, proven_fs_obj_id_t id) {
    for (proven_size_t i = 0; i < st->n_deny; ++i) {
        if (st->denies[i].has_id && proven_fs_obj_id_eq(id, st->denies[i].obj_id)) return true;
    }
    return false;
}

proven_err_t proven_fs_sandbox_resolve(const proven_fs_sandbox_t *sb, proven_u8str_view_t candidate_path,
                                       proven_size_t *out_scope_index, proven_u8str_t *out_rel_path,
                                       proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    if (!sb || !sb->internal || !proven_alloc_is_valid(sb->alloc) || !out_scope_index || !out_rel_path || candidate_path.size == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    const sb_state_t *st = (const sb_state_t *)sb->internal;

    const proven_path_parts_t parts = proven_path_classify(candidate_path, FSI_PATH_STYLE);
    if (parts.kind == PROVEN_PATH_KIND_WIN_DEVICE || parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED) {
        set_deny(deny, PROVEN_FS_DENY_DEVICE_NAMESPACE, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    if (parts.kind == PROVEN_PATH_KIND_WIN_UNC || parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED_UNC) {
        for (proven_size_t i = 0; i < st->n_allow; ++i) {
            if (st->allows[i].scope.policy.rules & PROVEN_FS_RULE_NO_UNC_REMOTE) {
                set_deny(deny, PROVEN_FS_DENY_UNC_OR_REMOTE, PROVEN_ERR_PERMISSION);
                return PROVEN_ERR_PERMISSION;
            }
        }
    }

    proven_u8str_t resolved = {0};
    proven_err_t e = sb_resolve_candidate_abs(sb->alloc, candidate_path, &resolved);
    if (!proven_is_ok(e)) {
        set_deny(deny, PROVEN_FS_DENY_OUTSIDE_SANDBOX, e);
        return e;
    }
    const proven_u8str_view_t rv = proven_u8str_as_view(&resolved);

    /* Reject explicit deny path prefixes before selecting an allow scope. */
    for (proven_size_t j = 0; j < st->n_deny; ++j) {
        if (path_is_prefix_or_eq(proven_u8str_as_view(&st->denies[j].path_canon), rv, NULL)) {
            proven_u8str_destroy(sb->alloc, &resolved);
            set_deny(deny, PROVEN_FS_DENY_DENY_LIST, PROVEN_ERR_PERMISSION);
            return PROVEN_ERR_PERMISSION;
        }
    }

    proven_size_t best_idx = 0;
    proven_size_t best_len = 0;
    bool found = false;
    proven_u8str_view_t best_rel = {0};
    for (proven_size_t i = 0; i < st->n_allow; ++i) {
        proven_u8str_view_t rel = {0};
        const proven_u8str_view_t root_v = proven_u8str_as_view(&st->allows[i].root_canon);
        if (path_is_prefix_or_eq(root_v, rv, &rel)) {
            if (!found || root_v.size > best_len) {
                best_idx = i;
                best_len = root_v.size;
                best_rel = rel;
                found = true;
            }
        }
    }
    if (!found) {
        proven_u8str_destroy(sb->alloc, &resolved);
        set_deny(deny, PROVEN_FS_DENY_OUTSIDE_SANDBOX, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }

    const proven_fs_scope_t *scope = &st->allows[best_idx].scope;
    if (obj_id_hits_deny(st, scope->root_id)) {
        proven_u8str_destroy(sb->alloc, &resolved);
        set_deny(deny, PROVEN_FS_DENY_DENY_LIST, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }

    scope_names_t segs;
    proven_size_t nseg = 0;
    e = parse_rel_segments(best_rel, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(sb->alloc, &resolved);
        return e;
    }

    /* Check intermediate directories and existing leaf object IDs against the deny list. */
    if (nseg > 0) {
        proven_sys_fs_open_result_t why = PROVEN_SYS_FS_OPEN_OK;
        proven_sys_dirh_t cur = proven_sys_fs_dirh_dup(FSI_DIRH_SYS(scope->root), &why);
        if (!proven_sys_fs_dirh_valid(cur)) {
            proven_u8str_destroy(sb->alloc, &resolved);
            return map_pal_open_deny(why, deny);
        }
        const bool follow = scope_follow_symlinks(scope->policy.rules);
        const bool allow_nlr = scope_allow_non_link_reparse(scope->policy.rules);
        for (proven_size_t k = 0; k < nseg; ++k) {
            const scope_seg_t seg = seg_at(&segs, k);
            proven_sys_dirh_t next = proven_sys_fs_dirh_open_at_ex(cur, seg.c, follow, allow_nlr, &why);
            if (proven_sys_fs_dirh_valid(next)) {
                proven_sys_fs_dirh_close(cur);
                cur = next;
                e = check_dirh_rules(scope, cur, &seg, deny);
                if (!proven_is_ok(e)) {
                    proven_sys_fs_dirh_close(cur);
                    proven_u8str_destroy(sb->alloc, &resolved);
                    return e;
                }
                proven_fs_obj_id_t oid = {0};
                if (proven_fs_obj_id_dirh(fsi_dirh(cur), &oid) == PROVEN_OK && obj_id_hits_deny(st, oid)) {
                    proven_sys_fs_dirh_close(cur);
                    proven_u8str_destroy(sb->alloc, &resolved);
                    set_deny(deny, PROVEN_FS_DENY_DENY_LIST, PROVEN_ERR_PERMISSION);
                    return PROVEN_ERR_PERMISSION;
                }
            } else if (why == PROVEN_SYS_FS_OPEN_NOT_DIR && k + 1u == nseg) {
                proven_sys_fs_stat_t sse = {0};
                if (proven_sys_fs_stat_at(cur, seg.c, &sse) == PROVEN_SYS_FS_STAT_OK) {
                    proven_fs_obj_id_t lid = { .volume_id = sse.dev, .file_id_lo = sse.ino, .file_id_hi = 0u,
                                               .nlink = sse.nlink, .reliable = true };
                    proven_sys_file_handle_t lf = proven_sys_fs_open_at_ex(cur, seg.c, PROVEN_SYS_FS_PROBE, follow, allow_nlr, &why);
                    if (why == PROVEN_SYS_FS_OPEN_OK) {
                        (void)proven_fs_obj_id_file(fsi_file(lf), &lid);
                        (void)proven_sys_fs_close(lf);
                    }
                    if (obj_id_hits_deny(st, lid)) {
                        proven_sys_fs_dirh_close(cur);
                        proven_u8str_destroy(sb->alloc, &resolved);
                        set_deny(deny, PROVEN_FS_DENY_DENY_LIST, PROVEN_ERR_PERMISSION);
                        return PROVEN_ERR_PERMISSION;
                    }
                }
            } else if (why == PROVEN_SYS_FS_OPEN_NOT_FOUND) {
                break;
            } else {
                proven_sys_fs_dirh_close(cur);
                proven_u8str_destroy(sb->alloc, &resolved);
                return map_pal_open_deny(why, deny);
            }
        }
        proven_sys_fs_dirh_close(cur);
    }

    proven_result_u8str_t rel_out = proven_u8str_create_from_view(sb->alloc, best_rel);
    proven_u8str_destroy(sb->alloc, &resolved);
    if (!proven_is_ok(rel_out.err)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, rel_out.err);
        return rel_out.err;
    }
    *out_scope_index = best_idx;
    *out_rel_path = rel_out.value;
    return PROVEN_OK;
}

/* ------------------------------------------------------------------------------------------ */
/* for the scoped forms of fs_ops.h (fs_scope_internal.h)                                      */
/* ------------------------------------------------------------------------------------------ */

proven_err_t proven_internal_scope_caps(const proven_fs_scope_t *scope, proven_u32 caps, proven_fs_deny_reason_t *deny) {
    if (!scope || !FSI_DIRH_OK(scope->root)) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    if ((scope->policy.allow_caps & caps) != caps) {
        set_deny(deny, PROVEN_FS_DENY_CAPABILITY, PROVEN_ERR_PERMISSION);
        return PROVEN_ERR_PERMISSION;
    }
    return PROVEN_OK;
}

proven_err_t proven_internal_scope_parent(const proven_fs_scope_t *scope, proven_u8str_view_t rel, proven_u32 caps,
                                          proven_fs_dirh_t *parent, proven_byte_t *leaf, proven_size_t *leaf_len,
                                          proven_fs_deny_reason_t *deny) {
    set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_OK);
    proven_err_t e = proven_internal_scope_caps(scope, caps, deny);
    if (!proven_is_ok(e)) return e;
    scope_names_t segs;
    proven_size_t nseg = 0;
    e = parse_rel_segments(rel, scope->policy.rules, &segs, &nseg, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 0) {
        set_deny(deny, PROVEN_FS_DENY_NONE, PROVEN_ERR_INVALID_ARG);
        return PROVEN_ERR_INVALID_ARG;
    }
    proven_sys_dirh_t d = {0};
    e = descend_to_parent(scope, &segs, nseg - 1u, &d, deny);
    if (!proven_is_ok(e)) return e;
    if (nseg == 1u) {
        e = check_dirh_rules(scope, d, NULL, deny);
        if (!proven_is_ok(e)) { proven_sys_fs_dirh_close(d); return e; }
    }
    const scope_seg_t lf_name = seg_at(&segs, nseg - 1u), *lf = &lf_name;
    e = precheck_leaf_stat(scope, d, lf, false, deny);
    if (proven_is_ok(e) && (scope->policy.rules & PROVEN_FS_RULE_NO_CROSS_MOUNT)) {
        proven_sys_fs_stat_t st = {0};
        if (proven_sys_fs_stat_at(d, lf->c, &st) == PROVEN_SYS_FS_STAT_OK && !st.is_link && !leaf_on_parent_volume(d, &st)) {
            set_deny(deny, PROVEN_FS_DENY_CROSS_MOUNT, PROVEN_ERR_PERMISSION);
            e = PROVEN_ERR_PERMISSION;
        }
    }
    if (!proven_is_ok(e)) { proven_sys_fs_dirh_close(d); return e; }
    for (proven_size_t i = 0; i < lf->len; ++i) leaf[i] = (proven_byte_t)lf->c[i];
    leaf[lf->len] = 0;
    *leaf_len = lf->len;
    *parent = fsi_dirh(d);
    return PROVEN_OK;
}
