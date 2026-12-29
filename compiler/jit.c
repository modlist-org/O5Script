// The C side of jit.o5s: loads an image and gives generated code access to the
// runtime. Every function in the table takes the context and plain 64-bit
// words, numbers as their bits.
#if defined __x86_64__ && (defined _WIN32 || defined __linux__)
#define JIT_OK 1
#endif
#ifndef _WIN32
#include <pthread.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#endif

// `c` comes first: generated code only knows its fields.
typedef struct {
    O5 c;
    // The text being put together, and where its last padded part starts.
    O5Buf f;
    u64 part;
    // Where generated code called the runtime last.
    u64 pc;
    u64 code_from, code_to;
    u64 *trace;
    i64 trace_n;
    void (*leave)(O5 *);
    // The region for code and data, and the image in it that runs now.
    u8 *mem, *code;
    u64 mem_size, used;
    O5Type *types;
    char **files;
    uint32_t *lines;
    i64 file_n;
    // What a program around this one provides.
    u64 (*host)(O5 *, i64, u64 *);
    void *owner;
    // The way to a failure in another task, which the next one here goes on from.
    u64 *before;
    i64 before_n;
} Jit;
// Globals of a program with tasks are behind its context, from here on.
#define J_GLOBALS 1024
_Static_assert(sizeof(Jit) <= J_GLOBALS, "jit.o5s counts on this");

#define P(x) ((void *)(x))
#define N(x) o5_unbits(x)
#define F(c) (&((Jit *)(c))->f)

// Kinds of elements: 0 eight bytes, 1 a reference, then u8, u16, u32, i8, i16, i32
// and f32. In a message 0 is an i64 and 9 a u64.
static const u8 j_sizes[] = {8, 8, 1, 2, 4, 1, 2, 4, 4};
#define ETYPE(k) ((k) == 1 ? T_REFS : T_RAW)
#define ESIZE(k) j_sizes[k]

#define J_KINDS(X) case 2: X(b); break; case 3: X(u16); break; case 4: X(u32); break; case 5: X(i8); break; case 6: X(i16); break; case 7: X(i32); break; default: X(i);
static void j_push(O5 *c, void *l, u64 v, u64 k) {
#define J_ONE(x) o5_push##x(c, l, v)
    switch (k) { case 1: o5_pushr(c, l, P(v)); break; case 8: o5_pushf(c, l, o5_unfbits(v)); break; J_KINDS(J_ONE) }
#undef J_ONE
}
static u64 j_pop(O5 *c, uint32_t pos, void *l, u64 k) {
    u64 v;
#define J_ONE(x) v = o5_pop##x(c, pos, l)
    switch (k) { case 8: v = o5_fbits(o5_popf(c, pos, l)); break; J_KINDS(J_ONE) }
#undef J_ONE
    return v;
}
static void j_resize(O5 *c, uint32_t pos, void *l, u64 k, i64 n, u64 v) {
#define J_ONE(x) o5_resize##x(c, pos, l, n, v)
    switch (k) { case 1: o5_resizer(c, pos, l, n, P(v)); break; case 8: o5_resizef(c, pos, l, n, o5_unfbits(v)); break; J_KINDS(J_ONE) }
#undef J_ONE
}
// A list, or an array, which has its length above the kind of its elements.
static O5List *j_any(O5List *l, u64 p, u64 n_k) {
    if (n_k < 16) return P(p);
    *l = (O5List){P(p), n_k >> 4, n_k >> 4};
    return l;
}
static void j_fill(O5 *c, uint32_t pos, u64 *a) {
    O5List own, *l = j_any(&own, a[0], a[1]);
#define J_ONE(x) o5_fill##x(c, pos, l, a[2], a[3], a[4])
    switch (a[1] & 15) { case 1: o5_fillr(c, pos, l, a[2], a[3], P(a[4])); break; case 8: o5_fillf(c, pos, l, a[2], a[3], o5_unfbits(a[4])); break; J_KINDS(J_ONE) }
#undef J_ONE
}
static void j_over(O5 *c, uint32_t pos, u64 *a) {
    O5List to, from;
    u64 k = a[1] & 15;
    o5_over(c, pos, j_any(&to, a[0], a[1]), a[2], j_any(&from, a[3], a[4]), a[5], a[6], ETYPE(k), ESIZE(k));
}
COLD static void j_unfit(O5 *c, uint32_t pos, i64 v, u64 k) {
    static const char *const names[] = {"an i64", "", "a u8", "a u16", "a u32", "an i8", "an i16", "an i32", "", "a u64", "a siz", "a size_t"};
    if (k & 16) o5_unfitu(c, pos, v, names[k & 15]); else o5_unfit(c, pos, v, names[k]);
}
static void j_append(O5 *c, void *l, void *from, u64 k) {
    O5List *s = from;
    o5_append(c, l, ETYPE(k), ESIZE(k), s->d, s->n);
}
static void *j_array_slice(O5 *c, uint32_t pos, void *p, u64 n_k, i64 a, i64 b) {
    O5List l = {p, n_k >> 4, n_k >> 4};
    return o5_list_slice(c, pos, &l, ETYPE(n_k & 15), ESIZE(n_k & 15), a, b);
}

