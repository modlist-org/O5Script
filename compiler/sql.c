// SQLite for std.sql, through the library that the system has. It is opened with
// the first database, so a program needs it only then.
//
// A connection belongs to one task at a time, its holder: for a statement, for
// a row, or for a whole transaction. So SQLite needs no locks of its own, and
// those who wait leave their thread to other tasks, which they could not do
// inside of SQLite.
//
// Functions that can fail return 0 or -1 and leave the reason for `o5_why`.
#ifndef O5_SQL
#define O5_SQL
#include <strings.h>
#ifdef __wasi__
// Nothing can be added to a program there.
#define dlopen(path, how) 0
#define dlsym(lib, name) 0
#define dlclose(lib) 0
#elif !defined _WIN32
#include <dlfcn.h>
#endif

#define SQL_API(X) \
    X(int, threadsafe, (void)) \
    X(int, open_v2, (const char *, void **, int, const char *)) \
    X(int, close, (void *)) \
    X(const char *, errmsg, (void *)) \
    X(int, exec, (void *, const char *, void *, void *, void *)) \
    X(int, busy_handler, (void *, int (*)(void *, int), void *)) \
    X(int, get_autocommit, (void *)) \
    X(int, db_readonly, (void *, const char *)) \
    X(int, changes, (void *)) \
    X(int, total_changes, (void *)) \
    X(i64, last_insert_rowid, (void *)) \
    X(int, prepare_v2, (void *, const char *, int, void **, const char **)) \
    X(int, step, (void *)) \
    X(int, reset, (void *)) \
    X(int, finalize, (void *)) \
    X(int, stmt_readonly, (void *)) \
    X(int, clear_bindings, (void *)) \
    X(int, bind_parameter_count, (void *)) \
    X(const char *, bind_parameter_name, (void *, int)) \
    X(int, bind_null, (void *, int)) \
    X(int, bind_int64, (void *, int, i64)) \
    X(int, bind_double, (void *, int, double)) \
    X(int, bind_text, (void *, int, const void *, int, void *)) \
    X(int, bind_blob, (void *, int, const void *, int, void *)) \
    X(int, column_count, (void *)) \
    X(const char *, column_name, (void *, int)) \
    X(int, column_type, (void *, int)) \
    X(i64, column_int64, (void *, int)) \
    X(double, column_double, (void *, int)) \
    X(const void *, column_text, (void *, int)) \
    X(const void *, column_blob, (void *, int)) \
    X(int, column_bytes, (void *, int))
#define SQL_FIELD(type, name, args) type (*name) args;
static struct { SQL_API(SQL_FIELD) } sq;

enum { SQL_BUSY = 5, SQL_ROW = 100, SQL_DONE = 101 };
enum { SQL_INT = 1, SQL_NUM, SQL_TEXT, SQL_BLOB, SQL_NULL };
// SQLite makes a copy of a value that it is given with this.
#define SQL_COPY ((void *)-1)

// A statement. When nobody uses it, it waits to be used again.
typedef struct SqlStmt {
    struct SqlStmt *next;
    void *p;
    // Its text, and the constant of the program that it came from.
    char *text;
    i64 n;
    const void *from;
    // What follows the first statement in the text, or null.
    const char *rest;
    // Another one each time it is used.
    i64 id;
    // The task that uses it; null once that is over.
    O5 *owner;
    i64 rows;
    // How many values it takes, how many it got, and the first 64 of these.
    int params, given;
    u64 which;
    // Whether it adds rows, whether its values go by name, and whether one of
    // them or of its columns did not fit.
    int adds, named, bad;
    // What SQLite gets with a text: `SQL_COPY`, or null when the statement is at
    // its end before the text can move.
    void *copy;
} SqlStmt;
typedef struct {
    // The program knows it by `gen` << 32 | its place in `sql_all`.
    unsigned gen;
    void *h;
    O5 *holder;
    // Comes next, since it has waited for a while.
    O5 *next;
    // The task that it belongs to; null for the main program.
    O5 *opener;
    // How often the holder has it, in how many transactions, whether the outer
    // one is ours, and whether a transaction keeps it.
    int deep, levels, began, kept;
    // Another connection had a lock, and waiting may help.
    int asked;
    double limit;
    SqlStmt *used, *idle;
    int idles;
    i64 count, added;
    // Guards `used`, `opener` and what follows against tasks that end.
    int lock;
    // Its task is over, or that of one of its statements.
    int over, loose;
} SqlDb;
#define SQL_MOST 4096
// So many statements of a database wait to be used again.
#define SQL_KEEP 64
static SqlDb sql_all[SQL_MOST];
static int sql_n;

