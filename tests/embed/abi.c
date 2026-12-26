// Uses the library the way a program in C would.
//     cc -Iinclude tests/embed/abi.c -o abi -Lbin -lo5script -lpthread
#include "o5script.h"
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <time.h>
#endif
#if defined __linux__ && defined __x86_64__
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>
#define SHADOW
#endif

static int bad, all;
#define CHECK(x) (all++, (x) ? 0 : (bad++, printf("abi.c:%d: %s\n", __LINE__, #x)))

static o5s_program *make(const char *text) {
    o5s_program *p = o5s_compile(text, strlen(text), "test.o5s");
    int line, col, error;
    for (int i = 0; i < o5s_notes(p); i++) {
        const char *what = o5s_note(p, i, &line, &col, &error);
        if (error) printf("test.o5s:%d:%d: %s\n", line, col, what);
    }
    return p;
}
static double num(o5s_program *p, int fun) {
    o5s_value v;
    return o5s_call(p, fun, 0, 0, &v) == O5S_OK ? v.num : NAN;
}
static int gives(o5s_program *p, int fun, const char *want) {
    o5s_value v;
    o5s_status s = o5s_call(p, fun, 0, 0, &v);
    int ok = s == O5S_OK && v.len == (int64_t)strlen(want) && !memcmp(v.str, want, v.len) && v.str[v.len] == 0;
    if (!ok) printf("status %d, got `%.*s`, %s\n", s, (int)v.len, v.str ? v.str : "", s ? o5s_failure(p, 0, 0) : "");
    return ok;
}
static o5s_value text(const char *s) { return (o5s_value){.str = s, .len = strlen(s)}; }
static int fails(o5s_program *p, int fun, o5s_status want, const char *why, int at) {
    int line = -1;
    o5s_status s = o5s_call(p, fun, 0, 0, 0);
    const char *got = o5s_failure(p, &line, 0);
    int ok = s == want && strstr(got, why) && line == at;
    if (!ok) printf("status %d in line %d: %s\n", s, line, got);
    return ok;
}

static void values(void) {
    o5s_program *p = make("1 + 2 * 3");
    o5s_type type;
    int params;
    o5s_value v;
    CHECK(o5s_functions(p) == 1 && !strcmp(o5s_function(p, 0, &type, &params), "") && type == O5S_INT && params == 0);
    CHECK(o5s_call(p, 0, 0, 0, &v) == O5S_OK && v.i == 7);
    o5s_free(p);
    p = make("con Mat = @(\"std.mat\"); let r = 2.0; r * r * Mat.pi");
    CHECK(fabs(num(p, 0) - 12.566370614359172) < 1e-12);
    o5s_free(p);
    p = make("let x = 5; if x < 3 { \"low\" } el { \"high {x}\" }");
    CHECK(gives(p, 0, "high 5"));
    o5s_free(p);
    p = make("con Io = @(\"std.io\"); Io.out(\"hi\");");
    o5s_function(p, 0, &type, 0);
    CHECK(type == O5S_NONE && o5s_call(p, 0, 0, 0, &v) == O5S_OK);
    int64_t len;
    const char *out = o5s_output(p, &len);
    CHECK(len == 3 && !memcmp(out, "hi\n", 3));
    o5s_output(p, &len);
    CHECK(len == 0);
    o5s_free(p);
    p = make("");
    CHECK(o5s_errors(p) == 0 && o5s_call(p, 0, 0, 0, 0) == O5S_OK);
    o5s_free(p);
    // Numbers have a point, also where this program writes `0,5`.
    setlocale(LC_ALL, "de_DE.UTF-8");
    p = make("\"{0.25 + 1.5} {1.1234567891} {2.5:.2} {\"0.5\".num() ?? 9.0}\"");
    CHECK(gives(p, 0, "1.75 1.1234567891 2.50 0.5"));
    o5s_free(p);
    setlocale(LC_ALL, "C");
}

