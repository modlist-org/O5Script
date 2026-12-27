// Windows on x86-64, by its `kernel32`, which every process has: what stands between
// bare.c and rt.c with `o5s build --bare` there. linux.c says what that has to be.
// Nothing here needs the C library. The headers of the system are there for sys.c, and
// slow to read, so other programs do without.
#undef errno
#define errno o5_errno
static int errno;
typedef uint16_t O5Char;
typedef unsigned long O5Dword;
#ifndef O5_BARE_SYS
#define O5_API __declspec(dllimport)
O5_API void *GetStdHandle(O5Dword which);
O5_API int WriteFile(void *h, const void *from, O5Dword n, O5Dword *done, void *how);
O5_API int ReadFile(void *h, void *to, O5Dword n, O5Dword *done, void *how);
O5_API int GetConsoleMode(void *h, O5Dword *mode);
O5_API int SetConsoleMode(void *h, O5Dword mode);
O5_API int WriteConsoleW(void *h, const O5Char *from, O5Dword n, O5Dword *done, void *none);
O5_API int ReadConsoleW(void *h, O5Char *to, O5Dword n, O5Dword *done, void *none);
O5_API int MultiByteToWideChar(O5Dword code, O5Dword how, const void *from, int n, O5Char *to, int room);
O5_API int WideCharToMultiByte(O5Dword code, O5Dword how, const O5Char *from, int n, void *to, int room, const char *none, int *any);
O5_API void *CreateFileW(const O5Char *name, O5Dword access, O5Dword share, void *safe, O5Dword how, O5Dword flags, void *like);
O5_API int CloseHandle(void *h);
O5_API int DeleteFileW(const O5Char *name);
O5_API int RemoveDirectoryW(const O5Char *name);
O5_API O5Dword GetEnvironmentVariableW(const O5Char *name, O5Char *to, O5Dword room);
O5_API const O5Char *GetCommandLineW(void);
O5_API O5Dword GetLastError(void);
O5_API void SetLastError(O5Dword e);
O5_API void *VirtualAlloc(void *at, size_t n, O5Dword how, O5Dword access);
O5_API int QueryPerformanceCounter(void *t);
O5_API int QueryPerformanceFrequency(void *t);
O5_API void *AddVectoredExceptionHandler(O5Dword first, void *f);
O5_API int SetThreadStackGuarantee(O5Dword *n);
O5_API __attribute__((noreturn)) void ExitProcess(O5Dword code);
// For snd.c.
#define WINAPI __stdcall
typedef void *HMODULE;
O5_API HMODULE LoadLibraryA(const char *name);
O5_API void *GetProcAddress(HMODULE lib, const char *name);
#endif
#define O5_UTF8 65001

// Processors without an instruction for these would have the compiler call them by name,
// from outside.
#define __builtin_floor floor
#define __builtin_ceil ceil
#define __builtin_trunc trunc
#define __builtin_round round
#define __builtin_floorf floorf
#define __builtin_ceilf ceilf
#define __builtin_truncf truncf
#define __builtin_roundf roundf
#ifdef __clang__
// Every page of the stack has to be touched in its order. A function with more than one
// calls this, which GCC has in its own library: `rax` is the size, and nothing changes.
__asm__(".section .text$___chkstk_ms,\"xr\",one_only,___chkstk_ms\n.globl ___chkstk_ms\n___chkstk_ms:\n"
    "push %rcx\npush %rax\nlea 24(%rsp), %rcx\n"
    "1: cmp $4096, %rax\njb 2f\nsub $4096, %rcx\norb $0, (%rcx)\nsub $4096, %rax\njmp 1b\n"
    "2: sub %rax, %rcx\norb $0, (%rcx)\npop %rax\npop %rcx\nret\n.text");
#endif

// ---- The console ----

