// What std.snd needs: the voices, which are mixed here, and for each system a part that
// brings them to the speakers. A program gets this file only if it makes a sound, and only
// those parts of it that it uses. `o5s run` has all of them.
//
// Nothing here fails and nothing waits. Without a sound server the voices go on by the
// clock, and nobody hears them.
#ifndef O5_SND
#define O5_SND

enum { SND_RATE = 44100, SND_VOICES = 32, SND_MOST = SND_RATE / 2 };

// ---- What a program uses ----

#if !defined O5_WAVES || defined O5_HAS_snd_play
#define SND_TUNES
#endif
#if !defined O5_WAVES || defined O5_HAS_snd_samples
#define SND_LISTS
#endif
#if !defined O5_WAVES || defined O5_HAS_snd_stop
#define SND_STOPS
#endif
#if !defined O5_WAVES || defined O5_HAS_snd_playing
#define SND_ASKS
#endif
#if !defined O5_WAVES || defined O5_HAS_snd_volume
#define SND_LOUDER
#endif
#if !defined O5_WAVES || defined O5_HAS_snd_take
#define SND_TAKES
#endif
// The waves of tones and tunes, one bit for each. The compiler knows which ones a program
// names, see `sounds` in bare.o5s; 0 if it makes neither. With O5_TUNES_STAY all of its tunes
// are texts that nobody frees, so that no copy is needed.
enum { SND_SINE = 1, SND_SQUARE = 2, SND_TRIANGLE = 4, SND_SAW = 8, SND_NOISE = 16 };
#ifndef O5_WAVES
#define O5_WAVES 31
#endif
// Whether the wave of `v` is this one, and what says so: the second letter is another one in
// each of the names. Nobody has to look when there is only one.
#if O5_WAVES & (O5_WAVES - 1)
#define SND_KINDS
#define SND_IS(v, kind, letter) (O5_WAVES & (kind) && (v)->wave == (letter))
#define SND_KIND(name) (((O5Str *)(name))->n > 1 ? ((O5Str *)(name))->b[1] : 0)
#define SND_WAVE(v, letter) (v)->wave = (letter)
#else
#define SND_IS(v, kind, letter) (O5_WAVES == (kind))
#define SND_KIND(name) 0
#define SND_WAVE(v, letter) (void)(letter)
#endif

// As small as possible: the old floating point unit has a sine and short instructions, and
// numbers of 16 bits are kept within their bounds by one that takes no constant.
#if defined O5_BARE && defined __OPTIMIZE_SIZE__ && defined __x86_64__ && !defined __clang__
#define SND_TIGHT
#define SND_FPU __attribute__((target("fpmath=387")))
typedef float SndReal;
typedef int32_t SndBits;
#else
#define SND_FPU
typedef double SndReal;
typedef i64 SndBits;
#endif
// The bits of a number, which as a whole number is shorter to hand over.
#define SND_BITS(x) (((union { SndReal x_; SndBits bits; }){(x)}).bits)
#if defined SND_TIGHT && !defined SND_TAKES
typedef int16_t SndSample;
enum { SND_ONE = 32767 };
#else
typedef float SndSample;
enum { SND_ONE = 1 };
#endif

// How far `at` goes in one turn of the wave.
#if defined SND_TIGHT && O5_WAVES == 1
#define SND_TURN (2 * 3.14159265358979323846)
#else
#define SND_TURN 2
#endif

// ---- Everything that is known ----

