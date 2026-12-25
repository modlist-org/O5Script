// What the language server needs from the system: messages from the editor, a
// place for what outlives a change, and a guard around everything it does.
#ifdef _WIN32
#include <io.h>
#else
#include <poll.h>
#include <pthread.h>
#endif
#define LSP_TEXT(p) ((char *)((O5Str *)(p))->b)

// ---- Messages ----

// `at`: where the next one starts, `n`: how much is there.
static struct { char *b; i64 at, n, cap; int end; } lsp_in;

// Whether something can be read without waiting for it.
static int lsp_ready(void) {
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD n = 0;
    return GetFileType(h) != FILE_TYPE_PIPE || !PeekNamedPipe(h, 0, 0, 0, &n, 0) || n > 0;
#else
    struct pollfd p = {0, POLLIN, 0};
    return poll(&p, 1, 0) > 0;
#endif
}
static void lsp_fill(void) {
    if (lsp_in.at) {
        memmove(lsp_in.b, lsp_in.b + lsp_in.at, lsp_in.n - lsp_in.at);
        lsp_in.n -= lsp_in.at;
        lsp_in.at = 0;
    }
    if (lsp_in.cap - lsp_in.n < 65536) {
        lsp_in.cap = lsp_in.n * 2 + (1 << 17);
        lsp_in.b = o5_space(lsp_in.b, lsp_in.cap);
    }
    i64 got = read(0, lsp_in.b + lsp_in.n, (unsigned)(lsp_in.cap - lsp_in.n < 1 << 30 ? lsp_in.cap - lsp_in.n : 1 << 30));
    if (got > 0) lsp_in.n += got;
    else if (got == 0 || errno != EINTR) lsp_in.end = 1;
}
// The message that starts at `from`: gives its text and moves `from` behind it,
// or 0 when not all of it is there. Lines that are no header are passed over.
static const char *lsp_message(i64 *from, i64 *len) {
    i64 size = -1, at = *from;
    for (;;) {
        char *line = lsp_in.b + at, *end = at < lsp_in.n ? memchr(line, '\n', lsp_in.n - at) : 0;
        if (!end) return 0;
        i64 n = end - line;
        if (n && line[n - 1] == '\r') n--;
        at += end - line + 1;
        if (n == 0 && size >= 0) break;
        static const char name[] = "content-length:";
        i64 k = 0;
        while (k < n && k < (i64)sizeof name - 1 && (line[k] | 32) == (name[k] | 32)) k++;
        if (k < (i64)sizeof name - 1) continue;
        while (k < n && line[k] == ' ') k++;
        for (size = 0; k < n && line[k] >= '0' && line[k] <= '9' && size < 1ll << 40; k++) size = size * 10 + line[k] - '0';
    }
    if (size > lsp_in.n - at) return 0;
    *len = size;
    *from = at + size;
    return lsp_in.b + at;
}
// The next message, or null when there will be none.
static void *lsp_read(O5 *c) {
    i64 len;
    const char *text;
    while (!(text = lsp_message(&lsp_in.at, &len))) {
        if (lsp_in.end) return 0;
        lsp_fill();
    }
    return o5_str(c, text, len);
}
static i64 lsp_waits(O5 *c) {
    (void)c;
    i64 len, from = lsp_in.at;
    for (;;) {
        if (lsp_message(&from, &len)) return 1;
        // Its end is something to be told about too.
        if (lsp_in.end) return 1;
        if (!lsp_ready()) return 0;
        lsp_fill();
        from = lsp_in.at;
    }
}
// Behind the first `what` before `end`, or 0. Not every system has `memmem`.
static const char *lsp_after(const char *p, const char *end, const char *what) {
    i64 n = strlen(what);
    for (; end - p >= n; p++) if (!memcmp(p, what, n)) return p + n;
    return 0;
}
// Whether the editor has taken back the request `id`, given as JSON.
static i64 lsp_dropped(O5 *c, void *id) {
    if (!lsp_waits(c)) return 0;
    O5Str *s = id;
    i64 len, from = lsp_in.at;
    for (const char *t; (t = lsp_message(&from, &len));) {
        const char *end = t + len;
        if (len > 200 + s->n || !lsp_after(t, end, "\"$/cancelRequest\"") || !(t = lsp_after(t, end, "\"id\""))) continue;
        while (t < end && (*t == ' ' || *t == ':')) t++;
        if (end - t > s->n && !memcmp(t, s->b, s->n) && (t[s->n] < '0' || t[s->n] > '9')) return 1;
    }
    return 0;
}
static void lsp_send(O5 *c, void *text) {
    (void)c;
    O5Str *s = text;
    printf("Content-Length: %lld\r\n\r\n", (long long)s->n);
    fwrite(s->b, 1, s->n, stdout);
    fflush(stdout);
}

