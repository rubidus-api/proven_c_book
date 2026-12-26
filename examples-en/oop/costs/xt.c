// X Toolkit Intrinsics: sizes of the common part of a class record and of a widget.
// Creating a widget needs a display, so no time is measured.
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
