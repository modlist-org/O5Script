const std = @import("std");
const types = @import("types.zig");
const vm = @import("vm.zig");
const compiler = @import("compiler.zig");

pub const Value = types.Value;
pub const O5Result = types.O5Result;
pub const O5HostValue = types.O5HostValue;
pub const Prog = vm.Prog;

const max_slots: usize = 1024;

const SpinLock = struct {
    flag: std.atomic.Value(u8) = .{ .raw = 0 },

    pub fn lock(s: *SpinLock) void {
        while (s.flag.cmpxchgWeak(0, 1, .acquire, .monotonic) != null) {
            std.atomic.spinLoopHint();
        }
    }

    pub fn unlock(s: *SpinLock) void {
        s.flag.store(0, .release);
    }
};

var prog_lock: SpinLock = .{};
var prog_slots: [max_slots]std.atomic.Value(?*Prog) = @splat(.init(null));
var prog_free: [max_slots]u16 = undefined;
var prog_free_count: usize = 0;

fn progAlloc(prog: *Prog) ?u16 {
    prog_lock.lock();
    defer prog_lock.unlock();

    var idx: ?u16 = null;
    if (prog_free_count > 0) {
        prog_free_count -= 1;
        idx = prog_free[prog_free_count];
    } else {
        var k: usize = 0;
        while (k < max_slots) : (k += 1) {
            if (prog_slots[k].load(.monotonic) == null) {
                idx = @intCast(k);
                break;
            }
        }
    }

    if (idx) |v| {
        prog_slots[v].store(prog, .release);
        return v;
    }
    return null;
}

/// Lock-free: the lock only guards allocating and freeing slots, and hosts must
/// not free a program they are still using.
inline fn progGet(h: i64) ?*Prog {
    const idx = @as(u64, @bitCast(h)) -% 1;
    if (idx >= max_slots) return null;
    return prog_slots[@intCast(idx)].load(.acquire);
}

/// Bumped when an export changes shape; hosts check it to reject stale binaries.
pub export fn o5s_abi_version() u32 {
    return 3;
}

/// Name and 1-based line of this thread's last o5s_compile failure.
/// Returns bytes copied, 0 when the last compile succeeded.
pub export fn o5s_last_error(out_buf: [*]u8, max_buf: usize, out_line: *u32) usize {
    const d = compiler.last_diagnostic;
    out_line.* = d.line;
    const name = if (d.err) |err| @errorName(err) else return 0;
    const len = @min(name.len, max_buf);
    @memcpy(out_buf[0..len], name[0..len]);
    return len;
}

/// `host_types` holds one code per host tag in order of first appearance: 0 num,
/// 1 str, 2 dynamic (either, decided per run). Tags past the end are num.
pub export fn o5s_compile(src: [*]const u8, len: usize, host_types: ?[*]const u8, host_type_count: usize) i64 {
    const allocator = std.heap.c_allocator;
    const type_slice = if (host_types) |ptr| ptr[0..host_type_count] else &[_]u8{};
    const prog = compiler.compileTyped(src[0..len], allocator, type_slice) catch return 0;
    const slot = progAlloc(prog) orelse {
        prog.deinit();
        compiler.last_diagnostic = .{ .err = error.TooManyPrograms };
        return 0;
    };
    return @as(i64, slot) + 1;
}

pub export fn o5s_free(h: i64) void {
    if (h <= 0 or h > max_slots) return;
    prog_lock.lock();
    defer prog_lock.unlock();
    const idx: usize = @intCast(h - 1);
    if (prog_slots[idx].swap(null, .acq_rel)) |prog| {
        prog.deinit();
        if (prog_free_count < max_slots) {
            prog_free[prog_free_count] = @intCast(idx);
            prog_free_count += 1;
        }
    }
}

/// Shared by o5s_run and o5s_run_tag; mirrored by O5RunStatus in C#.
fn errorCode(err: vm.EvalError) i32 {
    return switch (err) {
        error.StackOverflow, error.CallStackOverflow => -2,
        error.StackUnderflow, error.CallStackUnderflow, error.InvalidOpcode => -3,
        error.StepLimitExceeded => -4,
        error.InvalidType => -5,
        error.OutOfBounds => -6,
        error.StringTooLong => -7,
        error.InputEmpty => -8,
        error.AssertionFailed => -9,
        error.OutOfMemory => -10,
    };
}

comptime {
    // Results are written in place through a *Value.
    std.debug.assert(@sizeOf(Value) == @sizeOf(O5Result));
    for (.{ "num", "str_ptr", "str_len", "val_type" }) |name| {
        std.debug.assert(@offsetOf(Value, name) == @offsetOf(O5Result, name));
    }
}

/// `tag` is null for the main program. A tag whose value breaks the type
/// o5s_tag_type reported fails instead of handing the host a surprise.
inline fn runProg(prog: *Prog, tag: ?usize, host: vm.Host, out_res: *O5Result) i32 {
    const entry_ip = if (tag) |t| prog.tags[t].entry_ip else 0;
    const out: *Value = @ptrCast(out_res);
    vm.runInto(prog, entry_ip, host, out) catch |err| return errorCode(err);
    if (tag) |t| {
        if (!prog.tags[t].result_type.accepts(out.val_type)) {
            out_res.* = .{};
            return errorCode(error.InvalidType);
        }
    }
    return 0;
}

fn runNums(prog: *Prog, tag: ?usize, host_vars: ?[*]const f64, host_count: usize, out_res: *O5Result) i32 {
    return runProg(prog, tag, .{ .nums = if (host_vars) |ptr| ptr[0..host_count] else &.{} }, out_res);
}

