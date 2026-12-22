//! Static facts about bytecode for the JIT: control flow with small calls
//! inlined, the type and constant value of every slot at every point, and which
//! slots are still needed.
//!
//! Each `Root` (the main program, a tag, or a function that is really called)
//! becomes one graph of blocks over one frame. An inlined callee's locals and
//! operands are further slots of that frame.
const std = @import("std");
const types = @import("types.zig");
const vm = @import("vm.zig");

const Op = types.Op;
const OpCode = types.OpCode;
const Allocator = std.mem.Allocator;

pub const max_slots = 256;
pub const SlotSet = std.StaticBitSet(max_slots);
pub const Error = error{ OutOfMemory, Unsupported };

/// Marks a value computed from a struct reference in a way that lost track of
/// which slots it points to.
const lost: u8 = 255;
/// A struct reference received as a parameter: it points into some caller's
/// frame, at slots every caller keeps in memory.
const outer: u8 = 254;

pub const Kind = enum(u8) { none, num, str, any };

/// What is known about a value.
pub const Val = struct {
    kind: Kind = .none,
    /// The number is `num`, always.
    known: bool = false,
    /// 0 or 1.
    boolean: bool = false,
    /// On some path nothing was stored here yet.
    undef: bool = false,
    /// Slots of this frame a struct reference spans, or `lost` or `outer`; 0
    /// for anything else.
    ref: u8 = 0,
    num: f64 = 0,

    pub fn constant(n: f64) Val {
        return .{ .kind = .num, .known = true, .boolean = (n == 0 and !std.math.signbit(n)) or n == 1, .num = n };
    }

    pub fn of(kind: Kind) Val {
        return .{ .kind = kind };
    }

    fn same(a: Val, b: Val) bool {
        return a.kind == b.kind and a.known == b.known and a.boolean == b.boolean and
            a.undef == b.undef and a.ref == b.ref and bitsOf(a.num) == bitsOf(b.num);
    }

    pub fn join(a: Val, b: Val) Val {
        const undef = a.undef or b.undef;
        var v = if (a.kind == .none) b else if (b.kind == .none) a else blk: {
            const known = a.known and b.known and bitsOf(a.num) == bitsOf(b.num);
            break :blk Val{
                .kind = if (a.kind == b.kind) a.kind else .any,
                .known = known,
                .boolean = a.boolean and b.boolean,
                .ref = if (a.ref == b.ref and (known or a.ref == 0 or a.ref == outer)) a.ref else lost,
                .num = if (known) a.num else 0,
            };
        };
        v.undef = undef;
        return v;
    }
};

fn bitsOf(n: f64) u64 {
    return @bitCast(n);
}

/// Undoes vm.fuse: the op as the compiler wrote it.
pub fn plain(op: Op) Op {
    var o = op;
    o.code = switch (op.code) {
        .add_k, .sub_k, .mul_k, .div_k, .lt_k_jz, .le_k_jz, .gt_k_jz, .ge_k_jz => .push_num,
        .push_0 => {
            o.code = .push_num;
            o.arg = 0;
            return o;
        },
        .push_1 => {
            o.code = .push_num;
            o.arg = @bitCast(@as(f64, 1));
            return o;
        },
        .lt_jz => .lt,
        .le_jz => .le,
        .gt_jz => .gt,
        .ge_jz => .ge,
        .load_local2 => .load_local,
        else => |c| c,
    };
    return o;
}

/// A way out of a block. Jumps to jumps, and to tests whose outcome is already
/// decided, are followed at compile time; `cost` is the steps that skips.
pub const Edge = struct {
    to: u32,
    cost: u16 = 0,
    /// The followed ops dropped the tested value.
    pop: bool = false,
    /// Truth of the value left on top.
    top: ?bool = null,
    /// Where the edge led before following, to resume the interpreter there.
    ip: u32,
};

pub const End = enum { fall, branch, loop, table, call, inlined, ret, leave, halt };

const FuncBlock = struct { start: u32, end: u32, depth: u16, loop: u8 = 0, term: End, edges: []Edge };

pub const Func = struct {
    entry: u32,
    params: u16,
    blocks: []FuncBlock = &.{},
    ops: u32 = 0,
    /// Ops including inlined callees.
    size: u32 = 0,
    max_depth: u16 = 0,
    /// Local slots its own ops can touch.
    extent: u16 = 1,
    calls: []*Func = &.{},
    recursive: bool = false,
    mark: enum { new, open, done } = .new,
    // Set once something calls it without inlining.
    root: ?*Root = null,
    param_vals: [8]Val = @splat(.{}),
    result: Val = .{},
};

/// An inlined call, or the root's own body.
pub const Ctx = struct {
    func: *Func,
    parent: ?u16 = null,
    /// First local slot and operand of this body within the root's frame.
    base: u16 = 0,
    stack: u16 = 0,
    ret_ip: u32 = 0,
    /// Block that follows the call.
    after: u32 = 0,
    depth: u8 = 0,
    ids: []u32 = &.{},
};

