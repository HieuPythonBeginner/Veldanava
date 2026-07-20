if exists("b:current_syntax")
    finish
endif

syntax keyword veldanavaKeyword genesis Sanction Incorporate Primordial_Regalia
syntax keyword veldanavaKeywordControl flow if else elif while for break continue return in
syntax keyword veldanavaKeywordVariable let const var
syntax keyword veldanavaKeywordFunction func class struct
syntax keyword veldanavaType i32 i64 u32 u64 f32 f64 bool string char void
syntax keyword veldanavaOperatorWord and or not

syntax keyword veldanavaBuiltin print range strcat

syntax match veldanavaComment "//.*$"
syntax match veldanavaDirective "#Pre_Descent\|#Beginning_Eden"

syntax region veldanavaString start=/"/ end=/"/ contains=veldanavaEscape
syntax region veldanavaString start=/'/ end=/'/ contains=veldanavaEscape
syntax match veldanavaEscape /\\./ contained

syntax region veldanavaFString start=/f["']/ end=/["']/ contains=veldanavaEscape

syntax match veldanavaNumber /\v[0-9]+/
syntax match veldanavaFloat /\v[0-9]+\.[0-9]+/

syntax match veldanavaOperator /\v[+\-*/%]/
syntax match veldanavaOperator /\v==|!=|<=|>=</syntax>
syntax match veldanavaOperatorAssignment /=/
syntax match veldanavaOperatorArrow /->/
syntax match veldanavaOperatorNot /~/

syntax match veldanavaPunctuation /;/
syntax match veldanavaPunctuation /,/
syntax match veldanavaPunctuation /:/
syntax match veldanavaPunctuation /[()\[\]{}]/

highlight link veldanavaComment Comment
highlight link veldanavaDirective PreProc
highlight link veldanavaKeyword Statement
highlight link veldanavaKeywordControl Conditional
highlight link veldanavaKeywordVariable StorageClass
highlight link veldanavaKeywordFunction Keyword
highlight link veldanavaType Type
highlight link veldanavaOperatorWord Operator
highlight link veldanavaBuiltin Function
highlight link veldanavaString String
highlight link veldanavaEscape SpecialChar
highlight link veldanavaNumber Number
highlight link veldanavaFloat Float
highlight link veldanavaOperator Operator
highlight link veldanavaOperatorAssignment Operator
highlight link veldanavaOperatorArrow Operator
highlight link veldanavaOperatorNot Special
highlight link veldanavaPunctuation Delimiter

let b:current_syntax = "veldanava"