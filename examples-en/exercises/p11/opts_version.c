/* Reference answer: an options struct that records its size in the first member.
   The library accepts only the sizes of versions it knows, reads only that much,
   and fills the unknown tail with defaults. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct opts_v1 { size_t size; int width; int height; };          /* v1 */
/* v2: appended only */
struct opts    { size_t size; int width; int height; int dpi; };
static_assert(offsetof(struct opts, height) == offsetof(struct opts_v1, height),
              "old members must keep their offsets");

static bool lib_open(const void *p)
{
    struct opts o = { .dpi = 96 };                 /* defaults */
    size_t size;
    memcpy(&size, p, sizeof size);
    if (size != sizeof(struct opts_v1) && size != sizeof(struct opts)) {
        printf("rejected size %zu\n", size);
        return false;
    }
    memcpy(&o, p, size);                           /* read only what is known */
    printf("size %zu: %dx%d at %d dpi\n", size, o.width, o.height, o.dpi);
    return true;
}

int main(void)
{
    struct opts_v1 old = { .size = sizeof old, .width = 640, .height = 480 };
    struct opts    now = { .size = sizeof now, .width = 800, .height = 600,
                           .dpi = 144 };
    struct opts    forgot = { .width = 1, .height = 1 };   /* size forgotten */
    lib_open(&old);
    lib_open(&now);
    lib_open(&forgot);
    return 0;
}
