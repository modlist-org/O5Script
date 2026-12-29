// O5Script runtime. The compiler pastes this file in front of every program it
// emits, so all of it can be inlined.
//
// Memory: one bump-allocated heap. A reference points just past an 8-byte
// header holding the type id (bits 48-62) and the payload size (bits 0-47).
// Nothing is freed while a region runs. When a `mem` block ends, whatever is
// still reachable from outside moves down to where the block started and the
// rest is gone. There is no collector and no stack scan: the compiler knows
// every local a block can assign, and stores into older objects are logged.
// With `O5_BARE` there is no C library and maybe no system: bare.c is in front of
// this file then, and has what is needed of both.
#ifndef O5_BARE
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <locale.h>
#include <math.h>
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
#include <direct.h>
#include <io.h>
#include <fcntl.h>
#include <locale.h>
#else
#include <langinfo.h>
#include <sched.h>
#include <unistd.h>
#endif
#ifndef __wasi__
#include <signal.h>
#ifndef _WIN32
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#endif
#else
// WebAssembly has one memory that only grows, and what is not used of it costs
// nothing. There are no signals and no other processes.
#define MAP_FAILED ((void *)0xFFFF0000)
#define mmap(at, size, ...) ((void *)(__builtin_wasm_memory_grow(0, (size) >> 16) << 16))
#define munmap(at, size) 0
#define mprotect(at, size, how) (-1)
#define system(cmd) ((void)(cmd), errno = ENOSYS, o5_fault(c) - 1)
#define WIFEXITED(r) 0
#define WEXITSTATUS(r) 0
#define WTERMSIG(r) 0
#ifdef __wasm_exception_handling__
// What a jump throws. The library of zig counts on somebody else to have it.
__asm__(".globl __c_longjmp\n.tagtype __c_longjmp i32\n__c_longjmp:\n");
#else
// Then a failure ends the program, also in a test.
#define O5_NO_JUMPS
#endif
#endif
#endif

typedef int64_t i64;
typedef uint64_t u64;
typedef uint8_t u8;
// What a whole number of at most 32 bits is kept in: `iw` for those that can be
// negative, `uw` for the others. Large processors are fastest with whole words.
// `up` is for addresses and sizes in memory.
// A part of a firmware is the same everywhere, so that it can be tried on a computer.
#if UINTPTR_MAX > 0xFFFFFFFFu && defined O5_FIRM
typedef int32_t iw;
typedef uint32_t uw;
typedef u64 up;
#define O5_SMALL 1
#elif !defined O5_FIRM && (UINTPTR_MAX > 0xFFFFFFFFu || defined __wasm__ || defined __i386__)
typedef i64 iw;
typedef i64 uw;
typedef u64 up;
#define O5_SMALL 0
#else
typedef int32_t iw;
typedef uint32_t uw;
typedef uint32_t up;
#define O5_SMALL 1
#endif
#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define COLD __attribute__((noinline, cold))
#define INL static inline __attribute__((always_inline))
#ifdef __OPTIMIZE__
#define UNUSED __attribute__((unused))
#else
// Without that word gcc keeps what nobody calls, and all that this needs.
#define UNUSED __attribute__((unused)) inline
#endif

typedef struct { u64 stride, refs; } O5Type;
enum { T_RAW, T_STR, T_REFS, T_LIST, T_MAP, T_ENT, T_ENT_K, T_ENT_V, T_ENT_KV, T_USER };
#define O5_BASE_TYPES {1, 0}, {1, 0}, {1, 1}, {3, 1}, {8, 3}, {3, 0}, {3, 2}, {3, 4}, {3, 6}

#ifdef O5_LEAN
// With `--small` a region begins with what was before it, and the places that it has to know
// are among its objects. All of that goes when it ends.
typedef struct O5Noted { void **slot; struct O5Noted *next; } O5Noted;
typedef struct { up mark; O5Noted *notes; } O5Region;
#else
typedef struct { up mark, log; } O5Region;
#endif
#ifdef O5_BARE
// There is only one program, so what nobody looks at can be left out of it.
extern __attribute__((visibility("hidden"))) const O5Type o5_types[];
extern __attribute__((visibility("hidden"))) const char *const o5_files[];
extern __attribute__((visibility("hidden"))) const uint32_t o5_lines[];
#define TYPES(c) o5_types
typedef struct O5 {
    up top, lim, mark, base, end;
#ifdef O5_LEAN
    O5Noted *notes;
    // Where the outermost region begins.
    up first;
#else
    void ***log;
    up log_n, log_cap;
    O5Region *regs;
    up reg_n, reg_cap;
#endif
    // Objects are being moved: a failure now leaves the heap in pieces.
    int moving;
    int argc;
    char **argv;
    // Why the last function that can fail did so.
    const char *why;
#ifdef O5_HAS_mcu_on
    // The heap for interrupt handlers, and the same while one runs, see mcu.c.
    up spare, busy;
#endif
} O5;
#else
// ---- The way back after a failure ----
// `o5_here` gives 0, and 1 when `o5_back` has jumped there.
#ifdef O5_NO_JUMPS
typedef int O5Jump[1];
#define o5_here(b) 0
#elif defined _WIN32 && defined __x86_64__
// Not those of the C library: in a process that guards its jumps, as all of .NET are,
// they end it when code is skipped that the system does not know, like that of the JIT.
// This keeps what a function has to leave as it was, and where the shadow stack is: a
// second one with only the places to return to, for processors that compare them.
typedef u64 O5Jump[32];
__attribute__((naked, noinline, returns_twice, unused)) static int o5_here(u64 *b) {
    __asm__("movq (%rsp), %rdx; movq %rdx, (%rcx); leaq 8(%rsp), %rdx; movq %rdx, 8(%rcx)\n"
            "movq %rbx, 16(%rcx); movq %rbp, 24(%rcx); movq %rsi, 32(%rcx); movq %rdi, 40(%rcx)\n"
            "movq %r12, 48(%rcx); movq %r13, 56(%rcx); movq %r14, 64(%rcx); movq %r15, 72(%rcx)\n"
            "movups %xmm6, 96(%rcx); movups %xmm7, 112(%rcx); movups %xmm8, 128(%rcx); movups %xmm9, 144(%rcx); movups %xmm10, 160(%rcx)\n"
            "movups %xmm11, 176(%rcx); movups %xmm12, 192(%rcx); movups %xmm13, 208(%rcx); movups %xmm14, 224(%rcx); movups %xmm15, 240(%rcx)\n"
            // rdsspq %rdx, which older processors take for nothing.
            "xorl %edx, %edx; .byte 0xF3, 0x48, 0x0F, 0x1E, 0xCA; movq %rdx, 80(%rcx)\n"
            "xorl %eax, %eax; ret\n");
}
__attribute__((naked, noinline, noreturn, unused)) static void o5_back(u64 *b) {
    __asm__("xorl %eax, %eax; .byte 0xF3, 0x48, 0x0F, 0x1E, 0xC8; testq %rax, %rax; jz 2f\n"
            // How many places are left out, with that of `o5_here`.
            "movq 80(%rcx), %rdx; subq %rax, %rdx; shrq $3, %rdx; incq %rdx\n"
            // incsspq %rax: at most 255 at once.
            "1: movl $255, %eax; cmpq %rax, %rdx; cmovbq %rdx, %rax; .byte 0xF3, 0x48, 0x0F, 0xAE, 0xE8; subq %rax, %rdx; jnz 1b\n"
            "2: movups 96(%rcx), %xmm6; movups 112(%rcx), %xmm7; movups 128(%rcx), %xmm8; movups 144(%rcx), %xmm9; movups 160(%rcx), %xmm10\n"
            "movups 176(%rcx), %xmm11; movups 192(%rcx), %xmm12; movups 208(%rcx), %xmm13; movups 224(%rcx), %xmm14; movups 240(%rcx), %xmm15\n"
            "movq 16(%rcx), %rbx; movq 24(%rcx), %rbp; movq 32(%rcx), %rsi; movq 40(%rcx), %rdi\n"
            "movq 48(%rcx), %r12; movq 56(%rcx), %r13; movq 64(%rcx), %r14; movq 72(%rcx), %r15\n"
            "movq 8(%rcx), %rsp; movl $1, %eax; jmpq *(%rcx)\n");
}
#else
#include <setjmp.h>
typedef jmp_buf O5Jump;
#define o5_here(b) setjmp(b)
#define o5_back(b) longjmp(b, 1)
#endif

#define TYPES(c) (c)->types
typedef struct O5 {
    // JIT code reads the fields up to `at` by offset.
    u64 top, lim, mark;
    i64 fuel;
    u64 stack_lim, sp;
    i64 ret;
    double ret_num;
    // The frame that called the runtime last.
    u64 fp;
    // Where the program itself has called something last that may wait for other
    // tasks.
    uint32_t at;
    u64 base, end;
    const O5Type *types;
    void ***log;
    u64 log_n, log_cap;
    O5Region *regs;
    u64 reg_n, reg_cap;
    // `pos` is line << 10 | column, or 0. Lines count on from one file to the next:
    // `lines` says how many there are before each.
    // Where a failing run continues; null means report and exit.
    O5Jump *trap;
    void (*unwind)(struct O5 *);
    char *msg;
    u64 msg_cap;
    uint32_t pos;
    const char *const *files;
    const uint32_t *lines;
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
#endif

// Objects consist of words, also where an address needs only half of one.
#define O5_WORD _Alignas(8)
typedef struct { O5_WORD iw n; O5_WORD u8 b[]; } O5Str;
typedef struct { O5_WORD void *d; O5_WORD iw n; O5_WORD iw cap; } O5List;
// The length of a text or a list, to compare with.
#define LEN(p) ((u64)(uw)(p)->n)
typedef struct { u64 h, k, v; } O5Ent;
// `m.get(k)` is often followed by `m[k] = v`: `last` is where key `last_k` was.
typedef struct { O5_WORD O5Ent *ent; O5_WORD uint32_t *idx; O5_WORD iw n; O5_WORD iw used; O5_WORD iw mask; O5_WORD iw kind; u64 last_k; O5_WORD iw last; } O5Map;
#define O5_MAP_KIND offsetof(O5Map, kind)
// Elements sit behind their own struct types so that the C compiler can tell
// them from list headers and keep lengths in registers.
typedef struct { i64 v; } EInt;
typedef struct { double v; } ENum;
typedef struct { O5_WORD void *v; } ERef;
typedef struct { u8 v; } EU8;
typedef struct { int8_t v; } EI8;
typedef struct { uint16_t v; } EU16;
typedef struct { int16_t v; } EI16;
typedef struct { uint32_t v; } EU32;
typedef struct { int32_t v; } EI32;
typedef struct { float v; } EF32;

// The first word of a sum value: which variant it is.
typedef struct { O5_WORD iw tag; } O5Tag;

#define HDR(p) (((u64 *)(p))[-1])
#define MKHDR(t, n) (((u64)(t) << 48) | (u64)(n))
#define HDR_SIZE(h) ((up)((h) & 0xFFFFFFFFFFFFull))
#define HDR_TYPE(h) ((h) >> 48 & 0x7FFF)
#define ROUND8(n) (((up)(n) + 7) & ~(up)7)

static O5 g_o5;
#define C (&g_o5)

static void o5_flush(O5 *c);

// ---- Failures ----

#ifdef O5_BARE
#define o5_no_room() o5_trap(C, 0, "out of memory")
#elif defined _WIN32
// Text for a person, all at once. The C library there would give some or all of
// it to a console byte by byte, and letters would fall apart.
static u64 o5_send(FILE *f, const void *p, u64 n) {
    u64 all = n;
    fflush(f);
    for (int k; n && (k = _write(_fileno(f), p, n > 1 << 30 ? 1 << 30 : (unsigned)n)) > 0; n -= k) p = (const u8 *)p + k;
    return all - n;
}
UNUSED __attribute__((format(printf, 2, 3))) static void o5_say(FILE *f, const char *fmt, ...) {
    va_list a, b;
    va_start(a, fmt);
    va_copy(b, a);
    int n = vsnprintf(0, 0, fmt, a);
    char *s = malloc(n + 1);
    if (s) { vsnprintf(s, n + 1, fmt, b); o5_send(f, s, n); }
    free(s);
    va_end(a);
    va_end(b);
}
#else
#define o5_send(f, p, n) fwrite(p, 1, n, f)
#define o5_say fprintf
#endif

// Small things of the runtime itself are not on the heap of the program.
// Without room for them nothing can go on.
#ifndef O5_BARE
COLD static void *o5_no_room(void) {
    fprintf(stderr, "out of memory: the system gives no more\n");
    exit(1);
}
// Fails when a task has so little left of its stack that the C library could be
// stopped in the middle of something.
static void (*o5_stack_left)(void);
UNUSED static void *o5_space(void *p, u64 n) { if (o5_stack_left) o5_stack_left(); p = n > SIZE_MAX ? 0 : realloc(p, n ? n : 1); return p ? p : o5_no_room(); }
UNUSED static void *o5_zeros(u64 n, u64 size) { if (o5_stack_left) o5_stack_left(); void *p = calloc(n, size); return p ? p : o5_no_room(); }
#else
COLD static void o5_more(O5 *c, up size);
// Blocks for the runtime itself, from the end of the heap downwards. In front of
// each is where the one above starts, and 1 more when nobody needs it any longer.
static void o5_free(void *p) {
    O5 *c = C;
    if (!p) return;
    ((up *)p)[-1] |= 1;
    for (; c->lim < c->end && *(up *)c->lim & 1; c->lim = *(up *)c->lim - 1);
}
#ifdef O5_GROWS
// Whether there are any, and by how much `o5_more` has moved them so far.
static int o5_kept_any;
static up o5_kept_by;
#endif
UNUSED static void *o5_space(void *p, up n) {
    O5 *c = C;
    n = ROUND8(n) + 8;
#ifdef O5_GROWS
    up by = o5_kept_by;
    o5_kept_any = 1;
    if (n > c->lim - c->top) o5_more(c, n);
    if (p) p = (u8 *)p + (o5_kept_by - by);
#else
    if (n > c->lim - c->top) o5_more(c, n);
#endif
    up *to = (up *)(c->lim - n);
    *to = c->lim;
    c->lim = (up)to;
    if (p) {
        up had = (((up *)p)[-1] & ~1ull) - (up)p;
        memcpy(to + 1, p, had < n - 8 ? had : n - 8);
        o5_free(p);
    }
    return to + 1;
}
UNUSED static void *o5_zeros(up n, up size) { void *p = o5_space(0, n * size); return memset(p, 0, n * size); }
#define free o5_free
#endif

// Gives the terminal back when the program has taken it, so that the message
// of a failure is seen. A task that fails may not be the end of the program.
static void (*o5_put_back)(void);
// What goes on beside the program while it shows its pictures, as the sound does. A
// window calls it for each of them, see screen.c.
#if defined O5_HAS_snd_tone || defined O5_HAS_snd_play || defined O5_HAS_snd_samples
static void snd_update(O5 *c);
#define o5_each_frame snd_update
#else
static void (*o5_each_frame)(O5 *c);
#endif

// The number of the file with a place, and the line in it.
COLD UNUSED static int o5_file(const uint32_t *lines, uint32_t pos, int *line) {
    int i = 0;
    *line = pos >> 10;
    if (!lines) return 0;
    while ((uint32_t)*line > lines[i + 1]) i++;
    *line -= lines[i];
    return i;
}

#ifdef O5_BARE
COLD static void o5_err(const char *text) { o5_put(2, text, strlen(text)); }
#ifdef O5_LEAN
// A number, and what is behind it.
COLD static void o5_err_num(i64 v, const char *more) {
    char b[24], *end = b + sizeof b, *p = o5_signed(end, v);
    o5_put(2, p, end - p);
    o5_err(more);
}
#else
COLD static void o5_err_num(u64 v, int neg) {
    char b[21];
    int n = o5_digits(b + sizeof b, v);
    if (neg) b[sizeof b - ++n] = '-';
    o5_put(2, b + sizeof b - n, n);
}
#endif
// What was printed before still counts, and the terminal is as it was again.
static void o5_at_end(O5 *c) {
    o5_flush(c);
    if (o5_put_back) o5_put_back();
}
#ifndef O5_PUT_FEW
#define O5_PUT_FEW o5_put
#endif
#ifdef O5_TERSE
// With `--terse` every failure is this one, which knows nothing about it: then the names of
// files, the lines and what shows numbers are not in the program either.
COLD UNUSED __attribute__((noreturn)) static void o5_stop_with(const char *text, up n) {
    o5_at_end(C);
    O5_PUT_FEW(2, text, n);
    _exit(1);
}
COLD UNUSED __attribute__((noreturn)) static void o5_stop(void) {
    o5_at_end(C);
    O5_PUT_FEW(2, "runtime error\n", 14);
    _exit(1);
}
#define o5_trap(c, pos, text) o5_stop()
#define o5_trapf(c, pos, ...) o5_stop()
#else
// The first part of a message about a failure: where it was.
COLD static void o5_place(O5 *c, uint32_t pos) {
    o5_at_end(c);
    if (pos) {
#ifdef O5_LEAN
        uint32_t line = pos >> 10, i = 0;
        for (; line > o5_lines[i + 1]; i++);
        o5_err(o5_files[i]);
        o5_err(":");
        o5_err_num(line - o5_lines[i], ":");
        o5_err_num(pos & 1023, ": ");
    }
    o5_err("runtime error: ");
}
// With a message that is complete, or with a number in it.
COLD __attribute__((noreturn)) static void o5_trap(O5 *c, uint32_t pos, const char *text) {
    o5_place(c, pos);
    o5_err(text);
    o5_err("\n");
    _exit(1);
}
COLD UNUSED __attribute__((noreturn)) static void o5_trap_num(uint32_t pos, const char *text, i64 v, const char *more) {
    o5_place(C, pos);
    o5_err(text);
    o5_err_num(v, more);
    o5_err("\n");
    _exit(1);
}
#else
        int line;
        o5_err(o5_files[o5_file(o5_lines, pos, &line)]);
        o5_err(":");
        o5_err_num(line, 0);
        o5_err(":");
        o5_err_num(pos & 1023, 0);
        o5_err(": ");
    }
    o5_err("runtime error: ");
}
// With a message that is complete, and one with values: %s, %lld and %llu.
COLD __attribute__((noreturn)) static void o5_trap(O5 *c, uint32_t pos, const char *text) {
    o5_place(c, pos);
    o5_err(text);
    o5_err("\n");
    _exit(1);
}
COLD UNUSED __attribute__((noreturn, format(printf, 3, 4))) static void o5_trapf(O5 *c, uint32_t pos, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    o5_place(c, pos);
    for (const char *at = fmt;; at++) {
        if (*at && *at != '%') continue;
        o5_put(2, fmt, at - fmt);
        if (!*at) break;
        if (at[1] == 's') {
            o5_err(va_arg(ap, const char *));
            fmt = at += 2;
        } else {
            u64 v = va_arg(ap, u64);
            int neg = at[3] == 'd' && (i64)v < 0;
            o5_err_num(neg ? -v : v, neg);
            fmt = at += 4;
        }
        at--;
    }
    o5_err("\n");
    _exit(1);
}
#endif
#endif
#else
COLD UNUSED __attribute__((noreturn)) static void o5_raise(O5 *c) {
    if (o5_put_back && (!c->root || c->root == c)) { o5_flush(c); o5_put_back(); }
    if (c->unwind) c->unwind(c);
#ifndef O5_NO_JUMPS
    if (c->trap) o5_back(*c->trap);
#endif
    o5_flush(c);
    o5_say(stderr, "%s\n", c->msg);
    exit(1);
}
COLD __attribute__((noreturn, format(printf, 3, 4))) static void o5_trapf(O5 *c, uint32_t pos, const char *fmt, ...) {
    va_list ap;
    char buf[1024];
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    // No half of a character at the end of a long message.
    if (n >= (int)sizeof buf) {
        n = sizeof buf - 1;
        while (n && (buf[n - 1] & 0xC0) == 0x80) n--;
        if (n && (u8)buf[n - 1] >= 0xC0) n--;
        buf[n] = 0;
    }
    if (!c->msg) { c->msg_cap = 4096; c->msg = o5_space(0, c->msg_cap); }
    c->pos = pos;
    int line, file = o5_file(c->lines, pos, &line);
    if (pos && c->files) snprintf(c->msg, c->msg_cap, "%s:%d:%d: runtime error: %s", c->files[file], line, (int)(pos & 1023), buf);
    else snprintf(c->msg, c->msg_cap, "runtime error: %s", buf);
    o5_raise(c);
}
#endif

