; Keywords

[
  "ENTRY"
  "SECTIONS"
  "AT"
  "OVERLAY"
  "NOCROSSREFS"
  "NOCROSSREFS_TO"
  "MEMORY"
  "PHDRS"
  "FILEHDR"
  "FLAGS"
  "OUTPUT_FORMAT"
  "OUTPUT_ARCH"
  "OUTPUT"
  "INPUT"
  "GROUP"
  "AS_NEEDED"
  "SEARCH_DIR"
  "STARTUP"
  "TARGET"
  "MAP"
  "EXTERN"
  "REGION_ALIAS"
  "INSERT"
  "AFTER"
  "BEFORE"
  "LD_FEATURE"
  "VERSION"
  "ALIGN_WITH_INPUT"
  "SUBALIGN"
  "ONLY_IF_RO"
  "ONLY_IF_RW"
  "SPECIAL"
  "ASCIZ"
  "global"
  "local"
  "extern"
] @keyword

(align "ALIGN" @keyword)

(keyword_command) @keyword

(constructors_command) @keyword

"INCLUDE" @keyword.import

[(preproc_directive) (preproc_alternative)] @preproc

(version_pattern) @string.special

(version_node name: (symbol) @label)

; Conditionals

(conditional_expression [ "?" ":" ] @conditional.ternary)

; Variables

(symbol) @variable

(filename) @string.special @text.underline

; Functions

(call_expression
  function: (symbol) @function.call)

((call_expression
  function: (symbol) @preproc)
  (#eq? @preproc "DEFINED"))

((call_expression
  function: (symbol) @function.builtin)
  (#any-of? @function.builtin
   "ABSOLUTE" "ALIAS" "ADDR" "ALIGN" "ALIGNOF" "BASE" "BLOCK" "CHIP" "DATA_SEGMENT_ALIGN"
   "DATA_SEGMENT_END" "DATA_SEGMENT_RELRO_END" "END" "LENGTH" "LOADADDR" "LOG2CEIL" "MAX" "MIN"
   "NEXT" "ORIGIN" "SEGMENT_START" "SIZEOF" "ASSERT" "CONSTANT"))

[
  "KEEP"
  "PROVIDE"
  "PROVIDE_HIDDEN"
  "HIDDEN"
  "EXCLUDE_FILE"
  "INPUT_SECTION_FLAGS"
] @function.builtin

(sort_pattern function: _ @function.builtin)

(data_command ["BYTE" "SHORT" "LONG" "QUAD" "SQUAD" "FILL"] @function.builtin)

(macro_call
  name: (symbol) @function.macro)

; Types

(section_type [ "NOLOAD" "DSECT" "COPY" "INFO" "OVERLAY" "READONLY" "TYPE" ] @type.builtin)

; Fields

[
  "ORIGIN" "org" "o"
  "LENGTH" "len" "l"
] @field.builtin

; Constants

((symbol) @constant
  (#lua-match? @constant "^[%u_][%u%d_]+$"))

; Labels

(entry_command name: (symbol) @label)

(output_section name: (symbol) @label)

(memory_command name: (symbol) @label)

(phdrs_command name: (symbol) @label)

(region ">" (symbol) @label)

(lma_region ">" (symbol) @label)

(phdr ":" (symbol) @label)

([(symbol) (filename)] @label
  (#lua-match? @label "^%."))

; Exceptions

"ASSERT" @exception

[
  "/DISCARD/"
  "."
] @variable.builtin

; Operators

[
  "+"
  "-"
  "*"
  "/"
  "%"
  "||"
  "&&"
  "|"
  "&"
  "^"
  "=="
  "!="
  ">"
  ">="
  "<="
  "<"
  "<<"
  ">>"
  "!"
  "~"
  "="
  "+="
  "-="
  "*="
  "/="
  "<<="
  ">>="
  "&="
  "|="
  "^="
] @operator

; Literals

(number) @number

(quoted_symbol) @string

(wildcard_pattern "*" @character.special)

(attributes) @character.special

; Punctuation

[ "{" "}" "(" ")" ] @punctuation.bracket

[
  ":"
  ";"
] @punctuation.delimiter

">" @punctuation.special

; Comments

(comment) @comment @spell
