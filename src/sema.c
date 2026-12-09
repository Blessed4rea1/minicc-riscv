/*
 * Semantic analysis: name resolution with lexical scopes, type checking,
 * call checking against signatures, loop-context checks and stack-frame layout.
 */
#include "minicc.h"

#include <stdlib.h>
#include <string.h>

Node *fold_expr(Node *n, int *count);

/* ------------------------------------------------------------ scopes */

typedef struct Scope Scope;
struct Scope {
    Var **vars;
    int n, cap;
    Scope *up;
};

static Scope *scope;
static Program *prog;
static Function *cur_fn;
static int loop_depth;
static int frame_cursor;

static void push_scope(void) {
    Scope *s = xcalloc(1, sizeof(Scope));
    s->up = scope;
    scope = s;
}

static void pop_scope(void) { scope = scope->up; }

static Var *find_in(Scope *s, const char *name) {
    for (int i = 0; i < s->n; i++)
        if (!strcmp(s->vars[i]->name, name)) return s->vars[i];
    return NULL;
}

static Var *lookup(const char *name) {
    for (Scope *s = scope; s; s = s->up) {
        Var *v = find_in(s, name);
        if (v) return v;
    }
    return NULL;
}

static Function *find_fn(const char *name) {
    for (Function *f = prog->funcs; f; f = f->next)
        if (!strcmp(f->name, name)) return f;
    return NULL;
}

static void declare(Var *v) {
    Var *prev = find_in(scope, v->name);
    if (prev) error_at(v->loc, "redefinition of '%s' (previously declared on line %d)", v->name, prev->loc.line);
    if (scope->n == scope->cap) {
        scope->cap = scope->cap ? scope->cap * 2 : 8;
        scope->vars = realloc(scope->vars, sizeof(Var *) * scope->cap);
    }
    scope->vars[scope->n++] = v;
}

/* Reserve stack space for a local; returns its frame-pointer offset. */
static int alloc_slot(Type ty) {
    int size = ty.kind == TY_ARRAY ? ((ty.array_len * 4 + 7) & ~7) : 8;
    frame_cursor += size;
    return -(16 + frame_cursor);
}

/* ------------------------------------------------------------ types */

static const char *type_name(Type t) {
    switch (t.kind) {
    case TY_VOID: return "void";
    case TY_INT: return "int";
    case TY_ARRAY: return "int[N]";
    case TY_PTR: return "int[]";
    }
    return "?";
}

static void check_expr(Node *n);

/* An expression used for its value must be a plain int. */
static void require_int(Node *n, const char *what) {
    check_expr(n);
    if (n->type.kind == TY_VOID) error_at(n->loc, "void value used as %s", what);
    if (n->type.kind != TY_INT) error_at(n->loc, "array used as %s (did you forget an index?)", what);
}

static bool is_lvalue(Node *n) {
    return (n->kind == ND_VAR && n->type.kind == TY_INT) || n->kind == ND_INDEX;
}

static void require_lvalue(Node *n, const char *op) {
    check_expr(n);
    if (n->kind == ND_VAR && n->type.kind != TY_INT) error_at(n->loc, "cannot assign to array '%s'", n->name);
    if (!is_lvalue(n)) error_at(n->loc, "expression is not assignable (operand of '%s')", op);
}

static void check_call(Node *n) {
    Function *fn = find_fn(n->name);
    if (!fn) {
        if (lookup(n->name)) error_at(n->loc, "'%s' is a variable, not a function", n->name);
        error_at(n->loc, "call to undeclared function '%s'", n->name);
    }
    int argc = 0;
    for (Node *a = n->children; a; a = a->next) argc++;
    if (argc != fn->nparams)
        error_at(n->loc, "function '%s' expects %d argument%s but %d %s given", fn->name, fn->nparams,
                 fn->nparams == 1 ? "" : "s", argc, argc == 1 ? "was" : "were");
    bool is_print_str = !strcmp(fn->name, "print_str") && fn->is_builtin;
    int i = 0;
    for (Node *a = n->children; a; a = a->next, i++) {
        Type pt = fn->params[i]->type;
        if (is_print_str) {
            if (a->kind != ND_STR) error_at(a->loc, "print_str expects a string literal");
            a->type = (Type){TY_PTR, 0};
            continue;
        }
        if (a->kind == ND_STR) error_at(a->loc, "string literals may only be passed to print_str");
        if (pt.kind == TY_PTR) {
            check_expr(a);
            if (a->kind != ND_VAR || (a->type.kind != TY_ARRAY && a->type.kind != TY_PTR))
                error_at(a->loc, "argument %d of '%s' must be an array, got %s", i + 1, fn->name, type_name(a->type));
        } else {
            require_int(a, "a function argument");
        }
    }
    n->type = fn->ret;
}

