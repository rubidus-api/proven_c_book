/* 참고 답안: 합을 한 번만 쓰고, 바이트가 정말 나갔는지까지 확인한다. fprintf
   의 성공은 버퍼에 들어갔다는 뜻일 수 있으므로 fflush 와 ferror 를 함께 본다. */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

[[nodiscard]] static bool emit_sum(FILE *out, int64_t sum)
{
    if (fprintf(out, "%" PRId64 "\n", sum) < 0) return false;
    /* 버퍼를 실제로 내보낸다 */
    if (fflush(out) != 0) return false;
    return !ferror(out);
}

int main(void)
{
    printf("to stdout: %s\n", emit_sum(stdout, 60) ? "ok" : "write error");
    /* 읽기 전용 스트림으로 쓰기 실패를 만든다 */
    FILE *ro = fopen("/dev/null", "r");
    if (ro == nullptr) return 1;
    printf("to a read-only stream: %s\n", emit_sum(ro, 60) ? "ok" : "write error");
    fclose(ro);
    return 0;
}
