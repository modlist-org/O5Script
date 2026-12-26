// The functions of o5script.h. The compiler exists once and works for one
// caller at a time; every script has a runtime of its own.
#include <limits.h>
#ifdef _WIN32
#define H_API __declspec(dllexport)
static SRWLOCK h_mutex = SRWLOCK_INIT;
#define h_lock() AcquireSRWLockExclusive(&h_mutex)
#define h_unlock() ReleaseSRWLockExclusive(&h_mutex)
#else
#define H_API __attribute__((visibility("default")))
static pthread_mutex_t h_mutex = PTHREAD_MUTEX_INITIALIZER;
#define h_lock() pthread_mutex_lock(&h_mutex)
#define h_unlock() pthread_mutex_unlock(&h_mutex)
#endif

static void o5_lib(void);
static i64 o5x_compile(i64 h, void *name, void *text);

enum {
    // What one script may use, and the compiler.
    H_HEAP = 256 << 20, H_OWN_HEAP = 1 << 30,
    H_OUTPUT = 64 << 10, H_STEPS = 100000000, H_PARAMS = 32,
    // Pages above this are given back after a run.
    H_SPARE = 8 << 20,
    H_COMPACT = 256 << 10,
};

typedef struct {
    char *name;
    int type, n;
    u8 params[H_PARAMS];
    // A bit for each input that a call may read, and their numbers.
    u64 *uses;
    int *reads, read_n;
    o5s_host_fun fun;
    void *user;
} HFun;
typedef struct { char *name; int type; } HInput;
typedef struct { char *what; int line, col, error; } HNote;
struct o5s_program {
    Jit *j;
    // Those of the script, and those the host provides.
    HFun *funs[2];
    int fun_n[2];
    HInput *inputs;
    o5s_value *vals;
    int input_n;
    HNote *notes;
    int note_n, errors;
    // Code offsets, and data offsets of the inputs and of all references.
    i64 init, *at, *slots, *roots, *sites;
    i64 root_n, site_n;
    void **moved;
    // The data as it was before the first run.
    u8 *fresh;
    u64 data_n;
    i64 steps;
    u64 compact_at;
    // Set once the globals have their first values, while running, and when
    // the heap cannot be used any more.
    int ready, busy, broken;
    char *text;
    u64 text_cap;
    const char *why;
    int line, col;
};

static char *h_copy(void *text) {
    O5Str *s = text;
    char *p = malloc(s->n + 1);
    memcpy(p, s->b, s->n);
    p[s->n] = 0;
    return p;
}
static i64 *h_list(void *list, i64 *n) {
    O5List *l = list;
    i64 *p = malloc(l->n * 8 + 8);
    if (l->n) memcpy(p, l->d, l->n * 8);
    if (n) *n = l->n;
    return p;
}
// Makes room for one more element when `n` is a power of two.
#define H_MORE(list, n) (((n) & ((n) - 1)) == 0 ? (void)((list) = realloc((list), ((n) ? (n) * 2 : 1) * sizeof *(list))) : (void)0)

// ---- What the compiler tells ----

