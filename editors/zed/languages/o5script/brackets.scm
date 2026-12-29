("(" @open
  ")" @close)

("[" @open
  "]" @close)

("{" @open
  "}" @close)

((capture
  "|" @open
  "|" @close)
  (#set! rainbow.exclude))

((copy_expression
  "|" @open
  "|" @close)
  (#set! rainbow.exclude))

(("\"" @open
  "\"" @close)
  (#set! rainbow.exclude))

(("`" @open
  "`" @close)
  (#set! rainbow.exclude))

(("'" @open
  "'" @close)
  (#set! rainbow.exclude))
