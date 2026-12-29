; What goes on in the next line.
[
  (binary_expression)
  (call_expression)
  (conditional_expression)
  (member_expression)
  (or_pattern)
  (orelse_expression)
  (assert_statement)
  (assignment_statement)
  (constant_declaration)
  (function_declaration)
  (let_declaration)
  (match_arm)
  (method_declaration)
  (return_expression)
  (static_declaration)
] @indent

(_
  "{"
  "}" @end) @indent

(_
  "["
  "]" @end) @indent

(_
  "("
  ")" @end) @indent