static void h_note(O5 *c, i64 h, i64 line, i64 col, void *what, i64 warn) {
    (void)c;
    o5s_program *p = P(h);
    H_MORE(p->notes, p->note_n);
    p->notes[p->note_n++] = (HNote){h_copy(what), (int)line, (int)col, !warn};
    p->errors += !warn;
}
static void h_fun(O5 *c, i64 h, i64 list, void *name, i64 type) {
    (void)c;
    o5s_program *p = P(h);
    H_MORE(p->funs[list], p->fun_n[list]);
    p->funs[list][p->fun_n[list]++] = (HFun){.name = h_copy(name), .type = (int)type, .uses = calloc(p->input_n / 64 + 1, 8)};
}
static void h_param(O5 *c, i64 h, i64 list, i64 type) {
    (void)c;
    o5s_program *p = P(h);
    HFun *f = &p->funs[list][p->fun_n[list] - 1];
    if (f->n < H_PARAMS) f->params[f->n] = (u8)type;
    f->n++;
}
static void h_input(O5 *c, i64 h, void *name, i64 type) {
    (void)c;
    o5s_program *p = P(h);
    H_MORE(p->inputs, p->input_n);
    p->inputs[p->input_n++] = (HInput){h_copy(name), (int)type};
}
static void h_uses(O5 *c, i64 h, i64 f, i64 input) {
    (void)c;
    ((o5s_program *)P(h))->funs[0][f].uses[input / 64] |= 1ull << input % 64;
}
static u64 h_call_host(O5 *c, i64 at, u64 *args);
static i64 h_code(O5 *c, i64 h, void *code, void *data, void *names, void *relocs, void *types, i64 unwind, i64 first) {
    o5s_program *p = P(h);
    O5List none = {0};
    Jit *j = P(j_open(c, ((O5List *)code)->n + ((O5List *)data)->n, H_HEAP, 0));
    if (!j) return 0;
    if (!j_add(c, (i64)j, code, data, names, relocs, types, &none, &none, unwind, first)) { j_free(j); return 0; }
    j->c.capture = H_OUTPUT;
    // There is one file, and `h_failed` finds the line.
    j->c.files = 0;
    j->owner = p;
    j->host = h_call_host;
    p->j = j;
    p->data_n = ((O5List *)data)->n;
    p->fresh = malloc(p->data_n + 1);
    memcpy(p->fresh, j->code + j->code_to, p->data_n);
    return 1;
}
static void h_places(O5 *c, i64 h, i64 init, void *funs, void *inputs, void *roots, void *sites) {
    (void)c;
    o5s_program *p = P(h);
    p->init = init;
    p->at = h_list(funs, 0);
    p->slots = h_list(inputs, 0);
    p->roots = h_list(roots, &p->root_n);
    p->sites = h_list(sites, &p->site_n);
    p->site_n /= 2;
    p->moved = malloc(p->root_n * 8 + 8);
    p->vals = calloc(p->input_n + 1, sizeof *p->vals);
    for (int k = 0; k < p->fun_n[0]; k++) {
        HFun *f = &p->funs[0][k];
        f->reads = malloc(p->input_n * sizeof *f->reads + 1);
        for (int i = 0; i < p->input_n; i++) if (f->uses[i / 64] >> i % 64 & 1) f->reads[f->read_n++] = i;
    }
}

// ---- Compiling ----

// Gives memory above the heap's top back that was used up to `peak`.
static void h_trim(O5 *c, u64 peak) {
    u64 from = (c->top + 0xFFFF) & ~0xFFFFull;
    if (LIKELY(peak < from + H_SPARE)) return;
#ifdef _WIN32
    VirtualFree((void *)from, c->lim - from, MEM_DECOMMIT);
    c->lim = from;
#else
    madvise((void *)from, ((peak + 0xFFFF) & ~0xFFFFull) - from, MADV_DONTNEED);
#endif
}
static void h_empty(O5 *c) {
    u64 peak = c->top;
    c->top = c->base;
    c->reg_n = c->log_n = c->mark = c->moving = 0;
    h_trim(c, peak);
}

typedef struct { o5s_program *p; const char *text, *name; i64 len; int ok; } HJob;
// The compiler starts over each time: nothing that one script leaves behind
// adds up, and one that was too much for it does no harm to the next.
static void h_compile(HJob *job) {
    O5 *c = C;
    O5Jump trap;
    if (!c->base && !o5_heap_open(c, H_OWN_HEAP)) return;
    c->trap = &trap;
    if (!o5_here(trap)) {
        o5_lib();
        o5x_compile((i64)job->p, o5_str(c, job->name, strlen(job->name)), o5_str(c, job->text, job->len));
    } else {
        const char *why = strstr(c->msg, "out of memory") ? "the script is too large for the compiler" : c->msg;
        O5Str *what = malloc(sizeof *what + strlen(why) + 1);
        what->n = strlen(why);
        memcpy(what->b, why, what->n + 1);
        h_note(c, (i64)job->p, 0, 0, what, 0);
        free(what);
    }
    c->trap = 0;
    h_empty(c);
    job->ok = 1;
}
#ifdef _WIN32
static DWORD WINAPI h_thread(void *job) { h_compile(job); return 0; }
#else
static void *h_thread(void *job) { h_compile(job); return 0; }
#endif

