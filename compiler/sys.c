// What the standard library needs from the system: files, processes, time, the
// terminal and the network. A program gets this file only if it uses any of it.
//
// Functions that can fail return null, 0 or -1 and leave the reason for `o5_why`.
#ifndef O5_SYS
#define O5_SYS
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <conio.h>
#include <direct.h>
#include <winsock2.h>
#include <ws2tcpip.h>
__declspec(dllimport) int __cdecl rand_s(unsigned int *);
#else
#include <arpa/inet.h>
#include <dirent.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <termios.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
extern char **environ;
#endif

#define TXT(p) ((char *)((O5Str *)(p))->b)
UNUSED static void *sys_text(O5 *c, const char *s) { return o5_str(c, s, strlen(s)); }
UNUSED static void *sys_ints(O5 *c, const i64 *v, i64 n) {
    O5List *l = o5_list(c, T_RAW, 8, n, n);
    memcpy(l->d, v, n * 8);
    return l;
}
#ifdef _WIN32
// The reason why a function of Windows failed. Returns 0.
COLD UNUSED static int sys_fault(O5 *c, DWORD code) {
    wchar_t w[200];
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, code, 0, w, 200, 0);
    while (n && (w[n - 1] <= ' ' || w[n - 1] == '.')) n--;
    w[n] = 0;
    if (!n || !WideCharToMultiByte(CP_UTF8, 0, w, -1, c->why, sizeof c->why, 0, 0)) snprintf(c->why, sizeof c->why, "error %lu", code);
    return 0;
}
#define SYS_FAULT() sys_fault(c, GetLastError())
#else
#define SYS_FAULT() o5_fault(c)
#endif

// ---- Files ----

