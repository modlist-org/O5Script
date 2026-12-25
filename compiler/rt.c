// O5Script runtime. The compiler pastes this file in front of every program it
// emits, so all of it can be inlined.
//
// Memory: one bump-allocated heap. A reference points just past an 8-byte
// header holding the type id (bits 48-62) and the payload size (bits 0-47).
// Nothing is freed while a region runs. When a `mem` block ends, whatever is
// still reachable from outside moves down to where the block started and the
// rest is gone. There is no collector and no stack scan: the compiler knows
// every local a block can assign, and stores into older objects are logged.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <io.h>
#include <fcntl.h>
#else
#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

typedef int64_t i64;
typedef uint64_t u64;
typedef uint8_t u8;
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define COLD __attribute__((noinline, cold))
#define INL static inline __attribute__((always_inline))
#define UNUSED __attribute__((unused))

typedef struct { u64 stride, refs; } O5Type;
enum { T_RAW, T_STR, T_REFS, T_LIST, T_MAP, T_ENT, T_ENT_K, T_ENT_V, T_ENT_KV, T_USER };
#define O5_BASE_TYPES {1, 0}, {1, 0}, {1, 1}, {3, 1}, {8, 3}, {3, 0}, {3, 2}, {3, 4}, {3, 6}

typedef struct { u64 mark, log; } O5Region;
typedef struct O5 {
    // JIT code reads the fields up to `fp` by offset.
    u64 top, lim, mark;
    i64 fuel;
    u64 stack_lim, sp;
    i64 ret;
    double ret_num;
    // The frame that called the runtime last.
    u64 fp;
    u64 base, end;
    const O5Type *types;
    void ***log;
    u64 log_n, log_cap;
    O5Region *regs;
    u64 reg_n, reg_cap;
    // `pos` is file << 32 | line << 10 | column, or 0.
    // Where a failing run continues; null means report and exit.
    jmp_buf *trap;
    void (*unwind)(struct O5 *);
    char *msg;
    u64 msg_cap;
    i64 pos;
    const char *const *files;
    u8 *out;
    u64 out_n, out_cap;
    // Keeps what is printed instead, up to so many bytes.
    u64 capture;
    int argc;
    char **argv;
    // Objects are being moved: a failure now leaves the heap in pieces.
    int moving;
    // Why the last function that can fail did so, the exit code of the last
    // shell command, and who sent the last packet.
    char why[256];
    i64 code;
    u64 from[16];
    // Tasks, see tsk.c: the context of the main program, which keeps what is
    // printed, the task that runs in this one, and what it gives.
    struct O5 *root;
    void *task, *result;
} O5;

typedef struct { i64 n; u8 b[]; } O5Str;
typedef struct { void *d; i64 n, cap; } O5List;
typedef struct { u64 h, k, v; } O5Ent;
// `m.get(k)` is often followed by `m[k] = v`: `last` is where key `last_k` was.
typedef struct { O5Ent *ent; uint32_t *idx; i64 n, used, mask, kind; u64 last_k; i64 last; } O5Map;
#define O5_MAP_KIND offsetof(O5Map, kind)
// Elements sit behind their own struct types so that the C compiler can tell
// them from list headers and keep lengths in registers.
typedef struct { i64 v; } EInt;
typedef struct { double v; } ENum;
typedef struct { void *v; } ERef;
typedef struct { u8 v; } EU8;

// The first word of a sum value: which variant it is.
typedef struct { i64 tag; } O5Tag;

#define HDR(p) (((u64 *)(p))[-1])
#define MKHDR(t, n) (((u64)(t) << 48) | (u64)(n))
#define HDR_SIZE(h) ((h) & 0xFFFFFFFFFFFFull)
#define HDR_TYPE(h) ((h) >> 48 & 0x7FFF)
#define ROUND8(n) (((u64)(n) + 7) & ~7ull)

static O5 g_o5;
#define C (&g_o5)

static void o5_flush(O5 *c);

// ---- Failures ----

// Small things of the runtime itself are not on the heap of the program.
// Without room for them nothing can go on.
COLD static void *o5_no_room(void) { fprintf(stderr, "out of memory: the system gives no more\n"); exit(1); }
UNUSED static void *o5_space(void *p, u64 n) { p = realloc(p, n ? n : 1); return p ? p : o5_no_room(); }
UNUSED static void *o5_zeros(u64 n, u64 size) { void *p = calloc(n, size); return p ? p : o5_no_room(); }

COLD UNUSED __attribute__((noreturn)) static void o5_raise(O5 *c) {
    if (c->unwind) c->unwind(c);
    if (c->trap) longjmp(*c->trap, 1);
    o5_flush(c);
    fprintf(stderr, "%s\n", c->msg);
    exit(1);
}

COLD __attribute__((noreturn, format(printf, 3, 4))) static void o5_trapf(O5 *c, i64 pos, const char *fmt, ...) {
    va_list ap;
    char buf[1024];
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (!c->msg) { c->msg_cap = 4096; c->msg = o5_space(0, c->msg_cap); }
    c->pos = pos;
    if (pos && c->files) snprintf(c->msg, c->msg_cap, "%s:%d:%d: runtime error: %s", c->files[pos >> 32], (int)(pos >> 10 & 0x3FFFFF), (int)(pos & 1023), buf);
    else snprintf(c->msg, c->msg_cap, "runtime error: %s", buf);
    o5_raise(c);
}

COLD UNUSED __attribute__((noreturn)) static void o5_oob(O5 *c, i64 pos, i64 i, i64 n) {
    o5_trapf(c, pos, "index %lld is out of range for length %lld", (long long)i, (long long)n);
}
COLD UNUSED __attribute__((noreturn)) static void o5_ovf(O5 *c, i64 pos) { o5_trapf(c, pos, "integer overflow"); }
COLD UNUSED __attribute__((noreturn)) static void o5_div0(O5 *c, i64 pos) { o5_trapf(c, pos, "integer division by zero"); }
COLD UNUSED __attribute__((noreturn)) static void o5_null(O5 *c, i64 pos) { o5_trapf(c, pos, "unwrapped a nul value"); }
COLD UNUSED __attribute__((noreturn)) static void o5_badint(O5 *c, i64 pos, double v) {
    // The sign of "not a number" is up to the processor.
    if (v != v) o5_trapf(c, pos, "nan does not fit in an int");
    o5_trapf(c, pos, "%g does not fit in an int", v);
}

// Ends the program with a message of its own: no "runtime error" prefix.
COLD UNUSED __attribute__((noreturn)) static void o5_fail(O5 *c, void *msg) {
    O5Str *s = msg;
    if ((u64)s->n + 1 > c->msg_cap) { c->msg_cap = s->n + 4096; c->msg = o5_space(c->msg, c->msg_cap); }
    memcpy(c->msg, s->b, s->n);
    c->msg[s->n] = 0;
    c->pos = 0;
    o5_raise(c);
}
COLD UNUSED __attribute__((noreturn)) static void o5_panic(O5 *c, i64 pos, void *msg) {
    O5Str *s = msg;
    o5_trapf(c, pos, "%.*s", (int)(s->n > 1000 ? 1000 : s->n), (const char *)s->b);
}

