// GObject's way: the boilerplate that defines one kind that does the same job.
#pragma once
#include <glib-object.h>

typedef struct _DemoShape { GObject parent_instance; long w, h; } DemoShape;
typedef struct _DemoShapeClass {
    GObjectClass parent_class;
    long (*area)(const DemoShape *);
} DemoShapeClass;

GType demo_shape_get_type(void);
#define DEMO_TYPE_SHAPE (demo_shape_get_type())
#define DEMO_SHAPE(obj) (G_TYPE_CHECK_INSTANCE_CAST((obj), DEMO_TYPE_SHAPE, DemoShape))
#define DEMO_SHAPE_GET_CLASS(obj) (G_TYPE_INSTANCE_GET_CLASS((obj), DEMO_TYPE_SHAPE, DemoShapeClass))

G_DEFINE_TYPE(DemoShape, demo_shape, G_TYPE_OBJECT)

[[gnu::noinline]] static long demo_shape_area_impl(const DemoShape *s) { return s->w * s->h; }
static void demo_shape_class_init(DemoShapeClass *k) { k->area = demo_shape_area_impl; }
static void demo_shape_init(DemoShape *s) { (void)s; }

static DemoShape *demo_shape_new(long w, long h)
{
    DemoShape *s = g_object_new(DEMO_TYPE_SHAPE, nullptr);
    s->w = w; s->h = h;
    return s;
}
