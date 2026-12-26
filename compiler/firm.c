// What takes the place of a system in a firmware that is there already: see
// `o5s build --chip esp32 --lib`. It comes behind bare.c and in front of rt.c, like
// chip.c for programs that have a chip to themselves. How the chip starts, its
// interrupts and its clocks are the business of others here; what a program needs of
// them are these functions, of which the header names those that somebody has to write.
#if UINTPTR_MAX < 0xFFFFFFFF
#error "this takes a processor with addresses of 32 bits or more"
#endif
void o5_embed_write(int fd, const void *text, size_t n);
void o5_embed_exit(int code);
uint64_t o5_embed_us(void);
void o5_embed_wait(uint64_t us);
uint32_t o5_embed_quiet(void);
void o5_embed_unquiet(uint32_t was);

// Also on a computer nothing of its system is used.
#undef _WIN32
#define UNUSED __attribute__((unused))
// For `asm fun`.
#ifdef __arm__
#define O5_SYNTAX ".syntax unified\n"
#else
#define O5_SYNTAX ""
#endif
#undef errno
#define errno o5_errno
static int o5_errno;
UNUSED static const char *strerror(int e) { (void)e; return "not on a chip"; }
// All that the program ever has for its objects.
static u8 o5_room_for_all[O5_HEAP] __attribute__((aligned(8)));
#if UINTPTR_MAX > 0xFFFFFFFF
static u8 *o5_ground(uint64_t *size) { *size = sizeof o5_room_for_all; return o5_room_for_all; }
#else
static u8 *o5_ground(uint32_t *size) { *size = sizeof o5_room_for_all; return o5_room_for_all; }
#endif

#ifdef O5_HAS_mcu_quiet
static uint32_t o5_quiet(void) { return o5_embed_quiet(); }
static void o5_unquiet(uint32_t was) { o5_embed_unquiet(was); }
#endif
#ifdef O5_HAS_mcu_doze
static void o5_doze(void) { o5_embed_wait(1000); }
#endif

#ifdef O5_HAS_mcu_out
// The program has a way of its own, for one byte after the other.
static void (*o5_out_own)(uint32_t);
static int o5_put(int fd, const void *p, size_t n) {
    if (!o5_out_own) { o5_embed_write(fd, p, n); return 1; }
    for (const u8 *s = p; n--;) o5_out_own(*s++);
    return 1;
}
#else
static int o5_put(int fd, const void *p, size_t n) { o5_embed_write(fd, p, n); return 1; }
#endif

#if defined O5_HAS_mcu_us || defined O5_HAS_o5_clock || defined O5_HAS_mcu_wait || defined O5_HAS_mcu_clock
#define O5_TIME
UNUSED static u64 o5_micros(void) { return o5_embed_us(); }
UNUSED static double o5_seconds(void) { return o5_embed_us() * 1e-6; }
#endif

#ifdef O5_HAS_mcu_on_fail
static void (*o5_failed)(void);
#endif
__attribute__((noreturn)) static void _exit(int code) {
#ifdef O5_HAS_mcu_on_fail
    // Only once: it may fail itself.
    void (*f)(void) = o5_failed;
    o5_failed = 0;
    if (code && f) f();
#endif
    o5_embed_exit(code);
    // Nothing of the program can go on.
    for (;;);
}
#ifdef O5_HAS_mcu_restart
__attribute__((noreturn)) static void o5_restart(void) { _exit(0); }
#endif