static const char hud[] =
    "ext Bpm: num;\next Title: str;\next Alive: bool;\next Hits: int;\n"
    "sta n = 0;\nsta last = \"\";\nsta seen: []str;\n"
    "pub fun Label(): str => \"{Title} @ {Bpm:.1}\";\n"
    "pub fun Count(): int { n += Hits; ret n; }\n"
    "pub fun State(): str { let was = last; last = Title; ret was; }\n"
    "pub fun Add(a: num, b: int, c: str, d: bool): str => \"{a + b} {c} {d}\";\n"
    "pub fun Dead(): bool => !Alive;\n"
    "pub fun Keep(): int { seen.push(\"{Title}{seen.len}\"); ret seen.len; }\n"
    "pub fun All(): str => seen.join(\",\");\n"
    "pub fun Half(): num => twice(0.25);\nfun twice(x: num): num => x * 2 * Bpm;\n";
static int find(o5s_program *p, const char *name) {
    for (int i = 0; i < o5s_functions(p); i++) if (!strcmp(o5s_function(p, i, 0, 0), name)) return i;
    return -1;
}
static void inputs(void) {
    o5s_program *p = make(hud);
    CHECK(o5s_inputs(p) == 4);
    o5s_type type;
    CHECK(!strcmp(o5s_input(p, 1, &type), "Title") && type == O5S_STR);
    CHECK(!strcmp(o5s_input(p, 2, &type), "Alive") && type == O5S_BOOL);
    int label = find(p, "Label"), count = find(p, "Count"), state = find(p, "State"), add = find(p, "Add"), keep = find(p, "Keep");
    CHECK(label == 1 && o5s_uses(p, label, 0) && o5s_uses(p, label, 1) && !o5s_uses(p, label, 2) && !o5s_uses(p, count, 0));
    CHECK(o5s_uses(p, find(p, "Half"), 0) && !o5s_uses(p, find(p, "Half"), 1));
    // Nothing set yet.
    CHECK(gives(p, label, " @ 0.0"));
    o5s_value *in = o5s_input_values(p), v;
    char title[32] = "Song";
    in[0].num = 180;
    in[1] = text(title);
    in[3].i = 3;
    CHECK(gives(p, label, "Song @ 180.0"));
    CHECK(gives(p, state, ""));
    strcpy(title, "Next");
    CHECK(gives(p, state, "Song"));
    CHECK(gives(p, state, "Next"));
    CHECK(num(p, find(p, "Half")) == 90);
    CHECK(o5s_call(p, find(p, "Dead"), 0, 0, &v) == O5S_OK && v.i == 1);
    in[2].i = 7;
    CHECK(o5s_call(p, find(p, "Dead"), 0, 0, &v) == O5S_OK && v.i == 0);
    for (int i = 0; i < 3; i++) o5s_call(p, count, 0, 0, &v);
    CHECK(v.i == 9);
    o5s_value args[4] = {{.num = 1.5}, {.i = 2}, {.str = "x\0y", .len = 3}, {.i = 1}};
    int params;
    o5s_function(p, add, &type, &params);
    CHECK(params == 4 && o5s_param(p, add, 0) == O5S_NUM && o5s_param(p, add, 1) == O5S_INT && o5s_param(p, add, 2) == O5S_STR && o5s_param(p, add, 3) == O5S_BOOL && o5s_param(p, add, 4) == O5S_NONE);
    CHECK(o5s_call(p, add, args, 4, &v) == O5S_OK && v.len == 11 && !memcmp(v.str, "3.5 x\0y tru", 11));
    CHECK(o5s_call(p, add, args, 3, &v) == O5S_MISUSE);
    CHECK(o5s_call(p, 99, args, 4, &v) == O5S_MISUSE && o5s_call(p, -1, args, 4, &v) == O5S_MISUSE);
    in[1] = text("s");
    for (int i = 0; i < 3; i++) o5s_call(p, keep, 0, 0, 0);
    CHECK(gives(p, find(p, "All"), "s0,s1,s2"));
    o5s_reset(p);
    CHECK(gives(p, find(p, "All"), ""));
    CHECK(gives(p, state, ""));
    o5s_call(p, count, 0, 0, &v);
    CHECK(v.i == 3);
    o5s_free(p);
}