// ---- What stays ----

// Texts by name. On the heap of the program every version of a file would stay:
// `mem` only frees what its own block made.
static struct { char *name, *text; i64 n; } *lsp_all;
static i64 lsp_all_n;
static i64 lsp_find(void *name) {
    for (i64 i = 0; i < lsp_all_n; i++) if (!strcmp(lsp_all[i].name, LSP_TEXT(name))) return i;
    return -1;
}
// Null takes it away.
static void lsp_keep(O5 *c, void *name, void *text) {
    (void)c;
    i64 i = lsp_find(name);
    if (!text) {
        if (i < 0) return;
        free(lsp_all[i].name);
        free(lsp_all[i].text);
        memmove(lsp_all + i, lsp_all + i + 1, (--lsp_all_n - i) * sizeof *lsp_all);
        return;
    }
    O5Str *s = text, *k = name;
    if (i < 0) {
        i = lsp_all_n++;
        lsp_all = o5_space(lsp_all, lsp_all_n * sizeof *lsp_all);
        lsp_all[i].text = 0;
        lsp_all[i].name = o5_space(0, k->n + 1);
        memcpy(lsp_all[i].name, k->b, k->n + 1);
    }
    lsp_all[i].text = o5_space(lsp_all[i].text, s->n);
    memcpy(lsp_all[i].text, s->b, s->n);
    lsp_all[i].n = s->n;
}
static void *lsp_kept(O5 *c, void *name) {
    i64 i = lsp_find(name);
    return i < 0 ? 0 : o5_str(c, lsp_all[i].text, lsp_all[i].n);
}
// The names that start with `start`.
static void *lsp_names(O5 *c, void *start) {
    void *l = o5_list(c, T_REFS, 8, 0, 0);
    O5Str *s = start;
    for (i64 i = 0; i < lsp_all_n; i++)
        if (!strncmp(lsp_all[i].name, LSP_TEXT(s), s->n)) o5_pushr(c, l, o5_str(c, lsp_all[i].name, strlen(lsp_all[i].name)));
    return l;
}

// ---- Safety ----

// Like `try.c`, but a failure may also come out of `mem` blocks: what those made
// then belongs to the block around them.
static i64 lsp_try(O5 *c, void *f, void *x, void *y) {
    u64 regs = c->reg_n, log = c->log_n, mark = c->mark;
    if (o5_try(c, f, x, y, 0)) return 1;
    // Notes about places that are older than that block.
    u64 kept = log;
    for (u64 i = log; mark && i < c->log_n; i++)
        if ((u64)c->log[i] < mark || (u64)c->log[i] >= c->end) c->log[kept++] = c->log[i];
    c->reg_n = regs;
    c->log_n = kept;
    c->mark = mark;
    c->moving = 0;
    return 0;
}
// One name per signature.
#define lsp_try_look lsp_try

// Gives memory back to the system that a large file took.
static void lsp_trim(O5 *c, i64 peak) {
#if !defined _WIN32 && !defined __wasi__
    u64 from = (c->top + (64 << 20) + 0xFFFF) & ~0xFFFFull, to = (c->base + peak + 0xFFFF) & ~0xFFFFull;
    if (to > from) madvise((void *)from, to - from, MADV_DONTNEED);
#else
    (void)c; (void)peak;
#endif
}

// Runs `f` with room for sources that are nested deeper than anyone writes.
static void (*lsp_main)(void);
#ifdef _WIN32
static DWORD WINAPI lsp_thread(void *p) { (void)p; lsp_main(); return 0; }
#else
static void *lsp_thread(void *p) { (void)p; lsp_main(); return 0; }
#endif
static void lsp_deep(O5 *c, void *f) {
    (void)c;
    lsp_main = (void (*)(void))f;
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    HANDLE t = CreateThread(0, (SIZE_T)1 << 30, lsp_thread, 0, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); return; }
#else
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    for (size_t size = (size_t)1 << 30; size >= 16 << 20; size >>= 1) {
        pthread_attr_setstacksize(&a, size);
        if (!pthread_create(&t, &a, lsp_thread, 0)) { pthread_join(t, 0); return; }
    }
#endif
    lsp_main();
}
