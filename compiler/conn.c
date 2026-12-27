// Connections as std.net knows them: a socket, and what the tasks that use it have
// to agree on. A program gets this file only if it has any.
//
// The number of a connection is its socket, and above that how often that place
// has been used. So a copy in another task finds nothing once it is closed,
// instead of a stranger who got the same socket.
#ifndef O5_CON
#define O5_CON

// ---- Connections ----

#ifdef __wasi__
// There is none, see sys.c.
UNUSED static i64 con_new(O5 *c, i64 fd) { (void)c; (void)fd; return -1; }
UNUSED static i64 con_fd(O5 *c, i64 h) { (void)c; (void)h; return -1; }
UNUSED static void con_limit(O5 *c, i64 h, double seconds) { (void)c; (void)h; (void)seconds; }
UNUSED static i64 con_send(O5 *c, i64 h, void *text, i64 last) { (void)h; (void)text; (void)last; return sys_none(c); }
UNUSED static void con_done(O5 *c, i64 h) { (void)c; (void)h; }
UNUSED static void *con_recv(O5 *c, i64 h, i64 most) { (void)h; (void)most; sys_none(c); return 0; }
UNUSED static i64 con_reads(O5 *c, i64 h) { (void)c; (void)h; return 0; }
UNUSED static i64 con_waits(O5 *c, i64 h, i64 plain) { (void)c; (void)h; (void)plain; return 1; }
UNUSED static i64 con_can(O5 *c) { return sys_none(c); }
UNUSED static i64 con_ask(O5 *c, i64 h, void *host, void *trust, double seconds, i64 early) { (void)h; (void)host; (void)trust; (void)seconds; (void)early; return sys_none(c); }
UNUSED static i64 con_answer(O5 *c, i64 h, i64 cert, double seconds, i64 early) { (void)h; (void)cert; (void)seconds; (void)early; return sys_none(c); }
UNUSED static i64 con_cert(O5 *c, void *cert, void *key) { (void)cert; (void)key; return sys_none(c); }
UNUSED static void con_close(O5 *c, i64 h) { (void)c; (void)h; }
#else
#ifndef _WIN32
#include <dlfcn.h>
#endif
#ifndef O5_TSK
// Nobody else is there.
typedef struct { int v; } Lock;
#define tsk_lock(l) ((void)(l))
#define tsk_unlock(l) ((void)(l))
#endif

// One who wants to write. Those behind the first wait until it is done, so that
// what they write does not end up in the middle.
typedef struct Turn { struct Turn *next; void *who; u64 ticket; } Turn;
typedef struct {
    // Held for a call that does not wait, and never longer.
    Lock lock;
    unsigned used;
    int open;
    i64 fd;
    // How long to wait; 0 is for ever.
    double limit;
    Turn *turns;
    // Why nothing more can be written: ENDED, SHUT or TORN.
    int last;
    // How many tasks wait for something to read.
    int reads;
    // Encrypted by this, an `SSL *`, and why that does not go on.
    void *ssl;
    char bad[120];
    // What the socket said to OpenSSL last: an error, or that it is at its end.
    int err, end;
} Con;
// The last text was sent; the other side was told; or a text was given up in the
// middle, after which nobody could tell where the next one starts.
enum { ENDED = 1, SHUT, TORN };
static Con *con_all[1024];