// An enum: how many variants, its name, then each value and its text.
static void j_enum_text(O5 *c, i64 *t, i64 v) {
    for (i64 i = 0; i < t[0]; i++) if (t[2 + i * 2] == v) { o5_fs(c, F(c), P(t[3 + i * 2])); return; }
}
static i64 j_enum(O5 *c, uint32_t pos, i64 *t, i64 v) {
    for (i64 i = 0; i < t[0]; i++) if (t[2 + i * 2] == v) return v;
    o5_trapf(c, pos, "no `%s` has the value %lld", (char *)((O5Str *)t[1])->b, (long long)v);
}
// A value that was typed into the REPL, and its type.
static void j_echo(O5 *c, void *text, void *type) {
    static int color = -1;
    if (color < 0) color = isatty(1) && !getenv("NO_COLOR");
    const char *t = (char *)((O5Str *)type)->b;
    o5_flush(c);
    if (color) o5_say(stdout, "\x1b[38;5;114m%s\x1b[0m  \x1b[38;5;244m%s\x1b[0m\n", (char *)((O5Str *)text)->b, t);
    else o5_say(stdout, "%s  %s\n", (char *)((O5Str *)text)->b, t);
    fflush(stdout);
}
static void j_slow(O5 *c, u64 x, u64 what, u64 pc) {
    ((Jit *)c)->pc = pc;
    if (what) o5_more(c, x); else o5_note(c, (void **)x);
}
COLD static void j_deep(O5 *c, uint32_t pos) { o5_trapf(c, pos, "stack overflow (too much recursion)"); }
COLD static void j_fuel(O5 *c, uint32_t pos) { o5_trapf(c, pos, "the program ran for too long"); }

#define J_FUNS(X) \
    X(j_slow, (j_slow(c, x, y, z), 0)) \
    X(j_deep, (j_deep(c, x), 0)) \
    X(j_fuel, (j_fuel(c, x), 0)) \
    X(o5_oob, (o5_oob(c, x, y, z), 0)) \
    X(o5_ovf, (o5_ovf(c, x), 0)) \
    X(o5_div0, (o5_div0(c, x), 0)) \
    X(o5_null, (o5_null(c, x), 0)) \
    X(o5_badint, (o5_badint(c, x, N(y)), 0)) \
    X(j_unfit, (j_unfit(c, x, y, z), 0)) \
    X(j_n2u, o5_n2u(c, x, N(y))) \
    X(o5_panic, (o5_panic(c, x, P(y)), 0)) \
    X(j_mem_begin, (o5_mem_begin(c), 0)) \
    X(o5_mem_end, (o5_mem_end(c, P(x), y), 0)) \
    X(o5_copy, o5_copy(c, P(x))) \
    X(o5_steps, o5_steps(c, x, y, z, v, w)) \
    X(j_fmod, o5_bits(fmod(N(x), N(y)))) \
    X(j_fmodf, o5_fbits(fmodf(o5_unfbits(x), o5_unfbits(y)))) \
    X(o5_str_eq, o5_str_eq(P(x), P(y))) \
    X(o5_str_cmp, o5_str_cmp(P(x), P(y))) \
    X(o5_str_slice, o5_str_slice(c, x, P(y), z, v)) \
    X(o5_cat, o5_cat(c, P(x), P(y))) \
    X(j_fbegin, (*F(c) = o5_fbegin(c), 0)) \
    X(j_fmark, ((Jit *)c)->part = F(c)->n) \
    X(j_fs, (o5_fs(c, F(c), P(x)), 0)) \
    X(j_fi, (o5_fi(c, F(c), x), 0)) \
    X(j_fn, (o5_fn(c, F(c), N(x)), 0)) \
    X(j_fu, (o5_fu(c, F(c), x), 0)) \
    X(j_ff, (o5_ff(c, F(c), o5_unfbits(x)), 0)) \
    X(j_fb, (o5_ftext(c, F(c), x ? "tru" : "fls", 3), 0)) \
    X(j_fe, (j_enum_text(c, P(x), y), 0)) \
    X(j_fixed, (o5_fixed(c, F(c), N(x), y), 0)) \
    X(j_fixed_int, (o5_fixed(c, F(c), (double)(i64)x, y), 0)) \
    X(j_fixed_u, (o5_fixed(c, F(c), (double)x, y), 0)) \
    X(j_fixed_f, (o5_fixed(c, F(c), o5_unfbits(x), y), 0)) \
    X(j_hex, (o5_base2(c, F(c), x, y), 0)) \
    X(j_pad, (o5_pad(c, F(c), ((Jit *)c)->part, x, y, z), 0)) \
    X(j_fend, o5_fend(c, F(c))) \
    X(j_list, o5_list(c, ETYPE(x), ESIZE(x), y, y)) \
    X(j_array, o5_array(c, ETYPE(x), y * ESIZE(x))) \
    X(j_slice, o5_list_slice(c, x, P(y), ETYPE(z), ESIZE(z), v, w)) \
    X(j_array_slice, j_array_slice(c, x, P(y), z, v, w)) \
    X(j_push, (j_push(c, P(x), y, z), 0)) \
    X(j_pop, j_pop(c, x, P(y), z)) \
    X(j_resize, (j_resize(c, x, P(y), z, v, w), 0)) \
    X(j_fill, (j_fill(c, x, (u64 *)y), 0)) \
    X(j_over, (j_over(c, x, (u64 *)y), 0)) \
    X(j_append, (j_append(c, P(x), P(y), z), 0)) \
    X(j_append_str, (o5_append(c, P(x), T_RAW, 1, ((O5Str *)y)->b, ((O5Str *)y)->n), 0)) \
    X(o5_bytes_str, o5_bytes_str(c, P(x))) \
    X(o5_str_bytes, o5_str_bytes(c, P(x))) \
    X(o5_map, o5_map(c, x)) \
    X(o5_map_at, o5_map_at(c, x, P(y), z)) \
    X(o5_map_ref, o5_map_ref(P(x), y)) \
    X(o5_map_box, o5_map_box(c, P(x), y)) \
    X(o5_map_get, o5_map_get(P(x), y)) \
    X(o5_map_set, (o5_map_set(c, P(x), y, z), 0)) \
    X(j_map_has, o5_map_get(P(x), y) != 0) \
    X(o5_map_del, o5_map_del(P(x), y)) \
    X(o5_map_clear, (o5_map_clear(P(x)), 0)) \
    X(o5_map_next, o5_map_next(P(x), y)) \
    X(j_map_key, ((O5Map *)x)->ent[y].k) \
    X(j_map_val, ((O5Map *)x)->ent[y].v) \
    X(j_enum, j_enum(c, x, P(y), z)) \
    X(j_host, ((Jit *)c)->host(c, x, P(y)))

