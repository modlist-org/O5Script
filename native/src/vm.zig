const std = @import("std");
const builtin = @import("builtin");
const math = std.math;
const types = @import("types.zig");
const jit = @import("jit.zig");

pub const Value = types.Value;
pub const ValueType = types.ValueType;
pub const Op = types.Op;
pub const OpCode = types.OpCode;
pub const Builtin = types.Builtin;
pub const TagDef = types.TagDef;
pub const FuncDef = types.FuncDef;
pub const O5Result = types.O5Result;

pub const max_stack: usize = 256;
pub const max_locals: usize = 512;
pub const max_calls: usize = 64;
pub const max_steps: usize = 1_000_000;
const scratch_size: usize = 65536;

pub const CallFrame = extern struct { ret_ip: u32, prev_fp: u32 };

/// Everything a run touches, one per thread, so a run costs one TLS lookup.
/// vm.run is never re-entered on one thread (no host callbacks).
pub const Thread = struct {
    // First, for short displacements in JIT code.
    jit: jit.Regs = .{},
    // Where the run leaves its value.
    out: *Value = undefined,
    prog: *Prog = undefined,
    host_nums: [*]const f64 = undefined,
    host_num_count: usize = 0,
    host_values: [*]const types.O5HostValue = undefined,
    host_value_count: usize = 0,
    // Bytes really used, and bytes the 64 KB budget counts: appending to the
    // newest string in place saves the former only.
    scratch_pos: usize = 0,
    scratch_used: usize = 0,
    state_strings_dirty: bool = false,
    csp: usize = 0,
    max_fp: usize = 0,
    elem_high: usize = 0,
    // Locals past this index are zero.
    dirty_locals: usize = 0,

    locals: [max_locals]Value = @splat(.{}),
    stack: [max_stack]Value = @splat(.{}),
    calls: [max_calls]CallFrame = @splat(.{ .ret_ip = 0, .prev_fp = 0 }),

    // dbg_out: append buffer drained by the host. dbg_in: slot fed by the host,
    // consumed on read.
    dbg_out_len: usize = 0,
    dbg_in_len: usize = 0,
    // Xored with the default seed, which keeps this struct all-zero (.tbss).
    rng_state: u64 = 0,
    dbg_out: [types.max_str_len]u8 = @splat(0),
    dbg_in: [types.max_str_len]u8 = @splat(0),
    // Holds a string result that may point into host memory after the run.
    result_text: [types.max_str_len]u8 = @splat(0),
    scratch: [scratch_size]u8 = @splat(0),
};
threadlocal var thread: Thread = .{};

/// `l + r` where at least one side is a string.
pub fn concat(t: *Thread, l: Value, r: Value) EvalError!Value {
    var l_buf: [64]u8 = undefined;
    var r_buf: [64]u8 = undefined;
    const a = if (l.val_type == .str) l.toSlice() else try numberText(&l_buf, l.num);
    const b = if (r.val_type == .str) r.toSlice() else try numberText(&r_buf, r.num);
    const len = a.len + b.len;
    if (t.scratch_used + len > scratch_size) return EvalError.OutOfMemory;
    if (len > types.max_str_len) return EvalError.StringTooLong;
    t.scratch_used += len;
    const end = t.scratch[t.scratch_pos..];
    // `a` is the newest string: extend it. Older slices keep their own length.
    const extends = a.len > 0 and @intFromPtr(a.ptr) + a.len == @intFromPtr(end.ptr) and @intFromPtr(a.ptr) >= @intFromPtr(&t.scratch);
    if (extends) {
        copyText(end, b);
        t.scratch_pos += b.len;
        return Value.fromStr(a.ptr[0..len]);
    }
    copyText(end, a);
    copyText(end[a.len..], b);
    t.scratch_pos += len;
    return Value.fromStr(end[0..len]);
}

/// Most pieces are a few bytes: two overlapping moves instead of a memcpy call.
inline fn copyText(dst: []u8, src: []const u8) void {
    const n = src.len;
    if (n > 16) return @memcpy(dst[0..n], src);
    inline for (.{ 8, 4, 2, 1 }) |w| {
        if (n >= w) {
            const last = src[n - w ..][0..w].*;
            dst[0..w].* = src[0..w].*;
            dst[n - w ..][0..w].* = last;
            return;
        }
    }
}

/// Rewrites common op sequences into superinstructions in place. Each fused
/// op does exactly what the original sequence did (including step counts and
/// stack checks) and skips the ops it absorbed, which stay valid jump targets.
pub fn fuse(prog: *Prog) void {
    const ops = prog.ops;
    var i: usize = 0;
    while (i + 1 < ops.len) : (i += 1) {
        const after = ops[i + 1].code;
        const k: ?f64 = switch (ops[i].code) {
            .push_num => @bitCast(ops[i].arg),
            .push_0 => 0.0,
            .push_1 => 1.0,
            else => null,
        };
        if (k) |constant| {
            const k_bits: i64 = @bitCast(constant);
            if (i + 2 < ops.len and ops[i + 2].code == .jmp_if_zero) {
                const fused: ?OpCode = switch (after) {
                    .lt => .lt_k_jz,
                    .le => .le_k_jz,
                    .gt => .gt_k_jz,
                    .ge => .ge_k_jz,
                    else => null,
                };
                if (fused) |code| {
                    ops[i].code = code;
                    ops[i].arg = k_bits;
                    continue;
                }
            }
            const fused: ?OpCode = switch (after) {
                .add => .add_k,
                .sub => .sub_k,
                .mul => .mul_k,
                .div => .div_k,
                else => null,
            };
            if (fused) |code| {
                ops[i].code = code;
                ops[i].arg = k_bits;
            }
            continue;
        }
        switch (ops[i].code) {
            .lt, .le, .gt, .ge => if (after == .jmp_if_zero) {
                ops[i].code = switch (ops[i].code) {
                    .lt => .lt_jz,
                    .le => .le_jz,
                    .gt => .gt_jz,
                    else => .ge_jz,
                };
            },
            .load_local => if (after == .load_local) {
                ops[i].code = .load_local2;
            },
            else => {},
        }
    }
}

pub fn localExtent(prog: *Prog) usize {
    if (prog.local_extent != 0) return prog.local_extent;
    var extent: usize = 1;
    for (prog.ops) |op| {
        const u: u64 = @bitCast(op.arg);
        const slot: usize = switch (op.code) {
            .load_local, .load_local2, .store_local, .inc_local, .dec_local => @intCast(u & 0xFFFF_FFFF),
            .loop_step, .add_local => @max(u & 0xFFFF, (u >> 16) & 0xFFFF),
            else => continue,
        };
        extent = @max(extent, slot + 1);
    }
    prog.local_extent = extent;
    return extent;
}

pub const EvalError = error{
    StackOverflow,
    StackUnderflow,
    CallStackOverflow,
    CallStackUnderflow,
    StepLimitExceeded,
    InvalidOpcode,
    OutOfMemory,
    OutOfBounds,
    StringTooLong,
    InvalidType,
    InputEmpty,
    AssertionFailed,
};

