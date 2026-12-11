/* Reference answer: named arguments --- an options structure, designated
   initialisers and a compound literal. Omitted members are 0, so design the
   fields so that 0 is a meaningful default. */
#include <stdio.h>

struct retry_opts {
    int         tries;                  /* 0 means the default, 3 */
    int         delay_ms;               /* 0 means no wait */
    bool        quiet;                  /* by default, report */
    const char *what;                   /* null means "job" */
};

static void retry_(struct retry_opts o)
{
    int tries = o.tries > 0 ? o.tries : 3;
    const char *what = o.what != nullptr ? o.what : "job";
    if (!o.quiet)
        printf("%s: %d tries, %d ms apart\n", what, tries, o.delay_ms);
}

#define retry(...) retry_((struct retry_opts){ __VA_ARGS__ })

int main(void)
{
    retry();                                        /* all defaults */
    retry(.what = "upload", .tries = 5);            /* any order */
    retry(.delay_ms = 250, .what = "fetch");
    retry(.quiet = true);                           /* prints nothing */
    return 0;
}
