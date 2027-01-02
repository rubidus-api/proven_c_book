/* SPDX-License-Identifier: MIT */
#include "proven/path.h"
#include "proven/utf.h"
#include "proven/memory.h"
#include "fs_internal.h"

static proven_path_style_t resolve_style(proven_path_style_t style) {
    if (style == PROVEN_PATH_STYLE_HOST) {
#if defined(_WIN32) || defined(_WIN64)
        return PROVEN_PATH_STYLE_WINDOWS;
#else
        return PROVEN_PATH_STYLE_POSIX;
#endif
    }
    return style;
}

static bool ascii_is_alpha(proven_byte_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

static proven_byte_t ascii_lower(proven_byte_t c) {
    return (c >= 'A' && c <= 'Z') ? (proven_byte_t)(c - 'A' + 'a') : c;
}

static proven_byte_t ascii_upper(proven_byte_t c) {
    return (c >= 'a' && c <= 'z') ? (proven_byte_t)(c - 'a' + 'A') : c;
}

static bool ascii_ci_eq(proven_u8str_view_t a, const char *lit, proven_size_t lit_len) {
    if (a.size != lit_len) return false;
    for (proven_size_t i = 0; i < lit_len; ++i) {
        if (ascii_upper(a.ptr[i]) != ascii_upper((proven_byte_t)lit[i])) return false;
    }
    return true;
}

static bool view_valid_text(proven_u8str_view_t s) {
    if (s.size == 0) return false;
    if (!s.ptr) return false;
    for (proven_size_t i = 0; i < s.size; ++i) {
        if (s.ptr[i] == 0) return false;
    }
    return proven_utf8_validate(s, NULL) == PROVEN_OK;
}

static proven_err_t view_text_err(proven_u8str_view_t s, bool allow_empty) {
    if (s.size > 0 && !s.ptr) return PROVEN_ERR_INVALID_ARG;
    if (s.size == 0) return allow_empty ? PROVEN_OK : PROVEN_ERR_INVALID_ARG;
    for (proven_size_t i = 0; i < s.size; ++i) {
        if (s.ptr[i] == 0) return PROVEN_ERR_INVALID_ARG;
    }
    return proven_utf8_validate(s, NULL);
}

bool proven_path_is_sep(proven_byte_t c, proven_path_style_t style) {
    if (resolve_style(style) == PROVEN_PATH_STYLE_WINDOWS) {
        return c == '/' || c == '\\';
    }
    return c == '/';
}

bool proven_internal_path_dos_reserved(proven_u8str_view_t name) {
    if (!name.ptr || name.size == 0) return false;
    proven_size_t stem = 0;
    while (stem < name.size && name.ptr[stem] != '.' && name.ptr[stem] != ':') ++stem;
    while (stem > 0 && name.ptr[stem - 1] == ' ') --stem;
    if (stem == 3) {
        const proven_u8str_view_t v = { name.ptr, 3 };
        return ascii_ci_eq(v, "CON", 3) || ascii_ci_eq(v, "PRN", 3) ||
               ascii_ci_eq(v, "AUX", 3) || ascii_ci_eq(v, "NUL", 3);
    }
    if (stem == 4 && name.ptr[3] >= '1' && name.ptr[3] <= '9') {
        const proven_u8str_view_t v = { name.ptr, 3 };
        return ascii_ci_eq(v, "COM", 3) || ascii_ci_eq(v, "LPT", 3);
    }
    if (stem == 5 && name.ptr[3] == 0xC2u && (name.ptr[4] == 0xB9u || name.ptr[4] == 0xB2u || name.ptr[4] == 0xB3u)) {
        /* Windows reads the superscripts 1, 2 and 3 as the digits. */
        const proven_u8str_view_t v = { name.ptr, 3 };
        return ascii_ci_eq(v, "COM", 3) || ascii_ci_eq(v, "LPT", 3);
    }
    const proven_u8str_view_t whole = { name.ptr, stem };
    return ascii_ci_eq(whole, "CONIN$", 6) || ascii_ci_eq(whole, "CONOUT$", 7);
}

/* Whether `seg`, put first after nothing or after a single separator, would be read as the start of
 * another kind of Windows path: "C:" as a drive, "??" as the NT prefix. "./" before it keeps it a name. */
static bool seg_needs_dot(proven_u8str_view_t seg, proven_path_style_t st, bool rooted) {
    if (st != PROVEN_PATH_STYLE_WINDOWS || seg.size < 2) return false;
    if (rooted) return seg.size == 2 && seg.ptr[0] == '?' && seg.ptr[1] == '?';
    return ascii_is_alpha(seg.ptr[0]) && seg.ptr[1] == ':';
}

static void find_ads_in_rest(proven_path_parts_t *parts) {
    if (!parts->rest.ptr || parts->rest.size == 0) return;
    for (proven_size_t i = 0; i < parts->rest.size; ++i) {
        if (parts->rest.ptr[i] == ':') {
            parts->has_stream = true;
            parts->stream = (proven_u8str_view_t){
                .ptr = parts->rest.ptr + i,
                .size = parts->rest.size - i
            };
            return;
        }
    }
}

proven_path_parts_t proven_path_classify(proven_u8str_view_t path, proven_path_style_t style) {
    proven_path_parts_t parts = {0};
    if (!view_valid_text(path)) return parts;

    const proven_path_style_t st = resolve_style(style);
    if (st == PROVEN_PATH_STYLE_POSIX) {
        if (path.ptr[0] == '/') {
            parts.kind = PROVEN_PATH_KIND_POSIX_ABS;
            parts.root = (proven_u8str_view_t){ path.ptr, 1 };
            proven_size_t rstart = 1;
            while (rstart < path.size && path.ptr[rstart] == '/') ++rstart;
            parts.rest = (proven_u8str_view_t){ path.ptr + rstart, path.size - rstart };
        } else {
            parts.kind = PROVEN_PATH_KIND_RELATIVE;
            parts.root = (proven_u8str_view_t){ path.ptr, 0 };
            parts.rest = path;
        }
        return parts;
    }

    /* Windows namespace classification (Microsoft .NET File Path Formats). */
    const proven_size_t n = path.size;
    const proven_byte_t *p = path.ptr;

    if (n >= 4 && proven_path_is_sep(p[0], st) && proven_path_is_sep(p[1], st) &&
        (p[2] == '?' || p[2] == '.') && proven_path_is_sep(p[3], st)) {
        if (p[2] == '.') {
            parts.kind = PROVEN_PATH_KIND_WIN_DEVICE;
            parts.root = (proven_u8str_view_t){ p, 4 };
            proven_size_t rstart = 4;
            while (rstart < n && proven_path_is_sep(p[rstart], st)) ++rstart;
            parts.rest = (proven_u8str_view_t){ p + rstart, n - rstart };
            return parts;
        }

        /* \\?\UNC\server\share... */
        if (n >= 8 && ascii_ci_eq((proven_u8str_view_t){ p + 4, 3 }, "UNC", 3) &&
            proven_path_is_sep(p[7], st)) {
            parts.kind = PROVEN_PATH_KIND_WIN_EXTENDED_UNC;
            proven_size_t i = 8;
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            proven_size_t s0 = i;
            while (i < n && !proven_path_is_sep(p[i], st)) ++i;
            if (i == s0) {
                parts.root = (proven_u8str_view_t){ p, 8 };
                parts.rest = (proven_u8str_view_t){ p + n, 0 };
                return parts;
            }
            proven_u8str_view_t server = (proven_u8str_view_t){ p + s0, i - s0 };
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            proven_size_t sh0 = i;
            while (i < n && !proven_path_is_sep(p[i], st)) ++i;
            if (i == sh0) {
                parts = (proven_path_parts_t){0};
                return parts;
            }
            parts.server = server;
            parts.share = (proven_u8str_view_t){ p + sh0, i - sh0 };
            if (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.root = (proven_u8str_view_t){ p, i };
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.rest = (proven_u8str_view_t){ p + i, n - i };
            find_ads_in_rest(&parts);
            return parts;
        }

        /* \\?\C:\... or \\?\Volume{...}\... */
        parts.kind = PROVEN_PATH_KIND_WIN_EXTENDED;
        if (n >= 6 && ascii_is_alpha(p[4]) && p[5] == ':') {
            proven_size_t rlen = (n >= 7 && proven_path_is_sep(p[6], st)) ? 7 : 6;
            parts.root = (proven_u8str_view_t){ p, rlen };
            proven_size_t i = rlen;
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.rest = (proven_u8str_view_t){ p + i, n - i };
        } else {
            proven_size_t i = 4;
            while (i < n && !proven_path_is_sep(p[i], st)) ++i;
            if (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.root = (proven_u8str_view_t){ p, i };
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.rest = (proven_u8str_view_t){ p + i, n - i };
        }
        find_ads_in_rest(&parts);
        return parts;
    }

    if (n >= 2 && proven_path_is_sep(p[0], st) && proven_path_is_sep(p[1], st)) {
        proven_size_t i = 2;
        if (i >= n || proven_path_is_sep(p[i], st)) {
            /* Malformed "\\", "//", or "///..." on Windows UNC check */
            return parts;
        }
        proven_size_t s0 = i;
        while (i < n && !proven_path_is_sep(p[i], st)) ++i;
        proven_size_t slen = i - s0;
        if (slen == 1 && (p[s0] == '?' || p[s0] == '.')) return parts;

        while (i < n && proven_path_is_sep(p[i], st)) ++i;
        proven_size_t sh0 = i;
        while (i < n && !proven_path_is_sep(p[i], st)) ++i;
        if (i == sh0) {
            return parts;
        }
        parts.kind = PROVEN_PATH_KIND_WIN_UNC;
        parts.server = (proven_u8str_view_t){ p + s0, slen };
        parts.share = (proven_u8str_view_t){ p + sh0, i - sh0 };
        proven_size_t root_end = (i < n && proven_path_is_sep(p[i], st)) ? (i + 1) : i;
        if (i < n && proven_path_is_sep(p[i], st)) ++i;
        while (i < n && proven_path_is_sep(p[i], st)) ++i;
        parts.root = (proven_u8str_view_t){ p, root_end };
        parts.rest = (proven_u8str_view_t){ p + i, n - i };
        find_ads_in_rest(&parts);
        return parts;
    }

    if (n >= 2 && ascii_is_alpha(p[0]) && p[1] == ':') {
        if (n >= 3 && proven_path_is_sep(p[2], st)) {
            parts.kind = PROVEN_PATH_KIND_WIN_DRIVE_ABS;
            parts.root = (proven_u8str_view_t){ p, 3 };
            proven_size_t i = 3;
            while (i < n && proven_path_is_sep(p[i], st)) ++i;
            parts.rest = (proven_u8str_view_t){ p + i, n - i };
        } else {
            parts.kind = PROVEN_PATH_KIND_WIN_DRIVE_REL;
            parts.root = (proven_u8str_view_t){ p, 2 };
            parts.rest = (proven_u8str_view_t){ p + 2, n - 2 };
        }
        find_ads_in_rest(&parts);
        return parts;
    }

    if (proven_path_is_sep(p[0], st)) {
        parts.kind = PROVEN_PATH_KIND_WIN_ROOTED;
        parts.root = (proven_u8str_view_t){ p, 1 };
        proven_size_t i = 1;
        while (i < n && proven_path_is_sep(p[i], st)) ++i;
        parts.rest = (proven_u8str_view_t){ p + i, n - i };
        find_ads_in_rest(&parts);
        return parts;
    }

    parts.kind = PROVEN_PATH_KIND_RELATIVE;
    parts.root = (proven_u8str_view_t){ p, 0 };
    parts.rest = path;
    find_ads_in_rest(&parts);
    return parts;
}

bool proven_path_is_absolute(proven_u8str_view_t path, proven_path_style_t style) {
    const proven_path_parts_t parts = proven_path_classify(path, style);
    switch (parts.kind) {
        case PROVEN_PATH_KIND_POSIX_ABS:
        case PROVEN_PATH_KIND_WIN_DRIVE_ABS:
        case PROVEN_PATH_KIND_WIN_UNC:
        case PROVEN_PATH_KIND_WIN_DEVICE:
        case PROVEN_PATH_KIND_WIN_EXTENDED:
        case PROVEN_PATH_KIND_WIN_EXTENDED_UNC:
            return true;
        default:
            return false;
    }
}

proven_u8str_view_t proven_path_dirname(proven_u8str_view_t path, proven_path_style_t style) {
    const proven_path_parts_t parts = proven_path_classify(path, style);
    if (parts.kind == PROVEN_PATH_KIND_INVALID) return (proven_u8str_view_t){0};

    proven_size_t end = parts.rest.size;
    while (end > 0 && proven_path_is_sep(parts.rest.ptr[end - 1], style)) --end;
    if (end == 0) {
        return parts.root;
    }

    proven_size_t sep = end;
    while (sep > 0 && !proven_path_is_sep(parts.rest.ptr[sep - 1], style)) --sep;
    if (sep == 0) {
        return parts.root;
    }
    while (sep > 0 && proven_path_is_sep(parts.rest.ptr[sep - 1], style)) --sep;
    const proven_size_t prefix = (proven_size_t)(parts.rest.ptr - path.ptr);
    return (proven_u8str_view_t){ path.ptr, prefix + sep };
}

proven_u8str_view_t proven_path_basename(proven_u8str_view_t path, proven_path_style_t style) {
    const proven_path_parts_t parts = proven_path_classify(path, style);
    if (parts.kind == PROVEN_PATH_KIND_INVALID) return (proven_u8str_view_t){0};

    proven_size_t end = parts.rest.size;
    while (end > 0 && proven_path_is_sep(parts.rest.ptr[end - 1], style)) --end;
    if (end == 0) {
        return (proven_u8str_view_t){ path.ptr, 0 };
    }

    proven_size_t i = end;
    while (i > 0 && !proven_path_is_sep(parts.rest.ptr[i - 1], style)) --i;
    return (proven_u8str_view_t){ parts.rest.ptr + i, end - i };
}

proven_u8str_view_t proven_path_ext(proven_u8str_view_t path, proven_path_style_t style) {
    const proven_u8str_view_t base = proven_path_basename(path, style);
    if (base.size < 3) return (proven_u8str_view_t){ base.ptr, 0 };
    for (proven_size_t i = base.size; i > 0; --i) {
        const proven_size_t idx = i - 1;
        if (base.ptr[idx] == '.') {
            if (idx == 0 || idx + 1 == base.size) {
                return (proven_u8str_view_t){ base.ptr, 0 };
            }
            return (proven_u8str_view_t){ base.ptr + idx, base.size - idx };
        }
    }
    return (proven_u8str_view_t){ base.ptr, 0 };
}

proven_u8str_view_t proven_path_stem(proven_u8str_view_t path, proven_path_style_t style) {
    const proven_u8str_view_t base = proven_path_basename(path, style);
    const proven_u8str_view_t ext = proven_path_ext(path, style);
    if (ext.size > 0) {
        return (proven_u8str_view_t){ base.ptr, base.size - ext.size };
    }
    return base;
}

static bool same_char(proven_byte_t a, proven_byte_t b, proven_path_style_t st) {
    if (st == PROVEN_PATH_STYLE_WINDOWS) {
        if (proven_path_is_sep(a, st) && proven_path_is_sep(b, st)) return true;
        return ascii_lower(a) == ascii_lower(b);
    }
    return a == b;
}

static bool same_trimmed_view(proven_u8str_view_t a, proven_u8str_view_t b, proven_path_style_t st) {
    proven_size_t ai = 0, bi = 0;
    proven_size_t an = a.size, bn = b.size;
    while (an > 0 && proven_path_is_sep(a.ptr[an - 1], st)) --an;
    while (bn > 0 && proven_path_is_sep(b.ptr[bn - 1], st)) --bn;
    while (ai < an && bi < bn) {
        if (!same_char(a.ptr[ai], b.ptr[bi], st)) return false;
        if (proven_path_is_sep(a.ptr[ai], st)) {
            while (ai < an && proven_path_is_sep(a.ptr[ai], st)) ++ai;
            while (bi < bn && proven_path_is_sep(b.ptr[bi], st)) ++bi;
        } else {
            ++ai;
            ++bi;
        }
    }
    return ai == an && bi == bn;
}

bool proven_path_same_lexical(proven_u8str_view_t a, proven_u8str_view_t b, proven_path_style_t style) {
    const proven_path_style_t st = resolve_style(style);
    const proven_path_parts_t pa = proven_path_classify(a, st);
    const proven_path_parts_t pb = proven_path_classify(b, st);
    if (pa.kind == PROVEN_PATH_KIND_INVALID || pb.kind == PROVEN_PATH_KIND_INVALID) return false;
    if (pa.kind != pb.kind) return false;
    if (!same_trimmed_view(pa.root, pb.root, st)) return false;
    return same_trimmed_view(pa.rest, pb.rest, st);
}

static void swap_u8str_success(proven_allocator_t alloc, proven_u8str_t *dst, proven_u8str_t *src) {
    proven_u8str_destroy(alloc, dst);
    *dst = *src;
    *src = (proven_u8str_t){0};
}

typedef struct {
    proven_size_t off;
    proven_size_t len;
} path_seg_t;

static proven_err_t append_root_norm(proven_allocator_t alloc, proven_u8str_t *out,
                                     const proven_path_parts_t *parts, proven_path_style_t st, proven_byte_t sep) {
    switch (parts->kind) {
        case PROVEN_PATH_KIND_POSIX_ABS:
            return proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ &sep, 1 });
        case PROVEN_PATH_KIND_WIN_ROOTED:
            return proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ &sep, 1 });
        case PROVEN_PATH_KIND_WIN_DRIVE_ABS: {
            proven_byte_t buf[3] = { parts->root.ptr[0], ':', sep };
            return proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ buf, 3 });
        }
        case PROVEN_PATH_KIND_WIN_DRIVE_REL:
            return proven_u8str_append_grow(alloc, out, parts->root);
        case PROVEN_PATH_KIND_WIN_UNC: {
            proven_byte_t lead[2] = { sep, sep };
            proven_err_t e = proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ lead, 2 });
            if (!proven_is_ok(e)) return e;
            e = proven_u8str_append_grow(alloc, out, parts->server);
            if (!proven_is_ok(e)) return e;
            if (parts->share.size > 0) {
                e = proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ &sep, 1 });
                if (!proven_is_ok(e)) return e;
                e = proven_u8str_append_grow(alloc, out, parts->share);
                if (!proven_is_ok(e)) return e;
                if (parts->rest.size > 0 || (parts->root.size > 0 && proven_path_is_sep(parts->root.ptr[parts->root.size - 1], st))) {
                    e = proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ &sep, 1 });
                    if (!proven_is_ok(e)) return e;
                }
            }
            return PROVEN_OK;
        }
        case PROVEN_PATH_KIND_WIN_DEVICE: {
            proven_byte_t lead[4] = { sep, sep, '.', sep };
            return proven_u8str_append_grow(alloc, out, (proven_u8str_view_t){ lead, 4 });
        }
        default:
            return PROVEN_OK;
    }
}