pub const Prog = struct {
    ops: []Op,
    string_pool: []u8,
    host_tags: [][]const u8,
    tags: []TagDef,
    funcs: []FuncDef,
    state_slots: []Value,
    state_inits: []Value,
    allocator: std.mem.Allocator,
    // Largest frame-relative local slot any op can touch, plus one; 0 = not
    // computed yet (see localExtent).
    local_extent: usize = 0,
    // Runs so far, up to the point where the JIT is tried.
    runs: u32 = 0,
    jit_code: ?*jit.Code = null,
    // Two banks of max_str_len bytes per state slot. Strings built during a run
    // live in the thread scratch, which the next run overwrites.
    state_strs: []u8 = &.{},
    state_bank: u1 = 0,
    host_types: []types.StaticType = &.{},
    main_host_use: u128 = 0,
    step_limit: usize = max_steps,

    pub fn deinit(self: *Prog) void {
        if (self.jit_code) |code| code.deinit();
        self.allocator.free(self.ops);
        self.allocator.free(self.string_pool);
        for (self.host_tags) |tag_name| {
            self.allocator.free(tag_name);
        }
        self.allocator.free(self.host_tags);
        self.allocator.free(self.host_types);
        for (self.tags) |tag_def| {
            self.allocator.free(tag_def.name);
        }
        self.allocator.free(self.tags);
        for (self.funcs) |func_def| {
            self.allocator.free(func_def.name);
        }
        self.allocator.free(self.funcs);
        self.allocator.free(self.state_slots);
        self.allocator.free(self.state_inits);
        self.allocator.free(self.state_strs);
        self.allocator.destroy(self);
    }

    pub fn resetState(self: *Prog) void {
        @memcpy(self.state_slots, self.state_inits);
    }

    /// Moves every string state that is not a literal into the idle bank.
    /// Two banks, because a slot may alias another slot's current storage.
    fn persistStrings(self: *Prog) void {
        const bank = self.state_bank ^ 1;
        const half = self.state_strs.len / 2;
        const pool = @intFromPtr(self.string_pool.ptr);
        for (self.state_slots, 0..) |*v, i| {
            const text = v.toSlice();
            if (text.len == 0) continue;
            const at = @intFromPtr(text.ptr);
            if (at >= pool and at < pool + self.string_pool.len) continue;
            const buf = self.state_strs[bank * half + i * types.max_str_len ..][0..types.max_str_len];
            @memcpy(buf[0..text.len], text);
            v.str_ptr = buf.ptr;
        }
        self.state_bank = bank;
    }

    pub fn getString(self: *const Prog, packed_arg: i64) []const u8 {
        const offset: usize = @intCast(@as(u32, @truncate(@as(u64, @bitCast(packed_arg)))));
        const len: usize = @intCast(@as(u32, @truncate(@as(u64, @bitCast(packed_arg)) >> 32)));
        if (offset + len <= self.string_pool.len) {
            return self.string_pool[offset .. offset + len];
        }
        return "";
    }
};

fn appendString(scratch: []u8, pos: *usize, text: []const u8) !void {
    if (pos.* + text.len > scratch.len) return EvalError.OutOfMemory;
    copyText(scratch[pos.*..], text);
    pos.* += text.len;
}

fn appendNumber(scratch: []u8, pos: *usize, num: f64) !void {
    var buf: [64]u8 = undefined;
    try appendString(scratch, pos, try numberText(&buf, num));
}

const digit_pairs = blk: {
    var t: [200]u8 = undefined;
    for (0..100) |i| {
        t[i * 2] = '0' + i / 10;
        t[i * 2 + 1] = '0' + i % 10;
    }
    break :blk t;
};

/// Writes `n` so it ends at `buf[end]`, zero-padded to `min` digits.
/// Returns where it starts.
fn digitsBefore(buf: []u8, end: usize, n: u64, min: usize) usize {
    var at = end;
    var v = n;
    while (v >= 100) {
        at -= 2;
        buf[at..][0..2].* = digit_pairs[@intCast(v % 100 * 2)..][0..2].*;
        v /= 100;
    }
    if (v >= 10) {
        at -= 2;
        buf[at..][0..2].* = digit_pairs[@intCast(v * 2)..][0..2].*;
    } else if (v > 0 or at == end) {
        at -= 1;
        buf[at] = '0' + @as(u8, @intCast(v));
    }
    while (end - at < min) {
        at -= 1;
        buf[at] = '0';
    }
    return at;
}

/// The shortest decimal that reads back as `num`, never in exponent form
/// unless it does not fit.
pub fn numberText(buf: *[64]u8, num: f64) EvalError![]const u8 {
    const mag = @abs(num);
    if (mag < 1e15) {
        const whole: u64 = @intFromFloat(mag);
        if (@as(f64, @floatFromInt(whole)) == mag) {
            var at = digitsBefore(buf, buf.len, whole, 1);
            if (num < 0) {
                at -= 1;
                buf[at] = '-';
            }
            return buf[at..];
        }
        // Up to 15 significant digits a decimal is identified by the double it
        // rounds to, so the first one that divides back exactly is the shortest.
        var scale: f64 = 10;
        for (1..7) |places| {
            const scaled = @round(mag * scale);
            if (scaled >= 1e15) break;
            if (scaled / scale == mag) {
                const n: u64 = @intFromFloat(scaled);
                const pow: u64 = @intFromFloat(scale);
                const dot = buf.len - places - 1;
                _ = digitsBefore(buf, buf.len, n % pow, places);
                buf[dot] = '.';
                var at = digitsBefore(buf, dot, n / pow, 1);
                if (num < 0) {
                    at -= 1;
                    buf[at] = '-';
                }
                return buf[at..];
            }
            scale *= 10;
        }
    }
    if (math.isNan(num)) return "NaN";
    if (math.isInf(num)) return if (num > 0) "Infinity" else "-Infinity";
    if (num == @trunc(num) and mag < 9007199254740992.0) {
        return std.fmt.bufPrint(buf, "{d}", .{@as(i64, @intFromFloat(num))}) catch return EvalError.OutOfMemory;
    }
    // Very large/small magnitudes overflow the plain decimal form.
    return std.fmt.bufPrint(buf, "{d}", .{num}) catch
        std.fmt.bufPrint(buf, "{e}", .{num}) catch return EvalError.OutOfMemory;
}

const rng_default_seed: u64 = 0x9E3779B97F4A7C15;

pub fn rngSeed(s: u64) void {
    seedRng(&thread, s);
}

pub fn rngPeek() u64 {
    return thread.rng_state;
}

fn seedRng(t: *Thread, s: u64) void {
    t.rng_state = if (s == 0) 0 else s ^ rng_default_seed;
}

fn rngNextU64(t: *Thread) u64 {
    var x = t.rng_state ^ rng_default_seed;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    t.rng_state = x ^ rng_default_seed;
    return x *% 0x2545F4914F6CDD1D;
}

