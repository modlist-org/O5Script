const std = @import("std");
const compiler = @import("compiler.zig");
const vm = @import("vm.zig");
const types = @import("types.zig");
const root = @import("root.zig");

const HostValue = types.O5HostValue;
const testing = std.testing;

fn str(s: []const u8) HostValue {
    return .{ .str_ptr = s.ptr, .str_len = @intCast(s.len), .val_type = 1 };
}

fn num(n: f64) HostValue {
    return .{ .num = n };
}

const n_code = 0;
const s_code = 1;
const d_code = 2;

fn typed(src: []const u8, codes: []const u8) !*vm.Prog {
    return compiler.compileTyped(src, testing.allocator, codes);
}

test "string host tags are strings" {
    const cases = [_]struct { src: []const u8, want: []const u8 }{
        .{ .src = "#Title", .want = "Song" },
        .{ .src = "\"{#Title} @ {#Bpm}\"", .want = "Song @ 180" },
        .{ .src = "#Title + #Bpm", .want = "Song180" },
        .{ .src = "#Title == \"Song\" ? \"yes\" : \"no\"", .want = "yes" },
        .{ .src = "con Str = @(\"std.str\"); Str.sub(#Title, 1, 3)", .want = "on" },
        .{ .src = "fun f(t: str): str { ret t + \"!\"; } f(#Title)", .want = "Song!" },
    };
    const titles = [_]u8{s_code};
    for (cases) |c| {
        const prog = try typed(c.src, &titles);
        defer prog.deinit();
        const got = try vm.runValues(prog, 0, &.{ str("Song"), num(180) });
        try testing.expectEqualStrings(c.want, got.toSlice());
    }
}

test "host tag types are checked at compile time" {
    try testing.expectError(error.TypeMismatch, typed("#Title * 2", &.{s_code}));
    try testing.expectError(error.TypeMismatch, typed("let a: str = #Bpm; a", &.{n_code}));
    (try typed("#Any * 2", &.{d_code})).deinit();
    // Unlisted tags and the untyped entry point stay numbers.
    try testing.expectError(error.TypeMismatch, typed("let a: str = #Bpm; a", &.{}));
    try testing.expectError(error.TypeMismatch, compiler.compileSource("let a: str = #Bpm; a", testing.allocator));
}

test "host values are validated before the program sees them" {
    const len_src = "con Str = @(\"std.str\"); Str.len(#T)";
    const prog = try typed(len_src, &.{s_code});
    defer prog.deinit();
    try testing.expectError(error.InvalidType, vm.runValues(prog, 0, &.{num(1)}));
    try testing.expectError(error.InvalidType, vm.runValues(prog, 0, &.{.{ .val_type = 77 }}));
    try testing.expectError(error.InvalidType, vm.run(prog, 0, &.{1}));
    // A null pointer with a length is an empty string, not a wild slice.
    try testing.expectEqual(0.0, (try vm.runValues(prog, 0, &.{.{ .str_len = 9, .val_type = 1 }})).num);
    // Missing values keep the declared type.
    try testing.expectEqual(0.0, (try vm.runValues(prog, 0, &.{})).num);

    const long: [257]u8 = @splat('x');
    try testing.expectEqual(256.0, (try vm.runValues(prog, 0, &.{str(long[0..256])})).num);
    try testing.expectError(error.StringTooLong, vm.runValues(prog, 0, &.{str(&long)}));

    const numeric = try typed("#N + 1", &.{n_code});
    defer numeric.deinit();
    try testing.expectError(error.InvalidType, vm.runValues(numeric, 0, &.{str("1")}));
}

test "results and state do not keep pointing into host memory" {
    const prog = try typed("sta kept = \"\"; if kept == \"\" { kept = #T; } tag Kept => kept; #T", &.{s_code});
    defer prog.deinit();
    var host = "first".*;
    const got = try vm.runValues(prog, 0, &.{str(&host)});
    @memset(&host, '?');
    try testing.expectEqualStrings("first", got.toSlice());
    const kept = try vm.runValues(prog, prog.tags[0].entry_ip, &.{str(&host)});
    try testing.expectEqualStrings("first", kept.toSlice());
    // A result may be handed straight back in.
    const again = try vm.runValues(prog, 0, &.{.{ .str_ptr = kept.str_ptr, .str_len = kept.str_len, .val_type = 1 }});
    try testing.expectEqualStrings("first", again.toSlice());
}

