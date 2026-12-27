// What sys.c takes from a C library, for programs that have none: Linux answers nearly
// all of it with one system call. It comes behind rt.c with `o5s build --bare`, and
// only when a program uses something of sys.c. What that does not call costs nothing.
#define PATH_MAX 4096
#define INT_MAX 2147483647
enum { EINTR = 4, EBADF = 9, EEXIST = 17, EISDIR = 21, EINVAL = 22, EMFILE = 24 };
typedef i64 ssize_t, time_t;
typedef uint32_t mode_t;
#define environ o5_environ
// There are no tasks that could be faster.
#define o5_hold(lock) (void)0
#define o5_let_go(lock) (void)0
// Every way to the end leads through `o5_at_end`, and that calls `o5_put_back`.
#define atexit(f) (void)0
#define isatty o5_tty
UNUSED static int strcmp(const char *a, const char *b) {
    while (*a && *a == *b) a++, b++;
    return (u8)*a - (u8)*b;
}

// ---- Files by their paths ----

struct timespec { i64 tv_sec, tv_nsec; };
struct stat {
    u64 st_dev, st_ino, st_nlink;
    uint32_t st_mode, st_uid, st_gid, st_none;
    u64 st_rdev;
    i64 st_size, st_blksize, st_blocks;
    struct timespec st_atim, st_mtim, st_ctim;
    i64 st_more[3];
};
enum { S_IFMT = 0170000, S_IFLNK = 0120000, S_IFREG = 0100000, S_IFDIR = 0040000 };
#define S_ISDIR(mode) (((mode) & S_IFMT) == S_IFDIR)
enum { O_RDONLY = 0, O_WRONLY = 1, O_RDWR = 2, O_CREAT = 0100, O_TRUNC = 01000, O_APPEND = 02000, O_DIRECTORY = 0200000, O_CLOEXEC = 02000000, O_PATH = 010000000 };
// The third one is for new files.
#define open(...) o5_open(__VA_ARGS__, 0)
#define o5_open(path, how, mode, ...) (int)o5_call(SYS_OPENAT, -100, (i64)(path), how, mode)
#define close(fd) (int)o5_call(SYS_CLOSE, fd, 0, 0, 0)
#define read(fd, to, n) o5_call(SYS_READ, fd, (i64)(to), n, 0)
#define write(fd, p, n) o5_call(SYS_WRITE, fd, (i64)(p), n, 0)
UNUSED static int stat(const char *path, struct stat *s) { return (int)o5_call(4, (i64)path, (i64)s, 0, 0); }
UNUSED static int lstat(const char *path, struct stat *s) { return (int)o5_call(6, (i64)path, (i64)s, 0, 0); }
#define fstat(fd, s) (int)o5_call(5, fd, (i64)(s), 0, 0)
#define mkdir(path, mode) (int)o5_call(83, (i64)(path), mode, 0, 0)
#define rmdir(path) (int)o5_call(84, (i64)(path), 0, 0, 0)
#define rename(from, to) (int)o5_call(82, (i64)(from), (i64)(to), 0, 0)
#define symlink(to, path) (int)o5_call(88, (i64)(to), (i64)(path), 0, 0)
#define chmod(path, mode) (int)o5_call(90, (i64)(path), mode, 0, 0)
#define chdir(path) (int)o5_call(80, (i64)(path), 0, 0, 0)
#define getcwd(to, n) (o5_call(79, (i64)(to), n, 0, 0) > 0)
#define readlink(path, to, n) o5_call(SYS_READLINKAT, -100, (i64)(path), (i64)(to), n)
// The system knows the whole path of what is open.
UNUSED static char *realpath(const char *path, char *to) {
    char link[40] = "/proc/self/fd/", digits[20];
    int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) return 0;
    int n = o5_digits(digits + sizeof digits, fd);
    memcpy(link + 14, digits + sizeof digits - n, n);
    to = o5_zeros(PATH_MAX + 1, 1);
    i64 got = readlink(link, to, PATH_MAX);
    close(fd);
    if (got >= 0) return to;
    free(to);
    return 0;
}

