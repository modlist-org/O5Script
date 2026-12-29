; ---- Functions ----

(function_declaration
  body: (block
    "{"
    (_)* @function.inside
    "}")) @function.around

(method_declaration
  body: (block
    "{"
    (_)* @function.inside
    "}")) @function.around

(operator_declaration
  body: (block
    "{"
    (_)* @function.inside
    "}")) @function.around

(operator_method
  body: (block
    "{"
    (_)* @function.inside
    "}")) @function.around

(test_declaration
  body: (block
    "{"
    (_)* @function.inside
    "}")) @function.around

; `fn f() => e;` and those without a body.
(function_declaration
  "=>"
  body: (_) @function.inside) @function.around

(method_declaration
  "=>"
  body: (_) @function.inside) @function.around

(operator_declaration
  "=>"
  body: (_) @function.inside) @function.around

(operator_method
  "=>"
  body: (_) @function.inside) @function.around

[
  (assembly_function)
  (external_function)
  (method_signature)
  (operator_signature)
] @function.around

; ---- Types ----

(struct_declaration
  body: (struct_body
    "{"
    [
      (_)
      ","
    ]* @class.inside
    "}")) @class.around

(enum_declaration
  body: (enum_body
    "{"
    [
      (_)
      ","
    ]* @class.inside
    "}")) @class.around

(interface_declaration
  body: (interface_body
    "{"
    [
      (_)
      ","
    ]* @class.inside
    "}")) @class.around

; ---- Comments ----

(line_comment)+ @comment.around

(block_comment) @comment.around
