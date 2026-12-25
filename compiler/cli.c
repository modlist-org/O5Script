// What only the command line needs from the system: something that moves while
// the C compiler works, and commands that can be stopped with all they started.
#ifndef _WIN32
#include <pthread.h>
#include <signal.h>
#endif
#define TEXT(p) ((char *)((O5Str *)(p))->b)

static struct { volatile int on; char text[256]; double from; } spin;
static void spin_draw(void) {
    static const char *const face[] = {"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
    for (int i = 0; spin.on; i++) {
        double t = o5_clock(C) - spin.from;
        // Quick work needs no decoration.
        if (t > 0.08) fprintf(stderr, "\r  \x1b[38;5;141m%s\x1b[0m %s \x1b[2m%.1fs\x1b[0m\x1b[K", face[i % 10], spin.text, t);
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
#else
    pthread_join(spin_thread, 0);
#endif
    fprintf(stderr, "\r\x1b[K");
}

// ---- Processes ----

#ifdef _WIN32
static PROCESS_INFORMATION child;
#else
static pid_t child;
static int child_code;
static void child_int(int sig) { if (child > 0) kill(-child, SIGKILL); _exit(128 + sig); }
#endif
// Starts a shell command in the background; there is one at a time.
static i64 cli_start(O5 *c, void *cmd) {
    o5_flush(c);
#ifdef _WIN32
    char line[8192];
    snprintf(line, sizeof line, "%s", TEXT(cmd));
    STARTUPINFOA s = {.cb = sizeof s};
    return CreateProcessA(0, line, 0, 0, 1, 0, 0, 0, &s, &child) != 0;
#else
    signal(SIGINT, child_int);
    signal(SIGTERM, child_int);
    child = fork();
    if (child == 0) {
        // A group of its own, so that stopping it stops all it started.
        setpgid(0, 0);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        execl("/bin/sh", "sh", "-c", TEXT(cmd), (char *)0);
        _exit(127);
    }
    return child > 0;
#endif
}
// The exit code, or -1 while it runs.
static i64 cli_poll(O5 *c) {
    (void)c;
#ifdef _WIN32
    DWORD code;
    if (WaitForSingleObject(child.hProcess, 0) != WAIT_OBJECT_0) return -1;
    GetExitCodeProcess(child.hProcess, &code);
    return code;
#else
    int s;
    if (child <= 0) return child_code;
    if (waitpid(child, &s, WNOHANG) != child) return -1;
    child = 0;
    return child_code = WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
#endif
}
static void cli_stop(O5 *c) {
    (void)c;
#ifdef _WIN32
    TerminateProcess(child.hProcess, 1);
#else
    if (child <= 0) return;
    kill(-child, SIGTERM);
    waitpid(child, 0, 0);
    child = 0;
#endif
}