// ---- Heap ----

static int o5_heap_open(O5 *c, u64 size) {
    size = (size + 0xFFFF) & ~0xFFFFull;
#ifdef _WIN32
    void *p = VirtualAlloc(0, size, MEM_RESERVE, PAGE_READWRITE);
    if (!p) return 0;
    c->base = c->top = c->lim = (u64)p;
#else
    void *p = MAP_FAILED;
    for (; size >= 1 << 16; size >>= 1) {
        p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p != MAP_FAILED) break;
    }
    if (p == MAP_FAILED) return 0;
    c->base = c->top = (u64)p;
    c->lim = c->base + size;
#endif
    c->end = c->base + size;
    return 1;
}

UNUSED static void o5_heap_close(O5 *c) {
    if (c->base) {
#ifdef _WIN32
        VirtualFree((void *)c->base, 0, MEM_RELEASE);
#else
        munmap((void *)c->base, c->end - c->base);
#endif
    }
    free(c->log); free(c->regs); free(c->msg); free(c->out);
}

COLD static void o5_more(O5 *c, u64 size) {
    u64 need = c->top + size;
    if (need <= c->end && need >= c->top && c->lim < c->end) {
        u64 to = (need + 0xFFFFF) & ~0xFFFFFull;
        if (to > c->end) to = c->end;
#ifdef _WIN32
        if (VirtualAlloc((void *)c->lim, to - c->lim, MEM_COMMIT, PAGE_READWRITE))
#endif
        { c->lim = to; return; }
    }
    o5_trapf(c, 0, "out of memory: more than %llu MB are in use (a mem { } block frees what it allocated)",
             (unsigned long long)((c->end - c->base) >> 20));
}

// `n` is the payload size, a multiple of 8 and not 0. Contents are undefined.
INL void *o5_alloc(O5 *c, u64 type, u64 n) {
    u64 at = c->top;
    if (UNLIKELY(n + 8 > c->lim - at)) o5_more(c, n + 8);
    c->top = at + n + 8;
    *(u64 *)at = MKHDR(type, n);
    return (void *)(at + 8);
}

COLD static void o5_note_grow(O5 *c) {
    // Drop duplicates first: a loop often stores to the same few slots.
    u64 from = c->reg_n ? c->regs[c->reg_n - 1].log : 0, n = from;
    for (u64 i = from; i < c->log_n; i++) {
        if (i + 1 < c->log_n && c->log[i] == c->log[i + 1]) continue;
        c->log[n++] = c->log[i];
    }
    c->log_n = n;
    if (n * 2 >= c->log_cap) {
        c->log_cap = c->log_cap ? c->log_cap * 2 : 64;
        c->log = o5_space(c->log, c->log_cap * sizeof *c->log);
    }
}
static __attribute__((noinline)) void o5_note(O5 *c, void **slot) {
    // Every region needs an entry of its own for a slot.
    if (c->reg_n && c->log_n > c->regs[c->reg_n - 1].log && c->log[c->log_n - 1] == slot) return;
    if (c->log_n == c->log_cap) o5_note_grow(c);
    c->log[c->log_n++] = slot;
}

// Every store of a reference into an object.
INL void o5_set(O5 *c, void **slot, void *v) {
    *slot = v;
#ifndef O5_NO_REGIONS
    if (UNLIKELY((u64)slot < c->mark)) o5_note(c, slot);
#endif
}
// The same for a global, wherever the linker put it.
INL void o5_set_sta(O5 *c, void **slot, void *v) {
    *slot = v;
#ifndef O5_NO_REGIONS
    if (UNLIKELY(c->mark)) o5_note(c, slot);
#endif
}

UNUSED static void o5_mem_begin(O5 *c) {
    if (c->reg_n == c->reg_cap) {
        c->reg_cap = c->reg_cap ? c->reg_cap * 2 : 16;
        c->regs = o5_space(c->regs, c->reg_cap * sizeof *c->regs);
    }
    c->regs[c->reg_n++] = (O5Region){c->mark, c->log_n};
    c->mark = c->top;
}

#define FORWARDED (1ull << 63)

typedef struct { O5 *c; u64 mark, top, to; } O5Move;

// Copies the object above the region once and returns where it will end up.
static void *o5_forward(O5Move *m, void *p) {
    if ((u64)p - m->mark >= m->top - m->mark) return p;
    u64 h = HDR(p);
    if (h & FORWARDED) return (void *)(h & ~FORWARDED);
    u64 n = HDR_SIZE(h) + 8;
    if (UNLIKELY(n > m->c->lim - m->to)) { m->c->top = m->to; o5_more(m->c, n); }
    memcpy((void *)m->to, (u64 *)p - 1, n);
    void *at = (void *)(m->to - m->top + m->mark + 8);
    m->to += n;
    HDR(p) = FORWARDED | (u64)at;
    return at;
}

// Ends the innermost region. `roots` are the outer locals it may have set.
static void o5_mem_end(O5 *c, void **roots, i64 n) {
    O5Region r = c->regs[--c->reg_n];
    O5Move m = {c, c->mark, c->top, c->top};
    c->moving = 1;
    for (i64 i = 0; i < n; i++) roots[i] = o5_forward(&m, roots[i]);
    // A slot can be in the log more than once. So its new address first stays in
    // the space above `top`, which `o5_forward` leaves alone.
    u64 kept = r.log, by = m.top - m.mark;
    // Where the outermost of the regions around this one starts.
    u64 first = c->reg_n > 1 ? c->regs[1].mark : r.mark;
    for (u64 i = r.log; i < c->log_n; i++) {
        void **slot = c->log[i];
        if ((u64)*slot - m.mark < by) *slot = (u8 *)o5_forward(&m, *slot) + by;
    }
    for (u64 i = r.log; i < c->log_n; i++) {
        void **slot = c->log[i];
        if ((u64)*slot - m.top < m.to - m.top) *slot = (u8 *)*slot - by;
        // The region around this one still has to know about slots older than
        // itself, and pass that on: the value may belong further out.
        if (r.mark && (u64)*slot >= first && ((u64)slot < r.mark || (u64)slot >= c->end)) c->log[kept++] = slot;
    }
    c->log_n = kept;
    for (u64 at = m.top; at < m.to;) {
        u64 h = *(u64 *)at, size = HDR_SIZE(h);
        O5Type t = c->types[HDR_TYPE(h)];
        if (t.refs) {
            void **w = (void **)(at + 8);
            for (u64 i = 0; i < size / 8; i += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    u64 k = i + __builtin_ctzll(bits);
                    if (k < size / 8) w[k] = o5_forward(&m, w[k]);
                }
        }
        at += size + 8;
    }
    u64 live = m.to - m.top;
    if (live) memmove((void *)m.mark, (void *)m.top, live);
    c->top = m.mark + live;
    c->mark = r.mark;
    c->moving = 0;
}

typedef struct { void *p; u64 h; } O5Seen;
// `away`: copies of objects that all tasks share, by a hash of their address.
typedef struct { O5Seen *v; u64 n, cap, from; void **away; u64 away_n, away_cap; } O5Copy;