// Text that a global holds survives however often the heap is cleaned up.
static void state(void) {
    o5s_program *p = make(
        "sta s = \"\"; sta m: {str: int}; sta n = 0;\n"
        "n += 1; s = \"{s[s.len.min(20)..]}{n}.\"; m[\"k{n % 50}\"] = n; if n > 50 { asr m.len == 50; }\n"
        "\"{s} {m.get(\"k7\") ?? 0}\"");
    o5s_value v;
    for (int i = 0; i < 200000; i++) if (o5s_call(p, 0, 0, 0, &v) != O5S_OK) { CHECK(!"a run failed"); puts(o5s_failure(p, 0, 0)); break; }
    CHECK(v.len > 8 && strstr(v.str, "200000. 199957"));
    o5s_free(p);
}

static void failures(void) {
    o5s_program *p = make(
        "ext I: int;\nsta kept = 0;\n"
        "fun get(l: []int): int => l[I];\n"
        "pub fun Get(): int { kept += 1; ret get([1, 2, 3]); }\n"
        "pub fun Kept(): int => kept;\n"
        "pub fun Loop() { lop { } }\n"
        "pub fun Deep(): int => deep(1);\nfun deep(n: int): int => deep(n + 1) + 1;\n"
        "pub fun Lib() {\n    let l = [1];\n    l.insert(9, 1);\n}\n"
        "pub fun Big(): int { let l: []int; lop { l.push(1); } }\n"
        "pub fun Panic() { panic(\"oh no\"); }\n");
    o5s_value v, *in = o5s_input_values(p);
    in[0].i = 9;
    CHECK(fails(p, find(p, "Get"), O5S_FAILED, "index 9 is out of range for length 3", 3));
    in[0].i = 1;
    CHECK(o5s_call(p, find(p, "Get"), 0, 0, &v) == O5S_OK && v.i == 2);
    CHECK(fails(p, find(p, "Loop"), O5S_TOO_LONG, "too long", 6));
    CHECK(fails(p, find(p, "Deep"), O5S_FAILED, "stack overflow", 8));
    CHECK(fails(p, find(p, "Lib"), O5S_FAILED, "insert at 9", 11));
    CHECK(fails(p, find(p, "Panic"), O5S_FAILED, "oh no", 14));
    o5s_limit(p, 0);
    CHECK(fails(p, find(p, "Big"), O5S_FAILED, "out of memory", 13));
    CHECK(o5s_call(p, find(p, "Kept"), 0, 0, &v) == O5S_OK && v.i == 2);
    int line = -1;
    CHECK(!*o5s_failure(p, &line, 0) && line == 0);
    CHECK(o5s_call(p, 99, 0, 0, 0) == O5S_MISUSE && strstr(o5s_failure(p, 0, 0), "no such function"));
    o5s_free(p);
    // First values that fail half way start from nothing the next time.
    p = make("ext D: int;\nsta a = up();\nsta b = 6 ~/ D;\nsta n = 0;\nfun up(): int { n += 1; ret n; }\npub fun A(): int => a;");
    CHECK(fails(p, 1, O5S_FAILED, "division by zero", 3) && fails(p, 1, O5S_FAILED, "division by zero", 3));
    o5s_input_values(p)[0].i = 2;
    CHECK(o5s_call(p, 1, 0, 0, &v) == O5S_OK && v.i == 1);
    o5s_free(p);
    p = make("let s = 0; lop |i| 1000 { s += i; } s");
    o5s_limit(p, 500);
    CHECK(fails(p, 0, O5S_TOO_LONG, "too long", 1));
    o5s_limit(p, 2000);
    CHECK(o5s_call(p, 0, 0, 0, &v) == O5S_OK && v.i == 499500);
    o5s_free(p);
}