// The directory that is being read: never more than one.
typedef struct { int fd, at, n; _Alignas(8) u8 b[32768]; } DIR;
struct dirent { u64 d_ino, d_off; uint16_t d_reclen; u8 d_type; char d_name[]; };
UNUSED static DIR *opendir(const char *path) {
    static DIR d;
    d.fd = open(path, O_DIRECTORY | O_CLOEXEC);
    d.at = d.n = 0;
    return d.fd < 0 ? 0 : &d;
}
UNUSED static struct dirent *readdir(DIR *d) {
    if (d->at == d->n) {
        d->at = 0;
        if ((d->n = (int)o5_call(217, d->fd, (i64)d->b, sizeof d->b, 0)) <= 0) return 0;
    }
    struct dirent *e = (struct dirent *)(d->b + d->at);
    d->at += e->d_reclen;
    return e;
}
#define closedir(d) close((d)->fd)

// ---- Open files ----

// One buffer for each, with what was read too early, or with what still has to be
// written.
typedef struct o5_file_t {
    struct o5_file_t *next;
    u64 at, n;
    int fd;
    u8 puts, fixed, end, bad;
    u8 b[4096];
} FILE;
static FILE *o5_open_files;
#define fileno(f) (f)->fd
#define ferror(f) (f)->bad
// Hands on what was written, and gives back what nobody has asked for yet.
static int fflush(FILE *f) {
    u64 n = f->n, left = n - f->at;
    int ok = 1;
    f->at = f->n = 0;
    if (f->puts) { if (!o5_put(f->fd, f->b, n)) f->bad = 1, ok = 0; }
    else if (left) o5_call(8, f->fd, -(i64)left, 1, 0);
    f->puts = 0;
    return ok - 1;
}
static void o5_flush_files(void) { for (FILE *f = o5_open_files; f; f = f->next) if (f->puts) fflush(f); }
UNUSED static FILE *o5_fopen(const char *path, const char *mode) {
    int more = mode[1] == '+', how = *mode == 'r' ? 0 : *mode == 'w' ? O_CREAT | O_TRUNC : O_CREAT | O_APPEND;
    int fd = open(path, how | (more ? O_RDWR : *mode == 'r' ? O_RDONLY : O_WRONLY) | O_CLOEXEC, 0666);
    if (fd < 0) return 0;
    FILE *f = o5_zeros(1, sizeof *f);
    f->fd = fd;
    f->fixed = *mode == 'r' && !more;
    f->next = o5_open_files;
    o5_open_files = f;
    o5_files_out = o5_flush_files;
    return f;
}
UNUSED static int fclose(FILE *f) {
    int bad = fflush(f);
    if (close(f->fd)) bad = -1;
    FILE **p = &o5_open_files;
    while (*p != f) p = &(*p)->next;
    *p = f->next;
    free(f);
    return bad;
}
// How much there is in the buffer, after filling it again if there was nothing. A file
// that was at its end stays there until `fseeko`.
static u64 o5_ahead(FILE *f) {
    if (f->puts) fflush(f);
    if (f->at < f->n || f->end) return f->n - f->at;
    i64 n = read(f->fd, f->b, sizeof f->b);
    f->end = !n;
    f->bad |= n < 0;
    f->at = 0;
    return f->n = n < 0 ? 0 : n;
}
UNUSED static u64 fread(void *to, u64 one, u64 n, FILE *f) {
    u64 got = 0;
    for (u64 k; got < n && (k = o5_ahead(f)); got += k) {
        if (k > n - got) k = n - got;
        memcpy((u8 *)to + got, f->b + f->at, k);
        f->at += k;
    }
    return got;
}
// The next line without its end, or null when nothing is left.
UNUSED static void *o5_line_of(O5 *c, FILE *f) {
    O5Buf b = o5_fbegin(c);
    u8 *end = 0;
    for (u64 k; !end && (k = o5_ahead(f));) {
        u8 *from = f->b + f->at;
        if ((end = memchr(from, '\n', k))) k = end - from;
        o5_ftext(c, &b, from, k);
        f->at += k + (end != 0);
    }
    if (!end && !b.n) return 0;
    if (b.n && b.b[b.n - 1] == '\r') b.n--;
    return o5_fend(c, &b);
}
#define o5_line o5_line_of
UNUSED static u64 fwrite(const void *p, u64 one, u64 n, FILE *f) {
    if (f->fixed) { errno = EBADF; f->bad = 1; return 0; }
    if (!f->puts || n > sizeof f->b - f->n) if (fflush(f)) return 0;
    if (n > sizeof f->b) {
        if (o5_put(f->fd, p, n)) return n;
        f->bad = 1;
        return 0;
    }
    memcpy(f->b + f->n, p, n);
    f->n += n;
    f->puts = 1;
    return n;
}
UNUSED static int fseeko(FILE *f, i64 at, int from) {
    if (fflush(f)) return -1;
    f->end = 0;
    return o5_call(8, f->fd, at, from, 0) < 0 ? -1 : 0;
}
#define ftello(f) o5_call(8, (f)->fd, 0, 1, 0)

