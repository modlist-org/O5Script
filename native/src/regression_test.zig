const std = @import("std");
const compiler = @import("compiler.zig");
const vm = @import("vm.zig");
const types = @import("types.zig");

const Case = struct {
    src: []const u8,
    host: []const f64 = &.{},
    // Expected result of each consecutive run, rendered as text.
    want: []const []const u8,
    tag: ?usize = null,
};

fn render(buf: []u8, v: vm.Value) []const u8 {
    if (v.val_type == .str) return std.fmt.bufPrint(buf, "'{s}'", .{v.toSlice()}) catch unreachable;
    return std.fmt.bufPrint(buf, "{d}", .{v.num}) catch unreachable;
}

fn check(cases: []const Case) !void {
    for (cases) |c| {
        const prog = compiler.compileSource(c.src, std.testing.allocator) catch |err| {
            std.debug.print("{s}\n  failed to compile: {}\n", .{ c.src, err });
            return err;
        };
        defer prog.deinit();
        const entry = if (c.tag) |t| prog.tags[t].entry_ip else 0;
        for (c.want, 0..) |want, i| {
            var buf: [512]u8 = undefined;
            const got = render(&buf, vm.run(prog, entry, c.host) catch |err| {
                std.debug.print("{s}\n  run {d} failed: {}\n", .{ c.src, i, err });
                return err;
            });
            std.testing.expectEqualStrings(want, got) catch |err| {
                std.debug.print("{s}\n  run {d}\n", .{ c.src, i });
                return err;
            };
        }
    }
}

const Reject = struct { src: []const u8, err: anyerror };

fn reject(cases: []const Reject) !void {
    for (cases) |c| {
        if (compiler.compileSource(c.src, std.testing.allocator)) |prog| {
            prog.deinit();
            std.debug.print("{s}\n  compiled, expected {}\n", .{ c.src, c.err });
            return error.TestExpectedError;
        } else |err| {
            std.testing.expectEqual(c.err, @as(anyerror, err)) catch |e| {
                std.debug.print("{s}\n", .{c.src});
                return e;
            };
        }
    }
}

fn Rep(comptime s: []const u8, comptime n: usize) type {
    return struct {
        const text: [s.len * n]u8 = blk: {
            @setEvalBranchQuota(1000000);
            var out: [s.len * n]u8 = undefined;
            for (0..n) |i| @memcpy(out[i * s.len ..][0..s.len], s);
            break :blk out;
        };
    };
}

const point = "stu P { x: num, y: num }\n";
const boxed = "stu B { v: num, get(): num { ret slf.v; }, add(n: num) { slf.v += n; } }\n";

test "interpolation shares the enclosing scope" {
    try check(&.{
        .{ .src = "\"{#Aaa} {#Bbb}\"", .host = &.{ 1, 2 }, .want = &.{"'1 2'"} },
        .{ .src = "\"{1}{2}\"", .want = &.{"'12'"} },
        .{ .src = "\"{5}\" + 1", .want = &.{"'51'"} },
        .{ .src = point ++ "let p = P{x:1,y:2}; \"v={p.x}\"", .want = &.{"'v=1'"} },
        .{ .src = "enm C { A = 3 } \"v={C.A}\"", .want = &.{"'v=3'"} },
        .{ .src = "stu S { x: num, t(): str { ret \"x={slf.x}\"; } } let s = S{x:4}; s.t()", .want = &.{"'x=4'"} },
        .{ .src = "let a = \"{foo(1)} {bar(2)}\"; fun foo(x) => x; fun bar(x) => x * 2; a", .want = &.{"'1 4'"} },
        .{ .src = "let m = 1; \"{m == 1 ? \\\"on\\\" : \\\"off\\\"}\"", .want = &.{"'on'"} },
        .{ .src = "\"{{ let s = 0; lop |i| 4 {{ s += i; }} s }}\"", .want = &.{"'{ let s = 0; lop |i| 4 { s += i; } s }'"} },
        .{ .src = "\"{ { let s = 0; lop |i| 4 { s += i; } s } }\"", .want = &.{"'6'"} },
        .{ .src = "sta n = 7; fun f() { sta n = 1; n += 1; ret n; } f(); \"{n}\"", .want = &.{"'7'"} },
        .{ .src = "\"{" ++ Rep("1+", 200).text ++ "1}\"", .want = &.{"'201'"} },
    });
    const prog = try compiler.compileSource("\"{#Aaa} {#Bbb}\"", std.testing.allocator);
    defer prog.deinit();
    try std.testing.expectEqualStrings("Aaa", prog.host_tags[0]);
    try std.testing.expectEqualStrings("Bbb", prog.host_tags[1]);
    try reject(&.{
        .{ .src = "\"{1 2}\"", .err = error.SyntaxError },
        .{ .src = "\"{1\"", .err = error.SyntaxError },
    });
}