// Values that tsk.c made for all tasks: where they are, newest first.
typedef struct O5Frozen { u64 at, n; struct O5Frozen *next; } O5Frozen;
static O5Frozen *o5_frozen;
UNUSED static void o5_frozen_add(u64 at, u64 n) {
    O5Frozen *f = o5_space(0, sizeof *f);
    *f = (O5Frozen){at, n, __atomic_load_n(&o5_frozen, __ATOMIC_ACQUIRE)};
    while (!__atomic_compare_exchange_n(&o5_frozen, &f->next, f, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
}
static int o5_is_frozen(u64 p) {
    for (O5Frozen *f = __atomic_load_n(&o5_frozen, __ATOMIC_ACQUIRE); f; f = f->next) if (p - f->at < f->n) return 1;
    return 0;
}
// In the kind of a map: looking something up leaves no note in it.
#define KEEP_STILL 4
// Where the copy of a shared object is noted: nothing may be written to it.
static void **o5_far(O5Copy *s, void *p) {
    if (s->away_n * 2 >= s->away_cap) {
        void **old = s->away;
        u64 n = s->away_cap;
        s->away_cap = n ? n * 2 : 64;
        s->away = o5_zeros(s->away_cap, 16);
        s->away_n = 0;
        for (u64 i = 0; i < n; i++) if (old[i * 2]) *o5_far(s, old[i * 2]) = old[i * 2 + 1];
        free(old);
    }
    u64 i = ((u64)p >> 3) * 0x9E3779B97F4A7C15ull >> 32;
    for (;; i++) {
        void **e = &s->away[(i & s->away_cap - 1) * 2];
        if (!*e) { *e = p; s->away_n++; }
        if (*e == p) return e + 1;
    }
}

static void *o5_copy_one(O5 *c, O5Copy *s, void *p) {
    if (!p || ((u64)p > s->from && (u64)p < c->top)) return p;
    int away = (u64)p - c->base >= c->end - c->base;
    // Constants of the program never change.
    if (away && !(o5_frozen && o5_is_frozen((u64)p))) return p;
    u64 h = HDR(p);
    if (h & FORWARDED) return (void *)(h & ~FORWARDED);
    if (HDR_TYPE(h) == T_STR) return p;
    void **note = away ? o5_far(s, p) : 0;
    if (note && *note) return *note;
    void *q = o5_alloc(c, HDR_TYPE(h), HDR_SIZE(h));
    memcpy(q, p, HDR_SIZE(h));
    if (away) {
        *note = q;
        if (HDR_TYPE(h) == T_MAP) *(i64 *)((u8 *)q + O5_MAP_KIND) &= ~KEEP_STILL;
        return q;
    }
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 32; s->v = o5_space(s->v, s->cap * sizeof *s->v); }
    s->v[s->n++] = (O5Seen){p, h};
    HDR(p) = FORWARDED | (u64)q;
    return q;
}

// `|x|`: a copy of everything reachable, with sharing and cycles intact.
// Strings never change, so they are shared.
UNUSED static void *o5_copy(O5 *c, void *root) {
    O5Copy s = {.from = c->top};
    c->moving = 1;
    void *result = o5_copy_one(c, &s, root);
    for (u64 at = s.from; at < c->top; at += HDR_SIZE(*(u64 *)at) + 8) {
        u64 words = HDR_SIZE(*(u64 *)at) / 8;
        O5Type t = c->types[HDR_TYPE(*(u64 *)at)];
        void **w = (void **)(at + 8);
        if (t.refs)
            for (u64 i = 0; i < words; i += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    u64 k = i + __builtin_ctzll(bits);
                    if (k < words) w[k] = o5_copy_one(c, &s, w[k]);
                }
    }
    for (u64 i = 0; i < s.n; i++) HDR(s.v[i].p) = s.v[i].h;
    c->moving = 0;
    free(s.v);
    free(s.away);
    return result;
}

// ---- Integers and numbers ----

#define O5_ARITH(name, builtin) \
    INL i64 name(O5 *c, i64 pos, i64 a, i64 b) { i64 r; if (UNLIKELY(builtin(a, b, &r))) o5_ovf(c, pos); return r; }
O5_ARITH(o5_add, __builtin_add_overflow)
O5_ARITH(o5_sub, __builtin_sub_overflow)
O5_ARITH(o5_mul, __builtin_mul_overflow)
INL i64 o5_div(O5 *c, i64 pos, i64 a, i64 b) {
    if (UNLIKELY(b == 0)) o5_div0(c, pos);
    if (UNLIKELY(b == -1)) return o5_sub(c, pos, 0, a);
    return a / b;
}
INL i64 o5_rem(O5 *c, i64 pos, i64 a, i64 b) {
    if (UNLIKELY(b == 0)) o5_div0(c, pos);
    return b == -1 ? 0 : a % b;
}
INL i64 o5_shl(i64 a, i64 b) { return (u64)b < 64 ? (i64)((u64)a << b) : 0; }
INL i64 o5_shr(i64 a, i64 b) { return (u64)b < 64 ? a >> b : a >> 63; }
// How many values `a..b by k` has.
UNUSED static i64 o5_steps(O5 *c, i64 pos, i64 a, i64 b, i64 k, i64 incl) {
    if (UNLIKELY(!k)) o5_trapf(c, pos, "a step of 0 never ends");
    if (k > 0 ? a > b : a < b) return 0;
    u64 span = k > 0 ? (u64)b - (u64)a : (u64)a - (u64)b, step = k > 0 ? (u64)k : -(u64)k;
    return incl ? span / step + 1 : (span + step - 1) / step;
}
INL i64 o5_n2i(O5 *c, i64 pos, double v) {
    if (UNLIKELY(!(v > -9223372036854777856.0 && v < 9223372036854775808.0))) o5_badint(c, pos, v);
    return (i64)v;
}
INL u64 o5_bits(double v) { u64 u; memcpy(&u, &v, 8); return u; }
INL double o5_unbits(u64 u) { double v; memcpy(&v, &u, 8); return v; }

// An optional number, bool or enum that is there. Null is the one that is not.
UNUSED static void *o5_box(O5 *c, u64 v) { u64 *p = o5_alloc(c, T_RAW, 8); *p = v; return p; }
UNUSED INL void *o5_some(O5 *c, i64 pos, void *p) { if (UNLIKELY(!p)) o5_null(c, pos); return p; }
UNUSED INL i64 o5_check(O5 *c, i64 pos, i64 i, i64 n) { if (UNLIKELY((u64)i >= (u64)n)) o5_oob(c, pos, i, n); return i; }

// ---- Strings ----

#define STR_SIZE(n) ROUND8(8 + (n) + 1)
static struct { u64 h; i64 n; u8 b[8]; } o5_empty_lit = {MKHDR(T_STR, 16), 0, {0}};
#define O5_EMPTY ((void *)&o5_empty_lit.n)

INL O5Str *o5_str_new(O5 *c, i64 n) {
    u64 size = STR_SIZE(n);
    O5Str *s = o5_alloc(c, T_STR, size);
    ((u64 *)s)[size / 8 - 1] = 0;
    s->n = n;
    return s;
}
static void *o5_str(O5 *c, const void *p, i64 n) {
    if (!n) return O5_EMPTY;
    O5Str *s = o5_str_new(c, n);
    memcpy(s->b, p, n);
    return s;
}
INL int o5_str_eq(void *a, void *b) {
    O5Str *x = a, *y = b;
    if (x == y) return 1;
    if (x->n != y->n) return 0;
    if (x->n > 64) return !memcmp(x->b, y->b, x->n);
    // Texts are padded with zeros to whole words.
    const u64 *p = (const u64 *)x->b, *q = (const u64 *)y->b;
    for (i64 n = x->n; n > 0; n -= 8) if (*p++ != *q++) return 0;
    return 1;
}
UNUSED static i64 o5_str_cmp(void *a, void *b) {
    O5Str *x = a, *y = b;
    int r = memcmp(x->b, y->b, x->n < y->n ? x->n : y->n);
    return r ? r : (x->n > y->n) - (x->n < y->n);
}
UNUSED static void *o5_str_slice(O5 *c, i64 pos, void *p, i64 a, i64 b) {
    O5Str *s = p;
    if (UNLIKELY((u64)b > (u64)s->n)) o5_oob(c, pos, b, s->n);
    if (UNLIKELY((u64)a > (u64)b)) o5_oob(c, pos, a, b);
    return a == 0 && b == s->n ? p : o5_str(c, s->b + a, b - a);
}

UNUSED INL i64 o5_byte(O5 *c, i64 pos, void *p, i64 i) {
    O5Str *s = p;
    if (UNLIKELY((u64)i >= (u64)s->n)) o5_oob(c, pos, i, s->n);
    return s->b[i];
}
UNUSED static void *o5_cat(O5 *c, void *a, void *b) {
    O5Str *x = a, *y = b;
    if (!x->n) return b;
    if (!y->n) return a;
    O5Str *s = o5_str_new(c, x->n + y->n);
    memcpy(s->b, x->b, x->n);
    memcpy(s->b + x->n, y->b, y->n);
    return s;
}

// The offset of `part` at or after `from`, or -1.
UNUSED static i64 o5_find(O5 *c, void *p, void *part, i64 from) {
    (void)c;
    O5Str *s = p, *q = part;
    if (from < 0 || from > s->n) return -1;
    if (!q->n) return from;
    const u8 *at = s->b + from, *end = s->b + s->n - q->n + 1;
    while (at < end && (at = memchr(at, q->b[0], end - at))) {
        if (!memcmp(at, q->b, q->n)) return at - s->b;
        at++;
    }
    return -1;
}

// Text is formatted straight onto the top of the heap. Every part must be
// evaluated before the first o5_f* call.
typedef struct { u8 *b; u64 n; } O5Buf;
INL u8 *o5_room(O5 *c, O5Buf *f, u64 more) {
    // Leaves space for the closing NUL and padding.
    if (UNLIKELY((u64)f->b + f->n + more + 16 > c->lim)) o5_more(c, f->n + more + 48);
    return f->b + f->n;
}
INL O5Buf o5_fbegin(O5 *c) { return (O5Buf){(u8 *)c->top + 16, 0}; }
INL void *o5_fend(O5 *c, O5Buf *f) {
    o5_room(c, f, 0);
    u64 size = STR_SIZE(f->n);
    memset(f->b + f->n, 0, size - 8 - f->n);
    ((u64 *)c->top)[0] = MKHDR(T_STR, size);
    ((u64 *)c->top)[1] = f->n;
    c->top += size + 8;
    return f->b - 8;
}
INL void o5_ftext(O5 *c, O5Buf *f, const void *p, u64 n) {
    memcpy(o5_room(c, f, n), p, n);
    f->n += n;
}
INL void o5_fs(O5 *c, O5Buf *f, void *p) { O5Str *s = p; o5_ftext(c, f, s->b, s->n); }
static const char o5_pairs[201] =
    "0001020304050607080910111213141516171819202122232425262728293031323334353637383940414243444546474849"
    "5051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";
static int o5_digits(char *end, u64 v) {
    char *p = end;
    while (v >= 100) { p -= 2; memcpy(p, o5_pairs + v % 100 * 2, 2); v /= 100; }
    if (v >= 10) { p -= 2; memcpy(p, o5_pairs + v * 2, 2); } else *--p = '0' + v;
    return end - p;
}
static void o5_fi(O5 *c, O5Buf *f, i64 v) {
    char buf[24];
    int n = o5_digits(buf + 24, v < 0 ? -(u64)v : (u64)v);
    if (v < 0) buf[24 - ++n] = '-';
    memcpy(o5_room(c, f, 24), buf + 24 - n, n);
    f->n += n;
}
// The shortest decimal that reads back as `v`.
static int o5_num_text(char *out, double v) {
    if (v != v) return sprintf(out, "NaN");
    if (isinf(v)) return sprintf(out, v > 0 ? "Infinity" : "-Infinity");
    double m = fabs(v);
    if (m < 1e15) {
        char buf[48], *p = buf + 48;
        double scale = 1;
        for (int places = 0; places < 7; places++, scale *= 10) {
            double s = nearbyint(m * scale);
            if (s >= 1e15) break;
            if (s / scale != m) continue;
            u64 n = (u64)s, whole = n / (u64)scale;
            if (places) {
                u64 frac = n % (u64)scale;
                for (int i = 0; i < places; i++) { *--p = '0' + frac % 10; frac /= 10; }
                *--p = '.';
            }
            p -= o5_digits(p, whole);
            if (v < 0) *--p = '-';
            memcpy(out, p, buf + 48 - p);
            return buf + 48 - p;
        }
    }
    int n = 0;
    for (int digits = 15; digits <= 17; digits++) {
        n = sprintf(out, "%.*g", digits, v);
        if (strtod(out, 0) == v) break;
    }
    return n;
}
static void o5_fn(O5 *c, O5Buf *f, double v) { f->n += o5_num_text((char *)o5_room(c, f, 40), v); }
UNUSED static void o5_pad(O5 *c, O5Buf *f, u64 from, i64 width, int left, int zero) {
    // Width counts characters, not bytes.
    i64 have = 0;
    for (u64 i = from; i < f->n; i++) have += (f->b[i] & 0xC0) != 0x80;
    if (have >= width) return;
    u64 more = width - have;
    o5_room(c, f, more);
    // No zeros in front of `NaN` and `Infinity`.
    u64 first = from + (f->n > from && f->b[from] == '-');
    if (zero && f->n > first && (f->b[first] == 'N' || f->b[first] == 'I')) zero = 0;
    if (left) memset(f->b + f->n, ' ', more);
    else {
        if (zero && f->n > from && f->b[from] == '-') from++;
        memmove(f->b + from + more, f->b + from, f->n - from);
        memset(f->b + from, zero ? '0' : ' ', more);
    }
    f->n += more;
}
UNUSED static void o5_fixed(O5 *c, O5Buf *f, double v, i64 prec) {
    if (v - v != 0) { o5_fn(c, f, v); return; }
    char *p = (char *)o5_room(c, f, 340 + prec);
    int n = snprintf(p, 340 + prec, "%.*f", (int)prec, v);
    // "-0.00" helps nobody.
    if (p[0] == '-' && strspn(p + 1, "0.") == (size_t)n - 1) memmove(p, p + 1, n--);
    f->n += n;
}
UNUSED static void o5_hex(O5 *c, O5Buf *f, i64 v) { f->n += sprintf((char *)o5_room(c, f, 20), "%llx", (unsigned long long)v); }

// Null unless the whole text is a number.
UNUSED static void *o5_parse_num(O5 *c, void *p) {
    O5Str *s = p;
    char *end;
    if (!s->n || s->b[0] <= ' ') return 0;
    double v = strtod((char *)s->b, &end);
    if (end != (char *)s->b + s->n) return 0;
    return o5_box(c, o5_bits(v));
}

// ---- Lists ----

UNUSED static void *o5_list(O5 *c, u64 type, i64 elem, i64 n, i64 cap) {
    O5List *l = o5_alloc(c, T_LIST, sizeof *l);
    l->n = n;
    l->cap = cap;
    l->d = 0;
    if (cap) l->d = o5_alloc(c, type, ROUND8(cap * elem));
    return l;
}
static __attribute__((noinline)) void o5_grow(O5 *c, O5List *l, u64 type, i64 elem, i64 want) {
    i64 cap = l->cap * 2 < 4 ? 4 : l->cap * 2;
    if (elem == 1 && cap < 32) cap = 32;
    if (cap < want) cap = want;
    u64 old = l->d ? HDR_SIZE(HDR(l->d)) : 0, size = ROUND8((u64)cap * elem);
    if (l->d && (u64)l->d + old == c->top && (u64)l->d >= c->mark && size - old <= c->lim - c->top) {
        // The buffer is the newest object, and as old as this region: let it
        // grow in place. In an older one the new part would end with the region.
        c->top += size - old;
        HDR(l->d) = MKHDR(type, size);
    } else {
        void *d = o5_alloc(c, type, size);
        if (l->n) memcpy(d, l->d, l->n * elem);
        o5_set(c, &l->d, d);
    }
    // Slots past the length are still visited when a region ends.
    if (type == T_REFS) memset((u8 *)l->d + l->n * elem, 0, size - l->n * elem);
    l->cap = cap;
}
// One set of element functions per kind of element: i64, double, reference
// and byte. A list never shrinks its buffer.
#define O5_ELEM(x, T, V, type, store) \
    UNUSED INL V o5_get##x(O5 *c, i64 pos, void *p, i64 i) { \
        O5List *l = p; \
        if (UNLIKELY((u64)i >= (u64)l->n)) o5_oob(c, pos, i, l->n); \
        return ((T *)l->d)[i].v; \
    } \
    UNUSED INL void o5_put##x(O5 *c, i64 pos, void *p, i64 i, V v) { \
        O5List *l = p; \
        if (UNLIKELY((u64)i >= (u64)l->n)) o5_oob(c, pos, i, l->n); \
        store(((T *)l->d)[i].v, v); \
    } \
    UNUSED INL void o5_push##x(O5 *c, void *p, V v) { \
        O5List *l = p; \
        i64 n = l->n; \
        if (UNLIKELY(n == l->cap)) o5_grow(c, l, type, sizeof(T), 0); \
        store(((T *)l->d)[n].v, v); \
        l->n = n + 1; \
    } \
    UNUSED INL V o5_pop##x(O5 *c, i64 pos, void *p) { \
        O5List *l = p; \
        i64 n = l->n - 1; \
        if (UNLIKELY(n < 0)) o5_trapf(c, pos, "pop from an empty list"); \
        l->n = n; \
        return ((T *)l->d)[n].v; \
    } \
    UNUSED static void o5_resize##x(O5 *c, i64 pos, void *p, i64 n, V v) { \
        O5List *l = p; \
        if (UNLIKELY(n < 0)) o5_trapf(c, pos, "a list cannot have %lld elements", (long long)n); \
        if (n > l->cap) o5_grow(c, l, type, sizeof(T), n); \
        for (i64 i = l->n; i < n; i++) store(((T *)l->d)[i].v, v); \
        l->n = n; \
    }
