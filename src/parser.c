/*
 * Recursive-descent parser for MiniC.
 *
 *   program    = (global | function)*
 *   global     = "int" ident ("[" num "]")? ("=" expr)? ";"
 *   function   = ("int" | "void") ident "(" params ")" block
 *   params     = "void" | (param ("," param)*)?
 *   param      = "int" ident ("[" "]")?
 *   stmt       = decl | block | "if" "(" expr ")" stmt ("else" stmt)?
 *              | "while" "(" expr ")" stmt
 *              | "for" "(" (decl | expr? ";") expr? ";" expr? ")" stmt
 *              | "return" expr? ";" | "break" ";" | "continue" ";" | expr? ";"
 *   decl       = "int" declarator ("," declarator)* ";"
 *   declarator = ident ("[" num "]")? ("=" assign)?
 *   expr       = assign
 *   assign     = cond (assign-op assign)?
 *   cond       = logor ("?" expr ":" cond)?
 *   logor      = logand ("||" logand)*
 *   logand     = bitor ("&&" bitor)*
 *   bitor      = bitxor ("|" bitxor)*
 *   bitxor     = bitand ("^" bitand)*
 *   bitand     = equality ("&" equality)*
 *   equality   = relational (("==" | "!=") relational)*
 *   relational = shift (("<" | "<=" | ">" | ">=") shift)*
 *   shift      = add (("<<" | ">>") add)*
 *   add        = mul (("+" | "-") mul)*
 *   mul        = unary (("*" | "/" | "%") unary)*
 *   unary      = ("-" | "+" | "!" | "~" | "++" | "--") unary | postfix
 *   postfix    = primary ("[" expr "]" | "++" | "--")*
 *   primary    = num | str | ident ("(" args ")")? | "(" expr ")"
 */
#include "minicc.h"

#include <stdlib.h>
#include <string.h>

static Token *tok;
static Program *prog;

static _Noreturn void error_tok(Token *t, const char *msg) {
    if (t->kind == TK_EOF) error_at(t->loc, "%s, but reached end of file", msg);
    error_at(t->loc, "%s, got '%.*s'", msg, t->len, t->text);
}

static bool consume(const char *s) {
    if (tok_is(tok, s)) {
        tok = tok->next;
        return true;
    }
    return false;
}

static Token *expect(const char *s) {
    if (!tok_is(tok, s)) {
        char buf[64];
        snprintf(buf, sizeof buf, "expected '%s'", s);
        error_tok(tok, buf);
    }
    Token *t = tok;
    tok = tok->next;
    return t;
}

static char *expect_ident(void) {
    if (tok->kind != TK_IDENT) error_tok(tok, "expected an identifier");
    char *name = xstrndup(tok->text, tok->len);
    tok = tok->next;
    return name;
}

static long expect_num(void) {
    if (tok->kind != TK_NUM) error_tok(tok, "expected an integer constant");
    long v = tok->value;
    tok = tok->next;
    return v;
}

static Node *new_node(NodeKind kind, SrcLoc loc) {
    Node *n = xcalloc(1, sizeof(Node));
    n->kind = kind;
    n->loc = loc;
    return n;
}

static Node *new_binary(NodeKind kind, Node *lhs, Node *rhs, SrcLoc loc) {
    Node *n = new_node(kind, loc);
    n->lhs = lhs;
    n->rhs = rhs;
    return n;
}

static Node *new_unary(NodeKind kind, Node *operand, SrcLoc loc) {
    Node *n = new_node(kind, loc);
    n->lhs = operand;
    return n;
}

static Node *expr(void);
static Node *assign(void);
static Node *stmt(void);
static Node *block(void);

/* ------------------------------------------------------------ expressions */

