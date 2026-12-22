const std = @import("std");
const types = @import("types.zig");
const vm = @import("vm.zig");
const jit = @import("jit.zig");

pub const Op = types.Op;
pub const OpCode = types.OpCode;
pub const Builtin = types.Builtin;
pub const Value = types.Value;
pub const TagDef = types.TagDef;
pub const FuncDef = types.FuncDef;
pub const Prog = vm.Prog;

const max_ops = 8192;
const max_locals = 128;
const max_tags = 64;
const max_funcs = 64;
const max_host_tags = types.max_host_tags;
const max_loops = 16;
const max_breaks = 64;
const max_modules = 16;
// Every nested expression, unary operator and block costs one level. Hosts run
// the compiler on 1 MB stacks (Windows main thread, Mono workers).
const max_nesting = 128;

pub const DataType = enum {
    unknown,
    num,
    str,

    fn hint(self: DataType) types.Hint {
        return switch (self) {
            .unknown => .none,
            .num => .num,
            .str => .str,
        };
    }

    fn static(self: DataType) types.StaticType {
        return switch (self) {
            .unknown => .dynamic,
            .num => .num,
            .str => .str,
        };
    }
};

pub const CompileError = error{
    OutOfOps,
    OutOfMemory,
    StringPoolOverflow,
    StringLiteralTooLong,
    TooManyHostTags,
    TooManyLocals,
    TooManyStates,
    SyntaxError,
    IndexOutOfBounds,
    ExpectedArrayDimension,
    ExpectedClosingBracket,
    TooManyDimensions,
    DimensionMismatch,
    ArraySizeMismatch,
    TooManyFuncs,
    TooManyCalls,
    UndefinedFunction,
    MissingReturn,
    ExpectedFunctionBody,
    ArgumentCountMismatch,

    // Static compile-time safety checks
    UndefinedVariable,
    CannotAssignToConstant,
    BreakOutsideLoop,
    ContinueOutsideLoop,
    TypeMismatch,
    UnknownType,
    InvalidJumpTarget,
    StackUnderflow,
    StackOverflow,
    StackMismatch,
    LifetimeError,
    DuplicateVariable,
    TooManyTags,
    TooManyJumps,
    NestingTooDeep,
};

/// Where and why the last compileSource call on this thread failed.
pub const Diagnostic = struct {
    err: ?(CompileError || error{TooManyPrograms}) = null,
    line: u32 = 0,
};
pub threadlocal var last_diagnostic: Diagnostic = .{};

pub const TokenType = enum {
    eof,
    // Unknown character, unterminated string or unterminated block comment.
    invalid,
    number,
    string,
    ident,
    host_tag,
    kw_let,
    kw_sta,
    kw_con,
    kw_if,
    kw_lf,
    kw_el,
    kw_lop,
    kw_out,
    kw_skp,
    kw_fun,
    kw_ret,
    kw_tag,
    kw_tru,
    kw_fls,
    kw_stu,
    kw_enm,
    kw_jmp,
    kw_go,
    label,

    plus,
    minus,
    star,
    slash,
    percent,

    amp,
    pipe,
    caret,
    tilde,
    less_less,
    greater_greater,

    and_and,
    or_or,
    bang,

    equal,
    plus_equal,
    minus_equal,
    star_equal,
    slash_equal,

    equal_equal,
    bang_equal,
    less,
    less_equal,
    greater,
    greater_equal,

    question,
    colon,
    arrow,
    at,
    dot,
    dot_dot,
    dot_dot_equal,

    l_paren,
    r_paren,
    l_brace,
    r_brace,
    l_bracket,
    r_bracket,
    comma,
    semicolon,
};

pub const Token = struct {
    tag: TokenType,
    text: []const u8,
    num_val: f64 = 0.0,
    pos: usize = 0,
};

pub const Lexer = struct {
    src: []const u8,
    pos: usize = 0,
    open_comment: bool = false,

    pub fn init(src: []const u8) Lexer {
        return .{ .src = src, .pos = 0 };
    }

    fn peekChar(self: *Lexer) ?u8 {
        if (self.pos >= self.src.len) return null;
        return self.src[self.pos];
    }

    fn nextChar(self: *Lexer) ?u8 {
        if (self.pos >= self.src.len) return null;
        const c = self.src[self.pos];
        self.pos += 1;
        return c;
    }

    fn skipWhitespaceAndComments(self: *Lexer) void {
        while (self.pos < self.src.len) {
            const c = self.src[self.pos];
            if (c == ' ' or c == '\t' or c == '\r' or c == '\n') {
                self.pos += 1;
                continue;
            }
            if (c == '/' and self.pos + 1 < self.src.len) {
                const next = self.src[self.pos + 1];
                if (next == '/') {
                    self.pos += 2;
                    while (self.pos < self.src.len and self.src[self.pos] != '\n') {
                        self.pos += 1;
                    }
                    continue;
                } else if (next == '*') {
                    const end = std.mem.indexOfPos(u8, self.src, self.pos + 2, "*/") orelse {
                        self.pos = self.src.len;
                        self.open_comment = true;
                        return;
                    };
                    self.pos = end + 2;
                    continue;
                }
            }
            break;
        }
    }

    pub fn nextToken(self: *Lexer) Token {
        self.skipWhitespaceAndComments();
        const start = self.pos;
        var tok = self.scanToken();
        tok.pos = start;
        return tok;
    }

    fn scanToken(self: *Lexer) Token {
        if (self.pos >= self.src.len) {
            // Reported once so lookahead loops still reach eof.
            const tag: TokenType = if (self.open_comment) .invalid else .eof;
            self.open_comment = false;
            return .{ .tag = tag, .text = "" };
        }

        const start = self.pos;
        const c = self.nextChar().?;

        if (c == '#') {
            while (self.peekChar()) |ch| {
                if (std.ascii.isAlphanumeric(ch) or ch == '_') {
                    _ = self.nextChar();
                } else break;
            }
            return .{ .tag = .host_tag, .text = self.src[start + 1 .. self.pos] };
        }

        if (c == '$') {
            while (self.peekChar()) |ch| {
                if (std.ascii.isAlphanumeric(ch) or ch == '_') {
                    _ = self.nextChar();
                } else break;
            }
            return .{ .tag = .label, .text = self.src[start + 1 .. self.pos] };
        }

        if (std.ascii.isDigit(c) or (c == '.' and self.peekChar() != null and std.ascii.isDigit(self.peekChar().?))) {
            var has_dot = (c == '.');
            while (self.peekChar()) |ch| {
                if (ch == '.' and !has_dot) {
                    if (self.pos + 1 < self.src.len and self.src[self.pos + 1] == '.') {
                        break;
                    }
                    has_dot = true;
                    _ = self.nextChar();
                } else if (std.ascii.isDigit(ch)) {
                    _ = self.nextChar();
                } else break;
            }
            const num_str = self.src[start..self.pos];
            const val = std.fmt.parseFloat(f64, num_str) catch 0.0;
            return .{ .tag = .number, .text = num_str, .num_val = val };
        }

        if (std.ascii.isAlphabetic(c) or c == '_') {
            while (self.peekChar()) |ch| {
                if (std.ascii.isAlphanumeric(ch) or ch == '_') {
                    _ = self.nextChar();
                } else break;
            }
            const ident = self.src[start..self.pos];
            const kw = if (std.mem.eql(u8, ident, "let")) TokenType.kw_let
                else if (std.mem.eql(u8, ident, "sta")) TokenType.kw_sta
                else if (std.mem.eql(u8, ident, "con")) TokenType.kw_con
                else if (std.mem.eql(u8, ident, "if")) TokenType.kw_if
                else if (std.mem.eql(u8, ident, "lf")) TokenType.kw_lf
                else if (std.mem.eql(u8, ident, "el")) TokenType.kw_el
                else if (std.mem.eql(u8, ident, "lop")) TokenType.kw_lop
                else if (std.mem.eql(u8, ident, "out")) TokenType.kw_out
                else if (std.mem.eql(u8, ident, "skp")) TokenType.kw_skp
                else if (std.mem.eql(u8, ident, "fun")) TokenType.kw_fun
                else if (std.mem.eql(u8, ident, "ret")) TokenType.kw_ret
                else if (std.mem.eql(u8, ident, "tag")) TokenType.kw_tag
                else if (std.mem.eql(u8, ident, "tru")) TokenType.kw_tru
                else if (std.mem.eql(u8, ident, "fls")) TokenType.kw_fls
                else if (std.mem.eql(u8, ident, "stu")) TokenType.kw_stu
                else if (std.mem.eql(u8, ident, "enm")) TokenType.kw_enm
                else if (std.mem.eql(u8, ident, "jmp")) TokenType.kw_jmp
                else if (std.mem.eql(u8, ident, "go")) TokenType.kw_go
                else TokenType.ident;
            return .{ .tag = kw, .text = ident };
        }

        if (c == '"') {
            while (self.peekChar()) |ch| {
                if (ch == '"') {
                    _ = self.nextChar();
                    return .{ .tag = .string, .text = self.src[start..self.pos] };
                }
                if (ch == '\\' and self.pos + 1 < self.src.len) {
                    _ = self.nextChar();
                }
                _ = self.nextChar();
            }
            return .{ .tag = .invalid, .text = self.src[start..self.pos] };
        }

        switch (c) {
            '+' => {
                if (self.matchChar('=')) return .{ .tag = .plus_equal, .text = "+=" };
                return .{ .tag = .plus, .text = "+" };
            },
            '-' => {
                if (self.matchChar('=')) return .{ .tag = .minus_equal, .text = "-=" };
                return .{ .tag = .minus, .text = "-" };
            },
            '*' => {
                if (self.matchChar('=')) return .{ .tag = .star_equal, .text = "*=" };
                return .{ .tag = .star, .text = "*" };
            },
            '/' => {
                if (self.matchChar('=')) return .{ .tag = .slash_equal, .text = "/=" };
                return .{ .tag = .slash, .text = "/" };
            },
            '%' => return .{ .tag = .percent, .text = "%" },
            '&' => {
                if (self.matchChar('&')) return .{ .tag = .and_and, .text = "&&" };
                return .{ .tag = .amp, .text = "&" };
            },
            '|' => {
                if (self.matchChar('|')) return .{ .tag = .or_or, .text = "||" };
                return .{ .tag = .pipe, .text = "|" };
            },
            '^' => return .{ .tag = .caret, .text = "^" },
            '~' => return .{ .tag = .tilde, .text = "~" },
            '!' => {
                if (self.matchChar('=')) return .{ .tag = .bang_equal, .text = "!=" };
                return .{ .tag = .bang, .text = "!" };
            },
            '=' => {
                if (self.matchChar('=')) return .{ .tag = .equal_equal, .text = "==" };
                if (self.matchChar('>')) return .{ .tag = .arrow, .text = "=>" };
                return .{ .tag = .equal, .text = "=" };
            },
            '<' => {
                if (self.matchChar('<')) return .{ .tag = .less_less, .text = "<<" };
                if (self.matchChar('=')) return .{ .tag = .less_equal, .text = "<=" };
                return .{ .tag = .less, .text = "<" };
            },
            '>' => {
                if (self.matchChar('>')) return .{ .tag = .greater_greater, .text = ">>" };
                if (self.matchChar('=')) return .{ .tag = .greater_equal, .text = ">=" };
                return .{ .tag = .greater, .text = ">" };
            },
            '.' => {
                if (self.matchChar('.')) {
                    if (self.matchChar('=')) return .{ .tag = .dot_dot_equal, .text = "..=" };
                    return .{ .tag = .dot_dot, .text = ".." };
                }
                return .{ .tag = .dot, .text = "." };
            },
            '@' => return .{ .tag = .at, .text = "@" },
            '?' => return .{ .tag = .question, .text = "?" },
            ':' => return .{ .tag = .colon, .text = ":" },
            '(' => return .{ .tag = .l_paren, .text = "(" },
            ')' => return .{ .tag = .r_paren, .text = ")" },
            '{' => return .{ .tag = .l_brace, .text = "{" },
            '}' => return .{ .tag = .r_brace, .text = "}" },
            '[' => return .{ .tag = .l_bracket, .text = "[" },
            ']' => return .{ .tag = .r_bracket, .text = "]" },
            ',' => return .{ .tag = .comma, .text = "," },
            ';' => return .{ .tag = .semicolon, .text = ";" },
            else => return .{ .tag = .invalid, .text = self.src[start..self.pos] },
        }
    }

    fn matchChar(self: *Lexer, expected: u8) bool {
        if (self.pos < self.src.len and self.src[self.pos] == expected) {
            self.pos += 1;
            return true;
        }
        return false;
    }
};

const LoopContext = struct {
    breaks: [max_breaks]usize = undefined,
    break_count: usize = 0,
    continues: [max_breaks]usize = undefined,
    continue_count: usize = 0,
};


