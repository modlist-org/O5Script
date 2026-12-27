// What takes the place of a system on a chip: how it starts, where text goes, the
// time, and what happens at the end. It comes behind bare.c and in front of rt.c.
// The compiler defines what is special about a chip, see chip.o5s, and writes the
// script for the linker that has the `o5_` names below. The stack lies in front of
// all other memory, so when it is full the processor itself notices.
extern uint32_t o5_stack_end[], o5_stack[], o5_data[], o5_data_end[], o5_bss[], o5_bss_end[], o5_heap[], o5_heap_end[];
extern const uint32_t o5_data_from[];
#define O5_AT(at) (*(volatile uint32_t *)(uintptr_t)(at))
#define O5_NAKED __attribute__((naked, used))
// In front of what a program has in the language of the assembler.
#ifdef __riscv
#define O5_SYNTAX ""
#else
#define O5_SYNTAX ".syntax unified\n"
#endif

// ---- The chip ----

static int errno;
static const char *strerror(int e) { (void)e; return "not on a chip"; }
static u8 *o5_ground(uint32_t *size) { *size = (u8 *)o5_heap_end - (u8 *)o5_heap; return (u8 *)o5_heap; }

// ---- The processor ----

// Interrupts off, and as they were before.
static inline __attribute__((always_inline)) uint32_t o5_quiet(void) {
    uint32_t was;
#ifdef __riscv
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(was) : : "memory");
#else
    __asm__ volatile("mrs %0, primask\ncpsid i" : "=r"(was) : : "memory");
#endif
    return was;
}
static inline __attribute__((always_inline)) void o5_unquiet(uint32_t was) {
#ifdef __riscv
    __asm__ volatile("csrs mstatus, %0" : : "r"(was & 8) : "memory");
#else
    __asm__ volatile("msr primask, %0" : : "r"(was) : "memory");
#endif
}
// Memory may have changed, and has to be up to date for others.
#define O5_SEEN __asm__ volatile("" : : : "memory")
// Reads and writes a global that handlers use too: in one step, or without any
// handler in between.
#define O5_LOOK(v) (*(volatile __typeof__(v) *)&(v))
#define O5_LOOK_ALL(v) ({ uint32_t o5_was = o5_quiet(); __typeof__(v) o5_x = v; o5_unquiet(o5_was); o5_x; })
#define O5_LEAVE(v, x) (*(volatile __typeof__(v) *)&(v) = (x))
// Until something happens.
static inline __attribute__((always_inline)) void o5_doze(void) {
#ifdef __riscv
    __asm__ volatile("wfi" : : : "memory");
#else
    __asm__ volatile("dsb\nwfi" : : : "memory");
#endif
}
__attribute__((noreturn, unused)) static void o5_restart(void) {
#ifdef __riscv
    // There is no common way but to start over.
    o5_quiet();
    __asm__ volatile("j o5_start_up");
#else
    __asm__ volatile("dsb");
    O5_AT(0xE000ED0C) = 0x05FA0004;
    __asm__ volatile("dsb");
#endif
    for (;;);
}

// ---- Text ----

#if O5_OUT == 2
// The debugger, or QEMU, does it: "semihosting".
static uint32_t o5_ask(uint32_t what, const void *with) {
#ifdef __riscv
    register uint32_t a0 __asm__("a0") = what;
    register const void *a1 __asm__("a1") = with;
    __asm__ volatile(".balign 16\n.option push\n.option norvc\nslli x0, x0, 0x1f\nebreak\nsrai x0, x0, 7\n.option pop" : "+r"(a0) : "r"(a1) : "memory");
    return a0;
#else
    register uint32_t r0 __asm__("r0") = what;
    register const void *r1 __asm__("r1") = with;
    __asm__ volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory");
    return r0;
#endif
}
static int o5_out(int fd, const void *p, uint32_t n) {
    static int to[3];
    if (!to[fd]) to[fd] = o5_ask(1, (const uint32_t[]){(uint32_t)":tt", fd == 1 ? 4 : 8, 3});
    return o5_ask(5, (const uint32_t[]){to[fd], (uint32_t)p, n}) == 0;
}
#elif O5_OUT == 1
// A ring in memory that a debugger reads while the program runs, in the format of
// Segger's RTT. Without a debugger what no longer fits is lost.
#ifndef O5_OUT_ROOM
#define O5_OUT_ROOM 512
#endif
static u8 o5_ring[O5_OUT_ROOM];
__attribute__((used)) static struct {
    char id[16];
    int32_t ups, downs;
    const char *name;
    u8 *at;
    uint32_t size;
    volatile uint32_t put, got, how;
} _SEGGER_RTT = {"SEGGER RTT", 1, 0, "Terminal", o5_ring, sizeof o5_ring, 0, 0, 0};
static int o5_out(int fd, const void *p, uint32_t n) {
    const u8 *s = p;
    (void)fd;
    uint32_t at = _SEGGER_RTT.put;
    while (n--) {
        uint32_t next = at + 1 == sizeof o5_ring ? 0 : at + 1;
        while (next == _SEGGER_RTT.got) {
            _SEGGER_RTT.put = at;
            if ((_SEGGER_RTT.how & 3) != 2) return 0;
        }
        o5_ring[at] = *s++;
        at = next;
    }
    __asm__ volatile("" : : : "memory");
    _SEGGER_RTT.put = at;
    return 1;
}
#else
static int o5_out(int fd, const void *p, uint32_t n) { (void)fd; (void)p; (void)n; return 1; }
#endif
#ifdef O5_HAS_mcu_out
// The program has a way of its own, for one byte after the other.
static void (*o5_out_own)(uint32_t);
static int o5_put(int fd, const void *p, uint32_t n) {
    if (!o5_out_own) return o5_out(fd, p, n);
    for (const u8 *s = p; n--;) o5_out_own(*s++);
    return 1;
}
#else
#define o5_put o5_out
#endif

