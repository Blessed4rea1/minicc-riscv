/*
 * RISC-V RV64IM code generator (LP64 ABI, GNU assembler syntax).
 *
 * Expression results are produced in a0. At -O1, scalar locals and parameters
 * that won a register (see regalloc.c) live in callee-saved registers s1..s11
 * and are used directly as instruction operands; leaf operands (constants and
 * variables) are loaded straight into a scratch register; everything else is
 * evaluated into a0 with intermediate values parked on the machine stack.
 *
 * Ints are 32-bit and kept sign-extended in 64-bit registers, so the *W
 * instructions (addw, mulw, divw, ...) give exact C int semantics while
 * comparisons and branches can use full-width registers.
 *
 * Frame layout (s0 = value of sp on entry):
 *     s0 -  8                 saved ra
 *     s0 - 16                 saved s0
 *     s0 - 16 - k             parameters and locals kept in memory (8-byte slots;
 *                             arrays packed as 4-byte ints)
 *     below the locals        saved callee-saved registers s1..s<nsaved>
 */
#include "minicc.h"

#include <stdarg.h>
#include <string.h>

static FILE *out;
static Function *cur_fn;
static int label_seq;
static const char *argreg[] = {"a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"};
static const char *sreg[] = {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11"};
static bool opt;  /* -O1 code generation (registers, immediates, branch fusion) */
static int depth; /* 8-byte words currently pushed for temporaries */

static int break_stack[256], cont_stack[256], loop_sp;

static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("    ", out);
    vfprintf(out, fmt, ap);
    fputc('\n', out);
    va_end(ap);
}

static void label(int n) { fprintf(out, ".L%d:\n", n); }
static int new_label(void) { return ++label_seq; }

static bool fits12(long v) { return v >= -2048 && v <= 2047; }

static void push(void) {
    emit("addi sp, sp, -8");
    emit("sd a0, 0(sp)");
    depth++;
}

static void pop(const char *reg) {
    emit("ld %s, 0(sp)", reg);
    emit("addi sp, sp, 8");
    depth--;
}

/* Load/store at s0+off, falling back to t1 for offsets beyond 12 bits. */
static void s0_mem(const char *op, const char *reg, int off) {
    if (fits12(off)) {
        emit("%s %s, %d(s0)", op, reg, off);
    } else {
        emit("li t1, %d", off);
        emit("add t1, s0, t1");
        emit("%s %s, 0(t1)", op, reg);
    }
}

static void s0_addr(const char *reg, int off) {
    if (fits12(off)) {
        emit("addi %s, s0, %d", reg, off);
    } else {
        emit("li %s, %d", reg, off);
        emit("add %s, s0, %s", reg, reg);
    }
}

static void gen_expr(Node *n);
static void gen_binary(Node *n, const char *rd);
static bool is_binary(NodeKind k);

static bool is_scalar_var(Node *n) { return n->kind == ND_VAR && n->var->type.kind == TY_INT; }
static bool is_leaf(Node *n) { return opt && (n->kind == ND_NUM || is_scalar_var(n)); }
static const char *home(Var *v) { return v->reg ? sreg[v->reg] : NULL; }

/* The register that already holds n's value without emitting any code, or NULL:
   a register-allocated scalar, or x0 for the constant 0. */
static const char *reg_of(Node *n) {
    if (!opt) return NULL;
    if (n->kind == ND_NUM && n->value == 0) return "zero";
    if (is_scalar_var(n) && n->var->reg) return home(n->var);
    return NULL;
}

/* Load a leaf operand (constant or scalar variable) into reg. */
static void gen_leaf(Node *n, const char *reg) {
    if (n->kind == ND_NUM) emit("li %s, %ld", reg, n->value);
    else if (n->var->reg) emit("mv %s, %s", reg, home(n->var));
    else if (n->var->is_global) {
        emit("la %s, g_%s", reg, n->var->name);
        emit("lw %s, 0(%s)", reg, reg);
    } else s0_mem("lw", reg, n->var->offset);
}