test "sta keeps strings, arrays and computed initializers across runs" {
    try check(&.{
        .{ .src = "sta s = \"\"; s = s + \"x\"; let q = \"zz\" + 1; s", .want = &.{ "'x'", "'xx'", "'xxx'", "'xxxx'" } },
        .{ .src = "sta a = \"1\"; sta b = \"2\"; let t = a; a = b + \"\"; b = t + \"\"; a + b", .want = &.{ "'21'", "'12'", "'21'" } },
        .{ .src = "sta s = \"hi\"; s", .want = &.{ "'hi'", "'hi'" } },
        .{ .src = "sta s = 1 + 2; s += 1; s", .want = &.{ "4", "5", "6" } },
        .{ .src = "sta s = #A; s += 1; s", .host = &.{10}, .want = &.{ "11", "12", "13" } },
        .{ .src = "sta a = [0, 5]; a[0] += 1; a[0] * 10 + a[1]", .want = &.{ "15", "25", "35" } },
        .{ .src = "sta a = [#A, 5]; a[0] += 1; a[0] * 10 + a[1]", .host = &.{1}, .want = &.{ "25", "35" } },
        .{ .src = "sta a: [3]num; a[2] += 1; a[2]", .want = &.{ "1", "2" } },
        .{ .src = "sta a = [3, 5]; tag T => { a[0] += 1; a[0] }", .want = &.{ "4", "5" }, .tag = 0 },
        .{ .src = "stu S { n: num, t: str } sta s = S{ n: 2 * 3, t: \"q\" }; s.n += 1; s.t + s.n", .want = &.{ "'q7'", "'q8'" } },
    });
}

test "resetState restores string and computed initializers" {
    const prog = try compiler.compileSource("sta s = \"a\"; sta n = #N; s = s + \"b\"; n += 1; s + n", std.testing.allocator);
    defer prog.deinit();
    for (0..2) |_| {
        try std.testing.expectEqualStrings("ab6", (try vm.run(prog, 0, &.{5})).toSlice());
        try std.testing.expectEqualStrings("abb7", (try vm.run(prog, 0, &.{5})).toSlice());
        prog.resetState();
    }
}

test "string state survives the thread that wrote it" {
    const prog = try compiler.compileSource("sta s = \"\"; s = s + \"x\"; s", std.testing.allocator);
    defer prog.deinit();
    const Worker = struct {
        fn run(p: *vm.Prog) void {
            _ = vm.run(p, 0, &.{}) catch {};
        }
    };
    const t = try std.Thread.spawn(.{}, Worker.run, .{prog});
    t.join();
    try std.testing.expectEqualStrings("xx", (try vm.run(prog, 0, &.{})).toSlice());
}

test "string state written before a trap is still valid" {
    const prog = try compiler.compileSource("sta s = \"\"; s = s + \"x\"; let a = [1]; a[#I]; s", std.testing.allocator);
    defer prog.deinit();
    try std.testing.expectError(error.OutOfBounds, vm.run(prog, 0, &.{9}));
    try std.testing.expectEqualStrings("xx", (try vm.run(prog, 0, &.{0})).toSlice());
}

