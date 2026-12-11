/* 참고 답안: 크기를 첫 멤버에 적는 옵션 구조체. 라이브러리는 아는 판의 크기만
   받고, 받은 크기만큼만 읽고, 모르는 끝은 기본값으로 채운다. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct opts_v1 { size_t size; int width; int height; };          /* 판 1 */
/* 판 2: 끝에만 더했다 */
struct opts    { size_t size; int width; int height; int dpi; };
static_assert(offsetof(struct opts, height) == offsetof(struct opts_v1, height),
              "old members must keep their offsets");

static bool lib_open(const void *p)
{
    struct opts o = { .dpi = 96 };                 /* 기본값 */
    size_t size;
    memcpy(&size, p, sizeof size);
    if (size != sizeof(struct opts_v1) && size != sizeof(struct opts)) {
        printf("rejected size %zu\n", size);
        return false;
    }
    memcpy(&o, p, size);                           /* 아는 만큼만 읽는다 */
    printf("size %zu: %dx%d at %d dpi\n", size, o.width, o.height, o.dpi);
    return true;
}

int main(void)
{
    struct opts_v1 old = { .size = sizeof old, .width = 640, .height = 480 };
    struct opts    now = { .size = sizeof now, .width = 800, .height = 600,
                           .dpi = 144 };
    struct opts    forgot = { .width = 1, .height = 1 };   /* 크기를 잊었다 */
    lib_open(&old);
    lib_open(&now);
    lib_open(&forgot);
    return 0;
}