enum {
    // For how many samples a sound comes in and goes out, so that it does not crack: 5 ms.
    SND_SOFT = 220,
    // How often silence goes out behind the last sound, since some servers only play what
    // fills a whole block, and a mark for a sound that no server has been asked for yet.
    SND_TAIL = 16, SND_NEW = 64,
};
// How many samples something goes on for. Notes and lists end between two of them.
#if defined SND_TUNES || defined SND_LISTS
typedef double SndLeft;
#define SND_OWN(v) ((v)->own != 0)
#if !defined O5_TUNES_STAY
#define SND_COPY(v) 1
#elif defined SND_LISTS
#define SND_COPY(v) (v)->n
#else
#define SND_COPY(v) 0
#endif
#else
typedef i64 SndLeft;
#define SND_OWN(v) 0
#endif
// The same for a tone, where a whole number is shorter.
#ifdef SND_TIGHT
typedef i64 SndLong;
#else
typedef SndLeft SndLong;
#endif
#ifdef SND_STOPS
#define SND_OUT(v) (v)->out
#else
#define SND_OUT(v) 0
#endif
// One that has nothing left and nothing of its own is free.
typedef struct SndVoice {
    SndLeft left;
    // The place in the wave or in the list.
    double at;
    // How loud it is for each sample that is left, and what each adds to `at`: `by`, and
    // `bend` for each that is left. Behind it the same as whole numbers, see SND_BITS.
    union { struct { SndReal fall, by, bend; }; struct { SndBits fall, by, bend; } bits; };
    // How far it has come in, up to SND_SOFT.
    int in;
#if O5_WAVES & 16
    SndReal noise;
#endif
#ifdef SND_KINDS
    u8 wave;
#endif
#ifdef SND_STOPS
    // It only goes out any more.
    u8 out;
#endif
#if defined SND_STOPS || defined SND_ASKS
    // What the program calls it by.
    i64 id;
#endif
#if defined SND_TUNES || defined SND_LISTS
    // The notes or the list, mostly as its own copy, and whether that begins again at its end.
    void *own;
    i64 loop;
#endif
#ifdef SND_LISTS
    // How long the list is. 0: it is none.
    i64 n;
#endif
#ifdef SND_TUNES
    const char *next;
    union { struct { SndReal beat, volume; }; struct { SndBits beat, volume; } tune_bits; };
    int octave;
#endif
} SndVoice;
typedef struct {
    // The server, or 0 without one.
    i64 on;
    // How many samples it has asked for and not got.
    int owed;
    // When `snd_update` was called last, in samples, how long it takes from one time to the
    // next, and the same as far as it matters.
    uint32_t last;
    int gap, slow;
    // When there was something to do last.
    uint32_t heard;
    // How often something goes out, at least.
    int left;
    SndVoice voices[SND_VOICES];
    // Behind the last voice that was ever used.
    SndVoice *end;
    i64 ids;
    // How much is taken off from all that is heard, and how much shall be.
    double less, lower;
    int busy;
} Snd;
static Snd snd_all;
// `a` is where all of that is. With its address in a register the instructions are shorter.
#ifdef SND_TIGHT
#define SND_ALL(a) Snd *a = &snd_all; __asm__("" : "+r"(a))
#define SND_KEEP(x) __asm__("" : "+r"(x))
#define SND_AGAIN(x) __asm__("" : "+m"(x))
// `x` times a whole number that is in memory.
#define SND_TIMES(x, n) ({ double x_ = (x); __asm__("fimull %1" : "+t"(x_) : "m"(n)); x_; })
#define SND_END(a) ((a)->voices + SND_VOICES)
#else
#define SND_ALL(a) Snd *a = &snd_all
#define SND_KEEP(x) (void)0
#define SND_AGAIN(x) (void)0
#define SND_TIMES(x, n) ((x) * (n))
#define SND_END(a) (a)->end
#endif
// What goes out, with room in front for what a system wants to say about it.
#if defined O5_BARE && !defined O5_HAS_sys_set_env
enum { SND_GIVEN = 1, SND_ROOM = 1 << 17 };
#else
enum { SND_GIVEN = 0, SND_ROOM = SND_MOST };
#endif
static struct { uint32_t head[5]; SndSample s[SND_ROOM]; } snd_out;
static int snd_least(int a, int b) { return a < b ? a : b; }

// ---- The way to the speakers ----

