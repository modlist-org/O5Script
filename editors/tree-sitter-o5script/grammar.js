// O5Script for Tree-sitter. It follows compiler/lex.o5s and compiler/parse.o5s, and is
// more forgiving in places where only a message would be lost, such as a missing comma.
/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

const PREC = {
  // `Name {` makes a struct, except where a block has to follow: `if x == Name { }`.
  // Only there both are possible, and this makes the block win.
  brace: -1,
  // `ret e` and `fn() => e` take all that follows.
  whole: 1,
  choice: 2,
  or: 3,
  and: 4,
  compare: 5,
  orelse: 6,
  bit_or: 7,
  bit_xor: 8,
  bit_and: 9,
  shift: 10,
  sum: 11,
  product: 12,
  unary: 13,
  postfix: 14,
};

const word = /[A-Za-z0-9_\u{80}-\u{10FFFF}]/u.source;
const digits = '[0-9][0-9_]*';
const integer_type = '([iu](8|16|32|64)|siz)';

// Words that can begin a value, and are still names in front of a colon.
const value_words = ['op', 'if', 'jmp', 'mem', 'fn', 'ret', 'panic', 'out', 'skp', 'try', 'wat', 'asy', 'tru', 'fls', 'nul', 'slf'];

const list1 = rule => seq(rule, repeat(seq(',', rule)), optional(','));
const list = rule => optional(list1(rule));
// `op` is a name wherever nothing is declared.
const as_name = ($, ...words) => choice($.identifier, $.type_identifier, ...words.map(w => alias(w, $.identifier)));

