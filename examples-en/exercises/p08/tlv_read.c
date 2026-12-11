/* Reference answer: reading tag-length-value --- read the tags you know and
   skip the others by their length. Check the length twice: against the
   format's limit and against the bytes that remain. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { TAG_NAME = 1, TAG_SCORE = 2, MAX_FIELD = 64 };

struct rec { char name[MAX_FIELD + 1]; unsigned score; };

static bool read_tlv(const unsigned char *p, size_t n, struct rec *r)
{
    size_t pos = 0;
    *r = (struct rec){ };
    while (pos < n) {
        if (n - pos < 2)                /* room for tag and length */
            return false;
        unsigned tag = p[pos], len = p[pos + 1];
        pos += 2;
        if (len > MAX_FIELD || len > n - pos)   /* limit, then what remains */
            return false;
        if (tag == TAG_NAME) {
            memcpy(r->name, p + pos, len);
            r->name[len] = '\0';
        } else if (tag == TAG_SCORE && len == 1) {
            r->score = p[pos];
        }                               /* skip unknown tags */
        pos += len;
    }
    return true;
}

int main(void)
{
    const unsigned char v2[] = { 1, 3, 'A', 'd', 'a', 9, 2, 'r', 'd', 2, 1, 88 };
    const unsigned char liar[] = { 1, 200, 'A' };
    struct rec r;
    if (read_tlv(v2, sizeof v2, &r))
        printf("%s %u\n", r.name, r.score);
    printf("liar: %s\n", read_tlv(liar, sizeof liar, &r) ? "accepted" : "rejected");
    return 0;
}