/* Evaluate n into reg (which must not be needed by the evaluation itself). */
static void gen_into(Node *n, const char *reg) {
    if (is_leaf(n)) {
        gen_leaf(n, reg);
        return;
    }
    if (opt && is_binary(n->kind)) { /* write the result straight into reg */
        gen_binary(n, reg);
        return;
    }
    gen_expr(n);
    if (strcmp(reg, "a0")) emit("mv %s, a0", reg);
}

/* Address of the first element of an array variable (or array parameter) into reg. */
static void gen_array_base(Node *n, const char *reg) {
    Var *v = n->var;
    if (v->is_global) emit("la %s, g_%s", reg, v->name);
    else if (v->reg) emit("mv %s, %s", reg, home(v));
    else if (v->type.kind == TY_PTR) s0_mem("ld", reg, v->offset);
    else s0_addr(reg, v->offset);
}

/* Compute the address of an lvalue into a0 (never called for register variables). */
static void gen_addr(Node *n) {
    if (n->kind == ND_VAR) {
        if (n->var->reg) fatal("internal error: address of register variable '%s'", n->var->name);
        if (n->var->is_global) emit("la a0, g_%s", n->var->name);
        else s0_addr("a0", n->var->offset);
        return;
    }
    /* ND_INDEX */
    if (opt && n->rhs->kind == ND_NUM && fits12(n->rhs->value * 4)) {
        gen_array_base(n->lhs, "a0");
        if (n->rhs->value) emit("addi a0, a0, %ld", n->rhs->value * 4);
        return;
    }
    const char *idx = reg_of(n->rhs);
    if (!idx) {
        gen_expr(n->rhs);
        idx = "a0";
    }
    emit("slli a1, %s, 2", idx);
    if (n->lhs->var->reg) {
        emit("add a0, %s, a1", home(n->lhs->var));
    } else {
        gen_array_base(n->lhs, "a0"); /* clobbers only a0 (and t1 for huge frames) */
        emit("add a0, a0, a1");
    }
}

/* rd = rs1 OP rs2 for every binary integer operator. */
static void emit_op(NodeKind k, const char *rd, const char *rs1, const char *rs2) {
    switch (k) {
    case ND_ADD: emit("addw %s, %s, %s", rd, rs1, rs2); return;
    case ND_SUB: emit("subw %s, %s, %s", rd, rs1, rs2); return;
    case ND_MUL: emit("mulw %s, %s, %s", rd, rs1, rs2); return;
    case ND_DIV: emit("divw %s, %s, %s", rd, rs1, rs2); return;
    case ND_MOD: emit("remw %s, %s, %s", rd, rs1, rs2); return;
    case ND_SHL: emit("sllw %s, %s, %s", rd, rs1, rs2); return;
    case ND_SHR: emit("sraw %s, %s, %s", rd, rs1, rs2); return;
    case ND_BITAND: emit("and %s, %s, %s", rd, rs1, rs2); return;
    case ND_BITOR: emit("or %s, %s, %s", rd, rs1, rs2); return;
    case ND_BITXOR: emit("xor %s, %s, %s", rd, rs1, rs2); return;
    case ND_LT: emit("slt %s, %s, %s", rd, rs1, rs2); return;
    case ND_GT: emit("slt %s, %s, %s", rd, rs2, rs1); return;
    case ND_LE: emit("slt %s, %s, %s", rd, rs2, rs1); emit("xori %s, %s, 1", rd, rd); return;
    case ND_GE: emit("slt %s, %s, %s", rd, rs1, rs2); emit("xori %s, %s, 1", rd, rd); return;
    case ND_EQ: emit("sub %s, %s, %s", rd, rs1, rs2); emit("seqz %s, %s", rd, rd); return;
    case ND_NE: emit("sub %s, %s, %s", rd, rs1, rs2); emit("snez %s, %s", rd, rd); return;
    default: fatal("internal error: emit_op on node kind %d", k);
    }
}