static Node *primary(void) {
    Token *t = tok;
    if (consume("(")) {
        Node *n = expr();
        expect(")");
        return n;
    }
    if (t->kind == TK_NUM) {
        tok = tok->next;
        Node *n = new_node(ND_NUM, t->loc);
        n->value = t->value;
        return n;
    }
    if (t->kind == TK_STR) {
        tok = tok->next;
        Node *n = new_node(ND_STR, t->loc);
        n->str_id = prog->nstrings;
        prog->strings = realloc(prog->strings, sizeof(StrLit) * (prog->nstrings + 1));
        prog->strings[prog->nstrings++] = (StrLit){t->str, t->str_len};
        return n;
    }
    if (t->kind == TK_IDENT) {
        char *name = expect_ident();
        if (consume("(")) {
            Node *call = new_node(ND_CALL, t->loc);
            call->name = name;
            Node head = {0}, *cur = &head;
            if (!consume(")")) {
                do {
                    cur = cur->next = assign();
                } while (consume(","));
                expect(")");
            }
            call->children = head.next;
            return call;
        }
        Node *n = new_node(ND_VAR, t->loc);
        n->name = name;
        return n;
    }
    error_tok(t, "expected an expression");
}

static Node *postfix(void) {
    Node *n = primary();
    for (;;) {
        Token *t = tok;
        if (consume("[")) {
            Node *idx = expr();
            expect("]");
            n = new_binary(ND_INDEX, n, idx, t->loc);
            continue;
        }
        if (consume("++")) {
            n = new_unary(ND_POSTINC, n, t->loc);
            continue;
        }
        if (consume("--")) {
            n = new_unary(ND_POSTDEC, n, t->loc);
            continue;
        }
        return n;
    }
}

static Node *unary(void) {
    Token *t = tok;
    if (consume("+")) return unary();
    if (consume("-")) return new_unary(ND_NEG, unary(), t->loc);
    if (consume("!")) return new_unary(ND_NOT, unary(), t->loc);
    if (consume("~")) return new_unary(ND_BITNOT, unary(), t->loc);
    if (consume("++")) return new_unary(ND_PREINC, unary(), t->loc);
    if (consume("--")) return new_unary(ND_PREDEC, unary(), t->loc);
    return postfix();
}

typedef struct {
    const char *op;
    NodeKind kind;
} BinOp;

/* Generic left-associative binary level. */
static Node *binary_level(Node *(*next)(void), const BinOp *ops, int nops) {
    Node *n = next();
    for (;;) {
        Token *t = tok;
        bool found = false;
        for (int i = 0; i < nops; i++) {
            if (consume(ops[i].op)) {
                n = new_binary(ops[i].kind, n, next(), t->loc);
                found = true;
                break;
            }
        }
        if (!found) return n;
    }
}

#define LEVEL(name, next, ...)                                              \
    static Node *name(void) {                                               \
        static const BinOp ops[] = {__VA_ARGS__};                           \
        return binary_level(next, ops, (int)(sizeof(ops) / sizeof(*ops)));  \
    }

LEVEL(mul, unary, {"*", ND_MUL}, {"/", ND_DIV}, {"%", ND_MOD})
LEVEL(add, mul, {"+", ND_ADD}, {"-", ND_SUB})
LEVEL(shift, add, {"<<", ND_SHL}, {">>", ND_SHR})
LEVEL(relational, shift, {"<=", ND_LE}, {">=", ND_GE}, {"<", ND_LT}, {">", ND_GT})
LEVEL(equality, relational, {"==", ND_EQ}, {"!=", ND_NE})
LEVEL(bitand, equality, {"&", ND_BITAND})
LEVEL(bitxor, bitand, {"^", ND_BITXOR})
LEVEL(bitor, bitxor, {"|", ND_BITOR})
LEVEL(logand, bitor, {"&&", ND_LOGAND})
LEVEL(logor, logand, {"||", ND_LOGOR})