test "functions and tags cannot reach another frame" {
    try check(&.{
        .{ .src = "con K = 5; tag T => K * 2;", .want = &.{"10"}, .tag = 0 },
        .{ .src = "con K = 5; tag T => K;", .want = &.{"5"}, .tag = 0 },
        .{ .src = "con A = 2; con B = A * 3; fun f() => B; f()", .want = &.{"6"} },
        .{ .src = "con S = \"a\" + 1; tag T => { S + 2 }", .want = &.{"'a12'"}, .tag = 0 },
        .{ .src = "let x = 1; tag T => { let y = 7; y } x", .want = &.{"7"}, .tag = 0 },
    });
    try reject(&.{
        .{ .src = "let k = 5; tag T => k * 2;", .err = error.UndefinedVariable },
        .{ .src = "con k = #A; tag T => k * 2;", .err = error.UndefinedVariable },
        .{ .src = point ++ "let a = P{x:3,y:4}; fun f() { ret a.x; } f()", .err = error.UndefinedVariable },
        .{ .src = "let a = [1, 2]; fun f() { let q = 9; ret a[0]; } f()", .err = error.UndefinedVariable },
        .{ .src = "{ let a = [1, 2]; a[0]; } let x = 9; a[0]", .err = error.UndefinedVariable },
        .{ .src = "go $a; fun f() { $a ret 1; } 5", .err = error.UndefinedVariable },
        .{ .src = "con K = 1; fun f() { K = 2; ret 0; }", .err = error.CannotAssignToConstant },
        .{ .src = "lop 3 { fun f() { out; ret 0; } }", .err = error.BreakOutsideLoop },
    });
}

test "struct references resolve through parameters and temporaries" {
    try check(&.{
        .{ .src = point ++ "fun f(p: P) { let q = p; ret q.x * 10 + q.y; } let a = P{x:3,y:4}; let z = 1; f(a)", .want = &.{"34"} },
        .{ .src = point ++ "fun f(p: P) { let q = |p|; q.x += 1; ret q.x * 10 + p.x; } let z = 1; let a = P{x:3,y:4}; f(a)", .want = &.{"43"} },
        .{ .src = point ++ "fun f(p: P) { p = P{x:8,y:9}; ret 0; } let z = 1; let a = P{x:3,y:4}; f(a); a.x * 10 + a.y", .want = &.{"89"} },
        .{ .src = point ++ "fun f(p: P) { let q = P{x:1,y:1}; q.x += p.x; ret q.x; } let z = 1; let a = P{x:3,y:4}; f(a)", .want = &.{"4"} },
        .{ .src = point ++ "fun f(p: P) => g(p) + 1; fun g(p: P) => p.x * p.y; let z = 1; let a = P{x:3,y:4}; f(a)", .want = &.{"13"} },
        .{ .src = point ++ "stu L { pad: num, a: P } fun f(p: P) => p.x * 10 + p.y; let l = L{ pad: 7, a: P{x:1,y:2} }; f(l.a)", .want = &.{"12"} },
        .{ .src = point ++ "stu L { pad: num, a: P } let l = L{ pad: 7, a: P{x:1,y:2} }; let e = l.a; e.y = 9; l.a.y", .want = &.{"9"} },
        .{ .src = boxed ++ "sta s = B{v:5}; let p = B{v:1}; p.add(s.get()); p.v", .want = &.{"6"} },
        .{ .src = "stu D { x: num, d(o: D): num { ret slf.x - o.x; } } let a = D{x:9}; let b = D{x:4}; a.d(b)", .want = &.{"5"} },
        .{ .src = boxed ++ "fun f(con p: B) { p.get(); ret p.v; } let a = B{v:3}; f(a)", .want = &.{"3"} },
        .{ .src = "stu E { a: num, b: num } stu F { e: E, n: str, v: num } let f = F{ e: E{a:1,b:2}, n: \"q\", v: 3 }; f.v += f.e.b; f.v", .want = &.{"5"} },
    });
    try reject(&.{
        .{ .src = point ++ "stu Q { v: num } fun f(p: P) => p.y; let q = Q{v:1}; f(q)", .err = error.TypeMismatch },
        .{ .src = point ++ "f(1); fun f(p: P) => p.y;", .err = error.TypeMismatch },
        .{ .src = point ++ "fun f(p: P) => p.y; f(0/0)", .err = error.TypeMismatch },
        .{ .src = point ++ "let a = P{x:1,y:1}; let b = P{x:2,y:2}; let r = a; if #C { r = b; } r.x", .err = error.LifetimeError },
        .{ .src = point ++ "fun f(con p: P) { let q = p; q.x = 1; ret 0; }", .err = error.CannotAssignToConstant },
        .{ .src = "stu A { a: A }", .err = error.UnknownType },
    });
}