static int note(const char *source, const char *want, int at_line, int at_col, int want_error) {
    o5s_program *p = o5s_compile(source, strlen(source), 0);
    for (int i = 0; i < o5s_notes(p); i++) {
        int line, col, error;
        const char *what = o5s_note(p, i, &line, &col, &error);
        if (strstr(what, want) && line == at_line && col == at_col && error == want_error && !o5s_errors(p) == !want_error) { o5s_free(p); return 1; }
        printf("%d:%d: %s %s\n", line, col, error ? "error" : "warning", what);
    }
    o5s_free(p);
    return 0;
}
static void notes(void) {
    CHECK(note("let a = 1;\nlet b = nope;\n", "nope", 2, 9, 1));
    CHECK(note("let a = 1;\nlet b = 2;\na", "`b` is never used", 2, 5, 0));
    CHECK(note("con Io = @(\"std.io\");\nlet s = Io.read(\"/etc/passwd\") ?? \"\"; s", "`read` reaches outside", 2, 11, 1));
    CHECK(note("ext fun o5_system(cmd: str): int;\nlet f = [1];\nf", "the value of the program is a `[]int`", 3, 1, 1));
    CHECK(note("con A = @(\"other.o5s\");\nA.x()", "is one file", 1, 9, 1));
    CHECK(note("let s = @str(\"/etc/passwd\"); s", "cannot read files", 1, 9, 1));
    CHECK(note("ext \"evil.c\";\n1", "C files", 1, 5, 1));
    CHECK(note("ext L: []int;\n1", "can only give", 1, 5, 1));
    CHECK(note("fun f(): int => 1;\nasy f();\n1", "a script in a host has no tasks", 2, 1, 1));
    CHECK(note("con Tsk = @(\"std.tsk\");\nlet c: Tsk.Chan[int];\nc.send(1); 1", "a script in a host has no tasks", 2, 1, 1));
    CHECK(note("pub fun f(l: []int): int => l.len;\n1", "a host cannot call `f`", 1, 9, 0));
    o5s_program *p = o5s_compile("let a = ;\nlet b = ;\nlet c = nope;", 33, "x");
    CHECK(o5s_errors(p) >= 2 && o5s_functions(p) == 0 && o5s_call(p, 0, 0, 0, 0) == O5S_MISUSE);
    o5s_output(p, 0);
    o5s_reset(p);
    o5s_free(p);
    o5s_free(0);
}

// 32 parameters of all types arrive; more than that no host can pass.
static void parameters(void) {
    char source[2048];
    for (int n = 32; n <= 33; n++) {
        strcpy(source, "pub fun F(");
        for (int i = 0; i < n; i++) sprintf(source + strlen(source), "%sa%d: %s", i ? ", " : "", i, i % 3 == 0 ? "int" : i % 3 == 1 ? "num" : "str");
        strcat(source, "): str => \"");
        for (int i = 0; i < n; i++) sprintf(source + strlen(source), "{a%d} ", i);
        strcat(source, "\";");
        o5s_program *p = make(source);
        CHECK(o5s_errors(p) == 0 && o5s_functions(p) == (n == 32 ? 2 : 1) && o5s_notes(p) == (n == 32 ? 0 : 1));
        if (n == 32) {
            o5s_value a[32], v;
            char want[256] = "";
            for (int i = 0; i < n; i++) {
                a[i] = i % 3 == 0 ? (o5s_value){.i = i} : i % 3 == 1 ? (o5s_value){.num = i + .5} : text("x");
                sprintf(want + strlen(want), i % 3 == 0 ? "%d " : i % 3 == 1 ? "%d.5 " : "x ", i);
            }
            CHECK(o5s_call(p, 1, a, n, &v) == O5S_OK && !strcmp(v.str, want));
        } else CHECK(strstr(o5s_note(p, 0, 0, 0, 0), "more than 32 parameters"));
        o5s_free(p);
    }
}