fn rngUnit(t: *Thread) f64 {
    return @as(f64, @floatFromInt(rngNextU64(t) >> 11)) * (1.0 / 9007199254740992.0);
}

/// Dbg.out(v): append value + '\n' to the fixed out-buffer. Traps on overflow.
fn dbgOut(t: *Thread, v: Value) EvalError!void {
    var buf: [64]u8 = undefined;
    const text = if (v.val_type == .str) v.toSlice() else try numberText(&buf, v.num);
    appendString(&t.dbg_out, &t.dbg_out_len, text) catch return EvalError.StringTooLong;
    if (t.dbg_out_len >= t.dbg_out.len) return EvalError.StringTooLong;
    t.dbg_out[t.dbg_out_len] = '\n';
    t.dbg_out_len += 1;
}

/// Dbg.in(): consume the fed input slot. Traps InputEmpty when nothing was fed.
fn dbgInTake(t: *Thread) EvalError!Value {
    if (t.dbg_in_len == 0) return EvalError.InputEmpty;
    const v = Value.fromStr(t.dbg_in[0..t.dbg_in_len]);
    t.dbg_in_len = 0;
    return v;
}

/// Host drain: copy out-buffer out and clear it. Returns bytes copied.
pub fn dbgTake(out: []u8) usize {
    const t = &thread;
    const n = @min(t.dbg_out_len, out.len);
    @memcpy(out[0..n], t.dbg_out[0..n]);
    t.dbg_out_len = 0;
    return n;
}

/// Host feed: fill the input slot (truncated to 256B). Returns bytes stored.
pub fn dbgFeed(data: []const u8) usize {
    const t = &thread;
    const n = @min(data.len, t.dbg_in.len);
    @memcpy(t.dbg_in[0..n], data[0..n]);
    t.dbg_in_len = n;
    return n;
}

pub fn dbgOutLen() usize {
    return thread.dbg_out_len;
}

/// Bitwise-op coercion mirroring x86 cvttsd2si saturation
/// (NaN / out-of-range -> INT64_MIN). Fractionals truncate.
pub fn f64ToI64Sat(v: f64) i64 {
    if (math.isNan(v) or v >= 9223372036854775808.0 or v <= -9223372036854775808.0) {
        return std.math.minInt(i64);
    }
    return @intFromFloat(v);
}

/// Str.len: byte length. Non-str is InvalidType (strict: no silent 0.0).
fn strLen(v: Value) EvalError!f64 {
    if (v.val_type != .str) return EvalError.InvalidType;
    return @floatFromInt(v.str_len);
}

/// Str.sub(s, a, b): zero-copy byte slice [a, b). Out-of-range traps OutOfBounds.
fn strSub(s: Value, a: f64, b: f64) EvalError!Value {
    if (s.val_type != .str) return EvalError.InvalidType;
    const len: f64 = @floatFromInt(s.str_len);
    if (math.isNan(a) or math.isNan(b)) return EvalError.OutOfBounds;
    if (a != @trunc(a) or b != @trunc(b)) return EvalError.OutOfBounds;
    if (a < 0 or b < 0 or a > b or b > len) return EvalError.OutOfBounds;
    const ai: usize = @intFromFloat(a);
    const bi: usize = @intFromFloat(b);
    return Value.fromStr(s.toSlice()[ai..bi]);
}

/// Str.find(s, sub): byte index or -1. Empty needle matches at 0.
fn strFind(s: Value, sub: Value) EvalError!f64 {
    if (s.val_type != .str or sub.val_type != .str) return EvalError.InvalidType;
    const hay = s.toSlice();
    const ndl = sub.toSlice();
    if (ndl.len == 0) return 0.0;
    if (ndl.len > hay.len) return -1.0;
    var i: usize = 0;
    while (i + ndl.len <= hay.len) : (i += 1) {
        if (std.mem.eql(u8, hay[i .. i + ndl.len], ndl)) return @floatFromInt(i);
    }
    return -1.0;
}

/// Str.num(s): parse decimal, invalid -> NaN (never traps).
fn strNum(v: Value) EvalError!f64 {
    if (v.val_type != .str) return EvalError.InvalidType;
    return std.fmt.parseFloat(f64, v.toSlice()) catch std.math.nan(f64);
}

/// Hsh.fnv(s): FNV-1a 32-bit over bytes, exact in f64.
fn hshFnv(v: Value) EvalError!f64 {
    if (v.val_type != .str) return EvalError.InvalidType;
    var h: u32 = 2166136261;
    for (v.toSlice()) |byte| {
        h ^= byte;
        h *%= 16777619;
    }
    return @floatFromInt(h);
}

fn nosHash(ix: i32, iy: i32) u32 {
    var h: u64 = @as(u64, @bitCast(@as(i64, ix))) *% 0x9E3779B97F4A7C15 +% @as(u64, @bitCast(@as(i64, iy)));
    h ^= h >> 30;
    h *%= 0xBF58476D1CE4E5B9;
    h ^= h >> 27;
    h *%= 0x94D049BB133111EB;
    h ^= h >> 31;
    return @truncate(h);
}

fn nosLattice(ix: i32, iy: i32) f64 {
    return @as(f64, @floatFromInt(nosHash(ix, iy))) / 4294967296.0 * 2.0 - 1.0;
}

fn nosFade(f: f64) f64 {
    return f * f * (3.0 - 2.0 * f);
}

/// Deterministic value noise in [-1, 1]. Coordinates wrap mod 1024
/// (keeps int casts UB-free for arbitrary finite inputs).
fn nosPer(x: f64) f64 {
    if (!std.math.isFinite(x)) return 0.0 * x;
    const fl = @floor(x);
    const fx = @mod(fl, 1024.0);
    const ix: i32 = @intFromFloat(@floor(fx));
    const f = x - fl;
    const t = nosFade(f);
    return nosLattice(ix, 0) * (1.0 - t) + nosLattice((ix + 1) & 1023, 0) * t;
}

fn nosPer2(x: f64, y: f64) f64 {
    if (!std.math.isFinite(x) or !std.math.isFinite(y)) return std.math.nan(f64);
    const xfl = @floor(x);
    const yfl = @floor(y);
    const fx = @mod(xfl, 1024.0);
    const fy = @mod(yfl, 1024.0);
    const ix: i32 = @intFromFloat(@floor(fx));
    const iy: i32 = @intFromFloat(@floor(fy));
    const ix1 = (ix + 1) & 1023;
    const iy1 = (iy + 1) & 1023;
    const u = nosFade(x - xfl);
    const v = nosFade(y - yfl);
    const a = nosLattice(ix, iy) * (1.0 - u) + nosLattice(ix1, iy) * u;
    const b = nosLattice(ix, iy1) * (1.0 - u) + nosLattice(ix1, iy1) * u;
    return a * (1.0 - v) + b * v;
}

