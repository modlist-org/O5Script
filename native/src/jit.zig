//! Compiles a whole program to x86-64 machine code once it has run a few times.
//!
//! The interpreter defines what a program does. Compiled code only handles the
//! common case: before anything it cannot do exactly the same way (a failing
//! bounds check, an unexpected type, the step limit), it leaves its state as
//! the interpreter would have it and the interpreter carries on from that op.
//! So every error is still raised by vm.zig.
//!
//! Register use:
//!   rbx    Thread
//!   r12    first local of the running frame
//!   r13    first operand of the running frame
//!   r14    steps left
//!   r15    state slots
//!   xmm0-3   the numeric operand at that depth; deeper ones stay in memory
//!   xmm4-5   scratch, like rax, rcx, rdx, rsi, rdi and rbp
//!   xmm6-15  numeric locals
//!   r8-r11   integer form of a bounds-checked operand 0-3
const std = @import("std");
const builtin = @import("builtin");
const types = @import("types.zig");
const vm = @import("vm.zig");
const x64 = @import("x64.zig");
const flow = @import("flow.zig");

const Value = types.Value;
const Op = types.Op;
const Thread = vm.Thread;
const Val = flow.Val;
const Mem = x64.Mem;
const Src = x64.Src;
const Xmm = x64.Xmm;
const Gpr = x64.Gpr;
const Cond = x64.Cond;
const Label = x64.Label;
const Allocator = std.mem.Allocator;
const Error = flow.Error;

pub const supported = builtin.cpu.arch == .x86_64 and switch (builtin.os.tag) {
    .linux, .windows, .macos => true,
    else => false,
};

/// Runs that are interpreted before a program is compiled. Tests compile at
/// once, so every one of them exercises both engines.
pub const hot_runs: u32 = if (builtin.is_test) 0 else 2;
/// Value of Prog.runs for a program that stays interpreted.
pub const refused: u32 = 0xffff_ffff;
/// Status of a run that the interpreter has to finish.
pub const deopt_status: u32 = 0xffff_ffff;

const max_locals = vm.max_locals;
const value_size = @sizeOf(Value);
const meta_at = @offsetOf(Value, "str_len");
const ptr_at = @offsetOf(Value, "str_ptr");
const operand_regs = 4;
const first_local_reg = 6;
const pool_size = 16 - first_local_reg;
/// All helpers use one convention, so generated code is the same on every OS.
const helper_cc = vm.handler_cc;

/// Scratch space of generated code, and what it leaves behind when it stops.
pub const Regs = struct {
    xmm: [16]f64 = @splat(0),
    gpr: [4]u64 = @splat(0),
    steps: u64 = 0,
    rsp_limit: u64 = 0,
    trail_len: u64 = 0,
    /// One entry per native frame that was left, innermost first.
    trail: [vm.max_calls + 2]Left = @splat(.{}),
};
const Left = extern struct { site: u64 = 0, locals: u64 = 0, operands: u64 = 0 };

pub const Resume = struct { ip: usize, sp: usize, fp: usize, steps: usize };

/// How to turn compiled state at one op into interpreter state.
const Site = struct {
    ip: u32,
    /// Steps already charged for ops that did not run.
    refund: u32,
    sp: u16,
    base: u16,
    fixes: Range,
    frames: Range,
};
const Range = struct { from: u32, len: u32 };
const Fix = struct {
    local: bool,
    at: u16,
    how: enum { constant, reg, tag, copy },
    arg: u64 = 0,
};
/// A call that the interpreter must be able to return from.
const Frame = struct { ret_ip: u32, base: u16 };

pub const Code = struct {
    gpa: Allocator,
    text: []align(std.heap.page_size_min) u8,
    /// Per bytecode index: offset of the code that starts there, or 0.
    entries: []u32,
    sites: []Site,
    fixes: []Fix,
    frames: []Frame,
    state_kinds: []flow.Kind,
    dirty_locals: usize,
    runs: u32 = 0,
    deopts: u32 = 0,

    pub fn deinit(self: *Code) void {
        const gpa = self.gpa;
        unmap(self.text);
        gpa.free(self.entries);
        gpa.free(self.sites);
        gpa.free(self.fixes);
        gpa.free(self.frames);
        gpa.free(self.state_kinds);
        gpa.destroy(self);
    }

    pub inline fn entry(self: *const Code, ip: usize) ?usize {
        const at = self.entries[ip];
        return if (at == 0) null else @intFromPtr(self.text.ptr) + at;
    }

    pub inline fn enter(self: *Code, t: *Thread, at: usize, steps: usize) u32 {
        self.runs +%= 1;
        const start: *const fn (*Thread, usize, usize) callconv(helper_cc) u32 = @ptrCast(self.text.ptr);
        const status = start(t, at, steps);
        if (status != 0 and status != deopt_status) t.jit.trail_len = 0;
        return status;
    }

    /// Rebuilds interpreter state after `deopt_status`.
    pub fn reconstruct(self: *Code, t: *Thread) Resume {
        self.deopts +|= 1;
        const regs = &t.jit;
        var i = regs.trail_len;
        t.csp = 0;
        t.max_fp = 0;
        while (true) {
            i -= 1;
            const left = regs.trail[i];
            const site = self.sites[left.site];
            const locals: [*]Value = @ptrFromInt(left.locals);
            const operands: [*]Value = @ptrFromInt(left.operands);
            const fp: usize = locals - &t.locals;
            for (self.fixes[site.fixes.from..][0..site.fixes.len]) |fix| {
                const v = if (fix.local) &locals[fix.at] else &operands[fix.at];
                vm.setNum(v, switch (fix.how) {
                    .constant => @bitCast(fix.arg),
                    .reg => regs.xmm[fix.arg],
                    .tag => v.num,
                    .copy => locals[fix.arg].num,
                });
            }
            for (self.frames[site.frames.from..][0..site.frames.len]) |f| {
                t.calls[t.csp] = .{ .ret_ip = f.ret_ip, .prev_fp = @intCast(fp + f.base) };
                t.csp += 1;
            }
            if (i > 0) continue;
            regs.trail_len = 0;
            t.max_fp = fp + site.base;
            return .{
                .ip = site.ip,
                .sp = (operands - &t.stack) + site.sp,
                .fp = fp + site.base,
                .steps = regs.steps +% site.refund,
            };
        }
    }

    /// False when the assumptions about state no longer hold, or when the code
    /// leaves early too often to be worth it.
    pub fn stillGood(self: *const Code, prog: *const vm.Prog) bool {
        if (self.deopts > 64 and self.deopts > self.runs / 4) return false;
        return kindsHold(self.state_kinds, prog);
    }
};

fn kindsHold(kinds: []const flow.Kind, prog: *const vm.Prog) bool {
    for (kinds, prog.state_slots) |kind, v| switch (kind) {
        .num => if (v.val_type != .num) return false,
        .str => if (v.val_type != .str) return false,
        else => {},
    };
    return true;
}

/// Null when the program cannot be compiled.
pub fn compile(prog: *vm.Prog) ?*Code {
    if (!supported) return null;
    const cpu = Cpu.get();
    if (!cpu.sse41) return null;
    var arena = std.heap.ArenaAllocator.init(std.heap.c_allocator);
    defer arena.deinit();
    return build(prog, cpu, arena.allocator()) catch null;
}

fn build(prog: *vm.Prog, cpu: Cpu, gpa: Allocator) Error!*Code {
    var facts = try flow.Flow.init(gpa, prog);
    try facts.analyze();
    var gen = Gen{ .gpa = gpa, .a = .{ .gpa = gpa }, .f = &facts, .prog = prog, .cpu = cpu };
    const entries = try gpa.alloc(u32, prog.ops.len);
    @memset(entries, 0);
    const dirty = try gen.program(entries);

    const kinds = try gpa.alloc(flow.Kind, facts.states.len);
    for (facts.states, kinds) |s, *k| k.* = s.kind;
    // Interpreted runs came first and may have broken a type.
    if (!kindsHold(kinds, prog)) return error.Unsupported;

    const own = prog.allocator;
    const code = try own.create(Code);
    errdefer own.destroy(code);
    code.* = .{ .gpa = own, .text = undefined, .entries = &.{}, .sites = &.{}, .fixes = &.{}, .frames = &.{}, .state_kinds = &.{}, .dirty_locals = dirty };
    errdefer {
        own.free(code.entries);
        own.free(code.sites);
        own.free(code.fixes);
        own.free(code.frames);
        own.free(code.state_kinds);
    }
    code.entries = try own.dupe(u32, entries);
    code.sites = try own.dupe(Site, gen.sites.items);
    code.fixes = try own.dupe(Fix, gen.fixes.items);
    code.frames = try own.dupe(Frame, gen.frames.items);
    code.state_kinds = try own.dupe(flow.Kind, kinds);
    code.text = map(gen.a.code.items) orelse return error.Unsupported;
    return code;
}

// ---- Executable memory ----

const win = struct {
    extern "kernel32" fn VirtualAlloc(?*anyopaque, usize, u32, u32) callconv(.winapi) ?*anyopaque;
    extern "kernel32" fn VirtualProtect(*anyopaque, usize, u32, *u32) callconv(.winapi) c_int;
    extern "kernel32" fn VirtualFree(*anyopaque, usize, u32) callconv(.winapi) c_int;
    extern "kernel32" fn FlushInstructionCache(*anyopaque, *const anyopaque, usize) callconv(.winapi) c_int;
    extern "kernel32" fn GetCurrentProcess() callconv(.winapi) *anyopaque;
    const commit_reserve = 0x3000;
    const release = 0x8000;
    const read_write = 0x04;
    const execute_read = 0x20;
};

/// Copies `code` into fresh pages that are never writable and executable at once.
fn map(code: []const u8) ?[]align(std.heap.page_size_min) u8 {
    if (builtin.os.tag == .windows) {
        const raw = win.VirtualAlloc(null, code.len, win.commit_reserve, win.read_write) orelse return null;
        const pages = @as([*]align(std.heap.page_size_min) u8, @ptrCast(@alignCast(raw)))[0..code.len];
        @memcpy(pages, code);
        var old: u32 = 0;
        if (win.VirtualProtect(raw, code.len, win.execute_read, &old) == 0) {
            unmap(pages);
            return null;
        }
        _ = win.FlushInstructionCache(win.GetCurrentProcess(), raw, code.len);
        return pages;
    }
    const pages = std.posix.mmap(null, code.len, .{ .READ = true, .WRITE = true }, .{ .TYPE = .PRIVATE, .ANONYMOUS = true }, -1, 0) catch return null;
    @memcpy(pages, code);
    if (std.c.mprotect(pages.ptr, pages.len, .{ .READ = true, .EXEC = true }) != 0) {
        unmap(pages);
        return null;
    }
    return pages;
}

