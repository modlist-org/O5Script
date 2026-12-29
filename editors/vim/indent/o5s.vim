" Vim indent file
" Language: O5Script

if exists('b:did_indent')
  finish
endif
let b:did_indent = 1

setlocal indentexpr=O5sIndent() indentkeys=0{,0},0),0],!^F,o,O
let b:undo_indent = 'setlocal indentexpr< indentkeys<'

if exists('*O5sIndent')
  finish
endif

" Whether a place is in a text or a comment, or only in a comment.
function! s:inside(line, col, what) abort
  return !empty(filter(synstack(a:line, a:col), 'synIDattr(v:val, "name") =~# a:what'))
endfunction
function! s:quoted(line, col) abort
  return s:inside(a:line, a:col, '^o5s\%(String\|Raw\|Char\|Comment\)$')
endfunction
" Whether a line goes on with a text or comment of the line above.
function! s:goes_on(line) abort
  return a:line > 1 && s:quoted(a:line - 1, strlen(getline(a:line - 1)) + 1)
endfunction

" The last character of code above a line. Something new begins behind an attribute as well.
function! s:last(line) abort
  let l:line = prevnonblank(a:line - 1)
  while l:line > 0
    let l:text = getline(l:line)
    if s:inside(l:line, strlen(l:text), '^o5s\%(Doc\)\=Comment$')
      let l:at = match(l:text, '/[/*]')
      while l:at >= 0 && !s:inside(l:line, l:at + 1, '^o5s\%(Doc\)\=Comment$')
        let l:at = match(l:text, '/[/*]', l:at + 1)
      endwhile
      let l:text = l:at > 0 ? l:text[:l:at - 1] : ''
    endif
    if l:text =~# '@\%(shh\|wrp\)\s*$'
      return ';'
    endif
    let l:last = matchstr(l:text, '\S\ze\s*$')
    if l:last !=# ''
      return l:last
    endif
    let l:line = prevnonblank(l:line - 1)
  endwhile
  return ';'
endfunction
" Whether a line begins something new, and does not go on with the one above.
function! s:starts(line) abort
  let l:text = trim(getline(a:line))
  if l:text =~# '^/[/*]'
    return 1
  endif
  let l:last = s:last(a:line)
  return l:last ==# '}' ? l:text !~# '^\%([+*/%&^<>=?:]\|!=\|-[%=]\||[|=]\)' : l:last =~# '[;,{]'
endfunction
" The brackets of a line that are code, the last one first.
function! s:brackets(line) abort
  let l:list = []
  let l:text = getline(a:line)
  let l:at = match(l:text, '[][(){}]')
  while l:at >= 0
    if !s:quoted(a:line, l:at + 1)
      call insert(l:list, l:text[l:at])
    endif
    let l:at = match(l:text, '[][(){}]', l:at + 1)
  endwhile
  return l:list
endfunction

" The same as `o5s fmt` does: one step more than the line with the bracket
" around it, and another one for what goes on inside of `{ }`.
function! O5sIndent() abort
  if s:goes_on(v:lnum)
    return -1
  endif
  let l:closes = getline(v:lnum) =~# '^\s*[])}]'
  let l:starts = l:closes || s:starts(v:lnum)
  let l:step = l:closes ? 0 : shiftwidth()
  let l:closed = 0
  let l:line = prevnonblank(v:lnum - 1)
  while l:line > 0
    for l:bracket in s:brackets(l:line)
      if l:bracket =~# '[])}]'
        let l:closed += 1
      elseif l:closed > 0
        let l:closed -= 1
      else
        while s:goes_on(l:line)
          let l:line -= 1
        endwhile
        return indent(l:line) + l:step + (l:starts || l:bracket !=# '{' ? 0 : shiftwidth())
      endif
    endfor
    " Something in the same bracket knows how far that is.
    if l:closed == 0 && l:starts && !s:goes_on(l:line) && getline(l:line) !~# '^\s*[])}]' && s:starts(l:line)
      return max([indent(l:line) + l:step - shiftwidth(), 0])
    endif
    let l:line = prevnonblank(l:line - 1)
  endwhile
  return l:starts ? 0 : shiftwidth()
endfunction
