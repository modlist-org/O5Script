//! Compiled code against the interpreter: same results, errors, state, output
//! and random numbers, whatever the step limit.
const std = @import("std");
const compiler = @import("compiler.zig");
const vm = @import("vm.zig");
const types = @import("types.zig");
const jit = @import("jit.zig");
const regression = @import("regression_test.zig");

const Host = types.O5HostValue;

const scripts = regression.corpus ++ [_][]const u8{
    "let s = 0; let k = 3; lop |i| 0..40 { if i % 3 == 0 { s += i * k; } lf i > 20 && i < 30 { s -= 1; skp; } el { s += 0.5; } if s > #A { out; } } s",
    "fun g(a, b: num): num => a * b - (a > b ? 1 : b); fun f(a: num, b: num): num { let t = g(a, b) + g(b, a); ret t / 2; } let s = 0; lop |i| 12 { s += f(i, #A) + f(s, i); } s",
    "fun ack(m: num, n: num): num { if m == 0 { ret n + 1; } if n == 0 { ret ack(m - 1, 1); } ret ack(m - 1, ack(m, n - 1)); } ack(2, #A) + ack(1, 2)",
    "fun even(n: num): num { if n == 0 { ret 1; } ret odd(n - 1); } fun odd(n: num): num { if n == 0 { ret 0; } ret even(n - 1); } even(#A) + even(20) * 2",
    "con M = @(\"std.mat\"); let a = #A / 3; M.round(a * 10) / 10 + M.min(a, #B) * M.max(#B, a) - M.clamp(a, -1, #B) + M.abs(-a) + M.floor(a) % 7 + M.ceil(#B) + M.lerp(a, 5, 0.25) + M.sqrt(M.pow(a, 2)) + M.sin(a) * M.atan2(a, #B)",
    "con R = @(\"std.rng\"); sta h: [8]num; sta n = 0; let r = R.next(); h[n % 8] = r + #A; n += 1; let m = 0; lop |v, i| h { m = m > v * i ? m : v * i; } m + R.range(1, #B)",
    "con D = @(\"std.dbg\"); sta s = \"x\"; lop |i| 0..6 { s += i; if i % 2 == 0 { D.out(s); } } s = s == \"x012345\" ? s : \"y\"; D.out(#A); s + #B",
    "sta a: [4]num; sta b = 1; tag T => { a[1] = a[0] + b; b *= -1; a[1] }; tag U => { a[0] += #A; \"{a[0]}/{b}\" }; let x = a[#B % 4]; x < 0 || !x && b > 0 ? a[2] : a[3] - 1",
    "stu V { x: num, y: num, dot(o: V): num => slf.x * o.x + slf.y * o.y, len2(): num => slf.dot(slf), } let v = V{ x: #A, y: 2 }; let w = V{ x: 1, y: #B }; let s = 0; lop 5 { s += v.dot(w) - w.len2(); v.x += 0.5; w.y = v.x; } s",
    "let g = [[0, 1, 0], [1, 1, 0], [0, 0, 1]]; let n = 0; lop |y| 3 { lop |x| 3 { lop |d| 0..=2 { let q = (x + d) % 3; if g[y][q] == 1 { n += d; } el { g[y][q] = n & 1; } } } } n * 100 + g[2][1] + g[0][0]",
    "let zx = 0; let zy = 0; let n = 0; lop 30 { let t = zx * zx - zy * zy - #A; zy = 2 * zx * zy + 0.65; zx = t; if zx * zx + zy * zy > 4 { out; } n += 1; } n",
    "let t = 0; let i = 0; $l i += 1; jmp i % 5 { 0: t += 1; 1: t += 10; 2: t += 20; 3: t -= i; _: t = t ^ 3; } if i < 25 { go $l; } t + (i >> 1) + (~i & 6)",
    "let a = #A; let b = #B; (a == b) + (a != b) * 2 + (a < b) * 4 + (a <= b) * 8 + (a > b) * 16 + (a >= b) * 32 + (!a) * 64 + (a && b ? 128 : 0) + (a || b ? 256 : 0) + (-a % b) + (a | 0)",
    // Locals change while an operand that read them still waits.
    "let a = #A; let b = #B; let s = 0; lop |i| 5 { s += a + b * jmp i { 0 => 1, 1..=3 => { a = b * i + 1; b += a; a } _ => { a -= 1; b = a; s * a } }; } s + a - b",
    "fun pick(a, b): num { let r = 0; if a == b { r = 1; } if a { r += 2; } if a + b { r += 4; } ret r; } pick(#A, #B) + pick(\"\", #B) + pick(#A, \"q\")",
};