#ifndef O5_BARE
#define o5_trap(c, pos, text) o5_trapf(c, pos, "%s", text)
#endif
// A failure with a number in its text.
#if defined O5_LEAN && !defined O5_TERSE
#define O5_TRAP_NUM(c, pos, text, v, more) o5_trap_num(pos, text, v, more)
#else
#define O5_TRAP_NUM(c, pos, text, v, more) o5_trapf(c, pos, text "%lld" more, (long long)(v))
#endif
// Whether `c` is known to be the only context there is. Then nobody has to be told.
#ifdef O5_TASKS
#define O5_ONE(c) 0
#else
#define O5_ONE(c) (__builtin_constant_p((c) == C) && (c) == C)
#endif
// What `--hot` says about functions, see hot.o5s. Where a cold one is called, the C compiler
// takes all that is around the call for cold too; so what a hot one calls is only small.
#define O5_RARE __attribute__((cold))
#ifdef __clang__
#define O5_LESS __attribute__((minsize))
#else
#define O5_LESS __attribute__((optimize("Os")))
#endif
#if defined __OPTIMIZE_SIZE__ && !defined __clang__
#define O5_HOT __attribute__((hot, optimize("O2")))
#else
#define O5_HOT __attribute__((hot))
#endif
#ifdef O5_TERSE
#define O5_FAILS UNUSED INL __attribute__((noreturn)) void
#else
#define O5_FAILS COLD UNUSED __attribute__((noreturn)) static void
#endif
O5_FAILS o5_oob_in(O5 *c, uint32_t pos, i64 i, i64 n) {
#if defined O5_LEAN && !defined O5_TERSE
    o5_place(c, pos);
    o5_err("index ");
    o5_err_num(i, " is out of range for length ");
    o5_err_num(n, "\n");
    _exit(1);
#elif defined O5_BARE && !defined O5_TERSE
    // Often the only message with values in it: without `o5_trapf` that is much less.
    o5_place(c, pos);
    o5_err("index ");
    o5_err_num(i < 0 ? -(u64)i : (u64)i, i < 0);
    o5_err(" is out of range for length ");
    o5_err_num(n, 0);
    o5_err("\n");
    _exit(1);
#else
    o5_trapf(c, pos, "index %lld is out of range for length %lld", (long long)i, (long long)n);
#endif
}
O5_FAILS o5_ovf_in(O5 *c, uint32_t pos) { o5_trap(c, pos, "integer overflow"); }
O5_FAILS o5_div0_in(O5 *c, uint32_t pos) { o5_trap(c, pos, "integer division by zero"); }
O5_FAILS o5_null_in(O5 *c, uint32_t pos) { o5_trap(c, pos, "unwrapped a nul value"); }
O5_FAILS o5_oob_one(uint32_t pos, i64 i, i64 n) { o5_oob_in(C, pos, i, n); }
O5_FAILS o5_ovf_one(uint32_t pos) { o5_ovf_in(C, pos); }
O5_FAILS o5_div0_one(uint32_t pos) { o5_div0_in(C, pos); }
O5_FAILS o5_null_one(uint32_t pos) { o5_null_in(C, pos); }
#define o5_oob(c, pos, i, n) (O5_ONE(c) ? o5_oob_one(pos, i, n) : o5_oob_in(c, pos, i, n))
#define o5_ovf(c, pos) (O5_ONE(c) ? o5_ovf_one(pos) : o5_ovf_in(c, pos))
#define o5_div0(c, pos) (O5_ONE(c) ? o5_div0_one(pos) : o5_div0_in(c, pos))
#define o5_null(c, pos) (O5_ONE(c) ? o5_null_one(pos) : o5_null_in(c, pos))
// What the C library writes and reads as the decimal point. A program around
// this one may have chosen a language that has a comma there.
#ifndef O5_BARE
INL const char *o5_point(void) {
#ifdef _WIN32
    return localeconv()->decimal_point;
#else
    return nl_langinfo(RADIXCHAR);
#endif
}
// Puts a point there again and gives the new length.
static int o5_repoint(char *s, int n) {
    const char *p = o5_point();
    if (LIKELY(*p == '.')) return n;
    char *at = strstr(s, p);
    if (!at) return n;
    size_t k = strlen(p);
    *at = '.';
    memmove(at + 1, at + k, s + n + 1 - at - k);
    return n + 1 - (int)k;
}
#endif
// What a template can have in it, see `o5_fmt`. The program says in O5_F which of them
// it has, so that the code for the others can be left out.
enum { F_END, F_STR, F_INT, F_UINT, F_IW, F_UW, F_BOOL, F_NUM, F_FLT, F_FIX, F_HEX, F_BIN, F_PAD };
#ifndef O5_F
#define O5_F (-1)
#endif
// `i64(x)` and `u64(x)` of an `f64` for which there is no such number. To show it takes four
// times as much code as all else about this, and what is so large is hardly ever a
// number that somebody would know again. A negative one for a `u64` may be.
#define O5_BEYOND(v, what) ((v) != (v) ? "nan does not fit in " what : (v) - (v) != 0 ? "infinity does not fit in " what : "a number this large does not fit in " what)
O5_FAILS o5_badint(O5 *c, uint32_t pos, double v) { o5_trap(c, pos, O5_BEYOND(v, "an i64")); }
O5_FAILS o5_badu64(O5 *c, uint32_t pos, double v) {
    if (v > -0x1p63 && v < 0) O5_TRAP_NUM(c, pos, "", (i64)v, " does not fit in a u64");
    o5_trap(c, pos, O5_BEYOND(v, "a u64"));
}

// Calls that go too deep: elsewhere the end of the stack is seen without
// looking. Here each function that can get back to itself says how many bytes it takes, see
// `frame` in hir.o5s. Browsers and node have a million of them. `O5_STACK_ON` stands in
// those that always come to one with `O5_STACK` before they are back.
#ifdef __wasm__
#define O5_STACK_MOST 860000
static int o5_depth;
COLD static void o5_stack_end(void) { o5_trap(C, 0, "stack overflow (too much recursion)"); }
UNUSED INL void o5_up(int *size) { o5_depth -= *size; }
#define O5_STACK(size) __attribute__((cleanup(o5_up))) int o5_size = size; if (UNLIKELY((o5_depth += o5_size) > O5_STACK_MOST)) o5_stack_end()
#define O5_STACK_ON O5_STACK
#else
#ifdef O5_STACK_FULL
COLD __attribute__((noreturn)) static void o5_stack_end(void) {
#ifdef O5_TERSE
    o5_stop();
#else
    o5_at_end(C);
    O5_PUT_FEW(2, "runtime error: stack overflow (too much recursion)\n", 51);
    _exit(1);
#endif
}
#define O5_STACK(size) if (UNLIKELY(O5_STACK_FULL())) o5_stack_end()
#else
#define O5_STACK(size)
#endif
#define O5_STACK_ON(size)
#endif

// Ends the program with a message of its own: no "runtime error" prefix.
COLD UNUSED __attribute__((noreturn)) static void o5_fail(O5 *c, void *msg) {
    O5Str *s = msg;
#ifdef O5_BARE
    o5_at_end(c);
    o5_put(2, s->b, s->n);
    o5_err("\n");
    _exit(1);
#else
    if ((u64)s->n + 1 > c->msg_cap) { c->msg_cap = s->n + 4096; c->msg = o5_space(c->msg, c->msg_cap); }
    memcpy(c->msg, s->b, s->n);
    c->msg[s->n] = 0;
    c->pos = 0;
    o5_raise(c);
#endif
}
COLD UNUSED __attribute__((noreturn)) static void o5_panic(O5 *c, uint32_t pos, void *msg) {
    O5Str *s = msg;
#ifdef O5_TERSE
    o5_at_end(c);
    o5_err("runtime error: ");
    o5_fail(c, msg);
#elif defined O5_BARE
    o5_place(c, pos);
    o5_fail(c, msg);
#else
    o5_trapf(c, pos, "%s", (const char *)s->b);
#endif
}

// ---- Heap ----

#ifdef O5_BARE
static int o5_heap_open(O5 *c) {
    up size;
    c->base = c->top = (up)o5_ground(&size);
    c->lim = c->end = c->base + size;
    return c->base != 0;
}
#ifdef O5_GROWS
static void o5_keep_up(O5 *c, up by);
#endif
COLD static void o5_more(O5 *c, up size) {
#ifdef O5_GROWS
    // The system gives it piece by piece: a larger one the more there is already, or only
    // what is needed.
    up have = c->end - c->base, most = O5_GROWS - have;
    up need = (size - (c->lim - c->top) + 0xFFFF) & ~(up)0xFFFF, by = have / 4 & ~(up)0xFFFF;
    if (by < 1 << 20) by = 1 << 20;
    if (by < need) by = need;
    if ((by <= most && o5_widen(c->end, by)) || ((by = need) <= most && o5_widen(c->end, by))) {
        up was = c->lim;
        c->lim += by;
        c->end += by;
        if (o5_kept_any) { memmove((void *)c->lim, (void *)was, c->end - c->lim); o5_keep_up(c, by); }
        return;
    }
#else
    (void)size;
#endif
    o5_trap(c, 0, "out of memory (a mem { } block frees what it allocated)");
}
#else
static int o5_heap_open(O5 *c, u64 size) {
    size = (size + 0xFFFF) & ~0xFFFFull;
#ifdef _WIN32
    void *p = 0;
    for (; size >= 1 << 16 && !(p = VirtualAlloc(0, size, MEM_RESERVE, PAGE_READWRITE)); size >>= 1);
    if (!p) return 0;
    c->base = c->top = c->lim = (u64)p;
#else
    void *p = MAP_FAILED;
    for (; size >= 1 << 16; size >>= 1) {
        p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (p != MAP_FAILED) break;
    }
    if (p == MAP_FAILED) return 0;
#ifdef MADV_DONTDUMP
    // As large as all memory and nearly empty: when the program dies of a signal,
    // the system should not write out all of it.
    if (size > 1 << 28) madvise((u8 *)p + (1 << 28), size - (1 << 28), MADV_DONTDUMP);
#endif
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
        // There memory is promised only as far as there is some.
        if (!VirtualAlloc((void *)c->lim, to - c->lim, MEM_COMMIT, PAGE_READWRITE)) o5_trap(c, 0, "out of memory: the system gives no more");
#endif
        c->lim = to;
        return;
    }
    o5_trapf(c, 0, "out of memory: more than %llu MB are in use (a mem { } block frees what it allocated)",
             (unsigned long long)((c->end - c->base) >> 20));
}
#endif

// Slow paths that are hardly ever taken. A call through `O5_CALM` leaves every register
// as it is: the code around it need not save any, and often calls nothing else. What it
// passes is on the stack, the context behind the rest. `ret` takes that away, and the
// 128 bytes below that a function may use without saying so. With `-mno-red-zone` none
// does, which saves two instructions here.
#if defined __x86_64__ && defined __ELF__ && !defined __AVX512F__ && !defined O5_BARE
#define O5_CALM 1
#ifdef O5_NO_RED_ZONE
#define O5_OVER ""
#define O5_UNDER ""
#define O5_RED 0
#else
#define O5_OVER "add $-128,%%rsp\n"
#define O5_UNDER "\nsub $-128,%%rsp"
#define O5_RED 128
#endif
#ifdef __AVX__
#define O5_EACH16(op) op(0) op(1) op(2) op(3) op(4) op(5) op(6) op(7) op(8) op(9) op(10) op(11) op(12) op(13) op(14) op(15)
#define O5_KEEP(n) "vmovups %%ymm" #n ",32*" #n "(%%rsp)\n"
#define O5_BACK(n) "vmovups 32*" #n "(%%rsp),%%ymm" #n "\n"
#define O5_KEEP_ALL O5_EACH16(O5_KEEP)
#define O5_BACK_ALL O5_EACH16(O5_BACK)
#else
#define O5_KEEP_ALL "fxsave64 (%%rsp)\n"
#define O5_BACK_ALL "fxrstor64 (%%rsp)\n"
#endif
#ifdef O5_TASKS
#define O5_CALM_CALL(ctx, fn, push, ...) __asm__ volatile(O5_OVER "push %[c]\n" push "call %P[f]" : : [f] "i"(fn), [c] "r"(ctx), __VA_ARGS__ : "memory", "cc")
#define O5_CALM_MORE 8
#else
#define O5_CALM_CALL(ctx, fn, push, ...) __asm__ volatile(O5_OVER push "call %P[f]" : : [f] "i"(fn), __VA_ARGS__ : "memory", "cc")
#define O5_CALM_MORE 0
#endif
// The same for code that serves any context, as that of the JIT, which is not `C`.
#define O5_CALM_WITH(ctx, fn, arg) __asm__ volatile(O5_OVER "push %[c]\npush %[n]\ncall %P[f]" : : [f] "i"(fn), [c] "r"(ctx), [n] "er"(arg) : "memory", "cc")
// `size` is that of all that is passed.
#define O5_CALM_FN(name, f, size) \
    UNUSED __attribute__((naked, noinline, cold)) static void name(void) { \
        __asm__("push %%rax\npush %%rcx\npush %%rdx\npush %%rsi\npush %%rdi\npush %%r8\npush %%r9\npush %%r10\npush %%r11\n" \
                "push %%rbp\nmov %%rsp,%%rbp\nsub $512,%%rsp\nand $-32,%%rsp\n" O5_KEEP_ALL \
                "mov 88(%%rbp),%%rdi\nmov 96(%%rbp),%%rsi\nmov 104(%%rbp),%%rdx\ncall %P0\n" O5_BACK_ALL \
                "mov %%rbp,%%rsp\npop %%rbp\npop %%r11\npop %%r10\npop %%r9\npop %%r8\npop %%rdi\npop %%rsi\npop %%rdx\npop %%rcx\npop %%rax\nret %1" \
                : : "i"(f), "i"(O5_RED + (size))); \
    }
// Others happen often enough that all this would take too long. They do without vector
// registers, and save those they need by themselves; with Clang all but those that their
// arguments are in.
#define O5_SPARE __attribute__((noinline, no_caller_saved_registers, target("general-regs-only")))
#ifdef __clang__
#define O5_SPARE_CALL(fn, di, si, dx) do { \
    u64 di_ = (u64)(di), si_ = (u64)(si), dx_ = (u64)(dx); \
    __asm__ volatile(O5_OVER "call %P[f]" O5_UNDER : "+D"(di_), "+S"(si_), "+d"(dx_) : [f] "i"(fn) : "memory", "cc"); \
} while (0)
#define O5_SPARE_CALL2(fn, di, si) O5_SPARE_CALL(fn, di, si, 0)
#define O5_SPARE_CALL1(fn, di) O5_SPARE_CALL(fn, di, 0, 0)
#else
#define O5_SPARE_CALL(fn, di, si, dx) __asm__ volatile(O5_OVER "call %P0" O5_UNDER : : "i"(fn), "D"(di), "S"(si), "d"(dx) : "memory", "cc")
#define O5_SPARE_CALL2(fn, di, si) __asm__ volatile(O5_OVER "call %P0" O5_UNDER : : "i"(fn), "D"(di), "S"(si) : "memory", "cc")
#define O5_SPARE_CALL1(fn, di) __asm__ volatile(O5_OVER "call %P0" O5_UNDER : : "i"(fn), "D"(di) : "memory", "cc")
#endif
UNUSED COLD static void o5_more_with(up n, O5 *c) { o5_more(c, n); }
O5_CALM_FN(o5_more_with_calm, o5_more_with, 16)
#ifdef O5_TASKS
#define o5_more_calm o5_more_with_calm
#else
UNUSED COLD static void o5_more_one(up n) { o5_more(C, n); }
O5_CALM_FN(o5_more_calm, o5_more_one, 8)
#endif
#else
#define O5_SPARE __attribute__((noinline))
#endif
#if defined O5_HEAP_ENDS && defined __x86_64__ && !defined __clang__
// Where nothing can be added to the heap this never returns. Called like this the C compiler sees no
// call: a function that only asks for memory need not keep its values for one.
__attribute__((noreturn, noinline, cold, force_align_arg_pointer)) UNUSED static void o5_no_more(void) { o5_more(C, 0); }
#endif
INL void o5_more_here(O5 *c, up n) {
#if defined O5_HEAP_ENDS && defined __x86_64__ && !defined __clang__
    // What was printed before goes out there, so all of it has to be in memory.
    __asm__ volatile("call %P0" : : "i"(o5_no_more) : "memory");
    __builtin_unreachable();
#endif
#ifdef O5_CALM
    if (O5_CALM_MORE || O5_ONE(c)) { O5_CALM_CALL(c, o5_more_calm, "push %[n]\n", [n] "er"(n)); return; }
#endif
    o5_more(c, n);
}