static Node *conditional(void) {
    Node *c = logor();
    Token *t = tok;
    if (!consume("?")) return c;
    Node *n = new_node(ND_COND, t->loc);
    n->cond = c;
    n->then = expr();
    expect(":");
    n->els = conditional();
    return n;
}

static Node *assign(void) {
    Node *lhs = conditional();
    Token *t = tok;
    static const BinOp compound[] = {
        {"+=", ND_ADD}, {"-=", ND_SUB}, {"*=", ND_MUL}, {"/=", ND_DIV}, {"%=", ND_MOD},
        {"&=", ND_BITAND}, {"|=", ND_BITOR}, {"^=", ND_BITXOR}, {"<<=", ND_SHL}, {">>=", ND_SHR},
    };
    if (consume("=")) return new_binary(ND_ASSIGN, lhs, assign(), t->loc);
    for (size_t i = 0; i < sizeof(compound) / sizeof(*compound); i++) {
        if (consume(compound[i].op)) {
            Node *n = new_binary(ND_ASSIGN, lhs, assign(), t->loc);
            n->compound_op = compound[i].kind;
            return n;
        }
    }
    return lhs;
}

static Node *expr(void) { return assign(); }

/* ------------------------------------------------------------ statements */

/* Parses after "int": one or more declarators, returns a block-less chain. */
static Node *declaration(void) {
    Node head = {0}, *cur = &head;
    do {
        Token *t = tok;
        Node *d = new_node(ND_DECL, t->loc);
        d->name = expect_ident();
        d->decl_type.kind = TY_INT;
        if (consume("[")) {
            Token *nt = tok;
            long n = expect_num();
            if (n <= 0) error_at(nt->loc, "array size must be positive");
            if (n > 1000000) error_at(nt->loc, "array too large");
            expect("]");
            d->decl_type = (Type){TY_ARRAY, (int)n};
        }
        if (consume("=")) {
            if (d->decl_type.kind == TY_ARRAY) error_at(t->loc, "array initializers are not supported");
            d->init = assign();
        }
        cur = cur->next = d;
    } while (consume(","));
    expect(";");
    return head.next;
}

static Node *stmt(void) {
    Token *t = tok;

    if (tok_is(t, "{")) return block();

    if (consume("int")) {
        Node *decls = declaration();
        if (!decls->next) return decls;
        Node *b = new_node(ND_BLOCK, t->loc);
        b->children = decls;
        b->value = 1; /* "transparent" block: does not open a new scope */
        return b;
    }

    if (consume("if")) {
        Node *n = new_node(ND_IF, t->loc);
        expect("(");
        n->cond = expr();
        expect(")");
        n->then = stmt();
        if (consume("else")) n->els = stmt();
        return n;
    }

    if (consume("while")) {
        Node *n = new_node(ND_WHILE, t->loc);
        expect("(");
        n->cond = expr();
        expect(")");
        n->body = stmt();
        return n;
    }

    if (consume("for")) {
        Node *n = new_node(ND_FOR, t->loc);
        expect("(");
        Token *it = tok;
        if (consume("int")) {
            Node *decls = declaration();
            Node *b = new_node(ND_BLOCK, it->loc);
            b->children = decls;
            b->value = 1;
            n->init = b;
        } else if (!consume(";")) {
            n->init = new_unary(ND_EXPR_STMT, expr(), it->loc);
            expect(";");
        }
        if (!tok_is(tok, ";")) n->cond = expr();
        expect(";");
        if (!tok_is(tok, ")")) n->step = expr();
        expect(")");
        n->body = stmt();
        return n;
    }

    if (consume("return")) {
        Node *n = new_node(ND_RETURN, t->loc);
        if (!consume(";")) {
            n->lhs = expr();
            expect(";");
        }
        return n;
    }

    if (consume("break")) {
        expect(";");
        return new_node(ND_BREAK, t->loc);
    }
    if (consume("continue")) {
        expect(";");
        return new_node(ND_CONTINUE, t->loc);
    }
    if (consume(";")) return new_node(ND_EMPTY, t->loc);
    if (tok_is(t, "void")) error_tok(t, "local variables of type 'void' are not allowed");

    Node *n = new_unary(ND_EXPR_STMT, expr(), t->loc);
    expect(";");
    return n;
}