/* Immediate forms of "rd = rs OP imm"; returns false if no single instruction fits. */
static bool emit_op_imm(NodeKind k, const char *rd, const char *rs, long imm) {
    if (!opt) return false;
    switch (k) {
    case ND_ADD: if (!fits12(imm)) return false; emit("addiw %s, %s, %ld", rd, rs, imm); return true;
    case ND_SUB: if (!fits12(-imm)) return false; emit("addiw %s, %s, %ld", rd, rs, -imm); return true;
    case ND_BITAND: if (!fits12(imm)) return false; emit("andi %s, %s, %ld", rd, rs, imm); return true;
    case ND_BITOR: if (!fits12(imm)) return false; emit("ori %s, %s, %ld", rd, rs, imm); return true;
    case ND_BITXOR: if (!fits12(imm)) return false; emit("xori %s, %s, %ld", rd, rs, imm); return true;
    case ND_SHL: emit("slliw %s, %s, %ld", rd, rs, imm & 31); return true;
    case ND_SHR: emit("sraiw %s, %s, %ld", rd, rs, imm & 31); return true;
    case ND_LT: if (!fits12(imm)) return false; emit("slti %s, %s, %ld", rd, rs, imm); return true;
    case ND_MUL: /* strength reduction: x * 2^k -> x << k */
        if (imm > 0 && (imm & (imm - 1)) == 0) {
            emit("slliw %s, %s, %d", rd, rs, __builtin_ctzl(imm));
            return true;
        }
        return false;
    case ND_DIV: case ND_MOD: {
        /* Signed division by 2^k without divw: bias negative dividends by 2^k - 1 so the
           arithmetic shift rounds toward zero, as C requires. */
        if (imm <= 1 || (imm & (imm - 1)) != 0) return false;
        int kk = __builtin_ctzl(imm);
        if (k == ND_MOD && kk > 11) return false; /* -(2^k) must fit andi's immediate */
        emit("sraiw t0, %s, 31", rs);
        emit("srliw t0, t0, %d", 32 - kk);
        emit("addw t0, %s, t0", rs);
        if (k == ND_DIV) {
            emit("sraiw %s, t0, %d", rd, kk);
        } else {
            emit("andi t0, t0, %ld", -imm);
            emit("subw %s, %s, t0", rd, rs);
        }
        return true;
    }
    default: return false;
    }
}

/* Evaluate both operands of a binary operator; *rl and *rr name the registers
   holding them afterwards (scratch a0/a1, a home register s1..s11, or zero). */
static void gen_operands(Node *lhs, Node *rhs, const char **rl, const char **rr) {
    const char *r;
    if ((r = reg_of(rhs))) {
        *rr = r;
        if (!(*rl = reg_of(lhs))) {
            gen_expr(lhs);
            *rl = "a0";
        }
    } else if (is_leaf(rhs)) {
        if (!(*rl = reg_of(lhs))) {
            gen_expr(lhs);
            *rl = "a0";
        }
        gen_leaf(rhs, "a1");
        *rr = "a1";
    } else if (is_leaf(lhs)) {
        /* lhs is side-effect free, so evaluating rhs first is unobservable */
        gen_expr(rhs);
        *rr = "a0";
        if (!(*rl = reg_of(lhs))) {
            gen_leaf(lhs, "a1");
            *rl = "a1";
        }
    } else {
        gen_expr(lhs);
        push();
        gen_expr(rhs);
        pop("a1");
        *rl = "a1";
        *rr = "a0";
    }
}

/* ------------------------------------------------------------ calls */

/* Can this argument be loaded straight into its argument register at the call site? */
static bool simple_arg(Node *a) {
    return opt && (a->kind == ND_STR || a->kind == ND_NUM || a->kind == ND_VAR);
}

static void load_simple_arg(Node *a, const char *reg) {
    if (a->kind == ND_STR) emit("la %s, .Lstr%d", reg, a->str_id);
    else if (a->type.kind == TY_ARRAY || a->type.kind == TY_PTR) gen_array_base(a, reg);
    else gen_leaf(a, reg);
}

