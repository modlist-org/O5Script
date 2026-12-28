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

syn cluster o5sCode contains=o5sCall,o5sType,o5sConditional,o5sRepeat,o5sStatement,o5sDeclaration,o5sStorage,o5sConstant,o5sSelf,o5sOperator,o5sNumber,o5sMember,o5sMethodCall,o5sTypeMember,o5sPart,o5sLabel,o5sImport,o5sFieldName,o5sBlock,o5sParens,o5sBrackets,o5sString,o5sRaw,o5sChar,o5sComment

syn match o5sCall "\<\l\k*\ze\s*("
syn match o5sType "\<\%(\u\k*\|int\|num\|str\|bool\|[iu]\%(8\|16\|32\|64\)\|f32\|f64\)\>"

syn match o5sConditional "\<\%(if\|lf\|el\|jmp\)\>"
syn match o5sRepeat "\<lop\>"
syn match o5sStatement "\<\%(out\|skp\|ret\|panic\|fin\|mem\|asr\|asy\|wat\|try\|tst\)\>"
syn match o5sDeclaration "\<\%(let\|con\|sta\)\>"
syn match o5sDeclaration "\<\%(fun\|fn\)\>" nextgroup=o5sFunction skipwhite
" `op V.+(o: V): V`; elsewhere `op` is a word like any other.
syn match o5sDeclaration "\<op\ze\s\+\%(by\>\)\@!\k\+\s*\." nextgroup=o5sFunction skipwhite
syn match o5sDeclaration "\<\%(stu\|itf\)\>" nextgroup=o5sStructName skipwhite
syn match o5sDeclaration "\<enm\>" nextgroup=o5sEnumName skipwhite
syn match o5sStorage "\<\%(pub\|ext\)\>"
syn match o5sConstant "\<\%(tru\|fls\|nul\)\>"
syn match o5sSelf "\<slf\>"
" `by` is a word like any other, except behind the end of a range.
syn match o5sRepeat "\%(\%(\k\|[])!}"'`]\)\s\)\@4<=\%(\<\%(asr\|asy\|con\|fin\|fn\|fun\|if\|jmp\|let\|lf\|lop\|panic\|ret\|sta\|try\|wat\)\s\)\@6<!by\>\%(\s*:\)\@!"
" A field in `Name { out: 1 }` can have any word as its name.
syn match o5sFieldName "\%(^\s*\|[{,]\s*\)\@<=\<\%(asr\|asy\|con\|el\|enm\|ext\|fin\|fn\|fun\|if\|itf\|jmp\|let\|lf\|lop\|mem\|out\|panic\|pub\|ret\|skp\|sta\|stu\|try\|tst\|wat\)\ze\s*:"

syn match o5sOperator "[-+*/%&|^~=!<>?]"
syn match o5sOperator "=>\|??\|\~/\|\.\.=\="
syn match o5sNumber "\<\d[0-9_]*\%(\.\d[0-9_]*\|\.[.A-Za-z0-9_]\@!\)\=\%([eE][+-]\=\d[0-9_]*\)\=\%(\%([iu]\%(8\|16\|32\|64\|size\)\|int\|f32\|f64\)\>\)\="
syn match o5sNumber "\.\d[0-9_]*\%([eE][+-]\=\d[0-9_]*\)\=\%(\%([iu]\%(8\|16\|32\|64\|size\)\|int\|f32\|f64\)\>\)\="
syn match o5sNumber "\<0[xX][0-9A-Fa-f_]\+\%(\%([iu]\%(8\|16\|32\|64\|size\)\|int\)\>\)\="
syn match o5sNumber "\<0[bB][01_]\+\%(\%([iu]\%(8\|16\|32\|64\|size\)\|int\)\>\)\="
syn match o5sNumber "\<0[oO][0-7_]\+\%(\%([iu]\%(8\|16\|32\|64\|size\)\|int\)\>\)\="

" After a dot every word is a name, and behind a value `.0` is a part of it.
syn match o5sMember "\.\_s*\d\@!\k\+"
syn match o5sMethodCall "\.\_s*\d\@!\k\+\ze\s*("
syn match o5sTypeMember "\.\_s*\u\k*"
syn match o5sPart "\%(\%(\k\|[])!]\)?\=\)\@5<=\.\d\+"

syn match o5sLabel "\$\k\+"
syn match o5sImport "@\%(str\|gz\|type\)\=\ze\s*("
syn match o5sConstant "@\%(os\|cpu\|chip\|bare\)\>"

" The end of an outer bracket also ends one that somebody has yet to close.
syn region o5sBlock start="{" end="}" transparent fold contains=@o5sCode
syn region o5sParens start="(" end=")" end="}"me=s-1 transparent contains=@o5sCode
syn region o5sBrackets start="\[" end="\]" end="[})]"me=s-1 transparent contains=@o5sCode

