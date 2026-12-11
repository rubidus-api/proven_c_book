/* 참고 답안: copy_file --- 파일을 복사하고, 실패하면 어느 단계에서 왜 실패했는지
   알린다. 쓰기는 열 때 · 쓸 때 · 닫을 때 세 번 실패할 수 있다. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

int copy_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (!in) {
        fprintf(stderr, "%s: %s\n", src, strerror(errno));
        return -1;
    }
    FILE *out = fopen(dst, "wb");
    if (!out) {
        int saved = errno;                  /* fclose 가 errno 를 바꾸기 전에 */
        fclose(in);
        fprintf(stderr, "%s: %s\n", dst, strerror(saved));
        return -1;
    }
    int rc = 0;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            rc = -1;                        /* 쓰기 실패 (디스크가 찼다 등) */
            break;
        }
    }
    if (ferror(in))                         /* 읽기 실패와 파일 끝을 가른다 */
        rc = -1;
    fclose(in);
    if (fclose(out) != 0)                   /* 버퍼를 비우다 실패할 수 있다 */
        rc = -1;
    if (rc != 0)
        fprintf(stderr, "copy %s -> %s failed\n", src, dst);
    return rc;
}

int main(void)
{
    FILE *f = fopen("copy_src.tmp", "w");
    if (!f || fputs("line 1\nline 2\n", f) == EOF || fclose(f) != 0)
        return 1;
    int ok = copy_file("copy_src.tmp", "copy_dst.tmp");
    int bad = copy_file("no_such_file.tmp", "copy_dst2.tmp");
    printf("ok: %d, missing source: %d\n", ok, bad);
    remove("copy_src.tmp");
    remove("copy_dst.tmp");
    return 0;
}
