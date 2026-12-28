// What a program needs of a C library when it has none: with `o5s build --bare`,
// and on chips without a system. The compiler puts this in front of rt.c. It takes
// only the headers that belong to every C compiler, and what a program does not
// call the linker leaves out.
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

typedef int64_t i64;
typedef uint64_t u64;
typedef uint8_t u8;

// ---- Copying and comparing ----

// The compiler turns loops into calls of these functions, but not inside of them. They
// are in nearly every program, and as fast when they are small.
#ifdef __clang__
#define O5_LOOPS __attribute__((no_builtin))
#else
#define O5_LOOPS __attribute__((optimize("Os", "no-tree-loop-distribute-patterns")))
#endif
// The C compiler also calls some functions without a word about it, and with
// `-fwhole-program` it would have thrown them away before.
#if defined __clang__ || defined O5_FIRM
#define O5_SEEN
#else
#define O5_SEEN __attribute__((externally_visible))
#endif
// So much work that a few bytes less are worth more than a little speed.
#ifdef __clang__
#define O5_SLOW
#else
#define O5_SLOW __attribute__((cold))
#endif
// What one step copies, and whether it may start anywhere.
#ifdef __x86_64__
typedef u8 __attribute__((vector_size(16), aligned(1), may_alias)) O5Wide;
#define O5_ANYWHERE 1
#else
#ifdef __wasm__
#define O5_ANYWHERE 1
typedef u64 __attribute__((may_alias, aligned(1))) O5Wide;
#elif defined __ARM_FEATURE_UNALIGNED || defined __riscv_misaligned_fast
#define O5_ANYWHERE 1
typedef size_t __attribute__((may_alias, aligned(1))) O5Wide;
#else
#define O5_ANYWHERE 0
typedef size_t __attribute__((may_alias)) O5Wide;
#endif
#endif
#define O5_WIDE sizeof(O5Wide)

#ifdef O5_FIRM
// A firmware has a C library of its own: nobody there sees these. And it may be built
// so that a warning is a mistake.
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-label"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wattributes"
#pragma GCC diagnostic ignored "-Wparentheses"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wformat"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#pragma GCC diagnostic ignored "-Wpointer-to-int-cast"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wunknown-warning-option"
#pragma STDC FP_CONTRACT OFF
#else
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#pragma GCC optimize("fp-contract=off")
#endif
static void *memcpy(void *restrict to, const void *restrict from, size_t n);
static void *memmove(void *to, const void *from, size_t n);
static void *memset(void *to, int c, size_t n);
static int memcmp(const void *a, const void *b, size_t n);
static void *memchr(const void *s, int c, size_t n);
static size_t strlen(const char *s);
#endif
#if defined O5_FIRM || defined _WIN32
// On Windows Clang has the constants of all functions in one place, where the linker
// cannot leave out any: 3 KB. Of these the compiler itself leaves out what nobody calls.
static double fabs(double x);
static float fabsf(float x);
static double trunc(double x);
static double floor(double x);
static double ceil(double x);
static double round(double x);
static float truncf(float x);
static float floorf(float x);
static float ceilf(float x);
static float roundf(float x);
static double fmod(double a, double b);
static float fmodf(float a, float b);
static double sqrt(double x);
static float sqrtf(float x);
static double log(double x);
static double log2(double x);
static double log10(double x);
static double exp(double x);
static double pow(double x, double y);
static double cbrt(double x);
static double sinh(double x);
static double cosh(double x);
static double tanh(double x);
static double hypot(double x, double y);
static double sin(double x);
static double cos(double x);
static double tan(double x);
static double atan(double x);
static double atan2(double y, double x);
static double asin(double x);
static double acos(double x);
static float sinf(float x);
static float cosf(float x);
static float tanf(float x);
static float atanf(float x);
static float atan2f(float y, float x);
static float asinf(float x);
static float acosf(float x);
static float expf(float x);
static float logf(float x);
static float log2f(float x);
static float log10f(float x);
static float powf(float x, float y);
static float hypotf(float x, float y);
static float cbrtf(float x);
static float sinhf(float x);
static float coshf(float x);
static float tanhf(float x);
#endif

