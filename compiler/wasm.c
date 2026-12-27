// WebAssembly, by the functions of its host: what stands between bare.c and rt.c with
// `o5s build --bare --cc "zig cc -target wasm32-wasi"`. linux.c says what that has to be.
// The host is a page, node, or a program such as wasmtime. A module only asks it for
// what the program uses: names and texts of all the rest are not even in there.
#undef errno
#define errno o5_errno
static int errno;
#define O5_FROM(from, name) __attribute__((import_module(from), import_name(name)))
#define O5_WASI(name) O5_FROM("wasi_snapshot_preview1", #name) int wasi_##name
O5_WASI(fd_write)(int fd, const void *parts, int n, uint32_t *done);
O5_WASI(fd_read)(int fd, const void *parts, int n, uint32_t *done);
O5_WASI(fd_close)(int fd);
O5_WASI(fd_fdstat_get)(int fd, void *to);
O5_WASI(fd_prestat_get)(int fd, uint32_t *kind_and_size);
O5_WASI(fd_prestat_dir_name)(int fd, char *to, size_t n);
O5_WASI(path_open)(int dir, int links, const char *name, size_t n, int how, u64 rights, u64 later, int flags, int *fd);
O5_WASI(path_unlink_file)(int dir, const char *name, size_t n);
O5_WASI(path_remove_directory)(int dir, const char *name, size_t n);
O5_WASI(args_sizes_get)(size_t *n, size_t *size);
O5_WASI(args_get)(char **to, char *text);
O5_WASI(environ_sizes_get)(size_t *n, size_t *size);
O5_WASI(environ_get)(char **to, char *text);
O5_WASI(random_get)(void *to, size_t n);
O5_WASI(poll_oneoff)(const void *what, void *got, size_t n, size_t *done);
O5_WASI(clock_time_get)(int which, i64 exact, i64 *t);
O5_FROM("wasi_snapshot_preview1", "proc_exit") __attribute__((noreturn)) void wasi_proc_exit(int code);
O5_FROM("env", "o5_fail") void o5_page_fail(const char *text, size_t n);

#define _exit o5_end
#ifdef O5_PAGE
// The program works for a page and wants nothing of a system itself. Then the page need
// not look like one: it gets why the program failed, all at once.
static char o5_said[1024];
static size_t o5_said_n;
static int o5_put(int fd, const void *p, size_t n) {
    (void)fd;
    if (n > sizeof o5_said - o5_said_n) n = sizeof o5_said - o5_said_n;
    memcpy(o5_said + o5_said_n, p, n);
    o5_said_n += n;
    return 1;
}
__attribute__((noreturn)) static void _exit(int code) {
    (void)code;
    // Without the end of the line. The page may well not come back from there.
    size_t n = o5_said_n - 1;
    o5_said_n = 0;
    o5_page_fail(o5_said, n);
    __builtin_trap();
}
#define o5_read(fd, to, n) (-1)
#else
// What the host reads and writes: not on the stack, which takes more code.
static struct { const void *at; size_t n; uint32_t done; } o5_piece;
static int o5_put(int fd, const void *p, size_t n) {
    for (; n; p = (const u8 *)p + o5_piece.done, n -= o5_piece.done) {
        o5_piece.at = p;
        o5_piece.n = n;
        if ((errno = wasi_fd_write(fd, &o5_piece, 1, &o5_piece.done)) || !o5_piece.done) return 0;
    }
    return 1;
}
__attribute__((noreturn)) static void _exit(int code) { wasi_proc_exit(code); }
// What a terminal is there: 2 stands for what comes one by one, and in a terminal nobody can
// go to another place, for which 0x24 are the rights.
static int o5_tty(int fd) { static u64 is[3]; return !wasi_fd_fdstat_get(fd, is) && *(u8 *)is == 2 && !(is[1] & 0x24); }
#define O5_WATCHED() o5_tty(1)
static i64 o5_read(int fd, void *to, size_t n) {
    o5_piece.at = to;
    o5_piece.n = n;
    return (errno = wasi_fd_read(fd, &o5_piece, 1, &o5_piece.done)) ? -1 : (i64)o5_piece.done;
}
#endif

// ---- Files ----

