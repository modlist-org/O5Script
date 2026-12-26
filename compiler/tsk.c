// Tasks: functions that run beside each other, spread over the processors. A
// program gets this file only if it uses `asy` or std.tsk.
//
// A task has a stack, a heap and globals of its own. What passes between tasks
// is copied, so nothing outside of this file is ever used by two at once and
// no program can have a data race. When a task ends, all it had is gone.
//
// Workers are threads, one per processor. Each takes tasks from its own queue,
// then from the common one, then from other workers. A task that has to wait
// leaves its worker to others (`tsk_park`); the main program keeps its thread
// and sleeps instead. An idle worker waits for sockets and timers; one more
// thread, the watch, looks every few milliseconds whether all workers are stuck
// in long work or in C code, and then adds a worker.
#ifdef __wasi__
// There are no threads, and `o5s build` refuses programs with tasks. The compiler
// itself still has to know the names.
#define TSK_NAMES(X) \
    X(tsk_go) X(tsk_give) X(tsk_wait) X(tsk_take) X(tsk_why) X(tsk_stop) X(tsk_any) X(tsk_yield) X(tsk_chan) \
    X(tsk_put) X(tsk_get) X(tsk_close) X(tsk_size) X(tsk_count) X(tsk_add) X(tsk_cell) X(tsk_cell_get) \
    X(tsk_cell_put) X(tsk_share) X(tsk_threads) X(tsk_inside) X(tsk_fell) X(tsk_let_go) X(tsk_finish) X(tsk_tests)
#define TSK_NONE(name) UNUSED static u64 name() { return 0; }
TSK_NAMES(TSK_NONE)
#elif !defined O5_TSK
#define O5_TSK
#ifdef _WIN32
#include <winsock2.h>
#include <process.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#ifdef __linux__
#include <linux/futex.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/syscall.h>
#endif
#endif

// ---- Locks and sleeping ----

#define GET(p) __atomic_load_n(p, __ATOMIC_SEQ_CST)
#define PUT(p, v) __atomic_store_n(p, v, __ATOMIC_SEQ_CST)
#define SWAP(p, v) __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST)
#define ADD(p, v) __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST)
#define CAS(p, from, to) ({ __typeof__(*(p)) old_ = (from); __atomic_compare_exchange_n(p, &old_, to, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); })

INL void tsk_pause(void) {
#if defined __x86_64__ || defined __i386__
    __builtin_ia32_pause();
#elif defined __aarch64__
    // `yield` takes no time at all on most of them.
    __asm__ volatile("isb");
#endif
}
static void tsk_give_way(void) {
#ifdef _WIN32
    SwitchToThread();
#else
    sched_yield();
#endif
}
// Held for a few instructions only, and never while a task waits.
typedef struct { int v; } Lock;
static __attribute__((noinline)) void tsk_lock_slow(Lock *l) {
    for (int i = 0;; i++) {
        if (!__atomic_load_n(&l->v, __ATOMIC_RELAXED) && !__atomic_exchange_n(&l->v, 1, __ATOMIC_ACQUIRE)) return;
        if (i < 100) tsk_pause(); else tsk_give_way();
    }
}
INL void tsk_lock(Lock *l) { if (UNLIKELY(__atomic_exchange_n(&l->v, 1, __ATOMIC_ACQUIRE))) tsk_lock_slow(l); }
INL void tsk_unlock(Lock *l) { __atomic_store_n(&l->v, 0, __ATOMIC_RELEASE); }

// Nanoseconds of a clock that never jumps.
static i64 tsk_now(void) {
#ifdef _WIN32
    return (i64)(o5_clock(0) * 1e9);
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ll + t.tv_nsec;
#endif
}
#define FOREVER INT64_MAX
static i64 tsk_until(double seconds) {
    if (!(seconds >= 0)) return FOREVER;
    return seconds > 1e9 ? FOREVER : tsk_now() + (i64)(seconds * 1e9);
}

// What a thread sleeps on. `tsk_sem_wait` gives 0 when the time is up.
#if defined __linux__
typedef struct { int n; } Sem;
static void tsk_sem_open(Sem *s) { s->n = 0; }
static void tsk_sem_post(Sem *s) { ADD(&s->n, 1); syscall(SYS_futex, &s->n, FUTEX_WAKE_PRIVATE, 1, 0, 0, 0); }
static int tsk_sem_wait(Sem *s, i64 until) {
    for (;;) {
        int n = GET(&s->n);
        if (n > 0) { if (CAS(&s->n, n, n - 1)) return 1; continue; }
        struct timespec t, *p = 0;
        if (until != FOREVER) {
            i64 left = until - tsk_now();
            if (left <= 0) return 0;
            t = (struct timespec){left / 1000000000, left % 1000000000};
            p = &t;
        }
        syscall(SYS_futex, &s->n, FUTEX_WAIT_PRIVATE, 0, p, 0, 0);
    }
}
#elif defined _WIN32
typedef HANDLE Sem;
static void tsk_sem_open(Sem *s) { *s = CreateSemaphoreW(0, 0, 1 << 30, 0); }
static void tsk_sem_post(Sem *s) { ReleaseSemaphore(*s, 1, 0); }
static int tsk_sem_wait(Sem *s, i64 until) {
    i64 left = until == FOREVER ? 0 : (until - tsk_now() + 999999) / 1000000;
    return WaitForSingleObject(*s, until == FOREVER ? INFINITE : left < 0 ? 0 : (DWORD)left) == WAIT_OBJECT_0;
}
#else
typedef struct { pthread_mutex_t m; pthread_cond_t c; int n; } Sem;
static void tsk_sem_open(Sem *s) { pthread_mutex_init(&s->m, 0); pthread_cond_init(&s->c, 0); s->n = 0; }
static void tsk_sem_post(Sem *s) { pthread_mutex_lock(&s->m); s->n++; pthread_cond_signal(&s->c); pthread_mutex_unlock(&s->m); }
static int tsk_sem_wait(Sem *s, i64 until) {
    int ok = 1;
    pthread_mutex_lock(&s->m);
    while (!s->n && ok) {
        if (until == FOREVER) { pthread_cond_wait(&s->c, &s->m); continue; }
        i64 left = until - tsk_now();
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        left = (left < 0 ? 0 : left) + t.tv_nsec;
        t.tv_sec += left / 1000000000;
        t.tv_nsec = left % 1000000000;
        ok = !pthread_cond_timedwait(&s->c, &s->m, &t) || s->n;
    }
    if (ok) s->n--;
    pthread_mutex_unlock(&s->m);
    return ok;
}
#endif

static int tsk_thread(void (*f)(void *), void *x) {
#ifdef _WIN32
    HANDLE h = (HANDLE)_beginthread(f, 0, x);
    return h != (HANDLE)-1;
#else
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    int r = pthread_create(&t, &a, (void *(*)(void *))(void *)f, x);
    pthread_attr_destroy(&a);
    return !r;
#endif
}

// ---- Values on their way from one heap to another ----

// `d` holds copies of all objects that belong to the value, one behind the
// other as in a heap. References between them count from the start of `d` and
// have the bit `O5_INSIDE` set.
// `n` for a value that is one word in an object of its own.
#define ONE_WORD (~0ull)
typedef struct { u64 root, n; u8 *d; } Blob;
typedef struct { O5 *c; u8 *d; u64 n, cap; O5Seen *seen, few[32]; u64 seen_n, seen_cap; } Pack;

static u64 tsk_pack_one(Pack *p, u64 x) {
    // Null, constants and what is shared stay where they are.
    if (x - p->c->base >= p->c->end - p->c->base) return x;
    u64 h = HDR(x);
    if (h & FORWARDED) return h & ~FORWARDED;
    u64 size = HDR_SIZE(h) + 8, to = O5_INSIDE | (p->n + 8);
    if (p->n + size > p->cap) {
        p->cap = (p->n + size) * 2 < 256 ? 256 : (p->n + size) * (size > 65536 ? 1 : 2);
        p->d = o5_space(p->d, p->cap);
    }
    memcpy(p->d + p->n, (u64 *)x - 1, size);
    p->n += size;
    if (p->seen_n == p->seen_cap) {
        u64 cap = p->seen_cap * 2;
        O5Seen *v = o5_space(0, cap * sizeof *v);
        memcpy(v, p->seen, p->seen_n * sizeof *v);
        if (p->seen != p->few) free(p->seen);
        p->seen = v;
        p->seen_cap = cap;
    }
    p->seen[p->seen_n++] = (O5Seen){(void *)x, h};
    HDR(x) = FORWARDED | to;
    return to;
}
// Packs everything that `roots` lead to, and turns them into places in it.
static Blob tsk_pack(O5 *c, u64 *roots, i64 n) {
    if (n == 1 && roots[0] - c->base < c->end - c->base && HDR(roots[0]) == MKHDR(T_RAW, 8)) return (Blob){*(u64 *)roots[0], ONE_WORD, 0};
    Pack p = {.c = c, .seen_cap = 32};
    p.seen = p.few;
    for (i64 i = 0; i < n; i++) roots[i] = tsk_pack_one(&p, roots[i]);
    for (u64 at = 0; at < p.n;) {
        u64 h = *(u64 *)(p.d + at), words = HDR_SIZE(h) / 8;
        O5Type t = c->types[HDR_TYPE(h)];
        if (t.refs)
            for (u64 i = 0; i < words; i += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    u64 k = i + __builtin_ctzll(bits);
                    if (k >= words) continue;
                    // `p.d` may move.
                    u64 to = tsk_pack_one(&p, *(u64 *)(p.d + at + 8 + k * 8));
                    *(u64 *)(p.d + at + 8 + k * 8) = to;
                }
        at += words * 8 + 8;
    }
    for (u64 i = 0; i < p.seen_n; i++) HDR(p.seen[i].p) = p.seen[i].h;
    if (p.seen != p.few) free(p.seen);
    return (Blob){n ? roots[0] : 0, p.n, p.d};
}
// Puts the objects of a blob on the heap; gives their address.
static u64 tsk_unpack_all(O5 *c, const Blob *b) {
    u64 at = c->top;
    if (!b->n) return at;
    if (UNLIKELY(b->n > c->lim - at)) o5_more(c, b->n);
    c->top = at + b->n;
    memcpy((void *)at, b->d, b->n);
    o5_settle(c->types, (u8 *)at, b->n, at);
    return at;
}
static void *tsk_unpack(O5 *c, const Blob *b) {
    if (b->n == ONE_WORD) return o5_box(c, b->root);
    return (void *)o5_inside(b->root, tsk_unpack_all(c, b));
}

// ---- Things ----

// Tasks, channels, counters and cells. Programs know them by their number:
// `gen` << 32 | `at`. Memory of a thing that is gone is used again for others
// but never given back, so that looking at one is always allowed; `gen` tells
// that it is another one now.
enum { K_NONE, K_MAIN, K_TASK, K_CHAN, K_COUNT, K_CELL };
// A task that is about to wait is PARKING until its worker has left its stack.
enum { S_RUN, S_PARKING, S_PARKED, S_WOKEN };
enum { D_NOT, D_WELL, D_FAILED, D_STOPPED };
typedef struct Thing Thing;
typedef struct Region Region;

// One task in the list of those that wait for a thing. `ticket` is the number
// of the wait: whoever wakes the task has to tell it, and only one can.
// `look`: it does not take what it is woken for, so the next one hears of it too.
typedef struct Wait { struct Wait *next, *prev; Thing *who; u64 ticket; int in, look; } Wait;
typedef struct { Wait *first, *last; } Waits;

struct Thing {
    Lock lock;
    unsigned at, gen;
    int kind;
    // The task it belongs to, and its neighbours there; guarded by its `mine`.
    Thing *owner, *before, *after;
    // Waiting for a value or the end, and for room.
    Waits waits, rooms;

    // Tasks.
    Lock mine;
    Thing *things, *next;
    i64 kids;
    u64 kids_ticket;
    int state, stop, stuck, keep, over, seen;
    // How many tasks it has started, and a number made from the way to this one:
    // the same in every run.
    u64 begun, lane;
    // How it ended, before others may know.
    int how;
    // Odd while it waits.
    u64 ticket;
    // Only another task can wake it.
    int lone;
    Region *region;
    O5 *c;
    // The arguments, and later the result.
    Blob b;
    u64 *globals;
    const i64 *set;
    char *msg;
    uint32_t pos;
    i64 trace_n;
    u64 *trace;
    i64 when, timer;
    u64 timer_ticket;

    // Channels: a ring of `cap` places. The value of a cell is in `b`.
    Blob *ring;
    i64 cap, n, first;
    // Counters, and whether a channel is closed.
    i64 v;
    // The task that has a cell for itself. Of a task: the last cell it took, of
    // a cell: the one taken before.
    Thing *holder, *held;
};