static Node *block(void) {
    Token *t = expect("{");
    Node *b = new_node(ND_BLOCK, t->loc);
    Node head = {0}, *cur = &head;
    while (!consume("}")) {
        if (tok->kind == TK_EOF) error_tok(tok, "expected '}'");
        cur = cur->next = stmt();
    }
    b->children = head.next;
    return b;
}

/* ------------------------------------------------------------ top level */

static Var *new_var(char *name, Type ty, SrcLoc loc) {
    Var *v = xcalloc(1, sizeof(Var));
    v->name = name;
    v->type = ty;
    v->loc = loc;
    return v;
}

static void function(Type ret, char *name, SrcLoc loc, Function **tail) {
    Function *fn = xcalloc(1, sizeof(Function));
    fn->name = name;
    fn->ret = ret;
    fn->loc = loc;
    Var *params[64];
    int n = 0;
    if (tok_is(tok, "void") && tok_is(tok->next, ")")) {
        tok = tok->next;
    } else if (!tok_is(tok, ")")) {
        do {
            Token *pt = tok;
            if (tok_is(pt, "void")) error_tok(pt, "parameters of type 'void' are not allowed");
            expect("int");
            char *pname = expect_ident();
            Type ty = {TY_INT, 0};
            if (consume("[")) {
                expect("]");
                ty.kind = TY_PTR;
            }
            if (n == 8) error_at(pt->loc, "functions may have at most 8 parameters");
            Var *v = new_var(pname, ty, pt->loc);
            v->is_param = true;
            params[n++] = v;
        } while (consume(","));
    }
    expect(")");
    fn->params = xcalloc(n ? n : 1, sizeof(Var *));
    memcpy(fn->params, params, sizeof(Var *) * n);
    fn->nparams = n;
    if (tok_is(tok, ";")) error_tok(tok, "function prototypes are not needed in MiniC (functions may be used before definition)");
    fn->body = block();
    (*tail)->next = fn;
    *tail = fn;
}

Program *parse(Token *t) {
    tok = t;
    prog = xcalloc(1, sizeof(Program));
    Function head = {0}, *tail = &head;

    while (tok->kind != TK_EOF) {
        Token *start = tok;
        Type base;
        if (consume("int")) base = (Type){TY_INT, 0};
        else if (consume("void")) base = (Type){TY_VOID, 0};
        else error_tok(tok, "expected 'int' or 'void' at top level");

        Token *nt = tok;
        char *name = expect_ident();
        if (consume("(")) {
            function(base, name, nt->loc, &tail);
            continue;
        }
        if (base.kind == TY_VOID) error_at(start->loc, "variables of type 'void' are not allowed");

        /* global variable(s) */
        for (;;) {
            Var *g = new_var(name, base, nt->loc);
            g->is_global = true;
            if (consume("[")) {
                Token *st = tok;
                long n = expect_num();
                if (n <= 0) error_at(st->loc, "array size must be positive");
                if (n > 1000000) error_at(st->loc, "array too large");
                expect("]");
                g->type = (Type){TY_ARRAY, (int)n};
            }
            if (consume("=")) {
                if (g->type.kind == TY_ARRAY) error_at(nt->loc, "array initializers are not supported");
                /* sema folds the initializer and insists it is constant */
                g->init_expr = assign();
            }
            prog->globals = realloc(prog->globals, sizeof(Var *) * (prog->nglobals + 1));
            prog->globals[prog->nglobals++] = g;
            if (!consume(",")) break;
            nt = tok;
            name = expect_ident();
        }
        expect(";");
    }
    prog->funcs = head.next;
    return prog;
}