test "arrays index every dimension and keep elements contiguous" {
    try check(&.{
        .{ .src = "let a: [2][2][2]num = [[[1,2],[3,4]],[[5,6],[7,8]]]; a[0][1][1]*100 + a[1][1][0]*10 + a[1][0][1]", .want = &.{"476"} },
        .{ .src = "let a = [[[1,2],[3,4]],[[5,6],[7,8]]]; a[1][1][0] = 9; a[0][1][1]*100 + a[1][1][0]*10 + a[1][0].len", .want = &.{"492"} },
        .{ .src = boxed ++ "sta s = B{v:7}; let a = [s.get(), 5]; a[0] * 10 + a[1]", .want = &.{"75"} },
        .{ .src = "con a = [4, 5]; a[1]", .want = &.{"5"} },
    });
    try reject(&.{
        .{ .src = "let m = [[1, 2], [3, 4]]; m[0]", .err = error.DimensionMismatch },
        .{ .src = "let m = [[1, 2], 3];", .err = error.DimensionMismatch },
        .{ .src = "let m = [[1, 2], [3, 4]]; lop |r| m { r; }", .err = error.DimensionMismatch },
        .{ .src = "let a: [65536][65536]num; a[5][5]", .err = error.DimensionMismatch },
        .{ .src = "let a = [[[[[1]]]]];", .err = error.TooManyDimensions },
        .{ .src = "con a = [4, 5]; a[1] = 2;", .err = error.CannotAssignToConstant },
    });
}

test "branches and loops of any length stay linked" {
    comptime var chain: []const u8 = "let x = 18; let r = 0; if x == 0 { r = 100; } ";
    comptime var breaks: []const u8 = "let r = 0; lop |i| 100 { ";
    comptime var skips: []const u8 = "let r = 0; lop |i| 30 { ";
    comptime {
        @setEvalBranchQuota(100000);
        for (1..25) |i| chain = chain ++ std.fmt.comptimePrint("lf x == {d} {{ r += {d}; }} ", .{ i, i });
        for (0..20) |i| {
            breaks = breaks ++ std.fmt.comptimePrint("if i == {d} {{ r = i; out; }} ", .{69 - i});
            skips = skips ++ std.fmt.comptimePrint("if i == {d} {{ skp; }} ", .{i});
        }
    }
    try check(&.{
        .{ .src = chain ++ "el { r += 1000; } r", .want = &.{"18"} },
        .{ .src = breaks ++ "} r", .want = &.{"50"} },
        .{ .src = skips ++ "r += 1; } r", .want = &.{"10"} },
        .{ .src = "let r = 0; " ++ Rep("lop 2 { r += 1; } ", 70).text ++ "r", .want = &.{"140"} },
        .{ .src = "let r = 0; jmp 1 { 1 => { lop |i| 5 { if i == 1 { skp; } r += 1; } r += 100; } _ => { r = 9; } } r", .want = &.{"104"} },
    });
    try reject(&.{
        .{ .src = Rep("lop 2 { ", 17).text ++ "1;" ++ Rep(" }", 17).text, .err = error.NestingTooDeep },
        .{ .src = "lop 2 { " ++ Rep("if #A { out; } ", 65).text ++ "}", .err = error.TooManyJumps },
    });
}