// How this program runs tasks: the JIT has contexts of another kind.
typedef struct {
    // Bytes of a context before the globals, and of the globals.
    u64 context, globals;
    // The context of the main program.
    O5 *first;
    void (*open)(O5 *to, O5 *root);
    // Runs a function object; 0 when it failed and `msg` says why.
    int (*call)(O5 *, void *);
    // The way to the failure, and what to put in front of the next one.
    u64 *(*trace)(O5 *, i64 *n);
    void (*before)(O5 *, u64 *trace, i64 n);
    void (*close)(O5 *);
    // A signal has stopped it at `pc`, in the frame `fp`.
    void (*stopped)(O5 *, u64 pc, u64 fp);
    // At the start (1) and the end (0) of a worker, for the profiler.
    void (*thread)(int);
} TaskHost;
static int tsk_call_c(O5 *c, void *f) { ((void (*)(O5 *, void *))*(i64 *)f)(c, f); return 1; }
static TaskHost tsk_host = {.context = sizeof(O5), .call = tsk_call_c};
// What other C code has to do when a task ends, see sql.c. It may not wait.
static void (*tsk_at_end)(O5 *);
#define GLOBALS(c) ((u8 *)(c) + tsk_host.context)

#define CHUNK 256
static struct { Lock lock; Thing *free; Thing *chunks[1 << 16]; unsigned n; } tsk_all;
static struct {
    Lock lock;
    // The common queue.
    Thing *first, *last;
    i64 n;
    struct Worker *workers[1024], *idle, *poller;
    int count, base, idles, spins, begun;
    // Tasks that can go on without another one doing something.
    i64 awake;
    // A task nobody waits for has failed.
    int bad;
    Thing *main;
    Sem main_sem, watch_sem;
    int watch_sleeps;
    Region *spare;
    i64 regions;
    // How many addresses there are for heaps.
    u64 space;
    // Timers: a heap ordered by `when`, and the first of these times.
    Lock timers;
    Thing **timer;
    i64 timer_n, timer_cap, soonest, poll_until;
    // Frozen copies of globals, by their place.
    void **fixed;
} tsk;

static Thing *tsk_thing(int kind, Thing *owner) {
    tsk_lock(&tsk_all.lock);
    Thing *t = tsk_all.free;
    if (t) tsk_all.free = t->next;
    else {
        unsigned at = tsk_all.n;
        if (at % CHUNK == 0) {
            if (at / CHUNK == 1 << 16) { tsk_unlock(&tsk_all.lock); return 0; }
            PUT(&tsk_all.chunks[at / CHUNK], o5_zeros(CHUNK, sizeof(Thing)));
        }
        t = &tsk_all.chunks[at / CHUNK][at % CHUNK];
        t->at = at;
        t->gen = 1;
        PUT(&tsk_all.n, at + 1);
    }
    tsk_unlock(&tsk_all.lock);
    t->next = 0;
    PUT(&t->kind, kind);
    if (owner) {
        tsk_lock(&owner->mine);
        t->owner = owner;
        t->before = 0;
        t->after = owner->things;
        if (t->after) t->after->before = t;
        owner->things = t;
        tsk_unlock(&owner->mine);
    }
    return t;
}
static i64 tsk_number(Thing *t) { return (i64)t->gen << 32 | t->at; }
// The thing with a number, locked, or null when it is gone.
static Thing *tsk_find(i64 h, int kind) {
    unsigned at = (unsigned)h;
    if (at >= GET(&tsk_all.n)) return 0;
    Thing *t = &GET(&tsk_all.chunks[at / CHUNK])[at % CHUNK];
    tsk_lock(&t->lock);
    if (t->gen == (unsigned)(h >> 32) && t->kind == kind) return t;
    tsk_unlock(&t->lock);
    return 0;
}
static void tsk_cut(Thing *o, Thing *t) {
    if (t->before) t->before->after = t->after; else o->things = t->after;
    if (t->after) t->after->before = t->before;
    t->before = t->after = 0;
    PUT(&t->owner, 0);
}
// Takes a thing off the list of its owner. Only one can, and that one has to
// free it; 0 for all others, who may come so late that `t` is another by now.
static int tsk_unlink(Thing *t, unsigned gen) {
    for (;;) {
        Thing *o = GET(&t->owner);
        if (!o) return 0;
        tsk_lock(&o->mine);
        int same = t->owner == o, mine = same && t->gen == gen;
        if (mine) tsk_cut(o, t);
        tsk_unlock(&o->mine);
        if (same) return mine;
    }
}
static void tsk_blob_free(Blob *b) { free(b->d); *b = (Blob){0}; }

// ---- Waiting ----

static void tsk_ready(Thing *t);
static void tsk_leave(int act);
enum { A_PARK, A_YIELD, A_DONE };

static void tsk_wait_on(Waits *l, Wait *w) {
    w->next = 0;
    w->prev = l->last;
    if (l->last) l->last->next = w; else l->first = w;
    l->last = w;
    w->in = 1;
}
static void tsk_wait_off(Waits *l, Wait *w) {
    if (!w->in) return;
    if (w->prev) w->prev->next = w->next; else l->first = w->next;
    if (w->next) w->next->prev = w->prev; else l->last = w->prev;
    // The last thing: from here on its task may use the place for something else.
    __atomic_store_n(&w->in, 0, __ATOMIC_RELEASE);
}
// Wakes a task out of the wait `ticket`; 0 if it is not in that one any more.
static int tsk_wake(Thing *t, u64 ticket) {
    if (!CAS(&t->ticket, ticket, ticket + 1)) return 0;
    if (t->lone) ADD(&tsk.awake, 1);
    if (SWAP(&t->state, S_WOKEN) == S_PARKED) { if (t->kind == K_MAIN) tsk_sem_post(&tsk.main_sem); else tsk_ready(t); }
    return 1;
}
// Wakes one of those in the list, or all. Takes and gives back the lock of `t`.
static void tsk_wake_from(Thing *t, Waits *l, int all) {
    for (;;) {
        Wait *w = l->first;
        if (!w) return;
        Thing *who = w->who;
        u64 ticket = w->ticket;
        int look = w->look;
        tsk_wait_off(l, w);
        tsk_unlock(&t->lock);
        int ok = tsk_wake(who, ticket);
        tsk_lock(&t->lock);
        if (ok && !all && !look) return;
    }
}

// A wait goes like this: `tsk_prepare`, then tell everything that may wake the
// task, then look once more whether waiting is needed at all: `tsk_park`, or
// `tsk_go_on` if not. `lone`: only other tasks can end it.
static u64 tsk_prepare(Thing *me, int lone) {
    me->lone = lone;
    // Before the ticket: from then on others may wake it.
    PUT(&me->state, S_PARKING);
    return ADD(&me->ticket, 1);
}
static void tsk_stuck(void);
static void tsk_go_on(Thing *me, u64 t) {
    if (!CAS(&me->ticket, t, t + 1)) {
        while (GET(&me->state) != S_WOKEN) tsk_pause();
        if (me->lone) ADD(&tsk.awake, -1);
    }
    PUT(&me->state, S_RUN);
}
static __attribute__((noinline)) void tsk_park(Thing *me) {
    if (me->lone && !ADD(&tsk.awake, -1)) tsk_stuck();
    if (me->kind != K_MAIN) tsk_leave(A_PARK);
    else if (CAS(&me->state, S_PARKING, S_PARKED)) tsk_sem_wait(&tsk.main_sem, FOREVER);
    PUT(&me->state, S_RUN);
}
// Every task waits for another one. The main program is one of them: it fails.
static void tsk_stuck(void) {
    Thing *m = tsk.main;
    u64 ticket = GET(&m->ticket);
    PUT(&m->stuck, 1);
    if (ticket & 1) tsk_wake(m, ticket);
}

// ---- Timers ----

static void tsk_timer_put(i64 i, Thing *t) { tsk.timer[i] = t; PUT(&t->timer, i + 1); }
static void tsk_timer_fix(i64 i) {
    Thing *t = tsk.timer[i];
    for (; i && tsk.timer[(i - 1) / 2]->when > t->when; i = (i - 1) / 2) tsk_timer_put(i, tsk.timer[(i - 1) / 2]);
    for (;;) {
        i64 k = i * 2 + 1;
        if (k + 1 < tsk.timer_n && tsk.timer[k + 1]->when < tsk.timer[k]->when) k++;
        if (k >= tsk.timer_n || tsk.timer[k]->when >= t->when) break;
        tsk_timer_put(i, tsk.timer[k]);
        i = k;
    }
    tsk_timer_put(i, t);
    PUT(&tsk.soonest, tsk.timer[0]->when);
}
static void tsk_timer_out(Thing *t) {
    i64 i = t->timer - 1;
    PUT(&t->timer, 0);
    Thing *last = tsk.timer[--tsk.timer_n];
    if (last != t) { tsk_timer_put(i, last); tsk_timer_fix(i); }
    else if (!tsk.timer_n) PUT(&tsk.soonest, FOREVER);
}
static void tsk_kick(void);
static void tsk_start_workers(void);
static void tsk_timer_on(Thing *me, u64 ticket, i64 when) {
    if (when == FOREVER) return;
    // They look after the timers, also in a program that has not started a task.
    if (!tsk.base) tsk_start_workers();
    tsk_lock(&tsk.timers);
    if (tsk.timer_n == tsk.timer_cap) {
        tsk.timer_cap = tsk.timer_cap ? tsk.timer_cap * 2 : 64;
        tsk.timer = o5_space(tsk.timer, tsk.timer_cap * sizeof *tsk.timer);
    }
    me->when = when;
    me->timer_ticket = ticket;
    tsk.timer[tsk.timer_n++] = me;
    tsk_timer_fix(tsk.timer_n - 1);
    tsk_unlock(&tsk.timers);
    // The one that waits for the first timer has to wake up earlier.
    if (when < GET(&tsk.poll_until)) tsk_kick();
}
static void tsk_timer_off(Thing *me) {
    // Others may just move it, but only one that is due becomes 0 without `me`.
    if (!GET(&me->timer)) return;
    tsk_lock(&tsk.timers);
    if (me->timer) tsk_timer_out(me);
    tsk_unlock(&tsk.timers);
}
// Wakes those whose time has come.
static void tsk_due(void) {
    if (GET(&tsk.soonest) == FOREVER) return;
    i64 now = tsk_now();
    while (GET(&tsk.soonest) <= now) {
        tsk_lock(&tsk.timers);
        Thing *t = tsk.timer_n && tsk.timer[0]->when <= now ? tsk.timer[0] : 0;
        u64 ticket = 0;
        if (t) { ticket = t->timer_ticket; tsk_timer_out(t); }
        tsk_unlock(&tsk.timers);
        if (!t) return;
        tsk_wake(t, ticket);
    }
}

// ---- Sockets ----

