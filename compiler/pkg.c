// What packages need from the system: git without a terminal, so that nothing it
// starts can wait for a password, and one `o5s` at a time in a directory.
#if !defined _WIN32 && !defined __wasi__
#include <signal.h>
#include <sys/file.h>
#endif
#define WORD(p) ((char *)((O5Str *)(p))->b)
#ifdef __wasi__
static i64 pkg_run(O5 *c, void *args, void *out) { (void)args; (void)out; errno = ENOSYS; return o5_fault(c) - 1; }
static i64 pkg_lock(O5 *c, void *path) { (void)path; errno = ENOSYS; return o5_fault(c); }
#else

#ifndef _WIN32
static volatile pid_t pkg_child;
static void pkg_int(int sig) {
    if (pkg_child > 0) kill(-pkg_child, SIGTERM);
    _exit(128 + sig);
}
#endif
// Runs a program to its end, with all it says in the file `out`. Gives its exit
// code, or -1 when it could not be started.
static i64 pkg_run(O5 *c, void *args, void *out) {
    O5List *l = args;
    O5Str **s = l->d;
    o5_flush(c);
#ifdef _WIN32
    O5Buf b = o5_fbegin(c);
    for (i64 i = 0; i < l->n; i++) {
        const char *t = WORD(s[i]);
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
    SECURITY_ATTRIBUTES a = {sizeof a, 0, 1};
    HANDLE to = CreateFileW(o5_wide(WORD(out)), GENERIC_WRITE, FILE_SHARE_READ, &a, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (to == INVALID_HANDLE_VALUE) { o5_fault(c); return -1; }
    HANDLE from = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &a, OPEN_EXISTING, 0, 0);
    STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = from, .hStdOutput = to, .hStdError = to};
    PROCESS_INFORMATION p;
    int ok = CreateProcessW(0, o5_wide(WORD(o5_fend(c, &b))), 0, 0, 1, CREATE_NO_WINDOW, 0, 0, &si, &p);
    CloseHandle(to);
    CloseHandle(from);
    if (!ok) { errno = ENOENT; o5_fault(c); return -1; }
    DWORD code = 1;
    WaitForSingleObject(p.hProcess, INFINITE);
    GetExitCodeProcess(p.hProcess, &code);
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return code;
#else
    char **v = malloc((l->n + 1) * sizeof *v);
    for (i64 i = 0; i < l->n; i++) v[i] = WORD(s[i]);
    v[l->n] = 0;
    posix_spawn_file_actions_t f;
    posix_spawnattr_t a;
    posix_spawn_file_actions_init(&f);
    posix_spawn_file_actions_addopen(&f, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&f, 1, WORD(out), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&f, 1, 2);
    posix_spawnattr_init(&a);
    // A session of its own has no terminal. That also keeps ctrl-c away from
    // it, so it is passed on.
    posix_spawnattr_setflags(&a, POSIX_SPAWN_SETSID);
    signal(SIGINT, pkg_int);
    signal(SIGTERM, pkg_int);
    signal(SIGHUP, pkg_int);
    pid_t pid;
    int r = posix_spawnp(&pid, v[0], &f, &a, v, environ), st;
    posix_spawnattr_destroy(&a);
    posix_spawn_file_actions_destroy(&f);
    free(v);
    if (r) { errno = r; o5_fault(c); return -1; }
    pkg_child = pid;
    // Its number may belong to someone else as soon as it is fetched, so that
    // comes after nobody can send it a signal any more.
    siginfo_t end;
    while (waitid(P_PID, pid, &end, WEXITED | WNOWAIT) && errno == EINTR);
    pkg_child = 0;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) { o5_fault(c); return -1; }
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
#endif
}

// Makes the directory `path` if it is missing, and keeps every other `o5s` out
// of it until this one ends, however it ends. Fails for a link: what is behind
// it belongs to someone else. Gives 0 then, 1 when all is well, and 2 on network
// drives that have no locks.
static i64 pkg_lock(O5 *c, void *path) {
#ifdef _WIN32
    char file[4096];
    snprintf(file, sizeof file, "%s/.busy", WORD(path));
    for (int i = 0;; Sleep(50)) {
        DWORD a = GetFileAttributesW(o5_wide(WORD(path)));
        if (a == INVALID_FILE_ATTRIBUTES) { if (_wmkdir(o5_wide(WORD(path))) && errno != EEXIST) return o5_fault(c); }
        else if (!(a & FILE_ATTRIBUTE_DIRECTORY) || a & FILE_ATTRIBUTE_REPARSE_POINT) { errno = ENOTDIR; return o5_fault(c); }
        HANDLE h = CreateFileW(o5_wide(file), GENERIC_WRITE, 0, 0, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, 0);
        if (h != INVALID_HANDLE_VALUE) return 1;
        // Anything else may only mean that the one before is just taking it away.
        if (GetLastError() != ERROR_SHARING_VIOLATION && i++ == 20) { errno = EACCES; return o5_fault(c); }
    }
#else
    for (;;) {
        struct stat a, b;
        if (mkdir(WORD(path), 0777) && errno != EEXIST) return o5_fault(c);
        int fd = open(WORD(path), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) {
            // The one before has just taken it away.
            if (errno == ENOENT) continue;
            if (errno == ELOOP) errno = ENOTDIR;
            return o5_fault(c);
        }
        int r;
        while ((r = flock(fd, LOCK_EX)) && errno == EINTR);
        if (!fstat(fd, &a) && !lstat(WORD(path), &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev) return r ? 2 : 1;
        close(fd);
    }
#endif
}
#endif
