
// ---- What std.mcu offers on a chip ----

UNUSED INL uw mcu_get8(O5 *c, uw at) { (void)c; return *(volatile uint8_t *)at; }
UNUSED INL uw mcu_get16(O5 *c, uw at) { (void)c; return *(volatile uint16_t *)at; }
UNUSED INL uw mcu_get32(O5 *c, uw at) { (void)c; return *(volatile uint32_t *)at; }
UNUSED INL void mcu_put8(O5 *c, uw at, i64 v) { (void)c; *(volatile uint8_t *)at = (uint8_t)v; }
UNUSED INL void mcu_put16(O5 *c, uw at, i64 v) { (void)c; *(volatile uint16_t *)at = (uint16_t)v; }
UNUSED INL void mcu_put32(O5 *c, uw at, i64 v) { (void)c; *(volatile uint32_t *)at = (uint32_t)v; }
#if !defined O5_FIRM || defined O5_HAS_mcu_doze
UNUSED INL void mcu_doze(O5 *c) { (void)c; o5_doze(); }
#endif
#if !defined O5_FIRM || defined O5_HAS_mcu_quiet
UNUSED INL uw mcu_quiet(O5 *c) { (void)c; return o5_quiet(); }
UNUSED INL void mcu_unquiet(O5 *c, uw was) { (void)c; o5_unquiet((uint32_t)was); }
#endif
#if !defined O5_FIRM || defined O5_HAS_mcu_restart
UNUSED __attribute__((noreturn)) static void mcu_restart(O5 *c) { (void)c; o5_restart(); }
#endif

#ifdef O5_TIME
UNUSED static i64 mcu_us(O5 *c) { (void)c; return o5_micros(); }
UNUSED static void mcu_wait(O5 *c, i64 us) {
#ifdef O5_HAS_mcu_on
    if (c->busy) o5_trap(c, 0, "an interrupt handler cannot wait: the time stands still in it");
#endif
    (void)c;
#ifdef O5_FIRM
    if (us > 0) o5_embed_wait(us);
#else
    // The smallest waits are over before the next tick wakes anybody.
    for (u64 end = o5_micros() + us, now; (now = o5_micros()) < end;) if (end - now > 1000) { o5_wake_at(end); o5_doze(); }
#endif
}
// The program has made the processor run at another speed.
UNUSED static void mcu_clock(O5 *c, i64 hz) {
    (void)c;
    (void)hz;
#ifndef O5_FIRM
    o5_hz = (uint32_t)hz;
#endif
#if !defined __riscv && !defined O5_NRF && !defined O5_FIRM
    if (O5_AT(0xE000E010) & 1) o5_time_start();
#endif
}
#endif

#ifdef O5_HAS_mcu_out
UNUSED static void mcu_out(O5 *c, void *f) { (void)c; o5_out_own = f; }
#endif
#ifdef O5_HAS_mcu_on_fail
UNUSED static void mcu_on_fail(O5 *c, void *f) { (void)c; o5_failed = f; }
#endif

#ifdef O5_HAS_mcu_on
// Which handler of the program each has, from 1 on, and what calls one of those.
static u8 o5_slots[O5_IRQS];
static void (*o5_handlers)(i64);
// A handler can come at any moment, also while an object is being made. So it has a
// small heap of its own, empty again when it returns, and lets nobody else in. That
// heap is behind the large one: every store into something older is seen by
// `o5_note`, which knows that nothing of it may stay.
static void o5_handle(uint32_t n) {
    O5 *c = C;
    uint32_t was = o5_quiet();
    u8 slot = n < O5_IRQS ? o5_slots[n] : 0;
    if (!slot) o5_trapf(c, 0, "interrupt %llu came, but nobody handles it", (u64)n);
    up top = c->top, lim = c->lim, mark = c->mark;
    c->top = c->mark = c->busy = c->spare;
    c->lim = c->top + O5_HANDLER_ROOM;
    o5_handlers(slot - 1);
    c->busy = 0;
    c->top = top;
    c->lim = lim;
    c->mark = mark;
    o5_unquiet(was);
}
#ifdef __riscv
static uint32_t o5_waiting[(O5_IRQS + 31) / 32];
static void o5_fired(void) {
    O5_AT(O5_MTIME - 0xBFF8) = 0;
    for (uint32_t i = 0; i < sizeof o5_waiting / 4; i++)
        while (o5_waiting[i]) {
            uint32_t n = __builtin_ctz(o5_waiting[i]);
            o5_waiting[i] &= o5_waiting[i] - 1;
            o5_handle(i * 32 + n);
        }
}
#endif
static void mcu_enable(O5 *c, i64 n, int on) {
    if ((u64)n >= O5_IRQS) o5_trapf(c, 0, "there is no interrupt %lld", (long long)n);
#ifdef __riscv
    O5_AT(O5_PLIC + 4 * n) = on;
    if (on) O5_AT(O5_PLIC + 0x2000 + n / 32 * 4) |= 1u << n % 32; else O5_AT(O5_PLIC + 0x2000 + n / 32 * 4) &= ~(1u << n % 32);
    __asm__ volatile("csrs mie, %0" : : "r"(1 << 11) : "memory");
#else
    O5_SEEN;
    O5_AT((on ? 0xE000E100 : 0xE000E180) + (uint32_t)n / 32 * 4) = 1u << n % 32;
    __asm__ volatile("dsb\nisb" : : : "memory");
#endif
}
UNUSED static i64 mcu_slot(O5 *c, i64 n) { (void)c; return (u64)n < O5_IRQS ? o5_slots[n] - 1 : -1; }
UNUSED static void mcu_on(O5 *c, i64 n, i64 slot, void *f) {
    if (!c->spare) c->spare = (up)o5_space(0, O5_HANDLER_ROOM);
    o5_handlers = f;
    if ((u64)n < O5_IRQS) o5_slots[n] = slot + 1;
    mcu_enable(c, n, 1);
}
UNUSED static void mcu_off(O5 *c, i64 n) { mcu_enable(c, n, 0); }
UNUSED static void mcu_fire(O5 *c, i64 n) {
    if ((u64)n >= O5_IRQS) o5_trapf(c, 0, "there is no interrupt %lld", (long long)n);
    // Everything that was written before is there for the handler.
    O5_SEEN;
#ifndef __riscv
    O5_AT(0xE000E200 + (uint32_t)n / 32 * 4) = 1u << n % 32;
    __asm__ volatile("dsb\nisb" : : : "memory");
#else
    // Only the timer of the processor can do that by itself, so this goes with it.
    uint32_t was = o5_quiet();
    o5_waiting[n / 32] |= 1u << n % 32;
    o5_unquiet(was);
    __asm__ volatile("csrs mie, %0" : : "r"(1 << 3));
    O5_AT(O5_MTIME - 0xBFF8) = 1;
    __asm__ volatile("fence" : : : "memory");
    if (was & 8) while (O5_AT(O5_MTIME - 0xBFF8));
#endif
}
#endif
