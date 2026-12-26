// Build the same shape with this part's table and with GObject, and measure size and time.
// Time is printed only as ratios --- it differs by machine and by run. The baseline is the direct call.
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <time.h>
#include "table_type.h"
#include "gobject_type.h"

enum { N = 1 << 16, ROUNDS = 40 };

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static double min_of(double a, double b) { return a < b ? a : b; }

int main(void)
{
    // 1. Size --- byte counts are for this machine (8-byte pointers)
    GTypeQuery q;
    g_type_query(DEMO_TYPE_SHAPE, &q);
    printf("size (bytes)\n");
    printf("  one object, table       : %zu  (head %zu)\n", sizeof(tshape), sizeof(struct tshape_ops *));
    printf("  one object, GObject     : %zu  (head %zu)\n", sizeof(DemoShape), sizeof(GObject));
    printf("  one kind: table / class : %zu / %u\n", sizeof(struct tshape_ops), q.class_size);

    // 2. Create and destroy
    static tshape *ta[N];
    static DemoShape *ga[N];
    double t_new = 1e9, g_new = 1e9;
    for (int r = 0; r < ROUNDS; r++) {
        double t0 = now();
        for (int i = 0; i < N; i++) ta[i] = tshape_new(i, 2);
        for (int i = 0; i < N; i++) tshape_free(ta[i]);
        t_new = min_of(t_new, now() - t0);
        t0 = now();
        for (int i = 0; i < N; i++) ga[i] = demo_shape_new(i, 2);
        for (int i = 0; i < N; i++) g_object_unref(ga[i]);
        g_new = min_of(g_new, now() - t0);
    }

    // 3. Calling --- only one kind, so the indirect call is predicted correctly
    for (int i = 0; i < N; i++) { ta[i] = tshape_new(i, 2); ga[i] = demo_shape_new(i, 2); }
    double d_t = 1e9, t_t = 1e9, g_cls = 1e9, g_chk = 1e9;
    // The sum is an integer. With double it would be spilled to the stack around every call
    // (System V has no callee-saved floating registers), and that delay hides the cost of the call.
    long s_d = 0, s_t = 0, s_c = 0, s_k = 0;
    for (int r = 0; r < ROUNDS; r++) {
        double t0 = now(); s_d = 0;
        for (int i = 0; i < N; i++) s_d += trect_area(ta[i]);
        d_t = min_of(d_t, now() - t0);
        t0 = now(); s_t = 0;
        for (int i = 0; i < N; i++) s_t += ta[i]->ops->area(ta[i]);
        t_t = min_of(t_t, now() - t0);
        t0 = now(); s_c = 0;
        for (int i = 0; i < N; i++) s_c += DEMO_SHAPE_GET_CLASS(ga[i])->area(ga[i]);
        g_cls = min_of(g_cls, now() - t0);
        t0 = now(); s_k = 0;
        for (int i = 0; i < N; i++) {
            // What DEMO_SHAPE() does in an unoptimised build: check the kind at run time.
            // (With -O2 the GLib headers turn this check off --- __OPTIMIZE__)
            DemoShape *o = (DemoShape *)g_type_check_instance_cast((GTypeInstance *)ga[i], DEMO_TYPE_SHAPE);
            s_k += DEMO_SHAPE_GET_CLASS(o)->area(o);
        }
        g_chk = min_of(g_chk, now() - t0);
    }
    for (int i = 0; i < N; i++) { tshape_free(ta[i]); g_object_unref(ga[i]); }

    printf("create and destroy (table = 1.0)\n");
    printf("  GObject                 : %.1fx\n", g_new / t_new);
    printf("calling (direct call = 1.0)\n");
    printf("  table                   : %.1fx\n", t_t / d_t);
    printf("  GObject class slot      : %.1fx\n", g_cls / d_t);
    printf("  GObject checked cast + slot : %.1fx\n", g_chk / d_t);
    // Check: all four must give the same sum, or the compiler may have erased the work
    printf("check %s\n", (s_d == s_t && s_d == s_c && s_d == s_k) ? "ok" : "mismatch");
    return 0;
}
