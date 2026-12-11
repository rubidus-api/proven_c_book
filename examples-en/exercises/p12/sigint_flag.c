/* Reference answer: sigint_flag ---
   the handler only raises a flag and returns at once; the main flow
   cleans up and prints. So the test can be repeated, the program sends
   the signal to itself with raise. */
#include <signal.h>
#include <stdio.h>

static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;                     /* this is all, inside the handler */
}

int main(void)
{
    if (signal(SIGINT, on_sigint) == SIG_ERR) {
        perror("signal");
        return 1;
    }
    long done = 0;
    while (!stop_requested) {               /* look at the flag every pass */
        done++;
        if (done == 3)
            raise(SIGINT);                  /* as if the user pressed Ctrl+C */
    }
    printf("stopped cleanly after %ld steps\n", done);   /* printing happens here */
    return 0;
}