static void check_expr(Node *n) {
    switch (n->kind) {
    case ND_NUM:
        n->type = (Type){TY_INT, 0};
        return;
    case ND_STR:
        error_at(n->loc, "string literals may only be passed to print_str");
    case ND_VAR: {
        Var *v = lookup(n->name);
        if (!v) {
            if (find_fn(n->name)) error_at(n->loc, "function '%s' used as a value (missing parentheses?)", n->name);
            error_at(n->loc, "use of undeclared identifier '%s'", n->name);
        }
        n->var = v;
        n->type = v->type;
        return;
    }
    case ND_INDEX:
        check_expr(n->lhs);
        if (n->lhs->kind != ND_VAR || (n->lhs->type.kind != TY_ARRAY && n->lhs->type.kind != TY_PTR))
            error_at(n->loc, "subscripted value is not an array");
        require_int(n->rhs, "an array index");
        if (n->rhs->kind == ND_NUM && n->lhs->type.kind == TY_ARRAY &&
            (n->rhs->value < 0 || n->rhs->value >= n->lhs->type.array_len))
            error_at(n->rhs->loc, "array index %ld is out of bounds for '%s' (size %d)", n->rhs->value,
                     n->lhs->name, n->lhs->type.array_len);
        n->type = (Type){TY_INT, 0};
        return;
    case ND_CALL:
        check_call(n);
        return;
    case ND_NEG: case ND_NOT: case ND_BITNOT:
        require_int(n->lhs, "an operand");
        n->type = (Type){TY_INT, 0};
        return;
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC:
        require_lvalue(n->lhs, (n->kind == ND_PREINC || n->kind == ND_POSTINC) ? "++" : "--");
        n->type = (Type){TY_INT, 0};
        return;
    case ND_ASSIGN:
        require_lvalue(n->lhs, "=");
        require_int(n->rhs, "an assigned value");
        n->type = (Type){TY_INT, 0};
        return;
    case ND_COND:
        require_int(n->cond, "a condition");
        require_int(n->then, "an operand of '?:'");
        require_int(n->els, "an operand of '?:'");
        n->type = (Type){TY_INT, 0};
        return;
    default: /* binary arithmetic / logical / comparison */
        require_int(n->lhs, "an operand");
        require_int(n->rhs, "an operand");
        n->type = (Type){TY_INT, 0};
        return;
    }
}

/* ------------------------------------------------------------ statements */

static void check_stmt(Node *n);

static void check_block_items(Node *items) {
    for (Node *s = items; s; s = s->next) check_stmt(s);
}