// Each of them has these four, which give 0 when there is nobody any more, and all count
// in samples:
//     snd_open(a)      begins, and sets `on`
//     snd_hear(a)      sets `owed`, so that SND_AHEAD samples are ready
//     snd_send(a, n)   takes the first `n` of `snd_out`
//     snd_close(a)     ends
#ifdef __linux__
// PulseAudio, or PipeWire in its place, by its socket and in version 8 of its protocol.
// All numbers there have the highest byte first.
#ifdef O5_BARE
#define snd_socket(kind) o5_kernel3(41, 1, kind, 0)
#define snd_connect(fd, to, n) o5_kernel3(42, fd, (i64)(to), n)
#define snd_put(fd, p, n) o5_kernel(44, fd, (i64)(p), n, 0x4000, 0, 0)
#define snd_look(fd, p, n) o5_kernel(45, fd, (i64)(p), n, 2, 0, 0)
#define snd_get(fd, p, n) o5_kernel3(SYS_READ, fd, (i64)(p), n)
#define snd_file(path) o5_kernel3(2, (i64)(path), 0, 0)
#define snd_shut(fd) o5_kernel1(SYS_CLOSE, fd)
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#define snd_socket(kind) socket(1, kind | SOCK_CLOEXEC, 0)
#define snd_connect(fd, to, n) connect(fd, (void *)(to), n)
// Without a signal when nobody is there any more, which would end the program.
#define snd_put(fd, p, n) send(fd, p, n, MSG_NOSIGNAL)
// The same bytes come again with the next call.
#define snd_look(fd, p, n) recv(fd, p, n, MSG_PEEK)
#define snd_get(fd, p, n) read(fd, p, n)
#define snd_file(path) open(path, O_RDONLY | O_CLOEXEC)
#define snd_shut(fd) close(fd)
#endif
// 50 ms, as it says below.
enum { SND_AHEAD = SND_RATE / 20 };
INL void snd_close(Snd *a) { snd_shut(a->on); }
// Puts what the environment has as `name` and `rest` together. No path is longer than 4096,
// and one that is cut off there leads nowhere. What Linux gives a program is no longer than
// 128 KB, and there is room for that.
static void snd_path(char *to, const char *name, const char *rest) {
    const char *s = getenv(name), *end = to + 4096;
    if (s) while (*s && (SND_GIVEN || to < end)) *to++ = *s++;
    while ((*to++ = *rest++)) {}
}
INL int snd_open(Snd *a) {
    // Who we are, in front of a key of 256 bytes.
    static const char hello[] = "\0\0\1\x14\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\x08" "L\0\0\0\0" "L\0\0\0\x08" "x\0\0\1";
    // A name, and a stream of samples: of no special size at most, 50 ms of it ready, and
    // after silence it goes on as soon as there is anything. With 0 there the server would
    // not wait, and what comes later would lie in the past.
    static const char stream[] =
        "\0\0\0\x14\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\x09" "L\0\0\0\1" "tO5Script\0"
        "\0\0\0\x41\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\3" "L\0\0\0\2" "tsound\0"
#if defined SND_TIGHT && !defined SND_TAKES
        "a\3\1\0\0\xAC\x44" "m\1\0" "L\xFF\xFF\xFF\xFF" "N" "L\xFF\xFF\xFF\xFF" "0" "L\0\0\x11\x3A" "L\0\0\0\2"
#else
        "a\5\1\0\0\xAC\x44" "m\1\0" "L\xFF\xFF\xFF\xFF" "N" "L\xFF\xFF\xFF\xFF" "0" "L\0\0\x22\x74" "L\0\0\0\4"
#endif
        "L\xFF\xFF\xFF\xFF" "L\0\0\0\0" "v\1\0\1\0";
    char *b = (char *)snd_out.s;
    SND_KEEP(b);
    // One that never waits. What fails here has the next one fail as well.
    i64 fd = a->on = snd_socket(1 | 04000);
    a->owed = 0;
    *(uint16_t *)b = 1;
    snd_path(b + 2, "XDG_RUNTIME_DIR", "/pulse/native");
    snd_connect(fd, b, 110);
    // Only a server of somebody else looks at the key.
    snd_path(b, "HOME", "/.config/pulse/cookie");
    i64 key = snd_file(b);
    snd_get(key, b, 256);
    snd_shut(key);
    // The zero at the end of a C text belongs to both of these.
    snd_put(fd, hello, sizeof hello);
    snd_put(fd, b, 256);
    return snd_put(fd, stream, sizeof stream) == sizeof stream;
}
INL int snd_hear(Snd *a) {
    u8 *m = (u8 *)snd_out.s;
    SND_KEEP(m);
    for (;;) {
        // A message has 20 bytes, of which the first 4 say how many follow. None that it
        // sends to us has more than 255, and one that is not complete stays where it is.
        i64 r = snd_look(a->on, m, 999);
        int n = 20 + m[3];
        if (r < n) return r != 0;
        snd_get(a->on, m, n);
        // How many bytes it wants comes last in all messages that ask for some. In others
        // there is a number that is too small to matter.
        uint32_t x;
        memcpy(&x, m + n - 4, 4);
        a->owed += __builtin_bswap32(x) / sizeof(SndSample);
    }
}
INL int snd_send(Snd *a, int n) {
    int size = n * sizeof(SndSample), all = size + sizeof snd_out.head;
    // The rest of it is 0: the first stream, and right behind what came before.
    snd_out.head[0] = __builtin_bswap32(size);
    return snd_put(a->on, &snd_out, all) == all;
}
#elif defined _WIN32
// `waveOut`. Its library is only loaded when there is something to hear, so that no program
// has to be linked to it. These are the structs of its header.
typedef struct { uint16_t kind, channels; uint32_t rate, bytes; uint16_t block, bits, more; } SndFormat;
typedef struct { void *data; uint32_t size, got; uintptr_t user; volatile uint32_t flags; uint32_t loops; void *next; uintptr_t rest; } SndBlock;
typedef unsigned (WINAPI *SndCall)(void *, SndBlock *, unsigned);
// It is less even than others, so this has to be more: 80 ms.
enum { SND_AHEAD = SND_RATE / 100 * 8, SND_BLOCK = 512, SND_BLOCKS = 128 };
static SndBlock snd_blocks[SND_BLOCKS];
static SndSample snd_room[SND_BLOCKS][SND_BLOCK];
static void *snd_to;
static SndCall snd_ready, snd_write;
static int snd_open(Snd *a) {
    HMODULE lib = LoadLibraryA("winmm.dll");
    unsigned (WINAPI *open)(void **, unsigned, const SndFormat *, uintptr_t, uintptr_t, uint32_t) = lib ? (void *)GetProcAddress(lib, "waveOutOpen") : 0;
    if (!open) return 0;
    snd_ready = (SndCall)(void *)GetProcAddress(lib, "waveOutPrepareHeader");
    snd_write = (SndCall)(void *)GetProcAddress(lib, "waveOutWrite");
    // One channel, to whatever the user listens to: whole numbers are 1, and `float`s 3.
    enum { SIZE = sizeof(SndSample) };
    static const SndFormat how = {SIZE == 2 ? 1 : 3, 1, SND_RATE, SND_RATE * SIZE, SIZE, SIZE * 8, 0};
    a->on = snd_ready && snd_write && !open(&snd_to, -1, &how, 0, 0, 0);
    return a->on;
}
// What it has got and not played yet: 16 is the mark for that.
static int snd_waits(const SndBlock *b) { return b->flags & 16; }
static int snd_hear(Snd *a) {
    a->owed = SND_AHEAD;
    for (int i = 0; i < SND_BLOCKS; i++) if (snd_waits(&snd_blocks[i])) a->owed -= snd_blocks[i].size / sizeof(SndSample);
    return 1;
}
static int snd_send(Snd *a, int n) {
    (void)a;
    int good = 1;
    const SndSample *from = snd_out.s;
    for (int i = 0; n > 0 && i < SND_BLOCKS; i++) {
        SndBlock *b = &snd_blocks[i];
        if (snd_waits(b)) continue;
        int size = n < SND_BLOCK ? n : SND_BLOCK;
        memcpy(snd_room[i], from, size * sizeof *from);
        from += size;
        n -= size;
        // The mark for being ready stays, and is good for the whole block.
        if (!b->data) { b->data = snd_room[i]; b->size = sizeof snd_room[i]; snd_ready(snd_to, b, sizeof *b); }
        b->size = size * sizeof *from;
        if (snd_write(snd_to, b, sizeof *b)) good = 0;
    }
    return good;
}
// What waits there may still be read, so nothing is taken away.
static void snd_close(Snd *a) { (void)a; }
#elif defined __wasi__ && defined WIN_KEYS
// A page, which has a window as well: see page.html. It plays what it gets behind all that
// came before, and says how much of that nobody has heard yet.
__attribute__((import_module("env"), import_name("o5_sound"))) int snd_page(const float *from, int n);
enum { SND_AHEAD = SND_RATE / 20 };
static int snd_open(Snd *a) { a->on = 1; return 1; }
static int snd_hear(Snd *a) { a->owed = SND_AHEAD - snd_page(0, 0); return 1; }
static int snd_send(Snd *a, int n) { (void)a; snd_page(snd_out.s, n); return 1; }
static void snd_close(Snd *a) { (void)a; }
#else
// Silence.
enum { SND_AHEAD = SND_RATE / 20 };
static int snd_open(Snd *a) { (void)a; return 0; }
static int snd_hear(Snd *a) { (void)a; return 0; }
static int snd_send(Snd *a, int n) { (void)a; (void)n; return 0; }
static void snd_close(Snd *a) { (void)a; }
#endif