proven_err_t proven_path_normalize(
    proven_allocator_t alloc,
    proven_u8str_view_t path,
    proven_path_style_t style,
    unsigned flags,
    proven_u8str_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    const proven_err_t terr = view_text_err(path, false);
    if (!proven_is_ok(terr)) return terr;

    const proven_path_style_t st = resolve_style(style);
    const proven_path_parts_t parts = proven_path_classify(path, st);
    if (parts.kind == PROVEN_PATH_KIND_INVALID) return PROVEN_ERR_INVALID_ARG;

    if (parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED ||
        parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED_UNC) {
        /* Verbatim Win32 extended paths skip OS normalization; do not rewrite segments. */
        proven_u8str_t tmp = {0};
        proven_err_t e = proven_u8str_append_grow(alloc, &tmp, path);
        if (!proven_is_ok(e)) { proven_u8str_destroy(alloc, &tmp); return e; }
        swap_u8str_success(alloc, out, &tmp);
        return PROVEN_OK;
    }

    const proven_byte_t sep = (flags & PROVEN_PATH_NORM_BACKSLASH)
        ? ((st == PROVEN_PATH_STYLE_POSIX) ? '/' : '\\')
        : '/';

    const bool has_root = parts.kind != PROVEN_PATH_KIND_RELATIVE &&
                          parts.kind != PROVEN_PATH_KIND_WIN_DRIVE_REL;
    const bool trailing_sep = (flags & PROVEN_PATH_NORM_KEEP_TRAILING_SEP) &&
                              path.size > 0 && proven_path_is_sep(path.ptr[path.size - 1], st);

    /* Count worst-case segments in rest to size dynamic stack cleanly. */
    proven_size_t max_segs = 1;
    for (proven_size_t i = 0; i < parts.rest.size; ++i) {
        if (proven_path_is_sep(parts.rest.ptr[i], st)) ++max_segs;
    }

    proven_size_t seg_bytes = 0;
    if (PROVEN_CKD_MUL(&seg_bytes, max_segs, sizeof(path_seg_t))) return PROVEN_ERR_OVERFLOW;
    proven_result_mem_mut_t mem = alloc.alloc_fn(alloc.ctx, seg_bytes, _Alignof(path_seg_t));
    if (!proven_is_ok(mem.err)) return mem.err;

    path_seg_t *segs = (path_seg_t *)mem.value.ptr;
    proven_size_t nsegs = 0;
    proven_size_t leading_ups = 0;

    proven_size_t pos = 0;
    while (pos < parts.rest.size) {
        while (pos < parts.rest.size && proven_path_is_sep(parts.rest.ptr[pos], st)) ++pos;
        if (pos >= parts.rest.size) break;
        proven_size_t start = pos;
        while (pos < parts.rest.size && !proven_path_is_sep(parts.rest.ptr[pos], st)) ++pos;
        proven_size_t len = pos - start;

        if (len == 1 && parts.rest.ptr[start] == '.') {
            continue;
        }
        if (len == 2 && parts.rest.ptr[start] == '.' && parts.rest.ptr[start + 1] == '.') {
            if (nsegs > 0) {
                --nsegs;
            } else if (has_root) {
                if (flags & PROVEN_PATH_NORM_REJECT_ESCAPE) {
                    alloc.free_fn(alloc.ctx, segs);
                    return PROVEN_ERR_OUT_OF_BOUNDS;
                }
            } else {
                if (flags & PROVEN_PATH_NORM_REJECT_ESCAPE) {
                    alloc.free_fn(alloc.ctx, segs);
                    return PROVEN_ERR_OUT_OF_BOUNDS;
                }
                ++leading_ups;
            }
            continue;
        }
        segs[nsegs++] = (path_seg_t){ start, len };
    }

    proven_u8str_t tmp = {0};
    proven_err_t e = append_root_norm(alloc, &tmp, &parts, st, sep);
    for (proven_size_t i = 0; proven_is_ok(e) && i < leading_ups; ++i) {
        if (i > 0) e = proven_u8str_append_grow(alloc, &tmp, (proven_u8str_view_t){ &sep, 1 });
        if (proven_is_ok(e)) e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT(".."));
    }
    const bool rooted = parts.kind == PROVEN_PATH_KIND_WIN_ROOTED;
    if (proven_is_ok(e) && nsegs > 0 && leading_ups == 0 && (rooted || parts.kind == PROVEN_PATH_KIND_RELATIVE) &&
        seg_needs_dot((proven_u8str_view_t){ parts.rest.ptr + segs[0].off, segs[0].len }, st, rooted)) {
        e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("."));
        if (proven_is_ok(e)) e = proven_u8str_append_grow(alloc, &tmp, (proven_u8str_view_t){ &sep, 1 });
    }
    for (proven_size_t i = 0; proven_is_ok(e) && i < nsegs; ++i) {
        if (i > 0 || leading_ups > 0) {
            e = proven_u8str_append_grow(alloc, &tmp, (proven_u8str_view_t){ &sep, 1 });
        }
        if (proven_is_ok(e)) {
            e = proven_u8str_append_grow(alloc, &tmp,
                (proven_u8str_view_t){ parts.rest.ptr + segs[i].off, segs[i].len });
        }
    }
    if (proven_is_ok(e) && !has_root && leading_ups == 0 && nsegs == 0) {
        if (parts.kind == PROVEN_PATH_KIND_RELATIVE) {
            e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("."));
        }
    } else if (proven_is_ok(e) && trailing_sep && (leading_ups > 0 || nsegs > 0)) {
        const proven_u8str_view_t cur = proven_u8str_as_view(&tmp);
        if (cur.size == 0 || cur.ptr[cur.size - 1] != sep) {
            e = proven_u8str_append_grow(alloc, &tmp, (proven_u8str_view_t){ &sep, 1 });
        }
    }

    alloc.free_fn(alloc.ctx, segs);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &tmp);
        return e;
    }
    swap_u8str_success(alloc, out, &tmp);
    return PROVEN_OK;
}