// It wants UTF-16, and would show anything else in the old encoding of the system. That
// could be changed, but it would stay so for the next program.
static struct { void *h; O5Dword mode; } o5_console;
static int o5_show(void *h, const u8 *p, u64 n) {
    O5Char w[1024];
    while (n) {
        // No more letters come out of it than go in, and none of them in two parts.
        O5Dword k = n < 1024 ? (O5Dword)n : 1024, done;
        if (k < n) while (k > 1020 && (p[k] & 0xC0) == 0x80) k--;
        int m = MultiByteToWideChar(O5_UTF8, 0, p, k, w, 1024);
        for (O5Char *at = w; m > 0; at += done, m -= done) if (!WriteConsoleW(h, at, m, &done, 0) || !done) return 0;
        p += k;
        n -= k;
    }
    return 1;
}
// 1 is the output, 2 the one for what goes wrong; all from 4 on are handles of files.
static void *o5_handle(int fd) { return fd < 3 ? GetStdHandle(-10 - fd) : (void *)(intptr_t)fd; }
// Whether something is a console.
static int o5_tty(int fd) {
    // Not known yet, no, yes.
    static u8 kind[3];
    void *h = o5_handle(fd);
    O5Dword k;
    if (fd > 2) return 0;
    if (!kind[fd]) {
        kind[fd] = 1;
        if (GetConsoleMode(h, &k)) {
            kind[fd] = 2;
            // Colors and the like, as in any terminal, until the end of the program.
            if (fd && !(k & 4) && SetConsoleMode(h, k | 4)) { o5_console.h = h; o5_console.mode = k; }
        }
    }
    return kind[fd] == 2;
}
#define O5_WATCHED() o5_tty(1)
static int o5_put(int fd, const void *p, u64 n) {
    void *h = o5_handle(fd);
    O5Dword k;
    if (o5_tty(fd)) return o5_show(h, p, n);
    for (; n; p = (const u8 *)p + k, n -= k) {
        if (!WriteFile(h, p, n > 1 << 30 ? 1 << 30 : (O5Dword)n, &k, 0)) { errno = GetLastError(); return 0; }
        if (!k) { errno = 112; return 0; }
    }
    return 1;
}
#define _exit o5_end
__attribute__((noreturn)) static void _exit(int code) {
    if (o5_console.h) SetConsoleMode(o5_console.h, o5_console.mode);
    ExitProcess(code);
}
// What somebody types, in UTF-8. Bytes from there would have lost all letters that the
// old encoding does not have.
static i64 o5_typed(void *h, u8 *to, u64 n) {
    static O5Char w[1024];
    static u8 text[3 * 1024];
    static O5Dword at, end, half, inside;
    while (at == end) {
        O5Dword got;
        if (!ReadConsoleW(h, w + half, 1024 - half, &got, 0) || !got) return 0;
        // Ctrl-Z at the start of a line.
        if (!inside && !half && w[0] == 26) return 0;
        got += half;
        // The first half of a letter or of the end of a line waits for the other one.
        half = (w[got - 1] & 0xFC00) == 0xD800 || (got == 1024 && w[got - 1] == '\r');
        at = 0;
        end = WideCharToMultiByte(O5_UTF8, 0, w, got - half, text, sizeof text, 0, 0);
        if (half) w[0] = w[got - 1];
        if (end > 1 && text[end - 1] == '\n' && text[end - 2] == '\r') text[--end - 1] = '\n';
        inside = !end || text[end - 1] != '\n';
    }
    if (n > end - at) n = end - at;
    memcpy(to, text + at, n);
    at += (O5Dword)n;
    return n;
}

// ---- Files ----

