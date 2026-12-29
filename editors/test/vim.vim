" The colours of Vim against the tokens of the real lexer, and its indentation
" against that of the files: vim -S vim.vim -- <what tokens.o5s wrote> <report>
filetype plugin indent on
syntax on
set encoding=utf-8 noswapfile

let s:plain = ['', 'Block', 'Parens', 'Brackets', 'Fields', 'Field', 'Method', 'Arrow', 'Variants', 'StructTypes', 'EnumTypes', 'Interpolation', 'Choice']
let s:dotted = ['Member', 'MethodCall', 'TypeMember', 'Variant', 'Part']
" Each kind of word has a group that no other kind has.
let s:wants = {
      \ 'control': ['Conditional', 'Repeat', 'Statement', 'Fail'],
      \ 'declaration': ['Declaration', 'Storage', 'MethodFun'],
      \ 'at': ['Attribute'],
      \ 'own': ['Own'],
      \ 'own_call': ['OwnSign', 'OwnCall'],
      \ 'label': ['Label'],
      \ 'slf': ['Self'],
      \ 'bool': ['Boolean'],
      \ 'nul': ['Nul'],
      \ 'basic': ['BasicType'],
      \ 'loose': ['LooseType'],
      \ 'type': ['Type', 'Receiver', 'StructName', 'EnumName'],
      \ 'variant': ['Variant', 'VariantName'],
      \ 'type_variant': ['Variant', 'TypeMember'],
      \ 'function': ['Function'],
      \ 'operator': ['Sign', 'MethodSign'],
      \ 'call': ['Call', 'MethodCall'],
      \ 'field': ['Member', 'Part', 'FieldName'],
      \ 'name': s:plain + ['FieldName', 'Type', 'BasicType', 'LooseType'],
      \ 'plain': s:plain,
      \ 'number': ['Number', 'Part'],
      \ 'char': ['Char'],
      \ 'str': ['String', 'Special'],
      \ 'raw': ['Raw'],
      \ 'format': ['Format'],
      \ 'same': ['Same'],
      \ 'maybe': ['Maybe'] + s:dotted,
      \ 'arrow': ['ArrowSign'],
      \ 'range': ['Range'],
      \ 'sign': s:plain + s:dotted + ['Operator', 'Receiver', 'FieldName'],
      \ 'comment': ['Comment', 'DocComment', 'Todo'],
      \ }
let s:report = []
let s:bad = 0
let s:tokens = 0
let s:lines = 0
function! s:wrong(line, col, what) abort
  let s:bad += 1
  if s:bad <= 40
    call add(s:report, printf('%s:%d:%d: %s', expand('%'), a:line, a:col, a:what))
  endif
endfunction

" The first and the last byte of a token say enough.
function! s:check(from, to, kind) abort
  let s:tokens += 1
  for l:at in [a:from, a:to - 1]
    let l:line = byte2line(l:at + 1)
    let l:col = l:at + 2 - line2byte(l:line)
    let l:name = strpart(synIDattr(synID(l:line, l:col, 1), 'name'), 3)
    if index(s:wants[a:kind], l:name) < 0
      call s:wrong(l:line, l:col, printf('%s is "%s": %s', a:kind, l:name, strpart(s:text, a:from, min([a:to - a:from, 60]))))
      return
    endif
  endfor
endfunction
" What is between two tokens is a comment.
function! s:between(from, to) abort
  let l:text = strpart(s:text, a:from, a:to - a:from)
  let l:at = match(l:text, '[^ \t\r\n]')
  if l:at >= 0
    call s:check(a:from + l:at, a:from + strlen(substitute(l:text, '[ \t\r\n]*$', '', '')), 'comment')
  endif
endfunction

function! s:indent() abort
  let l:was = getline(1, '$')
  let l:flat = []
  for l:i in range(len(l:was))
    " The inside of a text stays as it is.
    let l:in = l:i > 0 && !empty(filter(synstack(l:i, strlen(l:was[l:i - 1]) + 1), 'synIDattr(v:val, "name") =~# "^o5s\\%(String\\|Raw\\|Comment\\|DocComment\\)$"'))
    call add(l:flat, l:in ? l:was[l:i] : trim(l:was[l:i], ' ', 1))
  endfor
  call setline(1, l:flat)
  silent normal! gg=G
  let s:lines += len(l:was)
  for l:i in range(len(l:was))
    if getline(l:i + 1) !=# l:was[l:i]
      call s:wrong(l:i + 1, 1, 'indented to ' . indent(l:i + 1) . ': ' . trim(l:was[l:i]))
    endif
  endfor
endfunction

function! s:file(path, rows) abort
  exe 'edit!' fnameescape(a:path)
  let s:text = join(getline(1, '$'), "\n") . "\n"
  let l:last = 0
  for l:row in a:rows
    let [l:from, l:to, l:kind] = split(l:row)
    call s:between(l:last, l:from)
    call s:check(+l:from, +l:to, l:kind)
    let l:last = +l:to
  endfor
  call s:between(l:last, strlen(s:text))
  call s:indent()
endfunction

let s:out = argv(1)
try
  let s:rows = readfile(argv(0))
  let s:starts = filter(range(len(s:rows)), 's:rows[v:val][0] ==# "#"') + [len(s:rows)]
  for s:i in range(len(s:starts) - 1)
    call s:file(s:rows[s:starts[s:i]][2:], s:rows[s:starts[s:i] + 1 : s:starts[s:i + 1] - 1])
  endfor
catch
  let s:bad += 1
  call add(s:report, v:exception . ' in ' . v:throwpoint)
endtry
call writefile(s:report + [printf('Vim: %d tokens and %d lines, %d wrong', s:tokens, s:lines, s:bad)], s:out)
if s:bad > 0
  cquit
endif
qa!