#ifdef __wasm__
// Nothing there gives the upper half of a product, and what C calls for it makes all 128
// bits, for each multiplication. Two numbers of 32 bits never need them.
COLD static int o5_mulu_far(u64 a, u64 b, u64 most) {
    // On paper. When both have an upper half, it is too much anyway.
    u64 low = (a & 0xFFFFFFFF) * (b & 0xFFFFFFFF), upper = a >> 32 ? (a >> 32) * (b & 0xFFFFFFFF) : (b >> 32) * a;
    upper += low >> 32;
    return (a >> 32 && b >> 32) || upper >> 32 || a * b > most;
}
COLD static int o5_mul_far(i64 a, i64 b) { return o5_mulu_far(a < 0 ? -(u64)a : (u64)a, b < 0 ? -(u64)b : (u64)b, INT64_MAX + (u64)((a ^ b) < 0)); }
INL int o5_mul_over(i64 a, i64 b, i64 *r) { *r = (i64)((u64)a * (u64)b); return UNLIKELY(a != (int32_t)a || b != (int32_t)b) && o5_mul_far(a, b); }
INL int o5_mulu_over(u64 a, u64 b, u64 *r) { *r = a * b; return UNLIKELY((a | b) >> 32) && o5_mulu_far(a, b, UINT64_MAX); }
#else
#define o5_mul_over __builtin_mul_overflow
#define o5_mulu_over __builtin_mul_overflow
#endif
// The room for `n` elements. A size that does not fit in 64 bits is one that no
// heap has, instead of a small one.
INL up o5_size(i64 n, i64 elem) {
#if O5_SMALL
    return UNLIKELY((u64)n > (u64)(0x40000000 / (int)elem)) ? 0x7FFFFFF0 : ROUND8((up)n * (up)elem);
#else
    i64 size;
    return UNLIKELY(o5_mul_over(n, elem, &size)) ? 1ull << 62 : ROUND8(size);
#endif
}
// `n` is the payload size, a multiple of 8 and not 0. Contents are undefined.
INL void *o5_alloc_sure(O5 *c, u64 type, up n) {
    up at = c->top;
    c->top = at + n + 8;
    *(u64 *)at = MKHDR(type, n);
    return (void *)(at + 8);
}
// The first of several one behind the other, which take `all` bytes: for those that
// follow there is enough then, and `o5_alloc_sure` does not look again.
INL void *o5_alloc_for(O5 *c, u64 type, up n, up all) {
    up at = c->top;
#if O5_SMALL
    if (UNLIKELY(all > c->lim - at)) o5_more(c, all);
#else
    // No size is so large that this could go past the end of all addresses.
    if (UNLIKELY(at + all > c->lim)) o5_more_here(c, all);
#endif
    return o5_alloc_sure(c, type, n);
}
INL void *o5_alloc(O5 *c, u64 type, up n) { return o5_alloc_for(c, type, n, n + 8); }
// The same as a call, for where it does not have to be as fast as it can. `h` is the
// header, and that says how large it is: no program writes down one of 4 GB.
INL void *o5_new(O5 *c, u64 h) {
    up at = c->top, n = (uint32_t)h + 8;
#if O5_SMALL
    if (UNLIKELY(n > c->lim - at)) o5_more(c, n);
#else
    if (UNLIKELY(at + n > c->lim)) o5_more_here(c, n);
#endif
    c->top = at + n;
    *(u64 *)at = h;
    return (void *)(at + 8);
}
UNUSED static __attribute__((noinline)) void *o5_new_in(O5 *c, u64 h) { return o5_new(c, h); }
UNUSED static __attribute__((noinline)) void *o5_new_one(u64 h) { return o5_new(C, h); }
// A header in half as many bits, when it is one of a usual size.
#define O5_HALF(type, n) ((uint32_t)(type) << 16 | (uint32_t)(n))
#define O5_WHOLE(x) (((u64)(x) << 32 | (x)) & MKHDR(0x7FFF, 0xFFFF))
#ifdef O5_LEAN
// With `--small` this makes every object that is not written out in the program.
static __attribute__((noinline)) void *o5_object(u64 type, up n) {
    u64 *at = (u64 *)C->top;
    up end = (up)at + n + 8;
    if (UNLIKELY(end > C->lim)) { o5_more_here(C, n + 8); }
    C->top = end;
    *at = MKHDR(type, n);
    return at + 1;
}
#define o5_alloc(c, type, n) o5_object(type, n)
UNUSED static __attribute__((noinline)) void *o5_new_half(uint32_t h) { return o5_object(h >> 16, h & 0xFFFF); }
// The room for elements. Of more than that there is no heap.
INL up o5_elems(i64 n, i64 elem) {
    if (UNLIKELY((u64)n >> 48)) o5_more_here(C, 1ull << 62);
    return ROUND8(n * elem);
}
#define O5_ASK(n) o5_elems(n, 1)
#else
#define O5_ASK(n) (void)0
UNUSED static __attribute__((noinline)) void *o5_new_half(uint32_t h) { return o5_new(C, O5_WHOLE(h)); }
#endif
INL void *o5_alloc_new(O5 *c, u64 type, up n) {
    if (!O5_ONE(c)) return o5_new_in(c, MKHDR(type, n));
    return n < 0x10000 ? o5_new_half(O5_HALF(type, n)) : o5_new_one(MKHDR(type, n));
}

// ---- Large constants, laid out elsewhere ----

// Copies of objects, one behind the other as in a heap. References between them
// count from where they start and have this bit set, which no address has.
#define O5_INSIDE (1ull << 62)
INL u64 o5_inside(u64 v, up at) { return v & O5_INSIDE ? v - O5_INSIDE + at : v; }
typedef u64 __attribute__((may_alias)) O5Bits;
// Turns the references inside of `n` bytes at `d` into addresses, as if they
// were at `at`.
UNUSED static void o5_settle(const O5Type *types, u8 *d, up n, up at) {
    for (up i = 0; i < n;) {
        u64 h = *(O5Bits *)(d + i);
        up words = HDR_SIZE(h) / 8;
        O5Bits *w = (O5Bits *)(d + i + 8);
        O5Type t = types[HDR_TYPE(h)];
        if (t.refs)
            for (up j = 0; j < words; j += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    up k = j + __builtin_ctzll(bits);
                    if (k < words) w[k] = o5_inside(w[k], at);
                }
        i += words * 8 + 8;
    }
}

// A large constant of the program: `skip` words that are not objects, then the
// objects. Copies those to the heap; gives where the places in it count from.
typedef union { u64 u; O5_WORD void *p; } O5Cell;
static up o5_table_copy(O5 *c, const O5Cell *k, up skip, up size) {
    up at = c->top, n = size - skip * 8;
    if (UNLIKELY(n > c->lim - at)) o5_more(c, n);
    c->top = at + n;
    memcpy((void *)at, k + skip, n);
    at -= skip * 8;
    o5_settle(TYPES(c), (u8 *)at + skip * 8, n, at);
    return at;
}
// The first word refers to the value itself.
UNUSED static void *o5_table(O5 *c, const O5Cell *k, up size) { return (void *)(up)o5_inside(k->u, o5_table_copy(c, k, 1, size)); }

// ---- Regions: what `mem` gives back ----

#ifdef O5_LEAN
static __attribute__((noinline)) void o5_note(O5 *c, void **slot) {
    O5Noted *n = c->notes;
    // Every region needs an entry of its own for a slot.
    if ((up)n >= c->mark && n->slot == slot) return;
    up at = c->top;
    if (UNLIKELY(at + sizeof *n > c->lim)) o5_more_here(c, sizeof *n);
    c->top = at + sizeof *n;
    *(O5Noted *)at = (O5Noted){slot, n};
    c->notes = (O5Noted *)at;
}
#else
COLD static void o5_note_grow(O5 *c) {
    // Drop duplicates first: a loop often stores to the same few slots.
    up from = c->reg_n ? c->regs[c->reg_n - 1].log : 0, n = from;
    for (up i = from; i < c->log_n; i++) {
        if (i + 1 < c->log_n && c->log[i] == c->log[i + 1]) continue;
        c->log[n++] = c->log[i];
    }
    c->log_n = n;
    if (n * 2 >= c->log_cap) {
        c->log_cap = c->log_cap ? c->log_cap * 2 : 64;
        c->log = o5_space(c->log, c->log_cap * sizeof *c->log);
    }
}
#ifdef O5_CALM
UNUSED COLD static void o5_note_grow_with(up n, O5 *c) { (void)n; o5_note_grow(c); }
O5_CALM_FN(o5_note_grow_calm, o5_note_grow_with, 16)
#endif
O5_SPARE static void o5_note(O5 *c, void **slot) {
#ifdef O5_HAS_mcu_on
    if (c->busy) {
        if ((up)*slot >= c->base && (up)*slot < c->end) o5_trap(c, 0, "an interrupt handler can only change numbers: what it makes is gone when it returns");
        return;
    }
#endif
    // Every region needs an entry of its own for a slot.
    if (c->reg_n && c->log_n > c->regs[c->reg_n - 1].log && c->log[c->log_n - 1] == slot) return;
#ifdef O5_CALM
    if (c->log_n == c->log_cap) O5_CALM_WITH(c, o5_note_grow_calm, 0);
#else
    if (c->log_n == c->log_cap) o5_note_grow(c);
#endif
    c->log[c->log_n++] = slot;
}
#endif
#if defined O5_CALM && !defined O5_TASKS
UNUSED O5_SPARE static void o5_note_one(void **slot) { o5_note(C, slot); }
#endif
// Without anything that a call usually brings: it does not even move the stack there.
INL void o5_note_here(O5 *c, void **slot) {
#ifdef O5_CALM
#ifdef O5_TASKS
    O5_SPARE_CALL2(o5_note, c, slot);
    return;
#else
    if (O5_ONE(c)) { O5_SPARE_CALL1(o5_note_one, slot); return; }
#endif
#endif
    o5_note(c, slot);
}

// Whether a place is older than the innermost region. Objects that lie where the program is
// have lower addresses than the heap, but on Windows nobody knows.
#if defined _WIN32 && defined O5_BARE
#define O5_OLDER(c, slot) (c->mark && (up)(slot) - c->mark >= c->top - c->mark)
#else
#define O5_OLDER(c, slot) ((up)(slot) < c->mark)
#endif
// Every store of a reference into an object.
INL void o5_set(O5 *c, void **slot, void *v) {
    *slot = v;
#ifndef O5_NO_REGIONS
    if (UNLIKELY(O5_OLDER(c, slot))) o5_note_here(c, slot);
#endif
}
// The same as a call, for where it hardly matters: it takes far less room.
UNUSED static __attribute__((noinline)) void o5_set_in(O5 *c, void **slot, void *v) { o5_set(c, slot, v); }
UNUSED static __attribute__((noinline)) void o5_set_one(void **slot, void *v) { o5_set(C, slot, v); }
#ifndef O5_NO_REGIONS
#define o5_set_far(c, slot, v) (O5_ONE(c) ? o5_set_one(slot, v) : o5_set_in(c, slot, v))
#else
#define o5_set_far(c, slot, v) o5_set(c, slot, v)
#endif
// The same for the words of a map, which are not always references: the C
// compiler may take it that a `void *` and a `u64` are never the same place.
INL void o5_set_word(O5 *c, u64 *slot, u64 v) {
    *slot = v;
#ifndef O5_NO_REGIONS
    if (UNLIKELY((up)slot < c->mark)) o5_note_here(c, (void **)slot);
#endif
}
// The same for a global, wherever the linker put it.
INL void o5_set_sta(O5 *c, void **slot, void *v) {
    *slot = v;
#ifndef O5_NO_REGIONS
    if (UNLIKELY(c->mark)) o5_note_here(c, slot);
#endif
}

#ifdef O5_HAS_mcu_on
#define O5_NOT_BUSY(c) if (c->busy) return
#else
#define O5_NOT_BUSY(c)
#endif
#ifdef O5_LEAN
UNUSED static void o5_mem_begin(O5 *c) {
    up at = c->top;
    if (UNLIKELY(at + sizeof(O5Region) > c->lim)) o5_more_here(c, sizeof(O5Region));
    *(O5Region *)at = (O5Region){c->mark, c->notes};
    at += sizeof(O5Region);
    if (!c->mark) c->first = at;
    c->top = c->mark = at;
}
#else
UNUSED static void o5_mem_begin(O5 *c) {
    O5_NOT_BUSY(c);
    if (c->reg_n == c->reg_cap) {
        c->reg_cap = c->reg_cap ? c->reg_cap * 2 : 16;
        c->regs = o5_space(c->regs, c->reg_cap * sizeof *c->regs);
    }
    c->regs[c->reg_n++] = (O5Region){c->mark, c->log_n};
    c->mark = c->top;
}
#endif

#define FORWARDED (1ull << 63)
// Any word that is a reference, whatever the rest of the code takes it for.
typedef struct { O5_WORD void *v; } __attribute__((may_alias)) O5Word;

#ifdef O5_LEAN
// What stays is copied behind the last object, and lies `by` bytes further down in the end.
typedef struct { up mark, top, to, by; } O5Move;
static void o5_move_room(O5Move *m, up n) {
    if (UNLIKELY(m->to + n > C->lim)) { C->top = m->to; o5_more(C, n); }
}
static __attribute__((noinline)) void *o5_forward(O5Move *m, void *p) {
    if ((up)p - m->mark >= m->top - m->mark) return p;
    u64 h = HDR(p);
    if (!(h & FORWARDED)) {
        up n = HDR_SIZE(h) + 8, to = m->to;
        o5_move_room(m, n);
        memcpy((void *)to, (u64 *)p - 1, n);
        h = HDR(p) = FORWARDED | (to - m->by + 8);
        m->to = to + n;
    }
    return (void *)(up)(h & ~FORWARDED);
}
// Ends the innermost region. `roots` are the outer locals it may have set.
static void o5_mem_end(O5 *c, void **roots, i64 n) {
    static O5Move m;
    O5Region *r = (O5Region *)c->mark - 1;
    up outer = r->mark;
    m = (O5Move){c->mark, c->top, c->top, c->top - (up)r};
    for (i64 i = 0; i < n; i++) roots[i] = o5_forward(&m, roots[i]);
    // A slot can be there more than once. So its new address first stays in the space
    // above `top`, which `o5_forward` leaves alone.
    for (O5Noted *x = c->notes; (up)x >= m.mark; x = x->next) {
        O5Word *slot = (O5Word *)x->slot;
        if ((up)slot->v - m.mark < m.top - m.mark) slot->v = (u8 *)o5_forward(&m, slot->v) + m.by;
    }
    for (up at = m.top; at < m.to;) {
        u64 h = *(u64 *)at;
        O5Type t = TYPES(c)[HDR_TYPE(h)];
        O5Word *w = (O5Word *)(at + 8);
        at += HDR_SIZE(h) + 8;
        if (t.refs)
            for (; (up)w < at; w += t.stride)
                for (up k = 0; k < t.stride; k++) if (t.refs >> k & 1) w[k].v = o5_forward(&m, w[k].v);
    }
    // The region around this one still has to know about slots older than itself, and pass
    // that on: the value may belong further out.
    O5Noted *kept = r->notes;
    // Not when `outer` is 0: then nothing is.
    void **last = (up)kept > outer - 1 ? kept->slot : 0;
    for (O5Noted *x = c->notes; (up)x >= m.mark; x = x->next) {
        O5Word *slot = (O5Word *)x->slot;
        if ((up)slot->v - m.top < m.to - m.top) slot->v = (u8 *)slot->v - m.by;
        if (outer && (up)slot->v >= c->first && ((up)slot < outer || (up)slot >= c->end) && (void **)slot != last) {
            o5_move_room(&m, sizeof *x);
            *(O5Noted *)m.to = (O5Noted){last = (void **)slot, kept};
            kept = (O5Noted *)(m.to - m.by);
            m.to += sizeof *x;
        }
    }
    c->notes = kept;
    c->mark = outer;
    c->top = m.to - m.by;
#ifdef __x86_64__
    // This goes down, so what overlaps is no matter: `memmove` would be there for this alone.
    n = m.to - m.top;
    __asm__ volatile("rep movsb" : "+D"(r), "+S"(m.top), "+c"(n) : : "memory");
#else
    memmove(r, (void *)m.top, m.to - m.top);
#endif
}
#else
typedef struct { O5 *c; up mark, top, to; } O5Move;

// Copies the object above the region once and returns where it will end up.
static void *o5_forward(O5Move *m, void *p) {
    if ((up)p - m->mark >= m->top - m->mark) return p;
    u64 h = HDR(p);
    if (h & FORWARDED) return (void *)(up)(h & ~FORWARDED);
    up n = HDR_SIZE(h) + 8;
    if (UNLIKELY(n > m->c->lim - m->to)) { m->c->top = m->to; o5_more(m->c, n); }
    memcpy((void *)m->to, (u64 *)p - 1, n);
    void *at = (void *)(m->to - m->top + m->mark + 8);
    m->to += n;
    HDR(p) = FORWARDED | (up)at;
    return at;
}

// Ends the innermost region. `roots` are the outer locals it may have set.
static void o5_mem_end(O5 *c, void **roots, i64 n) {
    O5_NOT_BUSY(c);
#ifdef O5_HAS_mcu_on
    // An interrupt handler may use what moves here.
    uint32_t was = o5_quiet();
#endif
    O5Region r = c->regs[--c->reg_n];
    O5Move m = {c, c->mark, c->top, c->top};
    c->moving = 1;
    for (i64 i = 0; i < n; i++) roots[i] = o5_forward(&m, roots[i]);
    // A slot can be in the log more than once. So its new address first stays in
    // the space above `top`, which `o5_forward` leaves alone.
    up kept = r.log, by = m.top - m.mark;
    // Where the outermost of the regions around this one starts.
    up first = c->reg_n > 1 ? c->regs[1].mark : r.mark;
    for (up i = r.log; i < c->log_n; i++) {
        O5Word *slot = (O5Word *)c->log[i];
        if ((up)slot->v - m.mark < by) slot->v = (u8 *)o5_forward(&m, slot->v) + by;
    }
    for (up i = r.log; i < c->log_n; i++) {
        O5Word *slot = (O5Word *)c->log[i];
        if ((up)slot->v - m.top < m.to - m.top) slot->v = (u8 *)slot->v - by;
        // The region around this one still has to know about slots older than
        // itself, and pass that on: the value may belong further out.
        if (r.mark && (up)slot->v >= first && ((up)slot < r.mark || (up)slot >= c->end)) c->log[kept++] = (void **)slot;
    }
    c->log_n = kept;
    for (up at = m.top; at < m.to;) {
        u64 h = *(u64 *)at;
        up size = HDR_SIZE(h);
        O5Type t = TYPES(c)[HDR_TYPE(h)];
        if (t.refs) {
            O5Word *w = (O5Word *)(at + 8);
            for (up i = 0; i < size / 8; i += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    up k = i + __builtin_ctzll(bits);
                    if (k < size / 8) w[k].v = o5_forward(&m, w[k].v);
                }
        }
        at += size + 8;
    }
    up live = m.to - m.top;
    if (live) memmove((void *)m.mark, (void *)m.top, live);
    c->top = m.mark + live;
    c->mark = r.mark;
    c->moving = 0;
#ifdef O5_HAS_mcu_on
    o5_unquiet(was);
#endif
}
#endif

typedef struct { void *p; u64 h; } O5Seen;
// `away`: copies of objects that all tasks share, by a hash of their address.
typedef struct { O5Seen *v; up n, cap, from; void **away; up away_n, away_cap; } O5Copy;
#ifdef O5_GROWS
static O5Copy *o5_copying;
#if defined O5_HAS_snd_play || defined O5_HAS_snd_samples
#define O5_SOUNDS_MOVE(by) snd_moved(by)
static void snd_moved(up by);
#else
#define O5_SOUNDS_MOVE(by) (void)0
#endif
// The blocks at the end of the heap are `by` bytes further on: so is all that they know
// of each other, and what refers to them.
static void o5_keep_up(O5 *c, up by) {
    for (up at = c->lim; at < c->end; at = *(up *)at & ~(up)1) *(up *)at += by;
#ifndef O5_LEAN
    if (c->log) c->log = (void ***)((u8 *)c->log + by);
    if (c->regs) c->regs = (O5Region *)((u8 *)c->regs + by);
#endif
    if (o5_copying && o5_copying->v) o5_copying->v = (O5Seen *)((u8 *)o5_copying->v + by);
    O5_SOUNDS_MOVE(by);
    o5_kept_by += by;
}
#endif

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
// The address of an object of the program that is needed several times: in a register, as an
// address in each instruction takes more room. C compilers would put it back there.
#ifdef __wasm__
#define O5_HELD(p) (p)
#else
#define O5_HELD(p) ({ void *p_ = (p); __asm__("" : "+r"(p_)); p_; })
#endif
// Arrays of the program that lie beside its constants, and still can change.
#ifndef O5_PLACED
#define O5_PLACED(p) 0
#endif
// In the kind of a map: looking something up leaves no note in it.
#define KEEP_STILL 4
// Where the copy of a shared object is noted: nothing may be written to it.
static void **o5_far(O5Copy *s, void *p) {
    if (s->away_n * 2 >= s->away_cap) {
        void **old = s->away;
        up n = s->away_cap;
        s->away_cap = n ? n * 2 : 64;
        s->away = o5_zeros(s->away_cap, 16);
        s->away_n = 0;
        for (up i = 0; i < n; i++) if (old[i * 2]) *o5_far(s, old[i * 2]) = old[i * 2 + 1];
        free(old);
    }
    up i = ((up)p >> 3) * 0x9E3779B97F4A7C15ull >> 32;
    for (;; i++) {
        void **e = &s->away[(i & s->away_cap - 1) * 2];
        if (!*e) { *e = p; s->away_n++; }
        if (*e == p) return e + 1;
    }
}

