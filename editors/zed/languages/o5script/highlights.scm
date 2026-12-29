; A later pattern wins over an earlier one for the same node, and what is inside of
; a node wins over the node. What a theme has no colour for falls back to what
; stands before the last dot: `keyword.control` to `keyword`.

; ---- Names ----

(identifier) @variable
(type_identifier) @type
; Alone where a value is wanted: `Tries * 2`, and `Tries => 1` in a `jmp`.
(expression/type_identifier) @constant
(pattern/type_identifier) @constant
; But `Io.out`, `Name { }`, `Name(1)` and `Name[i64]`.
(member_expression
  object: (type_identifier) @type)
(struct_expression
  type: (type_identifier) @type)
(call_expression
  function: (type_identifier) @type)
(index_expression
  object: (type_identifier) @type
  index: [(type_identifier) (list_type) (optional_type)] @type)
((index_expression
  object: (type_identifier) @type
  index: (identifier) @type.builtin)
  (#any-of? @type.builtin
    "i8" "i16" "i32" "i64" "u8" "u16" "u32" "u64" "siz" "f32" "f64" "bool" "str"))
; `MAX.str()` and `Mod.MAX`, but not `T`, `V2` or `HK.Loop`.
((member_expression
  object: (type_identifier) @constant
  name: (identifier))
  (#match? @constant "^[A-Z][A-Z0-9_]*[A-Z_][A-Z0-9_]*$"))
((member_expression
  name: (type_identifier) @constant)
  (#match? @constant "^[A-Z][A-Z0-9_]*[A-Z_][A-Z0-9_]*$"))

(self) @variable.special

(member_expression
  name: [(identifier) (tuple_index)] @property)
(self_member
  "$" @punctuation.special
  name: (identifier) @property)
(field_declaration
  name: (_) @property)
(field_value
  name: (_) @property)

(parameter
  name: (identifier) @variable.parameter)
(parameter
  name: (tuple_pattern (identifier) @variable.parameter))
(parameter
  name: (tuple_pattern (tuple_pattern (identifier) @variable.parameter)))
(named_argument
  name: (_) @variable.parameter)
; What a variant holds are its fields.
(enum_variant
  fields: (parameters
    (parameter
      name: (identifier) @property)))

(label) @label

; ---- Constants and variants ----

(constant_declaration
  name: (_) @constant)
; A module or a type with another name, as `Io` and `Tok` everywhere else.
(constant_declaration
  name: (type_identifier) @type
  value: [
    (import_expression)
    (member_expression name: (type_identifier))
    (index_expression)
    (list_type)
    (optional_type)
  ])

(enum_variant
  name: (_) @variant)
(variant_expression
  name: (_) @variant)
(variant_pattern
  name: (_) @variant)
; `Tok.Semi`, but not `Mod.MAX`, nor `Lex.Tok` where a type is meant.
((member_expression
  name: (type_identifier) @variant)
  (#not-match? @variant "^[A-Z][A-Z0-9_]*[A-Z_][A-Z0-9_]*$"))
; A pattern has `.Semi` for a variant, so this is a constant.
(pattern/member_expression
  name: (_) @constant)
(constant_declaration
  value: (member_expression
    name: (type_identifier) @type))
(member_expression
  object: (member_expression
    name: (type_identifier) @type)
  name: (type_identifier))
(struct_expression
  type: (member_expression
    name: (type_identifier) @type))
(index_expression
  object: (member_expression
    name: (type_identifier) @type))

(boolean) @boolean
(nul) @constant.builtin

; ---- Types ----

(scoped_type
  module: (_) @type
  name: (_) @type)
(primitive_type) @type.builtin
(never_type) @type.builtin
; `fn int.double()`, `fn list.dup()`
(function_declaration
  receiver: (identifier) @type.builtin)
(operator_declaration
  receiver: (identifier) @type.builtin)
; `u8(x)` and `u8.wrap(x)`
((call_expression
  function: (identifier) @type.builtin)
  (#any-of? @type.builtin
    "i8" "i16" "i32" "i64" "u8" "u16" "u32" "u64" "siz" "f32" "f64" "bool" "str" "int" "flo" "num"))
((member_expression
  object: (identifier) @type.builtin)
  (#any-of? @type.builtin
    "i8" "i16" "i32" "i64" "u8" "u16" "u32" "u64" "siz" "f32" "f64" "bool" "str" "int" "flo" "num"))

; ---- Functions ----

(function_declaration
  name: (_) @function)
(function_declaration
  receiver: (_)
  name: (_) @function.method)
(external_function
  name: (_) @function)
(assembly_function
  name: (_) @function)
(method_declaration
  name: (_) @function.method)
(method_signature
  name: (_) @function.method)
; Also the sign of `op +`: it is a name there.
(operator_declaration
  name: (_) @function.method)
(operator_method
  name: (_) @function.method)
(operator_signature
  name: (_) @function.method)

((call_expression
  function: (identifier) @function)
  (#not-any-of? @function
    "i8" "i16" "i32" "i64" "u8" "u16" "u32" "u64" "siz" "f32" "f64" "bool" "str" "int" "flo" "num"))
(call_expression
  function: (member_expression
    name: (identifier) @function.method))
(call_expression
  function: (self_member
    name: (identifier) @function.method))
; `let f = fn(x) => x;` and `f: fn(x: i32) => x`
(let_declaration
  name: (identifier) @function
  value: (function_expression))
(constant_declaration
  name: (identifier) @function
  value: (function_expression))

; ---- Keywords ----

[
  "asm"
  "con"
  "enm"
  "ext"
  "fn"
  "itf"
  "let"
  "op"
  "pub"
  "sta"
  "stu"
  "tst"
] @keyword.declaration

[
  "asr"
  "asy"
  "by"
  "el"
  "fin"
  "if"
  "jmp"
  "lf"
  "lop"
  "mem"
  "out"
  "panic"
  "ret"
  "skp"
  "try"
  "wat"
] @keyword.control

; `asy sta`
(static_declaration
  "asy" @keyword.declaration)

; ---- What begins with an at sign ----

(attribute) @attribute
(target_constant) @attribute
(import_expression
  "@" @attribute)
[
  "@gz"
  "@str"
  "@type"
] @attribute

; ---- Signs ----

[
  "!"
  "!="
  "!=="
  "%"
  "%="
  "&"
  "&&"
  "&="
  "*"
  "*="
  "+"
  "+="
  "-"
  "-="
  ".."
  "..="
  "/"
  "/="
  "<"
  "<<"
  "<<="
  "<="
  "="
  "=="
  "==="
  "=>"
  ">"
  ">="
  ">>"
  ">>="
  "?"
  "?."
  "??"
  "^"
  "^="
  "|"
  "|="
  "||"
  "~"
] @operator

[
  ","
  "."
  ":"
  ";"
] @punctuation.delimiter
(conditional_expression
  ":" @operator)

[
  "("
  ")"
  "["
  "]"
  "{"
  "}"
] @punctuation.bracket
; Around names, not the "or".
(capture
  "|" @punctuation.bracket)

; ---- Numbers and texts ----

[
  (integer_literal)
  (float_literal)
] @number

(string) @string
(raw_string) @string.raw
; A number, though it looks like a text.
(character_literal) @string.special
(escape_sequence) @string.escape
; `!"why"` fails, as `panic` does.
(failure_expression
  "!" @keyword.control)

(interpolation) @embedded
(interpolation
  "{" @punctuation.special
  "}" @punctuation.special)
(interpolation
  ":" @punctuation.special)
(format) @string.special

; ---- Comments ----

[
  (line_comment)
  (block_comment)
] @comment
((line_comment) @comment.doc
  (#match? @comment.doc "^///"))