O5_SEEN O5_LOOPS void *memcpy(void *restrict to, const void *restrict from, size_t n) {
    u8 *d = to;
    const u8 *s = from;
    if (O5_ANYWHERE && n >= O5_WIDE) {
        // From the end; the last step may do some of it again.
        do { n -= O5_WIDE; *(O5Wide *)(d + n) = *(const O5Wide *)(s + n); } while (n > O5_WIDE);
        *(O5Wide *)d = *(const O5Wide *)s;
        return to;
    }
#ifdef __x86_64__
    typedef u64 __attribute__((may_alias, aligned(1))) Eight;
    if (n >= 8) { *(Eight *)(d + n - 8) = *(const Eight *)(s + n - 8); *(Eight *)d = *(const Eight *)s; return to; }
#endif
    if (!O5_ANYWHERE && !(((uintptr_t)d | (uintptr_t)s) & (O5_WIDE - 1)))
        for (; n >= O5_WIDE; n -= O5_WIDE, d += O5_WIDE, s += O5_WIDE) *(O5Wide *)d = *(const O5Wide *)s;
    while (n--) *d++ = *s++;
    return to;
}
O5_SEEN O5_LOOPS void *memmove(void *to, const void *from, size_t n) {
    u8 *d = to;
    const u8 *s = from;
    int even = O5_ANYWHERE || !(((uintptr_t)d | (uintptr_t)s) & (O5_WIDE - 1));
    if ((uintptr_t)d - (uintptr_t)s >= n) {
        if (even) for (; n >= O5_WIDE; n -= O5_WIDE, d += O5_WIDE, s += O5_WIDE) *(O5Wide *)d = *(const O5Wide *)s;
        while (n--) *d++ = *s++;
    } else {
        // From the end, where they overlap.
        for (; n & (O5_WIDE - 1) || (n && !even); n--) d[n - 1] = s[n - 1];
        for (; n; n -= O5_WIDE) *(O5Wide *)(d + n - O5_WIDE) = *(const O5Wide *)(s + n - O5_WIDE);
    }
    return to;
}
O5_SEEN O5_LOOPS void *memset(void *to, int c, size_t n) {
    u8 *d = to;
#ifdef __x86_64__
    void *a = d;
    __asm__ volatile("rep stosb" : "+D"(a), "+c"(n) : "a"(c) : "memory");
#else
    __typeof__(*(O5Wide *)0) all = (__typeof__(all))-1 / 255 * (u8)c;
    if (O5_ANYWHERE || !((uintptr_t)d & (O5_WIDE - 1))) for (; n >= O5_WIDE; n -= O5_WIDE, d += O5_WIDE) *(O5Wide *)d = all;
    while (n--) *d++ = (u8)c;
#endif
    return to;
}
O5_SEEN int memcmp(const void *a, const void *b, size_t n) {
    const u8 *x = a, *y = b;
    for (; n--; x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
void *memchr(const void *s, int c, size_t n) {
    const u8 *p = s;
#ifdef __x86_64__
    for (O5Wide all = (O5Wide){0} + (u8)c; n >= O5_WIDE; p += O5_WIDE, n -= O5_WIDE) {
        int at = __builtin_ia32_pmovmskb128((__attribute__((vector_size(16))) char)(*(const O5Wide *)p == all));
        if (at) return (void *)(p + __builtin_ctz(at));
    }
#endif
    for (; n--; p++) if (*p == (u8)c) return (void *)p;
    return 0;
}
O5_SEEN O5_LOOPS size_t strlen(const char *s) {
    const char *p = s;
    while (*p) p++;
    return p - s;
}
// What is small and of a known size the compiler does itself.
#define memcpy(d, s, n) __builtin_memcpy(d, s, n)
#define memset(d, c, n) __builtin_memset(d, c, n)

// ---- Numbers as text and back, without any mistake ----

// Whether a processor cannot divide 64 bits. WebAssembly can, with addresses of 32.
#ifdef __wasm__
#define O5_NARROW 0
#define O5_APART __attribute__((noinline))
#else
#define O5_NARROW (sizeof(void *) < 8)
#define O5_APART
#endif
// Takes the last digit away from `v` and gives it.
O5_APART static uint32_t o5_last(u64 *v) {
    uint32_t r = 0;
    if (!O5_NARROW) { r = *v % 10; *v /= 10; return r; }
    // On paper, 16 bits at a time: chips cannot divide such numbers, and the function
    // that does it for them is slower and has 800 bytes.
    u64 q = 0;
    for (int at = 48; at >= 0; at -= 16) { r = r << 16 | (*v >> at & 0xFFFF); q |= (u64)(r / 10) << at; r %= 10; }
    *v = q;
    return r;
}
// Puts the digits of `v` in front of `p` and gives where they begin. Numbers of half the
// size are much easier for small processors.
static char *o5_figures(char *p, u64 v) {
#ifdef __x86_64__
    // To multiply does for this, which is as fast with 64 bits, and with `-Os` it is half as
    // much code to divide them.
    do *--p = '0' + v % 10; while (v /= 10);
#else
    while (v >> 32) *--p = '0' + o5_last(&v);
    uint32_t u = (uint32_t)v;
    do *--p = '0' + u % 10; while (u /= 10);
#endif
    return p;
}
// The same, and gives how many there are.
static int o5_digits(char *end, u64 v) { return end - o5_figures(end, v); }
#ifdef O5_LEAN
// The same with a sign, and it gives where the text begins. In front of that it may write one
// byte more.
static __attribute__((noinline)) char *o5_signed(char *end, i64 v) {
    u64 u = v < 0 ? -(u64)v : (u64)v;
    do *--end = '0' + u % 10; while (u /= 10);
    end[-1] = '-';
    return end - (v < 0);
}
#endif
static u64 o5_raw(double v) { union { double v; u64 u; } x = {v}; return x.u; }
static double o5_unraw(u64 u) { union { u64 u; double v; } x = {u}; return x.v; }
static uint32_t o5_rawf(float v) { union { float v; uint32_t u; } x = {v}; return x.u; }
static float o5_unrawf(uint32_t u) { union { uint32_t u; float v; } x = {u}; return x.v; }

// A number times a power of ten has far more bits than any type of C. Here they are in
// words, the lowest first, and the point is in front of word `O5_ONE`: no `double` has
// more behind it. There is room for the largest one with 100 more digits.
enum { O5_ONE = 34, O5_ALL = O5_ONE + 48 };
// `n` words times `by`, and `add` more. Gives how many there are then.
static int o5_times(uint32_t *w, int n, uint32_t by, uint32_t add) {
    u64 c = add;
    for (int i = 0; i < n; i++, c >>= 32) w[i] = (uint32_t)(c += (u64)w[i] * by);
    if (c) w[n++] = (uint32_t)c;
    return n;
}
// `n` words divided by `by`: gives what is left. In two steps for each of them where a
// processor cannot divide 64 bits; then `by` has at most 16.
static uint32_t o5_part(uint32_t *w, int n, uint32_t by) {
    uint32_t r = 0;
    while (n--) {
        if (O5_NARROW) {
            r = r << 16 | w[n] >> 16;
            uint32_t q = r / by << 16;
            r = r % by << 16 | (w[n] & 0xFFFF);
            w[n] = q | r / by;
            r %= by;
        } else {
            u64 v = (u64)r << 32 | w[n];
            w[n] = (uint32_t)(v / by);
            r = v % by;
        }
    }
    return r;
}
// Several powers of ten at once, as many as `o5_part` can take.
enum { O5_FEW = O5_NARROW ? 4 : 9, O5_TENS = O5_NARROW ? 10000 : 1000000000 };
// Puts m * 2^e * 10^tens there, and gives how many words are in front of the point.
// `many`: it is worth it to take several of the tens at once.
O5_SLOW static int o5_scaled(uint32_t *b, u64 m, int e, int tens, int many) {
    memset(b, 0, O5_ALL * 4);
    uint32_t *w = b + O5_ONE + (e >> 5), by = 1u << (e & 31);
    w[0] = (uint32_t)m;
    w[1] = (uint32_t)(m >> 32);
    int n = o5_times(w, 2, by, 0);
    if (many) for (; tens >= O5_FEW; tens -= O5_FEW) n = o5_times(w, n, O5_TENS, 0);
    while (tens-- > 0) n = o5_times(w, n, 10, 0);
    n += e >> 5;
    return n < 0 ? 0 : n;
}
// v = m * 2^e: gives e.
static int o5_parts(double v, int small, u64 *m) {
    u64 u = small ? o5_rawf((float)v) : o5_raw(v);
    int bits = small ? 23 : 52, e = u >> bits & (small ? 255 : 2047);
    *m = u & ((1ull << bits) - 1);
    if (e) *m |= 1ull << bits; else e = 1;
    return e - (small ? 150 : 1075);
}
// The fewest digits that are read as `v` > 0 again (as a `float`, if it is `small`), as a
// whole number that is to be taken times 10^`exp`. For that `v` and both ends of what
// is read as `v` become whole numbers of 18 or 19 digits.
static u64 o5_shortest(double v, int small, int *exp) {
    u64 m, x[3], best = 0, unit = 1;
    uint32_t b[O5_ALL], *q = b + O5_ONE, rest[3];
    int e = o5_parts(v, small, &m), odd = m & 1;
    int tens = 17 - ((63 - __builtin_clzll(m) + e) * 78913 >> 18);
    // Below a power of two the numbers are twice as close.
    int to[3] = {0, 2, m == 1ull << (small ? 23 : 52) ? -1 : -2};
    for (int i = 3; i--;) {
        u64 at = m * 4 + to[i];
        int n = o5_scaled(b, at, e - 2, tens, 1);
        // Whether there is more behind the point.
        rest[i] = __builtin_ctzll(at) + e - 2 + tens < 0;
        for (int k = tens, far; k < 0; k += far ? O5_FEW : 1) { far = k <= -O5_FEW; rest[i] |= o5_part(q, n, far ? O5_TENS : 10); }
        x[i] = q[0] | (u64)q[1] << 32;
    }
    // An end itself belongs to it if the last bit of `v` is 0.
    x[1] -= !rest[1] & odd;
    x[2] -= !(rest[2] | odd);
    for (int k = 1; k < 20; k++) {
        uint32_t d = o5_last(&x[0]);
        u64 near = x[0] + (d + (rest[0] || x[0] & 1) > 5);
        rest[0] |= d;
        unit *= 10;
        if (near * unit > x[2] && near * unit <= x[1]) { best = near; *exp = k - tens; }
    }
    return best;
}
// The text of what is no number, or not a finite one; there is room for some more.
static int o5_odd_text(char *out, double v) {
    if (v < 0) *out++ = '-';
    memcpy(out, v != v ? "NaN\0\0\0\0" : "Infinity", 8);
    return v != v ? 3 : 8 + (v < 0);
}
// The shortest text that gives `v` again.
static int o5_any_text(char *out, double v, int small) {
    char d[20], *p = out;
    int at = 0;
    if (v - v != 0) return o5_odd_text(out, v);
    if (v < 0) { *p++ = '-'; v = -v; }
    int n = o5_digits(d + sizeof d, v < 1e15 && (double)(i64)v == v ? (u64)(i64)v : o5_shortest(v, small, &at));
    // The power of ten of the first digit, and that of the first one in front of the point:
    // very large and very small numbers have only one there, and say the rest behind.
    int exp = at + n - 1, plain = at > 0 ? exp < 15 : at >= -6 || exp >= -4, up = plain ? exp : 0;
    for (int i = up < 0 ? up : 0; i <= up || i < n; i++) {
        if (i == up + 1) *p++ = '.';
        *p++ = i >= 0 && i < n ? d[sizeof d - n + i] : '0';
    }
    if (!plain) {
        *p++ = 'e';
        *p++ = exp < 0 ? '-' : '+';
        if (exp < 0) exp = -exp;
        p += exp > 99 ? 3 : 2;
        p[-2] = '0';
        o5_digits(p, exp);
    }
    return p - out;
}
// With so many digits behind the point. `end` is where the room at `out` ends, which is
// twice what `o5_fixed_room` gives: the text is made from its end, and then moved.
// Where memory is short it matters how much of that a number needs.
static int o5_fixed_room(double v, int places) {
    int e = (int)(o5_raw(v) >> 52 & 2047) - 1023;
    return sizeof(void *) < 8 ? (e > 0 && e < 1024 ? e * 5 / 16 : 0) + places + 9 : 420;
}
static int o5_fixed_text(char *out, char *end, double v, int places) {
    uint32_t b[O5_ALL], *one = b + O5_ONE, some = 0;
    u64 m;
    int e = o5_parts(v, 0, &m), n = o5_scaled(b, m, e, places, 0);
    // Exactly half of the last place goes to the even one.
    if (one[-1] >> 31 && (one[0] & 1 || __builtin_ctzll(m) + e + places != -1)) n = o5_times(one, n, 1, 1);
    char *p = end;
    do {
        uint32_t d = o5_part(one, n, 10);
        some |= d;
        *--p = '0' + d;
        if (!--places) *--p = '.';
        if (n && !one[n - 1]) n--;
    } while (n || places >= 0);
    // "-0.00" helps nobody.
    if (v < 0 && some) *--p = '-';
    memcpy(out, p, end - p);
    return end - p;
}

// Large whole numbers, the lowest word first and none of them 0 at the end.
typedef struct { uint32_t *w; int n; } O5Big;
static void o5_big(O5Big *b, u64 v) { for (b->n = 0; v; v >>= 32) b->w[b->n++] = (uint32_t)v; }
static void o5_big_mul(O5Big *b, uint32_t by, uint32_t add) {
    u64 v = add;
    for (int i = 0; i < b->n; i++, v >>= 32) b->w[i] = (uint32_t)(v += (u64)b->w[i] * by);
    if (v) b->w[b->n++] = (uint32_t)v;
}
static void o5_big_tens(O5Big *b, int n) {
    for (; n >= 9; n -= 9) o5_big_mul(b, 1000000000, 0);
    while (n-- > 0) o5_big_mul(b, 10, 0);
}
static void o5_big_shl(O5Big *b, int by) {
    int words = by / 32;
    if (!b->n) return;
    for (int i = b->n - 1; words && i >= 0; i--) b->w[i + words] = b->w[i];
    for (int i = 0; i < words; i++) b->w[i] = 0;
    b->n += words;
    if (by % 32) o5_big_mul(b, 1u << by % 32, 0);
}
static int o5_big_cmp(const O5Big *a, const O5Big *b) {
    if (a->n != b->n) return a->n < b->n ? -1 : 1;
    for (int i = a->n; i--;) if (a->w[i] != b->w[i]) return a->w[i] < b->w[i] ? -1 : 1;
    return 0;
}
// `to` = `a` - `b`, where `b` is not larger.
static void o5_big_sub(O5Big *to, const O5Big *a, const O5Big *b) {
    i64 v = 0;
    for (int i = 0; i < a->n; i++, v >>= 32) to->w[i] = (uint32_t)(v += (i64)a->w[i] - (i < b->n ? b->w[i] : 0));
    to->n = a->n;
    while (to->n && !to->w[to->n - 1]) to->n--;
}
static int o5_big_len(const O5Big *b) { return b->n ? b->n * 32 - __builtin_clz(b->w[b->n - 1]) : 0; }

// The closest `double`, or `float` for `small`, to a decimal number.
static double o5_read_num(const char *s, char **end, int small) {
    const char *p = s;
    int neg = *p == '-', bits = small ? 24 : 53, least = small ? -126 : -1022;
    if (neg || *p == '+') p++;
    double v = 0;
    const char *word = (*p | 32) == 'i' ? "infinity" : (*p | 32) == 'n' ? "nan" : 0;
    if (word) {
        int k = 0;
        while (word[k] && (p[k] | 32) == word[k]) k++;
        k = k == 8 ? 8 : k >= 3 ? 3 : 0;
        if (end) *end = (char *)(k ? p + k : s);
        return !k ? 0 : word[0] == 'n' ? 0.0 / 0.0 : neg ? -1.0 / 0.0 : 1.0 / 0.0;
    }
    // The digits from the first that is not 0, and where the point is in them.
    const char *from = 0;
    int count = 0, exp = 0, any = 0, point = 0;
    u64 few = 0;
    for (;; p++) {
        if (*p == '.' && !point) { point = 1; continue; }
        if (*p < '0' || *p > '9') break;
        any = 1;
        if (point) exp--;
        if (!count && *p == '0') continue;
        if (!from) from = p;
        if (count < 19) few = few * 10 + (*p - '0');
        count++;
    }
    if (!any) { if (end) *end = (char *)s; return 0; }
    if ((*p | 32) == 'e') {
        const char *q = p + 1;
        int down = *q == '-', x = 0;
        if (down || *q == '+') q++;
        if (*q >= '0' && *q <= '9') {
            for (; *q >= '0' && *q <= '9'; q++) if (x < 100000) x = x * 10 + (*q - '0');
            exp += down ? -x : x;
            p = q;
        }
    }
    if (end) *end = (char *)p;
    if (!count || count + exp < -330) return neg ? -0.0 : 0.0;
    if (count + exp > 310) return neg ? -1.0 / 0.0 : 1.0 / 0.0;
    if (!small && count <= 19 && few >> 53 == 0 && exp >= -22 && exp <= 22) {
        // Both are exact, so the result is rounded only once.
        double ten = 1, by = 10;
        for (int k = exp < 0 ? -exp : exp; k; k >>= 1, by *= by) if (k & 1) ten *= by;
        v = exp < 0 ? (double)few / ten : (double)few * ten;
        return neg ? -v : v;
    }
    // More digits than this only say that there is something behind the last one.
    int most = count < 770 ? count : 770, k = 0;
    uint32_t space[2][((most + (exp < 0 ? -exp : exp)) * 10 / 3 + 128) / 32 + 3];
    O5Big a = {space[0]}, b = {space[1]};
    a.n = 0;
    for (const char *q = from; k < most; q++) if (*q != '.') { o5_big_mul(&a, 10, *q - '0'); k++; }
    if (count > most) { o5_big_mul(&a, 10, 1); exp += count - most - 1; }
    o5_big(&b, 1);
    o5_big_tens(exp > 0 ? &a : &b, exp > 0 ? exp : -exp);
    // The first 64 bits of a / b, of which the uppermost may be 0.
    int up = 63 - (o5_big_len(&a) - o5_big_len(&b));
    o5_big_shl(&a, up > 0 ? up : 0);
    o5_big_shl(&b, (up < 0 ? -up : 0) + 63);
    u64 m = 0;
    for (int i = 0; i < 64; i++) {
        m <<= 1;
        if (o5_big_cmp(&a, &b) >= 0) { o5_big_sub(&a, &a, &b); m |= 1; }
        o5_big_mul(&a, 2, 0);
    }
    int high = 63 - __builtin_clzll(m), e = high - up;
    int keep = e >= least ? bits : bits - (least - e), drop = high + 1 - keep;
    if (keep < 0) return neg ? -0.0 : 0.0;
    u64 half = 1ull << (drop - 1), rest = drop == 64 ? m : m & ((1ull << drop) - 1);
    m = drop == 64 ? 0 : m >> drop;
    if (rest > half || (rest == half && (a.n || m & 1))) m++;
    // A carry into the next power of two is right as it is.
    u64 out = e >= least ? ((u64)(e - least) << (bits - 1)) + m : m;
    if (small) v = out >= 0x7F800000 ? 1.0 / 0.0 : o5_unrawf((uint32_t)out);
    else v = out >= 0x7FFull << 52 ? 1.0 / 0.0 : o5_unraw(out);
    return neg ? -v : v;
}

// ---- Mathematics ----

double fabs(double x) { return __builtin_fabs(x); }
float fabsf(float x) { return __builtin_fabsf(x); }
O5_SEEN double trunc(double x) {
    u64 u = o5_raw(x);
    int e = (int)(u >> 52 & 2047) - 1023;
    return e >= 52 ? x : o5_unraw(e < 0 ? u & 1ull << 63 : u & ~((1ull << 52) - 1 >> e));
}
O5_SEEN double floor(double x) { double t = trunc(x); return t > x ? t - 1 : t; }
O5_SEEN double ceil(double x) { double t = trunc(x); return t < x ? t + 1 : t; }
O5_SEEN double round(double x) { double t = trunc(x); return fabs(x - t) >= .5 ? t + (x < 0 ? -1 : 1) : t; }
O5_SEEN float truncf(float x) {
    uint32_t u = o5_rawf(x);
    int e = (int)(u >> 23 & 255) - 127;
    return e >= 23 ? x : o5_unrawf(e < 0 ? u & 1u << 31 : u & ~((1u << 23) - 1 >> e));
}
O5_SEEN float floorf(float x) { float t = truncf(x); return t > x ? t - 1 : t; }
O5_SEEN float ceilf(float x) { float t = truncf(x); return t < x ? t + 1 : t; }
O5_SEEN float roundf(float x) { float t = truncf(x); return fabsf(x - t) >= .5f ? t + (x < 0 ? -1 : 1) : t; }

// The sign is that of `a`, and nothing is rounded.
O5_SEEN double fmod(double a, double b) {
    u64 x = o5_raw(a), y = o5_raw(b) << 1 >> 1, sign = x & 1ull << 63;
    x ^= sign;
    if (!y || x >= 0x7FFull << 52 || y > 0x7FFull << 52) return 0.0 / 0.0;
    if (x < y) return a;
    int e = x >> 52, f = y >> 52;
    u64 one = 1ull << 52;
    if (e) x = (x & (one - 1)) | one; else { e = __builtin_clzll(x) - 11; x <<= e; e = 1 - e; }
    if (f) y = (y & (one - 1)) | one; else { f = __builtin_clzll(y) - 11; y <<= f; f = 1 - f; }
    for (; e > f; e--) { if (x >= y) x -= y; x <<= 1; }
    if (x >= y) x -= y;
    if (!x) return o5_unraw(sign);
    int up = __builtin_clzll(x) - 11;
    x <<= up;
    e -= up;
    return o5_unraw(sign | (e > 0 ? (x - one) | (u64)e << 52 : x >> (1 - e)));
}
O5_SEEN float fmodf(float a, float b) { return (float)fmod(a, b); }

// One bit after the other, for processors that cannot do it.
O5_SEEN double sqrt(double x) {
    u64 u = o5_raw(x), q = 0, s = 0, one = 1ull << 52;
    if (x == 0 || u >= 0x7FFull << 52) return x == 0 || x > 0 ? x : 0.0 / 0.0;
    int e = u >> 52;
    if (e) u = (u & (one - 1)) | one; else { e = __builtin_clzll(u) - 11; u <<= e; e = 1 - e; }
    e -= 1023;
    if (e & 1) u <<= 1;
    u <<= 1;
    for (u64 r = one << 1; r; r >>= 1, u <<= 1) if (s + r <= u) { s += r; u -= s; s += r; q += r; }
    if (u) q += q & 1;
    return o5_unraw((q >> 1) + ((u64)((e >> 1) + 1022) << 52));
}
O5_SEEN float sqrtf(float x) {
    uint32_t u = o5_rawf(x), q = 0, s = 0, one = 1u << 23;
    if (x == 0 || u >= 0x7F800000) return x == 0 || x > 0 ? x : 0.0f / 0.0f;
    int e = u >> 23;
    if (e) u = (u & (one - 1)) | one; else { e = __builtin_clz(u) - 8; u <<= e; e = 1 - e; }
    e -= 127;
    if (e & 1) u <<= 1;
    u <<= 1;
    for (uint32_t r = one << 1; r; r >>= 1, u <<= 1) if (s + r <= u) { s += r; u -= s; s += r; q += r; }
    if (u) q += q & 1;
    return o5_unrawf((q >> 1) + ((uint32_t)((e >> 1) + 126) << 23));
}
// x * 2^n
static double o5_scale(double x, int n) {
    for (; n > 1023; n -= 1023) x *= 0x1p1023;
    // Not twice in the range where bits get lost.
    for (; n < -1022; n += 969) x *= 0x1p-969;
    return x * o5_unraw((u64)(n + 1023) << 52);
}

// Sums and products of two parts, which have twice as many digits together.
typedef struct { double h, l; } O5Two;
static O5Two o5_two_sum(double a, double b) { double s = a + b, t = s - a; return (O5Two){s, (a - (s - t)) + (b - t)}; }
static O5Two o5_two_mul(double a, double b) {
    double p = a * b, t = 134217729.0 * a, ah = t - (t - a), al = a - ah;
    t = 134217729.0 * b;
    double bh = t - (t - b), bl = b - bh;
    return (O5Two){p, ((ah * bh - p) + ah * bl + al * bh) + al * bl};
}
static O5Two o5_two_times(O5Two a, O5Two b) {
    O5Two p = o5_two_mul(a.h, b.h);
    return o5_two_sum(p.h, p.l + (a.h * b.l + a.l * b.h));
}

// log x for x > 0, with twice the digits.
static O5Two o5_log2x(double x) {
    int k = 0;
    if (x < 0x1p-1022) { x *= 0x1p54; k = -54; }
    u64 u = o5_raw(x);
    k += (int)(u >> 52) - 1023;
    u = (u & ((1ull << 52) - 1)) | 1023ull << 52;
    if (u > 0x3FF6A09E667F3BCDull) { u -= 1ull << 52; k++; }
    double m = o5_unraw(u);
    // log m = 2 (s + s^3/3 + s^5/5 + ...) for s = (m - 1) / (m + 1). The first two
    // parts are exact enough to make up for a large `k`.
    O5Two up = o5_two_sum(m, 1);
    double f = m - 1, q = f / up.h;
    O5Two p = o5_two_mul(q, up.h);
    O5Two s = o5_two_sum(q, ((f - p.h) - p.l - q * up.l) / up.h);
    double z = s.h * s.h;
    double t = z * (1.0 / 5 + z * (1.0 / 7 + z * (1.0 / 9 + z * (1.0 / 11 + z * (1.0 / 13 + z * (1.0 / 15 + z * (1.0 / 17 + z * (1.0 / 19 + z / 21))))))));
    O5Two w = o5_two_sum(0.33333333333333331483, t);
    w.l += 1.8503717077085942e-17;
    w = o5_two_times(o5_two_times(s, s), w);
    w = o5_two_times(s, w);
    O5Two r = o5_two_sum(s.h, w.h);
    r = o5_two_sum(2 * r.h, 2 * (r.l + s.l + w.l));
    O5Two n = o5_two_mul(k, 0.69314718055994528623);
    n.l += k * 2.3190468138462995584e-17;
    O5Two all = o5_two_sum(n.h, r.h);
    return o5_two_sum(all.h, all.l + n.l + r.l);
}
static double o5_no_log(double x) { return x == 0 ? -1.0 / 0.0 : x < 0 ? 0.0 / 0.0 : x; }
#define O5_LOGS(x) ((x) > 0 && (x) - (x) == 0)
double log(double x) { return O5_LOGS(x) ? o5_log2x(x).h : o5_no_log(x); }
double log2(double x) {
    if (!O5_LOGS(x)) return o5_no_log(x);
    return o5_two_times(o5_log2x(x), (O5Two){1.4426950408889633870, 2.0355273740931032980e-17}).h;
}
double log10(double x) {
    if (!O5_LOGS(x)) return o5_no_log(x);
    return o5_two_times(o5_log2x(x), (O5Two){0.43429448190325181667, 1.0983196502167650649e-17}).h;
}
// e^(h + l) * 2^up, where `l` is far below `h`.
static double o5_exp2x(double h, double l, int up) {
    if (h != h) return h;
    if (h > 720) return 1.0 / 0.0;
    if (h < -750) return 0;
    int k = (int)(h * 1.4426950408889633870 + (h < 0 ? -.5 : .5));
    double hi = h - k * 6.93147180369123816490e-01, lo = k * 1.90821492927058770002e-10 - l, r = hi - lo, t = r * r;
    double c = r - t * (1.66666666666666019037e-01 + t * (-2.77777777770155933842e-03 + t * (6.61375632143793436117e-05 + t * (-1.65339022054652515390e-06 + t * 4.13813679705723846039e-08))));
    return o5_scale(1 - ((lo - (r * c) / (2 - c)) - hi), k + up);
}
double exp(double x) { return o5_exp2x(x, 0, 0); }
double pow(double x, double y) {
    if (y == 0 || x == 1) return 1;
    if (x != x || y != y) return x + y;
    double most = fabs(y), way = 1;
    // Whole numbers for `y`, and odd ones, make a difference below 0.
    int whole = most >= 0x1p53 || trunc(y) == y, odd = whole && most < 0x1p53 && (i64)most & 1;
    double a = fabs(x);
    if (y - y != 0) return a == 1 ? 1 : (a > 1) == (y > 0) ? 1.0 / 0.0 : 0;
    if (odd && o5_raw(x) >> 63) way = -1;
    if (a == 0 || a - a != 0) return way * ((a == 0) == (y > 0) ? 0 : 1.0 / 0.0);
    if (x < 0 && !whole) return 0.0 / 0.0;
    O5Two g = o5_log2x(a);
    if (most > 1e300) return way * (a == 1 ? 1 : (g.h > 0) == (y > 0) ? 1.0 / 0.0 : 0);
    O5Two p = o5_two_mul(y, g.h);
    // Too large to be told apart from an infinite one.
    if (p.h > 1000 || p.h < -1000) return way * (p.h > 0 ? 1.0 / 0.0 : 0);
    return way * o5_exp2x(p.h, p.l + y * g.l, 0);
}
double cbrt(double x) {
    double a = fabs(x);
    if (a == 0 || a - a != 0) return x;
    int k = 0;
    if (a < 0x1p-1022) { a *= 0x1p54; k = -18; }
    if (a > 0x1p1000) { a *= 0x1p-54; k = 18; }
    double t = o5_unraw(o5_raw(a) / 3 + 0x2A9F7893782DA1CEull);
    // Each round has three times as many right digits.
    for (int i = 0; i < 3; i++) { double c = t * t * t; t *= (c + a + a) / (c + c + a); }
    // The last one with a remainder that is exact.
    O5Two q = o5_two_mul(t, t), c = o5_two_mul(q.h, t);
    t -= ((c.h - a) + (c.l + q.l * t)) / (3 * q.h);
    t = o5_scale(t, k);
    return x < 0 ? -t : t;
}
double sinh(double x) {
    double a = fabs(x), z = x * x;
    if (a < 1) return x + x * z * (1.0 / 6 + z * (1.0 / 120 + z * (1.0 / 5040 + z * (1.0 / 362880 + z * (1.0 / 39916800 + z * (1.0 / 6227020800 + z * (1.0 / 1307674368000 + z / 355687428096000)))))));
    double e = o5_exp2x(a, 0, -1), r = e - .25 / e;
    return x < 0 ? -r : r;
}
double cosh(double x) { double e = o5_exp2x(fabs(x), 0, -1); return e + .25 / e; }
double tanh(double x) {
    double a = fabs(x);
    if (a < 1) return sinh(x) / cosh(x);
    double r = a > 20 ? 1 : 1 - 2 / (exp(2 * a) + 1);
    return x < 0 ? -r : r;
}
double hypot(double x, double y) {
    x = fabs(x);
    y = fabs(y);
    if (x - x != 0 || y - y != 0) return x == 1.0 / 0.0 || y == 1.0 / 0.0 ? 1.0 / 0.0 : x + y;
    if (x < y) { double t = x; x = y; y = t; }
    if (x + y == x) return x;
    double by = x > 0x1p500 ? 0x1p-600 : y < 0x1p-450 ? 0x1p600 : 1;
    x *= by;
    y *= by;
    O5Two a = o5_two_mul(x, x), b = o5_two_mul(y, y), s = o5_two_sum(a.h, b.h);
    double r = __builtin_sqrt(s.h);
    O5Two q = o5_two_mul(r, r);
    r += ((s.h - q.h) - q.l + s.l + a.l + b.l) / (2 * r);
    return r / by;
}

// a * b + *more: gives the lower half, and the upper one in `more`.
#if defined __SIZEOF_INT128__ && UINTPTR_MAX > 0xFFFFFFFF
static u64 o5_mul_wide(u64 a, u64 b, u64 *more) {
    unsigned __int128 p = (unsigned __int128)a * b + *more;
    *more = (u64)(p >> 64);
    return (u64)p;
}
#else
__attribute__((noinline)) static u64 o5_mul_wide(u64 a, u64 b, u64 *more) {
    u64 al = (uint32_t)a, ah = a >> 32, bl = (uint32_t)b, bh = b >> 32;
    u64 l = al * bl, m = ah * bl + (l >> 32), k = al * bh + (uint32_t)m, r = k << 32 | (uint32_t)l;
    a = r + *more;
    *more = ah * bh + (m >> 32) + (k >> 32) + (a < r);
    return a;
}
#endif
// 2/pi, enough of it for the largest number there is, behind an empty word.
static const u64 o5_two_pi[] = {
    0, 0xA2F9836E4E441529, 0xFC2757D1F534DDC0, 0xDB6295993C439041, 0xFE5163ABDEBBC561,
    0xB7246E3A424DD2E0, 0x06492EEA09D1921C, 0xFE1DEB1CB129A73E, 0xE88235F52EBB4484, 0xE99C7026B45F7E41,
    0x3991D639835339F4, 0x9C845F8BBDF9283B, 0x1FF897FFDE05980F, 0xEF2F118B5A0A6D1F, 0x6D367ECF27CB09B7,
    0x4F463F669E5FEA2D, 0x7527BAC7EBE5F17B, 0x3D0739F78A5292EA, 0x6BFB5FB11F8D5D08, 0x56033046FC7B6BAB,
};
// `a` >= pi/4 without the quarters of a circle in it, whose count comes back, and
// what is left as a sum of two.
static int o5_quarters(double a, O5Two *r) {
    int n;
    if (a < 1647099) {
        n = (int)(a * 0.63661977236758138243 + .5);
        // Three parts of pi/2, the first two of 33 bits.
        *r = o5_two_sum(a - n * 1.57079632673412561417, -n * 6.07710050630396597660e-11);
        *r = o5_two_sum(r->h, r->l - n * 2.02226624879595063154e-21);
        if (fabs(r->h) > 0x1p-30) return n;
    }
    if (a - a != 0) { r->h = r->l = 0.0 / 0.0; return 0; }
    // Only 192 bits of 2/pi matter: those before give whole circles.
    u64 u = o5_raw(a), m = (u & ((1ull << 52) - 1)) | 1ull << 52, c = 0, p[3];
    int at = (int)(u >> 52) - 1075 + 62;
    for (int i = 3; i--;) {
        const u64 *t = o5_two_pi + at / 64 + i;
        p[i] = o5_mul_wide(m, t[0] << at % 64 | t[1] >> 1 >> (63 - at % 64), &c);
    }
    // Two bits in front of the point are left of the count, and the rest goes from -1/2 to 1/2.
    n = (int)((p[0] >> 61) + 1) >> 1;
    u64 h = p[0] << 2 | p[1] >> 62, l = p[1] << 2, sign = h & 1ull << 63;
    if (sign) { h = ~h; l = ~l; }
    int z = __builtin_clzll(h);
    h = h << z | l >> 1 >> (63 - z);
    // Times pi/8, which gives 126 bits: a `double` for the upper ones, and what that
    // leaves together with the next.
    u64 x = 0, y = 0;
    o5_mul_wide(l << z, 0x6487ED5110B4611A, &x);
    o5_mul_wide(h, 0x62633145C06E0E69, &y);
    x += y;
    l = o5_mul_wide(h, 0x6487ED5110B4611A, &x);
    double by = o5_unraw((u64)(1023 - 62 - z) << 52 | sign), v = (double)(i64)(x | 1);
    r->h = v * by;
    r->l = (double)(i64)((x - (u64)(i64)v) << 53 | l >> 11) * 0x1p-53 * by;
    return n;
}
static double o5_sin_of(double x, double y) {
    double z = x * x, w = z * z, v = z * x;
    double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * 2.75573137070700676789e-06) + z * w * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10);
    return x - ((z * (.5 * y - v * r) - y) + v * 1.66666666666666324348e-01);
}
static double o5_cos_of(double x, double y) {
    double z = x * x, w = z * z;
    double r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * 2.48015872894767294178e-05)) + w * w * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11));
    double h = .5 * z;
    w = 1 - h;
    return w + (((1 - w) - h) + (z * r - x * y));
}
// The sine for `n` quarters more.
static double o5_wave(double a, int n) {
    O5Two r = {a, 0};
    if (!(a < 0.785398)) n += o5_quarters(a, &r);
    double v = n & 1 ? o5_cos_of(r.h, r.l) : o5_sin_of(r.h, r.l);
    return n & 2 ? -v : v;
}
double sin(double x) { return fabs(x) < 0x1p-26 ? x : x < 0 ? -o5_wave(-x, 0) : o5_wave(x, 0); }
double cos(double x) { return o5_wave(fabs(x), 1); }
double tan(double x) {
    static const double t[] = {
        1.33333333333201242699e-01, 5.39682539762260521377e-02, 2.18694882948595424599e-02, 8.86323982359930005737e-03, 3.59207910759131235356e-03, 1.45620945432529025516e-03,
        5.88041240820264096874e-04, 2.46463134818469906812e-04, 7.81794442939557092300e-05, 7.14072491382608190305e-05, -1.85586374855275456654e-05, 2.59073051863633712884e-05,
    };
    double a = fabs(x), y = 0;
    int n = 0;
    if (a < 0x1p-26) return x;
    if (!(a < 0.785398)) { O5Two r; n = o5_quarters(a, &r); a = r.h; y = r.l; }
    int far = fabs(a) >= 0.6744, low = a < 0;
    if (far) {
        if (low) { a = -a; y = -y; }
        a = (7.85398163397448278999e-01 - a) + (3.06161699786838301793e-17 - y);
        y = 0;
    }
    double z = a * a, r = 0, s = z * a;
    for (int i = 11; i >= 0; i--) r = r * z + t[i];
    r = y + z * (s * r + y) + 3.33333333333334091986e-01 * s;
    double w = a + r, v;
    if (far) {
        double k = n & 1 ? -1 : 1;
        v = (low ? -1 : 1) * (k - 2 * (a - (w * w / (w + k) - r)));
    } else if (n & 1) {
        // -1 / (a + r), with a remainder.
        double h = o5_unraw(o5_raw(w) >> 32 << 32), q = -1 / w, g = o5_unraw(o5_raw(q) >> 32 << 32);
        v = g + q * (1 + g * h + g * (r - (h - a)));
    } else v = w;
    return x < 0 ? -v : v;
}
double atan(double x) {
    static const double hi[] = {4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};
    static const double lo[] = {2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};
    static const double t[] = {
        3.33333333333329318027e-01, -1.99999999998764832476e-01, 1.42857142725034663711e-01, -1.11111104054623557880e-01, 9.09088713343650656196e-02, -7.69187620504482999495e-02,
        6.66107313738753120669e-02, -5.83357013379057348645e-02, 4.97687799461593236017e-02, -3.65315727442169155270e-02, 1.62858201153657823623e-02,
    };
    double a = fabs(x);
    int k = -1;
    if (a >= 0x1p66) return x < 0 ? -hi[3] : hi[3];
    if (a < 0x1p-27 || x != x) return x;
    if (a >= 2.4375) { k = 3; a = -1 / a; }
    else if (a >= 1.1875) { k = 2; a = (a - 1.5) / (1 + 1.5 * a); }
    else if (a >= .6875) { k = 1; a = (a - 1) / (a + 1); }
    else if (a >= .4375) { k = 0; a = (2 * a - 1) / (2 + a); }
    double z = a * a, r = 0;
    for (int i = 10; i >= 0; i--) r = r * z + t[i];
    r *= z * a;
    r = k < 0 ? a - r : hi[k] - ((r - lo[k]) - a);
    return x < 0 ? -r : r;
}
double atan2(double y, double x) {
    if (x != x || y != y) return x + y;
    double a = fabs(x), b = fabs(y), r;
    int back = o5_raw(x) >> 63;
    if (b == 0) r = 0;
    else if (a == b && a - a != 0) r = 7.85398163397448278999e-01;
    // Too far apart, or infinite.
    else if (a == 0 || b / a > 0x1p60) { r = 1.57079632679489655800; back = 0; }
    else r = back && b / a < 0x1p-60 ? 0 : atan(b / a);
    if (back) r = 3.14159265358979311600 - (r - 1.22464679914735317720e-16);
    return o5_raw(y) >> 63 ? -r : r;
}
static double o5_arc(double z) {
    return z * (1.66666666666666657415e-01 + z * (-3.25565818622400915405e-01 + z * (2.01212532134862925881e-01 + z * (-4.00555345006794114027e-02 + z * (7.91534994289814532176e-04 + z * 3.47933107596021167570e-05)))))
        / (1 + z * (-2.40339491173441421878e+00 + z * (2.02094576023350569471e+00 + z * (-6.88283971605453293030e-01 + z * 7.70381505559019352791e-02))));
}
// acos a for .5 <= a <= 1, as a sum of two that is half of it.
static O5Two o5_arc_end(double a) {
    double z = (1 - a) * .5, s = __builtin_sqrt(z), h = o5_unraw(o5_raw(s) >> 32 << 32);
    return (O5Two){h, s == 0 ? 0 : (z - h * h) / (s + h) + o5_arc(z) * s};
}
double asin(double x) {
    double a = fabs(x), r;
    if (!(a <= 1)) return 0.0 / 0.0;
    if (a < 0x1p-26) return x;
    if (a < .5) return x + x * o5_arc(x * x);
    O5Two e = o5_arc_end(a);
    r = 7.85398163397448278999e-01 - 2 * e.h;
    r = 7.85398163397448278999e-01 - ((2 * e.l - 6.12323399573676603587e-17) - r);
    return x < 0 ? -r : r;
}
double acos(double x) {
    if (!(fabs(x) <= 1)) return 0.0 / 0.0;
    if (fabs(x) < .5) return 1.57079632679489655800 - (x - (6.12323399573676603587e-17 - x * o5_arc(x * x)));
    O5Two e = o5_arc_end(fabs(x));
    return x > 0 ? 2 * (e.h + e.l) : 3.14159265358979311600 - 2 * (e.h + (e.l - 6.12323399573676603587e-17));
}