static void *o5_copy_one(O5 *c, O5Copy *s, void *p) {
    if (!p || ((up)p > s->from && (up)p < c->top)) return p;
    int away = (up)p - c->base >= c->end - c->base && !O5_PLACED(p);
    // Constants of the program never change.
    if (away && !(o5_frozen && o5_is_frozen((up)p))) return p;
    u64 h = HDR(p);
    if (h & FORWARDED) return (void *)(up)(h & ~FORWARDED);
    if (HDR_TYPE(h) == T_STR) return p;
    void **note = away ? o5_far(s, p) : 0;
    if (note && *note) return *note;
    void *q = o5_alloc(c, HDR_TYPE(h), HDR_SIZE(h));
    memcpy(q, p, HDR_SIZE(h));
    if (away) {
        *note = q;
        if (HDR_TYPE(h) == T_MAP) *(iw *)((u8 *)q + O5_MAP_KIND) &= ~KEEP_STILL;
        return q;
    }
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 32; s->v = o5_space(s->v, s->cap * sizeof *s->v); }
    s->v[s->n++] = (O5Seen){p, h};
    HDR(p) = FORWARDED | (up)q;
    return q;
}

// `|x|`: a copy of everything reachable, with sharing and cycles intact.
// Strings never change, so they are shared.
UNUSED static void *o5_copy(O5 *c, void *root) {
    O5Copy s = {.from = c->top};
#ifdef O5_GROWS
    o5_copying = &s;
#endif
    c->moving = 1;
    void *result = o5_copy_one(c, &s, root);
    for (up at = s.from; at < c->top; at += HDR_SIZE(*(u64 *)at) + 8) {
        up words = HDR_SIZE(*(u64 *)at) / 8;
        O5Type t = TYPES(c)[HDR_TYPE(*(u64 *)at)];
        O5Word *w = (O5Word *)(at + 8);
        if (t.refs)
            for (up i = 0; i < words; i += t.stride)
                for (u64 bits = t.refs; bits; bits &= bits - 1) {
                    up k = i + __builtin_ctzll(bits);
                    if (k < words) w[k].v = o5_copy_one(c, &s, w[k].v);
                }
    }
    for (up i = 0; i < s.n; i++) HDR(s.v[i].p) = s.v[i].h;
    c->moving = 0;
#ifdef O5_GROWS
    o5_copying = 0;
#endif
    free(s.v);
    free(s.away);
    return result;
}

// ---- Integers and numbers ----

#define O5_ARITH(name, builtin) \
    INL i64 name(O5 *c, uint32_t pos, i64 a, i64 b) { i64 r; if (UNLIKELY(builtin(a, b, &r))) o5_ovf(c, pos); return r; }
O5_ARITH(o5_add, __builtin_add_overflow)
O5_ARITH(o5_sub, __builtin_sub_overflow)
O5_ARITH(o5_mul, o5_mul_over)
INL i64 o5_div(O5 *c, uint32_t pos, i64 a, i64 b) {
    if (UNLIKELY(b == 0)) o5_div0(c, pos);
    if (UNLIKELY(b == -1)) return o5_sub(c, pos, 0, a);
    return a / b;
}
INL i64 o5_rem(O5 *c, uint32_t pos, i64 a, i64 b) {
    if (UNLIKELY(b == 0)) o5_div0(c, pos);
    return b == -1 ? 0 : a % b;
}
INL i64 o5_shl(i64 a, i64 b) { return (u64)b < 64 ? (i64)((u64)a << b) : 0; }
INL i64 o5_shr(i64 a, i64 b) { return (u64)b < 64 ? a >> b : a >> 63; }
// How many values `a..b by k` has.
UNUSED static i64 o5_steps(O5 *c, uint32_t pos, i64 a, i64 b, i64 k, i64 incl) {
    if (UNLIKELY(!k)) o5_trap(c, pos, "a step of 0 never ends");
    if (k > 0 ? a > b : a < b) return 0;
    u64 span = k > 0 ? (u64)b - (u64)a : (u64)a - (u64)b, step = k > 0 ? (u64)k : -(u64)k;
    if (!span && !incl) return 0;
    u64 n = (span - !incl) / step;
    return n < INT64_MAX ? (i64)n + 1 : INT64_MAX;
}
INL i64 o5_n2i(O5 *c, uint32_t pos, double v) {
    if (UNLIKELY(!(v > -9223372036854777856.0 && v < 9223372036854775808.0))) o5_badint(c, pos, v);
    return (i64)v;
}
INL u64 o5_bits(double v) { u64 u; memcpy(&u, &v, 8); return u; }
INL double o5_unbits(u64 u) { double v; memcpy(&v, &u, 8); return v; }

// An optional number, bool or enum that is there. Null is the one that is not.
UNUSED static void *o5_box(O5 *c, u64 v) { u64 *p = o5_alloc(c, T_RAW, 8); *p = v; return p; }
UNUSED INL void *o5_some(O5 *c, uint32_t pos, void *p) { if (UNLIKELY(!p)) o5_null(c, pos); return p; }
UNUSED INL void o5_has(O5 *c, uint32_t pos, iw has) { if (UNLIKELY(!has)) o5_null(c, pos); }
// The same for a `u64`, which has the bits of an `i64`.
#define O5_ARITHU(name, builtin) \
    INL i64 name(O5 *c, uint32_t pos, i64 a, i64 b) { u64 r; if (UNLIKELY(builtin((u64)a, (u64)b, &r))) o5_ovf(c, pos); return (i64)r; }
O5_ARITHU(o5_addu, __builtin_add_overflow)
O5_ARITHU(o5_subu, __builtin_sub_overflow)
O5_ARITHU(o5_mulu, o5_mulu_over)
INL i64 o5_divu(O5 *c, uint32_t pos, i64 a, i64 b) { if (UNLIKELY(!b)) o5_div0(c, pos); return (i64)((u64)a / (u64)b); }
INL i64 o5_remu(O5 *c, uint32_t pos, i64 a, i64 b) { if (UNLIKELY(!b)) o5_div0(c, pos); return (i64)((u64)a % (u64)b); }
INL i64 o5_shru(i64 a, i64 b) { return (u64)b < 64 ? (i64)((u64)a >> b) : 0; }
INL i64 o5_n2u(O5 *c, uint32_t pos, double v) {
    if (UNLIKELY(!(v > -1.0 && v < 18446744073709551616.0))) o5_badu64(c, pos, v);
    return (i64)(u64)v;
}
// Whether `v` fits in a type that goes from `lo` to `hi`; `what` is its name.
#if defined O5_LEAN && !defined O5_TERSE
O5_FAILS o5_unfit(O5 *c, uint32_t pos, i64 v, const char *what) {
    o5_place(c, pos);
    o5_err_num(v, " does not fit in ");
    o5_err(what);
    o5_err("\n");
    _exit(1);
}
#else
O5_FAILS o5_unfit(O5 *c, uint32_t pos, i64 v, const char *what) { o5_trapf(c, pos, "%lld does not fit in %s", (long long)v, what); }
#endif
#if defined O5_LEAN && !defined O5_TERSE
O5_FAILS o5_unfitu(O5 *c, uint32_t pos, i64 v, const char *what) {
    char b[24];
    int n = o5_digits(b + sizeof b, (u64)v);
    o5_place(c, pos);
    o5_put(2, b + sizeof b - n, n);
    o5_err(" does not fit in ");
    o5_err(what);
    o5_err("\n");
    _exit(1);
}
#else
O5_FAILS o5_unfitu(O5 *c, uint32_t pos, i64 v, const char *what) { o5_trapf(c, pos, "%llu does not fit in %s", (unsigned long long)v, what); }
#endif
INL i64 o5_fit(O5 *c, uint32_t pos, i64 v, i64 lo, i64 hi, const char *what) {
    if (UNLIKELY((u64)v - (u64)lo > (u64)hi - (u64)lo)) o5_unfit(c, pos, v, what);
    return v;
}
INL i64 o5_fitu(O5 *c, uint32_t pos, i64 v, i64 hi, const char *what) {
    if (UNLIKELY((u64)v > (u64)hi)) o5_unfitu(c, pos, v, what);
    return v;
}
// The same for what was worked out in a type of at most 32 bits, and was too large for it.
#define O5_ARITH4(name, T, builtin) \
    INL i64 name(O5 *c, uint32_t pos, i64 a, i64 b) { T r; if (UNLIKELY(builtin((T)a, (T)b, &r))) o5_ovf(c, pos); return r; }
O5_ARITH4(o5_add32, int32_t, __builtin_add_overflow)
O5_ARITH4(o5_sub32, int32_t, __builtin_sub_overflow)
O5_ARITH4(o5_mul32, int32_t, __builtin_mul_overflow)
O5_ARITH4(o5_addu32, uint32_t, __builtin_add_overflow)
O5_ARITH4(o5_subu32, uint32_t, __builtin_sub_overflow)
O5_ARITH4(o5_mulu32, uint32_t, __builtin_mul_overflow)
INL i64 o5_in(O5 *c, uint32_t pos, i64 v, i64 lo, i64 hi) {
    if (UNLIKELY((u64)v - (u64)lo > (u64)hi - (u64)lo)) o5_ovf(c, pos);
    return v;
}
INL uint32_t o5_fbits(float v) { union { float f; uint32_t u; } x = {.f = v}; return x.u; }
INL float o5_unfbits(u64 v) { union { uint32_t u; float f; } x = {.u = (uint32_t)v}; return x.f; }
UNUSED INL i64 o5_check(O5 *c, uint32_t pos, i64 i, i64 n) { if (UNLIKELY((u64)i >= (u64)n)) o5_oob(c, pos, i, n); return i; }
#if O5_SMALL
// The same for what is known to fit in one word of a chip: with `s` at the end numbers
// that can be less than 0, with `w` the others.
#define O5_ARITH32(name, T, builtin, op) \
    INL i64 name(O5 *c, uint32_t pos, T a, T b, const char *what) { T r; if (UNLIKELY(builtin(a, b, &r))) o5_unfit(c, pos, (i64)a op (i64)b, what); return r; }
O5_ARITH32(o5_adds, iw, __builtin_add_overflow, +)
O5_ARITH32(o5_subs, iw, __builtin_sub_overflow, -)
O5_ARITH32(o5_muls, iw, __builtin_mul_overflow, *)
O5_ARITH32(o5_addw, uw, __builtin_add_overflow, +)
O5_ARITH32(o5_subw, uw, __builtin_sub_overflow, -)
O5_ARITH32(o5_mulw, uw, __builtin_mul_overflow, *)
INL i64 o5_divs(O5 *c, uint32_t pos, iw a, iw b) { if (UNLIKELY(!b)) o5_div0(c, pos); return a / b; }
INL i64 o5_divw(O5 *c, uint32_t pos, uw a, uw b) { if (UNLIKELY(!b)) o5_div0(c, pos); return a / b; }
INL i64 o5_rems(O5 *c, uint32_t pos, iw a, iw b) { if (UNLIKELY(!b)) o5_div0(c, pos); return a % b; }
INL i64 o5_remw(O5 *c, uint32_t pos, uw a, uw b) { if (UNLIKELY(!b)) o5_div0(c, pos); return a % b; }
INL i64 o5_fits(O5 *c, uint32_t pos, iw v, iw lo, iw hi, const char *what) {
    if (UNLIKELY((uw)v - (uw)lo > (uw)hi - (uw)lo)) o5_unfit(c, pos, v, what);
    return v;
}
INL i64 o5_fitw(O5 *c, uint32_t pos, uw v, uw lo, uw hi, const char *what) {
    if (UNLIKELY(v - lo > hi - lo)) o5_unfit(c, pos, v, what);
    return v;
}
UNUSED INL i64 o5_inw(O5 *c, uint32_t pos, iw v, iw lo, iw hi) {
    if (UNLIKELY((uw)v - (uw)lo > (uw)hi - (uw)lo)) o5_ovf(c, pos);
    return v;
}
UNUSED INL i64 o5_checkw(O5 *c, uint32_t pos, i64 i, uw n) { if (UNLIKELY((uw)i >= n)) o5_oob(c, pos, i, n); return i; }
#endif

// ---- Strings ----

#define STR_SIZE(n) ROUND8((up)(n) + 9)
#ifdef O5_LEAN
// Only zeros: that takes no room in the file, and nobody asks for the header of a constant.
static struct { u64 h; i64 n; u8 b[8]; } o5_empty_lit;
#else
static struct { u64 h; i64 n; u8 b[8]; } o5_empty_lit = {MKHDR(T_STR, 16), 0, {0}};
#endif
#define O5_EMPTY ((void *)&o5_empty_lit.n)

INL O5Str *o5_str_new(O5 *c, i64 n) {
    up size = STR_SIZE(n);
    O5Str *s = o5_alloc(c, T_STR, size);
    ((u64 *)s)[size / 8 - 1] = 0;
    s->n = n;
    return s;
}
#ifdef O5_LEAN
// With `--small` every text is made in the same two steps, right behind the last object. Pieces
// go there one after the other, the first at `O5_FIRST`: each leaves room for a number behind
// it, so that a check in one place is enough. The end is an object then.
#define O5_FIRST ((u8 *)C->top + 16)
enum { O5_SPARE_ROOM = O5_F >> F_FIX & 1 ? 1024 : 64 };
static __attribute__((noinline)) u8 *o5_lay_next(u8 *to, const void *p, up n) {
    if (UNLIKELY((up)to + n + O5_SPARE_ROOM > C->lim)) o5_more_here(C, n + O5_SPARE_ROOM + ((up)to - C->top));
    // Most are short. The last word may go past the end: there is room, and behind a text or a
    // constant there always are a few bytes more that can be read.
    typedef u64 __attribute__((may_alias, aligned(1))) Eight;
    for (up i = 0; i < n; i += 8) *(Eight *)(to + i) = *(const Eight *)((const u8 *)p + i);
    return to + n;
}
static __attribute__((noinline)) void *o5_text_end(u8 *end) {
    u64 *at = (u64 *)C->top;
    up n = end - (u8 *)(at + 2), size = STR_SIZE(n);
    // Nothing takes no room, and may be where there is none.
    if (!n) return O5_EMPTY;
    // Up to eight bytes, and there is room behind them.
    memset(end, 0, 8);
    at[0] = MKHDR(T_STR, size);
    at[1] = n;
    C->top = (up)at + size + 8;
    return at + 1;
}
UNUSED static void *o5_str(O5 *c, const void *p, i64 n) { (void)c; return o5_text_end(o5_lay_next(O5_FIRST, p, n)); }
#else
static void *o5_str(O5 *c, const void *p, i64 n) {
    if (!n) return O5_EMPTY;
    O5Str *s = o5_str_new(c, n);
    memcpy(s->b, p, n);
    return s;
}
#endif
static __attribute__((noinline, pure)) int o5_same_bytes(const O5Str *x, const O5Str *y) {
#ifdef O5_LEAN
    // Whole words, as texts are padded with zeros, and their lengths are in the first.
    const u64 *a = (const u64 *)x, *b = (const u64 *)y;
    for (i64 n = x->n + 8; n > 0; n -= 8) if (*a++ != *b++) return 0;
#else
    if (x->n > 64) return !memcmp(x->b, y->b, x->n);
    const u64 *p = (const u64 *)x->b, *q = (const u64 *)y->b;
    for (iw n = x->n; n > 0; n -= 8) if (*p++ != *q++) return 0;
#endif
    return 1;
}
INL int o5_str_eq(void *a, void *b) {
    O5Str *x = a, *y = b;
    // With a short constant it is a comparison or two, and all others are far more code.
    // Then nobody asks whether it is the same place either: a constant that is only
    // compared does not have to be in the program.
    int brief = __builtin_constant_p(y->n) && y->n <= 16 || __builtin_constant_p(x->n) && x->n <= 16;
#ifdef O5_LEAN
    if (!brief) return o5_same_bytes(x, y);
#endif
    if (!brief && x == y) return 1;
    if (x->n != y->n) return 0;
    if (!brief) return o5_same_bytes(x, y);
    // Texts are padded with zeros to whole words.
    const u64 *p = (const u64 *)x->b, *q = (const u64 *)y->b;
    for (iw n = x->n; n > 0; n -= 8) if (*p++ != *q++) return 0;
    return 1;
}
UNUSED static i64 o5_str_cmp(void *a, void *b) {
    O5Str *x = a, *y = b;
    int r = memcmp(x->b, y->b, x->n < y->n ? x->n : y->n);
    return r ? r : (x->n > y->n) - (x->n < y->n);
}
UNUSED static void *o5_str_slice(O5 *c, uint32_t pos, void *p, i64 a, i64 b) {
    O5Str *s = p;
    if (UNLIKELY((u64)b > LEN(s))) o5_oob(c, pos, b, s->n);
    if (UNLIKELY((u64)a > (u64)b)) o5_oob(c, pos, a, b);
    return a == 0 && b == s->n ? p : o5_str(c, s->b + a, b - a);
}

UNUSED INL i64 o5_byte(O5 *c, uint32_t pos, void *p, i64 i) {
    O5Str *s = p;
    if (UNLIKELY((u64)i >= LEN(s))) o5_oob(c, pos, i, s->n);
    return s->b[i];
}
#if O5_SMALL
UNUSED INL i64 o5_bytew(O5 *c, uint32_t pos, void *p, i64 i) {
    O5Str *s = p;
    if (UNLIKELY((uw)i >= (uw)s->n)) o5_oob(c, pos, i, s->n);
    return s->b[(uw)i];
}
#endif
UNUSED static void *o5_cat(O5 *c, void *a, void *b) {
    O5Str *x = a, *y = b;
    if (!x->n) return b;
    if (!y->n) return a;
#ifdef O5_LEAN
    return o5_text_end(o5_lay_next(o5_lay_next(O5_FIRST, x->b, x->n), y->b, y->n));
#else
    O5Str *s = o5_str_new(c, x->n + y->n);
    memcpy(s->b, x->b, x->n);
    memcpy(s->b + x->n, y->b, y->n);
    return s;
#endif
}
// A text from a C string, for a function of a C library that gives one.
UNUSED static void *o5_cstr(O5 *c, const char *p) { return p ? o5_str(c, p, (i64)strlen(p)) : O5_EMPTY; }

#ifdef O5_LEAN
// Whether `part` is what `s` has there.
UNUSED static i64 o5_same_at(O5 *c, void *p, void *part, i64 at) {
    O5Str *s = p, *q = part;
    if (at < 0 || at > s->n - q->n) return 0;
    for (iw i = 0; i < q->n; i++) if (s->b[at + i] != q->b[i]) return 0;
    return 1;
}
#endif
// The offset of `part` at or after `from`, or -1.
UNUSED static i64 o5_find(O5 *c, void *p, void *part, i64 from) {
    (void)c;
    O5Str *s = p, *q = part;
#ifdef O5_LEAN
    if (from >= 0) for (; from <= s->n - q->n; from++) if (o5_same_at(c, s, q, from)) return from;
#else
    if (from < 0 || from > s->n) return -1;
    if (!q->n) return from;
    const u8 *at = s->b + from, *end = s->b + s->n - q->n + 1;
    while (at < end && (at = memchr(at, q->b[0], end - at))) {
        if (!memcmp(at, q->b, q->n)) return at - s->b;
        at++;
    }
#endif
    return -1;
}