// ---- Tunes and lists ----

#if defined O5_BARE && !defined o5_hold
#define o5_hold(lock) (void)0
#define o5_let_go(lock) (void)0
#endif

#ifdef O5_GROWS
// The heap has become larger, and all copies are `by` bytes further on.
UNUSED static void snd_moved(up by) {
#if defined SND_TUNES || defined SND_LISTS
    for (SndVoice *v = snd_all.voices; v < snd_all.voices + SND_VOICES; v++)
        if (v->own && SND_COPY(v)) {
            v->own = (u8 *)v->own + by;
#ifdef SND_TUNES
            if (v->next) v->next += by;
#endif
        }
#endif
}
#endif

// Between `lo` and `hi`, also what is no number.
static double snd_fit(double x, double lo, double hi) { return x > lo ? x < hi ? x : hi : lo; }

#ifdef SND_TUNES
// The next note of a tune, or 0 at its end: a letter with `#` or `b`, the octave if it is
// another one than before, and behind a `:` for how many beats. Anything else is a rest.
static int snd_note(SndVoice *v) {
    const char *s = v->next;
    for (int again = 0; ; again = 1) {
        while (*s && ((u8)*s <= ' ' || *s == '|')) s++;
        if (*s) break;
        if (again || !v->loop) return 0;
        s = v->own;
        v->octave = 4;
    }
    uint32_t k = (*s | 32) - 'a';
    double loud = 0;
    if (k < 7) {
        // How far above a `c` each of them is.
        int up = "\11\13\0\2\4\5\7"[k];
        s++;
        if (*s == '#') up++, s++; else if (*s == 'b') up--, s++;
        if ((u8)(*s - '0') < 10) v->octave = *s++ - '0';
        // From the `c` in octave 0.
        double by = 16.351597831287414 * SND_TURN / SND_RATE;
        for (up += v->octave * 12; up > 0; up--) by *= 1.0594630943592953;
        v->by = by;
        loud = v->volume;
    }
    double beats = 0, part = 0;
    for (; (u8)*s > ' ' && *s != ':'; s++) {}
    for (; (u8)*s > ' '; s++) {
        if (*s == '.') part = 1;
        else if ((u8)(*s - '0') < 10) beats = beats * 10 + *s - '0', part *= 10;
    }
    if (part) beats /= part;
    v->next = s;
    v->left += snd_fit((beats ? beats : 1) * v->beat, SND_RATE / 1000, 1e15);
    v->fall = loud / v->left;
    v->at = 0;
    v->in = -1;
    return 1;
}
#endif
#if defined SND_TUNES || defined SND_LISTS
// What comes when nothing is left of a voice: 0 if it is over.
static int snd_more(SndVoice *v) {
    int more = 0;
    if (!v->own) return 0;
#ifdef SND_LISTS
    if (v->n && v->loop && !SND_OUT(v)) {
        v->at = 0;
        v->left += v->n / v->by;
        more = 1;
    }
#endif
#ifdef SND_TUNES
    if (v->next && !SND_OUT(v)) more = snd_note(v);
#endif
    if (!more) {
        if (SND_COPY(v)) free(v->own);
        v->own = 0;
    }
    return more;
}
#else
#define snd_more(v) 0
#endif

