/* Reference answer: a reader that accepts one line only. If it ended in a
   newline, peek one byte to refuse a second line; if the buffer filled with no
   newline, peek one byte to tell an exact-fit final line from a cut one. Tests
   use tmpfile. */
#include <stdio.h>
#include <string.h>

static bool read_single_line(FILE *in, char *buf, size_t cap, const char **why)
{
    if (fgets(buf, (int)cap, in) == nullptr) {
        /* null alone cannot tell them apart */
        *why = ferror(in) ? "read error" : "empty input";
        return false;
    }
    size_t len = strlen(buf);
    bool newline = len > 0 && buf[len - 1] == '\n';
    if (newline || len == cap - 1) {
        int next = fgetc(in);                                /* one-byte peek */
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
    /* holds up to 7 bytes */
    char buf[8];
    const char *why = "";
    bool ok = read_single_line(f, buf, sizeof buf, &why);
    printf("%-14s %s\n", label, ok ? "accepted" : why);
    fclose(f);
}

int main(void)
{
    test("\"1,2\\n\"", "1,2\n");
    test("\"1,2,3,4\"", "1,2,3,4");        /* exactly 7 bytes, no newline */
    test("\"1,2,3,45\"", "1,2,3,45");      /* 8 bytes: cut */
    test("\"1\\n2\\n\"", "1\n2\n");
    test("\"\"", "");
    return 0;
}
