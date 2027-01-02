/* SPDX-License-Identifier: MIT */
#if !defined(_WIN32) && !defined(_WIN64)
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#endif

#include "proven_sys_lock.h"
#include "proven/config.h"

/* Wrong use is looked for in a debug build and a hardened one. */
#if !defined(NDEBUG) || PROVEN_HARDENED
#define LOCK_CHECKED 1
#else
#define LOCK_CHECKED 0
#endif

#if defined(_WIN32) || defined(_WIN64)

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <process.h>
#include <stdatomic.h>

#if defined(__i386__) && (defined(__GNUC__) || defined(__clang__))
#define LOCK_ALIGN_STACK __attribute__((force_align_arg_pointer))
#else
#define LOCK_ALIGN_STACK
#endif

typedef struct { SRWLOCK srw; atomic_ulong owner; } win_lock_t;
_Static_assert(sizeof(win_lock_t) <= PROVEN_SYS_MUTEX_BYTES && _Alignof(win_lock_t) <= 8, "proven_mutex_t holds it");
_Static_assert(sizeof(CONDITION_VARIABLE) <= PROVEN_SYS_COND_BYTES, "proven_cond_t holds it");

/* Win32 x86 threads enter with 4-byte stack alignment; realign for SSE/AES-NI callers. */
LOCK_ALIGN_STACK static unsigned __stdcall win_run(void *p) {
    const proven_sys_lock_start_t *s = p;
    s->run(s->arg);
    return 0;
}

proven_sys_lock_result_t proven_sys_lock_thread_start(uintptr_t *os, size_t stack_bytes, const proven_sys_lock_start_t *start) {
    if (stack_bytes > 0x7fffffffu) return PROVEN_SYS_LOCK_RANGE;
    const uintptr_t t = _beginthreadex(NULL, (unsigned)stack_bytes, win_run, (void *)(uintptr_t)start, stack_bytes ? STACK_SIZE_PARAM_IS_A_RESERVATION : 0, NULL);
    if (t == 0) return PROVEN_SYS_LOCK_NOMEM;
    *os = t;
    return PROVEN_SYS_LOCK_OK;
}

bool proven_sys_lock_thread_join(uintptr_t os) {
    const HANDLE h = (HANDLE)os;
    if (GetThreadId(h) == GetCurrentThreadId()) return false;
    (void)WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
    return true;
}

void proven_sys_lock_thread_name(const char *name) {
    /* SetThreadDescription: Windows 10 1607, looked up. */
    typedef HRESULT (WINAPI *describe_fn)(HANDLE, PCWSTR);
    const HMODULE k = GetModuleHandleW(L"kernelbase.dll");
    union { FARPROC raw; describe_fn fn; } d = { .raw = k ? GetProcAddress(k, "SetThreadDescription") : NULL };
    wchar_t w[32];
    if (d.raw && MultiByteToWideChar(CP_UTF8, 0, name, -1, w, 32) > 0) (void)d.fn(GetCurrentThread(), w);
}

size_t proven_sys_lock_hardware(void) {
    const DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return n ? n : 1;
}

bool proven_sys_lock_init(void *os) {
    win_lock_t *l = os;
    InitializeSRWLock(&l->srw);
    atomic_init(&l->owner, 0);
    return true;
}
void proven_sys_lock_destroy(void *os) { (void)os; }

#if LOCK_CHECKED
#define OWNER_IS_ME(l) (atomic_load_explicit(&(l)->owner, memory_order_relaxed) == GetCurrentThreadId())
#define OWNER_SET(l, v) atomic_store_explicit(&(l)->owner, (v), memory_order_relaxed)
#else
#define OWNER_IS_ME(l) false
#define OWNER_SET(l, v) ((void)0)
#endif

bool proven_sys_lock_take(void *os) {
    win_lock_t *l = os;
    if (OWNER_IS_ME(l)) return false;
    AcquireSRWLockExclusive(&l->srw);
    OWNER_SET(l, GetCurrentThreadId());
    return true;
}
bool proven_sys_lock_try(void *os, bool *got) {
    win_lock_t *l = os;
    *got = TryAcquireSRWLockExclusive(&l->srw) != 0;
    if (*got) OWNER_SET(l, GetCurrentThreadId());
    return true;
}
bool proven_sys_lock_give(void *os) {
    win_lock_t *l = os;
    if (LOCK_CHECKED && !OWNER_IS_ME(l)) return false;
    OWNER_SET(l, 0);
    ReleaseSRWLockExclusive(&l->srw);
    return true;
}

