// 같은 도형 하나를 이 부의 표와 GObject 로 지어, 크기와 시간을 잰다.
// 시간은 배수만 적는다 --- 기계와 회차마다 다르다. 기준은 직접 호출이다.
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
    // 1. 크기 --- 바이트 수는 이 기계(포인터 8바이트)의 값이다
    GTypeQuery q;
    g_type_query(DEMO_TYPE_SHAPE, &q);
    printf("size (bytes)\n");
    printf("  one object, table       : %zu  (head %zu)\n", sizeof(tshape), sizeof(struct tshape_ops *));
    printf("  one object, GObject     : %zu  (head %zu)\n", sizeof(DemoShape), sizeof(GObject));
    printf("  one kind: table / class : %zu / %u\n", sizeof(struct tshape_ops), q.class_size);

    // 2. 만들고 지우기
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

    // 3. 부르기 --- 같은 종류만 있으므로 간접 호출은 예측이 맞는다
    for (int i = 0; i < N; i++) { ta[i] = tshape_new(i, 2); ga[i] = demo_shape_new(i, 2); }
    double d_t = 1e9, t_t = 1e9, g_cls = 1e9, g_chk = 1e9;
    // 합계는 정수로 모은다. double 이면 호출마다 합계가 스택에 내려갔다 올라와(System V 에는
    // 불린 쪽이 지키는 실수 레지스터가 없다) 그 지연이 호출의 비용을 가린다.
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
            // 최적화하지 않은 빌드에서 DEMO_SHAPE() 가 하는 일: 실행 때 종류를 확인한다.
            // (-O2 에서는 GLib 헤더가 이 확인을 끈다 --- __OPTIMIZE__)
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
    // 검산: 네 방법이 같은 합을 내야 컴파일러가 일을 지우지 않았다는 뜻이다
    printf("check %s\n", (s_d == s_t && s_d == s_c && s_d == s_k) ? "ok" : "mismatch");
    return 0;
}
