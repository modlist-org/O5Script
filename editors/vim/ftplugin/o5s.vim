" Vim filetype plugin
" Language: O5Script

if exists('b:did_ftplugin')
  finish
endif
let b:did_ftplugin = 1

setlocal commentstring=//\ %s comments=s1:/*,mb:*,ex:*/,://
setlocal formatoptions-=t formatoptions+=croql
setlocal expandtab shiftwidth=4 softtabstop=4
setlocal suffixesadd=.o5s

" `:make` finds the mistakes. Below each one are its line and a marker, and what
" else has to do with it follows as a note. Columns count characters.
setlocal makeprg=o5s\ check\ %:S
let &l:errorformat = join([
      \ '%E%f:%l:%v: error: %m',
      \ '%E%f:%l:%v: runtime error: %m',
      \ '%W%f:%l:%v: warning: %m',
      \ '%I%f:%l:%v: note: %m',
      \ '%-C    %.%#',
      \ ], ',')

let b:undo_ftplugin = 'setlocal commentstring< comments< formatoptions< expandtab< shiftwidth< softtabstop< suffixesadd< makeprg< errorformat<'