pub const Block = struct {
    ctx: u16,
    start: u32,
    end: u32,
    /// Operands on entry, counted from the root's first.
    depth: u16,
    loop: u8,
    term: End,
    edges: []Edge,
    /// Edges that can be taken, once values are known.
    feasible: [2]bool = .{ true, true },
    /// The block ends early at this op, which never completes.
    stops_at: ?u32 = null,
    in: ?State = null,
    live_in: SlotSet = .empty,
    live_out: SlotSet = .empty,
    uses: []Use = &.{},
    /// A callee this block enters by inlining.
    enters: u16 = 0,
};

/// One read or write of a frame slot, in execution order.
pub const Use = struct { ip: u32, slot: u16, write: bool };

pub const State = struct {
    stack: []Val,
    sp: u16,
    slots: []Val,
    dead: bool = false,

    fn clone(s: State, gpa: Allocator) Error!State {
        return .{ .stack = try gpa.dupe(Val, s.stack), .sp = s.sp, .slots = try gpa.dupe(Val, s.slots), .dead = s.dead };
    }

    pub fn copyFrom(s: *State, o: State) void {
        @memcpy(s.stack[0..o.sp], o.stack[0..o.sp]);
        @memcpy(s.slots, o.slots);
        s.sp = o.sp;
        s.dead = o.dead;
    }

    fn push(s: *State, v: Val) void {
        var clean = v;
        clean.undef = false;
        s.stack[s.sp] = clean;
        s.sp += 1;
    }

    fn pop(s: *State) Val {
        s.sp -= 1;
        return s.stack[s.sp];
    }
};

pub const Root = struct {
    func: *Func,
    called: bool,
    blocks: std.ArrayList(Block) = .empty,
    ctxs: std.ArrayList(Ctx) = .empty,
    slots: u16 = 1,
    max_depth: u16 = 0,
    size: u32 = 0,
    /// Slots reached through computed indexes or by callees: always kept in
    /// memory, with a valid type.
    resident: SlotSet = .empty,
    /// Slots that ever hold something other than a number.
    mixed: SlotSet = .empty,
};