static i64 o5_read(int fd, void *to, u64 n) {
    void *h = o5_handle(fd);
    O5Dword k;
    if (o5_tty(fd)) return o5_typed(h, to, n);
    if (ReadFile(h, to, (O5Dword)n, &k, 0)) return k;
    errno = GetLastError();
    // The other end of a pipe is gone.
    return errno == 109 ? 0 : -1;
}
// Until the one after the next. No name is longer.
__attribute__((unused)) static O5Char *o5_wide(const char *s) {
    static O5Char all[2][32768];
    static int at;
    O5Char *w = all[at ^= 1];
    if (!MultiByteToWideChar(O5_UTF8, 0, s, -1, w, 32768)) w[0] = 0;
    return w;
}
enum { O5_READ, O5_WRITE, O5_APPEND };
static int o5_open_as(const char *name, int how) {
    void *h = CreateFileW(o5_wide(name), how == O5_READ ? 0x80000000 : how == O5_WRITE ? 0x40000000 : 0x120114, 3, 0, how == O5_READ ? 3 : how == O5_WRITE ? 2 : 4, 0x80, 0);
    if (h == (void *)-1) errno = GetLastError();
    return (int)(intptr_t)h;
}
#define o5_close(fd) CloseHandle(o5_handle(fd))
static int o5_unlink(const char *name) {
    const O5Char *w = o5_wide(name);
    if (DeleteFileW(w)) return 0;
    errno = GetLastError();
    // So it says for a directory, too. The other call tells when it is none.
    if (errno == 5) {
        if (RemoveDirectoryW(w)) return 0;
        int e = GetLastError();
        if (e != 267) errno = e;
    }
    return -1;
}
// As the C library there puts it.
#define strerror o5_strerror
static const char *strerror(int e) {
    return e == 2 || e == 3 || e == 15 || e == 18 || e == 53 || e == 67 || e == 161 || e == 206 ? "No such file or directory"
        : e == 80 || e == 183 ? "File exists" : e == 112 ? "No space left on device" : e == 145 ? "Directory not empty" : e == 4 ? "Too many open files" : e == 6 ? "Bad file descriptor"
        : e == 109 ? "Broken pipe" : e == 5 || e == 16 || (e >= 19 && e <= 36) || e == 65 || e == 82 || e == 108 || e == 158 || e == 167 ? "Permission denied" : "Invalid argument";
}

// ---- Memory and time ----

// Addresses for 64 GB. A page of them is there only after it has been asked for, and
// asking for what was not reserved fails.
#define O5_GROWS (1ull << 36)
static int o5_widen(u64 at, u64 n) { return VirtualAlloc((void *)at, n, 0x1000, 4) != 0; }
static u8 *o5_ground(u64 *size) {
    void *p = 0;
    for (u64 n = O5_GROWS; n && !(p = VirtualAlloc(0, n, 0x2000, 4)); n >>= 1);
    *size = 0;
    return p;
}
static double o5_seconds(void) {
    i64 t, f;
    QueryPerformanceCounter((void *)&t);
    QueryPerformanceFrequency((void *)&f);
    return (double)t / (double)f;
}

// ---- Start ----

