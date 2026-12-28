// What the standard library needs from the system: files, processes, time, the
// terminal and the network. A program gets this file only if it uses any of it.
//
// Functions that can fail return null, 0 or -1 and leave the reason for `o5_why`.
#ifndef O5_SYS
#define O5_SYS
// Without a C library, posix.c is in front of this, or win.c and wasm.c, which have less.
#ifndef O5_BARE
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>
__declspec(dllimport) int __cdecl rand_s(unsigned int *);
#elif defined __wasi__
#include <dirent.h>
#include <limits.h>
#include <poll.h>
#include <sys/ioctl.h>
extern char **environ;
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
#endif
#ifdef __wasi__
// What a system for WebAssembly does not have fails like anything else.
UNUSED static int sys_none(O5 *c) { errno = ENOSYS; return o5_fault(c); }
#endif

#define TXT(p) o5_name(p)
// Text that has to arrive as it is, or not at all.
UNUSED static int sys_whole(O5 *c, void *text) {
    if (!o5_torn(text)) return 1;
    errno = EINVAL;
    return o5_fault(c);
}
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
#ifdef O5_BARE
    static char why[600];
    c->why = n && WideCharToMultiByte(CP_UTF8, 0, w, -1, why, sizeof why, 0, 0) ? why : "error of the system";
#else
    if (!n || !WideCharToMultiByte(CP_UTF8, 0, w, -1, c->why, sizeof c->why, 0, 0)) snprintf(c->why, sizeof c->why, "error %lu", code);
#endif
    return 0;
}
#define SYS_FAULT() sys_fault(c, GetLastError())
// Opens a file or directory only to ask about it, or about what a link leads to.
static HANDLE sys_look(const wchar_t *w) {
    return CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
}
// Files in the cloud and the like have marks of this kind as well.
static int sys_is_link(const wchar_t *w) {
    WIN32_FIND_DATAW e;
    HANDLE h = FindFirstFileW(w, &e);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FindClose(h);
    return e.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && (e.dwReserved0 == IO_REPARSE_TAG_SYMLINK || e.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
}
#else
#define SYS_FAULT() o5_fault(c)
#endif

// ---- Files ----

#ifndef _WIN32
// Until the year 2262, which is as far as this goes.
static i64 sys_nanos(struct timespec t) {
    i64 most = INT64_MAX / 1000000000 - 1, s = t.tv_sec;
    return (s > most ? most : s < -most ? -most : s) * 1000000000 + t.tv_nsec;
}
#endif
// Kind (1 file, 2 directory, 3 link, 4 something else), size, nanoseconds
// since 1970 of the last change, permissions.
UNUSED static void *sys_stat(O5 *c, void *path, i64 follow) {
#ifdef _WIN32
    wchar_t *w = o5_wide(TXT(path));
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(w, GetFileExInfoStandard, &a)) { SYS_FAULT(); return 0; }
    int link = a.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && sys_is_link(w);
    if (link && follow) {
        BY_HANDLE_FILE_INFORMATION to;
        HANDLE h = sys_look(w);
        int ok = h != INVALID_HANDLE_VALUE && GetFileInformationByHandle(h, &to);
        if (!ok) SYS_FAULT();
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!ok) return 0;
        a = (WIN32_FILE_ATTRIBUTE_DATA){.dwFileAttributes = to.dwFileAttributes, .ftLastWriteTime = to.ftLastWriteTime, .nFileSizeHigh = to.nFileSizeHigh, .nFileSizeLow = to.nFileSizeLow};
    }
    i64 ticks = (i64)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    int dir = (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, ro = (a.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
    i64 v[4] = {link && !follow ? 3 : dir ? 2 : 1, (i64)a.nFileSizeHigh << 32 | a.nFileSizeLow, (ticks - 116444736000000000ll) * 100, ro ? 0444 : 0666};
#else
    struct stat s;
    if ((follow ? stat : lstat)(TXT(path), &s)) { o5_fault(c); return 0; }
    mode_t k = s.st_mode & S_IFMT;
#ifdef __APPLE__
    struct timespec t = s.st_mtimespec;
#else
    struct timespec t = s.st_mtim;
#endif
    i64 v[4] = {k == S_IFREG ? 1 : k == S_IFDIR ? 2 : k == S_IFLNK ? 3 : 4, s.st_size, sys_nanos(t), s.st_mode & 07777};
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
    // A drive with nothing on it, not even the two that are in every directory.
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND) return l;
    if (h == INVALID_HANDLE_VALUE) { SYS_FAULT(); return 0; }
    do if (wcscmp(e.cFileName, L".") && wcscmp(e.cFileName, L"..")) o5_pushr(c, l, o5_narrow(c, e.cFileName)); while (FindNextFileW(h, &e));
    FindClose(h);
#else
    DIR *d = opendir(TXT(path));
    if (!d) { o5_fault(c); return 0; }
    errno = 0;
    for (struct dirent *e; (e = readdir(d)); errno = 0) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) o5_pushr(c, l, sys_text(c, e->d_name));
    // Not all of the names are not the names.
    if (errno) { o5_fault(c); l = 0; }
    closedir(d);
