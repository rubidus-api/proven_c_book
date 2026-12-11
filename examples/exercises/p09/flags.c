/* 참고 답안: flags --- 권한 깃발을 부호 없는 정수의 비트로 담고,
   켜기 · 끄기 · 묻기를 함수로 감싼다. */
#include <stdio.h>

enum : unsigned {
    PERM_READ  = 1u << 0,
    PERM_WRITE = 1u << 1,
    PERM_EXEC  = 1u << 2,
};

unsigned perm_set(unsigned f, unsigned bit)   { return f | bit; }
unsigned perm_clear(unsigned f, unsigned bit) { return f & ~bit; }
bool perm_has(unsigned f, unsigned bit)       { return (f & bit) == bit; }

int main(void)
{
    unsigned f = 0;
    f = perm_set(f, PERM_READ | PERM_WRITE);
    f = perm_clear(f, PERM_WRITE);
    printf("read %d, write %d, read+exec %d\n", perm_has(f, PERM_READ),
           perm_has(f, PERM_WRITE), perm_has(f, PERM_READ | PERM_EXEC));
    return 0;
}
