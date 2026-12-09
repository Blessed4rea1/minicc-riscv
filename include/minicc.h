/*
 * minicc - a small optimizing compiler from MiniC (a subset of C) to RISC-V (RV64IM) assembly.
 *
 * Pipeline:  source -> lexer -> parser (AST) -> semantic analysis -> constant folding -> codegen
 */
#ifndef MINICC_H
#define MINICC_H

#include <stdbool.h>
#include <stdio.h>

/* ------------------------------------------------------------------ util */

typedef struct {
    int line;
    int col;
} SrcLoc;

void diag_init(const char *filename, const char *source);
_Noreturn void error_at(SrcLoc loc, const char *fmt, ...);
_Noreturn void fatal(const char *fmt, ...);
void *xcalloc(size_t n, size_t size);
char *xstrndup(const char *s, size_t n);

/* ------------------------------------------------------------------ lexer */

typedef enum {
    TK_EOF,
    TK_IDENT,
    TK_NUM,
    TK_STR,
    TK_KEYWORD,
    TK_PUNCT,
} TokenKind;

typedef struct Token Token;
struct Token {
    TokenKind kind;
    Token *next;
    long value;      /* TK_NUM (also char literals) */
    const char *str; /* TK_STR: decoded bytes */
    int str_len;
    const char *text; /* spelling in source */
    int len;
    SrcLoc loc;
};

Token *tokenize(const char *src);
bool tok_is(const Token *t, const char *s);
const char *tok_kind_name(TokenKind k);

/* ------------------------------------------------------------------ AST */

typedef enum { TY_VOID, TY_INT, TY_ARRAY, TY_PTR } TypeKind;

typedef struct {
    TypeKind kind;
    int array_len; /* TY_ARRAY only */
} Type;

typedef struct Var Var;
struct Var {
    char *name;
    Type type;
    bool is_global;
    bool is_param;
    int offset;      /* locals: offset from frame pointer (negative) */
    long init_value; /* globals: constant initializer (after folding) */
    struct Node *init_expr; /* globals: initializer as parsed */
    int reg;          /* 1..11: lives in callee-saved register s<reg>; 0: lives in memory */
    int weight;       /* register allocator: loop-weighted use count */
    SrcLoc loc;
};

typedef enum {
    /* expressions */
    ND_NUM,
    ND_STR,
    ND_VAR,
    ND_INDEX,  /* lhs[rhs] */
    ND_CALL,
    ND_NEG,
    ND_NOT,
    ND_BITNOT,
    ND_ADD, ND_SUB, ND_MUL, ND_DIV, ND_MOD,
    ND_SHL, ND_SHR,
    ND_BITAND, ND_BITOR, ND_BITXOR,
    ND_EQ, ND_NE, ND_LT, ND_LE, ND_GT, ND_GE,
    ND_LOGAND, ND_LOGOR,
    ND_ASSIGN,
    ND_COND,     /* cond ? then : els */
    ND_PREINC, ND_PREDEC, ND_POSTINC, ND_POSTDEC,
    /* statements */
    ND_EXPR_STMT,
    ND_DECL,     /* local declaration with optional initializer (in init) */
    ND_BLOCK,
    ND_IF,
    ND_WHILE,
    ND_FOR,
    ND_RETURN,
    ND_BREAK,
    ND_CONTINUE,
    ND_EMPTY,
} NodeKind;

typedef struct Node Node;
struct Node {
    NodeKind kind;
    SrcLoc loc;
    Type type; /* filled by sema for expressions */

    Node *lhs, *rhs;
    Node *cond, *then, *els, *init, *step, *body;

    Node *next;     /* statement lists / argument lists */
    Node *children; /* ND_BLOCK body, ND_CALL args */

    long value;   /* ND_NUM */
    char *name;   /* ND_VAR, ND_CALL, ND_DECL */
    Var *var;     /* resolved by sema */
    int str_id;   /* ND_STR */

    /* ND_DECL */
    Type decl_type;

    /* compound assignment desugaring keeps the op here (ND_ASSIGN) */
    NodeKind compound_op; /* 0 = plain assignment */
};

typedef struct Function Function;
struct Function {
    char *name;
    Type ret;
    Var **params;
    int nparams;
    Node *body;
    SrcLoc loc;
    int frame_size;
    int nsaved;      /* callee-saved registers s1..s<nsaved> used by this function */
    bool is_builtin;
    Function *next;
};

typedef struct {
    const char *data;
    int len;
} StrLit;

typedef struct {
    Function *funcs;
    Var **globals;
    int nglobals;
    StrLit *strings;
    int nstrings;
} Program;

Program *parse(Token *tok);
void sema(Program *prog);
int fold_constants(Program *prog); /* returns number of folds performed */
/* optimize=false selects the naive stack-machine code generator (no immediates,
   no leaf-operand registers, no compare-and-branch fusion). */
void codegen(Program *prog, FILE *out, bool optimize);
void dump_ast(Program *prog, FILE *out);
void alloc_registers(Function *fn); /* assigns Var.reg, sets Function.nsaved */

#endif