test "inclusive loops stop at fractional and negative limits" {
    try check(&.{
        .{ .src = "let n = 0; lop |i| 0..=2.5 { n = n * 10 + i; } n", .want = &.{"12"} },
        .{ .src = "let n = 0; lop |i| 0.5..=2.5 { n += 1; } n", .want = &.{"3"} },
        .{ .src = "let n = 0; lop |i| -3..=-1 { n += i; } n", .want = &.{"-6"} },
        .{ .src = "let n = 0; lop |i| 0..=0 { n += 1; } n", .want = &.{"1"} },
        .{ .src = "let n = 0; lop |i| 1..=0 { n += 1; } n", .want = &.{"0"} },
        .{ .src = "let n = 0; lop |i| 0..=#A { n += 1; } n", .host = &.{std.math.nan(f64)}, .want = &.{"0"} },
    });
}

test "statement values do not unbalance the stack" {
    try check(&.{
        .{ .src = "let a = 4; fun g() => 1; if 1 { g(); } a", .want = &.{"4"} },
        .{ .src = "fun g() => 1; if 0 { g(); }", .want = &.{"0"} },
        .{ .src = "fun f(c) { if c { ret 1; } el { ret 2; } } f(1) * 10 + f(0)", .want = &.{"12"} },
        .{ .src = "stu H { x: num, h() { slf.x += 1; }, f() { slf.h(); } } let p = H{x:0}; lop 300 { p.f(); } p.x", .want = &.{"300"} },
        .{ .src = "stu H { x: num, f() { if slf.x > 1 { ret; } slf.x += 1; } } let p = H{x:0}; p.f(); p.f(); p.f(); p.x", .want = &.{"2"} },
        .{ .src = "jmp 2 { 1 => \"a\", 2 => \"b\", _ => \"c\" }", .want = &.{"'b'"} },
        .{ .src = "let x = { let y = 5; y }; { let z = { 1 }; } x", .want = &.{"5"} },
    });
    // ret inside a half-evaluated expression would leave operands behind.
    try reject(&.{.{ .src = "fun f(c) { let z = 1 + { if c { ret 5; } 2 }; ret z; } f(1)", .err = error.StackMismatch }});
}

test "strings in fused and typed operations" {
    try check(&.{
        .{ .src = "let s = \"a\"; let t = \"b\"; s += t; s", .want = &.{"'ab'"} },
        .{ .src = "fun f(a, b) { a += b; a += 1; ret a; } f(\"x\", \"y\")", .want = &.{"'xy1'"} },
        .{ .src = "let s = \"a\"; let r = (s == \"a\"); r * 5", .want = &.{"5"} },
        .{ .src = "let s = \"q\"; jmp s { 1 => 1, 2 => 2, _ => 9 }", .want = &.{"9"} },
        .{ .src = "con Fmt = @(\"std.fmt\"); let a = Fmt.f(\"{{}}{{}}\", \"AAAA\", \"BBBB\"); let b = \"xxxxxxxx\" + 1; a", .want = &.{ "'AAAABBBB'", "'AAAABBBB'" } },
        .{ .src = "\"\" + 1" ++ Rep("0", 90).text, .want = &.{"'1e90'"} },
    });
}

test "hostile numeric arguments" {
    try check(&.{
        .{ .src = "con M = @(\"std.mat\"); M.clamp(#A, 5, 1)", .host = &.{3}, .want = &.{"5"} },
        .{ .src = "jmp 3 { _ => 1, _ => 2 }", .want = &.{"2"} },
        .{ .src = "con M = @(\"std.mat\"); con N = @(\"std.nos\"); M.abs(N.per(1023.999999) - N.per(1024)) < 0.001", .want = &.{"1"} },
    });
}

test "hostile indexes trap" {
    for ([_][]const u8{ "let a = [1, 2]; a[#I]", "let a = [1, 2]; a[#I] = 3; 0", "sta a = [1, 2]; a[#I]", "sta a = [1, 2]; a[#I] += 1; 0", "let m = [[1, 2], [3, 4]]; m[1][#I]" }) |src| {
        const prog = try compiler.compileSource(src, std.testing.allocator);
        defer prog.deinit();
        for ([_]f64{ 1e300, -1e300, 9.3e18, std.math.inf(f64), -std.math.inf(f64), std.math.nan(f64), -1, 2 }) |i| {
            try std.testing.expectError(error.OutOfBounds, vm.run(prog, 0, &.{i}));
        }
    }
}