#define STORE_RAW(slot, v) (slot) = (v)
#define STORE_REF(slot, v) o5_set(c, &(slot), v)
O5_ELEM(i, EInt, i64, T_RAW, STORE_RAW)
O5_ELEM(n, ENum, double, T_RAW, STORE_RAW)
O5_ELEM(r, ERef, void *, T_REFS, STORE_REF)
O5_ELEM(b, EU8, i64, T_RAW, STORE_RAW)
// Appends `n` elements starting at `src`, which may be the list's own.
UNUSED static void o5_append(O5 *c, void *p, u64 type, i64 elem, const void *src, i64 n) {
    O5List *l = p;
    int own = src == l->d;
    if (l->n + n > l->cap) o5_grow(c, l, type, elem, l->n + n);
    if (n) memmove((u8 *)l->d + l->n * elem, own ? l->d : src, n * elem);
    if (type == T_REFS && c->mark && (u64)l->d < c->mark)
        for (i64 i = 0; i < n; i++) o5_note(c, (void **)l->d + l->n + i);
    l->n += n;
}
UNUSED static void *o5_list_slice(O5 *c, i64 pos, void *p, u64 type, i64 elem, i64 a, i64 b) {
    O5List *l = p;
    if (UNLIKELY((u64)b > (u64)l->n)) o5_oob(c, pos, b, l->n);
    if (UNLIKELY((u64)a > (u64)b)) o5_oob(c, pos, a, b);
    O5List *r = o5_list(c, type, elem, b - a, b - a);
    if (b > a) memcpy(r->d, (u8 *)l->d + a * elem, (b - a) * elem);
    return r;
}
UNUSED static void *o5_bytes_str(O5 *c, void *p) { O5List *l = p; return o5_str(c, l->d, l->n); }
UNUSED static void *o5_str_bytes(O5 *c, void *p) {
    O5Str *s = p;
    O5List *l = o5_list(c, T_RAW, 1, s->n, s->n);
    if (s->n) memcpy(l->d, s->b, s->n);
    return l;
}
UNUSED static void *o5_array(O5 *c, u64 type, i64 bytes) {
    void *p = o5_alloc(c, type, ROUND8(bytes ? bytes : 8));
    memset(p, 0, ROUND8(bytes));
    return p;
}