// Which tasks wait to read from and to write to a socket.
typedef struct { Thing *who; u64 ticket; } Who;
#ifdef __linux__
// `gen` changes when it is closed: news of the old one are not for the next with
// the same number.
typedef struct { Lock lock; int known; unsigned gen; Waits who[2]; } Fd;
static int tsk_epoll = -1, tsk_event = -1;
static Fd *tsk_fds[1024];
static void tsk_io_open(void) {
    tsk_epoll = epoll_create1(EPOLL_CLOEXEC);
    tsk_event = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    struct epoll_event e = {.events = EPOLLIN | EPOLLET, .data.u64 = ~0ull};
    epoll_ctl(tsk_epoll, EPOLL_CTL_ADD, tsk_event, &e);
}
static Fd *tsk_fd(i64 fd) {
    if (fd < 0 || fd >= 1024 * 1024) return 0;
    Fd **p = &tsk_fds[fd >> 10], *f = GET(p);
    if (!f) {
        Fd *made = o5_zeros(1024, sizeof *made);
        if (CAS(p, 0, made)) f = made; else { free(made); f = GET(p); }
    }
    return &f[fd & 1023];
}
static int tsk_fd_arm(Fd *f, i64 fd) {
    struct epoll_event e = {.events = EPOLLONESHOT | (f->who[0].first ? EPOLLIN | EPOLLRDHUP : 0) | (f->who[1].first ? EPOLLOUT : 0), .data.u64 = (u64)f->gen << 32 | (u64)fd};
    int r = epoll_ctl(tsk_epoll, f->known ? EPOLL_CTL_MOD : EPOLL_CTL_ADD, (int)fd, &e);
    if (r && (errno == ENOENT || errno == EEXIST)) r = epoll_ctl(tsk_epoll, errno == ENOENT ? EPOLL_CTL_ADD : EPOLL_CTL_MOD, (int)fd, &e);
    f->known = !r;
    return !r;
}
// 0 when it cannot be waited for, as a file.
static int tsk_io_on(i64 fd, int w, Wait *x) {
    Fd *f = tsk_fd(fd);
    if (!f) return 0;
    tsk_lock(&f->lock);
    tsk_wait_on(&f->who[w], x);
    int ok = tsk_fd_arm(f, fd);
    if (!ok) tsk_wait_off(&f->who[w], x);
    tsk_unlock(&f->lock);
    return ok;
}
static void tsk_io_off(i64 fd, int w, Wait *x) {
    Fd *f = tsk_fd(fd);
    tsk_lock(&f->lock);
    tsk_wait_off(&f->who[w], x);
    tsk_unlock(&f->lock);
}
static void tsk_fd_event(i64 fd, unsigned gen, int ready) {
    Fd *f = tsk_fd(fd);
    Who who[2] = {0};
    if (!f) return;
    tsk_lock(&f->lock);
    if (f->gen == gen) {
        for (int w = 0; w < 2; w++) {
            Wait *x = f->who[w].first;
            if (!x || !(ready >> w & 1)) continue;
            who[w] = (Who){x->who, x->ticket};
            tsk_wait_off(&f->who[w], x);
        }
        // The next one hears of it only if this one leaves something.
        if (f->who[0].first || f->who[1].first) tsk_fd_arm(f, fd);
    }
    tsk_unlock(&f->lock);
    for (int w = 0; w < 2; w++) if (who[w].who) tsk_wake(who[w].who, who[w].ticket);
}
// Those that wait for the socket learn that it is closed now. That is one step
// for all others: nobody can begin to wait for it in between.
UNUSED static void tsk_io_close(i64 fd) {
    Fd *f = tsk_epoll < 0 ? 0 : tsk_fd(fd);
    if (!f) { close((int)fd); return; }
    tsk_lock(&f->lock);
    close((int)fd);
    f->known = 0;
    f->gen++;
    for (int w = 0; w < 2; w++) for (Wait *x; (x = f->who[w].first);) {
        Who who = {x->who, x->ticket};
        tsk_wait_off(&f->who[w], x);
        tsk_wake(who.who, who.ticket);
    }
    tsk_unlock(&f->lock);
}
// Wakes tasks whose sockets are ready, after at most so long.
static void tsk_poll(i64 until) {
    struct epoll_event e[64];
    i64 left = until == FOREVER ? -1 : until ? until - tsk_now() : 0;
    if (until != FOREVER && left < 0) left = 0;
    int n = -1;
#ifdef SYS_epoll_pwait2
    static int old;
    if (left > 0 && !old) {
        struct timespec t = {left / 1000000000, left % 1000000000};
        n = (int)syscall(SYS_epoll_pwait2, tsk_epoll, e, 64, &t, 0, 0);
        if (n < 0 && errno == ENOSYS) old = 1;
        else goto have;
    }
#endif
    n = epoll_wait(tsk_epoll, e, 64, left < 0 ? -1 : left > 2000000000000000ll ? 2000000000 : (int)((left + 999999) / 1000000));
#ifdef SYS_epoll_pwait2
have:
#endif
    for (int i = 0; i < n; i++) {
        if (e[i].data.u64 == ~0ull) {
            // Only a look, but the call was for the one that waits.
            if (!until && GET(&tsk.poller)) tsk_kick();
            continue;
        }
        int v = e[i].events, any = v & (EPOLLHUP | EPOLLERR);
        tsk_fd_event(e[i].data.u64 & 0xFFFFFFFF, (unsigned)(e[i].data.u64 >> 32), (any || v & (EPOLLIN | EPOLLRDHUP) ? 1 : 0) | (any || v & EPOLLOUT ? 2 : 0));
    }
}
static void tsk_kick(void) { u64 one = 1; if (tsk_event >= 0) (void)!write(tsk_event, &one, 8); }
#else
// Elsewhere all sockets are looked at each time. `poll` cannot be woken but by
// one of them, so there is one more that sends to itself.
#ifdef _WIN32
#define tsk_poll_all WSAPoll
typedef SOCKET FdOf;
#else
#define tsk_poll_all poll
typedef int FdOf;
#endif
typedef struct { i64 fd; int w; Who who; } Fd;
static struct { Lock lock; Fd *v; i64 n, cap; int busy; FdOf self; } tsk_io;
static void tsk_io_open(void) {
#ifdef _WIN32
    WSADATA d;
    WSAStartup(0x202, &d);
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int size = sizeof a;
    u_long on = 1;
    tsk_io.self = socket(AF_INET, SOCK_DGRAM, 0);
    bind(tsk_io.self, (struct sockaddr *)&a, sizeof a);
    getsockname(tsk_io.self, (struct sockaddr *)&a, &size);
    connect(tsk_io.self, (struct sockaddr *)&a, sizeof a);
    ioctlsocket(tsk_io.self, FIONBIO, &on);
    SetHandleInformation((HANDLE)tsk_io.self, HANDLE_FLAG_INHERIT, 0);
#else
    static int p[2];
    (void)!pipe(p);
    for (int i = 0; i < 2; i++) { fcntl(p[i], F_SETFL, O_NONBLOCK); fcntl(p[i], F_SETFD, FD_CLOEXEC); }
    tsk_io.self = p[0];
#endif
}
static void tsk_kick(void) {
    if (!tsk.begun) return;
#ifdef _WIN32
    send(tsk_io.self, "", 1, 0);
#else
    // The writing end was made right after the reading one.
    (void)!write(tsk_io.self + 1, "", 1);
#endif
}
static int tsk_io_on(i64 fd, int w, Wait *x) {
    tsk_lock(&tsk_io.lock);
    // Closed since the last look at it: nobody would say so any more.
#ifdef _WIN32
    int type, size = sizeof type;
    int gone = getsockopt((SOCKET)fd, SOL_SOCKET, SO_TYPE, (char *)&type, &size);
#else
    int gone = fcntl((int)fd, F_GETFD) < 0;
#endif
    if (gone) { tsk_unlock(&tsk_io.lock); return 0; }
    if (tsk_io.n == tsk_io.cap) {
        tsk_io.cap = tsk_io.cap ? tsk_io.cap * 2 : 64;
        tsk_io.v = o5_space(tsk_io.v, tsk_io.cap * sizeof *tsk_io.v);
    }
    tsk_io.v[tsk_io.n++] = (Fd){fd, w, {x->who, x->ticket}};
    tsk_unlock(&tsk_io.lock);
    if (GET(&tsk_io.busy)) tsk_kick();
    return 1;
}
static void tsk_io_off(i64 fd, int w, Wait *x) {
    tsk_lock(&tsk_io.lock);
    for (i64 i = 0; i < tsk_io.n; i++)
        if (tsk_io.v[i].fd == fd && tsk_io.v[i].w == w && tsk_io.v[i].who.who == x->who && tsk_io.v[i].who.ticket == x->ticket) { tsk_io.v[i] = tsk_io.v[--tsk_io.n]; break; }
    tsk_unlock(&tsk_io.lock);
}
// One step for all others, as above: who is woken and looks again has to find the
// socket closed, or it would wait for good.
UNUSED static void tsk_io_close(i64 fd) {
    tsk_lock(&tsk_io.lock);
#ifdef _WIN32
    closesocket((SOCKET)fd);
#else
    close((int)fd);
#endif
    for (i64 i = 0; i < tsk_io.n;) {
        if (tsk_io.v[i].fd != fd) { i++; continue; }
        Who who = tsk_io.v[i].who;
        tsk_io.v[i] = tsk_io.v[--tsk_io.n];
        tsk_wake(who.who, who.ticket);
    }
    tsk_unlock(&tsk_io.lock);
}
static void tsk_poll(i64 until) {
    if (SWAP(&tsk_io.busy, 1)) return;
    static struct pollfd *p;
    static Fd *was;
    static i64 cap;
    tsk_lock(&tsk_io.lock);
    i64 n = tsk_io.n;
    if (n + 1 > cap) { cap = (n + 1) * 2; p = o5_space(p, cap * sizeof *p); was = o5_space(was, cap * sizeof *was); }
    if (n) memcpy(was, tsk_io.v, n * sizeof *was);
    tsk_unlock(&tsk_io.lock);
    for (i64 i = 0; i < n; i++) p[i] = (struct pollfd){.fd = (FdOf)was[i].fd, .events = was[i].w ? POLLOUT : POLLIN};
    p[n] = (struct pollfd){.fd = tsk_io.self, .events = POLLIN};
    i64 left = until == FOREVER ? -1 : until ? until - tsk_now() : 0;
    if (until != FOREVER && left < 0) left = 0;
    int r = tsk_poll_all(p, n + 1, left < 0 ? -1 : left > 2000000000000000ll ? 2000000000 : (int)((left + 999999) / 1000000));
    char b[64];
    if (r > 0 && p[n].revents) {
#ifdef _WIN32
        while (recv(tsk_io.self, b, sizeof b, 0) > 0);
#else
        while (read(tsk_io.self, b, sizeof b) > 0);
#endif
        // Only a look, but the call was for the one that waits.
        if (!until && GET(&tsk.poller)) tsk_kick();
    }
    if (r > 0) for (i64 i = 0; i < n; i++) if (p[i].revents) {
        tsk_io_off(was[i].fd, was[i].w, &(Wait){.who = was[i].who.who, .ticket = was[i].who.ticket});
        tsk_wake(was[i].who.who, was[i].who.ticket);
    }
    PUT(&tsk_io.busy, 0);
}
#endif

// ---- Stacks and heaps ----

// From low to high: a page that must not be touched, the stack, this struct,
// the context, the globals, the heap. All but a few pages of it are only
// addresses until they are used.
// On Windows the stack is that of a fiber, and `torn` says that the last task
// left it in the middle.
struct Region { Region *next; u8 *mem; u64 size, room; void *sp; O5 *c; Thing *task; int torn; };
#define STACK (8ull << 20)
#define GUARD 65536ull
// What a heap has at once; more comes in `o5_more`.
#define FIRST_ROOM 65536ull

#if !defined _WIN32 && (defined __x86_64__ || defined __aarch64__)
#define SWAP_ASM 1
#ifdef __APPLE__
#define ASM_FUN(n) ".private_extern " n "\n" n ":\n"
#define ASM_END(n)
#elif defined __x86_64__
#define ASM_FUN(n) ".local " n "\n.type " n ",@function\n" n ":\n"
#define ASM_END(n) ".size " n ",.-" n "\n"
#else
#define ASM_FUN(n) ".local " n "\n.type " n ",%function\n" n ":\n"
#define ASM_END(n) ".size " n ",.-" n "\n"
#endif
// Leaves one stack for another: the registers that a function has to keep go
// on the old one, and those of the new one come from there.
//
// Hidden, or C takes the address of `o5_first` from a table that the linker fills
// in. GNU ld for ARM puts that of the first function here into it, as it does for
// any local name, and then every task swaps with itself for ever.
#define HIDDEN __attribute__((visibility("hidden")))
HIDDEN void o5_swap(void **from, void *to) __asm__("o5_swap");
HIDDEN void o5_first(void) __asm__("o5_first");
#ifdef __x86_64__
__asm__(".text\n.p2align 4\n" ASM_FUN("o5_swap")
    "pushq %rbp\npushq %rbx\npushq %r12\npushq %r13\npushq %r14\npushq %r15\n"
    "movq %rsp,(%rdi)\nmovq %rsi,%rsp\n"
    "popq %r15\npopq %r14\npopq %r13\npopq %r12\npopq %rbx\npopq %rbp\nret\n"
    ASM_END("o5_swap") ASM_FUN("o5_first")
    "movq %rbx,%rdi\ncallq *%r12\nud2\n"
    ASM_END("o5_first"));
#else
__asm__(".text\n.p2align 4\n" ASM_FUN("o5_swap")
    "sub sp,sp,#160\n"
    "stp x19,x20,[sp]\nstp x21,x22,[sp,#16]\nstp x23,x24,[sp,#32]\nstp x25,x26,[sp,#48]\nstp x27,x28,[sp,#64]\nstp x29,x30,[sp,#80]\n"
    "stp d8,d9,[sp,#96]\nstp d10,d11,[sp,#112]\nstp d12,d13,[sp,#128]\nstp d14,d15,[sp,#144]\n"
    "mov x9,sp\nstr x9,[x0]\nmov sp,x1\n"
    "ldp x19,x20,[sp]\nldp x21,x22,[sp,#16]\nldp x23,x24,[sp,#32]\nldp x25,x26,[sp,#48]\nldp x27,x28,[sp,#64]\nldp x29,x30,[sp,#80]\n"
    "ldp d8,d9,[sp,#96]\nldp d10,d11,[sp,#112]\nldp d12,d13,[sp,#128]\nldp d14,d15,[sp,#144]\n"
    "add sp,sp,#160\nret\n"
    ASM_END("o5_swap") ASM_FUN("o5_first")
    "mov x0,x19\nblr x20\nbrk #1\n"
    ASM_END("o5_first"));