/// Dbg.asr failure note (best effort single line, then trap regardless).
fn asrNote(t: *Thread, msg: ?Value) void {
    appendString(&t.dbg_out, &t.dbg_out_len, "assert failed") catch {};
    if (msg) |m| {
        if (m.val_type == .str and m.str_len > 0) {
            appendString(&t.dbg_out, &t.dbg_out_len, ": ") catch {};
            appendString(&t.dbg_out, &t.dbg_out_len, m.toSlice()) catch {};
        }
    }
    if (t.dbg_out_len < t.dbg_out.len) {
        t.dbg_out[t.dbg_out_len] = '\n';
        t.dbg_out_len += 1;
    }
}

/// Mini printf into a fixed buffer: `{}` = next arg, `{d}` = truncated int,
/// `{{` / `}}` = literal braces. Unknown `{...}` is copied literally,
/// missing args render as "". Traps StringTooLong on overflow.
pub fn fmtInto(out: []u8, fmt: []const u8, args: []const Value) EvalError!usize {
    var pos: usize = 0;
    var ai: usize = 0;
    var i: usize = 0;
    while (i < fmt.len) {
        const c = fmt[i];
        if (c == '{') {
            if (i + 1 < fmt.len and fmt[i + 1] == '{') {
                if (pos >= out.len) return EvalError.StringTooLong;
                out[pos] = '{';
                pos += 1;
                i += 2;
                continue;
            }
            var j = i + 1;
            while (j < fmt.len and fmt[j] != '}') : (j += 1) {}
            if (j >= fmt.len) {
                // Unterminated '{': literal.
                if (pos >= out.len) return EvalError.StringTooLong;
                out[pos] = '{';
                pos += 1;
                i += 1;
                continue;
            }
            const spec = fmt[i + 1 .. j];
            if (spec.len == 0 or std.mem.eql(u8, spec, "d")) {
                if (ai < args.len) {
                    const arg = args[ai];
                    if (arg.val_type == .str) {
                        if (spec.len == 0) {
                            appendString(out, &pos, arg.toSlice()) catch return EvalError.StringTooLong;
                        }
                        // `{d}` on str renders as "".
                    } else {
                        const n = if (spec.len == 0) arg.num else @trunc(arg.num);
                        appendNumber(out, &pos, n) catch return EvalError.StringTooLong;
                    }
                }
                // Missing args render as "".
                ai += 1;
            } else {
                // Unknown spec: copy literally including braces.
                if (pos + spec.len + 2 > out.len) return EvalError.StringTooLong;
                out[pos] = '{';
                @memcpy(out[pos + 1 .. pos + 1 + spec.len], spec);
                out[pos + 1 + spec.len] = '}';
                pos += spec.len + 2;
            }
            i = j + 1;
        } else if (c == '}' and i + 1 < fmt.len and fmt[i + 1] == '}') {
            if (pos >= out.len) return EvalError.StringTooLong;
            out[pos] = '}';
            pos += 1;
            i += 2;
        } else {
            if (pos >= out.len) return EvalError.StringTooLong;
            out[pos] = c;
            pos += 1;
            i += 1;
        }
    }
    return pos;
}

/// Shared Fmt.f implementation: args[0] is the format string.
/// Appends to the run's scratch like `+`, so the two never overlap.
fn builtinFmt(t: *Thread, args: []const Value) EvalError!Value {
    if (t.scratch_used + types.max_str_len > scratch_size) return EvalError.OutOfMemory;
    const out = t.scratch[t.scratch_pos..][0..types.max_str_len];
    var num_buf: [64]u8 = undefined;
    const fmt_slice = if (args[0].val_type == .str) args[0].toSlice() else numberText(&num_buf, args[0].num) catch return EvalError.StringTooLong;
    const len = try fmtInto(out, fmt_slice, args[1..]);
    t.scratch_pos += len;
    t.scratch_used += len;
    return Value.fromStr(out[0..len]);
}

// ---- Runs ----

pub const Host = union(enum) {
    nums: []const f64,
    values: []const types.O5HostValue,
};

/// Everything the host passes is checked here: the declared type, the type
/// byte, and the string length the rest of the VM relies on.
pub fn loadHost(t: *const Thread, idx: usize, dst: *Value) EvalError!void {
    const prog = t.prog;
    const declared: types.StaticType = if (idx < prog.host_types.len) prog.host_types[idx] else .num;
    if (idx < t.host_value_count) {
        const v = &t.host_values[idx];
        switch (v.val_type) {
            0 => {
                if (declared == .str) return EvalError.InvalidType;
                setNum(dst, v.num);
            },
            1 => {
                if (declared == .num) return EvalError.InvalidType;
                const ptr = v.str_ptr orelse {
                    dst.* = Value.fromStr("");
                    return;
                };
                if (v.str_len > types.max_str_len) return EvalError.StringTooLong;
                dst.* = Value.fromStr(ptr[0..v.str_len]);
            },
            else => return EvalError.InvalidType,
        }
    } else if (idx < t.host_num_count) {
        if (declared == .str) return EvalError.InvalidType;
        setNum(dst, t.host_nums[idx]);
    } else if (declared == .str) {
        dst.* = Value.fromStr("");
    } else setNum(dst, 0.0);
}

pub fn run(
    prog: *Prog,
    entry_ip: usize,
    host_vars: []const f64,
) EvalError!Value {
    var out: Value = undefined;
    try runInto(prog, entry_ip, .{ .nums = host_vars }, &out);
    return out;
}

/// Host strings are only read during the call: a result or state that would
/// still point into one is copied first.
pub fn runValues(
    prog: *Prog,
    entry_ip: usize,
    host_values: []const types.O5HostValue,
) EvalError!Value {
    var out: Value = undefined;
    try runInto(prog, entry_ip, .{ .values = host_values }, &out);
    return out;
}

/// The value lands straight in `out`. A string stays valid until this thread's
/// next run.
pub fn runInto(prog: *Prog, entry_ip: usize, host: Host, out: *Value) EvalError!void {
    const t = &thread;
    t.out = out;
    t.prog = prog;
    switch (host) {
        .nums => |nums| {
            t.host_nums = nums.ptr;
            t.host_num_count = nums.len;
            t.host_value_count = 0;
        },
        .values => |values| {
            t.host_values = values.ptr;
            t.host_value_count = values.len;
            t.host_num_count = 0;
        },
    }
    t.scratch_pos = 0;
    t.scratch_used = 0;
    t.csp = 0;
    const status = execute(t, prog, entry_ip, @min(prog.step_limit, max_steps));
    if (t.state_strings_dirty) {
        t.state_strings_dirty = false;
        prog.persistStrings();
    }
    if (status != 0) return errorOf(status);
    if (host == .values and out.val_type == .str and out.str_len > 0) {
        const text = out.toSlice();
        // The host may pass an earlier result back in, so the two can overlap.
        std.mem.copyForwards(u8, t.result_text[0..text.len], text);
        out.str_ptr = &t.result_text;
    }
}