static Con *con_place(i64 fd) {
#ifdef _WIN32
    // They are multiples of 4 there.
    fd >>= 2;
#endif
    if (fd < 0 || fd >= 1024 * 1024) return 0;
    Con **p = &con_all[fd >> 10], *v = __atomic_load_n(p, __ATOMIC_ACQUIRE), *none = 0;
    if (!v) {
        v = o5_zeros(1024, sizeof *v);
        if (!__atomic_compare_exchange_n(p, &none, v, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { free(v); v = none; }
    }
    return &v[fd & 1023];
}
// The connection with a number, locked, or null when it is closed.
static Con *con_find(O5 *c, i64 h) {
    Con *x = h < 0 ? 0 : con_place((uint32_t)h);
    if (x) {
        tsk_lock(&x->lock);
        if (x->open && x->used == h >> 32) return x;
        tsk_unlock(&x->lock);
    }
    snprintf(c->why, sizeof c->why, "the connection is closed");
    return 0;
}
// The number for a socket that is new, or -1 as it is.
UNUSED static i64 con_new(O5 *c, i64 fd) {
    if (fd < 0) return -1;
    Con *x = con_place(fd);
    if (!x) { net_close(c, fd); snprintf(c->why, sizeof c->why, "too many connections"); return -1; }
    tsk_lock(&x->lock);
    x->open = 1;
    x->fd = fd;
    x->limit = 0;
    x->last = 0;
    i64 h = (i64)x->used << 32 | fd;
    tsk_unlock(&x->lock);
    return h;
}
// Its socket, or -1 when it is closed.
UNUSED static i64 con_fd(O5 *c, i64 h) {
    Con *x = con_find(c, h);
    if (x) tsk_unlock(&x->lock);
    return x ? (i64)(uint32_t)h : -1;
}
UNUSED static void con_limit(O5 *c, i64 h, double seconds) {
    Con *x = con_find(c, h);
    if (!x) return;
    x->limit = seconds > 0 ? seconds : 0;
    tsk_unlock(&x->lock);
}

// ---- Doing what needs no waiting ----

enum { CON_SEND, CON_RECV, CON_PEEK, CON_DONE, CON_GREET };
// What it gives other than a number of bytes. After the last two it has to be
// tried again as soon as the socket can be read from or written to.
enum { CON_BAD = -1, CON_READ = -2, CON_WRITE = -3 };

static i64 tls_try(O5 *c, Con *x, int what, void *p, i64 n);
static i64 con_try(O5 *c, i64 h, int what, void *p, i64 n) {
    Con *x = con_find(c, h);
    if (!x) return CON_BAD;
    // Others may want the lock.
    if (n > 1 << 18) n = 1 << 18;
    i64 r;
    if (x->ssl) r = tls_try(c, x, what, p, n);
    else {
        if (what == CON_SEND) r = send((Sock)x->fd, p, (int)n, MSG_NOSIGNAL);
        else if (what == CON_DONE) { shutdown((Sock)x->fd, 1); r = 0; }
        else r = recv((Sock)x->fd, p, (int)n, what == CON_PEEK ? MSG_PEEK : 0);
        if (r < 0) r = !NET_LATER ? (NET_FAULT(), CON_BAD) : what == CON_SEND ? CON_WRITE : CON_READ;
    }
    tsk_unlock(&x->lock);
    return r;
}
// Waits for what `con_try` asked for. 0 when that takes too long, -1 when the task
// has to stop, as `net_wait`.
static int con_wait(O5 *c, i64 h, i64 what, double seconds) {
    i64 fd = (uint32_t)h;
    int r = net_wait(c, &fd, 1, what == CON_WRITE, seconds);
    if (!r) NET_LATE();
    return r;
}
// The end of a task that was stopped while it waited.
static void con_stop(O5 *c) {
#ifdef O5_TSK
    tsk_check(c, c->task);
#else
    (void)c;
#endif
}
static double con_most(O5 *c, i64 h) {
    Con *x = con_find(c, h);
    double s = x && x->limit > 0 ? x->limit : -1;
    if (x) tsk_unlock(&x->lock);
    return s;
}

// ---- Writing ----

static void con_pass(Con *x, Turn *t) {
    tsk_lock(&x->lock);
    Turn **p = &x->turns;
    while (*p != t) p = &(*p)->next;
    Turn next = p == &x->turns && t->next ? *t->next : (Turn){0};
    *p = t->next;
    tsk_unlock(&x->lock);
#ifdef O5_TSK
    // Without a ticket it does not sleep yet, and looks once more before it does.
    if (next.ticket) tsk_wake(next.who, next.ticket);
#else
    (void)next;
#endif
}
// Waits until all others have written what they wanted to. Null when the
// connection is closed.
static Con *con_turn(O5 *c, i64 h, Turn *t) {
    Con *x = con_find(c, h);
    if (!x) return 0;
    *t = (Turn){.who = c->task};
    Turn **p = &x->turns;
    while (*p) p = &(*p)->next;
    *p = t;
    int mine = x->turns == t;
    tsk_unlock(&x->lock);
#ifdef O5_TSK
    for (Thing *me = c->task; !mine;) {
        u64 ticket = tsk_prepare(me, 0);
        tsk_lock(&x->lock);
        t->ticket = ticket;
        mine = x->turns == t;
        tsk_unlock(&x->lock);
        if (mine || GET(&me->stop)) tsk_go_on(me, ticket); else tsk_park(me);
        if (GET(&me->stop)) { con_pass(x, t); tsk_check(c, me); }
    }
#endif
    return x;
}
// Writes all of it, or tells the other side that this was all.
static i64 con_put(O5 *c, i64 h, int what, u8 *p, i64 n, int last) {
    Turn t;
    Con *x = con_turn(c, h, &t);
    if (!x) return 0;
    i64 at = 0, r = 1;
    double most = con_most(c, h);
    if (x->last && !(what == CON_DONE && x->last == ENDED)) {
        snprintf(c->why, sizeof c->why, x->last == TORN ? "a text before this one was cut off" : "nothing can be written after the end");
        n = r = 0;
    }
    while (r > 0 && at < n) {
        r = con_try(c, h, what, p + at, n - at);
        if (r >= 0) { at += what == CON_DONE ? n : r; r = 1; }
        else if (r != CON_BAD) r = con_wait(c, h, r, most);
        else r = 0;
    }
    // Encryption may have sent a part of what it did not count yet.
    int now = r > 0 ? last : n && (at || x->ssl) ? TORN : 0;
    // Someone may have closed it, and another connection has its place by now.
    if (now && con_find(c, h)) { x->last = now; tsk_unlock(&x->lock); }
    con_pass(x, &t);
    if (r < 0) con_stop(c);
    return r > 0;
}
// With `last`, nothing can be written after it.
UNUSED static i64 con_send(O5 *c, i64 h, void *text, i64 last) {
    O5Str *s = text;
    return con_put(c, h, CON_SEND, s->b, s->n, last ? ENDED : 0);
}
UNUSED static void con_done(O5 *c, i64 h) { con_put(c, h, CON_DONE, 0, 1, SHUT); }

// ---- Reading ----

// What has arrived, at most `most` bytes; empty when the other side is done,
// null after a failure.
UNUSED static void *con_recv(O5 *c, i64 h, i64 most) {
    O5Buf b = o5_fbegin(c);
    u64 room = most < 1 || most > 65536 ? 65536 : most;
    i64 r;
    while ((r = con_try(c, h, CON_RECV, o5_room(c, &b, room), room)) < 0) {
        Con *x = r == CON_BAD ? 0 : con_place((uint32_t)h);
        if (!x) return 0;
        __atomic_add_fetch(&x->reads, 1, __ATOMIC_SEQ_CST);
        int ok = con_wait(c, h, r, con_most(c, h));
        __atomic_add_fetch(&x->reads, -1, __ATOMIC_SEQ_CST);
        if (ok < 0) con_stop(c);
        if (!ok) return 0;
    }
    b.n += r;
    return o5_fend(c, &b);
}
// Whether another task waits for something to read.
UNUSED static i64 con_reads(O5 *c, i64 h) {
    Con *x = con_find(c, h);
    if (x) tsk_unlock(&x->lock);
    return x && __atomic_load_n(&x->reads, __ATOMIC_SEQ_CST) > 0;
}
// Whether there is something to read or it has ended. Without encryption the
// socket tells that, and this gives `plain`.
UNUSED static i64 con_waits(O5 *c, i64 h, i64 plain) {
    u8 b;
    Con *x = con_find(c, h);
    if (!x) return 1;
    int ssl = x->ssl != 0;
    tsk_unlock(&x->lock);
    return ssl ? con_try(c, h, CON_PEEK, &b, 1) >= CON_BAD : plain;
}

// ---- Encryption ----

// The part of OpenSSL that is needed here. It is opened when a program asks for
// it the first time, and nothing else depends on it. All of this is the same in
// 1.1.1 and everything newer.
#define TLS_FUNS(X) \
    X(int, OPENSSL_init_ssl, (uint64_t, const void *)) \
    X(unsigned long, ERR_get_error, (void)) \
    X(void, ERR_clear_error, (void)) \
    X(const char *, ERR_reason_error_string, (unsigned long)) \
    X(const char *, X509_verify_cert_error_string, (long)) \
    X(void *, TLS_client_method, (void)) \
    X(void *, TLS_server_method, (void)) \
    X(void *, SSL_CTX_new, (void *)) \
    X(void, SSL_CTX_free, (void *)) \
    X(long, SSL_CTX_ctrl, (void *, int, long, void *)) \
    X(uint64_t, SSL_CTX_set_options, (void *, uint64_t)) \
    X(int, SSL_CTX_set_num_tickets, (void *, size_t)) \
    X(void, SSL_CTX_set_verify, (void *, int, void *)) \
    X(void, SSL_CTX_set_default_passwd_cb, (void *, void *)) \
    X(int, SSL_CTX_set_default_verify_paths, (void *)) \
    X(int, SSL_CTX_load_verify_locations, (void *, const char *, const char *)) \
    X(int, SSL_CTX_use_certificate_chain_file, (void *, const char *)) \
    X(int, SSL_CTX_use_PrivateKey_file, (void *, const char *, int)) \
    X(int, SSL_CTX_check_private_key, (const void *)) \
    X(void *, SSL_CTX_get0_param, (void *)) \
    X(void *, SSL_get0_param, (void *)) \
    X(int, X509_VERIFY_PARAM_set_flags, (void *, unsigned long)) \
    X(int, X509_VERIFY_PARAM_set1_ip_asc, (void *, const char *)) \
    X(void *, SSL_new, (void *)) \
    X(void, SSL_free, (void *)) \
    X(long, SSL_ctrl, (void *, int, long, void *)) \
    X(int, SSL_set1_host, (void *, const char *)) \
    X(void, SSL_set_hostflags, (void *, unsigned)) \
    X(void, SSL_set_connect_state, (void *)) \
    X(void, SSL_set_accept_state, (void *)) \
    X(int, SSL_do_handshake, (void *)) \
    X(int, SSL_read, (void *, void *, int)) \
    X(int, SSL_peek, (void *, void *, int)) \
    X(int, SSL_write, (void *, const void *, int)) \
    X(int, SSL_shutdown, (void *)) \
    X(int, SSL_get_error, (const void *, int)) \
    X(long, SSL_get_verify_result, (const void *)) \
    X(void, SSL_set_bio, (void *, void *, void *)) \
    X(void *, BIO_meth_new, (int, const char *)) \
    X(int, BIO_meth_set_write, (void *, int (*)(void *, const char *, int))) \
    X(int, BIO_meth_set_read, (void *, int (*)(void *, char *, int))) \
    X(int, BIO_meth_set_ctrl, (void *, long (*)(void *, int, long, void *))) \
    X(void *, BIO_new, (void *)) \
    X(void, BIO_set_init, (void *, int)) \
    X(void, BIO_set_data, (void *, void *)) \
    X(void *, BIO_get_data, (void *)) \
    X(void, BIO_set_flags, (void *, int)) \
    X(void, BIO_clear_flags, (void *, int))
static struct {
    int busy;
    // 1 when all of it is there, -1 when it is not.
    int state;
#define X(type, name, args) type (*name) args;
    TLS_FUNS(X)
#undef X
    // How OpenSSL gets to a socket.
    void *way;
    // For asking with the certificates that the system trusts.
    void *ask;
    // Those that servers here show, by number.
    void *certs[256];
    int cert_n;
} tls;

#ifndef _WIN32
// OpenSSL would write to sockets in a way that ends the program when the other
// side is gone.
static int tls_out(void *b, const char *p, int n) {
    Con *x = tls.BIO_get_data(b);
    int r = (int)send((Sock)x->fd, p, n, MSG_NOSIGNAL);
    tls.BIO_clear_flags(b, 15);
    if (r < 0 && NET_LATER) tls.BIO_set_flags(b, 8 | 2);
    else if (r < 0) x->err = errno;
    return r;
}
static int tls_in(void *b, char *p, int n) {
    Con *x = tls.BIO_get_data(b);
    int r = (int)recv((Sock)x->fd, p, n, 0);
    tls.BIO_clear_flags(b, 15);
    if (r < 0 && NET_LATER) tls.BIO_set_flags(b, 8 | 1);
    else if (r < 0) x->err = errno;
    else if (!r) x->end = 1;
    return r;
}
// Only "flush" matters, which has nothing to do.
static long tls_ctl(void *b, int what, long n, void *p) { (void)b; (void)n; (void)p; return what == 11; }
// Nobody is there to type the password of a key.
static int tls_no_password(char *to, int size, int w, void *x) { (void)to; (void)size; (void)w; (void)x; return -1; }

static void *tls_library(void) {
    static const char *const names[] = {
#ifdef __APPLE__
        // A name without a version ends the program there.
        "/opt/homebrew/opt/openssl@3/lib/libssl.3.dylib", "/usr/local/opt/openssl@3/lib/libssl.3.dylib", "/opt/local/libexec/openssl3/lib/libssl.3.dylib",
        "/opt/local/lib/libssl.3.dylib", "libssl.3.dylib", "/opt/homebrew/opt/openssl@1.1/lib/libssl.1.1.dylib", "/usr/local/opt/openssl@1.1/lib/libssl.1.1.dylib",
#else
        "libssl.so.3", "libssl.so.1.1",
#endif
    };
    for (u64 i = 0; i < sizeof names / sizeof *names; i++) {
        void *lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
        if (lib) return lib;
    }
    return 0;
}
#endif
static int tls_open(O5 *c) {
    if (__atomic_load_n(&tls.state, __ATOMIC_ACQUIRE) > 0) return 1;
#ifdef _WIN32
    snprintf(c->why, sizeof c->why, "encrypted connections are not there on Windows yet");
    return 0;
#else
    o5_hold(&tls.busy);
    if (!tls.state) {
        void *lib = tls_library();
        int ok = lib != 0;
        // What libssl itself needs is found through it too.
#define X(type, name, args) if (ok && !(*(void **)&tls.name = dlsym(lib, #name))) ok = 0;
        TLS_FUNS(X)
#undef X
        // It must not clean up at the end of the program, when other threads may
        // still be at work.
        ok = ok && tls.OPENSSL_init_ssl(0x80000, 0);
        if (ok && (tls.way = tls.BIO_meth_new(0x400 | 100, "o5s"))) {
            tls.BIO_meth_set_write(tls.way, tls_out);
            tls.BIO_meth_set_read(tls.way, tls_in);
            tls.BIO_meth_set_ctrl(tls.way, tls_ctl);
        } else ok = 0;
        __atomic_store_n(&tls.state, ok ? 1 : -1, __ATOMIC_RELEASE);
    }
    o5_let_go(&tls.busy);
    if (tls.state > 0) return 1;
    snprintf(c->why, sizeof c->why, "encryption needs OpenSSL, 1.1.1 or newer, which is not there");
    return 0;
#endif
}
UNUSED static i64 con_can(O5 *c) { return tls_open(c); }

// The first reason that OpenSSL gives.
static const char *tls_reason(void) {
    unsigned long e = tls.ERR_get_error();
    // With this bit it is an error of the system.
    const char *s = e >> 31 & 1 ? strerror(e & 0x7FFFFFFF) : e ? tls.ERR_reason_error_string(e) : 0;
    tls.ERR_clear_error();
    return s ? s : "OpenSSL gives no reason";
}
static i64 tls_try(O5 *c, Con *x, int what, void *p, i64 n) {
    int r, e;
    if (*x->bad) { snprintf(c->why, sizeof c->why, "%s", x->bad); return CON_BAD; }
    tls.ERR_clear_error();
    x->err = x->end = 0;
    switch (what) {
    case CON_SEND: r = tls.SSL_write(x->ssl, p, (int)n); break;
    case CON_RECV: r = tls.SSL_read(x->ssl, p, (int)n); break;
    case CON_PEEK: r = tls.SSL_peek(x->ssl, p, (int)n); break;
    case CON_GREET: r = tls.SSL_do_handshake(x->ssl); break;
    default:
        r = tls.SSL_shutdown(x->ssl);
        // 0 means that the other side has not said so yet.
        if (r >= 0) { shutdown((Sock)x->fd, 1); return 0; }
    }
    if (r > 0) return r;
    e = tls.SSL_get_error(x->ssl, r);
    if (e == 2) return CON_READ;
    if (e == 3) return CON_WRITE;
    // The other side said that this was all.
    if (e == 6 && what != CON_SEND && what != CON_GREET) return 0;
    long trust = what == CON_GREET ? tls.SSL_get_verify_result(x->ssl) : 0;
    if (trust) snprintf(x->bad, sizeof x->bad, "its certificate is not to be trusted: %s", tls.X509_verify_cert_error_string(trust));
    else if (x->err) snprintf(x->bad, sizeof x->bad, "%s", strerror(x->err));
    // Without a word before it, anyone in between can have cut it off.
    else if (x->end || e == 6) snprintf(x->bad, sizeof x->bad, "the connection was cut off");
    else snprintf(x->bad, sizeof x->bad, "%s", tls_reason());
    tls.ERR_clear_error();
    snprintf(c->why, sizeof c->why, "%s", x->bad);
    return CON_BAD;
}

// What both sides have in common: at least TLS 1.2, unless the system wants more,
// and nothing that starts all over in the middle of a connection.
static void *tls_side(O5 *c, void *method) {
    void *t = tls.SSL_CTX_new(method);
    if (!t) { snprintf(c->why, sizeof c->why, "%s", tls_reason()); return 0; }
    // 130 and 123: the oldest version. 33: a write may do a part of it, from
    // another place the next time, and what is idle keeps no buffers. 41: reads
    // as much as there is.
    if (tls.SSL_CTX_ctrl(t, 130, 0, 0) < 0x303) tls.SSL_CTX_ctrl(t, 123, 0x303, 0);
    tls.SSL_CTX_ctrl(t, 33, 1 | 2 | 16, 0);
    tls.SSL_CTX_ctrl(t, 41, 1, 0);
    // No renegotiation, and no tickets for coming back or memory of visitors: one
    // who leaves without having read a ticket takes back what it has just sent.
    tls.SSL_CTX_set_options(t, 1ull << 30 | 1ull << 14);
    tls.SSL_CTX_set_num_tickets(t, 0);
    tls.SSL_CTX_ctrl(t, 44, 0, 0);
    return t;
}
// For asking; `trust` is a file with certificates, or "" for those of the system.
static void *tls_ask(O5 *c, const char *trust) {
    void *t = tls_side(c, tls.TLS_client_method());
    if (!t) return 0;
    tls.SSL_CTX_set_verify(t, 1, 0);
    // What is in there is trusted by itself, and not only what somebody signed for
    // himself. `curl` does the same.
    tls.X509_VERIFY_PARAM_set_flags(tls.SSL_CTX_get0_param(t), 0x80000);
    // Where the system has them may come from the environment.
    o5_hold(&o5_in_env);
    int ok = *trust ? tls.SSL_CTX_load_verify_locations(t, trust, 0) : tls.SSL_CTX_set_default_verify_paths(t);
    o5_let_go(&o5_in_env);
    if (ok) return t;
    snprintf(c->why, sizeof c->why, "`%s` has no certificates: %s", trust, tls_reason());
    tls.SSL_CTX_free(t);
    return 0;
}
// Encrypts a connection by `s`, which belongs to it from here on, and waits until
// both sides agree. Without a host this is the one that was called.
static i64 tls_begin(O5 *c, i64 h, void *s, const char *host, double seconds) {
    void *b = s ? tls.BIO_new(tls.way) : 0;
    Con *x = s && b ? con_find(c, h) : 0;
    if (!x || x->ssl) {
        if (x) { tsk_unlock(&x->lock); snprintf(c->why, sizeof c->why, "the connection is encrypted already"); }
        if (s) tls.SSL_free(s);
        return 0;
    }
    if (host) {
        struct in6_addr a;
        tls.SSL_set_hostflags(s, 4);
        int ok = inet_pton(AF_INET, host, &a) == 1 || inet_pton(AF_INET6, host, &a) == 1 ? tls.X509_VERIFY_PARAM_set1_ip_asc(tls.SSL_get0_param(s), host)
            // 55: which of its names the server is called by.
            : tls.SSL_set1_host(s, host) && tls.SSL_ctrl(s, 55, 0, (void *)host);
        if (!ok) {
            tsk_unlock(&x->lock);
            tls.SSL_free(s);
            snprintf(c->why, sizeof c->why, "`%.200s` is no name for a certificate", host);
            return 0;
        }
        tls.SSL_set_connect_state(s);
    } else tls.SSL_set_accept_state(s);
    tls.BIO_set_data(b, x);
    tls.BIO_set_init(b, 1);
    tls.SSL_set_bio(s, b, b);
    x->ssl = s;
    *x->bad = 0;
    tsk_unlock(&x->lock);
    double until = o5_clock(c) + seconds;
    for (i64 r; (r = con_try(c, h, CON_GREET, 0, 0)) != 1;) {
        double left = until - o5_clock(c);
        if (r != CON_BAD) r = con_wait(c, h, r, seconds > 0 ? left > 0 ? left : 0 : -1); else return 0;
        if (r < 0) con_stop(c);
        if (!r) return 0;
    }
    return 1;
}
// What arrived before the encryption could be from anyone.
static int tls_early(O5 *c, i64 early) {
    if (early) snprintf(c->why, sizeof c->why, "the other side did not wait for the encryption");
    return early != 0;
}
// The side that calls: the other one has to prove that it is `host`. `early`:
// something is there already.
UNUSED static i64 con_ask(O5 *c, i64 h, void *host, void *trust, double seconds, i64 early) {
    char name[256];
    i64 n = ((O5Str *)host)->n;
    // The dot at the end of a full name is not in certificates.
    if (n && ((O5Str *)host)->b[n - 1] == '.') n--;
    if (n < 1 || n >= (i64)sizeof name || memchr(((O5Str *)host)->b, 0, n)) { snprintf(c->why, sizeof c->why, "the other side needs a name to prove"); return 0; }
    memcpy(name, ((O5Str *)host)->b, n);
    name[n] = 0;
    if (tls_early(c, early) || !tls_open(c)) return 0;
    void *side = 0;
    int own = ((O5Str *)trust)->n > 0;
    if (own) side = tls_ask(c, TXT(trust));
    else {
        // Reading those of the system takes some time, so that happens once.
        o5_hold(&tls.busy);
        if (!tls.ask) tls.ask = tls_ask(c, "");
        side = tls.ask;
        o5_let_go(&tls.busy);
    }
    if (!side) return 0;
    void *s = tls.SSL_new(side);
    // It has a share in that.
    if (own) tls.SSL_CTX_free(side);
    return tls_begin(c, h, s, name, seconds);
}
// The side that was called shows a certificate from `con_cert`.
UNUSED static i64 con_answer(O5 *c, i64 h, i64 cert, double seconds, i64 early) {
    if (tls_early(c, early) || !tls_open(c)) return 0;
    o5_hold(&tls.busy);
    void *side = cert > 0 && cert <= tls.cert_n ? tls.certs[cert - 1] : 0;
    o5_let_go(&tls.busy);
    if (!side) { snprintf(c->why, sizeof c->why, "there is no such certificate"); return 0; }
    return tls_begin(c, h, tls.SSL_new(side), 0, seconds);
}
// Reads a certificate, with those between it and one that everybody knows, and its
// key. Gives a number, or 0.
UNUSED static i64 con_cert(O5 *c, void *cert, void *key) {
    if (!tls_open(c)) return 0;
#ifndef _WIN32
    void *t = tls_side(c, tls.TLS_server_method());
    if (!t) return 0;
    tls.SSL_CTX_set_default_passwd_cb(t, (void *)tls_no_password);
    i64 n = 0;
    if (tls.SSL_CTX_use_certificate_chain_file(t, TXT(cert)) != 1) snprintf(c->why, sizeof c->why, "`%.120s` has no certificate: %s", TXT(cert), tls_reason());
    else if (tls.SSL_CTX_use_PrivateKey_file(t, TXT(key), 1) != 1 || tls.SSL_CTX_check_private_key(t) != 1) snprintf(c->why, sizeof c->why, "`%.120s` has no key for it: %s", TXT(key), tls_reason());
    else {
        o5_hold(&tls.busy);
        if (tls.cert_n < 256) { tls.certs[tls.cert_n] = t; n = ++tls.cert_n; } else snprintf(c->why, sizeof c->why, "too many certificates");
        o5_let_go(&tls.busy);
    }
    if (!n) tls.SSL_CTX_free(t);
    return n;
#else
    return 0;
#endif
}

UNUSED static void con_close(O5 *c, i64 h) {
    Con *x = con_find(c, h);
    if (!x) return;
    if (x->ssl) {
        if (!*x->bad && !x->last) { tls.ERR_clear_error(); tls.SSL_shutdown(x->ssl); }
        tls.ERR_clear_error();
        tls.SSL_free(x->ssl);
        x->ssl = 0;
        // What is left unread takes back what was sent last. With encryption that
        // may be there without anyone knowing.
        char junk[4096];
        for (int i = 0; i < 16 && recv((Sock)x->fd, junk, sizeof junk, 0) > 0; i++);
    }
    x->open = 0;
    // The numbers stay positive.
    x->used = (x->used + 1) & 0x7FFFFFFF;
    tsk_unlock(&x->lock);
    net_close(c, (uint32_t)h);
}
#endif
#endif