#endif
#elif !defined _WIN32
#include <ucontext.h>
#endif

typedef struct Worker {
    Lock lock;
    Thing *q[256];
    unsigned head, tail;
    // Runs before those in the queue: what the current task has just woken.
    Thing *soon;
    Thing *cur;
    u64 tick;
    int act, streak, extra;
    unsigned dice;
    void *sp;
    Region *spare;
    int spares;
    // In the list of idle ones; waits for sockets.
    int idle, polls;
    // To find out how much it has computed.
#ifdef _WIN32
    HANDLE thread;
#elif defined __APPLE__
    mach_port_t thread;
#else
    clockid_t clock;
#endif
    u64 used;
    struct Worker *next;
    Sem sem;
} Worker;
static __thread Worker *tsk_here;
// Never inlined: after a wait the same function may go on in another thread.
static __attribute__((noinline)) Worker *tsk_worker(void) { __asm__ volatile("" ::: "memory"); return tsk_here; }
#ifndef _WIN32
// The same for `errno`: compilers believe that it stays where it was.
static __attribute__((noinline)) int *tsk_errno(void) { __asm__ volatile("" ::: "memory"); return &errno; }
#undef errno
#define errno (*tsk_errno())
#endif

static void tsk_body(Thing *me);
static void tsk_first(Region *r) { for (;;) { tsk_body(r->task); tsk_leave(A_DONE); } }

#ifdef _WIN32
static void WINAPI tsk_fiber(void *r) { o5_spare_stack(); tsk_first(r); }
#endif
// Takes a stack back to its start.
static int tsk_rewind(Region *r) {
#if defined SWAP_ASM
#ifdef __x86_64__
    // Behind the seven words that `o5_swap` takes, a multiple of 16.
    void **sp = (void **)((u64)r & ~63ull) - 9;
    sp[6] = (void *)o5_first;
    sp[5] = 0;
    sp[4] = r;
    sp[3] = (void *)tsk_first;
#else
    void **sp = (void **)((u64)r & ~63ull) - 20;
    sp[11] = (void *)o5_first;
    sp[10] = 0;
    sp[1] = (void *)tsk_first;
    sp[0] = r;
#endif
    r->sp = sp;
#elif defined _WIN32
    // It goes on in `tsk_first` with the next task, and making one takes long.
    if (r->sp && !r->torn) return 1;
    if (r->sp) DeleteFiber(r->sp);
    r->torn = 0;
    r->sp = CreateFiberEx(16384, STACK, FIBER_FLAG_FLOAT_SWITCH, tsk_fiber, r);
#else
    ucontext_t *u = r->sp ? r->sp : o5_space(0, sizeof *u);
    getcontext(u);
    u->uc_stack.ss_sp = r->mem + GUARD;
    u->uc_stack.ss_size = STACK;
    u->uc_link = 0;
    makecontext(u, (void (*)(void))(void *)tsk_first, 1, r);
    r->sp = u;
#endif
    return r->sp != 0;
}
static void tsk_enter(Worker *w, Region *r) {
#if defined SWAP_ASM
    o5_swap(&w->sp, r->sp);
#elif defined _WIN32
    SwitchToFiber(r->sp);
#else
    swapcontext(w->sp, r->sp);
#endif
}
static __attribute__((noinline)) void tsk_leave(int act) {
    Worker *w = tsk_here;
    Region *r = w->cur->region;
    w->act = act;
#if defined SWAP_ASM
    o5_swap(&r->sp, w->sp);
#elif defined _WIN32
    (void)r;
    SwitchToFiber(w->sp);
#else
    swapcontext(r->sp, w->sp);
#endif
}