// Kind (1 file, 2 directory, 3 link, 4 something else), size, nanoseconds
// since 1970 of the last change, permissions.
UNUSED static void *sys_stat(O5 *c, void *path, i64 follow) {
#ifdef _WIN32
    WIN32_FILE_ATTRIBUTE_DATA a;
    (void)follow;
    if (!GetFileAttributesExW(o5_wide(TXT(path)), GetFileExInfoStandard, &a)) { SYS_FAULT(); return 0; }
    i64 ticks = (i64)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    int dir = (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, ro = (a.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
    i64 v[4] = {dir ? 2 : 1, (i64)a.nFileSizeHigh << 32 | a.nFileSizeLow, (ticks - 116444736000000000ll) * 100, ro ? 0444 : 0666};
#else
    struct stat s;
    if ((follow ? stat : lstat)(TXT(path), &s)) { o5_fault(c); return 0; }
    mode_t k = s.st_mode & S_IFMT;
#ifdef __APPLE__
    struct timespec t = s.st_mtimespec;
#else
    struct timespec t = s.st_mtim;
#endif
    i64 v[4] = {k == S_IFREG ? 1 : k == S_IFDIR ? 2 : k == S_IFLNK ? 3 : 4, s.st_size, t.tv_sec * 1000000000ll + t.tv_nsec, s.st_mode & 07777};
#endif
    return sys_ints(c, v, 4);
}
// The names in a directory, in no particular order.
UNUSED static void *sys_dir(O5 *c, void *path) {
    void *l = o5_list(c, T_REFS, 8, 0, 0);
#ifdef _WIN32
    O5Buf b = o5_fbegin(c);
    o5_ftext(c, &b, TXT(path), ((O5Str *)path)->n);
    o5_ftext(c, &b, "\\*", 2);
    WIN32_FIND_DATAW e;
    HANDLE h = FindFirstFileW(o5_wide(TXT(o5_fend(c, &b))), &e);
    if (h == INVALID_HANDLE_VALUE) { SYS_FAULT(); return 0; }
    do if (wcscmp(e.cFileName, L".") && wcscmp(e.cFileName, L"..")) o5_pushr(c, l, o5_narrow(c, e.cFileName)); while (FindNextFileW(h, &e));
    FindClose(h);
#else
    DIR *d = opendir(TXT(path));
    if (!d) { o5_fault(c); return 0; }
    for (struct dirent *e; (e = readdir(d));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) o5_pushr(c, l, sys_text(c, e->d_name));
    closedir(d);
#endif
    return l;
}
// With `own` nobody else can look into it.
UNUSED static i64 sys_mkdir(O5 *c, void *path, i64 own) {
    (void)c;
#ifdef _WIN32
    (void)own;
    return !_wmkdir(o5_wide(TXT(path))) || o5_fault(c);
#else
    return !mkdir(TXT(path), own ? 0700 : 0777) || o5_fault(c);
#endif
}
UNUSED static i64 sys_rmdir(O5 *c, void *path) {
    (void)c;
#ifdef _WIN32
    return !_wrmdir(o5_wide(TXT(path))) || o5_fault(c);
#else
    return !rmdir(TXT(path)) || o5_fault(c);
#endif
}
UNUSED static i64 sys_rename(O5 *c, void *from, void *to) {
    (void)c;
#ifdef _WIN32
    return MoveFileExW(o5_wide(TXT(from)), o5_wide(TXT(to)), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) || SYS_FAULT();
#else
    return !rename(TXT(from), TXT(to)) || o5_fault(c);
#endif
}
UNUSED static i64 sys_copy(O5 *c, void *from, void *to) {
    (void)c;
#ifdef _WIN32
    return CopyFileW(o5_wide(TXT(from)), o5_wide(TXT(to)), 0) || SYS_FAULT();
#else
    struct stat s, t;
    int a = open(TXT(from), O_RDONLY), ok = 1;
    if (a < 0 || fstat(a, &s)) { o5_fault(c); if (a >= 0) close(a); return 0; }
    // Opening the same file for writing would empty it.
    if (!stat(TXT(to), &t) && s.st_dev == t.st_dev && s.st_ino == t.st_ino) { close(a); return 1; }
    int b = open(TXT(to), O_WRONLY | O_CREAT | O_TRUNC, s.st_mode & 0777);
    if (b < 0) { o5_fault(c); close(a); return 0; }
    char buf[65536];
    for (ssize_t n; ok && (n = read(a, buf, sizeof buf)) != 0;) {
        ok = n > 0;
        for (ssize_t at = 0, w; ok && at < n; at += w) ok = (w = write(b, buf + at, n - at)) > 0;
    }
    if (!ok) o5_fault(c);
    close(a);
    if (close(b) && ok) ok = o5_fault(c);
    return ok;
#endif
}
UNUSED static i64 sys_link(O5 *c, void *to, void *path) {
    (void)c;
#ifdef _WIN32
    DWORD a = GetFileAttributesW(o5_wide(TXT(to)));
    return CreateSymbolicLinkW(o5_wide(TXT(path)), o5_wide(TXT(to)), a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY ? 3 : 2) || SYS_FAULT();
#else
    return !symlink(TXT(to), TXT(path)) || o5_fault(c);
#endif
}
UNUSED static i64 sys_chmod(O5 *c, void *path, i64 mode) {
    (void)c;
#ifdef _WIN32
    return !_wchmod(o5_wide(TXT(path)), mode & 0200 ? _S_IREAD | _S_IWRITE : _S_IREAD) || o5_fault(c);
#else
    return !chmod(TXT(path), (mode_t)mode) || o5_fault(c);
#endif
}
// The whole path, without links and dots.
UNUSED static void *sys_full(O5 *c, void *path) {
#ifdef _WIN32
    wchar_t w[4096];
    DWORD n = GetFullPathNameW(o5_wide(TXT(path)), 4096, w, 0);
    if (!n || n >= 4096 || GetFileAttributesW(w) == INVALID_FILE_ATTRIBUTES) { SYS_FAULT(); return 0; }
    return o5_narrow(c, w);
#else
    char *s = realpath(TXT(path), 0);
    if (!s) { o5_fault(c); return 0; }
    void *r = sys_text(c, s);
    free(s);
    return r;
#endif
}
UNUSED static void *sys_cwd(O5 *c) {
#ifdef _WIN32
    wchar_t w[4096];
    if (!_wgetcwd(w, 4096)) { o5_fault(c); return 0; }
    return o5_narrow(c, w);
#else
    char s[PATH_MAX];
    if (!getcwd(s, sizeof s)) { o5_fault(c); return 0; }
    return sys_text(c, s);
#endif
}
UNUSED static i64 sys_cd(O5 *c, void *path) {
    (void)c;
#ifdef _WIN32
    return !_wchdir(o5_wide(TXT(path))) || o5_fault(c);
#else
    return !chdir(TXT(path)) || o5_fault(c);
#endif
}

// Open files. The program holds the address, and 0 once it is closed.
UNUSED static i64 sys_open(O5 *c, void *path, void *mode) {
    (void)c;
    FILE *f = o5_fopen(TXT(path), TXT(mode));
    if (!f) o5_fault(c);
    return (i64)f;
}
// At most `n` bytes; null at the end.
UNUSED static void *sys_read(O5 *c, i64 h, i64 n) {
    FILE *f = (FILE *)h;
    O5Buf b = o5_fbegin(c);
    while (n > 0) {
        u64 want = n < 65536 ? n : 65536, got = fread(o5_room(c, &b, want), 1, want, f);
        b.n += got;
        n -= got;
        if (got < want) break;
    }
    if (ferror(f)) o5_fault(c);
    return b.n || n <= 0 ? o5_fend(c, &b) : 0;
}
UNUSED static void *sys_line(O5 *c, i64 h) { return o5_line(c, (FILE *)h); }
UNUSED static i64 sys_write(O5 *c, i64 h, void *text) {
    (void)c;
    O5Str *s = text;
    return fwrite(s->b, 1, s->n, (FILE *)h) == (size_t)s->n || o5_fault(c);
}
// `from`: 0 the start, 1 here, 2 the end. Gives the new place, or -1.
UNUSED static i64 sys_seek(O5 *c, i64 h, i64 at, i64 from) {
    (void)c;
#ifdef _WIN32
    if (!_fseeki64((FILE *)h, at, (int)from)) return _ftelli64((FILE *)h);
#else
    if (!fseeko((FILE *)h, at, (int)from)) return ftello((FILE *)h);
#endif
    o5_fault(c);
    return -1;
}
UNUSED static i64 sys_flush(O5 *c, i64 h) { (void)c; return !fflush((FILE *)h) || o5_fault(c); }
UNUSED static i64 sys_close(O5 *c, i64 h) { (void)c; return !fclose((FILE *)h) || o5_fault(c); }

// ---- The machine and this process ----

UNUSED static void *sys_os(O5 *c) {
#ifdef _WIN32
    return sys_text(c, "windows");
#elif defined __APPLE__
    return sys_text(c, "macos");
#elif defined __linux__
    return sys_text(c, "linux");
#else
    return sys_text(c, "unix");
#endif
}
UNUSED static void *sys_cpu(O5 *c) {
#ifdef __x86_64__
    return sys_text(c, "x86-64");
#elif defined __aarch64__
    return sys_text(c, "arm64");
#elif defined __riscv
    return sys_text(c, "riscv");
#else
    return sys_text(c, "unknown");
#endif
}
UNUSED static i64 sys_cores(O5 *c) {
    (void)c;
#ifdef _WIN32
    SYSTEM_INFO s;
    GetSystemInfo(&s);
    return s.dwNumberOfProcessors;
#else
    i64 n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? n : 1;
#endif
}
UNUSED static void *sys_machine(O5 *c) {
#ifdef _WIN32
    wchar_t w[256];
    DWORD n = 256;
    return GetComputerNameW(w, &n) ? o5_narrow(c, w) : O5_EMPTY;
#else
    char s[256] = "";
    gethostname(s, sizeof s - 1);
    return sys_text(c, s);
#endif
}
UNUSED static i64 sys_pid(O5 *c) {
    (void)c;
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return getpid();
#endif
}
// The file of the program that runs.
UNUSED static void *sys_self(O5 *c) {
#ifdef _WIN32
    wchar_t w[4096];
    DWORD n = GetModuleFileNameW(0, w, 4096);
    if (n && n < 4096) return o5_narrow(c, w);
#elif defined __linux__
    char s[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", s, sizeof s);
    if (n > 0) return o5_str(c, s, n);
#endif
    return c->argc ? sys_text(c, c->argv[0]) : O5_EMPTY;
}
// Null takes it away.
UNUSED static i64 sys_set_env(O5 *c, void *name, void *value) {
    (void)c;
#ifdef _WIN32
    // Both the system and the C library keep a list.
    wchar_t *n = o5_wide(TXT(name)), *v = value ? o5_wide(TXT(value)) : 0;
    _wputenv_s(n, v ? v : L"");
    return SetEnvironmentVariableW(n, v) || !v || SYS_FAULT();
#else
    o5_hold(&o5_in_env);
    int bad = value ? setenv(TXT(name), TXT(value), 1) : unsetenv(TXT(name));
    o5_let_go(&o5_in_env);
    return !bad || o5_fault(c);
#endif
}
// Every `name=value`.
UNUSED static void *sys_envs(O5 *c) {
    void *l = o5_list(c, T_REFS, 8, 0, 0);
#ifdef _WIN32
    wchar_t *all = GetEnvironmentStringsW();
    for (wchar_t *w = all; w && *w; w += wcslen(w) + 1) if (*w != '=') o5_pushr(c, l, o5_narrow(c, w));
    if (all) FreeEnvironmentStringsW(all);
#else
    for (char **e = environ; e && *e; e++) o5_pushr(c, l, sys_text(c, *e));
#endif
    return l;
}

// ---- Other processes ----

// What a shell command prints; `sys_code` is its exit code then.
UNUSED static void *sys_sh(O5 *c, void *cmd) {
    o5_flush(c);
#ifdef _WIN32
    O5Buf l = o5_fbegin(c);
    // The shell there drops the first and the last quote of a line.
    o5_ftext(c, &l, "\"", 1);
    o5_ftext(c, &l, TXT(cmd), ((O5Str *)cmd)->n);
    o5_ftext(c, &l, "\"", 1);
    FILE *f = _wpopen(o5_wide(TXT(o5_fend(c, &l))), L"rb");
    if (!f) { o5_fault(c); return 0; }
    void *s = o5_slurp(c, f);
    c->code = _pclose(f);
#else
    FILE *f = popen(TXT(cmd), "r");
    if (!f) { o5_fault(c); return 0; }
    void *s = o5_slurp(c, f);
    int r = pclose(f);
    c->code = WIFEXITED(r) ? WEXITSTATUS(r) : 128 + WTERMSIG(r);
#endif
    return s;
}
UNUSED static i64 sys_code(O5 *c) { return c->code; }
// Starts a program with arguments, without a shell between. 0 when it fails.
UNUSED static i64 sys_spawn(O5 *c, void *args) {
    O5List *l = args;
    O5Str **s = l->d;
    if (!l->n) { snprintf(c->why, sizeof c->why, "no program is named"); return 0; }
    o5_flush(c);
#ifdef _WIN32
    O5Buf b = o5_fbegin(c);
    for (i64 i = 0; i < l->n; i++) {
        const char *t = TXT(s[i]);
        i64 back = 0;
        o5_ftext(c, &b, i ? " \"" : "\"", i ? 2 : 1);
        // Backslashes only count in front of a quote.
        for (; *t; t++) {
            if (*t == '"') for (back++; back; back--) o5_ftext(c, &b, "\\", 1);
            back = *t == '\\' ? back + 1 : 0;
            o5_ftext(c, &b, t, 1);
        }
        for (; back; back--) o5_ftext(c, &b, "\\", 1);
        o5_ftext(c, &b, "\"", 1);
    }
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION p;
    if (!CreateProcessW(0, o5_wide(TXT(o5_fend(c, &b))), 0, 0, 1, 0, 0, 0, &si, &p)) return SYS_FAULT();
    CloseHandle(p.hThread);
    return (i64)p.hProcess;
#else
    char **v = malloc((l->n + 1) * sizeof *v);
    for (i64 i = 0; i < l->n; i++) v[i] = TXT(s[i]);
    v[l->n] = 0;
    pid_t pid;
    int r = posix_spawnp(&pid, v[0], 0, 0, v, environ);
    free(v);
    if (r) { errno = r; return o5_fault(c); }
    return pid;
#endif
}
// The exit code of a program from `sys_spawn`, or -1 while it runs.
UNUSED static i64 sys_wait(O5 *c, i64 h, i64 block) {
    o5_flush(c);
#ifdef _WIN32
    DWORD code;
    if (WaitForSingleObject((HANDLE)h, block ? INFINITE : 0) != WAIT_OBJECT_0) return -1;
    GetExitCodeProcess((HANDLE)h, &code);
    CloseHandle((HANDLE)h);
    return code;
#else
    int s;
    pid_t r;
#if defined O5_TSK && defined SYS_pidfd_open
    if (block && tsk_inside(c)) {
        i64 fd = syscall(SYS_pidfd_open, (pid_t)h, 0);
        if (fd >= 0) { tsk_io_wait(c, &fd, 1, 0, FOREVER); tsk_io_closed(fd); close((int)fd); }
    }
#endif
    while ((r = waitpid((pid_t)h, &s, block ? 0 : WNOHANG)) < 0 && errno == EINTR);
    if (r != h) return -1;
    return WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
#endif
}
UNUSED static i64 sys_kill(O5 *c, i64 h, i64 hard) {
    (void)c;
#ifdef _WIN32
    (void)hard;
    return TerminateProcess((HANDLE)h, 1) || SYS_FAULT();
#else
    return !kill((pid_t)h, hard ? SIGKILL : SIGTERM) || o5_fault(c);
#endif
}

// ---- Time and chance ----

// Nanoseconds since 1970 in UTC.
UNUSED static i64 sys_now(O5 *c) {
    (void)c;
#ifdef _WIN32
    FILETIME f;
    GetSystemTimePreciseAsFileTime(&f);
    return (((i64)f.dwHighDateTime << 32 | f.dwLowDateTime) - 116444736000000000ll) * 100;
#else
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return t.tv_sec * 1000000000ll + t.tv_nsec;
#endif
}
// How many seconds local time is ahead of UTC at a time.
UNUSED static i64 sys_zone(O5 *c, i64 seconds) {
    (void)c;
    time_t t = seconds;
#ifdef _WIN32
    struct tm *l = localtime(&t);
    return l ? (i64)_mkgmtime(l) - seconds : 0;
#else
    struct tm l;
    return localtime_r(&t, &l) ? l.tm_gmtoff : 0;
#endif
}
UNUSED static void sys_sleep(O5 *c, double s) {
    o5_flush(c);
#ifdef O5_TSK
    if (tsk_inside(c)) { tsk_nap(c, s); return; }
#endif
    if (!(s > 0)) return;
#ifdef _WIN32
    Sleep(s > 4e6 ? 4000000000u : (DWORD)ceil(s * 1000));
#else
    if (s > 1e9) s = 1e9;
    struct timespec t = {(time_t)s, (long)((s - (time_t)s) * 1e9)};
    while (nanosleep(&t, &t) && errno == EINTR);
#endif
}
// Bytes nobody can guess.
UNUSED static void *sys_random(O5 *c, i64 n) {
    O5Buf b = o5_fbegin(c);
    if (n < 0) n = 0;
    u8 *p = o5_room(c, &b, n);
#ifdef _WIN32
    for (i64 i = 0; i < n; i++) { unsigned v = 0; rand_s(&v); p[i] = v >> 8; }
#elif defined __linux__
    for (i64 i = 0; i < n;) { ssize_t r = syscall(SYS_getrandom, p + i, n - i, 0); if (r > 0) i += r; }
#else
    arc4random_buf(p, n);
#endif
    b.n += n;
    return o5_fend(c, &b);
}

// ---- The terminal ----

UNUSED static i64 sys_tty(O5 *c, i64 fd) {
    (void)c;
#ifdef _WIN32
    DWORD mode;
    HANDLE h = GetStdHandle(fd == 0 ? STD_INPUT_HANDLE : fd == 1 ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
    if (!GetConsoleMode(h, &mode)) return 0;
    // Old consoles only understand colours after being asked to.
    return fd > 0 ? SetConsoleMode(h, mode | 4) != 0 : 1;
#else
    return isatty((int)fd);
#endif
}
// Columns << 32 | rows, or 0 without a terminal.
UNUSED static i64 sys_size(O5 *c) {
    (void)c;
#ifdef _WIN32
    CONSOLE_SCREEN_BUFFER_INFO i;
    if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &i) && !GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &i)) return 0;
    return (i64)(i.srWindow.Right - i.srWindow.Left + 1) << 32 | (i.srWindow.Bottom - i.srWindow.Top + 1);
#else
    struct winsize w;
    for (int fd = 2; fd >= 0; fd--) if (!ioctl(fd, TIOCGWINSZ, &w) && w.ws_col) return (i64)w.ws_col << 32 | w.ws_row;
    return 0;
#endif
}
#ifndef _WIN32
static struct termios sys_cooked;
static int sys_is_raw;
UNUSED static void sys_cook(void) { if (sys_is_raw) { tcsetattr(0, TCSADRAIN, &sys_cooked); sys_is_raw = 0; } }
#endif
// Keys one by one and unseen, or whole lines again.
UNUSED static void sys_raw(O5 *c, i64 on) {
    (void)c;
#ifndef _WIN32
    if (!on) { sys_cook(); return; }
    if (sys_is_raw || tcgetattr(0, &sys_cooked)) return;
    static int once;
    if (!once++) atexit(sys_cook);
    struct termios t = sys_cooked;
    t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSADRAIN, &t);
    sys_is_raw = 1;
#else
    (void)on;
#endif
}
// The next byte of input, -1 at its end, -2 when none comes within `ms`
// milliseconds. A negative `ms` waits for ever.
UNUSED static i64 sys_key(O5 *c, i64 ms) {
    o5_flush(c);
#ifdef _WIN32
    // Arrow keys arrive as two codes; the letters are those of a terminal.
    static int queue[3], n;
    if (n) return queue[--n];
    if (ms >= 0) {
        ULONGLONG end = GetTickCount64() + ms;
        while (!_kbhit()) { if (GetTickCount64() >= end) return -2; Sleep(5); }
    }
    int k = _getch();
    if (k == 0 || k == 224) {
        int code = _getch(), to = code == 72 ? 'A' : code == 80 ? 'B' : code == 77 ? 'C' : code == 75 ? 'D' : code == 71 ? 'H' : code == 79 ? 'F' : 0;
        if (!to) return 0;
        queue[0] = to; queue[1] = '['; n = 2;
        return 27;
    }
    return k;
#else
    if (ms >= 0) {
        struct pollfd p = {0, POLLIN, 0};
        if (poll(&p, 1, ms > INT_MAX ? INT_MAX : (int)ms) <= 0) return -2;
    }
    u8 b;
    return read(0, &b, 1) == 1 ? b : -1;
#endif
}