// Most pieces are short, and calling somebody for those takes longer than the copy.
INL void o5_lay(u8 *to, const u8 *p, up n) {
#if !O5_SMALL && !defined O5_LEAN
    if (n <= 16) {
        if (n >= 8) { u64 a, b; memcpy(&a, p, 8); memcpy(&b, p + n - 8, 8); memcpy(to, &a, 8); memcpy(to + n - 8, &b, 8); }
        else if (n >= 4) { uint32_t a, b; memcpy(&a, p, 4); memcpy(&b, p + n - 4, 4); memcpy(to, &a, 4); memcpy(to + n - 4, &b, 4); }
        else if (n) { u8 a = p[n / 2], b = p[n - 1]; to[0] = p[0]; to[n / 2] = a; to[n - 1] = b; }
        return;
    }
#endif
    memcpy(to, p, n);
}
#ifndef O5_LEAN
// Whether `part` is what `s` has there.
UNUSED static i64 o5_same_at(O5 *c, void *p, void *part, i64 at) {
    (void)c;
    O5Str *s = p, *q = part;
    return at >= 0 && at + q->n <= s->n && !memcmp(s->b + at, q->b, q->n);
}
#endif
// All texts of a list in one, with `by` between them.
UNUSED static void *o5_join(O5 *c, void *list, void *by) {
    O5List *l = list;
    ERef *e = l->d;
    O5Str *gap = by;
    if (l->n == 1) return e[0].v;
#ifdef O5_LEAN
    u8 *at = O5_FIRST;
    for (iw i = 0; i < l->n; i++) {
        if (i) at = o5_lay_next(at, gap->b, gap->n);
        at = o5_lay_next(at, ((O5Str *)e[i].v)->b, ((O5Str *)e[i].v)->n);
    }
    return o5_text_end(at);
#else
    i64 all = l->n ? (l->n - 1) * (i64)gap->n : 0;
    for (iw i = 0; i < l->n; i++) all += ((O5Str *)e[i].v)->n;
    if (!all) return O5_EMPTY;
    O5Str *s = o5_str_new(c, all);
    u8 *to = s->b;
    for (iw i = 0; i < l->n; i++) {
        O5Str *x = e[i].v;
        if (i && gap->n) { o5_lay(to, gap->b, gap->n); to += gap->n; }
        o5_lay(to, x->b, x->n);
        to += x->n;
    }
    return s;
#endif
}

// Text is formatted straight onto the top of the heap. Every part must be
// evaluated before the first o5_f* call.
typedef struct { u8 *b; up n; } O5Buf;
INL u8 *o5_room(O5 *c, O5Buf *f, up more) {
    // Leaves space for the closing NUL and padding.
#ifdef O5_LEAN
    return o5_lay_next(f->b + f->n + more, 0, 0) - more;
#else
    if (UNLIKELY((up)f->b + f->n + more + 16 > c->lim)) o5_more(c, f->n + more + 48);
    return f->b + f->n;
#endif
}
INL O5Buf o5_fbegin(O5 *c) { return (O5Buf){(u8 *)c->top + 16, 0}; }
INL void *o5_fend(O5 *c, O5Buf *f) {
#ifdef O5_LEAN
    // The last piece has left enough room behind it.
    return o5_text_end(f->b + f->n);
#else
    o5_room(c, f, 0);
    up size = STR_SIZE(f->n);
#if O5_SMALL
    memset(f->b + f->n, 0, size - 8 - f->n);
#else
    // Up to eight bytes, and there is room behind them.
    memset(f->b + f->n, 0, 8);
#endif
    ((u64 *)c->top)[0] = MKHDR(T_STR, size);
    ((O5Str *)(c->top + 8))->n = f->n;
    c->top += size + 8;
    return f->b - 8;
#endif
}
INL void o5_ftext(O5 *c, O5Buf *f, const void *p, up n) {
    memcpy(o5_room(c, f, n), p, n);
    f->n += n;
}
INL void o5_fs(O5 *c, O5Buf *f, void *p) { O5Str *s = p; o5_ftext(c, f, s->b, s->n); }
#ifndef O5_BARE
static const char o5_pairs[201] =
    "0001020304050607080910111213141516171819202122232425262728293031323334353637383940414243444546474849"
    "5051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";
// How many digits `v` has.
INL int o5_count(u64 v) {
    static const u64 tens[20] = {0, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000, 10000000000, 100000000000,
        1000000000000, 10000000000000, 100000000000000, 1000000000000000, 10000000000000000, 100000000000000000, 1000000000000000000,
        10000000000000000000ull};
    int n = (64 - __builtin_clzll(v | 1)) * 1233 >> 12;
    return n + (v >= tens[n]);
}
static int o5_digits(char *end, u64 v) {
    char *p = end;
    while (v >= 100) { p -= 2; memcpy(p, o5_pairs + v % 100 * 2, 2); v /= 100; }
    if (v >= 10) { p -= 2; memcpy(p, o5_pairs + v * 2, 2); } else *--p = '0' + v;
    return end - p;
}
#endif
#ifndef O5_BARE
// Straight to where it belongs, as it is known how long it is. `p` has room for 24.
INL int o5_int_at(u8 *p, i64 v) {
    u64 u = v < 0 ? -(u64)v : (u64)v;
    *p = '-';
    int n = o5_count(u) + (v < 0);
    o5_digits((char *)p + n, u);
    return n;
}
#endif
static void o5_fi(O5 *c, O5Buf *f, i64 v) {
#ifndef O5_BARE
    int n = o5_int_at(o5_room(c, f, 24), v);
#else
    char buf[24];
    int n = o5_digits(buf + 24, v < 0 ? -(u64)v : (u64)v);
    if (v < 0) buf[24 - ++n] = '-';
    memcpy(o5_room(c, f, 24), buf + 24 - n, n);
#endif
    f->n += n;
}
UNUSED static void o5_fu(O5 *c, O5Buf *f, i64 v) {
    char buf[24];
    int n = o5_digits(buf + 24, (u64)v);
    memcpy(o5_room(c, f, 24), buf + 24 - n, n);
    f->n += n;
}
#ifndef O5_BARE
// The shortest decimal that reads back as `v`, or only as the same `float`.
static int o5_any_text(char *out, double v, int small) {
    if (v != v) return sprintf(out, "NaN");
    if (isinf(v)) return sprintf(out, v > 0 ? "Infinity" : "-Infinity");
    double m = fabs(v);
    if (m < 1e15) {
        char buf[48], *p = buf + 48;
        double scale = 1;
        for (int places = 0; places < 7; places++, scale *= 10) {
            double s = nearbyint(m * scale);
            if (s >= 1e15) break;
            if (small ? (float)(s / scale) != (float)m : s / scale != m) continue;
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
    // The smallest numbers have fewer digits that mean something.
    for (int digits = m < (small ? 1.17549435e-38 : 2.2250738585072014e-308) ? 1 : small ? 6 : 15; digits <= (small ? 9 : 17); digits++) {
        n = sprintf(out, "%.*g", digits, v);
        if (small ? strtof(out, 0) == (float)v : strtod(out, 0) == v) break;
    }
    return o5_repoint(out, n);
}
#endif
static int o5_num_text(char *out, double v) { return o5_any_text(out, v, 0); }
UNUSED static void o5_ff(O5 *c, O5Buf *f, float v) { f->n += o5_any_text((char *)o5_room(c, f, 40), v, 1); }
static void o5_fn(O5 *c, O5Buf *f, double v) { f->n += o5_num_text((char *)o5_room(c, f, 40), v); }
UNUSED static void o5_pad(O5 *c, O5Buf *f, up from, i64 width, int left, int zero) {
    // Width counts characters, not bytes.
    iw have = 0;
    for (up i = from; i < f->n; i++) have += (f->b[i] & 0xC0) != 0x80;
    if (have >= width) return;
    up more = width - have;
    o5_room(c, f, more);
    // No zeros in front of `NaN` and `Infinity`.
    up first = from + (f->n > from && f->b[from] == '-');
    if (zero && f->n > first && (f->b[first] == 'N' || f->b[first] == 'I')) zero = 0;
    if (left) memset(f->b + f->n, ' ', more);
    else {
        if (zero && f->n > from && f->b[from] == '-') from++;
#ifdef O5_LEAN
        // From the end, as they overlap.
        for (up i = f->n; i-- > from;) f->b[i + more] = f->b[i];
#else
        memmove(f->b + from + more, f->b + from, f->n - from);
#endif
        memset(f->b + from, zero ? '0' : ' ', more);
    }
    f->n += more;
}
UNUSED static void o5_fixed(O5 *c, O5Buf *f, double v, i64 prec) {
#ifdef O5_BARE
    up room = o5_fixed_room(v, prec) * 2;
    char *p = (char *)o5_room(c, f, room);
    int n = v - v != 0 ? o5_odd_text(p, v) : o5_fixed_text(p, p + room, v, prec);
#else
    if (v - v != 0) { o5_fn(c, f, v); return; }
    char *p = (char *)o5_room(c, f, 340 + prec);
    int n = o5_repoint(p, snprintf(p, 340 + prec, "%.*f", (int)prec, v));
    // "-0.00" helps nobody.
    if (p[0] == '-' && strspn(p + 1, "0.") == (size_t)n - 1) memmove(p, p + 1, n--);
#endif
    f->n += n;
}
// `bits` are those of one digit.
INL void o5_base2(O5 *c, O5Buf *f, i64 v, int bits) {
    int n = v ? (63 - __builtin_clzll(v)) / bits + 1 : 1;
    u8 *p = o5_room(c, f, 64) + n;
    f->n += n;
    for (u64 u = v; n--; u >>= bits) *--p = "0123456789abcdef"[u & ((1 << bits) - 1)];
}
UNUSED static void o5_hex(O5 *c, O5Buf *f, i64 v) { o5_base2(c, f, v, 4); }
UNUSED static void o5_bin(O5 *c, O5Buf *f, i64 v) { o5_base2(c, f, v, 1); }

// The text of a whole template. `how` says what it consists of: 0x80 and a length, with
// that many bytes behind it, or one of `F_STR` and so on, for which there is an
// argument. With O5_IN_WORDS the first three come as words in registers and the others in
// `more`: with `...` every function like this starts with putting all registers away, and
// takes much more code to get at one. A chip has too few registers for that.
#define F_CASE(k) case k: if (!(O5_F >> k & 1)) __builtin_unreachable();
#ifdef O5_IN_WORDS
// `O5_ARGS`: as many as any template of the program has, or 4 for more than three.
#if O5_ARGS == 1
#define F_ARGS u64 x
#define F_OPEN const u64 *a = &x
#define F_NEXT
#elif O5_ARGS == 2
#define F_ARGS u64 x, u64 y
#define F_OPEN const u64 few[] = {x, y}, *a = few
#define F_NEXT
#elif O5_ARGS == 3
#define F_ARGS u64 x, u64 y, u64 z
#define F_OPEN const u64 few[] = {x, y, z}, *a = few
#define F_NEXT
#else
#define F_ARGS u64 x, u64 y, u64 z, const u64 *more
#define F_OPEN const u64 few[] = {x, y, z}, *a = few
#define F_NEXT if (a == few + 3) a = more
#endif
#define F_ARG(T, of) of(*a++)
#define F_REF(x) ((void *)(up)(x))
#define F_SHUT
#else
#define F_ARGS ...
#define F_OPEN va_list a; va_start(a, how)
#define F_NEXT
#define F_ARG(T, of) va_arg(a, T)
#define F_SHUT va_end(a)
#endif
#ifndef O5_TOLD
#ifdef O5_TASKS
UNUSED static __attribute__((noinline)) void *o5_fmt(O5 *c, const char *how, F_ARGS) {
#else
#define o5_fmt(c, ...) o5_fmt_one(__VA_ARGS__)
UNUSED static __attribute__((noinline)) void *o5_fmt_one(const char *how, F_ARGS) {
    O5 *c = C;
#endif
    const u8 *h = (const u8 *)how;
    u8 *b = (u8 *)c->top + 16, *p = b, *from = b;
#if defined O5_BARE && !defined O5_LEAN
    char digits[24];
#endif
    F_OPEN;
#ifdef O5_LEAN
    // What one round finds the next one puts there, and the first one has nothing yet.
    const u8 *text = h;
    for (up n = 0;;) {
        from = p;
        p = o5_lay_next(p, text, n);
        F_NEXT;
        int op = *h++;
        text = h;
        n = op & 0x7F;
        if (op & 0x80) h += n;
        else if (op == F_END) { F_SHUT; return o5_text_end(p); }
        else if (op == F_STR) {
            O5Str *s = F_ARG(void *, F_REF);
            text = s->b;
            n = s->n;
        } else if (O5_F >> F_BOOL & 1 && op == F_BOOL) {
            text = (const u8 *)(F_ARG(int, (int)) ? "tru" : "fls");
            n = 3;
        } else if (O5_F >> F_INT & 1 && op == F_INT) {
            // In the room behind the last piece, but not where the text goes next.
            i64 v = F_ARG(i64, (i64));
            u8 *end = p + 48;
            text = (u8 *)o5_signed((char *)end, v);
            n = end - text;
        } else {
            O5Buf f = {b, p - b};
            text = p;
            switch (op) {
                default: __builtin_unreachable();
                F_CASE(F_UINT) o5_fu(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_IW) o5_fi(c, &f, F_ARG(iw, (iw))); break;
                F_CASE(F_UW) o5_fi(c, &f, F_ARG(uw, (uw))); break;
                F_CASE(F_NUM) o5_fn(c, &f, F_ARG(double, o5_unbits)); break;
                F_CASE(F_FLT) o5_ff(c, &f, (float)F_ARG(double, o5_unbits)); break;
                F_CASE(F_FIX) o5_fixed(c, &f, F_ARG(double, o5_unbits), *h++ - 1); break;
                F_CASE(F_HEX) o5_hex(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_BIN) o5_bin(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_PAD) o5_pad(c, &f, from - b, (h[1] & 0x7F) << 7 | (h[2] & 0x7F), h[0] & 1, h[0] & 2); h += 3; break;
            }
            n = b + f.n - p;
        }
    }
#else
    for (;;) {
        F_NEXT;
        int op = *h++;
        const u8 *text = h;
        up n = op & 0x7F;
        if (op & 0x80) h += n;
        else if (op == F_STR) {
            O5Str *s = F_ARG(void *, F_REF);
            text = s->b;
            n = s->n;
        } else if (op == F_END) {
            F_SHUT;
            // The last piece has left enough room behind it.
            n = p - b;
            up size = STR_SIZE(n);
            memset(p, 0, O5_SMALL ? size - 8 - n : 8);
            *(u64 *)(b - 16) = MKHDR(T_STR, size);
            ((O5Str *)(b - 8))->n = n;
            c->top = (up)b - 8 + size;
            return b - 8;
        } else if (O5_F >> F_BOOL & 1 && op == F_BOOL) {
            text = (const u8 *)(F_ARG(int, (int)) ? "tru" : "fls");
            n = 3;
        } else if (O5_F >> F_INT & 1 && op == F_INT) {
#ifdef O5_BARE
            i64 v = F_ARG(i64, (i64));
            n = o5_digits(digits + sizeof digits, v < 0 ? -(u64)v : (u64)v);
            if (v < 0) digits[sizeof digits - ++n] = '-';
            text = (const u8 *)digits + sizeof digits - n;
#else
            if (UNLIKELY((up)p + 40 > c->lim)) o5_more(c, p - b + 72);
            from = p;
            p += o5_int_at(p, F_ARG(i64, (i64)));
            continue;
#endif
        } else {
            O5Buf f = {b, p - b};
            switch (op) {
                default: __builtin_unreachable();
                F_CASE(F_INT) from = p; o5_fi(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_UINT) from = p; o5_fu(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_IW) from = p; o5_fi(c, &f, F_ARG(iw, (iw))); break;
                F_CASE(F_UW) from = p; o5_fi(c, &f, F_ARG(uw, (uw))); break;
                F_CASE(F_NUM) from = p; o5_fn(c, &f, F_ARG(double, o5_unbits)); break;
                F_CASE(F_FLT) from = p; o5_ff(c, &f, (float)F_ARG(double, o5_unbits)); break;
                F_CASE(F_FIX) from = p; o5_fixed(c, &f, F_ARG(double, o5_unbits), *h++ - 1); break;
                F_CASE(F_HEX) from = p; o5_hex(c, &f, F_ARG(i64, (i64))); break;
                F_CASE(F_BIN) from = p; o5_bin(c, &f, F_ARG(i64, (i64))); break;
                // Behind what it is for: the side, and the width in two halves.
                F_CASE(F_PAD) o5_pad(c, &f, from - b, (h[1] & 0x7F) << 7 | (h[2] & 0x7F), h[0] & 1, h[0] & 2); h += 3; break;
            }
            p = b + f.n;
            continue;
        }
        if (UNLIKELY((up)p + n + 16 > c->lim)) o5_more(c, p - b + n + 48);
        o5_lay(p, text, n);
        from = p;
        p += n;
    }
#endif
}
#endif

// Null unless the whole text is a number.
UNUSED static void *o5_parse_num(O5 *c, void *p) {
    O5Str *s = p;
    char *text = (char *)s->b, *end;
    i64 n = s->n;
    if (!n || s->b[0] <= ' ') return 0;
    // C also takes "0x1p3" and "nan(1)".
    const u8 *d = s->b + (s->b[0] == '-' || s->b[0] == '+');
    if ((d[0] == '0' && (d[1] | 32) == 'x') || s->b[n - 1] == ')') return 0;
#ifdef O5_BARE
    double v = o5_read_num(text, &end, 0);
    return end == text + n ? o5_box(c, o5_bits(v)) : 0;
#else
    const char *point = o5_point();
    char *copy = 0;
    if (UNLIKELY(*point != '.')) {
        if (strstr(text, point)) return 0;
        char *at = strchr(text, '.');
        if (at) {
            u64 k = strlen(point), before = at - text;
            copy = o5_space(0, n + k);
            memcpy(copy, text, before);
            memcpy(copy + before, point, k);
            memcpy(copy + before + k, at + 1, n - before);
            text = copy;
            n += k - 1;
        }
    }
    double v = strtod(text, &end);
    int all = end == text + n;
    free(copy);
    return all ? o5_box(c, o5_bits(v)) : 0;
#endif
}

// ---- Lists ----

#ifdef O5_LEAN
static __attribute__((noinline)) O5List *o5_list_of(u64 type, up size, iw n) {
    O5List *l = o5_object(T_LIST, sizeof *l);
    l->n = l->cap = n;
    l->d = 0;
    if (size) l->d = o5_object(type, size);
    return l;
}
UNUSED INL void *o5_list(O5 *c, u64 type, i64 elem, i64 n, i64 cap) { return o5_list_of(type, o5_elems(n, elem), n); }
#else
UNUSED static void *o5_list(O5 *c, u64 type, i64 elem, i64 n, i64 cap) {
    O5List *l = o5_alloc(c, T_LIST, sizeof *l);
    l->n = n;
    l->cap = cap;
    l->d = 0;
    if (cap) l->d = o5_alloc(c, type, o5_size(cap, elem));
    return l;
}
#endif
// One with `n` elements that take `size` bytes, a multiple of 8.
INL void *o5_list_sure(O5 *c, u64 type, iw n, up size) {
    O5List *l = o5_alloc_sure(c, T_LIST, sizeof *l);
    l->n = n;
    l->cap = n;
    l->d = size ? o5_alloc_sure(c, type, size) : 0;
    return l;
}
INL void *o5_list_for(O5 *c, u64 type, iw n, up size, up all) {
#if O5_SMALL
    if (UNLIKELY(all > c->lim - c->top)) o5_more(c, all);
#else
    if (UNLIKELY(c->top + all > c->lim)) o5_more_here(c, all);
#endif
    return o5_list_sure(c, type, n, size);
}
// The list and its elements, for which `h` is 0 when there are none, at once.
INL void *o5_new_list(O5 *c, u64 h, iw n) {
    up size = (uint32_t)h, all = 8 + sizeof(O5List) + (size ? size + 8 : 0);
#if O5_SMALL
    if (UNLIKELY(all > c->lim - c->top)) o5_more(c, all);
#else
    if (UNLIKELY(c->top + all > c->lim)) o5_more_here(c, all);
#endif
    u64 *at = (u64 *)c->top;
    c->top += all;
    at[0] = MKHDR(T_LIST, sizeof(O5List));
    O5List *l = (O5List *)(at + 1);
    l->n = n;
    l->cap = n;
    u64 *d = (u64 *)(l + 1);
    if (size) *d = h;
    l->d = size ? d + 1 : 0;
    return l;
}
UNUSED static __attribute__((noinline)) void *o5_list_new_in(O5 *c, u64 h, iw n) { return o5_new_list(c, h, n); }
UNUSED static __attribute__((noinline)) void *o5_list_new_one(u64 h, iw n) { return o5_new_list(C, h, n); }
#ifdef O5_LEAN
UNUSED static __attribute__((noinline)) void *o5_list_none(void) { return o5_list_of(0, 0, 0); }
UNUSED static __attribute__((noinline)) void *o5_list_new_half(uint32_t h, iw n) { return o5_list_of(h >> 16, h & 0xFFFF, n); }
#else
UNUSED static __attribute__((noinline)) void *o5_list_none(void) { return o5_new_list(C, 0, 0); }
UNUSED static __attribute__((noinline)) void *o5_list_new_half(uint32_t h, iw n) { return o5_new_list(C, O5_WHOLE(h), n); }
#endif
INL void *o5_list_new(O5 *c, u64 type, iw n, up size) {
    if (!O5_ONE(c)) return o5_list_new_in(c, MKHDR(type, size), n);
    if (!n && !size) return o5_list_none();
    return size < 0x10000 ? o5_list_new_half(O5_HALF(type, size), n) : o5_list_new_one(MKHDR(type, size), n);
}
// Copies whole words, as all objects consist of them, or makes them 0. This and what
// `o5_grow` does with the heap are written out for its sake: with `O5_SPARE` nothing can
// be called that takes vector registers, and `memcpy` does.
#ifdef O5_CALM
#define O5_WORDS(to, from, n) do { \
    u64 *to_ = (u64 *)(to), *from_ = (u64 *)(from); \
    up n_ = (n); \
    if (n_ > 32) __asm__ volatile("rep movsq" : "+D"(to_), "+S"(from_), "+c"(n_) : : "memory"); \
    else for (up i = 0; i < n_; i++) { to_[i] = from_[i]; __asm__("" : : : "memory"); } \
} while (0)
#define O5_NO_WORDS(to, n) do { \
    u64 *to_ = (u64 *)(to); \
    up n_ = (n); \
    if (n_ > 32) __asm__ volatile("rep stosq" : "+D"(to_), "+c"(n_) : "a"(0ull) : "memory"); \
    else for (up i = 0; i < n_; i++) { to_[i] = 0; __asm__("" : : : "memory"); } \
} while (0)
#define O5_MORE(c, size) O5_CALM_WITH(c, o5_more_with_calm, size)
#else
#define O5_WORDS(to, from, n) memcpy((void *)(to), from, (n) * 8)
#define O5_NO_WORDS(to, n) memset(to, 0, (n) * 8)
#define O5_MORE(c, size) o5_more(c, size)
#endif
O5_SPARE static void o5_grow(O5 *c, O5List *l, u64 type, iw elem, i64 want) {
#ifdef O5_LEAN
    u8 *d = l->d;
    up end = (up)d + ROUND8(l->cap * elem), used = l->n * elem;
    // Who passes a number that no heap has room for has asked `o5_elems` before.
    iw cap = l->cap * 2 + 4;
    if (cap < want) cap = want;
    up size = ROUND8(cap * elem);
    // The newest object, and as old as this region: then it can stay where it is. In an older
    // one the new part would end with the region.
    if (end == c->top && (up)d >= c->mark) c->top = (up)d - 8;
    l->d = o5_object(type, size);
    if (l->d != d) {
        memcpy(l->d, d, used);
#ifndef O5_NO_REGIONS
        if (UNLIKELY((up)&l->d < c->mark)) o5_note(c, &l->d);
#endif
    }
    // Slots past the length are still visited when a region ends.
    if (type == T_REFS) memset((u8 *)l->d + used, 0, size - used);
    l->cap = cap;
#else
    iw cap = l->cap * 2 < 4 ? 4 : l->cap * 2;
    if (elem == 1 && cap < 32) cap = 32;
    if (cap < want) cap = want;
#if O5_SMALL
    up size = o5_size(cap, elem);
#else
    i64 bytes;
    up size = UNLIKELY(o5_mul_over(cap, elem, &bytes)) ? 1ull << 62 : ROUND8(bytes);
#endif
    up old = l->d ? HDR_SIZE(HDR(l->d)) : 0;
    if (l->d && (up)l->d + old == c->top && (up)l->d >= c->mark && size - old <= c->lim - c->top) {
        // The buffer is the newest object, and as old as this region: let it
        // grow in place. In an older one the new part would end with the region.
        c->top += size - old;
        HDR(l->d) = MKHDR(type, size);
    } else {
        if (UNLIKELY(size + 8 > c->lim - c->top)) O5_MORE(c, size + 8);
        up at = c->top + 8;
        c->top = at + size;
        HDR(at) = MKHDR(type, size);
        if (l->n) O5_WORDS(at, l->d, ((up)l->n * elem + 7) / 8);
        l->d = (void *)at;
#ifndef O5_NO_REGIONS
        if (UNLIKELY((up)&l->d < c->mark)) o5_note(c, &l->d);
#endif
    }
    // Slots past the length are still visited when a region ends.
    if (type == T_REFS) O5_NO_WORDS((u64 *)l->d + l->n, size / 8 - l->n);
    l->cap = cap;
#endif
}
// A part of a list: `b` may be its length.
INL void o5_span(O5 *c, uint32_t pos, O5List *l, i64 a, i64 b) {
    if (UNLIKELY((u64)b > LEN(l))) o5_oob(c, pos, b, l->n);
    if (UNLIKELY((u64)a > (u64)b)) o5_oob(c, pos, a, b);
}
// Puts `by` into `n` words. Written out, as with few of them a call takes longer, and
// for many of them x86-64 has something that is faster than any loop.
INL void o5_same_words(u64 *to, up n, u64 by) {
#ifdef __x86_64__
    if (n > 32) __asm__ volatile("rep stosq" : "+D"(to), "+c"(n) : "a"(by) : "memory");
    else for (; n; n--) { *to++ = by; __asm__("" : : : "memory"); }
#else
    for (; n > 1; n -= 2, to += 2) to[0] = to[1] = by;
    if (n) *to = by;
#endif
}
// For an index that fits in one word of a chip.
#ifdef O5_CALM
#ifdef O5_TASKS
UNUSED O5_SPARE static void o5_grow_by(O5List *l, u64 how, O5 *c) { o5_grow(c, l, how >> 8, how & 255, 0); }
#else
UNUSED O5_SPARE static void o5_grow_by(O5List *l, u64 how) { o5_grow(C, l, how >> 8, how & 255, 0); }
#endif
#endif
INL void o5_grow_here(O5 *c, O5List *l, u64 type, iw elem) {
#ifdef O5_CALM
#ifdef O5_TASKS
    if (elem < 256) { O5_SPARE_CALL(o5_grow_by, l, type << 8 | elem, c); return; }
#else
    if (elem < 256 && O5_ONE(c)) { O5_SPARE_CALL2(o5_grow_by, l, type << 8 | elem); return; }
#endif
#endif
    o5_grow(c, l, type, elem, 0);
}
#if O5_SMALL
#define O5_ELEM_W(x, T, V, store) \
    UNUSED INL V o5_getw##x(O5 *c, uint32_t pos, void *p, i64 i) { \
        O5List *l = p; \
        if (UNLIKELY((uw)i >= (uw)l->n)) o5_oob(c, pos, i, l->n); \
        return ((T *)l->d)[(uw)i].v; \
    } \
    UNUSED INL void o5_putw##x(O5 *c, uint32_t pos, void *p, i64 i, V v) { \
        O5List *l = p; \
        if (UNLIKELY((uw)i >= (uw)l->n)) o5_oob(c, pos, i, l->n); \
        store(((T *)l->d)[(uw)i].v, v); \
    }