proven_err_t proven_path_join(
    proven_allocator_t alloc,
    proven_u8str_view_t base,
    proven_u8str_view_t rel,
    proven_path_style_t style,
    proven_u8str_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    const proven_err_t berr = view_text_err(base, true);
    if (!proven_is_ok(berr)) return berr;
    const proven_err_t rerr = view_text_err(rel, true);
    if (!proven_is_ok(rerr)) return rerr;

    const proven_path_style_t st = resolve_style(style);
    if (base.size == 0 && rel.size == 0) return PROVEN_ERR_INVALID_ARG;
    if (rel.size > 0) {
        const proven_path_parts_t rp = proven_path_classify(rel, st);
        if (rp.kind != PROVEN_PATH_KIND_RELATIVE) return PROVEN_ERR_INVALID_ARG;
    }
    const proven_path_parts_t base_parts = proven_path_classify(base, st);
    if (base.size > 0 && base_parts.kind == PROVEN_PATH_KIND_INVALID) return PROVEN_ERR_INVALID_ARG;

    proven_u8str_t tmp = {0};
    proven_err_t e = PROVEN_OK;
    if (base.size == 0) {
        e = proven_u8str_append_grow(alloc, &tmp, rel);
    } else if (rel.size == 0) {
        e = proven_u8str_append_grow(alloc, &tmp, base);
    } else {
        e = proven_u8str_append_grow(alloc, &tmp, base);
        if (proven_is_ok(e) && !proven_path_is_sep(base.ptr[base.size - 1], st)) {
            if (base_parts.kind != PROVEN_PATH_KIND_WIN_DRIVE_REL || base_parts.rest.size > 0) {
                proven_byte_t sep = '/';
                if (st == PROVEN_PATH_STYLE_WINDOWS) {
                    for (proven_size_t i = 0; i < base.size; ++i) {
                        if (base.ptr[i] == '\\') { sep = '\\'; break; }
                        if (base.ptr[i] == '/') break;
                    }
                }
                e = proven_u8str_append_grow(alloc, &tmp, (proven_u8str_view_t){ &sep, 1 });
            }
        }
        if (proven_is_ok(e)) e = proven_u8str_append_grow(alloc, &tmp, rel);
        /* Onto `\\?\` or `\\?\UNC\` alone, `rel` becomes the server and share, or fails to name them. */
        if (proven_is_ok(e) && proven_path_classify(proven_u8str_as_view(&tmp), st).kind == PROVEN_PATH_KIND_INVALID) e = PROVEN_ERR_INVALID_ARG;
    }

    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &tmp);
        return e;
    }
    swap_u8str_success(alloc, out, &tmp);
    return PROVEN_OK;
}