static void gen_call(Node *n) {
    Node *args[8];
    int argc = 0;
    for (Node *a = n->children; a; a = a->next) args[argc++] = a;

    /* Complex arguments are evaluated left to right and parked on the stack, except the
       last one, which goes straight to its register; simple ones (constants, variables,
       strings) are loaded directly afterwards. */
    int last = -1;
    for (int i = 0; i < argc; i++)
        if (!simple_arg(args[i])) last = i;
    for (int i = 0; i < argc; i++) {
        if (simple_arg(args[i])) continue;
        if (args[i]->kind == ND_STR) emit("la a0, .Lstr%d", args[i]->str_id);
        else if (args[i]->type.kind == TY_ARRAY || args[i]->type.kind == TY_PTR) gen_array_base(args[i], "a0");
        else gen_expr(args[i]);
        if (i == last) {
            if (i) emit("mv %s, a0", argreg[i]);
        } else {
            push();
        }
    }
    for (int i = last - 1; i >= 0; i--)
        if (!simple_arg(args[i])) pop(argreg[i]);
    for (int i = 0; i < argc; i++)
        if (simple_arg(args[i])) load_simple_arg(args[i], argreg[i]);

    bool pad = depth % 2 != 0; /* keep sp 16-byte aligned at calls, per the psABI */
    if (pad) emit("addi sp, sp, -8");
    bool builtin = !strcmp(n->name, "print_int") || !strcmp(n->name, "print_char") || !strcmp(n->name, "print_str");
    if (builtin) emit("call %s", n->name);
    else emit("call f_%s", n->name);
    if (pad) emit("addi sp, sp, 8");
}

/* ------------------------------------------------------------ side effects */

/* `used` is false when the expression's value is discarded (expression statements,
   for-loop steps), which lets register updates skip the copy into a0. */
static void gen_incdec(Node *n, bool used) {
    int delta = (n->kind == ND_PREINC || n->kind == ND_POSTINC) ? 1 : -1;
    bool post = n->kind == ND_POSTINC || n->kind == ND_POSTDEC;
    Var *v = n->lhs->kind == ND_VAR ? n->lhs->var : NULL;
    if (v && v->reg) {
        const char *r = home(v);
        if (used && post) emit("mv a0, %s", r);
        emit("addiw %s, %s, %d", r, r, delta);
        if (used && !post) emit("mv a0, %s", r);
        return;
    }
    if (opt && v && !v->is_global) {
        s0_mem("lw", "a0", v->offset);
        emit("addiw t0, a0, %d", delta);
        s0_mem("sw", "t0", v->offset);
    } else {
        gen_addr(n->lhs);
        emit("mv a1, a0");
        emit("lw a0, 0(a1)");
        emit("addiw t0, a0, %d", delta);
        emit("sw t0, 0(a1)");
    }
    if (!post) emit("mv a0, t0");
}

static void gen_assign(Node *n, bool used) {
    Node *lhs = n->lhs;
    Var *v = lhs->kind == ND_VAR ? lhs->var : NULL;

    if (v && v->reg) {
        const char *r = home(v);
        if (!n->compound_op) {
            gen_into(n->rhs, r);
        } else if (n->rhs->kind == ND_NUM && emit_op_imm(n->compound_op, r, r, n->rhs->value)) {
            /* e.g. i += 1  ->  addiw s1, s1, 1 */
        } else {
            const char *rr = reg_of(n->rhs);
            if (!rr) {
                gen_expr(n->rhs);
                rr = "a0";
            }
            emit_op(n->compound_op, r, r, rr);
        }
        if (used) emit("mv a0, %s", r);
        return;
    }

    bool fast = opt && v && !v->is_global;
    if (!n->compound_op) {
        gen_expr(n->rhs);
        if (fast) {
            s0_mem("sw", "a0", v->offset);
            return;
        }
        push();
        gen_addr(lhs);
        pop("a1");
        emit("sw a1, 0(a0)");
        emit("mv a0, a1");
        return;
    }

    /* compound: lhs OP= rhs, lhs address computed once */
    gen_expr(n->rhs);
    if (fast) {
        emit("mv a1, a0");
        s0_mem("lw", "a0", v->offset);
        emit_op(n->compound_op, "a0", "a0", "a1");
        s0_mem("sw", "a0", v->offset);
        return;
    }
    push();
    gen_addr(lhs);
    pop("a1");
    emit("lw t0, 0(a0)");
    emit_op(n->compound_op, "t0", "t0", "a1");
    emit("sw t0, 0(a0)");
    emit("mv a0, t0");
}