// What is in front of the heap.
static u64 tsk_head(void) { return (sizeof(Region) + 15 + tsk_host.context + tsk_host.globals + 63) & ~63ull; }
// Null when the system has no room for one more.
static Region *tsk_region_new(void) {
    u64 head = tsk_head();
    u64 size = o5_heap_size(), n = (u64)ADD(&tsk.regions, 1);
    // Many tasks get smaller heaps, so that all of them fit in the addresses.
    while (size > tsk.space / (n + 64)) size >>= 1;
#ifdef _WIN32
    size += STACK + GUARD;
    u8 *mem = VirtualAlloc(0, size, MEM_RESERVE, PAGE_READWRITE);
    if (!mem || !VirtualAlloc(mem, (head + FIRST_ROOM + 4095) & ~4095ull, MEM_COMMIT, PAGE_READWRITE)) { ADD(&tsk.regions, -1); return 0; }
    Region *r = (Region *)mem;
#else
    u8 *mem = MAP_FAILED;
    for (; size >= 1 << 20 && mem == MAP_FAILED; size >>= 1)
        mem = mmap(0, size + STACK + GUARD, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    size = size * 2 + STACK + GUARD;
    // The page catches C code that goes too deep; O5Script looks for itself. Some
    // systems only allow 65530 changes from one kind of page to another, so with
    // very many tasks the later ones do without it.
    if (mem == MAP_FAILED || (n < 16384 && mprotect(mem, GUARD, PROT_NONE))) {
        if (mem != MAP_FAILED) munmap(mem, size);
        ADD(&tsk.regions, -1);
        return 0;
    }
#ifdef __linux__
    // Newer systems know a kind that does not count. Only code from the C compiler
    // needs it. 102 is MADV_GUARD_INSTALL.
    if (n >= 16384 && !tsk_host.trace) madvise(mem, GUARD, 102);
#endif
#ifdef MADV_NOHUGEPAGE
    // Or each task could take 2 MB at once.
    madvise(mem, size, MADV_NOHUGEPAGE);
#endif
    Region *r = (Region *)(mem + GUARD + STACK);
#ifdef MADV_DONTDUMP
    // The heap is as large as all memory and nearly empty. Should the program die
    // of a signal, the system would write out all of it, for each task.
    u64 to = n < 16384 ? ((u64)r + head + FIRST_ROOM + 65535) & ~65535ull : (u64)mem;
    madvise((void *)to, (u64)mem + size - to, MADV_DONTDUMP);
#endif
#endif
    *r = (Region){.mem = mem, .size = size};
    r->c = (O5 *)(((u64)r + sizeof *r + 15) & ~15ull);
    r->room = (u64)r + head;
    return r;
}
static void tsk_region_free(Region *r) {
    if (tsk_host.close) tsk_host.close(r->c);
    free(r->c->log);
    free(r->c->regs);
    free(r->c->msg);
    ADD(&tsk.regions, -1);
#ifdef _WIN32
    if (r->sp) DeleteFiber(r->sp);
    VirtualFree(r->mem, 0, MEM_RELEASE);
#else
#ifndef SWAP_ASM
    free(r->sp);
#endif
    munmap(r->mem, r->size);
#endif
}
static u64 tsk_first_end(Region *r) {
#ifdef _WIN32
    return (r->room + FIRST_ROOM + 4095) & ~4095ull;
#else
    return r->room + FIRST_ROOM;
#endif
}
static Region *tsk_region(Worker *w) {
    Region *r;
    // One from the program before, as of another file with tests, may have less
    // room for globals.
    while ((r = w->spare)) {
        w->spare = r->next;
        w->spares--;
        if (r->room == (u64)r + tsk_head()) break;
        tsk_region_free(r);
    }
    if (!r && !(r = tsk_region_new())) return 0;
    O5 *c = r->c, *root = tsk.main->c;
    // Kept from one task to the next: buffers of the system's own heap.
    void ***log = c->log;
    O5Region *regs = c->regs;
    char *msg = c->msg;
    u64 log_cap = c->log_cap, reg_cap = c->reg_cap, msg_cap = c->msg_cap;
    memset(c, 0, sizeof *c);
    memset(GLOBALS(c), 0, tsk_host.globals);
    c->log = log;
    c->regs = regs;
    c->msg = msg;
    c->log_cap = log_cap;
    c->reg_cap = reg_cap;
    c->msg_cap = msg_cap;
    c->base = c->top = r->room;
    c->end = (u64)r->mem + r->size;
    c->lim = tsk_first_end(r);
    c->types = root->types;
    c->files = root->files;
    c->lines = root->lines;
    c->argc = root->argc;
    c->argv = root->argv;
    c->root = root;
    if (tsk_host.open) tsk_host.open(c, root);
    if (!tsk_rewind(r)) { tsk_region_free(r); return 0; }
    return r;
}
static void tsk_region_done(Worker *w, Region *r) {
    O5 *c = r->c;
    u64 first = tsk_first_end(r);
    if (c->lim > first) {
#ifdef _WIN32
        VirtualFree((void *)first, c->lim - first, MEM_DECOMMIT);
#else
        madvise((void *)((first + 4095) & ~4095ull), (c->lim - first) & ~4095ull, MADV_DONTNEED);
#endif
    }
    if (w->spares >= 64) { tsk_region_free(r); return; }
    r->next = w->spare;
    w->spare = r;
    w->spares++;
}
#ifndef _WIN32
// The program touched the page below the stack of a task.
static int tsk_too_deep(char *at) {
    Worker *w = tsk_worker();
    Region *r = w && w->cur ? w->cur->region : 0;
    return r && (u8 *)at >= r->mem && (u8 *)at < r->mem + GUARD + 65536;
}
#endif
static int tsk_fails(void *at, const char *why) {
    Worker *w = tsk_worker();
    Thing *t = w ? w->cur : 0;
    if (!o5_reg(at, 0) || (w && !t)) return 0;
    O5 *c = t ? t->c : tsk_host.first;
    // Below what the function that was stopped may use without asking.
    u64 sp = (*o5_reg(at, 1) - 256) & ~15ull;
    if (tsk_host.stopped) tsk_host.stopped(c, *o5_reg(at, 0), *o5_reg(at, 2));
#ifdef _WIN32
    if (!strcmp(why, O5_DEEP)) {
        if (tsk_host.trace) return 0;
        // What `tsk_first` and `tsk_body` have there is still needed.
        sp = t ? ((u64)((NT_TIB *)NtCurrentTeb())->StackBase - 8192) & ~15ull : (u64)(o5_last + sizeof o5_last);
    }
#else
    if (t && sp < (u64)t->region->mem + GUARD + 65536) {
        // Nothing left there. Code of the JIT looks for itself, so this was C code.
        if (tsk_host.trace) return 0;
        sp = ((u64)t->region & ~63ull) - 64;
    }
#endif
    return o5_fail_after(at, c, sp, why);
}

INL u64 tsk_sp(void) {
#if defined __x86_64__
    u64 sp;
    __asm__("movq %%rsp,%0" : "=r"(sp));
    return sp;
#elif defined __aarch64__
    u64 sp;
    __asm__("mov %0,sp" : "=r"(sp));
    return sp;
#else
    return (u64)__builtin_frame_address(0);
#endif
}
COLD static void tsk_deep(O5 *c) {
    // Failing needs some of the stack too.
    c->stack_lim = 0;
    o5_trapf(c, 0, O5_DEEP);
}
// Code that went through the C compiler does not look at its stack: it runs into
// the page below. That must not happen while a lock is held, here or in the C
// library, so whatever may take one looks first.
UNUSED INL void tsk_room(O5 *c) { if (UNLIKELY(tsk_sp() < c->stack_lim)) tsk_deep(c); }
// What it goes by in the main program, which has the stack of the system.
static void tsk_main_room(O5 *c) {
#ifndef _WIN32
    struct rlimit r;
    if (!tsk_host.trace && !getrlimit(RLIMIT_STACK, &r) && r.rlim_cur != RLIM_INFINITY) c->stack_lim = (u64)o5_stack_top - r.rlim_cur + (192 << 10);
#endif
}
// The same for the rest. It leaves more to those that have looked already.
static void tsk_stack_left(void) {
    Worker *w = tsk_worker();
    O5 *c = !w ? tsk_host.first : w->cur ? w->cur->c : 0;
    u64 sp = tsk_sp();
    if (c && sp < c->stack_lim - (96 << 10) && sp > c->stack_lim - (192 << 10)) tsk_deep(c);
}

// ---- Workers ----

static void tsk_work(void *w);
static int tsk_add_worker(int extra) {
    Worker *w = o5_zeros(1, sizeof *w);
    tsk_sem_open(&w->sem);
    w->extra = extra;
    w->dice = (unsigned)tsk_now() | 1;
    tsk_lock(&tsk.lock);
    int at = 0;
    while (at < 1024 && tsk.workers[at]) at++;
    if (at < 1024) { PUT(&tsk.workers[at], w); if (at >= tsk.count) PUT(&tsk.count, at + 1); }
    tsk_unlock(&tsk.lock);
    if (at < 1024 && tsk_thread(tsk_work, w)) return 1;
    if (at < 1024) PUT(&tsk.workers[at], 0);
    return 0;
}
// Off the list of idle ones; `tsk.lock` is held.
static void tsk_not_idle(Worker *w) {
    Worker **p = &tsk.idle;
    while (*p != w) p = &(*p)->next;
    *p = w->next;
    w->idle = 0;
    ADD(&tsk.idles, -1);
}
static void tsk_watch_on(void) { if (GET(&tsk.watch_sleeps) && SWAP(&tsk.watch_sleeps, 0)) tsk_sem_post(&tsk.watch_sem); }
// There is something to do: wakes an idle worker unless one is looking already.
static void tsk_call_worker(void) {
    if (GET(&tsk.spins) || !GET(&tsk.idles)) return;
    tsk_lock(&tsk.lock);
    Worker *w = tsk.idle;
    // The one that waits for sockets comes last.
    if (w && w->polls && w->next) w = w->next;
    int polls = w && w->polls;
    if (w) tsk_not_idle(w);
    tsk_unlock(&tsk.lock);
    if (!w) return;
    if (polls) tsk_kick(); else tsk_sem_post(&w->sem);
    tsk_watch_on();
}
static void tsk_push_common(Thing *first, Thing *last, i64 n) {
    tsk_lock(&tsk.lock);
    if (tsk.last) tsk.last->next = first; else tsk.first = first;
    tsk.last = last;
    PUT(&tsk.n, tsk.n + n);
    tsk_unlock(&tsk.lock);
}
// In front of all others: it has waited already.
static void tsk_push_first(Thing *t) {
    tsk_lock(&tsk.lock);
    t->next = tsk.first;
    tsk.first = t;
    if (!tsk.last) tsk.last = t;
    PUT(&tsk.n, tsk.n + 1);
    tsk_unlock(&tsk.lock);
}
static void tsk_push(Worker *w, Thing *t) {
    tsk_lock(&w->lock);
    if (w->tail - w->head < 256) { w->q[w->tail % 256] = t; PUT(&w->tail, w->tail + 1); tsk_unlock(&w->lock); return; }
    // Full: half of it is for everyone.
    Thing *first = w->q[w->head % 256], *last = first;
    for (int i = 1; i < 128; i++) { last->next = w->q[(w->head + i) % 256]; last = last->next; }
    last->next = t;
    t->next = 0;
    PUT(&w->head, w->head + 128);
    tsk_unlock(&w->lock);
    tsk_push_common(first, t, 129);
}
static Thing *tsk_pop(Worker *w) {
    if (GET(&w->head) == GET(&w->tail)) return 0;
    tsk_lock(&w->lock);
    Thing *t = 0;
    if (w->head != w->tail) { t = w->q[w->head % 256]; PUT(&w->head, w->head + 1); }
    tsk_unlock(&w->lock);
    return t;
}
// `t` can run.
static void tsk_ready(Thing *t) {
    Worker *w = tsk_worker();
    t->next = 0;
    if (!w) { if (t->region) tsk_push_first(t); else tsk_push_common(t, t, 1); }
    else if ((t = SWAP(&w->soon, t))) tsk_push(w, t);
    if (!w || !w->polls) tsk_call_worker();
}
// From the common queue, with a fair share for the own one.
static Thing *tsk_pop_common(Worker *w, int most) {
    if (!GET(&tsk.n)) return 0;
    tsk_lock(&tsk.lock);
    Thing *t = tsk.first;
    if (!t) { tsk_unlock(&tsk.lock); return 0; }
    i64 n = tsk.n / (tsk.base ? tsk.base : 1) + 1, got = 1;
    if (n > most) n = most;
    Thing *more = t->next, *end = t;
    for (; got < n && end->next; got++) end = end->next;
    tsk.first = end->next;
    if (!tsk.first) tsk.last = 0;
    PUT(&tsk.n, tsk.n - got);
    tsk_unlock(&tsk.lock);
    for (end = more; --got > 0; end = more) { more = end->next; tsk_push(w, end); }
    return t;
}
static Thing *tsk_steal(Worker *w) {
    int n = GET(&tsk.count);
    w->dice = w->dice * 1103515245 + 12345;
    unsigned from = (w->dice >> 16) % n;
    for (int i = 0; i < n; i++) {
        Worker *v = GET(&tsk.workers[(from + i) % n]);
        if (!v || v == w || GET(&v->head) == GET(&v->tail)) continue;
        Thing *got[128];
        unsigned k = 0;
        tsk_lock(&v->lock);
        for (unsigned half = (v->tail - v->head + 1) / 2; k < half; k++) got[k] = v->q[(v->head + k) % 256];
        PUT(&v->head, v->head + k);
        tsk_unlock(&v->lock);
        for (unsigned j = 1; j < k; j++) tsk_push(w, got[j]);
        if (k) return got[0];
    }
    // What a worker does next is left to it, unless it is busy for longer: two
    // tasks that talk to each other are best off on one.
    for (int i = 0; i < n; i++) {
        Worker *v = GET(&tsk.workers[(from + i) % n]);
        if (!v || v == w || !GET(&v->soon)) continue;
        u64 tick = GET(&v->tick);
        for (int j = 0; j < 100; j++) tsk_pause();
        if (GET(&v->tick) != tick) continue;
        Thing *t = SWAP(&v->soon, 0);
        if (t) return t;
    }
    return 0;
}
static Thing *tsk_look(Worker *w) { Thing *t = tsk_pop_common(w, 64); return t ? t : tsk_steal(w); }
static void tsk_wake_up(Worker *w) {
    tsk_lock(&tsk.lock);
    int called = !w->idle, polls = w->polls;
    if (!called) tsk_not_idle(w);
    w->polls = 0;
    if (polls) PUT(&tsk.poller, 0);
    tsk_unlock(&tsk.lock);
    // Someone called it at the same time and has left a note.
    if (called && !polls) tsk_sem_wait(&w->sem, FOREVER);
}
// Looks for work, and sleeps until there may be some. Sets `*quit` when the
// worker is not needed any more.
static Thing *tsk_idle(Worker *w, int *quit) {
    Thing *t = 0;
    if (GET(&tsk.spins) * 2 < GET(&tsk.count) - GET(&tsk.idles)) {
        ADD(&tsk.spins, 1);
        for (int i = 0; i < 30 && !t; i++) {
            t = tsk_look(w);
            if (!t) for (int j = 0; j < 40; j++) tsk_pause();
        }
        int left = ADD(&tsk.spins, -1);
        // Where one was, there may be more.
        if (t) { if (!left) tsk_call_worker(); return t; }
    }
    tsk_lock(&tsk.lock);
    w->next = tsk.idle;
    tsk.idle = w;
    w->idle = 1;
    ADD(&tsk.idles, 1);
    tsk_unlock(&tsk.lock);
    if ((t = tsk_look(w))) { tsk_wake_up(w); return t; }
    tsk_lock(&tsk.lock);
    int polls = w->idle && !tsk.poller;
    if (polls) { PUT(&tsk.poller, w); w->polls = 1; }
    tsk_unlock(&tsk.lock);
    if (polls) {
        PUT(&tsk.poll_until, FOREVER);
        i64 until = GET(&tsk.soonest);
        // A timer that comes now will see this and kick.
        PUT(&tsk.poll_until, until);
        until = GET(&tsk.soonest);
        tsk_poll(until);
        PUT(&tsk.poll_until, 0);
        tsk_due();
        tsk_wake_up(w);
        // One task is for this worker, more are for others too.
        if (GET(&w->head) != GET(&w->tail)) tsk_call_worker();
        tsk_watch_on();
        return 0;
    }
    if (tsk_sem_wait(&w->sem, w->extra ? tsk_now() + 1000000000 : FOREVER)) return 0;
    tsk_lock(&tsk.lock);
    int called = !w->idle;
    if (!called) tsk_not_idle(w);
    tsk_unlock(&tsk.lock);
    if (called) tsk_sem_wait(&w->sem, FOREVER); else *quit = 1;
    return 0;
}
static Thing *tsk_next(Worker *w) {
    for (int quit = 0; !quit;) {
        Thing *t;
        PUT(&w->tick, w->tick + 1);
        if (w->tick % 64 == 0) {
            tsk_due();
            if (!GET(&tsk.poller)) tsk_poll(0);
            if ((t = tsk_pop_common(w, 1))) return t;
        }
        // Two that keep waking each other must not starve the rest.
        if (w->streak++ < 32 && (t = SWAP(&w->soon, 0))) return t;
        w->streak = 0;
        if ((t = tsk_pop(w)) || (t = SWAP(&w->soon, 0)) || (t = tsk_pop_common(w, 64)) || (t = tsk_idle(w, &quit))) return t;
    }
    return 0;
}
// Waits a moment. When that does not help for long, someone should know why the
// program stands still.
static void tsk_no_room(void) {
    static i64 since, last;
    i64 now = tsk_now(), before = SWAP(&last, now);
    if (now - before > 1000000000) PUT(&since, now);
    if (now - GET(&since) > 5000000000 && SWAP(&since, FOREVER) != FOREVER)
        fprintf(stderr, "the system has no room for more than these %lld tasks at once; others wait until one of them ends\n", (long long)GET(&tsk.regions));
#ifdef _WIN32
    Sleep(1);
#else
    nanosleep(&(struct timespec){0, 1000000}, 0);
#endif
}
static void tsk_done(Worker *w, Thing *t);
static void tsk_work(void *x) {
    Worker *w = tsk_here = x;
#if defined _WIN32
    w->sp = ConvertThreadToFiberEx(0, FIBER_FLAG_FLOAT_SWITCH);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &w->thread, 0, 0, DUPLICATE_SAME_ACCESS);
#else
#ifdef __APPLE__
    w->thread = pthread_mach_thread_np(pthread_self());
#else
    pthread_getcpuclockid(pthread_self(), &w->clock);
#endif
    u8 *alt = o5_space(0, 65536);
    sigaltstack(&(stack_t){.ss_sp = alt, .ss_size = 65536}, 0);
#ifndef SWAP_ASM
    w->sp = o5_space(0, sizeof(ucontext_t));
#endif
#endif
    if (tsk_host.thread) tsk_host.thread(1);
    for (Thing *t; (t = tsk_next(w));) {
        if (!t->region) {
            Region *r = tsk_region(w);
            if (!r) {
                // No room: once others have ended there will be.
                if (GET(&tsk.regions)) {
                    t->next = 0;
                    tsk_push_common(t, t, 1);
                    tsk_no_room();
                    continue;
                }
                fprintf(stderr, "cannot reserve memory for a task\n");
                exit(1);
            }
            r->task = t;
            t->region = r;
            t->c = r->c;
            t->c->task = t;
        }
        PUT(&w->cur, t);
        tsk_enter(w, t->region);
        PUT(&w->cur, 0);
        if (w->act == A_DONE) tsk_done(w, t);
        else if (w->act == A_YIELD) { t->next = 0; tsk_push_common(t, t, 1); }
        // Woken before it was asleep.
        else if (!CAS(&t->state, S_PARKING, S_PARKED)) tsk_push(w, t);
    }
    if (tsk_host.thread) tsk_host.thread(0);
    for (Region *r; (r = w->spare);) { w->spare = r->next; tsk_region_free(r); }
    tsk_lock(&tsk.lock);
    for (int i = 0; i < tsk.count; i++) if (tsk.workers[i] == w) PUT(&tsk.workers[i], 0);
    tsk_unlock(&tsk.lock);
#ifdef _WIN32
    CloseHandle(SWAP(&w->thread, 0));
    ConvertFiberToThread();
#else
    sigaltstack(&(stack_t){.ss_flags = SS_DISABLE}, 0);
    free(alt);
#endif
    // Others may still look at `w`, and it is small and rare: it stays.
}
// Nanoseconds, or anything that grows like them, that a worker has computed.
static u64 tsk_used(Worker *w) {
#ifdef _WIN32
    ULONG64 n = 0;
    if (w->thread) QueryThreadCycleTime(w->thread, &n);
    return n / 3;
#elif defined __APPLE__
    thread_basic_info_data_t i = {0};
    mach_msg_type_number_t n = THREAD_BASIC_INFO_COUNT;
    thread_info(w->thread, THREAD_BASIC_INFO, (thread_info_t)&i, &n);
    return (i.user_time.seconds + i.system_time.seconds) * 1000000000ull + (i.user_time.microseconds + i.system_time.microseconds) * 1000ull;
#else
    struct timespec t = {0};
    clock_gettime(w->clock, &t);
    return t.tv_sec * 1000000000ull + t.tv_nsec;
#endif
}
static int tsk_backlog(void) {
    if (GET(&tsk.n)) return 1;
    for (int i = 0; i < GET(&tsk.count); i++) {
        Worker *w = GET(&tsk.workers[i]);
        if (w && (GET(&w->head) != GET(&w->tail) || GET(&w->soon))) return 1;
    }
    return 0;
}
static void tsk_watch(void *x) {
    (void)x;
    u64 last = 0;
    int same = 0;
    for (int quiet = 0, n = 0;;) {
        if (quiet > 40) {
            quiet = 0;
            PUT(&tsk.watch_sleeps, 1);
            // All asleep, and one of them waits for sockets: nothing to watch. One
            // that was called just before did not see that this wants to sleep.
            if ((GET(&tsk.idles) == n && GET(&tsk.poller)) || !SWAP(&tsk.watch_sleeps, 0)) tsk_sem_wait(&tsk.watch_sem, FOREVER);
        }
#ifdef _WIN32
        Sleep(5);
#else
        nanosleep(&(struct timespec){0, 5000000}, 0);
#endif
        u64 now = 0;
        int more = 0;
        n = 0;
        for (int i = 0; i < GET(&tsk.count); i++) {
            Worker *w = GET(&tsk.workers[i]);
            if (w) { now += GET(&w->tick); n++; more += w->extra; }
        }
        if (!GET(&tsk.poller)) {
            tsk_due();
            tsk_poll(0);
        }
        int left = tsk_backlog();
        if (GET(&tsk.idles) && (left || !GET(&tsk.poller))) tsk_call_worker();
        if (GET(&tsk.idles) == n && GET(&tsk.poller)) quiet++; else quiet = 0;
        if (now != last || !left || GET(&tsk.idles)) { same = 0; last = now; continue; }
        // No worker has come to a new task since the last look. Those that sleep
        // in the system leave a processor to others; to those that compute, a few
        // more are added soon, and then one each second: some may never end, and no
        // task has to wait for ever.
        int busy = 0;
        for (int i = 0; i < GET(&tsk.count); i++) {
            Worker *w = GET(&tsk.workers[i]);
            u64 used = w ? tsk_used(w) : 0;
            if (w && same && used - w->used > 1000000) busy++;
            if (w) w->used = used;
        }
        if (same++ && (busy < tsk.base || same > (more < tsk.base ? 5 : 200)) && n < 1000) { tsk_add_worker(1); same = 0; }
    }
}
static int tsk_cores(void) {
    const char *s = getenv("O5S_THREADS");
    int n = s ? atoi(s) : 0;
#ifdef _WIN32
    SYSTEM_INFO i;
    GetSystemInfo(&i);
    if (n < 1) n = (int)i.dwNumberOfProcessors;
#elif defined __linux__
    cpu_set_t set;
    if (n < 1 && !sched_getaffinity(0, sizeof set, &set)) n = CPU_COUNT(&set);
#endif
#ifndef _WIN32
    if (n < 1) n = (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
    return n < 1 ? 1 : n > 512 ? 512 : n;
}

// The task that runs in this context.
static Thing *tsk_begin(O5 *c) {
    c->root = c;
    // A process may run several programs, as `o5s test` with many files. The
    // workers stay, and may still have to do with tasks that were stopped.
    if (!tsk.begun) {
        tsk.soonest = FOREVER;
        tsk.awake = 1;
        tsk.space = 1ull << 44;
#ifndef _WIN32
        struct rlimit most;
        if (!getrlimit(RLIMIT_AS, &most) && most.rlim_cur / 8 < tsk.space) tsk.space = most.rlim_cur / 8;
        o5_too_deep = tsk_too_deep;
        if (!tsk_host.trace) o5_stack_left = tsk_stack_left;
#endif
        o5_task_fails = tsk_fails;
        tsk_sem_open(&tsk.main_sem);
        tsk_sem_open(&tsk.watch_sem);
        tsk_io_open();
        tsk.begun = 1;
    }
    free(tsk.fixed);
    tsk.fixed = o5_zeros(tsk_host.globals / 8 + 1, sizeof *tsk.fixed);
    Thing *me = tsk_thing(K_MAIN, 0);
    me->c = c;
    tsk.main = me;
    tsk_main_room(c);
    return c->task = me;
}
INL Thing *tsk_me(O5 *c) { return LIKELY(c->task != 0) ? c->task : tsk_begin(c); }
static void tsk_start_workers(void) {
    tsk.base = tsk_cores();
    int n = 0;
    for (int i = 0; i < tsk.base; i++) n += tsk_add_worker(0);
    if (!n) { fprintf(stderr, "cannot start a thread\n"); exit(1); }
    tsk_thread(tsk_watch, 0);
}
// Whether this context may leave its thread to others while it waits.
UNUSED INL int tsk_inside(O5 *c) { return c->task && ((Thing *)c->task)->kind == K_TASK; }

// ---- Failing and stopping ----

// Ends the running task without a word: it was asked to, or nobody will ever
// take what it makes.
COLD __attribute__((noreturn)) static void tsk_quit(O5 *c, const char *why) {
    ((Thing *)c->task)->stop = 2;
    o5_trapf(c, 0, "%s", why);
}
static void tsk_check(O5 *c, Thing *me) {
    if (UNLIKELY(GET(&me->stop)) && me->kind == K_TASK) tsk_quit(c, "the task was stopped");
    if (UNLIKELY(GET(&me->stuck))) {
        me->stuck = 0;
        o5_trapf(c, c->at, "all tasks wait for each other, and none can go on");
    }
}
// Takes the lock of `t` and gives it back.
static void tsk_ask_to_stop(Thing *t) {
    // It may be about to end for this reason already.
    CAS(&t->stop, 0, 1);
    u64 ticket = GET(&t->ticket);
    tsk_unlock(&t->lock);
    // Out of whatever it waits for now.
    if (ticket & 1) tsk_wake(t, ticket);
}
// What is left of a task that nobody asks for any more.
static void tsk_forget(Thing *t) {
    tsk_blob_free(&t->b);
    free(t->globals);
    free(t->msg);
    free(t->trace);
    t->globals = 0;
    t->msg = 0;
    t->trace = 0;
    t->trace_n = t->pos = 0;
    t->region = 0;
    t->c = 0;
    t->stop = t->stuck = t->keep = t->over = t->seen = t->how = 0;
    t->kids_ticket = 0;
    t->kids = 0;
}
static void tsk_thing_free(Thing *t) {
    tsk_lock(&t->lock);
    t->gen = (t->gen + 1) & 0x7FFFFFFF;
    if (!t->gen) t->gen = 1;
    t->over = 0;
    PUT(&t->kind, K_NONE);
    tsk_wake_from(t, &t->waits, 1);
    tsk_wake_from(t, &t->rooms, 1);
    tsk_unlock(&t->lock);
    tsk_lock(&tsk_all.lock);
    t->next = tsk_all.free;
    tsk_all.free = t;
    tsk_unlock(&tsk_all.lock);
}
static void tsk_chan_free(Thing *t) {
    // Numbers of it mean "closed and empty" from here on.
    Blob *ring;
    i64 n, first, cap;
    tsk_lock(&t->lock);
    t->v = 1;
    ring = t->ring;
    n = t->n;
    first = t->first;
    cap = t->cap;
    t->ring = 0;
    t->n = t->first = 0;
    tsk_unlock(&t->lock);
    for (i64 i = 0; i < n; i++) free(ring[(first + i) % cap].d);
    free(ring);
    tsk_thing_free(t);
}
static void tsk_cell_drop(Thing *t);
// Failed inside of a `with`: others may have the cells again.
static void tsk_let_go(Thing *me) { for (Thing *t; (t = me->held);) tsk_cell_drop(t); }
static void tsk_cell_free(Thing *t) {
    tsk_lock(&t->lock);
    // Whoever holds it frees it in the end.
    t->over = 1;
    int held = t->holder != 0;
    tsk_unlock(&t->lock);
    if (!held) { tsk_blob_free(&t->b); tsk_thing_free(t); }
}
// Takes the first thing of a kind that `me` has.
static Thing *tsk_next_thing(Thing *me, int kind, unsigned *gen) {
    tsk_lock(&me->mine);
    Thing *t = me->things;
    while (t && t->kind != kind) t = t->after;
    if (t) { *gen = t->gen; tsk_cut(me, t); }
    tsk_unlock(&me->mine);
    return t;
}
static void tsk_fail_with(Thing *me, char *msg, uint32_t pos, u64 *trace, i64 n) {
    free(me->msg);
    free(me->trace);
    me->msg = msg;
    me->pos = pos;
    me->trace = trace;
    me->trace_n = n;
}
// Everything `me` still has: ends its channels, waits for its tasks if it ended
// `well`, or stops them. Gives 0 when a task failed that nobody asked about; the
// reason is in `me` then.
static int tsk_settle_things(Thing *me, int well) {
    unsigned gen;
    tsk_let_go(me);
    for (Thing *t; (t = tsk_next_thing(me, K_CHAN, &gen));) tsk_chan_free(t);
    while (well && GET(&me->kids)) {
        u64 ticket = tsk_prepare(me, 1);
        PUT(&me->kids_ticket, ticket);
        if (GET(&me->kids) && !GET(&me->stop)) tsk_park(me); else tsk_go_on(me, ticket);
        PUT(&me->kids_ticket, 0);
        if (GET(&me->stuck)) {
            me->stuck = 0;
            tsk_fail_with(me, strdup("runtime error: the program is at its end, but its tasks wait for each other"), 0, 0, 0);
            well = 0;
        }
        if (GET(&me->stop)) { me->stop = 2; well = 0; }
    }
    int ok = well;
    for (Thing *t; (t = tsk_next_thing(me, K_TASK, &gen));) {
        tsk_lock(&t->lock);
        // Over and gone, or in the hands of a task that waited for it.
        if (t->gen != gen || t->kind != K_TASK) { tsk_unlock(&t->lock); continue; }
        int over = t->over;
        // It frees itself at its end.
        if (!over) {
            // In this order: a failure from here on is not one to tell about.
            CAS(&t->stop, 0, 1);
            PUT(&t->keep, 0);
            tsk_ask_to_stop(t);
            continue;
        }
        PUT(&t->kind, K_NONE);
        tsk_unlock(&t->lock);
        if (ok && over == D_FAILED && !t->seen) {
            tsk_fail_with(me, t->msg, t->pos, t->trace, t->trace_n);
            t->msg = 0;
            t->trace = 0;
            ok = 0;
        }
        tsk_forget(t);
        tsk_thing_free(t);
    }
    for (Thing *t; (t = tsk_next_thing(me, K_CELL, &gen));) tsk_cell_free(t);
    for (Thing *t; (t = tsk_next_thing(me, K_COUNT, &gen));) tsk_thing_free(t);
    // What is left is about to be taken off by others.
    while (GET(&me->things)) tsk_give_way();
    me->kids = 0;
    return ok;
}

// ---- The life of a task ----

static void tsk_report(Thing *me) {
    PUT(&tsk.bad, 1);
    o5_flush(tsk.main->c);
    o5_say(stderr, "%s\n    in a task that nobody waits for\n", me->msg);
}
// The rest of a task, on its own stack: `well` if its function came to its end.
static void tsk_end(Thing *me, int well) {
    O5 *c = me->c;
    if (!well && !me->msg) {
        i64 n = 0;
        u64 *trace = tsk_host.trace ? tsk_host.trace(c, &n) : 0;
        tsk_fail_with(me, strdup(c->msg), c->pos, trace, n);
    }
    int ok = tsk_settle_things(me, well);
    if (UNLIKELY(tsk_at_end != 0)) tsk_at_end(c);
    if (ok && GET(&me->keep)) me->b = tsk_pack(c, (u64[]){(u64)c->result}, 1);
    if (!ok && !me->msg) me->msg = strdup("runtime error: the task was stopped");
    me->how = ok ? D_WELL : me->stop == 2 ? D_STOPPED : D_FAILED;
    // When it was to stop, what it fails for may be that its owner is gone.
    if (me->how == D_FAILED && !GET(&me->keep) && !GET(&me->stop)) tsk_report(me);
}
COLD static void tsk_fell(O5 *c) {
    tsk_end(c->task, 0);
    ((Thing *)c->task)->region->torn = 1;
    tsk_leave(A_DONE);
}
INL u64 tsk_mix(u64 x) {
    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ x >> 27) * 0x94D049BB133111EBull;
    return x ^ x >> 31;
}
static void tsk_load(O5 *c, Thing *me, u64 *f) {
    u64 at = me->b.n == ONE_WORD ? 0 : tsk_unpack_all(c, &me->b);
    *f = o5_inside(me->b.root, at);
    const i64 *s = me->set;
    u64 *from = me->globals;
    for (i64 i = 0; s && i < s[0]; i++) {
        u64 *to = (u64 *)(GLOBALS(c) + (s[i + 1] >> 16));
        i64 words = s[i + 1] >> 2 & 0x3FFF;
        for (i64 k = 0; k < words; k++) to[k] = s[i + 1] & 3 ? o5_inside(from[k], at) : from[k];
        if ((s[i + 1] & 3) == 3 && to[0]) { u64 *state = (u64 *)to[0]; *state = tsk_mix(*state ^ me->lane) | 1; }
        from += words;
    }
    tsk_blob_free(&me->b);
    free(me->globals);
    me->globals = 0;
}
static void tsk_body(Thing *me) {
    O5 *c = me->c;
    u64 f;
#ifdef _WIN32
    ULONG_PTR low, high;
    GetCurrentThreadStackLimits(&low, &high);
    c->stack_lim = low + (192 << 10);
#else
    c->stack_lim = (u64)me->region->mem + GUARD + (192 << 10);
#endif
    if (!tsk_host.trace) c->unwind = tsk_fell;
    if (GET(&me->stop)) {
        me->stop = 2;
        me->msg = strdup("runtime error: the task was stopped");
        tsk_end(me, 0);
        return;
    }
    tsk_load(c, me, &f);
    tsk_end(me, tsk_host.call(c, (void *)f));
}
// The same on the stack of its worker, when nothing uses the task's any more.
static void tsk_done(Worker *w, Thing *t) {
    tsk_region_done(w, t->region);
    tsk_lock(&t->lock);
    int keep = t->keep;
    // Its owner has one task less to wait for. A result stays with the owner
    // until someone asks for it.
    for (Thing *o; (o = GET(&t->owner));) {
        tsk_lock(&o->mine);
        if (t->owner != o) { tsk_unlock(&o->mine); continue; }
        if (!keep) tsk_cut(o, t);
        u64 ticket = ADD(&o->kids, -1) ? 0 : GET(&o->kids_ticket);
        tsk_unlock(&o->mine);
        if (ticket) tsk_wake(o, ticket);
        break;
    }
    // From here on another one may take it.
    PUT(&t->over, t->how);
    if (keep) tsk_wake_from(t, &t->waits, 1); else PUT(&t->kind, K_NONE);
    tsk_unlock(&t->lock);
    if (!keep) { tsk_forget(t); tsk_thing_free(t); }
    if (!ADD(&tsk.awake, -1)) tsk_stuck();
}