/* The names of a normalized rest; a "." (all of an empty path, or a guard before a first name) is none. */
static proven_size_t split_segs_into(proven_u8str_view_t rest, proven_path_style_t st, path_seg_t *out) {
    proven_size_t n = 0, pos = 0;
    while (pos < rest.size) {
        while (pos < rest.size && proven_path_is_sep(rest.ptr[pos], st)) ++pos;
        if (pos >= rest.size) break;
        proven_size_t s = pos;
        while (pos < rest.size && !proven_path_is_sep(rest.ptr[pos], st)) ++pos;
        if (pos - s == 1 && rest.ptr[s] == '.') continue;
        if (out) out[n] = (path_seg_t){ s, pos - s };
        ++n;
    }
    return n;
}

proven_err_t proven_path_relative(
    proven_allocator_t alloc,
    proven_u8str_view_t base,
    proven_u8str_view_t target,
    proven_path_style_t style,
    proven_u8str_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    const proven_err_t eb = view_text_err(base, false);
    if (!proven_is_ok(eb)) return eb;
    const proven_err_t et = view_text_err(target, false);
    if (!proven_is_ok(et)) return et;

    const proven_path_style_t st = resolve_style(style);
    proven_u8str_t nb = {0}, nt = {0};
    proven_err_t e = proven_path_normalize(alloc, base, st, 0, &nb);
    if (proven_is_ok(e)) e = proven_path_normalize(alloc, target, st, 0, &nt);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &nb);
        proven_u8str_destroy(alloc, &nt);
        return e;
    }

    const proven_u8str_view_t vb = proven_u8str_as_view(&nb);
    const proven_u8str_view_t vt = proven_u8str_as_view(&nt);
    const proven_path_parts_t pb = proven_path_classify(vb, st);
    const proven_path_parts_t pt = proven_path_classify(vt, st);
    if (pb.kind == PROVEN_PATH_KIND_INVALID || pt.kind == PROVEN_PATH_KIND_INVALID ||
        pb.kind != pt.kind || !same_trimmed_view(pb.root, pt.root, st)) {
        proven_u8str_destroy(alloc, &nb);
        proven_u8str_destroy(alloc, &nt);
        return PROVEN_ERR_INVALID_ARG;
    }

    const proven_size_t bc = split_segs_into(pb.rest, st, NULL);
    const proven_size_t tc = split_segs_into(pt.rest, st, NULL);
    proven_size_t total_segs = 0;
    if (PROVEN_CKD_ADD(&total_segs, bc, tc)) {
        proven_u8str_destroy(alloc, &nb);
        proven_u8str_destroy(alloc, &nt);
        return PROVEN_ERR_OVERFLOW;
    }
    path_seg_t *bs = NULL, *ts = NULL;
    if (total_segs > 0) {
        proven_size_t bytes = 0;
        if (PROVEN_CKD_MUL(&bytes, total_segs, sizeof(path_seg_t))) {
            proven_u8str_destroy(alloc, &nb);
            proven_u8str_destroy(alloc, &nt);
            return PROVEN_ERR_OVERFLOW;
        }
        proven_result_mem_mut_t sm = alloc.alloc_fn(alloc.ctx, bytes, _Alignof(path_seg_t));
        if (!proven_is_ok(sm.err)) {
            proven_u8str_destroy(alloc, &nb);
            proven_u8str_destroy(alloc, &nt);
            return sm.err;
        }
        bs = (path_seg_t *)sm.value.ptr;
        ts = bs + bc;
        (void)split_segs_into(pb.rest, st, bs);
        (void)split_segs_into(pt.rest, st, ts);
    }

    /* Leading ".." segments cannot be cancelled against unknown ancestors above base. */
    proven_size_t b_up = 0, t_up = 0;
    while (b_up < bc && bs[b_up].len == 2 && pb.rest.ptr[bs[b_up].off] == '.' && pb.rest.ptr[bs[b_up].off + 1] == '.') ++b_up;
    while (t_up < tc && ts[t_up].len == 2 && pt.rest.ptr[ts[t_up].off] == '.' && pt.rest.ptr[ts[t_up].off + 1] == '.') ++t_up;
    proven_size_t common = 0;
    if (b_up == 0 && t_up == 0) {
        while (common < bc && common < tc) {
            const proven_u8str_view_t sb = { pb.rest.ptr + bs[common].off, bs[common].len };
            const proven_u8str_view_t stv = { pt.rest.ptr + ts[common].off, ts[common].len };
            if (!same_trimmed_view(sb, stv, st)) break;
            ++common;
        }
    } else if (b_up > 0 || t_up > 0) {
        /* Both normalized relative paths with mismatched leading ".." cannot reliably anchor without cwd. */
        if (b_up != t_up) {
            if (bs) alloc.free_fn(alloc.ctx, bs);
            proven_u8str_destroy(alloc, &nb);
            proven_u8str_destroy(alloc, &nt);
            return PROVEN_ERR_INVALID_ARG;
        }
        common = b_up;
        while (common < bc && common < tc) {
            const proven_u8str_view_t sb = { pb.rest.ptr + bs[common].off, bs[common].len };
            const proven_u8str_view_t stv = { pt.rest.ptr + ts[common].off, ts[common].len };
            if (!same_trimmed_view(sb, stv, st)) break;
            ++common;
        }
    }

    proven_u8str_t tmp = {0};
    const proven_size_t ups = bc - common;
    bool wrote = false;
    for (proven_size_t i = 0; proven_is_ok(e) && i < ups; ++i) {
        if (wrote) e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("/"));
        if (proven_is_ok(e)) e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT(".."));
        wrote = true;
    }
    if (proven_is_ok(e) && !wrote && common < tc &&
        seg_needs_dot((proven_u8str_view_t){ pt.rest.ptr + ts[common].off, ts[common].len }, st, false)) {
        e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("."));
        wrote = true;
    }
    for (proven_size_t i = common; proven_is_ok(e) && i < tc; ++i) {
        if (wrote) e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("/"));
        if (proven_is_ok(e)) {
            e = proven_u8str_append_grow(alloc, &tmp,
                (proven_u8str_view_t){ pt.rest.ptr + ts[i].off, ts[i].len });
        }
        wrote = true;
    }
    if (proven_is_ok(e) && !wrote) {
        e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("."));
    }

    if (bs) alloc.free_fn(alloc.ctx, bs);
    proven_u8str_destroy(alloc, &nb);
    proven_u8str_destroy(alloc, &nt);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &tmp);
        return e;
    }
    swap_u8str_success(alloc, out, &tmp);
    return PROVEN_OK;
}

