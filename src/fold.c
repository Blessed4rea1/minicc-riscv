/*
 * Constant folding and simple algebraic simplification on the typed AST.
 *
 * Arithmetic follows RV64 "W" instruction semantics on 32-bit ints
 * (two's complement wrap-around, shift amounts taken mod 32), so folded
 * code behaves exactly like the unfolded instructions would.
 */
#include "minicc.h"

#include <stdint.h>

static int32_t wrap(int64_t v) { return (int32_t)(uint32_t)(uint64_t)v; }

static bool is_num(Node *n) { return n && n->kind == ND_NUM; }

static bool is_num_val(Node *n, long v) { return is_num(n) && n->value == v; }

/* Expressions without side effects can be dropped or duplicated freely. */
static bool is_pure(Node *n) {
    if (!n) return true;
    switch (n->kind) {
    case ND_NUM: case ND_VAR: return true;
    case ND_CALL: case ND_ASSIGN:
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC:
        return false;
    case ND_DIV: case ND_MOD: /* may trap? RISC-V does not trap, but keep it simple */
        return is_pure(n->lhs) && is_pure(n->rhs);
    default:
        return is_pure(n->lhs) && is_pure(n->rhs) && is_pure(n->cond) && is_pure(n->then) && is_pure(n->els);
    }
}

static Node *make_num(Node *at, long v) {
    at->kind = ND_NUM;
    at->value = v;
    at->lhs = at->rhs = at->cond = at->then = at->els = NULL;
    at->type = (Type){TY_INT, 0};
    return at;
}

static bool eval_binary(NodeKind k, int32_t a, int32_t b, long *out, SrcLoc loc) {
    int64_t r;
    switch (k) {
    case ND_ADD: r = (int64_t)a + b; break;
    case ND_SUB: r = (int64_t)a - b; break;
    case ND_MUL: r = (int64_t)a * b; break;
    case ND_DIV:
        if (b == 0) error_at(loc, "division by zero in constant expression");
        r = (a == INT32_MIN && b == -1) ? INT32_MIN : a / b;
        break;
    case ND_MOD:
        if (b == 0) error_at(loc, "division by zero in constant expression");
        r = (a == INT32_MIN && b == -1) ? 0 : a % b;
        break;
    case ND_SHL: r = (int64_t)(uint32_t)((uint32_t)a << (b & 31)); break;
    case ND_SHR: r = a >> (b & 31); break;
    case ND_BITAND: r = a & b; break;
    case ND_BITOR: r = a | b; break;
    case ND_BITXOR: r = a ^ b; break;
    case ND_EQ: r = a == b; break;
    case ND_NE: r = a != b; break;
    case ND_LT: r = a < b; break;
    case ND_LE: r = a <= b; break;
    case ND_GT: r = a > b; break;
    case ND_GE: r = a >= b; break;
    case ND_LOGAND: r = a && b; break;
    case ND_LOGOR: r = a || b; break;
    default: return false;
    }
    *out = wrap(r);
    return true;
}

Node *fold_expr(Node *n, int *count);

static void fold_list(Node **head, int *count) {
    for (Node **p = head; *p; p = &(*p)->next) {
        Node *next = (*p)->next;
        *p = fold_expr(*p, count);
        (*p)->next = next;
    }
}