// `asy`: starts the function object `f` with copies of all it leads to, and of
// the globals in `set`: how many, then for each its place << 16 | its words
// << 2 | kind, as `Share` in hir.o5s.
// Without `keep` nobody will ask for the result.
static void *tsk_freeze(O5 *c, void *x, int guard);
UNUSED static i64 tsk_go(O5 *c, void *f, const i64 *set, i64 keep) {
    Thing *me = tsk_me(c);
    if (!tsk.base) tsk_start_workers();
    tsk_check(c, me);
    Thing *t = tsk_thing(K_TASK, me);
    if (!t) o5_trapf(c, 0, "too many tasks");
    i64 words = 0, n = set ? set[0] : 0;
    for (i64 i = 0; i < n; i++) words += set[i + 1] >> 2 & 0x3FFF;
    u64 few[24], *roots = words < 24 ? few : o5_space(0, (words + 1) * 8), *w = roots + 1;
    roots[0] = (u64)f;
    for (i64 i = 0; i < n; i++) {
        i64 place = set[i + 1] >> 16, many = set[i + 1] >> 2 & 0x3FFF, kind = set[i + 1] & 3;
        u64 *from = (u64 *)(GLOBALS(c) + place);
        if (kind == 2 && c == c->root) {
            void **once = &tsk.fixed[place / 8];
            if (!*once) *once = tsk_freeze(c, (void *)*from, 0);
            *w++ = (u64)*once;
        } else for (i64 k = 0; k < many; k++) *w++ = from[k];
    }
    // Plain words must not be taken for references: they go past the copying.
    u64 refs[24], *r = words < 24 ? refs : o5_space(0, (words + 1) * 8);
    i64 m = 1;
    r[0] = roots[0];
    w = roots + 1;
    for (i64 i = 0; i < n; i++) for (i64 k = set[i + 1] >> 2 & 0x3FFF; k > 0; k--, w++) if (set[i + 1] & 3) r[m++] = *w;
    t->b = tsk_pack(c, r, m);
    if (t->b.n == ONE_WORD) {
        // A function without anything of its own looks like a number.
        t->b = (Blob){O5_INSIDE | 8, 16, o5_space(0, 16)};
        ((u64 *)t->b.d)[0] = MKHDR(T_RAW, 8);
        ((u64 *)t->b.d)[1] = *(u64 *)f;
    }
    m = 1;
    w = roots + 1;
    for (i64 i = 0; i < n; i++) for (i64 k = set[i + 1] >> 2 & 0x3FFF; k > 0; k--, w++) if (set[i + 1] & 3) *w = r[m++];
    t->set = set;
    if (words) { t->globals = o5_space(0, words * 8); memcpy(t->globals, roots + 1, words * 8); }
    if (roots != few) free(roots);
    if (r != refs) free(r);
    t->keep = (int)keep;
    t->state = S_RUN;
    t->begun = 0;
    t->lane = tsk_mix(me->lane + ++me->begun * 0x9E3779B97F4A7C15ull);
    i64 h = tsk_number(t);
    ADD(&me->kids, 1);
    ADD(&tsk.awake, 1);
    tsk_ready(t);
    return h;
}
// The last thing a task does: `x` is what it gives.
UNUSED static void tsk_give(O5 *c, void *x) { c->result = x; }
static void tsk_fail_like(O5 *c, Thing *t) {
    // What has no place, as a task that was stopped, gets that of the wait for it.
    int bare = c->at && c->files && !strncmp(t->msg, "runtime error: ", 15);
    int line, at = o5_file(c->lines, c->at, &line);
    const char *file = bare ? c->files[at] : "";
    u64 n = strlen(t->msg) + strlen(file) + 32;
    if (n > c->msg_cap) { c->msg_cap = n + 4096; c->msg = o5_space(c->msg, c->msg_cap); }
    if (bare) snprintf(c->msg, c->msg_cap, "%s:%d:%d: %s", file, line, (int)(c->at & 1023), t->msg);
    else strcpy(c->msg, t->msg);
    c->pos = t->pos;
    if (tsk_host.before) { tsk_host.before(c, t->trace, t->trace_n); t->trace = 0; }
}
// At the end of the main program, or after it failed. 0: all is well, 1: a task
// failed and has said so, 2: one failed just now, and `c->msg` says why.
UNUSED static int tsk_finish(O5 *c, int well) {
    Thing *me = c->task;
    if (!me) return 0;
    // No wait of the program itself.
    c->at = 0;
    // The next test may go too deep again.
    tsk_main_room(c);
    int ok = tsk_settle_things(me, well), bad = SWAP(&tsk.bad, 0);
    if (ok || !well) return bad;
    tsk_fail_like(c, me);
    tsk_fail_with(me, 0, 0, 0, 0);
    return 2;
}