// The same for `f32`, in its own numbers where that is worth it: many processors
// know only those.
static int o5_quartersf(float *a) {
    if (*a < 0.7853f) return 0;
    if (*a < 1600) {
        int n = (int)(*a * 0.63661977f + .5f);
        // pi/2 in three parts, the first two of 11 bits.
        float r = ((*a - n * 1.5703125f) - n * 4.837512969970703125e-4f) - n * 7.54978995489188216e-8f;
        if (fabsf(r) > 0x1p-6f) { *a = r; return n; }
    }
    O5Two r;
    int n = o5_quarters(*a, &r);
    *a = (float)r.h;
    return n;
}
static float o5_wavef(float a, int n) {
    n += o5_quartersf(&a);
    float z = a * a, v;
    if (n & 1) v = 1 - .5f * z + z * z * (4.166664568298827e-2f + z * (-1.388731625493765e-3f + z * 2.443315711809948e-5f));
    else v = a + a * z * (-1.6666654611e-1f + z * (8.3321608736e-3f + z * -1.9515295891e-4f));
    return n & 2 ? -v : v;
}
float sinf(float x) { return x == 0 ? x : x < 0 ? -o5_wavef(-x, 0) : o5_wavef(x, 0); }
float cosf(float x) { return o5_wavef(fabsf(x), 1); }
float tanf(float x) {
    float a = fabsf(x);
    if (x == 0) return x;
    int n = o5_quartersf(&a);
    float z = a * a;
    a += a * z * (3.33331568548e-1f + z * (1.33387994085e-1f + z * (5.34112807005e-2f + z * (2.44301354525e-2f + z * (3.11992232697e-3f + z * 9.38540185543e-3f)))));
    if (n & 1) a = -1 / a;
    return x < 0 ? -a : a;
}
float atanf(float x) {
    float a = fabsf(x), far = 0, z;
    if (x == 0) return x;
    if (a > 2.41421356f) { far = 1.57079633f; a = -1 / a; }
    else if (a > 0.41421356f) { far = 0.785398163f; a = (a - 1) / (a + 1); }
    z = a * a;
    a = far + (a + far * -2.7827534e-8f + a * z * (-3.33329491539e-1f + z * (1.99777106478e-1f + z * (-1.38776856032e-1f + z * 8.05374449538e-2f))));
    return x < 0 ? -a : a;
}
float atan2f(float y, float x) {
    if (x != x || y != y) return x + y;
    float a = fabsf(x), b = fabsf(y), r;
    if (b == 0) r = 0;
    else if (a == b) r = 0.785398163f;
    else r = b > a ? 1.57079633f - atanf(a / b) : atanf(b / a);
    if (o5_rawf(x) >> 31) r = 3.14159265f - (r + 8.74227766e-8f);
    return o5_rawf(y) >> 31 ? -r : r;
}
static float o5_arcf(float x) {
    float z = x * x;
    return x + x * z * (1.6666752422e-1f + z * (7.4953002686e-2f + z * (4.5470025998e-2f + z * (2.4181311049e-2f + z * 4.2163199048e-2f))));
}
float asinf(float x) {
    float a = fabsf(x);
    if (!(a <= 1)) return 0.0f / 0.0f;
    if (a <= .5f) return x == 0 ? x : o5_arcf(x);
    a = 1.57079633f - (2 * o5_arcf(__builtin_sqrtf(.5f * (1 - a))) + 4.37113883e-8f);
    return x < 0 ? -a : a;
}
float acosf(float x) {
    float a = fabsf(x);
    if (!(a <= 1)) return 0.0f / 0.0f;
    if (a <= .5f) return 1.57079633f - (o5_arcf(x) + 4.37113883e-8f);
    a = 2 * o5_arcf(__builtin_sqrtf(.5f * (1 - a)));
    return x < 0 ? 3.14159265f - a : a;
}
float expf(float x) {
    if (x != x) return x;
    if (x > 88.7228394f) return 1.0f / 0.0f;
    if (x < -104) return 0;
    int k = (int)(x * 1.44269504f + (x < 0 ? -.5f : .5f));
    x = (x - k * 0.693359375f) - k * -2.12194440e-4f;
    float v = 1 + (x + x * x * (5.0000001201e-1f + x * (1.6666665459e-1f + x * (4.1665795894e-2f + x * (8.3334519073e-3f + x * (1.3981999507e-3f + x * 1.9875691500e-4f))))));
    if (k > 127) { v *= 2; k--; }
    if (k < -126) return v * o5_unrawf((uint32_t)(k + 252) << 23) * 0x1p-125f;
    return v * o5_unrawf((uint32_t)(k + 127) << 23);
}
float logf(float x) {
    if (!O5_LOGS(x)) return x == 0 ? -1.0f / 0.0f : x < 0 ? 0.0f / 0.0f : x;
    int k = 0;
    if (x < 0x1p-126f) { x *= 0x1p24f; k = -24; }
    uint32_t u = o5_rawf(x);
    k += (int)(u >> 23) - 127;
    u = (u & 0x7FFFFF) | 0x3F800000;
    if (u > 0x3FB504F3) { u -= 1 << 23; k++; }
    x = o5_unrawf(u) - 1;
    float z = x * x;
    float v = x * z * (3.3333331174e-1f + x * (-2.4999993993e-1f + x * (2.0000714765e-1f + x * (-1.6668057665e-1f + x * (1.4249322787e-1f + x * (-1.2420140846e-1f + x * (1.1676998740e-1f + x * (-1.1514610310e-1f + x * 7.0376836292e-2f))))))));
    return x + (v - k * 2.12194440e-4f - .5f * z) + k * 0.693359375f;
}
// The logarithm to the base 2, with half as many digits more as an `f32` has.
static double o5_logd(float x) {
    int k = 0;
    if (x < 0x1p-126f) { x *= 0x1p24f; k = -24; }
    uint32_t u = o5_rawf(x);
    k += (int)(u >> 23) - 127;
    u = (u & 0x7FFFFF) | 0x3F800000;
    if (u > 0x3FB504F3) { u -= 1 << 23; k++; }
    double m = o5_unrawf(u), s = (m - 1) / (m + 1), z = s * s;
    return k + s * (2.88539008177792681 + z * (0.96179669392597560 + z * (0.57707801635558536 + z * (0.41219858311113240 + z * (0.32059889797532520 + z * (0.26230818925253880 + z * 0.22195308321368668))))));
}
float log2f(float x) { return O5_LOGS(x) ? (float)o5_logd(x) : logf(x); }
float log10f(float x) { return O5_LOGS(x) ? (float)(o5_logd(x) * 0.30102999566398120) : logf(x); }
float powf(float x, float y) {
    if (y == 0 || x == 1) return 1;
    float a = fabsf(x), most = fabsf(y);
    // What is not an ordinary number on either side has rules of its own.
    if (a == 0 || !(a - a == 0) || !(most - most == 0)) return (float)pow(x, y);
    int whole = most >= 0x1p24f || truncf(y) == y;
    if (x < 0 && !whole) return 0.0f / 0.0f;
    double p = y * o5_logd(a);
    float v;
    if (p > 129) v = 1.0f / 0.0f;
    else if (p < -151) v = 0;
    else {
        int k = (int)(p + (p < 0 ? -.5 : .5));
        double r = (p - k) * 0.69314718055994531;
        r = 1 + r * (1 + r * (1.0 / 2 + r * (1.0 / 6 + r * (1.0 / 24 + r * (1.0 / 120 + r * (1.0 / 720 + r * (1.0 / 5040 + r / 40320)))))));
        v = (float)(r * o5_unraw((u64)(k + 1023) << 52));
    }
    return x < 0 && most < 0x1p24f && (int)most & 1 ? -v : v;
}
float hypotf(float x, float y) {
    x = fabsf(x);
    y = fabsf(y);
    if (x - x != 0 || y - y != 0) return x == 1.0f / 0.0f || y == 1.0f / 0.0f ? 1.0f / 0.0f : x + y;
    if (x < y) { float t = x; x = y; y = t; }
    if (x + y == x) return x;
    y /= x;
    return x * __builtin_sqrtf(1 + y * y);
}
float cbrtf(float x) { return (float)cbrt(x); }
float sinhf(float x) { return (float)sinh(x); }
float coshf(float x) { return (float)cosh(x); }
float tanhf(float x) { return (float)tanh(x); }