bool proven_path_name_ok(proven_u8str_view_t name, proven_path_style_t style) {
    if (!view_valid_text(name) || name.size > PROVEN_PATH_NAME_MAX) return false;
    if ((name.size == 1 && name.ptr[0] == '.') ||
        (name.size == 2 && name.ptr[0] == '.' && name.ptr[1] == '.')) {
        return false;
    }
    const proven_path_style_t st = resolve_style(style);
    if (st == PROVEN_PATH_STYLE_POSIX) {
        for (proven_size_t i = 0; i < name.size; ++i) {
            if (name.ptr[i] == '/') return false;
        }
        return true;
    }

    for (proven_size_t i = 0; i < name.size; ++i) {
        const proven_byte_t c = name.ptr[i];
        if (c < 0x20 || c == '\\' || c == '/' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            return false;
        }
    }
    const proven_byte_t last = name.ptr[name.size - 1];
    if (last == ' ' || last == '.') return false;
    return !proven_internal_path_dos_reserved(name);
}

static proven_byte_t safe_name_byte(proven_byte_t c) {
    switch (c) {
        case '<': case '>': case ':': case '"': case '/': case '\\': case '|': case '?': case '*': case 0x7f:
            return '_';
        default:
            return c < 0x20 ? (proven_byte_t)'_' : c;
    }
}