fn sameNum(a: f64, b: f64) bool {
    return @as(u64, @bitCast(a)) == @as(u64, @bitCast(b)) or (std.math.isNan(a) and std.math.isNan(b));
}

fn same(a: types.Value, b: types.Value) bool {
    if (a.val_type != b.val_type) return false;
    return if (a.val_type == .num) sameNum(a.num, b.num) else std.mem.eql(u8, a.toSlice(), b.toSlice());
}

const Outcome = struct {
    value: vm.EvalError!types.Value,
    text: [types.max_str_len]u8 = undefined,
    out: [types.max_str_len]u8 = undefined,
    out_len: usize = 0,
    rng: u64 = 0,

    fn of(self: *Outcome, prog: *vm.Prog, entry: usize, host: []const Host, as_nums: bool, seed: u64) void {
        vm.rngSeed(seed);
        _ = vm.dbgFeed("7");
        var nums: [4]f64 = undefined;
        for (host, 0..) |h, i| nums[i] = h.num;
        self.value = if (as_nums) vm.run(prog, entry, nums[0..host.len]) else vm.runValues(prog, entry, host);
        if (self.value) |*v| {
            // The next run reuses the memory behind a string.
            const text = v.toSlice();
            @memcpy(self.text[0..text.len], text);
            if (v.val_type == .str) v.str_ptr = &self.text;
        } else |_| {}
        self.out_len = vm.dbgTake(&self.out);
        self.rng = vm.rngPeek();
    }

    fn expectSame(a: *const Outcome, b: *const Outcome) !void {
        if (a.value) |v| {
            const w = b.value catch |err| {
                std.debug.print("interpreter: {any}, compiled: {}\n", .{ v.num, err });
                return error.Different;
            };
            if (!same(v, w)) {
                std.debug.print("interpreter: {d} '{s}', compiled: {d} '{s}'\n", .{ v.num, v.toSlice(), w.num, w.toSlice() });
                return error.Different;
            }
        } else |err| {
            if (b.value) |w| {
                std.debug.print("interpreter: {}, compiled: {d} '{s}'\n", .{ err, w.num, w.toSlice() });
                return error.Different;
            } else |other| if (err != other) {
                std.debug.print("interpreter: {}, compiled: {}\n", .{ err, other });
                return error.Different;
            }
        }
        if (!std.mem.eql(u8, a.out[0..a.out_len], b.out[0..b.out_len])) return error.DifferentOutput;
        if (a.rng != b.rng) return error.DifferentRandom;
    }
};

const Stats = struct { programs: usize = 0, compiled: usize = 0, runs: usize = 0 };