/* Evaluate an expression only for its side effects. */
static void gen_effect(Node *n) {
    switch (n->kind) {
    case ND_ASSIGN: gen_assign(n, false); return;
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC: gen_incdec(n, false); return;
    default: gen_expr(n);
    }
}

/* ------------------------------------------------------------ branches */

/* Branch to `target` when the condition is false, using compare-and-branch where possible. */
static void gen_branch_false(Node *c, int target) {
    if (!opt) {
        gen_expr(c);
        emit("beqz a0, .L%d", target);
        return;
    }
    switch (c->kind) {
    case ND_NOT: {
        const char *r = reg_of(c->lhs);
        if (!r) {
            gen_expr(c->lhs);
            r = "a0";
        }
        emit("bnez %s, .L%d", r, target); /* !x is false when x is true */
        return;
    }
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE: {
        const char *l, *r;
        gen_operands(c->lhs, c->rhs, &l, &r);
        switch (c->kind) {
        case ND_EQ: emit("bne %s, %s, .L%d", l, r, target); break;
        case ND_NE: emit("beq %s, %s, .L%d", l, r, target); break;
        case ND_LT: emit("bge %s, %s, .L%d", l, r, target); break;
        case ND_LE: emit("blt %s, %s, .L%d", r, l, target); break;
        case ND_GT: emit("bge %s, %s, .L%d", r, l, target); break;
        case ND_GE: emit("blt %s, %s, .L%d", l, r, target); break;
        default: break;
        }
        return;
    }
    case ND_LOGAND:
        gen_branch_false(c->lhs, target);
        gen_branch_false(c->rhs, target);
        return;
    case ND_LOGOR: {
        int l_true = new_label();
        /* lhs true -> whole condition true; otherwise the condition is rhs */
        const char *r = reg_of(c->lhs);
        if (!r) {
            gen_expr(c->lhs);
            r = "a0";
        }
        emit("bnez %s, .L%d", r, l_true);
        gen_branch_false(c->rhs, target);
        label(l_true);
        return;
    }
    default: {
        const char *r = reg_of(c);
        if (!r) {
            gen_expr(c);
            r = "a0";
        }
        emit("beqz %s, .L%d", r, target);
    }
    }
}

/* ------------------------------------------------------------ expressions */

static void gen_expr(Node *n) {
    switch (n->kind) {
    case ND_NUM:
        emit("li a0, %ld", n->value);
        return;
    case ND_VAR:
        gen_leaf(n, "a0");
        return;
    case ND_INDEX:
        gen_addr(n);
        emit("lw a0, 0(a0)");
        return;
    case ND_CALL:
        gen_call(n);
        return;
    case ND_NEG: case ND_NOT: case ND_BITNOT: {
        const char *r = reg_of(n->lhs);
        if (!r) {
            gen_expr(n->lhs);
            r = "a0";
        }
        emit(n->kind == ND_NEG ? "negw a0, %s" : n->kind == ND_NOT ? "seqz a0, %s" : "not a0, %s", r);
        return;
    }
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC:
        gen_incdec(n, true);
        return;
    case ND_ASSIGN:
        gen_assign(n, true);
        return;
    case ND_LOGAND: case ND_LOGOR: {
        int l_short = new_label(), l_end = new_label();
        gen_expr(n->lhs);
        emit("%s a0, .L%d", n->kind == ND_LOGAND ? "beqz" : "bnez", l_short);
        gen_expr(n->rhs);
        emit("snez a0, a0");
        emit("j .L%d", l_end);
        label(l_short);
        emit("li a0, %d", n->kind == ND_LOGAND ? 0 : 1);
        label(l_end);
        return;
    }
    case ND_COND: {
        int l_else = new_label(), l_end = new_label();
        gen_branch_false(n->cond, l_else);
        gen_expr(n->then);
        emit("j .L%d", l_end);
        label(l_else);
        gen_expr(n->els);
        label(l_end);
        return;
    }
    default:
        break;
    }

    gen_binary(n, "a0");
}

static bool is_binary(NodeKind k) {
    return (k >= ND_ADD && k <= ND_GE);
}