pub const Compiler = struct {
    lexer: Lexer,
    cur: Token,
    peek: Token,

    ops: [max_ops]Op = undefined,
    op_count: usize = 0,

    string_bytes: [65536]u8 = undefined,
    string_len: usize = 0,

    locals: [max_locals][]const u8 = undefined,
    local_types: [max_locals]DataType = @splat(.unknown),
    local_consts: [max_locals]bool = @splat(false),
    // Known value of a constant-folded `con`.
    local_values: [max_locals]?Value = @splat(null),
    local_count: usize = 0,

    // Top-level folded `con`s, visible inside functions and tags, which run in
    // their own frame and cannot read the main program's locals.
    consts: [64]ConstBinding = undefined,
    const_count: usize = 0,

    states: [max_locals][]const u8 = undefined,
    state_types: [max_locals]DataType = @splat(.unknown),
    state_funcs: [max_locals]?[]const u8 = @splat(null),
    state_inits: [max_locals]Value = undefined,
    state_count: usize = 0,

    host_tags: [max_host_tags][]const u8 = undefined,
    host_tag_count: usize = 0,
    // Type codes by host tag index; tags past the end are numbers.
    host_types: []const u8 = &.{},

    tags: [max_tags]TagDef = undefined,
    // Set for `tag T => f;` while `f` is still undeclared.
    tag_func_refs: [max_tags]?[]const u8 = @splat(null),
    tag_count: usize = 0,

    funcs: [max_funcs]FuncDef = undefined,
    func_ret_types: [max_funcs]DataType = @splat(.unknown),
    func_ret_structs: [max_funcs]?[]const u8 = @splat(null),
    func_param_annots: [max_funcs][8]?TypeAnnotation = @splat(@splat(null)),
    func_count: usize = 0,

    modules: [max_modules]ModuleBinding = undefined,
    module_count: usize = 0,

    loops: [max_loops]LoopContext = undefined,
    loop_depth: usize = 0,
    labels: [64]Label = undefined,
    label_count: usize = 0,
    label_fixups: [64]LabelFixup = undefined,
    label_fixup_count: usize = 0,
    jmp_contexts: [8]JmpContext = undefined,
    jmp_depth: usize = 0,
    scope_depth: usize = 0,
    frame: Frame = .{},
    local_scope_depth: [max_locals]usize = @splat(0),
    arrays: [64]ArrayVar = undefined,
    array_count: usize = 0,
    struct_defs: [16]StructDef = undefined,
    struct_def_count: usize = 0,
    enum_defs: [16]EnumDef = undefined,
    enum_def_count: usize = 0,
    struct_vars: [32]StructVar = undefined,
    struct_var_count: usize = 0,
    method_name_buf: [2048]u8 = undefined,
    method_name_len: usize = 0,

    call_fixups: [64]CallFixup = undefined,
    call_fixup_count: usize = 0,
    current_func_had_ret: bool = false,
    current_func_ret_type: DataType = .unknown,
    current_func_ret_is_slf: bool = false,
    current_func_ret_struct: ?[]const u8 = null,
    current_func_slf_slot: usize = 0,
    current_func_name: ?[]const u8 = null,
    // Also the type of a block's or branch's value once it is parsed.
    last_expr_type: DataType = .unknown,
    // Joined type of the current function's or tag's `ret`s; null before one.
    ret_type: ?DataType = null,
    last_stmt: StmtKind = .none,
    nesting: usize = 0,
    // Set while parsing an interpolated expression, whose lexer positions are
    // relative to the expression text.
    error_pos: ?usize = null,
    copy_depth: usize = 0,
    expr_depth: usize = 0,
    last_chain_recv: ?SlfRecv = null,

    allocator: std.mem.Allocator,
    // Compile-time scratch, released with the compiler.
    arena: std.heap.ArenaAllocator,

    /// First index of each table the current function or tag may see. Outer
    /// entries live in another runtime frame; only `sta` ones stay reachable.
    const Frame = struct {
        local: usize = 0,
        array: usize = 0,
        struct_var: usize = 0,
        label: usize = 0,
        label_fixup: usize = 0,
        loop: usize = 0,
        jmp: usize = 0,
    };

    const ConstBinding = struct { name: []const u8, value: Value };

    /// What a statement leaves behind: nothing, a value on the stack, or no
    /// fallthrough at all (ret/out/skp/go).
    const StmtKind = enum { none, value, diverges };

    const Cursor = struct { lexer: Lexer, cur: Token, peek: Token };

    fn cursor(self: *Compiler) Cursor {
        return .{ .lexer = self.lexer, .cur = self.cur, .peek = self.peek };
    }

    fn setCursor(self: *Compiler, c: Cursor) void {
        self.lexer = c.lexer;
        self.cur = c.cur;
        self.peek = c.peek;
    }

    pub const Label = struct {
        name: []const u8,
        ip: usize,
    };

    pub const LabelFixup = struct {
        name: []const u8,
        op_idx: usize,
    };

    pub const JmpContext = struct {
        breaks: [max_breaks]usize = undefined,
        break_count: usize = 0,
        loop_depth: usize = 0,
    };

    pub const CallFixup = struct {
        op_idx: usize,
        func_name: []const u8,
        frame_offset: usize,
        arg_count: usize,
        arg_structs: [8]?[]const u8,
    };

    pub const ArrayInfo = struct {
        dims: [4]u32 = [_]u32{ 0, 0, 0, 0 },
        dim_count: u8 = 0,
        total_elements: u32 = 0,
        elem_type: DataType = .unknown,
        is_state: bool = false,
        is_const: bool = false,
        base_slot: usize = 0,

        pub fn stride(self: ArrayInfo, dim_idx: usize) u32 {
            var s: u32 = 1;
            var i = self.dim_count;
            while (i > dim_idx + 1) {
                i -= 1;
                s *= self.dims[i];
            }
            return s;
        }
    };

    pub const StructField = struct {
        name: []const u8,
        offset: usize,
        data_type: DataType,
        struct_name: ?[]const u8 = null,
        slot_count: usize = 1,
    };

    pub const StructDef = struct {
        name: []const u8,
        fields: [16]StructField = undefined,
        field_count: usize = 0,
        total_slots: usize = 0,
        methods: [16]StructMethod = undefined,
        method_count: usize = 0,

        pub const StructMethod = struct {
            name: []const u8,
            func_name: []const u8,
            uses_slf: bool,
        };

        pub fn addField(self: *StructDef, name: []const u8, dt: DataType, child_struct: ?[]const u8, slot_cnt: usize) CompileError!void {
            if (self.field_count >= 16) return error.TooManyLocals;
            const off = self.total_slots;
            self.fields[self.field_count] = .{
                .name = name,
                .offset = off,
                .data_type = dt,
                .struct_name = child_struct,
                .slot_count = slot_cnt,
            };
            self.field_count += 1;
            self.total_slots += slot_cnt;
        }

        pub fn addMethod(self: *StructDef, name: []const u8, func_name: []const u8, uses_slf: bool) CompileError!void {
            if (self.method_count >= 16) return error.TooManyFuncs;
            self.methods[self.method_count] = .{
                .name = name,
                .func_name = func_name,
                .uses_slf = uses_slf,
            };
            self.method_count += 1;
        }

        pub fn findField(self: *const StructDef, name: []const u8) ?StructField {
            for (self.fields[0..self.field_count]) |f| {
                if (std.mem.eql(u8, f.name, name)) return f;
            }
            return null;
        }

        pub fn findMethod(self: *const StructDef, name: []const u8) ?StructMethod {
            for (self.methods[0..self.method_count]) |m| {
                if (std.mem.eql(u8, m.name, name)) return m;
            }
            return null;
        }
    };

    pub const StructVar = struct {
        name: []const u8,
        struct_name: []const u8,
        base_slot: usize,
        owned_base_slot: ?usize = null,
        is_state: bool = false,
        scope_depth: usize = 0,
        is_reference: bool = false,
        is_const: bool = false,
        // base_slot holds a runtime frame offset instead of the struct itself.
        is_param_ref: bool = false,
        owned_is_state: bool = false,
    };

    /// A struct (or nested struct field) named in the source.
    const StructRef = struct {
        struct_name: []const u8,
        base: usize,
        off: usize = 0,
        is_state: bool = false,
        is_param_ref: bool = false,
        is_const: bool = false,
        scope_depth: usize = 0,
    };

    /// Frame-relative struct offsets pushed as call arguments. They depend on
    /// the callee frame base, which later arguments can still move.
    const RefArgs = struct {
        ops: [9]usize = undefined,
        targets: [9]usize = undefined,
        count: usize = 0,

        fn add(self: *RefArgs, op: usize, target: usize) void {
            self.ops[self.count] = op;
            self.targets[self.count] = target;
            self.count += 1;
        }
    };

    // Receiver descriptor for `: slf` method chaining (`p.a().b()`).
    // `slf` always aliases the original receiver object, so a chained link
    // re-emits the receiver push from this static description instead of
    // reusing the runtime value on the stack.
    pub const SlfRecv = struct {
        struct_name: []const u8,
        svar_base: usize,
        total_off: usize,
        is_param_ref: bool,
        is_state: bool,
        eff_base: usize = 0,
        eff_valid: bool = false,
        link_off: usize = 0,
    };

    pub const EnumVariant = struct {
        name: []const u8,
        num_val: f64 = 0.0,
        str_val: ?[]const u8 = null,
    };

    pub const EnumDef = struct {
        name: []const u8,
        is_str: bool = false,
        variants: [32]EnumVariant = undefined,
        variant_count: usize = 0,

        pub fn addVariant(self: *EnumDef, name: []const u8, num_val: f64, str_val: ?[]const u8) CompileError!void {
            if (self.variant_count >= 32) return error.TooManyLocals;
            self.variants[self.variant_count] = .{
                .name = name,
                .num_val = num_val,
                .str_val = str_val,
            };
            self.variant_count += 1;
        }

        pub fn findVariant(self: *const EnumDef, name: []const u8) ?EnumVariant {
            for (self.variants[0..self.variant_count]) |v| {
                if (std.mem.eql(u8, v.name, name)) return v;
            }
            return null;
        }
    };

    pub const TypeAnnotation = struct {
        data_type: DataType = .unknown,
        array: ?ArrayInfo = null,
        struct_name: ?[]const u8 = null,
        is_copy: bool = false,
        is_const: bool = false,
    };

    pub const ArrayVar = struct {
        name: []const u8,
        info: ArrayInfo,
    };

    pub const ModuleKind = enum {
        std,
        mat,
        dbg,
        fmt,
        rng,
        str,
        hsh,
        nos,
    };

    pub const ModuleBinding = struct {
        name: []const u8,
        kind: ModuleKind,
    };

    pub fn init(self: *Compiler, src: []const u8, allocator: std.mem.Allocator) void {
        self.* = .{
            .lexer = Lexer.init(src),
            .cur = undefined,
            .peek = undefined,
            .allocator = allocator,
            .arena = .init(allocator),
        };
        self.cur = self.lexer.nextToken();
        self.peek = self.lexer.nextToken();
    }

    fn enter(self: *Compiler) CompileError!void {
        if (self.nesting >= max_nesting) return error.NestingTooDeep;
        self.nesting += 1;
    }

    fn leave(self: *Compiler) void {
        self.nesting -= 1;
    }

    fn expect(self: *Compiler, tag: TokenType) CompileError!void {
        if (!self.match(tag)) return error.SyntaxError;
    }

    fn expectIdent(self: *Compiler) CompileError![]const u8 {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const name = self.cur.text;
        self.advance();
        return name;
    }

    fn advance(self: *Compiler) void {
        self.cur = self.peek;
        self.peek = self.lexer.nextToken();
    }

    fn match(self: *Compiler, tag: TokenType) bool {
        if (self.cur.tag == tag) {
            self.advance();
            return true;
        }
        return false;
    }

    fn emit(self: *Compiler, code: OpCode, arg: i64) CompileError!usize {
        if (self.op_count >= max_ops) return error.OutOfOps;
        const idx = self.op_count;
        self.ops[idx] = .{ .code = code, .arg = arg };
        self.op_count += 1;
        return idx;
    }

    fn emitLoad(self: *Compiler, code: OpCode, slot: usize, data_type: DataType) CompileError!void {
        const idx = try self.emit(code, @intCast(slot));
        self.ops[idx].hint = data_type.hint();
    }

    fn emitElem(self: *Compiler, code: OpCode, arr: ArrayInfo) CompileError!void {
        const idx = try self.emit(code, @intCast(arr.base_slot));
        self.ops[idx].hint = arr.elem_type.hint();
        self.ops[idx].extent = arr.total_elements;
    }

    /// Pushes part of a struct reference. The offset may be patched later.
    fn emitRefPush(self: *Compiler, offset: usize, struct_name: []const u8) CompileError!usize {
        const idx = try self.emit(.push_num, @bitCast(@as(f64, @floatFromInt(offset))));
        const sdef = self.findStructDef(struct_name) orelse return error.UnknownType;
        self.ops[idx].ref_slots = @intCast(@min(sdef.total_slots, 255));
        return idx;
    }

    /// Declared type of the `off`-th slot of a struct, through nested ones.
    fn slotType(self: *Compiler, struct_name: []const u8, off: usize) DataType {
        const sdef = self.findStructDef(struct_name) orelse return .unknown;
        for (sdef.fields[0..sdef.field_count]) |f| {
            if (off < f.offset or off >= f.offset + f.slot_count) continue;
            return if (f.struct_name) |child| self.slotType(child, off - f.offset) else f.data_type;
        }
        return .unknown;
    }

    fn patchJump(self: *Compiler, jump_idx: usize, target_ip: usize) void {
        self.ops[jump_idx].arg = @intCast(target_ip);
    }

    fn addString(self: *Compiler, text: []const u8) CompileError!i64 {
        if (text.len > types.max_str_len) return error.StringLiteralTooLong;
        const offset = self.string_len;
        const len = text.len;
        if (offset + len > self.string_bytes.len) return error.StringPoolOverflow;
        @memcpy(self.string_bytes[offset .. offset + len], text);
        self.string_len += len;
        const packed_val: u64 = @as(u64, @intCast(offset)) | (@as(u64, @intCast(len)) << 32);
        return @bitCast(packed_val);
    }

    fn addStringUnescaped(self: *Compiler, text: []const u8) CompileError!i64 {
        const offset = self.string_len;
        var write_pos = offset;
        var i: usize = 0;
        while (i < text.len) {
            if (write_pos - offset >= types.max_str_len) return error.StringLiteralTooLong;
            if (write_pos >= self.string_bytes.len) return error.StringPoolOverflow;
            if (text[i] == '{' and i + 1 < text.len and text[i + 1] == '{') {
                self.string_bytes[write_pos] = '{';
                write_pos += 1;
                i += 2;
            } else if (text[i] == '}' and i + 1 < text.len and text[i + 1] == '}') {
                self.string_bytes[write_pos] = '}';
                write_pos += 1;
                i += 2;
            } else if (text[i] == '\\' and i + 1 < text.len) {
                const esc = text[i + 1];
                const ch: u8 = switch (esc) {
                    'n' => '\n',
                    'r' => '\r',
                    't' => '\t',
                    '\\' => '\\',
                    '"' => '"',
                    else => esc,
                };
                self.string_bytes[write_pos] = ch;
                write_pos += 1;
                i += 2;
            } else {
                self.string_bytes[write_pos] = text[i];
                write_pos += 1;
                i += 1;
            }
        }
        const len = write_pos - offset;
        self.string_len = write_pos;
        const packed_val: u64 = @as(u64, @intCast(offset)) | (@as(u64, @intCast(len)) << 32);
        return @bitCast(packed_val);
    }

    fn getOrAddHostTag(self: *Compiler, name: []const u8) CompileError!usize {
        for (self.host_tags[0..self.host_tag_count], 0..) |tag_name, i| {
            if (std.mem.eql(u8, tag_name, name)) return i;
        }
        if (self.host_tag_count >= max_host_tags) return error.TooManyHostTags;
        const idx = self.host_tag_count;
        self.host_tags[idx] = name;
        self.host_tag_count += 1;
        return idx;
    }

    fn hostTagType(self: *const Compiler, idx: usize) types.StaticType {
        return if (idx < self.host_types.len) .fromCode(self.host_types[idx]) else .num;
    }

    /// Host tags the code reachable from `entry` may read, as a bit per tag.
    fn hostUse(self: *Compiler, entry: usize) CompileError!u128 {
        const scratch = self.arena.allocator();
        const seen = scratch.alloc(bool, self.op_count) catch return error.OutOfMemory;
        defer scratch.free(seen);
        @memset(seen, false);
        const worklist = scratch.alloc(usize, self.op_count) catch return error.OutOfMemory;
        defer scratch.free(worklist);
        var count: usize = 0;
        const push = struct {
            fn push(list: []usize, n: *usize, marks: []bool, ip: usize) void {
                if (ip >= marks.len or marks[ip]) return;
                marks[ip] = true;
                list[n.*] = ip;
                n.* += 1;
            }
        }.push;
        push(worklist, &count, seen, entry);
        var used: u128 = 0;
        while (count > 0) {
            count -= 1;
            const ip = worklist[count];
            const op = self.ops[ip];
            const u: u64 = @bitCast(op.arg);
            switch (op.code) {
                .ret, .halt => continue,
                .load_host => used |= @as(u128, 1) << @intCast(op.arg),
                .jmp => {
                    push(worklist, &count, seen, @intCast(op.arg));
                    continue;
                },
                .jmp_if_zero, .jmp_if_nonzero => push(worklist, &count, seen, @intCast(op.arg)),
                .call => push(worklist, &count, seen, @as(u32, @truncate(u))),
                .loop_step => push(worklist, &count, seen, @as(u32, @truncate(u >> 32))),
                .table_jmp => {
                    // The table is a run of `jmp`s right after the op.
                    const len: usize = @as(u32, @truncate(u >> 32));
                    for (0..len + 1) |i| push(worklist, &count, seen, ip + 1 + i);
                    continue;
                },
                else => {},
            }
            push(worklist, &count, seen, ip + 1);
        }
        return used;
    }

    fn findLocal(self: *Compiler, name: []const u8) ?usize {
        var i = self.local_count;
        while (i > self.frame.local) {
            i -= 1;
            if (std.mem.eql(u8, self.locals[i], name)) return i;
        }
        return null;
    }

    fn addLocal(self: *Compiler, name: []const u8) CompileError!usize {
        if (self.local_count >= max_locals) return error.TooManyLocals;
        const idx = self.local_count;
        self.locals[idx] = name;
        self.local_types[idx] = .unknown;
        self.local_consts[idx] = false;
        self.local_values[idx] = null;
        self.local_scope_depth[idx] = self.scope_depth;
        self.local_count += 1;
        return idx;
    }

    fn findState(self: *Compiler, name: []const u8) ?usize {
        var i = self.state_count;
        while (i > 0) {
            i -= 1;
            if (std.mem.eql(u8, self.states[i], name)) {
                if (self.current_func_name) |cfn| {
                    if (self.state_funcs[i]) |sfn| {
                        if (std.mem.eql(u8, sfn, cfn)) return i;
                    }
                } else {
                    if (self.state_funcs[i] == null) return i;
                }
            }
        }
        if (self.current_func_name != null) {
            var j = self.state_count;
            while (j > 0) {
                j -= 1;
                if (std.mem.eql(u8, self.states[j], name) and self.state_funcs[j] == null) {
                    return j;
                }
            }
        }
        return null;
    }

    fn addState(self: *Compiler, name: []const u8) CompileError!usize {
        if (self.state_count >= max_locals) return error.TooManyStates;
        const idx = self.state_count;
        self.states[idx] = name;
        self.state_types[idx] = .unknown;
        self.state_funcs[idx] = self.current_func_name;
        self.state_inits[idx] = Value.fromNum(0.0);
        self.state_count += 1;
        return idx;
    }

    fn findArray(self: *Compiler, name: []const u8) ?ArrayInfo {
        var i = self.array_count;
        while (i > 0) {
            i -= 1;
            if (std.mem.eql(u8, self.arrays[i].name, name)) {
                if (i < self.frame.array and !self.arrays[i].info.is_state) continue;
                return self.arrays[i].info;
            }
        }
        return null;
    }

    fn addArray(self: *Compiler, name: []const u8, info: ArrayInfo) CompileError!void {
        if (self.array_count >= 64) return error.TooManyLocals;
        self.arrays[self.array_count] = .{ .name = name, .info = info };
        self.array_count += 1;
    }

    fn findStructDef(self: *Compiler, name: []const u8) ?*const StructDef {
        for (self.struct_defs[0..self.struct_def_count]) |*d| {
            if (std.mem.eql(u8, d.name, name)) return d;
        }
        return null;
    }

    fn findStructDefPtr(self: *Compiler, name: []const u8) ?*StructDef {
        for (self.struct_defs[0..self.struct_def_count]) |*d| {
            if (std.mem.eql(u8, d.name, name)) return d;
        }
        return null;
    }

    fn addStructDef(self: *Compiler, def: StructDef) CompileError!void {
        if (self.struct_def_count >= 16) return error.TooManyLocals;
        self.struct_defs[self.struct_def_count] = def;
        self.struct_def_count += 1;
    }

    fn findEnumDef(self: *Compiler, name: []const u8) ?*const EnumDef {
        for (self.enum_defs[0..self.enum_def_count]) |*d| {
            if (std.mem.eql(u8, d.name, name)) return d;
        }
        return null;
    }

    fn addEnumDef(self: *Compiler, def: EnumDef) CompileError!void {
        if (self.enum_def_count >= 16) return error.TooManyLocals;
        self.enum_defs[self.enum_def_count] = def;
        self.enum_def_count += 1;
    }

    fn findStructVar(self: *Compiler, name: []const u8) ?StructVar {
        return if (self.findStructVarPtr(name)) |v| v.* else null;
    }

    fn findStructVarPtr(self: *Compiler, name: []const u8) ?*StructVar {
        var i = self.struct_var_count;
        while (i > 0) {
            i -= 1;
            if (std.mem.eql(u8, self.struct_vars[i].name, name)) {
                if (i < self.frame.struct_var and !self.struct_vars[i].is_state) continue;
                return &self.struct_vars[i];
            }
        }
        return null;
    }

    fn addStructVar(self: *Compiler, name: []const u8, struct_name: []const u8, base_slot: usize, is_state: bool, is_ref: bool) CompileError!void {
        if (self.struct_var_count >= 32) return error.TooManyLocals;
        self.struct_vars[self.struct_var_count] = .{
            .name = name,
            .struct_name = struct_name,
            .base_slot = base_slot,
            .owned_base_slot = if (is_ref) null else base_slot,
            .is_state = is_state,
            .scope_depth = self.scope_depth,
            .is_reference = is_ref,
            .is_const = false,
            .is_param_ref = false,
            .owned_is_state = is_state,
        };
        self.struct_var_count += 1;
    }

    fn findConst(self: *Compiler, name: []const u8) ?Value {
        var i = self.const_count;
        while (i > 0) {
            i -= 1;
            if (std.mem.eql(u8, self.consts[i].name, name)) return self.consts[i].value;
        }
        return null;
    }

    fn emitConst(self: *Compiler, v: Value) CompileError!void {
        if (v.val_type == .str) {
            _ = try self.emit(.push_str, @bitCast(v.num));
            self.last_expr_type = .str;
        } else {
            if (v.num == 0.0 and !std.math.signbit(v.num)) {
                _ = try self.emit(.push_0, 0);
            } else if (v.num == 1.0) {
                _ = try self.emit(.push_1, 0);
            } else {
                _ = try self.emit(.push_num, @bitCast(v.num));
            }
            self.last_expr_type = .num;
        }
    }

    /// Evaluates ops[start..] now if they depend on nothing but literals.
    /// A string result carries its packed pool range in `num`.
    fn foldConst(self: *Compiler, start: usize) CompileError!?Value {
        const src = self.ops[start..self.op_count];
        if (src.len == 0) return null;
        const ops = self.arena.allocator().alloc(Op, src.len + 1) catch return error.OutOfMemory;
        for (src, ops[0..src.len]) |op, *dst| {
            dst.* = op;
            switch (op.code) {
                .nop, .push_num, .push_0, .push_1, .push_str, .pop, .dup => {},
                .add, .sub, .mul, .div, .mod, .neg => {},
                .bit_and, .bit_or, .bit_xor, .bit_not, .shl, .shr => {},
                .eq, .ne, .lt, .le, .gt, .ge, .lnot => {},
                .jmp, .jmp_if_zero, .jmp_if_nonzero => {
                    if (op.arg < start or op.arg > self.op_count) return null;
                    dst.arg = op.arg - @as(i64, @intCast(start));
                },
                .call_builtin => {
                    const id: Builtin = @enumFromInt(@as(u8, @truncate(@as(u64, @bitCast(op.arg)))));
                    switch (id) {
                        .dbg_out, .dbg_in, .dbg_asr, .rng_next, .rng_range, .rng_seed => return null,
                        else => {},
                    }
                },
                else => return null,
            }
        }
        ops[src.len] = .{ .code = .halt };
        // The interpreter trusts verified code, and this is not verified yet: a
        // `go` can jump into or out of a half-evaluated expression.
        const depths = self.arena.allocator().alloc(i16, ops.len) catch return error.OutOfMemory;
        self.checkDepths(ops, depths, null, &.{.{ .ip = 0, .depth = 0 }}) catch return null;
        var prog = Prog{
            .ops = ops,
            .string_pool = self.string_bytes[0..self.string_len],
            .host_tags = &.{},
            .tags = &.{},
            .funcs = &.{},
            .state_slots = &.{},
            .state_inits = &.{},
            .allocator = self.allocator,
            .runs = jit.refused,
        };
        var v = vm.run(&prog, 0, &.{}) catch return null;
        if (v.val_type == .str) v = .{ .num = @bitCast(try self.addString(v.toSlice())), .val_type = .str };
        return v;
    }

    /// `sta` initializers run once. Constant ones become the slot's initial
    /// value; anything else is guarded by a hidden "already initialized" state.
    fn beginStaInit(self: *Compiler) CompileError!usize {
        const start = try self.emit(.load_state, 0);
        _ = try self.emit(.jmp_if_nonzero, 0);
        return start;
    }

    fn storeStaInit(self: *Compiler, slot: usize, expr_start: usize) CompileError!void {
        if (try self.foldConst(expr_start)) |v| {
            self.op_count = expr_start;
            self.state_inits[slot] = v;
        } else {
            _ = try self.emit(.store_state, @intCast(slot));
        }
    }

    fn endStaInit(self: *Compiler, start: usize) CompileError!void {
        if (self.op_count == start + 2) {
            self.op_count = start;
            return;
        }
        const flag = try self.addState("");
        self.ops[start].arg = @intCast(flag);
        _ = try self.emit(.push_1, 0);
        _ = try self.emit(.store_state, @intCast(flag));
        self.patchJump(start + 1, self.op_count);
    }

    /// Consumes `name` or `name.field...` when it denotes a whole struct;
    /// otherwise consumes nothing.
    fn parseStructRef(self: *Compiler) ?StructRef {
        if (self.cur.tag != .ident) return null;
        const v = self.findStructVar(self.cur.text) orelse return null;
        const saved = self.cursor();
        self.advance();
        var ref = StructRef{
            .struct_name = v.struct_name,
            .base = v.base_slot,
            .is_state = v.is_state,
            .is_param_ref = v.is_param_ref,
            .is_const = v.is_const,
            .scope_depth = v.scope_depth,
        };
        while (self.match(.dot)) {
            const field = if (self.cur.tag == .ident) blk: {
                const sdef = self.findStructDef(ref.struct_name) orelse break :blk null;
                break :blk sdef.findField(self.cur.text);
            } else null;
            const child = if (field) |f| f.struct_name else null;
            if (child == null) {
                self.setCursor(saved);
                return null;
            }
            self.advance();
            ref.off += field.?.offset;
            ref.struct_name = child.?;
        }
        if (self.cur.tag == .l_paren or self.cur.tag == .l_brace) {
            self.setCursor(saved);
            return null;
        }
        return ref;
    }

    fn emitStructLoad(self: *Compiler, ref: StructRef, off: usize) CompileError!void {
        const data_type = self.slotType(ref.struct_name, off);
        if (ref.is_param_ref) {
            _ = try self.emit(.load_local, @intCast(ref.base));
            try self.emitLoad(.load_local_elem, ref.off + off, data_type);
        } else {
            try self.emitLoad(if (ref.is_state) .load_state else .load_local, ref.base + ref.off + off, data_type);
        }
    }

    /// Stores through a param ref need their offset below the value.
    fn beginStructStore(self: *Compiler, ref: StructRef) CompileError!void {
        if (ref.is_param_ref) _ = try self.emit(.load_local, @intCast(ref.base));
    }

    fn endStructStore(self: *Compiler, ref: StructRef, off: usize) CompileError!void {
        const code: OpCode = if (ref.is_param_ref) .store_local_elem else if (ref.is_state) .store_state else .store_local;
        const slot = if (ref.is_param_ref) ref.off + off else ref.base + ref.off + off;
        _ = try self.emit(code, @intCast(slot));
    }

    fn addStructSlots(self: *Compiler, sdef: *const StructDef) CompileError!usize {
        const base = self.local_count;
        for (0..sdef.total_slots) |_| _ = try self.addLocal("");
        return base;
    }

    fn copyStruct(self: *Compiler, sdef: *const StructDef, src: StructRef, dst: StructRef) CompileError!void {
        for (0..sdef.total_slots) |fi| {
            try self.beginStructStore(dst);
            try self.emitStructLoad(src, fi);
            try self.endStructStore(dst, fi);
        }
    }

    /// Slot holding a param ref that already includes the nested offset.
    fn paramRefSlot(self: *Compiler, ref: StructRef) CompileError!usize {
        if (ref.off == 0) return ref.base;
        const tmp = try self.addLocal("");
        _ = try self.emit(.load_local, @intCast(ref.base));
        _ = try self.emitRefPush(ref.off, ref.struct_name);
        _ = try self.emit(.add, 0);
        _ = try self.emit(.store_local, @intCast(tmp));
        return tmp;
    }

    fn bindStructAlias(self: *Compiler, name: []const u8, src: StructRef) CompileError!void {
        const base = if (src.is_param_ref) try self.paramRefSlot(src) else src.base + src.off;
        try self.addStructVar(name, src.struct_name, base, src.is_state, true);
        const v = &self.struct_vars[self.struct_var_count - 1];
        v.is_param_ref = src.is_param_ref;
        v.is_const = src.is_const;
    }

    fn emitStructArg(self: *Compiler, ref: StructRef, refs: *RefArgs) CompileError!void {
        if (ref.is_param_ref) {
            _ = try self.emit(.load_local, @intCast(ref.base));
            refs.add(try self.emitRefPush(0, ref.struct_name), ref.off);
            _ = try self.emit(.add, 0);
            return;
        }
        var base = ref.base + ref.off;
        if (ref.is_state) {
            const sdef = self.findStructDef(ref.struct_name) orelse return error.UnknownType;
            base = try self.addStructSlots(sdef);
            try self.copyStruct(sdef, ref, .{ .struct_name = ref.struct_name, .base = base });
        }
        refs.add(try self.emitRefPush(0, ref.struct_name), base);
    }

    fn patchRefArgs(self: *Compiler, refs: *const RefArgs) void {
        for (refs.ops[0..refs.count], refs.targets[0..refs.count]) |op, target| {
            const rel: f64 = @floatFromInt(@as(i64, @intCast(target)) - @as(i64, @intCast(self.local_count)));
            self.ops[op].arg = @bitCast(rel);
        }
    }

    /// Parses `args)` and emits the call. The receiver, if any, is already
    /// pushed and counted in `first`.
    fn parseCall(self: *Compiler, func_name: []const u8, first: usize, refs: *RefArgs) CompileError!void {
        const fidx = self.findFunc(func_name);
        var arg_structs: [8]?[]const u8 = @splat(null);
        var count = first;
        while (self.cur.tag != .r_paren and self.cur.tag != .eof) {
            if (count >= 8) return error.ArgumentCountMismatch;
            if (self.parseStructRef()) |ref| {
                arg_structs[count] = ref.struct_name;
                try self.emitStructArg(ref, refs);
            } else {
                try self.parseExpression();
            }
            if (fidx) |fi| {
                if (count < self.funcs[fi].param_count) {
                    try checkStructArg(self.func_param_annots[fi][count], arg_structs[count]);
                }
            }
            count += 1;
            if (!self.match(.comma)) break;
        }
        try self.expect(.r_paren);
        self.patchRefArgs(refs);
        try self.emitCall(func_name, count, arg_structs);
    }

    fn checkStructArg(annot: ?TypeAnnotation, given: ?[]const u8) CompileError!void {
        const wanted = if (annot) |a| a.struct_name else null;
        if (wanted == null and given == null) return;
        if (wanted == null or given == null or !std.mem.eql(u8, wanted.?, given.?)) return error.TypeMismatch;
    }

    fn findFunc(self: *Compiler, name: []const u8) ?usize {
        for (self.funcs[0..self.func_count], 0..) |f, i| {
            if (std.mem.eql(u8, f.name, name)) return i;
        }
        return null;
    }

    fn registerFunc(self: *Compiler, name: []const u8, entry_ip: usize, param_count: usize, annots: [8]?TypeAnnotation) CompileError!void {
        if (self.findFunc(name) != null) return error.DuplicateVariable;
        if (self.func_count >= max_funcs) return error.TooManyFuncs;
        const idx = self.func_count;
        self.funcs[idx] = .{
            .name = name,
            .entry_ip = entry_ip,
            .param_count = param_count,
        };
        self.func_ret_types[idx] = self.current_func_ret_type;
        self.func_ret_structs[idx] = self.current_func_ret_struct;
        self.func_param_annots[idx] = annots;
        self.func_count += 1;

        for (self.call_fixups[0..self.call_fixup_count]) |*cf| {
            if (std.mem.eql(u8, cf.func_name, name)) {
                if (cf.arg_count != param_count) return error.ArgumentCountMismatch;
                for (annots[0..param_count], cf.arg_structs[0..param_count]) |annot, given| {
                    try checkStructArg(annot, given);
                }
                const packed_arg: i64 = @bitCast((@as(u64, @intCast(cf.frame_offset * 24)) << 32) | @as(u64, @intCast(entry_ip)));
                self.ops[cf.op_idx].arg = packed_arg;
                cf.func_name = "";
            }
        }
    }

    fn emitCall(self: *Compiler, name: []const u8, arg_count: usize, arg_structs: [8]?[]const u8) CompileError!void {
        const frame_offset = self.local_count;
        if (self.findFunc(name)) |fidx| {
            const func = self.funcs[fidx];
            if (func.param_count != arg_count) return error.ArgumentCountMismatch;
            const packed_arg: i64 = @bitCast((@as(u64, @intCast(frame_offset * 24)) << 32) | @as(u64, @intCast(func.entry_ip)));
            _ = try self.emit(.call, packed_arg);
            self.last_expr_type = self.func_ret_types[fidx];
        } else {
            if (self.call_fixup_count >= 64) return error.TooManyCalls;
            const op_idx = try self.emit(.call, 0);
            self.call_fixups[self.call_fixup_count] = .{
                .op_idx = op_idx,
                .func_name = name,
                .frame_offset = frame_offset,
                .arg_count = arg_count,
                .arg_structs = arg_structs,
            };
            self.call_fixup_count += 1;
            self.last_expr_type = .unknown;
        }
    }

    fn methodReturnsSlf(self: *Compiler, m: StructDef.StructMethod, sname: []const u8) bool {
        if (self.findFunc(m.func_name)) |fi| {
            if (self.func_ret_structs[fi]) |rs| return std.mem.eql(u8, rs, sname);
        }
        return false;
    }

    // Re-emit the receiver (slf) argument push for a chained `: slf` call.
    // Same codegen as the initial method-call receiver push; `slf` always
    // aliases the original receiver object, so the static description stays valid.
    fn emitRecvPush(self: *Compiler, recv: *SlfRecv, refs: *RefArgs) CompileError!void {
        const ref = StructRef{
            .struct_name = recv.struct_name,
            .base = recv.svar_base,
            .off = recv.total_off,
            .is_state = recv.is_state,
            .is_param_ref = recv.is_param_ref,
        };
        try self.emitStructArg(ref, refs);
        recv.eff_valid = !recv.is_param_ref;
        if (recv.eff_valid) recv.eff_base = refs.targets[refs.count - 1];
        recv.link_off = recv.total_off;
    }

    // Single-slot field load for a chain ending on a field (`p.a().x`).
    // Mirrors the plain field-load codegen in parsePrimary.
    fn emitRecvField(self: *Compiler, recv: *SlfRecv, data_type: DataType) CompileError!void {
        if (recv.is_param_ref) {
            _ = try self.emit(.load_local, @intCast(recv.svar_base));
            try self.emitLoad(.load_local_elem, recv.total_off, data_type);
        } else if (recv.is_state and !recv.eff_valid) {
            try self.emitLoad(.load_state, recv.svar_base + recv.total_off, data_type);
        } else if (recv.eff_valid) {
            try self.emitLoad(.load_local, recv.eff_base + recv.total_off - recv.link_off, data_type);
        } else {
            try self.emitLoad(.load_local, recv.svar_base + recv.total_off, data_type);
        }
    }

    // Parse chained links after an `: slf` method call (`p.a().b()`, `p.a().x`).
    // Called with cur positioned right after the initial call's `)`, with the
    // returned offset on the stack top. Each link pops the previous offset and
    // re-emits the receiver push (`slf` always aliases the original object),
    // keeping the operand stack balanced.
    fn maybeParseSlfChain(self: *Compiler, recv: SlfRecv, m: StructDef.StructMethod) CompileError!void {
        if (self.cur.tag != .dot) return;
        if (!self.methodReturnsSlf(m, recv.struct_name)) return;
        var r = recv;
        var cur_s = recv.struct_name;
        var pending_field = false;
        var pending_dt: DataType = .unknown;
        var slf_on_stack = true;
        while (self.cur.tag == .dot) {
            self.advance();
            if (self.cur.tag != .ident) return error.SyntaxError;
            const fname = self.cur.text;
            self.advance();
            const sdef = self.findStructDef(cur_s) orelse return error.SyntaxError;
            if (sdef.findMethod(fname)) |m2| {
                if (self.cur.tag != .l_paren) return error.SyntaxError;
                pending_field = false;
                if (slf_on_stack) {
                    _ = try self.emit(.pop, 0);
                    slf_on_stack = false;
                }
                var refs = RefArgs{};
                if (m2.uses_slf) try self.emitRecvPush(&r, &refs);
                try self.expect(.l_paren);
                try self.parseCall(m2.func_name, refs.count, &refs);
                if (!m2.uses_slf or !self.methodReturnsSlf(m2, cur_s)) {
                    if (self.expr_depth == 1) self.last_chain_recv = null;
                    return;
                }
                slf_on_stack = true;
            } else if (sdef.findField(fname)) |f| {
                r.total_off += f.offset;
                pending_field = true;
                pending_dt = f.data_type;
                if (f.struct_name) |child| {
                    cur_s = child;
                    r.struct_name = child;
                } else {
                    if (self.cur.tag == .dot) return error.SyntaxError;
                    break;
                }
            } else {
                return error.UndefinedVariable;
            }
        }
        if (pending_field) {
            if (slf_on_stack) _ = try self.emit(.pop, 0);
            try self.emitRecvField(&r, pending_dt);
            self.last_expr_type = pending_dt;
        }
        if (self.expr_depth == 1) self.last_chain_recv = r;
    }

    // Read-only validation that cur starts a pure `: slf` call chain covering
    // the whole RHS (`p.a().b()` followed by `;`/`}`/eof). Used by `let` to
    // decide alias-vs-value *before* parsing. Never emits. Mirrors
    // maybeParseSlfChain; anything rejected here falls back to the normal
    // value path (existing errors preserved).
    fn scanSlfChain(self: *Compiler) bool {
        if (self.cur.tag != .ident) return false;
        const svar = self.findStructVar(self.cur.text) orelse return false;
        if (self.peek.tag != .dot) return false;
        var lx = self.lexer;
        var c = self.cur;
        var p = self.peek;
        var cur_s: []const u8 = svar.struct_name;
        var last_link_call = false;
        while (p.tag == .dot) {
            c = p;
            p = lx.nextToken(); // c == dot
            c = p;
            p = lx.nextToken(); // c == ident?
            if (c.tag != .ident) return false;
            const fname = c.text;
            const sdef = self.findStructDef(cur_s) orelse return false;
            if (p.tag == .l_paren) {
                const m = sdef.findMethod(fname) orelse return false;
                if (!m.uses_slf) return false;
                if (!self.methodReturnsSlf(m, cur_s)) return false;
                c = p;
                p = lx.nextToken(); // c == '('
                var depth: usize = 1;
                while (depth > 0) {
                    c = p;
                    p = lx.nextToken();
                    if (c.tag == .eof) return false;
                    if (c.tag == .l_paren or c.tag == .l_brace or c.tag == .l_bracket) {
                        depth += 1;
                    } else if (c.tag == .r_paren or c.tag == .r_brace or c.tag == .r_bracket) {
                        depth -= 1;
                    }
                }
                // c == matching r_paren
                last_link_call = true;
            } else {
                const f = sdef.findField(fname) orelse return false;
                if (f.struct_name) |child| {
                    cur_s = child;
                } else {
                    return false; // scalar field ending -> value path
                }
                last_link_call = false;
            }
        }
        if (!last_link_call) return false;
        return p.tag == .semicolon or p.tag == .r_brace or p.tag == .eof;
    }

    // Bind `name` as a reference alias to a `: slf` chain result.
    // `slf` always aliases the receiver object, so this is equivalent to
    // aliasing the (possibly nested) receiver itself. Stack top (the
    // returned offset) must already be popped by the caller.
    fn aliasChainResult(self: *Compiler, name: []const u8, rcv: SlfRecv) CompileError!void {
        if (rcv.is_state) {
            if (!rcv.eff_valid) return error.SyntaxError;
            return self.addStructVar(name, rcv.struct_name, rcv.eff_base, false, false);
        }
        try self.bindStructAlias(name, .{
            .struct_name = rcv.struct_name,
            .base = rcv.svar_base,
            .off = rcv.total_off,
            .is_param_ref = rcv.is_param_ref,
        });
    }

    fn findModule(self: *Compiler, name: []const u8) ?ModuleKind {
        for (self.modules[0..self.module_count]) |m| {
            if (std.mem.eql(u8, m.name, name)) return m.kind;
        }
        return null;
    }

    fn addModule(self: *Compiler, name: []const u8, kind: ModuleKind) CompileError!void {
        if (self.module_count >= max_modules) return error.TooManyLocals;
        self.modules[self.module_count] = .{ .name = name, .kind = kind };
        self.module_count += 1;
    }

    fn findBuiltin(name: []const u8) ?struct { id: Builtin, arity: u8 } {
        if (std.mem.eql(u8, name, "sin")) return .{ .id = .sin, .arity = 1 };
        if (std.mem.eql(u8, name, "cos")) return .{ .id = .cos, .arity = 1 };
        if (std.mem.eql(u8, name, "tan")) return .{ .id = .tan, .arity = 1 };
        if (std.mem.eql(u8, name, "asin")) return .{ .id = .asin, .arity = 1 };
        if (std.mem.eql(u8, name, "acos")) return .{ .id = .acos, .arity = 1 };
        if (std.mem.eql(u8, name, "atan")) return .{ .id = .atan, .arity = 1 };
        if (std.mem.eql(u8, name, "atan2")) return .{ .id = .atan2, .arity = 2 };
        if (std.mem.eql(u8, name, "sqrt")) return .{ .id = .sqrt, .arity = 1 };
        if (std.mem.eql(u8, name, "abs")) return .{ .id = .abs, .arity = 1 };
        if (std.mem.eql(u8, name, "floor")) return .{ .id = .floor, .arity = 1 };
        if (std.mem.eql(u8, name, "ceil")) return .{ .id = .ceil, .arity = 1 };
        if (std.mem.eql(u8, name, "round")) return .{ .id = .round, .arity = 1 };
        if (std.mem.eql(u8, name, "min")) return .{ .id = .min, .arity = 2 };
        if (std.mem.eql(u8, name, "max")) return .{ .id = .max, .arity = 2 };
        if (std.mem.eql(u8, name, "clamp")) return .{ .id = .clamp, .arity = 3 };
        if (std.mem.eql(u8, name, "lerp")) return .{ .id = .lerp, .arity = 3 };
        if (std.mem.eql(u8, name, "pow")) return .{ .id = .pow, .arity = 2 };
        if (std.mem.eql(u8, name, "log")) return .{ .id = .log, .arity = 1 };
        if (std.mem.eql(u8, name, "exp")) return .{ .id = .exp, .arity = 1 };
        return null;
    }

    fn verifyBytecode(self: *Compiler) CompileError!void {
        for (self.ops[0..self.op_count], 0..) |op, ip| {
            switch (op.code) {
                .jmp, .jmp_if_zero, .jmp_if_nonzero => {
                    if (op.arg < 0 or op.arg >= self.op_count) {
                        return error.InvalidJumpTarget;
                    }
                },
                .table_jmp => {
                    const count: usize = @truncate(@as(u64, @bitCast(op.arg)) >> 32);
                    for (0..count + 1) |ti| {
                        if (ip + 1 + ti >= self.op_count) return error.InvalidJumpTarget;
                        const target_op = self.ops[ip + 1 + ti];
                        if (target_op.arg < 0 or target_op.arg >= self.op_count) {
                            return error.InvalidJumpTarget;
                        }
                    }
                },
                .loop_step => {
                    const target_ip: u32 = @truncate(@as(u64, @bitCast(op.arg)) >> 32);
                    if (target_ip >= self.op_count) {
                        return error.InvalidJumpTarget;
                    }
                },
                .call => {
                    const target_ip: u32 = @truncate(@as(u64, @bitCast(op.arg)));
                    if (target_ip >= self.op_count) {
                        return error.InvalidJumpTarget;
                    }
                },
                else => {},
            }
        }

        const scratch = self.arena.allocator();
        var roots: [1 + max_funcs + max_tags]Root = undefined;
        roots[0] = .{ .ip = 0, .depth = 0 };
        var root_count: usize = 1;
        for (self.funcs[0..self.func_count]) |f| {
            roots[root_count] = .{ .ip = f.entry_ip, .depth = @intCast(f.param_count), .in_func = true };
            root_count += 1;
        }
        for (self.tags[0..self.tag_count]) |t| {
            roots[root_count] = .{ .ip = t.entry_ip, .depth = 0 };
            root_count += 1;
        }
        const depths = scratch.alloc(i16, self.op_count) catch return error.OutOfMemory;
        const in_func = scratch.alloc(bool, self.op_count) catch return error.OutOfMemory;
        try self.checkDepths(self.ops[0..self.op_count], depths, in_func, roots[0..root_count]);
    }

    const Root = struct { ip: usize, depth: i16, in_func: bool = false };

    /// Fills in the operand stack depth before each reachable op. Fails unless
    /// it is the same on every path and never negative. Jump targets must
    /// already be in range.
    fn checkDepths(self: *Compiler, ops: []const Op, stack_depths: []i16, funcs: ?[]bool, roots: []const Root) CompileError!void {
        const scratch = self.arena.allocator();
        @memset(stack_depths, -1);
        const in_func = funcs orelse scratch.alloc(bool, ops.len) catch return error.OutOfMemory;
        @memset(in_func, false);
        const worklist = scratch.alloc(usize, ops.len) catch return error.OutOfMemory;
        var head: usize = 0;
        var tail: usize = 0;
        for (roots) |r| {
            if (r.ip < ops.len and stack_depths[r.ip] == -1) {
                stack_depths[r.ip] = r.depth;
                in_func[r.ip] = r.in_func;
                worklist[tail] = r.ip;
                tail += 1;
            }
        }

        while (head < tail) {
            const ip = worklist[head];
            head += 1;
            const current_depth = stack_depths[ip];
            const op = ops[ip];

            var delta: i32 = 0;
            switch (op.code) {
                .nop => delta = 0,
                .push_num, .push_0, .push_1, .push_str => delta = 1,
                .load_local, .load_state, .load_host => delta = 1,
                .pop, .store_local, .store_state => delta = -1,
                .dup => delta = 1,
                .check_bounds => delta = 0,
                .load_local_elem, .load_state_elem => delta = 0,
                .store_local_elem, .store_state_elem => delta = -2,
                .add, .sub, .mul, .div, .mod => delta = -1,
                .bit_and, .bit_or, .bit_xor, .shl, .shr => delta = -1,
                .eq, .ne, .lt, .le, .gt, .ge => delta = -1,
                .neg, .lnot, .bit_not => delta = 0,
                .jmp => delta = 0,
                .jmp_if_zero, .jmp_if_nonzero => delta = -1,
                .call_builtin => {
                    const arity: i32 = @intCast((op.arg >> 8) & 0xff);
                    delta = 1 - arity;
                },
                .call => {
                    var p_count: i32 = 0;
                    const call_entry = @as(u32, @truncate(@as(u64, @bitCast(op.arg))));
                    for (self.funcs[0..self.func_count]) |f| {
                        if (f.entry_ip == call_entry) {
                            p_count = @intCast(f.param_count);
                            break;
                        }
                    }
                    delta = 1 - p_count;
                },
                .ret => delta = -1,
                .halt => delta = 0,
                .loop_step, .add_local, .inc_local, .dec_local => delta = 0,
                .table_jmp => delta = -1,
                // Written by vm.fuse after compile; never present here.
                .add_k, .sub_k, .mul_k, .div_k, .lt_jz, .le_jz, .gt_jz, .ge_jz,
                .lt_k_jz, .le_k_jz, .gt_k_jz, .ge_k_jz, .load_local2 => unreachable,
            }

            const next_depth = current_depth + delta;
            if (next_depth < 0) return error.StackUnderflow;
            if (next_depth > 512) return error.StackOverflow;

            if (op.code == .ret or op.code == .halt) {
                // A callee must leave exactly its result: `ret` does not unwind
                // the operand stack.
                if (op.code == .ret and in_func[ip] and current_depth != 1) return error.StackMismatch;
                continue;
            }

            var targets: [2]usize = undefined;
            var target_count: usize = 0;
            var falls_through = true;
            switch (op.code) {
                .table_jmp => {
                    const count: usize = @truncate(@as(u64, @bitCast(op.arg)) >> 32);
                    for (0..count + 1) |ti| {
                        const target: usize = @intCast(ops[ip + 1 + ti].arg);
                        try visit(stack_depths, in_func, worklist, &tail, target, next_depth, in_func[ip]);
                    }
                    falls_through = false;
                },
                .jmp, .jmp_if_zero, .jmp_if_nonzero => {
                    targets[target_count] = @intCast(op.arg);
                    target_count += 1;
                    falls_through = op.code != .jmp;
                },
                .loop_step => {
                    targets[target_count] = @truncate(@as(u64, @bitCast(op.arg)) >> 32);
                    target_count += 1;
                },
                else => {},
            }
            if (falls_through and ip + 1 < ops.len) {
                targets[target_count] = ip + 1;
                target_count += 1;
            }
            for (targets[0..target_count]) |target| {
                try visit(stack_depths, in_func, worklist, &tail, target, next_depth, in_func[ip]);
            }
        }
    }

    fn visit(depths: []i16, in_func: []bool, worklist: []usize, tail: *usize, target: usize, depth: i32, from_func: bool) CompileError!void {
        if (depths[target] == -1) {
            depths[target] = @intCast(depth);
            in_func[target] = from_func;
            worklist[tail.*] = target;
            tail.* += 1;
        } else if (depths[target] != depth) {
            return error.StackMismatch;
        }
    }

    pub fn compile(self: *Compiler) CompileError!*Prog {
        while (self.cur.tag != .eof) {
            try self.parseStatement();
        }
        if (self.cur.tag == .invalid) return error.SyntaxError;
        _ = try self.emit(.halt, 0);

        for (self.call_fixups[0..self.call_fixup_count]) |cf| {
            if (cf.func_name.len > 0) {
                return error.UndefinedFunction;
            }
        }

        for (self.label_fixups[0..self.label_fixup_count]) |lf| {
            if (lf.name.len > 0) {
                return error.UndefinedVariable;
            }
        }

        try self.verifyBytecode();
        const main_host_use = try self.hostUse(0);

        const prog = self.allocator.create(Prog) catch return error.OutOfMemory;
        errdefer self.allocator.destroy(prog);

        const ops_slice = self.allocator.dupe(Op, self.ops[0..self.op_count]) catch return error.OutOfMemory;
        errdefer self.allocator.free(ops_slice);

        const str_slice = self.allocator.dupe(u8, self.string_bytes[0..self.string_len]) catch return error.OutOfMemory;
        errdefer self.allocator.free(str_slice);

        var host_slice = self.allocator.alloc([]const u8, self.host_tag_count) catch return error.OutOfMemory;
        errdefer self.allocator.free(host_slice);
        for (self.host_tags[0..self.host_tag_count], 0..) |t, i| {
            host_slice[i] = self.allocator.dupe(u8, t) catch return error.OutOfMemory;
        }
        const host_types = self.allocator.alloc(types.StaticType, self.host_tag_count) catch return error.OutOfMemory;
        errdefer self.allocator.free(host_types);
        for (host_types, 0..) |*t, i| t.* = self.hostTagType(i);

        var tag_slice = self.allocator.alloc(TagDef, self.tag_count) catch return error.OutOfMemory;
        errdefer self.allocator.free(tag_slice);
        for (self.tags[0..self.tag_count], 0..) |t, i| {
            tag_slice[i] = .{
                .name = self.allocator.dupe(u8, t.name) catch return error.OutOfMemory,
                .entry_ip = t.entry_ip,
                .result_type = if (self.tag_func_refs[i]) |name|
                    (if (self.findFunc(name)) |f| self.func_ret_types[f].static() else .dynamic)
                else
                    t.result_type,
                .host_use = try self.hostUse(t.entry_ip),
            };
        }

        var func_slice = self.allocator.alloc(FuncDef, self.func_count) catch return error.OutOfMemory;
        errdefer self.allocator.free(func_slice);
        for (self.funcs[0..self.func_count], 0..) |f, i| {
            func_slice[i] = .{
                .name = self.allocator.dupe(u8, f.name) catch return error.OutOfMemory,
                .entry_ip = f.entry_ip,
                .param_count = f.param_count,
            };
        }

        for (self.state_inits[0..self.state_count]) |*v| {
            if (v.val_type != .str) continue;
            const range: u64 = @bitCast(v.num);
            const off: usize = @as(u32, @truncate(range));
            const len: usize = @intCast(range >> 32);
            v.* = Value.fromStr(str_slice[off .. off + len]);
        }
        const state_slice = self.allocator.dupe(Value, self.state_inits[0..self.state_count]) catch return error.OutOfMemory;
        errdefer self.allocator.free(state_slice);
        const state_inits_slice = self.allocator.dupe(Value, self.state_inits[0..self.state_count]) catch return error.OutOfMemory;
        errdefer self.allocator.free(state_inits_slice);
        const state_strs = self.allocator.alloc(u8, 2 * types.max_str_len * self.state_count) catch return error.OutOfMemory;

        prog.* = .{
            .ops = ops_slice,
            .string_pool = str_slice,
            .host_tags = host_slice,
            .tags = tag_slice,
            .funcs = func_slice,
            .state_slots = state_slice,
            .state_inits = state_inits_slice,
            .state_strs = state_strs,
            .host_types = host_types,
            .main_host_use = main_host_use,
            .allocator = self.allocator,
        };
        return prog;
    }

    fn parseTypeAnnotation(self: *Compiler) CompileError!?TypeAnnotation {
        if (!self.match(.colon)) return null;
        var is_copy = false;
        if (self.match(.pipe)) {
            is_copy = true;
        }
        var info = ArrayInfo{};
        var has_array = false;
        while (self.match(.l_bracket)) {
            has_array = true;
            if (self.cur.tag != .number) return error.ExpectedArrayDimension;
            if (std.math.isNan(self.cur.num_val) or self.cur.num_val < 0 or self.cur.num_val >= 4294967296.0) {
                return error.DimensionMismatch;
            }
            const dim: u32 = @intFromFloat(self.cur.num_val);
            self.advance();
            if (!self.match(.r_bracket)) return error.ExpectedClosingBracket;
            if (info.dim_count >= 4) return error.TooManyDimensions;
            info.dims[info.dim_count] = dim;
            info.dim_count += 1;
        }
        var dt: DataType = .unknown;
        var sname_annot: ?[]const u8 = null;
        if (self.cur.tag == .ident) {
            const tname = self.cur.text;
            self.advance();
            if (std.mem.eql(u8, tname, "num")) {
                dt = .num;
            } else if (std.mem.eql(u8, tname, "str")) {
                dt = .str;
            } else if (self.findStructDef(tname) != null) {
                sname_annot = tname;
            } else if (self.findEnumDef(tname)) |edef| {
                // Enum annotation documents intent; the value is num or str.
                dt = if (edef.is_str) .str else .num;
            } else if (std.mem.eql(u8, tname, "slf")) {
                // `slf` return type: resolved to the receiver struct in
                // parseFuncInternal; rejected everywhere else (UnknownType).
                sname_annot = "slf";
            } else {
                return error.UnknownType;
            }
        } else if (has_array) {
            return error.SyntaxError;
        }
        if (is_copy) {
            if (!self.match(.pipe)) return error.SyntaxError;
        }
        if (has_array) {
            if (sname_annot != null) return error.UnknownType;
            var total: u32 = 1;
            for (info.dims[0..info.dim_count]) |d| {
                total = std.math.mul(u32, total, d) catch return error.DimensionMismatch;
            }
            info.total_elements = total;
            info.elem_type = dt;
            return TypeAnnotation{ .data_type = dt, .array = info, .struct_name = null, .is_copy = is_copy };
        }
        return TypeAnnotation{ .data_type = dt, .array = null, .struct_name = sname_annot, .is_copy = is_copy };
    }

    fn skipTypeAnnotation(self: *Compiler) CompileError!void {
        _ = try self.parseTypeAnnotation();
    }

    /// `name = [...]` for let, con and sta. cur is at `[`.
    fn parseArrayDecl(self: *Compiler, name: []const u8, annot: ?TypeAnnotation, is_state: bool, is_const: bool) CompileError!void {
        var info = if (annot) |a| (a.array orelse ArrayInfo{}) else ArrayInfo{};
        if (annot) |a| info.elem_type = a.data_type;
        info.is_state = is_state;
        info.is_const = is_const;
        info.base_slot = if (is_state) self.state_count else self.local_count;
        const guard = if (is_state) try self.beginStaInit() else 0;
        try self.parseArrayLiteral(&info);
        if (is_state) try self.endStaInit(guard);
        try self.addArray(name, info);
        _ = self.match(.semicolon);
    }

    fn isTypedArrayHeader(self: *Compiler) bool {
        if (self.cur.tag != .l_bracket) return false;
        const saved_pos = self.lexer.pos;
        const saved_cur = self.cur;
        const saved_peek = self.peek;

        var matched = false;
        if (self.cur.tag == .l_bracket and self.peek.tag == .number) {
            self.advance();
            self.advance();
            if (self.cur.tag == .r_bracket) {
                self.advance();
                while (self.cur.tag == .l_bracket and self.peek.tag == .number) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag == .r_bracket) {
                        self.advance();
                    } else break;
                }
                if (self.cur.tag == .ident and self.peek.tag == .l_brace) {
                    matched = true;
                }
            }
        }

        self.lexer.pos = saved_pos;
        self.cur = saved_cur;
        self.peek = saved_peek;
        return matched;
    }

    fn parseArrayLiteral(self: *Compiler, info: *ArrayInfo) CompileError!void {
        const is_typed = self.isTypedArrayHeader();
        if (is_typed) {
            var dim_idx: usize = 0;
            while (self.match(.l_bracket)) {
                if (self.cur.tag != .number) return error.ExpectedArrayDimension;
                if (std.math.isNan(self.cur.num_val) or self.cur.num_val < 0 or self.cur.num_val >= 4294967296.0) {
                    return error.DimensionMismatch;
                }
                const d: u32 = @intFromFloat(self.cur.num_val);
                self.advance();
                if (!self.match(.r_bracket)) return error.ExpectedClosingBracket;
                if (dim_idx >= 4) return error.TooManyDimensions;
                info.dims[dim_idx] = d;
                dim_idx += 1;
            }
            info.dim_count = @intCast(dim_idx);
            if (self.cur.tag == .ident) {
                const elem_tname = self.cur.text;
                self.advance();
                if (std.mem.eql(u8, elem_tname, "num")) {
                    info.elem_type = .num;
                } else if (std.mem.eql(u8, elem_tname, "str")) {
                    info.elem_type = .str;
                } else {
                    return error.UnknownType;
                }
            }

            var total: u32 = 1;
            for (info.dims[0..info.dim_count]) |d| {
                total = std.math.mul(u32, total, d) catch return error.DimensionMismatch;
            }
            info.total_elements = total;

            var flat_idx: usize = 0;
            try self.parseArrayElements(info, 0, &flat_idx, true);
        } else {
            var flat_idx: usize = 0;
            try self.parseArrayElements(info, 0, &flat_idx, false);
            if (info.dim_count == 0) info.dim_count = 1;
            info.total_elements = @intCast(flat_idx);
        }
    }

    fn parseArrayElements(
        self: *Compiler,
        info: *ArrayInfo,
        current_dim: usize,
        flat_idx: *usize,
        is_typed: bool,
    ) CompileError!void {
        const opening: TokenType = if (is_typed and current_dim == 0) .l_brace else .l_bracket;
        const closing: TokenType = if (is_typed and current_dim == 0) .r_brace else .r_bracket;
        try self.expect(opening);

        // Untyped literals take their depth from the first element.
        if (flat_idx.* == 0 and info.dims[current_dim] == 0 and self.cur.tag == .l_bracket and current_dim + 1 >= info.dim_count) {
            if (current_dim + 1 >= info.dims.len) return error.TooManyDimensions;
            info.dim_count = @intCast(current_dim + 2);
        }

        var count: u32 = 0;
        while (self.cur.tag != closing and self.cur.tag != .eof) {
            if (current_dim + 1 < info.dim_count) {
                if (self.cur.tag != .l_bracket) return error.DimensionMismatch;
                try self.parseArrayElements(info, current_dim + 1, flat_idx, false);
            } else {
                const start = self.op_count;
                try self.parseExpression();
                if (info.elem_type != .unknown and self.last_expr_type != .unknown and info.elem_type != self.last_expr_type) {
                    return error.TypeMismatch;
                }
                if (info.is_state) {
                    const slot = try self.addState("");
                    if (slot != info.base_slot + flat_idx.*) return error.DimensionMismatch;
                    try self.storeStaInit(slot, start);
                } else {
                    // Drop the expression's temporaries: elements are contiguous.
                    self.local_count = info.base_slot + flat_idx.*;
                    const slot = try self.addLocal("");
                    _ = try self.emit(.store_local, @intCast(slot));
                }
                flat_idx.* += 1;
            }
            count += 1;
            if (!self.match(.comma)) break;
        }

        if (!self.match(closing)) return error.ExpectedClosingBracket;

        if (info.dims[current_dim] == 0) {
            info.dims[current_dim] = count;
        } else if (info.dims[current_dim] != count) {
            return error.ArraySizeMismatch;
        }
    }

    /// Emits the flat element offset for `[i][j]...`; returns how many
    /// dimensions were indexed.
    fn emitArrayOffset(self: *Compiler, arr: ArrayInfo) CompileError!usize {
        var dim_idx: usize = 0;
        while (self.match(.l_bracket)) {
            if (dim_idx >= arr.dim_count) return error.TooManyDimensions;
            const bound = arr.dims[dim_idx];
            if (self.cur.tag == .number and self.peek.tag == .r_bracket) {
                const idx_num = self.cur.num_val;
                if (idx_num < 0 or idx_num >= @as(f64, @floatFromInt(bound))) return error.IndexOutOfBounds;
            }
            try self.parseExpression();
            _ = try self.emit(.check_bounds, @intCast(bound));
            if (!self.match(.r_bracket)) return error.ExpectedClosingBracket;
            const stride = arr.stride(dim_idx);
            if (stride != 1) {
                _ = try self.emit(.push_num, @bitCast(@as(f64, @floatFromInt(stride))));
                _ = try self.emit(.mul, 0);
            }
            if (dim_idx > 0) _ = try self.emit(.add, 0);
            dim_idx += 1;
        }
        return dim_idx;
    }

    fn emitArrayIndexing(self: *Compiler, arr: ArrayInfo) CompileError!void {
        const dims = try self.emitArrayOffset(arr);
        if (dims < arr.dim_count) {
            // A row is not a value; only its length is.
            if (!self.match(.dot)) return error.DimensionMismatch;
            if (self.cur.tag != .ident or !std.mem.eql(u8, self.cur.text, "len")) return error.SyntaxError;
            self.advance();
            _ = try self.emit(.pop, 0);
            _ = try self.emit(.push_num, @bitCast(@as(f64, @floatFromInt(arr.dims[dims]))));
            self.last_expr_type = .num;
            return;
        }
        try self.emitElem(if (arr.is_state) .load_state_elem else .load_local_elem, arr);
        self.last_expr_type = arr.elem_type;
    }

    fn parseEnmDef(self: *Compiler) CompileError!void {
        _ = self.match(.kw_enm);
        if (self.cur.tag != .ident) return error.SyntaxError;
        const ename = self.cur.text;
        self.advance();
        if (self.findStructDef(ename) != null) return error.DuplicateVariable;
        if (!self.match(.l_brace)) return error.SyntaxError;

        var def = EnumDef{ .name = ename };
        var next_num: f64 = 0;
        var has_num = false;
        var has_str = false;
        while (self.cur.tag != .r_brace and self.cur.tag != .eof) {
            if (self.cur.tag != .ident) return error.SyntaxError;
            const vname = self.cur.text;
            if (def.findVariant(vname) != null) return error.DuplicateVariable;
            self.advance();
            if (self.match(.equal)) {
                if (self.cur.tag == .number) {
                    const nv = self.cur.num_val;
                    if (nv != @trunc(nv)) return error.TypeMismatch;
                    self.advance();
                    try def.addVariant(vname, nv, null);
                    next_num = nv + 1;
                    has_num = true;
                } else if (self.match(.minus)) {
                    if (self.cur.tag != .number) return error.SyntaxError;
                    const nv = -self.cur.num_val;
                    if (nv != @trunc(nv)) return error.TypeMismatch;
                    self.advance();
                    try def.addVariant(vname, nv, null);
                    next_num = nv + 1;
                    has_num = true;
                } else if (self.cur.tag == .string) {
                    const raw = self.cur.text;
                    const s = if (raw.len >= 2 and raw[0] == '"' and raw[raw.len - 1] == '"') raw[1 .. raw.len - 1] else raw;
                    if (s.len > types.max_str_len) return error.StringLiteralTooLong;
                    self.advance();
                    try def.addVariant(vname, 0, s);
                    has_str = true;
                } else return error.SyntaxError;
            } else {
                try def.addVariant(vname, next_num, null);
                next_num += 1;
                has_num = true;
            }
            if (has_num and has_str) return error.TypeMismatch;
            _ = self.match(.comma);
            _ = self.match(.semicolon);
        }
        if (!self.match(.r_brace)) return error.SyntaxError;
        _ = self.match(.semicolon);
        def.is_str = has_str;
        try self.addEnumDef(def);
    }

    fn parseStructDef(self: *Compiler) CompileError!void {
        _ = self.match(.kw_stu);
        if (self.cur.tag != .ident) return error.SyntaxError;
        const sname = self.cur.text;
        self.advance();
        if (self.findEnumDef(sname) != null or self.findStructDef(sname) != null) return error.DuplicateVariable;
        if (!self.match(.l_brace)) return error.SyntaxError;

        const def = StructDef{ .name = sname };
        try self.addStructDef(def);
        const def_idx = self.struct_def_count - 1;

        while (self.cur.tag != .r_brace and self.cur.tag != .eof) {
            if (self.match(.kw_fun)) {
                if (self.cur.tag != .ident) return error.SyntaxError;
                const mname = self.cur.text;
                self.advance();
                try self.parseFuncInternal(sname, mname);
                _ = self.match(.comma);
                _ = self.match(.semicolon);
            } else if (self.cur.tag == .ident and self.peek.tag == .l_paren) {
                const mname = self.cur.text;
                self.advance();
                try self.parseFuncInternal(sname, mname);
                _ = self.match(.comma);
                _ = self.match(.semicolon);
            } else if (self.cur.tag == .ident and self.peek.tag == .colon) {
                const fname = self.cur.text;
                self.advance();
                self.advance();
                if (self.cur.tag != .ident) return error.SyntaxError;
                const tname = self.cur.text;
                self.advance();
                if (std.mem.eql(u8, tname, "num")) {
                    try self.struct_defs[def_idx].addField(fname, .num, null, 1);
                } else if (std.mem.eql(u8, tname, "str")) {
                    try self.struct_defs[def_idx].addField(fname, .str, null, 1);
                } else if (self.findStructDef(tname)) |child_sdef| {
                    // By-value field of the struct being declared: infinite size.
                    if (std.mem.eql(u8, tname, sname)) return error.UnknownType;
                    try self.struct_defs[def_idx].addField(fname, .unknown, tname, child_sdef.total_slots);
                } else {
                    return error.UnknownType;
                }
                _ = self.match(.comma);
                _ = self.match(.semicolon);
            } else {
                return error.SyntaxError;
            }
        }
        if (!self.match(.r_brace)) return error.SyntaxError;
        _ = self.match(.semicolon);
    }

    /// Fills `dst` (shifted by `off`) from `Name {..}`, `{..}`, `[..]` or another
    /// struct. `init_only` marks a `sta` declaration, whose fields go through
    /// storeStaInit.
    fn parseStructInit(self: *Compiler, sdef: *const StructDef, dst: StructRef, off: usize, init_only: bool) CompileError!void {
        try self.enter();
        defer self.leave();
        if (self.parseStructRef()) |src| {
            if (!std.mem.eql(u8, src.struct_name, sdef.name)) return error.TypeMismatch;
            var to = dst;
            to.off += off;
            return self.copyStruct(sdef, src, to);
        }
        if (self.cur.tag == .ident and std.mem.eql(u8, self.cur.text, sdef.name)) self.advance();

        const closing: TokenType = if (self.match(.l_brace)) .r_brace else if (self.match(.l_bracket)) .r_bracket else return error.SyntaxError;
        var initialized: [max_locals]bool = @splat(false);
        var idx: usize = 0;
        while (self.cur.tag != closing and self.cur.tag != .eof) {
            const field = if (self.cur.tag == .ident and self.peek.tag == .colon) blk: {
                const f = sdef.findField(self.cur.text) orelse return error.SyntaxError;
                self.advance();
                self.advance();
                break :blk f;
            } else blk: {
                if (idx >= sdef.field_count) return error.SyntaxError;
                idx += 1;
                break :blk sdef.fields[idx - 1];
            };
            const slot_off = off + field.offset;
            if (field.struct_name) |child_name| {
                const child = self.findStructDef(child_name) orelse return error.SyntaxError;
                try self.parseStructInit(child, dst, slot_off, init_only);
            } else {
                if (!init_only) try self.beginStructStore(dst);
                const start = self.op_count;
                try self.parseExpression();
                if (field.data_type != .unknown and self.last_expr_type != .unknown and field.data_type != self.last_expr_type) {
                    return error.TypeMismatch;
                }
                if (init_only) {
                    try self.storeStaInit(dst.base + dst.off + slot_off, start);
                } else {
                    try self.endStructStore(dst, slot_off);
                }
            }
            @memset(initialized[field.offset..][0..field.slot_count], true);
            _ = self.match(.comma);
        }
        try self.expect(closing);
        if (init_only) return;
        for (initialized[0..sdef.total_slots], 0..) |done, fi| {
            if (done) continue;
            try self.beginStructStore(dst);
            _ = try self.emit(.push_0, 0);
            try self.endStructStore(dst, off + fi);
        }
    }

    fn isCaseLabel(self: *Compiler) bool {
        if (self.cur.tag == .ident and std.mem.eql(u8, self.cur.text, "_") and (self.peek.tag == .colon or self.peek.tag == .arrow)) return true;
        if (self.cur.tag == .string and (self.peek.tag == .colon or self.peek.tag == .arrow or self.peek.tag == .pipe)) return true;
        if (self.cur.tag == .number and (self.peek.tag == .colon or self.peek.tag == .arrow or self.peek.tag == .pipe or self.peek.tag == .dot_dot or self.peek.tag == .dot_dot_equal)) return true;
        if (self.cur.tag == .minus and self.peek.tag == .number) return true;
        return false;
    }

    fn parseJmp(self: *Compiler, is_expr: bool) CompileError!bool {
        try self.parseExpression();
        const target_slot = try self.addLocal("");
        _ = try self.emit(.store_local, @intCast(target_slot));

        if (self.jmp_depth >= self.jmp_contexts.len) return error.NestingTooDeep;
        self.jmp_contexts[self.jmp_depth] = .{ .loop_depth = self.loop_depth };
        self.jmp_depth += 1;
        self.scope_depth += 1;
        defer self.scope_depth -= 1;

        const jmp_to_dispatch = try self.emit(.jmp, 0);
        if (!self.match(.l_brace)) return error.SyntaxError;

        const PatKind = enum { num, range, str, default };
        const PatItem = struct {
            kind: PatKind,
            num_val: f64 = 0.0,
            range_max: f64 = 0.0,
            is_inclusive: bool = false,
            str_val: []const u8 = "",
        };
        const JmpArm = struct {
            items: [8]PatItem = undefined,
            item_count: usize = 0,
            is_default: bool = false,
            entry_ip: usize = 0,
            exit_jmp: ?usize = null,
            value_pop: ?usize = null,
            diverges: bool = false,
        };
        // Heap: arms would dominate the recursive parser's stack frames.
        const arms = self.allocator.alloc(JmpArm, 64) catch return error.OutOfMemory;
        defer self.allocator.free(arms);
        var arm_count: usize = 0;
        var default_arm_idx: ?usize = null;
        var had_non_arrow = false;
        var value_type: ?DataType = null;

        while (self.cur.tag != .r_brace and self.cur.tag != .eof) {
            if (arm_count >= 64) return error.TooManyLocals;
            var arm = JmpArm{};

            if (self.cur.tag == .ident and std.mem.eql(u8, self.cur.text, "_")) {
                self.advance();
                arm.is_default = true;
            } else {
                while (true) {
                    var item = PatItem{ .kind = .num };
                    if (self.cur.tag == .ident and self.peek.tag == .dot) {
                        // Enum variant label (`Color.Red`): fold to num/str item.
                        const ename = self.cur.text;
                        const edef = self.findEnumDef(ename) orelse return error.SyntaxError;
                        self.advance();
                        self.advance();
                        if (self.cur.tag != .ident) return error.SyntaxError;
                        const vname = self.cur.text;
                        self.advance();
                        const v = edef.findVariant(vname) orelse return error.UndefinedVariable;
                        if (v.str_val) |s| {
                            item = .{ .kind = .str, .str_val = s };
                        } else {
                            item = .{ .kind = .num, .num_val = v.num_val };
                        }
                    } else if (self.cur.tag == .number or (self.cur.tag == .minus and self.peek.tag == .number)) {
                        var n: f64 = 0.0;
                        if (self.match(.minus)) {
                            n = -self.cur.num_val;
                            self.advance();
                        } else {
                            n = self.cur.num_val;
                            self.advance();
                        }
                        var is_range = false;
                        var is_inclusive = false;
                        if (self.match(.dot_dot_equal)) {
                            is_range = true;
                            is_inclusive = true;
                        } else if (self.match(.dot_dot)) {
                            is_range = true;
                            is_inclusive = false;
                        }
                        if (is_range) {
                            var n2: f64 = 0.0;
                            if (self.match(.minus)) {
                                if (self.cur.tag != .number) return error.SyntaxError;
                                n2 = -self.cur.num_val;
                                self.advance();
                            } else if (self.cur.tag == .number) {
                                n2 = self.cur.num_val;
                                self.advance();
                            } else return error.SyntaxError;
                            item = .{ .kind = .range, .num_val = n, .range_max = n2, .is_inclusive = is_inclusive };
                        } else {
                            item = .{ .kind = .num, .num_val = n };
                        }
                    } else if (self.cur.tag == .string) {
                        const raw = self.cur.text;
                        const s = if (raw.len >= 2 and raw[0] == '"' and raw[raw.len - 1] == '"') raw[1 .. raw.len - 1] else raw;
                        self.advance();
                        item = .{ .kind = .str, .str_val = s };
                    } else return error.SyntaxError;

                    if (arm.item_count >= 8) return error.TooManyLocals;
                    arm.items[arm.item_count] = item;
                    arm.item_count += 1;

                    if (self.match(.pipe)) {
                        continue;
                    }
                    break;
                }
            }

            if (self.match(.arrow)) {
                arm.entry_ip = self.op_count;

                if (self.cur.tag == .l_brace) {
                    const kind = try self.parseBlock();
                    if (kind == .none) self.last_expr_type = .num;
                    if (kind != .diverges) value_type = join(value_type, self.last_expr_type);
                    if (kind == .none and is_expr) _ = try self.emit(.push_0, 0);
                    if (kind == .value and !is_expr) arm.value_pop = try self.emit(.pop, 0);
                    arm.diverges = kind == .diverges;
                    _ = self.match(.comma);
                } else {
                    try self.parseExpression();
                    value_type = join(value_type, self.last_expr_type);
                    if (!is_expr) arm.value_pop = try self.emit(.pop, 0);
                    _ = self.match(.comma);
                    _ = self.match(.semicolon);
                }
                arm.exit_jmp = try self.emit(.jmp, 0);
            } else if (self.match(.colon)) {
                had_non_arrow = true;
                arm.entry_ip = self.op_count;

                if (self.isCaseLabel()) {
                    // Fallthrough to next label
                } else if (self.cur.tag == .l_brace) {
                    _ = self.match(.l_brace);
                    while (self.cur.tag != .r_brace and self.cur.tag != .eof) {
                        try self.parseStatement();
                        if (self.last_stmt == .value) _ = try self.emit(.pop, 0);
                    }
                    try self.expect(.r_brace);
                } else {
                    while (!self.isCaseLabel() and self.cur.tag != .r_brace and self.cur.tag != .eof) {
                        try self.parseStatement();
                        if (self.last_stmt == .value) _ = try self.emit(.pop, 0);
                    }
                }
            } else {
                return error.SyntaxError;
            }

            if (arm.is_default) {
                default_arm_idx = arm_count;
            }
            arms[arm_count] = arm;
            arm_count += 1;
        }

        try self.expect(.r_brace);

        // A final statement-form jmp whose arms all yield a value is the
        // block's result, like a final if/el.
        var is_value = is_expr;
        if (!is_expr and arm_count > 0 and !had_non_arrow and self.atBlockEnd() and
            self.jmp_contexts[self.jmp_depth - 1].break_count == 0)
        {
            var any_value = false;
            is_value = for (arms[0..arm_count]) |a| {
                if (a.value_pop != null) any_value = true else if (!a.diverges) break false;
            } else any_value;
            if (is_value) {
                for (arms[0..arm_count]) |a| {
                    if (a.value_pop) |op_idx| self.ops[op_idx].code = .nop;
                }
            }
        }

        const fallthrough_jmp = if (had_non_arrow) try self.emit(.jmp, 0) else null;
        const dispatch_ip = self.op_count;
        self.patchJump(jmp_to_dispatch, dispatch_ip);

        // Check if Jump Table optimization is possible:
        var can_table = (arm_count >= 2 and !had_non_arrow);
        var min_val: f64 = std.math.inf(f64);
        var max_val: f64 = -std.math.inf(f64);
        for (arms[0..arm_count]) |a| {
            if (a.is_default) continue;
            for (a.items[0..a.item_count]) |it| {
                if (it.kind != .num) { can_table = false; break; }
                if (it.num_val != @floor(it.num_val)) { can_table = false; break; }
                if (it.num_val < min_val) min_val = it.num_val;
                if (it.num_val > max_val) max_val = it.num_val;
            }
            if (!can_table) break;
        }
        // min > max: no arm has a label.
        if (can_table and (min_val > max_val or max_val - min_val >= 64 or min_val < -128)) {
            can_table = false;
        }
        // intFromFloat below traps on out-of-range: keep the table in i32.
        if (can_table and (min_val < -2147483648.0 or max_val > 2147483647.0)) {
            can_table = false;
        }

        const default_entry = if (default_arm_idx) |dai| arms[dai].entry_ip else null;

        if (can_table) {
            const min_i: i32 = @intFromFloat(min_val);
            const count: u32 = @as(u32, @intFromFloat(max_val - min_val)) + 1;
            const packed_arg: i64 = @bitCast(@as(u64, @as(u32, @bitCast(min_i))) | (@as(u64, count) << 32));

            _ = try self.emit(.load_local, @intCast(target_slot));
            _ = try self.emit(.table_jmp, packed_arg);

            var entry_jumps: [64]usize = undefined;
            for (0..count) |ci| {
                const cur_val = min_val + @as(f64, @floatFromInt(ci));
                var target_ip: ?usize = null;
                for (arms[0..arm_count]) |a| {
                    if (a.is_default) continue;
                    for (a.items[0..a.item_count]) |it| {
                        if (it.kind == .num and it.num_val == cur_val) {
                            target_ip = a.entry_ip;
                            break;
                        }
                    }
                    if (target_ip != null) break;
                }
                const j = try self.emit(.jmp, 0);
                entry_jumps[ci] = j;
                if (target_ip) |tip| {
                    self.patchJump(j, tip);
                }
            }
            const def_jmp = try self.emit(.jmp, 0);
            var unhandled_expr_push: ?usize = null;
            if (default_entry == null and is_value) {
                unhandled_expr_push = try self.emit(.push_0, 0);
            }
            const fallback_ip = if (default_entry) |de| de else (if (unhandled_expr_push) |uep| uep else self.op_count);
            self.patchJump(def_jmp, fallback_ip);
            for (0..count) |ci| {
                if (self.ops[entry_jumps[ci]].arg == 0) {
                    self.patchJump(entry_jumps[ci], fallback_ip);
                }
            }
        } else {
            for (arms[0..arm_count]) |a| {
                if (a.is_default) continue;
                for (a.items[0..a.item_count]) |it| {
                    _ = try self.emit(.load_local, @intCast(target_slot));
                    switch (it.kind) {
                        .num => {
                            if (it.num_val == 0.0) {
                                _ = try self.emit(.push_0, 0);
                            } else if (it.num_val == 1.0) {
                                _ = try self.emit(.push_1, 0);
                            } else {
                                _ = try self.emit(.push_num, @bitCast(it.num_val));
                            }
                            _ = try self.emit(.eq, 0);
                            _ = try self.emit(.jmp_if_nonzero, @intCast(a.entry_ip));
                        },
                        .str => {
                            const str_arg = try self.addString(it.str_val);
                            _ = try self.emit(.push_str, str_arg);
                            _ = try self.emit(.eq, 0);
                            _ = try self.emit(.jmp_if_nonzero, @intCast(a.entry_ip));
                        },
                        .range => {
                            _ = try self.emit(.push_num, @bitCast(it.num_val));
                            _ = try self.emit(.ge, 0);
                            const skip_range = try self.emit(.jmp_if_zero, 0);
                            _ = try self.emit(.load_local, @intCast(target_slot));
                            _ = try self.emit(.push_num, @bitCast(it.range_max));
                            if (it.is_inclusive) {
                                _ = try self.emit(.le, 0);
                            } else {
                                _ = try self.emit(.lt, 0);
                            }
                            _ = try self.emit(.jmp_if_nonzero, @intCast(a.entry_ip));
                            self.patchJump(skip_range, self.op_count);
                        },
                        .default => {},
                    }
                }
            }

            if (default_entry) |de| {
                _ = try self.emit(.jmp, @intCast(de));
            } else if (is_value) {
                _ = try self.emit(.push_0, 0);
            }
        }

        const end_ip = self.op_count;
        if (fallthrough_jmp) |fj| {
            self.patchJump(fj, end_ip);
        }

        for (arms[0..arm_count]) |a| {
            if (a.exit_jmp) |ej| {
                self.patchJump(ej, end_ip);
            }
        }

        const jctx = &self.jmp_contexts[self.jmp_depth - 1];
        for (jctx.breaks[0..jctx.break_count]) |b_ip| {
            self.patchJump(b_ip, end_ip);
        }
        self.jmp_depth -= 1;
        self.local_count = target_slot;
        // Without a default arm an unmatched value yields 0.
        if (default_arm_idx == null) value_type = join(value_type, .num);
        self.last_expr_type = if (had_non_arrow) .unknown else value_type orelse .unknown;

        return is_value;
    }

    fn formatMethodName(self: *Compiler, rs: []const u8, mname: []const u8) CompileError![]const u8 {
        const needed = rs.len + 1 + mname.len;
        if (self.method_name_len + needed > self.method_name_buf.len) return error.TooManyFuncs;
        const start = self.method_name_len;
        @memcpy(self.method_name_buf[self.method_name_len .. self.method_name_len + rs.len], rs);
        self.method_name_len += rs.len;
        self.method_name_buf[self.method_name_len] = '.';
        self.method_name_len += 1;
        @memcpy(self.method_name_buf[self.method_name_len .. self.method_name_len + mname.len], mname);
        self.method_name_len += mname.len;
        return self.method_name_buf[start..self.method_name_len];
    }

    noinline fn parseFuncInternal(self: *Compiler, receiver_struct: ?[]const u8, method_name: []const u8) CompileError!void {
        try self.expect(.l_paren);

        const full_name = if (receiver_struct) |rs|
            try self.formatMethodName(rs, method_name)
        else
            method_name;

        const saved_func_name = self.current_func_name;
        self.current_func_name = full_name;

        var uses_slf = false;
        var ret_is_slf = false;
        {
            // Lookahead for `: slf` return type: params are parsed before the
            // return annotation, but slf injection must be decided first.
            var lx = self.lexer;
            var c = self.cur;
            var p = self.peek;
            var depth: usize = 1; // already consumed '('
            while (depth > 0) {
                if (c.tag == .eof) break;
                if (c.tag == .l_paren) depth += 1 else if (c.tag == .r_paren) depth -= 1;
                c = p;
                p = lx.nextToken();
            }
            if (depth == 0 and c.tag == .colon and p.tag == .ident and std.mem.eql(u8, p.text, "slf")) {
                ret_is_slf = true;
            }
        }
        if (ret_is_slf and receiver_struct != null) uses_slf = true;
        if (receiver_struct != null) {
            var lx = self.lexer;
            var c = self.cur;
            var p = self.peek;
            var depth: usize = 0;
            var in_arrow = false;
            while (c.tag != .eof) {
                switch (c.tag) {
                    .arrow => if (depth == 0) {
                        in_arrow = true;
                    },
                    .l_brace => depth += 1,
                    .r_brace => {
                        if (depth <= 1) break;
                        depth -= 1;
                    },
                    .semicolon => if (in_arrow and depth == 0) break,
                    .ident => if (std.mem.eql(u8, c.text, "slf")) {
                        uses_slf = true;
                    },
                    // Interpolated receivers: "{slf.x}".
                    .string => if (std.mem.indexOf(u8, c.text, "slf.") != null) {
                        uses_slf = true;
                    },
                    else => {},
                }
                if (uses_slf) break;
                c = p;
                p = lx.nextToken();
            }
        }

        var param_count: usize = 0;
        var param_names: [8][]const u8 = undefined;
        var param_types: [8]DataType = @splat(.unknown);
        var param_consts: [8]bool = @splat(false);
        var param_annots: [8]?TypeAnnotation = @splat(null);

        if (uses_slf) {
            param_names[0] = "slf";
            param_types[0] = .unknown;
            param_consts[0] = false;
            param_annots[0] = TypeAnnotation{
                .data_type = .unknown,
                .struct_name = receiver_struct.?,
                .is_copy = false,
                .is_const = false,
            };
            param_count = 1;
        }

        while (self.cur.tag != .r_paren and self.cur.tag != .eof) {
            var is_con = false;
            if (self.match(.kw_con)) {
                is_con = true;
            }
            if (param_count >= 8) return error.TooManyLocals;
            param_consts[param_count] = is_con;
            param_names[param_count] = try self.expectIdent();
            const p_annot = try self.parseTypeAnnotation();
            param_annots[param_count] = p_annot;
            param_types[param_count] = if (p_annot) |a| a.data_type else .unknown;
            param_count += 1;
            if (!self.match(.comma)) break;
        }
        try self.expect(.r_paren);
        const ret_annot = try self.parseTypeAnnotation();
        var ret_struct: ?[]const u8 = null;
        if (ret_annot) |a| {
            if (a.struct_name) |sn| {
                if (std.mem.eql(u8, sn, "slf")) {
                    if (receiver_struct == null) return error.UnknownType;
                    ret_is_slf = true;
                    ret_struct = receiver_struct.?;
                } else {
                    ret_struct = sn;
                }
            }
        }
        const saved_func_ret_type = self.current_func_ret_type;
        self.current_func_ret_type = if (ret_annot) |a| a.data_type else .unknown;
        const saved_func_ret_is_slf = self.current_func_ret_is_slf;
        self.current_func_ret_is_slf = ret_is_slf;
        const saved_func_ret_struct = self.current_func_ret_struct;
        self.current_func_ret_struct = ret_struct;

        const skip_jmp = try self.emit(.jmp, 0);
        const entry_ip = self.op_count;
        try self.registerFunc(full_name, entry_ip, param_count, param_annots);
        const func_idx = self.func_count - 1;
        const saved_ret_type = self.ret_type;
        self.ret_type = null;

        if (receiver_struct) |rs| {
            if (self.findStructDefPtr(rs)) |sdef_ptr| {
                try sdef_ptr.addMethod(method_name, full_name, uses_slf);
            }
        }

        // Function slots start at 0 again; keep the outer names off the stack.
        const SavedLocals = struct {
            names: [max_locals][]const u8,
            types: [max_locals]DataType,
            consts: [max_locals]bool,
            values: [max_locals]?Value,
            scopes: [max_locals]usize,
        };
        const saved = self.arena.allocator().create(SavedLocals) catch return error.OutOfMemory;
        saved.names = self.locals;
        saved.types = self.local_types;
        saved.consts = self.local_consts;
        saved.values = self.local_values;
        saved.scopes = self.local_scope_depth;
        const saved_local_count = self.local_count;
        const saved_had_ret = self.current_func_had_ret;
        const saved_frame = self.frame;
        self.local_count = 0;
        self.frame = self.currentFrame();

        var p = param_count;
        while (p > 0) {
            p -= 1;
            const pname = param_names[p];
            const is_con = param_consts[p];
            const annot = param_annots[p];
            if (annot != null and annot.?.struct_name != null) {
                const sname = annot.?.struct_name.?;
                const sdef = self.findStructDef(sname) orelse return error.UnknownType;
                if (annot.?.is_copy) {
                    const ref_slot = try self.addLocal("");
                    _ = try self.emit(.store_local, @intCast(ref_slot));
                    const base_slot = try self.addStructSlots(sdef);
                    try self.addStructVar(pname, sname, base_slot, false, false);
                    self.struct_vars[self.struct_var_count - 1].is_const = is_con;
                    try self.copyStruct(
                        sdef,
                        .{ .struct_name = sname, .base = ref_slot, .is_param_ref = true },
                        .{ .struct_name = sname, .base = base_slot },
                    );
                } else {
                    const slot = try self.addLocal(pname);
                    self.local_consts[slot] = is_con;
                    _ = try self.emit(.store_local, @intCast(slot));
                    try self.addStructVar(pname, sname, slot, false, true);
                    if (self.struct_var_count > 0) {
                        self.struct_vars[self.struct_var_count - 1].is_const = is_con;
                        self.struct_vars[self.struct_var_count - 1].is_param_ref = true;
                    }
                }
            } else {
                const slot = try self.addLocal(pname);
                self.local_types[slot] = param_types[p];
                self.local_consts[slot] = is_con;
                _ = try self.emit(.store_local, @intCast(slot));
            }
        }

        // slf is always stored last, so its slot is local_count - 1.
        const saved_func_slf_slot = self.current_func_slf_slot;
        self.current_func_slf_slot = if (uses_slf) self.local_count - 1 else 0;

        if (self.match(.arrow)) {
            try self.parseExpression();
            if (self.current_func_ret_type != .unknown and self.last_expr_type != .unknown and self.current_func_ret_type != self.last_expr_type) {
                return error.TypeMismatch;
            }
            self.ret_type = self.last_expr_type;
            _ = try self.emit(.ret, 0);
        } else if (self.cur.tag == .l_brace) {
            self.current_func_had_ret = false;
            const kind = try self.parseBlock();
            if (kind != .diverges) {
                const keeps_value = kind == .value and self.current_func_had_ret and !self.current_func_ret_is_slf;
                if (!keeps_value and (self.current_func_ret_is_slf or receiver_struct != null)) {
                    // Methods may end without `ret`: they return slf or 0.
                    if (kind == .value) _ = try self.emit(.pop, 0);
                    if (self.current_func_ret_is_slf) {
                        _ = try self.emit(.load_local, @intCast(self.current_func_slf_slot));
                    } else {
                        _ = try self.emit(.push_0, 0);
                    }
                    self.last_expr_type = .num;
                } else if (!keeps_value) {
                    return error.MissingReturn;
                }
                self.ret_type = join(self.ret_type, self.last_expr_type);
                _ = try self.emit(.ret, 0);
            }
        } else {
            return error.ExpectedFunctionBody;
        }

        // `slf` and struct results are references, not numbers.
        if (ret_annot == null) self.func_ret_types[func_idx] = self.ret_type orelse .unknown;
        self.ret_type = saved_ret_type;
        self.current_func_name = saved_func_name;
        self.current_func_ret_type = saved_func_ret_type;
        self.current_func_ret_is_slf = saved_func_ret_is_slf;
        self.current_func_ret_struct = saved_func_ret_struct;
        self.current_func_slf_slot = saved_func_slf_slot;
        self.current_func_had_ret = saved_had_ret;
        try self.leaveFrame(saved_frame);
        self.locals = saved.names;
        self.local_types = saved.types;
        self.local_consts = saved.consts;
        self.local_values = saved.values;
        self.local_scope_depth = saved.scopes;
        self.local_count = saved_local_count;
        self.patchJump(skip_jmp, self.op_count);
        _ = self.match(.semicolon);
    }

    /// `let name = <struct>`: a reference (`p`, `p.field`, `p.chain()`) or a
    /// copy (`|p|`). Returns false, consuming nothing, for any other initializer.
    fn parseStructLet(self: *Compiler, name: []const u8, wanted: ?[]const u8) CompileError!bool {
        const saved = self.cursor();
        const is_copy = self.match(.pipe);
        if (self.parseStructRef()) |src| {
            if (wanted) |w| if (!std.mem.eql(u8, src.struct_name, w)) return error.TypeMismatch;
            if (is_copy) {
                try self.expect(.pipe);
                const sdef = self.findStructDef(src.struct_name) orelse return error.UnknownType;
                const base = try self.addStructSlots(sdef);
                try self.copyStruct(sdef, src, .{ .struct_name = src.struct_name, .base = base });
                try self.addStructVar(name, src.struct_name, base, false, false);
            } else {
                try self.bindStructAlias(name, src);
            }
            _ = self.match(.semicolon);
            return true;
        }
        self.setCursor(saved);
        if (is_copy or !self.scanSlfChain()) return false;
        // `let q = p.a().b();`: q aliases the receiver.
        try self.parseExpression();
        const rcv = self.last_chain_recv orelse return error.SyntaxError;
        if (wanted) |w| if (!std.mem.eql(u8, rcv.struct_name, w)) return error.TypeMismatch;
        _ = try self.emit(.pop, 0);
        try self.aliasChainResult(name, rcv);
        _ = self.match(.semicolon);
        return true;
    }

    fn parseStateStruct(self: *Compiler, name: []const u8, sdef: *const StructDef, has_init: bool) CompileError!StmtKind {
        const base = self.state_count;
        for (0..sdef.total_slots) |_| _ = try self.addState("");
        try self.addStructVar(name, sdef.name, base, true, false);
        if (has_init) {
            const guard = try self.beginStaInit();
            try self.parseStructInit(sdef, .{ .struct_name = sdef.name, .base = base, .is_state = true }, 0, true);
            try self.endStaInit(guard);
        }
        _ = self.match(.semicolon);
        return .none;
    }

    fn parseStatement(self: *Compiler) CompileError!void {
        try self.enter();
        defer self.leave();
        self.last_chain_recv = null;
        const kind = try self.parseStatementKind();
        // Set last: nested blocks inside the statement also write it.
        self.last_stmt = kind;
    }

    fn addPending(list: *[max_breaks]usize, count: *usize, op_idx: usize) CompileError!void {
        if (count.* >= max_breaks) return error.TooManyJumps;
        list[count.*] = op_idx;
        count.* += 1;
    }

    fn atBlockEnd(self: *const Compiler) bool {
        return self.cur.tag == .eof or self.cur.tag == .r_brace;
    }

    fn isAssignOp(tag: TokenType) bool {
        return tag == .equal or compoundOp(tag) != null;
    }

    fn compoundOp(tag: TokenType) ?OpCode {
        return switch (tag) {
            .plus_equal => .add,
            .minus_equal => .sub,
            .star_equal => .mul,
            .slash_equal => .div,
            else => null,
        };
    }

    fn currentFrame(self: *const Compiler) Frame {
        return .{
            .local = self.local_count,
            .array = self.array_count,
            .struct_var = self.struct_var_count,
            .label = self.label_count,
            .label_fixup = self.label_fixup_count,
            .loop = self.loop_depth,
            .jmp = self.jmp_depth,
        };
    }

    /// Ends a function or tag body: its names go out of scope and none of its
    /// `go`s may stay unresolved.
    fn leaveFrame(self: *Compiler, outer: Frame) CompileError!void {
        for (self.label_fixups[self.frame.label_fixup..self.label_fixup_count]) |lf| {
            if (lf.name.len > 0) return error.UndefinedVariable;
        }
        self.array_count = self.frame.array;
        self.struct_var_count = self.frame.struct_var;
        self.label_count = self.frame.label;
        self.label_fixup_count = self.frame.label_fixup;
        self.frame = outer;
    }

    /// Looks past `name[...][...]` for an assignment operator. Consumes nothing.
    fn isElementAssignment(self: *Compiler) bool {
        const saved = self.cursor();
        defer self.setCursor(saved);
        self.advance();
        while (self.cur.tag == .l_bracket) {
            var depth: usize = 0;
            while (true) {
                switch (self.cur.tag) {
                    .l_bracket => depth += 1,
                    .r_bracket => depth -= 1,
                    .eof => return false,
                    else => {},
                }
                self.advance();
                if (depth == 0) break;
            }
        }
        return isAssignOp(self.cur.tag);
    }

    /// `p.a.b` followed by an assignment operator, split into the struct that
    /// holds the field and the field itself. The caller restores the cursor on null.
    fn parseFieldTarget(self: *Compiler) CompileError!?struct { ref: StructRef, field: StructField } {
        const v = self.findStructVar(self.cur.text) orelse return null;
        self.advance();
        var ref = StructRef{
            .struct_name = v.struct_name,
            .base = v.base_slot,
            .is_state = v.is_state,
            .is_param_ref = v.is_param_ref,
            .is_const = v.is_const,
        };
        while (self.match(.dot)) {
            if (self.cur.tag != .ident) return error.SyntaxError;
            const sdef = self.findStructDef(ref.struct_name) orelse return error.UnknownType;
            const field = sdef.findField(self.cur.text) orelse return null;
            self.advance();
            if (field.struct_name) |child| {
                ref.off += field.offset;
                ref.struct_name = child;
                if (self.cur.tag != .dot) return null;
            } else {
                return if (isAssignOp(self.cur.tag)) .{ .ref = ref, .field = field } else null;
            }
        }
        return null;
    }

    fn parseFieldAssignment(self: *Compiler, ref: StructRef, field: StructField) CompileError!void {
        if (ref.is_const) return error.CannotAssignToConstant;
        const op_tok = self.cur.tag;
        self.advance();
        const op = compoundOp(op_tok);
        const in_frame = !ref.is_state and !ref.is_param_ref;
        const slot = ref.base + ref.off + field.offset;

        if (in_frame and (op_tok == .plus_equal or op_tok == .minus_equal)) {
            const ends = self.peek.tag == .semicolon or self.peek.tag == .r_brace;
            if (ends and self.cur.tag == .number and self.cur.num_val == 1.0) {
                if (field.data_type == .str) return error.TypeMismatch;
                self.advance();
                _ = self.match(.semicolon);
                _ = try self.emit(if (op_tok == .plus_equal) .inc_local else .dec_local, @intCast(slot));
                return;
            }
            if (op_tok == .plus_equal and self.cur.tag == .ident) {
                if (self.matchLocalOperand()) |src| {
                    if (field.data_type != .unknown and src.data_type != .unknown and field.data_type != src.data_type) {
                        return error.TypeMismatch;
                    }
                    _ = self.match(.semicolon);
                    _ = try self.emit(.add_local, @bitCast(@as(u64, slot) | (@as(u64, src.slot) << 16)));
                    return;
                }
            }
        }

        try self.beginStructStore(ref);
        if (op != null) try self.emitStructLoad(ref, field.offset);
        try self.parseExpression();
        if (field.data_type != .unknown and self.last_expr_type != .unknown and field.data_type != self.last_expr_type) {
            return error.TypeMismatch;
        }
        if (op) |code| _ = try self.emit(code, 0);
        try self.endStructStore(ref, field.offset);
        _ = self.match(.semicolon);
    }

    /// Consumes a whole right-hand side that is just a frame slot (`x;` or
    /// `p.a.b;`), so `+=` can add slot to slot. Consumes nothing otherwise.
    fn matchLocalOperand(self: *Compiler) ?struct { slot: usize, data_type: DataType } {
        const saved = self.cursor();
        if (self.peek.tag == .dot) {
            if (self.findStructVar(self.cur.text)) |v| {
                if (!v.is_state and !v.is_param_ref) {
                    var sname: ?[]const u8 = v.struct_name;
                    var slot = v.base_slot;
                    var data_type: DataType = .unknown;
                    self.advance();
                    while (self.match(.dot)) {
                        const sdef = self.findStructDef(sname orelse break) orelse break;
                        const f = (if (self.cur.tag == .ident) sdef.findField(self.cur.text) else null) orelse break;
                        self.advance();
                        slot += f.offset;
                        data_type = f.data_type;
                        sname = f.struct_name;
                    } else if (sname == null and (self.cur.tag == .semicolon or self.cur.tag == .r_brace)) {
                        return .{ .slot = slot, .data_type = data_type };
                    }
                }
            }
        } else if (self.peek.tag == .semicolon or self.peek.tag == .r_brace) {
            if (self.findStructVar(self.cur.text) == null) {
                if (self.findLocal(self.cur.text)) |slot| {
                    self.advance();
                    return .{ .slot = slot, .data_type = self.local_types[slot] };
                }
            }
        }
        self.setCursor(saved);
        return null;
    }

    /// `dst = src;` rebinds, `dst = |src|;` copies, `dst = S{..};` writes through.
    fn parseStructAssignment(self: *Compiler, dst: *StructVar) CompileError!void {
        if (dst.is_const) return error.CannotAssignToConstant;
        const sdef = self.findStructDef(dst.struct_name) orelse return error.UnknownType;
        const is_copy = self.match(.pipe);
        const src = self.parseStructRef() orelse {
            if (is_copy) return error.UndefinedVariable;
            const to = StructRef{
                .struct_name = dst.struct_name,
                .base = dst.base_slot,
                .is_state = dst.is_state,
                .is_param_ref = dst.is_param_ref,
            };
            return self.parseStructInit(sdef, to, 0, false);
        };
        if (!std.mem.eql(u8, src.struct_name, dst.struct_name)) return error.TypeMismatch;
        // Bindings are resolved at compile time, so one made in a nested scope
        // would also apply when that scope does not run.
        const nested = self.scope_depth > dst.scope_depth;

        if (!is_copy) {
            if (nested or src.scope_depth > dst.scope_depth) return error.LifetimeError;
            dst.base_slot = if (src.is_param_ref) try self.paramRefSlot(src) else src.base + src.off;
            dst.is_state = src.is_state;
            dst.is_param_ref = src.is_param_ref;
            dst.is_reference = true;
            return;
        }
        try self.expect(.pipe);
        if (nested and dst.is_reference) return error.LifetimeError;
        if (dst.owned_base_slot == null) {
            dst.owned_base_slot = try self.addStructSlots(sdef);
            dst.owned_is_state = false;
        }
        dst.base_slot = dst.owned_base_slot.?;
        dst.is_state = dst.owned_is_state;
        dst.is_param_ref = false;
        dst.is_reference = false;
        try self.copyStruct(sdef, src, .{ .struct_name = dst.struct_name, .base = dst.base_slot, .is_state = dst.is_state });
    }

    fn parseStatementKind(self: *Compiler) CompileError!StmtKind {
        if (self.match(.kw_jmp)) {
            return if (try self.parseJmp(false)) .value else .none;
        }

        if (self.match(.kw_go)) {
            if (self.cur.tag != .label) return error.SyntaxError;
            const target = self.cur.text;
            self.advance();
            _ = self.match(.semicolon);

            var found_ip: ?usize = null;
            for (self.labels[self.frame.label..self.label_count]) |l| {
                if (std.mem.eql(u8, l.name, target)) {
                    found_ip = l.ip;
                    break;
                }
            }
            if (found_ip) |fip| {
                _ = try self.emit(.jmp, @intCast(fip));
            } else {
                if (self.label_fixup_count >= 64) return error.TooManyLocals;
                const op_idx = try self.emit(.jmp, 0);
                self.label_fixups[self.label_fixup_count] = .{ .name = target, .op_idx = op_idx };
                self.label_fixup_count += 1;
            }
            return .diverges;
        }

        if (self.cur.tag == .label) {
            const name = self.cur.text;
            self.advance();
            _ = self.match(.colon);
            _ = self.match(.semicolon);

            for (self.labels[self.frame.label..self.label_count]) |l| {
                if (std.mem.eql(u8, l.name, name)) return error.DuplicateVariable;
            }
            if (self.label_count >= 64) return error.TooManyLocals;
            const label_ip = self.op_count;
            self.labels[self.label_count] = .{ .name = name, .ip = label_ip };
            self.label_count += 1;

            for (self.label_fixups[self.frame.label_fixup..self.label_fixup_count]) |*lf| {
                if (std.mem.eql(u8, lf.name, name)) {
                    self.patchJump(lf.op_idx, label_ip);
                    lf.name = "";
                }
            }
            return .none;
        }

        if (self.match(.kw_stu)) {
            try self.parseStructDef();
            return .none;
        }

        if (self.match(.kw_enm)) {
            try self.parseEnmDef();
            return .none;
        }

        if (self.match(.kw_let)) {
            const name = try self.expectIdent();
            const annot = try self.parseTypeAnnotation();
            if (annot) |a| {
                if (a.struct_name) |sn| {
                    // `: slf` is only valid as a method return type.
                    if (std.mem.eql(u8, sn, "slf")) return error.UnknownType;
                }
            }
            if (annot) |a| {
                if (a.struct_name) |sname| {
                    const sdef = self.findStructDef(sname) orelse return error.UnknownType;
                    if (self.match(.equal)) {
                        if (try self.parseStructLet(name, sname)) return .none;
                        const base = try self.addStructSlots(sdef);
                        try self.addStructVar(name, sname, base, false, false);
                        try self.parseStructInit(sdef, .{ .struct_name = sname, .base = base }, 0, false);
                    } else {
                        const base = try self.addStructSlots(sdef);
                        try self.addStructVar(name, sname, base, false, false);
                        for (0..sdef.total_slots) |fi| {
                            _ = try self.emit(.push_0, 0);
                            _ = try self.emit(.store_local, @intCast(base + fi));
                        }
                    }
                    _ = self.match(.semicolon);
                    return .none;
                }
            }
            if (self.match(.equal)) {
                if (try self.parseStructLet(name, null)) return .none;
                if (self.cur.tag == .ident and self.peek.tag == .l_brace) {
                    if (self.findStructDef(self.cur.text)) |sdef| {
                        const base = try self.addStructSlots(sdef);
                        try self.addStructVar(name, sdef.name, base, false, false);
                        try self.parseStructInit(sdef, .{ .struct_name = sdef.name, .base = base }, 0, false);
                        _ = self.match(.semicolon);
                        return .none;
                    }
                }
                if (self.cur.tag == .l_bracket) {
                    try self.parseArrayDecl(name, annot, false, false);
                    return .none;
                }
                try self.parseExpression();
                if (annot) |a| {
                    if (a.data_type != .unknown and self.last_expr_type != .unknown and a.data_type != self.last_expr_type) {
                        return error.TypeMismatch;
                    }
                }
            } else {
                if (annot) |t_annot| {
                    if (t_annot.array) |t_arr| {
                        var arr_info = t_arr;
                        arr_info.base_slot = self.local_count;
                        arr_info.is_state = false;
                        for (0..arr_info.total_elements) |_| {
                            const s = try self.addLocal("");
                            _ = try self.emit(.push_0, 0);
                            _ = try self.emit(.store_local, @intCast(s));
                        }
                        try self.addArray(name, arr_info);
                        _ = self.match(.semicolon);
                        return .none;
                    }
                }
                _ = try self.emit(.push_0, 0);
            }
            const slot = try self.addLocal(name);
            self.local_types[slot] = if (annot) |a| (if (a.data_type != .unknown) a.data_type else self.last_expr_type) else self.last_expr_type;
            _ = try self.emit(.store_local, @intCast(slot));
            _ = self.match(.semicolon);
            return .none;
        }

        if (self.match(.kw_sta)) {
            const name = try self.expectIdent();
            const annot = try self.parseTypeAnnotation();
            if (annot) |a| {
                if (a.struct_name) |sn| {
                    if (std.mem.eql(u8, sn, "slf")) return error.UnknownType;
                }
            }
            if (annot) |a| {
                if (a.struct_name) |sname| {
                    const sdef = self.findStructDef(sname) orelse return error.UnknownType;
                    return self.parseStateStruct(name, sdef, self.match(.equal));
                }
            }
            if (self.match(.equal)) {
                if (self.cur.tag == .ident and self.peek.tag == .l_brace) {
                    if (self.findStructDef(self.cur.text)) |sdef| return self.parseStateStruct(name, sdef, true);
                }
                if (self.cur.tag == .l_bracket) {
                    try self.parseArrayDecl(name, annot, true, false);
                    return .none;
                }
                const guard = try self.beginStaInit();
                const start = self.op_count;
                try self.parseExpression();
                const init_type = self.last_expr_type;
                if (annot) |a| {
                    if (a.data_type != .unknown and init_type != .unknown and a.data_type != init_type) {
                        return error.TypeMismatch;
                    }
                }
                const slot = try self.addState(name);
                self.state_types[slot] = if (annot != null and annot.?.data_type != .unknown) annot.?.data_type else init_type;
                try self.storeStaInit(slot, start);
                try self.endStaInit(guard);
                _ = self.match(.semicolon);
                return .none;
            }
            if (annot) |a| {
                if (a.array) |arr| {
                    var info = arr;
                    info.is_state = true;
                    info.base_slot = self.state_count;
                    for (0..info.total_elements) |_| _ = try self.addState("");
                    try self.addArray(name, info);
                    _ = self.match(.semicolon);
                    return .none;
                }
            }
            const slot = try self.addState(name);
            self.state_types[slot] = if (annot) |a| a.data_type else .unknown;
            _ = self.match(.semicolon);
            return .none;
        }

        if (self.match(.kw_con)) {
            const name = try self.expectIdent();
            const annot = try self.parseTypeAnnotation();
            if (annot) |a| {
                if (a.struct_name) |sn| {
                    if (std.mem.eql(u8, sn, "slf")) return error.UnknownType;
                }
            }
            _ = self.match(.equal);

            if (self.match(.at)) {
                _ = self.match(.l_paren);
                if (self.cur.tag == .string) {
                    const raw = self.cur.text;
                    const path = if (raw.len >= 2 and raw[0] == '"' and raw[raw.len - 1] == '"')
                        raw[1 .. raw.len - 1]
                    else
                        raw;
                    self.advance();
                    _ = self.match(.r_paren);
                    _ = self.match(.semicolon);

                    if (std.ascii.eqlIgnoreCase(path, "std")) {
                        try self.addModule(name, .std);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.mat")) {
                        try self.addModule(name, .mat);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.dbg")) {
                        try self.addModule(name, .dbg);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.fmt")) {
                        try self.addModule(name, .fmt);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.rng")) {
                        try self.addModule(name, .rng);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.str")) {
                        try self.addModule(name, .str);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.hsh")) {
                        try self.addModule(name, .hsh);
                        return .none;
                    } else if (std.ascii.eqlIgnoreCase(path, "std.nos")) {
                        try self.addModule(name, .nos);
                        return .none;
                    }
                    return .none;
                }
            }

            if (self.cur.tag == .l_bracket) {
                try self.parseArrayDecl(name, annot, false, true);
                return .none;
            }

            if (self.cur.tag == .ident) {
                const target_id = self.cur.text;
                if (self.findModule(target_id)) |mod| {
                    if (mod == .std and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "mat")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .mat);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "dbg")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .dbg);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "fmt")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .fmt);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "rng")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .rng);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "str")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .str);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "hsh")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .hsh);
                            return .none;
                        }
                        if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "nos")) {
                            self.advance();
                            _ = self.match(.semicolon);
                            try self.addModule(name, .nos);
                            return .none;
                        }
                    }
                }
            }

            const start = self.op_count;
            try self.parseExpression();
            if (annot) |a| {
                if (a.data_type != .unknown and self.last_expr_type != .unknown and a.data_type != self.last_expr_type) {
                    return error.TypeMismatch;
                }
            }
            const value = try self.foldConst(start);
            const slot = try self.addLocal(name);
            self.local_values[slot] = value;
            if (value != null and self.scope_depth == 0) {
                if (self.const_count >= self.consts.len) return error.TooManyLocals;
                self.consts[self.const_count] = .{ .name = name, .value = value.? };
                self.const_count += 1;
            }
            self.local_types[slot] = if (annot) |a| (if (a.data_type != .unknown) a.data_type else self.last_expr_type) else self.last_expr_type;
            self.local_consts[slot] = true;
            _ = try self.emit(.store_local, @intCast(slot));
            _ = self.match(.semicolon);
            return .none;
        }

        if (self.match(.kw_if)) {
            return self.parseIfStatement();
        }

        if (self.match(.kw_lop)) {
            try self.parseLoop();
            return .none;
        }

        if (self.match(.kw_out)) {
            const in_loop = self.loop_depth > self.frame.loop;
            if (!in_loop and self.jmp_depth == self.frame.jmp) return error.BreakOutsideLoop;
            const jmp_idx = try self.emit(.jmp, 0);
            if (in_loop) {
                const loop = &self.loops[self.loop_depth - 1];
                try addPending(&loop.breaks, &loop.break_count, jmp_idx);
            } else {
                const jctx = &self.jmp_contexts[self.jmp_depth - 1];
                try addPending(&jctx.breaks, &jctx.break_count, jmp_idx);
            }
            _ = self.match(.semicolon);
            return .diverges;
        }

        if (self.match(.kw_skp)) {
            const in_loop = self.loop_depth > self.frame.loop;
            // Innermost construct wins: a loop inside a jmp arm continues itself.
            const in_jmp = self.jmp_depth > self.frame.jmp and self.jmp_contexts[self.jmp_depth - 1].loop_depth == self.loop_depth;
            if (!in_loop and !in_jmp) return error.ContinueOutsideLoop;
            const jmp_idx = try self.emit(.jmp, 0);
            if (in_jmp) {
                const jctx = &self.jmp_contexts[self.jmp_depth - 1];
                try addPending(&jctx.breaks, &jctx.break_count, jmp_idx);
            } else {
                const loop = &self.loops[self.loop_depth - 1];
                try addPending(&loop.continues, &loop.continue_count, jmp_idx);
            }
            _ = self.match(.semicolon);
            return .diverges;
        }

        if (self.match(.kw_ret)) {
            self.current_func_had_ret = true;
            if (self.cur.tag != .semicolon and self.cur.tag != .r_brace and self.cur.tag != .eof) {
                try self.parseExpression();
                if (self.current_func_ret_type != .unknown and self.last_expr_type != .unknown and self.current_func_ret_type != self.last_expr_type) {
                    return error.TypeMismatch;
                }
            } else {
                if (self.current_func_ret_is_slf) {
                    // Bare `ret;` inside an `: slf` method returns the receiver.
                    _ = try self.emit(.load_local, @intCast(self.current_func_slf_slot));
                } else {
                    if (self.current_func_ret_type != .unknown and self.current_func_ret_type != .num) {
                        return error.TypeMismatch;
                    }
                    _ = try self.emit(.push_0, 0);
                }
                self.last_expr_type = .num;
            }
            self.ret_type = join(self.ret_type, self.last_expr_type);
            _ = try self.emit(.ret, 0);
            _ = self.match(.semicolon);
            return .diverges;
        }

        if (self.match(.kw_tag)) {
            const name = try self.expectIdent();
            try self.expect(.arrow);
            if (self.tag_count >= max_tags) return error.TooManyTags;
            for (self.tags[0..self.tag_count]) |t| {
                if (std.mem.eql(u8, t.name, name)) return error.DuplicateVariable;
            }

            const skip_jmp = try self.emit(.jmp, 0);
            const tag_idx = self.tag_count;
            self.tags[tag_idx] = .{ .name = name, .entry_ip = self.op_count };
            self.tag_count += 1;
            const saved_ret_type = self.ret_type;
            self.ret_type = null;

            const saved_frame = self.frame;
            const saved_locals = self.local_count;
            self.frame = self.currentFrame();
            var diverges = false;
            if (self.cur.tag == .l_brace) {
                const kind = try self.parseBlock();
                diverges = kind == .diverges;
                if (kind == .none) self.last_expr_type = .num;
            } else if (self.cur.tag == .ident and self.isTagFuncRef()) {
                const func_name = try self.expectIdent();
                if (self.findFunc(func_name) == null) self.tag_func_refs[tag_idx] = func_name;
                try self.emitCall(func_name, 0, @splat(null));
            } else {
                try self.parseExpression();
            }
            if (!diverges) self.ret_type = join(self.ret_type, self.last_expr_type);
            self.tags[tag_idx].result_type = (self.ret_type orelse DataType.unknown).static();
            self.ret_type = saved_ret_type;
            _ = try self.emit(.halt, 0);
            try self.leaveFrame(saved_frame);
            self.local_count = saved_locals;
            self.patchJump(skip_jmp, self.op_count);
            _ = self.match(.semicolon);
            return .none;
        }

        if (self.match(.kw_fun)) {
            var name = try self.expectIdent();
            var rec_sname: ?[]const u8 = null;
            if (self.match(.dot)) {
                rec_sname = name;
                if (self.cur.tag != .ident) return error.SyntaxError;
                name = self.cur.text;
                self.advance();
            }
            try self.parseFuncInternal(rec_sname, name);
            return .none;
        }

        if (self.cur.tag == .l_brace) {
            const kind = try self.parseBlock();
            _ = self.match(.semicolon);
            if (kind == .value and !self.atBlockEnd()) {
                _ = try self.emit(.pop, 0);
                return .none;
            }
            return kind;
        }

        if (self.cur.tag == .ident and self.peek.tag == .l_bracket) {
            if (self.findArray(self.cur.text)) |arr| {
                if (self.isElementAssignment()) {
                    if (arr.is_const) return error.CannotAssignToConstant;
                    self.advance();
                    if (try self.emitArrayOffset(arr) != arr.dim_count) return error.DimensionMismatch;
                    const op_tok = self.cur.tag;
                    self.advance();
                    if (op_tok != .equal) {
                        _ = try self.emit(.dup, 0);
                        try self.emitElem(if (arr.is_state) .load_state_elem else .load_local_elem, arr);
                    }
                    try self.parseExpression();
                    if (arr.elem_type != .unknown and self.last_expr_type != .unknown and arr.elem_type != self.last_expr_type) {
                        return error.TypeMismatch;
                    }
                    if (compoundOp(op_tok)) |code| _ = try self.emit(code, 0);
                    try self.emitElem(if (arr.is_state) .store_state_elem else .store_local_elem, arr);
                    _ = self.match(.semicolon);
                    return .none;
                }
            }
        }

        if (self.cur.tag == .ident and self.peek.tag == .dot) {
            const saved = self.cursor();
            if (try self.parseFieldTarget()) |target| {
                try self.parseFieldAssignment(target.ref, target.field);
                return .none;
            }
            self.setCursor(saved);
        }

        if (self.cur.tag == .ident and self.peek.tag == .equal) {
            if (self.findStructVarPtr(self.cur.text)) |dst| {
                self.advance();
                self.advance();
                try self.parseStructAssignment(dst);
                _ = self.match(.semicolon);
                return .none;
            }
        }

        if (self.cur.tag == .ident and (self.peek.tag == .equal or self.peek.tag == .plus_equal or self.peek.tag == .minus_equal or self.peek.tag == .star_equal or self.peek.tag == .slash_equal)) {
            const name = self.cur.text;
            self.advance();
            const op_tok = self.cur.tag;
            self.advance();

            const is_local = self.findLocal(name);
            const is_state = self.findState(name);

            if (is_local == null and is_state == null) {
                return if (self.findConst(name) != null) error.CannotAssignToConstant else error.UndefinedVariable;
            }
            if (is_local) |slot| {
                if (self.local_consts[slot]) {
                    return error.CannotAssignToConstant;
                }
            }

            if (is_local != null and (self.peek.tag == .semicolon or self.peek.tag == .r_brace)) {
                if (op_tok == .plus_equal and self.cur.tag == .number and self.cur.num_val == 1.0) {
                    if (self.local_types[is_local.?] == .str) return error.TypeMismatch;
                    self.advance();
                    _ = self.match(.semicolon);
                    _ = try self.emit(.inc_local, @intCast(is_local.?));
                    return .none;
                }
                if (op_tok == .minus_equal and self.cur.tag == .number and self.cur.num_val == 1.0) {
                    if (self.local_types[is_local.?] == .str) return error.TypeMismatch;
                    self.advance();
                    _ = self.match(.semicolon);
                    _ = try self.emit(.dec_local, @intCast(is_local.?));
                    return .none;
                }
                if (op_tok == .plus_equal and self.cur.tag == .ident) {
                    if (self.findLocal(self.cur.text)) |src_slot| {
                        if (self.local_types[is_local.?] != .unknown and self.local_types[src_slot] != .unknown and self.local_types[is_local.?] != self.local_types[src_slot]) {
                            return error.TypeMismatch;
                        }
                        self.advance();
                        _ = self.match(.semicolon);
                        const packed_arg: i64 = @bitCast(@as(u64, @intCast(is_local.?)) | (@as(u64, @intCast(src_slot)) << 16));
                        _ = try self.emit(.add_local, packed_arg);
                        return .none;
                    }
                }
            }

            if (op_tok != .equal) {
                if (is_local) |slot| {
                    try self.emitLoad(.load_local, slot, self.local_types[slot]);
                } else if (is_state) |slot| {
                    try self.emitLoad(.load_state, slot, self.state_types[slot]);
                }
            } else {
                var is_copy = false;
                if (self.cur.tag == .pipe) {
                    is_copy = true;
                }
                if (!is_copy and self.cur.tag == .ident and (self.peek.tag == .semicolon or self.peek.tag == .r_brace)) {
                    if (self.findLocal(self.cur.text)) |src_slot| {
                        const dst_type = if (is_local) |slot| self.local_types[slot] else if (is_state) |slot| self.state_types[slot] else DataType.unknown;
                        const src_type = self.local_types[src_slot];
                        if (src_type == .str or dst_type == .str) {
                            const dst_scope = if (is_local) |slot| self.local_scope_depth[slot] else 0;
                            if (self.local_scope_depth[src_slot] > dst_scope) {
                                return error.LifetimeError;
                            }
                        }
                    }
                }
            }

            try self.parseExpression();

            const target_type = if (is_local) |slot| self.local_types[slot] else if (is_state) |slot| self.state_types[slot] else DataType.unknown;
            if (target_type != .unknown and self.last_expr_type != .unknown and target_type != self.last_expr_type) {
                return error.TypeMismatch;
            }
            if (op_tok == .equal) {
                if (is_local) |slot| {
                    if (self.local_types[slot] == .unknown) self.local_types[slot] = self.last_expr_type;
                } else if (is_state) |slot| {
                    if (self.state_types[slot] == .unknown) self.state_types[slot] = self.last_expr_type;
                }
            }

            switch (op_tok) {
                .plus_equal => _ = try self.emit(.add, 0),
                .minus_equal => _ = try self.emit(.sub, 0),
                .star_equal => _ = try self.emit(.mul, 0),
                .slash_equal => _ = try self.emit(.div, 0),
                else => {},
            }

            if (is_local) |slot| {
                _ = try self.emit(.store_local, @intCast(slot));
            } else if (is_state) |slot| {
                _ = try self.emit(.store_state, @intCast(slot));
            }
            _ = self.match(.semicolon);
            return .none;
        }

        try self.parseExpression();
        _ = self.match(.semicolon);
        if (self.atBlockEnd()) return .value;
        _ = try self.emit(.pop, 0);
        return .none;
    }

    fn parseBlock(self: *Compiler) CompileError!StmtKind {
        try self.enter();
        defer self.leave();
        try self.expect(.l_brace);
        self.scope_depth += 1;
        defer self.scope_depth -= 1;
        const saved_locals = self.local_count;
        const saved_arrays = self.array_count;
        const saved_struct_vars = self.struct_var_count;

        var kind: ?StmtKind = null;
        while (self.cur.tag != .r_brace and self.cur.tag != .eof) {
            try self.parseStatement();
            kind = self.last_stmt;
        }
        try self.expect(.r_brace);

        if (kind == null) {
            _ = try self.emit(.push_0, 0);
            self.last_expr_type = .num;
            kind = .value;
        }
        self.local_count = saved_locals;
        self.array_count = saved_arrays;
        self.struct_var_count = saved_struct_vars;
        return kind.?;
    }

    fn parseIfStatement(self: *Compiler) CompileError!StmtKind {
        // Pending exit jumps and branch pops, linked through their args.
        var exits: i64 = -1;
        var pops: i64 = -1;
        var all_value = true;
        var any_value = false;
        var has_else = false;
        var value_type: ?DataType = null;

        while (true) {
            try self.parseExpression();
            const false_jmp = try self.emit(.jmp_if_zero, 0);
            const kind = try self.parseBlock();
            if (kind == .value) value_type = join(value_type, self.last_expr_type);
            try self.linkBranch(kind, &pops, &all_value, &any_value);
            exits = @intCast(try self.emit(.jmp, exits));
            self.patchJump(false_jmp, self.op_count);
            if (!self.match(.kw_lf)) break;
        }
        if (self.match(.kw_el)) {
            has_else = true;
            const kind = try self.parseBlock();
            if (kind == .value) value_type = join(value_type, self.last_expr_type);
            try self.linkBranch(kind, &pops, &all_value, &any_value);
        }

        // Only a final if/el where every branch yields a value is a value itself.
        const is_value = has_else and all_value and any_value and self.atBlockEnd();
        while (pops >= 0) {
            const op = &self.ops[@intCast(pops)];
            pops = op.arg;
            op.* = .{ .code = if (is_value) .nop else .pop };
        }
        while (exits >= 0) {
            const op = &self.ops[@intCast(exits)];
            exits = op.arg;
            op.arg = @intCast(self.op_count);
        }
        if (is_value) {
            self.last_expr_type = value_type.?;
            return .value;
        }
        return if (has_else and all_value) .diverges else .none;
    }

    fn linkBranch(self: *Compiler, kind: StmtKind, pops: *i64, all_value: *bool, any_value: *bool) CompileError!void {
        switch (kind) {
            .value => {
                pops.* = @intCast(try self.emit(.pop, pops.*));
                any_value.* = true;
            },
            .none => all_value.* = false,
            .diverges => {},
        }
    }

    fn pushLoop(self: *Compiler) CompileError!void {
        if (self.loop_depth >= max_loops) return error.NestingTooDeep;
        self.loops[self.loop_depth] = .{};
        self.loop_depth += 1;
    }

    fn parseLoop(self: *Compiler) CompileError!void {
        // The loop variable and its limit are scoped to the loop.
        const saved_locals = self.local_count;
        defer self.local_count = saved_locals;
        var var1_name: ?[]const u8 = null;
        var var2_name: ?[]const u8 = null;
        if (self.match(.pipe)) {
            var1_name = try self.expectIdent();
            if (self.match(.comma)) var2_name = try self.expectIdent();
            try self.expect(.pipe);
        }

        if (var1_name != null and self.cur.tag == .ident and self.findArray(self.cur.text) != null and self.peek.tag == .l_brace) {
            const arr_name = self.cur.text;
            const arr = self.findArray(arr_name).?;
            self.advance();

            if (arr.dim_count != 1) return error.DimensionMismatch;
            const N = arr.dims[0];
            const v_name = var1_name.?;
            const idx_name = var2_name;

            const idx_slot = if (idx_name) |n| (try self.addLocal(n)) else (try self.addLocal(""));
            const v_slot = try self.addLocal(v_name);

            const limit_slot = try self.addLocal("");
            _ = try self.emit(.push_num, @bitCast(@as(f64, @floatFromInt(N))));
            _ = try self.emit(.store_local, @intCast(limit_slot));

            _ = try self.emit(.push_0, 0);
            _ = try self.emit(.store_local, @intCast(idx_slot));

            try self.pushLoop();

            _ = try self.emit(.load_local, @intCast(idx_slot));
            _ = try self.emit(.load_local, @intCast(limit_slot));
            _ = try self.emit(.lt, 0);
            const exit_cond_jmp = try self.emit(.jmp_if_zero, 0);

            const loop_body_ip = self.op_count;

            _ = try self.emit(.load_local, @intCast(idx_slot));
            try self.emitElem(if (arr.is_state) .load_state_elem else .load_local_elem, arr);
            _ = try self.emit(.store_local, @intCast(v_slot));

            if (try self.parseBlock() == .value) {
                _ = try self.emit(.pop, 0);
            }

            const continue_ip = self.op_count;
            const current_loop = &self.loops[self.loop_depth - 1];
            for (current_loop.continues[0..current_loop.continue_count]) |cnt_jmp| {
                self.patchJump(cnt_jmp, continue_ip);
            }

            const packed_arg: i64 = @bitCast(
                @as(u64, @intCast(idx_slot)) |
                (@as(u64, @intCast(limit_slot)) << 16) |
                (@as(u64, @intCast(loop_body_ip)) << 32)
            );
            _ = try self.emit(.loop_step, packed_arg);
            const loop_end_ip = self.op_count;
            self.patchJump(exit_cond_jmp, loop_end_ip);

            self.loop_depth -= 1;
            for (current_loop.breaks[0..current_loop.break_count]) |brk_jmp| {
                self.patchJump(brk_jmp, loop_end_ip);
            }
            return;
        }

        var loop_var_slot: ?usize = if (var1_name) |n| (try self.addLocal(n)) else null;
        var is_infinite = false;
        var is_range = false;
        var limit_slot: usize = 0;

        if (self.match(.kw_tru)) {
            is_infinite = true;
        } else if (self.cur.tag == .number and self.cur.num_val == 1.0 and self.peek.tag == .l_brace) {
            self.advance();
            is_infinite = true;
        } else {
            const vslot = loop_var_slot orelse (try self.addLocal(""));
            loop_var_slot = vslot;
            limit_slot = try self.addLocal("");

            try self.parseExpression();
            if (self.match(.dot_dot_equal)) {
                is_range = true;
                _ = try self.emit(.store_local, @intCast(vslot));
                try self.parseExpression();
                try self.emitBuiltinCall(.next_up, 1);
                _ = try self.emit(.store_local, @intCast(limit_slot));
            } else if (self.match(.dot_dot)) {
                is_range = true;
                _ = try self.emit(.store_local, @intCast(vslot));
                try self.parseExpression();
                _ = try self.emit(.store_local, @intCast(limit_slot));
            } else {
                _ = try self.emit(.store_local, @intCast(limit_slot));
                _ = try self.emit(.push_0, 0);
                _ = try self.emit(.store_local, @intCast(vslot));
            }
        }

        const loop_start_ip = self.op_count;
        try self.pushLoop();

        var exit_cond_jmp: ?usize = null;
        if (!is_infinite) {
            const vslot = loop_var_slot.?;
            _ = try self.emit(.load_local, @intCast(vslot));
            _ = try self.emit(.load_local, @intCast(limit_slot));
            _ = try self.emit(.lt, 0);
            exit_cond_jmp = try self.emit(.jmp_if_zero, 0);
        }

        const loop_body_ip = self.op_count;

        if (try self.parseBlock() == .value) {
            _ = try self.emit(.pop, 0);
        }

        const continue_ip = self.op_count;
        const current_loop = &self.loops[self.loop_depth - 1];
        for (current_loop.continues[0..current_loop.continue_count]) |cnt_jmp| {
            self.patchJump(cnt_jmp, continue_ip);
        }

        if (!is_infinite) {
            const vslot = loop_var_slot.?;
            const packed_arg: i64 = @bitCast(
                @as(u64, @intCast(vslot)) |
                (@as(u64, @intCast(limit_slot)) << 16) |
                (@as(u64, @intCast(loop_body_ip)) << 32)
            );
            _ = try self.emit(.loop_step, packed_arg);
        } else {
            _ = try self.emit(.jmp, @intCast(loop_start_ip));
        }
        const loop_end_ip = self.op_count;

        if (exit_cond_jmp) |j| {
            self.patchJump(j, loop_end_ip);
        }

        self.loop_depth -= 1;
        for (current_loop.breaks[0..current_loop.break_count]) |brk_jmp| {
            self.patchJump(brk_jmp, loop_end_ip);
        }
    }

    pub fn parseExpression(self: *Compiler) CompileError!void {
        try self.enter();
        defer self.leave();
        self.expr_depth += 1;
        defer self.expr_depth -= 1;
        try self.parseTernary();
    }

    fn unify(a: DataType, b: DataType) DataType {
        return if (a == b) a else .unknown;
    }

    fn join(acc: ?DataType, t: DataType) DataType {
        return if (acc) |a| unify(a, t) else t;
    }

    fn parseTernary(self: *Compiler) CompileError!void {
        try self.parseOr();
        if (self.match(.question)) {
            const false_jmp = try self.emit(.jmp_if_zero, 0);
            try self.parseExpression();
            const then_type = self.last_expr_type;
            const exit_jmp = try self.emit(.jmp, 0);
            self.patchJump(false_jmp, self.op_count);
            try self.expect(.colon);
            try self.parseExpression();
            self.last_expr_type = unify(then_type, self.last_expr_type);
            self.patchJump(exit_jmp, self.op_count);
        }
    }

    fn parseOr(self: *Compiler) CompileError!void {
        try self.parseAnd();
        while (self.match(.or_or)) {
            const lhs_type = self.last_expr_type;
            _ = try self.emit(.dup, 0);
            const skip_jmp = try self.emit(.jmp_if_nonzero, 0);
            _ = try self.emit(.pop, 0);
            try self.parseAnd();
            self.last_expr_type = unify(lhs_type, self.last_expr_type);
            self.patchJump(skip_jmp, self.op_count);
        }
    }

    fn parseAnd(self: *Compiler) CompileError!void {
        try self.parseBitOr();
        while (self.match(.and_and)) {
            const lhs_type = self.last_expr_type;
            _ = try self.emit(.dup, 0);
            const skip_jmp = try self.emit(.jmp_if_zero, 0);
            _ = try self.emit(.pop, 0);
            try self.parseBitOr();
            self.last_expr_type = unify(lhs_type, self.last_expr_type);
            self.patchJump(skip_jmp, self.op_count);
        }
    }

    fn parseBitOr(self: *Compiler) CompileError!void {
        try self.parseBitXor();
        while (self.copy_depth == 0 and self.match(.pipe)) {
            try self.parseBitXor();
            _ = try self.emit(.bit_or, 0);
            self.last_expr_type = .num;
        }
    }

    fn parseBitXor(self: *Compiler) CompileError!void {
        try self.parseBitAnd();
        while (self.match(.caret)) {
            try self.parseBitAnd();
            _ = try self.emit(.bit_xor, 0);
            self.last_expr_type = .num;
        }
    }

    fn parseBitAnd(self: *Compiler) CompileError!void {
        try self.parseEquality();
        while (self.match(.amp)) {
            try self.parseEquality();
            _ = try self.emit(.bit_and, 0);
            self.last_expr_type = .num;
        }
    }

    fn parseEquality(self: *Compiler) CompileError!void {
        try self.parseRelational();
        while (true) {
            if (self.match(.equal_equal)) {
                try self.parseRelational();
                _ = try self.emit(.eq, 0);
                self.last_expr_type = .num;
            } else if (self.match(.bang_equal)) {
                try self.parseRelational();
                _ = try self.emit(.ne, 0);
                self.last_expr_type = .num;
            } else break;
        }
    }

    fn parseRelational(self: *Compiler) CompileError!void {
        try self.parseShift();
        while (true) {
            if (self.match(.less)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseShift();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.lt, 0);
                self.last_expr_type = .num;
            } else if (self.match(.less_equal)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseShift();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.le, 0);
                self.last_expr_type = .num;
            } else if (self.match(.greater)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseShift();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.gt, 0);
                self.last_expr_type = .num;
            } else if (self.match(.greater_equal)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseShift();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.ge, 0);
                self.last_expr_type = .num;
            } else break;
        }
    }

    fn parseShift(self: *Compiler) CompileError!void {
        try self.parseAddSub();
        while (true) {
            if (self.match(.less_less)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseAddSub();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.shl, 0);
                self.last_expr_type = .num;
            } else if (self.match(.greater_greater)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseAddSub();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.shr, 0);
                self.last_expr_type = .num;
            } else break;
        }
    }

    fn parseAddSub(self: *Compiler) CompileError!void {
        try self.parseMulDiv();
        while (true) {
            if (self.match(.plus)) {
                const lhs_type = self.last_expr_type;
                try self.parseMulDiv();
                const rhs_type = self.last_expr_type;
                _ = try self.emit(.add, 0);
                if (lhs_type == .str or rhs_type == .str) {
                    self.last_expr_type = .str;
                } else if (lhs_type == .num and rhs_type == .num) {
                    self.last_expr_type = .num;
                } else {
                    self.last_expr_type = .unknown;
                }
            } else if (self.match(.minus)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseMulDiv();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.sub, 0);
                self.last_expr_type = .num;
            } else break;
        }
    }

    fn parseMulDiv(self: *Compiler) CompileError!void {
        try self.parseUnary();
        while (true) {
            if (self.match(.star)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseUnary();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.mul, 0);
                self.last_expr_type = .num;
            } else if (self.match(.slash)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseUnary();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.div, 0);
                self.last_expr_type = .num;
            } else if (self.match(.percent)) {
                const lhs_type = self.last_expr_type;
                if (lhs_type == .str) return error.TypeMismatch;
                try self.parseUnary();
                if (self.last_expr_type == .str) return error.TypeMismatch;
                _ = try self.emit(.mod, 0);
                self.last_expr_type = .num;
            } else break;
        }
    }

    fn parseUnary(self: *Compiler) CompileError!void {
        try self.enter();
        defer self.leave();
        if (self.match(.minus)) {
            try self.parseUnary();
            if (self.last_expr_type == .str) return error.TypeMismatch;
            _ = try self.emit(.neg, 0);
            self.last_expr_type = .num;
        } else if (self.match(.bang)) {
            try self.parseUnary();
            _ = try self.emit(.lnot, 0);
            self.last_expr_type = .num;
        } else if (self.match(.tilde)) {
            try self.parseUnary();
            if (self.last_expr_type == .str) return error.TypeMismatch;
            _ = try self.emit(.bit_not, 0);
            self.last_expr_type = .num;
        } else {
            try self.parsePrimary();
        }
    }

    fn parsePrimary(self: *Compiler) CompileError!void {
        // Forms that do not know their type must not inherit the last one.
        self.last_expr_type = .unknown;
        if (self.cur.tag == .number) {
            const val = self.cur.num_val;
            self.advance();
            self.last_expr_type = .num;
            if (val == 0.0) {
                _ = try self.emit(.push_0, 0);
            } else if (val == 1.0) {
                _ = try self.emit(.push_1, 0);
            } else {
                _ = try self.emit(.push_num, @bitCast(val));
            }
            return;
        }

        if (self.match(.kw_tru)) {
            self.last_expr_type = .num;
            _ = try self.emit(.push_1, 0);
            return;
        }
        if (self.match(.kw_fls)) {
            self.last_expr_type = .num;
            _ = try self.emit(.push_0, 0);
            return;
        }

        if (self.cur.tag == .host_tag) {
            const name = self.cur.text;
            self.advance();
            const host_idx = try self.getOrAddHostTag(name);
            self.last_expr_type = switch (self.hostTagType(host_idx)) {
                .num => .num,
                .str => .str,
                .dynamic => .unknown,
            };
            _ = try self.emit(.load_host, @intCast(host_idx));
            return;
        }

        if (self.cur.tag == .string) {
            const tok = self.cur;
            self.advance();
            try self.compileInterpolatedString(tok.text, tok.pos);
            self.last_expr_type = .str;
            return;
        }

        if (self.match(.l_paren)) {
            // Pipes inside parentheses are bitwise again.
            const saved_copy = self.copy_depth;
            self.copy_depth = 0;
            defer self.copy_depth = saved_copy;
            try self.parseExpression();
            try self.expect(.r_paren);
            return;
        }

        if (self.match(.pipe)) {
            self.copy_depth += 1;
            defer self.copy_depth -= 1;
            try self.parseExpression();
            if (!self.match(.pipe)) return error.SyntaxError;
            return;
        }

        if (self.match(.kw_jmp)) {
            _ = try self.parseJmp(true);
            return;
        }

        if (self.cur.tag == .l_brace) {
            const kind = try self.parseBlock();
            if (kind == .none) {
                _ = try self.emit(.push_0, 0);
                self.last_expr_type = .num;
            } else if (kind == .diverges) {
                self.last_expr_type = .unknown;
            }
            return;
        }

        if (self.cur.tag == .l_bracket) {
            var arr_info = ArrayInfo{};
            arr_info.base_slot = self.local_count;
            arr_info.is_state = false;
            try self.parseArrayLiteral(&arr_info);
            if (self.cur.tag == .l_bracket) {
                try self.emitArrayIndexing(arr_info);
                return;
            }
            // An array is not a value; it needs a name or an index.
            return error.TypeMismatch;
        }

        if (self.cur.tag == .ident) {
            const name = self.cur.text;

            if (self.findStructVar(name)) |svar| {
                if (self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag != .ident) return error.SyntaxError;
                    var fname = self.cur.text;
                    self.advance();
                    var curr_sdef = self.findStructDef(svar.struct_name) orelse return error.SyntaxError;
                    var total_offset: usize = 0;
                    var is_method = false;
                    var method_info: ?StructDef.StructMethod = null;

                    if (curr_sdef.findMethod(fname)) |m| {
                        if (self.cur.tag == .l_paren) {
                            is_method = true;
                            method_info = m;
                        }
                    }

                    if (!is_method) {
                        var field = curr_sdef.findField(fname) orelse return error.UndefinedVariable;
                        total_offset += field.offset;
                        var curr_dt: DataType = field.data_type;

                        while (self.cur.tag == .dot) {
                            self.advance();
                            if (self.cur.tag != .ident) return error.SyntaxError;
                            fname = self.cur.text;
                            self.advance();
                            const child_sname = field.struct_name orelse return error.SyntaxError;
                            curr_sdef = self.findStructDef(child_sname) orelse return error.SyntaxError;
                            if (curr_sdef.findMethod(fname)) |m| {
                                if (self.cur.tag == .l_paren) {
                                    is_method = true;
                                    method_info = m;
                                    break;
                                }
                            }
                            field = curr_sdef.findField(fname) orelse return error.UndefinedVariable;
                            total_offset += field.offset;
                            curr_dt = field.data_type;
                        }

                        if (!is_method) {
                            // A whole struct is not a value.
                            if (field.struct_name != null) return error.TypeMismatch;
                            const slot = svar.base_slot + total_offset;
                            self.last_expr_type = curr_dt;
                            if (svar.is_param_ref) {
                                _ = try self.emit(.load_local, @intCast(svar.base_slot));
                                try self.emitLoad(.load_local_elem, total_offset, curr_dt);
                            } else {
                                try self.emitLoad(if (svar.is_state) .load_state else .load_local, slot, curr_dt);
                            }
                            return;
                        }
                    }

                    const m = method_info.?;
                    var recv = SlfRecv{
                        .struct_name = curr_sdef.name,
                        .svar_base = svar.base_slot,
                        .total_off = total_offset,
                        .is_param_ref = svar.is_param_ref,
                        .is_state = svar.is_state,
                    };
                    var refs = RefArgs{};
                    if (m.uses_slf) try self.emitRecvPush(&recv, &refs);
                    try self.expect(.l_paren);
                    try self.parseCall(m.func_name, refs.count, &refs);
                    if (self.expr_depth == 1 and m.uses_slf and self.methodReturnsSlf(m, recv.struct_name)) {
                        self.last_chain_recv = recv;
                    }
                    try self.maybeParseSlfChain(recv, m);
                    return;
                }
            }

            if (self.findStructDef(name)) |sdef| {
                if (self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag != .ident) return error.SyntaxError;
                    const mname = self.cur.text;
                    self.advance();
                    if (sdef.findMethod(mname)) |m| {
                        try self.expect(.l_paren);
                        var refs = RefArgs{};
                        try self.parseCall(m.func_name, 0, &refs);
                        return;
                    }
                }
            }

            if (self.findArray(name)) |arr| {
                if (self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag == .ident and std.mem.eql(u8, self.cur.text, "len")) {
                        self.advance();
                        _ = try self.emit(.push_num, @bitCast(@as(f64, @floatFromInt(arr.dims[0]))));
                        self.last_expr_type = .num;
                        return;
                    }
                }
                if (self.peek.tag == .l_bracket) {
                    self.advance();
                    try self.emitArrayIndexing(arr);
                    return;
                }
            }

            if (self.findModule(name)) |mod| {
                if (mod == .std and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "mat") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseMatMember();
                        self.last_expr_type = .num;
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "dbg") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseDbgMember();
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "fmt") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseFmtMember();
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "rng") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseRngMember();
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "str") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseStrMember();
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "hsh") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseHshMember();
                        return;
                    }
                    if (self.cur.tag == .ident and std.ascii.eqlIgnoreCase(self.cur.text, "nos") and self.peek.tag == .dot) {
                        self.advance();
                        self.advance();
                        try self.parseNosMember();
                        return;
                    }
                } else if (mod == .mat and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseMatMember();
                    self.last_expr_type = .num;
                    return;
                } else if (mod == .dbg and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseDbgMember();
                    return;
                } else if (mod == .fmt and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseFmtMember();
                    return;
                } else if (mod == .rng and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseRngMember();
                    return;
                } else if (mod == .str and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseStrMember();
                    return;
                } else if (mod == .hsh and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseHshMember();
                    return;
                } else if (mod == .nos and self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    try self.parseNosMember();
                    return;
                }
            }

            // Enum variant access (`Color.Red`): zero-cost compile-time fold.
            // Bare names stay unbound (Zero Pollution); no-dot falls through.
            if (self.findEnumDef(name)) |edef| {
                if (self.peek.tag == .dot) {
                    self.advance();
                    self.advance();
                    if (self.cur.tag != .ident) return error.SyntaxError;
                    const vname = self.cur.text;
                    self.advance();
                    const v = edef.findVariant(vname) orelse return error.UndefinedVariable;
                    if (v.str_val) |s| {
                        const arg = try self.addString(s);
                        _ = try self.emit(.push_str, arg);
                        self.last_expr_type = .str;
                    } else if (v.num_val == 0.0) {
                        self.last_expr_type = .num;
                        _ = try self.emit(.push_0, 0);
                    } else if (v.num_val == 1.0) {
                        self.last_expr_type = .num;
                        _ = try self.emit(.push_1, 0);
                    } else {
                        self.last_expr_type = .num;
                        _ = try self.emit(.push_num, @bitCast(v.num_val));
                    }
                    return;
                }
            }

            self.advance();

            if (self.match(.l_paren)) {
                var refs = RefArgs{};
                try self.parseCall(name, 0, &refs);
                return;
            }

            // Bare structs are only valid where parseStructRef looks for them.
            // `slf` is the exception: `ret slf;` returns its raw offset.
            if (self.findStructVar(name) != null and !std.mem.eql(u8, name, "slf")) return error.TypeMismatch;

            if (self.findLocal(name)) |slot| {
                if (self.local_values[slot]) |v| return self.emitConst(v);
                self.last_expr_type = self.local_types[slot];
                try self.emitLoad(.load_local, slot, self.local_types[slot]);
                return;
            }

            if (self.findState(name)) |slot| {
                self.last_expr_type = self.state_types[slot];
                try self.emitLoad(.load_state, slot, self.state_types[slot]);
                return;
            }

            if (self.findConst(name)) |v| return self.emitConst(v);
            return error.UndefinedVariable;
        }

        return error.SyntaxError;
    }

    /// `tag T => name;` calls a function, which may be declared later.
    fn isTagFuncRef(self: *Compiler) bool {
        const name = self.cur.text;
        return switch (self.peek.tag) {
            .l_paren, .dot, .l_bracket => false,
            .semicolon, .eof, .kw_tag, .kw_fun => self.findFunc(name) != null or
                (self.findState(name) == null and self.findConst(name) == null),
            else => self.findFunc(name) != null,
        };
    }

    fn parseMatMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "pi")) {
            _ = try self.emit(.push_num, @bitCast(@as(f64, std.math.pi)));
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "e")) {
            _ = try self.emit(.push_num, @bitCast(@as(f64, std.math.e)));
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "tau")) {
            _ = try self.emit(.push_num, @bitCast(@as(f64, std.math.tau)));
            return;
        }

        if (findBuiltin(member)) |b| {
            try self.expect(.l_paren);
            var arg_count: u8 = 0;
            while (self.cur.tag != .r_paren and self.cur.tag != .eof) {
                if (arg_count >= b.arity) return error.ArgumentCountMismatch;
                try self.parseExpression();
                arg_count += 1;
                if (!self.match(.comma)) break;
            }
            try self.expect(.r_paren);
            if (arg_count != b.arity) return error.ArgumentCountMismatch;

            const packed_arg: i64 = @as(i64, @intFromEnum(b.id)) | (@as(i64, arg_count) << 8);
            _ = try self.emit(.call_builtin, packed_arg);
            return;
        }

        return error.SyntaxError;
    }

    fn emitBuiltinCall(self: *Compiler, id: Builtin, arg_count: u8) CompileError!void {
        const packed_arg: i64 = @as(i64, @intFromEnum(id)) | (@as(i64, arg_count) << 8);
        _ = try self.emit(.call_builtin, packed_arg);
    }

    fn parseDbgMember(self: *Compiler) CompileError!void {
        // NOTE: `out` lexes as kw_out, so match on text, not tag.
        if (self.cur.tag != .ident and self.cur.tag != .kw_out) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "out")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.dbg_out, 1);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "in")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.dbg_in, 0);
            self.last_expr_type = .str;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "asr")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            var arg_count: u8 = 1;
            if (self.match(.comma)) {
                try self.parseExpression();
                arg_count = 2;
            }
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.dbg_asr, arg_count);
            self.last_expr_type = .num;
            return;
        }
        return error.SyntaxError;
    }

    fn parseFmtMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        // Fmt.f(fmtstr, args...): total operands capped at 8 (stack-based).
        if (std.ascii.eqlIgnoreCase(member, "f")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            var arg_count: u8 = 0;
            while (self.cur.tag != .r_paren and self.cur.tag != .eof) {
                if (arg_count >= 8) return error.TooManyLocals;
                try self.parseExpression();
                arg_count += 1;
                if (!self.match(.comma)) break;
            }
            if (!self.match(.r_paren)) return error.SyntaxError;
            if (arg_count < 1) return error.SyntaxError;
            try self.emitBuiltinCall(.fmt, arg_count);
            self.last_expr_type = .str;
            return;
        }
        return error.SyntaxError;
    }

    fn parseRngMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "next")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.rng_next, 0);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "range")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.comma)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.rng_range, 2);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "seed")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.rng_seed, 1);
            self.last_expr_type = .num;
            return;
        }
        return error.SyntaxError;
    }

    fn parseStrMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "len")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.str_len, 1);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "sub")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.comma)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.comma)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.str_sub, 3);
            self.last_expr_type = .str;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "find")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.comma)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.str_find, 2);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "num")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.str_num, 1);
            self.last_expr_type = .num;
            return;
        }
        return error.SyntaxError;
    }

    fn parseHshMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "fnv")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.hsh_fnv, 1);
            self.last_expr_type = .num;
            return;
        }
        return error.SyntaxError;
    }

    fn parseNosMember(self: *Compiler) CompileError!void {
        if (self.cur.tag != .ident) return error.SyntaxError;
        const member = self.cur.text;
        self.advance();

        if (std.ascii.eqlIgnoreCase(member, "per")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.nos_per, 1);
            self.last_expr_type = .num;
            return;
        }
        if (std.ascii.eqlIgnoreCase(member, "per2")) {
            if (!self.match(.l_paren)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.comma)) return error.SyntaxError;
            try self.parseExpression();
            if (!self.match(.r_paren)) return error.SyntaxError;
            try self.emitBuiltinCall(.nos_per2, 2);
            self.last_expr_type = .num;
            return;
        }
        return error.SyntaxError;
    }

    /// Compiles one `{...}` body in place by pointing the lexer at it.
    fn parseInterpolation(self: *Compiler, expr_raw: []const u8, str_pos: usize) CompileError!void {
        // Names keep pointing into the source, so an unescaped copy must live
        // as long as the compiler.
        const src = if (std.mem.indexOf(u8, expr_raw, "\\\"") == null)
            expr_raw
        else
            std.mem.replaceOwned(u8, self.arena.allocator(), expr_raw, "\\\"", "\"") catch return error.OutOfMemory;

        const saved = self.cursor();
        const saved_copy = self.copy_depth;
        defer self.copy_depth = saved_copy;
        errdefer if (self.error_pos == null) {
            self.error_pos = str_pos;
        };
        self.lexer = Lexer.init(src);
        self.cur = self.lexer.nextToken();
        self.peek = self.lexer.nextToken();
        self.copy_depth = 0;
        try self.parseExpression();
        if (self.cur.tag != .eof) return error.SyntaxError;
        self.setCursor(saved);
    }

    fn compileInterpolatedString(self: *Compiler, raw: []const u8, str_pos: usize) CompileError!void {
        const content = if (raw.len >= 2 and raw[0] == '"' and raw[raw.len - 1] == '"')
            raw[1 .. raw.len - 1]
        else
            raw;

        var i: usize = 0;
        var seg_start: usize = 0;
        var parts: usize = 0;

        while (i < content.len) {
            if (content[i] == '{') {
                if (i + 1 < content.len and content[i + 1] == '{') {
                    i += 2;
                    continue;
                }

                if (i > seg_start) {
                    const s = content[seg_start..i];
                    const str_arg = try self.addStringUnescaped(s);
                    _ = try self.emit(.push_str, str_arg);
                    if (parts > 0) _ = try self.emit(.add, 0);
                    parts += 1;
                }

                i += 1;
                const expr_start = i;
                var depth: usize = 1;
                var in_expr_str = false;
                while (i < content.len and depth > 0) {
                    if (content[i] == '\\' and i + 1 < content.len and content[i + 1] == '"') {
                        i += 2;
                        continue;
                    }
                    if (content[i] == '"') {
                        in_expr_str = !in_expr_str;
                    } else if (!in_expr_str) {
                        if (content[i] == '{') depth += 1;
                        if (content[i] == '}') depth -= 1;
                    }
                    if (depth > 0) i += 1;
                }
                if (depth > 0) return error.SyntaxError;
                const expr_raw = content[expr_start..i];
                if (i < content.len) i += 1;
                seg_start = i;

                // The leading string makes `+` concatenate even when the
                // expressions are all numbers ("{a}{b}").
                if (parts == 0) {
                    _ = try self.emit(.push_str, try self.addString(""));
                    parts += 1;
                }
                try self.parseInterpolation(expr_raw, str_pos);

                if (parts > 0) _ = try self.emit(.add, 0);
                parts += 1;
                continue;
            }

            if (content[i] == '}' and i + 1 < content.len and content[i + 1] == '}') {
                i += 2;
                continue;
            }

            i += 1;
        }

        if (seg_start < content.len or parts == 0) {
            const s = content[seg_start..content.len];
            const str_arg = try self.addStringUnescaped(s);
            _ = try self.emit(.push_str, str_arg);
            if (parts > 0) _ = try self.emit(.add, 0);
        }
    }
};

pub fn compileSource(src: []const u8, allocator: std.mem.Allocator) CompileError!*Prog {
    return compileTyped(src, allocator, &.{});
}

/// `host_types[i]` is the StaticType code of the i-th host tag in order of
/// first appearance; tags past the end are numbers.
pub fn compileTyped(src: []const u8, allocator: std.mem.Allocator, host_types: []const u8) CompileError!*Prog {
    last_diagnostic = .{};
    // Hundreds of KB: too big for the host's stack.
    const c = allocator.create(Compiler) catch return error.OutOfMemory;
    defer allocator.destroy(c);
    c.init(src, allocator);
    c.host_types = host_types;
    defer c.arena.deinit();
    const prog = c.compile() catch |err| {
        const pos = @min(c.error_pos orelse c.cur.pos, src.len);
        last_diagnostic = .{ .err = err, .line = @intCast(1 + std.mem.countScalar(u8, src[0..pos], '\n')) };
        return err;
    };
    vm.fuse(prog);
    return prog;
}