bool proven_sys_cond_init(void *os) { InitializeConditionVariable((CONDITION_VARIABLE *)os); return true; }
void proven_sys_cond_destroy(void *os) { (void)os; }

static bool win_wait(void *os, win_lock_t *l, DWORD ms, bool *timed) {
    if (LOCK_CHECKED && !OWNER_IS_ME(l)) return false;
    OWNER_SET(l, 0);
    const BOOL woke = SleepConditionVariableSRW((CONDITION_VARIABLE *)os, &l->srw, ms, 0);
    OWNER_SET(l, GetCurrentThreadId());
    *timed = !woke;
    return true;
}

bool proven_sys_cond_wait(void *os, void *lock) {
    bool timed;
    return win_wait(os, lock, INFINITE, &timed);
}

static int64_t win_now(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return c.QuadPart / f.QuadPart * 1000000000 + c.QuadPart % f.QuadPart * 1000000000 / f.QuadPart;
}

bool proven_sys_cond_wait_until(void *os, void *lock, int64_t until, bool *came) {
    *came = false;
    for (;;) {
        const int64_t now = win_now();
        bool timed;
        if (now >= until) {
            /* Even then the lock is given and taken: a wrong use is seen, and others have a chance. */
            if (!win_wait(os, lock, 0, &timed)) return false;
            *came = true;
            return true;
        }
        /* Milliseconds, upward, in steps of a day. */
        const uint64_t left = ((uint64_t)until - (uint64_t)now + 999999) / 1000000;
        if (!win_wait(os, lock, left > 86400000 ? 86400000 : (DWORD)left, &timed)) return false;
        if (!timed) return true;
    }
}

void proven_sys_cond_wake(void *os, bool all) {
    if (all) WakeAllConditionVariable((CONDITION_VARIABLE *)os); else WakeConditionVariable((CONDITION_VARIABLE *)os);
}

static SRWLOCK g_once = SRWLOCK_INIT;
static CONDITION_VARIABLE g_once_done = CONDITION_VARIABLE_INIT;
void proven_sys_once_lock(void) { AcquireSRWLockExclusive(&g_once); }
void proven_sys_once_unlock(void) { ReleaseSRWLockExclusive(&g_once); }
void proven_sys_once_wait(void) { (void)SleepConditionVariableSRW(&g_once_done, &g_once, INFINITE, 0); }
void proven_sys_once_wake(void) { WakeAllConditionVariable(&g_once_done); }

#else

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

_Static_assert(sizeof(pthread_mutex_t) <= PROVEN_SYS_MUTEX_BYTES && _Alignof(pthread_mutex_t) <= 8, "proven_mutex_t holds it");
_Static_assert(sizeof(pthread_cond_t) <= PROVEN_SYS_COND_BYTES && _Alignof(pthread_cond_t) <= 8, "proven_cond_t holds it");
_Static_assert(sizeof(pthread_t) <= sizeof(uintptr_t), "proven_thread_t holds it");

static void *posix_run(void *p) {
    const proven_sys_lock_start_t *s = p;
    s->run(s->arg);
    return NULL;
}

proven_sys_lock_result_t proven_sys_lock_thread_start(uintptr_t *os, size_t stack_bytes, const proven_sys_lock_start_t *start) {
    pthread_attr_t a;
    if (pthread_attr_init(&a) != 0) return PROVEN_SYS_LOCK_NOMEM;
    proven_sys_lock_result_t r = PROVEN_SYS_LOCK_OK;
    if (stack_bytes) {
        const long page = sysconf(_SC_PAGESIZE);
        const size_t unit = page > 0 ? (size_t)page : 4096;
        if (stack_bytes > SIZE_MAX - unit || pthread_attr_setstacksize(&a, (stack_bytes + unit - 1) / unit * unit) != 0) r = PROVEN_SYS_LOCK_RANGE;
    }
    if (r == PROVEN_SYS_LOCK_OK) {
        pthread_t t;
        const int e = pthread_create(&t, &a, posix_run, (void *)(uintptr_t)start);
        if (e == 0) *os = (uintptr_t)t;
        else r = e == EINVAL ? PROVEN_SYS_LOCK_RANGE : PROVEN_SYS_LOCK_NOMEM;
    }
    pthread_attr_destroy(&a);
    return r;
}