/* Binary operator with its result written to rd (a0 or a home register). */
static void gen_binary(Node *n, const char *rd) {
    if (opt && n->rhs->kind == ND_NUM) {
        const char *src = reg_of(n->lhs);
        if (!src) {
            gen_expr(n->lhs);
            src = "a0";
        }
        if (emit_op_imm(n->kind, rd, src, n->rhs->value)) return;
        emit("li a1, %ld", n->rhs->value);
        emit_op(n->kind, rd, src, "a1");
        return;
    }
    if (!opt) {
        gen_expr(n->lhs);
        push();
        gen_expr(n->rhs);
        pop("a1");
        emit_op(n->kind, rd, "a1", "a0");
        return;
    }
    const char *l, *r;
    gen_operands(n->lhs, n->rhs, &l, &r);
    emit_op(n->kind, rd, l, r);
}

/* ------------------------------------------------------------ statements */

static void gen_stmt(Node *n) {
    switch (n->kind) {
    case ND_EXPR_STMT:
        fprintf(out, "    # line %d\n", n->loc.line);
        gen_effect(n->lhs);
        return;
    case ND_DECL:
        if (n->init) {
            fprintf(out, "    # line %d: int %s = ...\n", n->loc.line, n->name);
            if (n->var->reg) {
                gen_into(n->init, home(n->var));
            } else {
                gen_expr(n->init);
                s0_mem("sw", "a0", n->var->offset);
            }
        }
        return;
    case ND_BLOCK:
        for (Node *s = n->children; s; s = s->next) gen_stmt(s);
        return;
    case ND_IF: {
        fprintf(out, "    # line %d: if\n", n->loc.line);
        int l_else = new_label(), l_end = new_label();
        gen_branch_false(n->cond, l_else);
        gen_stmt(n->then);
        if (n->els) emit("j .L%d", l_end);
        label(l_else);
        if (n->els) {
            gen_stmt(n->els);
            label(l_end);
        }
        return;
    }
    case ND_WHILE: {
        fprintf(out, "    # line %d: while\n", n->loc.line);
        int l_begin = new_label(), l_end = new_label();
        label(l_begin);
        gen_branch_false(n->cond, l_end);
        break_stack[loop_sp] = l_end;
        cont_stack[loop_sp++] = l_begin;
        gen_stmt(n->body);
        loop_sp--;
        emit("j .L%d", l_begin);
        label(l_end);
        return;
    }
    case ND_FOR: {
        fprintf(out, "    # line %d: for\n", n->loc.line);
        int l_begin = new_label(), l_cont = new_label(), l_end = new_label();
        if (n->init) gen_stmt(n->init);
        label(l_begin);
        if (n->cond) gen_branch_false(n->cond, l_end);
        break_stack[loop_sp] = l_end;
        cont_stack[loop_sp++] = l_cont;
        gen_stmt(n->body);
        loop_sp--;
        label(l_cont);
        if (n->step) gen_effect(n->step);
        emit("j .L%d", l_begin);
        label(l_end);
        return;
    }
    case ND_RETURN:
        fprintf(out, "    # line %d: return\n", n->loc.line);
        if (n->lhs) gen_into(n->lhs, "a0");
        emit("j .L.return.%s", cur_fn->name);
        return;
    case ND_BREAK:
        emit("j .L%d", break_stack[loop_sp - 1]);
        return;
    case ND_CONTINUE:
        emit("j .L%d", cont_stack[loop_sp - 1]);
        return;
    case ND_EMPTY:
        return;
    default:
        fatal("internal error: unexpected statement kind %d", n->kind);
    }
}

