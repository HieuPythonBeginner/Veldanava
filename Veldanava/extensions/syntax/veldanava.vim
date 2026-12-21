if exists("b:current_syntax")
    finish
endif

syntax keyword veldanavaKeyword Genesis Sanction Incorporate Primordial_Regalia Beginning_Eden
syntax keyword veldanavaKeywordControl verdict otherwise nextlaw endure traverse absolute_severance cycle_shift deliverance belong
syntax keyword veldanavaKeywordVariable establish immutable vessel_of_creation
syntax keyword veldanavaKeywordFunction invoke genus composaggregate
syntax keyword veldanavaType origin_integer32 origin_integer64 origin_unsigned32 origin_unsigned64 astral_float32 astral_float64 judgment inscription rune nihility
syntax keyword veldanavaOperatorWord conjunction alternity antithesis

syntax keyword veldanavaBuiltin revelation domain_span rune_fusion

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