bool proven_sys_lock_thread_join(uintptr_t os) {
    const pthread_t t = (pthread_t)os;
    return !pthread_equal(t, pthread_self()) && pthread_join(t, NULL) == 0;
}

void proven_sys_lock_thread_name(const char *name) {
#if defined(__linux__)
    (void)prctl(PR_SET_NAME, name, 0, 0, 0);
#elif defined(__APPLE__)
    (void)pthread_setname_np(name);
#else
    (void)name;
#endif
}

size_t proven_sys_lock_hardware(void) {
    const long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (size_t)n : 1;
}

bool proven_sys_lock_init(void *os) {
    pthread_mutexattr_t a;
    if (pthread_mutexattr_init(&a) != 0) return false;
#if LOCK_CHECKED
    (void)pthread_mutexattr_settype(&a, PTHREAD_MUTEX_ERRORCHECK);
#endif
    const bool ok = pthread_mutex_init((pthread_mutex_t *)os, &a) == 0;
    pthread_mutexattr_destroy(&a);
    return ok;
}
void proven_sys_lock_destroy(void *os) { (void)pthread_mutex_destroy((pthread_mutex_t *)os); }
bool proven_sys_lock_take(void *os) { return pthread_mutex_lock((pthread_mutex_t *)os) == 0; }
bool proven_sys_lock_try(void *os, bool *got) {
    const int e = pthread_mutex_trylock((pthread_mutex_t *)os);
    *got = e == 0;
    return e == 0 || e == EBUSY;
}
bool proven_sys_lock_give(void *os) { return pthread_mutex_unlock((pthread_mutex_t *)os) == 0; }

bool proven_sys_cond_init(void *os) {
    pthread_condattr_t a;
    if (pthread_condattr_init(&a) != 0) return false;
#if !defined(__APPLE__)
    bool ok = pthread_condattr_setclock(&a, CLOCK_MONOTONIC) == 0;
#else
    bool ok = true;
#endif
    ok = ok && pthread_cond_init((pthread_cond_t *)os, &a) == 0;
    pthread_condattr_destroy(&a);
    return ok;
}
void proven_sys_cond_destroy(void *os) { (void)pthread_cond_destroy((pthread_cond_t *)os); }
bool proven_sys_cond_wait(void *os, void *lock) { return pthread_cond_wait((pthread_cond_t *)os, (pthread_mutex_t *)lock) == 0; }

bool proven_sys_cond_wait_until(void *os, void *lock, int64_t until, bool *came) {
    if (until < 0) until = 0;
#if defined(__APPLE__)
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t left = until - ((int64_t)now.tv_sec * 1000000000 + now.tv_nsec);
    if (left < 0) left = 0;
    const struct timespec ts = { .tv_sec = (time_t)(left / 1000000000), .tv_nsec = (long)(left % 1000000000) };
    const int e = pthread_cond_timedwait_relative_np((pthread_cond_t *)os, (pthread_mutex_t *)lock, &ts);
#else
    const int64_t sec = until / 1000000000, most = sizeof(time_t) < 8 ? INT32_MAX : INT64_MAX;
    const struct timespec ts = { .tv_sec = (time_t)(sec > most ? most : sec), .tv_nsec = (long)(until % 1000000000) };
    const int e = pthread_cond_timedwait((pthread_cond_t *)os, (pthread_mutex_t *)lock, &ts);
#endif
    *came = e == ETIMEDOUT;
    return e == 0 || e == ETIMEDOUT;
}

void proven_sys_cond_wake(void *os, bool all) {
    if (all) (void)pthread_cond_broadcast((pthread_cond_t *)os); else (void)pthread_cond_signal((pthread_cond_t *)os);
}

static pthread_mutex_t g_once = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_once_done = PTHREAD_COND_INITIALIZER;
void proven_sys_once_lock(void) { (void)pthread_mutex_lock(&g_once); }
void proven_sys_once_unlock(void) { (void)pthread_mutex_unlock(&g_once); }
void proven_sys_once_wait(void) { (void)pthread_cond_wait(&g_once_done, &g_once); }
void proven_sys_once_wake(void) { (void)pthread_cond_broadcast(&g_once_done); }

#endif