// Those the standard library declares with `ext fn`: first the ones that
// only compute, then those that reach the outside.
#define J_PURE(X) \
    X(o5_parse_num, o5_parse_num(c, P(x))) \
    X(o5_same_at, o5_same_at(c, P(x), P(y), z)) \
    X(o5_join, o5_join(c, P(x), P(y))) \
    X(o5_find, o5_find(c, P(x), P(y), z)) \
    X(o5_num_bits, x) \
    X(o5_bits_num, x) \
    X(o5_sin, o5_bits(sin(N(x)))) \
    X(o5_cos, o5_bits(cos(N(x)))) \
    X(o5_tan, o5_bits(tan(N(x)))) \
    X(o5_asin, o5_bits(asin(N(x)))) \
    X(o5_acos, o5_bits(acos(N(x)))) \
    X(o5_atan, o5_bits(atan(N(x)))) \
    X(o5_log, o5_bits(log(N(x)))) \
    X(o5_exp, o5_bits(exp(N(x)))) \
    X(o5_round, o5_bits(round(N(x)))) \
    X(o5_atan2, o5_bits(atan2(N(x), N(y)))) \
    X(o5_pow, o5_bits(pow(N(x), N(y)))) \
    X(o5_hypot, o5_bits(hypot(N(x), N(y)))) \
    X(o5_log2, o5_bits(log2(N(x)))) \
    X(o5_log10, o5_bits(log10(N(x)))) \
    X(o5_cbrt, o5_bits(cbrt(N(x)))) \
    X(o5_sinh, o5_bits(sinh(N(x)))) \
    X(o5_cosh, o5_bits(cosh(N(x)))) \
    X(o5_tanh, o5_bits(tanh(N(x)))) \
    X(o5_sinf, o5_fbits(sinf(o5_unfbits(x)))) \
    X(o5_cosf, o5_fbits(cosf(o5_unfbits(x)))) \
    X(o5_tanf, o5_fbits(tanf(o5_unfbits(x)))) \
    X(o5_asinf, o5_fbits(asinf(o5_unfbits(x)))) \
    X(o5_acosf, o5_fbits(acosf(o5_unfbits(x)))) \
    X(o5_atanf, o5_fbits(atanf(o5_unfbits(x)))) \
    X(o5_roundf, o5_fbits(roundf(o5_unfbits(x)))) \
    X(o5_logf, o5_fbits(logf(o5_unfbits(x)))) \
    X(o5_expf, o5_fbits(expf(o5_unfbits(x)))) \
    X(o5_log2f, o5_fbits(log2f(o5_unfbits(x)))) \
    X(o5_log10f, o5_fbits(log10f(o5_unfbits(x)))) \
    X(o5_cbrtf, o5_fbits(cbrtf(o5_unfbits(x)))) \
    X(o5_sinhf, o5_fbits(sinhf(o5_unfbits(x)))) \
    X(o5_coshf, o5_fbits(coshf(o5_unfbits(x)))) \
    X(o5_tanhf, o5_fbits(tanhf(o5_unfbits(x)))) \
    X(o5_atan2f, o5_fbits(atan2f(o5_unfbits(x), o5_unfbits(y)))) \
    X(o5_powf, o5_fbits(powf(o5_unfbits(x), o5_unfbits(y)))) \
    X(o5_hypotf, o5_fbits(hypotf(o5_unfbits(x), o5_unfbits(y)))) \
    X(o5_small_bits, o5_small_bits(c, N(x))) \
    X(o5_bits_small, o5_bits(o5_bits_small(c, x))) \
    X(o5_ones, o5_ones(c, x)) \
    X(o5_lead, o5_lead(c, x)) \
    X(o5_trail, o5_trail(c, x)) \
    X(o5_write, (o5_write(c, P(x)), 0)) \
    X(o5_write_err, (o5_write_err(c, P(x)), 0)) \
    X(o5_flush, (o5_flush(c), 0)) \
    X(j_echo, (j_echo(c, P(x), P(y)), 0)) \
    X(o5_clock, o5_bits(o5_clock(c))) \
    X(o5_mem_used, o5_mem_used(c))