fn execute(t: *Thread, prog: *Prog, entry_ip: usize, steps: usize) u32 {
    if (prog.jit_code == null and prog.runs < jit.hot_runs) {
        prog.runs += 1;
    } else if (jit.supported) {
        if (prog.jit_code == null and prog.runs != jit.refused) {
            prog.jit_code = jit.compile(prog);
            if (prog.jit_code == null) prog.runs = jit.refused;
        }
        if (prog.jit_code) |code| {
            if (code.entry(entry_ip)) |entry| {
                t.dirty_locals = @max(t.dirty_locals, code.dirty_locals);
                const status = code.enter(t, entry, steps);
                if (status != jit.deopt_status) return status;
                // The locals hold this run's values: do not clear them.
                const at = code.reconstruct(t);
                const rest = interpret(t, at.ip, at.sp, at.fp, at.steps);
                if (!code.stillGood(prog)) {
                    code.deinit();
                    prog.jit_code = null;
                    prog.runs = jit.refused;
                }
                return rest;
            }
        }
    }

    if (t.dirty_locals > 0) {
        @memset(t.locals[0..t.dirty_locals], .{});
        t.dirty_locals = 0;
    }
    return interpret(t, entry_ip, 0, 0, steps);
}

// ---- Interpreter ----
// One function per op, each tail-calling the next, so the hot registers stay
// assigned across ops and every op gets its own indirect branch.
//
// Compiled bytecode is verified: jump targets and local slots are in range, it
// ends in `halt`, and no op pops below its function's operands. Growth depends
// on the call depth, so pushes still check for overflow.

pub const handler_cc: std.builtin.CallingConvention = if (builtin.cpu.arch == .x86_64) .{ .x86_64_sysv = .{} } else .c;
const Handler = fn (t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32;

fn interpret(t: *Thread, ip: usize, sp: usize, fp: usize, steps: usize) u32 {
    const extent = localExtent(t.prog);
    t.max_fp = @max(fp, if (t.csp > 0) t.max_fp else 0);
    t.elem_high = 0;
    defer t.dirty_locals = @max(t.dirty_locals, @min(max_locals, @max(t.max_fp + extent, t.elem_high)));
    if (steps == 0) return comptime statusOf(EvalError.StepLimitExceeded);
    const pc = t.prog.ops.ptr + ip;
    return handlers[@backingInt(pc[0].code)](t, pc, t.stack[sp..].ptr, t.locals[fp..].ptr, steps - 1);
}

/// Handlers and JIT helpers return 0 or an error as a number.
pub fn statusOf(err: EvalError) u32 {
    return @intFromError(err);
}

pub fn errorOf(status: u32) EvalError {
    return @errorCast(@errorFromInt(@as(@Int(.unsigned, @bitSizeOf(anyerror)), @intCast(status))));
}

inline fn next(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) u32 {
    if (left == 0) return comptime statusOf(EvalError.StepLimitExceeded);
    return @call(.always_tail, handlers[@backingInt(pc[0].code)], .{ t, pc, sp, fp, left - 1 });
}

inline fn full(t: *const Thread, sp: [*]Value) bool {
    return @intFromPtr(sp) >= @intFromPtr(&t.stack) + @sizeOf(@TypeOf(t.stack));
}

/// `str_len`, `val_type` and padding as one word; 0 means number.
inline fn metaOf(v: *Value) *u64 {
    return @ptrCast(@alignCast(&v.str_len));
}

comptime {
    std.debug.assert(@offsetOf(Value, "str_len") == 16 and @sizeOf(Value) == 24);
}

// Values are written and copied in whole words. A narrower write or a wider
// read of a value still in the store buffer stalls for a dozen cycles.
// `str_ptr` is stale for numbers: nothing reads it unless the type says string.
pub inline fn setNum(v: *Value, n: f64) void {
    v.num = n;
    metaOf(v).* = 0;
}

inline fn copyValue(dst: *Value, src: *Value) void {
    const meta = metaOf(src).*;
    dst.num = src.num;
    metaOf(dst).* = meta;
    if (meta != 0) dst.str_ptr = src.str_ptr;
}

inline fn localOf(fp: [*]Value, op: Op) *Value {
    return &fp[@as(u32, @truncate(@as(u64, @bitCast(op.arg))))];
}

inline fn target(t: *const Thread, ip: i64) [*]const Op {
    return t.prog.ops.ptr + @as(usize, @intCast(ip));
}

fn opNop(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    return next(t, pc + 1, sp, fp, left);
}

fn PushNum(comptime fixed: ?f64) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
            setNum(&sp[0], fixed orelse @bitCast(pc[0].arg));
            return next(t, pc + 1, sp + 1, fp, left);
        }
    };
}

fn opPushStr(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    sp[0] = Value.fromStr(t.prog.getString(pc[0].arg));
    return next(t, pc + 1, sp + 1, fp, left);
}

fn opPop(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    return next(t, pc + 1, sp - 1, fp, left);
}

fn opDup(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    copyValue(&sp[0], &(sp - 1)[0]);
    return next(t, pc + 1, sp + 1, fp, left);
}

fn opLoadLocal(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    copyValue(&sp[0], localOf(fp, pc[0]));
    return next(t, pc + 1, sp + 1, fp, left);
}

fn opLoadLocal2(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    copyValue(&sp[0], localOf(fp, pc[0]));
    if (left == 0) return comptime statusOf(EvalError.StepLimitExceeded);
    if (full(t, sp + 1)) return comptime statusOf(EvalError.StackOverflow);
    copyValue(&sp[1], localOf(fp, pc[1]));
    return next(t, pc + 2, sp + 2, fp, left - 1);
}

fn opStoreLocal(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    copyValue(localOf(fp, pc[0]), &(sp - 1)[0]);
    return next(t, pc + 1, sp - 1, fp, left);
}

fn opLoadState(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    copyValue(&sp[0], localOf(t.prog.state_slots.ptr, pc[0]));
    return next(t, pc + 1, sp + 1, fp, left);
}

fn opStoreState(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    copyValue(localOf(t.prog.state_slots.ptr, pc[0]), &(sp - 1)[0]);
    if ((sp - 1)[0].val_type == .str) t.state_strings_dirty = true;
    return next(t, pc + 1, sp - 1, fp, left);
}

fn opLoadHost(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    loadHost(t, @intCast(pc[0].arg), &sp[0]) catch |err| return statusOf(err);
    return next(t, pc + 1, sp + 1, fp, left);
}

fn opCheckBounds(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const top = &(sp - 1)[0];
    if (top.val_type != .num) return comptime statusOf(EvalError.InvalidType);
    // Written so NaN fails too: @trunc below would not catch it.
    if (!(top.num >= 0.0 and top.num < @as(f64, @floatFromInt(pc[0].arg))) or top.num != @trunc(top.num)) {
        return comptime statusOf(EvalError.OutOfBounds);
    }
    return next(t, pc + 1, sp, fp, left);
}

