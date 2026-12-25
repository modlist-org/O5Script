// The part of `o5s run --profile` that runs beside the program. A copy of this
// process goes on with the program, and each of its threads gets a signal for
// every millisecond that it computes. The handler finds the calls that led
// there and counts them in memory that both processes see. So whatever ends the
// program, the one that waits for it can tell where the time went.
#if defined JIT_OK && defined __linux__
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <ucontext.h>
#ifndef sigev_notify_thread_id
#define sigev_notify_thread_id _sigev_un._tid
#endif

// How many different ways there can be, a power of 2, and the words for them.
#define PROF_WAYS (1u << 20)
#define PROF_ROOM (1u << 23)
// Calls that are looked at, and different ones that are kept: recursion would
// make every way a new one.
#define PROF_DEEP 65536
#define PROF_MOST 500
typedef struct {
    // Milliseconds without room, and of ways whose beginning is not known.
    unsigned used, lost, cut, threads;
    unsigned way[PROF_WAYS];
    // For each way its milliseconds, how many places follow, and these.
    unsigned mem[PROF_ROOM];
} Prof;
static Prof *prof;
static Jit *prof_main;
static unsigned *prof_starts;
static i64 prof_start_n;

typedef struct { unsigned n, at[PROF_MOST], seen[1024]; } ProfWay;

static void prof_add(ProfWay *w, u64 pc) {
    unsigned x = (unsigned)pc + 1, i = x * 2654435761u >> 22;
    for (; w->seen[i]; i = (i + 1) & 1023) if (w->seen[i] == x) return;
    if (w->n == PROF_MOST) return;
    w->seen[i] = x;
    w->at[w->n++] = (unsigned)pc;
}
static void prof_count(const ProfWay *w, unsigned ms) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < w->n; i++) h = (h ^ w->at[i]) * 16777619u;
    h ^= h >> 15;
    for (unsigned k = 0; k < 256; k++) {
        unsigned *way = &prof->way[(h + k) & (PROF_WAYS - 1)], at = __atomic_load_n(way, __ATOMIC_ACQUIRE);
        if (!at) {
            if (__atomic_load_n(&prof->used, __ATOMIC_RELAXED) > PROF_ROOM - PROF_MOST * 1024) break;
            // From 1 on: 0 is a way that is not taken.
            unsigned to = __atomic_fetch_add(&prof->used, w->n + 2, __ATOMIC_RELAXED) + 1;
            prof->mem[to] = 0;
            prof->mem[to + 1] = w->n;
            for (unsigned i = 0; i < w->n; i++) prof->mem[to + 2 + i] = w->at[i];
            if (__atomic_compare_exchange_n(way, &at, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) at = to;
        }
        unsigned *m = prof->mem + at, i = 0;
        if (m[1] != w->n) continue;
        while (i < w->n && m[2 + i] == w->at[i]) i++;
        if (i == w->n) { __atomic_fetch_add(m, ms, __ATOMIC_RELAXED); return; }
    }
    __atomic_fetch_add(&prof->lost, ms, __ATOMIC_RELAXED);
}
// How much stack the function around `pc` takes below its frame pointer: the
// number in its `sub rsp`, behind `push rbp; mov rbp, rsp`.
static u64 prof_frame(Jit *j, u64 pc) {
    i64 lo = 0, hi = prof_start_n;
    while (lo < hi) {
        i64 mid = (lo + hi) / 2;
        if (prof_starts[mid] <= pc) lo = mid + 1; else hi = mid;
    }
    return lo ? *(unsigned *)(j->code + prof_starts[lo - 1] + 7) : 0;
}

// Only looks at memory between the interrupted frame and the entry into the
// program, and only calls what is above.
static void prof_tick(int sig, siginfo_t *info, void *at) {
    (void)sig;
    greg_t *r = ((ucontext_t *)at)->uc_mcontext.gregs;
    unsigned ms = 1 + (unsigned)info->si_overrun;
    u64 sp = r[REG_RSP], fp = r[REG_RBP], lo = sp;
    Jit *j = prof_main;
    Worker *w = tsk_here;
    ProfWay way;
    way.n = 0;
    memset(way.seen, 0, sizeof way.seen);
    if (w) {
        Thing *t = __atomic_load_n(&w->cur, __ATOMIC_ACQUIRE);
        if (!t) { prof_count(&way, ms); return; }
        j = (Jit *)t->c;
        lo = (u64)t->region->mem + GUARD;
    }
    u64 hi = j->c.sp, code = (u64)j->code, from = j->code_from, size = j->code_to - from, pc = r[REG_RIP] - code;
#define IN_CODE(x) ((x) - from < size)
#define ON_STACK(x) ((x) >= lo && (x) + 16 <= hi && !((x) & 7))
    if (hi && IN_CODE(pc)) {
        const u8 *op = P(code + pc);
        // At the first two instructions of a function, and at its `ret`, the
        // frame is still or again that of the caller.
        u64 skip = *op == 0x55 || *op == 0xC3 ? 0 : op[0] == 0x48 && op[1] == 0x8B && op[2] == 0xEC ? 8 : ~0ull;
        prof_add(&way, pc);
        if (skip != ~0ull && ON_STACK(sp + skip)) {
            pc = *(u64 *)(sp + skip) - code;
            if (IN_CODE(pc)) prof_add(&way, pc - 1); else hi = 0;
        }
    } else if (hi) {
        // In C code, which has registers of its own. The frame that called it is
        // known, and where from as soon as it has noted that. Until then the
        // return address is close, at the end of that frame.
        fp = j->c.fp;
        pc = j->pc - code;
#define CALLED_AT(pc, x) (IN_CODE(pc) && (x) == fp - prof_frame(j, pc) - 8)
        if (ON_STACK(fp)) {
            u64 back = IN_CODE(pc) ? fp - prof_frame(j, pc) - 8 : 0;
            if (!(ON_STACK(back) && *(u64 *)back == code + pc) && sp >= lo)
                for (u64 x = sp; x < sp + 512 && x < fp; x += 8)
                    if (CALLED_AT(*(u64 *)x - code, x)) { pc = *(u64 *)x - code; break; }
            if (IN_CODE(pc)) prof_add(&way, pc - 1); else hi = 0;
        } else hi = 0;
    }
    for (int i = 0; hi; i++) {
        if (i == PROF_DEEP || !ON_STACK(fp)) { __atomic_fetch_add(&prof->cut, ms, __ATOMIC_RELAXED); break; }
        u64 next = *(u64 *)fp;
        pc = ((u64 *)fp)[1] - code;
        if (!IN_CODE(pc)) break;
        prof_add(&way, pc - 1);
        // Stacks grow down.
        lo = fp + 16;
        fp = next;
    }
    prof_count(&way, ms);
}