H_API uint32_t o5s_abi(void) { return O5S_ABI; }

H_API o5s_program *o5s_compile(const char *text, int64_t len, const char *name) {
    o5s_program *p = calloc(1, sizeof *p);
    if (!p) return 0;
    p->steps = H_STEPS;
    p->compact_at = H_COMPACT;
    // The messages and the choice of modules go by names that start with "std.".
    if (!name || !*name || !strncmp(name, "std.", 4)) name = "script";
    HJob job = {p, text ? text : "", name, text && len > 0 ? len : 0, 0};
    h_lock();
    // On a thread of its own: nobody knows how much stack the caller has left.
    enum { HOST_STACK = 64 << 20 };
#ifdef _WIN32
    HANDLE t = CreateThread(0, HOST_STACK, h_thread, &job, STACK_SIZE_PARAM_IS_A_RESERVATION, 0);
    if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
#else
    pthread_attr_t a;
    pthread_t t;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, HOST_STACK);
    if (!pthread_create(&t, &a, h_thread, &job)) pthread_join(t, 0);
    pthread_attr_destroy(&a);
#endif
    h_unlock();
    if (!job.ok) { o5s_free(p); return 0; }
    return p;
}

H_API void o5s_free(o5s_program *p) {
    if (!p) return;
    j_free(p->j);
    for (int k = 0; k < 2; k++) {
        for (int i = 0; i < p->fun_n[k]; i++) { free(p->funs[k][i].name); free(p->funs[k][i].uses); free(p->funs[k][i].reads); }
        free(p->funs[k]);
    }
    for (int i = 0; i < p->input_n; i++) free(p->inputs[i].name);
    for (int i = 0; i < p->note_n; i++) free(p->notes[i].what);
    free(p->inputs); free(p->notes); free(p->vals); free(p->at); free(p->slots);
    free(p->roots); free(p->sites); free(p->moved); free(p->fresh); free(p->text);
    free(p);
}

// ---- What a script has ----

H_API int o5s_errors(const o5s_program *p) { return p->errors; }
H_API int o5s_notes(const o5s_program *p) { return p->note_n; }
H_API const char *o5s_note(const o5s_program *p, int i, int *line, int *col, int *is_error) {
    if (i < 0 || i >= p->note_n) return 0;
    if (line) *line = p->notes[i].line;
    if (col) *col = p->notes[i].col;
    if (is_error) *is_error = p->notes[i].error;
    return p->notes[i].what;
}
static const char *h_about(const o5s_program *p, int list, int i, o5s_type *type, int *params) {
    if (i < 0 || i >= p->fun_n[list]) return 0;
    if (type) *type = p->funs[list][i].type;
    if (params) *params = p->funs[list][i].n;
    return p->funs[list][i].name;
}
static o5s_type h_param_type(const o5s_program *p, int list, int i, int k) {
    return i < 0 || i >= p->fun_n[list] || k < 0 || k >= p->funs[list][i].n || k >= H_PARAMS ? O5S_NONE : p->funs[list][i].params[k];
}
H_API int o5s_functions(const o5s_program *p) { return p->fun_n[0]; }
H_API const char *o5s_function(const o5s_program *p, int i, o5s_type *type, int *params) { return h_about(p, 0, i, type, params); }
H_API o5s_type o5s_param(const o5s_program *p, int i, int k) { return h_param_type(p, 0, i, k); }
H_API int o5s_hosts(const o5s_program *p) { return p->fun_n[1]; }
H_API const char *o5s_host(const o5s_program *p, int i, o5s_type *type, int *params) { return h_about(p, 1, i, type, params); }
H_API o5s_type o5s_host_param(const o5s_program *p, int i, int k) { return h_param_type(p, 1, i, k); }
H_API void o5s_bind(o5s_program *p, int i, o5s_host_fun fun, void *user) {
    if (i < 0 || i >= p->fun_n[1]) return;
    p->funs[1][i].fun = fun;
    p->funs[1][i].user = user;
}
H_API int o5s_inputs(const o5s_program *p) { return p->input_n; }
H_API const char *o5s_input(const o5s_program *p, int i, o5s_type *type) {
    if (i < 0 || i >= p->input_n) return 0;
    if (type) *type = p->inputs[i].type;
    return p->inputs[i].name;
}
H_API o5s_value *o5s_input_values(o5s_program *p) { return p->vals; }
H_API int o5s_uses(const o5s_program *p, int f, int i) {
    return f >= 0 && f < p->fun_n[0] && i >= 0 && i < p->input_n && p->funs[0][f].uses[i / 64] >> i % 64 & 1;
}