proven_err_t proven_path_safe_name(
    proven_u8str_view_t name,
    proven_byte_t *out,
    proven_size_t cap,
    proven_size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!out || cap < 16) return PROVEN_ERR_INVALID_ARG;
    const proven_err_t terr = view_text_err(name, true);
    if (!proven_is_ok(terr)) return terr;

    proven_u8str_view_t base = name;
    if (base.size > 0) {
        proven_u8str_view_t b = proven_path_basename(name, PROVEN_PATH_STYLE_WINDOWS);
        if (b.size > 0) base = b;
        else base = (proven_u8str_view_t){ name.ptr, 0 };
    }

    /* What Windows drops from the end of a name, and spaces before it. The bytes replaced below are
     * neither, so the name is trimmed as it came. */
    while (base.size > 0 && (base.ptr[base.size - 1] == '.' || base.ptr[base.size - 1] == ' ')) --base.size;
    while (base.size > 0 && base.ptr[0] == ' ') { ++base.ptr; --base.size; }

    proven_size_t stem = base.size, ext = 0;
    if (stem > cap) {
        for (proven_size_t i = base.size; i > 0 && base.size - i < 16; --i) {
            if (base.ptr[i - 1] == '.') { ext = base.size - (i - 1); break; }
        }
        if (ext >= cap) ext = 0;
        stem = cap - ext;
        while (stem > 0 && (base.ptr[stem] & 0xC0u) == 0x80u) --stem;
        if (ext == 0) while (stem > 0 && (base.ptr[stem - 1] == '.' || base.ptr[stem - 1] == ' ')) --stem;
    }

    proven_size_t at = 0;
    for (proven_size_t i = 0; i < stem; ++i) out[at++] = safe_name_byte(base.ptr[i]);
    for (proven_size_t i = base.size - ext; i < base.size; ++i) out[at++] = safe_name_byte(base.ptr[i]);
    if (at == 0) {
        (void)proven_mem_copy(out, cap, (proven_mem_view_t){ (const proven_byte_t *)"dropped", 7 });
        at = 7;
    }
    if (proven_internal_path_dos_reserved((proven_u8str_view_t){ out, at })) {
        /* "_" before it; with no room for that, in place of its first letter. */
        if (at < cap) {
            (void)proven_mem_move(out + 1, cap - 1, (proven_mem_view_t){ out, at });
            ++at;
        }
        out[0] = '_';
    }
    if (out_len) *out_len = at;
    return PROVEN_OK;
}