test "tag result types" {
    const cases = [_]struct { src: []const u8, want: types.StaticType, codes: []const u8 = &.{} }{
        .{ .src = "tag T => 1 + 2;", .want = .num },
        .{ .src = "tag T => \"a\" + 1;", .want = .str },
        .{ .src = "tag T => #A * 2;", .want = .num },
        .{ .src = "tag T => #A;", .want = .str, .codes = &.{s_code} },
        .{ .src = "tag T => #A;", .want = .dynamic, .codes = &.{d_code} },
        .{ .src = "tag T => #A * 2;", .want = .num, .codes = &.{d_code} },
        .{ .src = "sta n = 0; tag T => { n += 1; n }", .want = .num },
        .{ .src = "tag T => { let a = 1; }", .want = .num },
        .{ .src = "tag T => {}", .want = .num },
        .{ .src = "tag T => #A > 1 ? \"x\" : \"y\";", .want = .str },
        .{ .src = "tag T => #A > 1 ? \"x\" : 0;", .want = .dynamic },
        .{ .src = "tag T => { if #A > 1 { \"x\" } el { \"y\" } }", .want = .str },
        .{ .src = "tag T => { if #A > 1 { 1 } el { \"y\" } }", .want = .dynamic },
        .{ .src = "tag T => { if #A > 1 { \"x\" } el { 1 } }", .want = .dynamic },
        .{ .src = "tag T => { if #A > 1 { ret \"x\"; } 5 }", .want = .dynamic },
        .{ .src = "tag T => { if #A > 1 { ret \"x\"; } \"y\" }", .want = .str },
        .{ .src = "tag T => { if #A > 1 { ret 1; } el { ret 2; } }", .want = .num },
        .{ .src = "tag T => jmp #A { 1 => \"a\", _ => \"b\" };", .want = .str },
        // No default arm: an unmatched value yields 0.
        .{ .src = "tag T => jmp #A { 1 => \"a\", 2 => \"b\" };", .want = .dynamic },
        .{ .src = "tag T => jmp #A { 1 => 5, 2 => 6 };", .want = .num },
        .{ .src = "tag T => { jmp #A { 1 => { \"a\" } _ => { \"b\" } } }", .want = .str },
        .{ .src = "fun f() => \"x\"; tag T => f;", .want = .str },
        .{ .src = "tag T => f; fun f() => \"x\";", .want = .str },
        .{ .src = "tag T => f; fun f() { if #A > 1 { ret 1; } ret 2; }", .want = .num },
        .{ .src = "fun f() { if #A > 1 { ret 1; } ret \"x\"; } tag T => f();", .want = .dynamic },
        .{ .src = "fun f(n) => n; tag T => f(1);", .want = .dynamic },
        .{ .src = "fun f(n): num => n; tag T => f(1);", .want = .num },
        // One tag's `ret` does not leak into the next.
        .{ .src = "tag T => { ret 1; } tag U => { ret \"x\"; }", .want = .num },
    };
    for (cases) |c| {
        const prog = typed(c.src, c.codes) catch |err| {
            std.debug.print("{s}\n  failed to compile: {}\n", .{ c.src, err });
            return err;
        };
        defer prog.deinit();
        testing.expectEqual(c.want, prog.tags[0].result_type) catch |err| {
            std.debug.print("{s}\n", .{c.src});
            return err;
        };
        // What it says is what a run gives.
        for ([_]f64{ 0, 1, 2 }) |a| {
            const host = if (c.codes.len > 0 and c.codes[0] == s_code) str("s") else num(a);
            const v = try vm.runValues(prog, prog.tags[0].entry_ip, &.{host});
            try testing.expect(c.want.accepts(v.val_type));
        }
    }
}