// Texts that are not there, are empty, or say they are longer than any memory.
static void odd(void) {
    o5s_program *p = o5s_compile(0, 5, 0);
    CHECK(!o5s_errors(p) && o5s_call(p, 0, 0, 0, 0) == O5S_OK);
    o5s_free(p);
    p = o5s_compile("1", INT64_MAX, "std.x");
    CHECK(o5s_errors(p) == 1 && strstr(o5s_note(p, 0, 0, 0, 0), "too large"));
    CHECK(!o5s_note(p, 1, 0, 0, 0) && !o5s_note(p, -1, 0, 0, 0) && !o5s_function(p, 0, 0, 0) && !o5s_input(p, 0, 0) && !o5s_host(p, 0, 0, 0));
    CHECK(o5s_param(p, 0, 0) == O5S_NONE && o5s_host_param(p, -1, 0) == O5S_NONE && !o5s_uses(p, 0, 0) && !o5s_input_values(p));
    o5s_bind(p, 3, 0, 0);
    o5s_limit(p, 5);
    o5s_free(p);
    p = make("ext S: str; pub fun F(s: str): int => s.len + S.len;");
    o5s_value a = {.str = 0, .len = 9}, v;
    CHECK(o5s_call(p, 1, &a, 1, &v) == O5S_OK && v.i == 0);
    a.str = "abc";
    a.len = -1;
    CHECK(o5s_call(p, 1, &a, 1, &v) == O5S_OK && v.i == 0);
    a.len = INT64_MAX;
    CHECK(o5s_call(p, 1, &a, 1, &v) == O5S_FAILED && strstr(o5s_failure(p, 0, 0), "out of memory"));
    CHECK(o5s_call(p, 1, 0, 1, &v) == O5S_MISUSE);
    a.len = 3;
    CHECK(o5s_call(p, 1, &a, 1, &v) == O5S_OK && v.i == 3);
    o5s_free(p);
}

// Numbers do not change with the language of the program around the script.
static void languages(void) {
    static const char *const names[] = {"de_DE.UTF-8", "fr_FR.UTF-8", "en_DK.utf8", "de-DE", 0};
    for (int i = 0; names[i]; i++) {
        if (!setlocale(LC_ALL, names[i])) continue;
        o5s_program *p = make("ext X: num; \"{X:.2} {X} {1.25 + X} {\"1.5\".num() ?? -1} {\"1,5\".num() ?? -1} {1e300}\"");
        o5s_input_values(p)[0].num = 2.1234567890123;
        CHECK(gives(p, 0, "2.12 2.1234567890123 3.3734567890123 1.5 -1 1e+300"));
        o5s_free(p);
    }
    setlocale(LC_ALL, "C");
}

