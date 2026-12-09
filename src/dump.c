/* Pretty-printer for the AST (minicc --ast). */
#include "minicc.h"

static FILE *out;

static const char *kind_name(NodeKind k) {
    static const char *names[] = {
        [ND_NUM] = "Num", [ND_STR] = "Str", [ND_VAR] = "Var", [ND_INDEX] = "Index", [ND_CALL] = "Call",
        [ND_NEG] = "Neg", [ND_NOT] = "Not", [ND_BITNOT] = "BitNot",
        [ND_ADD] = "Add", [ND_SUB] = "Sub", [ND_MUL] = "Mul", [ND_DIV] = "Div", [ND_MOD] = "Mod",
        [ND_SHL] = "Shl", [ND_SHR] = "Shr", [ND_BITAND] = "BitAnd", [ND_BITOR] = "BitOr", [ND_BITXOR] = "BitXor",
        [ND_EQ] = "Eq", [ND_NE] = "Ne", [ND_LT] = "Lt", [ND_LE] = "Le", [ND_GT] = "Gt", [ND_GE] = "Ge",
        [ND_LOGAND] = "LogAnd", [ND_LOGOR] = "LogOr", [ND_ASSIGN] = "Assign", [ND_COND] = "Cond",
        [ND_PREINC] = "PreInc", [ND_PREDEC] = "PreDec", [ND_POSTINC] = "PostInc", [ND_POSTDEC] = "PostDec",
        [ND_EXPR_STMT] = "ExprStmt", [ND_DECL] = "Decl", [ND_BLOCK] = "Block", [ND_IF] = "If",
        [ND_WHILE] = "While", [ND_FOR] = "For", [ND_RETURN] = "Return", [ND_BREAK] = "Break",
        [ND_CONTINUE] = "Continue", [ND_EMPTY] = "Empty",
    };
    return names[k];
}

static void node(Node *n, int ind, const char *role);

static void indent(int ind) {
    for (int i = 0; i < ind; i++) fputs("  ", out);
}

static void node(Node *n, int ind, const char *role) {
    if (!n) return;
    indent(ind);
    if (role) fprintf(out, "%s: ", role);
    fputs(kind_name(n->kind), out);
    switch (n->kind) {
    case ND_NUM: fprintf(out, " %ld", n->value); break;
    case ND_VAR: case ND_CALL: fprintf(out, " %s", n->name); break;
    case ND_DECL:
        fprintf(out, " %s", n->name);
        if (n->decl_type.kind == TY_ARRAY) fprintf(out, "[%d]", n->decl_type.array_len);
        break;
    case ND_ASSIGN:
        if (n->compound_op) fprintf(out, " (%s=)", kind_name(n->compound_op));
        break;
    default: break;
    }
    fprintf(out, "  <%d:%d>\n", n->loc.line, n->loc.col);
    node(n->lhs, ind + 1, NULL);
    node(n->rhs, ind + 1, NULL);
    node(n->init, ind + 1, "init");
    node(n->cond, ind + 1, "cond");
    node(n->then, ind + 1, "then");
    node(n->els, ind + 1, "else");
    node(n->step, ind + 1, "step");
    node(n->body, ind + 1, "body");
    for (Node *c = n->children; c; c = c->next) node(c, ind + 1, NULL);
}

void dump_ast(Program *prog, FILE *o) {
    out = o;
    for (int i = 0; i < prog->nglobals; i++) {
        Var *g = prog->globals[i];
        fprintf(out, "Global %s", g->name);
        if (g->type.kind == TY_ARRAY) fprintf(out, "[%d]", g->type.array_len);
        fprintf(out, " = %ld\n", g->init_value);
    }
    for (Function *f = prog->funcs; f; f = f->next) {
        if (f->is_builtin) continue;
        fprintf(out, "Function %s(", f->name);
        for (int i = 0; i < f->nparams; i++)
            fprintf(out, "%s%s%s", i ? ", " : "", f->params[i]->name, f->params[i]->type.kind == TY_PTR ? "[]" : "");
        fprintf(out, ") -> %s\n", f->ret.kind == TY_VOID ? "void" : "int");
        for (Node *s = f->body->children; s; s = s->next) node(s, 1, NULL);
    }
}