// Before the first test: what the globals started with belongs to none of them,
// so it goes to an owner who never ends.
UNUSED static void tsk_tests(O5 *c) {
    Thing *me = tsk_me(c), *all = tsk_thing(K_NONE, 0);
    unsigned gen;
    for (int k = 0; k < 3; k++) for (Thing *t; (t = tsk_next_thing(me, (int[]){K_CHAN, K_CELL, K_COUNT}[k], &gen));) {
        tsk_lock(&all->mine);
        t->owner = all;
        t->after = all->things;
        if (t->after) t->after->before = t;
        all->things = t;
        tsk_unlock(&all->mine);
    }
}
// The end of a program.
UNUSED __attribute__((noreturn)) static void tsk_exit(O5 *c) {
    int bad = tsk_finish(c, 1);
    o5_flush(c);
    if (bad == 2) o5_say(stderr, "%s\n", c->msg);
    o5_exit(c, bad != 0);
}
// The end of a test: what it started belongs to it.
UNUSED static int tsk_test_end(O5 *c, int well) {
    int bad = tsk_finish(c, well);
    if (bad == 1 && well) { free(c->msg); c->msg = strdup("a task failed that nobody waits for"); c->msg_cap = strlen(c->msg) + 1; }
    return bad;
}
// The context of whatever runs in this thread, for C code that calls back.
UNUSED static O5 *tsk_self(void) {
    Worker *w = tsk_worker();
    return w && w->cur ? w->cur->c : tsk_host.first;
}
// One entry of the list that `tsk_go` takes.
#define TSK_SET(s, name, kind) ((i64)offsetof(s, name) << 16 | (i64)sizeof(((s *)0)->name) / 8 << 2 | (kind))

// ---- What std.tsk uses ----

// Waits until one of `n` numbers has something: a task that is over, or a
// channel with a value or closed. Gives its index, or -1 when the time is up.
// `look`: the caller may leave what it finds.
static i64 tsk_wait_any(O5 *c, const i64 *h, i64 n, i64 until, int look) {
    Thing *me = tsk_me(c);
    tsk_check(c, me);
    Wait few[8], *w = n <= 8 ? few : o5_space(0, n * sizeof *w);
    i64 hit = -1;
    int stop = 0;
    for (int late = 0;;) {
        u64 ticket = tsk_prepare(me, until == FOREVER);
        i64 i = 0;
        for (; i < n && hit < 0; i++) {
            w[i].in = 0;
            Thing *t = tsk_find(h[i], K_TASK);
            if (!t) t = tsk_find(h[i], K_CHAN);
            if (!t) { hit = i; break; }
            if (t->kind == K_TASK ? t->over : t->n) hit = i;
            else { w[i].who = me; w[i].ticket = ticket; w[i].look = look; tsk_wait_on(&t->waits, &w[i]); }
            tsk_unlock(&t->lock);
        }
        if (hit < 0 && !late && !GET(&me->stop)) {
            tsk_timer_on(me, ticket, until);
            tsk_park(me);
            tsk_timer_off(me);
        } else tsk_go_on(me, ticket);
        for (i64 k = 0; k < i; k++) if (__atomic_load_n(&w[k].in, __ATOMIC_ACQUIRE)) {
            // The place of a thing does not change, even when it is gone.
            Thing *t = &tsk_all.chunks[(unsigned)h[k] / CHUNK][(unsigned)h[k] % CHUNK];
            tsk_lock(&t->lock);
            tsk_wait_off(&t->waits, &w[k]);
            tsk_unlock(&t->lock);
        }
        if (hit >= 0 || late) break;
        if ((stop = GET(&me->stop) || GET(&me->stuck))) break;
        late = until != FOREVER && tsk_now() >= until;
    }
    if (w != few) free(w);
    if (stop) {
        // It may have been woken for a value that another one has to take now.
        Thing *t = look ? 0 : tsk_find(h[0], K_CHAN);
        if (t) { if (t->n) tsk_wake_from(t, &t->waits, 0); tsk_unlock(&t->lock); }
        tsk_check(c, me);
    }
    return hit;
}
// 0: the time was up, 1: over, 2: failed, 3: stopped, 4: someone has taken it.
UNUSED static i64 tsk_wait(O5 *c, i64 h, double seconds) {
    if (tsk_wait_any(c, &h, 1, tsk_until(seconds), 1) < 0) return 0;
    Thing *t = tsk_find(h, K_TASK);
    if (!t) return 4;
    int r = t->over;
    t->seen = 1;
    tsk_unlock(&t->lock);
    return r;
}
UNUSED static void *tsk_why(O5 *c, i64 h) {
    Thing *t = tsk_find(h, K_TASK);
    if (!t) return O5_EMPTY;
    char *m = t->msg ? strdup(t->msg) : 0;
    tsk_unlock(&t->lock);
    if (!m) return O5_EMPTY;
    const char *what = strstr(m, "runtime error: ");
    what = what ? what + 15 : m;
    void *s = o5_str(c, what, strlen(what));
    free(m);
    return s;
}
// What a task gave. It has to be over. Fails as the task did.
UNUSED static void *tsk_take(O5 *c, i64 h) {
    Thing *t = tsk_find(h, K_TASK);
    if (!t) o5_trapf(c, c->at, "another task has waited for this one already");
    int over = t->over;
    // Nobody else gets it from here on.
    PUT(&t->kind, K_NONE);
    tsk_unlock(&t->lock);
    tsk_unlink(t, t->gen);
    void *r = 0;
    if (over == D_WELL) r = tsk_unpack(c, &t->b); else tsk_fail_like(c, t);
    tsk_forget(t);
    tsk_thing_free(t);
    if (over != D_WELL) o5_raise(c);
    return r;
}
UNUSED static void tsk_stop(O5 *c, i64 h) {
    (void)c;
    Thing *t = tsk_find(h, K_TASK);
    if (!t) return;
    t->seen = 1;
    if (t->over) tsk_unlock(&t->lock); else tsk_ask_to_stop(t);
}
// The index of the first in the list that is ready, or -1.
UNUSED static i64 tsk_any(O5 *c, void *list, double seconds) {
    O5List *l = list;
    return l->n ? tsk_wait_any(c, l->d, l->n, tsk_until(seconds), 1) : -1;
}
UNUSED static void tsk_nap(O5 *c, double seconds) {
    Thing *me = tsk_me(c);
    o5_flush(c);
    tsk_check(c, me);
    for (i64 until = tsk_until(seconds > 0 ? seconds : 0); until == FOREVER || tsk_now() < until;) {
        u64 ticket = tsk_prepare(me, 0);
        if (GET(&me->stop)) tsk_go_on(me, ticket);
        else { tsk_timer_on(me, ticket, until); tsk_park(me); tsk_timer_off(me); }
        tsk_check(c, me);
    }
}
// Lets others go first.
UNUSED static void tsk_yield(O5 *c) {
    Thing *me = tsk_me(c);
    tsk_check(c, me);
    if (me->kind == K_TASK) tsk_leave(A_YIELD); else tsk_give_way();
}
// Waits for one of `n` sockets: to write if `w`. Gives 0 when the time is up, and
// -1 when the task has to stop: whoever asked gives back what it has and calls
// `tsk_check`.
UNUSED static int tsk_io_wait(O5 *c, const i64 *fd, i64 n, int w, i64 until) {
    Thing *me = tsk_me(c);
    Wait few[4], *x = n <= 4 ? few : o5_space(0, n * sizeof *x);
    u64 ticket = tsk_prepare(me, 0);
    i64 i = 0;
    for (; i < n; i++) {
        x[i] = (Wait){.who = me, .ticket = ticket};
        if (!tsk_io_on(fd[i], w, &x[i])) break;
    }
    if (i == n && !GET(&me->stop)) { tsk_timer_on(me, ticket, until); tsk_park(me); tsk_timer_off(me); }
    else tsk_go_on(me, ticket);
    for (i64 k = 0; k < i; k++) tsk_io_off(fd[k], w, &x[k]);
    if (x != few) free(x);
    if (GET(&me->stop)) return -1;
    return until == FOREVER || tsk_now() < until;
}