fn unmap(pages: []align(std.heap.page_size_min) u8) void {
    if (builtin.os.tag == .windows) {
        _ = win.VirtualFree(pages.ptr, 0, win.release);
    } else std.posix.munmap(pages);
}

pub const Cpu = packed struct(u8) {
    checked: bool = false,
    sse41: bool = false,
    fma: bool = false,
    _: u5 = 0,

    var cached: Cpu = .{};

    /// Every thread finds the same answer, so a race only repeats the work.
    pub fn get() Cpu {
        const seen = @atomicLoad(Cpu, &cached, .monotonic);
        if (seen.checked) return seen;
        const found = detect();
        @atomicStore(Cpu, &cached, found, .monotonic);
        return found;
    }

    fn detect() Cpu {
        const leaf = cpuid(1);
        // FMA also needs the OS to save the wide registers.
        const os_avx = leaf >> 27 & 3 == 3 and xgetbv() & 6 == 6;
        return .{ .checked = true, .sse41 = leaf >> 19 & 1 != 0, .fma = os_avx and leaf >> 12 & 1 != 0 };
    }

    fn cpuid(leaf: u32) u32 {
        var a: u32 = undefined;
        var b: u32 = undefined;
        var c: u32 = undefined;
        var d: u32 = undefined;
        asm volatile ("cpuid"
            : [a] "={eax}" (a),
              [b] "={ebx}" (b),
              [c] "={ecx}" (c),
              [d] "={edx}" (d),
            : [leaf] "{eax}" (leaf),
              [sub] "{ecx}" (@as(u32, 0)),
        );
        return c;
    }

    fn xgetbv() u32 {
        return asm volatile ("xgetbv"
            : [a] "={eax}" (-> u32),
            : [c] "{ecx}" (@as(u32, 0)),
            : .{ .edx = true });
    }
};

// ---- Helpers called by generated code ----
// Each returns 0 or an error status, or an answer the caller tests.

fn addInto(t: *Thread, l: *Value, r: *const Value) callconv(helper_cc) u32 {
    if (l.val_type == .num and r.val_type == .num) {
        l.num += r.num;
    } else l.* = vm.concat(t, l.*, r.*) catch |err| return vm.statusOf(err);
    return 0;
}

fn hostInto(t: *Thread, idx: usize, dst: *Value) callconv(helper_cc) u32 {
    vm.loadHost(t, idx, dst) catch |err| return vm.statusOf(err);
    return 0;
}

fn builtinInto(t: *Thread, packed_arg: i64, args: [*]Value) callconv(helper_cc) u32 {
    vm.callBuiltin(t, packed_arg, args) catch |err| return vm.statusOf(err);
    return 0;
}

fn isEqual(l: *const Value, r: *const Value) callconv(helper_cc) u32 {
    return @intFromBool(vm.valuesEqual(l, r));
}

fn isTruthy(v: *const Value) callconv(helper_cc) u32 {
    return @intFromBool(vm.truthy(v));
}

fn remainder(l: f64, r: f64) callconv(helper_cc) f64 {
    return vm.remNum(l, r);
}

// ---- Code generation ----

/// Where a number on the operand stack is. Constants are never stored at all:
/// `State` knows them. Other values are always in the operand's own slot.
const Loc = union(enum) {
    /// The operand's register, or its slot when it is too deep to have one.
    home,
    /// The operand's slot.
    mem,
    /// Still in the local it was loaded from.
    local: u16,
    /// Already in the register of the local it is about to be stored to.
    in: Xmm,
    /// Known from the way a branch goes.
    flags,
};

/// A test on the flags. Unordered comparisons need the parity flag too.
const Test = struct {
    cond: Cond,
    parity: enum { none, and_ordered, or_unordered } = .none,

    fn invert(self: Test) Test {
        return .{ .cond = self.cond.negate(), .parity = switch (self.parity) {
            .none => .none,
            .and_ordered => .or_unordered,
            .or_unordered => .and_ordered,
        } };
    }
};

/// Code placed after the root it belongs to.
const Cold = union(enum) {
    edge: struct { label: Label, block: u32, edge: flow.Edge, truth: ?bool, st: flow.State, locs: []Loc },
    rem: struct { label: Label, done: Label, l: Src, r: Src, dst: Xmm },
    host: struct { label: Label, done: Label, bail: Label, idx: i32, dst: Xmm },
};

const RootInfo = struct {
    labels: []Label,
    entry: u32,
    reg_of: []?Xmm,
    busy: []flow.SlotSet,
    /// Worst case of what one activation needs, counted from its own base.
    locals: usize,
    calls: usize,
    /// The same including callees, once computed.
    total: ?Gen.Need = null,
};