#define J_OS(X) \
    X(o5_read_line, o5_read_line(c)) \
    X(o5_read_file, o5_read_file(c, P(x))) \
    X(o5_read_all, o5_read_all(c)) \
    X(o5_write_file, o5_write_file(c, P(x), P(y))) \
    X(o5_append_file, o5_append_file(c, P(x), P(y))) \
    X(o5_why, o5_why(c)) \
    X(o5_remove, o5_remove(c, P(x))) \
    X(o5_link_to, o5_link_to(c, P(x))) \
    X(o5_arg_count, o5_arg_count(c)) \
    X(o5_arg, o5_arg(c, x)) \
    X(o5_env, o5_env(c, P(x))) \
    X(o5_exit, (o5_exit(c, x), 0)) \
    X(o5_system, o5_system(c, P(x))) \
    X(sys_stat, sys_stat(c, P(x), y)) \
    X(sys_dir, sys_dir(c, P(x))) \
    X(sys_mkdir, sys_mkdir(c, P(x), y)) \
    X(sys_rmdir, sys_rmdir(c, P(x))) \
    X(sys_rename, sys_rename(c, P(x), P(y))) \
    X(sys_copy, sys_copy(c, P(x), P(y))) \
    X(sys_link, sys_link(c, P(x), P(y))) \
    X(sys_chmod, sys_chmod(c, P(x), y)) \
    X(sys_full, sys_full(c, P(x))) \
    X(sys_cwd, sys_cwd(c)) \
    X(sys_cd, sys_cd(c, P(x))) \
    X(sys_open, sys_open(c, P(x), P(y))) \
    X(sys_read, sys_read(c, x, y)) \
    X(sys_line, sys_line(c, x)) \
    X(sys_write, sys_write(c, x, P(y))) \
    X(sys_seek, sys_seek(c, x, y, z)) \
    X(sys_flush, sys_flush(c, x)) \
    X(sys_broken, sys_broken(c, x)) \
    X(sys_close, sys_close(c, x)) \
    X(sys_os, sys_os(c)) \
    X(sys_cpu, sys_cpu(c)) \
    X(sys_cores, sys_cores(c)) \
    X(sys_machine, sys_machine(c)) \
    X(sys_pid, sys_pid(c)) \
    X(sys_self, sys_self(c)) \
    X(sys_set_env, sys_set_env(c, P(x), P(y))) \
    X(sys_envs, sys_envs(c)) \
    X(sys_sh, sys_sh(c, P(x))) \
    X(sys_code, sys_code(c)) \
    X(sys_spawn, sys_spawn(c, P(x))) \
    X(sys_wait, sys_wait(c, x, y)) \
    X(sys_kill, sys_kill(c, x, y)) \
    X(sys_now, sys_now(c)) \
    X(sys_zone, sys_zone(c, x)) \
    X(sys_sleep, (sys_sleep(c, N(x)), 0)) \
    X(sys_random, sys_random(c, x)) \
    X(sys_tty, sys_tty(c, x)) \
    X(sys_size, sys_size(c)) \
    X(sys_raw, (sys_raw(c, x), 0)) \
    X(sys_undo, (sys_undo(c, P(x)), 0)) \
    X(sys_key, sys_key(c, x)) \
    X(win_open, win_open(c, x, y, z, P(v))) \
    X(win_none, (win_none(c), 0)) \
    X(win_why, win_why(c)) \
    X(win_show, win_show(c, P(x), N(y))) \
    X(win_mouse, win_mouse(c)) \
    X(win_point, (win_point(c, x), 0)) \
    X(win_key, win_key(c, P(x), y)) \
    X(win_asks, win_asks(c)) \
    X(win_press, (win_press(c, x, y), 0)) \
    X(win_wait, (win_wait(c, N(x)), 0)) \
    X(win_char, win_char(c, x)) \
    X(win_put, (win_put(c, P(x)), 0)) \
    X(net_lookup, net_lookup(c, P(x))) \
    X(net_dial, net_dial(c, P(x), y, N(z))) \
    X(net_open, net_open(c, P(x), y, z)) \
    X(net_accept, net_accept(c, x)) \
    X(net_send_to, net_send_to(c, x, P(y), z, P(v))) \
    X(net_recv_from, net_recv_from(c, x)) \
    X(net_from, net_from(c)) \
    X(net_from_port, net_from_port(c)) \
    X(net_peer, net_peer(c, x)) \
    X(net_port, net_port(c, x)) \
    X(net_limit, (net_limit(c, x, N(y)), 0)) \
    X(net_ready, net_ready(c, P(x), N(y))) \
    X(net_close, (net_close(c, x), 0)) \
    X(sql_open, sql_open(c, P(x), y, N(z))) \
    X(sql_close, sql_close(c, x)) \
    X(sql_begin, sql_begin(c, x)) \
    X(sql_end, sql_end(c, x, y)) \
    X(sql_use, sql_use(c, x, P(y), z, v)) \
    X(sql_slot, sql_slot(c, x, y, P(z), v)) \
    X(sql_put_nul, (sql_put_nul(c, x, y, z), 0)) \
    X(sql_put_int, (sql_put_int(c, x, y, z, v), 0)) \
    X(sql_put_num, (sql_put_num(c, x, y, z, N(v)), 0)) \
    X(sql_put_text, (sql_put_text(c, x, y, z, P(v)), 0)) \
    X(sql_put_bytes, (sql_put_bytes(c, x, y, z, P(v)), 0)) \
    X(sql_run, sql_run(c, x, y)) \
    X(sql_leave, sql_leave(c, x, y)) \
    X(sql_step, sql_step(c, x, y)) \
    X(sql_rest, sql_rest(c, x, y)) \
    X(sql_give_up, (sql_give_up(c, x, y), 0)) \
    X(sql_width, sql_width(c, x, y)) \
    X(sql_name, sql_name(c, x, y, z)) \
    X(sql_col, sql_col(c, x, y, P(z), v)) \
    X(sql_need, (sql_need(c, x, y, z), 0)) \
    X(sql_wrong, (sql_wrong(c, x, y, z, P(v)), 0)) \
    X(sql_kind, sql_kind(c, x, y, z)) \
    X(sql_int, sql_int(c, x, y, z)) \
    X(sql_num, o5_bits(sql_num(c, x, y, z))) \
    X(sql_text, sql_text(c, x, y, z)) \
    X(sql_bytes, sql_bytes(c, x, y, z)) \
    X(con_new, con_new(c, x)) \
    X(con_fd, con_fd(c, x)) \
    X(con_limit, (con_limit(c, x, N(y)), 0)) \
    X(con_send, con_send(c, x, P(y), z)) \
    X(con_done, (con_done(c, x), 0)) \
    X(con_recv, con_recv(c, x, y)) \
    X(con_reads, con_reads(c, x)) \
    X(con_waits, con_waits(c, x, y)) \
    X(con_can, con_can(c)) \
    X(con_ask, con_ask(c, x, P(y), P(z), N(v), w)) \
    X(con_answer, con_answer(c, x, y, N(z), v)) \
    X(con_cert, con_cert(c, P(x), P(y))) \
    X(con_close, (con_close(c, x), 0)) \
    X(snd_tone, snd_tone(c, N(x), N(y), N(z), N(v), P(w))) \
    X(snd_play, snd_play(c, P(x), N(y), N(z), P(v), w)) \
    X(snd_samples, snd_samples(c, P(x), N(y), N(z), v)) \
    X(snd_stop, (snd_stop(c, x), 0)) \
    X(snd_playing, snd_playing(c, x)) \
    X(snd_volume, (snd_volume(c, N(x)), 0)) \
    X(snd_update, (snd_update(c), 0)) \
    X(snd_take, (snd_take(c, P(x)), 0)) \
    X(tsk_go, tsk_go(c, P(x), P(y), z)) \
    X(tsk_give, (tsk_give(c, P(x)), 0)) \
    X(tsk_wait, tsk_wait(c, x, N(y))) \
    X(tsk_take, tsk_take(c, x)) \
    X(tsk_why, tsk_why(c, x)) \
    X(tsk_stop, (tsk_stop(c, x), 0)) \
    X(tsk_any, tsk_any(c, P(x), N(y))) \
    X(tsk_yield, (tsk_yield(c), 0)) \
    X(tsk_chan, tsk_chan(c, x)) \
    X(tsk_put, tsk_put(c, x, P(y), N(z))) \
    X(tsk_get, tsk_get(c, x, N(y))) \
    X(tsk_close, (tsk_close(c, x), 0)) \
    X(tsk_size, tsk_size(c, x)) \
    X(tsk_count, tsk_count(c, x)) \
    X(tsk_add, tsk_add(c, x, y, z)) \
    X(tsk_cell, tsk_cell(c, P(x))) \
    X(tsk_cell_get, tsk_cell_get(c, x)) \
    X(tsk_cell_put, (tsk_cell_put(c, x, P(y)), 0)) \
    X(tsk_share, tsk_share(c, P(x))) \
    X(tsk_threads, tsk_threads(c))