// ---- Mixing sound ----

// The next of a wave, as loud as it is by now.
INL SND_FPU double snd_wave(SndVoice *v) {
    double x = v->at, y;
    v->at += v->by + v->bend * v->left;
#if defined SND_TIGHT && O5_WAVES == 1
    __asm__("fsin" : "=t"(y) : "0"(x));
#else
    double high = __builtin_fabs(x);
    if (SND_IS(v, SND_SQUARE, 'q')) y = x < 0 ? 1 : -1;
    else if (SND_IS(v, SND_TRIANGLE, 'r')) y = 2 * high - 1;
    else if (SND_IS(v, SND_SAW, 'a')) y = x;
#if O5_WAVES & 16
    else if (SND_IS(v, SND_NOISE, 'o')) y = v->noise;
#endif
    // Two parabolas, and then nearly what a sine is.
    else { y = 4 * x * (1 - high); y *= .775 + .225 * __builtin_fabs(y); }
    if (v->at >= 1) {
        v->at -= 2;
#if O5_WAVES & 16
        static uint32_t any;
        any = any * 1664525 + 1013904223;
        v->noise = (int)any * 0x1p-31;
#endif
    }
#endif
    return y * v->fall * v->left;
}
#ifdef SND_LISTS
// The next of a list, which has its volume already.
INL SND_FPU double snd_sample(SndVoice *v) {
    i64 i = v->at;
    v->at += v->by;
    return ((double *)v->own)[i < v->n ? i : v->n - 1];
}
#define SND_NEXT(v) (!O5_WAVES || (v)->n ? snd_sample(v) : snd_wave(v))
#else
#define SND_NEXT(v) snd_wave(v)
#endif
// Puts the next `n` samples of all voices together, at least one.
static SND_FPU void snd_mix(SndSample *to, i64 n) {
    SND_ALL(a);
#ifdef SND_LOUDER
    double less = a->less;
#endif
    do {
        double s = 0;
        SndVoice *v = a->voices;
        do {
            if (SND_OUT(v) && --v->in <= 0) v->left = 0;
            if (v->left <= 0 && !snd_more(v)) continue;
            SND_AGAIN(v->left);
            if (!SND_OUT(v) && v->in != SND_SOFT) v->in++;
            s += SND_TIMES(SND_NEXT(v), v->in);
            v->left--;
            a->left = SND_TAIL;
        } while (++v < SND_END(a));
#ifdef SND_LOUDER
        // A jump in the volume would be heard.
        less += (a->lower - less) * .002;
        s *= 1 - less;
#endif
#if defined SND_TIGHT && !defined SND_TAKES
        typedef int V __attribute__((vector_size(16)));
        int i;
        __asm__("fistpl %0" : "=m"(i) : "t"(s) : "st");
        V x = {i};
        *(int *)to++ = ((V)__builtin_ia32_packssdw128(x, x))[0];
#else
        *to++ = s > -1 ? s < 1 ? s : 1 : -1;
#endif
        SND_KEEP(to);
    } while (--n > 0);
#ifdef SND_LOUDER
    a->less = less;
#endif
}

