/**
 * @file Linkerscript grammar for tree-sitter
 * @author Amaan Qureshi <amaanq12@gmail.com>
 * @license MIT
 */

/* eslint-disable arrow-parens */
/* eslint-disable camelcase */
/* eslint-disable-next-line spaced-comment */
/// <reference types="tree-sitter-cli/dsl" />
// @ts-check

const PREC = {
  PAREN_DECLARATOR: -10,
  ASSIGNMENT: -2,
  CONDITIONAL: -1,
  DEFAULT: 0,
  LOGICAL_OR: 1,
  LOGICAL_AND: 2,
  INCLUSIVE_OR: 3,
  EXCLUSIVE_OR: 4,
  BITWISE_AND: 5,
  EQUAL: 6,
  RELATIONAL: 7,
  OFFSETOF: 8,
  SHIFT: 9,
  ADD: 10,
  MULTIPLY: 11,
  CAST: 12,
  SIZEOF: 13,
  UNARY: 14,
  CALL: 15,
  FIELD: 16,
  SUBSCRIPT: 17,
};

module.exports = grammar({
  name: "linkerscript",

  extras: ($) => [$.comment, $.preproc_directive, $.preproc_alternative, /\s|\\\r?\n/],

  supertypes: ($) => [$.expression],

  word: ($) => $.symbol,

  externals: ($) => [
    $._assign_name,
    $._assign_dot,
    $._macro_name,
    $._macro_region_name,
    $.preproc_alternative,
    $._macro_attribute_name,
    $._macro_begin_name,
    $._macro_end_name,
    $._macro_value_name,
    $._macro_terminator,
    $._memory_region_name,
    $._colon_name,
    $._error_sentinel,
  ],

  // `name(` starts an input section, or an output section whose address is in parentheses. ~keep
  conflicts: ($) => [[$._name, $._fragment_input_section]],

  rules: {
    linkerscript: ($) => repeat($._command),

    _command: ($) =>
      choice(
        $._statement_anywhere,
        $.sections_command,
        $.memory_command,
        $.phdrs_command,
        $.version_command,
        $.output_format_command,
        $.output_arch_command,
        $.output_command,
        $.input_command,
        $.search_dir_command,
        $.startup_command,
        $.target_command,
        $.map_command,
        $.extern_command,
        $.region_alias_command,
        $.insert_command,
        $.nocrossrefs_command,
        $.feature_command,
        $.keyword_command,
        $.version_node,
        // Before a `{`, a macro with arguments heads an output section, not an anonymous version node. ~keep
        prec(-1, $.macro_call),
        $._fragment,
      ),

    // A file that another script pulls in with `INCLUDE` holds the statements of `SECTIONS` or of an output section
    // alone. A bare file name is not accepted there, so that a stray word stays an error. ~keep
    _fragment: ($) =>
      choice(
        $.output_section,
        $.overlay_command,
        $.keep_command,
        $.data_command,
        alias($._fragment_input_section, $.input_section),
        alias($._fragment_memory, $.memory_command),
      ),

    // A region of `MEMORY` in an included file. The scanner looks for the `ORIGIN =` that follows. ~keep
    _fragment_memory: ($) => seq(field("name", alias($._memory_region_name, $.symbol)), $._memory_definition),

    _fragment_input_section: ($) =>
      seq(
        optional($.section_flags),
        optional($.exclude_file),
        choice($.wildcard_pattern, $.filename, $.symbol, $.sort_pattern),
        "(",
        repeat1(seq($._section_pattern, optional(","))),
        ")",
      ),

    // The commands GNU ld accepts both at the top level and inside `SECTIONS`. ~keep
    _statement_anywhere: ($) =>
      choice($.entry_command, $.assignment, $.provide_command, $.assert_command, $.include_command, ";"),

    entry_command: ($) => seq("ENTRY", "(", field("name", $._name), ")"),

    include_command: ($) => seq("INCLUDE", field("path", choice($.filename, $.quoted_symbol))),

    output_format_command: ($) => seq("OUTPUT_FORMAT", "(", commaSep1(field("format", $._word)), ")"),

    output_arch_command: ($) => seq("OUTPUT_ARCH", "(", field("architecture", $._word), ")"),

    output_command: ($) => seq("OUTPUT", "(", field("path", $._word), ")"),

    search_dir_command: ($) => seq("SEARCH_DIR", "(", field("path", $._word), ")"),

    startup_command: ($) => seq("STARTUP", "(", field("path", $._word), ")"),

    target_command: ($) => seq("TARGET", "(", field("format", $._word), ")"),

    map_command: ($) => seq("MAP", "(", field("path", $._word), ")"),

    input_command: ($) => seq(choice("INPUT", "GROUP"), $.file_list),

    file_list: ($) => seq("(", repeat1(seq(choice($._word, $.as_needed), optional(","))), ")"),

    as_needed: ($) => seq("AS_NEEDED", $.file_list),

    extern_command: ($) => seq("EXTERN", "(", repeat1(seq($._name, optional(","))), ")"),

    region_alias_command: ($) =>
      seq("REGION_ALIAS", "(", field("alias", $._word), ",", field("region", choice($._word, $.call_expression)), ")"),

    insert_command: ($) => seq("INSERT", choice("AFTER", "BEFORE"), field("section", $._name)),

    nocrossrefs_command: ($) =>
      seq(choice("NOCROSSREFS", "NOCROSSREFS_TO"), "(", repeat1(seq($._name, optional(","))), ")"),

    feature_command: ($) => seq("LD_FEATURE", "(", $.quoted_symbol, ")"),

    keyword_command: (_) =>
      choice("FORCE_COMMON_ALLOCATION", "FORCE_GROUP_ALLOCATION", "INHIBIT_COMMON_ALLOCATION", "FLOAT", "NOFLOAT"),

    // Without inner braces this is a version script whose node is named `VERSION`. ~keep
    version_command: ($) =>
      seq("VERSION", "{", choice(repeat($.version_node), seq($._version_scope, repeat($._version_entry))), "}"),

    _version_scope: (_) => seq(choice("global", "local"), ":"),

    version_node: ($) =>
      seq(
        optional(field("name", $._name)),
        "{",
        repeat($._version_entry),
        "}",
        repeat(field("dependency", $._name)),
        ";",
      ),

    _version_entry: ($) =>
      choice(
        $._version_scope,
        // A symbol may be named like a keyword. ~keep
        seq(alias(choice("global", "local", "extern"), $.version_pattern), ";"),
        seq(choice($.version_pattern, $.quoted_symbol), optional(";")),
        $.version_extern,
      ),

    version_extern: ($) =>
      seq("extern", field("language", $.quoted_symbol), "{", repeat($._version_entry), "}", optional(";")),

    version_pattern: (_) => /([^{};:\s"/#]|::)+/,

    sections_command: ($) => seq("SECTIONS", "{", repeat($._sections_entry), "}"),

    _sections_entry: ($) =>
      choice(
        $._statement_anywhere,
        $.macro_call,
        $.macro_section,
        $.output_section,
        alias($._macro_output_section, $.output_section),
        $.overlay_command,
        $.section_tail,
      ),

    // A macro that expands to a whole output section, followed by where the section goes. ~keep
    _macro_output_section: ($) =>
      prec.right(1, seq(field("header", $.macro_call), choice($.region, $.phdr), repeat($.phdr), optional($.fillexp))),

    // `BEGIN_x(...)` opens an output section and `END_x` closes it. ~keep
    macro_section: ($) =>
      seq(alias($._macro_begin, $.macro_call), repeat($._output_section_statement), alias($._macro_end, $.macro_call)),

    _macro_begin: ($) =>
      seq(field("name", alias($._macro_begin_name, $.symbol)), optional(field("arguments", $.macro_arguments))),

    _macro_end: ($) =>
      prec.right(
        seq(field("name", alias($._macro_end_name, $.symbol)), optional(field("arguments", $.macro_arguments))),
      ),

    // The end of an output section that an included file opened. ~keep
    section_tail: ($) => prec.right(seq($.region, optional($.lma_region), repeat($.phdr), optional($.fillexp))),

    _attribute_macro: ($) =>
      prec.right(
        seq(field("name", alias($._macro_attribute_name, $.symbol)), optional(field("arguments", $.macro_arguments))),
      ),

    // A C macro that a preprocessed script uses as a statement, a section header or a region. ~keep
    macro_call: ($) =>
      prec.right(seq(field("name", alias($._macro_name, $.symbol)), optional(field("arguments", $.macro_arguments)))),

    _macro_region: ($) =>
      seq(field("name", alias($._macro_region_name, $.symbol)), field("arguments", $.macro_arguments)),

    macro_arguments: ($) =>
      seq(
        "(",
        repeat(choice($.macro_arguments, $.symbol, $.number, $.quoted_symbol, ",", /[-+*\/%&|^~!<>=?:\[\]]+/)),
        ")",
      ),

    output_section: ($) =>
      prec.right(
        seq(
          choice(
            seq(
              choice(field("name", choice($._name, alias($._colon_name, $.symbol))), "/DISCARD/"),
              optional(field("address", $.expression)),
              optional(choice($.section_type, seq("(", ")"))),
              ":",
            ),
            field("header", $.macro_call),
          ),
          repeat($._output_section_attribute),
          $._output_section_body,
          optional($.region),
          optional($.lma_region),
          optional(alias($._macro_region, $.macro_call)),
          repeat($.phdr),
          optional($.fillexp),
          optional(","),
        ),
      ),

    _output_section_attribute: ($) =>
      choice(
        alias($._at, $.load_memory_address),
        $.align,
        $.subalign,
        "ALIGN_WITH_INPUT",
        "ONLY_IF_RO",
        "ONLY_IF_RW",
        "SPECIAL",
        alias($._attribute_macro, $.macro_call),
      ),

    align: ($) => seq("ALIGN", "(", $.expression, ")"),

    subalign: ($) => seq("SUBALIGN", "(", $.expression, ")"),

    _output_section_body: ($) => seq("{", repeat($._output_section_statement), "}"),

    _output_section_statement: ($) =>
      choice(
        $.input_section,
        $.keep_command,
        $.assignment,
        $.provide_command,
        $.assert_command,
        $.include_command,
        $.data_command,
        $.string_command,
        $.constructors_command,
        $.macro_call,
        ";",
      ),

    data_command: ($) =>
      seq(choice("BYTE", "SHORT", "LONG", "QUAD", "SQUAD", "FILL"), "(", field("value", $.expression), ")"),

    string_command: ($) => seq("ASCIZ", $._word),

    constructors_command: (_) =>
      choice(
        "CONSTRUCTORS",
        "CREATE_OBJECT_SYMBOLS",
        "LINKER_VERSION",
        seq(choice("SORT", "SORT_BY_NAME"), "(", "CONSTRUCTORS", ")"),
      ),

    _at: ($) => seq("AT", "(", field("address", $.expression), ")"),

    region: ($) => seq(">", $._name),

    lma_region: ($) => seq("AT", ">", $._name),

    phdr: ($) => seq(":", $._name),

    fillexp: ($) => seq("=", $.expression),

    section_type: ($) =>
      seq(
        "(",
        choice(
          "NOLOAD",
          "DSECT",
          "COPY",
          "INFO",
          "OVERLAY",
          seq("TYPE", "=", $.expression),
          seq("READONLY", optional(seq("(", "TYPE", "=", $.expression, ")"))),
        ),
        ")",
      ),

    input_section: ($) =>
      prec.right(
        seq(
          optional($.section_flags),
          optional($.exclude_file),
          choice($.wildcard_pattern, $.filename, $.symbol, $.quoted_symbol, $.sort_pattern),
          optional(seq("(", repeat1(seq($._section_pattern, optional(","))), ")")),
        ),
      ),

    _section_pattern: ($) =>
      choice(
        field("section", choice($.filename, $.symbol, $.quoted_symbol, $.wildcard_pattern)),
        $.sort_pattern,
        $.exclude_file,
      ),

    sort_pattern: ($) =>
      seq(
        field(
          "function",
          choice("SORT", "SORT_BY_NAME", "SORT_BY_ALIGNMENT", "SORT_BY_INIT_PRIORITY", "SORT_NONE", "REVERSE"),
        ),
        "(",
        repeat1(seq($._section_pattern, optional(","))),
        ")",
      ),

    exclude_file: ($) => seq("EXCLUDE_FILE", "(", repeat1(seq($._section_pattern, optional(","))), ")"),

    section_flags: ($) =>
      seq("INPUT_SECTION_FLAGS", "(", optional("!"), $.symbol, repeat(seq("&", optional("!"), $.symbol)), ")"),

    wildcard_pattern: (_) => "*",

    overlay_command: ($) =>
      prec.right(
        seq(
          "OVERLAY",
          optional(field("start", $.expression)),
          ":",
          repeat(choice("NOCROSSREFS", alias($._at, $.load_memory_address), $.subalign)),
          "{",
          repeat(choice(alias($._overlay_section, $.output_section), $.include_command)),
          "}",
          optional($.region),
          optional($.lma_region),
          repeat($.phdr),
          optional($.fillexp),
          optional(","),
        ),
      ),

    _overlay_section: ($) =>
      seq(field("name", $._name), $._output_section_body, repeat($.phdr), optional($.fillexp), optional(",")),

    assignment: ($) =>
      seq(
        choice($._name, alias($._assign_name, $.symbol), alias($._assign_dot, "."), "."),
        choice("=", "+=", "-=", "*=", "/=", "<<=", ">>=", "&=", "|=", "^="),
        $.expression,
        // A macro that ends the line may supply the `;`. ~keep
        choice(";", ",", $._macro_terminator),
      ),

    assert_command: ($) => seq("ASSERT", "(", commaSep1($.expression), ")"),

    keep_command: ($) => seq("KEEP", "(", optional($.input_section), ")"),

    provide_command: ($) =>
      seq(
        choice("PROVIDE", "PROVIDE_HIDDEN", "HIDDEN"),
        "(",
        choice($.symbol, $.quoted_symbol),
        "=",
        $.expression,
        ")",
        choice(";", ","),
      ),

    memory_command: ($) => seq("MEMORY", "{", repeat(choice($._memory, $.include_command, $.macro_call)), "}"),

    _memory: ($) => seq(field("name", $._name), $._memory_definition),

    _memory_definition: ($) =>
      seq(
        optional(choice(seq("(", optional($.attributes), ")"), $.attributes)),
        ":",
        choice("ORIGIN", "org", "o"),
        "=",
        field("origin", $.expression),
        optional(","),
        choice("LENGTH", "len", "l"),
        "=",
        field("length", $.expression),
        optional(","),
      ),

    attributes: (_) => /[rwxailRWXAIL!]+/,

    phdrs_command: ($) => seq("PHDRS", "{", repeat(choice($._phdr, $.include_command)), "}"),

    _phdr: ($) =>
      seq(
        field("name", $._name),
        field("type", choice($.symbol, $.number)),
        repeat(
          choice(
            "FILEHDR",
            "PHDRS",
            alias($._at, $.load_memory_address),
            $.phdr_flags,
            alias($._attribute_macro, $.macro_call),
          ),
        ),
        ";",
      ),

    phdr_flags: ($) => seq("FLAGS", "(", $.expression, ")"),

    expression: ($) =>
      choice(
        $.conditional_expression,
        $.unary_expression,
        $.binary_expression,
        $.parenthesized_expression,
        $.call_expression,
        $.symbol,
        alias($._macro_value_name, $.symbol),
        $.quoted_symbol,
        $.number,
        ".",
      ),

    conditional_expression: ($) =>
      prec.right(
        PREC.CONDITIONAL,
        seq(
          field("condition", $.expression),
          "?",
          optional(field("consequence", $.expression)),
          ":",
          field("alternative", $.expression),
        ),
      ),

    unary_expression: ($) =>
      prec.left(PREC.UNARY, seq(field("operator", choice("!", "~", "-", "+")), field("argument", $.expression))),

    binary_expression: ($) => {
      const table = [
        ["+", PREC.ADD],
        ["-", PREC.ADD],
        ["*", PREC.MULTIPLY],
        ["/", PREC.MULTIPLY],
        ["%", PREC.MULTIPLY],
        ["||", PREC.LOGICAL_OR],
        ["&&", PREC.LOGICAL_AND],
        ["|", PREC.INCLUSIVE_OR],
        ["^", PREC.EXCLUSIVE_OR],
        ["&", PREC.BITWISE_AND],
        ["==", PREC.EQUAL],
        ["!=", PREC.EQUAL],
        [">", PREC.RELATIONAL],
        [">=", PREC.RELATIONAL],
        ["<=", PREC.RELATIONAL],
        ["<", PREC.RELATIONAL],
        ["<<", PREC.SHIFT],
        [">>", PREC.SHIFT],
      ];

      return choice(
        ...table.map(([operator, precedence]) => {
          return prec.left(
            precedence,
            seq(
              field("left", $.expression),
              // @ts-ignore
              field("operator", operator),
              field("right", $.expression),
            ),
          );
        }),
      );
    },

    parenthesized_expression: ($) => seq("(", $.expression, ")"),

    // `ALIGN` is also an output section attribute and `ASSERT` a command, so both are named here. ~keep
    call_expression: ($) =>
      prec(
        PREC.CALL,
        seq(
          field("function", choice($.symbol, alias(choice("ALIGN", "ASSERT"), $.symbol))),
          field("arguments", $.argument_list),
        ),
      ),

    argument_list: ($) => seq("(", commaSep($.expression), ")"),

    number: (_) =>
      token(choice(/0[xX][a-fA-F0-9]+[kKmM]?/, /\$[a-fA-F0-9]+/, /[0-9][a-fA-F0-9]*[hHxXoObBdD]/, /[0-9]+[kKmM]?/)),

    symbol: (_) => /[a-zA-Z_.$][a-zA-Z0-9_.$]*/,

    // A name may hold hyphens (`.note.gnu.build-id`); inside an expression `-` is subtraction. ~keep
    _hyphenated_name: (_) => /[a-zA-Z_.$][a-zA-Z0-9_.$]*(-[a-zA-Z0-9_.$]+)+/,

    _name: ($) => choice($.symbol, alias($._hyphenated_name, $.symbol), $.quoted_symbol),

    _word: ($) => choice($.symbol, $.filename, $.quoted_symbol),

    quoted_symbol: (_) => seq('"', /[^"]*/, '"'),

    filename: (_) => /[^(){};=,\s"/#<>][^(){};=,\s"<>]*|\/([^(){};=,\s"*][^(){};=,\s"]*)?/,

    // Scripts that are run through the C preprocessor first (`*.ld.S`, `*.lds`). ~keep
    preproc_directive: (_) =>
      token(
        prec(
          1,
          seq(
            /#[ \t]*(include|define|undef|if|ifdef|ifndef|else|elif|endif|error|warning|pragma)/,
            /(\\(.|\r?\n)|\/[^*\\\n]|[^\\\n/])*/,
          ),
        ),
      ),

    comment: (_) =>
      token(
        choice(
          seq("//", /(\\+(.|\r?\n)|[^\\\n])*/),
          // ld treats the rest of a line that starts with "#" as a comment. ~keep
          seq("#", /[^\n]*/),
          // A block comment ends at the first "*/". ~keep
          seq("/*", /([^*]|\*+[^*/])*\*+\//),
        ),
      ),
  },
});

/**
 * Creates a rule to optionally match one or more of the rules separated by a comma
 *
 * @param {Rule} rule
 *
 * @return {ChoiceRule}
 *
 */
function commaSep(rule) {
  return optional(commaSep1(rule));
}

/**
 * Creates a rule to match one or more of the rules separated by a comma
 *
 * @param {Rule} rule
 *
 * @return {SeqRule}
 *
 */
function commaSep1(rule) {
  return seq(rule, repeat(seq(",", rule)));
}