#define getenv o5_getenv
static const char *getenv(const char *name) {
    static O5Char w[32768];
    static char text[3 * 32768];
    SetLastError(0);
    if (!GetEnvironmentVariableW(o5_wide(name), w, 32768) && GetLastError()) return 0;
    WideCharToMultiByte(O5_UTF8, 0, w, -1, text, sizeof text, 0, 0);
    return text;
}
#if defined O5_HAS_o5_arg || defined O5_HAS_o5_arg_count
// There is only one line with all arguments. This takes it apart as `CommandLineToArgvW`
// does, which is in a library of its own.
static char *o5_argv[16385];
static int o5_split(void) {
    // Never longer than 32767 letters.
    static char line[3 * 32768];
    char *s = line, *to = line;
    int n = 1;
    WideCharToMultiByte(O5_UTF8, 0, GetCommandLineW(), -1, line, sizeof line, 0, 0);
    // The name of the program goes up to a quote, or to a space.
    char end = *s == '"' ? *s++ : ' ';
    o5_argv[0] = to;
    while (*s && *s != end && (end != ' ' || *s != '\t')) *to++ = *s++;
    if (*s) s++;
    *to++ = 0;
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) return n;
        o5_argv[n++] = to;
        for (int in = 0; *s && (in || (*s != ' ' && *s != '\t'));) {
            int k = 0;
            for (; *s == '\\'; k++) s++;
            // They only mean something in front of a quote: each two of them are one, and
            // one that is left makes the quote a letter.
            int quote = *s == '"';
            for (int i = quote ? k / 2 : k; i; i--) *to++ = '\\';
            if (!quote) { if (!k) *to++ = *s++; continue; }
            if (k & 1) *to++ = *s++;
            // Of three in a row, with the one that opened, the last one is a letter.
            for (; *s == '"'; s++) if (++in == 3) { *to++ = '"'; in = 0; }
            if (in == 2) in = 0;
        }
        if (*s) s++;
        *to++ = 0;
    }
}
#endif
// The stack is full: `f` gets called on another one, as in rt.c, since wine leaves little
// more than a hundred bytes of it. Windows gives the number of what went wrong, and all
// registers, of which these are changed: the stack at 0x98 is as after a call, with the room
// above that every function gets, 0x80 and 0x88 are the arguments, and 0xF8 is the place in
// the code.
static void (*o5_when_full)(u64, u64);
static int32_t __stdcall o5_on_fault(void **e) {
    static u8 last[65536] __attribute__((aligned(16)));
    u64 *at = e[1];
    if (*(O5Dword *)e[0] != 0xC00000FD) return 0;
    at[0x80 / 8] = at[0x88 / 8] = at[0x98 / 8];
    at[0x98 / 8] = (u64)(last + sizeof last - 40);
    at[0xF8 / 8] = (u64)o5_when_full;
    return -1;
}
#define O5_WATCH(f) o5_watch(f)
__attribute__((unused)) static void o5_watch(void (*f)(u64, u64)) {
    // So much of the stack is there for the function above, and for Windows itself.
    O5Dword room = 65536;
    o5_when_full = f;
    SetThreadStackGuarantee(&room);
    AddVectoredExceptionHandler(1, (void *)o5_on_fault);
}
// With this name a C compiler for Windows would call a function of its library first.
#define main o5_main_of
static int main(int argc, char **argv);
__attribute__((noreturn, used)) void _start(void) {
    int n = 0;
    char **argv = 0;
#if defined O5_HAS_o5_arg || defined O5_HAS_o5_arg_count
    n = o5_split();
    argv = o5_argv;
#endif
    _exit(main(n, argv));
}

#ifdef O5_BARE_SYS
// ---- What sys.c takes from the C library ----

// Only so much of it as is done with one call of the system: bare.o5s refuses the rest.
#undef EEXIST
#undef EINVAL
#undef EINTR
// Nothing there is ever interrupted.
enum { EEXIST = 183, EINVAL = 87, EINTR = -1 };
#define O5_DONE(ok) ((ok) ? 0 : (errno = GetLastError(), -1))
#define _wmkdir(w) O5_DONE(CreateDirectoryW(w, 0))
#define _wrmdir(w) O5_DONE(RemoveDirectoryW(w))
#define _wchdir(w) O5_DONE(SetCurrentDirectoryW(w))
#define _wgetcwd(w, n) (!O5_DONE(GetCurrentDirectoryW(n, w)))
#define _wchmod(w, mode) O5_DONE(SetFileAttributesW(w, (mode) & _S_IWRITE ? FILE_ATTRIBUTE_NORMAL : FILE_ATTRIBUTE_READONLY))
#define _wputenv_s(name, value) (void)0
#define atexit(f) (void)0
#define write(fd, p, n) (o5_put(fd, p, n) ? (i64)(n) : -1)
__attribute__((unused)) static size_t o5_wlen(const O5Char *s) { size_t n = 0; while (s[n]) n++; return n; }
__attribute__((unused)) static int o5_wcmp(const O5Char *a, const O5Char *b, size_t n) {
    for (; n && *a == *b; a++, b++, n--) if (!*a) return 0;
    return n ? *a - *b : 0;
}
#define wcslen o5_wlen
#define wcscmp(a, b) o5_wcmp(a, b, -1)
#define wcsncmp o5_wcmp
// The numbers that nobody can guess are in another library, under this name.
__attribute__((unused)) static void o5_secret(void *to, O5Dword n) {
    void *lib = LoadLibraryW(L"advapi32.dll");
    unsigned char __stdcall (*get)(void *, O5Dword) = lib ? (void *)GetProcAddress(lib, "SystemFunction036") : 0;
    static const char why[] = "runtime error: the system gives no random numbers\n";
    if (!get || !get(to, n)) { o5_put(2, why, sizeof why - 1); _exit(1); }
}
#endif