// One round of all that goes on: 0 if there is nobody any more who plays it. So many samples
// `more` than SND_AHEAD have to be ready.
INL int snd_round(Snd *a, uint32_t now, int gap, int more) {
    if (a->on) {
        if (!snd_hear(a)) return 0;
    } else {
        a->heard = now;
        a->owed += gap;
        if (a->left > SND_TAIL) {
#ifdef SND_ASKS
            // Before it there was silence, and that does not count.
            if (a->left == SND_NEW) a->owed = 0;
#endif
            a->left = SND_TAIL;
            // It looks for the server there.
            o5_hold(&o5_in_env);
            int good = snd_open(a);
            o5_let_go(&o5_in_env);
            return good;
        }
    }
    int n = snd_least((more > 0 ? more : 0) + a->owed, SND_MOST);
    // It sleeps, or its speakers are gone.
    if (n <= 0) return (int)(now - a->heard) < 2 * SND_RATE;
    a->heard = now;
    a->owed -= n;
    a->left--;
    snd_mix(snd_out.s, n);
    return !a->on || snd_send(a, n);
}

// ---- Starting and ending sounds ----

UNUSED static void snd_update(O5 *c) {
    SND_ALL(a);
    o5_hold(&snd_all.busy);
    uint32_t now = (i64)(o5_clock(c) * SND_RATE);
    int was = a->gap, gap = now - a->last;
    a->last = now;
    a->gap = gap;
    // One that comes late is nothing yet, but after two of them more has to be ready.
    was = snd_least(snd_least(gap, was), SND_MOST / 2);
    int slow = a->slow - 100;
    a->slow = slow = slow > was ? slow : was;
    if (a->left && !snd_round(a, now, gap, slow * 2 - SND_AHEAD)) {
        snd_close(a);
        a->on = 0;
    }
    o5_let_go(&snd_all.busy);
}
// A voice that nobody uses, or 0 if so many are too much to be heard anyway.
static SndVoice *snd_voice(Snd *a) {
    SndVoice *v = a->voices;
    while (v->left > 0 || SND_OWN(v)) if (++v == a->voices + SND_VOICES) return 0;
#ifndef SND_TIGHT
    if (a->end <= v) a->end = v + 1;
#endif
#ifndef o5_each_frame
    o5_each_frame = snd_update;
#endif
#if defined SND_TUNES || defined SND_LISTS
    memset(v, 0, sizeof *v);
#else
    v->at = v->in = 0;
#ifdef SND_STOPS
    v->out = 0;
#endif
#endif
    a->left |= SND_NEW;
    a->ids++;
#if defined SND_STOPS || defined SND_ASKS
    v->id = a->ids;
#endif
    return v;
}
static double snd_pitch(double hz) { return snd_fit(hz, 0, SND_RATE) * SND_TURN / SND_RATE; }
// `fall`, `by` and `bend` as whole numbers with the same bits, see SND_BITS.
static i64 snd_begin(SndLong left, SndBits fall, SndBits by, SndBits bend, int wave) {
    SND_ALL(a);
    o5_hold(&snd_all.busy);
    SndVoice *v = snd_voice(a);
    if (v) {
        v->left = left;
        v->bits.fall = fall;
        v->bits.by = by;
        v->bits.bend = bend;
        SND_WAVE(v, wave);
    }
    i64 id = v ? a->ids : 0;
    o5_let_go(&snd_all.busy);
    return id;
}
INL i64 snd_slide(double from, double to, double seconds, double volume, void *wave) {
    // One without an end goes on for longer than anybody lives, and that slowly it slides.
    double left = snd_fit(seconds * SND_RATE, 0, 1e15);
    if (left <= 0) return 0;
    return snd_begin(left, SND_BITS(snd_fit(volume, 0, 1) * SND_ONE / SND_SOFT / left), SND_BITS(snd_pitch(to)),
        SND_BITS((snd_pitch(from) - snd_pitch(to)) / left), SND_KIND(wave));
}
UNUSED static i64 snd_any_tone(double from, double to, double seconds, double volume, void *wave) { return snd_slide(from, to, seconds, volume, wave); }
UNUSED INL i64 snd_tone(O5 *c, double from, double to, double seconds, double volume, void *wave) {
    (void)c;
#ifdef SND_TIGHT
    // The C compiler works out what it can, and then only a few whole numbers are left.
    if (__builtin_constant_p(from + to + seconds + volume)) return snd_slide(from, to, seconds, volume, wave);
#endif
    return snd_any_tone(from, to, seconds, volume, wave);
}
#ifdef SND_TUNES
static i64 snd_tune(O5Str *s, SndBits beat, SndBits volume, int wave, i64 loop) {
    SND_ALL(a);
#ifdef O5_TUNES_STAY
    char *own = (char *)s->b;
#else
    // This can fail, so it comes before the lock.
    char *own = memcpy(o5_space(0, s->n + 1), s->b, s->n + 1);
#endif
    o5_hold(&snd_all.busy);
    SndVoice *v = snd_voice(a);
    if (v) {
        v->next = v->own = own;
        v->octave = 4;
        v->loop = loop;
        v->tune_bits.beat = beat;
        v->tune_bits.volume = volume;
        SND_WAVE(v, wave);
    }
#ifndef O5_TUNES_STAY
    else free(own);
#endif
    i64 id = v ? a->ids : 0;
    o5_let_go(&snd_all.busy);
    return id;
}
INL i64 snd_notes(void *tune, double tempo, double volume, void *wave, i64 loop) {
    return snd_tune(tune, SND_BITS(SND_RATE * 60 / (tempo > 0 ? tempo : 120)), SND_BITS(snd_fit(volume, 0, 1) * SND_ONE / SND_SOFT), SND_KIND(wave), loop);
}
UNUSED static i64 snd_any_notes(void *tune, double tempo, double volume, void *wave, i64 loop) { return snd_notes(tune, tempo, volume, wave, loop); }
// As with `snd_tone`.
UNUSED INL i64 snd_play(O5 *c, void *tune, double tempo, double volume, void *wave, i64 loop) {
    (void)c;
#ifdef SND_TIGHT
    if (__builtin_constant_p(tempo + volume)) return snd_notes(tune, tempo, volume, wave, loop);
#endif
    return snd_any_notes(tune, tempo, volume, wave, loop);
}
#endif
#ifdef SND_LISTS
UNUSED static i64 snd_samples(O5 *c, void *list, double volume, double speed, i64 loop) {
    (void)c;
    SND_ALL(a);
    O5List *l = list;
    if (!l->n || !(speed > 0)) return 0;
    double *own = o5_space(0, l->n * 8), *from = l->d;
    volume = snd_fit(volume, 0, 1) * SND_ONE / SND_SOFT;
    for (i64 i = 0; i < l->n; i++) own[i] = from[i] * volume;
    o5_hold(&snd_all.busy);
    SndVoice *v = snd_voice(a);
    if (!v) free(own);
    else {
        v->own = own;
        v->n = l->n;
        v->loop = loop;
        v->by = snd_fit(speed, 0, 1000);
        v->left = v->n / v->by;
        v->in = SND_SOFT;
    }
    i64 id = v ? a->ids : 0;
    o5_let_go(&snd_all.busy);
    return id;
}
#endif