// ---- Maps: insertion ordered, keys are strings or 64-bit values ----

INL u64 o5_mix(u64 k) { k *= 0x9E3779B97F4A7C15ull; return k ^ k >> 32; }
// Reads whole words: texts are padded with zeros.
INL u64 o5_hash(const O5Str *s) {
    u64 h = (u64)s->n * 0x9E3779B97F4A7C15ull;
    const u64 *p = (const u64 *)s->b;
    for (i64 n = s->n; n > 0; n -= 8) { h = (h ^ *p++) * 0xBF58476D1CE4E5B9ull; h ^= h >> 32; }
    return h;
}
#define ENT_DEAD (1ull << 63)
#define KEY_STR 1
INL u64 o5_key_hash(O5Map *m, u64 k) {
    return (m->kind & KEY_STR ? o5_hash((O5Str *)k) : o5_mix(k)) & ~ENT_DEAD;
}
// `kind`: 1 for string keys, 2 when values are references.
UNUSED static void *o5_map(O5 *c, i64 kind) {
    O5Map *m = o5_alloc(c, T_MAP, sizeof *m);
    *m = (O5Map){.kind = kind, .mask = -1};
    return m;
}
INL int o5_key_eq(O5Map *m, O5Ent *e, u64 k) { return m->kind & KEY_STR ? o5_str_eq((void *)e->k, (void *)k) : e->k == k; }
INL O5Ent *o5_map_last(O5Map *m, u64 k) {
    if (m->last_k != k || m->last >= m->used) return 0;
    // The address may belong to another text by now.
    O5Ent *e = &m->ent[m->last];
    return !(e->h & ENT_DEAD) && o5_key_eq(m, e, k) ? e : 0;
}
INL O5Ent *o5_map_find(O5Map *m, u64 k, u64 h) {
    if (!m->n) return 0;
    for (u64 i = h & m->mask;; i = (i + 1) & m->mask) {
        uint32_t at = m->idx[i];
        if (!at) return 0;
        O5Ent *e = &m->ent[at - 1];
        if (e->h == h && o5_key_eq(m, e, k)) {
            if (LIKELY(!(m->kind & KEEP_STILL))) { m->last_k = k; m->last = at - 1; }
            return e;
        }
    }
}
static __attribute__((noinline)) void o5_rehash(O5 *c, O5Map *m) {
    i64 cap = m->n * 2 < 8 ? 8 : m->n * 2, slots = 16;
    while (slots < cap * 2) slots *= 2;
    // The next rehash comes when half of the slots are taken, not earlier.
    cap = slots / 2;
    O5Ent *ent = o5_alloc(c, T_ENT + (m->kind & 3), cap * sizeof *ent);
    uint32_t *idx = o5_alloc(c, T_RAW, slots * 4);
    memset(idx, 0, slots * 4);
    i64 n = 0;
    for (i64 i = 0; i < m->used; i++) {
        if (m->ent[i].h & ENT_DEAD) continue;
        ent[n] = m->ent[i];
        u64 at = ent[n].h & (slots - 1);
        while (idx[at]) at = (at + 1) & (slots - 1);
        idx[at] = ++n;
    }
    memset(ent + n, 0, (cap - n) * sizeof *ent);
    o5_set(c, (void **)&m->ent, ent);
    o5_set(c, (void **)&m->idx, idx);
    m->used = n;
    m->mask = slots - 1;
}
// The value slot for `k`, added when missing. A new slot holds 0.
UNUSED static u64 *o5_map_slot(O5 *c, void *p, u64 k) {
    O5Map *m = p;
    O5Ent *e = o5_map_last(m, k);
    if (e) return &e->v;
    u64 h = o5_key_hash(m, k);
    e = o5_map_find(m, k, h);
    if (e) return &e->v;
    if (m->mask < 0 || (m->used + 1) * 2 > m->mask + 1) o5_rehash(c, m);
    e = &m->ent[m->used++];
    e->h = h;
    e->v = 0;
    if (m->kind & KEY_STR) o5_set(c, (void **)&e->k, (void *)k); else e->k = k;
    u64 at = h & m->mask;
    while (m->idx[at]) at = (at + 1) & m->mask;
    m->idx[at] = m->used;
    m->n++;
    return &e->v;
}
UNUSED static void o5_map_set(O5 *c, void *p, u64 k, u64 v) {
    u64 *slot = o5_map_slot(c, p, k);
    if (((O5Map *)p)->kind & 2) o5_set(c, (void **)slot, (void *)v); else *slot = v;
}
// Null when missing.
UNUSED static u64 *o5_map_get(void *p, u64 k) {
    O5Map *m = p;
    O5Ent *e = o5_map_last(m, k);
    if (!e) e = o5_map_find(m, k, o5_key_hash(m, k));
    return e ? &e->v : 0;
}
UNUSED INL void *o5_map_ref(void *p, u64 k) { u64 *v = o5_map_get(p, k); return v ? (void *)*v : 0; }
UNUSED static void *o5_map_box(O5 *c, void *p, u64 k) { u64 *v = o5_map_get(p, k); return v ? o5_box(c, *v) : 0; }
COLD UNUSED __attribute__((noreturn)) static void o5_nokey(O5 *c, i64 pos, O5Map *m, u64 k) {
    if (m->kind & KEY_STR) o5_trapf(c, pos, "no key \"%s\" in the map", (char *)((O5Str *)k)->b);
    o5_trapf(c, pos, "no key %lld in the map", (long long)k);
}
UNUSED static u64 o5_map_at(O5 *c, i64 pos, void *p, u64 k) {
    u64 *v = o5_map_get(p, k);
    if (UNLIKELY(!v)) o5_nokey(c, pos, p, k);
    return *v;
}
UNUSED static int o5_map_del(void *p, u64 k) {
    O5Map *m = p;
    O5Ent *e = o5_map_find(m, k, o5_key_hash(m, k));
    if (!e) return 0;
    // The index keeps pointing at the dead entry, so probing still works.
    *e = (O5Ent){.h = ENT_DEAD};
    m->n--;
    return 1;
}
UNUSED static void o5_map_clear(void *p) {
    O5Map *m = p;
    m->ent = 0;
    m->idx = 0;
    m->n = m->used = 0;
    m->mask = -1;
}
// First live entry at or after `i`, or -1.
INL i64 o5_map_next(void *p, i64 i) {
    O5Map *m = p;
    for (; i < m->used; i++) if (!(m->ent[i].h & ENT_DEAD)) return i;
    return -1;
}