// ---- Running ----

static u64 h_word(O5 *c, int type, const o5s_value *v) {
    if (type == O5S_STR) return (u64)(v->str && v->len > 0 ? o5_str(c, v->str, v->len) : O5_EMPTY);
    return type == O5S_BOOL ? v->i != 0 : (u64)v->i;
}
static void h_value(int type, u64 w, o5s_value *to) {
    *to = (o5s_value){0};
    if (type == O5S_STR) { O5Str *s = P(w); to->str = (const char *)s->b; to->len = s->n; }
    else if (type != O5S_NONE) to->i = (i64)w;
}

static u64 h_call_host(O5 *c, i64 at, u64 *args) {
    o5s_program *p = ((Jit *)c)->owner;
    HFun *f = &p->funs[1][at];
    o5s_value in[H_PARAMS], out = {0};
    if (!f->fun) o5_trapf(c, 0, "the host does not provide `%s`", f->name);
    for (int i = 0; i < f->n; i++) h_value(f->params[i], args[i], &in[i]);
    // The host may call other scripts, whose code uses the same registers but
    // not this context.
    if (f->fun(f->user, in, &out)) o5_trapf(c, 0, "`%s` failed", f->name);
    return f->type == O5S_NONE ? 0 : h_word(c, f->type, &out);
}

// Frees what no global refers to any more. Gives how far up it used the heap.
static u64 h_compact(o5s_program *p, u8 *data) {
    O5 *c = &p->j->c;
    u64 peak = c->top;
    for (i64 i = 0; i < p->root_n; i++) p->moved[i] = *(void **)(data + p->roots[i]);
    o5_mem_begin(c);
    c->mark = c->base;
    o5_mem_end(c, p->moved, p->root_n);
    for (i64 i = 0; i < p->root_n; i++) *(void **)(data + p->roots[i]) = p->moved[i];
    u64 live = c->top - c->base;
    p->compact_at = live * 2 > H_COMPACT ? live * 2 : H_COMPACT;
    return peak + live;
}

// Finds the place in the script that the last failure belongs to.
static void h_failed(o5s_program *p) {
    Jit *j = p->j;
    char *text = strstr(j->c.msg, "runtime error: ");
    p->why = text ? text + 15 : j->c.msg;
    p->line = p->col = 0;
    for (i64 i = 0; i < j->trace_n && !p->line; i++) {
        i64 a = 0, b = p->site_n;
        while (a < b) {
            i64 mid = (a + b) / 2;
            if (p->sites[mid * 2] < (i64)j->trace[i]) a = mid + 1; else b = mid;
        }
        if (a < p->site_n && p->sites[a * 2] == (i64)j->trace[i]) {
            p->line = (int)(p->sites[a * 2 + 1] >> 10);
            p->col = (int)(p->sites[a * 2 + 1] & 1023);
        }
    }
}

static void h_restart(o5s_program *p, u8 *data) {
    memcpy(data, p->fresh, p->data_n);
    h_empty(&p->j->c);
    p->ready = p->broken = 0;
    p->compact_at = H_COMPACT;
}