module.exports = grammar({
  name: 'o5script',

  word: $ => $.identifier,
  extras: $ => [/[ \t\r\n]/, $.line_comment, $.block_comment],

  externals: $ => [
    $.string_content,
    $.raw_string_content,
    // The bar in front of names, as in `if |x|` and `?? |why|`, which is never a copy.
    $._capture_open,
    // The second bar of a copy, `|a|`, which is never an "or".
    $._copy_close,
    // The `!` right in front of a text.
    $._failure_mark,
    // `!` as a type of its own, and in front of the type of a value.
    $.never_type,
    $._result_mark,
    // Never used, so the scanner knows that Tree-sitter looks for a way out of a mistake.
    $._mistake,
  ],

  supertypes: $ => [$.expression, $.statement, $.declaration, $.type, $.pattern],

  inline: $ => [$._name, $._word],

  conflicts: $ => [
    // `{ $a: lop { } }` is a block, `{ $a: 1 }` a map.
    [$.label, $.self_member],
    // `[a][b]` takes a part of a list, `[2][3]i64{ }` is an array.
    [$.list_expression, $.array_type],
    [$.list_expression, $.list_type],
  ],

  rules: {
    source_file: $ => seq(repeat(choice($.declaration, $.statement)), optional($.expression)),

    // ---- Declarations ----

    declaration: $ => choice(
      $.function_declaration,
      $.operator_declaration,
      $.external_function,
      $.external_source,
      $.external_variable,
      $.assembly_function,
      $.struct_declaration,
      $.enum_declaration,
      $.interface_declaration,
      $.test_declaration,
    ),

    attribute: _ => choice('@shh', '@wrp'),

    function_declaration: $ => seq(
      optional('pub'),
      'fn',
      optional(seq(field('receiver', $._word), '.')),
      field('name', $._word),
      $._signature,
      choice(field('body', $.block), seq('=>', field('body', $.expression), ';')),
    ),
    operator_declaration: $ => seq(
      optional('pub'),
      'op',
      field('receiver', $._word),
      '.',
      choice(
        seq(
          field('name', $._operator),
          $._signature,
          choice(field('body', $.block), seq('=>', field('body', $.expression), ';')),
        ),
        // Compares all fields.
        seq(field('name', $.operator_name), ';'),
      ),
    ),
    external_function: $ => seq(
      optional('pub'), 'ext', optional(field('library', $._text)), 'fn', field('name', $._name), $._signature, ';',
    ),
    external_source: $ => seq('ext', field('path', $._text), ';'),
    external_variable: $ => seq(optional('pub'), 'ext', field('name', $._name), $._typed, ';'),
    assembly_function: $ => seq(
      optional('pub'), 'asm', 'fn', field('name', $._name), $._signature, '=>', field('body', $._text), ';',
    ),
    test_declaration: $ => seq('tst', field('name', $._text), field('body', $.block)),

    _signature: $ => seq(
      optional(field('type_parameters', $.type_parameters)),
      field('parameters', $.parameters),
      optional(seq(':', field('return_type', $.type))),
    ),
    _typed: $ => seq(':', field('type', $.type)),
    type_parameters: $ => seq('[', list1($.type_identifier), ']'),
    parameters: $ => seq('(', list(seq(repeat($.attribute), $.parameter)), ')'),
    parameter: $ => seq(
      optional('con'),
      field('name', choice($._name, $.tuple_pattern)),
      optional($._typed),
      optional(seq('=', field('value', $.expression))),
    ),

    struct_declaration: $ => seq(
      optional('pub'),
      'stu',
      field('name', $.type_identifier),
      optional(field('type_parameters', $.type_parameters)),
      field('body', $.struct_body),
    ),
    struct_body: $ => seq(
      '{',
      repeat(choice(
        $.attribute,
        seq(choice($.field_declaration, $.method_declaration, $.operator_method), optional(',')),
      )),
      '}',
    ),
    field_declaration: $ => seq(
      field('name', as_name($, 'fn', 'op')),
      $._typed,
      optional(seq('=', field('value', $.expression))),
    ),
    method_declaration: $ => seq('fn', field('name', $._word), $._signature, $._method_body),
    operator_method: $ => seq(
      'op',
      choice(seq(field('name', $._operator), $._signature, $._method_body), field('name', $.operator_name)),
    ),
    _method_body: $ => choice(field('body', $.block), seq('=>', field('body', $.expression))),

    interface_declaration: $ => seq(
      optional('pub'),
      'itf',
      field('name', $.type_identifier),
      field('body', $.interface_body),
    ),
    interface_body: $ => seq(
      '{',
      repeat(choice(
        $.attribute,
        seq(
          choice($.method_declaration, $.operator_method, $.method_signature, $.operator_signature),
          optional(','),
        ),
      )),
      '}',
    ),
    method_signature: $ => seq('fn', field('name', $._word), $._signature),
    operator_signature: $ => seq('op', field('name', $._operator), $._signature),

    enum_declaration: $ => seq(
      optional('pub'),
      'enm',
      field('name', $.type_identifier),
      optional(field('type_parameters', $.type_parameters)),
      field('body', $.enum_body),
    ),
    enum_body: $ => seq('{', list(seq(repeat($.attribute), $.enum_variant)), '}'),
    enum_variant: $ => seq(
      field('name', $._word),
      optional(choice(field('fields', $.parameters), seq('=', field('value', $.expression)))),
    ),

    // What an operator is called: a sign, or a word such as `show`.
    _operator: $ => choice($.operator_name, $.identifier),
    operator_name: _ => token(prec(-1, choice('+', '-', '*', '/', '%', '==', /\[\s*\](\s*=)?/))),

    // ---- Statements ----

    block: $ => seq('{', repeat($.statement), optional($.expression), '}'),

    statement: $ => choice(
      $.empty_statement,
      $.attribute,
      $.let_declaration,
      $.constant_declaration,
      $.static_declaration,
      $.assert_statement,
      $.finally_statement,
      $.loop_statement,
      $.assignment_statement,
      $.expression_statement,
    ),
    empty_statement: _ => ';',

    let_declaration: $ => seq(
      'let',
      field('name', choice($._name, $.tuple_pattern)),
      optional($._typed),
      optional(seq('=', field('value', $.expression))),
      ';',
    ),
    constant_declaration: $ => seq(
      optional('pub'),
      'con',
      field('name', choice($._name, $.tuple_pattern)),
      optional($._typed),
      '=',
      field('value', $.expression),
      ';',
    ),
    static_declaration: $ => seq(
      optional('pub'),
      optional('asy'),
      'sta',
      field('name', $._name),
      optional($._typed),
      optional(seq('=', field('value', $.expression))),
      ';',
    ),
    assert_statement: $ => seq(
      'asr', field('condition', $.expression), optional(seq(',', field('reason', $.expression))), ';',
    ),
    finally_statement: $ => seq(
      'fin',
      choice(
        prec(1, field('body', $.block)),
        seq(field('body', choice($.expression, alias($._assignment, $.assignment_statement))), ';'),
      ),
    ),
    loop_statement: $ => seq(
      optional(seq(field('label', $.label), ':')),
      'lop',
      choice(
        prec(1, field('body', $.block)),
        seq(
          optional(field('capture', $.capture)),
          field('head', choice($.expression, $.range_expression)),
          field('body', $.block),
        ),
      ),
    ),
    assignment_statement: $ => seq($._assignment, ';'),
    _assignment: $ => seq(
      field('left', $.expression),
      field('operator', choice('=', '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '<<=', '>>=')),
      field('right', $.expression),
    ),
    // One with a block ends at its brace: `if c { } (x).f();` are two.
    expression_statement: $ => choice(seq($.expression, ';'), prec(1, $._with_block)),

    label: $ => seq('$', $._member_word),
    // The names between two bars, or a pattern.
    capture: $ => seq(alias($._capture_open, '|'), list1($._pattern), '|'),
    range_expression: $ => seq(
      field('start', $.expression),
      choice('..', '..='),
      field('end', $.expression),
      optional(seq('by', field('step', $.expression))),
    ),

    // ---- Expressions ----

    expression: $ => choice(
      $._with_block,
      $._name,
      alias('op', $.identifier),
      $.self,
      $.self_member,
      $._literal,
      $.failure_expression,
      $.variant_expression,
      $.member_expression,
      $.call_expression,
      $.index_expression,
      $.slice_expression,
      $.unwrap_expression,
      $.unary_expression,
      $.async_expression,
      $.await_expression,
      $.try_expression,
      $.copy_expression,
      $.binary_expression,
      $.orelse_expression,
      $.conditional_expression,
      $.parenthesized_expression,
      $.tuple_expression,
      $.list_expression,
      $.array_expression,
      $.map_expression,
      $.struct_expression,
      $.function_expression,
      $.return_expression,
      $.panic_expression,
      $.break_expression,
      $.continue_expression,
      $.import_expression,
      $.embed_expression,
      $.type_name_expression,
      $.target_constant,
      $.list_type,
      $.optional_type,
    ),
    _with_block: $ => choice($.block, $.if_expression, $.match_expression, $.mem_expression),

    self: _ => 'slf',
    // `$name`, short for a member of `slf`.
    self_member: $ => seq('$', field('name', alias($._member_word, $.identifier))),
    _member_word: _ => token.immediate(new RegExp(`${word}+`, 'u')),

    variant_expression: $ => seq('.', field('name', $._word)),
    member_expression: $ => prec(PREC.postfix, seq(
      field('object', $.expression),
      choice('.', '?.'),
      field('name', choice($._word, $.tuple_index)),
    )),
    tuple_index: _ => token(prec(-1, /[0-9]+/)),
    call_expression: $ => prec(PREC.postfix, seq(
      field('function', $.expression),
      field('arguments', $.arguments),
    )),
    arguments: $ => seq('(', list(choice($.expression, $.named_argument)), ')'),
    named_argument: $ => seq(field('name', as_name($, 'op')), ':', field('value', $.expression)),
    index_expression: $ => prec(PREC.postfix, seq(
      field('object', $.expression), '[', list1(field('index', $.expression)), ']',
    )),
    slice_expression: $ => prec(PREC.postfix, seq(
      field('object', $.expression),
      '[',
      optional(field('start', $.expression)),
      '..',
      optional(field('end', $.expression)),
      ']',
    )),
    unwrap_expression: $ => prec(PREC.postfix, seq(field('value', $.expression), '!')),

    // `!"why"`
    failure_expression: $ => seq(alias($._failure_mark, '!'), field('reason', $._text)),
    unary_expression: $ => prec(PREC.unary, seq(
      field('operator', choice('-', '!', '~')),
      field('operand', $.expression),
    )),
    async_expression: $ => prec(PREC.unary, seq('asy', field('value', $.expression))),
    await_expression: $ => prec(PREC.unary, seq('wat', field('value', $.expression))),
    try_expression: $ => prec(PREC.unary, seq('try', field('value', $.expression))),
    copy_expression: $ => seq('|', field('value', $.expression), alias($._copy_close, '|')),

    binary_expression: $ => choice(...[
      [PREC.or, '||'],
      [PREC.and, '&&'],
      [PREC.compare, choice('===', '!==', '==', '!=', '<', '<=', '>', '>=')],
      [PREC.bit_or, '|'],
      [PREC.bit_xor, '^'],
      [PREC.bit_and, '&'],
      [PREC.shift, choice('<<', '>>')],
      [PREC.sum, choice('+', '-')],
      [PREC.product, choice('*', '/', '%')],
    ].map(([level, sign]) => prec.left(/** @type {number} */ (level), seq(
      field('left', $.expression),
      field('operator', /** @type {RuleOrLiteral} */ (sign)),
      field('right', $.expression),
    )))),
    orelse_expression: $ => prec.right(PREC.orelse, seq(
      field('left', $.expression),
      '??',
      optional(field('capture', $.capture)),
      field('right', $.expression),
    )),
    conditional_expression: $ => prec.right(PREC.choice, seq(
      field('condition', $.expression),
      '?',
      field('consequence', $.expression),
      ':',
      field('alternative', $.expression),
    )),

    parenthesized_expression: $ => seq('(', $.expression, ')'),
    tuple_expression: $ => seq('(', $.expression, ',', list($.expression), ')'),
    list_expression: $ => seq('[', choice($.range_expression, list(choice($.expression, $.spread))), ']'),
    spread: $ => seq('..', $.expression),
    array_expression: $ => prec(PREC.brace, seq(
      field('type', choice($.array_type, $.list_type)), '{', list($.expression), '}',
    )),
    map_expression: $ => seq('{', list1($.map_entry), '}'),
    map_entry: $ => seq(field('key', $.expression), ':', field('value', $.expression)),
    struct_expression: $ => prec(PREC.brace, seq(
      field('type', choice($.type_identifier, $.member_expression, $.index_expression)),
      field('fields', $.field_values),
    )),
    field_values: $ => prec(PREC.brace, seq(
      '{', list(choice($.expression, $.spread, $.field_value)), '}',
    )),
    field_value: $ => seq(field('name', as_name($, ...value_words)), ':', field('value', $.expression)),

    if_expression: $ => seq(
      'if',
      $._condition,
      repeat($.else_if_clause),
      optional($.else_clause),
    ),
    _condition: $ => seq(
      optional(field('capture', $.capture)),
      field('condition', $.expression),
      field('body', $.block),
    ),
    else_if_clause: $ => seq('lf', $._condition),
    else_clause: $ => seq('el', optional(field('capture', $.capture)), field('body', $.block)),
    mem_expression: $ => seq('mem', field('body', $.block)),

    match_expression: $ => seq('jmp', field('value', $.expression), field('body', $.match_body)),
    match_body: $ => seq('{', repeat($.match_arm), optional(alias($._last_arm, $.match_arm)), '}'),
    match_arm: $ => seq(
      $._arm_head,
      choice(
        seq(field('value', $.expression), ','),
        // A block ends the arm: the `.` behind it begins the next pattern.
        prec(1, seq(field('value', choice($.block, $.map_expression)), optional(','))),
      ),
    ),
    _last_arm: $ => seq($._arm_head, field('value', $.expression)),
    _arm_head: $ => seq(field('pattern', $.pattern), optional(field('guard', $.guard)), '=>'),
    guard: $ => seq('if', $.expression),

    function_expression: $ => prec.right(PREC.whole, seq(
      'fn',
      field('parameters', $.parameters),
      optional(seq(':', field('return_type', $.type))),
      choice(field('body', $.block), seq('=>', field('body', $.expression))),
    )),
    return_expression: $ => prec.right(PREC.whole, seq('ret', optional(field('value', $.expression)))),
    panic_expression: $ => prec.right(PREC.whole, seq('panic', field('reason', $.expression))),
    break_expression: $ => seq('out', optional(field('label', $.label))),
    continue_expression: $ => seq('skp', optional(field('label', $.label))),

    import_expression: $ => seq('@', '(', field('path', $._text), ')'),
    embed_expression: $ => seq(choice('@str', '@gz'), '(', field('path', $._text), ')'),
    type_name_expression: $ => seq('@type', '(', $.expression, ')'),
    target_constant: _ => choice('@os', '@cpu', '@chip', '@bare'),

    // ---- Patterns ----

    pattern: $ => choice($._pattern, $.or_pattern),
    or_pattern: $ => prec.left(seq($.pattern, '|', $.pattern)),
    _pattern: $ => choice($._constant, $.variant_pattern, $.tuple_pattern, $.list_pattern, $.range_pattern),
    variant_pattern: $ => seq('.', field('name', $._word), optional(seq('(', list($.pattern), ')'))),
    // Also around a constant, as in `(1 + 2) * 3`.
    tuple_pattern: $ => seq('(', list1($.pattern), ')'),
    list_pattern: $ => seq('[', list(choice($.pattern, $.rest_pattern)), ']'),
    rest_pattern: $ => seq('..', optional(field('name', $._name))),
    range_pattern: $ => seq(field('start', $._constant), choice('..', '..='), field('end', $._constant)),
    // A name is a new one here if it begins with a small letter.
    _constant: $ => choice(
      $._name,
      $._literal,
      alias($._module_constant, $.member_expression),
      alias($._signed_constant, $.unary_expression),
      alias($._computed_constant, $.binary_expression),
    ),
    _module_constant: $ => seq(field('object', $._name), '.', field('name', $._word)),
    _signed_constant: $ => prec(PREC.unary, seq(field('operator', choice('-', '~')), field('operand', $._constant))),
    _computed_constant: $ => choice(...[
      [PREC.bit_xor, '^'],
      [PREC.bit_and, '&'],
      [PREC.shift, choice('<<', '>>')],
      [PREC.sum, choice('+', '-')],
      [PREC.product, choice('*', '/', '%')],
    ].map(([level, sign]) => prec.left(/** @type {number} */ (level), seq(
      field('left', $._constant),
      field('operator', /** @type {RuleOrLiteral} */ (sign)),
      field('right', $._constant),
    )))),

    // ---- Types ----

    type: $ => choice(
      $.type_identifier,
      alias($.identifier, $.primitive_type),
      $.self,
      $.scoped_type,
      $.generic_type,
      $.optional_type,
      $.result_type,
      $.never_type,
      $.list_type,
      $.array_type,
      $.map_type,
      $.function_type,
      $.tuple_type,
      $.parenthesized_type,
    ),
    scoped_type: $ => prec(PREC.postfix, seq(field('module', $._name), '.', field('name', $._name))),
    generic_type: $ => prec(PREC.postfix, seq(
      field('name', choice($.type_identifier, $.scoped_type)),
      field('type_arguments', $.type_arguments),
    )),
    type_arguments: $ => seq('[', list1($.type), ']'),
    optional_type: $ => seq('?', $.type),
    result_type: $ => seq(alias($._result_mark, '!'), choice($.type, $.no_value)),
    no_value: _ => seq('(', ')'),
    list_type: $ => seq('[', ']', field('element', $.type)),
    array_type: $ => seq('[', field('length', $.expression), ']', field('element', $.type)),
    map_type: $ => seq('{', field('key', $.type), ':', field('value', $.type), '}'),
    function_type: $ => prec.right(PREC.postfix, seq(
      'fn', '(', list($.type), ')', optional(seq(':', field('return_type', $.type))),
    )),
    tuple_type: $ => seq('(', $.type, ',', list($.type), ')'),
    parenthesized_type: $ => seq('(', $.type, ')'),

    // ---- Words and literals ----

    _name: $ => choice($.identifier, $.type_identifier),
    // Where every word is a name, as behind a dot. Tree-sitter only looks for the
    // keywords that can be there, so this needs none of them.
    _word: $ => choice($.identifier, $.type_identifier),
    identifier: _ => new RegExp(`[a-z_\\u{80}-\\u{10FFFF}]${word}*`, 'u'),
    type_identifier: _ => new RegExp(`[A-Z]${word}*`, 'u'),

    _literal: $ => choice(
      $.integer_literal, $.float_literal, $.character_literal, $._text, $.boolean, $.nul,
    ),
    integer_literal: _ => token(seq(
      choice(new RegExp(digits), /0[xX][0-9A-Fa-f_]+/, /0[oO][0-7_]+/, /0[bB][01_]+/),
      optional(new RegExp(integer_type)),
    )),
    float_literal: _ => token(choice(
      seq(
        new RegExp(digits),
        choice(
          seq(new RegExp(`\\.${digits}`), optional(new RegExp(`[eE][+-]?${digits}`))),
          new RegExp(`[eE][+-]?${digits}`),
        ),
        optional(/f(32|64)/),
      ),
      new RegExp(`${digits}f(32|64)`),
    )),
    boolean: _ => choice('tru', 'fls'),
    nul: _ => 'nul',

    character_literal: $ => seq(
      '\'',
      choice($.escape_sequence, $.invalid_escape, alias(token.immediate(prec(1, /[^'\\]/)), $.character)),
      token.immediate('\''),
    ),
    _text: $ => choice($.string, $.raw_string),
    string: $ => seq(
      '"',
      repeat(choice($.string_content, $.escape_sequence, $.invalid_escape, $.interpolation)),
      '"',
    ),
    raw_string: $ => seq('`', optional($.raw_string_content), '`'),
    escape_sequence: _ => token.immediate(prec(1, /\\([nrt0\\"'{]|x[0-9A-Fa-f]{2}|u\{[0-9A-Fa-f]+\})/)),
    invalid_escape: _ => token.immediate(/\\[^\n]/),
    interpolation: $ => seq('{', $.expression, optional(seq(':', optional($.format))), '}'),
    format: _ => token.immediate(prec(1, /[^}"]+/)),

    line_comment: _ => token(seq('//', /[^\n]*/)),
    block_comment: _ => token(seq('/*', /[^*]*\*+([^/*][^*]*\*+)*/, '/')),
  },
});