UNUSED static i64 tsk_chan(O5 *c, i64 room) {
    Thing *me = tsk_me(c), *t = tsk_thing(K_CHAN, me);
    if (!t || room > 1 << 28) o5_trapf(c, c->at, t ? "a channel cannot have that much room" : "too many channels");
    if (room < 1) room = 1;
    tsk_lock(&t->lock);
    t->cap = room;
    t->n = t->first = 0;
    // A large one gets its places when it needs them.
    t->ring = o5_zeros(room, sizeof *t->ring);
    t->v = 0;
    i64 h = tsk_number(t);
    tsk_unlock(&t->lock);
    return h;
}
// 1: sent, 0: there was no room in time, -1: the channel is closed.
static i64 tsk_send(O5 *c, i64 h, void *x, i64 until) {
    Thing *me = tsk_me(c);
    Blob b = {0};
    int packed = 0;
    for (int late = 0;;) {
        Thing *t = tsk_find(h, K_CHAN);
        if (!t || t->v) { if (t) tsk_unlock(&t->lock); if (packed) free(b.d); return -1; }
        if (t->n < t->cap) {
            if (!packed) {
                // Not under the lock: it may be large.
                tsk_unlock(&t->lock);
                b = tsk_pack(c, (u64[]){(u64)x}, 1);
                packed = 1;
                continue;
            }
            t->ring[(t->first + t->n++) % t->cap] = b;
            tsk_wake_from(t, &t->waits, 0);
            if (t->n < t->cap) tsk_wake_from(t, &t->rooms, 0);
            tsk_unlock(&t->lock);
            return 1;
        }
        if (late || !until) { tsk_unlock(&t->lock); if (packed) free(b.d); return 0; }
        Wait w = {.who = me, .ticket = tsk_prepare(me, until == FOREVER)};
        tsk_wait_on(&t->rooms, &w);
        tsk_unlock(&t->lock);
        if (GET(&me->stop)) tsk_go_on(me, w.ticket);
        else { tsk_timer_on(me, w.ticket, until); tsk_park(me); tsk_timer_off(me); }
        int stop = GET(&me->stop) || GET(&me->stuck);
        tsk_lock(&t->lock);
        tsk_wait_off(&t->rooms, &w);
        // The room it may have been woken for is for another one now.
        if (stop && t->n < t->cap) tsk_wake_from(t, &t->rooms, 0);
        tsk_unlock(&t->lock);
        if (stop) { if (packed) free(b.d); tsk_check(c, me); }
        late = until != FOREVER && tsk_now() >= until;
    }
}
UNUSED static i64 tsk_put(O5 *c, i64 h, void *x, double seconds) {
    i64 r = tsk_send(c, h, x, seconds == 0 ? 0 : tsk_until(seconds));
    if (r >= 0 || seconds >= 0) return r;
    if (((Thing *)c->task)->kind == K_TASK) tsk_quit(c, "the task was stopped: the channel it sends to is closed");
    o5_trapf(c, c->at, "the channel is closed, so nobody will ever get this");
}
// The next value, or null: the channel is closed and empty, or time is up.
UNUSED static void *tsk_get(O5 *c, i64 h, double seconds) {
    i64 until = seconds == 0 ? 0 : tsk_until(seconds);
    for (;;) {
        Thing *t = tsk_find(h, K_CHAN);
        if (!t) return 0;
        if (t->n) {
            Blob b = t->ring[t->first];
            t->first = (t->first + 1) % t->cap;
            t->n--;
            tsk_wake_from(t, &t->rooms, 0);
            if (t->n) tsk_wake_from(t, &t->waits, 0);
            int last = t->v && !t->n;
            unsigned gen = t->gen;
            tsk_unlock(&t->lock);
            if (last && tsk_unlink(t, gen)) tsk_chan_free(t);
            void *x = tsk_unpack(c, &b);
            if (b.n != ONE_WORD) free(b.d);
            return x;
        }
        tsk_unlock(&t->lock);
        if (!until || tsk_wait_any(c, &h, 1, until, 0) < 0) return 0;
    }
}
UNUSED static void tsk_close(O5 *c, i64 h) {
    (void)c;
    Thing *t = tsk_find(h, K_CHAN);
    if (!t) return;
    int first = !t->v, empty = !t->n;
    unsigned gen = t->gen;
    t->v = 1;
    if (first && !empty) { tsk_wake_from(t, &t->rooms, 1); tsk_wake_from(t, &t->waits, 1); empty = !t->n; }
    tsk_unlock(&t->lock);
    if (empty && tsk_unlink(t, gen)) tsk_chan_free(t);
}
// How many values are in it, or -1 when it is closed.
UNUSED static i64 tsk_size(O5 *c, i64 h) {
    (void)c;
    Thing *t = tsk_find(h, K_CHAN);
    if (!t) return -1;
    i64 n = t->v ? -1 : t->n;
    tsk_unlock(&t->lock);
    return n;
}

// A number that all tasks can change.
UNUSED static i64 tsk_count(O5 *c, i64 v) {
    Thing *t = tsk_thing(K_COUNT, tsk_me(c));
    if (!t) o5_trapf(c, c->at, "too many counters");
    t->v = v;
    return tsk_number(t);
}
// Adds to it, or sets it. Gives the new and the old value.
UNUSED static i64 tsk_add(O5 *c, i64 h, i64 v, i64 set) {
    Thing *t = tsk_find(h, K_COUNT);
    if (!t) o5_trapf(c, c->at, "the task that made this counter has ended");
    i64 old = t->v;
    t->v = set ? v : (i64)((u64)old + (u64)v);
    i64 r = set ? old : t->v;
    tsk_unlock(&t->lock);
    return r;
}

// A value that tasks take turns with.
UNUSED static i64 tsk_cell(O5 *c, void *x) {
    Thing *t = tsk_thing(K_CELL, tsk_me(c));
    if (!t) o5_trapf(c, c->at, "too many cells");
    t->b = tsk_pack(c, (u64[]){(u64)x}, 1);
    t->holder = 0;
    return tsk_number(t);
}
// A copy of what is in the cell. Nobody else gets one until `tsk_cell_put`.
UNUSED static void *tsk_cell_get(O5 *c, i64 h) {
    Thing *me = tsk_me(c);
    tsk_check(c, me);
    for (;;) {
        Thing *t = tsk_find(h, K_CELL);
        if (t && t->over) { tsk_unlock(&t->lock); t = 0; }
        if (!t) o5_trapf(c, c->at, "the task that made this cell has ended");
        if (t->holder == me) { tsk_unlock(&t->lock); o5_trapf(c, c->at, "this cell is used inside of its own `with`"); }
        if (!t->holder) {
            t->holder = me;
            tsk_unlock(&t->lock);
            t->held = me->held;
            me->held = t;
            return tsk_unpack(c, &t->b);
        }
        Wait w = {.who = me, .ticket = tsk_prepare(me, 1)};
        tsk_wait_on(&t->waits, &w);
        tsk_unlock(&t->lock);
        if (GET(&me->stop)) tsk_go_on(me, w.ticket); else tsk_park(me);
        int stop = GET(&me->stop) || GET(&me->stuck);
        tsk_lock(&t->lock);
        tsk_wait_off(&t->waits, &w);
        // The turn it may have been woken for is for another one now.
        if (stop && !t->holder) tsk_wake_from(t, &t->waits, 0);
        tsk_unlock(&t->lock);
        if (stop) tsk_check(c, me);
    }
}
// Lets others have it, with what was in it before.
static void tsk_cell_drop(Thing *t) {
    Thing **p = &t->holder->held;
    while (*p != t) p = &(*p)->held;
    *p = t->held;
    t->held = 0;
    tsk_lock(&t->lock);
    t->holder = 0;
    int over = t->over;
    if (!over) tsk_wake_from(t, &t->waits, 0);
    tsk_unlock(&t->lock);
    if (over) tsk_cell_free(t);
}
UNUSED static void tsk_cell_put(O5 *c, i64 h, void *x) {
    Thing *t = tsk_find(h, K_CELL);
    if (!t) return;
    int mine = t->holder == c->task;
    tsk_unlock(&t->lock);
    if (!mine) return;
    // Null leaves the old value.
    if (x) {
        Blob b = tsk_pack(c, (u64[]){(u64)x}, 1);
        tsk_blob_free(&t->b);
        t->b = b;
    }
    tsk_cell_drop(t);
}

// ---- Shared for good ----

// A copy that stays where it is until the program ends, and that every task can
// use without another copy. With `guard` a program that changes it fails.
static void *tsk_freeze(O5 *c, void *x, int guard) {
    if (!x || (u64)x - c->base >= c->end - c->base) return x;
    u64 root = (u64)x;
    Blob b = tsk_pack(c, &root, 1);
    if (b.n == ONE_WORD) {
        u64 *p = o5_space(0, 16);
        p[0] = MKHDR(T_RAW, 8);
        p[1] = b.root;
        return p + 1;
    }
    u8 *at;
#ifdef _WIN32
    at = VirtualAlloc(0, b.n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    at = mmap(0, b.n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (at == MAP_FAILED) at = 0;
#endif
    if (!at) { free(b.d); o5_trapf(c, 0, "out of memory"); }
    memcpy(at, b.d, b.n);
    free(b.d);
    o5_settle(c->types, at, b.n, (u64)at);
    // Looking something up in a map must not write to it.
    for (u64 i = 0; i < b.n; i += HDR_SIZE(*(u64 *)(at + i)) + 8) if (HDR_TYPE(*(u64 *)(at + i)) == T_MAP) ((O5Map *)(at + i + 8))->kind |= KEEP_STILL;
    o5_frozen_add((u64)at, b.n);
    if (guard) {
#ifdef _WIN32
        DWORD old;
        VirtualProtect(at, b.n, PAGE_READONLY, &old);
#else
        mprotect(at, b.n, PROT_READ);
#endif
    }
    return (void *)o5_inside(b.root, (u64)at);
}
UNUSED static void *tsk_share(O5 *c, void *x) { tsk_me(c); return tsk_freeze(c, x, 1); }
UNUSED static i64 tsk_threads(O5 *c) { (void)c; return tsk.base ? tsk.base : tsk_cores(); }
#endif
