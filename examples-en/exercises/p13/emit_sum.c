/* Reference answer: write the sum once and check that the bytes really left.
   Success from fprintf may only mean the bytes entered the buffer, so check
   fflush and ferror too. */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

[[nodiscard]] static bool emit_sum(FILE *out, int64_t sum)
{
    if (fprintf(out, "%" PRId64 "\n", sum) < 0) return false;
    /* actually push the buffer out */
    if (fflush(out) != 0) return false;
    return !ferror(out);
}

int main(void)
{
    printf("to stdout: %s\n", emit_sum(stdout, 60) ? "ok" : "write error");
    /* a read-only stream makes writing fail */
    FILE *ro = fopen("/dev/null", "r");
    if (ro == nullptr) return 1;
    printf("to a read-only stream: %s\n", emit_sum(ro, 60) ? "ok" : "write error");
    fclose(ro);
    return 0;
}
