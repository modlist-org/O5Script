// What std.snd needs: the voices, which are mixed here, and for each system a part that
// brings them to the speakers. A program gets this file only if it makes a sound.
//
// Nothing here fails and nothing waits. Without a sound server the voices go on by the
// clock, and nobody hears them.
#ifndef O5_SND
#define O5_SND

enum { SND_RATE = 44100, SND_VOICES = 32, SND_MOST = SND_RATE / 2 };

// ---- The way to the speakers ----

// Each of them has these four, and all count in samples, which are `float`s:
//     snd_open()       begins, or leaves `snd_on` at 0
//     snd_wanted()     how many more there is room for, so that `SND_AHEAD` are ready
//     snd_send(n)      takes the first `n` of `snd_out`
//     snd_close()      ends, and sets `snd_on` to 0
// What goes out, with room in front for what a system wants to say about it.
static struct { uint32_t head[5]; float s[SND_MOST]; } snd_out;
static int snd_on;

#ifdef __linux__
// PulseAudio, or PipeWire in its place, by its socket and in version 8 of its protocol.
// All numbers there have the highest byte first.
#ifdef O5_BARE
#define snd_socket(kind) (int)o5_call(41, 1, kind, 0, 0)
#define snd_connect(to) o5_call(42, snd_on, (i64)(to), sizeof *(to), 0)
#define snd_put(p, n) o5_kernel(44, snd_on, (i64)(p), n, 0x4000, 0, 0)
#define snd_get(fd, p, n) o5_call(SYS_READ, fd, (i64)(p), n, 0)
#define snd_file(path) (int)o5_call(SYS_OPENAT, -100, (i64)(path), 0, 0)
#define snd_shut(fd) o5_call(SYS_CLOSE, fd, 0, 0, 0)
#else
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#define snd_socket(kind) socket(1, kind, 0)
#define snd_connect(to) connect(snd_on, (void *)(to), sizeof *(to))
// Without a signal when nobody is there any more, which would end the program.
#define snd_put(p, n) send(snd_on, p, n, MSG_NOSIGNAL)
#define snd_get(fd, p, n) read(fd, p, n)
#define snd_file(path) open(path, O_RDONLY | O_CLOEXEC)
#define snd_shut(fd) close(fd)
#endif
// 50 ms, as it says below.
enum { SND_AHEAD = SND_RATE / 20 };
// What the server has asked for and not got.
static int snd_owed;
static void snd_close(void) { snd_shut(snd_on); snd_on = 0; }
// Puts `dir` and `name` together, if there is room for both.
static int snd_path(char *to, u64 room, const char *dir, const char *name) {
    if (!dir) return 0;
    u64 n = strlen(dir), m = strlen(name) + 1;
    if (n + m > room) return 0;
    memcpy(to, dir, n);
    memcpy(to + n, name, m);
    return 1;
}
static void snd_open(void) {
    // Who we are, in front of a key of 256 bytes. The zero at the end of a C text belongs
    // to both of these.
    static const char hello[] = "\0\0\1\x14\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\x08" "L\0\0\0\0" "L\0\0\0\x08" "x\0\0\1";
    // A name, and a stream of `float`s: of no special size at most, 8820 bytes of it ready,
    // and after silence it goes on as soon as there is anything. With 0 there the server
    // would not wait, and what comes later would lie in the past.
    static const char stream[] =
        "\0\0\0\x14\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\x09" "L\0\0\0\1" "tO5Script\0"
        "\0\0\0\x41\xFF\xFF\xFF\xFF\0\0\0\0\0\0\0\0\0\0\0\0" "L\0\0\0\3" "L\0\0\0\2" "tsound\0" "a\5\1\0\0\xAC\x44" "m\1\0" "L\xFF\xFF\xFF\xFF" "N"
        "L\xFF\xFF\xFF\xFF" "0" "L\0\0\x22\x74" "L\0\0\0\4" "L\xFF\xFF\xFF\xFF" "L\0\0\0\0" "v\1\0\1\0";
    static struct { uint16_t family; char path[108]; } to;
    char *b = (char *)snd_out.s;
    enum { KEY = sizeof hello, REST = KEY + 256, ALL = REST + sizeof stream };
    to.family = 1;
    if (!snd_path(to.path, sizeof to.path, getenv("XDG_RUNTIME_DIR"), "/pulse/native")) return;
    // Only a server of somebody else looks at the key.
    int key = snd_path(b, sizeof snd_out.s, getenv("HOME"), "/.config/pulse/cookie") ? snd_file(b) : -1;
    if (key >= 0) { snd_get(key, b + KEY, 256); snd_shut(key); }
    memcpy(b, hello, KEY);
    memcpy(b + REST, stream, sizeof stream);
    snd_owed = 0;
    // One that never waits, and that no other program gets.
    snd_on = snd_socket(1 | 04000 | 02000000);
    if (snd_on < 0 || snd_connect(&to) < 0 || snd_put(b, ALL) != ALL) snd_close();
}
static int snd_wanted(void) {
    // A message has 20 bytes, of which the first 4 say how many follow. None that it
    // sends to us has more than 255.
    static u8 m[20 + 255];
    static uint32_t have;
    for (i64 r;;) {
        uint32_t all = have < 20 ? 20 : 20 + m[3];
        if (have < all) {
            r = snd_get(snd_on, m + have, all - have);
            if (!r) snd_close();
            if (r <= 0) break;
            have += r;
            continue;
        }
        // Each number has a letter in front. Only the two that ask for samples are that
        // long, and how many bytes it wants comes last in both.
        if (m[3] == 20 || m[3] == 25) {
            uint32_t n;
            memcpy(&n, m + all - 4, 4);
            snd_owed += __builtin_bswap32(n) / 4;
        }
        have = 0;
    }
    if (!snd_on) have = 0;
    return snd_owed;
}
static void snd_send(int n) {
    i64 all = sizeof snd_out.head + n * 4;
    // The rest of it is 0: the first stream, and right behind what came before.
    snd_out.head[0] = __builtin_bswap32(n * 4);
    snd_owed -= n;
    if (snd_put(&snd_out, all) != all) snd_close();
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
static float snd_room[SND_BLOCKS][SND_BLOCK];
static void *snd_to;
static SndCall snd_ready, snd_write;
static void snd_open(void) {
    HMODULE lib = LoadLibraryA("winmm.dll");
    unsigned (WINAPI *open)(void **, unsigned, const SndFormat *, uintptr_t, uintptr_t, uint32_t) = lib ? (void *)GetProcAddress(lib, "waveOutOpen") : 0;
    if (!open) return;
    snd_ready = (SndCall)(void *)GetProcAddress(lib, "waveOutPrepareHeader");
    snd_write = (SndCall)(void *)GetProcAddress(lib, "waveOutWrite");
    // One channel of `float`s, to whatever the user listens to.
    static const SndFormat how = {3, 1, SND_RATE, SND_RATE * 4, 4, 32, 0};
    snd_on = snd_ready && snd_write && !open(&snd_to, -1, &how, 0, 0, 0);
}
// What it has got and not played yet: 16 is the mark for that.
static int snd_waits(const SndBlock *b) { return b->flags & 16; }
static int snd_wanted(void) {
    int n = SND_AHEAD;
    for (int i = 0; i < SND_BLOCKS; i++) if (snd_waits(&snd_blocks[i])) n -= snd_blocks[i].size / 4;
    return n;
}
static void snd_send(int n) {
    const float *from = snd_out.s;
    for (int i = 0; n > 0 && i < SND_BLOCKS; i++) {
        SndBlock *b = &snd_blocks[i];
        if (snd_waits(b)) continue;
        int size = n < SND_BLOCK ? n : SND_BLOCK;
        memcpy(snd_room[i], from, size * 4);
        from += size;
        n -= size;
        // The mark for being ready stays, and is good for the whole block.
        if (!b->data) { b->data = snd_room[i]; b->size = sizeof snd_room[i]; snd_ready(snd_to, b, sizeof *b); }
        b->size = size * 4;
        if (snd_write(snd_to, b, sizeof *b)) snd_on = 0;
    }
}
// What waits there may still be read, so nothing is taken away.
static void snd_close(void) { snd_on = 0; }
#elif defined __wasi__ && defined WIN_KEYS
// A page, which has a window as well: see page.html. It plays what it gets behind all that
// came before, and says how much of that nobody has heard yet.
__attribute__((import_module("env"), import_name("o5_sound"))) int snd_page(const float *from, int n);
enum { SND_AHEAD = SND_RATE / 20 };
static void snd_open(void) { snd_on = 1; }
static int snd_wanted(void) { return SND_AHEAD - snd_page(0, 0); }
static void snd_send(int n) { snd_page(snd_out.s, n); }
static void snd_close(void) { snd_on = 0; }
#else
// Silence.
enum { SND_AHEAD = SND_RATE / 20 };
static void snd_open(void) {}
static int snd_wanted(void) { return 0; }
static void snd_send(int n) { (void)n; }
static void snd_close(void) { snd_on = 0; }
#endif

// ---- Mixing sound ----

typedef struct SndVoice {
    // What the program calls it by. 0: nobody uses it, -1: it only fades out.
    i64 id;
    // How many samples the tone or the note still has.
    double left;
    // How loud it is and how much of that each sample takes away; and the same for how
    // far it has come in or gone out, from 0 to 1.
    double loud, fall, in, step;
    // The next sample of it; and what comes when `left` is over, 0 if nothing does.
    double (*sound)(struct SndVoice *);
    int (*more)(struct SndVoice *);
    // The place in the wave, from -1 to 1, what each sample adds to it, and to that.
    double at, by, bend, noise;
    u8 wave, octave;
    // Samples or a tune: its own copy, and what of it is next.
    i64 loop, n;
    void *own;
    const char *next;
    double beat, volume;
} SndVoice;
static SndVoice snd_voices[SND_VOICES];
// How many samples it goes on for, at least. Behind the last sound comes a little silence,
// since some servers only play what fills a whole block.
static i64 snd_left;
// How much is taken off from all that is heard, and how much shall be.
static double snd_less, snd_lower;
// Whether there is a sound that no server has been asked for yet: 1, and 2 if there was
// silence before it.
static int snd_new;
static int snd_busy;
#if defined O5_BARE && !defined o5_hold
#define o5_hold(lock) (void)0
#define o5_let_go(lock) (void)0
#endif

#ifdef O5_GROWS
// The heap has become larger, and all copies are `by` bytes further on.
UNUSED static void snd_moved(up by) {
    for (SndVoice *v = snd_voices; v < snd_voices + SND_VOICES; v++)
        if (v->id && v->own) { v->own = (u8 *)v->own + by; if (v->next) v->next += by; }
}
#endif

static double snd_least(double a, double b) { return a < b ? a : b; }
// Between `lo` and `hi`, also what is no number.
static double snd_fit(double x, double lo, double hi) { return x > lo ? x < hi ? x : hi : lo; }

// Puts the next `n` samples of all voices together.
static void snd_mix(float *to, i64 n) {
    memset(to, 0, n * 4);
    snd_left -= n;
    for (SndVoice *v = snd_voices; v < snd_voices + SND_VOICES; v++)
        for (i64 i = 0; v->id && i < n; i++) {
            v->in = snd_fit(v->in + v->step, 0, 1);
            if (v->in <= 0) v->left = 0;
            if (v->left <= 0 && !(v->more && v->more(v))) { v->id = 0; break; }
            to[i] += v->sound(v) * v->loud * v->in;
            v->loud -= v->fall;
            v->left -= 1;
            snd_left = SND_RATE / 7;
        }
    // A jump in the volume would be heard.
    for (i64 i = 0; i < n; i++) {
        snd_less += (snd_lower - snd_less) * .002;
        to[i] = snd_fit(to[i] * (1 - snd_less), -1, 1);
    }
}

// ---- Tones, tunes and samples ----

UNUSED static void snd_update(O5 *c) {
    // When this was called last, and how long it takes from one time to the next.
    static double last, gap, slow, heard, owed;
    o5_hold(&snd_busy);
    double now = o5_clock(c), was = gap;
    gap = now - last;
    last = now;
    // One that comes late is nothing yet, but after two of them more has to be ready.
    was = snd_least(gap, was);
    slow *= .98;
    if (was > slow) slow = was;
    if (snd_left <= 0) owed = 0;
    else {
        if (snd_new && !snd_on) {
            // It looks for the server there.
            o5_hold(&o5_in_env);
            snd_open();
            o5_let_go(&o5_in_env);
            heard = now;
        }
        int n = 0;
        if (snd_on) {
            n = snd_wanted() + (int)snd_fit(slow * 2 * SND_RATE - SND_AHEAD, 0, SND_MOST - SND_AHEAD);
            if (n > 0) heard = now;
            // It sleeps, or its speakers are gone.
            if (now - heard > 2) snd_close();
        }
        if (!snd_on && snd_new < 2) { owed = snd_least(owed + gap * SND_RATE, SND_MOST); n = owed; owed -= n; }
        snd_new = 0;
        if (n > SND_MOST) n = SND_MOST;
        if (n > 0) {
            snd_mix(snd_out.s, n);
            if (snd_on) snd_send(n);
        }
    }
    o5_let_go(&snd_busy);
}
// A voice that nobody uses, or 0 if so many are too much to be heard anyway.
static SndVoice *snd_voice(double seconds, double volume) {
    static i64 ids;
    if (!(seconds > 0)) return 0;
    for (SndVoice *v = snd_voices; v < snd_voices + SND_VOICES; v++)
        if (!v->id) {
            memset(v, 0, sizeof *v);
            v->id = ++ids;
            v->left = seconds * SND_RATE;
            v->loud = v->volume = snd_fit(volume, 0, 1);
            // 5 ms, so that it does not begin with a crack.
            v->step = 1. / 220;
            if (snd_left <= 0) snd_left = 1, snd_new = 2; else snd_new |= 1;
            o5_each_frame = snd_update;
            return v;
        }
    return 0;
}
static double snd_pitch(double hz) { return snd_fit(hz, 0, SND_RATE) * 2 / SND_RATE; }
static double snd_wave(SndVoice *v) {
    double x = v->at, high = __builtin_fabs(x), s;
    switch (v->wave) {
    case 'q': s = x < 0 ? 1 : -1; break;
    case 'r': s = 2 * high - 1; break;
    case 'a': s = x; break;
    case 'o': s = v->noise; break;
    // Two parabolas, and then nearly what a sine is.
    default: s = 4 * x * (1 - high); s *= .775 + .225 * __builtin_fabs(s);
    }
    v->at += v->by;
    v->by += v->bend;
    if (v->at >= 1) {
        static uint32_t any;
        v->at -= 2;
        any = any * 1664525 + 1013904223;
        v->noise = (int)any * 0x1p-31;
    }
    return s;
}
// The second letter is another one in each of the names.
static u8 snd_kind(void *wave) { O5Str *s = wave; return s->n > 1 ? s->b[1] : 0; }
UNUSED static i64 snd_tone(O5 *c, double from, double to, double seconds, double volume, void *wave) {
    (void)c;
    o5_hold(&snd_busy);
    SndVoice *v = snd_voice(seconds, volume);
    if (v) {
        v->sound = snd_wave;
        v->wave = snd_kind(wave);
        v->by = snd_pitch(from);
        v->bend = (snd_pitch(to) - v->by) / v->left;
        v->fall = v->loud / v->left;
    }
    i64 id = v ? v->id : 0;
    o5_let_go(&snd_busy);
    return id;
}

// The next note of a tune: a letter with `#` or `b`, the octave if it is another one than
// before, and behind a `:` for how many beats. Anything else is a rest.
static int snd_note(SndVoice *v) {
    const char *s = v->next;
    for (int again = 0; ; again = 1) {
        while (*s && ((u8)*s <= ' ' || *s == '|')) s++;
        if (*s && v->id > 0) break;
        if (again || !v->loop || v->id < 0) { free(v->own); return 0; }
        s = v->own;
        v->octave = 4;
    }
    uint32_t k = (*s | 32) - 'a';
    v->loud = 0;
    if (k < 7) {
        // How far above a `c` each of them is.
        int up = "\11\13\0\2\4\5\7"[k];
        s++;
        if (*s == '#') up++, s++; else if (*s == 'b') up--, s++;
        if ((u8)(*s - '0') < 10) v->octave = *s++ - '0';
        // From the `c` in octave 0.
        for (v->by = 16.351597831287414 * 2 / SND_RATE, up += v->octave * 12; up > 0; up--) v->by *= 1.0594630943592953;
        v->loud = v->volume;
    }
    double beats = 0, part = 0;
    for (; (u8)*s > ' ' && *s != ':'; s++) {}
    for (; (u8)*s > ' '; s++) {
        if (*s == '.') part = 1;
        else if ((u8)(*s - '0') < 10) beats = beats * 10 + *s - '0', part *= 10;
    }
    if (part) beats /= part;
    v->next = s;
    double n = snd_fit((beats ? beats : 1) * v->beat, SND_RATE / 1000, 1e15);
    v->left += n;
    v->fall = v->loud / n;
    v->at = v->in = 0;
    return 1;
}
UNUSED static i64 snd_play(O5 *c, void *tune, double tempo, double volume, void *wave, i64 loop) {
    (void)c;
    O5Str *s = tune;
    // This can fail, so it comes before the lock.
    char *own = memcpy(o5_space(0, s->n + 1), s->b, s->n + 1);
    o5_hold(&snd_busy);
    SndVoice *v = snd_voice(1, volume);
    if (!v) free(own);
    else {
        v->next = v->own = own;
        v->sound = snd_wave;
        v->more = snd_note;
        v->wave = snd_kind(wave);
        v->octave = 4;
        v->loop = loop;
        v->left = 0;
        v->beat = SND_RATE * 60 / (tempo > 0 ? tempo : 120);
    }
    i64 id = v ? v->id : 0;
    o5_let_go(&snd_busy);
    return id;
}

static double snd_sample(SndVoice *v) {
    i64 i = v->at;
    v->at += v->by;
    return ((double *)v->own)[i < v->n ? i : v->n - 1];
}
static int snd_again(SndVoice *v) {
    if (!v->loop || v->id < 0) { free(v->own); return 0; }
    v->at = 0;
    v->left += v->n / v->by;
    return 1;
}
UNUSED static i64 snd_samples(O5 *c, void *list, double volume, double speed, i64 loop) {
    (void)c;
    O5List *l = list;
    if (!l->n || !(speed > 0)) return 0;
    void *own = memcpy(o5_space(0, l->n * 8), l->d, l->n * 8);
    o5_hold(&snd_busy);
    SndVoice *v = snd_voice(1, volume);
    if (!v) free(own);
    else {
        v->n = l->n;
        v->own = own;
        v->sound = snd_sample;
        v->more = snd_again;
        v->loop = loop;
        v->by = snd_least(speed, 1000);
        v->left = v->n / v->by;
        v->in = 1;
        v->step = 0;
    }
    i64 id = v ? v->id : 0;
    o5_let_go(&snd_busy);
    return id;
}

// Ends one sound, or all with 0, but not from one sample to the next.
UNUSED static void snd_stop(O5 *c, i64 id) {
    (void)c;
    o5_hold(&snd_busy);
    for (SndVoice *v = snd_voices; v < snd_voices + SND_VOICES; v++)
        if (v->id > 0 && (!id || v->id == id)) { v->id = -1; v->step = -1. / 220; }
    o5_let_go(&snd_busy);
}
// Whether one sound goes on, or any with 0; with -1 also while the end of one may still
// be on its way to the speakers.
UNUSED static i64 snd_playing(O5 *c, i64 id) {
    (void)c;
    if (id < 0) return snd_left > 0;
    o5_hold(&snd_busy);
    i64 any = 0;
    for (SndVoice *v = snd_voices; v < snd_voices + SND_VOICES; v++) any |= v->id > 0 && (!id || v->id == id);
    o5_let_go(&snd_busy);
    return any;
}
UNUSED static void snd_volume(O5 *c, double x) { (void)c; snd_lower = 1 - snd_fit(x, 0, 1); }
// The next samples for a list of `f32`, instead of for the speakers.
UNUSED static void snd_take(O5 *c, void *list) {
    (void)c;
    O5List *l = list;
    o5_hold(&snd_busy);
    snd_mix(l->d, l->n);
    o5_let_go(&snd_busy);
}

#endif