" ---- Declarations ----

syn match o5sFunction "\k\+\%(\s*\.\s*\%(\k\+\|[-+*/%]\|==\|\[\]=\=\)\)\=" contained contains=o5sReceiver
syn match o5sReceiver "\k\+\s*\.\s*" contained

syn match o5sStructName "\k\+" contained nextgroup=o5sFields,o5sStructTypes skipwhite skipempty
syn match o5sEnumName "\k\+" contained nextgroup=o5sVariants,o5sEnumTypes skipwhite skipempty
syn region o5sStructTypes start="\[" end="\]" contained contains=o5sType nextgroup=o5sFields skipwhite skipempty
syn region o5sEnumTypes start="\[" end="\]" contained contains=o5sType nextgroup=o5sVariants skipwhite skipempty

syn region o5sFields start="{" end="}" contained fold contains=o5sComment,o5sField,o5sMethod,o5sMethodFun,o5sMethodSign
syn region o5sField matchgroup=o5sFieldName start="\<\k\+\ze\s*:" end="," end="}"me=s-1 contained contains=@o5sCode
" Ends behind its block, which is not the `{` of a result type like `{str: int}`.
syn region o5sMethod matchgroup=o5sFunction start="\<\k\+\ze\s*[([]" start="\%([-+*/%]\|==\|\[\]=\=\)\ze\s*(" end="}\@1<=\%(\_s*\%({\|=>\)\)\@!" end="[,;]" end="}"me=s-1 contained contains=@o5sCode,o5sArrow
syn region o5sArrow matchgroup=o5sOperator start="=>" end="[,;}]"me=s-1 contained contains=@o5sCode
syn match o5sMethodFun "\<\%(fun\|fn\|op\)\ze\s\+\k" contained
syn match o5sMethodFun "\<op\ze\s*\%([-+*/%]\|==\|\[\]\)" contained
" `op ==` without a body.
syn match o5sMethodSign "==\%(\s*(\)\@!" contained

syn region o5sVariants start="{" end="}" contained fold contains=o5sComment,o5sVariant,o5sOperator,o5sNumber,o5sString,o5sRaw,o5sParens
syn match o5sVariant "\<\d\@!\k\+" contained

" ---- Text ----

syn region o5sString start=+"+ end=+"+ contains=o5sInterpolation,o5sBadEscape,o5sEscape,@Spell
syn region o5sRaw start="`" end="`"
syn match o5sChar "'\%(\\\%(u{\x*}\|x\x\x\|.\)\|[^'\\]\)'" contains=o5sBadEscape,o5sEscape

syn region o5sInterpolation matchgroup=o5sSpecial start="{" end="}" contained contains=@o5sCode,o5sFormat,o5sChoice,o5sOr
syn match o5sFormat ":[^}]*" contained
" `c ? a : b` right inside of `"{ }"`, where any other `:` begins a format.
syn region o5sChoice matchgroup=o5sOperator start="?" end=":" end="}"me=s-1 contained contains=@o5sCode,o5sChoice,o5sOr
syn match o5sOr "??" contained

syn match o5sBadEscape "\\." contained
syn match o5sEscape +\\\%([nrt0\\"'{}]\|x\x\x\|u{\x\+}\)+ contained
syn match o5sEscape "{{\|}}" contained

syn match o5sComment "//.*" contains=o5sTodo,@Spell
syn region o5sComment start="/\*" end="\*/" fold contains=o5sTodo,@Spell
syn keyword o5sTodo TODO FIXME XXX NOTE contained

hi def link o5sCall Function
hi def link o5sMethodCall Function
hi def link o5sFunction Function
hi def link o5sReceiver Type
hi def link o5sType Type
hi def link o5sTypeMember Type
hi def link o5sStructName Type
hi def link o5sEnumName Type
hi def link o5sVariant Constant
hi def link o5sFieldName Identifier
hi def link o5sConditional Conditional
hi def link o5sRepeat Repeat
hi def link o5sStatement Statement
hi def link o5sDeclaration Keyword
hi def link o5sMethodFun Keyword
hi def link o5sMethodSign Function
hi def link o5sStorage StorageClass
hi def link o5sConstant Boolean
hi def link o5sSelf Special
hi def link o5sOperator Operator
hi def link o5sOr Operator
hi def link o5sNumber Number
hi def link o5sLabel Label
hi def link o5sImport Include
hi def link o5sString String
hi def link o5sRaw String
hi def link o5sChar Character
hi def link o5sEscape SpecialChar
hi def link o5sBadEscape Error
hi def link o5sSpecial Special
hi def link o5sFormat Special
hi def link o5sComment Comment
hi def link o5sTodo Todo

let b:current_syntax = 'o5s'
let &cpo = s:cpo
unlet s:cpo