/// Index of the element `v` selects from `slots`, whose array starts at `base`.
inline fn elemSlot(base: i64, v: *const Value, len: usize) EvalError!usize {
    if (v.val_type != .num) return EvalError.InvalidType;
    const slot = base +| f64ToI64Sat(v.num);
    if (slot < 0 or slot >= len) return EvalError.OutOfBounds;
    return @intCast(slot);
}

fn opLoadLocalElem(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const base = pc[0].arg + @as(i64, @intCast(fp - &t.locals));
    const slot = elemSlot(base, &(sp - 1)[0], max_locals) catch |err| return statusOf(err);
    copyValue(&(sp - 1)[0], &t.locals[slot]);
    t.elem_high = @max(t.elem_high, slot + 1);
    return next(t, pc + 1, sp, fp, left);
}

fn opStoreLocalElem(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const base = pc[0].arg + @as(i64, @intCast(fp - &t.locals));
    const slot = elemSlot(base, &(sp - 2)[0], max_locals) catch |err| return statusOf(err);
    copyValue(&t.locals[slot], &(sp - 1)[0]);
    t.elem_high = @max(t.elem_high, slot + 1);
    return next(t, pc + 1, sp - 2, fp, left);
}

fn opLoadStateElem(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const slot = elemSlot(pc[0].arg, &(sp - 1)[0], t.prog.state_slots.len) catch |err| return statusOf(err);
    copyValue(&(sp - 1)[0], &t.prog.state_slots[slot]);
    return next(t, pc + 1, sp, fp, left);
}

fn opStoreStateElem(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const slot = elemSlot(pc[0].arg, &(sp - 2)[0], t.prog.state_slots.len) catch |err| return statusOf(err);
    copyValue(&t.prog.state_slots[slot], &(sp - 1)[0]);
    if ((sp - 1)[0].val_type == .str) t.state_strings_dirty = true;
    return next(t, pc + 1, sp - 2, fp, left);
}

fn opAdd(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const l = &(sp - 2)[0];
    const r = &(sp - 1)[0];
    if (l.val_type == .num and r.val_type == .num) {
        @branchHint(.likely);
        l.num += r.num;
    } else l.* = concat(t, l.*, r.*) catch |err| return statusOf(err);
    return next(t, pc + 1, sp - 1, fp, left);
}

/// `%` with the sign of the dividend; NaN for a zero divisor.
pub fn remNum(l: f64, r: f64) f64 {
    // Whole numbers, by far the most common, skip the bit-by-bit fmod.
    if (@abs(l) < 4294967296.0 and @abs(r) < 4294967296.0) {
        const a: u64 = @intFromFloat(@abs(l));
        const b: u64 = @intFromFloat(@abs(r));
        if (b != 0 and @as(f64, @floatFromInt(a)) == @abs(l) and @as(f64, @floatFromInt(b)) == @abs(r)) {
            const m: u32 = @as(u32, @intCast(a)) % @as(u32, @intCast(b));
            return math.copysign(@as(f64, @floatFromInt(m)), l);
        }
    }
    return if (r == 0.0) math.nan(f64) else @rem(l, r);
}

/// Every op that only reads the `num` fields of its operands.
pub fn binaryNum(comptime code: OpCode, l: f64, r: f64) f64 {
    return switch (code) {
        .add => l + r,
        .sub => l - r,
        .mul => l * r,
        .div => l / r,
        .mod => remNum(l, r),
        .bit_and => @floatFromInt(f64ToI64Sat(l) & f64ToI64Sat(r)),
        .bit_or => @floatFromInt(f64ToI64Sat(l) | f64ToI64Sat(r)),
        .bit_xor => @floatFromInt(f64ToI64Sat(l) ^ f64ToI64Sat(r)),
        .shl => @floatFromInt(f64ToI64Sat(l) << @truncate(@as(u64, @bitCast(f64ToI64Sat(r))))),
        .shr => @floatFromInt(f64ToI64Sat(l) >> @truncate(@as(u64, @bitCast(f64ToI64Sat(r))))),
        .lt => @floatFromInt(@intFromBool(l < r)),
        .le => @floatFromInt(@intFromBool(l <= r)),
        .gt => @floatFromInt(@intFromBool(l > r)),
        .ge => @floatFromInt(@intFromBool(l >= r)),
        else => comptime unreachable,
    };
}

fn Binary(comptime code: OpCode) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            setNum(&(sp - 2)[0], binaryNum(code, (sp - 2)[0].num, (sp - 1)[0].num));
            return next(t, pc + 1, sp - 1, fp, left);
        }
    };
}

/// push K; op. Both steps are counted, as if the ops ran one by one.
fn BinaryK(comptime code: OpCode) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
            if (left == 0) return comptime statusOf(EvalError.StepLimitExceeded);
            const l = &(sp - 1)[0];
            const k: f64 = @bitCast(pc[0].arg);
            if (code == .add and l.val_type == .str) {
                l.* = concat(t, l.*, Value.fromNum(k)) catch |err| return statusOf(err);
            } else setNum(l, binaryNum(code, l.num, k));
            return next(t, pc + 2, sp, fp, left - 1);
        }
    };
}

/// compare; jmp_if_zero.
fn CompareJz(comptime code: OpCode) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            if (left == 0) return comptime statusOf(EvalError.StepLimitExceeded);
            const holds = binaryNum(code, (sp - 2)[0].num, (sp - 1)[0].num) != 0;
            return next(t, if (holds) pc + 2 else target(t, pc[1].arg), sp - 2, fp, left - 1);
        }
    };
}

/// push K; compare; jmp_if_zero.
fn CompareKJz(comptime code: OpCode) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            if (full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
            if (left < 2) return comptime statusOf(EvalError.StepLimitExceeded);
            const holds = binaryNum(code, (sp - 1)[0].num, @bitCast(pc[0].arg)) != 0;
            return next(t, if (holds) pc + 3 else target(t, pc[2].arg), sp - 1, fp, left - 2);
        }
    };
}

pub fn valuesEqual(l: *const Value, r: *const Value) bool {
    if (l.val_type != r.val_type) return false;
    return if (l.val_type == .num) l.num == r.num else std.mem.eql(u8, l.toSlice(), r.toSlice());
}

fn Equal(comptime want: bool) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            const same = valuesEqual(&(sp - 2)[0], &(sp - 1)[0]);
            setNum(&(sp - 2)[0], if (same == want) 1.0 else 0.0);
            return next(t, pc + 1, sp - 1, fp, left);
        }
    };
}

pub inline fn truthy(v: *const Value) bool {
    if (v.val_type == .num) {
        @branchHint(.likely);
        return v.num < 0.0 or v.num > 0.0;
    }
    return v.str_len > 0;
}

fn opNeg(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    setNum(&(sp - 1)[0], -(sp - 1)[0].num);
    return next(t, pc + 1, sp, fp, left);
}