// ---- The machine, this process and time ----

#define _SC_NPROCESSORS_ONLN 84
// How many processors there are, from a list like "0-3,8".
UNUSED static i64 sysconf(int what) {
    (void)what;
    char s[256];
    int fd = open("/sys/devices/system/cpu/online", O_RDONLY);
    i64 got = read(fd, s, sizeof s), all = 0, from = -1, n = 0;
    close(fd);
    for (i64 i = 0; i < got; i++) {
        if (s[i] >= '0') { n = n * 10 + s[i] - '0'; continue; }
        if (s[i] == '-') from = n;
        else { all += from < 0 ? 1 : n - from + 1; from = -1; }
        n = 0;
    }
    return all;
}
UNUSED static void gethostname(char *to, u64 n) {
    // Six names of 65 bytes, and this is the second.
    char all[6 * 65];
    if (o5_call(63, (i64)all, 0, 0, 0) >= 0) memcpy(to, all + 65, 65);
}
#define getpid() o5_call(39, 0, 0, 0, 0)
// Both change the list of the program, whose texts stay where they are. The place of a
// name in it, or the end.
static char **o5_env_at(const char *name, u64 n) {
    char **e = environ;
    while (*e && (memcmp(*e, name, n) || (*e)[n] != '=')) e++;
    return e;
}
UNUSED static int unsetenv(const char *name) {
    u64 n = strlen(name);
    if (!n || memchr(name, '=', n)) { errno = EINVAL; return -1; }
    for (char **e; *(e = o5_env_at(name, n));) do *e = e[1]; while (*e++);
    return 0;
}
UNUSED static int setenv(const char *name, const char *value, int over) {
    (void)over;
    u64 n = strlen(name), size = strlen(value) + 1;
    if (!n || memchr(name, '=', n)) { errno = EINVAL; return -1; }
    char **e = o5_env_at(name, n), *s = o5_space(0, n + 1 + size);
    memcpy(s, name, n);
    s[n] = '=';
    memcpy(s + n + 1, value, size);
    if (!*e) {
        // One more, and the end.
        u64 all = e - environ;
        char **to = o5_space(0, (all + 2) * sizeof *to);
        memcpy(to, environ, all * sizeof *to);
        environ = to;
        e = to + all;
        e[1] = 0;
    }
    *e = s;
    return 0;
}
enum { CLOCK_REALTIME = 0 };
#define clock_gettime(which, t) o5_call(SYS_CLOCK_GETTIME, which, (i64)(t), 0, 0)
#define nanosleep(t, left) o5_call(35, (i64)(t), (i64)(left), 0, 0)
#define SYS_getrandom 318
#define syscall(n, a, b, how) o5_call(n, (i64)(a), b, how, 0)