Node *fold_expr(Node *n, int *count) {
    if (!n) return n;
    switch (n->kind) {
    case ND_NUM: case ND_STR: case ND_VAR:
        return n;
    case ND_CALL:
        fold_list(&n->children, count);
        return n;
    case ND_INDEX:
        n->rhs = fold_expr(n->rhs, count);
        if (is_num(n->rhs) && n->lhs->type.kind == TY_ARRAY &&
            (n->rhs->value < 0 || n->rhs->value >= n->lhs->type.array_len))
            error_at(n->rhs->loc, "array index %ld is out of bounds for '%s' (size %d)", n->rhs->value,
                     n->lhs->name, n->lhs->type.array_len);
        return n;
    case ND_NEG: case ND_NOT: case ND_BITNOT:
        n->lhs = fold_expr(n->lhs, count);
        if (is_num(n->lhs)) {
            int32_t v = (int32_t)n->lhs->value;
            long r = n->kind == ND_NEG ? wrap(-(int64_t)v) : n->kind == ND_NOT ? !v : wrap(~v);
            (*count)++;
            return make_num(n, r);
        }
        return n;
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC:
        n->lhs = fold_expr(n->lhs, count);
        return n;
    case ND_ASSIGN:
        n->lhs = fold_expr(n->lhs, count);
        n->rhs = fold_expr(n->rhs, count);
        return n;
    case ND_COND:
        n->cond = fold_expr(n->cond, count);
        n->then = fold_expr(n->then, count);
        n->els = fold_expr(n->els, count);
        if (is_num(n->cond)) {
            (*count)++;
            return n->cond->value ? n->then : n->els;
        }
        return n;
    case ND_LOGAND: case ND_LOGOR:
        n->lhs = fold_expr(n->lhs, count);
        n->rhs = fold_expr(n->rhs, count);
        if (is_num(n->lhs)) {
            bool l = n->lhs->value != 0;
            /* short circuit: 0 && x -> 0, 1 || x -> 1 (x is never evaluated) */
            if (n->kind == ND_LOGAND && !l) { (*count)++; return make_num(n, 0); }
            if (n->kind == ND_LOGOR && l) { (*count)++; return make_num(n, 1); }
            if (is_num(n->rhs)) { (*count)++; return make_num(n, n->rhs->value != 0); }
        }
        return n;
    default: {
        n->lhs = fold_expr(n->lhs, count);
        n->rhs = fold_expr(n->rhs, count);
        long r;
        if (is_num(n->lhs) && is_num(n->rhs) &&
            eval_binary(n->kind, (int32_t)n->lhs->value, (int32_t)n->rhs->value, &r, n->loc)) {
            (*count)++;
            return make_num(n, r);
        }
        if (is_num_val(n->rhs, 0) && n->kind == ND_DIV) error_at(n->rhs->loc, "division by zero");
        if (is_num_val(n->rhs, 0) && n->kind == ND_MOD) error_at(n->rhs->loc, "remainder by zero");
        /* algebraic identities (only when the dropped side is pure) */
        if ((n->kind == ND_ADD || n->kind == ND_SUB || n->kind == ND_BITOR || n->kind == ND_BITXOR ||
             n->kind == ND_SHL || n->kind == ND_SHR) && is_num_val(n->rhs, 0)) {
            (*count)++;
            return n->lhs;
        }
        if ((n->kind == ND_ADD || n->kind == ND_BITOR || n->kind == ND_BITXOR) && is_num_val(n->lhs, 0)) {
            (*count)++;
            return n->rhs;
        }
        if ((n->kind == ND_MUL || n->kind == ND_DIV) && is_num_val(n->rhs, 1)) {
            (*count)++;
            return n->lhs;
        }
        if (n->kind == ND_MUL && is_num_val(n->lhs, 1)) {
            (*count)++;
            return n->rhs;
        }
        if ((n->kind == ND_MUL || n->kind == ND_BITAND) && (is_num_val(n->rhs, 0) || is_num_val(n->lhs, 0)) &&
            is_pure(n->lhs) && is_pure(n->rhs)) {
            (*count)++;
            return make_num(n, 0);
        }
        return n;
    }
    }
}

static Node *fold_stmt(Node *n, int *count);

static void fold_stmt_list(Node **head, int *count) {
    for (Node **p = head; *p; p = &(*p)->next) {
        Node *next = (*p)->next;
        *p = fold_stmt(*p, count);
        (*p)->next = next;
    }
}

static Node *fold_stmt(Node *n, int *count) {
    switch (n->kind) {
    case ND_EXPR_STMT: case ND_RETURN:
        n->lhs = fold_expr(n->lhs, count);
        return n;
    case ND_DECL:
        n->init = fold_expr(n->init, count);
        return n;
    case ND_BLOCK:
        fold_stmt_list(&n->children, count);
        return n;
    case ND_IF:
        n->cond = fold_expr(n->cond, count);
        n->then = fold_stmt(n->then, count);
        if (n->els) n->els = fold_stmt(n->els, count);
        /* Dead-branch elimination. Declarations inside a branch live in their own
           scope in well-formed code, so dropping the branch is safe. */
        if (is_num(n->cond)) {
            (*count)++;
            Node *keep = n->cond->value ? n->then : n->els;
            if (!keep) {
                n->kind = ND_EMPTY;
                return n;
            }
            return keep;
        }
        return n;
    case ND_WHILE:
        n->cond = fold_expr(n->cond, count);
        n->body = fold_stmt(n->body, count);
        if (is_num_val(n->cond, 0)) {
            (*count)++;
            n->kind = ND_EMPTY;
        }
        return n;
    case ND_FOR:
        if (n->init) n->init = fold_stmt(n->init, count);
        n->cond = fold_expr(n->cond, count);
        n->step = fold_expr(n->step, count);
        n->body = fold_stmt(n->body, count);
        return n;
    default:
        return n;
    }
}

int fold_constants(Program *prog) {
    int count = 0;
    for (Function *f = prog->funcs; f; f = f->next)
        if (!f->is_builtin) fold_stmt_list(&f->body->children, &count);
    return count;
}
