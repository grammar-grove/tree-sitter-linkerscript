#include "tree_sitter/alloc.h"
#include "tree_sitter/parser.h"

#include <stdbool.h>
#include <string.h>

// The names depend on what follows them, which the generated lexer cannot see. ~keep
enum TokenType {
    ASSIGN_NAME,
    ASSIGN_DOT,
    MACRO_NAME,
    MACRO_REGION_NAME,
    PREPROC_ALTERNATIVE,
    MACRO_ATTRIBUTE_NAME,
    MACRO_BEGIN_NAME,
    MACRO_END_NAME,
    MACRO_VALUE_NAME,
    MACRO_TERMINATOR,
    MEMORY_REGION_NAME,
    COLON_NAME,
    ERROR_SENTINEL,
};

// The only state: the last name was a macro that stands for a value and the `;` after it. ~keep
typedef struct {
    bool terminator_pending;
} Scanner;

// Bounds on lookahead, so that unclosed brackets cannot make parsing quadratic. ~keep
#define MACRO_ARGUMENTS_LIMIT 4096
#define MACRO_SECTION_LIMIT 16384
#define CONDITIONAL_LIMIT 16384

// Longer than every reserved word; a longer name is never one of them. ~keep
#define NAME_CAPACITY 64

static const char *const RESERVED[] = {
    "ALIGN", "ALIGN_WITH_INPUT", "ASCIZ", "ASSERT", "AS_NEEDED", "AT", "BYTE", "CONSTRUCTORS",
    "CREATE_OBJECT_SYMBOLS", "ENTRY", "EXCLUDE_FILE", "EXTERN", "FILEHDR", "FILL", "FLAGS", "FLOAT",
    "FORCE_COMMON_ALLOCATION",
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
    for (unsigned length = 0; !lexer->eof(lexer) && length < MACRO_ARGUMENTS_LIMIT; length++) {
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

// Skips blanks, newlines and comments. ~keep
static void skip_trivia(TSLexer *lexer, bool *new_line, bool *slash) {
    for (;;) {
        skip_blanks(lexer);
        if (lexer->lookahead == '\n') {
            *new_line = true;
            advance(lexer);
        } else if (!skip_comment(lexer, slash)) {
            return;
        }
    }
}

// Reads a name, keeping as much of it as fits, and returns its length. ~keep
static size_t read_name(TSLexer *lexer, char *name) {
    size_t length = 0;
    while (is_name_char(lexer->lookahead)) {
        if (length < NAME_CAPACITY - 1) {
            name[length] = (char)lexer->lookahead;
        }
        length++;
        advance(lexer);
    }
    name[length < NAME_CAPACITY ? length : NAME_CAPACITY - 1] = '\0';
    return length;
}

static bool is_origin(const char *name) {
    return strcmp(name, "ORIGIN") == 0 || strcmp(name, "org") == 0 || strcmp(name, "o") == 0;
}

// What follows the ':' after a name: `ORIGIN =` makes the name a memory region, and a program header that ends the
// statement makes `name(...)` a macro that stands for an output section. ~keep
typedef enum { AFTER_COLON_OTHER, AFTER_COLON_ORIGIN, AFTER_COLON_PHDR } AfterColon;

static AfterColon after_colon(TSLexer *lexer) {
    bool new_line = false;
    bool slash = false;
    char name[NAME_CAPACITY];
    advance(lexer);
    skip_trivia(lexer, &new_line, &slash);
    if (read_name(lexer, name) == 0 || is_reserved(name)) {
        return AFTER_COLON_OTHER;
    }
    new_line = false;
    skip_trivia(lexer, &new_line, &slash);
    if (is_origin(name)) {
        return lexer->lookahead == '=' ? AFTER_COLON_ORIGIN : AFTER_COLON_OTHER;
    }
    int32_t c = lexer->lookahead;
    bool ends = lexer->eof(lexer) || c == ';' || c == '}' || c == ':' || (new_line && c != '{' && c != '(' && c != '=');
    return ends ? AFTER_COLON_PHDR : AFTER_COLON_OTHER;
}

// A C macro stands alone on its line, or before ';', '}' or, with arguments, the body of an output section or
// its region. A name that the next line continues with '(', ':', '=' or an operator is not one. ~keep
static bool ends_macro(TSLexer *lexer, bool has_arguments, bool new_line, bool slash) {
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
    if (has_arguments && !new_line && c == '>') {
        advance(lexer);
        return lexer->lookahead != '=' && lexer->lookahead != '>';
    }
    if (has_arguments && !new_line && c == ':') {
        return after_colon(lexer) == AFTER_COLON_PHDR;
    }
    // A program header may sit on its own line, behind an `#ifdef`. ~keep
    if (has_arguments && new_line && c == ':') {
        return after_colon(lexer) == AFTER_COLON_PHDR;
    }
    if (!new_line || c == '(' || c == ':' || c == '=' || c == '?') {
        return false;
    }
    if (c == '+' || c == '-' || c == '*' || c == '&' || c == '|' || c == '^' || c == '<' || c == '>') {
        advance(lexer);
        // `*(.text)` on the next line starts an input section, `>region` ends an output section. ~keep
        return (c == '*' && lexer->lookahead == '(') || (c == '>' && lexer->lookahead != '=');
    }
    return true;
}

// Whether the macro ends its line and the next one starts an assignment. ~keep
static bool ends_statement(TSLexer *lexer) {
    bool new_line = false;
    bool slash = false;
    skip_trivia(lexer, &new_line, &slash);
    if (!new_line || slash || !is_name_start(lexer->lookahead)) {
        return false;
    }
    char name[NAME_CAPACITY];
    read_name(lexer, name);
    skip_blanks(lexer);
    if (lexer->lookahead == '=') {
        advance(lexer);
        return lexer->lookahead != '=';
    }
    return at_compound_assignment(lexer);
}

// Whether `END_<suffix>` closes the `BEGIN_<suffix>` just read. ~keep
static bool has_matching_end(TSLexer *lexer, const char *suffix) {
    char name[NAME_CAPACITY];
    for (unsigned read = 0; !lexer->eof(lexer) && read < MACRO_SECTION_LIMIT; read++) {
        if (!is_name_start(lexer->lookahead)) {
            advance(lexer);
            continue;
        }
        read += (unsigned)read_name(lexer, name);
        if (strncmp(name, "END_", 4) == 0 && strcmp(name + 4, suffix) == 0) {
            return true;
        }
    }
    return false;
}

// Reads the word of a directive line whose '#' is next. ~keep
static void read_directive(TSLexer *lexer, char *word) {
    advance(lexer);
    skip_blanks(lexer);
    read_name(lexer, word);
}

// Whether the next code after the directive line just read opens a brace. ~keep
static bool brace_follows(TSLexer *lexer) {
    bool new_line = false;
    bool slash = false;
    skip_trivia(lexer, &new_line, &slash);
    return !slash && lexer->lookahead == '{';
}

// `#else` or `#elif` of a conditional whose other branch opens or closes a brace, or repeats a section header
// before the one brace that follows `#endif`: reading that branch as well would break the script, so it is one token
// up to its `#endif`. ~keep
static bool scan_alternative(TSLexer *lexer) {
    char word[NAME_CAPACITY];
    read_directive(lexer, word);
    if (strcmp(word, "else") != 0 && strcmp(word, "elif") != 0) {
        return false;
    }

    unsigned depth = 0;
    // The depth of a nested conditional that is past its first branch, whose braces are not counted. ~keep
    unsigned ignored = 0;
    int balance = 0;
    bool unbalanced = false;
    bool line_start = false;
    // Whether the branch holds the ':' of a section header. ~keep
    bool header = false;
    for (unsigned read = 0; !lexer->eof(lexer) && read < CONDITIONAL_LIMIT; read++) {
        int32_t c = lexer->lookahead;
        if (c == '\n') {
            line_start = true;
            advance(lexer);
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            advance(lexer);
            continue;
        }
        if (c == '#' && line_start) {
            read_directive(lexer, word);
            if (strncmp(word, "if", 2) == 0) {
                depth++;
            } else if (strcmp(word, "endif") == 0) {
                if (depth == 0) {
                    lexer->mark_end(lexer);
                    return unbalanced || balance != 0 || (header && brace_follows(lexer));
                }
                if (ignored == depth) {
                    ignored = 0;
                }
                depth--;
            } else if (strcmp(word, "else") == 0 || strcmp(word, "elif") == 0) {
                if (depth == 0) {
                    unbalanced = unbalanced || balance != 0;
                    balance = 0;
                } else if (ignored == 0) {
                    ignored = depth;
                }
            }
            // The rest of the directive, with its continuation lines, holds no braces of the script. ~keep
            while (!lexer->eof(lexer) && lexer->lookahead != '\n') {
                bool continued = lexer->lookahead == '\\';
                advance(lexer);
                if (continued && lexer->lookahead == '\r') {
                    advance(lexer);
                }
                if (continued && lexer->lookahead == '\n') {
                    advance(lexer);
                }
            }
            continue;
        }
        line_start = false;
        bool slash = false;
        if (skip_comment(lexer, &slash) || slash) {
            continue;
        }
        advance(lexer);
        if (c == '"') {
            while (!lexer->eof(lexer) && lexer->lookahead != '"' && lexer->lookahead != '\n') {
                advance(lexer);
            }
            if (lexer->lookahead == '"') {
                advance(lexer);
            }
        } else if (c == ':') {
            header = true;
        } else if (ignored == 0 && c == '{') {
            balance++;
        } else if (ignored == 0 && c == '}') {
            balance--;
        }
    }
    return false;
}

static bool found(TSLexer *lexer, enum TokenType token) {
    lexer->result_symbol = token;
    return true;
}

bool tree_sitter_linkerscript_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid_symbols) {
    Scanner *scanner = payload;
    if (valid_symbols[ERROR_SENTINEL]) {
        return false;
    }
    if (valid_symbols[MACRO_TERMINATOR] && scanner->terminator_pending) {
        scanner->terminator_pending = false;
        return found(lexer, MACRO_TERMINATOR);
    }

    bool new_line = false;
    uint32_t skipped = 0;
    while (is_space(lexer->lookahead)) {
        new_line = new_line || lexer->lookahead == '\n';
        skipped++;
        lexer->advance(lexer, true);
    }
    // A '#' later in a line starts a comment, not a directive. ~keep
    if (lexer->lookahead == '#') {
        if (!valid_symbols[PREPROC_ALTERNATIVE]) {
            return false;
        }
        // Asked for only here: a column costs a rescan of its line, which is quadratic on a long line. ~keep
        new_line = new_line || lexer->get_column(lexer) == skipped;
        return new_line && scan_alternative(lexer) &&
               found(lexer, PREPROC_ALTERNATIVE);
    }
    if (!is_name_start(lexer->lookahead)) {
        return false;
    }

    char name[NAME_CAPACITY];
    size_t length = read_name(lexer, name);
    lexer->mark_end(lexer);
    bool fits = length < NAME_CAPACITY;

    // A section name may hold ':' (`.kernel:dtb`) when its own ':' or address follows. ~keep
    if (valid_symbols[COLON_NAME] && name[0] == '.' && lexer->lookahead == ':') {
        advance(lexer);
        if (!is_name_start(lexer->lookahead)) {
            return false;
        }
        while (is_name_char(lexer->lookahead) || lexer->lookahead == '-' || lexer->lookahead == ':') {
            advance(lexer);
        }
        lexer->mark_end(lexer);
        bool slash = false;
        skip_trivia(lexer, &new_line, &slash);
        return (lexer->lookahead == ':' || is_digit(lexer->lookahead)) && found(lexer, COLON_NAME);
    }

    if (valid_symbols[ASSIGN_NAME] && at_compound_assignment(lexer)) {
        return found(lexer, strcmp(name, ".") == 0 ? ASSIGN_DOT : ASSIGN_NAME);
    }

    bool is_macro = length > 1;
    bool has_upper = false;
    for (size_t i = 0; fits && i < length; i++) {
        has_upper = has_upper || is_upper((unsigned char)name[i]);
        is_macro = is_macro && (is_upper((unsigned char)name[i]) || is_digit(name[i]) || name[i] == '_');
    }
    is_macro = fits && is_macro && has_upper && !is_reserved(name);

    bool may_be_region = valid_symbols[MEMORY_REGION_NAME];
    if (!is_macro && !may_be_region) {
        return false;
    }
    // Right after a header macro the next macro may be the next statement instead; that is decided below. ~keep
    if (is_macro && valid_symbols[MACRO_ATTRIBUTE_NAME] && !valid_symbols[MACRO_NAME]) {
        return found(lexer, MACRO_ATTRIBUTE_NAME);
    }
    if (is_macro && valid_symbols[MACRO_VALUE_NAME]) {
        scanner->terminator_pending = ends_statement(lexer);
        return scanner->terminator_pending && found(lexer, MACRO_VALUE_NAME);
    }

    skip_blanks(lexer);
    bool has_arguments = lexer->lookahead == '(';

    // `GROUP_DATA_LINK_IN(RAM, ROM)` and its relatives stand where `> REGION` does. ~keep
    if (is_macro && valid_symbols[MACRO_REGION_NAME] && has_arguments && strstr(name, "LINK_IN")) {
        return found(lexer, MACRO_REGION_NAME);
    }
    if (has_arguments && !skip_parentheses(lexer)) {
        return false;
    }
    // Ends and beginnings of a section that a pair of macros opens. ~keep
    if (is_macro && valid_symbols[MACRO_END_NAME] && strncmp(name, "END_", 4) == 0) {
        return found(lexer, MACRO_END_NAME);
    }
    if (is_macro && valid_symbols[MACRO_BEGIN_NAME] && strncmp(name, "BEGIN_", 6) == 0) {
        return has_matching_end(lexer, name + 6) && found(lexer, MACRO_BEGIN_NAME);
    }

    bool newline_follows = false;
    bool slash = false;
    skip_trivia(lexer, &newline_follows, &slash);

    // `name (attributes) : ORIGIN =`, which only a memory region has. ~keep
    if (may_be_region && !slash && lexer->lookahead == ':') {
        AfterColon follows = after_colon(lexer);
        if (follows == AFTER_COLON_ORIGIN) {
            return found(lexer, MEMORY_REGION_NAME);
        }
        return is_macro && has_arguments && !newline_follows && follows == AFTER_COLON_PHDR &&
               valid_symbols[MACRO_NAME] && found(lexer, MACRO_NAME);
    }
    if (!is_macro) {
        return false;
    }
    // Right after a header macro, another macro is an attribute if the body follows it. ~keep
    if (valid_symbols[MACRO_ATTRIBUTE_NAME] && !has_arguments && !slash && lexer->lookahead == '{') {
        return found(lexer, MACRO_ATTRIBUTE_NAME);
    }
    return valid_symbols[MACRO_NAME] && ends_macro(lexer, has_arguments, newline_follows, slash) &&
           found(lexer, MACRO_NAME);
}

void *tree_sitter_linkerscript_external_scanner_create(void) { return ts_calloc(1, sizeof(Scanner)); }

void tree_sitter_linkerscript_external_scanner_destroy(void *payload) { ts_free(payload); }

unsigned tree_sitter_linkerscript_external_scanner_serialize(void *payload, char *buffer) {
    const Scanner *scanner = payload;
    buffer[0] = (char)scanner->terminator_pending;
    return 1;
}

void tree_sitter_linkerscript_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    Scanner *scanner = payload;
    scanner->terminator_pending = length > 0 && buffer[0] != 0;
}