static int beep(void *user, const o5s_value *a, o5s_value *r) {
    *(double *)user += a[0].num;
    r->str = "beeped";
    r->len = a[1].len;
    return a[1].len > 6;
}
static o5s_program *outer;
static int again(void *user, const o5s_value *a, o5s_value *r) {
    (void)a;
    // A script may be used from inside of another one, but not from its own.
    // What goes wrong in there is no business of the one around it.
    r->i = o5s_call(outer, 0, 0, 0, 0) == O5S_MISUSE && strstr(o5s_failure(outer, 0, 0), "already running")
        && o5s_call(user, 1, 0, 0, 0) == O5S_FAILED && num(user, 0) == 2.5;
    return 0;
}
static void hosts(void) {
    o5s_program *p = make("ext fun beep(hz: num, s: str): str;\npub fun Go(): str {\n    ret beep(2.5, \"abc\") + beep(1, \"x\");\n}\npub fun Long(): str => beep(0, \"much too long\");");
    o5s_type type;
    int params;
    CHECK(o5s_hosts(p) == 1 && !strcmp(o5s_host(p, 0, &type, &params), "beep") && type == O5S_STR && params == 2 && o5s_host_param(p, 0, 0) == O5S_NUM && o5s_host_param(p, 0, 1) == O5S_STR);
    CHECK(fails(p, 1, O5S_FAILED, "the host does not provide `beep`", 3));
    double sum = 0;
    o5s_bind(p, 0, beep, &sum);
    CHECK(gives(p, 1, "beeb") && sum == 3.5);
    CHECK(fails(p, 2, O5S_FAILED, "`beep` failed", 5));
    o5s_free(p);
    // Its name means nothing to the runtime.
    p = make("ext fun o5_sqrt(x: num, s: str): str;\no5_sqrt(4, \"abc\")");
    o5s_bind(p, 0, beep, &sum);
    CHECK(gives(p, 0, "bee"));
    o5s_free(p);
    outer = make("ext fun again(): bool; let x = 1.5; let ok = again(); if !ok { panic(\"no\"); } x * 2");
    o5s_program *inner = make("fun deep(n: int): int => deep(n + 1) + 1; pub fun Bad(): int => deep(1); 2.5");
    o5s_bind(outer, 0, again, inner);
    CHECK(num(outer, 0) == 3 && !*o5s_failure(outer, 0, 0));
    o5s_free(inner);
    o5s_free(outer);
}