static bool win_part_is_odd(proven_u8str_view_t seg) {
    if (seg.size == 0) return false;
    if ((seg.size == 1 && seg.ptr[0] == '.') || (seg.size == 2 && seg.ptr[0] == '.' && seg.ptr[1] == '.')) {
        return false;
    }
    if (seg.ptr[seg.size - 1] == '.' || seg.ptr[seg.size - 1] == ' ') return true;
    for (proven_size_t i = 0; i < seg.size; ++i) {
        const proven_byte_t c = seg.ptr[i];
        if (c < 0x20 || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            return false;
        }
    }
    return proven_internal_path_dos_reserved(seg);
}

bool proven_path_win_wants_extended(proven_u8str_view_t path) {
    const proven_path_parts_t parts = proven_path_classify(path, PROVEN_PATH_STYLE_WINDOWS);
    if (parts.kind != PROVEN_PATH_KIND_WIN_DRIVE_ABS && parts.kind != PROVEN_PATH_KIND_WIN_UNC) {
        return false;
    }
    if (parts.kind == PROVEN_PATH_KIND_WIN_UNC && parts.share.size == 0) return false;
    if (path.size >= PROVEN_PATH_WIN_EXTENDED_THRESHOLD) return true;

    proven_size_t pos = 0;
    while (pos < parts.rest.size) {
        while (pos < parts.rest.size && proven_path_is_sep(parts.rest.ptr[pos], PROVEN_PATH_STYLE_WINDOWS)) ++pos;
        if (pos >= parts.rest.size) break;
        proven_size_t s = pos;
        while (pos < parts.rest.size && !proven_path_is_sep(parts.rest.ptr[pos], PROVEN_PATH_STYLE_WINDOWS)) ++pos;
        if (win_part_is_odd((proven_u8str_view_t){ parts.rest.ptr + s, pos - s })) return true;
    }
    return false;
}

