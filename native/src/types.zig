const std = @import("std");

pub const ValueType = enum(u8) {
    num = 0,
    str = 1,
};

pub const Value = extern struct {
    num: f64 = 0.0,
    str_ptr: ?[*]const u8 = null,
    str_len: u32 = 0,
    val_type: ValueType = .num,
    _pad: [3]u8 = [_]u8{ 0, 0, 0 },

    pub fn fromNum(n: f64) Value {
        return .{
            .num = n,
            .str_ptr = null,
            .str_len = 0,
            .val_type = .num,
        };
    }

    pub fn fromStr(s: []const u8) Value {
        return .{
            .num = 0.0,
            .str_ptr = s.ptr,
            .str_len = @intCast(s.len),
            .val_type = .str,
        };
    }

    pub fn isTruthy(self: Value) bool {
        return switch (self.val_type) {
            .num => self.num != 0.0 and !std.math.isNan(self.num),
            .str => self.str_len > 0,
        };
    }

    pub fn toSlice(self: Value) []const u8 {
        if (self.val_type == .str and self.str_ptr != null and self.str_len > 0) {
            return self.str_ptr.?[0..self.str_len];
        }
        return "";
    }
};

pub const O5Result = extern struct {
    num: f64 = 0.0,
    str_ptr: ?[*]const u8 = null,
    str_len: u32 = 0,
    val_type: u8 = 0,
    _pad: [3]u8 = [_]u8{ 0, 0, 0 },
};

/// One host tag value. Same layout as a result; unlike Value, `val_type` comes
/// from outside and may hold any byte.
pub const O5HostValue = O5Result;

/// What a host tag or a script tag is known to hold before it runs.
pub const StaticType = enum(u8) {
    num = 0,
    str = 1,
    /// Either one, decided per run.
    dynamic = 2,

    pub fn fromCode(code: u8) StaticType {
        return switch (code) {
            0 => .num,
            1 => .str,
            else => .dynamic,
        };
    }

    pub fn accepts(self: StaticType, t: ValueType) bool {
        return switch (self) {
            .num => t == .num,
            .str => t == .str,
            .dynamic => true,
        };
    }
};

pub const max_host_tags: usize = 128;

pub const max_str_len: usize = 256;

pub const OpCode = enum(u8) {
    nop = 0,
    push_num,
    push_0,
    push_1,
    push_str,
    pop,
    dup,

    load_local,
    store_local,
    load_state,
    store_state,
    load_host,

    check_bounds,
    load_local_elem,
    store_local_elem,
    load_state_elem,
    store_state_elem,

    add,
    sub,
    mul,
    div,
    mod,
    neg,

    bit_and,
    bit_or,
    bit_xor,
    bit_not,
    shl,
    shr,

    eq,
    ne,
    lt,
    le,
    gt,
    ge,

    lnot,

    jmp,
    jmp_if_zero,
    jmp_if_nonzero,

    call_builtin,
    call,
    ret,
    halt,
    loop_step,
    add_local,
    inc_local,
    dec_local,
    table_jmp,

    // Superinstructions written by vm.fuse over an op and the next one(s). The
    // fused-over ops stay in place, so jumps into them still work unchanged.
    add_k, // push K; add
    sub_k, // push K; sub
    mul_k, // push K; mul
    div_k, // push K; div
    lt_jz, // lt; jmp_if_zero T
    le_jz,
    gt_jz,
    ge_jz,
    lt_k_jz, // push K; lt; jmp_if_zero T
    le_k_jz,
    gt_k_jz,
    ge_k_jz,
    load_local2, // load_local A; load_local B
};

pub const Op = extern struct {
    code: OpCode,
    // Facts for the JIT; the interpreter ignores them.
    /// Declared type of the value a load reads. Unchecked parameters can break
    /// it, so it is a guess to guard, not a promise.
    hint: Hint = .none,
    /// On the push of a struct reference: slots the struct spans.
    ref_slots: u8 = 0,
    _pad: u8 = 0,
    /// On array element ops: elements in the array. 0 marks an access through
    /// a struct reference.
    extent: u32 = 0,
    arg: i64 = 0,
};

pub const Hint = enum(u8) { none, num, str };

pub const Builtin = enum(u8) {
    sin = 0,
    cos = 1,
    tan = 2,
    asin = 3,
    acos = 4,
    atan = 5,
    atan2 = 6,
    sqrt = 7,
    abs = 8,
    floor = 9,
    ceil = 10,
    round = 11,
    min = 12,
    max = 13,
    clamp = 14,
    lerp = 15,
    pow = 16,
    log = 17,
    exp = 18,
    dbg_out = 19,
    dbg_in = 20,
    fmt = 21,
    rng_next = 22,
    rng_range = 23,
    rng_seed = 24,
    str_len = 25,
    str_sub = 26,
    str_find = 27,
    str_num = 28,
    hsh_fnv = 29,
    nos_per = 30,
    nos_per2 = 31,
    dbg_asr = 32,
    // Not callable from scripts: the exclusive limit of a `..=` loop.
    next_up = 33,
};

pub const TagDef = struct {
    name: []const u8,
    entry_ip: usize,
    result_type: StaticType = .dynamic,
    // Bit i: a run may read host tag i.
    host_use: u128 = 0,
};

pub const FuncDef = struct {
    name: []const u8,
    entry_ip: usize,
    param_count: usize,
};