#ifdef SND_STOPS
// Ends one sound, or all with 0, but not from one sample to the next.
UNUSED static void snd_stop(O5 *c, i64 id) {
    (void)c;
    SND_ALL(a);
    o5_hold(&snd_all.busy);
    for (SndVoice *v = a->voices; v < SND_END(a); v++)
        if (!id || v->id == id) { v->id = 0; v->out = 1; }
    o5_let_go(&snd_all.busy);
}
#endif
#ifdef SND_ASKS
// Whether one sound goes on, or any with 0; with -1 also while the end of one may still
// be on its way to the speakers.
UNUSED static i64 snd_playing(O5 *c, i64 id) {
    (void)c;
    SND_ALL(a);
    if (id < 0) return a->left > 0;
    o5_hold(&snd_all.busy);
    i64 any = 0;
    for (SndVoice *v = a->voices; v < SND_END(a); v++)
        any |= (v->left > 0 || SND_OWN(v)) && v->id && (!id || v->id == id);
    o5_let_go(&snd_all.busy);
    return any;
}
#endif
#ifdef SND_LOUDER
UNUSED static void snd_volume(O5 *c, double x) { (void)c; snd_all.lower = 1 - snd_fit(x, 0, 1); }
#endif
#ifdef SND_TAKES
// The next samples for a list of `f32`, instead of for the speakers.
UNUSED static void snd_take(O5 *c, void *list) {
    (void)c;
    SND_ALL(a);
    O5List *l = list;
    o5_hold(&snd_all.busy);
    int left = a->left;
    if (l->n) snd_mix(l->d, l->n);
    // A server still has to be asked.
    if (left > SND_TAIL) a->left = left;
    o5_let_go(&snd_all.busy);
}
#endif

#endif
