/* Reference answer: rcstr --- a reference-counted string. Call retain when
   sharing it and release when done; the last release frees the block. */
#include <stdckdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct rcstr {
    size_t refs;
    char text[];                        /* flexible array member */
};

/* new string: count 1, owned by the caller */
struct rcstr *rc_new(const char *s)
{
    size_t n = strlen(s), size;
    if (ckd_add(&size, sizeof(struct rcstr), n) || ckd_add(&size, size, 1))
        return nullptr;
    struct rcstr *r = malloc(size);
    if (!r)
        return nullptr;
    r->refs = 1;
    memcpy(r->text, s, n + 1);
    return r;
}

struct rcstr *rc_retain(struct rcstr *r) { r->refs++; return r; }

void rc_release(struct rcstr *r)
{
    if (r && --r->refs == 0)
        free(r);
}

int main(void)
{
    struct rcstr *a = rc_new("shared");
    if (!a)
        return 1;
    struct rcstr *b = rc_retain(a);     /* a second owner */
    rc_release(a);                      /* b still holds it */
    printf("%s (refs %zu)\n", b->text, b->refs);
    rc_release(b);                      /* freed here */
    return 0;
}