fn opBitNot(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    setNum(&(sp - 1)[0], @floatFromInt(~f64ToI64Sat((sp - 1)[0].num)));
    return next(t, pc + 1, sp, fp, left);
}

fn opNot(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    setNum(&(sp - 1)[0], if (truthy(&(sp - 1)[0])) 0.0 else 1.0);
    return next(t, pc + 1, sp, fp, left);
}

fn opJmp(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    return next(t, target(t, pc[0].arg), sp, fp, left);
}

fn JmpIf(comptime want: bool) type {
    return struct {
        fn op(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
            const taken = truthy(&(sp - 1)[0]) == want;
            return next(t, if (taken) target(t, pc[0].arg) else pc + 1, sp - 1, fp, left);
        }
    };
}

fn opTableJmp(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const v = &(sp - 1)[0];
    const packed_arg: u64 = @bitCast(pc[0].arg);
    const min: i32 = @bitCast(@as(u32, @truncate(packed_arg)));
    const count: u32 = @truncate(packed_arg >> 32);
    // Strings and values no label can equal fall through to the default entry.
    const at = f64ToI64Sat(if (v.val_type == .num) v.num else math.nan(f64));
    const hit = @as(f64, @floatFromInt(at)) == v.num and at >= min and at < @as(i64, min) + count;
    const idx: usize = if (hit) @intCast(at - min) else count;
    return next(t, target(t, pc[1 + idx].arg), sp - 1, fp, left);
}

fn opCall(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const csp = t.csp;
    if (csp >= max_calls) return comptime statusOf(EvalError.CallStackOverflow);
    const packed_arg: u64 = @bitCast(pc[0].arg);
    const at: usize = fp - &t.locals;
    const new_fp = at + callShift(pc[0]);
    // The whole callee frame must fit: local ops do not re-check slots.
    if (new_fp + t.prog.local_extent > max_locals) return comptime statusOf(EvalError.StackOverflow);
    t.calls[csp] = .{ .ret_ip = @intCast(pc + 1 - t.prog.ops.ptr), .prev_fp = @intCast(at) };
    t.csp = csp + 1;
    if (new_fp > t.max_fp) t.max_fp = new_fp;
    return next(t, t.prog.ops.ptr + @as(u32, @truncate(packed_arg)), sp, t.locals[new_fp..].ptr, left);
}

/// Slots between a caller's frame and its callee's.
pub fn callShift(op: Op) usize {
    return @intCast((@as(u64, @bitCast(op.arg)) >> 32) / 24);
}

fn opRet(t: *Thread, _: [*]const Op, sp: [*]Value, _: [*]Value, left: usize) callconv(handler_cc) u32 {
    if (t.csp == 0) return finish(t, sp);
    t.csp -= 1;
    const frame = t.calls[t.csp];
    return next(t, t.prog.ops.ptr + frame.ret_ip, sp, t.locals[frame.prev_fp..].ptr, left);
}

fn opHalt(t: *Thread, _: [*]const Op, sp: [*]Value, _: [*]Value, _: usize) callconv(handler_cc) u32 {
    return finish(t, sp);
}

fn finish(t: *Thread, sp: [*]Value) u32 {
    const out = t.out;
    if (@intFromPtr(sp) == @intFromPtr(&t.stack)) setNum(out, 0.0) else copyValue(out, &(sp - 1)[0]);
    if (out.val_type == .num) out.str_ptr = null;
    return 0;
}

fn opLoopStep(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const packed_arg: u64 = @bitCast(pc[0].arg);
    const v = &fp[@as(u16, @truncate(packed_arg))];
    v.num += 1.0;
    const again = v.num < fp[@as(u16, @truncate(packed_arg >> 16))].num;
    return next(t, if (again) t.prog.ops.ptr + @as(usize, @intCast(packed_arg >> 32)) else pc + 1, sp, fp, left);
}

fn opAddLocal(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const packed_arg: u64 = @bitCast(pc[0].arg);
    const dest = &fp[@as(u16, @truncate(packed_arg))];
    const src = &fp[@as(u16, @truncate(packed_arg >> 16))];
    if (dest.val_type == .num and src.val_type == .num) {
        @branchHint(.likely);
        dest.num += src.num;
    } else dest.* = concat(t, dest.*, src.*) catch |err| return statusOf(err);
    return next(t, pc + 1, sp, fp, left);
}

fn opIncLocal(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const dest = localOf(fp, pc[0]);
    if (dest.val_type == .num) {
        @branchHint(.likely);
        dest.num += 1.0;
    } else dest.* = concat(t, dest.*, Value.fromNum(1.0)) catch |err| return statusOf(err);
    return next(t, pc + 1, sp, fp, left);
}

fn opDecLocal(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const dest = localOf(fp, pc[0]);
    setNum(dest, dest.num - 1.0);
    return next(t, pc + 1, sp, fp, left);
}

fn opCallBuiltin(t: *Thread, pc: [*]const Op, sp: [*]Value, fp: [*]Value, left: usize) callconv(handler_cc) u32 {
    const arity: u8 = @truncate(@as(u64, @bitCast(pc[0].arg)) >> 8);
    if (arity == 0 and full(t, sp)) return comptime statusOf(EvalError.StackOverflow);
    const args = sp - arity;
    callBuiltin(t, pc[0].arg, args) catch |err| return statusOf(err);
    return next(t, pc + 1, args + 1, fp, left);
}

/// Runs a builtin on `args[0..arity]` and leaves the result in `args[0]`.
pub fn callBuiltin(t: *Thread, packed_arg: i64, args: [*]Value) EvalError!void {
    const id: Builtin = @fromBackingInt(@intCast(@as(u8, @truncate(@as(u64, @bitCast(packed_arg))))));
    const arity: u8 = @truncate(@as(u64, @bitCast(packed_arg)) >> 8);
    const n = struct {
        fn at(a: [*]Value, i: usize) f64 {
            return a[i].num;
        }
    }.at;
    switch (id) {
        .fmt => args[0] = try builtinFmt(t, args[0..@max(arity, 1)]),
        .dbg_asr => {
            if (!args[0].isTruthy()) {
                asrNote(t, if (arity == 2) args[1] else null);
                return EvalError.AssertionFailed;
            }
            setNum(&args[0], 0.0);
        },
        .dbg_in => args[0] = try dbgInTake(t),
        .dbg_out => {
            try dbgOut(t, args[0]);
            setNum(&args[0], 0.0);
        },
        .rng_next => setNum(&args[0], rngUnit(t)),
        .rng_range => setNum(&args[0], n(args, 0) + (n(args, 1) - n(args, 0)) * rngUnit(t)),
        .rng_seed => {
            seedRng(t, @bitCast(args[0].num));
            setNum(&args[0], 0.0);
        },
        .str_len => setNum(&args[0], try strLen(args[0])),
        .str_num => setNum(&args[0], try strNum(args[0])),
        .str_sub => args[0] = try strSub(args[0], n(args, 1), n(args, 2)),
        .str_find => setNum(&args[0], try strFind(args[0], args[1])),
        .hsh_fnv => setNum(&args[0], try hshFnv(args[0])),
        inline else => |math_id| setNum(&args[0], switch (comptime mathArity(math_id)) {
            1 => mathFn(math_id)(n(args, 0)),
            2 => mathFn(math_id)(n(args, 0), n(args, 1)),
            else => mathFn(math_id)(n(args, 0), n(args, 1), n(args, 2)),
        }),
    }
}