fn runValues(prog: *Prog, tag: ?usize, host_values: ?[*]const O5HostValue, host_count: usize, out_res: *O5Result) i32 {
    return runProg(prog, tag, .{ .values = if (host_values) |ptr| ptr[0..host_count] else &.{} }, out_res);
}

/// Runs the main program. A string result stays valid until this thread's next
/// run. One program must not run, reset or be freed concurrently.
pub export fn o5s_run(
    h: i64,
    host_vars: ?[*]const f64,
    host_count: usize,
    out_res: *O5Result,
) i32 {
    const prog = progGet(h) orelse return -1;
    return runNums(prog, null, host_vars, host_count, out_res);
}

pub export fn o5s_run_tag(
    h: i64,
    tag_idx: usize,
    host_vars: ?[*]const f64,
    host_count: usize,
    out_res: *O5Result,
) i32 {
    const prog = progGet(h) orelse return -1;
    if (tag_idx >= prog.tags.len) return -1;
    return runNums(prog, tag_idx, host_vars, host_count, out_res);
}

/// Like o5s_run with numbers and strings mixed. Host strings are UTF-8, at most
/// 256 bytes, and only read during the call.
pub export fn o5s_run_values(
    h: i64,
    host_values: ?[*]const O5HostValue,
    host_count: usize,
    out_res: *O5Result,
) i32 {
    const prog = progGet(h) orelse return -1;
    return runValues(prog, null, host_values, host_count, out_res);
}

pub export fn o5s_run_tag_values(
    h: i64,
    tag_idx: usize,
    host_values: ?[*]const O5HostValue,
    host_count: usize,
    out_res: *O5Result,
) i32 {
    const prog = progGet(h) orelse return -1;
    if (tag_idx >= prog.tags.len) return -1;
    return runValues(prog, tag_idx, host_values, host_count, out_res);
}

/// Instructions each later run may execute; 0 or anything above the built-in
/// limit selects the built-in limit.
pub export fn o5s_set_step_limit(h: i64, limit: u32) void {
    const prog = progGet(h) orelse return;
    prog.step_limit = if (limit == 0) vm.max_steps else @min(limit, vm.max_steps);
}

/// 0 num, 1 str, 2 dynamic, -1 when there is no such tag.
pub export fn o5s_tag_type(h: i64, tag_idx: usize) i32 {
    const prog = progGet(h) orelse return -1;
    if (tag_idx >= prog.tags.len) return -1;
    return @intFromEnum(prog.tags[tag_idx].result_type);
}

/// 1 when a run of the tag may read the host tag, so the host can skip the
/// rest. `tag_idx` == o5s_tag_count asks about the main program.
pub export fn o5s_tag_uses_host(h: i64, tag_idx: usize, host_idx: usize) i32 {
    const prog = progGet(h) orelse return 0;
    if (tag_idx > prog.tags.len or host_idx >= prog.host_tags.len) return 0;
    const used = if (tag_idx == prog.tags.len) prog.main_host_use else prog.tags[tag_idx].host_use;
    return @intCast((used >> @intCast(host_idx)) & 1);
}

pub export fn o5s_tag_count(h: i64) usize {
    const prog = progGet(h) orelse return 0;
    return prog.tags.len;
}

pub export fn o5s_tag_name(h: i64, tag_idx: usize, out_buf: [*]u8, max_buf: usize) usize {
    const prog = progGet(h) orelse return 0;
    if (tag_idx >= prog.tags.len) return 0;
    const name = prog.tags[tag_idx].name;
    const len = @min(name.len, max_buf);
    @memcpy(out_buf[0..len], name[0..len]);
    return len;
}

pub export fn o5s_tag_find(h: i64, name_ptr: [*]const u8, name_len: usize) i32 {
    const prog = progGet(h) orelse return -1;
    const target = name_ptr[0..name_len];
    for (prog.tags, 0..) |t, i| {
        if (std.mem.eql(u8, t.name, target)) {
            return @intCast(i);
        }
    }
    return -1;
}

pub export fn o5s_host_tag_count(h: i64) usize {
    const prog = progGet(h) orelse return 0;
    return prog.host_tags.len;
}

pub export fn o5s_host_tag_name(h: i64, host_idx: usize, out_buf: [*]u8, max_buf: usize) usize {
    const prog = progGet(h) orelse return 0;
    if (host_idx >= prog.host_tags.len) return 0;
    const name = prog.host_tags[host_idx];
    const len = @min(name.len, max_buf);
    @memcpy(out_buf[0..len], name[0..len]);
    return len;
}

pub export fn o5s_reset_state(h: i64) void {
    const prog = progGet(h) orelse return;
    prog.resetState();
}

/// Drain the Dbg.out buffer: copy up to max_buf bytes out and clear it.
/// Returns bytes copied.
pub export fn o5s_dbg_take(out_buf: [*]u8, max_buf: usize) usize {
    return vm.dbgTake(out_buf[0..max_buf]);
}

/// Feed the Dbg.in slot (truncated to 256B). Returns bytes stored.
pub export fn o5s_dbg_feed(in_ptr: [*]const u8, in_len: usize) usize {
    return vm.dbgFeed(in_ptr[0..in_len]);
}

/// Seed the Rng state (0 selects the default seed).
pub export fn o5s_rng_seed(seed: u64) void {
    vm.rngSeed(seed);
}