// ---- Functions the standard library declares with `ext` ----

// Notes why a function failed.
COLD UNUSED static int o5_fault(O5 *c) { snprintf(c->why, sizeof c->why, "%s", strerror(errno)); return 0; }
UNUSED static void *o5_why(O5 *c) { return o5_str(c, c->why, strlen(c->why)); }
#ifdef _WIN32
// Windows wants names in UTF-16. The last four stay valid.
UNUSED static wchar_t *o5_wide(const char *s) {
    static __thread wchar_t *ring[4];
    static __thread int at;
    wchar_t **b = &ring[at++ & 3];
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, 0, 0);
    *b = o5_space(*b, n * sizeof **b + 2);
    (*b)[0] = 0;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, *b, n);
    return *b;
}
UNUSED static void *o5_narrow(O5 *c, const wchar_t *w) {
    O5Buf b = o5_fbegin(c);
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, 0, 0, 0, 0);
    if (n > 1) b.n += WideCharToMultiByte(CP_UTF8, 0, w, -1, (char *)o5_room(c, &b, n), n, 0, 0) - 1;
    return o5_fend(c, &b);
}
#endif
UNUSED static FILE *o5_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t m[8] = {0};
    for (int i = 0; i < 7 && mode[i]; i++) m[i] = mode[i];
    return _wfopen(o5_wide(path), m);
#else
    return fopen(path, mode);
#endif
}