#else
#define O5_ELEM_W(x, T, V, store)
#endif
// One set of element functions per kind of element: i64, double, reference
// and byte. A list never shrinks its buffer.
#define O5_ELEM(x, T, V, type, store) \
    UNUSED INL V o5_get##x(O5 *c, uint32_t pos, void *p, i64 i) { \
        O5List *l = p; \
        if (UNLIKELY((u64)i >= LEN(l))) o5_oob(c, pos, i, l->n); \
        return ((T *)l->d)[i].v; \
    } \
    UNUSED INL void o5_put##x(O5 *c, uint32_t pos, void *p, i64 i, V v) { \
        O5List *l = p; \
        if (UNLIKELY((u64)i >= LEN(l))) o5_oob(c, pos, i, l->n); \
        store(((T *)l->d)[i].v, v); \
    } \
    O5_ELEM_W(x, T, V, store) \
    UNUSED INL void o5_push##x(O5 *c, void *p, V v) { \
        O5List *l = p; \
        iw n = l->n; \
        if (UNLIKELY(n == l->cap)) o5_grow_here(c, l, type, sizeof(T)); \
        store(((T *)l->d)[n].v, v); \
        l->n = n + 1; \
    } \
    /* As a call, see `o5_set_far`. */ \
    UNUSED static __attribute__((noinline)) void o5_push##x##_in(O5 *c, void *p, V v) { o5_push##x(c, p, v); } \
    UNUSED static __attribute__((noinline)) void o5_push##x##_one(void *p, V v) { o5_push##x(C, p, v); } \
    UNUSED INL void o5_push##x##_far(O5 *c, void *p, V v) { if (O5_ONE(c)) o5_push##x##_one(p, v); else o5_push##x##_in(c, p, v); } \
    UNUSED INL V o5_pop##x(O5 *c, uint32_t pos, void *p) { \
        O5List *l = p; \
        iw n = l->n - 1; \
        if (UNLIKELY(n < 0)) o5_trap(c, pos, "pop from an empty list"); \
        l->n = n; \
        return ((T *)l->d)[n].v; \
    } \
    UNUSED static void o5_resize##x(O5 *c, uint32_t pos, void *p, i64 n, V v) { \
        O5List *l = p; \
        if (UNLIKELY(n < 0)) O5_TRAP_NUM(c, pos, "a list cannot have ", n, " elements"); \
        if (n > l->cap) { O5_ASK(n); o5_grow(c, l, type, sizeof(T), n); } \
        for (iw i = l->n; i < n; i++) store(((T *)l->d)[i].v, v); \
        l->n = n; \
    } \
    UNUSED static void o5_fill##x(O5 *c, uint32_t pos, void *p, i64 a, i64 b, V v) { \
        O5List *l = p; \
        o5_span(c, pos, l, a, b); \
        T *to = (T *)l->d + a; \
        up n = b - a, some = 8 / sizeof(T); \
        union { u64 all; T one; } by = {0}; \
        if (type == T_RAW && some) { \
            /* As often as it fits in a word. */ \
            by.one.v = v; \
            by.all *= some > 1 ? ~0ull / ((1ull << 64 / (some | !some) % 64) - 1) : 1; \
        } \
        for (; n; n--, to++) { \
            if (type == T_RAW && some && n >= some && (some == 1 || !((up)to & 7))) { \
                o5_same_words((u64 *)to, n / some, by.all); \
                to += n / some * some; \
                if (!(n %= some)) break; \
            } \
            store(to->v, v); \
        } \
    }
#define STORE_RAW(slot, v) (slot) = (v)
#define STORE_REF(slot, v) o5_set(c, &(slot), v)
O5_ELEM(i, EInt, i64, T_RAW, STORE_RAW)
O5_ELEM(n, ENum, double, T_RAW, STORE_RAW)
O5_ELEM(r, ERef, void *, T_REFS, STORE_REF)
O5_ELEM(b, EU8, i64, T_RAW, STORE_RAW)
O5_ELEM(i8, EI8, i64, T_RAW, STORE_RAW)
O5_ELEM(u16, EU16, i64, T_RAW, STORE_RAW)
O5_ELEM(i16, EI16, i64, T_RAW, STORE_RAW)
O5_ELEM(u32, EU32, i64, T_RAW, STORE_RAW)
O5_ELEM(i32, EI32, i64, T_RAW, STORE_RAW)
O5_ELEM(f, EF32, float, T_RAW, STORE_RAW)
// Appends `n` elements starting at `src`, which may be the list's own.
UNUSED static void o5_append(O5 *c, void *p, u64 type, iw elem, const void *src, i64 n) {
    O5List *l = p;
#ifdef O5_LEAN
    // What a list had before it grew is still there.
    if (l->n + n > l->cap) o5_grow(c, l, type, elem, l->n + n);
    memcpy((u8 *)l->d + l->n * elem, src, n * elem);
    if (type == T_REFS && c->mark && (up)l->d < c->mark)
        for (iw i = 0; i < n; i++) o5_note(c, &((ERef *)l->d)[l->n + i].v);
    l->n += n;
#else
    int own = src == l->d;
    if (l->n + n > l->cap) o5_grow(c, l, type, elem, l->n + n);
    if (n) memmove((u8 *)l->d + l->n * elem, own ? l->d : src, n * elem);
    if (type == T_REFS && c->mark && (up)l->d < c->mark)
        for (iw i = 0; i < n; i++) o5_note(c, &((ERef *)l->d)[l->n + i].v);
    l->n += n;
#endif
}
UNUSED static void *o5_list_slice(O5 *c, uint32_t pos, void *p, u64 type, i64 elem, i64 a, i64 b) {
    O5List *l = p;
    o5_span(c, pos, l, a, b);
    O5List *r = o5_list(c, type, elem, b - a, b - a);
    if (b > a) memcpy(r->d, (u8 *)l->d + a * elem, (b - a) * elem);
    return r;
}
// Elements `a` to `b` of a list over those of another one, or of itself, from `at` on.
UNUSED static void o5_over(O5 *c, uint32_t pos, void *to, i64 at, void *from, i64 a, i64 b, u64 type, i64 elem) {
    O5List *l = to, *s = from;
    o5_span(c, pos, s, a, b);
    up n = b - a;
    o5_span(c, pos, l, at, (i64)((u64)at + n));
    if (!n) return;
    memmove((u8 *)l->d + at * elem, (u8 *)s->d + a * elem, n * elem);
#ifndef O5_NO_REGIONS
    if (type == T_REFS && (up)l->d < c->mark)
        for (up i = 0; i < n; i++) o5_note(c, &((ERef *)l->d)[at + i].v);
#endif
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
    for (iw n = s->n; n > 0; n -= 8) { h = (h ^ *p++) * 0xBF58476D1CE4E5B9ull; h ^= h >> 32; }
    return h;
}
#define ENT_DEAD (1ull << 63)
#define KEY_STR 1
INL u64 o5_key_hash(O5Map *m, u64 k) {
    return (m->kind & KEY_STR ? o5_hash((O5Str *)(up)k) : o5_mix(k)) & ~ENT_DEAD;
}
#ifdef O5_LEAN
// The index of an empty map.
static uint32_t o5_nowhere;
// Where the index of the map has `k`: 0 is there when nobody has it yet. The hash of `k` is in
// `last_k` then. For a text its length is the first word.
static __attribute__((noinline)) uint32_t *o5_map_place(O5Map *m, u64 k) {
    const u64 *p = &k;
    iw n = 0;
    u64 h = 0;
    if (m->kind & KEY_STR) n = *(p = (const u64 *)k);
    do { h = (h ^ *p++) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; } while ((n -= 8) > -8);
    m->last_k = h &= ~ENT_DEAD;
    for (up i = (up)h;; i++) {
        uint32_t *at = &m->idx[i & m->mask];
        if (!*at) return at;
        O5Ent *e = &m->ent[*at - 1];
        if (e->h == h && (m->kind & KEY_STR ? o5_same_bytes((void *)e->k, (void *)k) : e->k == k)) return at;
    }
}
#endif
// `kind`: 1 for string keys, 2 when values are references.
UNUSED static __attribute__((noinline)) void *o5_map(O5 *c, i64 kind) {
    O5Map *m = o5_alloc(c, T_MAP, sizeof *m);
#ifdef O5_LEAN
    *m = (O5Map){.kind = kind, .idx = &o5_nowhere};
#else
    *m = (O5Map){.kind = kind, .mask = -1};
#endif
    return m;
}
INL int o5_key_eq(O5Map *m, O5Ent *e, u64 k) { return m->kind & KEY_STR ? o5_str_eq((void *)(up)e->k, (void *)(up)k) : e->k == k; }
INL O5Ent *o5_map_last(O5Map *m, u64 k) {
    if (m->last_k != k || m->last >= m->used) return 0;
    // The address may belong to another text by now.
    O5Ent *e = &m->ent[m->last];
    return !(e->h & ENT_DEAD) && o5_key_eq(m, e, k) ? e : 0;
}
INL O5Ent *o5_map_find(O5Map *m, u64 k, u64 h) {
    if (!m->n) return 0;
    for (up i = (up)h & m->mask;; i = (i + 1) & m->mask) {
        uint32_t at = m->idx[i];
        if (!at) return 0;
        O5Ent *e = &m->ent[at - 1];
        if (e->h == h && o5_key_eq(m, e, k)) {
            if (LIKELY(!(m->kind & KEEP_STILL))) { m->last_k = k; m->last = at - 1; }
            return e;
        }
    }
}
UNUSED static u64 *o5_map_slot(O5 *c, void *p, u64 k);
static __attribute__((noinline)) void o5_rehash(O5 *c, O5Map *m) {
#ifdef O5_LEAN
    // The next one comes when half of the slots are taken, not earlier. A full table becomes
    // four times as large: to fill a new one takes longer here than where speed counts more.
    iw cap = 8;
    while (cap <= m->n * 2) cap *= 2;
    O5Ent *old = m->ent, *end = old + m->used;
    o5_set_far(c, (void **)&m->ent, o5_array(c, T_ENT + m->kind, cap * sizeof *old));
    o5_set_far(c, (void **)&m->idx, o5_array(c, T_RAW, cap * 8));
    m->mask = cap * 2 - 1;
    m->n = m->used = 0;
    // Nothing older refers to what is new.
    for (; old < end; old++) if (!(old->h & ENT_DEAD)) *o5_map_slot(c, m, old->k) = old->v;
#else
    iw cap = m->n * 2 < 8 ? 8 : m->n * 2, slots = 16;
    while (slots < cap * 2) slots *= 2;
    // The next rehash comes when half of the slots are taken, not earlier.
    cap = slots / 2;
    O5Ent *ent = o5_alloc(c, T_ENT + (m->kind & 3), cap * sizeof *ent);
    uint32_t *idx = o5_alloc(c, T_RAW, slots * 4);
    memset(idx, 0, slots * 4);
    iw n = 0;
    for (iw i = 0; i < m->used; i++) {
        if (m->ent[i].h & ENT_DEAD) continue;
        ent[n] = m->ent[i];
        up at = (up)ent[n].h & (slots - 1);
        while (idx[at]) at = (at + 1) & (slots - 1);
        idx[at] = ++n;
    }
    memset(ent + n, 0, (cap - n) * sizeof *ent);
    o5_set(c, (void **)&m->ent, ent);
    o5_set(c, (void **)&m->idx, idx);
    m->used = n;
    m->mask = slots - 1;
#endif
}
// The value slot for `k`, added when missing. A new slot holds 0.
UNUSED static u64 *o5_map_slot(O5 *c, void *p, u64 k) {
    O5Map *m = p;
#ifdef O5_LEAN
    uint32_t *at = o5_map_place(m, k);
    if (*at) return &m->ent[*at - 1].v;
    if (m->used * 2 >= m->mask) {
        o5_rehash(c, m);
        at = o5_map_place(m, k);
    }
    m->n++;
    O5Ent *e = &m->ent[m->used++];
    *at = m->used;
    e->h = m->last_k;
    e->k = k;
#ifndef O5_NO_REGIONS
    if (m->kind & KEY_STR && UNLIKELY((up)&e->k < c->mark)) o5_note(c, (void **)&e->k);
#endif
#else
    O5Ent *e = o5_map_last(m, k);
    if (e) return &e->v;
    u64 h = o5_key_hash(m, k);
    e = o5_map_find(m, k, h);
    if (e) return &e->v;
    if (m->mask < 0 || (m->used + 1) * 2 > m->mask + 1) o5_rehash(c, m);
    e = &m->ent[m->used++];
    e->h = h;
    e->v = 0;
    if (m->kind & KEY_STR) o5_set_word(c, &e->k, k); else e->k = k;
    up at = (up)h & m->mask;
    while (m->idx[at]) at = (at + 1) & m->mask;
    m->idx[at] = m->used;
    m->n++;
#endif
    return &e->v;
}
UNUSED static void o5_map_set(O5 *c, void *p, u64 k, u64 v) {
    u64 *slot = o5_map_slot(c, p, k);
    if (((O5Map *)p)->kind & 2) o5_set_word(c, slot, v); else *slot = v;
}
// The same as a table, with `n` pairs of keys and values before the objects.
UNUSED static void *o5_table_map(O5 *c, i64 kind, const O5Cell *k, i64 n, up size) {
    up at = o5_table_copy(c, k, n * 2, size);
    O5Map *m = o5_map(c, kind);
    // Room for all of them at once.
    m->n = (n + 1) / 2;
    o5_rehash(c, m);
    m->n = 0;
    for (i64 i = 0; i < n; i++, k += 2) o5_map_set(c, m, k[0].u, kind & 2 ? o5_inside(k[1].u, at) : k[1].u);
    return m;
}
// Null when missing.
UNUSED static u64 *o5_map_get(void *p, u64 k) {
    O5Map *m = p;
#ifdef O5_LEAN
    uint32_t at = *o5_map_place(m, k);
    return at ? &m->ent[at - 1].v : 0;
#else
    O5Ent *e = o5_map_last(m, k);
    if (!e) e = o5_map_find(m, k, o5_key_hash(m, k));
    return e ? &e->v : 0;
#endif
}
UNUSED INL void *o5_map_ref(void *p, u64 k) { u64 *v = o5_map_get(p, k); return v ? (void *)(up)*v : 0; }
UNUSED static void *o5_map_box(O5 *c, void *p, u64 k) { u64 *v = o5_map_get(p, k); return v ? o5_box(c, *v) : 0; }
O5_FAILS o5_nokey(O5 *c, uint32_t pos, O5Map *m, u64 k) {
#if defined O5_LEAN && !defined O5_TERSE
    if (m->kind & KEY_STR) {
        o5_place(c, pos);
        o5_err("no key \"");
        o5_err((char *)((O5Str *)(up)k)->b);
        o5_err("\" in the map\n");
        _exit(1);
    }
#else
    if (m->kind & KEY_STR) o5_trapf(c, pos, "no key \"%s\" in the map", (char *)((O5Str *)(up)k)->b);
#endif
    O5_TRAP_NUM(c, pos, "no key ", (i64)k, " in the map");
}
UNUSED static u64 o5_map_at(O5 *c, uint32_t pos, void *p, u64 k) {
    u64 *v = o5_map_get(p, k);
    if (UNLIKELY(!v)) o5_nokey(c, pos, p, k);
    return *v;
}
UNUSED static int o5_map_del(void *p, u64 k) {
    O5Map *m = p;
#ifdef O5_LEAN
    uint32_t at = *o5_map_place(m, k);
    if (!at) return 0;
    O5Ent *e = &m->ent[at - 1];
#else
    O5Ent *e = o5_map_find(m, k, o5_key_hash(m, k));
    if (!e) return 0;
#endif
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
#ifdef O5_LEAN
    m->idx = &o5_nowhere;
    m->mask = 0;
#else
    m->mask = -1;
#endif
}
// First live entry at or after `i`, or -1.
INL iw o5_map_next(void *p, iw i) {
    O5Map *m = p;
    for (; i < m->used; i++) if (!(m->ent[i].h & ENT_DEAD)) return i;
    return -1;
}

