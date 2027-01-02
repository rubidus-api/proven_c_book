/* SPDX-License-Identifier: MIT */
#include "format_internal.h"

proven_fmt_cursor_t proven_fmt_begin(proven_mem_mut_t dst, proven_u8str_view_t pattern) {
    return (proven_fmt_cursor_t){.dst=dst, .pattern=pattern,
        .err=((dst.size && !dst.ptr) || (pattern.size && !pattern.ptr)) ? PROVEN_ERR_INVALID_ARG : PROVEN_OK};
}

static bool digit(unsigned c) { return c - '0' < 10; }
static bool align_char(unsigned c) { return c == '<' || c == '>' || c == '^'; }

static bool number(proven_u8str_view_t *s, proven_size_t *v) {
    *v = 0;
    while (s->size && digit(*s->ptr)) {
        unsigned d = *s->ptr - '0';
        if (*v > (PROVEN_SIZE_MAX - d) / 10) return false;
        *v = *v * 10 + d;
        ++s->ptr;
        --s->size;
    }
    return true;
}

static proven_err_t placeholder(proven_u8str_view_t *s, proven_placeholder_t *p, bool list) {
    *p = (proven_placeholder_t){.spec.fill=' '};
    proven_field_spec_t *spec = &p->spec;
    if (s->size && digit(*s->ptr)) {
        if (!list) return PROVEN_ERR_INVALID_FORMAT;
        p->indexed = true;
        if (!number(s, &p->index)) return PROVEN_ERR_OVERFLOW;
    }
    if (s->size && *s->ptr == ':') {
        ++s->ptr;
        --s->size;
        if (s->size >= 2 && align_char(s->ptr[1]) && *s->ptr != '}' && *s->ptr != '{') {
            spec->fill = (char)*s->ptr++;
            --s->size;
        }
        if (s->size && align_char(*s->ptr)) { spec->align = (char)*s->ptr++; --s->size; }
        if (s->size && (*s->ptr == '+' || *s->ptr == ' ')) { spec->sign = (char)*s->ptr++; --s->size; }
        if (s->size && *s->ptr == '#') { spec->alternate = true; ++s->ptr; --s->size; }
        if (s->size && *s->ptr == '0') { spec->zero = true; ++s->ptr; --s->size; }
        if (!number(s, &spec->width)) return PROVEN_ERR_OVERFLOW;
        if (s->size && *s->ptr == '.') {
            ++s->ptr;
            --s->size;
            spec->has_precision = true;
            if (!s->size || !digit(*s->ptr)) return PROVEN_ERR_INVALID_FORMAT;
            if (!number(s, &spec->precision)) return PROVEN_ERR_OVERFLOW;
        }
        if (s->size && *s->ptr != '}') {
            if (!*s->ptr || *s->ptr == '{') return PROVEN_ERR_INVALID_FORMAT;
            spec->kind = (char)*s->ptr++;
            --s->size;
        }
    }
    if (!s->size || *s->ptr != '}') return PROVEN_ERR_INVALID_FORMAT;
    ++s->ptr;
    --s->size;
    return PROVEN_OK;
}

bool proven_next_field_(proven_fmt_cursor_t *f, proven_placeholder_t *p, bool list) {
    if (!f || f->err) return false;
    proven_u8str_view_t *s = &f->pattern;
    while (s->size) {
        proven_byte_t c = *s->ptr++;
        --s->size;
        if (c == '{' || c == '}') {
            if (s->size && *s->ptr == c) { ++s->ptr; --s->size; }
            else {
                f->err = c == '}' ? PROVEN_ERR_INVALID_FORMAT : placeholder(s,p,list);
                return !f->err;
            }
        }
        if (f->used == f->dst.size) { f->err = PROVEN_ERR_OUT_OF_BOUNDS; return false; }
        f->dst.ptr[f->used++] = c;
    }
    return false;
}