#ifdef __wasi__
// No program can add code to itself there. The names are still good to know, and
// wasm.c makes functions from the same lists.
#define J_WRAP(name, value)
#define J_ENTRY(name, value) {#name, (void *)1},
#else
#define J_WRAP(name, value) \
    static u64 w_##name(O5 *c, u64 x, u64 y, u64 z, u64 v, u64 w) { \
        ((Jit *)c)->pc = (u64)__builtin_return_address(0); \
        return (u64)(value); \
    }
#define J_ENTRY(name, value) {#name, w_##name},
#endif
typedef struct { const char *name; u64 (*f)(O5 *, u64, u64, u64, u64, u64); } JFun;
J_FUNS(J_WRAP)
J_PURE(J_WRAP)
J_OS(J_WRAP)
static const JFun j_own[] = {J_FUNS(J_ENTRY){0}}, j_pure[] = {J_PURE(J_ENTRY){0}}, j_os[] = {J_OS(J_ENTRY){0}};

static void *j_lookup(const JFun *t, const u8 *n, i64 len) {
    for (; t->name; t++) if (!strncmp(t->name, (char *)n, len) && !t->name[len]) return t->f;
    return 0;
}
// 0: nothing the runtime has, 1: only computes, 2: reaches the outside.
static i64 j_known(O5 *c, void *name) {
    (void)c;
    O5Str *s = name;
    return j_lookup(j_pure, s->b, s->n) ? 1 : j_lookup(j_os, s->b, s->n) ? 2 : 0;
}
// 0: no code for this machine, 1: Linux and its relatives, 2: Windows.
static i64 j_abi(O5 *c) {
    (void)c;
#ifndef JIT_OK
    return 0;
#elif defined _WIN32
    return 2;
#else
    return 1;
#endif
}

