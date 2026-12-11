/* C 로 지은 라이브러리의 헤더. C 에서도 C++ 에서도 읽힌다. */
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
