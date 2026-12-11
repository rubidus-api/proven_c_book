/* 참고 답안: sigint_flag ---
   처리기는 깃발만 세우고 곧바로 돌아간다. 정리와 출력은 주 흐름이 한다.
   시험을 되풀이할 수 있게 신호는 raise 로 스스로 보낸다. */
#include <signal.h>
#include <stdio.h>

static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;                     /* 처리기 안에서는 이것뿐 */
}

int main(void)
{
    if (signal(SIGINT, on_sigint) == SIG_ERR) {
        perror("signal");
        return 1;
    }
    long done = 0;
    while (!stop_requested) {               /* 매 바퀴 깃발을 본다 */
        done++;
        if (done == 3)
            raise(SIGINT);                  /* 사용자가 Ctrl+C 를 누른 셈 */
    }
    printf("stopped cleanly after %ld steps\n", done);   /* 출력은 여기서 */
    return 0;
}