proven_err_t proven_path_win_to_extended(
    proven_allocator_t alloc,
    proven_u8str_view_t path,
    bool allow_odd_components,
    proven_u8str_t *out) {
    if (!proven_alloc_is_valid(alloc) || !out) return PROVEN_ERR_INVALID_ARG;
    const proven_err_t terr = view_text_err(path, false);
    if (!proven_is_ok(terr)) return terr;

    const proven_path_parts_t parts = proven_path_classify(path, PROVEN_PATH_STYLE_WINDOWS);
    if (parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED || parts.kind == PROVEN_PATH_KIND_WIN_EXTENDED_UNC) {
        const proven_result_size_t u16sz = proven_utf8_to_utf16_size(path);
        if (!proven_is_ok(u16sz.err)) return u16sz.err;
        if (u16sz.value > PROVEN_PATH_WIN_MAX_UTF16) return PROVEN_ERR_OUT_OF_BOUNDS;
        proven_u8str_t tmp = {0};
        const proven_err_t e = proven_u8str_append_grow(alloc, &tmp, path);
        if (!proven_is_ok(e)) { proven_u8str_destroy(alloc, &tmp); return e; }
        swap_u8str_success(alloc, out, &tmp);
        return PROVEN_OK;
    }

    if (parts.kind != PROVEN_PATH_KIND_WIN_DRIVE_ABS &&
        (parts.kind != PROVEN_PATH_KIND_WIN_UNC || parts.share.size == 0)) {
        return PROVEN_ERR_INVALID_ARG;
    }
    if (!allow_odd_components && parts.has_stream) return PROVEN_ERR_INVALID_ARG;

    /* Normalize dot/dotdot segments in backslash form first, because \\?\ disables OS normalization. */
    proven_u8str_t norm = {0};
    proven_err_t e = proven_path_normalize(
        alloc, path, PROVEN_PATH_STYLE_WINDOWS,
        PROVEN_PATH_NORM_BACKSLASH | PROVEN_PATH_NORM_REJECT_ESCAPE, &norm);
    if (!proven_is_ok(e)) return e;

    const proven_u8str_view_t nv = proven_u8str_as_view(&norm);
    const proven_path_parts_t np = proven_path_classify(nv, PROVEN_PATH_STYLE_WINDOWS);
    if (!allow_odd_components) {
        proven_size_t pos = 0;
        while (pos < np.rest.size) {
            while (pos < np.rest.size && np.rest.ptr[pos] == '\\') ++pos;
            if (pos >= np.rest.size) break;
            proven_size_t s = pos;
            while (pos < np.rest.size && np.rest.ptr[pos] != '\\') ++pos;
            if (!proven_path_name_ok((proven_u8str_view_t){ np.rest.ptr + s, pos - s }, PROVEN_PATH_STYLE_WINDOWS)) {
                proven_u8str_destroy(alloc, &norm);
                return PROVEN_ERR_INVALID_ARG;
            }
        }
    }

    proven_u8str_t tmp = {0};
    if (np.kind == PROVEN_PATH_KIND_WIN_DRIVE_ABS) {
        e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("\\\\?\\"));
        if (proven_is_ok(e)) e = proven_u8str_append_grow(alloc, &tmp, nv);
    } else {
        e = proven_u8str_append_grow(alloc, &tmp, PROVEN_LIT("\\\\?\\UNC\\"));
        if (proven_is_ok(e)) {
            e = proven_u8str_append_grow(alloc, &tmp,
                (proven_u8str_view_t){ nv.ptr + 2, nv.size - 2 });
        }
    }
    proven_u8str_destroy(alloc, &norm);
    if (!proven_is_ok(e)) {
        proven_u8str_destroy(alloc, &tmp);
        return e;
    }

    const proven_result_size_t u16sz = proven_utf8_to_utf16_size(proven_u8str_as_view(&tmp));
    if (!proven_is_ok(u16sz.err) || u16sz.value > PROVEN_PATH_WIN_MAX_UTF16) {
        proven_u8str_destroy(alloc, &tmp);
        return proven_is_ok(u16sz.err) ? PROVEN_ERR_OUT_OF_BOUNDS : u16sz.err;
    }
    swap_u8str_success(alloc, out, &tmp);
    return PROVEN_OK;
}