// ---- Local time ----

// A number of so many bytes, the highest first.
static i64 o5_zone_num(const u8 *p, int n) {
    i64 v = (int8_t)*p;
    while (--n) v = v << 8 | *++p;
    return v;
}
// `[-]h[:m[:s]]` in seconds.
static i64 o5_zone_time(const char **s) {
    int neg = **s == '-';
    i64 all = 0;
    if (neg || **s == '+') ++*s;
    for (i64 part = 3600;; part /= 60, ++*s) {
        i64 n = 0;
        while ((u8)(**s - '0') < 10) n = n * 10 + *(*s)++ - '0';
        all += n * part;
        if (**s != ':') return neg ? -all : all;
    }
}
// The days from 1970 until a year begins, and those of a year before a month.
static i64 o5_year_day(i64 y) { return 365 * y + (y + 3) / 4 - (y + 99) / 100 + (y + 399) / 400 - 719528; }
static i64 o5_month_day(i64 y, i64 m) { return (367 * m - 362) / 12 - (m < 3 ? 0 : 367 - o5_year_day(y + 1) + o5_year_day(y)); }
// How many seconds a rule like `CET-1CEST,M3.5.0,M10.5.0/3` is ahead of UTC at a time.
static i64 o5_zone_rule(const char *s, i64 t) {
    // Without summer time, with it, and when each of them ends. The years before 1970 are
    // like that one, as everywhere else.
    i64 ahead[2], end[2], y = 1971 + (t < 0 ? 0 : t) / 31536000;
    while (o5_year_day(y) * 86400 > t && y > 1970) y--;
    for (int i = 0; i < 2; i++) {
        const char *name = s;
        if (*s == '<') while (*s && *s++ != '>');
        else while ((u8)((*s | 32) - 'a') < 26) s++;
        int none = !*s || *s == ',';
        if (!i && (none || s - name < 3)) return 0;
        ahead[i] = none ? *ahead + 3600 : -o5_zone_time(&s);
        if (!i && !*s) return *ahead;
    }
    if (!*s) s = ",M3.2.0,M11.1.0";
    for (int i = 0; i < 2; i++) {
        // Month, week and day of the week, or a day of the year.
        i64 v[3], from = o5_year_day(y);
        char kind = *++s;
        if (kind > '9') s++;
        for (int k = 0; k < 3; k++) {
            v[k] = 0;
            while ((u8)(*s - '0') < 10) v[k] = v[k] * 10 + *s++ - '0';
            if (*s == '.') s++;
        }
        if (kind == 'M') {
            i64 first = from + o5_month_day(y, *v);
            i64 day = first + (v[2] - first - 4 + 7000000) % 7 + (v[1] - 1) * 7;
            from = day < from + o5_month_day(y, *v + 1) ? day : day - 7;
        }
        // The days behind `J` leave out the one that not every year has.
        else from += *v - (kind == 'J' && (*v < 60 || o5_month_day(y, 3) == 59));
        i64 time = 7200;
        if (*s == '/') s++, time = o5_zone_time(&s);
        end[i] = from * 86400 + time - ahead[i];
    }
    return ahead[*end > end[1] ? t < end[1] || t >= *end : t >= *end && t < end[1]];
}
// The same from the files that all systems have for this: when it changes, for as long as
// that is known, and at the end a rule for the time after that.
static i64 o5_zone(i64 t) {
    static u8 b[65536];
    static const char *rule;
    static i64 n;
    if (!rule) {
        const char *tz = getenv("TZ");
        rule = "";
        if (tz && *tz == ':') tz++;
        char path[PATH_MAX] = "/usr/share/zoneinfo/";
        u64 len = tz ? strlen(tz) : 0;
        if (tz && *tz != '/' && len < 4000) memcpy(path + 20, len ? tz : "UTC", len ? len + 1 : 4);
        int fd = open(!tz ? "/etc/localtime" : *tz == '/' ? tz : path, O_RDONLY | O_CLOEXEC);
        n = read(fd, b, sizeof b - 1);
        close(fd);
        if (n < 44 || memcmp(b, "TZif", 4)) { n = 0; if (tz) rule = tz; }
        // The rule is the last line.
        else b[n - 1] = 0;
    }
    if (!n) return o5_zone_rule(rule, t);
    const u8 *p = b;
    // Newer files say all of it twice, and better the second time.
    for (int wide = 4;; wide = 8) {
        i64 v[6];
        for (int i = 0; i < 6; i++) v[i] = o5_zone_num(p + 20 + i * 4, 4);
        const u8 *at = p + 44, *kinds = at + v[3] * wide, *types = kinds + v[3], *end = types + v[4] * 6 + v[5] + v[2] * (wide + 4) + v[1] + v[0];
        if (wide == 4 && p[4]) { p = end; continue; }
        i64 i = 0, kind = 0;
        while (i < v[3] && o5_zone_num(at + i * wide, wide) <= t) i++;
        if (i) kind = kinds[i - 1];
        else while (kind < v[4] - 1 && types[kind * 6 + 4]) kind++;
        if (i == v[3] && wide == 8 && end[1]) return o5_zone_rule((char *)end + 1, t);
        return o5_zone_num(types + kind * 6, 4);
    }
}

