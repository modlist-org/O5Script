// The tokens that need a look at what is around them. None of this has to be
// remembered: which of them could be next tells enough.
#include "tree_sitter/parser.h"

enum Token {
    STRING_CONTENT,
    RAW_STRING_CONTENT,
    CAPTURE_OPEN,
    COPY_CLOSE,
    FAILURE_MARK,
    NEVER_TYPE,
    RESULT_MARK,
    MISTAKE,
};

void *tree_sitter_o5script_external_scanner_create(void) { return NULL; }
void tree_sitter_o5script_external_scanner_destroy(void *payload) { (void)payload; }
unsigned tree_sitter_o5script_external_scanner_serialize(void *payload, char *buffer) {
    (void)payload;
    (void)buffer;
    return 0;
}
void tree_sitter_o5script_external_scanner_deserialize(void *payload, const char *buffer, unsigned length) {
    (void)payload;
    (void)buffer;
    (void)length;
}

static bool is_space(int32_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// Up to `end`, or also up to an escape or a value for `"`.
static bool content(TSLexer *lexer, int32_t end) {
    bool any = false;
    while (!lexer->eof(lexer) && lexer->lookahead != end) {
        if (end == '"' && (lexer->lookahead == '\\' || lexer->lookahead == '{')) { break; }
        lexer->advance(lexer, false);
        any = true;
    }
    return any;
}

// Whether a type could begin with `c`: `is_res` in compiler/lex.o5s.
static bool begins_type(int32_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80 ||
           c == '?' || c == '[' || c == '{' || c == '(';
}

bool tree_sitter_o5script_external_scanner_scan(void *payload, TSLexer *lexer, const bool *valid) {
    (void)payload;
    if (valid[MISTAKE]) { return false; }

    if (valid[STRING_CONTENT]) {
        lexer->result_symbol = STRING_CONTENT;
        return content(lexer, '"');
    }
    if (valid[RAW_STRING_CONTENT]) {
        lexer->result_symbol = RAW_STRING_CONTENT;
        return content(lexer, '`');
    }

    while (is_space(lexer->lookahead)) { lexer->advance(lexer, true); }

    if (lexer->lookahead == '|' && (valid[CAPTURE_OPEN] || valid[COPY_CLOSE])) {
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        lexer->result_symbol = valid[COPY_CLOSE] ? COPY_CLOSE : CAPTURE_OPEN;
        // `||` is one sign.
        return lexer->lookahead != '|';
    }

    if (lexer->lookahead == '!' && (valid[FAILURE_MARK] || valid[NEVER_TYPE] || valid[RESULT_MARK])) {
        lexer->advance(lexer, false);
        lexer->mark_end(lexer);
        int32_t next = lexer->lookahead;
        if (valid[FAILURE_MARK] && (next == '"' || next == '`')) {
            lexer->result_symbol = FAILURE_MARK;
            return true;
        }
        if (valid[RESULT_MARK] && begins_type(next)) {
            lexer->result_symbol = RESULT_MARK;
            return true;
        }
        if (valid[NEVER_TYPE] && next != '=') {
            lexer->result_symbol = NEVER_TYPE;
            return true;
        }
    }
    return false;
}