#ifdef _WIN32
static DWORD WINAPI work(void *id) {
#else
static void *work(void *id) {
#endif
    long long wrong = 0;
    for (int round = 0; round < 20; round++) {
        o5s_program *p = make(hud);
        char want[32], title[16];
        sprintf(title, "t%d", *(int *)id);
        sprintf(want, "%s @ %d.0", title, round);
        o5s_input_values(p)[1] = text(title);
        o5s_input_values(p)[0].num = round;
        for (int i = 0; i < 2000; i++) wrong += !gives(p, 1, want);
        o5s_free(p);
    }
    *(int *)id = wrong != 0;
    return 0;
}
static void threads(void) {
    enum { N = 8 };
    int ids[N];
#ifdef _WIN32
    HANDLE t[N];
    for (int i = 0; i < N; i++) { ids[i] = i; t[i] = CreateThread(0, 0, work, &ids[i], 0, 0); }
    for (int i = 0; i < N; i++) WaitForSingleObject(t[i], INFINITE);
#else
    pthread_t t[N];
    pthread_attr_t a;
    pthread_attr_init(&a);
    // Compiling does not depend on the caller's stack.
    pthread_attr_setstacksize(&a, 512 << 10);
    for (int i = 0; i < N; i++) { ids[i] = i; pthread_create(&t[i], &a, work, &ids[i]); }
    for (int i = 0; i < N; i++) pthread_join(t[i], 0);
#endif
    for (int i = 0; i < N; i++) CHECK(!ids[i]);
}

#ifndef _WIN32
// Even the smallest stack is enough for a small script.
static void *small(void *failed) {
    o5s_program *p = make("fun sum(n: int): int => n == 0 ? 0 : sum(n - 1) + n; pub fun A(): str => \"{sum(100)} {0.1:.3}\"; pub fun B(): int => sum(100000000);");
    *(int *)failed = !gives(p, 1, "5050 0.100") || o5s_call(p, 2, 0, 0, 0) != O5S_FAILED || !strstr(o5s_failure(p, 0, 0), "stack overflow");
    o5s_free(p);
    return 0;
}
static void stacks(void) {
    pthread_t t;
    pthread_attr_t a;
    int failed = 1;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64 << 10);
    pthread_create(&t, &a, small, &failed);
    pthread_join(t, 0);
    CHECK(!failed);
}
#ifdef SHADOW
// The processor keeps a second stack with only the places to return to, and ends the
// program when they differ. .NET on Windows asks for that. A failure leaves many calls
// at once, so it has to put both back.
static void *guarded(void *none) {
    o5s_program *p = make("ext I: int; fun down(n: int): int => n == 0 ? [1, 2][I] : down(n - 1) + 1; pub fun F(n: int): int => down(n);");
    o5s_value *in = o5s_input_values(p), n = {0}, v;
    int fine = 1;
    for (n.i = 1; n.i < 3000; n.i = n.i * 3 + 1) {
        in[0].i = 5;
        fine &= o5s_call(p, 1, &n, 1, &v) == O5S_FAILED;
        in[0].i = 1;
        fine &= o5s_call(p, 1, &n, 1, &v) == O5S_OK && v.i == n.i + 2;
    }
    o5s_free(p);
    _exit(fine ? 0 : 1);
    return none;
}
static void shadow(void) {
    int status = 0;
    pid_t child = fork();
    if (!child) {
        // Threads have one from now on. This one could not return any more.
        long r = SYS_arch_prctl;
        __asm__ volatile("syscall" : "+a"(r) : "D"(0x5001L), "S"(1L) : "rcx", "r11", "memory");
        // Not every processor and system can do that.
        if (r) _exit(0);
        pthread_t t;
        pthread_create(&t, 0, guarded, 0);
        pthread_join(t, 0);
        _exit(2);
    }
    CHECK(child > 0 && waitpid(child, &status, 0) == child && status == 0);
}
#endif
static long resident(void) {
    long all, here = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return 0;
    if (fscanf(f, "%ld %ld", &all, &here) != 2) here = 0;
    fclose(f);
    return here * 4096;
}
// Nothing stays behind of scripts that are gone, with or without mistakes.
static void leaks(void) {
    enum { SIZE = 20000 };
    static char source[SIZE + 64];
    memset(source, ' ', SIZE);
    strcpy(source + SIZE, "ext S: str; sta l: []str; l.push(S); l[l.len]");
    long before = 0;
    for (int i = 0; i < 2200; i++) {
        if (i == 200) before = resident();
        o5s_program *p = make(source);
        o5s_call(p, 0, 0, 0, 0);
        o5s_free(p);
        source[SIZE - 1] = '?';
        o5s_free(o5s_compile(source, strlen(source), 0));
        source[SIZE - 1] = ' ';
    }
    CHECK(resident() - before < 8 << 20);
}
#endif

static double now(void) {
#ifdef _WIN32
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / f.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
#endif
}
static void speed(void) {
    o5s_program *p = make(hud);
    o5s_value *in = o5s_input_values(p), v;
    in[1] = text("Song Title");
    in[0].num = 180;
    const char *names[] = {"Half", "Count", "Label"};
    for (int k = 0; k < 3; k++) {
        int f = find(p, names[k]), n = 1000000;
        double t = now();
        for (int i = 0; i < n; i++) o5s_call(p, f, 0, 0, &v);
        printf("%-6s %6.0f ns per call\n", names[k], (now() - t) / n * 1e9);
    }
    o5s_free(p);
    double t = now();
    for (int i = 0; i < 200; i++) o5s_free(make(hud));
    printf("compile %6.2f ms\n", (now() - t) / 200 * 1e3);
}

int main(int argc, char **argv) {
    CHECK(o5s_abi() == O5S_ABI);
    values();
    inputs();
    state();
    failures();
    notes();
    parameters();
    odd();
    languages();
    hosts();
    threads();
#ifndef _WIN32
    stacks();
    leaks();
#endif
#ifdef SHADOW
    shadow();
#endif
    if (argc > 1 && !strcmp(argv[1], "speed")) speed();
    printf("%d of %d checks passed\n", all - bad, all);
    return bad != 0;
}
