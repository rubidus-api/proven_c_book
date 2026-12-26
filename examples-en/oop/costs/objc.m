// Objective-C (GNU runtime): sending a message, and calling the same function directly.
#include <stdio.h>
#include <objc/runtime.h>
#include "timing.h"

enum { N = 1 << 16 };

__attribute__((objc_root_class))
@interface Shape { Class isa; long w, h; }
- (long)area;
@end
@implementation Shape
- (long)area { return w * h; }
@end

int main(void)
{
    id s = class_createInstance(objc_getClass("Shape"), 0);
    SEL sel = @selector(area);
    long (*volatile slot)(id, SEL) =
        (long (*)(id, SEL))(void (*)(void))class_getMethodImplementation(objc_getClass("Shape"), sel);
    long (*direct)(id, SEL) = slot;
    double t_dir, t_msg;
    long sum = 0;
    printf("Objective-C, GNU runtime (libobjc)\n");
    printf("  object head isa             : %zu bytes\n", sizeof(Class));
    BEST_OF(t_dir, for (int i = 0; i < N; i++) sum += direct(s, sel); );
    BEST_OF(t_msg, for (int i = 0; i < N; i++) sum += [(Shape *)s area]; );
    printf("  message [s area]            : %.1fx calling the already found function\n", t_msg / t_dir);
    object_dispose(s);
    return sum != 0;
}