// A name without `/` and `./` in front, which mean nothing here.
static const char *o5_plain(const char *s) {
    for (;; s++) if (*s != '/' && (*s != '.' || (s[1] && s[1] != '/'))) return s;
}
// There are only the directories that the host has opened, from 3 on. Gives the one that
// `*name` is in, and what is left of the name.
static int o5_dir(const char **name) {
    const char *s = o5_plain(*name), *rest = s;
    int dir = -1;
    size_t most = 0;
    uint32_t is[2];
    for (int fd = 3; **name && !wasi_fd_prestat_get(fd, is); fd++) {
        char text[is[1] + 1];
        if (is[0] || wasi_fd_prestat_dir_name(fd, text, is[1])) continue;
        text[is[1]] = 0;
        const char *d = o5_plain(text);
        size_t n = strlen(d);
        while (n && d[n - 1] == '/') n--;
        if ((dir >= 0 && n <= most) || memcmp(s, d, n) || (n && s[n] && s[n] != '/')) continue;
        dir = fd;
        most = n;
        rest = o5_plain(s + n);
    }
    *name = *rest ? rest : ".";
    if (dir < 0) errno = 44;
    return dir;
}
// What is made when it is not there, and made empty when it is.
enum { O5_READ = 0, O5_WRITE = 1 | 8, O5_APPEND = 1 };
static int o5_open_as(const char *name, int how) {
    int fd, dir = o5_dir(&name);
    if (dir < 0) return -1;
    errno = wasi_path_open(dir, 1, name, strlen(name), how, how == O5_READ ? 1 << 1 : 1 << 6, 0, how == O5_APPEND, &fd);
    return errno ? -1 : fd;
}
#define o5_close(fd) wasi_fd_close(fd)
static int o5_unlink(const char *name) {
    int dir = o5_dir(&name);
    if (dir < 0) return -1;
    errno = wasi_path_unlink_file(dir, name, strlen(name));
    // It is a directory, or somebody says that this is not allowed for one.
    if (errno == 31 || errno == 63) {
        int e = wasi_path_remove_directory(dir, name, strlen(name));
        if (e != 54) errno = e;
    }
    return errno ? -1 : 0;
}
#define strerror o5_strerror
static const char *strerror(int e) {
    return e == 2 ? "Permission denied" : e == 63 ? "Operation not permitted" : e == 76 ? "Capabilities insufficient" : e == 44 ? "No such file or directory"
        : e == 20 ? "File exists" : e == 54 ? "Not a directory" : e == 31 ? "Is a directory" : e == 55 ? "Directory not empty" : e == 51 ? "No space left on device"
        : e == 69 ? "Read-only file system" : e == 37 ? "Filename too long" : e == 8 ? "Bad file descriptor" : e == 28 ? "Invalid argument" : e == 52 ? "Function not implemented" : "I/O error";
}

// ---- Memory and time ----

// There is one memory, which gets longer at its end. C can tell places in it apart as
// long as they are no more than this away from each other.
#define O5_GROWS (1ull << 31)
extern u8 __heap_base[];
#define O5_PAGES ((u64)__builtin_wasm_memory_size(0) << 16)
static int o5_widen(u64 at, u64 n) { (void)at; return __builtin_wasm_memory_grow(0, n >> 16) != (size_t)-1; }
// What `o5_before` took of it for good.
static size_t o5_taken;
static u8 *o5_ground(u64 *size) {
    u8 *at = __heap_base + o5_taken;
    *size = O5_PAGES - (uintptr_t)at;
    return at;
}
static double o5_seconds(void) {
    i64 t;
    wasi_clock_time_get(1, 1000, &t);
    return t * 1e-9;
}

// ---- Start ----

// Room in front of the heap, for what the host tells once.
static void *o5_before(size_t n) {
    u8 *at = __heap_base + o5_taken;
    u64 end = (uintptr_t)at + (u64)n;
    if (end > O5_PAGES && !o5_widen(0, end - O5_PAGES + 0xFFFF)) return 0;
    o5_taken += (n + 7) & ~(size_t)7;
    return at;
}
static char **o5_environ;
#define getenv o5_getenv
static const char *getenv(const char *name) {
    size_t n = strlen(name);
    for (char **e = o5_environ; e && *e; e++) if (!memcmp(*e, name, n) && (*e)[n] == '=') return *e + n + 1;
    return 0;
}
// A list of texts from the host, as `main` gets one: `sizes` and `get` are its two calls.
#define O5_TEXTS(to, n, sizes, get) do { \
    size_t size = 0; \
    if (!sizes(&n, &size) && (to = o5_before((n + 1) * sizeof *to + size))) { to[n] = 0; get(to, (char *)(to + n + 1)); } else n = 0; \
} while (0)
// The name means something to C compilers.
#define main o5_main_of
static int main(int argc, char **argv);
static int o5_enter(void) {
    size_t n = 0;
    char **argv = 0;
#if defined O5_HAS_o5_env || defined O5_HAS_sys_envs
    O5_TEXTS(o5_environ, n, wasi_environ_sizes_get, wasi_environ_get);
#endif
#if defined O5_HAS_o5_arg || defined O5_HAS_o5_arg_count
    O5_TEXTS(argv, n, wasi_args_sizes_get, wasi_args_get);
#endif
    return main((int)n, argv);
}
#ifndef O5_DOORS
__attribute__((export_name("_start"))) void _start(void) { if (o5_enter()) _exit(1); }
#endif
// A text that comes from a page, which `o5_text` has made the room for.
#define o5_given(text) ({ u8 *o5_p = (u8 *)(text); o5_p ? (void *)(o5_p - 8) : O5_EMPTY; })

#ifdef O5_BARE_SYS
// ---- What sys.c takes from the C library ----

// Only so much of it as is done with one call of the host: bare.o5s refuses the rest.
#define environ o5_environ
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#define o5_hold(lock) (void)0
#define o5_let_go(lock) (void)0
#define atexit(f) (void)0
#define write(fd, p, n) (o5_put(fd, p, n) ? (i64)(n) : -1)
#define isatty(fd) o5_tty(fd)
#define arc4random_buf(to, n) ((void)wasi_random_get(to, n))
#define clock_gettime(which, t) o5_now(t)
__attribute__((unused)) static void o5_now(struct timespec *t) {
    i64 n = 0;
    wasi_clock_time_get(0, 1000, &n);
    *t = (struct timespec){n / 1000000000, n % 1000000000};
}
#define nanosleep(t, left) o5_nap(t)
// What it waits for is a clock, and how long.
__attribute__((unused)) static int o5_nap(const struct timespec *t) {
    u64 what[6] = {0, 0, 1, (u64)t->tv_sec * 1000000000 + t->tv_nsec, 0, 0}, got[4];
    size_t n;
    wasi_poll_oneoff(what, got, 1, &n);
    return 0;
}
#endif