// ---- Functions for the standard library, which declares them with `ext` ----

// Notes why a function failed.
#ifdef O5_BARE
COLD UNUSED static int o5_fault(O5 *c) { c->why = strerror(errno); return 0; }
#else
COLD UNUSED static int o5_fault(O5 *c) { snprintf(c->why, sizeof c->why, "%s", strerror(errno)); return 0; }
#endif
UNUSED static void *o5_why(O5 *c) { return o5_str(c, c->why, strlen(c->why)); }
#if defined _WIN32 && !defined O5_BARE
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
#endif
#if defined _WIN32 && (!defined O5_BARE || defined O5_BARE_SYS)
UNUSED static void *o5_narrow(O5 *c, const wchar_t *w) {
    O5Buf b = o5_fbegin(c);
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, 0, 0, 0, 0);
    if (n > 1) b.n += WideCharToMultiByte(CP_UTF8, 0, w, -1, (char *)o5_room(c, &b, n), n, 0, 0) - 1;
    return o5_fend(c, &b);
}
#endif
// Text for the system, which only reads up to a zero byte. A name with one in it
// would mean another file there; the empty name means none.
UNUSED static int o5_torn(void *text) { O5Str *s = text; return memchr(s->b, 0, s->n) != 0; }
UNUSED static char *o5_name(void *text) { return o5_torn(text) ? "" : (char *)((O5Str *)text)->b; }
#ifdef O5_BARE
#if defined O5_OFTEN && defined O5_WATCHED
#define O5_WAITS
#endif
#if defined O5_WAITS || defined O5_TOLD
static u8 o5_held[65536];
static up o5_held_n;
// Whether what is held now is for the error output, which keeps nothing.
#ifndef O5_TOLD_ERR
#define o5_to_err 0
#elif !defined O5_HAS_o5_write
enum { o5_to_err = 1 };
#else
static u8 o5_to_err;
#endif
#if defined O5_LEAN && !defined O5_WAITS
// With only a few texts each part goes out at once, as those of a failure do.
#define o5_send_held() (void)0
static void o5_queue(const void *p, up n) { o5_put(1 + o5_to_err, p, n); }
#else
// Sends what is there, and puts more behind it.
static __attribute__((noinline)) void o5_send_held(void) {
    up n = o5_held_n;
    o5_held_n = 0;
    if (n) o5_put(1 + o5_to_err, o5_held, n);
}
static void o5_queue(const void *text, up n) {
    const u8 *p = text;
#ifdef O5_LEAN
    if (o5_to_err) { o5_put(2, p, n); return; }
    for (; n; n--) {
        o5_held[o5_held_n++] = *p++;
        if (o5_held_n == sizeof o5_held) o5_send_held();
    }
#else
    if (n > sizeof o5_held - o5_held_n) o5_send_held();
    if (n > sizeof o5_held) { o5_put(1 + o5_to_err, p, n); return; }
    o5_lay(o5_held + o5_held_n, p, n);
    o5_held_n += n;
#endif
}
#endif
#endif
#ifdef O5_WAITS
// The same as below for other programs: text goes out when there is much of it, at the
// end of a line if somebody looks, and before the program waits, fails or ends.
static u8 o5_looked_at;
static void o5_flush(O5 *c) { (void)c; o5_send_held(); }
static void o5_queued(void) { if (o5_looked_at && o5_held_n && o5_held[o5_held_n - 1] == '\n') o5_send_held(); }
UNUSED static __attribute__((noinline)) void o5_write_text(const void *p, up n) { o5_queue(p, n); o5_queued(); }
#else
// One that writes only a few times needs none of that.
static void o5_flush(O5 *c) { (void)c; }
#define o5_queued() o5_send_held()
#define o5_write_text(p, n) o5_put(1, p, n)
#endif
UNUSED INL void o5_write(O5 *c, void *p) { O5Str *s = p; (void)c; o5_write_text(s->b, s->n); }
#define o5_write_err_text(p, n) (o5_flush(C), o5_put(2, p, n))
UNUSED static void o5_write_err(O5 *c, void *p) { O5Str *s = p; o5_flush(c); o5_put(2, s->b, s->n); }
#ifdef O5_TOLD
// `o5_fmt` for a program in which every template is only written: what one consists of goes
// where text waits for the output, one behind the other, and needs no object.
#if defined O5_TOLD_ERR && defined O5_HAS_o5_write
UNUSED static void o5_tell_err(void) { o5_flush(C); o5_to_err = 1; }
UNUSED static void o5_told_err(void) { o5_send_held(); o5_to_err = 0; }
#else
#define o5_tell_err() (void)0
#ifdef O5_LEAN
#define o5_told_err() (void)0
#else
#define o5_told_err() o5_send_held()
#endif
#endif
typedef struct { const void *p; up n; } O5Part;
UNUSED INL void o5_queue_part(O5Part t) { o5_queue(t.p, t.n); }
UNUSED INL O5Part o5_str_part(u64 v) { O5Str *s = (void *)(up)v; return (O5Part){s->b, s->n}; }
UNUSED INL O5Part o5_bool_part(int v) { return (O5Part){v ? "tru" : "fls", 3}; }
// The others stay in here until the next one.
static char o5_room_for[O5_F >> F_FIX & 1 ? 840 : 72];
#define O5_ROOM_END (o5_room_for + sizeof o5_room_for)
UNUSED INL O5Part o5_whole_part(u64 v, int neg) {
    char *p = o5_figures(O5_ROOM_END, neg ? -v : v);
    if (neg) *--p = '-';
    return (O5Part){p, O5_ROOM_END - p};
}
#ifdef O5_LEAN
UNUSED static O5Part o5_int_part(i64 v) { char *p = o5_signed(O5_ROOM_END, v); return (O5Part){p, O5_ROOM_END - p}; }
#else
UNUSED static O5Part o5_int_part(i64 v) { return o5_whole_part(v, v < 0); }
#endif
UNUSED static O5Part o5_uint_part(i64 v) { return o5_whole_part(v, 0); }
UNUSED static O5Part o5_num_part(u64 v) { return (O5Part){o5_room_for, o5_any_text(o5_room_for, o5_unbits(v), 0)}; }
UNUSED static O5Part o5_flt_part(u64 v) { return (O5Part){o5_room_for, o5_any_text(o5_room_for, o5_unbits(v), 1)}; }
UNUSED static O5Part o5_fix_part(u64 u, int prec) {
    double v = o5_unbits(u);
    return (O5Part){o5_room_for, v - v != 0 ? o5_odd_text(o5_room_for, v) : o5_fixed_text(o5_room_for, O5_ROOM_END, v, prec)};
}
// `bits` are those of one digit.
UNUSED static O5Part o5_bits_part(u64 v, int bits) {
    char *p = O5_ROOM_END;
    do *--p = "0123456789abcdef"[v & ((1 << bits) - 1)]; while (v >>= bits);
    return (O5Part){p, O5_ROOM_END - p};
}
#define o5_hex_part(v) o5_bits_part(v, 4)
#define o5_bin_part(v) o5_bits_part(v, 1)
// As wide as that at least, in characters and not in bytes. `side`: 1 when what is missing
// comes behind it, and 2 for zeros.
UNUSED static void o5_queue_wide(O5Part t, int side, i64 more) {
    const char *p = t.p, *end = p + t.n;
    int zero = side == 2 && p < end;
    for (const char *s = p; s < end; s++) more -= (*s & 0xC0) != 0x80;
    if (zero) {
        int neg = *p == '-';
        // No zeros in front of `NaN` and `Infinity`.
        if (p[neg] == 'N' || p[neg] == 'I') zero = 0;
        else if (neg) { o5_queue("-", 1); p++; }
    }
    if (side & 1) o5_queue(p, end - p);
    for (; more > 0; more--) o5_queue(zero ? "0" : " ", 1);
    if (!(side & 1)) o5_queue(p, end - p);
}
// The last piece is mostly a text that is known.
#ifdef O5_WAITS
#define o5_queue_last o5_write_text
#else
UNUSED static __attribute__((noinline)) void o5_queue_last(const void *p, up n) { o5_queue(p, n); o5_queued(); }
#endif
// One of these for each kind, so that many calls of it are short.
#define O5_QUEUES(kind, T) UNUSED static __attribute__((noinline)) void o5_queue_##kind(T v) { o5_queue_part(o5_##kind##_part(v)); }
O5_QUEUES(str, u64) O5_QUEUES(bool, int) O5_QUEUES(int, i64) O5_QUEUES(uint, i64) O5_QUEUES(num, u64) O5_QUEUES(flt, u64) O5_QUEUES(hex, u64) O5_QUEUES(bin, u64)
UNUSED static __attribute__((noinline)) void o5_queue_fix(u64 v, int prec) { o5_queue_part(o5_fix_part(v, prec)); }
#endif
UNUSED __attribute__((noreturn)) static void o5_exit(O5 *c, i64 code) { o5_at_end(c); _exit((int)code); }
#ifndef O5_CHIP
UNUSED static void *o5_line(O5 *c, i64 fd) {
    o5_flush(c);
    O5Buf b = o5_fbegin(c);
    u8 *at = o5_room(c, &b, 1);
    if (o5_read((int)fd, at, 1) <= 0) return 0;
    while (*at != '\n') { b.n++; if (o5_read((int)fd, at = o5_room(c, &b, 1), 1) <= 0) break; }
    if (b.n && b.b[b.n - 1] == '\r') b.n--;
    return o5_fend(c, &b);
}
UNUSED static void *o5_read_line(O5 *c) { return o5_line(c, 0); }
// All that comes from there; null if that fails.
static void *o5_slurp(O5 *c, i64 fd) {
    O5Buf b = o5_fbegin(c);
    for (i64 n; (n = o5_read((int)fd, o5_room(c, &b, 65536), 65536)); b.n += n) if (n < 0) return 0;
    return o5_fend(c, &b);
}
UNUSED static void *o5_read_all(O5 *c) { o5_flush(c); void *s = o5_slurp(c, 0); return s ? s : O5_EMPTY; }
UNUSED static void *o5_read_file(O5 *c, void *path) {
    int fd = o5_open_as(o5_name(path), O5_READ);
    void *s = fd < 0 ? 0 : o5_slurp(c, fd);
    if (!s) o5_fault(c);
    if (fd >= 0) o5_close(fd);
    return s;
}
static int o5_put_file(O5 *c, void *path, void *text, int how) {
    O5Str *s = text;
    int fd = o5_open_as(o5_name(path), how);
    int ok = fd >= 0 && o5_put(fd, s->b, s->n);
    if (!ok) o5_fault(c);
    if (fd >= 0) o5_close(fd);
    return ok;
}
UNUSED static int o5_write_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, O5_WRITE); }
UNUSED static int o5_append_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, O5_APPEND); }
UNUSED static i64 o5_remove(O5 *c, void *path) { return o5_unlink(o5_name(path)) < 0 ? o5_fault(c) - 1 : 0; }
#ifdef __linux__
UNUSED static void *o5_link_to(O5 *c, void *path) {
    char s[4096];
    i64 n = o5_call(SYS_READLINKAT, -100, (i64)((O5Str *)path)->b, (i64)s, sizeof s);
    if (n >= 0) return o5_str(c, s, n);
    o5_fault(c);
    return 0;
}
#endif
UNUSED static i64 o5_arg_count(O5 *c) { return c->argc; }
UNUSED static void *o5_arg(O5 *c, i64 i) { return i >= 0 && i < c->argc ? o5_str(c, c->argv[i], strlen(c->argv[i])) : O5_EMPTY; }
// `Io.args()`: how many there are is known, so its list does not have to grow.
UNUSED static i64 o5_args_len(O5 *c) { return c->argc > 0 ? c->argc - 1 : 0; }
UNUSED static void *o5_args(O5 *c) {
    i64 n = o5_args_len(c);
    O5List *l = o5_list(c, T_REFS, 8, n, n);
    for (i64 i = 0; i < n; i++) ((void **)l->d)[i] = o5_arg(c, i + 1);
    return l;
}
UNUSED static void *o5_env(O5 *c, void *name) { const char *v = getenv(o5_name(name)); return v ? o5_str(c, v, strlen(v)) : 0; }
// Where that begins, or `or` when there is none.
UNUSED static const char *o5_env_text(const char *name, const char *or) { const char *v = getenv(name); return v ? v : or; }
#endif
#if !defined O5_CHIP || defined O5_TIME
UNUSED static double o5_clock(O5 *c) { (void)c; return o5_seconds(); }
#endif
#else
// Programs that are started meanwhile do not get the file: on Windows nobody else
// could open it then until they end.
UNUSED static FILE *o5_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    int how = strchr(mode, '+') ? _O_RDWR : *mode == 'r' ? _O_RDONLY : _O_WRONLY;
    if (*mode != 'r') how |= _O_CREAT | (*mode == 'w' ? _O_TRUNC : _O_APPEND);
    int fd = _wopen(o5_wide(path), how | _O_BINARY | _O_NOINHERIT, 0600);
    if (fd < 0) return 0;
    FILE *f = _fdopen(fd, mode);
    if (!f) _close(fd);
    return f;
