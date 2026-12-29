" Vim syntax file
" Language: O5Script

if exists('b:current_syntax')
  finish
endif
let s:cpo = &cpo
set cpo&vim

syn case match
syn iskeyword @,48-57,_
" Strings may go over any number of lines.
syn sync fromstart

" Where two of these fit at the same place, the later one counts. Keywords are
" matches and not `syn keyword`, since that would always win, and many of them
" can be names.

syn cluster o5sCode contains=o5sCall,o5sType,o5sBasicType,o5sLooseType,o5sConditional,o5sRepeat,o5sStatement,o5sFail,o5sDeclaration,o5sStorage,o5sBoolean,o5sNul,o5sSelf,o5sOperator,o5sSame,o5sMaybe,o5sArrowSign,o5sRange,o5sNumber,o5sMember,o5sMethodCall,o5sTypeMember,o5sVariant,o5sPart,o5sOwn,o5sOwnCall,o5sLabel,o5sAttribute,o5sFieldName,o5sBlock,o5sParens,o5sBrackets,o5sString,o5sRaw,o5sChar,o5sComment,o5sDocComment

syn match o5sCall "\<\%(\u\|\d\)\@!\k\+\ze\s*("
syn match o5sType "\<\u\k*"
syn match o5sBasicType "\<\%([iu]\%(8\|16\|32\|64\)\|siz\|f32\|f64\|bool\|str\)\>"
" These stand for several types.
syn match o5sLooseType "\<\%(int\|flo\|num\)\>"

syn match o5sConditional "\<\%(if\|lf\|el\|jmp\)\>"
syn match o5sRepeat "\<lop\>"
syn match o5sStatement "\<\%(out\|skp\|ret\|panic\|fin\|mem\|asr\|asy\|wat\|try\|tst\)\>"
syn match o5sDeclaration "\<\%(let\|con\|sta\)\>"
syn match o5sDeclaration "\<fn\>" nextgroup=o5sFunction skipwhite
" `op V.+(o: V): V`; elsewhere `op` is a word like any other.
syn match o5sDeclaration "\<op\ze\s\+\%(by\>\)\@!\k\+\s*\." nextgroup=o5sFunction skipwhite
syn match o5sDeclaration "\<\%(stu\|itf\)\>" nextgroup=o5sStructName skipwhite
syn match o5sDeclaration "\<enm\>" nextgroup=o5sEnumName skipwhite
syn match o5sStorage "\<\%(pub\|ext\|asm\)\>"
syn match o5sBoolean "\<\%(tru\|fls\)\>"
syn match o5sNul "\<nul\>"
syn match o5sSelf "\<slf\>"
" `by` is a word like any other, except behind the end of a range.
syn match o5sStorage "\<by\>\%(\s*:\)\@!\%(\%(\k\|[])!}"'`]\)\sby\)\@7<=\%(\<\%(asm\|asr\|asy\|con\|fin\|fn\|if\|jmp\|let\|lf\|lop\|panic\|ret\|sta\|try\|wat\)\sby\)\@9<!"
" A field in `Name { out: 1 }` can have any word as its name.
syn match o5sFieldName "\%(^\s*\|[{,]\s*\)\@<=\<\%(asm\|asr\|asy\|con\|el\|enm\|ext\|fin\|fn\|if\|itf\|jmp\|let\|lf\|lop\|mem\|out\|panic\|pub\|ret\|skp\|sta\|stu\|try\|tst\|wat\)\ze\s*:"