// For the few things that all tasks of a program share: printing goes through
// the main program, and there is one environment.
static int o5_printing, o5_in_env;
static void o5_hold(int *l) {
    for (int i = 0; UNLIKELY(__atomic_exchange_n(l, 1, __ATOMIC_ACQUIRE)); i++) {
#ifdef _WIN32
        Sleep(i > 100);
#else
        if (i > 100) usleep(50); else sched_yield();
#endif
    }
}
static void o5_let_go(int *l) { __atomic_store_n(l, 0, __ATOMIC_RELEASE); }
static void o5_print_out(O5 *c) {
    fwrite(c->out, 1, c->out_n, stdout);
    fflush(stdout);
    c->out_n = 0;
}
static void o5_flush(O5 *c) {
    if (c->root) c = c->root;
    if (c->capture || !__atomic_load_n(&c->out_n, __ATOMIC_RELAXED)) return;
    if (c->task) o5_hold(&o5_printing);
    if (c->out_n) o5_print_out(c);
    if (c->task) o5_let_go(&o5_printing);
}
static void o5_write(O5 *c, void *p) {
    O5Str *s = p;
    u64 n = s->n;
    if (c->root) c = c->root;
    if (c->task) o5_hold(&o5_printing);
    if (c->capture && n > c->capture - c->out_n)
        for (n = c->capture - c->out_n; n && (s->b[n] & 0xC0) == 0x80;) n--;
    if (c->out_n + n > c->out_cap) {
        if (!c->capture && c->out_n) o5_print_out(c);
        if (c->out_n + n > c->out_cap) {
            c->out_cap = (c->out_n + n) * 2 + (c->capture ? 0 : 65536);
            c->out = o5_space(c->out, c->out_cap);
        }
    }
    memcpy(c->out + c->out_n, s->b, n);
    c->out_n += n;
    // Someone who watches wants to see each line at once.
    static int tty = -1;
    if (UNLIKELY(tty < 0)) tty = isatty(1);
    if (tty && !c->capture && s->n && s->b[s->n - 1] == '\n') o5_print_out(c);
    if (c->task) o5_let_go(&o5_printing);
}
UNUSED static void o5_write_err(O5 *c, void *p) {
    O5Str *s = p;
    if (c->capture) { o5_write(c, p); return; }
    o5_flush(c);
    fwrite(s->b, 1, s->n, stderr);
}
UNUSED static void *o5_slurp(O5 *c, FILE *f) {
    O5Buf b = o5_fbegin(c);
    size_t n;
    while ((n = fread(o5_room(c, &b, 65536), 1, 65536, f)) > 0) b.n += n;
    return o5_fend(c, &b);
}
UNUSED static void *o5_read_file(O5 *c, void *path) {
    FILE *f = o5_fopen((char *)((O5Str *)path)->b, "rb");
    if (!f) { o5_fault(c); return 0; }
    // Opening a directory works, reading it does not.
    int first = fgetc(f);
    if (first == EOF && ferror(f)) { o5_fault(c); fclose(f); return 0; }
    if (first != EOF) ungetc(first, f);
    void *s = o5_slurp(c, f);
    fclose(f);
    return s;
}
static int o5_put_file(O5 *c, void *path, void *text, const char *mode) {
    O5Str *s = text;
    FILE *f = o5_fopen((char *)((O5Str *)path)->b, mode);
    if (!f) return o5_fault(c);
    int ok = fwrite(s->b, 1, s->n, f) == (size_t)s->n || o5_fault(c);
    return (fclose(f) == 0 || o5_fault(c)) && ok;
}
UNUSED static int o5_write_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, "wb"); }
UNUSED static int o5_append_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, "ab"); }
// Without its end, or null when nothing is left.
UNUSED static void *o5_line(O5 *c, FILE *f) {
    O5Buf b = o5_fbegin(c);
    int ch = getc(f);
    if (ch == EOF) return 0;
    for (; ch != EOF && ch != '\n'; ch = getc(f)) { *o5_room(c, &b, 1) = ch; b.n++; }
    if (b.n && b.b[b.n - 1] == '\r') b.n--;
    return o5_fend(c, &b);
}
UNUSED static void *o5_read_line(O5 *c) { o5_flush(c); return o5_line(c, stdin); }
// All that is left of the input.
UNUSED static void *o5_read_all(O5 *c) { o5_flush(c); return o5_slurp(c, stdin); }
UNUSED static i64 o5_arg_count(O5 *c) { return c->argc; }
UNUSED static void *o5_arg(O5 *c, i64 i) { return i >= 0 && i < c->argc ? o5_str(c, c->argv[i], strlen(c->argv[i])) : O5_EMPTY; }
UNUSED static void *o5_env(O5 *c, void *name) {
#ifdef _WIN32
    const wchar_t *v = _wgetenv(o5_wide((char *)((O5Str *)name)->b));
    return v ? o5_narrow(c, v) : 0;
#else
    o5_hold(&o5_in_env);
    const char *v = getenv((char *)((O5Str *)name)->b);
    void *s = v ? o5_str(c, v, strlen(v)) : 0;
    o5_let_go(&o5_in_env);
    return s;
#endif
}
UNUSED __attribute__((noreturn)) static void o5_exit(O5 *c, i64 code) { o5_flush(c); exit((int)code); }
UNUSED static i64 o5_system(O5 *c, void *cmd) {
    o5_flush(c);
#ifdef _WIN32
    // The shell there drops the first and the last quote of a line.
    O5Str *s = cmd;
    char *line = malloc(s->n + 3);
    sprintf(line, "\"%s\"", (char *)s->b);
    int r = _wsystem(o5_wide(line));
    free(line);
    return r;
#else
    int r = system((char *)((O5Str *)cmd)->b);
    return WIFEXITED(r) ? WEXITSTATUS(r) : r;
#endif
}
UNUSED static i64 o5_remove(O5 *c, void *path) {
#ifdef _WIN32
    int r = _wremove(o5_wide((char *)((O5Str *)path)->b));
#else
    int r = remove((char *)((O5Str *)path)->b);
#endif
    if (r) o5_fault(c);
    return r;
}
UNUSED static double o5_clock(O5 *c) {
    (void)c;
#ifdef _WIN32
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / (double)f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
UNUSED static i64 o5_num_bits(O5 *c, double v) { (void)c; return (i64)o5_bits(v); }
UNUSED static double o5_bits_num(O5 *c, i64 v) { (void)c; return o5_unbits((u64)v); }
UNUSED static i64 o5_mem_used(O5 *c) { return c->top - c->base; }
#define O5_MATH(name, expr) UNUSED INL double name(O5 *c, double x) { (void)c; return expr; }
O5_MATH(o5_sin, sin(x)) O5_MATH(o5_cos, cos(x)) O5_MATH(o5_tan, tan(x))
O5_MATH(o5_asin, asin(x)) O5_MATH(o5_acos, acos(x)) O5_MATH(o5_atan, atan(x))
O5_MATH(o5_sqrt, __builtin_sqrt(x)) O5_MATH(o5_fabs, __builtin_fabs(x))
O5_MATH(o5_floor, __builtin_floor(x)) O5_MATH(o5_ceil, __builtin_ceil(x)) O5_MATH(o5_trunc, __builtin_trunc(x))
O5_MATH(o5_log, log(x)) O5_MATH(o5_exp, exp(x)) O5_MATH(o5_round, __builtin_round(x))
O5_MATH(o5_log2, log2(x)) O5_MATH(o5_log10, log10(x)) O5_MATH(o5_cbrt, cbrt(x))
O5_MATH(o5_sinh, sinh(x)) O5_MATH(o5_cosh, cosh(x)) O5_MATH(o5_tanh, tanh(x))
UNUSED INL double o5_atan2(O5 *c, double y, double x) { (void)c; return atan2(y, x); }
UNUSED INL double o5_pow(O5 *c, double x, double y) { (void)c; return pow(x, y); }
UNUSED INL double o5_hypot(O5 *c, double x, double y) { (void)c; return hypot(x, y); }
// Numbers of half the size, as files and graphics cards have them.
UNUSED INL i64 o5_small_bits(O5 *c, double x) { (void)c; union { float f; uint32_t u; } v = {.f = (float)x}; return v.u; }
UNUSED INL double o5_bits_small(O5 *c, i64 x) { (void)c; union { uint32_t u; float f; } v = {.u = (uint32_t)x}; return v.f; }
UNUSED INL i64 o5_ones(O5 *c, i64 x) { (void)c; return __builtin_popcountll((u64)x); }
// Zeros above the highest and below the lowest 1.
UNUSED INL i64 o5_lead(O5 *c, i64 x) { (void)c; return x ? __builtin_clzll((u64)x) : 64; }
UNUSED INL i64 o5_trail(O5 *c, i64 x) { (void)c; return x ? __builtin_ctzll((u64)x) : 64; }

// ---- Tests ----

#ifdef O5_TASKS
typedef struct { const char *name; void (*run)(O5 *); } O5Test;
static int tsk_test_end(O5 *c, int well);
#define O5_TEST_ARG c
#define O5_TEST_END tsk_test_end
#define O5_TEST_BEGIN(c) tsk_tests(c)
static void tsk_tests(O5 *c);
#else
typedef struct { const char *name; void (*run)(void); } O5Test;
#define O5_TEST_ARG
#define O5_TEST_END(c, well) 0
#define O5_TEST_BEGIN(c)
#endif
// Runs every test, even after a failure, and gives how many failed. `o5s test`
// says whether there may be colors (1 or 0) and whether only failures are of
// interest (q), and then which tests to run.
UNUSED static int o5_test(O5 *c, const O5Test *t, int n) {
    int failed = 0;
    int color = c->argc > 1 && c->argv[1][0] == '1';
    int brief = c->argc > 1 && strchr(c->argv[1], 'q');
    const char *only = c->argc > 2 ? c->argv[2] : "";
    c->argc = 1;
    jmp_buf here;
    O5_TEST_BEGIN(c);
    for (int i = 0; i < n; i++) {
        volatile int at = i;
        if (!strstr(t[i].name, only)) continue;
        c->trap = &here;
        int bad = 1;
        volatile double from = o5_clock(c);
        if (!setjmp(here)) { t[i].run(O5_TEST_ARG); bad = O5_TEST_END(c, 1); }
        else { i = at; (void)O5_TEST_END(c, 0); }
        double took = o5_clock(c) - from;
        o5_flush(c);
        if (brief && !bad) continue;
        fprintf(stderr, "    %s%s%s %s", !color ? "" : bad ? "\x1b[38;5;203m" : "\x1b[38;5;114m", bad ? "\u2717" : "\u2713", color ? "\x1b[0m" : "", t[i].name);
        if (took >= .001) fprintf(stderr, took < 1 ? "  %s%.*fms%s" : "  %s%.*fs%s", color ? "\x1b[38;5;244m" : "", took < .01 ? 1 : took < 1 ? 0 : 2, took < 1 ? took * 1e3 : took, color ? "\x1b[0m" : "");
        fprintf(stderr, "\n");
        if (bad) {
            failed++;
            fprintf(stderr, "%s\n", c->msg);
            c->reg_n = c->log_n = c->mark = 0;
        }
    }
    c->trap = 0;
    return failed < 250 ? failed : 250;
}

// ---- Start ----

#ifndef _WIN32
static char *o5_stack_top;
// Whether an address is below the stack of a task.
static int (*o5_too_deep)(char *);
static void o5_on_segv(int sig, siginfo_t *info, void *at) {
    (void)at;
    // Generated code checks everything else, so this is the guard page below
    // the stack, unless something is broken.
    static const char deep[] = "runtime error: stack overflow (too much recursion)\n";
    static const char bad[] = "crash: a wrong address was used. C code that the program calls may do that; otherwise this is a mistake in O5Script\n";
    struct rlimit r;
    static const char kept[] = "runtime error: a value that all tasks share cannot be changed; `|x|` is a copy that can\n";
    if (o5_is_frozen((u64)info->si_addr)) { (void)!write(2, kept, sizeof kept - 1); _exit(1); }
    u64 below = o5_stack_top - (char *)info->si_addr;
    int full = !getrlimit(RLIMIT_STACK, &r) && r.rlim_cur != RLIM_INFINITY && below < r.rlim_cur + (1u << 20);
    if (o5_too_deep && o5_too_deep(info->si_addr)) full = 1;
    (void)!write(2, full ? deep : bad, full ? sizeof deep - 1 : sizeof bad - 1);
    _exit(128 + sig);
}
#endif

// All of the machine's memory, at most 64 GB: a program that never frees
// should fail before everything else on the machine slows down.
static u64 o5_heap_size(void) {
    u64 all = 0, most = 1ull << 36;
#ifdef _WIN32
    MEMORYSTATUSEX m = {.dwLength = sizeof m};
    if (GlobalMemoryStatusEx(&m)) all = m.ullTotalPhys;
#elif defined _SC_PHYS_PAGES
    all = (u64)sysconf(_SC_PHYS_PAGES) * (u64)sysconf(_SC_PAGESIZE);
#endif
    return all && all < most ? all : most;
}

UNUSED static void o5_start_in(O5 *c, int argc, char **argv, const O5Type *types, const char *const *files) {
    c->argc = argc;
    c->argv = argv;
    c->types = types;
    c->files = files;
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    SetConsoleOutputCP(CP_UTF8);
    // The C library has the arguments in the old encoding of the system.
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &argc);
    c->argc = argc;
    c->argv = calloc(argc + 1, sizeof *c->argv);
    for (int i = 0; i < argc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, 0, 0, 0, 0);
        c->argv[i] = malloc(n + 1);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, c->argv[i], n, 0, 0);
    }
#else
    static u8 alt[65536];
    sigaltstack(&(stack_t){.ss_sp = alt, .ss_size = sizeof alt}, 0);
    struct sigaction sa = {.sa_sigaction = o5_on_segv, .sa_flags = SA_ONSTACK | SA_SIGINFO};
    o5_stack_top = (char *)&sa;
    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
#endif
    if (!o5_heap_open(c, o5_heap_size())) { fprintf(stderr, "cannot reserve memory\n"); exit(1); }
}
UNUSED static void o5_start(int argc, char **argv, const O5Type *types, const char *const *files) { o5_start_in(C, argc, argv, types, files); }