// ---- Time ----

#if defined O5_HAS_mcu_us || defined O5_HAS_o5_clock || defined O5_HAS_mcu_wait || defined O5_HAS_mcu_clock
#define O5_TIME
static uint32_t o5_hz = O5_CLOCK;
#ifdef __riscv
static u64 o5_micros(void) {
    uint32_t h, l;
    do { h = O5_AT(O5_MTIME + 4); l = O5_AT(O5_MTIME); } while (h != O5_AT(O5_MTIME + 4));
    return ((u64)h << 32 | l) * 1000 / (O5_MTIME_HZ / 1000);
}
// So that the processor does not sleep for longer.
static void o5_wake_at(u64 us) {
    u64 t = us * (O5_MTIME_HZ / 1000) / 1000 + 1;
    O5_AT(O5_MTIMECMP + 4) = 0xFFFFFFFF;
    O5_AT(O5_MTIMECMP) = (uint32_t)t;
    O5_AT(O5_MTIMECMP + 4) = t >> 32;
    __asm__ volatile("csrs mie, %0" : : "r"(1 << 7));
}
#elif defined O5_NRF
// These chips stop SysTick while they sleep, or have none. TIMER0 counts millionths
// of a second; it starts again each 71 minutes, and tells.
static volatile uint32_t o5_rounds;
#define O5_TICKS (16 + 8)
static void o5_tick(void) {
    if (O5_AT(0x40008140)) { O5_AT(0x40008140) = 0; o5_rounds++; }
    O5_AT(0x40008144) = 0;
}
static u64 o5_micros(void) {
    static int on;
    if (!on) {
        on = 1;
        O5_AT(0x40008508) = 3;
        O5_AT(0x40008510) = 4;
        O5_AT(0x40008540) = 0;
        O5_AT(0x40008304) = 3 << 16;
        O5_AT(0xE000E100) = 1 << 8;
        O5_AT(0x4000800C) = 1;
        O5_AT(0x40008140) = 0;
        O5_AT(0x40008000) = 1;
    }
    uint32_t was = o5_quiet(), high = o5_rounds;
    O5_AT(0x40008048) = 1;
    uint32_t low = O5_AT(0x40008548);
    // It has started again, but nobody could count that yet.
    if (O5_AT(0x40008140) && low < 1u << 31) high++;
    o5_unquiet(was);
    return (u64)high << 32 | low;
}
static void o5_wake_at(u64 us) { O5_AT(0x40008544) = (uint32_t)us; }
#else
#define O5_TICKS 15
// SysTick counts from `load` down to 0 a thousand times each second.
static volatile u64 o5_ticks;
static void o5_tick(void) { o5_ticks++; }
static void o5_time_start(void) {
    O5_AT(0xE000E014) = o5_hz / 1000 - 1;
    O5_AT(0xE000E018) = 0;
    O5_AT(0xE000E010) = 7;
}
static u64 o5_micros(void) {
    if (!(O5_AT(0xE000E010) & 1)) o5_time_start();
    uint32_t was = o5_quiet(), left = O5_AT(0xE000E018);
    u64 t = o5_ticks;
    // It has started again, but nobody could count that yet.
    if (O5_AT(0xE000ED04) & 1 << 26) { left = O5_AT(0xE000E018); t++; }
    o5_unquiet(was);
    uint32_t load = O5_AT(0xE000E014);
    return t * 1000 + (load - left) * 1000 / (load + 1);
}
static void o5_wake_at(u64 us) { (void)us; }
#endif
__attribute__((unused)) static double o5_seconds(void) { return o5_micros() * 1e-6; }
#endif

