/* Reference answer: copy_file --- copy a file and, on failure, report at which
   step and why. Writing can fail three times: opening, writing and closing. */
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
        int saved = errno;                  /* before fclose can change errno */
        fclose(in);
        fprintf(stderr, "%s: %s\n", dst, strerror(saved));
        return -1;
    }
    int rc = 0;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            rc = -1;                        /* write failed (disk full, ...) */
            break;
        }
    }
    if (ferror(in))                         /* tell a read error from end of file */
        rc = -1;
    fclose(in);
    if (fclose(out) != 0)                   /* flushing the buffer can fail */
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
