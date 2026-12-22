//! A small x86-64 assembler: just the instructions jit.zig emits.
const std = @import("std");

pub const Gpr = enum(u4) { rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8, r9, r10, r11, r12, r13, r14, r15 };
pub const Xmm = enum(u4) { x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15 };

pub const Mem = union(enum) {
    at: struct { base: Gpr, index: ?Gpr = null, scale: u2 = 0, disp: i32 = 0 },
    /// Index into the constant pool.
    scalar: u32,
    mask: u32,
    label: Label,

    pub fn of(base: Gpr, disp: usize) Mem {
        return .{ .at = .{ .base = base, .disp = @intCast(disp) } };
    }

    pub fn plus(self: Mem, extra: i32) Mem {
        var m = self;
        m.at.disp += extra;
        return m;
    }
};

pub const Label = enum(u32) { _ };

pub const Cond = enum(u4) {
    b = 2,
    ae = 3,
    e = 4,
    ne = 5,
    be = 6,
    a = 7,
    s = 8,
    ns = 9,
    p = 10,
    np = 11,
    l = 12,
    ge = 13,
    le = 14,
    g = 15,

    pub fn negate(c: Cond) Cond {
        return @fromBackingInt(@intCast(@backingInt(c) ^ 1));
    }
};

/// Scalar double ops of the form `dst = dst op src`.
pub const Sse = enum(u8) {
    sqrt = 0x51,
    add = 0x58,
    mul = 0x59,
    sub = 0x5C,
    min = 0x5D,
    div = 0x5E,
    max = 0x5F,
};

/// Bitwise ops on a whole register; a memory operand must be a `mask`.
pub const Packed = enum(u8) { @"and" = 0x54, @"or" = 0x56, xor = 0x57 };

pub const Alu = enum(u3) { add = 0, @"or" = 1, @"and" = 4, sub = 5, xor = 6, cmp = 7 };
pub const Round = enum(u8) { floor = 9, ceil = 10, trunc = 11 };

const unbound: u32 = 0xffff_ffff;