test "deep recursion traps before leaving the locals" {
    // Many locals per frame: the last frame used to pass the base check while
    // its fused local ops wrote past the end.
    const src = "fun f(n) { " ++ Rep("let a = 0; ", 40).text ++ "a += 1; if n <= 0 { ret a; } ret f(n - 1) + a; } f(#N)";
    const prog = try compiler.compileSource(src, std.testing.allocator);
    defer prog.deinit();
    for (0..60) |n| _ = vm.run(prog, 0, &.{@floatFromInt(n)}) catch |err| try std.testing.expectEqual(error.StackOverflow, err);
}

test "malformed sources are errors, with a line" {
    try reject(&.{
        .{ .src = "let a = 1; ` a + 5", .err = error.SyntaxError },
        .{ .src = "1 + 2 /* open", .err = error.SyntaxError },
        .{ .src = "\"abc", .err = error.SyntaxError },
        .{ .src = "\"", .err = error.SyntaxError },
        .{ .src = "{ 1", .err = error.SyntaxError },
        .{ .src = "let 5 = 3;", .err = error.SyntaxError },
        .{ .src = "fun f() => 1; fun f() => 2; f()", .err = error.DuplicateVariable },
        .{ .src = "tag T => 1; tag T => 2;", .err = error.DuplicateVariable },
        .{ .src = "con M = @(\"std.mat\"); M.sin(1, 2)", .err = error.ArgumentCountMismatch },
        .{ .src = Rep("(", 20000).text ++ "1", .err = error.NestingTooDeep },
        .{ .src = Rep("!", 20000).text ++ "1", .err = error.NestingTooDeep },
        .{ .src = Rep("{", 20000).text ++ "1", .err = error.NestingTooDeep },
        .{ .src = Rep("1?", 2000).text ++ "1", .err = error.NestingTooDeep },
        .{ .src = "let a = 1;\nlet b = 2;\n\"{a} {nope}\"", .err = error.UndefinedVariable },
    });
    try std.testing.expectEqual(@as(u32, 3), compiler.last_diagnostic.line);

    comptime var tags: []const u8 = "";
    comptime {
        @setEvalBranchQuota(100000);
        for (0..65) |i| tags = tags ++ std.fmt.comptimePrint("tag T{d} => {d}; ", .{ i, i });
    }
    try reject(&.{.{ .src = tags, .err = error.TooManyTags }});
}

test "deepest accepted scripts fit a small host stack" {
    const Worker = struct {
        fn run(ok: *bool) void {
            for ([_][]const u8{
                Rep("(", 60).text ++ "1" ++ Rep(")", 60).text,
                Rep("{", 60).text ++ "1" ++ Rep("}", 60).text,
                Rep("if 1 { ", 60).text ++ "1" ++ Rep(" }", 60).text,
                "\"{" ++ Rep("(", 58).text ++ "1" ++ Rep(")", 58).text ++ "}\"",
            }) |src| {
                const prog = compiler.compileSource(src, std.heap.c_allocator) catch return;
                prog.deinit();
            }
            ok.* = true;
        }
    };
    // Debug frames are several times larger than the shipped build's.
    const size: usize = if (@import("builtin").mode == .debug) 8 << 20 else 512 << 10;
    var ok = false;
    const t = try std.Thread.spawn(.{ .stack_size = size }, Worker.run, .{&ok});
    t.join();
    try std.testing.expect(ok);
}

fn tokenAt(src: []const u8, n: usize) ?compiler.Token {
    var lex = compiler.Lexer.init(src);
    for (0..n) |_| if (lex.nextToken().tag == .eof) return null;
    const t = lex.nextToken();
    return if (t.tag == .eof or t.tag == .invalid) null else t;
}

fn sameKind(a: compiler.TokenType, b: compiler.TokenType) bool {
    const Kind = enum { value, binary, assign, other };
    const kind = struct {
        fn of(t: compiler.TokenType) Kind {
            return switch (t) {
                .number, .string, .ident, .host_tag, .kw_tru, .kw_fls => .value,
                .plus, .minus, .star, .slash, .percent, .amp, .caret, .less_less, .greater_greater, .and_and, .or_or, .equal_equal, .bang_equal, .less, .less_equal, .greater, .greater_equal => .binary,
                .equal, .plus_equal, .minus_equal, .star_equal, .slash_equal => .assign,
                else => .other,
            };
        }
    };
    return if (kind.of(a) == .other) a == b else kind.of(a) == kind.of(b);
}