// How far down generated code may use the current thread's stack. What the
// runtime, the C library and the functions of a host need below that is far less.
static u64 j_stack_keep(u64 lo, u64 size) { return lo + (size / 2 < 192 << 10 ? size / 2 : 192 << 10); }
static u64 j_stack_lim(void) {
#ifdef _WIN32
    ULONG_PTR lo, hi;
    GetCurrentThreadStackLimits(&lo, &hi);
    return j_stack_keep(lo, hi - lo);
#elif defined __linux__
    // Asking takes far longer than a short run.
    static __thread u64 lim;
    pthread_attr_t a;
    void *lo;
    size_t size;
    if (lim) return lim;
    if (pthread_getattr_np(pthread_self(), &a)) return (u64)&a - (1 << 20) + (192 << 10);
    pthread_attr_getstack(&a, &lo, &size);
    pthread_attr_destroy(&a);
#ifndef __GLIBC__
    // Others may say only how far the stack of the first thread has grown by now.
    struct rlimit r;
    if (getpid() == syscall(SYS_gettid) && !getrlimit(RLIMIT_STACK, &r) && r.rlim_cur != RLIM_INFINITY && r.rlim_cur > size) {
        lo = (char *)lo + size - r.rlim_cur;
        size = r.rlim_cur;
    }
#endif
    return lim = j_stack_keep((u64)lo, size);
#else
    return 0;
#endif
}

static void j_free(Jit *j) {
    if (!j) return;
#ifdef _WIN32
    if (j->mem) VirtualFree(j->mem, 0, MEM_RELEASE);
#else
    if (j->mem) munmap(j->mem, j->mem_size);
#endif
    for (i64 i = 0; i < j->file_n; i++) free(j->files[i]);
    free(j->files);
    free(j->lines);
    free(j->types);
    free(j->trace);
    o5_heap_close(&j->c);
    free(j);
}