// ---- Failing and waiting ----

COLD __attribute__((format(printf, 2, 3))) static int sql_fail(O5 *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(c->why, sizeof c->why, fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof c->why) {
        // No half of a character at the end.
        n = sizeof c->why - 1;
        while (n && (c->why[n - 1] & 0xC0) == 0x80) n--;
        c->why[n ? n - 1 : 0] = 0;
    }
    return 0;
}
COLD static int sql_fault(O5 *c, SqlDb *d) { return sql_fail(c, "%s", sq.errmsg(d->h)); }

static int sql_load(O5 *c) {
#ifdef _WIN32
    static const char *const names[] = {"winsqlite3.dll", "sqlite3.dll"};
#define SQL_FIND(type, name, args) && (sq.name = (type (*) args)(void *)GetProcAddress(lib, "sqlite3_" #name))
#else
#ifdef __APPLE__
    static const char *const names[] = {"libsqlite3.dylib"};
#else
    static const char *const names[] = {"libsqlite3.so.0", "libsqlite3.so"};
#endif
#define SQL_FIND(type, name, args) && (sq.name = (type (*) args)dlsym(lib, "sqlite3_" #name))
#endif
    static int lock, ready;
    o5_hold(&lock);
    for (u64 i = 0; !ready && i < sizeof names / sizeof *names; i++) {
#ifdef _WIN32
        // Not from the directory that the program happens to be in.
        HMODULE lib = LoadLibraryExA(names[i], 0, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
#else
        void *lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
#endif
        ready = lib SQL_API(SQL_FIND);
    }
    int ok = ready;
    o5_let_go(&lock);
#ifdef __linux__
    const char *hint = "; the package is called `libsqlite3-0`, `sqlite-libs` or `sqlite`";
#else
    const char *hint = "";
#endif
    if (!ok) return sql_fail(c, "there is no SQLite on this machine: `%s` is missing or very old%s", names[0], hint);
    return sq.threadsafe() ? 1 : sql_fail(c, "the SQLite of this machine is made for programs without threads");
}

INL SqlDb *sql_db(i64 h) { return &sql_all[(unsigned)h % SQL_MOST]; }
INL int sql_alive(SqlDb *d, i64 h) { return d->h && d->gen == (unsigned)(h >> 32); }

static void sql_drop_stmt(SqlStmt *s) {
    sq.finalize(s->p);
    free(s->text);
    free(s);
}
// Takes a statement off the list of those in use.
static void sql_cut(O5 *c, SqlDb *d, SqlStmt *s) {
    if (c->task) o5_hold(&d->lock);
    SqlStmt **at = &d->used;
    while (*at != s) at = &(*at)->next;
    *at = s->next;
    if (c->task) o5_let_go(&d->lock);
}
// Closes it for good. SQLite takes back a transaction that is not at its end.
static void sql_shut(O5 *c, SqlDb *d) {
    for (SqlStmt *s; (s = d->used);) { sql_cut(c, d, s); sql_drop_stmt(s); }
    for (SqlStmt *s; (s = d->idle);) { d->idle = s->next; sql_drop_stmt(s); }
    sq.close(d->h);
    if (c->task) o5_hold(&d->lock);
    d->h = 0;
    d->opener = 0;
    d->over = d->loose = 0;
    if (c->task) o5_let_go(&d->lock);
    d->deep = d->levels = d->kept = d->idles = 0;
}
// Lets others have it, after what tasks have left behind is gone.
static void sql_free(O5 *c, SqlDb *d) {
    for (O5 *none = 0;; none = 0) {
        if (UNLIKELY(__atomic_load_n(&d->over, __ATOMIC_SEQ_CST))) sql_shut(c, d);
        if (UNLIKELY(__atomic_exchange_n(&d->loose, 0, __ATOMIC_SEQ_CST)))
            for (SqlStmt *s = d->used, *next; s; s = next) {
                next = s->next;
                if (!s->owner) { sql_cut(c, d, s); sql_drop_stmt(s); }
            }
        __atomic_store_n(&d->holder, 0, __ATOMIC_SEQ_CST);
        // A task may have ended in between, and has left it to this one.
        if (LIKELY(!__atomic_load_n(&d->over, __ATOMIC_SEQ_CST) && !__atomic_load_n(&d->loose, __ATOMIC_SEQ_CST))) return;
        if (!__atomic_compare_exchange_n(&d->holder, &none, c, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
    }
}

INL void sql_not_next(O5 *c, SqlDb *d) { if (UNLIKELY(__atomic_load_n(&d->next, __ATOMIC_RELAXED) == c)) __atomic_store_n(&d->next, 0, __ATOMIC_RELEASE); }
// Makes the running task the holder, or gives null.
static SqlDb *sql_take(O5 *c, i64 h) {
    SqlDb *d = sql_db(h);
    // What a function of SQLite needs, the start of the stack leaves free.
    if (UNLIKELY((u64)__builtin_frame_address(0) < c->stack_lim)) o5_trapf(c, 0, "stack overflow (too much recursion)");
    double from = 0;
    for (int i = 0; __atomic_load_n(&d->holder, __ATOMIC_RELAXED) != c; i++) {
        O5 *none = 0, *next = __atomic_load_n(&d->next, __ATOMIC_RELAXED);
        if ((LIKELY(!next) || next == c) && __atomic_compare_exchange_n(&d->holder, &none, c, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) break;
        if (!sql_alive(d, h)) break;
        // A statement comes to its end, but who knows about a transaction.
        if (!__atomic_load_n(&d->kept, __ATOMIC_RELAXED)) from = 0;
        else if (!from) from = o5_clock(c);
        else if (o5_clock(c) - from > d->limit) {
            sql_not_next(c, d);
            sql_fail(c, "this database was in transactions of other tasks for more than %g seconds", d->limit);
            return 0;
        }
        // Without this, a task that begins one after the other would hardly ever
        // let others in.
        none = 0;
        if (i > 4 && !next) __atomic_compare_exchange_n(&d->next, &none, c, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
        sys_sleep(c, i < 200 ? 2e-5 + i * 5e-6 : 1e-3);
    }
    sql_not_next(c, d);
    if (UNLIKELY(!sql_alive(d, h))) {
        if (d->holder == c && !d->deep) sql_free(c, d);
        sql_fail(c, "this database is closed");
        return 0;
    }
    d->deep++;
    return d;
}
static void sql_drop(O5 *c, SqlDb *d) {
    if (--d->deep) return;
    d->kept = d->levels || !sq.get_autocommit(d->h);
    if (!d->kept) sql_free(c, d);
}

// SQLite asks whether to wait for a lock. That happens in `sql_again` instead,
// where a task can leave its thread.
static int sql_asked(void *d, int n) { (void)n; ((SqlDb *)d)->asked = 1; return 0; }
typedef struct { int n; double until; } SqlTry;
// Whether to try once more after `r`, which it does after a moment.
static int sql_again(O5 *c, SqlDb *d, int r, SqlTry *t) {
    // When SQLite did not ask, waiting would be of no use.
    int asked = d->asked;
    d->asked = 0;
    if (LIKELY((r & 255) != SQL_BUSY) || !asked) return 0;
    double now = o5_clock(c), pause = 1e-3 * (1 << (t->n < 5 ? t->n : 5));
    if (!t->n++) t->until = now + d->limit;
    if (now >= t->until) return 0;
    sys_sleep(c, pause < t->until - now ? pause : t->until - now);
    return 1;
}
static int sql_exec(O5 *c, SqlDb *d, const char *text) {
    int r;
    SqlTry t = {0};
    do r = sq.exec(d->h, text, 0, 0, 0); while (sql_again(c, d, r, &t));
    return !r || sql_fault(c, d);
}

// ---- Databases ----

#ifdef O5_TSK
// A task is at its end: databases that it has opened are closed, its open
// transactions taken back, and rows that it did not read to the end given up.
static void sql_task_end(O5 *c) {
    for (int i = 0, n = __atomic_load_n(&sql_n, __ATOMIC_ACQUIRE); i < n; i++) {
        SqlDb *d = &sql_all[i];
        int mine = 0;
        O5 *none = 0;
        o5_hold(&d->lock);
        for (SqlStmt *s = d->used; s; s = s->next) if (s->owner == c) { s->owner = 0; mine = d->loose = 1; }
        if (d->opener == c) { d->opener = 0; mine = d->over = 1; }
        o5_let_go(&d->lock);
        sql_not_next(c, d);
        if (d->holder == c) {
            if (d->h && !sq.get_autocommit(d->h)) sq.exec(d->h, "ROLLBACK", 0, 0, 0);
            d->deep = d->levels = d->kept = 0;
        } else if (!mine || !__atomic_compare_exchange_n(&d->holder, &none, c, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) continue;
        sql_free(c, d);
    }
}
#endif
UNUSED static i64 sql_open(O5 *c, void *path, i64 reads, double seconds) {
    if (!sql_load(c)) return 0;
    SqlDb *d = 0;
    int at = 0;
    for (; !d && at < SQL_MOST; at++) {
        O5 *none = 0;
        if (sql_all[at].h || !__atomic_compare_exchange_n(&sql_all[at].holder, &none, c, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) continue;
        d = &sql_all[at];
        if (d->h) { sql_free(c, d); d = 0; }
    }
    if (!d) return sql_fail(c, "%d databases are open already", SQL_MOST);
    void *h = 0;
    // Read only, or read, write and make a new one; and without locks of its own.
    if (sq.open_v2(TXT(path), &h, (reads ? 1 : 2 | 4) | 0x8000, 0)) {
        sql_fail(c, "%s", h ? sq.errmsg(h) : "out of memory");
        sq.close(h);
        __atomic_store_n(&d->holder, 0, __ATOMIC_RELEASE);
        return 0;
    }
    d->limit = seconds > 0 ? seconds : 0;
    d->asked = 0;
    d->deep = 1;
    if (!++d->gen) d->gen = 1;
    d->h = h;
    for (int n = sql_n; n < at && !__atomic_compare_exchange_n(&sql_n, &n, at, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED););
#ifdef O5_TSK
    __atomic_store_n(&tsk_at_end, sql_task_end, __ATOMIC_RELEASE);
    if (tsk_inside(c)) d->opener = c;
#endif
    sq.busy_handler(h, sql_asked, d);
    // The second one looks into the file, which nothing has done before.
    if (!sql_exec(c, d, "PRAGMA foreign_keys = ON") || !sql_exec(c, d, "PRAGMA schema_version")) {
        sql_shut(c, d);
        sql_free(c, d);
        return 0;
    }
    sql_drop(c, d);
    return (i64)((u64)d->gen << 32 | (u64)(at - 1));
}
// Fine when it is closed already.
UNUSED static i64 sql_close(O5 *c, i64 h) {
    SqlDb *d = sql_db(h);
    if (!sql_alive(d, h)) return 1;
    if (!sql_take(c, h)) return !sql_alive(d, h);
    sql_shut(c, d);
    sql_free(c, d);
    return 1;
}

// ---- Transactions ----

// After some failures SQLite has taken back everything. What follows in the
// transaction must not count without what was before.
static int sql_lost(O5 *c, SqlDb *d) { return d->levels && sq.get_autocommit(d->h) && !sql_fail(c, "the transaction was over before its end, so this was left out"); }
UNUSED static i64 sql_begin(O5 *c, i64 h) {
    SqlDb *d = sql_take(c, h);
    if (!d) return 0;
    int first = !d->levels && sq.get_autocommit(d->h);
    // It says at once that it will write: two that find out later can only wait
    // for each other.
    int ok = !sql_lost(c, d) && sql_exec(c, d, !first ? "SAVEPOINT o5s" : sq.db_readonly(d->h, "main") == 1 ? "BEGIN" : "BEGIN IMMEDIATE");
    if (ok) {
        if (!d->levels++) d->began = first;
        c->why[0] = 0;
    }
    sql_drop(c, d);
    return ok;
}
// The end of a transaction. Whether what it did stays.
UNUSED static i64 sql_end(O5 *c, i64 h, i64 keep) {
    SqlDb *d = sql_take(c, h);
    if (!d) return 0;
    int outer = d->levels == 1 && d->began;
    int ok = keep && !sql_lost(c, d) && sql_exec(c, d, outer ? "COMMIT" : "RELEASE o5s");
    if (!ok && !sq.get_autocommit(d->h)) sq.exec(d->h, outer ? "ROLLBACK" : "ROLLBACK TO o5s; RELEASE o5s", 0, 0, 0);
    d->levels--;
    sql_drop(c, d);
    return ok;
}

// ---- Statements ----

// Behind white space, comments and empty statements.
static const char *sql_skip(const char *s) {
    for (;;) {
        if ((*s && (u8)*s <= ' ') || *s == ';') s++;
        else if (s[0] == '-' && s[1] == '-') while (*s && *s != '\n') s++;
        else if (s[0] == '/' && s[1] == '*') {
            const char *end = strstr(s + 2, "*/");
            s = end ? end + 2 : s + strlen(s);
        } else return s;
    }
}
static int sql_adds(void *p, const char *text) { return !sq.stmt_readonly(p) && (!strncasecmp(text, "insert", 6) || !strncasecmp(text, "replace", 7) || !strncasecmp(text, "with", 4)); }
static SqlStmt *sql_prepare(O5 *c, SqlDb *d, O5Str *text) {
    if (text->n > 1 << 30) { sql_fail(c, "this SQL is too long"); return 0; }
    SqlStmt *s = o5_zeros(1, sizeof *s);
    s->text = o5_space(0, text->n + 1);
    s->n = text->n;
    memcpy(s->text, text->b, s->n + 1);
    const char *first = sql_skip(s->text);
    SqlTry t = {0};
    int r;
    do r = sq.prepare_v2(d->h, first, -1, &s->p, &s->rest); while (sql_again(c, d, r, &t));
    if (r || !s->p) {
        if (r) sql_fault(c, d); else sql_fail(c, "there is no statement in this SQL");
        sql_drop_stmt(s);
        return 0;
    }
    s->rest = sql_skip(s->rest);
    if (!*s->rest) s->rest = 0;
    s->params = sq.bind_parameter_count(s->p);
    const char *name = s->params ? sq.bind_parameter_name(s->p, 1) : 0;
    s->named = name && *name != '?';
    s->adds = sql_adds(s->p, first);
    return s;
}
// Holds the database and gives the number of a statement in it, which is ready
// for its values; 0 when that fails, and -1 for a text that is no constant of
// the program: only with `trust` may it be one that was put together.
UNUSED static i64 sql_use(O5 *c, i64 h, void *text, i64 rows, i64 trust) {
    O5Str *t = text;
    int made = (u64)t - c->base < c->end - c->base || o5_is_frozen((u64)t);
    if (made && !trust) return -1;
    SqlDb *d = sql_take(c, h);
    if (!d) return 0;
    SqlStmt **at = &d->idle, *s = 0;
    if (!sql_lost(c, d)) {
        while ((s = *at) && (made || s->from != t) && (s->n != t->n || memcmp(s->text, t->b, t->n))) at = &s->next;
        if (s) { *at = s->next; d->idles--; } else s = sql_prepare(c, d, t);
    }
    if (s && rows && (s->rest || !sq.column_count(s->p))) {
        sql_fail(c, s->rest ? "rows can only come from one statement, but this SQL has more" : "this statement gives no rows, `run` is for it");
        sql_drop_stmt(s);
        s = 0;
    }
    if (!s) { sql_drop(c, d); return 0; }
    if (!made) s->from = t;
    s->id = ++d->count;
    s->owner = c;
    s->rows = s->given = s->bad = 0;
    s->which = 0;
    s->copy = rows ? SQL_COPY : 0;
    if (c->task) o5_hold(&d->lock);
    s->next = d->used;
    d->used = s;
    if (c->task) o5_let_go(&d->lock);
    return s->id;
}
// The database, if the running task still holds it.
INL SqlDb *sql_held(O5 *c, i64 h) {
    SqlDb *d = sql_db(h);
    return LIKELY(d->holder == c && sql_alive(d, h) && d->deep) ? d : 0;
}
// One of its statements that is in use.
INL SqlStmt *sql_at(O5 *c, i64 h, i64 id) {
    SqlDb *d = sql_held(c, h);
    SqlStmt *s = d ? d->used : 0;
    while (s && s->id != id) s = s->next;
    return s;
}
// It is not needed any more, but may be again.
static void sql_done(O5 *c, SqlDb *d, SqlStmt *s) {
    sq.reset(s->p);
    if (s->params) sq.clear_bindings(s->p);
    sql_cut(c, d, s);
    s->next = d->idle;
    d->idle = s;
    if (++d->idles <= SQL_KEEP) return;
    SqlStmt **last = &d->idle;
    while ((*last)->next) last = &(*last)->next;
    sql_drop_stmt(*last);
    *last = 0;
    d->idles--;
}

// ---- Values for a statement ----

// Where the value called `name` goes, the `i`th from 1 on: 0 for nowhere.
UNUSED static i64 sql_slot(O5 *c, i64 h, i64 id, void *name, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    if (!s || !s->named) return i;
    for (int k = 1; k <= s->params; k++) {
        const char *n = sq.bind_parameter_name(s->p, k);
        if (n && !strcmp(n + 1, TXT(name))) return k;
    }
    return 0;
}
static void sql_got(O5 *c, SqlDb *d, SqlStmt *s, i64 i, int r) {
    s->given++;
    if (i <= 64) s->which |= 1ull << (i - 1);
    // Too many of them are counted, and told about later.
    if (UNLIKELY(r) && i <= s->params && !s->bad) { s->bad = 1; sql_fault(c, d); }
}
#define SQL_PUT(call) \
    SqlStmt *s = sql_at(c, h, id); \
    if (s && i) sql_got(c, sql_db(h), s, i, call);
UNUSED static void sql_put_nul(O5 *c, i64 h, i64 id, i64 i) { SQL_PUT(sq.bind_null(s->p, (int)i)) }
UNUSED static void sql_put_int(O5 *c, i64 h, i64 id, i64 i, i64 v) { SQL_PUT(sq.bind_int64(s->p, (int)i, v)) }
UNUSED static void sql_put_num(O5 *c, i64 h, i64 id, i64 i, double v) {
    SQL_PUT(sq.bind_double(s->p, (int)i, v))
    // SQLite would make NULL of it.
    if (UNLIKELY(v != v) && s && i && !s->bad) { s->bad = 1; sql_fail(c, "a database has no NaN; `nul` is for a number that is missing"); }
}
// Longer ones than SQLite can count are longer than it takes, too.
#define SQL_SIZE(n) ((n) > INT32_MAX ? INT32_MAX : (int)(n))
UNUSED static void sql_put_text(O5 *c, i64 h, i64 id, i64 i, void *v) { O5Str *t = v; SQL_PUT(sq.bind_text(s->p, (int)i, t->b, SQL_SIZE(t->n), s->copy)) }
UNUSED static void sql_put_bytes(O5 *c, i64 h, i64 id, i64 i, void *v) { O5List *l = v; SQL_PUT(sq.bind_blob(s->p, (int)i, l->n ? l->d : "", SQL_SIZE(l->n), s->copy)) }
// Whether it got what it takes.
static int sql_filled(O5 *c, SqlStmt *s) {
    if (s->bad) return 0;
    if (LIKELY(s->given == s->params)) return 1;
    for (int k = 1; s->named && k <= s->params && k <= 64; k++)
        if (!(s->which >> (k - 1) & 1)) return sql_fail(c, "the SQL has `%s`, but there is no such value", sq.bind_parameter_name(s->p, k));
    return sql_fail(c, "the SQL takes %d value%s, but gets %d", s->params, s->params == 1 ? "" : "s", s->given);
}

// ---- Running ----

// Runs a statement to its end. How many rows it changed, or -1.
static i64 sql_finish(O5 *c, SqlDb *d, void *p, int adds) {
    int r, before = sq.total_changes(d->h);
    SqlTry t = {0};
    do while ((r = sq.step(p)) == SQL_ROW); while (UNLIKELY(r != SQL_DONE) && sql_again(c, d, r, &t));
    if (r != SQL_DONE) { sql_fault(c, d); return -1; }
    // Statements that change no rows leave the numbers of the last one that did.
    if (sq.total_changes(d->h) == before) return 0;
    if (adds) d->added = sq.last_insert_rowid(d->h);
    return sq.changes(d->h);
}
UNUSED static i64 sql_run(O5 *c, i64 h, i64 id) {
    SqlDb *d = sql_db(h);
    SqlStmt *s = sql_at(c, h, id);
    if (!s) { sql_fail(c, "this database is closed"); return -1; }
    d->added = 0;
    i64 n = sql_filled(c, s) ? 0 : -1;
    if (!n && s->rest && s->given) { sql_fail(c, "values can only go to one statement, but this SQL has more"); n = -1; }
    if (!n) n = sql_finish(c, d, s->p, s->adds);
    for (const char *rest = s->rest; n >= 0 && rest && *rest; rest = sql_skip(rest)) {
        const char *text = rest;
        void *p = 0;
        SqlTry t = {0};
        int r;
        do r = sq.prepare_v2(d->h, text, -1, &p, &rest); while (sql_again(c, d, r, &t));
        i64 more = -1;
        if (r) sql_fault(c, d);
        else if (p && sq.bind_parameter_count(p)) sql_fail(c, "values can only go to one statement, but this SQL has more");
        else more = p ? sql_finish(c, d, p, sql_adds(p, text)) : 0;
        sq.finalize(p);
        n = more < 0 ? -1 : n + more;
    }
    sql_done(c, d, s);
    return n;
}
// After `sql_run`: the number of the row that it added, or `old`.
UNUSED static i64 sql_leave(O5 *c, i64 h, i64 old) {
    SqlDb *d = sql_held(c, h);
    if (!d) return old;
    i64 v = d->added ? d->added : old;
    sql_drop(c, d);
    return v;
}

// ---- Rows ----

// Goes to the next row, which can be read until `sql_rest`. 0 when there is none
// any more, and -1 when that fails.
UNUSED static i64 sql_step(O5 *c, i64 h, i64 id) {
    SqlDb *d = sql_take(c, h);
    if (!d) return -1;
    SqlStmt *s = sql_at(c, h, id);
    int r = -1;
    if (!s) sql_fail(c, "these rows are closed");
    else if (s->rows || !sql_lost(c, d)) {
        SqlTry t = {0};
        // Once there were rows, trying again would begin with the first one.
        do r = sq.step(s->p); while (UNLIKELY(r != SQL_ROW && r != SQL_DONE) && !s->rows && sql_again(c, d, r, &t));
        if (LIKELY(r == SQL_ROW)) { s->rows++; return 1; }
        if (r != SQL_DONE) sql_fault(c, d);
    }
    if (s) sql_done(c, d, s);
    sql_drop(c, d);
    return r == SQL_DONE ? 0 : -1;
}
// Lets others have the database until the next row. 0 when a value did not fit;
// then the statement is at its end.
UNUSED static i64 sql_rest(O5 *c, i64 h, i64 id) {
    SqlDb *d = sql_held(c, h);
    SqlStmt *s = sql_at(c, h, id);
    int ok = !s ? sql_fail(c, "these rows are closed") : s->rows ? !s->bad : sql_filled(c, s);
    if (!ok && s) sql_done(c, d, s);
    if (d) sql_drop(c, d);
    return ok;
}
// Whoever needs no more rows says so.
UNUSED static void sql_give_up(O5 *c, i64 h, i64 id) {
    if (!sql_alive(sql_db(h), h)) return;
    SqlDb *d = sql_take(c, h);
    SqlStmt *s = d ? sql_at(c, h, id) : 0;
    if (s) sql_done(c, d, s);
    if (d) sql_drop(c, d);
}

UNUSED static void sql_none(O5 *c) { sql_fail(c, "there is no such row"); }

UNUSED static i64 sql_width(O5 *c, i64 h, i64 id) { SqlStmt *s = sql_at(c, h, id); return s ? sq.column_count(s->p) : 0; }
UNUSED static void *sql_name(O5 *c, i64 h, i64 id, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    const char *n = s ? sq.column_name(s->p, (int)i) : 0;
    return n ? sys_text(c, n) : O5_EMPTY;
}
COLD static int sql_bad(SqlStmt *s) { int first = !s->bad; s->bad = 1; return first; }
// The column for a field: the one with its name, or the `i`th for a tuple. All
// fields of a tuple need one, and `n` is how many there are.
UNUSED static i64 sql_col(O5 *c, i64 h, i64 id, void *name, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    const char *n = TXT(name);
    int found = -1, twice = 0;
    if (!s || (*n >= '0' && *n <= '9')) return i;
    for (int k = 0, all = sq.column_count(s->p); k < all; k++) {
        const char *have = sq.column_name(s->p, k);
        if (!have || strcasecmp(have, n)) continue;
        twice = found >= 0;
        found = k;
        if (twice) break;
    }
    if ((found < 0 || twice) && sql_bad(s)) sql_fail(c, twice ? "more than one column is called `%s`; `AS` gives it another name" : "there is no column for the field `%s`; `AS` gives one this name", n);
    return found;
}
UNUSED static void sql_need(O5 *c, i64 h, i64 id, i64 n) {
    SqlStmt *s = sql_at(c, h, id);
    int have = s ? sq.column_count(s->p) : 0;
    if (UNLIKELY(s && have != n) && sql_bad(s)) sql_fail(c, "a row has %d column%s, but %lld %s wanted", have, have == 1 ? "" : "s", (long long)n, n == 1 ? "is" : "are");
}
COLD static void sql_unfit(O5 *c, SqlStmt *s, i64 i, const char *want) {
    int k = sq.column_type(s->p, (int)i);
    char have[48];
    const char *p = k == SQL_TEXT ? sq.column_text(s->p, (int)i) : 0;
    int size = p ? sq.column_bytes(s->p, (int)i) : 0;
    if (size > 40) for (size = 40; size && (p[size] & 0xC0) == 0x80;) size--;
    if (k == SQL_INT) snprintf(have, sizeof have, "%lld", (long long)sq.column_int64(s->p, (int)i));
    else if (k == SQL_NUM) have[o5_num_text(have, sq.column_double(s->p, (int)i))] = 0;
    else if (p) snprintf(have, sizeof have, "\"%.*s\"", size, p);
    else snprintf(have, sizeof have, k == SQL_BLOB ? "bytes" : "NULL");
    const char *n = sq.column_name(s->p, (int)i);
    if (sql_bad(s)) sql_fail(c, "`%s` in row %lld: expected %s, but found %s", n ? n : "", (long long)s->rows, want, have);
}
UNUSED static void sql_wrong(O5 *c, i64 h, i64 id, i64 i, void *want) { SqlStmt *s = sql_at(c, h, id); if (s) sql_unfit(c, s, i, TXT(want)); }
// 1 int, 2 num, 3 text, 4 bytes, 5 NULL.
UNUSED static i64 sql_kind(O5 *c, i64 h, i64 id, i64 i) { SqlStmt *s = sql_at(c, h, id); return s ? sq.column_type(s->p, (int)i) : SQL_NULL; }
UNUSED static i64 sql_int(O5 *c, i64 h, i64 id, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    if (!s) return 0;
    int k = sq.column_type(s->p, (int)i);
    if (LIKELY(k == SQL_INT)) return sq.column_int64(s->p, (int)i);
    double v = k == SQL_NUM ? sq.column_double(s->p, (int)i) : .5;
    if (v >= -9223372036854775808.0 && v < 9223372036854775808.0 && v == (double)(i64)v) return (i64)v;
    sql_unfit(c, s, i, "a whole number");
    return 0;
}
UNUSED static double sql_num(O5 *c, i64 h, i64 id, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    if (!s) return 0;
    int k = sq.column_type(s->p, (int)i);
    if (LIKELY(k == SQL_NUM)) return sq.column_double(s->p, (int)i);
    if (k == SQL_INT) {
        i64 v = sq.column_int64(s->p, (int)i);
        // From 2^53 on not every whole number is a `num`.
        if ((v >= -(1ll << 53) && v <= 1ll << 53)) return (double)v;
    }
    sql_unfit(c, s, i, "a number");
    return 0;
}
UNUSED static void *sql_text(O5 *c, i64 h, i64 id, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    if (!s) return O5_EMPTY;
    const void *p = sq.column_type(s->p, (int)i) == SQL_TEXT ? sq.column_text(s->p, (int)i) : 0;
    if (!p) { sql_unfit(c, s, i, "a text"); return O5_EMPTY; }
    return o5_str(c, p, sq.column_bytes(s->p, (int)i));
}
UNUSED static void *sql_bytes(O5 *c, i64 h, i64 id, i64 i) {
    SqlStmt *s = sql_at(c, h, id);
    if (s && sq.column_type(s->p, (int)i) != SQL_BLOB) { sql_unfit(c, s, i, "bytes"); s = 0; }
    const void *p = s ? sq.column_blob(s->p, (int)i) : 0;
    i64 n = p ? sq.column_bytes(s->p, (int)i) : 0;
    O5List *l = o5_list(c, T_RAW, 1, n, n);
    if (n) memcpy(l->d, p, n);
    return l;
}
#endif