pub const corpus = [_][]const u8{
    point ++ "fun f(p: P) { let q = |p|; q.x += p.y; ret q.x; } let a = P{x:3,y:4}; let b = a; b.y -= 1; f(a) + b.x",
    boxed ++ "sta s = B{v:5}; let p = B{v:1}; p.add(s.get()); s.v += p.v; \"{p.v} {s.v}\"",
    "stu M { x: num, mv(d: num): slf { slf.x += d; ret slf; } } stu C { e: M, go2(): slf { slf.e.mv(1).mv(2); } } let c = C{ e: M{x:1} }; let r = c.go2().e.mv(3); r.x",
    "let a = [[1, 2], [3, 4]]; sta t = [#A, 2]; lop |v, i| t { a[i][1] += v; if v > 2 { out; } } a[1][1] + a[0].len",
    "sta s = \"\"; s = s + #A; con K = 3; tag T => { let d = #B - K; \"{d}{s}\" } tag U => g; fun g() => K * 2; s",
    "let r = jmp #A { 1 | 2 => \"a\", 3..=9 => { ret 5; } _ => \"z\" }; jmp r { \"a\": r = \"b\"; skp; _: r = \"c\"; } r",
    "enm E { A, B = 4, C } let i = 0; $top i += 1; if i < E.C { go $top; } lf i == 9 { 1 } el { i << 2 ^ 3 }",
    "con F = @(\"std.fmt\"); con S = @(\"std.str\"); con M = @(\"std.mat\"); F.f(\"{{}}-{{d}}\", S.sub(\"hello\", 1, #A), M.clamp(#B, 0, 9))",
    "fun fib(n: num): num { sta c = 0; c += 1; if n < 2 { ret n; } ret fib(n - 1) + fib(n - 2); } lop |i| 0..=5 { fib(i); } fib(7)",
};
const splice = [_][]const u8{ "{", "}", "(", ")", "[", "]", "|", "\"", ";", ",", ".", "..", "=>", "=", "+=", "$a", "go $a;", "slf", "ret", "out;", "skp;", "sta ", "let ", "con ", "fun ", "tag ", "jmp ", "lop ", "if ", "el ", "0", "1", "99999999999", "-", "#A", "`", "/*", "\\", "_", ": ", "P", "p", "a", "s" };

test "lerp by a denormal amount stays put" {
    const prog = try compiler.compileSource("con M = @(\"std.mat\"); M.lerp(11.4, #A, #B)", std.testing.allocator);
    defer prog.deinit();
    for ([_]f64{ 5e-324, -5e-324, 1e-310, 1e-300 }) |amount| {
        try std.testing.expectEqual(11.4, (try vm.run(prog, 0, &.{ 0, amount })).num);
        prog.runs = @import("jit.zig").refused;
        try std.testing.expectEqual(11.4, (try vm.run(prog, 0, &.{ 0, amount })).num);
        prog.runs = 0;
    }
}

test "the exact multiply-add fallback rounds once" {
    if (@import("builtin").cpu.arch == .x86_64 and !@import("jit.zig").Cpu.get().fma) return;
    var prng = std.Random.DefaultPrng.init(0x05C218);
    const rnd = prng.random();
    for (0..200000) |n| {
        var v: [3]f64 = undefined;
        for (&v) |*x| {
            // Any bit pattern, or exponents close enough to interact.
            var bits = rnd.int(u64);
            if (n % 4 != 0) bits = bits & ~(@as(u64, 0x7ff) << 52) | (960 + rnd.uintLessThan(u64, 120)) << 52;
            x.* = @bitCast(bits);
        }
        if (n % 3 == 0) v[2] = -v[0] * v[1];
        const want = vm.mulAdd(v[0], v[1], v[2]);
        const got = vm.mulAddExact(v[0], v[1], v[2]);
        if (std.math.isNan(want)) try std.testing.expect(std.math.isNan(got)) else try std.testing.expectEqual(want, got);
    }
}