/// Runs `src` through both engines with random inputs and limits. `typed`: host
/// tags may hold strings.
fn check(rnd: std.Random, src: []const u8, typed: bool, stats: *Stats) !void {
    const specials = [_]f64{ 0, -0.0, 1, 2, 3, 7, 10, -1, 0.5, 2.5, -3.75, 97.53, 1e9, 4294967296, 1e300, -1e300, 5e-324, std.math.inf(f64), -std.math.inf(f64), std.math.nan(f64) };
    const texts = [_][]const u8{ "", "a", "12.5", "h\u{00e9}llo" };
    const host_types = [_]u8{ if (typed) rnd.uintLessThan(u8, 3) else 0, if (typed) rnd.uintLessThan(u8, 3) else 0, 0 };
    const gpa = std.testing.allocator;
    const plain = compiler.compileTyped(src, gpa, &host_types) catch return;
    defer plain.deinit();
    const fast = try compiler.compileTyped(src, gpa, &host_types);
    defer fast.deinit();
    plain.runs = jit.refused;
    stats.programs += 1;

    for (0..6) |round| {
        const limit: usize = if (rnd.uintLessThan(u8, 3) == 0) rnd.uintLessThan(usize, 300) else 3000;
        plain.step_limit = limit;
        fast.step_limit = limit;
        const pick = rnd.uintLessThan(usize, plain.tags.len + 1);
        const entry = if (pick == plain.tags.len) 0 else plain.tags[pick].entry_ip;
        var host: [3]Host = undefined;
        for (&host, host_types) |*h, t| {
            // Now and then a value the declared type does not allow.
            const text = if (rnd.uintLessThan(u8, 20) == 0) rnd.boolean() else t == 1 or (t == 2 and rnd.boolean());
            const s = texts[rnd.uintLessThan(usize, texts.len)];
            h.* = if (text) .{ .str_ptr = s.ptr, .str_len = @intCast(s.len), .val_type = 1 } else .{ .num = specials[rnd.uintLessThan(usize, specials.len)] };
        }
        const count: usize = if (rnd.uintLessThan(u8, 8) == 0) rnd.uintLessThan(usize, 3) else 3;
        const as_nums = !typed and rnd.boolean();
        const seed = rnd.int(u64);
        var a: Outcome = undefined;
        var b: Outcome = undefined;
        a.of(plain, entry, host[0..count], as_nums, seed);
        b.of(fast, entry, host[0..count], as_nums, seed);
        stats.runs += 1;
        errdefer std.debug.print("round {d}, entry {d}, limit {d}, types {any}, host {d} {d}\n{s}\n", .{ round, entry, limit, host_types, host[0].num, host[1].num, src });
        try a.expectSame(&b);
        for (plain.state_slots, fast.state_slots, 0..) |x, y, i| if (!same(x, y)) {
            std.debug.print("state {d}: interpreter {d} '{s}', compiled {d} '{s}'\n", .{ i, x.num, x.toSlice(), y.num, y.toSlice() });
            return error.DifferentState;
        };
    }
    if (fast.jit_code != null) stats.compiled += 1;
}