// At the start and at the end of each thread that runs O5Script. The C library
// had these calls in a library of its own for long.
static void prof_thread(int on) {
    static __thread int id;
    if (!on) { syscall(SYS_timer_delete, id); return; }
    struct sigevent e = {.sigev_notify = SIGEV_THREAD_ID, .sigev_signo = SIGPROF};
    e.sigev_notify_thread_id = (int)syscall(SYS_gettid);
    struct itimerspec t = {{0, 1000000}, {0, 1000000}};
    if (syscall(SYS_timer_create, CLOCK_THREAD_CPUTIME_ID, &e, &id) || syscall(SYS_timer_settime, id, 0, &t, 0)) return;
    __atomic_fetch_add(&prof->threads, 1, __ATOMIC_RELAXED);
}

static volatile pid_t prof_child;
// ctrl-c reaches both processes; what is meant for this one alone is passed on.
static void prof_pass(int sig, siginfo_t *info, void *at) {
    (void)at;
    if (info->si_code <= 0 && prof_child > 0) kill(prof_child, sig);
}
// Comes back twice: with -1 in the process that has to go on with the program,
// and with its exit code in the one that has waited for it. -2 without support.
static i64 prof_start(O5 *c, i64 h, void *starts) {
    static const int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
    struct sigaction old[4], sa = {.sa_sigaction = prof_pass, .sa_flags = SA_SIGINFO | SA_RESTART};
    O5List *l = starts;
    prof = mmap(0, sizeof *prof, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (prof == MAP_FAILED) return -2;
    prof_main = P(h);
    prof_starts = o5_space(0, l->n * sizeof *prof_starts);
    for (i64 i = 0; i < l->n; i++) prof_starts[i] = (unsigned)((i64 *)l->d)[i];
    prof_start_n = l->n;
    o5_flush(c);
    fflush(0);
    for (int i = 0; i < 4; i++) sigaction(sigs[i], &sa, &old[i]);
    pid_t me = getpid(), pid = fork();
    if (pid) {
        int s = 0;
        if (pid < 0) return -2;
        prof_child = pid;
        while (waitpid(pid, &s, 0) < 0 && errno == EINTR);
        prof_child = 0;
        return WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
    }
    for (int i = 0; i < 4; i++) sigaction(sigs[i], &old[i], 0);
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (getppid() != me) _exit(1);
    sa.sa_sigaction = prof_tick;
    // Little of the program's stack may be left.
    sa.sa_flags |= SA_ONSTACK;
    sigaction(SIGPROF, &sa, 0);
    prof_main->c.fp = 0;
    tsk_host.thread = prof_thread;
    prof_thread(1);
    return -1;
}
// What was counted: `lost`, `cut` and `threads`, then all ways as in `mem`.
static void *prof_take(O5 *c) {
    i64 n = 3, k = 3;
    for (unsigned i = 0; i < PROF_WAYS; i++) if (prof->way[i]) n += prof->mem[prof->way[i] + 1] + 2;
    O5List *l = o5_list(c, T_RAW, 8, n, n);
    i64 *to = l->d;
    to[0] = prof->lost;
    to[1] = prof->cut;
    to[2] = prof->threads;
    for (unsigned i = 0; i < PROF_WAYS; i++) {
        if (!prof->way[i]) continue;
        unsigned *m = prof->mem + prof->way[i];
        for (unsigned x = 0; x < m[1] + 2; x++) to[k++] = m[x];
    }
    return l;
}
#else
static i64 prof_start(O5 *c, i64 h, void *starts) { (void)c; (void)h; (void)starts; return -2; }
static void *prof_take(O5 *c) { return o5_list(c, T_RAW, 8, 0, 0); }
#endif
