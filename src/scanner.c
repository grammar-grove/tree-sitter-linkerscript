#include "tree_sitter/parser.h"

#include <stdbool.h>
#include <string.h>

// Both tokens depend on what follows a name, which the generated lexer cannot see. The scanner keeps no state. ~keep
enum TokenType {
    ASSIGN_NAME,
    ASSIGN_DOT,
    MACRO_NAME,
    MACRO_REGION_NAME,
    ERROR_SENTINEL,
};

// Longer than every reserved word; a longer name is never one of them. ~keep
#define NAME_CAPACITY 64

static const char *const RESERVED[] = {
    "ALIGN", "ALIGN_WITH_INPUT", "ASCIZ", "ASSERT", "AS_NEEDED", "AT", "BYTE", "CONSTRUCTORS",
    "CREATE_OBJECT_SYMBOLS", "ENTRY", "EXCLUDE_FILE", "EXTERN", "FILL", "FLOAT", "FORCE_COMMON_ALLOCATION",
    "FORCE_GROUP_ALLOCATION", "GROUP", "HIDDEN", "INCLUDE", "INHIBIT_COMMON_ALLOCATION", "INPUT",
    "INPUT_SECTION_FLAGS", "INSERT", "KEEP", "LD_FEATURE", "LINKER_VERSION", "LONG", "MAP", "MEMORY", "NOCROSSREFS",
    "NOCROSSREFS_TO", "NOFLOAT", "ONLY_IF_RO", "ONLY_IF_RW", "OUTPUT", "OUTPUT_ARCH", "OUTPUT_FORMAT", "OVERLAY",
    "PHDRS", "PROVIDE", "PROVIDE_HIDDEN", "QUAD", "REGION_ALIAS", "REVERSE", "SEARCH_DIR", "SECTIONS", "SHORT",
    "SORT", "SORT_BY_ALIGNMENT", "SORT_BY_INIT_PRIORITY", "SORT_BY_NAME", "SORT_NONE", "SPECIAL", "SQUAD",
    "STARTUP", "SUBALIGN", "TARGET", "VERSION",
};

static bool is_upper(int32_t c) { return c >= 'A' && c <= 'Z'; }

static bool is_digit(int32_t c) { return c >= '0' && c <= '9'; }

static bool is_name_start(int32_t c) { return (c >= 'a' && c <= 'z') || is_upper(c) || c == '_' || c == '.' || c == '$'; }

static bool is_name_char(int32_t c) { return is_name_start(c) || is_digit(c); }