pub const Flow = struct {
    gpa: Allocator,
    prog: *const vm.Prog,
    funcs: std.AutoHashMapUnmanaged(u32, *Func) = .empty,
    roots: std.ArrayList(*Root) = .empty,
    states: []Val,
    param_counts: std.AutoHashMapUnmanaged(u32, u16) = .empty,
    recursive: bool = false,
    changed: bool = false,
    trace: ?*std.ArrayList(Use) = null,

    pub fn init(gpa: Allocator, prog: *const vm.Prog) Error!Flow {
        var self = Flow{ .gpa = gpa, .prog = prog, .states = try gpa.alloc(Val, prog.state_slots.len) };
        for (self.states, prog.state_inits) |*s, v| s.* = .of(if (v.val_type == .str) .str else .num);
        for (prog.funcs) |f| try self.param_counts.put(gpa, @intCast(f.entry_ip), @intCast(f.param_count));
        return self;
    }

    pub fn op(self: *const Flow, ip: u32) Op {
        return plain(self.prog.ops[ip]);
    }

    /// Builds and analyzes every root the program can run.
    pub fn analyze(self: *Flow) Error!void {
        const entries = try self.gpa.alloc(*Func, self.prog.tags.len + 1);
        entries[0] = try self.func(0, 0);
        for (self.prog.tags, entries[1..]) |t, *f| f.* = try self.func(@intCast(t.entry_ip), 0);
        for (entries) |f| try self.findCycles(f);
        for (entries) |f| if (f.root == null) try self.addRoot(f, false);

        // Types flow between roots through parameters, results and state.
        while (true) {
            self.changed = false;
            var i: usize = 0;
            while (i < self.roots.items.len) : (i += 1) try self.solve(self.roots.items[i]);
            if (!self.changed) break;
        }
        for (self.roots.items) |r| try self.findLive(r);
    }

    // ---- Control flow of one function ----

    fn func(self: *Flow, entry: u32, params: u16) Error!*Func {
        if (self.funcs.get(entry)) |f| return f;
        const f = try self.gpa.create(Func);
        f.* = .{ .entry = entry, .params = params };
        try self.funcs.put(self.gpa, entry, f);

        const ops = self.prog.ops;
        const depths = try self.gpa.alloc(i16, ops.len);
        @memset(depths, -1);
        const leads = try self.gpa.alloc(bool, ops.len);
        @memset(leads, false);
        var work: std.ArrayList(u32) = .empty;
        var calls: std.ArrayList(*Func) = .empty;
        const add = struct {
            fn add(flow: *Flow, list: *std.ArrayList(u32), d: []i16, l: []bool, ip: u32, depth: i16) Error!void {
                l[ip] = true;
                if (d[ip] != -1) return;
                d[ip] = depth;
                try list.append(flow.gpa, ip);
            }
        }.add;
        try add(self, &work, depths, leads, entry, @intCast(params));

        var last: u32 = entry;
        while (work.pop()) |start| {
            var ip = start;
            var depth = depths[start];
            while (true) {
                const o = self.op(ip);
                last = @max(last, ip);
                f.ops += 1;
                f.max_depth = @max(f.max_depth, @as(u16, @intCast(depth)) + 1);
                f.extent = @max(f.extent, slotEnd(o));
                const after = depth + try self.delta(o);
                if (after < 0) return error.Unsupported;
                f.max_depth = @max(f.max_depth, @as(u16, @intCast(after)));
                switch (termOf(o.code)) {
                    .fall => if (o.code != .jmp) {
                        if (ip + 1 >= ops.len) return error.Unsupported;
                        if (depths[ip + 1] != -1) break;
                        ip += 1;
                        depth = after;
                        depths[ip] = depth;
                        continue;
                    },
                    .call => {
                        const target: u32 = @truncate(@as(u64, @bitCast(o.arg)));
                        try calls.append(self.gpa, try self.func(target, self.param_counts.get(target) orelse return error.Unsupported));
                    },
                    .halt => if (params > 0 or self.param_counts.contains(entry)) return error.Unsupported,
                    else => {},
                }
                for (try self.edgesOf(start, ip)) |e| try add(self, &work, depths, leads, e.to, if (e.pop) after - 1 else after);
                break;
            }
        }

        var blocks: std.ArrayList(FuncBlock) = .empty;
        var ip: u32 = @intCast(std.mem.indexOfNone(i16, depths, &.{-1}).?);
        while (ip <= last) : (ip += 1) {
            if (depths[ip] == -1) continue;
            const start = ip;
            var term: End = .fall;
            while (true) {
                const code = self.op(ip).code;
                term = termOf(code);
                if (term != .fall or code == .jmp or leads[ip + 1]) break;
                ip += 1;
            }
            const falls = term == .fall and self.op(ip).code != .jmp;
            const edges = if (falls) try self.gpa.dupe(Edge, &.{.{ .to = ip + 1, .ip = ip + 1 }}) else try self.edgesOf(start, ip);
            try blocks.append(self.gpa, .{ .start = start, .end = ip + 1, .depth = @intCast(depths[start]), .term = term, .edges = edges });
        }
        f.blocks = blocks.items;
        for (f.blocks) |b| for (b.edges) |*e| {
            e.to = for (f.blocks, 0..) |t, i| {
                if (t.start == e.to) break @intCast(i);
            } else return error.Unsupported;
        };
        // Everything between a backward jump and its target is in a loop.
        for (f.blocks, 0..) |b, i| for (b.edges) |e| {
            if (e.to <= i) for (f.blocks[e.to .. i + 1]) |*in| {
                in.loop +|= 1;
            };
        };
        f.calls = calls.items;
        return f;
    }

    fn termOf(code: OpCode) End {
        return switch (code) {
            .jmp_if_zero, .jmp_if_nonzero => .branch,
            .loop_step => .loop,
            .table_jmp => .table,
            .call => .call,
            .ret => .ret,
            .halt => .halt,
            else => .fall,
        };
    }

    fn delta(self: *const Flow, o: Op) Error!i16 {
        return switch (o.code) {
            .push_num, .push_str, .dup, .load_local, .load_state, .load_host => 1,
            .pop, .store_local, .store_state, .jmp_if_zero, .jmp_if_nonzero, .table_jmp, .ret => -1,
            .store_local_elem, .store_state_elem => -2,
            .add, .sub, .mul, .div, .mod, .bit_and, .bit_or, .bit_xor, .shl, .shr, .eq, .ne, .lt, .le, .gt, .ge => -1,
            .call_builtin => 1 - @as(i16, @intCast((o.arg >> 8) & 0xff)),
            .call => 1 - @as(i16, @intCast(self.param_counts.get(@truncate(@as(u64, @bitCast(o.arg)))) orelse return error.Unsupported)),
            else => 0,
        };
    }

    fn slotEnd(o: Op) u16 {
        const u: u64 = @bitCast(o.arg);
        return switch (o.code) {
            .load_local, .store_local, .inc_local, .dec_local => @intCast(u + 1),
            .loop_step, .add_local => @intCast(@max(u & 0xFFFF, (u >> 16) & 0xFFFF) + 1),
            .load_local_elem, .store_local_elem => if (o.extent > 0) @intCast(@min(u + o.extent, max_slots + 1)) else 0,
            else => 0,
        };
    }

    /// The edges of the block-ending op at `ip`; `to` is an instruction index.
    fn edgesOf(self: *Flow, start: u32, ip: u32) Error![]Edge {
        const o = self.op(ip);
        const target: u32 = @truncate(@as(u64, @bitCast(o.arg)));
        const list = struct {
            fn list(gpa: Allocator, e: []const Edge) Error![]Edge {
                return gpa.dupe(Edge, e);
            }
        }.list;
        switch (o.code) {
            .jmp => return list(self.gpa, &.{self.follow(target, null)}),
            .jmp_if_zero, .jmp_if_nonzero => {
                // `dup` right before the test leaves the tested value on top.
                const kept = ip > start and self.op(ip - 1).code == .dup;
                const on_jump = o.code == .jmp_if_nonzero;
                return list(self.gpa, &.{
                    self.follow(target, if (kept) on_jump else null),
                    self.follow(ip + 1, if (kept) !on_jump else null),
                });
            },
            .loop_step => return list(self.gpa, &.{ self.follow(@intCast(@as(u64, @bitCast(o.arg)) >> 32), null), self.follow(ip + 1, null) }),
            .table_jmp => {
                const count: u32 = @intCast(@as(u64, @bitCast(o.arg)) >> 32);
                const edges = try self.gpa.alloc(Edge, count + 1);
                for (edges, 0..) |*e, i| e.* = self.follow(@intCast(self.prog.ops[ip + 1 + i].arg), null);
                return edges;
            },
            .call => return list(self.gpa, &.{.{ .to = ip + 1, .ip = ip + 1 }}),
            else => return &.{},
        }
    }

    fn follow(self: *const Flow, from: u32, top: ?bool) Edge {
        var e = Edge{ .to = from, .ip = from, .top = top };
        for (0..32) |_| {
            const o = self.op(e.to);
            switch (o.code) {
                .nop => e.to += 1,
                .jmp => e.to = @intCast(o.arg),
                .pop => {
                    if (e.top == null) break;
                    e.top = null;
                    e.pop = true;
                    e.to += 1;
                },
                .dup => {
                    const truth = e.top orelse break;
                    const branch = self.op(e.to + 1);
                    if (branch.code != .jmp_if_zero and branch.code != .jmp_if_nonzero) break;
                    e.cost += 1;
                    e.to = if (truth == (branch.code == .jmp_if_nonzero)) @intCast(branch.arg) else e.to + 2;
                },
                .jmp_if_zero, .jmp_if_nonzero => {
                    const truth = e.top orelse break;
                    e.top = null;
                    e.pop = true;
                    e.to = if (truth == (o.code == .jmp_if_nonzero)) @intCast(o.arg) else e.to + 1;
                },
                else => break,
            }
            e.cost += 1;
        }
        return e;
    }

    // ---- Roots ----

    fn findCycles(self: *Flow, f: *Func) Error!void {
        if (f.mark == .done) return;
        f.mark = .open;
        f.size = f.ops;
        for (f.calls) |c| {
            if (c.mark == .open) {
                self.recursive = true;
                c.recursive = true;
            } else try self.findCycles(c);
            f.size +|= c.size;
        }
        f.mark = .done;
    }

    fn canInline(self: *const Flow, root: *const Root, caller: Ctx, at: u16, callee: *const Func) bool {
        if (callee.recursive or callee.size > 80 or root.size + callee.size > 2000) return false;
        // The call depth limit is checked against native frames, so a program
        // that can hit it may only inline calls that make no further ones.
        if (self.recursive and callee.calls.len > 0) return false;
        return caller.depth < 8 and root.ctxs.items.len < 200 and
            @as(usize, caller.base) + at + callee.extent <= max_slots;
    }

    fn addRoot(self: *Flow, f: *Func, called: bool) Error!void {
        const root = try self.gpa.create(Root);
        root.* = .{ .func = f, .called = called };
        f.root = root;
        try self.roots.append(self.gpa, root);
        try root.ctxs.append(self.gpa, .{ .func = f });
        try self.layout(root, 0);
        if (root.slots > max_slots or root.max_depth > vm.max_stack) return error.Unsupported;
        if (@as(usize, root.slots + root.max_depth) * root.blocks.items.len > 1 << 18) return error.Unsupported;

        const entry = &root.blocks.items[root.ctxs.items[0].ids[self.blockAt(f, f.entry)]];
        entry.in = .{ .stack = try self.gpa.alloc(Val, root.max_depth), .sp = entry.depth, .slots = try self.gpa.alloc(Val, root.slots) };
        @memset(entry.in.?.stack, .{});
        @memset(entry.in.?.slots, .{ .undef = true });
        self.changed = true;
    }

    fn blockAt(_: *const Flow, f: *const Func, ip: u32) usize {
        return for (f.blocks, 0..) |b, i| {
            if (b.start == ip) break i;
        } else unreachable;
    }

    /// Appends the blocks of one body, with inlined callees right after the
    /// block that calls them.
    fn layout(self: *Flow, root: *Root, ctx_id: u16) Error!void {
        const ctx = root.ctxs.items[ctx_id];
        const f = ctx.func;
        root.slots = @max(root.slots, ctx.base + f.extent);
        root.max_depth = @max(root.max_depth, ctx.stack + f.max_depth);
        root.size += f.ops;
        const ids = try self.gpa.alloc(u32, f.blocks.len);
        root.ctxs.items[ctx_id].ids = ids;
        for (f.blocks, ids) |b, *id| {
            id.* = @intCast(root.blocks.items.len);
            const around: u8 = if (ctx.parent == null) 0 else root.blocks.items[ctx.after].loop;
            try root.blocks.append(self.gpa, .{
                .ctx = ctx_id,
                .start = b.start,
                .end = b.end,
                .depth = ctx.stack + b.depth,
                .loop = b.loop +| around,
                .term = if (b.term == .ret and ctx.parent != null) .leave else b.term,
                .edges = try self.gpa.dupe(Edge, b.edges),
            });
            if (b.term != .call) continue;
            const call = self.op(b.end - 1);
            const callee = self.funcs.get(@truncate(@as(u64, @bitCast(call.arg)))).?;
            const shift = vm.callShift(call);
            root.slots = @intCast(@max(root.slots, @min(ctx.base + shift, max_slots + 1)));
            if (!self.canInline(root, ctx, @intCast(shift), callee)) {
                if (callee.root == null) try self.addRoot(callee, true);
                continue;
            }
            const depth_at_call = try self.depthAtEnd(b);
            const inner: u16 = @intCast(root.ctxs.items.len);
            root.blocks.items[id.*].term = .inlined;
            root.blocks.items[id.*].enters = inner;
            try root.ctxs.append(self.gpa, .{
                .func = callee,
                .parent = ctx_id,
                .base = ctx.base + @as(u16, @intCast(shift)),
                .stack = ctx.stack + depth_at_call - callee.params,
                .ret_ip = b.end,
                .after = id.*,
                .depth = ctx.depth + 1,
            });
            try self.layout(root, inner);
        }
        // Block indexes become root-wide once every block has one.
        for (f.blocks, ids) |_, id| {
            const b = &root.blocks.items[id];
            for (b.edges) |*e| e.to = ids[e.to];
            if (b.term == .inlined) {
                const inner = &root.ctxs.items[b.enters];
                inner.after = b.edges[0].to;
                b.edges[0].to = inner.ids[self.blockAt(inner.func, inner.func.entry)];
            }
        }
        // `leave` edges need the caller's ids, resolved by the lines above.
        for (root.blocks.items) |*b| if (b.term == .leave and b.edges.len == 0) {
            const c = root.ctxs.items[b.ctx];
            if (c.parent.? == ctx_id) b.edges = try self.gpa.dupe(Edge, &.{.{ .to = c.after, .ip = c.ret_ip }});
        };
    }

    /// Operand count right before the block's last op.
    fn depthAtEnd(self: *Flow, b: FuncBlock) Error!u16 {
        var d: i16 = @intCast(b.depth);
        for (b.start..b.end - 1) |ip| d += try self.delta(self.op(@intCast(ip)));
        return @intCast(d);
    }

    // ---- Types and constants ----

    fn solve(self: *Flow, root: *Root) Error!void {
        const blocks = root.blocks.items;
        const entry = &blocks[root.ctxs.items[0].ids[self.blockAt(root.func, root.func.entry)]];
        if (root.called) for (entry.in.?.stack[0..entry.depth], root.func.param_vals[0..entry.depth]) |*v, p| {
            // Nothing has called it yet.
            if (p.kind == .none) return;
            v.* = v.join(p);
        };
        const dirty = try self.gpa.alloc(bool, blocks.len);
        defer self.gpa.free(dirty);
        for (blocks, dirty) |b, *d| d.* = b.in != null;
        var st = State{ .stack = try self.gpa.alloc(Val, root.max_depth), .sp = 0, .slots = try self.gpa.alloc(Val, root.slots) };
        var out = try st.clone(self.gpa);
        var again = true;
        while (again) {
            again = false;
            for (blocks, dirty) |*b, *d| {
                if (!d.*) continue;
                d.* = false;
                again = true;
                st.copyFrom(b.in.?);
                try self.runBlock(root, b, &st);
                if (st.dead) continue;
                for (b.edges, 0..) |e, i| {
                    if (i < 2 and !b.feasible[i]) continue;
                    out.copyFrom(st);
                    try self.takeEdge(root, b, e, &out);
                    const to = &blocks[e.to];
                    if (to.in) |*in| {
                        var grew = false;
                        for (in.stack[0..in.sp], out.stack[0..out.sp]) |*x, y| grew = widen(x, y) or grew;
                        for (in.slots, out.slots) |*x, y| grew = widen(x, y) or grew;
                        if (grew) dirty[e.to] = true;
                    } else {
                        to.in = try out.clone(self.gpa);
                        dirty[e.to] = true;
                    }
                }
            }
        }
    }

    fn widen(x: *Val, y: Val) bool {
        const j = x.join(y);
        if (j.same(x.*)) return false;
        x.* = j;
        return true;
    }

    /// Applies every op of a block. Sets `dead` and `stops_at` when one of them
    /// always traps.
    fn runBlock(self: *Flow, root: *Root, b: *Block, st: *State) Error!void {
        b.stops_at = null;
        b.feasible = .{ true, true };
        for (b.start..b.end) |ip| {
            try self.apply(root, b, @intCast(ip), st);
            if (st.dead) {
                b.stops_at = @intCast(ip);
                return;
            }
        }
    }

    /// The state on arrival at an edge's target.
    pub fn takeEdge(self: *Flow, root: *const Root, b: *const Block, e: Edge, st: *State) Error!void {
        _ = self;
        if (e.pop) {
            st.sp -= 1;
        } else if (e.top) |truth| {
            const top = &st.stack[st.sp - 1];
            if (top.boolean) top.* = .constant(if (truth) 1 else 0);
        }
        // A callee's slots hold leftovers before it runs and after it returns.
        const inner = switch (b.term) {
            .inlined => root.ctxs.items[b.enters],
            .leave => blk: {
                st.stack[st.sp - 1].ref = 0;
                break :blk root.ctxs.items[b.ctx];
            },
            else => return,
        };
        for (st.slots[inner.base..]) |*v| v.* = .{ .undef = true };
    }

    fn get(self: *Flow, root: *const Root, st: *State, ip: u32, slot: usize) Error!Val {
        const v = st.slots[slot];
        // Leftovers of an earlier scope or call: `go` jumped over a `let`.
        if (v.undef) return error.Unsupported;
        if (self.trace) |t| if (!root.resident.isSet(slot)) try t.append(self.gpa, .{ .ip = ip, .slot = @intCast(slot), .write = false });
        return v;
    }

    fn set(self: *Flow, root: *Root, st: *State, ip: u32, slot: usize, v: Val) Error!void {
        st.slots[slot] = v;
        st.slots[slot].undef = false;
        if (v.kind != .num) root.mixed.set(slot);
        if (self.trace) |t| if (!root.resident.isSet(slot)) try t.append(self.gpa, .{ .ip = ip, .slot = @intCast(slot), .write = true });
    }

    fn setState(self: *Flow, slot: usize, v: Val) void {
        if (widen(&self.states[slot], .of(v.kind))) self.changed = true;
    }

    /// A load of declared type num is guarded, so past it the value is a num.
    fn hinted(v: Val, hint: types.Hint) Val {
        return if (v.kind == .any and hint == .num) .of(.num) else v;
    }

    pub const Elem = union(enum) {
        /// Always traps.
        never,
        slot: u16,
        /// Any element of an array of this frame.
        own,
        /// A struct in a caller's frame.
        outer,
    };

    /// What an element access with index `idx` can reach.
    pub fn elemOf(_: *const Flow, root: *const Root, ctx: Ctx, o: Op, idx: Val) Error!Elem {
        if (o.extent > 0) {
            if (idx.kind == .str) return .never;
            if (!idx.known) return .own;
            // Only an unchecked index gets here, and it would reach some
            // unrelated slot.
            if (!(idx.num >= 0 and idx.num < @as(f64, @floatFromInt(o.extent))) or idx.num != @trunc(idx.num)) return error.Unsupported;
            return .{ .slot = @intCast(ctx.base + @as(usize, @intCast(o.arg)) + @as(usize, @intFromFloat(idx.num))) };
        }
        if (idx.ref == outer) return .outer;
        const slot = @as(f64, @floatFromInt(o.arg + ctx.base)) + idx.num;
        if (!idx.known or idx.ref == 0 or idx.ref == lost or !(slot >= 0 and slot < @as(f64, @floatFromInt(root.slots)))) return error.Unsupported;
        return .{ .slot = @intFromFloat(slot) };
    }

    /// `lop |v| arr` reads elements without a bounds check. If the body also
    /// assigns the index, a stray read could observe slots the JIT keeps in
    /// registers.
    fn indexIsAssigned(self: *const Flow, load_ip: u32) bool {
        const idx = self.op(load_ip - 1);
        if (idx.code != .load_local) return false;
        const slot: u64 = @bitCast(idx.arg);
        for (self.prog.ops[load_ip..], load_ip..) |raw, ip| {
            const o = self.op(@intCast(ip));
            const u: u64 = @bitCast(raw.arg);
            switch (o.code) {
                .loop_step => if (u & 0xFFFF == slot) return u >> 32 != load_ip - 1,
                .store_local, .inc_local, .dec_local => if (u == slot) return true,
                .add_local => if (u & 0xFFFF == slot) return true,
                else => {},
            }
        }
        return true;
    }

    /// The effect of one op on `st`. The code generator calls this too, so both
    /// always agree on what is known.
    pub fn apply(self: *Flow, root: *Root, b: *Block, ip: u32, st: *State) Error!void {
        const o = self.op(ip);
        const ctx = root.ctxs.items[b.ctx];
        const u: u64 = @bitCast(o.arg);
        const slot = ctx.base + @as(usize, @as(u16, @truncate(u)));
        switch (o.code) {
            .nop, .jmp, .halt => {},
            .push_num => {
                var v = Val.constant(@bitCast(o.arg));
                v.ref = if (o.ref_slots < outer) o.ref_slots else lost;
                st.push(v);
            },
            .push_str => st.push(.of(.str)),
            .pop => _ = st.pop(),
            .dup => st.push(st.stack[st.sp - 1]),
            .load_local => {
                const v = hinted(try self.get(root, st, ip, slot), o.hint);
                // Past the guard the slot itself is known to hold a number.
                if (v.kind != st.slots[slot].kind) st.slots[slot] = v;
                st.push(v);
            },
            .store_local => try self.set(root, st, ip, slot, st.pop()),
            .load_state => st.push(hinted(self.states[@intCast(o.arg)], o.hint)),
            .store_state => self.setState(@intCast(o.arg), st.pop()),
            .load_host => st.push(.of(self.hostKind(@intCast(o.arg)))),
            .check_bounds => {
                const v = st.stack[st.sp - 1];
                const bound: f64 = @floatFromInt(o.arg);
                if (v.kind == .str or o.arg <= 0) {
                    st.dead = true;
                } else if (!v.known) {
                    st.stack[st.sp - 1] = .of(.num);
                } else if (!(v.num >= 0 and v.num < bound) or v.num != @trunc(v.num)) st.dead = true;
            },
            .load_local_elem => {
                const idx = st.pop();
                switch (try self.elemOf(root, ctx, o, idx)) {
                    .never => st.dead = true,
                    .slot => |s| {
                        const v = hinted(try self.get(root, st, ip, s), o.hint);
                        if (v.kind != st.slots[s].kind) st.slots[s] = v;
                        st.push(v);
                    },
                    .own => {
                        if (self.op(ip - 1).code == .load_local and self.indexIsAssigned(ip)) return error.Unsupported;
                        var v = Val{};
                        for (slot..slot + o.extent) |s| {
                            root.resident.set(s);
                            v = v.join(try self.get(root, st, ip, s));
                        }
                        v.known = false;
                        v.num = 0;
                        st.push(hinted(v, o.hint));
                    },
                    .outer => st.push(.of(if (o.hint == .num) .num else .any)),
                }
            },
            .store_local_elem => {
                const v = st.pop();
                const idx = st.pop();
                switch (try self.elemOf(root, ctx, o, idx)) {
                    .never => st.dead = true,
                    .slot => |s| try self.set(root, st, ip, s, v),
                    .own => for (slot..slot + o.extent) |s| {
                        root.resident.set(s);
                        const old = try self.get(root, st, ip, s);
                        try self.set(root, st, ip, s, old.join(v));
                    },
                    .outer => {},
                }
            },
            .load_state_elem => {
                const idx = st.pop();
                if (idx.kind == .str) {
                    st.dead = true;
                    return;
                }
                var v = Val{};
                for (self.states[@intCast(o.arg)..][0..o.extent]) |s| v = v.join(s);
                st.push(hinted(v, o.hint));
                if (o.extent == 0) st.dead = true;
            },
            .store_state_elem => {
                const v = st.pop();
                const idx = st.pop();
                if (idx.kind == .str or o.extent == 0) {
                    st.dead = true;
                    return;
                }
                for (0..o.extent) |i| self.setState(@as(usize, @intCast(o.arg)) + i, v);
            },
            .add => {
                const r = st.pop();
                const l = st.pop();
                st.push(added(l, r));
            },
            inline .sub, .mul, .div, .mod, .bit_and, .bit_or, .bit_xor, .shl, .shr, .lt, .le, .gt, .ge => |code| {
                const r = st.pop();
                const l = st.pop();
                const compares = switch (code) {
                    .lt, .le, .gt, .ge => true,
                    else => false,
                };
                var v = if (l.known and r.known) Val.constant(vm.binaryNum(code, l.num, r.num)) else Val.of(.num);
                if (compares) v.boolean = true else if (l.ref != 0 or r.ref != 0) v.ref = lost;
                st.push(v);
            },
            .eq, .ne => {
                const r = st.pop();
                const l = st.pop();
                var v = Val{ .kind = .num, .boolean = true };
                if (l.known and r.known) {
                    v = .constant(if ((l.num == r.num) == (o.code == .eq)) 1 else 0);
                } else if ((l.kind == .num and r.kind == .str) or (l.kind == .str and r.kind == .num)) {
                    v = .constant(if (o.code == .ne) 1 else 0);
                }
                st.push(v);
            },
            .neg => {
                const v = st.pop();
                var n = if (v.known) Val.constant(-v.num) else Val.of(.num);
                if (v.ref != 0) n.ref = lost;
                st.push(n);
            },
            .bit_not => {
                const v = st.pop();
                var n = if (v.known) Val.constant(@floatFromInt(~vm.f64ToI64Sat(v.num))) else Val.of(.num);
                if (v.ref != 0) n.ref = lost;
                st.push(n);
            },
            .lnot => {
                const v = st.pop();
                st.push(if (v.known) .constant(if (isTrue(v.num)) 0 else 1) else .{ .kind = .num, .boolean = true });
            },
            .jmp_if_zero, .jmp_if_nonzero => {
                const v = st.pop();
                if (v.known) {
                    const jumps = isTrue(v.num) == (o.code == .jmp_if_nonzero);
                    b.feasible = .{ jumps, !jumps };
                }
            },
            .table_jmp => _ = st.pop(),
            .loop_step => {
                // Bumps the number without touching the type.
                const v = try self.get(root, st, ip, slot);
                const limit = ctx.base + @as(usize, @as(u16, @truncate(u >> 16)));
                _ = try self.get(root, st, ip, limit);
                var n = Val.of(v.kind);
                if (v.ref != 0) n.ref = lost;
                try self.set(root, st, ip, slot, n);
            },
            .add_local => {
                const dest = try self.get(root, st, ip, slot);
                const src = try self.get(root, st, ip, ctx.base + @as(usize, @as(u16, @truncate(u >> 16))));
                try self.set(root, st, ip, slot, added(dest, src));
            },
            .inc_local => {
                const v = try self.get(root, st, ip, slot);
                try self.set(root, st, ip, slot, added(v, .constant(1)));
            },
            .dec_local => {
                const v = try self.get(root, st, ip, slot);
                var n = if (v.known) Val.constant(v.num - 1) else Val.of(.num);
                if (v.ref != 0) n.ref = lost;
                try self.set(root, st, ip, slot, n);
            },
            .call_builtin => {
                const id: types.Builtin = @fromBackingInt(@intCast(@as(u8, @truncate(u))));
                const arity: u16 = @as(u8, @truncate(u >> 8));
                st.sp -= arity;
                st.push(builtinResult(id, st.stack[st.sp..][0..arity]));
            },
            .call => if (b.term == .call) try self.applyCall(root, ctx, o, ip, st),
            .ret => if (b.term == .ret) {
                const v = st.stack[st.sp - 1];
                if (widen(&root.func.result, .of(v.kind))) self.changed = true;
            },
            // Fused ops never survive `plain`.
            else => return error.Unsupported,
        }
    }

    pub fn hostKind(self: *const Flow, idx: usize) Kind {
        const declared: types.StaticType = if (idx < self.prog.host_types.len) self.prog.host_types[idx] else .num;
        return switch (declared) {
            .num => .num,
            .str => .str,
            .dynamic => .any,
        };
    }

    fn applyCall(self: *Flow, root: *Root, ctx: Ctx, o: Op, ip: u32, st: *State) Error!void {
        const callee = self.funcs.get(@truncate(@as(u64, @bitCast(o.arg)))).?;
        const base = ctx.base + vm.callShift(o);
        if (base > st.slots.len) return error.Unsupported;
        st.sp -= callee.params;
        for (st.stack[st.sp..][0..callee.params], callee.param_vals[0..callee.params]) |arg, *p| {
            if (arg.ref == lost) return error.Unsupported;
            var passed = Val.of(arg.kind);
            if (arg.ref != 0) passed.ref = outer;
            if (widen(p, passed)) self.changed = true;
            if (arg.ref == 0 or arg.ref == outer) continue;
            // The callee may read and write the struct this points to.
            const first = @as(f64, @floatFromInt(base)) + arg.num;
            if (!(first >= 0 and first + @as(f64, @floatFromInt(arg.ref)) <= @as(f64, @floatFromInt(st.slots.len)))) return error.Unsupported;
            for (0..arg.ref) |i| {
                const s = @as(usize, @intFromFloat(first)) + i;
                root.resident.set(s);
                _ = try self.get(root, st, ip, s);
                try self.set(root, st, ip, s, .of(.any));
            }
        }
        for (st.slots[@min(base, st.slots.len)..]) |*v| v.* = .{ .undef = true };
        if (callee.result.kind == .none) {
            st.dead = true;
        } else st.push(callee.result);
    }

    pub fn isTrue(n: f64) bool {
        return n < 0 or n > 0;
    }

    fn added(l: Val, r: Val) Val {
        if (l.kind == .str or r.kind == .str) return .of(.str);
        if (l.kind != .num or r.kind != .num) return .of(.any);
        var v = if (l.known and r.known) Val.constant(l.num + r.num) else Val.of(.num);
        // Reference plus field offset: still a reference, to that field.
        if (l.known and r.known) {
            v.ref = if (r.ref != 0) r.ref else l.ref;
        } else if ((l.ref == outer and r.known) or (r.ref == outer and l.known)) {
            v.ref = outer;
        } else if (l.ref != 0 or r.ref != 0) {
            v.ref = lost;
        }
        return v;
    }

    fn builtinResult(id: types.Builtin, args: []const Val) Val {
        switch (id) {
            .fmt, .dbg_in, .str_sub => return .of(.str),
            else => {},
        }
        const arity = vm.mathArity(id);
        if (arity == 0 or arity != args.len) return .of(.num);
        for (args) |a| if (!a.known) return .of(.num);
        switch (id) {
            inline else => |math_id| switch (comptime vm.mathArity(math_id)) {
                1 => return .constant(vm.mathFn(math_id)(args[0].num)),
                2 => return .constant(vm.mathFn(math_id)(args[0].num, args[1].num)),
                3 => return .constant(vm.mathFn(math_id)(args[0].num, args[1].num, args[2].num)),
                else => unreachable,
            },
        }
    }

    // ---- Liveness ----

    fn findLive(self: *Flow, root: *Root) Error!void {
        const blocks = root.blocks.items;
        var st = State{ .stack = try self.gpa.alloc(Val, root.max_depth), .sp = 0, .slots = try self.gpa.alloc(Val, root.slots) };
        var used: std.ArrayList(Use) = .empty;
        // Residency is final now, so resident slots stay out of the trace.
        for (blocks) |*b| {
            const in = b.in orelse continue;
            used = .empty;
            self.trace = &used;
            st.copyFrom(in);
            try self.runBlock(root, b, &st);
            self.trace = null;
            b.uses = used.items;
        }
        var again = true;
        while (again) {
            again = false;
            var i = blocks.len;
            while (i > 0) {
                i -= 1;
                const b = &blocks[i];
                if (b.in == null) continue;
                var live: SlotSet = .empty;
                // Nothing runs after an op that never completes.
                if (b.stops_at == null) {
                    for (b.edges, 0..) |e, n| {
                        if (n >= 2 or b.feasible[n]) live.setUnion(blocks[e.to].live_in);
                    }
                }
                b.live_out = live;
                var n = b.uses.len;
                while (n > 0) {
                    n -= 1;
                    live.setValue(b.uses[n].slot, !b.uses[n].write);
                }
                if (!live.eql(b.live_in)) {
                    b.live_in = live;
                    again = true;
                }
            }
        }
    }
};
