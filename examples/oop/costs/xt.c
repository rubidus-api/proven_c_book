// X Toolkit Intrinsics: 클래스 레코드와 위젯의 공통 부분의 크기.
// 위젯을 만들려면 디스플레이가 있어야 하므로 시간은 재지 않는다.
#include <stdio.h>
#include <X11/IntrinsicP.h>
#include <X11/CoreP.h>

int main(void)
{
    printf("Xt (X11R%d series)\n", XT_REVISION);
    printf("  class record (Core part)    : %zu bytes\n", sizeof(CoreClassPart));
    printf("  Core part of one widget     : %zu bytes\n", sizeof(CorePart));
    return 0;
}
