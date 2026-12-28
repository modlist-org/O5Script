// What only the command line needs from the system: something that moves while
// the C compiler works, and commands that can be stopped with all they started.
#ifndef _WIN32
#include <errno.h>
#include <pthread.h>
#ifndef __wasi__
#include <signal.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <termios.h>
#endif
#endif
#define TEXT(p) ((char *)((O5Str *)(p))->b)

static struct { volatile int on; char text[256]; double from; } spin;
static void spin_draw(void) {
    static const char *const face[] = {"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
    for (int i = 0; spin.on; i++) {
        double t = o5_clock(C) - spin.from;
        // Quick work needs no decoration.
        if (t > 0.08) o5_say(stderr, "\r  \x1b[38;5;141m%s\x1b[0m %s \x1b[2m%.1fs\x1b[0m\x1b[K", face[i % 10], spin.text, t);
#ifdef _WIN32
        Sleep(70);
#else
        nanosleep(&(struct timespec){0, 70000000}, 0);
#endif
    }
}
#ifdef _WIN32
static HANDLE spin_thread;
static DWORD WINAPI spin_main(void *p) { (void)p; spin_draw(); return 0; }
#else
static pthread_t spin_thread;
static void *spin_main(void *p) { (void)p; spin_draw(); return 0; }
#endif
static void cli_spin(O5 *c, void *text) {
    snprintf(spin.text, sizeof spin.text, "%s", TEXT(text));
    spin.from = o5_clock(c);
    spin.on = 1;
#ifdef _WIN32
    spin_thread = CreateThread(0, 0, spin_main, 0, 0, 0);
#else
    if (pthread_create(&spin_thread, 0, spin_main, 0)) spin.on = 0;
#endif
}
static void cli_spin_end(O5 *c) {
    (void)c;
    if (!spin.on) return;
    spin.on = 0;
#ifdef _WIN32
    WaitForSingleObject(spin_thread, INFINITE);
    CloseHandle(spin_thread);
#else
    pthread_join(spin_thread, 0);
#endif
    fprintf(stderr, "\r\x1b[K");
}

// ---- Files that nobody needs afterwards ----

// They go at the end, whatever that is: a failure, or someone who stops it.
// There are never more than a few at a time.
static char *temps[16];
static unsigned temp_n;
static void temps_remove(void) {
    for (int i = 0; i < 16; i++) if (temps[i]) remove(temps[i]);
}
#if !defined _WIN32 && !defined __wasi__
// What was ignored from the start stays so, as with `nohup`.
static void on_signal(int sig, void (*f)(int)) { if (signal(sig, f) == SIG_IGN) signal(sig, SIG_IGN); }
static const int stops[] = {SIGINT, SIGTERM, SIGHUP};
// The command that `cli_run` waits for.
static volatile pid_t helper;
// And the processes that `cli_split` has made, or whether this is one of them.
static volatile pid_t workers[256];
static int works;
static void temps_stop(int sig) {
    if (helper > 0) kill(helper, sig);
    for (int i = 0; i < 256; i++) if (workers[i] > 0) kill(-workers[i], SIGTERM);
    // A file that is still being written would be there again.
    if (works && helper > 0) waitpid(helper, 0, 0);
    for (int i = 0; i < 256; i++) if (workers[i] > 0) waitpid(workers[i], 0, 0);
    temps_remove();
    signal(sig, SIG_DFL);
    raise(sig);
}
#endif
// Runs a shell command and gives its exit code. Unlike with `system`, it does not
// go on alone when someone stops this process.
static i64 cli_run(O5 *c, void *cmd) {
#if defined _WIN32 || defined __wasi__
    return o5_system(c, cmd);
#else
    o5_flush(c);
    // Until it ends, ctrl-c is its business.
    void (*was_int)(int) = signal(SIGINT, SIG_IGN), (*was_quit)(int) = signal(SIGQUIT, SIG_IGN);
    pid_t pid = helper = fork();
    if (pid == 0) {
        if (was_int != SIG_IGN) signal(SIGINT, SIG_DFL);
        if (was_quit != SIG_IGN) signal(SIGQUIT, SIG_DFL);
        execl("/bin/sh", "sh", "-c", TEXT(cmd), (char *)0);
        _exit(127);
    }
    int s = 127 << 8;
    if (pid > 0) while (waitpid(pid, &s, 0) < 0 && errno == EINTR) {}
    helper = 0;
    signal(SIGINT, was_int);
    signal(SIGQUIT, was_quit);
    return WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
#endif
}
static void cli_temp(O5 *c, void *path) {
    (void)c;
    if (!temp_n) {
        atexit(temps_remove);
#if !defined _WIN32 && !defined __wasi__
        for (int i = 0; i < 3; i++) on_signal(stops[i], temps_stop);
#endif
    }
    free(temps[temp_n % 16]);
    temps[temp_n++ % 16] = strdup(TEXT(path));
}

// ---- Work for all processors ----

#if !defined _WIN32 && !defined __wasi__
// What the processes that share the work know of each other: which number is next, and what was
// found out for each.
static struct { i64 n, next, size, from; double told[]; } *shared;
static int cli_cores(void) {
    const char *s = getenv("O5S_THREADS");
    int n = s ? atoi(s) : 0;
#ifdef __linux__
    cpu_set_t set;
    if (n < 1 && !sched_getaffinity(0, sizeof set, &set)) n = CPU_COUNT(&set);
#endif
    if (n < 1) n = (int)sysconf(_SC_NPROCESSORS_ONLN);
    return n < 1 ? 1 : n > 256 ? 256 : n;
}
#endif
// Copies this process, once for each processor, and gives 1 in the copies. They ask `cli_next` for
// numbers below `n` until there is none. Here it gives 0 when they are through. Where that does
// not work nothing is told, and all is left to do.
static i64 cli_split(O5 *c, i64 n) {
#if !defined _WIN32 && !defined __wasi__
    if (shared) munmap(shared, shared->size);
    shared = 0;
    int all = cli_cores();
    if (all > n) all = (int)n;
    if (all < 2) return 0;
    i64 size = sizeof *shared + n * 8;
    void *p = mmap(0, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return 0;
    shared = p;
    shared->n = n;
    shared->size = size;
    shared->from = getpid();
    for (i64 i = 0; i < n; i++) shared->told[i] = NAN;
    o5_flush(c);
    // Whoever stops this process meanwhile stops all that are there.
    sigset_t block, was;
    sigemptyset(&block);
    for (int i = 0; i < 3; i++) sigaddset(&block, stops[i]);
    sigprocmask(SIG_BLOCK, &block, &was);
    // The first ones may be through with all of it before the last one is there.
    for (int i = 0; i < all && __atomic_load_n(&shared->next, __ATOMIC_RELAXED) < n; i++) {
        pid_t pid = fork();
        if (pid == 0) {
            // A group of its own, with all that it starts, so that all of it can be stopped.
            setpgid(0, 0);
            works = 1;
            // The files of the others are not for this one to remove.
            memset((void *)workers, 0, sizeof workers);
            memset(temps, 0, sizeof temps);
            sigprocmask(SIG_SETMASK, &was, 0);
            return 1;
        }
        if (pid > 0) setpgid(pid, pid);
        workers[i] = pid;
    }
    sigprocmask(SIG_SETMASK, &was, 0);
    for (int i = 0; i < all; i++) {
        if (workers[i] > 0) while (waitpid(workers[i], 0, 0) < 0 && errno == EINTR) {}
        workers[i] = 0;
    }
#endif
    return 0;
}
static i64 cli_next(O5 *c) {
#if !defined _WIN32 && !defined __wasi__
    i64 i = __atomic_fetch_add(&shared->next, 1, __ATOMIC_RELAXED);
    if (i < shared->n && getppid() == shared->from) return i;
    temps_remove();
    _exit(0);
#endif
    return 0;
}
// `last`: the numbers that nobody has yet are of no interest any more.
static void cli_tell(O5 *c, i64 i, double x, i64 last) {
#if !defined _WIN32 && !defined __wasi__
    shared->told[i] = x;
    if (last) __atomic_store_n(&shared->next, shared->n, __ATOMIC_RELAXED);
#endif
}
static double cli_told(O5 *c, i64 i) {
#if !defined _WIN32 && !defined __wasi__
    if (shared) return shared->told[i];
#endif
    return NAN;
}

// ---- Tests that end the whole program ----

static char *testing;
static void test_left(void) {
    if (!testing) return;
    fprintf(stderr, "o5s: the test `%s` ended the program, so nothing after it ran\n", testing);
    temps_remove();
    fflush(stderr);
    _exit(1);
}
// The test that runs from now on, or none.
static void cli_testing(O5 *c, void *name) {
    static int known;
    if (!known++) atexit(test_left);
    free(testing);
    testing = ((O5Str *)name)->n ? strdup(TEXT(name)) : 0;
    o5_flush(c);
}

// ---- Processes ----

#ifdef __wasi__
static i64 cli_start(O5 *c, void *cmd) { (void)c; (void)cmd; return 0; }
static i64 cli_poll(O5 *c) { (void)c; return -1; }
static void cli_stop(O5 *c) { (void)c; }
#else
static int child_code;
#ifdef _WIN32
static HANDLE child, child_job;
static void child_gone(void) {
    CloseHandle(child);
    CloseHandle(child_job);
    child = 0;
}
#else
static pid_t child;
static struct termios child_term;
static int child_tty;
// Who gets what is typed, ctrl-c too.
static void child_front(pid_t group) { if (child_tty) tcsetpgrp(0, group); }
// Back to the state from before the program, whatever it did to the terminal.
static void child_over(void) {
    child_front(getpgrp());
    if (child_tty) tcsetattr(0, TCSADRAIN, &child_term);
    child = 0;
}
// Stops it with all it has started. Everyone gets a second to tidy up.
static void child_end(void) {
    if (child <= 0) return;
    kill(-child, SIGTERM);
    kill(-child, SIGCONT);
    for (int i = 0; i < 100; i++) {
        waitpid(child, 0, WNOHANG);
        if (kill(-child, 0)) break;
        nanosleep(&(struct timespec){0, 10000000}, 0);
    }
    kill(-child, SIGKILL);
    waitpid(child, 0, WNOHANG);
    child_over();
}
static void child_stop(int sig) { child_end(); _exit(128 + sig); }
#endif
// Starts a shell command in the background; there is one at a time.
static i64 cli_start(O5 *c, void *cmd) {
    o5_flush(c);
#ifdef _WIN32
    O5Buf l = o5_fbegin(c);
    const wchar_t *sh = _wgetenv(L"COMSPEC");
    // The shell drops the outer quotes.
    o5_ftext(c, &l, "cmd /d /s /c \"", 14);
    o5_fs(c, &l, cmd);
    o5_ftext(c, &l, "\"", 1);
    // A job of its own, so that stopping it stops all it started. It ends with
    // this program too.
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION all = {.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE};
    STARTUPINFOW s = {.cb = sizeof s};
    PROCESS_INFORMATION p;
    if (!CreateProcessW(sh, o5_wide(TEXT(o5_fend(c, &l))), 0, 0, 1, CREATE_SUSPENDED, 0, 0, &s, &p)) return 0;
    child_job = CreateJobObjectW(0, 0);
    SetInformationJobObject(child_job, JobObjectExtendedLimitInformation, &all, sizeof all);
    AssignProcessToJobObject(child_job, p.hProcess);
    ResumeThread(p.hThread);
    CloseHandle(p.hThread);
    child = p.hProcess;
    return 1;
#else
    for (int i = 0; i < 3; i++) on_signal(stops[i], child_stop);
    // Without this, taking the terminal back would stop us.
    signal(SIGTTOU, SIG_IGN);
    child_tty = tcgetpgrp(0) == getpgrp() && !tcgetattr(0, &child_term);
    child = fork();
    if (child == 0) {
        // A group of its own, so that stopping it stops all it started.
        setpgid(0, 0);
        child_front(getpid());
        for (int i = 0; i < 3; i++) on_signal(stops[i], SIG_DFL);
        signal(SIGTTOU, SIG_DFL);
        execl("/bin/sh", "sh", "-c", TEXT(cmd), (char *)0);
        _exit(127);
    }
    if (child > 0) setpgid(child, child);
    return child > 0;
#endif
}
// The exit code, or -1 while it runs.
static i64 cli_poll(O5 *c) {
    (void)c;
#ifdef _WIN32
    DWORD code;
    if (!child) return child_code;
    if (WaitForSingleObject(child, 0) != WAIT_OBJECT_0) return -1;
    GetExitCodeProcess(child, &code);
    child_gone();
    // Less than 0 would mean that it runs.
    return child_code = code & 0x7FFFFFFF;
#else
    int s;
    if (child <= 0) return child_code;
    if (waitpid(child, &s, WNOHANG | WUNTRACED) != child) return -1;
    if (WIFSTOPPED(s)) {
        // After ctrl-z both of them wait, and go on together.
        child_front(getpgrp());
        raise(SIGSTOP);
        child_front(child);
        kill(-child, SIGCONT);
        return -1;
    }
    // What it left running goes too.
    kill(-child, SIGTERM);
    child_over();
    return child_code = WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
#endif
}
static void cli_stop(O5 *c) {
    (void)c;
#ifdef _WIN32
    if (!child) return;
    TerminateJobObject(child_job, 1);
    TerminateProcess(child, 1);
    WaitForSingleObject(child, INFINITE);
    child_gone();
#else
    child_end();
#endif
}
#endif
