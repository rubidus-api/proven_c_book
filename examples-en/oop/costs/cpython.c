// CPython: sizes of the object head and the type object; time to create and destroy the smallest object.
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#include <stdlib.h>
#include "timing.h"

enum { N = 1 << 14 };

int main(void)
{
    static void *volatile raw[N];
    static PyObject *obj[N];
    double t_raw, t_obj;
    Py_InitializeEx(0);
    printf("CPython %d.%d.%d\n", PY_MAJOR_VERSION, PY_MINOR_VERSION, PY_MICRO_VERSION);
    printf("  object head PyObject        : %zu bytes\n", sizeof(PyObject));
    printf("  table of a type PyTypeObject: %zu bytes\n", sizeof(PyTypeObject));
    BEST_OF(t_raw,
        for (int i = 0; i < N; i++) raw[i] = malloc(sizeof(PyObject));
        for (int i = 0; i < N; i++) free(raw[i]);
    );
    BEST_OF(t_obj,
        for (int i = 0; i < N; i++) obj[i] = PyObject_CallNoArgs((PyObject *)&PyBaseObject_Type);
        for (int i = 0; i < N; i++) Py_DECREF(obj[i]);
    );
    printf("  create+destroy object()     : %.1fx malloc+free of the same size\n", t_obj / t_raw);
    return Py_FinalizeEx() < 0;
}
