/* 참고 답안: 한 줄만 받는 읽기. 개행으로 끝났으면 한 바이트를 엿보아 둘째 줄을
   거절하고, 버퍼가 꽉 찼는데 개행이 없으면 한 바이트를 엿보아 꼭 맞은 마지막
   줄과 잘린 줄을 가른다. 시험은 tmpfile 로 한다. */
#include <stdio.h>
#include <string.h>

static bool read_single_line(FILE *in, char *buf, size_t cap, const char **why)
{
    if (fgets(buf, (int)cap, in) == nullptr) {
        /* 널만 보고는 둘을 모른다 */
        *why = ferror(in) ? "read error" : "empty input";
        return false;
    }
    size_t len = strlen(buf);
    bool newline = len > 0 && buf[len - 1] == '\n';
    if (newline || len == cap - 1) {
        int next = fgetc(in);                                /* 한 바이트 엿보기 */
        if (ferror(in)) { *why = "read error"; return false; }
        if (next != EOF) {
            *why = newline ? "extra line" : "line too long";
            return false;
        }
    }
    return true;
}

static void test(const char *label, const char *data)
{
    FILE *f = tmpfile();
    if (f == nullptr) return;
    fputs(data, f);
    rewind(f);
    /* 7 바이트까지 담는다 */
    char buf[8];
    const char *why = "";
    bool ok = read_single_line(f, buf, sizeof buf, &why);
    printf("%-14s %s\n", label, ok ? "accepted" : why);
    fclose(f);
}

int main(void)
{
    test("\"1,2\\n\"", "1,2\n");
    test("\"1,2,3,4\"", "1,2,3,4");        /* 꼭 7 바이트, 개행 없음 */
    test("\"1,2,3,45\"", "1,2,3,45");      /* 8 바이트: 잘린다 */
    test("\"1\\n2\\n\"", "1\n2\n");
    test("\"\"", "");
    return 0;
}