#else
    char m[8];
    snprintf(m, sizeof m, "%se", mode);
    return fopen(path, m);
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
// Why some of the output never arrived, as on a full disk.
static int o5_lost;
static void o5_print_out(O5 *c) {
    if ((o5_send(stdout, c->out, c->out_n) != c->out_n) | (fflush(stdout) != 0)) o5_lost = errno;
    c->out_n = 0;
}
#ifdef _WIN32
// Whether input comes from a console.
static int o5_by_hand(FILE *f) {
    static int yes = -1;
    DWORD mode;
    if (f != stdin) return 0;
    if (yes < 0) yes = GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) != 0;
    return yes;
}
// Appends the next line that is typed, or gives 0 at the end. The C library
// would lose all letters that the old encoding of the system does not have.
static int o5_typed(O5 *c, O5Buf *b) {
    wchar_t w[1024];
    DWORD n, half = 0;
    u64 from = b->n;
    while (ReadConsoleW(GetStdHandle(STD_INPUT_HANDLE), w + half, 1024 - half, &n, 0) && n) {
        // Ctrl-Z at the start of a line.
        if (b->n == from && !half && w[0] == 26) break;
        n += half;
        half = IS_HIGH_SURROGATE(w[n - 1]);
        b->n += WideCharToMultiByte(CP_UTF8, 0, w, n - half, (char *)o5_room(c, b, n * 3), n * 3, 0, 0);
        if (half) { w[0] = w[n - 1]; continue; }
        if (w[n - 1] != '\n') continue;
        if (b->n > from + 1 && b->b[b->n - 2] == '\r') b->b[--b->n - 1] = '\n';
        break;
    }
    return b->n > from;
}
#endif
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
    o5_send(stderr, s->b, s->n);
}
UNUSED static void *o5_slurp(O5 *c, FILE *f) {
    O5Buf b = o5_fbegin(c);
    size_t n;
#ifdef _WIN32
    if (o5_by_hand(f)) { while (o5_typed(c, &b)); return o5_fend(c, &b); }
#endif
    while ((n = fread(o5_room(c, &b, 65536), 1, 65536, f)) > 0) b.n += n;
    return o5_fend(c, &b);
}
UNUSED static void *o5_read_file(O5 *c, void *path) {
    FILE *f = o5_fopen(o5_name(path), "rb");
    if (!f) { o5_fault(c); return 0; }
    // Opening a directory works, reading it does not.
    int first = fgetc(f);
    if (first == EOF && ferror(f)) { o5_fault(c); fclose(f); return 0; }
    if (first != EOF) ungetc(first, f);
    void *s = o5_slurp(c, f);
    // Half of a file is not the file.
    if (ferror(f)) { o5_fault(c); s = 0; }
    fclose(f);
    return s;
}
static int o5_put_file(O5 *c, void *path, void *text, const char *mode) {
    O5Str *s = text;
    FILE *f = o5_fopen(o5_name(path), mode);
    if (!f) return o5_fault(c);
    int ok = fwrite(s->b, 1, s->n, f) == (size_t)s->n || o5_fault(c);
    return (fclose(f) == 0 || o5_fault(c)) && ok;
}
UNUSED static int o5_write_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, "wb"); }
UNUSED static int o5_append_file(O5 *c, void *path, void *text) { return o5_put_file(c, path, text, "ab"); }
// Without its end, or null when nothing is left.
UNUSED static void *o5_line(O5 *c, FILE *f) {
    O5Buf b = o5_fbegin(c);
#ifdef _WIN32
    if (o5_by_hand(f)) {
        if (!o5_typed(c, &b)) return 0;
        if (b.b[b.n - 1] == '\n') b.n--;
        return o5_fend(c, &b);
    }
#endif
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
    wchar_t *n = o5_wide(o5_name(name)), few[256], *v = few;
    DWORD room = 256, got;
    SetLastError(0);
    // It may grow between two looks.
    while ((got = GetEnvironmentVariableW(n, v, room)) >= room) v = o5_space(v == few ? 0 : v, (room = got + 1) * sizeof *v);
    void *s = got || !GetLastError() ? o5_narrow(c, got ? v : L"") : 0;
    if (v != few) free(v);
    return s;
#else
    o5_hold(&o5_in_env);
    const char *v = getenv(o5_name(name));
    void *s = v ? o5_str(c, v, strlen(v)) : 0;
    o5_let_go(&o5_in_env);
    return s;
#endif
}
#ifndef __wasi__
// At its end the C library closes all files, and waits for good if a task is
// just reading a line from one. So the program leaves before that.
static int o5_leaves, o5_code;
static void o5_leave(void) { if (o5_leaves) { fflush(stdout); fflush(stderr); _exit(o5_code); } }
#endif
UNUSED __attribute__((noreturn)) static void o5_exit(O5 *c, i64 code) {
    o5_flush(c);
    if (o5_lost && !code) { fprintf(stderr, "cannot write the output: %s\n", strerror(o5_lost)); code = 1; }
#ifndef __wasi__
    o5_leaves = 1;
    o5_code = (int)code;
#endif
    exit((int)code);
}
UNUSED static i64 o5_system(O5 *c, void *cmd) {
    o5_flush(c);
    if (o5_torn(cmd)) return 127;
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
    return WIFEXITED(r) ? WEXITSTATUS(r) : r < 0 ? r : 128 + WTERMSIG(r);
#endif
}
UNUSED static i64 o5_remove(O5 *c, void *path) {
#ifdef _WIN32
    wchar_t *w = o5_wide(o5_name(path));
    int r = _wremove(w);
    // Links to directories count as such there.
    if (r && GetFileAttributesW(w) & FILE_ATTRIBUTE_DIRECTORY) r = _wrmdir(w);
#else
    int r = remove(o5_name(path));
#endif
    if (r) o5_fault(c);
    return r;
}
// Where a link leads, as it was written.
UNUSED static void *o5_link_to(O5 *c, void *path) {
#ifdef _WIN32
    // `sys_stat` calls nothing a link there, so nobody asks.
    (void)path;
    errno = EINVAL;
#else
    char s[4096];
    ssize_t n = readlink((char *)((O5Str *)path)->b, s, sizeof s);
    if (n >= 0) return o5_str(c, s, n);
#endif
    o5_fault(c);
    return 0;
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
#endif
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
#define O5_MATHF(name, f) UNUSED INL float name(O5 *c, float x) { (void)c; return f(x); }
O5_MATHF(o5_sinf, sinf) O5_MATHF(o5_cosf, cosf) O5_MATHF(o5_tanf, tanf)
O5_MATHF(o5_asinf, asinf) O5_MATHF(o5_acosf, acosf) O5_MATHF(o5_atanf, atanf)
O5_MATHF(o5_sqrtf, __builtin_sqrtf) O5_MATHF(o5_fabsf, __builtin_fabsf)
O5_MATHF(o5_floorf, __builtin_floorf) O5_MATHF(o5_ceilf, __builtin_ceilf) O5_MATHF(o5_truncf, __builtin_truncf)
O5_MATHF(o5_logf, logf) O5_MATHF(o5_expf, expf) O5_MATHF(o5_roundf, __builtin_roundf)
O5_MATHF(o5_log2f, log2f) O5_MATHF(o5_log10f, log10f) O5_MATHF(o5_cbrtf, cbrtf)
O5_MATHF(o5_sinhf, sinhf) O5_MATHF(o5_coshf, coshf) O5_MATHF(o5_tanhf, tanhf)
UNUSED INL float o5_atan2f(O5 *c, float y, float x) { (void)c; return atan2f(y, x); }
UNUSED INL float o5_powf(O5 *c, float x, float y) { (void)c; return powf(x, y); }
UNUSED INL float o5_hypotf(O5 *c, float x, float y) { (void)c; return hypotf(x, y); }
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

#ifdef O5_BARE
#if defined O5_AGAIN && defined O5_WATCH
// The guard page below a full stack is close to where the stack is. Another wrong address
// comes from code that is not made here.
static void o5_full(u64 at, u64 stack) {
    o5_at_end(C);
    if (at - stack + 4096 > 1 << 24) _exit(139);
#ifdef O5_TERSE
    o5_stop();
#endif
    o5_put(2, "runtime error: stack overflow (too much recursion)\n", 51);
    _exit(1);
}
#endif
UNUSED static void o5_start(int argc, char **argv) {
    O5 *c = C;
#if defined O5_HAS_o5_arg || defined O5_HAS_o5_arg_count || defined O5_HAS_sys_self
    c->argc = argc;
    c->argv = argv;
#endif
#if defined O5_AGAIN && defined O5_WATCH
    O5_WATCH(o5_full);
#endif
#ifdef O5_WAITS
    o5_looked_at = O5_WATCHED();
#endif
#ifdef O5_HEAP_ENDS
#ifndef O5_NO_HEAP
    o5_heap_open(c);
#endif
#elif !defined O5_NO_HEAP
    if (!o5_heap_open(c)) o5_no_room();
#endif
}
#else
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
// interest (q), then which tests to run, and a file for the number: a test may
// end the program before that.
UNUSED static int o5_test(O5 *c, const O5Test *t, int n) {
    int failed = 0;
    int color = c->argc > 1 && c->argv[1][0] == '1';
    int brief = c->argc > 1 && strchr(c->argv[1], 'q');
    const char *only = c->argc > 2 ? c->argv[2] : "", *to = c->argc > 3 ? c->argv[3] : 0;
    c->argc = 1;
    O5Jump here;
    O5_TEST_BEGIN(c);
    for (int i = 0; i < n; i++) {
        volatile int at = i;
        if (!strstr(t[i].name, only)) continue;
        c->trap = &here;
        int bad = 1;
        volatile double from = o5_clock(c);
        if (!o5_here(here)) { t[i].run(O5_TEST_ARG); bad = O5_TEST_END(c, 1); }
        else {
            i = at;
            (void)O5_TEST_END(c, 0);
#ifdef _WIN32
            // The next one that goes too deep has to be noticed again.
            _resetstkoflw();
#endif
        }
        double took = o5_clock(c) - from;
        o5_flush(c);
        if (brief && !bad) continue;
        o5_say(stderr, "    %s%s%s %s", !color ? "" : bad ? "\x1b[38;5;203m" : "\x1b[38;5;114m", bad ? "\u2717" : "\u2713", color ? "\x1b[0m" : "", t[i].name);
        if (took >= .001) fprintf(stderr, took < 1 ? "  %s%.*fms%s" : "  %s%.*fs%s", color ? "\x1b[38;5;244m" : "", took < .01 ? 1 : took < 1 ? 0 : 2, took < 1 ? took * 1e3 : took, color ? "\x1b[0m" : "");
        fprintf(stderr, "\n");
        if (bad) {
            failed++;
            o5_say(stderr, "%s\n", c->msg);
            c->reg_n = c->log_n = c->mark = 0;
        }
    }
    c->trap = 0;
    FILE *f = to ? fopen(to, "wb") : 0;
    if (f) { fprintf(f, "%d", failed); fclose(f); }
    return failed > 0;
}

// ---- Start ----

#ifndef __wasi__
#define O5_DEEP "stack overflow (too much recursion)"
#define O5_KEPT "a value that all tasks share cannot be changed; `|x|` is a copy that can"
static const char o5_deep[] = "runtime error: " O5_DEEP "\n";
static const char o5_bad[] = "crash: a wrong address was used. C code that the program calls may do that; otherwise this is a mistake in O5Script\n";
static const char o5_kept[] = "runtime error: " O5_KEPT "\n";
// Registers of what a signal has stopped: where it was, its stack and its frame,
// and the first two arguments of a function. Null where nobody knows them.
static u64 *o5_reg(void *at, int k) {
#ifdef _WIN32
    CONTEXT *u = at;
    return (u64 *)(k == 0 ? &u->Rip : k == 1 ? &u->Rsp : k == 2 ? &u->Rbp : k == 3 ? &u->Rcx : &u->Rdx);
#else
    ucontext_t *u = at;
#if defined __linux__ && defined __x86_64__
    return (u64 *)&u->uc_mcontext.gregs[(int[]){REG_RIP, REG_RSP, REG_RBP, REG_RDI, REG_RSI}[k]];
#elif defined __linux__ && defined __aarch64__
    return (u64 *)(k == 0 ? &u->uc_mcontext.pc : k == 1 ? &u->uc_mcontext.sp : &u->uc_mcontext.regs[k == 2 ? 29 : k - 3]);
#elif defined __APPLE__ && defined __x86_64__
    __typeof__(u->uc_mcontext->__ss) *s = &u->uc_mcontext->__ss;
    return (u64 *)(k == 0 ? &s->__rip : k == 1 ? &s->__rsp : k == 2 ? &s->__rbp : k == 3 ? &s->__rdi : &s->__rsi);
#elif defined __APPLE__ && defined __aarch64__ && !defined __arm64e__
    __typeof__(u->uc_mcontext->__ss) *s = &u->uc_mcontext->__ss;
    return (u64 *)(k == 0 ? &s->__pc : k == 1 ? &s->__sp : k == 2 ? &s->__fp : &s->__x[k - 3]);
#else
    (void)u; (void)k;
    return 0;
#endif
#endif
}
static void o5_fail_here(O5 *c, const char *why) { o5_trapf(c, 0, "%s", why); }
// A signal handler cannot fail itself or leave for another stack. So it comes back
// as usual, but to a failure on the stack `sp`.
static int o5_fail_after(void *at, O5 *c, u64 sp, const char *why) {
    if (!o5_reg(at, 0)) return 0;
#ifdef __x86_64__
    // As if a call had put its place there.
    sp -= 8;
#ifdef _WIN32
    // And above it the room that every function gets from its caller.
    sp -= 32;
#endif
#endif
    *o5_reg(at, 0) = (u64)o5_fail_here;
    *o5_reg(at, 1) = sp;
    *o5_reg(at, 3) = (u64)c;
    *o5_reg(at, 4) = (u64)why;
    return 1;
}
static O5 *o5_main;
// Lets only the task fail that was stopped there; 0 if that cannot be done.
static int (*o5_task_fails)(void *at, const char *why);
#ifdef _WIN32
// What the console was like before: it stays when this program is gone.
static struct { HANDLE h[2]; DWORD mode[2]; UINT code; } o5_was;
static void o5_console_back(void) {
    for (int i = 0; i < 2; i++) if (o5_was.h[i]) SetConsoleMode(o5_was.h[i], o5_was.mode[i]);
    if (o5_was.code) SetConsoleOutputCP(o5_was.code);
}
static BOOL WINAPI o5_on_ctrl(DWORD what) { (void)what; o5_console_back(); return 0; }
// UTF-8, and colours and the like as in any terminal.
static void o5_console(void) {
    o5_was.code = GetConsoleOutputCP();
    if (o5_was.code == CP_UTF8 || !SetConsoleOutputCP(CP_UTF8)) o5_was.code = 0;
    for (int i = 0; i < 2; i++) {
        HANDLE h = GetStdHandle(i ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
        DWORD *m = &o5_was.mode[i];
        if (GetConsoleMode(h, m) && !(*m & 4) && SetConsoleMode(h, *m | 4)) o5_was.h[i] = h;
    }
    atexit(o5_console_back);
    SetConsoleCtrlHandler(o5_on_ctrl, 1);
}
// Room on the stack for `o5_on_fault`. Every thread and fiber asks for itself, but
// Wine gives little more than a hundred bytes. So nothing fails on a full stack:
// the main program has this one for that, and tasks the start of their own.
static u8 o5_last[65536] __attribute__((aligned(16)));
static void o5_spare_stack(void) { ULONG n = 65536; SetThreadStackGuarantee(&n); }
// What `o5_on_segv` does elsewhere. Windows calls this before it looks for a
// handler on the stack, where it would get lost in code from the JIT.
static LONG CALLBACK o5_on_fault(EXCEPTION_POINTERS *e) {
    EXCEPTION_RECORD *r = e->ExceptionRecord;
    int full = r->ExceptionCode == EXCEPTION_STACK_OVERFLOW;
    if (!full && r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
    int kept = !full && o5_is_frozen(r->ExceptionInformation[1]);
    if (full || kept) {
        const char *why = full ? O5_DEEP : O5_KEPT;
        u64 sp = full ? (u64)(o5_last + sizeof o5_last) : (e->ContextRecord->Rsp - 256) & ~15ull;
        if (o5_task_fails ? o5_task_fails(e->ContextRecord, why) : o5_fail_after(e->ContextRecord, o5_main, sp, why)) return EXCEPTION_CONTINUE_EXECUTION;
    }
    const char *s = full ? o5_deep : kept ? o5_kept : o5_bad;
    DWORD n;
    // What was printed before still counts, unless a task is just adding to it.
    if (!o5_main->task || !__atomic_exchange_n(&o5_printing, 1, __ATOMIC_ACQUIRE)) WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), o5_main->out, (DWORD)o5_main->out_n, &n, 0);
    if (o5_put_back) o5_put_back();
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, (DWORD)strlen(s), &n, 0);
    o5_console_back();
    TerminateProcess(GetCurrentProcess(), full || kept ? 1 : 128 + SIGSEGV);
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
static char *o5_stack_top;
// Whether an address is below the stack of a task.
static int (*o5_too_deep)(char *);
static void o5_on_segv(int sig, siginfo_t *info, void *at) {
    // Generated code checks everything else, so this is the guard page below
    // the stack, unless something is broken.
    struct rlimit r;
    int frozen = o5_is_frozen((u64)info->si_addr), full = 0;
    if (frozen) {
        if (o5_task_fails && o5_task_fails(at, O5_KEPT)) return;
    } else {
        u64 below = o5_stack_top - (char *)info->si_addr;
        full = !getrlimit(RLIMIT_STACK, &r) && r.rlim_cur != RLIM_INFINITY && below < r.rlim_cur + (1u << 20);
        // The stack is full, and a test wants to go on with what is at its start.
        static u8 last[65536] __attribute__((aligned(16)));
        if (full && o5_fail_after(at, o5_main, (u64)(last + sizeof last), O5_DEEP)) return;
        if (o5_too_deep && o5_too_deep(info->si_addr)) {
            full = 1;
            if (o5_task_fails(at, O5_DEEP)) return;
        }
    }
    // What was printed before still counts, unless a task is just adding to it.
    if (!o5_main->task || !__atomic_exchange_n(&o5_printing, 1, __ATOMIC_ACQUIRE)) (void)!write(1, o5_main->out, o5_main->out_n);
    if (o5_put_back) o5_put_back();
    if (frozen) (void)!write(2, o5_kept, sizeof o5_kept - 1);
    else (void)!write(2, full ? o5_deep : o5_bad, full ? sizeof o5_deep - 1 : sizeof o5_bad - 1);
    _exit(frozen || full ? 1 : 128 + sig);
}
#endif
#endif

// All of the machine's memory, at most 64 GB: a program that never frees
// should fail before everything else on the machine slows down.
static u64 o5_heap_size(void) {
    u64 all = 0, most = sizeof(void *) == 4 ? 1ull << 31 : 1ull << 36;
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
    for (int i = 0; i < 3; i++) _setmode(i, _O_BINARY);
    o5_console();
    o5_spare_stack();
    o5_main = c;
    AddVectoredExceptionHandler(1, o5_on_fault);
    // The C library has the arguments in the old encoding of the system.
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &argc);
    c->argc = argc;
    c->argv = calloc(argc + 1, sizeof *c->argv);
    for (int i = 0; i < argc; i++) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, 0, 0, 0, 0);
        c->argv[i] = malloc(n + 1);
        WideCharToMultiByte(CP_UTF8, 0, w[i], -1, c->argv[i], n, 0, 0);
    }
#elif !defined __wasi__
    static u8 alt[65536];
    sigaltstack(&(stack_t){.ss_sp = alt, .ss_size = sizeof alt}, 0);
    struct sigaction sa = {.sa_sigaction = o5_on_segv, .sa_flags = SA_ONSTACK | SA_SIGINFO};
    o5_stack_top = (char *)&sa;
    o5_main = c;
    sigaction(SIGSEGV, &sa, 0);
    sigaction(SIGBUS, &sa, 0);
#endif
#ifndef __wasi__
    // Before all others, so it comes after them.
    atexit(o5_leave);
#endif
    if (!o5_heap_open(c, o5_heap_size())) { fprintf(stderr, "cannot reserve memory\n"); exit(1); }
}
UNUSED static void o5_start(int argc, char **argv, const O5Type *types, const char *const *files) { o5_start_in(C, argc, argv, types, files); }
#endif