test "host use follows calls, branches and tables, per entry point" {
    const prog = try typed(
        \\fun deep() => #Deep;
        \\tag A => #A1;
        \\tag B => jmp #B1 { 1 => #B2, 2 => deep(), _ => 0 };
        \\tag C => { let s = 0; lop |i| 3 { s += #C1; } s }
        \\tag D => 7;
        \\#Main
    , &.{});
    defer prog.deinit();
    const want = [_][]const []const u8{ &.{"A1"}, &.{ "Deep", "B1", "B2" }, &.{"C1"}, &.{} };
    for (prog.tags, want) |t, names| {
        for (prog.host_tags, 0..) |name, i| {
            const expected = for (names) |n| {
                if (std.mem.eql(u8, n, name)) break true;
            } else false;
            try testing.expectEqual(expected, (t.host_use >> @intCast(i)) & 1 == 1);
        }
    }
    try testing.expectEqual(@as(u128, 1) << 5, prog.main_host_use);
    try testing.expectEqualStrings("Main", prog.host_tags[5]);
}

test "step limit is per program" {
    const src = "let s = 0; lop 1000 { s += 1; } s";
    const prog = try typed(src, &.{});
    defer prog.deinit();
    try testing.expectEqual(1000.0, (try vm.run(prog, 0, &.{})).num);
    prog.step_limit = 500;
    try testing.expectError(error.StepLimitExceeded, vm.run(prog, 0, &.{}));
    prog.step_limit = vm.max_steps;
    try testing.expectEqual(1000.0, (try vm.run(prog, 0, &.{})).num);

    // Exactly as many steps as the program has ops.
    const small = try typed("7", &.{});
    defer small.deinit();
    small.step_limit = 2;
    try testing.expectEqual(7.0, (try vm.run(small, 0, &.{})).num);
    small.step_limit = 1;
    try testing.expectError(error.StepLimitExceeded, vm.run(small, 0, &.{}));
}

test "exported ABI 3" {
    try testing.expectEqual(3, root.o5s_abi_version());
    const src = "tag N => #A * 2; tag S => \"v{#B}\"; fun id(x): num => x; tag Lie => id(#B); #B";
    const codes = [_]u8{ n_code, s_code };
    const h = root.o5s_compile(src, src.len, &codes, codes.len);
    try testing.expect(h > 0);
    defer root.o5s_free(h);

    try testing.expectEqual(0, root.o5s_tag_type(h, 0));
    try testing.expectEqual(1, root.o5s_tag_type(h, 1));
    try testing.expectEqual(-1, root.o5s_tag_type(h, 3));
    try testing.expectEqual(-1, root.o5s_tag_type(0, 0));
    try testing.expectEqual(1, root.o5s_tag_uses_host(h, 0, 0));
    try testing.expectEqual(0, root.o5s_tag_uses_host(h, 0, 1));
    try testing.expectEqual(1, root.o5s_tag_uses_host(h, 3, 1));
    try testing.expectEqual(0, root.o5s_tag_uses_host(h, 4, 1));
    try testing.expectEqual(0, root.o5s_tag_uses_host(h, 0, 200));

    const values = [_]HostValue{ num(21), str("x") };
    var res: types.O5Result = .{};
    try testing.expectEqual(0, root.o5s_run_tag_values(h, 0, &values, values.len, &res));
    try testing.expectEqual(42.0, res.num);
    try testing.expectEqual(0, root.o5s_run_tag_values(h, 1, &values, values.len, &res));
    try testing.expectEqualStrings("vx", res.str_ptr.?[0..res.str_len]);
    try testing.expectEqual(0, root.o5s_run_values(h, &values, values.len, &res));
    try testing.expectEqualStrings("x", res.str_ptr.?[0..res.str_len]);
    try testing.expectEqual(-1, root.o5s_run_tag_values(h, 3, &values, values.len, &res));
    // Declared num, returned a string: an error, not a silent 0.
    try testing.expectEqual(0, root.o5s_tag_type(h, 2));
    try testing.expectEqual(-5, root.o5s_run_tag_values(h, 2, &values, values.len, &res));

    root.o5s_set_step_limit(h, 1);
    try testing.expectEqual(-4, root.o5s_run_tag_values(h, 0, &values, values.len, &res));
    root.o5s_set_step_limit(h, 0);
    try testing.expectEqual(0, root.o5s_run_tag_values(h, 0, &values, values.len, &res));
}
