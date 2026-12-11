/* Header of a library built as C. Readable from both C and C++. */
#ifndef MYLIB_H
#define MYLIB_H

#ifdef __cplusplus
extern "C" {
#endif

int  mylib_add(int a, int b);
void mylib_reset(void);

#ifdef __cplusplus
}
#endif

#endif