/// Argument count of a builtin that is a pure function of numbers, or 0.
pub fn mathArity(id: Builtin) u8 {
    return switch (id) {
        .sin, .cos, .tan, .asin, .acos, .atan, .sqrt, .abs, .floor, .ceil, .round, .log, .exp, .nos_per, .next_up => 1,
        .atan2, .min, .max, .pow, .nos_per2 => 2,
        .clamp, .lerp => 3,
        else => 0,
    };
}

fn MathFn(comptime id: Builtin) type {
    return switch (mathArity(id)) {
        1 => fn (f64) callconv(handler_cc) f64,
        2 => fn (f64, f64) callconv(handler_cc) f64,
        else => fn (f64, f64, f64) callconv(handler_cc) f64,
    };
}

/// The one implementation of each numeric builtin; JIT code calls these too.
pub fn mathFn(comptime id: Builtin) MathFn(id) {
    return switch (mathArity(id)) {
        1 => struct {
            fn call(x: f64) callconv(handler_cc) f64 {
                return switch (id) {
                    .sin => @sin(x),
                    .cos => @cos(x),
                    .tan => @tan(x),
                    .asin => math.asin(x),
                    .acos => math.acos(x),
                    .atan => math.atan(x),
                    .sqrt => @sqrt(x),
                    .abs => @abs(x),
                    .floor => @floor(x),
                    .ceil => @ceil(x),
                    .round => @round(x),
                    .log => @log(x),
                    .exp => @exp(x),
                    .nos_per => nosPer(x),
                    .next_up => math.nextAfter(f64, x, math.inf(f64)),
                    else => comptime unreachable,
                };
            }
        }.call,
        2 => struct {
            fn call(x: f64, y: f64) callconv(handler_cc) f64 {
                return switch (id) {
                    .atan2 => math.atan2(x, y),
                    .min => @min(x, y),
                    .max => @max(x, y),
                    .pow => powNum(x, y),
                    .nos_per2 => nosPer2(x, y),
                    else => comptime unreachable,
                };
            }
        }.call,
        else => struct {
            fn call(x: f64, y: f64, z: f64) callconv(handler_cc) f64 {
                return switch (id) {
                    // Not math.clamp: it asserts lo <= hi.
                    .clamp => @max(y, @min(x, z)),
                    .lerp => mulAdd(y - x, z, x),
                    else => comptime unreachable,
                };
            }
        }.call,
    };
}

/// x * y + z, rounded once.
pub fn mulAdd(x: f64, y: f64, z: f64) f64 {
    if (builtin.cpu.arch == .x86_64 and jit.Cpu.get().fma) {
        return asm ("vfmadd213sd %[z], %[y], %[x]"
            : [out] "=x" (-> f64),
            : [x] "0" (x),
              [y] "x" (y),
              [z] "x" (z),
        );
    }
    // Everywhere else @mulAdd is a single instruction.
    return if (builtin.cpu.arch == .x86_64) mulAddExact(x, y, z) else @mulAdd(f64, x, y, z);
}

/// For x86 CPUs without FMA. @mulAdd would call Zig's own routine there, which
/// is wrong when terms cancel or differ a lot.
pub fn mulAddExact(x: f64, y: f64, z: f64) f64 {
    // The product is exact in f128. The sum is rounded to odd, so rounding it
    // again to f64 gives what a single rounding would.
    const product = @as(f128, x) * y;
    const sum = product + z;
    if (!math.isFinite(sum)) return @floatCast(sum);
    const part = sum - product;
    const err = (product - (sum - part)) + (z - part);
    var bits: u128 = @bitCast(sum);
    if (err != 0 and bits & 1 == 0) {
        if ((err > 0) == (sum > 0)) bits += 1 else bits -= 1;
    }
    return @floatCast(@as(f128, @bitCast(bits)));
}

fn powNum(x: f64, y: f64) f64 {
    // Squares are most calls, and exact to the last bit away from subnormals.
    if (y == 2.0 and @abs(x) > 1e-150 and @abs(x) < 1e150) return x * x;
    return math.pow(f64, x, y);
}

const handlers = blk: {
    var h: [std.enums.values(OpCode).len]*const Handler = undefined;
    for (&h, 0..) |*slot, i| slot.* = switch (@as(OpCode, @fromBackingInt(@intCast(i)))) {
        .nop => opNop,
        .push_num => PushNum(null).op,
        .push_0 => PushNum(0.0).op,
        .push_1 => PushNum(1.0).op,
        .push_str => opPushStr,
        .pop => opPop,
        .dup => opDup,
        .load_local => opLoadLocal,
        .store_local => opStoreLocal,
        .load_state => opLoadState,
        .store_state => opStoreState,
        .load_host => opLoadHost,
        .check_bounds => opCheckBounds,
        .load_local_elem => opLoadLocalElem,
        .store_local_elem => opStoreLocalElem,
        .load_state_elem => opLoadStateElem,
        .store_state_elem => opStoreStateElem,
        .add => opAdd,
        .sub, .mul, .div, .mod, .bit_and, .bit_or, .bit_xor, .shl, .shr, .lt, .le, .gt, .ge => |code| Binary(code).op,
        .neg => opNeg,
        .bit_not => opBitNot,
        .eq => Equal(true).op,
        .ne => Equal(false).op,
        .lnot => opNot,
        .jmp => opJmp,
        .jmp_if_zero => JmpIf(false).op,
        .jmp_if_nonzero => JmpIf(true).op,
        .call_builtin => opCallBuiltin,
        .call => opCall,
        .ret => opRet,
        .halt => opHalt,
        .loop_step => opLoopStep,
        .add_local => opAddLocal,
        .inc_local => opIncLocal,
        .dec_local => opDecLocal,
        .table_jmp => opTableJmp,
        .add_k => BinaryK(.add).op,
        .sub_k => BinaryK(.sub).op,
        .mul_k => BinaryK(.mul).op,
        .div_k => BinaryK(.div).op,
        .lt_jz => CompareJz(.lt).op,
        .le_jz => CompareJz(.le).op,
        .gt_jz => CompareJz(.gt).op,
        .ge_jz => CompareJz(.ge).op,
        .lt_k_jz => CompareKJz(.lt).op,
        .le_k_jz => CompareKJz(.le).op,
        .gt_k_jz => CompareKJz(.gt).op,
        .ge_k_jz => CompareKJz(.ge).op,
        .load_local2 => opLoadLocal2,
    };
    break :blk h;
};