enum { MAX = 1 << 16 };
// The failure of another task is the beginning of this one.
static void j_go_on(Jit *j) {
    if (j->before_n) memcpy(j->trace, j->before, j->before_n * 8);
    j->trace_n = j->before_n;
    free(j->before);
    j->before = 0;
    j->before_n = 0;
}
// Notes how the program got here, then jumps out of its code.
COLD static void j_unwind(O5 *c) {
    Jit *j = (Jit *)c;
    // Failed outside of its code: `trap` says where to go on.
    if (!c->sp) { if (tsk_inside(c)) tsk_fell(c); return; }
    if (!j->trace) j->trace = o5_space(0, MAX * 8);
    u64 *fp = P(c->fp), pc = j->pc - (u64)j->code;
    j->trace_n = 0;
    j_go_on(j);
    for (; pc - j->code_from < j->code_to - j->code_from && j->trace_n < MAX;) {
        j->trace[j->trace_n++] = pc;
        pc = fp[1] - (u64)j->code;
        fp = P(fp[0]);
    }
    j->leave(c);
}

// Reserves `size` bytes for code and `heap` for the program; 0 when the system
// does not let us. Without a size the heap is as large as makes sense.
// `globals`: how many of them the context has to have room for.
static i64 j_open(O5 *c, i64 size, i64 heap, i64 globals) {
    (void)c;
    Jit *j = o5_zeros(1, J_GLOBALS + globals * 8);
    j->mem_size = (size + 4095) & ~4095ull;
#ifdef _WIN32
    j->mem = VirtualAlloc(0, j->mem_size, MEM_RESERVE, PAGE_READWRITE);
#else
    j->mem = mmap(0, j->mem_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (j->mem == MAP_FAILED) j->mem = 0;
#endif
    if (!j->mem || !o5_heap_open(&j->c, heap ? (u64)heap : o5_heap_size())) { j_free(j); return 0; }
    j->c.unwind = j_unwind;
    return (i64)j;
}

// Puts an image behind those that are there and makes it the current one.
static i64 j_add(O5 *c, i64 h, void *code_, void *data_, void *names_, void *relocs_, void *types_, void *files_, void *lines_, i64 unwind, i64 first) {
    (void)c;
    Jit *j = P(h);
    O5List *code = code_, *data = data_, *names = names_, *relocs = relocs_, *types = types_, *files = files_, *lines = lines_;
    u64 size = (code->n + data->n + 4095) & ~4095ull;
    if (j->used + size > j->mem_size) return 0;
    u8 *at = j->mem + j->used, *d = at + code->n;
#ifdef _WIN32
    if (!VirtualAlloc(at, size, MEM_COMMIT, PAGE_READWRITE)) return 0;
#else
    if (mprotect(at, size, PROT_READ | PROT_WRITE)) return 0;
#endif
    memcpy(at, code->d, code->n);
    if (data->n) memcpy(d, data->d, data->n);
    for (i64 i = 0; i < relocs->n; i++) *(u64 *)(d + ((i64 *)relocs->d)[i]) += (u64)d;
    for (i64 i = 0; i < names->n; i++) {
        O5Str *s = ((void **)names->d)[i];
        i64 len = strcspn((char *)s->b, " ");
        void *f = j_lookup(j_own, s->b, len);
        if (!f) f = j_lookup(j_pure, s->b, len);
        if (!f) f = j_lookup(j_os, s->b, len);
        if (!f) { fprintf(stderr, "o5s: the runtime has no `%.*s`\n", (int)len, s->b); abort(); }
        *(void **)(d + atoll((char *)s->b + len + 1)) = f;
    }
    // The table before this one stays: tasks of an earlier line may use it.
    j->types = o5_space(0, sizeof(O5Type) * (T_USER + types->n / 2));
    memcpy(j->types, (O5Type[]){O5_BASE_TYPES}, sizeof(O5Type) * T_USER);
    if (types->n) memcpy(j->types + T_USER, types->d, types->n * 8);
    j->files = o5_space(j->files, sizeof(char *) * (files->n + 1));
    j->lines = o5_space(j->lines, sizeof(uint32_t) * (files->n + 1));
    for (i64 i = 0; i <= files->n; i++) j->lines[i] = i < files->n ? (uint32_t)((i64 *)lines->d)[i] : UINT32_MAX;
    for (; j->file_n < files->n; j->file_n++) j->files[j->file_n] = strdup((char *)((O5Str **)files->d)[j->file_n]->b);
#ifdef _WIN32
    DWORD old;
    if (!VirtualProtect(at, code->n, PAGE_EXECUTE_READ, &old)) return 0;
    FlushInstructionCache(GetCurrentProcess(), at, code->n);
#else
    if (mprotect(at, code->n, PROT_READ | PROT_EXEC)) return 0;
#endif
    j->code = at;
    j->code_from = first;
    j->code_to = code->n;
    j->leave = (void (*)(O5 *))(at + unwind);
    j->c.types = j->types;
    j->c.files = (const char *const *)j->files;
    j->c.lines = j->lines;
    j->used += size;
    return 1;
}

// Runs the code at `at`. Returns 0 when it failed; then `c.msg` says why.
static int j_enter(Jit *j, i64 at, u64 *args, i64 n) {
    u64 (*go)(O5 *, void *, u64 *, i64) = (void *)j->code;
    u64 lim = j->c.stack_lim;
    j->c.stack_lim = j_stack_lim();
    int ok = !go(&j->c, j->code + at, args, n);
    j->c.stack_lim = lim;
    return ok;
}

// ---- Tasks ----

#ifndef __wasi__
static void j_task_open(O5 *c, O5 *root) {
    Jit *j = (Jit *)c, *r = (Jit *)root;
    c->unwind = j_unwind;
    j->code = r->code;
    j->code_from = r->code_from;
    j->code_to = r->code_to;
    j->leave = r->leave;
    j->trace_n = 0;
}
static int j_task_call(O5 *c, void *f) {
    u64 (*go)(O5 *, void *, u64 *, i64) = (void *)((Jit *)c)->code, x = (u64)f;
    return !go(c, P(*(u64 *)f), &x, 1);
}
static u64 *j_task_trace(O5 *c, i64 *n) {
    Jit *j = (Jit *)c;
    u64 *t = o5_space(0, j->trace_n * 8 + 8);
    if (j->trace_n) memcpy(t, j->trace, j->trace_n * 8);
    *n = j->trace_n;
    return t;
}
static void j_task_before(O5 *c, u64 *trace, i64 n) {
    Jit *j = (Jit *)c;
    free(j->before);
    j->before = trace;
    // The way from here on needs room too.
    j->before_n = n < MAX / 2 ? n : MAX / 2;
}
static void j_task_close(O5 *c) {
    Jit *j = (Jit *)c;
    free(j->trace);
    free(j->before);
}
// Its own code was stopped, not a function of the runtime that it has called.
static void j_task_stopped(O5 *c, u64 pc, u64 fp) {
    Jit *j = (Jit *)c;
    if (pc - (u64)j->code - j->code_from < j->code_to - j->code_from) { j->pc = pc; c->fp = fp; }
}
// Before a program with tasks runs, and again when it has more globals.
static void j_tasks(O5 *c, i64 h, i64 globals) {
    (void)c;
    Jit *j = P(h);
    tsk_host = (TaskHost){J_GLOBALS, globals * 8, &j->c, j_task_open, j_task_call, j_task_trace, j_task_before, j_task_close, j_task_stopped};
}
#else
static void j_tasks(O5 *c, i64 h, i64 globals) { (void)c; (void)h; (void)globals; }
#endif
// Between the start of a program and its first test.
static void j_tests(O5 *c, i64 h) { (void)c; Jit *j = P(h); tsk_tests(&j->c); }
// Waits for the tasks of a program that came to its end `well`, or stops them.
// Gives what `tsk_finish` does.
static i64 j_finish(O5 *c, i64 h, i64 well) {
    (void)c;
    Jit *j = P(h);
    int r = tsk_finish(&j->c, (int)well);
    if (r == 2) {
        if (!j->trace) j->trace = o5_space(0, MAX * 8);
        j_go_on(j);
    }
    o5_flush(&j->c);
    return r;
}

// ---- For the command line ----

static i64 j_run(O5 *c, i64 h, i64 at) {
    o5_flush(c);
    Jit *j = P(h);
    int ok = j_enter(j, at, 0, 0);
    o5_flush(&j->c);
    if (!ok) j->c.reg_n = j->c.log_n = j->c.mark = 0;
    // The next line of the REPL may use the same cells.
    if (!ok && j->c.task) tsk_let_go(j->c.task);
    return ok;
}
static void *j_message(O5 *c, i64 h) { char *m = ((Jit *)h)->c.msg; return o5_str(c, m, strlen(m)); }
// The return addresses at the last failure, innermost first, as code offsets.
static void *j_trace(O5 *c, i64 h) {
    Jit *j = P(h);
    O5List *l = o5_list(c, T_RAW, 8, j->trace_n, j->trace_n);
    if (j->trace_n) memcpy(l->d, j->trace, j->trace_n * 8);
    return l;
}
// The program's arguments are the compiler's from number `from` on.
static void j_args(O5 *c, i64 h, i64 from) {
    Jit *j = P(h);
    j->c.argc = c->argc - from;
    j->c.argv = c->argv + from;
}
// A byte of its code, or of the data behind that.
static i64 j_byte(O5 *c, i64 h, i64 at) { (void)c; return ((Jit *)h)->code[at]; }
static i64 j_heap(O5 *c, i64 h) { (void)c; return o5_mem_used(&((Jit *)h)->c); }