static proven_field_size_t integer(proven_mem_mut_t dst, proven_field_spec_t spec, proven_field_t v) {
    bool neg = v.kind == PROVEN_FIELD_I32 && v.as.i < 0;
    proven_u32 u = v.kind == PROVEN_FIELD_U32 ? v.as.u : (proven_u32)v.as.i;
    if (neg) u = 0u - u;
    char k = spec.kind;
    bool hex = k == 'x' || k == 'X';
    if ((!hex && k && k != 'd') || spec.has_precision || (spec.alternate && !hex))
        return (proven_field_size_t){.err=PROVEN_ERR_INVALID_FORMAT};
    proven_byte_t buf[13];
    proven_size_t i = sizeof buf;
    if (hex) {
        const char *digits = k == 'x' ? "0123456789abcdef" : "0123456789ABCDEF";
        do { buf[--i] = (proven_byte_t)digits[u & 15]; u >>= 4; } while (u);
    } else {
        proven_size_t n;
        proven_err_t err = proven_put_u32((proven_mem_mut_t){buf,10}, u, &n);
        if (err) return (proven_field_size_t){.err=err};
        i -= n;
        for (proven_size_t j=n; j; --j) buf[i+j-1] = buf[j-1];
    }
    proven_size_t digits = sizeof buf - i;
    if (spec.alternate) { buf[--i] = (proven_byte_t)k; buf[--i] = '0'; }
    if (neg || spec.sign) buf[--i] = neg ? '-' : (proven_byte_t)spec.sign;
    proven_size_t n = sizeof buf - i;
    if (n > dst.size) return (proven_field_size_t){PROVEN_ERR_OUT_OF_BOUNDS,0,n,0};
    for (proven_size_t j=0; j<n; ++j) dst.ptr[j] = buf[i+j];
    return (proven_field_size_t){PROVEN_OK,n,n,n-digits};
}

void proven_emit_field_(proven_fmt_cursor_t *f, proven_field_spec_t spec, proven_field_t v) {
    proven_mem_mut_t dst = {f->dst.ptr ? f->dst.ptr + f->used : NULL, f->dst.size - f->used};
    proven_field_size_t r = {0};
    bool text = v.kind == PROVEN_FIELD_TEXT || v.kind == PROVEN_FIELD_CHAR;
    if (text) {
        if (spec.sign || spec.zero || spec.alternate || (spec.kind && spec.kind != 's') ||
            (spec.has_precision && v.kind == PROVEN_FIELD_CHAR)) { f->err=PROVEN_ERR_INVALID_FORMAT; return; }
        proven_u8str_view_t t = v.kind == PROVEN_FIELD_CHAR ?
            (proven_u8str_view_t){(const proven_byte_t *)&v.as.c,1} : v.as.text;
        if (t.size && !t.ptr) { f->err=PROVEN_ERR_INVALID_ARG; return; }
        if (spec.has_precision && spec.precision < t.size) {
            t.size = spec.precision;
            while (t.size && (t.ptr[t.size] & 0xc0) == 0x80) --t.size;
        }
        if (t.size > dst.size) { f->err=PROVEN_ERR_OUT_OF_BOUNDS; return; }
        for (proven_size_t j=0; j<t.size; ++j) dst.ptr[j]=t.ptr[j];
        r.written = r.required = t.size;
    } else if (v.kind == PROVEN_FIELD_EXTERNAL && v.as.external.render) {
        r = v.as.external.render(dst,&spec,v.as.external.object);
    } else if (v.kind == PROVEN_FIELD_U32 || v.kind == PROVEN_FIELD_I32) {
        if (!spec.kind && !spec.width && !spec.has_precision && !spec.alternate && !spec.sign) {
            proven_size_t n;
            f->err = v.kind == PROVEN_FIELD_U32 ? proven_put_u32(dst,v.as.u,&n) : proven_put_i32(dst,v.as.i,&n);
            f->used+=n;
            return;
        }
        r = integer(dst,spec,v);
    } else { f->err=PROVEN_ERR_INVALID_ARG; return; }
    if (r.err) {
        f->err = r.err == PROVEN_ERR_OUT_OF_BOUNDS && (r.written || r.required <= dst.size)
            ? PROVEN_ERR_INVALID_ARG : r.err;
        return;
    }
    if (r.prefix > r.written || r.written != r.required || r.written > dst.size) {
        f->err=PROVEN_ERR_INVALID_ARG;
        return;
    }
    if (spec.width > dst.size) { f->err=PROVEN_ERR_OUT_OF_BOUNDS; return; }
    proven_size_t pad = spec.width > r.written ? spec.width-r.written : 0;
    if (pad) {
        char align = spec.align ? spec.align : (text ? '<' : '>');
        proven_size_t left = align == '^' ? pad/2 : align == '<' ? 0 : pad;
        proven_size_t start = spec.zero && !spec.align ? r.prefix : 0;
        proven_byte_t fill = spec.zero && !spec.align ? '0' : (proven_byte_t)spec.fill;
        for (proven_size_t j=r.written; j>start; --j) dst.ptr[j-1+left]=dst.ptr[j-1];
        for (proven_size_t j=0; j<left; ++j) dst.ptr[start+j]=fill;
        for (proven_size_t j=left; j<pad; ++j) dst.ptr[r.written+j]=fill;
    }
    f->used += r.written + pad;
}