// Runs a function and puts its result where the host finds it.
static int h_run(o5s_program *p, HFun *f, u8 *data, const o5s_value *args, o5s_value *result) {
    Jit *j = p->j;
    O5 *c = &j->c;
    u64 words[H_PARAMS];
    for (int k = 0; k < f->read_n; k++) {
        int i = f->reads[k];
        *(u64 *)(data + p->slots[i]) = h_word(c, p->inputs[i].type, &p->vals[i]);
    }
    for (int i = 0; i < f->n; i++) words[i] = h_word(c, f->params[i], &args[i]);
    if (UNLIKELY(!p->ready)) {
        // Half of the first values are no use to anybody.
        p->broken = 1;
        if (!j_enter(j, p->init, 0, 0)) return 0;
        p->broken = 0;
        p->ready = 1;
    }
    if (!j_enter(j, p->at[f - p->funs[0]], words, f->n)) return 0;
    if (f->type == O5S_STR) {
        O5Str *s = P(c->ret);
        if ((u64)s->n + 1 > p->text_cap) {
            char *text = realloc(p->text, s->n * 2 + 64);
            if (!text) o5_trapf(c, 0, "out of memory: the system gives no more");
            p->text = text;
            p->text_cap = s->n * 2 + 64;
        }
        memcpy(p->text, s->b, s->n);
        p->text[s->n] = 0;
        if (result) { result->str = p->text; result->len = s->n; }
    } else if (result) h_value(f->type, f->type == O5S_NUM ? o5_bits(c->ret_num) : (u64)c->ret, result);
    return 1;
}
static o5s_status h_misuse(o5s_program *p, const char *why) {
    p->why = why;
    p->line = p->col = 0;
    return O5S_MISUSE;
}

H_API o5s_status o5s_call(o5s_program *p, int fun, const o5s_value *args, int count, o5s_value *result) {
    if (result) *result = (o5s_value){0};
    if (p->busy) return h_misuse(p, "the script is already running");
    if (fun < 0 || fun >= p->fun_n[0]) return h_misuse(p, "there is no such function");
    HFun *f = &p->funs[0][fun];
    if (count < f->n || (f->n && !args)) return h_misuse(p, "there are too few arguments");
    Jit *j = p->j;
    O5 *c = &j->c;
    u8 *data = j->code + j->code_to;
    if (p->broken) h_restart(p, data);
    volatile o5s_status status = O5S_FAILED;
    volatile u64 peak = 0;
    O5Jump trap;
    p->busy = 1;
    c->trap = &trap;
    c->fuel = p->steps;
    j->trace_n = 0;
    // Everything from here on is gone after the run, unless a global has it.
    o5_mem_begin(c);
    if (o5_here(trap)) h_failed(p);
    else if (h_run(p, f, data, args, result)) {
        peak = c->top;
        // Most calls leave nothing in the globals.
        if (!c->log_n) { c->top = c->mark; c->mark = c->reg_n = 0; }
        else {
            u64 from = c->mark;
            o5_mem_end(c, 0, 0);
            peak += c->top - from;
        }
        if (c->top - c->base > p->compact_at) peak = h_compact(p, data);
        p->why = 0;
        status = O5S_OK;
    } else {
        if (c->fuel < 0) status = O5S_TOO_LONG;
        h_failed(p);
    }
    // Never leaves a text of this run behind in an input.
    for (int k = 0; k < f->read_n; k++) {
        int i = f->reads[k];
        if (p->inputs[i].type == O5S_STR) *(void **)(data + p->slots[i]) = O5_EMPTY;
    }
    if (UNLIKELY(status != O5S_OK)) {
        if (result) *result = (o5s_value){0};
        // A failure may have left globals that point into what the run made, so
        // that stays until the next time everything is moved together.
        peak = c->top;
        c->reg_n = c->log_n = c->mark = 0;
        if (c->moving || o5_here(trap)) p->broken = 1;
        else if (!p->broken && c->top - c->base > p->compact_at) peak = h_compact(p, data);
        c->moving = 0;
    }
    c->trap = 0;
    h_trim(c, peak);
    p->busy = 0;
    return status;
}

H_API const char *o5s_failure(const o5s_program *p, int *line, int *col) {
    if (line) *line = p->why ? p->line : 0;
    if (col) *col = p->why ? p->col : 0;
    return p->why ? p->why : "";
}
H_API const char *o5s_output(o5s_program *p, int64_t *len) {
    O5 *c = p->j ? &p->j->c : 0;
    if (len) *len = c ? c->out_n : 0;
    if (!c || !c->out_n) return "";
    c->out_n = 0;
    return (const char *)c->out;
}
H_API void o5s_limit(o5s_program *p, int64_t steps) { p->steps = steps > 0 ? steps : INT64_MAX; }
H_API void o5s_reset(o5s_program *p) { p->broken = 1; }