// ---- The terminal ----

struct winsize { uint16_t ws_row, ws_col, ws_xpixel, ws_ypixel; };
struct termios { uint32_t c_iflag, c_oflag, c_cflag, c_lflag; u8 c_line, c_cc[31]; };
struct pollfd { int fd; int16_t events, revents; };
enum { ICANON = 2, ECHO = 8, ISIG = 1, IEXTEN = 0100000, IXON = 02000, ICRNL = 0400, VTIME = 5, VMIN = 6, POLLIN = 1, TIOCGWINSZ = 0x5413 };
#define ioctl(fd, what, with) o5_call(SYS_IOCTL, fd, what, (i64)(with), 0)
#define tcgetattr(fd, t) ioctl(fd, 0x5401, t)
// With the output that is on its way already.
#define tcsetattr(fd, how, t) ioctl(fd, 0x5403, t)
#define tcflush(fd, what) ioctl(fd, 0x540B, 0)
#define poll(p, n, ms) o5_call(7, (i64)(p), n, ms, 0)

// ---- Sockets, for the window ----

struct sockaddr_un { uint16_t sun_family; char sun_path[108]; };
enum { AF_UNIX = 1, SOCK_STREAM = 1 };
#define SOCK_CLOEXEC 02000000
#define MSG_NOSIGNAL 0x4000
#define socket(family, kind, how) (int)o5_call(41, family, kind, how, 0)
#define connect(fd, to, n) o5_call(42, fd, (i64)(to), n, 0)
#define send(fd, p, n, how) o5_call6(44, fd, (i64)(p), n, how, 0, 0)

// ---- Signals ----

enum { SIGHUP = 1, SIGINT = 2, SIGQUIT = 3, SIGTERM = 15 };
typedef void (*O5Handler)(int);
#define SIG_DFL (O5Handler)0
#define SIG_IGN (O5Handler)1
// No handler here ever comes back: the same signal ends the program at once, since it is
// not held up meanwhile. So there is no way back to name, though the system insists on
// one.
UNUSED static O5Handler signal(int sig, O5Handler f) {
    struct { O5Handler f; u64 how; void *back; u64 held; } now = {f, 0x44000000, 0, 0}, was;
    return o5_call(13, sig, (i64)&now, (i64)&was, 8) < 0 ? 0 : was.f;
}
#define raise(sig) o5_call(62, getpid(), sig, 0, 0)