static void step(proven_fmt_cursor_t *f, proven_field_t v) {
    proven_placeholder_t p;
    if (proven_next_field_(f,&p,false)) proven_emit_field_(f,p.spec,v);
    else if (f && !f->err) f->err=PROVEN_ERR_INVALID_ARG;
}
/* Most sequential fields have no options. Consume their literal prefix once
 * and keep both the tag union and the full spec off this path. Braces with
 * escaping or a spec go to the shared parser at the first special byte. */
static inline bool simple(proven_fmt_cursor_t *f) {
    if (!f || f->err) return false;
    while (f->pattern.size) {
        proven_byte_t c=*f->pattern.ptr;
        if (c == '}' || c == '{') {
            if (c != '{' || f->pattern.size < 2 || f->pattern.ptr[1] != '}') return false;
            f->pattern.ptr+=2;
            f->pattern.size-=2;
            return true;
        }
        if (f->used == f->dst.size) { f->err=PROVEN_ERR_OUT_OF_BOUNDS; return false; }
        f->dst.ptr[f->used++]=c;
        ++f->pattern.ptr;
        --f->pattern.size;
    }
    f->err=PROVEN_ERR_INVALID_ARG;
    return false;
}

static inline proven_mem_mut_t room(proven_fmt_cursor_t *f) {
    return (proven_mem_mut_t){f->dst.ptr ? f->dst.ptr+f->used : NULL, f->dst.size-f->used};
}

void proven_fmt_u32(proven_fmt_cursor_t *f, proven_u32 v) {
    if (!simple(f)) { step(f,proven_field_u32(v)); return; }
    proven_size_t n;
    f->err=proven_put_u32(room(f),v,&n);
    f->used+=n;
}
void proven_fmt_i32(proven_fmt_cursor_t *f, proven_i32 v) {
    if (!simple(f)) { step(f,proven_field_i32(v)); return; }
    proven_size_t n;
    f->err=proven_put_i32(room(f),v,&n);
    f->used+=n;
}
void proven_fmt_char(proven_fmt_cursor_t *f, char v) {
    if (!simple(f)) { step(f,proven_field_char(v)); return; }
    if (f->used == f->dst.size) f->err=PROVEN_ERR_OUT_OF_BOUNDS;
    else f->dst.ptr[f->used++]=(proven_byte_t)v;
}
void proven_fmt_text(proven_fmt_cursor_t *f, proven_u8str_view_t v) {
    if (!simple(f)) { step(f,proven_field_text(v)); return; }
    if (v.size && !v.ptr) f->err=PROVEN_ERR_INVALID_ARG;
    else if (v.size > f->dst.size-f->used) f->err=PROVEN_ERR_OUT_OF_BOUNDS;
    else {
        for (proven_size_t i=0; i<v.size; ++i) f->dst.ptr[f->used+i]=v.ptr[i];
        f->used+=v.size;
    }
}
void proven_fmt_field(proven_fmt_cursor_t *f, proven_field_fn fn, const void *o) { step(f,proven_field_external(fn,o)); }

proven_result_mem_view_t proven_fmt_finish(proven_fmt_cursor_t *f) {
    if (!f) return (proven_result_mem_view_t){.err=PROVEN_ERR_INVALID_ARG};
    proven_placeholder_t p;
    if (f->pattern.size && proven_next_field_(f,&p,false)) f->err=PROVEN_ERR_INVALID_ARG;
    if (f->err) return (proven_result_mem_view_t){.err=f->err};
    return (proven_result_mem_view_t){.value={f->dst.ptr,f->used}};
}