// ---- The end ----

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
#if O5_OUT == 2
    o5_ask(0x20, (const uint32_t[]){0x20026, code});
#endif
    if (code) {
#ifdef O5_FAIL_RESTART
        o5_restart();
#else
        o5_quiet();
#ifndef __riscv
        // A debugger that is there stops here.
        if (O5_AT(0xE000EDF0) & 1) __asm__ volatile("bkpt 0");
#endif
#endif
    }
    // What the program has set up for interrupts goes on.
    for (;;) o5_doze();
}
__attribute__((noreturn, used)) static void o5_crashed(uint32_t sp) {
    static const char deep[] = "runtime error: stack overflow (too much recursion)\n", bad[] = "crash: a wrong address was used, or a peripheral that is still off\n";
    if (sp < (uint32_t)o5_stack_end + 128) o5_put(2, deep, sizeof deep - 1); else o5_put(2, bad, sizeof bad - 1);
    _exit(1);
}

// ---- The start ----

int main(int argc, char **argv);
O5_LOOPS __attribute__((noreturn, used)) static void o5_begin(void) {
#if defined __ARM_FP && !defined __riscv
    O5_AT(0xE000ED88) |= 0xF << 20;
    __asm__ volatile("dsb\nisb");
#endif
#ifndef O5_IN_RAM
    const uint32_t *s = o5_data_from;
    for (uint32_t *d = o5_data; d < o5_data_end;) *d++ = *s++;
#endif
    for (uint32_t *d = o5_bss; d < o5_bss_end;) *d++ = 0;
#ifdef O5_FIRST
    // What has to be set before anything else.
    static const uint32_t first[][2] = {O5_FIRST};
    for (unsigned i = 0; i < sizeof first / sizeof *first; i++) O5_AT(first[i][0]) = first[i][1];
#endif
    main(0, 0);
    for (;;);
}

#ifdef O5_HAS_mcu_on
static void o5_handle(uint32_t n);
#ifdef __riscv
static void o5_fired(void);
#endif
#endif
#ifdef __riscv
// A mistake may come from a full stack, so that is told apart before anything goes
// there.
O5_NAKED __attribute__((aligned(4))) static void o5_came(void) {
    __asm__("csrw mscratch, t0\ncsrr t0, mcause\nbltz t0, 1f\nmv a0, sp\nla sp, o5_stack\nj o5_crashed\n1: csrr t0, mscratch\nj o5_interrupted");
}
__attribute__((interrupt("machine"), used)) static void o5_interrupted(void) {
    uint32_t why;
    __asm__ volatile("csrr %0, mcause" : "=r"(why));
    why &= 0xFF;
#ifdef O5_HAS_mcu_on
    if (why == 3) { o5_fired(); return; }
#endif
    // The time has come that `o5_wake_at` waits for.
    if (why == 7) { __asm__ volatile("csrc mie, %0" : : "r"(1 << 7)); return; }
#if defined O5_HAS_mcu_on && defined O5_PLIC
    if (why == 11) {
        uint32_t n = O5_AT(O5_PLIC + 0x200004);
        if (n) o5_handle(n);
        O5_AT(O5_PLIC + 0x200004) = n;
    }
#endif
}
__asm__(".section .o5_vectors, \"ax\"\n.globl o5_start_up\no5_start_up:\n"
    ".option push\n.option norelax\nla gp, __global_pointer$\n.option pop\n"
    "la sp, o5_stack\nla t0, o5_came\ncsrw mtvec, t0\n"
#ifdef __riscv_flen
    "li t0, 0x2000\ncsrs mstatus, t0\n"
#endif
    "csrsi mstatus, 8\nj o5_begin\n.text\n");
#else
O5_NAKED static void o5_broken(void) {
    __asm__("mrs r0, msp\nldr r1, =o5_stack\nmsr msp, r1\nldr r1, =o5_crashed\nbx r1\n.ltorg");
}
#ifdef O5_HAS_mcu_on
static void o5_interrupted(void) {
    uint32_t n;
    __asm__ volatile("mrs %0, ipsr" : "=r"(n));
    o5_handle(n - 16);
}
#endif
typedef const void *O5Vector;
__attribute__((section(".o5_vectors"), used)) static const O5Vector o5_vectors[] = {
    o5_stack, o5_begin,
    [2 ... 6] = o5_broken,
#ifdef O5_HAS_mcu_on
    [16 ... 15 + O5_IRQS] = o5_interrupted,
#endif
#ifdef O5_TIME
    [O5_TICKS] = o5_tick,
#endif
};
#endif