const Gen = struct {
    gpa: Allocator,
    a: x64.Asm,
    f: *flow.Flow,
    prog: *vm.Prog,
    cpu: Cpu,

    sites: std.ArrayList(Site) = .empty,
    fixes: std.ArrayList(Fix) = .empty,
    frames: std.ArrayList(Frame) = .empty,
    site_labels: std.ArrayList(Label) = .empty,
    cold: std.ArrayList(Cold) = .empty,
    infos: std.AutoHashMapUnmanaged(*flow.Root, *RootInfo) = .empty,

    bail_common: Label = undefined,
    trail_common: Label = undefined,
    rem_slow: Label = undefined,
    check_calls: bool = false,
    check_locals: bool = false,
    check_operands: bool = false,

    // The block being generated.
    root: *flow.Root = undefined,
    info: *RootInfo = undefined,
    b: *flow.Block = undefined,
    block: u32 = 0,
    next: ?u32 = null,
    stop: u32 = 0,
    st: flow.State = undefined,
    locs: []Loc = &.{},
    has_int: [operand_regs]bool = @splat(false),
    bail_at: ?Label = null,

    fn program(g: *Gen, entries: []u32) Error!usize {
        const a = &g.a;
        for (g.f.roots.items) |r| try g.infos.put(g.gpa, r, try g.plan(r));
        const dirty = try g.limits();

        // rdi: Thread, rsi: code to run, rdx: steps.
        const saved = [_]Gpr{ .rbx, .rbp, .r12, .r13, .r14, .r15 };
        for (saved) |r| try a.push(r);
        try a.mov(.rbx, .rdi);
        try a.lea(.r12, threadMem("locals"));
        try a.lea(.r13, threadMem("stack"));
        try a.mov(.r14, .rdx);
        try a.movImm(.r15, @intFromPtr(g.prog.state_slots.ptr));
        if (g.check_calls) {
            try a.lea(.rax, .{ .at = .{ .base = .rsp, .disp = -8 * @as(i32, vm.max_calls + 1) } });
            try a.storeInt(regsMem("rsp_limit", 0), .rax);
        }
        try a.callReg(.rsi);
        var i = saved.len;
        while (i > 0) {
            i -= 1;
            try a.pop(saved[i]);
        }
        try a.ret();

        g.bail_common = try a.newLabel();
        g.trail_common = try a.newLabel();
        g.rem_slow = try a.newLabel();
        a.bind(g.bail_common);
        for (0..16) |n| {
            if (n == 4 or n == 5) continue;
            try a.store(regsMem("xmm", n * 8), @fromBackingInt(@intCast(n)));
        }
        try a.storeInt(regsMem("steps", 0), .r14);
        try a.movImm(.rax, deopt_status);
        a.bind(g.trail_common);
        try a.loadInt(.rcx, regsMem("trail_len", 0));
        try a.lea(.rsi, .{ .at = .{ .base = .rcx, .index = .rcx, .scale = 1 } });
        try a.lea(.rsi, .{ .at = .{ .base = .rbx, .index = .rsi, .scale = 3, .disp = regsMem("trail", 0).at.disp } });
        try a.storeInt(Mem.of(.rsi, @offsetOf(Left, "site")), .rdx);
        try a.storeInt(Mem.of(.rsi, @offsetOf(Left, "locals")), .r12);
        try a.storeInt(Mem.of(.rsi, @offsetOf(Left, "operands")), .r13);
        try a.aluImm(true, .add, .rcx, 1);
        try a.storeInt(regsMem("trail_len", 0), .rcx);
        try a.ret();
        try g.remSlow();

        for (g.f.roots.items) |r| try g.rootCode(r);
        for (g.site_labels.items, 0..) |l, id| {
            a.bind(l);
            try a.movImm(.rdx, id);
            // Only a call site records a return into its own frame.
            try a.jmp(if (g.sites.items[id].refund == call_site) g.trail_common else g.bail_common);
        }
        try a.finish();
        if (a.here() > 1 << 20) return error.Unsupported;

        for (g.f.roots.items) |r| {
            if (r.called) continue;
            const info = g.infos.get(r).?;
            entries[r.func.entry] = a.offsetOf(info.labels[info.entry]);
        }
        return dirty;
    }

    const call_site: u32 = 0xffff_ffff;

    fn threadMem(comptime field: []const u8) Mem {
        return .of(.rbx, @offsetOf(Thread, field));
    }

    fn regsMem(comptime field: []const u8, extra: usize) Mem {
        return .of(.rbx, @offsetOf(Thread, "jit") + @offsetOf(Regs, field) + extra);
    }

    // ---- Planning ----

    /// Gives registers to the numeric locals used most, counting loops.
    fn plan(g: *Gen, root: *flow.Root) Error!*RootInfo {
        const blocks = root.blocks.items;
        const info = try g.gpa.create(RootInfo);
        info.* = .{
            .labels = try g.gpa.alloc(Label, blocks.len),
            .entry = 0,
            .reg_of = try g.gpa.alloc(?Xmm, root.slots),
            .busy = try g.gpa.alloc(flow.SlotSet, blocks.len),
            .locals = 0,
            .calls = 0,
        };
        for (info.labels) |*l| l.* = try g.a.newLabel();
        for (blocks, 0..) |b, i| {
            if (b.start == root.func.entry and b.ctx == 0) info.entry = @intCast(i);
        }
        @memset(info.reg_of, null);

        const weights = try g.gpa.alloc(u64, root.slots);
        @memset(weights, 0);
        for (blocks, info.busy) |b, *busy| {
            busy.* = b.live_in;
            busy.setUnion(b.live_out);
            for (b.uses) |u| {
                busy.set(u.slot);
                weights[u.slot] += std.math.pow(u64, 10, @min(b.loop, 8));
            }
        }
        var taken: [pool_size][]bool = undefined;
        for (&taken) |*t| {
            t.* = try g.gpa.alloc(bool, blocks.len);
            @memset(t.*, false);
        }
        while (true) {
            var best: usize = 0;
            for (weights, 0..) |w, s| {
                if (w > weights[best]) best = s;
            }
            if (weights[best] == 0) break;
            weights[best] = 0;
            if (root.mixed.isSet(best) or root.resident.isSet(best)) continue;
            for (&taken, 0..) |t, n| {
                const free = for (t, info.busy) |used, busy| {
                    if (used and busy.isSet(best)) break false;
                } else true;
                if (!free) continue;
                info.reg_of[best] = @fromBackingInt(@intCast(first_local_reg + n));
                for (t, info.busy) |*used, busy| used.* = used.* or busy.isSet(best);
                break;
            }
        }

        const extent = vm.localExtent(g.prog);
        info.locals = @max(root.slots, extent);
        for (blocks) |b| {
            if (b.term != .call and b.term != .inlined) continue;
            const ctx = root.ctxs.items[b.ctx];
            const shift = vm.callShift(g.f.op(b.end - 1));
            if (b.term == .inlined) info.locals = @max(info.locals, ctx.base + shift + extent);
            info.calls = @max(info.calls, @as(usize, ctx.depth) + @intFromBool(b.term == .inlined));
        }
        return info;
    }

    const Need = struct { locals: usize = 0, operands: usize = 0, calls: usize = 0 };

    /// Decides which limits calls must check at run time. Returns how many
    /// locals a run can touch.
    fn limits(g: *Gen) Error!usize {
        var worst = Need{};
        if (!g.f.recursive) {
            for (g.f.roots.items) |r| {
                const n = try g.need(r);
                worst = .{ .locals = @max(worst.locals, n.locals), .operands = @max(worst.operands, n.operands), .calls = @max(worst.calls, n.calls) };
            }
            const fits = worst.locals <= max_locals and worst.operands <= vm.max_stack and worst.calls <= vm.max_calls;
            return if (fits) worst.locals else error.Unsupported;
        }
        // The call depth is checked, which also bounds the rest.
        g.check_calls = true;
        var step = Need{};
        for (g.f.roots.items) |r| {
            const info = g.infos.get(r).?;
            if (info.locals > max_locals) return error.Unsupported;
            worst.locals = @max(worst.locals, info.locals);
            worst.operands = @max(worst.operands, r.max_depth);
            for (r.blocks.items) |b| {
                if (b.term != .call) continue;
                step.locals = @max(step.locals, r.ctxs.items[b.ctx].base + vm.callShift(g.f.op(b.end - 1)));
                // The next block starts with the result on top.
                step.operands = @max(step.operands, r.blocks.items[b.edges[0].to].depth - 1);
            }
        }
        worst.locals += step.locals * vm.max_calls;
        worst.operands += step.operands * vm.max_calls;
        g.check_locals = worst.locals > max_locals;
        g.check_operands = worst.operands > vm.max_stack;
        return @min(worst.locals, max_locals);
    }

    /// What one activation and everything it calls can use at most.
    fn need(g: *Gen, r: *flow.Root) Error!Need {
        const info = g.infos.get(r).?;
        if (info.total) |n| return n;
        var n = Need{ .locals = info.locals, .operands = r.max_depth, .calls = info.calls };
        for (r.blocks.items) |b| {
            if (b.term != .call) continue;
            const ctx = r.ctxs.items[b.ctx];
            const inner = try g.need(g.calleeOf(b).root orelse return error.Unsupported);
            n.locals = @max(n.locals, ctx.base + vm.callShift(g.f.op(b.end - 1)) + inner.locals);
            n.operands = @max(n.operands, r.max_depth + inner.operands);
            n.calls = @max(n.calls, ctx.depth + 1 + inner.calls);
        }
        info.total = n;
        return n;
    }

    fn calleeOf(g: *Gen, b: flow.Block) *flow.Func {
        return g.f.funcs.get(@truncate(@as(u64, @bitCast(g.f.op(b.end - 1).arg)))).?;
    }

    // ---- Roots and blocks ----

    fn rootCode(g: *Gen, root: *flow.Root) Error!void {
        const a = &g.a;
        g.root = root;
        g.info = g.infos.get(root).?;
        g.st = .{ .stack = try g.gpa.alloc(Val, root.max_depth + 1), .sp = 0, .slots = try g.gpa.alloc(Val, root.slots) };
        @memset(g.st.stack, .{});
        g.locs = try g.gpa.alloc(Loc, root.max_depth + 1);
        const blocks = root.blocks.items;
        for (blocks, 0..) |*b, i| {
            if (b.in == null) continue;
            g.next = for (blocks[i + 1 ..], i + 1..) |n, j| {
                if (n.in != null) break @intCast(j);
            } else null;
            g.enterBlock(@intCast(i));
            a.bind(g.info.labels[i]);
            try g.blockCode();
        }
        g.next = null;
        var i: usize = 0;
        while (i < g.cold.items.len) : (i += 1) switch (g.cold.items[i]) {
            .edge => |c| {
                g.enterBlock(c.block);
                g.st.copyFrom(c.st);
                @memcpy(g.locs, c.locs);
                a.bind(c.label);
                try g.edgeCode(c.edge, c.truth);
                try a.jmp(g.info.labels[c.edge.to]);
            },
            .rem => |c| {
                a.bind(c.label);
                try g.move(.x4, c.l);
                try g.move(.x5, c.r);
                try a.call(g.rem_slow);
                try a.movReg(c.dst, .x4);
                try a.jmp(c.done);
            },
            .host => |c| {
                a.bind(c.label);
                try a.cmpMemImm(true, threadMem("host_value_count"), c.idx);
                try a.jcc(.be, c.bail);
                try a.loadInt(.rax, threadMem("host_values"));
                const v = Mem.of(.rax, @as(usize, @intCast(c.idx)) * value_size);
                try a.cmpByte(v.plus(@offsetOf(types.O5HostValue, "val_type")), 0);
                try a.jcc(.ne, c.bail);
                try a.load(c.dst, v);
                try a.jmp(c.done);
            },
        };
        g.cold = .empty;
    }

    fn enterBlock(g: *Gen, i: u32) void {
        g.block = i;
        g.b = &g.root.blocks.items[i];
        g.st.copyFrom(g.b.in.?);
        @memset(g.locs, .home);
        g.has_int = @splat(false);
        g.bail_at = null;
        g.stop = g.b.stops_at orelse g.b.end;
    }

    fn blockCode(g: *Gen) Error!void {
        const b = g.b;
        if (g.stop > b.start) {
            try g.a.aluImm(true, .sub, .r14, @intCast(g.stop - b.start));
            try g.a.jcc(.s, try g.bail(b.start));
        }
        var ip = b.start;
        while (ip < g.stop) {
            g.bail_at = null;
            ip = try g.opCode(ip);
        }
        if (b.stops_at) |at| {
            g.bail_at = null;
            return g.a.jmp(try g.bail(at));
        }
        if (b.term == .fall) try g.leaveBy(0, null);
    }

    /// The effect on what is known. Fails if the analysis has not settled.
    fn apply(g: *Gen, ip: u32) Error!void {
        try g.f.apply(g.root, g.b, ip, &g.st);
        if (g.st.dead) return error.Unsupported;
    }

    fn setLoc(g: *Gen, d: usize, loc: Loc) void {
        g.locs[d] = loc;
        if (d < operand_regs) g.has_int[d] = false;
    }

    // ---- Leaving compiled code ----

    /// Slots still needed from op `ip` of this block on.
    fn liveFrom(g: *Gen, ip: u32) flow.SlotSet {
        var live = g.b.live_out;
        var n = g.b.uses.len;
        while (n > 0 and g.b.uses[n - 1].ip >= ip) {
            n -= 1;
            live.setValue(g.b.uses[n].slot, !g.b.uses[n].write);
        }
        return live;
    }

    /// Where to jump, before op `ip` has changed anything, to let the
    /// interpreter run it.
    fn bail(g: *Gen, ip: u32) Error!Label {
        if (g.bail_at) |l| return l;
        const l = try g.addSite(ip, g.stop - ip, g.liveFrom(ip), &.{});
        g.bail_at = l;
        return l;
    }

    fn addSite(g: *Gen, ip: u32, refund: u32, live: flow.SlotSet, own_call: []const Frame) Error!Label {
        const from: u32 = @intCast(g.fixes.items.len);
        const fixes = &g.fixes;
        for (g.st.slots, 0..) |v, s| {
            if (v.undef or v.kind == .none or !live.isSet(s) or g.root.resident.isSet(s)) continue;
            const at: u16 = @intCast(s);
            if (v.known) {
                try fixes.append(g.gpa, .{ .local = true, .at = at, .how = .constant, .arg = @bitCast(v.num) });
            } else if (v.kind == .num) {
                const reg = g.info.reg_of[s];
                // A call site has every register in memory already.
                if (reg != null and own_call.len == 0) {
                    try fixes.append(g.gpa, .{ .local = true, .at = at, .how = .reg, .arg = @backingInt(reg.?) });
                } else try fixes.append(g.gpa, .{ .local = true, .at = at, .how = .tag });
            }
        }
        for (g.st.stack[0..g.st.sp], g.locs[0..g.st.sp], 0..) |v, loc, d| {
            const at: u16 = @intCast(d);
            if (v.known) {
                try fixes.append(g.gpa, .{ .local = false, .at = at, .how = .constant, .arg = @bitCast(v.num) });
            } else if (v.kind == .num) try fixes.append(g.gpa, switch (loc) {
                .home => if (d < operand_regs) .{ .local = false, .at = at, .how = .reg, .arg = d } else .{ .local = false, .at = at, .how = .tag },
                .mem => .{ .local = false, .at = at, .how = .tag },
                .local => |s| if (g.info.reg_of[s]) |r| .{ .local = false, .at = at, .how = .reg, .arg = @backingInt(r) } else .{ .local = false, .at = at, .how = .copy, .arg = s },
                .in, .flags => return error.Unsupported,
            });
        }
        const frames_from: u32 = @intCast(g.frames.items.len);
        try g.callChain(g.b.ctx);
        try g.frames.appendSlice(g.gpa, own_call);
        try g.sites.append(g.gpa, .{
            .ip = ip,
            .refund = refund,
            .sp = g.st.sp,
            .base = g.root.ctxs.items[g.b.ctx].base,
            .fixes = .{ .from = from, .len = @intCast(fixes.items.len - from) },
            .frames = .{ .from = frames_from, .len = @intCast(g.frames.items.len - frames_from) },
        });
        const l = try g.a.newLabel();
        try g.site_labels.append(g.gpa, l);
        return l;
    }

    /// The calls that led into an inlined body, outermost first.
    fn callChain(g: *Gen, ctx_id: u16) Error!void {
        const ctx = g.root.ctxs.items[ctx_id];
        const parent = ctx.parent orelse return;
        try g.callChain(parent);
        try g.frames.append(g.gpa, .{ .ret_ip = ctx.ret_ip, .base = g.root.ctxs.items[parent].base });
    }

    // ---- Values ----

    fn operandMem(d: usize) Mem {
        return .of(.r13, d * value_size);
    }

    fn localMem(s: usize) Mem {
        return .of(.r12, s * value_size);
    }

    fn stateMem(s: usize) Mem {
        return .of(.r15, s * value_size);
    }

    fn slotSrc(g: *Gen, s: usize) Error!Src {
        const v = g.st.slots[s];
        if (v.known) return .{ .mem = try g.a.scalar(@bitCast(v.num)) };
        return if (g.info.reg_of[s]) |r| .{ .reg = r } else .{ .mem = localMem(s) };
    }

    /// The `num` field of an operand.
    fn src(g: *Gen, d: usize) Error!Src {
        const v = g.st.stack[d];
        if (v.known) return .{ .mem = try g.a.scalar(@bitCast(v.num)) };
        if (v.kind != .num) return .{ .mem = operandMem(d) };
        return switch (g.locs[d]) {
            .home => if (d < operand_regs) .{ .reg = @fromBackingInt(@intCast(d)) } else .{ .mem = operandMem(d) },
            .mem => .{ .mem = operandMem(d) },
            .local => |s| g.slotSrc(s),
            .in => |r| .{ .reg = r },
            .flags => error.Unsupported,
        };
    }

    fn move(g: *Gen, dst: Xmm, from: Src) Error!void {
        switch (from) {
            .reg => |r| try g.a.movReg(dst, r),
            .mem => |m| if (m == .scalar and g.a.scalars.items[m.scalar] == 0) {
                try g.a.zero(dst);
            } else try g.a.load(dst, m),
        }
    }

    /// `from` in some register: its own, or `scratch`.
    fn inReg(g: *Gen, from: Src, scratch: Xmm) Error!Xmm {
        if (from == .reg) return from.reg;
        try g.move(scratch, from);
        return scratch;
    }

    fn storeConst(g: *Gen, dst: Mem, n: f64) Error!void {
        const bits: i64 = @bitCast(n);
        if (std.math.cast(i32, bits)) |small| return g.a.storeImm(dst, small);
        try g.a.movImm(.rax, @bitCast(bits));
        try g.a.storeInt(dst, .rax);
    }

    fn storeTag(g: *Gen, v: Mem) Error!void {
        try g.a.storeImm(v.plus(meta_at), 0);
    }

    fn copyValue(g: *Gen, dst: Mem, from: Mem) Error!void {
        inline for (.{ .{ 0, Gpr.rax }, .{ ptr_at, Gpr.rdx }, .{ meta_at, Gpr.rsi } }) |w| try g.a.loadInt(w[1], from.plus(w[0]));
        inline for (.{ .{ 0, Gpr.rax }, .{ ptr_at, Gpr.rdx }, .{ meta_at, Gpr.rsi } }) |w| try g.a.storeInt(dst.plus(w[0]), w[1]);
    }

    fn homeReg(d: usize) Xmm {
        return if (d < operand_regs) @fromBackingInt(@intCast(d)) else .x4;
    }

    /// Records that operand `d` was computed into `r`, one of homeReg or the
    /// register that destFor picked.
    fn finish(g: *Gen, d: usize, r: Xmm) Error!void {
        if (d >= operand_regs and r == .x4) try g.a.store(operandMem(d), r);
        g.setLoc(d, if (r == homeReg(d)) .home else .{ .in = r });
    }

    /// Where to compute operand `d` at `ip`: straight in a local's register
    /// when the next op stores it there.
    fn destFor(g: *Gen, ip: u32, d: usize, other: ?Src) Xmm {
        if (ip + 1 < g.stop) {
            const o = g.f.op(ip + 1);
            if (o.code == .store_local) {
                const s = g.root.ctxs.items[g.b.ctx].base + @as(usize, @intCast(o.arg));
                if (g.info.reg_of[s]) |r| {
                    const wanted = if (other) |x| x == .reg and x.reg == r else false;
                    const pending = for (g.locs[0..d], g.st.stack[0..d]) |loc, v| {
                        if (!v.known and loc == .local and loc.local == s) break true;
                    } else false;
                    if (!wanted and !pending) return r;
                }
            }
        }
        return homeReg(d);
    }

    fn toHome(g: *Gen, d: usize) Error!void {
        const v = g.st.stack[d];
        if (v.known or v.kind != .num) return;
        const from = try g.src(d);
        if (d < operand_regs) {
            try g.move(@fromBackingInt(@intCast(d)), from);
        } else if (g.locs[d] != .home and g.locs[d] != .mem) {
            try g.a.store(operandMem(d), try g.inReg(from, .x4));
        }
        g.locs[d] = .home;
    }

    /// Puts the number in the operand's slot, leaving the type alone.
    fn toMem(g: *Gen, d: usize) Error!void {
        const v = g.st.stack[d];
        if (v.known or v.kind != .num) return;
        if (g.locs[d] != .mem and !(g.locs[d] == .home and d >= operand_regs)) {
            try g.a.store(operandMem(d), try g.inReg(try g.src(d), .x4));
        }
        g.locs[d] = .mem;
    }

    /// Makes the operand's slot a complete Value.
    fn toFull(g: *Gen, d: usize) Error!void {
        const v = g.st.stack[d];
        if (v.kind != .num) return;
        if (v.known) try g.storeConst(operandMem(d), v.num) else try g.toMem(d);
        try g.storeTag(operandMem(d));
    }

    /// Operands still reading slot `s` get their own copy before it changes.
    fn release(g: *Gen, s: usize, below: usize) Error!void {
        for (0..below) |d| {
            if (!g.st.stack[d].known and g.st.stack[d].kind == .num and g.locs[d] == .local and g.locs[d].local == s) try g.toHome(d);
        }
    }

    fn storeSlot(g: *Gen, s: usize, d: usize) Error!void {
        try g.release(s, d);
        const v = g.st.stack[d];
        if (v.kind != .num) return g.copyValue(localMem(s), operandMem(d));
        const resident = g.root.resident.isSet(s);
        if (v.known and !resident) return;
        if (g.info.reg_of[s]) |r| return g.move(r, try g.src(d));
        if (v.known) {
            try g.storeConst(localMem(s), v.num);
        } else try g.a.store(localMem(s), try g.inReg(try g.src(d), .x4));
        const old = g.st.slots[s];
        if (resident and (old.undef or old.kind != .num)) try g.storeTag(localMem(s));
    }

    /// `s = s op rhs`, all numbers.
    fn updateSlot(g: *Gen, ip: u32, s: usize, op: x64.Sse, rhs: Src) Error!void {
        try g.release(s, g.st.sp);
        const old = g.st.slots[s];
        const from = try g.slotSrc(s);
        try g.apply(ip);
        const v = g.st.slots[s];
        const resident = g.root.resident.isSet(s);
        if (v.known and !resident) return;
        if (g.info.reg_of[s]) |r| {
            try g.move(r, from);
            return g.a.sse(op, r, rhs);
        }
        try g.move(.x4, from);
        try g.a.sse(op, .x4, rhs);
        try g.a.store(localMem(s), .x4);
        if (resident and old.kind != .num) try g.storeTag(localMem(s));
    }

    // ---- Calls to helpers ----

    /// Saves what a call may clobber. Returns the locals to bring back.
    fn saveRegs(g: *Gen, below: usize, live: flow.SlotSet) Error!flow.SlotSet {
        var keep = live;
        for (0..below) |d| {
            if (g.st.stack[d].known or g.st.stack[d].kind != .num) continue;
            if (g.locs[d] == .local) keep.set(g.locs[d].local) else try g.toMem(d);
        }
        var saved: flow.SlotSet = .empty;
        for (g.info.reg_of, 0..) |reg, s| {
            const v = g.st.slots[s];
            if (reg == null or !keep.isSet(s) or v.undef or v.known) continue;
            try g.a.store(localMem(s), reg.?);
            saved.set(s);
        }
        return saved;
    }

    fn restoreRegs(g: *Gen, saved: flow.SlotSet) Error!void {
        for (g.info.reg_of, 0..) |reg, s| {
            if (saved.isSet(s)) try g.a.load(reg.?, localMem(s));
        }
        g.has_int = @splat(false);
    }

    fn callHelper(g: *Gen, func: usize) Error!void {
        const a = &g.a;
        try a.movImm(.rax, func);
        try a.mov(.rbp, .rsp);
        try a.aluImm(true, .@"and", .rsp, -16);
        try a.callReg(.rax);
        try a.mov(.rsp, .rbp);
    }

    /// Returns the error in eax, if any, to whoever called this root.
    fn checkStatus(g: *Gen) Error!void {
        const ok = try g.a.newLabel();
        try g.a.testReg(false, .rax);
        try g.a.jcc(.e, ok);
        try g.a.ret();
        g.a.bind(ok);
    }

    /// Shared slow path of `%`: xmm4 = xmm4 % xmm5, everything else survives.
    fn remSlow(g: *Gen) Error!void {
        const a = &g.a;
        a.bind(g.rem_slow);
        for (0..16) |n| if (n != 4 and n != 5) try a.store(regsMem("xmm", n * 8), @fromBackingInt(@intCast(n)));
        for (0..4) |n| try a.storeInt(regsMem("gpr", n * 8), @fromBackingInt(@intCast(8 + n)));
        try a.movReg(.x0, .x4);
        try a.movReg(.x1, .x5);
        try g.callHelper(@intFromPtr(&remainder));
        try a.movReg(.x4, .x0);
        for (0..16) |n| if (n != 4 and n != 5) try a.load(@fromBackingInt(@intCast(n)), regsMem("xmm", n * 8));
        for (0..4) |n| try a.loadInt(@fromBackingInt(@intCast(8 + n)), regsMem("gpr", n * 8));
        try a.ret();
    }

    // ---- Edges ----

    fn goto(g: *Gen, to: u32) Error!void {
        if (g.next != to) try g.a.jmp(g.info.labels[to]);
    }

    /// Ends the block by its only possible edge.
    fn leaveBy(g: *Gen, i: usize, truth: ?bool) Error!void {
        const e = g.b.edges[i];
        try g.edgeCode(e, truth);
        try g.goto(e.to);
    }

    /// Moves values to where the target block expects them. `truth` is the
    /// tested value a branch left on the stack, when it is only in the flags.
    fn edgeCode(g: *Gen, e: flow.Edge, truth: ?bool) Error!void {
        const a = &g.a;
        if (truth) |t| if (g.st.stack[g.st.sp - 1].boolean) {
            g.st.stack[g.st.sp - 1] = .constant(if (t) 1 else 0);
        };
        const to = &g.root.blocks.items[e.to];
        if (e.cost > 0) {
            try a.aluImm(true, .sub, .r14, e.cost);
            try a.jcc(.s, try g.addSite(e.ip, e.cost, to.live_in, &.{}));
        }
        try g.f.takeEdge(g.root, g.b, e, &g.st);
        const in = to.in orelse return error.Unsupported;
        for (0..g.st.sp) |d| try g.deliver(d, in.stack[d], if (d < operand_regs) @fromBackingInt(@intCast(d)) else null);
        for (g.st.slots, in.slots, 0..) |v, want, s| {
            if (!to.live_in.isSet(s) or g.root.resident.isSet(s) or v.undef or v.kind == .none) continue;
            if (v.known) {
                if (want.known) continue;
                if (g.info.reg_of[s]) |r| {
                    try g.move(r, try g.slotSrc(s));
                    continue;
                }
                try g.storeConst(localMem(s), v.num);
            }
            if (v.kind == .num and want.kind == .any) try g.storeTag(localMem(s));
        }
    }

    /// Operand `d` as the target expects it: a number in `reg`, or in the
    /// operand's slot when there is none, or a complete Value in the slot.
    fn deliver(g: *Gen, d: usize, want: Val, reg: ?Xmm) Error!void {
        const v = g.st.stack[d];
        if (want.known) return;
        if (want.kind != .num) return g.toFull(d);
        if (reg) |r| return g.move(r, try g.src(d));
        if (v.known) try g.storeConst(operandMem(d), v.num) else try g.toMem(d);
    }

    fn jumpIf(g: *Gen, t: Test, l: Label) Error!void {
        const a = &g.a;
        switch (t.parity) {
            .none => try a.jcc(t.cond, l),
            .or_unordered => {
                try a.jcc(.p, l);
                try a.jcc(t.cond, l);
            },
            .and_ordered => {
                const skip = try a.newLabel();
                try a.jcc(.p, skip);
                try a.jcc(t.cond, l);
                a.bind(skip);
            },
        }
    }

    /// Label that takes edge `i`: the target itself when nothing has to move.
    fn edgeLabel(g: *Gen, e: flow.Edge, truth: ?bool) Error!Label {
        const a = &g.a;
        const st = flow.State{ .stack = try g.gpa.dupe(Val, g.st.stack), .sp = g.st.sp, .slots = try g.gpa.dupe(Val, g.st.slots) };
        const locs = try g.gpa.dupe(Loc, g.locs);
        const code = a.code.items.len;
        const fixups = a.fixups.items.len;
        try g.edgeCode(e, truth);
        const trivial = a.code.items.len == code;
        a.code.shrinkRetainingCapacity(code);
        a.fixups.shrinkRetainingCapacity(fixups);
        g.st.copyFrom(st);
        @memcpy(g.locs, locs);
        if (trivial) return g.info.labels[e.to];
        const l = try a.newLabel();
        try g.cold.append(g.gpa, .{ .edge = .{ .label = l, .block = g.block, .edge = e, .truth = truth, .st = st, .locs = locs } });
        return l;
    }

    /// Ends the block on its two edges; edge 0 when `t` holds.
    fn branch(g: *Gen, t: Test, kept: bool, on_jump: bool) Error!void {
        const e = g.b.edges;
        const l = try g.edgeLabel(e[0], if (kept) on_jump else null);
        try g.jumpIf(t, l);
        try g.leaveBy(1, if (kept) !on_jump else null);
    }

    // ---- Tests ----

    /// The ops after a test at `ip` when they are only `lnot`, `dup` and the
    /// block's final branch, so the value never has to exist.
    const Fused = struct { invert: bool, kept: bool };

    fn fusedAfter(g: *Gen, ip: u32) ?Fused {
        if (g.b.term != .branch or g.b.stops_at != null) return null;
        var f = Fused{ .invert = false, .kept = false };
        var i = ip + 1;
        while (i < g.b.end - 1) : (i += 1) switch (g.f.op(i).code) {
            .lnot => {
                if (f.kept) return null;
                f.invert = !f.invert;
            },
            .dup => {
                if (i != g.b.end - 2) return null;
                f.kept = true;
            },
            else => return null,
        };
        return f;
    }

    /// Finishes an op at `ip` whose result, operand `d`, is test `t`. The flags
    /// are set and the op is applied. Returns the next op to generate.
    fn testResult(g: *Gen, ip: u32, d: usize, t: Test) Error!u32 {
        if (g.fusedAfter(ip)) |f| {
            g.setLoc(d, .flags);
            for (ip + 1..g.b.end) |i| {
                try g.apply(@intCast(i));
                if (g.st.sp > 0) g.locs[g.st.sp - 1] = if (g.st.sp > d) .flags else g.locs[g.st.sp - 1];
            }
            const on_jump = g.f.op(g.b.end - 1).code == .jmp_if_nonzero;
            try g.branch(if (f.invert == on_jump) t.invert() else t, f.kept, on_jump);
            return g.b.end;
        }
        const a = &g.a;
        try a.setcc(t.cond, .rax);
        if (t.parity != .none) {
            try a.setcc(if (t.parity == .and_ordered) .np else .p, .rcx);
            try a.alu32(if (t.parity == .and_ordered) .@"and" else .@"or", .rax, .rcx);
        }
        const r = homeReg(d);
        try a.toDouble(false, r, .rax);
        try g.finish(d, r);
        return ip + 1;
    }

    /// Sets the flags for "operand `d` is truthy".
    fn truthTest(g: *Gen, ip: u32, d: usize) Error!Test {
        const a = &g.a;
        switch (g.st.stack[d].kind) {
            .num => {
                const x = try g.inReg(try g.src(d), .x4);
                try a.zero(.x5);
                // NaN compares as equal, and is false as well.
                try a.ucomi(x, .{ .reg = .x5 });
            },
            .str => try a.cmpMemImm(false, operandMem(d).plus(meta_at), 0),
            else => {
                const saved = try g.saveRegs(d, g.liveFrom(ip));
                try a.lea(.rdi, operandMem(d));
                try g.callHelper(@intFromPtr(&isTruthy));
                try g.restoreRegs(saved);
                try a.testReg(false, .rax);
            },
        }
        return .{ .cond = .ne };
    }

    fn compare(g: *Gen, code: types.OpCode, l: Src, r: Src) Error!Test {
        const swap = code == .lt or code == .le;
        const x = try g.inReg(if (swap) r else l, .x4);
        try g.a.ucomi(x, if (swap) l else r);
        return switch (code) {
            .lt, .gt => .{ .cond = .a },
            .le, .ge => .{ .cond = .ae },
            .eq => .{ .cond = .e, .parity = .and_ordered },
            else => .{ .cond = .ne, .parity = .or_unordered },
        };
    }

    // ---- Ops ----

    /// Generates the op at `ip` and returns the next one to do.
    fn opCode(g: *Gen, ip: u32) Error!u32 {
        const a = &g.a;
        const o = g.f.op(ip);
        const ctx = g.root.ctxs.items[g.b.ctx];
        const u: u64 = @bitCast(o.arg);
        const slot = ctx.base + @as(usize, @as(u16, @truncate(u)));
        const sp = g.st.sp;
        switch (o.code) {
            .nop, .jmp, .push_num, .pop => {
                try g.apply(ip);
                if (o.code == .push_num) g.setLoc(sp, .home);
            },
            .push_str => {
                const text = g.prog.getString(o.arg);
                try a.storeImm(operandMem(sp), 0);
                try a.movImm(.rax, @intFromPtr(text.ptr));
                try a.storeInt(operandMem(sp).plus(ptr_at), .rax);
                try a.movImm(.rax, @as(u64, 1) << 32 | text.len);
                try a.storeInt(operandMem(sp).plus(meta_at), .rax);
                try g.apply(ip);
                g.setLoc(sp, .home);
            },
            .dup => {
                const v = g.st.stack[sp - 1];
                g.setLoc(sp, .home);
                if (v.kind != .num) {
                    try g.copyValue(operandMem(sp), operandMem(sp - 1));
                } else if (!v.known) switch (g.locs[sp - 1]) {
                    .local => |s| g.setLoc(sp, .{ .local = s }),
                    else => {
                        const r = homeReg(sp);
                        try g.move(r, try g.src(sp - 1));
                        try g.finish(sp, r);
                    },
                };
                try g.apply(ip);
            },
            .load_local => {
                const v = g.st.slots[slot];
                if (v.kind == .any and o.hint == .num) try g.guardNum(ip, localMem(slot));
                try g.apply(ip);
                const got = g.st.stack[sp];
                g.setLoc(sp, .{ .local = @intCast(slot) });
                if (got.kind != .num) try g.copyValue(operandMem(sp), localMem(slot));
            },
            .store_local => {
                try g.storeSlot(slot, sp - 1);
                try g.apply(ip);
            },
            .load_state => try g.loadMem(ip, stateMem(@intCast(o.arg)), sp, g.f.states[@intCast(o.arg)].kind, o.hint),
            .store_state => {
                try g.storeState(stateMem(@intCast(o.arg)), sp - 1, g.f.states[@intCast(o.arg)].kind);
                try g.apply(ip);
            },
            .load_host => {
                const idx: usize = @intCast(o.arg);
                if (g.f.hostKind(idx) == .num) {
                    const r = homeReg(sp);
                    const slow = try a.newLabel();
                    const done = try a.newLabel();
                    try a.cmpMemImm(true, threadMem("host_num_count"), @intCast(idx));
                    try a.jcc(.be, slow);
                    try a.loadInt(.rax, threadMem("host_nums"));
                    try a.load(r, .of(.rax, idx * 8));
                    a.bind(done);
                    try g.cold.append(g.gpa, .{ .host = .{ .label = slow, .done = done, .bail = try g.bail(ip), .idx = @intCast(idx), .dst = r } });
                    try g.finish(sp, r);
                } else {
                    const saved = try g.saveRegs(sp, g.liveFrom(ip));
                    try a.mov(.rdi, .rbx);
                    try a.movImm(.rsi, idx);
                    try a.lea(.rdx, operandMem(sp));
                    try g.callHelper(@intFromPtr(&hostInto));
                    try g.checkStatus();
                    try g.restoreRegs(saved);
                    g.setLoc(sp, .home);
                }
                try g.apply(ip);
            },
            .check_bounds => {
                const v = g.st.stack[sp - 1];
                if (!v.known) {
                    const stop = try g.bail(ip);
                    if (v.kind != .num) try g.guardNum(ip, operandMem(sp - 1));
                    const x = try g.inReg(try g.src(sp - 1), .x4);
                    const n = intReg(sp - 1);
                    try a.toInt(false, n, .{ .reg = x });
                    try a.toDouble(false, .x5, n);
                    // NaN converts to a negative number: the range check gets it.
                    try a.ucomi(.x5, .{ .reg = x });
                    try a.jcc(.ne, stop);
                    try a.aluImm(false, .cmp, n, @intCast(@min(o.arg, std.math.maxInt(i32))));
                    try a.jcc(.ae, stop);
                    if (v.kind != .num) g.setLoc(sp - 1, .mem);
                    if (sp - 1 < operand_regs) g.has_int[sp - 1] = true;
                }
                try g.apply(ip);
            },
            .load_local_elem => switch (try g.f.elemOf(g.root, ctx, o, g.st.stack[sp - 1])) {
                .never => return error.Unsupported,
                .slot => |s| {
                    const v = g.st.slots[s];
                    if (v.kind == .any and o.hint == .num) try g.guardNum(ip, localMem(s));
                    try g.apply(ip);
                    g.setLoc(sp - 1, .{ .local = s });
                    if (g.st.stack[sp - 1].kind != .num) try g.copyValue(operandMem(sp - 1), localMem(s));
                },
                .own => {
                    var kind = Val{};
                    for (g.st.slots[slot..][0..o.extent]) |v| kind = kind.join(v);
                    const at = try g.elemMem(ip, sp - 1, .r12, slot, o.extent);
                    try g.loadMem(ip, at, sp - 1, kind.kind, o.hint);
                },
                .outer => {
                    const at = try g.outerMem(ip, sp - 1, slot);
                    try g.loadMem(ip, at, sp - 1, .any, o.hint);
                },
            },
            .store_local_elem => {
                switch (try g.f.elemOf(g.root, ctx, o, g.st.stack[sp - 2])) {
                    .never => return error.Unsupported,
                    .slot => |s| try g.storeSlot(s, sp - 1),
                    .own => {
                        var tagged = true;
                        for (g.st.slots[slot..][0..o.extent]) |v| tagged = tagged and v.kind == .num and !v.undef;
                        try g.storeMem(try g.elemMem(ip, sp - 2, .r12, slot, o.extent), sp - 1, tagged);
                    },
                    .outer => try g.storeMem(try g.outerMem(ip, sp - 2, slot), sp - 1, false),
                }
                try g.apply(ip);
            },
            .load_state_elem => {
                var kind = Val{};
                for (g.f.states[@intCast(o.arg)..][0..o.extent]) |v| kind = kind.join(v);
                const at = try g.elemMem(ip, sp - 1, .r15, @intCast(o.arg), o.extent);
                try g.loadMem(ip, at, sp - 1, kind.kind, o.hint);
            },
            .store_state_elem => {
                var kind = Val{};
                for (g.f.states[@intCast(o.arg)..][0..o.extent]) |v| kind = kind.join(v);
                try g.storeState(try g.elemMem(ip, sp - 2, .r15, @intCast(o.arg), o.extent), sp - 1, kind.kind);
                try g.apply(ip);
            },
            .add => {
                if (g.st.stack[sp - 1].kind == .num and g.st.stack[sp - 2].kind == .num) return g.arith(ip, o.code);
                try g.toFull(sp - 2);
                try g.toFull(sp - 1);
                const saved = try g.saveRegs(sp - 2, g.liveFrom(ip));
                try g.addHelper(operandMem(sp - 2), operandMem(sp - 1));
                try g.restoreRegs(saved);
                try g.apply(ip);
                g.setLoc(sp - 2, .home);
            },
            .sub, .mul, .div => return g.arith(ip, o.code),
            .mod => try g.rem(ip),
            .bit_and, .bit_or, .bit_xor, .shl, .shr => {
                const l = try g.src(sp - 2);
                const r = try g.src(sp - 1);
                try g.apply(ip);
                g.setLoc(sp - 2, .home);
                if (g.st.stack[sp - 2].known) return ip + 1;
                try a.toInt(true, .rax, l);
                try a.toInt(true, .rcx, r);
                switch (o.code) {
                    .bit_and => try a.alu(.@"and", .rax, .rcx),
                    .bit_or => try a.alu(.@"or", .rax, .rcx),
                    .bit_xor => try a.alu(.xor, .rax, .rcx),
                    else => try a.shiftCl(o.code == .shl, .rax),
                }
                const x = g.destFor(ip, sp - 2, null);
                try a.toDouble(true, x, .rax);
                try g.finish(sp - 2, x);
            },
            .bit_not => {
                const v = try g.src(sp - 1);
                try g.apply(ip);
                g.setLoc(sp - 1, .home);
                if (g.st.stack[sp - 1].known) return ip + 1;
                try a.toInt(true, .rax, v);
                try a.not(.rax);
                const x = homeReg(sp - 1);
                try a.toDouble(true, x, .rax);
                try g.finish(sp - 1, x);
            },
            .neg => {
                const v = try g.src(sp - 1);
                try g.apply(ip);
                if (g.st.stack[sp - 1].known) return ip + 1;
                const x = g.destFor(ip, sp - 1, null);
                try g.move(x, v);
                try a.bits(.xor, x, .{ .mem = try a.mask(sign_bit) });
                try g.finish(sp - 1, x);
            },
            .lt, .le, .gt, .ge, .eq, .ne => {
                const lv = g.st.stack[sp - 2];
                const rv = g.st.stack[sp - 1];
                const by_num = (o.code != .eq and o.code != .ne) or (lv.kind == .num and rv.kind == .num);
                const settled = lv.known and rv.known or (lv.kind == .num and rv.kind == .str) or (lv.kind == .str and rv.kind == .num);
                if (settled) {
                    try g.apply(ip);
                    g.setLoc(sp - 2, .home);
                    if (g.st.stack[sp - 2].known) return ip + 1;
                    return error.Unsupported;
                }
                if (by_num) {
                    const l = try g.src(sp - 2);
                    const r = try g.src(sp - 1);
                    try g.apply(ip);
                    return g.testResult(ip, sp - 2, try g.compare(o.code, l, r));
                }
                try g.toFull(sp - 2);
                try g.toFull(sp - 1);
                const saved = try g.saveRegs(sp - 2, g.liveFrom(ip));
                try a.lea(.rdi, operandMem(sp - 2));
                try a.lea(.rsi, operandMem(sp - 1));
                try g.callHelper(@intFromPtr(&isEqual));
                try g.restoreRegs(saved);
                try a.testReg(false, .rax);
                try g.apply(ip);
                return g.testResult(ip, sp - 2, .{ .cond = if (o.code == .eq) .ne else .e });
            },
            .lnot => {
                if (g.st.stack[sp - 1].known) {
                    try g.apply(ip);
                    return ip + 1;
                }
                const t = try g.truthTest(ip, sp - 1);
                try g.apply(ip);
                return g.testResult(ip, sp - 1, t.invert());
            },
            .jmp_if_zero, .jmp_if_nonzero => {
                const on_jump = o.code == .jmp_if_nonzero;
                const kept = ip > g.b.start and g.f.op(ip - 1).code == .dup;
                if (g.st.stack[sp - 1].known) {
                    try g.apply(ip);
                    try g.leaveBy(if (g.b.feasible[0]) 0 else 1, null);
                    return g.b.end;
                }
                const t = try g.truthTest(ip, sp - 1);
                try g.apply(ip);
                try g.branch(if (on_jump) t else t.invert(), kept, on_jump);
                return g.b.end;
            },
            .table_jmp => {
                try g.tableJump(ip);
                return g.b.end;
            },
            .loop_step => {
                const limit = ctx.base + @as(usize, @as(u16, @truncate(u >> 16)));
                try g.release(slot, sp);
                const from = try g.slotSrc(slot);
                const one = Src{ .mem = try a.scalar(@bitCast(@as(f64, 1))) };
                const x = g.info.reg_of[slot] orelse .x5;
                try g.move(x, from);
                try a.sse(.add, x, one);
                if (g.info.reg_of[slot] == null) try a.store(localMem(slot), x);
                try g.apply(ip);
                // The slot may be its own limit.
                const max = try g.inReg(try g.slotSrc(limit), .x4);
                try a.ucomi(max, .{ .reg = x });
                try g.branch(.{ .cond = .a }, false, false);
                return g.b.end;
            },
            .add_local, .inc_local => {
                const from = ctx.base + @as(usize, @as(u16, @truncate(u >> 16)));
                const adds_num = o.code == .inc_local or g.st.slots[from].kind == .num;
                if (g.st.slots[slot].kind == .num and adds_num) {
                    const rhs = if (o.code == .inc_local) Src{ .mem = try a.scalar(@bitCast(@as(f64, 1))) } else try g.slotSrc(from);
                    try g.updateSlot(ip, slot, .add, rhs);
                    return ip + 1;
                }
                // Mixed slots live in memory; give both a type to read.
                try g.release(slot, sp);
                try g.fillSlot(slot);
                var rhs = operandMem(sp);
                if (o.code == .inc_local) {
                    try g.storeConst(rhs, 1);
                    try g.storeTag(rhs);
                } else if (g.st.slots[from].kind == .num) {
                    const v = g.st.slots[from];
                    if (v.known) try g.storeConst(rhs, v.num) else try a.store(rhs, try g.inReg(try g.slotSrc(from), .x4));
                    try g.storeTag(rhs);
                } else rhs = localMem(from);
                const saved = try g.saveRegs(sp, g.liveFrom(ip));
                try g.addHelper(localMem(slot), rhs);
                try g.restoreRegs(saved);
                try g.apply(ip);
            },
            .dec_local => try g.updateSlot(ip, slot, .sub, .{ .mem = try a.scalar(@bitCast(@as(f64, 1))) }),
            .call_builtin => try g.builtinCall(ip),
            .call => {
                if (g.b.term == .call) try g.callRoot(ip) else {
                    try g.apply(ip);
                    try g.leaveBy(0, null);
                }
                return g.b.end;
            },
            .ret => {
                if (g.b.term == .leave) {
                    try g.apply(ip);
                    try g.leaveBy(0, null);
                } else if (g.root.called) {
                    const want = g.root.func.result;
                    if (want.kind == .num) try g.move(.x0, try g.src(sp - 1)) else try g.toFull(sp - 1);
                    try a.alu32(.xor, .rax, .rax);
                    try a.ret();
                } else try g.leaveRun();
                return g.b.end;
            },
            .halt => {
                try g.leaveRun();
                return g.b.end;
            },
            else => return error.Unsupported,
        }
        return ip + 1;
    }

    const sign_bit: u64 = 1 << 63;

    fn intReg(d: usize) Gpr {
        return if (d < operand_regs) @fromBackingInt(@intCast(8 + d)) else .rax;
    }

    fn guardNum(g: *Gen, ip: u32, v: Mem) Error!void {
        const l = try g.bail(ip);
        try g.a.cmpMemImm(true, v.plus(meta_at), 0);
        try g.a.jcc(.ne, l);
    }

    /// Loads operand `d` from a Value in memory whose type is `kind`.
    fn loadMem(g: *Gen, ip: u32, from: Mem, d: usize, kind: flow.Kind, hint: types.Hint) Error!void {
        const as_num = kind == .num or (kind == .any and hint == .num);
        if (as_num) {
            if (kind != .num) try g.guardNum(ip, from);
            const x = g.destFor(ip, d, null);
            try g.a.load(x, from);
            try g.apply(ip);
            if (g.st.stack[d].kind != .num) return error.Unsupported;
            try g.finish(d, x);
        } else {
            try g.copyValue(operandMem(d), from);
            try g.apply(ip);
            if (g.st.stack[d].kind == .num) return error.Unsupported;
            g.setLoc(d, .home);
        }
    }

    /// Stores operand `d`. `tagged`: the target already says it is a number.
    fn storeMem(g: *Gen, dst: Mem, d: usize, tagged: bool) Error!void {
        const v = g.st.stack[d];
        if (v.kind != .num) return g.copyValue(dst, operandMem(d));
        try g.a.store(dst, try g.inReg(try g.src(d), .x4));
        if (!tagged) try g.storeTag(dst);
    }

    fn storeState(g: *Gen, dst: Mem, d: usize, kind: flow.Kind) Error!void {
        const a = &g.a;
        try g.storeMem(dst, d, kind == .num);
        const v = g.st.stack[d];
        if (v.kind == .num) return;
        const skip = try a.newLabel();
        if (v.kind == .any) {
            try a.cmpMemImm(true, operandMem(d).plus(meta_at), 0);
            try a.jcc(.e, skip);
        }
        try a.storeByte(threadMem("state_strings_dirty"), 1);
        a.bind(skip);
    }

    /// Address of the element operand `d` selects from an array at `base`.
    fn elemMem(g: *Gen, ip: u32, d: usize, base: Gpr, first: usize, extent: u32) Error!Mem {
        const a = &g.a;
        const v = g.st.stack[d];
        var n = intReg(d);
        if (v.known or d >= operand_regs or !g.has_int[d]) {
            const stop = try g.bail(ip);
            if (v.kind != .num) try g.guardNum(ip, operandMem(d));
            n = .rax;
            try a.toInt(false, n, try g.src(d));
            try a.aluImm(false, .cmp, n, @intCast(@min(extent, std.math.maxInt(i32))));
            try a.jcc(.ae, stop);
        }
        try a.lea(.rcx, .{ .at = .{ .base = n, .index = n, .scale = 1 } });
        return .{ .at = .{ .base = base, .index = .rcx, .scale = 3, .disp = @intCast(first * value_size) } };
    }

    /// Address of a slot reached through a struct reference from a caller.
    fn outerMem(g: *Gen, ip: u32, d: usize, slot: usize) Error!Mem {
        const a = &g.a;
        const stop = try g.bail(ip);
        if (g.st.stack[d].kind != .num) try g.guardNum(ip, operandMem(d));
        try a.toInt(true, .rcx, try g.src(d));
        try a.lea(.rax, .of(.rcx, max_locals));
        try a.aluImm(true, .cmp, .rax, 2 * max_locals);
        try a.jcc(.ae, stop);
        try a.lea(.rcx, .{ .at = .{ .base = .rcx, .index = .rcx, .scale = 1 } });
        try a.lea(.rcx, .{ .at = .{ .base = .r12, .index = .rcx, .scale = 3, .disp = @intCast(slot * value_size) } });
        try a.lea(.rdi, threadMem("locals"));
        try a.alu(.sub, .rcx, .rdi);
        try a.aluImm(true, .cmp, .rcx, max_locals * value_size);
        try a.jcc(.ae, stop);
        return .{ .at = .{ .base = .rdi, .index = .rcx } };
    }

    fn arith(g: *Gen, ip: u32, code: types.OpCode) Error!u32 {
        const a = &g.a;
        const d = g.st.sp - 2;
        const lv = g.st.stack[d];
        const rv = g.st.stack[d + 1];
        var l = try g.src(d);
        var r = try g.src(d + 1);
        try g.apply(ip);
        if (g.st.stack[d].known) {
            g.setLoc(d, .home);
            return ip + 1;
        }
        if (rv.known and lv.kind == .num) {
            const same = switch (code) {
                .mul, .div => rv.num == 1,
                .sub => rv.num == 0 and !std.math.signbit(rv.num),
                else => false,
            };
            if (same) return ip + 1;
        }
        var op: x64.Sse = switch (code) {
            .add => .add,
            .sub => .sub,
            .mul => .mul,
            else => .div,
        };
        if (op == .div and rv.known and exactInverse(rv.num)) {
            op = .mul;
            r = .{ .mem = try a.scalar(@bitCast(1 / rv.num)) };
        }
        var x = g.destFor(ip, d, null);
        if (r == .reg and r.reg == x) {
            if (op == .add or op == .mul) std.mem.swap(Src, &l, &r) else x = homeReg(d);
        }
        // Constant on the left: start from the other side instead.
        if ((op == .add or op == .mul) and lv.known and r == .reg and l != .reg) std.mem.swap(Src, &l, &r);
        if (r == .reg and r.reg == x and !(l == .reg and l.reg == x)) x = .x4;
        try g.move(x, l);
        try a.sse(op, x, r);
        if (x == .x4 and d < operand_regs) {
            x = homeReg(d);
            try a.movReg(x, .x4);
        }
        try g.finish(d, x);
        return ip + 1;
    }

    /// x / k == x * (1 / k) for every x: k is a power of two with a normal
    /// inverse.
    fn exactInverse(k: f64) bool {
        const bits: u64 = @bitCast(k);
        const exp = bits >> 52 & 0x7ff;
        return bits & ((1 << 52) - 1) == 0 and exp > 1 and exp < 0x7fd;
    }

    fn rem(g: *Gen, ip: u32) Error!void {
        const a = &g.a;
        const d = g.st.sp - 2;
        const rv = g.st.stack[d + 1];
        const l = try g.src(d);
        const r = try g.src(d + 1);
        try g.apply(ip);
        g.setLoc(d, .home);
        if (g.st.stack[d].known) return;
        const dst = homeReg(d);
        const slow = try a.newLabel();
        const done = try a.newLabel();
        try g.cold.append(g.gpa, .{ .rem = .{ .label = slow, .done = done, .l = l, .r = r, .dst = dst } });

        // Positive whole numbers. Zero is left out for the sign of -0.
        const x = try g.inReg(l, .x4);
        try a.toInt(false, .rax, .{ .reg = x });
        try a.toDouble(false, .x5, .rax);
        try a.ucomi(.x5, .{ .reg = x });
        try a.jcc(.ne, slow);
        try a.testReg(false, .rax);
        try a.jcc(.le, slow);
        const whole: ?u32 = if (rv.known and rv.num >= 1 and rv.num < 2147483648.0 and rv.num == @trunc(rv.num)) @intFromFloat(rv.num) else null;
        const result: Gpr = if (whole != null and std.math.isPowerOfTwo(whole.?)) .rax else .rdx;
        if (whole) |k| {
            if (result == .rax) {
                try a.aluImm(false, .@"and", .rax, @intCast(k - 1));
            } else try a.movImm(.rcx, k);
        } else {
            const y = try g.inReg(r, .x5);
            try a.toInt(false, .rcx, .{ .reg = y });
            try a.toDouble(false, .x4, .rcx);
            try a.ucomi(.x4, .{ .reg = y });
            try a.jcc(.ne, slow);
            try a.testReg(false, .rcx);
            try a.jcc(.le, slow);
        }
        if (result == .rdx) {
            try a.alu32(.xor, .rdx, .rdx);
            try a.div32(.rcx);
        }
        try a.toDouble(false, dst, result);
        a.bind(done);
        try g.finish(d, dst);
    }

    /// Gives a local in memory a complete Value.
    fn fillSlot(g: *Gen, s: usize) Error!void {
        const v = g.st.slots[s];
        if (g.root.resident.isSet(s) or v.kind != .num) return;
        if (v.known) try g.storeConst(localMem(s), v.num);
        try g.storeTag(localMem(s));
    }

    /// l += r by the interpreter's rules for strings.
    fn addHelper(g: *Gen, l: Mem, r: Mem) Error!void {
        const a = &g.a;
        try a.mov(.rdi, .rbx);
        try a.lea(.rsi, l);
        try a.lea(.rdx, r);
        try g.callHelper(@intFromPtr(&addInto));
        try g.checkStatus();
    }

    fn builtinCall(g: *Gen, ip: u32) Error!void {
        const a = &g.a;
        const o = g.f.op(ip);
        const u: u64 = @bitCast(o.arg);
        const id: types.Builtin = @fromBackingInt(@intCast(@as(u8, @truncate(u))));
        const arity: usize = @as(u8, @truncate(u >> 8));
        const d = g.st.sp - arity;
        if (vm.mathArity(id) != 0 and vm.mathArity(id) == arity) return g.mathCall(ip, id, arity, d);

        const saved = try g.saveRegs(d, g.liveFrom(ip));
        for (d..g.st.sp) |i| try g.toFull(i);
        try a.mov(.rdi, .rbx);
        try a.movImm(.rsi, u);
        try a.lea(.rdx, operandMem(d));
        try g.callHelper(@intFromPtr(&builtinInto));
        try g.checkStatus();
        try g.restoreRegs(saved);
        try g.apply(ip);
        g.setLoc(d, .mem);
    }

    fn mathCall(g: *Gen, ip: u32, id: types.Builtin, arity: usize, d: usize) Error!void {
        const a = &g.a;
        var args: [3]Src = undefined;
        var vals: [3]Val = @splat(.{});
        for (0..arity) |i| {
            args[i] = try g.src(d + i);
            vals[i] = g.st.stack[d + i];
        }
        const live = g.liveFrom(ip);
        try g.apply(ip);
        g.setLoc(d, .home);
        if (g.st.stack[d].known) return;
        if (try g.mathInline(id, args, vals)) |r| {
            const x = g.destFor(ip, d, null);
            try a.movReg(x, r);
            return g.finish(d, x);
        }
        const saved = try g.saveRegs(d, live);
        // Operands sit at or above their argument register, so this order
        // never overwrites one that is still needed.
        for (args[0..arity], 0..) |arg, i| try g.move(@fromBackingInt(@intCast(i)), arg);
        try g.callHelper(mathAddress(id));
        const x = homeReg(d);
        try a.movReg(x, .x0);
        try g.restoreRegs(saved);
        try g.finish(d, x);
    }

    fn mathAddress(id: types.Builtin) usize {
        switch (id) {
            inline else => |math_id| return if (comptime vm.mathArity(math_id) == 0) unreachable else @intFromPtr(&vm.mathFn(math_id)),
        }
    }

    /// Computes simple functions in xmm4 without a call.
    fn mathInline(g: *Gen, id: types.Builtin, args: [3]Src, vals: [3]Val) Error!?Xmm {
        const a = &g.a;
        const x = args[0];
        switch (id) {
            .sqrt => {
                try a.zero(.x4);
                try a.sse(.sqrt, .x4, x);
            },
            .abs => {
                try g.move(.x4, x);
                try a.bits(.@"and", .x4, .{ .mem = try a.mask(~sign_bit) });
            },
            .floor, .ceil => {
                try a.zero(.x4);
                try a.round(.x4, x, if (id == .floor) .floor else .ceil);
            },
            .round => {
                // Halves go away from zero: add the largest number below 0.5
                // with the sign of x, then truncate.
                try g.move(.x5, x);
                try g.move(.x4, x);
                try a.bits(.@"and", .x4, .{ .mem = try a.mask(sign_bit) });
                try a.bits(.@"or", .x4, .{ .mem = try a.mask(@bitCast(@as(f64, 0.49999999999999994))) });
                try a.sse(.add, .x4, .{ .reg = .x5 });
                try a.round(.x4, .{ .reg = .x4 }, .trunc);
            },
            .min, .max => try g.pick(if (id == .min) .min else .max, args[0], args[1], vals[0], vals[1]),
            .clamp => {
                if (!vals[1].known or std.math.isNan(vals[1].num)) return null;
                try g.pick(.min, args[0], args[2], vals[0], vals[2]);
                try a.sse(.max, .x4, args[1]);
            },
            .lerp => {
                if (!g.cpu.fma) return null;
                try g.move(.x4, args[1]);
                try a.sse(.sub, .x4, args[0]);
                try g.move(.x5, args[2]);
                try a.fma(.x4, .x5, args[0]);
            },
            else => return null,
        }
        return .x4;
    }

    /// xmm4 = @min(l, r) or @max(l, r), which ignore a NaN on either side while
    /// minsd returns its source operand.
    fn pick(g: *Gen, op: x64.Sse, l: Src, r: Src, lv: Val, rv: Val) Error!void {
        const a = &g.a;
        if (lv.known and !std.math.isNan(lv.num)) {
            try g.move(.x4, r);
            return a.sse(op, .x4, l);
        }
        if (rv.known and !std.math.isNan(rv.num) and rv.num != 0) {
            try g.move(.x4, l);
            return a.sse(op, .x4, r);
        }
        const x = try g.inReg(l, .x5);
        try g.move(.x4, r);
        try a.sse(op, .x4, .{ .reg = x });
        const ordered = try a.newLabel();
        try a.ucomi(x, .{ .reg = x });
        try a.jcc(.np, ordered);
        try g.move(.x4, r);
        a.bind(ordered);
    }

    fn tableJump(g: *Gen, ip: u32) Error!void {
        const a = &g.a;
        const d = g.st.sp - 1;
        const u: u64 = @bitCast(g.f.op(ip).arg);
        const min: i32 = @bitCast(@as(u32, @truncate(u)));
        const count: u32 = @truncate(u >> 32);
        const v = g.st.stack[d];
        const from = try g.src(d);
        try g.apply(ip);
        const labels = try g.gpa.alloc(Label, count + 1);
        for (g.b.edges, labels) |e, *l| l.* = try g.edgeLabel(e, null);
        const default = labels[count];
        if (v.kind != .num) {
            try a.cmpMemImm(true, operandMem(d).plus(meta_at), 0);
            try a.jcc(.ne, default);
        }
        const x = try g.inReg(from, .x4);
        try a.toInt(true, .rax, .{ .reg = x });
        try a.toDouble(true, .x5, .rax);
        try a.ucomi(.x5, .{ .reg = x });
        try a.jcc(.ne, default);
        try a.jcc(.p, default);
        try a.movImm(.rcx, @bitCast(@as(i64, min)));
        try a.alu(.sub, .rax, .rcx);
        try a.aluImm(true, .cmp, .rax, @intCast(count));
        try a.jcc(.ae, default);
        try a.lea(.rcx, try a.table(labels[0..count]));
        try a.loadOffset32(.rax, .{ .at = .{ .base = .rcx, .index = .rax, .scale = 2 } });
        try a.alu(.add, .rax, .rcx);
        try a.jmpReg(.rax);
    }

    fn callRoot(g: *Gen, ip: u32) Error!void {
        const a = &g.a;
        const callee = g.calleeOf(g.b.*);
        const root = callee.root orelse return error.Unsupported;
        const info = g.infos.get(root).?;
        const d = g.st.sp - callee.params;
        const shift = g.root.ctxs.items[g.b.ctx].base + vm.callShift(g.f.op(ip));
        if (g.check_calls) {
            // Return addresses are all that native frames push.
            const l = try g.bail(ip);
            try a.lea(.rax, .{ .at = .{ .base = .rsp, .disp = -8 * @as(i32, @intCast(info.calls + g.root.ctxs.items[g.b.ctx].depth + 1)) } });
            try a.aluMem(.cmp, .rax, regsMem("rsp_limit", 0));
            try a.jcc(.b, l);
        }
        if (g.check_locals) try g.checkRoom(ip, .r12, shift + info.locals, threadMem("locals").plus(max_locals * value_size));
        if (g.check_operands) try g.checkRoom(ip, .r13, d + root.max_depth, threadMem("stack").plus(vm.max_stack * value_size));

        // Everything the callee may clobber goes to memory, where the
        // interpreter would look for it too.
        for (0..d) |i| try g.toMem(i);
        const saved = try g.saveRegs(d, g.b.live_out);
        const in = root.blocks.items[info.entry].in orelse return error.Unsupported;
        for (0..callee.params) |i| try g.deliver(d + i, in.stack[i], if (i < operand_regs) @fromBackingInt(@intCast(i)) else null);

        try g.apply(ip);
        const result = g.st.stack[d];
        g.st.sp -= 1;
        const site = try g.addSite(ip, call_site, g.b.live_out, &.{.{ .ret_ip = ip + 1, .base = g.root.ctxs.items[g.b.ctx].base }});
        g.st.sp += 1;

        const locals: i32 = @intCast(shift * value_size);
        const operands: i32 = @intCast(d * value_size);
        if (locals != 0) try a.aluImm(true, .add, .r12, locals);
        if (operands != 0) try a.aluImm(true, .add, .r13, operands);
        try a.call(info.labels[info.entry]);
        if (operands != 0) try a.aluImm(true, .sub, .r13, operands);
        if (locals != 0) try a.aluImm(true, .sub, .r12, locals);
        try a.testReg(false, .rax);
        try a.jcc(.ne, site);
        const x = homeReg(d);
        if (result.kind == .num) try a.movReg(x, .x0);
        try g.restoreRegs(saved);
        if (result.kind == .num) try g.finish(d, x) else g.setLoc(d, .home);
        try g.leaveBy(0, null);
    }

    fn checkRoom(g: *Gen, ip: u32, base: Gpr, slots: usize, end: Mem) Error!void {
        const l = try g.bail(ip);
        try g.a.lea(.rax, .of(base, slots * value_size));
        try g.a.lea(.rcx, end);
        try g.a.alu(.cmp, .rax, .rcx);
        try g.a.jcc(.a, l);
    }

    /// Writes the program's result and returns to the host.
    fn leaveRun(g: *Gen) Error!void {
        const a = &g.a;
        try a.loadInt(.rcx, threadMem("out"));
        const out = Mem.of(.rcx, 0);
        const v = if (g.st.sp == 0) Val.constant(0) else g.st.stack[g.st.sp - 1];
        if (v.kind == .num) {
            if (v.known) try g.storeConst(out, v.num) else try a.store(out, try g.inReg(try g.src(g.st.sp - 1), .x4));
            try a.storeImm(out.plus(ptr_at), 0);
            try g.storeTag(out);
        } else {
            try g.copyValue(out, operandMem(g.st.sp - 1));
            if (v.kind == .any) {
                const text = try a.newLabel();
                try a.cmpMemImm(true, operandMem(g.st.sp - 1).plus(meta_at), 0);
                try a.jcc(.ne, text);
                try a.storeImm(out.plus(ptr_at), 0);
                a.bind(text);
            }
        }
        try a.alu32(.xor, .rax, .rax);
        try a.ret();
    }
};
