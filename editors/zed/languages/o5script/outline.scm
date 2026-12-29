; What stands above a declaration belongs to it.
[
  (attribute)
  (block_comment)
  (line_comment)
] @annotation

; ---- Functions ----

(function_declaration
  "pub"? @context
  "fn" @context
  receiver: (_)? @name
  "."? @name
  name: (_) @name
  body: (block
    .
    "{" @open
    "}" @close .)?) @item

(operator_declaration
  "pub"? @context
  "op" @context
  receiver: (_) @name
  "." @name
  name: (_) @name
  body: (block
    .
    "{" @open
    "}" @close .)?) @item

(external_function
  "pub"? @context
  "ext" @context
  "fn" @context
  name: (_) @name) @item

(assembly_function
  "pub"? @context
  "asm" @context
  "fn" @context
  name: (_) @name) @item

(test_declaration
  "tst" @context
  name: (_) @name
  body: (block
    .
    "{" @open
    "}" @close .)) @item

; ---- Types, with what is in them ----

(struct_declaration
  "pub"? @context
  "stu" @context
  name: (_) @name
  body: (struct_body
    .
    "{" @open
    "}" @close .)) @item

(field_declaration
  name: (_) @name) @item

(enum_declaration
  "pub"? @context
  "enm" @context
  name: (_) @name
  body: (enum_body
    .
    "{" @open
    "}" @close .)) @item

(enum_variant
  name: (_) @name) @item

(interface_declaration
  "pub"? @context
  "itf" @context
  name: (_) @name
  body: (interface_body
    .
    "{" @open
    "}" @close .)) @item

(method_declaration
  "fn" @context
  name: (_) @name
  body: (block
    .
    "{" @open
    "}" @close .)?) @item

(method_signature
  "fn" @context
  name: (_) @name) @item

(operator_method
  "op" @context
  name: (_) @name
  body: (block
    .
    "{" @open
    "}" @close .)?) @item

(operator_signature
  "op" @context
  name: (_) @name) @item

; ---- Constants and variables of the file, without imports ----

(source_file
  (constant_declaration
    "pub"? @context
    "con" @context
    name: [(identifier) (type_identifier)] @name
    value: (_) @_value) @item
  (#not-match? @_value "^@\\("))

(source_file
  (static_declaration
    "pub"? @context
    "asy"? @context
    "sta" @context
    name: (_) @name) @item)

(external_variable
  "pub"? @context
  "ext" @context
  name: (_) @name) @item