#endif
    return l;
}
// With `own` it has to be new, and nobody else can look into it. Without that it
// may be there already, for example since another process was faster.
UNUSED static i64 sys_mkdir(O5 *c, void *path, i64 own) {
#ifdef _WIN32
    if (!_wmkdir(o5_wide(TXT(path)))) return 1;
    DWORD a = errno == EEXIST && !own ? GetFileAttributesW(o5_wide(TXT(path))) : INVALID_FILE_ATTRIBUTES;
    return (a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY) || o5_fault(c);
#else
    if (!mkdir(TXT(path), own ? 0700 : 0777)) return 1;
    struct stat s;
    int bad = errno;
    if (bad == EEXIST && !own && !stat(TXT(path), &s) && S_ISDIR(s.st_mode)) return 1;
    errno = bad;
    return o5_fault(c);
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
    int a = open(TXT(from), O_RDONLY | O_CLOEXEC), ok = 1;
    if (a < 0 || fstat(a, &s)) { o5_fault(c); if (a >= 0) close(a); return 0; }
    // Reading it fails too, but only after the other file was emptied.
    if (S_ISDIR(s.st_mode)) { close(a); errno = EISDIR; return o5_fault(c); }
    // Opening the same file for writing would empty it.
    if (!stat(TXT(to), &t) && s.st_dev == t.st_dev && s.st_ino == t.st_ino) { close(a); return 1; }
    int b = open(TXT(to), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, s.st_mode & 0777);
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
    // The link has to know whether it leads to a directory. Where it leads is seen
    // from the place it is in.
    const char *t = TXT(to), *p = TXT(path);
    i64 up = 0;
    if (*t != '/' && *t != '\\' && !(*t && t[1] == ':')) for (i64 i = 0; p[i]; i++) if (p[i] == '/' || p[i] == '\\') up = i + 1;
    O5Buf b = o5_fbegin(c);
    o5_ftext(c, &b, p, up);
    o5_ftext(c, &b, t, strlen(t));
    DWORD a = GetFileAttributesW(o5_wide(TXT(o5_fend(c, &b))));
    // Only here nobody turns `/` around.
    wchar_t *w = o5_wide(t);
    for (wchar_t *x = w; *x; x++) if (*x == '/') *x = '\\';
    return CreateSymbolicLinkW(o5_wide(p), w, a != INVALID_FILE_ATTRIBUTES && a & FILE_ATTRIBUTE_DIRECTORY ? 3 : 2) || SYS_FAULT();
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
    wchar_t w[4096], *from = o5_wide(TXT(path));
    HANDLE h = sys_look(from);
    DWORD n = h == INVALID_HANDLE_VALUE ? 0 : GetFinalPathNameByHandleW(h, w, 4096, 0);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    // `\\?\C:\dir` and `\\?\UNC\machine\dir`.
    if (n && n < 4096 && !wcsncmp(w, L"\\\\?\\UNC\\", 8)) { w[6] = '\\'; return o5_narrow(c, w + 6); }
    if (n && n < 4096) return o5_narrow(c, wcsncmp(w, L"\\\\?\\", 4) ? w : w + 4);
    // Not every file can be opened, and not every drive knows such a path.
    n = GetFullPathNameW(from, 4096, w, 0);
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

#if !defined O5_BARE || defined __linux__
// Open files. The program holds the number of one, and 0 once it is closed: its
// place here, and above that how often that has been used. So a copy of a file
// that was closed finds nothing, instead of memory that is something else now.
static struct { FILE *f; uint32_t turn; } sys_files[1 << 16];
static FILE *sys_file(O5 *c, i64 h) {
    u64 at = (uint32_t)h;
    FILE *f = at < 1 << 16 && sys_files[at].turn == (u64)h >> 32 ? __atomic_load_n(&sys_files[at].f, __ATOMIC_ACQUIRE) : 0;
    if (!f) { errno = EBADF; o5_fault(c); }
    return f;
}
UNUSED static i64 sys_open(O5 *c, void *path, void *mode) {
    FILE *f = o5_fopen(TXT(path), TXT(mode));
    if (!f) return o5_fault(c);
    int at = fileno(f);
    if (at < 0 || at >= 1 << 16) { fclose(f); errno = EMFILE; return o5_fault(c); }
    i64 turn = ++sys_files[at].turn;
    __atomic_store_n(&sys_files[at].f, f, __ATOMIC_RELEASE);
    return turn << 32 | at;
}
// At most `n` bytes; null at the end.
UNUSED static void *sys_read(O5 *c, i64 h, i64 n) {
    FILE *f = sys_file(c, h);
    if (!f) return 0;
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
UNUSED static void *sys_line(O5 *c, i64 h) {
    FILE *f = sys_file(c, h);
    void *s = f ? o5_line(c, f) : 0;
    if (f && !s && ferror(f)) o5_fault(c);
    return s;
}
// Whether reading ended because of a failure.
UNUSED static i64 sys_broken(O5 *c, i64 h) { FILE *f = sys_file(c, h); return f && ferror(f); }
UNUSED static i64 sys_write(O5 *c, i64 h, void *text) {
    O5Str *s = text;
    FILE *f = sys_file(c, h);
    return f && (fwrite(s->b, 1, s->n, f) == (size_t)s->n || o5_fault(c));
}
// `from`: 0 the start, 1 here, 2 the end. Gives the new place, or -1.
UNUSED static i64 sys_seek(O5 *c, i64 h, i64 at, i64 from) {
    FILE *f = sys_file(c, h);
    if (!f) return -1;
#ifdef _WIN32
    if (!_fseeki64(f, at, (int)from)) return _ftelli64(f);
#else
    if (!fseeko(f, at, (int)from)) return ftello(f);
#endif
    o5_fault(c);
    return -1;
}
UNUSED static i64 sys_flush(O5 *c, i64 h) { FILE *f = sys_file(c, h); return f && (!fflush(f) || o5_fault(c)); }
UNUSED static i64 sys_close(O5 *c, i64 h) {
    FILE *f = sys_file(c, h);
    // Of two that close it at once, only one may.
    if (f) f = __atomic_exchange_n(&sys_files[(uint32_t)h].f, 0, __ATOMIC_ACQ_REL);
    return f && (!fclose(f) || o5_fault(c));
}

#endif

// ---- The machine and this process ----

UNUSED static void *sys_os(O5 *c) {
#ifdef _WIN32
    return sys_text(c, "windows");
#elif defined __APPLE__
    return sys_text(c, "macos");
#elif defined __wasi__
    return sys_text(c, "wasi");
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
#elif defined __wasm__
    return sys_text(c, "wasm32");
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
    return GetComputerNameExW(ComputerNameDnsHostname, w, &n) ? o5_narrow(c, w) : O5_EMPTY;
#elif defined __wasi__
    return O5_EMPTY;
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
    if (value && !sys_whole(c, value)) return 0;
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

#ifdef O5_BARE
// See bare.o5s.
#elif defined __wasi__
UNUSED static void *sys_sh(O5 *c, void *cmd) { (void)cmd; sys_none(c); return 0; }
UNUSED static i64 sys_code(O5 *c) { return c->code; }
UNUSED static i64 sys_spawn(O5 *c, void *args) { (void)args; return sys_none(c); }
UNUSED static i64 sys_wait(O5 *c, i64 h, i64 block) { (void)c; (void)h; (void)block; return -1; }
UNUSED static i64 sys_kill(O5 *c, i64 h, i64 hard) { (void)h; (void)hard; return sys_none(c); }
#else
#ifdef __linux__
// `popen` of musl can take the pipe of another thread for its own.
UNUSED static FILE *sys_popen(const char *cmd, pid_t *pid) {
    int p[2], r;
    if (pipe2(p, O_CLOEXEC)) return 0;
    posix_spawn_file_actions_t f;
    posix_spawn_file_actions_init(&f);
    posix_spawn_file_actions_adddup2(&f, p[1], 1);
    r = posix_spawn(pid, "/bin/sh", &f, 0, (char *[]){"sh", "-c", (char *)cmd, 0}, environ);
    posix_spawn_file_actions_destroy(&f);
    close(p[1]);
    FILE *to = r ? 0 : fdopen(p[0], "r");
    if (!to) { close(p[0]); if (r) errno = r; }
    return to;
}
UNUSED static int sys_pclose(FILE *f, pid_t pid) {
    int r;
    fclose(f);
    while (waitpid(pid, &r, 0) < 0) if (errno != EINTR) return -1;
    return r;
}
#else
#define sys_popen(cmd, pid) popen(cmd, "r")
#define sys_pclose(f, pid) pclose(f)
#endif
// What a shell command prints; `sys_code` is its exit code then.
UNUSED static void *sys_sh(O5 *c, void *cmd) {
    o5_flush(c);
    if (!sys_whole(c, cmd)) return 0;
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
    pid_t pid = 0;
    FILE *f = sys_popen(TXT(cmd), &pid);
    if (!f) { o5_fault(c); return 0; }
    void *s = o5_slurp(c, f);
    int r = sys_pclose(f, pid);
    c->code = r < 0 ? r : WIFEXITED(r) ? WEXITSTATUS(r) : 128 + WTERMSIG(r);
#endif
    return s;
}
UNUSED static i64 sys_code(O5 *c) { return c->code; }
// Starts a program with arguments, without a shell between. 0 when it fails.
UNUSED static i64 sys_spawn(O5 *c, void *args) {
    O5List *l = args;
    O5Str **s = l->d;
    if (!l->n) { snprintf(c->why, sizeof c->why, "no program is named"); return 0; }
    for (i64 i = 0; i < l->n; i++) if (!sys_whole(c, s[i])) return 0;
    o5_flush(c);
#ifdef _WIN32
    // Windows hands batch files to its shell, which would run what it finds in
    // the arguments.
    i64 end = s[0]->n;
    while (end && (s[0]->b[end - 1] == '.' || s[0]->b[end - 1] == ' ')) end--;
    if (end > 4 && (!_strnicmp(TXT(s[0]) + end - 4, ".bat", 4) || !_strnicmp(TXT(s[0]) + end - 4, ".cmd", 4)))
        for (i64 i = 1; i < l->n; i++) if (strpbrk(TXT(s[i]), "\"%&|<>^\r\n")) {
            snprintf(c->why, sizeof c->why, "a batch file cannot safely get an argument with one of \"%%&|<>^ in it");
            return 0;
        }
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
    char **v = o5_space(0, (l->n + 1) * sizeof *v);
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
        int r = fd < 0 ? 0 : tsk_io_wait(c, &fd, 1, 0, FOREVER);
        if (fd >= 0) tsk_io_close(fd);
        if (r < 0) tsk_check(c, c->task);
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
#endif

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
    return sys_nanos(t);
#endif
}
// How many seconds local time is ahead of UTC at a time.
UNUSED static i64 sys_zone(O5 *c, i64 seconds) {
    (void)c;
    time_t t = seconds;
#ifdef _WIN32
    // The C library there knows nothing before 1970. The calendar is the same
    // again every 28 years.
    if (t < 0) seconds = t = t % 883612800 + 883612800;
    struct tm *l = localtime(&t);
    return l ? (i64)_mkgmtime(l) - seconds : 0;
#elif defined O5_BARE && defined __linux__
    return o5_zone(t);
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
#if defined O5_BARE && defined __linux__
    // Nothing else may want to know of `errno`.
    while (o5_kernel3(35, (i64)&t, (i64)&t, 0) == -EINTR);
#else
    while (nanosleep(&t, &t) && errno == EINTR);
#endif
#endif
}
// Bytes nobody can guess.
UNUSED static void *sys_random(O5 *c, i64 n) {
    O5Buf b = o5_fbegin(c);
    if (n < 0) n = 0;
    u8 *p = o5_room(c, &b, n);
#if defined _WIN32 && defined O5_BARE
    o5_secret(p, n);
#elif defined _WIN32
    for (i64 i = 0; i < n; i++) { unsigned v = 0; rand_s(&v); p[i] = v >> 8; }
#elif defined __linux__
    for (i64 i = 0; i < n;) {
        ssize_t r = syscall(SYS_getrandom, p + i, n - i, 0);
        if (r > 0) i += r;
        else if (r < 0 && errno != EINTR) o5_trap(c, 0, "the system gives no random numbers");
    }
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
#ifndef __wasi__
    struct winsize w;
    for (int fd = 2; fd >= 0; fd--) if (!ioctl(fd, TIOCGWINSZ, &w) && w.ws_col) return (i64)w.ws_col << 32 | w.ws_row;
#endif
    return 0;
#endif
}
#ifdef __wasi__
// Nobody can ask for single keys there.
UNUSED static void sys_cook(void) {}
UNUSED static void sys_raw(O5 *c, i64 on) { (void)c; (void)on; }
#else
#ifdef _WIN32
static DWORD sys_cooked;
#define SYS_COOK() SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), sys_cooked)
#else
static struct termios sys_cooked;
#define SYS_COOK() tcsetattr(0, TCSADRAIN, &sys_cooked)
#endif
static int sys_is_raw;
UNUSED static void sys_cook(void) { if (sys_is_raw) { SYS_COOK(); sys_is_raw = 0; } }
// Keys one by one and unseen, or whole lines again.
UNUSED static void sys_raw(O5 *c, i64 on) {
    (void)c;
    if (!on) { sys_cook(); return; }
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    if (sys_is_raw || !GetConsoleMode(h, &sys_cooked)) return;
#else
    if (sys_is_raw || tcgetattr(0, &sys_cooked)) return;
#endif
    static int once;
    if (!once++) atexit(sys_cook);
#ifdef _WIN32
    SetConsoleMode(h, sys_cooked & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT));
#else
    struct termios t = sys_cooked;
    t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    t.c_iflag &= ~(IXON | ICRNL);
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    tcsetattr(0, TCSADRAIN, &t);
#endif
    sys_is_raw = 1;
}
#endif
#ifdef _WIN32
// The bytes that a terminal sends for a key; 0 for one that sends none.
static int sys_key_text(const KEY_EVENT_RECORD *k, u8 *to) {
    static wchar_t high;
    static const u8 keys[][2] = {
        {VK_UP, 'A'}, {VK_DOWN, 'B'}, {VK_RIGHT, 'C'}, {VK_LEFT, 'D'}, {VK_HOME, 'H'}, {VK_END, 'F'},
        {VK_INSERT, 2}, {VK_DELETE, 3}, {VK_PRIOR, 5}, {VK_NEXT, 6}};
    wchar_t w = k->uChar.UnicodeChar;
    DWORD with = k->dwControlKeyState;
    int ctrl = (with & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0, n = 0;
    // Letters that are typed as numbers come when Alt is let go.
    if (!k->bKeyDown && !(k->wVirtualKeyCode == VK_MENU && w)) return 0;
    if (!w) {
        for (u64 i = 0; i < sizeof keys / sizeof *keys; i++) {
            int end = keys[i][1];
            if (keys[i][0] != k->wVirtualKeyCode) continue;
            to[n++] = 27;
            to[n++] = '[';
            if (end < 'A') to[n++] = '0' + end; else if (ctrl) to[n++] = '1';
            if (ctrl) { to[n++] = ';'; to[n++] = '5'; }
            to[n++] = end < 'A' ? '~' : end;
            return n;
        }
        return 0;
    }
    if (w == 9 && with & SHIFT_PRESSED) { memcpy(to, "\x1b[Z", 3); return 3; }
    if (IS_HIGH_SURROGATE(w)) { high = w; return 0; }
    // Together with Ctrl it is the way to more letters on many keyboards.
    if (with & LEFT_ALT_PRESSED && !ctrl && k->bKeyDown) to[n++] = 27;
    wchar_t two[2] = {high, w};
    int low = IS_LOW_SURROGATE(w);
    high = 0;
    return n + WideCharToMultiByte(CP_UTF8, 0, two + !low, 1 + low, (char *)to + n, 8, 0, 0);
}
#endif
// What gives the screen back, for the end of the program however that comes.
static char sys_undo_text[128];
static int sys_undo_n;
static void sys_put_back(void) {
    int n = sys_undo_n;
    sys_undo_n = 0;
    if (n) (void)!write(1, sys_undo_text, n);
#if !defined _WIN32 && !defined __wasi__
    // Keys and clicks that nobody has read were not meant for the shell.
    if (n) tcflush(0, TCIFLUSH);
#endif
    sys_cook();
}
#if !defined _WIN32 && !defined __wasi__
static void sys_killed(int sig) { sys_put_back(); signal(sig, SIG_DFL); raise(sig); }
#endif
// Remembers such a text; null writes it now. An empty one leaves what is there
// and only sees to it that `sys_raw` ends well too.
UNUSED static void sys_undo(O5 *c, void *text) {
    O5Str *s = text;
    if (!s) { o5_flush(c); sys_put_back(); return; }
    if (s->n && s->n <= (i64)sizeof sys_undo_text) { memcpy(sys_undo_text, s->b, s->n); sys_undo_n = s->n; }
    if (o5_put_back) return;
    o5_put_back = sys_put_back;
    atexit(sys_put_back);
#if !defined _WIN32 && !defined __wasi__
    int sigs[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT};
    for (int i = 0; i < 4; i++) if (signal(sigs[i], sys_killed) == SIG_IGN) signal(sigs[i], SIG_IGN);
#endif
}
// The next byte of input, -1 at its end, -2 when none comes within `ms`
// milliseconds. A negative `ms` waits for ever.
UNUSED static i64 sys_key(O5 *c, i64 ms) {
    o5_flush(c);
#ifdef _WIN32
    // What is left of the last key, and how often it was pressed.
    static u8 text[16];
    static int at, n, times;
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    ULONGLONG end = GetTickCount64() + ms;
    INPUT_RECORD r;
    DWORD got;
    if (at == n && times > 1) { at = 0; times--; }
    if (at < n) return text[at++];
    if (!GetConsoleMode(h, &got)) {
        while (ms >= 0 && PeekNamedPipe(h, 0, 0, 0, &got, 0) && !got) { if (GetTickCount64() >= end) return -2; Sleep(5); }
        return ReadFile(h, text, 1, &got, 0) && got ? text[0] : -1;
    }
    for (;;) {
        if (ms >= 0) {
            // Wine does not look for keys before it is asked for one.
            PeekConsoleInputW(h, &r, 1, &got);
            ULONGLONG now = GetTickCount64();
            if (WaitForSingleObject(h, now >= end ? 0 : end - now > 1 << 30 ? 1 << 30 : (DWORD)(end - now)) != WAIT_OBJECT_0) {
                if (GetTickCount64() >= end) return -2;
                continue;
            }
        }
        if (!ReadConsoleInputW(h, &r, 1, &got) || !got) return -1;
        if (r.EventType != KEY_EVENT || !(n = sys_key_text(&r.Event.KeyEvent, text))) { at = n = 0; continue; }
        times = r.Event.KeyEvent.wRepeatCount;
        at = 1;
        return text[0];
    }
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

#ifdef O5_BARE
// See bare.o5s.
#elif defined __wasi__
UNUSED static void *net_lookup(O5 *c, void *host) { (void)host; sys_none(c); return 0; }
UNUSED static i64 net_dial(O5 *c, void *host, i64 port, double seconds) { (void)host; (void)port; (void)seconds; return sys_none(c) - 1; }
UNUSED static i64 net_open(O5 *c, void *host, i64 port, i64 type) { (void)host; (void)port; (void)type; return sys_none(c) - 1; }
// Without a socket nobody can get to these.
UNUSED static i64 net_accept(O5 *c, i64 h) { (void)h; return sys_none(c) - 1; }
UNUSED static i64 net_send(O5 *c, i64 h, void *text) { (void)h; (void)text; return sys_none(c); }
UNUSED static void *net_recv(O5 *c, i64 h, i64 most) { (void)h; (void)most; sys_none(c); return 0; }
UNUSED static i64 net_send_to(O5 *c, i64 h, void *host, i64 port, void *text) { (void)h; (void)host; (void)port; (void)text; return sys_none(c); }
UNUSED static void *net_recv_from(O5 *c, i64 h) { (void)h; sys_none(c); return 0; }
UNUSED static void *net_from(O5 *c) { (void)c; return O5_EMPTY; }
UNUSED static i64 net_from_port(O5 *c) { (void)c; return 0; }
UNUSED static void *net_peer(O5 *c, i64 h) { (void)c; (void)h; return O5_EMPTY; }
UNUSED static i64 net_port(O5 *c, i64 h) { (void)c; (void)h; return 0; }
UNUSED static void net_limit(O5 *c, i64 h, double seconds) { (void)c; (void)h; (void)seconds; }
UNUSED static void *net_ready(O5 *c, void *list, double seconds) { (void)list; (void)seconds; return o5_list(c, T_RAW, 8, 0, 0); }
UNUSED static void net_done(O5 *c, i64 h) { (void)c; (void)h; }
UNUSED static void net_close(O5 *c, i64 h) { (void)c; (void)h; }
#else
#ifdef _WIN32
typedef SOCKET Sock;
#define NO_SOCK INVALID_SOCKET
#define NET_FAULT() sys_fault(c, WSAGetLastError())
#define NET_LATER (WSAGetLastError() == WSAEWOULDBLOCK)
#define NET_LATE() sys_fault(c, WSAETIMEDOUT)
#define NET_TAKEN (WSAGetLastError() == WSAEADDRINUSE || WSAGetLastError() == WSAEACCES)
#define poll WSAPoll
#define MSG_NOSIGNAL 0
static void net_on(void) { static int done; WSADATA d; if (!done++) WSAStartup(0x202, &d); }
#else
typedef int Sock;
#define NO_SOCK (-1)
#define NET_FAULT() o5_fault(c)
#define NET_LATER (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EINPROGRESS)
#define NET_LATE() (errno = ETIMEDOUT, o5_fault(c))
#define NET_TAKEN (errno == EADDRINUSE)
#define closesocket close
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
static void net_on(void) {}
#endif

UNUSED static void net_close(O5 *c, i64 h) {
    (void)c;
#ifdef O5_TSK
    tsk_io_close(h);
#else
    closesocket((Sock)h);
#endif
}
// Programs that are started from here do not get the socket, and nothing it is
// asked for blocks: whoever has to wait does so in `net_wait`.
#ifdef SOCK_NONBLOCK
// All at once, before another task can start a program.
#define NET_KIND(type) ((type) | SOCK_CLOEXEC | SOCK_NONBLOCK)
#define net_visitor(h) accept4(h, 0, 0, SOCK_CLOEXEC | SOCK_NONBLOCK)
static Sock net_own(Sock s) { return s; }
#else
#define NET_KIND(type) (type)
#define net_visitor(h) accept(h, 0, 0)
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
#endif
// Waits until one of `n` sockets can be read, or written to if `w`, and gives 0
// when that takes more than so many seconds; less than 0 is for ever. After -1
// the caller gives back what it has and calls `net_stopped`.
static int net_wait(O5 *c, const i64 *fd, i64 n, int w, double seconds) {
    o5_flush(c);
#ifdef O5_TSK
    if (tsk_inside(c)) return tsk_io_wait(c, fd, n, w, tsk_until(seconds));
#endif
    struct pollfd few[4], *p = n <= 4 ? few : o5_space(0, n * sizeof *p);
    for (i64 i = 0; i < n; i++) p[i] = (struct pollfd){.fd = (Sock)fd[i], .events = w ? POLLOUT : POLLIN};
    double until = seconds < 0 ? 0 : o5_clock(c) + seconds;
    int r;
    for (;;) {
        double left = seconds < 0 ? -1 : until - o5_clock(c);
        r = poll(p, n, seconds < 0 ? -1 : !(left > 0) ? 0 : left > 2e6 ? 2000000000 : (int)ceil(left * 1000));
#ifndef _WIN32
        if (r < 0 && errno == EINTR) continue;
#endif
        break;
    }
    if (p != few) free(p);
    return r != 0;
}
// The end of a task that was stopped while it waited.
static void net_stopped(O5 *c) {
#ifdef O5_TSK
    tsk_check(c, c->task);
#else
    (void)c;
#endif
}
// `net_wait` for one that is being connected.
static int net_joined(O5 *c, Sock s, double seconds) {
    i64 h = (i64)s;
#ifdef _WIN32
    // Before Windows 10 of 2020 `WSAPoll` does not tell when that has failed.
    for (double until = seconds < 0 ? INFINITY : o5_clock(c) + seconds;;) {
        double left = until - o5_clock(c);
        fd_set bad;
        FD_ZERO(&bad);
        FD_SET(s, &bad);
        int r = net_wait(c, &h, 1, 1, left < 0 ? 0 : left < .2 ? left : .2);
        if (r || select(0, 0, 0, &bad, &(struct timeval){0}) > 0) return r ? r : 1;
        if (left <= 0) return 0;
    }
#else
    return net_wait(c, &h, 1, 1, seconds);
#endif
}
// `net_wait` for one socket and its own limit.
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
    int r = net_wait(c, &h, 1, w, s > 0 ? s : -1);
    if (r < 0) net_stopped(c);
    return r || NET_LATE();
}
// `flags`: AI_PASSIVE for a place to be called at, AI_V4MAPPED for what a socket
// for IPv6 can send to, or 0.
static struct addrinfo *net_find(O5 *c, void *name, i64 port, int type, int flags) {
    char p[24];
    struct addrinfo want = {.ai_socktype = type, .ai_flags = flags, .ai_family = flags == AI_V4MAPPED ? AF_INET6 : 0}, *all = 0;
    net_on();
    if (port < 0 || port > 65535) { snprintf(c->why, sizeof c->why, "there is no port %lld", (long long)port); return 0; }
    snprintf(p, sizeof p, "%lld", (long long)port);
    // An empty name is this machine, which a torn one does not mean.
    const char *host = TXT(name);
    int r = o5_torn(name) ? EAI_NONAME : getaddrinfo(*host ? host : 0, p, &want, &all);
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
    struct in6_addr *six = &((struct sockaddr_in6 *)a)->sin6_addr;
    if (a->sa_family == AF_INET) inet_ntop(AF_INET, &((struct sockaddr_in *)a)->sin_addr, s, sizeof s);
    // A server for both kinds sees "1.2.3.4" as "::ffff:1.2.3.4".
    else if (a->sa_family == AF_INET6 && IN6_IS_ADDR_V4MAPPED(six)) inet_ntop(AF_INET, six->s6_addr + 12, s, sizeof s);
    else if (a->sa_family == AF_INET6) inet_ntop(AF_INET6, six, s, sizeof s);
    return sys_text(c, s);
}
static i64 net_port_of(struct sockaddr *a) {
    return ntohs(a->sa_family == AF_INET ? ((struct sockaddr_in *)a)->sin_port : ((struct sockaddr_in6 *)a)->sin6_port);
}
// The addresses of a name.
UNUSED static void *net_lookup(O5 *c, void *host) {
    struct addrinfo *all = net_find(c, host, 0, SOCK_STREAM, 0);
    if (!all) return 0;
    void *l = o5_list(c, T_REFS, 8, 0, 0);
    for (struct addrinfo *a = all; a; a = a->ai_next) o5_pushr(c, l, net_text(c, a->ai_addr));
    freeaddrinfo(all);
    return l;
}
// A connection, or -1. Each address gets `seconds` to answer; 0 means for ever.
UNUSED static i64 net_dial(O5 *c, void *host, i64 port, double seconds) {
    struct addrinfo *all = net_find(c, host, port, SOCK_STREAM, 0);
    Sock s = NO_SOCK;
    o5_flush(c);
    for (struct addrinfo *a = all; a; a = a->ai_next) {
        int one = 1, bad = 0, ready = 0;
        socklen_t n = sizeof bad;
        s = net_own(socket(a->ai_family, NET_KIND(a->ai_socktype), a->ai_protocol));
        if (s == NO_SOCK) { NET_FAULT(); continue; }
        int r = connect(s, a->ai_addr, (socklen_t)a->ai_addrlen);
        if (r && !NET_LATER) NET_FAULT();
        else if (r && !(ready = net_joined(c, s, seconds > 0 ? seconds : -1))) NET_LATE();
        else if (ready < 0) { net_close(c, (i64)s); freeaddrinfo(all); net_stopped(c); }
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
    struct addrinfo *all = net_find(c, host, port, type ? SOCK_DGRAM : SOCK_STREAM, AI_PASSIVE), *first = all;
    Sock s = NO_SOCK;
    // Without a host, the IPv6 address is for IPv4 too, but Linux names the other
    // one first.
    while (first && first->ai_family != AF_INET6) first = first->ai_next;
    if (*TXT(host) || !first) first = all;
#ifndef _WIN32
    // A server may have more visitors than the usual 1024 open files.
    struct rlimit most;
    if (!type && !getrlimit(RLIMIT_NOFILE, &most) && most.rlim_cur < most.rlim_max) {
        most.rlim_cur = most.rlim_max;
        setrlimit(RLIMIT_NOFILE, &most);
    }
#endif
    for (struct addrinfo *a = first; a; a = first != all ? (first = all) : a->ai_next) {
        int one = 1, zero = 0;
        s = net_own(socket(a->ai_family, NET_KIND(a->ai_socktype), a->ai_protocol));
        if (s == NO_SOCK) { NET_FAULT(); continue; }
#ifndef _WIN32
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#else
        // Or a packet that found nobody would let the next `recvfrom` fail.
        DWORD n;
        // Otherwise others could take over a part of what is ours.
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&one, sizeof one);
        one = 0;
        if (type) WSAIoctl(s, SIO_UDP_CONNRESET, &one, sizeof one, 0, 0, &n, 0, 0);
#endif
        // One socket for both kinds of addresses.
        if (a->ai_family == AF_INET6) setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&zero, sizeof zero);
        if (!bind(s, a->ai_addr, (socklen_t)a->ai_addrlen) && (type || !listen(s, SOMAXCONN))) break;
        int taken = NET_TAKEN;
        NET_FAULT();
        closesocket(s);
        s = NO_SOCK;
        // "localhost" has two addresses, but one port: with only the other one
        // there would be two servers in the same place.
        if (taken) break;
    }
    if (all) freeaddrinfo(all);
    return s == NO_SOCK ? -1 : (i64)s;
}
UNUSED static i64 net_accept(O5 *c, i64 h) {
    Sock s;
    int one = 1;
    while ((s = net_own(net_visitor((Sock)h))) == NO_SOCK) {
        if (!NET_LATER) { NET_FAULT(); return -1; }
        if (!net_soon(c, h, 0)) return -1;
    }
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char *)&one, sizeof one);
    return (i64)s;
}
_Static_assert(sizeof(struct sockaddr_storage) <= sizeof ((O5 *)0)->from, "");
UNUSED static i64 net_send_to(O5 *c, i64 h, void *host, i64 port, void *text) {
    (void)c;
    O5Str *s = text;
    struct sockaddr_storage me;
    socklen_t size = sizeof me;
    if (getsockname((Sock)h, (struct sockaddr *)&me, &size)) return NET_FAULT();
    struct addrinfo *all = net_find(c, host, port, SOCK_DGRAM, me.ss_family == AF_INET6 ? AI_V4MAPPED : 0), *a = all;
    if (!all) return 0;
    // Of several addresses, one of the kind the socket is for.
    while (a && a->ai_family != me.ss_family) a = a->ai_next;
    if (!a) a = all;
    i64 n;
    // No packet is larger than 64 KB, and the system says so.
    int len = s->n > 1 << 20 ? 1 << 20 : (int)s->n;
    while ((n = sendto((Sock)h, (char *)s->b, len, MSG_NOSIGNAL, a->ai_addr, (socklen_t)a->ai_addrlen)) < 0) {
        if (!NET_LATER) { NET_FAULT(); break; }
        if (!net_soon(c, h, 1)) break;
    }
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
    // The system takes 0 for never, so a little is not less than it knows.
    seconds = !(seconds > 0) ? 0 : seconds < 0.001 ? 0.001 : seconds > 4e6 ? 4e6 : seconds;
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
    net_on();
    for (int again = 0; l->n; again = 1) {
        struct pollfd *p = o5_space(0, l->n * sizeof *p);
        for (i64 i = 0; i < l->n; i++) p[i] = (struct pollfd){.fd = (Sock)((i64 *)l->d)[i], .events = POLLIN};
        poll(p, l->n, 0);
        for (i64 i = 0; i < l->n; i++) if (p[i].revents) o5_pushi(c, to, ((i64 *)l->d)[i]);
        free(p);
        if (((O5List *)to)->n || again || seconds == 0) break;
        if (net_wait(c, l->d, l->n, 0, seconds) < 0) net_stopped(c);
    }
    return to;
}
#ifdef _WIN32
#undef poll
#endif
#endif
#endif
