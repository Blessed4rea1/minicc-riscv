/*
 * Register allocation for scalar locals, parameters and array-parameter pointers.
 *
 * MiniC has no address-of operator, so no scalar variable can ever be aliased:
 * every scalar local or parameter is a candidate for a register. Candidates are
 * ranked by a loop-weighted use count (each enclosing loop multiplies a use by 8,
 * the classic static frequency estimate) and the 11 heaviest get the callee-saved
 * registers s1..s11. Callee-saved registers survive calls, so no spilling around
 * call sites is needed; the prologue saves only the registers actually used.
 * Everything else (arrays, globals, overflow variables) stays in memory.
 */
#include "minicc.h"

#include <stdlib.h>

#define NREGS 11

static Var **cands;
static int ncands, cap;

static void add_cand(Var *v) {
    for (int i = 0; i < ncands; i++)
        if (cands[i] == v) return;
    if (ncands == cap) {
        cap = cap ? cap * 2 : 16;
        cands = realloc(cands, sizeof(Var *) * cap);
    }
    cands[ncands++] = v;
}

static bool candidate(Var *v) {
    return v && !v->is_global && (v->type.kind == TY_INT || v->type.kind == TY_PTR);
}

/* Statement lists and argument lists are chained through ->next. */
static void walk(Node *n, int loop) {
    for (; n; n = n->next) {
        int w = 1 << (3 * (loop < 4 ? loop : 4));
        if ((n->kind == ND_VAR || n->kind == ND_DECL) && candidate(n->var)) {
            add_cand(n->var);
            n->var->weight += w;
        }
        bool is_loop = n->kind == ND_WHILE || n->kind == ND_FOR;
        walk(n->lhs, loop);
        walk(n->rhs, loop);
        walk(n->init, loop);
        walk(n->cond, loop + is_loop);
        walk(n->step, loop + is_loop);
        walk(n->body, loop + is_loop);
        walk(n->then, loop);
        walk(n->els, loop);
        walk(n->children, loop);
    }
}

/* Re-pack the stack frame so register-allocated variables take no stack space. */
static int cursor;

static void place(Var *v) {
    if (v->reg) return;
    int size = v->type.kind == TY_ARRAY ? ((v->type.array_len * 4 + 7) & ~7) : 8;
    cursor += size;
    v->offset = -(16 + cursor);
}

static void place_decls(Node *n) {
    for (; n; n = n->next) {
        if (n->kind == ND_DECL) place(n->var);
        place_decls(n->init);
        place_decls(n->then);
        place_decls(n->els);
        place_decls(n->body);
        if (n->kind == ND_BLOCK) place_decls(n->children);
    }
}

static void relayout_frame(Function *fn) {
    cursor = 0;
    for (int i = 0; i < fn->nparams; i++) place(fn->params[i]);
    place_decls(fn->body->children);
    fn->frame_size = (cursor + 15) & ~15;
}

static int by_weight(const void *a, const void *b) {
    const Var *x = *(Var *const *)a, *y = *(Var *const *)b;
    return y->weight - x->weight;
}

void alloc_registers(Function *fn) {
    ncands = 0;
    for (int i = 0; i < fn->nparams; i++) {
        fn->params[i]->weight = 1; /* the prologue move counts as a use */
        add_cand(fn->params[i]);
    }
    walk(fn->body->children, 0);
    qsort(cands, ncands, sizeof(Var *), by_weight);
    fn->nsaved = 0;
    for (int i = 0; i < ncands && i < NREGS; i++) cands[i]->reg = ++fn->nsaved;
    relayout_frame(fn);
}
