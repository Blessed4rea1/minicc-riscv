#include "minicc.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static const char *keywords[] = {
    "int", "void", "if", "else", "while", "for", "return", "break", "continue",
};

/* Longest punctuators first so that maximal munch works. */
static const char *puncts[] = {
    "<<=", ">>=",
    "==", "!=", "<=", ">=", "&&", "||", "<<", ">>", "++", "--",
    "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=",
    "+", "-", "*", "/", "%", "(", ")", "{", "}", "[", "]", ";", ",",
    "<", ">", "=", "!", "~", "&", "|", "^", "?", ":",
};

static int cur_line;
static const char *line_start;

static SrcLoc loc_of(const char *p) {
    return (SrcLoc){cur_line, (int)(p - line_start) + 1};
}

bool tok_is(const Token *t, const char *s) {
    return (t->kind == TK_PUNCT || t->kind == TK_KEYWORD) && (int)strlen(s) == t->len &&
           memcmp(t->text, s, t->len) == 0;
}

const char *tok_kind_name(TokenKind k) {
    switch (k) {
    case TK_EOF: return "EOF";
    case TK_IDENT: return "IDENT";
    case TK_NUM: return "NUM";
    case TK_STR: return "STR";
    case TK_KEYWORD: return "KEYWORD";
    case TK_PUNCT: return "PUNCT";
    }
    return "?";
}

static Token *new_token(TokenKind kind, const char *start, int len) {
    Token *t = xcalloc(1, sizeof(Token));
    t->kind = kind;
    t->text = start;
    t->len = len;
    t->loc = loc_of(start);
    return t;
}

/* Decode one escape sequence after a backslash; advances *pp. */
static int read_escape(const char **pp) {
    const char *p = *pp;
    int c;
    switch (*p) {
    case 'n': c = '\n'; break;
    case 't': c = '\t'; break;
    case 'r': c = '\r'; break;
    case '0': c = '\0'; break;
    case '\\': c = '\\'; break;
    case '\'': c = '\''; break;
    case '"': c = '"'; break;
    default: error_at(loc_of(p), "unknown escape sequence '\\%c'", *p);
    }
    *pp = p + 1;
    return c;
}

Token *tokenize(const char *src) {

    cur_line = 1;
    line_start = src;
    Token head = {0};
    Token *cur = &head;
    const char *p = src;

    while (*p) {
        if (*p == '\n') {
            p++;
            cur_line++;
            line_start = p;
            continue;
        }
        if (isspace((unsigned char)*p)) {
            p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n') p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            const char *start = p;
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/')) {
                if (*p == '\n') {
                    cur_line++;
                    line_start = p + 1;
                }
                p++;
            }
            if (!*p) error_at(loc_of(start), "unterminated block comment");
            p += 2;
            continue;
        }
        if (isdigit((unsigned char)*p)) {
            const char *start = p;
            long v;
            if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
                p += 2;
                if (!isxdigit((unsigned char)*p)) error_at(loc_of(start), "invalid hex literal");
                v = strtol(p, (char **)&p, 16);
            } else {
                v = strtol(p, (char **)&p, 10);
            }
            if (isalnum((unsigned char)*p) || *p == '_')
                error_at(loc_of(start), "invalid suffix on integer literal");
            if (v > INT_MAX) error_at(loc_of(start), "integer literal too large for 'int'");
            cur = cur->next = new_token(TK_NUM, start, (int)(p - start));
            cur->value = v;
            continue;
        }
        if (*p == '\'') {
            const char *start = p++;
            int c;
            if (*p == '\\') {
                p++;
                c = read_escape(&p);
            } else if (*p && *p != '\'' && *p != '\n') {
                c = (unsigned char)*p++;
            } else {
                error_at(loc_of(start), "empty character literal");
            }
            if (*p != '\'') error_at(loc_of(start), "unterminated character literal");
            p++;
            cur = cur->next = new_token(TK_NUM, start, (int)(p - start));
            cur->value = c;
            continue;
        }
        if (*p == '"') {
            const char *start = p++;
            char *buf = xcalloc(1, strlen(p) + 1);
            int n = 0;
            while (*p != '"') {
                if (!*p || *p == '\n') error_at(loc_of(start), "unterminated string literal");
                if (*p == '\\') {
                    p++;
                    buf[n++] = (char)read_escape(&p);
                } else {
                    buf[n++] = *p++;
                }
            }
            p++;
            cur = cur->next = new_token(TK_STR, start, (int)(p - start));
            cur->str = buf;
            cur->str_len = n;
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *start = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            int len = (int)(p - start);
            TokenKind kind = TK_IDENT;
            for (size_t i = 0; i < sizeof(keywords) / sizeof(*keywords); i++)
                if ((int)strlen(keywords[i]) == len && !memcmp(start, keywords[i], len)) kind = TK_KEYWORD;
            cur = cur->next = new_token(kind, start, len);
            continue;
        }
        bool matched = false;
        for (size_t i = 0; i < sizeof(puncts) / sizeof(*puncts); i++) {
            size_t n = strlen(puncts[i]);
            if (!strncmp(p, puncts[i], n)) {
                cur = cur->next = new_token(TK_PUNCT, p, (int)n);
                p += n;
                matched = true;
                break;
            }
        }
        if (!matched) error_at(loc_of(p), "unexpected character '%c'", *p);
    }
    cur->next = new_token(TK_EOF, p, 0);
    return head.next;
}
