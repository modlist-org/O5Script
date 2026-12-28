// Linux on x86-64, by its system calls: what stands between bare.c and rt.c with
// `o5s build --bare`. Chips have chip.c in this place. Every system has these:
//     errno, strerror, getenv
//     _exit(code)             the end
//     o5_put(fd, text, n)     writes, and gives whether all of it went out
//     O5_WATCHED()            whether somebody looks at the output, if that can be told
//     O5_WATCH(f)             has `f` called when the stack is full, if that can be told, or
//     O5_STACK_FULL()         tells it when a function asks
//     o5_ground(&size)        the memory for all objects
//     o5_seconds()            a clock that never goes back
// but chips also these, where -1 says that `errno` knows why not:
//     o5_read(fd, to, n)      how much of the input came, 0 at its end
//     o5_open_as(name, how)   O5_READ, O5_WRITE or O5_APPEND
//     o5_close(fd)
//     o5_unlink(name)
// and an entry that calls `main`. Where the memory comes piece by piece, O5_GROWS is the
// most that there can be, and `o5_widen(at, n)` says whether there is more from `at` on.

// ---- The system ----

static int errno;
// The instruction itself, with all of its arguments. Below 0 it gives the number of a
// failure.
static inline __attribute__((always_inline, unused)) i64 o5_kernel(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    register i64 r10 __asm__("r10") = d, r8 __asm__("r8") = e, r9 __asm__("r9") = f;
    i64 r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return r;
}
// For `Sys.call`, and with only as many arguments as one takes: the others may be anything.
#define o5_syscall(c, ...) o5_kernel(__VA_ARGS__)
#define O5_KERNEL(name, takes, before, ...) \
static inline __attribute__((always_inline, unused)) i64 name takes { \
    i64 r; \
    before \
    __asm__ volatile("syscall" : "=a"(r) : "a"(n) __VA_ARGS__ : "rcx", "r11", "memory"); \
    return r; \
}
O5_KERNEL(o5_kernel0, (i64 n),)
O5_KERNEL(o5_kernel1, (i64 n, i64 a), , , "D"(a))
O5_KERNEL(o5_kernel2, (i64 n, i64 a, i64 b), , , "D"(a), "S"(b))
O5_KERNEL(o5_kernel3, (i64 n, i64 a, i64 b, i64 c), , , "D"(a), "S"(b), "d"(c))
O5_KERNEL(o5_kernel4, (i64 n, i64 a, i64 b, i64 c, i64 d), register i64 r10 __asm__("r10") = d;, , "D"(a), "S"(b), "d"(c), "r"(r10))
// These two note why it failed. Hardly any system call takes more than four.
static i64 o5_call(i64 n, i64 a, i64 b, i64 c, i64 d) {
    register i64 r10 __asm__("r10") = d;
    i64 r;
    __asm__ volatile("syscall" : "=a"(r) : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory");
    if (r < 0) errno = -(int)r;
    return r;
}
__attribute__((unused)) static i64 o5_call6(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f) {
    i64 r = o5_kernel(n, a, b, c, d, e, f);
    if (r < 0) errno = -(int)r;
    return r;
}
enum { SYS_READ = 0, SYS_WRITE = 1, SYS_CLOSE = 3, SYS_IOCTL = 16, SYS_CLOCK_GETTIME = 228, SYS_EXIT_GROUP = 231, SYS_OPENAT = 257, SYS_UNLINKAT = 263, SYS_READLINKAT = 267 };
// Open files may hold back what was written to them, see posix.c.
static void (*o5_files_out)(void);
__attribute__((noreturn)) static void _exit(int code) {
    if (o5_files_out) o5_files_out();
    // Nothing comes back from there.
    __asm__ volatile("syscall\nhlt" : : "a"(SYS_EXIT_GROUP), "D"(code));
    __builtin_unreachable();
}
// 1 is the output, 2 the one for what goes wrong. Gives whether all of it went out.
static int o5_put(int fd, const void *p, u64 n) {
    for (i64 r; n; p = (const u8 *)p + r, n -= r) if ((r = o5_call(SYS_WRITE, fd, (i64)p, n, 0)) <= 0) return 0;
    return 1;
}
// The same for a few bytes, which go out at once, in a program that writes nothing else.
#if !defined O5_HAS_o5_write && !defined O5_HAS_o5_write_err
#define O5_PUT_FEW(fd, p, n) o5_call(SYS_WRITE, fd, (i64)(p), n, 0)
#endif
enum { O5_READ = 0, O5_WRITE = 01 | 0100 | 01000, O5_APPEND = 01 | 0100 | 02000 };
#define o5_read(fd, to, n) o5_call(SYS_READ, fd, (i64)(to), n, 0)
#define o5_open_as(name, how) (int)o5_call(SYS_OPENAT, -100, (i64)(name), how, 0666)
#define o5_close(fd) o5_call(SYS_CLOSE, fd, 0, 0, 0)
static inline __attribute__((unused)) i64 o5_unlink(const char *name) {
    i64 r = o5_call(SYS_UNLINKAT, -100, (i64)name, 0, 0);
    // A directory: there is a flag for those.
    return r == -21 ? o5_call(SYS_UNLINKAT, -100, (i64)name, 0x200, 0) : r;
}
// Whether a file is a terminal: only those have such settings.
__attribute__((unused)) static int o5_tty(int fd) { i64 t[8]; return o5_call(SYS_IOCTL, fd, 0x5401, (i64)t, 0) >= 0; }
#define O5_WATCHED() o5_tty(1)
// The words of the C library, each behind its number. Only what can happen to files is
// in here, and most of that only to those of `std.fs`.
static const char *strerror(int e) {
    const char *s =
        "\1Operation not permitted\0\2No such file or directory\0\5Input/output error\0\15Permission denied\0"
        "\21File exists\0\24Not a directory\0\25Is a directory\0\34No space left on device\0\36Read-only file system\0"
        "\44File name too long\0\47Directory not empty\0"
#ifdef O5_BARE_SYS
        "\11Bad file descriptor\0\20Device or resource busy\0\22Invalid cross-device link\0\26Invalid argument\0"
        "\30Too many open files\0\32Text file busy\0\33File too large\0\35Illegal seek\0\40Broken pipe\0"
        "\50Too many levels of symbolic links\0\172Disk quota exceeded\0"
#endif
        ;
    for (; *s; s += strlen(s) + 1) if (*s == e) return s + 1;
    static char other[18];
    char *at = other + sizeof other - 1;
    at -= o5_digits(at, e) + 6;
    memcpy(at, "error ", 6);
    return at;
}
// The heap: addresses for 64 GB, or half of that as often as it takes, of which only those
// that are used cost memory. All of them are there from the start, so `o5_more` can only
// fail, see `o5_more_here`. Without any that is what the first object does.
#define O5_HEAP_ENDS
static u8 *o5_ground(u64 *size) {
    // `mmap` looks for no file when there is none, so nothing says that.
    register i64 r10 __asm__("r10") = 0x4022, r9 __asm__("r9") = 0;
    u64 n = 1ull << 36;
    i64 r;
    do __asm__ volatile("syscall" : "=a"(r) : "a"(9), "D"(0), "S"(n), "d"(3), "r"(r10), "r"(r9) : "rcx", "r11", "memory");
    while (r < 0 && (n >>= 1) >> 16);
    if (r < 0) return (u8 *)(*size = 0);
    // When a signal ends the program, Linux would look at every page of it for a core dump,
    // which takes a quarter of a minute: `MADV_DONTDUMP`.
    o5_kernel3(28, r, n, 16);
    *size = n;
    return (u8 *)r;
}
static double o5_seconds(void) { i64 t[2]; o5_call(SYS_CLOCK_GETTIME, 1, (i64)t, 0, 0); return t[0] + t[1] * 1e-9; }
// Calls that go too deep. With `--small` the program has a stack of its own, as large as the
// usual one: then it is known where that ends, and each function that gets back to itself
// compares with a number. What it calls may take a megabyte more.
#if defined O5_AGAIN && defined __OPTIMIZE_SIZE__ && !defined __clang__
#define O5_OWN_STACK "9 << 20"
static __attribute__((used, aligned(16))) u8 o5_stack[9 << 20];
register uint32_t o5_sp __asm__("esp");
#define O5_STACK_FULL() (o5_sp < (uint32_t)(up)(o5_stack + (1 << 20)))
#else
// Otherwise the system says so. This has `f` called, on a stack of its own, when a program
// uses a wrong address: 11 is the signal for that. It gets the address, and where the stack was.
static void (*o5_wrong)(u64, u64);
static void o5_on_wrong(int sig, u64 *info, u64 *at) { (void)sig; o5_wrong(info[2], at[20]); }
#define O5_WATCH(f) o5_watch(f)
__attribute__((unused)) static void o5_watch(void (*f)(u64, u64)) {
    static u8 stack[65536];
    o5_wrong = f;
    o5_call(131, (i64)(u64[]){(u64)stack, 0, sizeof stack}, 0, 0, 0);
    // With both of these, and on that stack. Nothing ever comes back from there.
    o5_call(13, 11, (i64)(u64[]){(u64)o5_on_wrong, 0x0C000004, 0, 0}, 0, 8);
}
#endif
static char **o5_environ;
static const char *getenv(const char *name) {
    for (char **e = o5_environ; *e; e++) {
        const char *s = *e, *n = name;
        while (*n && *s == *n) s++, n++;
        if (!*n && *s == '=') return s + 1;
    }
    return 0;
}
// With another name it can become a part of `o5_enter`. Nobody waits for that to end, so
// there are no registers to save.
#define main o5_main_of
static inline __attribute__((always_inline)) int main(int argc, char **argv);
#ifdef __has_attribute
#if __has_attribute(no_callee_saved_registers)
__attribute__((no_callee_saved_registers))
#endif
#endif
#ifdef O5_OWN_STACK
#define O5_ENTER "mov %rsp, %rdi\nmov $o5_stack + (" O5_OWN_STACK "), %esp\n"
__attribute__((noreturn, used)) static void o5_enter(i64 *sp) {
#elif defined __AVX__ || defined O5_FILES
// These may want more than the 16 bytes that a stack stands on. gcc then moves it, and what
// `__builtin_dwarf_cfa` says can be wrong.
#define O5_ENTER "mov %rsp, %rdi\n"
__attribute__((noreturn, used)) static void o5_enter(i64 *sp) {
#else
#define O5_ENTER ""
__attribute__((noreturn, used)) static void o5_enter(void) {
    // Where the stack was before the call, and there Linux has put all of this.
    i64 *sp = __builtin_dwarf_cfa();
#endif
    o5_environ = (char **)sp + *sp + 2;
    _exit(main((int)*sp, (char **)sp + 1));
}
__asm__(".text\n.globl _start\n.type _start, @function\n_start:\n" O5_ENTER "call o5_enter\n.size _start, .-_start\n");