// ---- The network ----

#ifdef _WIN32
typedef SOCKET Sock;
#define NO_SOCK INVALID_SOCKET
#define NET_FAULT() sys_fault(c, WSAGetLastError())
#define NET_LATER (WSAGetLastError() == WSAEWOULDBLOCK)
#define NET_LATE() sys_fault(c, WSAETIMEDOUT)
#define poll WSAPoll
#define MSG_NOSIGNAL 0
static void net_on(void) { static int done; WSADATA d; if (!done++) WSAStartup(0x202, &d); }
#else
typedef int Sock;
#define NO_SOCK (-1)
#define NET_FAULT() o5_fault(c)
#define NET_LATER (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS)
#define NET_LATE() (errno = ETIMEDOUT, o5_fault(c))
#define closesocket close
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
static void net_on(void) {}
#endif

UNUSED static void net_close(O5 *c, i64 h) {
    (void)c;
#ifdef O5_TSK
    tsk_io_closed(h);
#endif
    closesocket((Sock)h);
}
// Programs that are started from here do not get the socket, and nothing it is
// asked for blocks: whoever has to wait does so in `net_wait`.
static Sock net_own(Sock s) {
    if (s == NO_SOCK) return s;
#ifdef _WIN32
    u_long on = 1;
    SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
    ioctlsocket(s, FIONBIO, &on);
#else
    fcntl(s, F_SETFD, FD_CLOEXEC);
    fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
#endif
    return s;
}
// Waits until one of `n` sockets can be read, or written to if `w`, and gives 0
// when that takes more than so many seconds; less than 0 is for ever.
static int net_wait(O5 *c, const i64 *fd, i64 n, int w, double seconds) {
    o5_flush(c);
#ifdef O5_TSK
    if (tsk_inside(c)) return tsk_io_wait(c, fd, n, w, tsk_until(seconds));
#endif
    struct pollfd few[4], *p = n <= 4 ? few : malloc(n * sizeof *p);
    for (i64 i = 0; i < n; i++) p[i] = (struct pollfd){.fd = (Sock)fd[i], .events = w ? POLLOUT : POLLIN};
    double until = seconds < 0 ? 0 : o5_clock(c) + seconds;
    int r;
    for (;;) {
        double left = seconds < 0 ? -1 : until - o5_clock(c);
        r = poll(p, n, seconds < 0 ? -1 : left <= 0 ? 0 : left > 2e6 ? 2000000000 : (int)ceil(left * 1000));
#ifndef _WIN32
        if (r < 0 && errno == EINTR) continue;
#endif
        break;
    }
    if (p != few) free(p);
    return r != 0;
}
// The same for one socket and its own limit.
static int net_soon(O5 *c, i64 h, int w) {
#ifdef _WIN32
    DWORD t = 0;
#else
    struct timeval t = {0};
#endif
    socklen_t n = sizeof t;
    getsockopt((Sock)h, SOL_SOCKET, w ? SO_SNDTIMEO : SO_RCVTIMEO, (char *)&t, &n);
#ifdef _WIN32
    double s = t / 1e3;
#else
    double s = t.tv_sec + t.tv_usec * 1e-6;
#endif
    return net_wait(c, &h, 1, w, s > 0 ? s : -1) || NET_LATE();
}
static struct addrinfo *net_find(O5 *c, const char *host, i64 port, int type, int listen) {
    char p[24];
    struct addrinfo want = {.ai_socktype = type, .ai_flags = listen ? AI_PASSIVE : 0}, *all = 0;
    net_on();
    snprintf(p, sizeof p, "%lld", (long long)port);
    int r = port < 0 || port > 65535 ? EAI_SERVICE : getaddrinfo(*host ? host : 0, p, &want, &all);
    if (!r) return all;
#ifdef _WIN32
    sys_fault(c, r);
#else
    snprintf(c->why, sizeof c->why, "%s", gai_strerror(r));
#endif
    return 0;
}
// "1.2.3.4" or "::1", without the port.
static void *net_text(O5 *c, struct sockaddr *a) {
    char s[INET6_ADDRSTRLEN] = "";
    if (a->sa_family == AF_INET) inet_ntop(AF_INET, &((struct sockaddr_in *)a)->sin_addr, s, sizeof s);
    else if (a->sa_family == AF_INET6) inet_ntop(AF_INET6, &((struct sockaddr_in6 *)a)->sin6_addr, s, sizeof s);
    return sys_text(c, s);
}
static i64 net_port_of(struct sockaddr *a) {
    return ntohs(a->sa_family == AF_INET ? ((struct sockaddr_in *)a)->sin_port : ((struct sockaddr_in6 *)a)->sin6_port);
}
// The addresses of a name.
UNUSED static void *net_lookup(O5 *c, void *host) {
    struct addrinfo *all = net_find(c, TXT(host), 0, SOCK_STREAM, 0);
    if (!all) return 0;
    void *l = o5_list(c, T_REFS, 8, 0, 0);
    for (struct addrinfo *a = all; a; a = a->ai_next) o5_pushr(c, l, net_text(c, a->ai_addr));
    freeaddrinfo(all);
    return l;
}
// A connection, or -1. Each address gets `seconds` to answer; 0 means for ever.
UNUSED static i64 net_dial(O5 *c, void *host, i64 port, double seconds) {
    struct addrinfo *all = net_find(c, TXT(host), port, SOCK_STREAM, 0);
    Sock s = NO_SOCK;
    o5_flush(c);
    for (struct addrinfo *a = all; a; a = a->ai_next) {
        int one = 1, bad = 0;
        socklen_t n = sizeof bad;
        s = net_own(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
        if (s == NO_SOCK) { NET_FAULT(); continue; }
        int r = connect(s, a->ai_addr, (socklen_t)a->ai_addrlen);
        if (r && !NET_LATER) NET_FAULT();
        else if (r && !net_wait(c, (i64[]){(i64)s}, 1, 1, seconds > 0 ? seconds : -1)) NET_LATE();
        else if (r) {
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&bad, &n);
#ifdef _WIN32
            if (bad) sys_fault(c, bad);
#else
            if (bad) { errno = bad; o5_fault(c); }
#endif
            r = bad;
        }
        if (!r) {
            setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char *)&one, sizeof one);
            break;
        }
        net_close(c, (i64)s);
        s = NO_SOCK;
    }
    if (all) freeaddrinfo(all);
    return s == NO_SOCK ? -1 : (i64)s;
}
// A place to be called at, or -1. `type`: 0 for connections, 1 for packets.
UNUSED static i64 net_open(O5 *c, void *host, i64 port, i64 type) {
    (void)c;
    struct addrinfo *all = net_find(c, TXT(host), port, type ? SOCK_DGRAM : SOCK_STREAM, 1);
    Sock s = NO_SOCK;
#ifndef _WIN32
    // A server may have more visitors than the usual 1024 open files.
    struct rlimit most;
    if (!type && !getrlimit(RLIMIT_NOFILE, &most) && most.rlim_cur < most.rlim_max) {
        most.rlim_cur = most.rlim_max;
        setrlimit(RLIMIT_NOFILE, &most);
    }
#endif
    for (struct addrinfo *a = all; a; a = a->ai_next) {
        int one = 1, zero = 0;
        s = net_own(socket(a->ai_family, a->ai_socktype, a->ai_protocol));
        if (s == NO_SOCK) { NET_FAULT(); continue; }
#ifndef _WIN32
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#else
        (void)one;
#endif
        // One socket for both kinds of addresses.
        if (a->ai_family == AF_INET6) setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&zero, sizeof zero);
        if (!bind(s, a->ai_addr, (socklen_t)a->ai_addrlen) && (type || !listen(s, SOMAXCONN))) break;
        NET_FAULT();
        closesocket(s);
        s = NO_SOCK;
    }
    if (all) freeaddrinfo(all);
    return s == NO_SOCK ? -1 : (i64)s;
}
UNUSED static i64 net_accept(O5 *c, i64 h) {
    Sock s;
    int one = 1;
    while ((s = net_own(accept((Sock)h, 0, 0))) == NO_SOCK) {
        if (!NET_LATER) { NET_FAULT(); return -1; }
        if (!net_soon(c, h, 0)) return -1;
    }
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char *)&one, sizeof one);
    return (i64)s;
}
UNUSED static i64 net_send(O5 *c, i64 h, void *text) {
    (void)c;
    O5Str *s = text;
    for (i64 at = 0; at < s->n;) {
        i64 left = s->n - at, n = send((Sock)h, (char *)s->b + at, left > 1 << 30 ? 1 << 30 : (int)left, MSG_NOSIGNAL);
        if (n >= 0) at += n;
        else if (!NET_LATER) return NET_FAULT();
        else if (!net_soon(c, h, 1)) return 0;
    }
    return 1;
}
// What has arrived, at most `most` bytes; empty when the other side is done,
// null after a failure.
UNUSED static void *net_recv(O5 *c, i64 h, i64 most) {
    O5Buf b = o5_fbegin(c);
    if (most < 1 || most > 1 << 24) most = 1 << 24;
    u64 room = most < 65536 ? most : 65536;
    i64 n;
    while ((n = recv((Sock)h, (char *)o5_room(c, &b, room), (int)room, 0)) < 0) {
        if (!NET_LATER) { NET_FAULT(); return 0; }
        if (!net_soon(c, h, 0)) return 0;
    }
    b.n += n;
    return o5_fend(c, &b);
}
_Static_assert(sizeof(struct sockaddr_storage) <= sizeof ((O5 *)0)->from, "");
UNUSED static i64 net_send_to(O5 *c, i64 h, void *host, i64 port, void *text) {
    (void)c;
    O5Str *s = text;
    struct sockaddr_storage me;
    socklen_t size = sizeof me;
    struct addrinfo *all = net_find(c, TXT(host), port, SOCK_DGRAM, 0), *a = all;
    if (!all) return 0;
    // Of several addresses, one of the kind the socket is for.
    if (!getsockname((Sock)h, (struct sockaddr *)&me, &size)) while (a && a->ai_family != me.ss_family) a = a->ai_next;
    if (!a) a = all;
    i64 n = sendto((Sock)h, (char *)s->b, (int)s->n, MSG_NOSIGNAL, a->ai_addr, (socklen_t)a->ai_addrlen);
    if (n != s->n) NET_FAULT();
    freeaddrinfo(all);
    return n == s->n;
}
UNUSED static void *net_recv_from(O5 *c, i64 h) {
    O5Buf b = o5_fbegin(c);
    socklen_t size = sizeof c->from;
    i64 n;
    while ((n = recvfrom((Sock)h, (char *)o5_room(c, &b, 65536), 65536, 0, (struct sockaddr *)c->from, &size)) < 0) {
        if (!NET_LATER) { NET_FAULT(); return 0; }
        if (!net_soon(c, h, 0)) return 0;
    }
    b.n += n;
    return o5_fend(c, &b);
}
// Who sent the last packet.
UNUSED static void *net_from(O5 *c) { return net_text(c, (struct sockaddr *)c->from); }
UNUSED static i64 net_from_port(O5 *c) { return net_port_of((struct sockaddr *)c->from); }
// The address of the other side, and the port on this one.
UNUSED static void *net_peer(O5 *c, i64 h) {
    struct sockaddr_storage a = {0};
    socklen_t n = sizeof a;
    getpeername((Sock)h, (struct sockaddr *)&a, &n);
    return net_text(c, (struct sockaddr *)&a);
}
UNUSED static i64 net_port(O5 *c, i64 h) {
    (void)c;
    struct sockaddr_storage a = {0};
    socklen_t n = sizeof a;
    return getsockname((Sock)h, (struct sockaddr *)&a, &n) ? 0 : net_port_of((struct sockaddr *)&a);
}
// Sending and receiving fail after so many seconds; 0 means never.
UNUSED static void net_limit(O5 *c, i64 h, double seconds) {
    (void)c;
#ifdef _WIN32
    DWORD t = (DWORD)(seconds * 1000);
#else
    struct timeval t = {(time_t)seconds, (suseconds_t)((seconds - (time_t)seconds) * 1e6)};
#endif
    setsockopt((Sock)h, SOL_SOCKET, SO_RCVTIMEO, (char *)&t, sizeof t);
    setsockopt((Sock)h, SOL_SOCKET, SO_SNDTIMEO, (char *)&t, sizeof t);
}
// Which of these have something to receive or to accept, waiting for at most
// so many seconds; less than 0 waits for ever.
UNUSED static void *net_ready(O5 *c, void *list, double seconds) {
    O5List *l = list;
    void *to = o5_list(c, T_RAW, 8, 0, 0);
    struct pollfd *p = malloc((l->n + 1) * sizeof *p);
    net_on();
    for (int again = 0; l->n; again = 1) {
        for (i64 i = 0; i < l->n; i++) p[i] = (struct pollfd){.fd = (Sock)((i64 *)l->d)[i], .events = POLLIN};
        poll(p, l->n, 0);
        for (i64 i = 0; i < l->n; i++) if (p[i].revents) o5_pushi(c, to, ((i64 *)l->d)[i]);
        if (((O5List *)to)->n || again || seconds == 0) break;
        net_wait(c, l->d, l->n, 0, seconds);
    }
    free(p);
    return to;
}
// Nothing more will be sent; the other side can still do so.
UNUSED static void net_done(O5 *c, i64 h) { (void)c; shutdown((Sock)h, 1); }
#ifdef _WIN32
#undef poll
#endif
#endif