static bool is_space(int32_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

static void advance(TSLexer *lexer) { lexer->advance(lexer, false); }

static bool is_reserved(const char *name) {
    for (size_t i = 0; i < sizeof(RESERVED) / sizeof(RESERVED[0]); i++) {
        if (strcmp(name, RESERVED[i]) == 0) {
            return true;
        }
    }
    return false;
}

// Whether the next characters are a compound assignment operator such as `+=` or `<<=`. ~keep
static bool at_compound_assignment(TSLexer *lexer) {
    int32_t first = lexer->lookahead;
    if (first == '<' || first == '>') {
        advance(lexer);
        if (lexer->lookahead != first) {
            return false;
        }
    } else if (first != '+' && first != '-' && first != '*' && first != '/' && first != '&' && first != '|' &&
               first != '^') {
        return false;
    }
    advance(lexer);
    return lexer->lookahead == '=';
}

static void skip_blanks(TSLexer *lexer) {
    while (lexer->lookahead == ' ' || lexer->lookahead == '\t' || lexer->lookahead == '\r') {
        advance(lexer);
    }
}

// Consumes a comment that starts here; `*slash` is set when a lone '/' was consumed instead. ~keep
static bool skip_comment(TSLexer *lexer, bool *slash) {
    if (lexer->lookahead == '#') {
        while (!lexer->eof(lexer) && lexer->lookahead != '\n') {
            advance(lexer);
        }
        return true;
    }
    if (lexer->lookahead != '/') {
        return false;
    }
    advance(lexer);
    if (lexer->lookahead == '/') {
        while (!lexer->eof(lexer) && lexer->lookahead != '\n') {
            advance(lexer);
        }
        return true;
    }
    if (lexer->lookahead != '*') {
        *slash = true;
        return false;
    }
    advance(lexer);
    int32_t previous = 0;
    while (!lexer->eof(lexer)) {
        int32_t c = lexer->lookahead;
        advance(lexer);
        if (previous == '*' && c == '/') {
            break;
        }
        previous = c;
    }
    return true;
}

static bool skip_parentheses(TSLexer *lexer) {
    unsigned depth = 0;
    while (!lexer->eof(lexer)) {
        int32_t c = lexer->lookahead;
        advance(lexer);
        if (c == '(') {
            depth++;
        } else if (c == ')') {
            if (--depth == 0) {
                return true;
            }
        }
    }
    return false;
}

// A C macro stands alone on its line, or before ';', '}' or, with arguments, the body of an output section. A name
// that the next line continues with '(', ':', '=' or an operator is not one. ~keep
static bool ends_macro(TSLexer *lexer, bool has_arguments) {
    bool slash = false;
    bool new_line = false;
    for (;;) {
        skip_blanks(lexer);
        if (lexer->lookahead == '\n') {
            new_line = true;
            advance(lexer);
        } else if (!skip_comment(lexer, &slash)) {
            break;
        }
    }
    if (lexer->eof(lexer)) {
        return true;
    }
    int32_t c = lexer->lookahead;
    if (slash) {
        return new_line && c != '=';
    }
    if (c == ';' || c == '}') {
        return true;
    }
    if (c == '{') {
        return has_arguments;
    }
    // `SECTION_PROLOGUE(...) ALIGN(4) {` puts attributes after the macro. ~keep
    if (has_arguments && !new_line && is_name_start(c)) {
        return true;
    }
    if (!new_line || c == '(' || c == ':' || c == '=' || c == '?') {
        return false;
    }
    if (c == '+' || c == '-' || c == '*' || c == '&' || c == '|' || c == '^' || c == '<' || c == '>') {
        advance(lexer);
        // `*(.text)` on the next line starts an input section. ~keep
        return c == '*' && lexer->lookahead == '(';
    }
    return true;
}

bool tree_sitter_linkerscript_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    (void)payload;
    if (valid_symbols[ERROR_SENTINEL]) {
        return false;
    }

    while (is_space(lexer->lookahead)) {
        lexer->advance(lexer, true);
    }
    if (!is_name_start(lexer->lookahead)) {
        return false;
    }

    char name[NAME_CAPACITY];
    size_t length = 0;
    bool has_upper = false;
    bool all_macro_chars = true;
    while (is_name_char(lexer->lookahead)) {
        int32_t c = lexer->lookahead;
        has_upper = has_upper || is_upper(c);
        all_macro_chars = all_macro_chars && (is_upper(c) || is_digit(c) || c == '_');
        if (length < NAME_CAPACITY - 1) {
            name[length] = (char)c;
        }
        length++;
        advance(lexer);
    }
    name[length < NAME_CAPACITY ? length : NAME_CAPACITY - 1] = '\0';
    lexer->mark_end(lexer);

    if (valid_symbols[ASSIGN_NAME] && at_compound_assignment(lexer)) {
        lexer->result_symbol = strcmp(name, ".") == 0 ? ASSIGN_DOT : ASSIGN_NAME;
        return true;
    }

    bool is_macro = all_macro_chars && has_upper && length > 1;
    if (!is_macro || (length < NAME_CAPACITY && is_reserved(name))) {
        return false;
    }

    skip_blanks(lexer);
    bool has_arguments = lexer->lookahead == '(';

    // `GROUP_DATA_LINK_IN(RAM, ROM)` and its relatives stand where `> REGION` does. ~keep
    if (valid_symbols[MACRO_REGION_NAME] && has_arguments && length < NAME_CAPACITY && strstr(name, "LINK_IN")) {
        lexer->result_symbol = MACRO_REGION_NAME;
        return true;
    }
    if (!valid_symbols[MACRO_NAME] || (has_arguments && !skip_parentheses(lexer))) {
        return false;
    }
    if (!ends_macro(lexer, has_arguments)) {
        return false;
    }
    lexer->result_symbol = MACRO_NAME;
    return true;
}

void *tree_sitter_linkerscript_external_scanner_create(void) { return NULL; }

void tree_sitter_linkerscript_external_scanner_destroy(void *payload) { (void)payload; }

unsigned tree_sitter_linkerscript_external_scanner_serialize(void *payload, char *buffer) {
    (void)payload;
    (void)buffer;
    return 0;
}

void tree_sitter_linkerscript_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    (void)payload;
    (void)buffer;
    (void)length;
}