/// Writes random programs that need many registers at once: more locals than
/// there are, deep expressions, calls in the middle of both.
const Writer = struct {
    rnd: std.Random,
    buf: [8192]u8 = undefined,
    len: usize = 0,
    /// Names in scope are v0.., and p0.. inside a function.
    vars: usize = 0,
    params: usize = 0,
    funcs: usize = 0,
    loops: usize = 0,
    in_func: bool = false,

    fn put(w: *Writer, comptime fmt: []const u8, args: anytype) void {
        const out = std.fmt.bufPrint(w.buf[w.len..], fmt, args) catch return;
        w.len += out.len;
    }

    fn below(w: *Writer, n: usize) usize {
        return w.rnd.uintLessThan(usize, n);
    }

    fn leaf(w: *Writer) void {
        switch (w.below(8)) {
            0 => w.put("{d}", .{w.below(5)}),
            1 => w.put("{d}.{d}", .{ w.below(20), w.below(100) }),
            2 => w.put("{s}", .{([_][]const u8{ "#A", "#B", "#C" })[w.below(3)]}),
            3 => w.put("s{d}", .{w.below(3)}),
            4 => w.put("arr[{d}]", .{w.below(4)}),
            5 => if (w.loops > 0) w.put("i{d}", .{w.below(w.loops)}) else w.put("1", .{}),
            else => if (w.params > 0 and w.rnd.boolean()) w.put("p{d}", .{w.below(w.params)}) else if (w.vars > 0) w.put("v{d}", .{w.below(w.vars)}) else w.put("3", .{}),
        }
    }

    fn expr(w: *Writer, depth: usize) void {
        if (depth == 0 or w.below(6) == 0) return w.leaf();
        switch (w.below(20)) {
            0...10 => {
                const ops = [_][]const u8{ "+", "-", "*", "/", "%", "+", "-", "*", "<", "<=", ">", ">=", "==", "!=", "&&", "||", "&", "|", "^", "<<", ">>" };
                w.put("(", .{});
                // Leaning right keeps the most operands waiting.
                w.expr(if (w.below(3) == 0) depth - 1 else 0);
                w.put(" {s} ", .{ops[w.below(ops.len)]});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            11 => {
                w.put("(-", .{});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            12 => {
                w.put("(!", .{});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            13 => {
                w.put("(", .{});
                w.expr(depth - 1);
                w.put(" ? ", .{});
                w.expr(depth - 1);
                w.put(" : ", .{});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            14 => {
                w.put("M.{s}(", .{([_][]const u8{ "sin", "abs", "floor", "ceil", "round", "sqrt", "exp" })[w.below(7)]});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            15 => {
                w.put("M.{s}(", .{([_][]const u8{ "min", "max", "pow", "atan2" })[w.below(4)]});
                w.expr(depth - 1);
                w.put(", ", .{});
                w.expr(depth - 1);
                w.put(")", .{});
            },
            16 => {
                w.put("M.{s}(", .{([_][]const u8{ "clamp", "lerp" })[w.below(2)]});
                for (0..3) |i| {
                    if (i > 0) w.put(", ", .{});
                    w.expr(depth - 1);
                }
                w.put(")", .{});
            },
            17 => {
                w.put("arr[M.abs(", .{});
                w.expr(depth - 1);
                w.put(") % 4]", .{});
            },
            18 => w.put("R.next()", .{}),
            else => if (w.funcs > 0) {
                w.put("f{d}(", .{w.below(w.funcs)});
                for (0..3) |i| {
                    if (i > 0) w.put(", ", .{});
                    w.expr(depth - 1);
                }
                w.put(")", .{});
            } else w.leaf(),
        }
    }

    fn statement(w: *Writer, depth: usize) void {
        switch (w.below(if (depth == 0) 5 else 8)) {
            0, 1 => if (w.vars > 0) {
                w.put("v{d} {s} ", .{ w.below(w.vars), ([_][]const u8{ "=", "+=", "-=", "*=" })[w.below(4)] });
                w.expr(4);
                w.put("; ", .{});
            },
            2 => {
                w.put("s{d} {s} ", .{ w.below(3), ([_][]const u8{ "=", "+=", "-=" })[w.below(3)] });
                w.expr(3);
                w.put("; ", .{});
            },
            3 => {
                w.put("arr[M.abs(M.floor(", .{});
                w.expr(2);
                w.put(")) % 4] = ", .{});
                w.expr(3);
                w.put("; ", .{});
            },
            4 => {
                w.put("txt = \"{{", .{});
                w.leaf();
                w.put("}}:\" + ", .{});
                w.leaf();
                w.put("; ", .{});
            },
            5, 6 => {
                w.put("if ", .{});
                w.expr(3);
                w.put(" {{ ", .{});
                w.block(depth - 1);
                w.put("}} ", .{});
                if (w.rnd.boolean()) {
                    w.put("el {{ ", .{});
                    w.block(depth - 1);
                    w.put("}} ", .{});
                }
            },
            else => {
                w.put("lop |i{d}| {d} {{ ", .{ w.loops, 1 + w.below(5) });
                w.loops += 1;
                w.block(depth - 1);
                w.loops -= 1;
                w.put("}} ", .{});
            },
        }
    }

    fn block(w: *Writer, depth: usize) void {
        for (0..1 + w.below(3)) |_| w.statement(depth);
    }

    fn program(w: *Writer) []const u8 {
        w.put("con M = @(\"std.mat\"); con R = @(\"std.rng\"); sta s0 = 1; sta s1 = 0; sta s2 = 5; sta arr: [4]num; sta txt = \"\"; ", .{});
        for (0..w.below(4)) |f| {
            const recurses = w.below(3) == 0;
            w.put("fun f{d}(p0: num, p1, p2: num): num {{ ", .{f});
            w.params = 3;
            w.vars = 0;
            // Big frames reach the locals limit, small ones the call limit.
            if (recurses and w.rnd.boolean()) w.put("let big: [{d}]num; big[1] = p0; ", .{1 + w.below(60)});
            w.locals(w.below(4));
            if (recurses) {
                w.put("if p0 > 0 {{ ret ", .{});
                w.expr(2);
                // Enough waiting operands to fill the stack before the calls run out.
                const deep = w.rnd.boolean();
                w.put(" + (1 + (2 - {s}f{d}(p0 - 1, p2, p1){s})); }} ", .{ if (deep) "(3 * (4 + (5 - " else "", f, if (deep) ")))" else "" });
            }
            w.block(1);
            w.put("ret ", .{});
            w.expr(3);
            w.put("; }} ", .{});
            w.funcs = f + 1;
        }
        w.params = 0;
        w.vars = 0;
        w.locals(w.below(16));
        for (0..1 + w.below(5)) |_| w.statement(2);
        for (0..w.vars) |i| w.put("v{d} + ", .{i});
        w.expr(7);
        return w.buf[0..w.len];
    }

    fn locals(w: *Writer, count: usize) void {
        for (0..count) |i| {
            w.put("let v{d} = ", .{i});
            w.expr(2);
            w.put("; ", .{});
            w.vars = i + 1;
        }
    }
};

/// The step limit cuts a run at every single op once.
fn checkEveryLimit(src: []const u8) !void {
    const gpa = std.testing.allocator;
    const host = [_]Host{ .{ .num = 3 }, .{ .num = 1.5 } };
    var limit: usize = 1;
    while (limit < 1500) : (limit += 1) {
        const plain = try compiler.compileSource(src, gpa);
        defer plain.deinit();
        const fast = try compiler.compileSource(src, gpa);
        defer fast.deinit();
        plain.runs = jit.refused;
        plain.step_limit = limit;
        fast.step_limit = limit;
        var a: Outcome = undefined;
        var b: Outcome = undefined;
        a.of(plain, 0, &host, false, 1);
        b.of(fast, 0, &host, false, 1);
        errdefer std.debug.print("limit {d}\n{s}\n", .{ limit, src });
        try a.expectSame(&b);
        for (plain.state_slots, fast.state_slots) |x, y| if (!same(x, y)) return error.DifferentState;
        if (a.value) |_| return else |err| if (err != error.StepLimitExceeded) return;
    }
}

test "compiled code stops at the same step as the interpreter" {
    for (scripts) |src| try checkEveryLimit(src);
}

test "every script of the corpus compiles" {
    var bad: usize = 0;
    for (scripts) |src| {
        const prog = compiler.compileSource(src, std.testing.allocator) catch |err| {
            std.debug.print("{}: line {d}: {s}\n", .{ err, compiler.last_diagnostic.line, src });
            bad += 1;
            continue;
        };
        prog.deinit();
    }
    try std.testing.expectEqual(0, bad);
}

test "fuzz: compiled code matches the interpreter" {
    var prng = std.Random.DefaultPrng.init(if (std.c.getenv("O5_SEED")) |s| try std.fmt.parseInt(u64, std.mem.span(s), 10) else 0x05C21A);
    const rnd = prng.random();
    const count = if (std.c.getenv("O5_FUZZ")) |s| try std.fmt.parseInt(usize, std.mem.span(s), 10) else 20000;
    var stats = Stats{};
    var buf: [1024]u8 = undefined;
    for (scripts) |src| for (0..20) |_| try check(rnd, src, rnd.boolean(), &stats);
    if (jit.supported) try std.testing.expect(stats.compiled * 10 > stats.programs * 8);
    for (0..count) |_| try check(rnd, regression.mutant(rnd, &scripts, &buf), rnd.boolean(), &stats);
    var written = Stats{};
    for (0..count / 4) |_| {
        var w = Writer{ .rnd = rnd };
        try check(rnd, w.program(), rnd.uintLessThan(u8, 4) == 0, &written);
    }
    try std.testing.expect(written.programs > count / 8);
    if (std.c.getenv("O5_FUZZ") != null) std.debug.print("mutated {any}\nwritten {any}\n", .{ stats, written });
}