/// Writes a random variation of one of `scripts` to `buf`.
pub fn mutant(rnd: std.Random, scripts: []const []const u8, buf: *[1024]u8) []const u8 {
    const base = scripts[rnd.uintLessThan(usize, scripts.len)];
    var len = base.len;
    @memcpy(buf[0..len], base);
    // Swapping like for like mostly still compiles, so it reaches the VM.
    for (0..rnd.uintLessThan(usize, 5)) |_| {
        const old = tokenAt(buf[0..len], rnd.uintLessThan(usize, 80)) orelse continue;
        const new = tokenAt(scripts[rnd.uintLessThan(usize, scripts.len)], rnd.uintLessThan(usize, 80)) orelse continue;
        if (!sameKind(old.tag, new.tag)) continue;
        const end = old.pos + old.text.len;
        const moved = old.pos + new.text.len;
        if (len - old.text.len + new.text.len > buf.len) continue;
        @memmove(buf[moved..][0 .. len - end], buf[end..len]);
        @memcpy(buf[old.pos..][0..new.text.len], new.text);
        len = len - old.text.len + new.text.len;
    }
    for (0..rnd.uintLessThan(usize, 3)) |_| {
        const at = rnd.uintLessThan(usize, len + 1);
        const cut = @min(len - at, rnd.uintLessThan(usize, 6));
        const other = scripts[rnd.uintLessThan(usize, scripts.len)];
        const from = rnd.uintLessThan(usize, other.len);
        const ins = if (rnd.boolean()) splice[rnd.uintLessThan(usize, splice.len)] else other[from..@min(other.len, from + rnd.uintLessThan(usize, 24))];
        if (len - cut + ins.len > buf.len) continue;
        @memmove(buf[at + ins.len ..][0 .. len - cut - at], buf[at + cut ..][0 .. len - cut - at]);
        @memcpy(buf[at..][0..ins.len], ins);
        len = len - cut + ins.len;
    }
    return buf[0..len];
}

// Mutates real scripts. In a Debug build every index, cast and overflow is
// checked, so any memory error the release build would hide panics here.
test "fuzz: mutated scripts never crash the compiler or VM" {
    for (corpus) |src| {
        const prog = compiler.compileSource(src, std.testing.allocator) catch |err| {
            std.debug.print("{s}\n  line {d}: {}\n", .{ src, compiler.last_diagnostic.line, err });
            return err;
        };
        prog.deinit();
    }

    var prng = std.Random.DefaultPrng.init(0x05C217);
    const rnd = prng.random();
    var buf: [1024]u8 = undefined;
    var compiled: usize = 0;
    for (0..20000) |_| {
        const src = mutant(rnd, &corpus, &buf);
        const prog = compiler.compileSource(src, std.testing.allocator) catch continue;
        defer prog.deinit();
        compiled += 1;
        for (0..2) |_| {
            _ = vm.run(prog, 0, &.{ 2, 7 }) catch {};
            for (prog.tags) |t| _ = vm.run(prog, t.entry_ip, &.{ 1e300, -std.math.inf(f64) }) catch {};
        }
        // Same source with string and dynamic host tags.
        if (compiler.compileTyped(src, std.testing.allocator, &.{ 1, 2, 2 })) |mixed| {
            defer mixed.deinit();
            const text = "h\u{00e9}llo";
            const host = [_]types.O5HostValue{
                .{ .str_ptr = text, .str_len = text.len, .val_type = 1 },
                .{ .str_ptr = text, .str_len = 3, .val_type = 1 },
                .{ .num = 7 },
            };
            for (0..2) |_| {
                _ = vm.runValues(mixed, 0, &host) catch {};
                for (mixed.tags) |t| _ = vm.runValues(mixed, t.entry_ip, &host) catch {};
            }
        } else |_| {}
        var drain: [256]u8 = undefined;
        _ = vm.dbgTake(&drain);
    }
    try std.testing.expect(compiled > 500);
}