pub const Asm = struct {
    gpa: std.mem.Allocator,
    code: std.ArrayList(u8) = .empty,
    labels: std.ArrayList(u32) = .empty,
    fixups: std.ArrayList(Fixup) = .empty,
    scalars: std.ArrayList(u64) = .empty,
    masks: std.ArrayList(u64) = .empty,
    tables: std.ArrayList(Table) = .empty,

    const Fixup = struct { at: u32, to: Mem };
    const Table = struct { at: Label, entries: []const Label };
    pub const Error = error{OutOfMemory};

    pub fn here(a: *const Asm) u32 {
        return @intCast(a.code.items.len);
    }

    fn byte(a: *Asm, b: u8) Error!void {
        try a.code.append(a.gpa, b);
    }

    fn int(a: *Asm, comptime T: type, v: T) Error!void {
        var buf: [@sizeOf(T)]u8 = undefined;
        std.mem.writeInt(T, &buf, v, .little);
        try a.code.appendSlice(a.gpa, &buf);
    }

    pub fn newLabel(a: *Asm) Error!Label {
        try a.labels.append(a.gpa, unbound);
        return @fromBackingInt(@intCast(a.labels.items.len - 1));
    }

    pub fn bind(a: *Asm, l: Label) void {
        std.debug.assert(a.labels.items[@backingInt(l)] == unbound);
        a.labels.items[@backingInt(l)] = a.here();
    }

    pub fn offsetOf(a: *const Asm, l: Label) u32 {
        return a.labels.items[@backingInt(l)];
    }

    /// An 8-byte constant, as a memory operand.
    pub fn scalar(a: *Asm, v: u64) Error!Mem {
        for (a.scalars.items, 0..) |old, i| if (old == v) return .{ .scalar = @intCast(i) };
        try a.scalars.append(a.gpa, v);
        return .{ .scalar = @intCast(a.scalars.items.len - 1) };
    }

    /// A 16-byte aligned constant with `v` in both halves.
    pub fn mask(a: *Asm, v: u64) Error!Mem {
        for (a.masks.items, 0..) |old, i| if (old == v) return .{ .mask = @intCast(i) };
        try a.masks.append(a.gpa, v);
        return .{ .mask = @intCast(a.masks.items.len - 1) };
    }

    /// Jump table: one 32-bit offset per entry, relative to the table itself.
    pub fn table(a: *Asm, entries: []const Label) Error!Mem {
        const at = try a.newLabel();
        try a.tables.append(a.gpa, .{ .at = at, .entries = entries });
        return .{ .label = at };
    }

    // `wide` is REX.W. `imm` bytes follow the operand: rip-relative
    // displacements count from the end of the instruction.
    fn encode(a: *Asm, prefix: ?u8, wide: bool, op: []const u8, reg: u4, rm: Rm, imm: u8, byte_reg: bool) Error!void {
        if (prefix) |p| try a.byte(p);
        var rex: u8 = if (wide) 0x48 else 0;
        if (reg >= 8) rex |= 0x44;
        const high = rm.high();
        if (high != 0) rex |= 0x40 | high;
        // sil, dil and friends need a REX prefix to exist.
        if (byte_reg and (reg >= 4 or (rm == .reg and rm.reg >= 4))) rex |= 0x40;
        if (rex != 0) try a.byte(rex);
        try a.code.appendSlice(a.gpa, op);
        try a.operand(reg, rm, imm);
    }

    fn operand(a: *Asm, reg: u4, rm: Rm, imm: u8) Error!void {
        const reg_bits = @as(u8, reg & 7) << 3;
        switch (rm) {
            .reg => |r| try a.byte(0xC0 | reg_bits | @as(u8, r & 7)),
            .mem => |m| if (m == .at) {
                const base = @as(u8, @backingInt(m.at.base)) & 7;
                const disp = m.at.disp;
                const mod: u8 = if (disp == 0 and base != 5) 0 else if (disp >= -128 and disp < 128) 0x40 else 0x80;
                if (m.at.index) |i| {
                    std.debug.assert(i != .rsp);
                    try a.byte(mod | reg_bits | 4);
                    try a.byte((@as(u8, m.at.scale) << 6) | ((@as(u8, @backingInt(i)) & 7) << 3) | base);
                } else {
                    try a.byte(mod | reg_bits | base);
                    if (base == 4) try a.byte(0x24);
                }
                if (mod == 0x40) try a.int(i8, @intCast(disp));
                if (mod == 0x80) try a.int(i32, disp);
            } else {
                try a.byte(reg_bits | 5);
                try a.fixups.append(a.gpa, .{ .at = a.here(), .to = m });
                try a.int(i32, -4 - @as(i32, imm));
            },
        }
    }

    // ---- Doubles ----

    pub fn movReg(a: *Asm, dst: Xmm, src: Xmm) Error!void {
        if (dst == src) return;
        try a.encode(null, false, &.{ 0x0F, 0x28 }, @backingInt(dst), .{ .reg = @backingInt(src) }, 0, false);
    }

    pub fn load(a: *Asm, dst: Xmm, src: Mem) Error!void {
        try a.encode(0xF2, false, &.{ 0x0F, 0x10 }, @backingInt(dst), .{ .mem = src }, 0, false);
    }

    pub fn store(a: *Asm, dst: Mem, src: Xmm) Error!void {
        try a.encode(0xF2, false, &.{ 0x0F, 0x11 }, @backingInt(src), .{ .mem = dst }, 0, false);
    }

    pub fn sse(a: *Asm, op: Sse, dst: Xmm, src: Src) Error!void {
        try a.encode(0xF2, false, &.{ 0x0F, @backingInt(op) }, @backingInt(dst), src.rm(), 0, false);
    }

    pub fn bits(a: *Asm, op: Packed, dst: Xmm, src: Src) Error!void {
        try a.encode(0x66, false, &.{ 0x0F, @backingInt(op) }, @backingInt(dst), src.rm(), 0, false);
    }

    /// Flags as for unsigned integers; unordered sets ZF, PF and CF.
    pub fn ucomi(a: *Asm, l: Xmm, r: Src) Error!void {
        try a.encode(0x66, false, &.{ 0x0F, 0x2E }, @backingInt(l), r.rm(), 0, false);
    }

    pub fn round(a: *Asm, dst: Xmm, src: Src, how: Round) Error!void {
        try a.encode(0x66, false, &.{ 0x0F, 0x3A, 0x0B }, @backingInt(dst), src.rm(), 1, false);
        try a.byte(@backingInt(how));
    }

    /// dst = dst * mul + add, rounded once. Needs FMA.
    pub fn fma(a: *Asm, dst: Xmm, mul: Xmm, add: Src) Error!void {
        const rm = add.rm();
        const reg = @backingInt(dst);
        const not_rxb = ~((@as(u8, reg >> 3) << 2) | rm.high()) << 5;
        try a.code.appendSlice(a.gpa, &.{ 0xC4, not_rxb | 2, 0x81 | (@as(u8, ~@backingInt(mul)) << 3), 0xA9 });
        try a.operand(reg, rm, 0);
    }

    pub fn zero(a: *Asm, dst: Xmm) Error!void {
        try a.encode(null, false, &.{ 0x0F, 0x57 }, @backingInt(dst), .{ .reg = @backingInt(dst) }, 0, false);
    }

    /// Truncates; NaN and out-of-range give the smallest integer.
    pub fn toInt(a: *Asm, wide: bool, dst: Gpr, src: Src) Error!void {
        try a.encode(0xF2, wide, &.{ 0x0F, 0x2C }, @backingInt(dst), src.rm(), 0, false);
    }

    pub fn toDouble(a: *Asm, wide: bool, dst: Xmm, src: Gpr) Error!void {
        // Clears the old value first: cvtsi2sd would wait for it.
        try a.zero(dst);
        try a.encode(0xF2, wide, &.{ 0x0F, 0x2A }, @backingInt(dst), .{ .reg = @backingInt(src) }, 0, false);
    }

    // ---- Integers ----

    pub fn mov(a: *Asm, dst: Gpr, src: Gpr) Error!void {
        if (dst == src) return;
        try a.encode(null, true, &.{0x8B}, @backingInt(dst), .{ .reg = @backingInt(src) }, 0, false);
    }

    pub fn movImm(a: *Asm, dst: Gpr, v: u64) Error!void {
        if (v == 0) return a.alu32(.xor, dst, dst);
        const r = @as(u8, @backingInt(dst));
        if (v <= 0xffff_ffff) {
            if (r >= 8) try a.byte(0x41);
            try a.byte(0xB8 | (r & 7));
            return a.int(u32, @intCast(v));
        }
        try a.byte(if (r >= 8) 0x49 else 0x48);
        try a.byte(0xB8 | (r & 7));
        try a.int(u64, v);
    }

    pub fn loadInt(a: *Asm, dst: Gpr, src: Mem) Error!void {
        try a.encode(null, true, &.{0x8B}, @backingInt(dst), .{ .mem = src }, 0, false);
    }

    pub fn storeInt(a: *Asm, dst: Mem, src: Gpr) Error!void {
        try a.encode(null, true, &.{0x89}, @backingInt(src), .{ .mem = dst }, 0, false);
    }

    /// Stores a sign-extended 32-bit immediate as 8 bytes.
    pub fn storeImm(a: *Asm, dst: Mem, v: i32) Error!void {
        try a.encode(null, true, &.{0xC7}, 0, .{ .mem = dst }, 4, false);
        try a.int(i32, v);
    }

    pub fn storeByte(a: *Asm, dst: Mem, v: u8) Error!void {
        try a.encode(null, false, &.{0xC6}, 0, .{ .mem = dst }, 1, false);
        try a.byte(v);
    }

    pub fn lea(a: *Asm, dst: Gpr, src: Mem) Error!void {
        try a.encode(null, true, &.{0x8D}, @backingInt(dst), .{ .mem = src }, 0, false);
    }

    pub fn alu(a: *Asm, op: Alu, dst: Gpr, src: Gpr) Error!void {
        try a.encode(null, true, &.{(@as(u8, @backingInt(op)) << 3) | 3}, @backingInt(dst), .{ .reg = @backingInt(src) }, 0, false);
    }

    pub fn alu32(a: *Asm, op: Alu, dst: Gpr, src: Gpr) Error!void {
        try a.encode(null, false, &.{(@as(u8, @backingInt(op)) << 3) | 3}, @backingInt(dst), .{ .reg = @backingInt(src) }, 0, false);
    }

    pub fn aluMem(a: *Asm, op: Alu, dst: Gpr, src: Mem) Error!void {
        try a.encode(null, true, &.{(@as(u8, @backingInt(op)) << 3) | 3}, @backingInt(dst), .{ .mem = src }, 0, false);
    }

    pub fn aluImm(a: *Asm, wide: bool, op: Alu, dst: Gpr, v: i32) Error!void {
        const short = v >= -128 and v < 128;
        try a.encode(null, wide, &.{if (short) 0x83 else 0x81}, @backingInt(op), .{ .reg = @backingInt(dst) }, 0, false);
        if (short) try a.int(i8, @intCast(v)) else try a.int(i32, v);
    }

    /// Compares 8 bytes of memory with a sign-extended immediate.
    pub fn cmpMemImm(a: *Asm, wide: bool, m: Mem, v: i32) Error!void {
        const short = v >= -128 and v < 128;
        try a.encode(null, wide, &.{if (short) 0x83 else 0x81}, @backingInt(Alu.cmp), .{ .mem = m }, if (short) 1 else 4, false);
        if (short) try a.int(i8, @intCast(v)) else try a.int(i32, v);
    }

    pub fn cmpByte(a: *Asm, m: Mem, v: u8) Error!void {
        try a.encode(null, false, &.{0x80}, @backingInt(Alu.cmp), .{ .mem = m }, 1, false);
        try a.byte(v);
    }

    pub fn testReg(a: *Asm, wide: bool, r: Gpr) Error!void {
        try a.encode(null, wide, &.{0x85}, @backingInt(r), .{ .reg = @backingInt(r) }, 0, false);
    }

    pub fn not(a: *Asm, r: Gpr) Error!void {
        try a.encode(null, true, &.{0xF7}, 2, .{ .reg = @backingInt(r) }, 0, false);
    }

    /// Unsigned edx:eax / src: quotient in eax, remainder in edx.
    pub fn div32(a: *Asm, src: Gpr) Error!void {
        try a.encode(null, false, &.{0xF7}, 6, .{ .reg = @backingInt(src) }, 0, false);
    }

    /// 64-bit shift of `r` by cl.
    pub fn shiftCl(a: *Asm, left: bool, r: Gpr) Error!void {
        try a.encode(null, true, &.{0xD3}, if (left) 4 else 7, .{ .reg = @backingInt(r) }, 0, false);
    }

    /// 0 or 1 in the whole register.
    pub fn setcc(a: *Asm, c: Cond, r: Gpr) Error!void {
        const n = @backingInt(r);
        try a.encode(null, false, &.{ 0x0F, 0x90 | @as(u8, @backingInt(c)) }, 0, .{ .reg = n }, 0, true);
        try a.encode(null, false, &.{ 0x0F, 0xB6 }, n, .{ .reg = n }, 0, true);
    }

    pub fn loadOffset32(a: *Asm, dst: Gpr, src: Mem) Error!void {
        try a.encode(null, true, &.{0x63}, @backingInt(dst), .{ .mem = src }, 0, false);
    }

    // ---- Control flow ----

    pub fn jmp(a: *Asm, l: Label) Error!void {
        try a.byte(0xE9);
        try a.rel(l);
    }

    pub fn jcc(a: *Asm, c: Cond, l: Label) Error!void {
        try a.byte(0x0F);
        try a.byte(0x80 | @as(u8, @backingInt(c)));
        try a.rel(l);
    }

    pub fn call(a: *Asm, l: Label) Error!void {
        try a.byte(0xE8);
        try a.rel(l);
    }

    fn rel(a: *Asm, l: Label) Error!void {
        try a.fixups.append(a.gpa, .{ .at = a.here(), .to = .{ .label = l } });
        try a.int(i32, -4);
    }

    pub fn callReg(a: *Asm, r: Gpr) Error!void {
        try a.encode(null, false, &.{0xFF}, 2, .{ .reg = @backingInt(r) }, 0, false);
    }

    pub fn jmpReg(a: *Asm, r: Gpr) Error!void {
        try a.encode(null, false, &.{0xFF}, 4, .{ .reg = @backingInt(r) }, 0, false);
    }

    pub fn ret(a: *Asm) Error!void {
        try a.byte(0xC3);
    }

    pub fn push(a: *Asm, r: Gpr) Error!void {
        const n = @as(u8, @backingInt(r));
        if (n >= 8) try a.byte(0x41);
        try a.byte(0x50 | (n & 7));
    }

    pub fn pop(a: *Asm, r: Gpr) Error!void {
        const n = @as(u8, @backingInt(r));
        if (n >= 8) try a.byte(0x41);
        try a.byte(0x58 | (n & 7));
    }

    /// Appends the pools, then resolves every label and constant.
    pub fn finish(a: *Asm) Error!void {
        while (a.here() % 16 != 0) try a.byte(0xCC);
        const masks_at = a.here();
        for (a.masks.items) |v| {
            try a.int(u64, v);
            try a.int(u64, v);
        }
        const scalars_at = a.here();
        for (a.scalars.items) |v| try a.int(u64, v);
        for (a.tables.items) |t| {
            a.bind(t.at);
            const at = a.here();
            for (t.entries) |e| try a.int(i32, @as(i32, @intCast(a.offsetOf(e))) - @as(i32, @intCast(at)));
        }
        for (a.fixups.items) |f| {
            const to: u32 = switch (f.to) {
                .at => unreachable,
                .scalar => |i| scalars_at + i * 8,
                .mask => |i| masks_at + i * 16,
                .label => |l| a.offsetOf(l),
            };
            std.debug.assert(to != unbound);
            const field = a.code.items[f.at..][0..4];
            // The field holds what to subtract for the bytes after it.
            const bias = std.mem.readInt(i32, field, .little);
            std.mem.writeInt(i32, field, @as(i32, @intCast(to)) - @as(i32, @intCast(f.at)) + bias, .little);
        }
    }
};

pub const Src = union(enum) {
    reg: Xmm,
    mem: Mem,

    fn rm(s: Src) Rm {
        return switch (s) {
            .reg => |r| .{ .reg = @backingInt(r) },
            .mem => |m| .{ .mem = m },
        };
    }
};

const Rm = union(enum) {
    reg: u4,
    mem: Mem,

    /// The X and B bits of a REX prefix: the operand uses registers 8-15.
    fn high(rm: Rm) u8 {
        switch (rm) {
            .reg => |r| return r >> 3,
            .mem => |m| {
                if (m != .at) return 0;
                const index: u8 = if (m.at.index) |i| @backingInt(i) >> 3 else 0;
                return index << 1 | @backingInt(m.at.base) >> 3;
            },
        }
    }
};