static void gen_function(Function *fn) {
    cur_fn = fn;
    depth = 0;
    loop_sp = 0;
    fn->nsaved = 0;
    if (opt) alloc_registers(fn);

    /* callee-saved register save area sits below the locals */
    int save_base = -(16 + fn->frame_size);
    int frame = fn->frame_size + ((fn->nsaved * 8 + 15) & ~15);

    fprintf(out, "\n    .text\n    .align 2\n    .globl f_%s\n    .type f_%s, @function\n", fn->name, fn->name);
    fprintf(out, "# %s %s(", fn->ret.kind == TY_VOID ? "void" : "int", fn->name);
    for (int i = 0; i < fn->nparams; i++)
        fprintf(out, "%sint %s%s", i ? ", " : "", fn->params[i]->name, fn->params[i]->type.kind == TY_PTR ? "[]" : "");
    fprintf(out, ")  frame=%d bytes\n", frame + 16);
    if (fn->nsaved) {
        fprintf(out, "# registers:");
        for (int i = 0; i < fn->nparams; i++)
            if (fn->params[i]->reg) fprintf(out, " %s=%s", fn->params[i]->name, home(fn->params[i]));
        fprintf(out, "  (%d callee-saved register%s in use)\n", fn->nsaved, fn->nsaved == 1 ? "" : "s");
    }
    fprintf(out, "f_%s:\n", fn->name);
    emit("addi sp, sp, -16");
    emit("sd ra, 8(sp)");
    emit("sd s0, 0(sp)");
    emit("addi s0, sp, 16");
    if (frame) {
        if (fits12(frame)) {
            emit("addi sp, sp, -%d", frame);
        } else {
            emit("li t0, %d", frame);
            emit("sub sp, sp, t0");
        }
    }
    for (int i = 1; i <= fn->nsaved; i++) s0_mem("sd", sreg[i], save_base - 8 * i);
    for (int i = 0; i < fn->nparams; i++) {
        Var *p = fn->params[i];
        if (p->reg) emit("mv %s, %s", home(p), argreg[i]);
        else s0_mem(p->type.kind == TY_PTR ? "sd" : "sw", argreg[i], p->offset);
    }
    bool ends_in_return = false;
    for (Node *s = fn->body->children; s; s = s->next) {
        if (!s->next && s->kind == ND_RETURN) { /* final return falls through to the epilogue */
            fprintf(out, "    # line %d: return\n", s->loc.line);
            if (s->lhs) gen_into(s->lhs, "a0");
            ends_in_return = true;
        } else {
            gen_stmt(s);
        }
    }
    if (!ends_in_return) emit("li a0, 0"); /* falling off the end returns 0 (well-defined for main) */
    fprintf(out, ".L.return.%s:\n", fn->name);
    for (int i = 1; i <= fn->nsaved; i++) s0_mem("ld", sreg[i], save_base - 8 * i);
    emit("addi sp, s0, -16");
    emit("ld ra, 8(sp)");
    emit("ld s0, 0(sp)");
    emit("addi sp, sp, 16");
    emit("ret");
    fprintf(out, "    .size f_%s, .-f_%s\n", fn->name, fn->name);
}

static void emit_string(const StrLit *s) {
    fputs("    .byte ", out);
    for (int i = 0; i < s->len; i++) fprintf(out, "%d,", (unsigned char)s->data[i]);
    fputs("0\n", out);
}

void codegen(Program *prog, FILE *o, bool optimize) {
    out = o;
    opt = optimize;
    label_seq = 0;
    fprintf(out, "# Generated by minicc (MiniC -> RISC-V RV64IM)\n");
    fprintf(out, "    .option nopic\n    .attribute arch, \"rv64im\"\n");

    bool any_data = false, any_bss = false;
    for (int i = 0; i < prog->nglobals; i++) {
        Var *g = prog->globals[i];
        if (g->type.kind == TY_INT && g->init_value) {
            if (!any_data) fprintf(out, "\n    .data\n");
            any_data = true;
            fprintf(out, "    .align 2\ng_%s:\n    .word %ld\n", g->name, g->init_value);
        }
    }
    for (int i = 0; i < prog->nglobals; i++) {
        Var *g = prog->globals[i];
        if (g->type.kind == TY_ARRAY || !g->init_value) {
            if (!any_bss) fprintf(out, "\n    .bss\n");
            any_bss = true;
            int size = g->type.kind == TY_ARRAY ? g->type.array_len * 4 : 4;
            fprintf(out, "    .align 3\ng_%s:\n    .zero %d\n", g->name, size);
        }
    }
    if (prog->nstrings) {
        fprintf(out, "\n    .section .rodata\n");
        for (int i = 0; i < prog->nstrings; i++) {
            fprintf(out, ".Lstr%d:\n", i);
            emit_string(&prog->strings[i]);
        }
    }

    for (Function *f = prog->funcs; f; f = f->next)
        if (!f->is_builtin) gen_function(f);
}