static void check_stmt(Node *n) {
    switch (n->kind) {
    case ND_EXPR_STMT:
        check_expr(n->lhs); /* void calls are fine here */
        return;
    case ND_DECL: {
        if (n->init) require_int(n->init, "an initializer");
        Var *v = xcalloc(1, sizeof(Var));
        v->name = n->name;
        v->type = n->decl_type;
        v->loc = n->loc;
        v->offset = alloc_slot(v->type);
        declare(v); /* declared after the initializer: 'int x = x;' refers to an outer x */
        n->var = v;
        return;
    }
    case ND_BLOCK:
        if (n->value) { /* transparent block from 'int a, b;' */
            check_block_items(n->children);
            return;
        }
        push_scope();
        check_block_items(n->children);
        pop_scope();
        return;
    case ND_IF:
        require_int(n->cond, "a condition");
        check_stmt(n->then);
        if (n->els) check_stmt(n->els);
        return;
    case ND_WHILE:
        require_int(n->cond, "a condition");
        loop_depth++;
        check_stmt(n->body);
        loop_depth--;
        return;
    case ND_FOR:
        push_scope();
        if (n->init) check_stmt(n->init);
        if (n->cond) require_int(n->cond, "a condition");
        if (n->step) check_expr(n->step);
        loop_depth++;
        check_stmt(n->body);
        loop_depth--;
        pop_scope();
        return;
    case ND_RETURN:
        if (cur_fn->ret.kind == TY_VOID && n->lhs)
            error_at(n->loc, "void function '%s' should not return a value", cur_fn->name);
        if (cur_fn->ret.kind == TY_INT && !n->lhs)
            error_at(n->loc, "non-void function '%s' must return a value", cur_fn->name);
        if (n->lhs) require_int(n->lhs, "a return value");
        return;
    case ND_BREAK:
        if (!loop_depth) error_at(n->loc, "'break' statement not in loop");
        return;
    case ND_CONTINUE:
        if (!loop_depth) error_at(n->loc, "'continue' statement not in loop");
        return;
    case ND_EMPTY:
        return;
    default:
        error_at(n->loc, "internal error: unexpected statement");
    }
}

/* ------------------------------------------------------------ builtins */

static void add_builtin(const char *name, TypeKind param) {
    Function *f = xcalloc(1, sizeof(Function));
    f->name = (char *)name;
    f->ret = (Type){TY_VOID, 0};
    f->is_builtin = true;
    f->nparams = 1;
    f->params = xcalloc(1, sizeof(Var *));
    f->params[0] = xcalloc(1, sizeof(Var));
    f->params[0]->name = "x";
    f->params[0]->type = (Type){param, 0};
    f->next = prog->funcs;
    prog->funcs = f;
}

static bool is_builtin_name(const char *s) {
    return !strcmp(s, "print_int") || !strcmp(s, "print_char") || !strcmp(s, "print_str");
}

void sema(Program *p) {
    prog = p;

    for (Function *f = prog->funcs; f; f = f->next) {
        if (is_builtin_name(f->name)) error_at(f->loc, "'%s' is a built-in function and cannot be redefined", f->name);
        for (Function *g = f->next; g; g = g->next)
            if (!strcmp(f->name, g->name))
                error_at(g->loc, "redefinition of function '%s' (previously defined on line %d)", g->name, f->loc.line);
    }
    add_builtin("print_str", TY_PTR);
    add_builtin("print_char", TY_INT);
    add_builtin("print_int", TY_INT);

    /* global scope */
    push_scope();
    for (int i = 0; i < prog->nglobals; i++) {
        Var *g = prog->globals[i];
        if (find_fn(g->name)) error_at(g->loc, "'%s' redeclared as a different kind of symbol", g->name);
        if (g->init_expr) {
            require_int(g->init_expr, "an initializer");
            int dummy = 0;
            g->init_expr = fold_expr(g->init_expr, &dummy);
            if (g->init_expr->kind != ND_NUM)
                error_at(g->init_expr->loc, "initializer of global '%s' is not a compile-time constant", g->name);
            g->init_value = g->init_expr->value;
        }
        declare(g);
    }

    Function *main_fn = NULL;
    for (Function *f = prog->funcs; f; f = f->next) {
        if (f->is_builtin) continue;
        if (!strcmp(f->name, "main")) main_fn = f;
        cur_fn = f;
        frame_cursor = 0;
        loop_depth = 0;
        push_scope(); /* params and the outermost block share one scope, as in C */
        for (int i = 0; i < f->nparams; i++) {
            f->params[i]->offset = alloc_slot(f->params[i]->type);
            declare(f->params[i]);
        }
        check_block_items(f->body->children);
        pop_scope();
        f->frame_size = (frame_cursor + 15) & ~15;
    }
    pop_scope();

    if (!main_fn) error_at((SrcLoc){0, 0}, "program has no 'main' function");
    if (main_fn->ret.kind != TY_INT) error_at(main_fn->loc, "'main' must return 'int'");
    if (main_fn->nparams) error_at(main_fn->loc, "'main' must take no parameters");
}