syn match o5sOperator "[-+*/%&|^~=!<>?]"
syn match o5sSame "[=!]=="
syn match o5sMaybe "??\|\%(\k\|[])!}"'`]\)\@1<=?\ze\."
syn match o5sArrowSign "=>"
syn match o5sRange "\.\.=\="
" `!"why"` ends a function as `panic` ends the program.
syn match o5sFail "!\ze["`]"
syn match o5sNumber "\<\d[0-9_]*\%(\.\d[0-9_]*\)\=\%([eE][+-]\=\d[0-9_]*\)\=\%(\%([iu]\%(8\|16\|32\|64\)\|siz\|f32\|f64\)\>\)\="
syn match o5sNumber "\<0[xX][0-9A-Fa-f_]\+\%(\%([iu]\%(8\|16\|32\|64\)\|siz\)\>\)\="
syn match o5sNumber "\<0[bB][01_]\+\%(\%([iu]\%(8\|16\|32\|64\)\|siz\)\>\)\="
syn match o5sNumber "\<0[oO][0-7_]\+\%(\%([iu]\%(8\|16\|32\|64\)\|siz\)\>\)\="

" After a dot every word is a name, and behind a value `.0` is a part of it.
syn match o5sMember "\.\_s*\d\@!\k\+"
syn match o5sMethodCall "\.\_s*\d\@!\k\+\ze\s*("
syn match o5sVariant "\.\_s*\u\k*"
" `Lex.Token` is a type and `Tok.Semi` a variant. Only what stands around them tells:
" `x: A.B`, `[]A.B`, `A.B { }` and `A.B.C`.
syn match o5sTypeMember "\%(\%([]?!]\|: \)\u\k*\)\@60<=\.\u\k*\>(\@!"
syn match o5sTypeMember "\%(\%([.$]\|[=!]= \)\@3<!\<\u\k*\)\@60<=\.\u\k*\ze\%(\.\k\|\[\|\s\+{\)"
syn match o5sPart "\%(\%(\k\|[])!]\)?\=\)\@5<=\.\d\+"

" `$name` is a member of the value itself, but behind `out` and `skp` and in front of
" `: lop` the label of a loop.
syn match o5sOwn "\$\k\+"
syn match o5sOwnCall "\$\k\+\ze\s*(" contains=o5sOwnSign
syn match o5sOwnSign "\$" contained
syn match o5sLabel "\%(\<\%(out\|skp\)\s\+\)\@20<=\$\k\+"
syn match o5sLabel "\$\k\+\ze\s*:\s*lop\>"
syn match o5sAttribute "@\%(\%(shh\|wrp\|os\|cpu\|chip\|bare\)\>\|\%(str\|gz\|type\)\=\ze\s*(\)"

" The end of an outer bracket also ends one that somebody has yet to close.
syn region o5sBlock start="{" end="}" transparent fold contains=@o5sCode
syn region o5sParens start="(" end=")" end="}"me=s-1 transparent contains=@o5sCode
syn region o5sBrackets start="\[" end="\]" end="[})]"me=s-1 transparent contains=@o5sCode

" ---- Declarations ----

syn match o5sFunction "\k\+\%(\s*\.\s*\%(\k\+\|[-+*/%]\|==\|\[\]=\=\)\)\=" contained contains=o5sReceiver,o5sSign
syn match o5sReceiver "\k\+\s*\.\s*" contained contains=o5sBasicType,o5sLooseType nextgroup=o5sSign
syn match o5sSign "\%([-+*/%]\|==\|\[\]=\=\)" contained

syn match o5sStructName "\k\+" contained nextgroup=o5sFields,o5sStructTypes skipwhite skipempty
syn match o5sEnumName "\k\+" contained nextgroup=o5sVariants,o5sEnumTypes skipwhite skipempty
syn region o5sStructTypes start="\[" end="\]" contained contains=o5sType,o5sBasicType,o5sLooseType nextgroup=o5sFields skipwhite skipempty
syn region o5sEnumTypes start="\[" end="\]" contained contains=o5sType,o5sBasicType,o5sLooseType nextgroup=o5sVariants skipwhite skipempty

syn region o5sFields start="{" end="}" contained fold contains=o5sComment,o5sDocComment,o5sAttribute,o5sField,o5sMethod,o5sMethodFun,o5sMethodSign
syn region o5sField matchgroup=o5sFieldName start="\<\k\+\ze\s*:" matchgroup=NONE end="," end="}"me=s-1 contained contains=@o5sCode
" Ends behind its block, which is not the `{` of a result type like `{str: i64}`.
syn region o5sMethod matchgroup=o5sFunction start="\<\k\+\ze\s*[([]" matchgroup=o5sSign start="\%([-+*/%]\|==\|\[\]=\=\)\ze\s*(" matchgroup=NONE end="}\@1<=\%(\_s*\%({\|=>\)\)\@!" end="[,;]" end="}"me=s-1 contained contains=@o5sCode,o5sArrow
syn region o5sArrow matchgroup=o5sArrowSign start="=>" matchgroup=NONE end="[,;}]"me=s-1 contained contains=@o5sCode
syn match o5sMethodFun "\<\%(fn\|op\)\ze\s\+\k" contained
syn match o5sMethodFun "\<op\ze\s*\%([-+*/%]\|==\|\[\]\)" contained
" `op ==` without a body.
syn match o5sMethodSign "==\%(\s*(\)\@!" contained

syn region o5sVariants start="{" end="}" contained fold contains=o5sComment,o5sDocComment,o5sAttribute,o5sVariantName,o5sOperator,o5sNumber,o5sString,o5sRaw,o5sParens
syn match o5sVariantName "\<\d\@!\k\+" contained

" ---- Text ----

syn region o5sString start=+"+ end=+"+ contains=o5sInterpolation,o5sBadEscape,o5sEscape,@Spell
syn region o5sRaw start="`" end="`"
syn match o5sChar "'\%(\\\%(u{\x*}\|x\x\x\|.\)\|[^'\\]\)'" contains=o5sBadEscape,o5sEscape

syn region o5sInterpolation matchgroup=o5sSpecial start="{" end="}" contained contains=@o5sCode,o5sFormat,o5sChoice
syn match o5sFormat ":[^}]*" contained
" `c ? a : b` right inside of `"{ }"`, where any other `:` begins a format.
syn region o5sChoice matchgroup=o5sOperator start="?[?.]\@!" end=":" end="}"me=s-1 contained contains=@o5sCode,o5sChoice

syn match o5sBadEscape "\\." contained
syn match o5sEscape +\\\%([nrt0\\"'{]\|x\x\x\|u{\x\+}\)+ contained

syn match o5sComment "//.*" contains=o5sTodo,@Spell
syn match o5sDocComment "////\@!.*" contains=o5sTodo,@Spell
syn region o5sComment start="/\*" end="\*/" fold contains=o5sTodo,@Spell
syn keyword o5sTodo TODO FIXME XXX NOTE contained

hi def link o5sConditional Conditional
hi def link o5sRepeat Repeat
hi def link o5sStatement Statement
hi def link o5sFail Exception
" Most colour schemes show `Keyword` and `StorageClass` like `Statement` or `Type`.
hi def link o5sDeclaration Define
hi def link o5sMethodFun Define
hi def link o5sStorage Define
hi def link o5sCall Function
hi def link o5sMethodCall Function
hi def link o5sOwnCall Function
hi def link o5sFunction Function
hi def link o5sSign Function
hi def link o5sMethodSign Function
hi def link o5sReceiver Type
hi def link o5sType Type
hi def link o5sTypeMember Type
hi def link o5sStructName Type
hi def link o5sEnumName Type
hi def link o5sFieldName Identifier
hi def link o5sOperator Operator
hi def link o5sNumber Number
hi def link o5sString String
hi def link o5sRaw String
hi def link o5sChar Character
hi def link o5sEscape SpecialChar
hi def link o5sBadEscape Error
hi def link o5sSpecial Special
hi def link o5sFormat Special
hi def link o5sComment Comment
hi def link o5sDocComment SpecialComment
hi def link o5sTodo Todo

" What would look like something else in most colour schemes has a colour of its own, the same
" as in VS Code: one for a dark and one for a light background, and the group to look like
" where there are not enough colours. `:hi link o5sOwn Identifier` takes another one.
hi def link o5sBasicType o5sHueBasic
hi def link o5sLooseType o5sHueLoose
hi def link o5sOwn o5sHueOwn
hi def link o5sOwnSign o5sHueOwn
hi def link o5sSelf o5sHueSelf
hi def link o5sVariant o5sHueVariant
hi def link o5sVariantName o5sHueVariant
hi def link o5sAttribute o5sHueAt
hi def link o5sLabel o5sHueLabel
hi def link o5sBoolean o5sHueBoolean
hi def link o5sNul o5sHueNul
hi def link o5sSame o5sHueSign
hi def link o5sMaybe o5sHueSign
hi def link o5sArrowSign o5sHueSign
hi def link o5sRange o5sHueSign
let s:hues = {
      \ 'Basic': ['#3ddc6a', 41, '#558200', 64, '', 'Type'],
      \ 'Loose': ['#a8e000', 148, '#8c7a00', 100, '', 'Type'],
      \ 'Own': ['#ffa726', 214, '#c75000', 166, '', 'Identifier'],
      \ 'Self': ['#ffa726', 214, '#c75000', 166, 'italic', 'Special'],
      \ 'Variant': ['#00e0ff', 45, '#1e69d2', 26, '', 'Special'],
      \ 'At': ['#ff5cb0', 205, '#e0007a', 162, '', 'PreProc'],
      \ 'Label': ['#ffee33', 227, '#8f6f8f', 96, '', 'Label'],
      \ 'Boolean': ['#7f86ff', 105, '#6a4cff', 63, '', 'Boolean'],
      \ 'Nul': ['#b765ff', 135, '#8b1a6b', 89, '', 'Constant'],
      \ 'Sign': ['#ffb4c3', 217, '#b45a69', 131, '', 'Operator'],
      \ }
function! s:colours() abort
  for [l:name, l:hue] in items(s:hues)
    if &t_Co < 256 && !has('gui_running') && !(has('termguicolors') && &termguicolors)
      exe 'hi! link o5sHue' . l:name l:hue[5]
      continue
    endif
    let [l:gui, l:cterm] = &background ==# 'light' ? l:hue[2:3] : l:hue[0:1]
    let l:style = l:hue[4] ==# '' ? 'NONE' : l:hue[4]
    exe printf('hi! link o5sHue%s NONE', l:name)
    exe printf('hi o5sHue%s guifg=%s ctermfg=%d gui=%s cterm=%s', l:name, l:gui, l:cterm, l:style, l:style)
  endfor
endfunction
call s:colours()
augroup o5sColours
  au!
  au ColorScheme * call s:colours()
  au OptionSet background call s:colours()
augroup END

let b:current_syntax = 'o5s'
let &cpo = s:cpo
unlet s:cpo
