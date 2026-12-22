const std = @import("std");
const compiler = @import("compiler.zig");
const vm = @import("vm.zig");
const jit = @import("jit.zig");
const root = @import("root.zig");
const types = @import("types.zig");

// zig build bench: ns per run for HUD-style workloads. Set O5_BENCH to a
// substring to run matching cases only.
// Each case asserts its result so a faster-but-wrong VM can't pass.
const Want = union(enum) { num: f64, str: []const u8 };

const Case = struct {
    name: []const u8,
    src: []const u8,
    host: []const f64 = &.{},
    want: Want,
    // Loop iterations, calls or elements per run, for the ns/op column.
    ops: usize = 1,
};

const cases = [_]Case{
    // Trivial host expressions
    .{ .name = "host_expr", .src = "#Acc * 2 + #Combo / 10", .host = &.{ 97.5, 40 }, .want = .{ .num = 199 } },
    .{ .name = "host_ternary", .src = "#Bpm > 300 ? 1 : #Bpm > 200 ? 2 : #Bpm > 100 ? 3 : 4", .host = &.{180}, .want = .{ .num = 3 } },
    .{ .name = "host_smooth", .src =
    \\con M = @("std.mat"); sta v = 0;
    \\v = M.lerp(v, #T, 0); M.clamp(M.round(v + #T * 100) / 100, 0, 1)
    , .host = &.{0.756}, .want = .{ .num = 0.76 } },
    // Tight numeric loops
    .{ .name = "loop_10k", .src =
    \\let s = 0;
    \\lop |i| 0..10000 { s += i * 2 - 1; }
    \\s
    , .want = .{ .num = 99980000 }, .ops = 10_000 },
    .{ .name = "loop_branch_10k", .src =
    \\let s = 0;
    \\lop |i| 10000 { if i % 3 == 0 { s += i; } lf i > 5000 && i < 9000 { s -= 1; } el { s += 0.5; } }
    \\s
    , .want = .{ .num = 16667667 }, .ops = 10_000 },
    .{ .name = "mandel_64", .src =
    \\let zx = 0; let zy = 0; let n = 0;
    \\lop 64 {
    \\    let t = zx * zx - zy * zy - 0.1;
    \\    zy = 2 * zx * zy + 0.65;
    \\    zx = t;
    \\    if zx * zx + zy * zy > 4 { out; }
    \\    n += 1;
    \\}
    \\n
    , .want = .{ .num = 64 }, .ops = 64 },
    // Calls
    .{ .name = "fib_20", .src =
    \\fun fib(n: num): num {
    \\    if n < 2 { ret n; }
    \\    ret fib(n - 1) + fib(n - 2);
    \\}
    \\fib(20)
    , .want = .{ .num = 6765 }, .ops = 21_891 },
    .{ .name = "call_leaf_5k", .src =
    \\fun ease(t, k) => t * t * (3 - 2 * t) * k;
    \\let s = 0;
    \\lop |i| 5000 { s += ease(i / 5000, 2); }
    \\s > 4998 && s < 5000
    , .want = .{ .num = 1 }, .ops = 5_000 },
    // Arrays and structs
    .{ .name = "struct_method_5k", .src =
    \\stu Counter {
    \\    val: num,
    \\    step: num,
    \\    add() { slf.val += slf.step; },
    \\}
    \\let c = Counter { val: 0, step: 3 };
    \\lop 5000 { c.add(); }
    \\c.val
    , .want = .{ .num = 15000 }, .ops = 5_000 },
    .{ .name = "array_sum_16x100", .src =
    \\let a = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16];
    \\let s = 0;
    \\lop 100 { lop |i| 16 { s += a[i]; } }
    \\s
    , .want = .{ .num = 13600 }, .ops = 1_600 },
    .{ .name = "ring_buffer_60", .src =
    \\sta buf: [60]num; sta at = 0; let s = 0;
    \\buf[at] = #V; at = (at + 1) % 60;
    \\lop |v| buf { s += v; }
    \\s * 0
    , .host = &.{2}, .want = .{ .num = 0 }, .ops = 60 },
    // Strings
    .{ .name = "fmt_str", .src =
    \\con Fmt = @("std.fmt");
    \\Fmt.f("{{}} / {{}}", #Acc, #Combo) + "!"
    , .host = &.{ 97.5, 40 }, .want = .{ .str = "97.5 / 40!" } },
    .{ .name = "interpolate", .src = "\"BPM {#Bpm} | {#Acc}% | x{#Combo}\"", .host = &.{ 180, 97.53, 1234 }, .want = .{ .str = "BPM 180 | 97.53% | x1234" } },
    .{ .name = "grade_label", .src =
    \\"[{jmp #Acc { 100 => \"PP\", 90..100 => \"S\", 80..90 => \"A\", _ => \"F\" }}]"
    , .host = &.{95.25}, .want = .{ .str = "[S]" } },
};

fn nowNs() u64 {
    var ts: std.c.timespec = undefined;
    _ = std.c.clock_gettime(.MONOTONIC, &ts);
    return @as(u64, @intCast(ts.sec)) * std.time.ns_per_s + @as(u64, @intCast(ts.nsec));
}

/// Best ns per call over several samples of about 20 ms each.
fn measure(ctx: anytype, comptime f: fn (@TypeOf(ctx)) void) f64 {
    var runs: usize = 1;
    while (true) : (runs *= 2) {
        const start = nowNs();
        for (0..runs) |_| f(ctx);
        if (nowNs() - start > 5 * std.time.ns_per_ms) break;
    }
    runs *= 4;
    var best: u64 = std.math.maxInt(u64);
    for (0..9) |_| {
        const start = nowNs();
        for (0..runs) |_| f(ctx);
        best = @min(best, nowNs() - start);
    }
    return @as(f64, @floatFromInt(best)) / @as(f64, @floatFromInt(runs));
}

fn report(name: []const u8, ns: f64, ops: usize) void {
    std.debug.print("{s:<20} {d:>12.1} ns/run {d:>9.3} ns/op {d:>14.0} runs/s\n", .{ name, ns, ns / @as(f64, @floatFromInt(ops)), 1e9 / ns });
}

fn selected(name: []const u8) bool {
    const filter = std.c.getenv("O5_BENCH") orelse return true;
    return std.mem.indexOf(u8, name, std.mem.span(filter)) != null;
}

pub fn main() !void {
    const allocator = std.heap.c_allocator;
    for (cases) |c| {
        if (!selected(c.name)) continue;
        const prog = try compiler.compileSource(c.src, allocator);
        defer prog.deinit();
        for (0..3) |_| {
            const got = try vm.run(prog, 0, c.host);
            const ok = switch (c.want) {
                .num => |n| got.val_type == .num and got.num == n,
                .str => |s| std.mem.eql(u8, got.toSlice(), s),
            };
            if (!ok) {
                std.debug.print("{s}: WRONG result {d} '{s}'\n", .{ c.name, got.num, got.toSlice() });
                return error.WrongResult;
            }
        }
        const Run = struct {
            prog: *vm.Prog,
            host: []const f64,
            fn once(self: @This()) void {
                std.mem.doNotOptimizeAway(vm.run(self.prog, 0, self.host) catch unreachable);
            }
        };
        report(c.name, measure(Run{ .prog = prog, .host = c.host }, Run.once), c.ops);
    }

    // The exported entry points a host calls every frame.
    const src = "tag N => #Bpm * 2 + 1; tag S => \"{#Title} @ {#Bpm}\"; 0";
    const h = root.o5s_compile(src, src.len, &.{ 0, 1 }, 2);
    if (h == 0) return error.CompileFailed;
    defer root.o5s_free(h);
    const title = "Song Title";
    const Abi = struct {
        h: i64,
        tag: usize,
        host: [2]types.O5HostValue,
        fn once(self: *const @This()) void {
            var res: types.O5Result = undefined;
            if (root.o5s_run_tag_values(self.h, self.tag, &self.host, 2, &res) != 0) unreachable;
            std.mem.doNotOptimizeAway(res);
        }
    };
    for ([_][]const u8{ "abi_tag_num", "abi_tag_str" }, 0..) |name, tag| {
        if (!selected(name)) continue;
        const abi = Abi{ .h = h, .tag = tag, .host = .{ .{ .num = 180 }, .{ .str_ptr = title, .str_len = title.len, .val_type = 1 } } };
        report(name, measure(&abi, Abi.once), 1);
    }

    if (selected("compile")) {
        const Compile = struct {
            fn once(s: []const u8) void {
                const prog = compiler.compileSource(s, std.heap.c_allocator) catch unreachable;
                _ = vm.run(prog, 0, &.{ 1, 2 }) catch unreachable;
                prog.deinit();
            }
        };
        const text: []const u8 = "sta n = 0; fun f(a: num): num { ret a * 2; } n += 1; \"{f(#Acc)} {#Combo} {n > 5 ? 1 : 0}\"";
        report("compile_first_run", measure(text, Compile.once), 1);

        // The one-time cost of turning a warm program into machine code.
        const Jit = struct {
            fn once(p: *vm.Prog) void {
                (jit.compile(p) orelse return).deinit();
            }
        };
        for ([_][]const u8{ "compile_jit_small", "compile_jit_loop" }, [_][]const u8{ text, cases[4].src }) |name, script| {
            const prog = try compiler.compileSource(script, allocator);
            defer prog.deinit();
            report(name, measure(prog, Jit.once), 1);
        }
    }
}
