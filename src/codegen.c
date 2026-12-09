/*
 * RISC-V RV64IM code generator (LP64 ABI, GNU assembler syntax).
 *
 * Expression results live in a0. Intermediate values go on the machine stack,
 * except where an operand is a "leaf" (constant or scalar variable) which is
 * loaded straight into a1. Ints are 32-bit and kept sign-extended in 64-bit
 * registers, so the *W instructions (addw, mulw, divw, ...) give exact C int
 * semantics while comparisons and branches can use full-width registers.
 *
 * Frame layout (s0 = value of sp on entry):
 *     s0 -  8 : saved ra
 *     s0 - 16 : saved s0
 *     s0 - 16 - k : parameters, then locals (8-byte slots; arrays packed as 4-byte ints)
 */
#include "minicc.h"

#include <stdarg.h>
#include <string.h>

static FILE *out;
static Function *cur_fn;
static int label_seq;
static const char *argreg[] = {"a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"};
static bool opt;  /* peephole-level code generation improvements enabled */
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

static bool is_scalar_var(Node *n) { return n->kind == ND_VAR && n->var->type.kind == TY_INT; }
static bool is_leaf(Node *n) { return opt && (n->kind == ND_NUM || is_scalar_var(n)); }

/* Load a leaf operand directly into reg without touching the stack. */
static void gen_leaf(Node *n, const char *reg) {
    if (n->kind == ND_NUM) {
        emit("li %s, %ld", reg, n->value);
    } else if (n->var->is_global) {
        emit("la %s, g_%s", reg, n->var->name);
        emit("lw %s, 0(%s)", reg, reg);
    } else {
        s0_mem("lw", reg, n->var->offset);
    }
}

/* Address of the first element of an array variable (or array parameter). */
static void gen_array_base(Node *n) {
    Var *v = n->var;
    if (v->is_global) emit("la a0, g_%s", v->name);
    else if (v->type.kind == TY_PTR) s0_mem("ld", "a0", v->offset);
    else s0_addr("a0", v->offset);
}

/* Compute the address of an lvalue into a0. */
static void gen_addr(Node *n) {
    if (n->kind == ND_VAR) {
        if (n->var->is_global) emit("la a0, g_%s", n->var->name);
        else s0_addr("a0", n->var->offset);
        return;
    }
    /* ND_INDEX */
    if (opt && n->rhs->kind == ND_NUM && fits12(n->rhs->value * 4)) {
        gen_array_base(n->lhs);
        if (n->rhs->value) emit("addi a0, a0, %ld", n->rhs->value * 4);
        return;
    }
    gen_expr(n->rhs);
    emit("mv a1, a0");
    gen_array_base(n->lhs); /* clobbers only a0 (and t1 for huge frames) */
    emit("slli a1, a1, 2");
    emit("add a0, a0, a1");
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

/* Immediate forms for "a0 = a0 OP imm" when the right operand is a small constant. */
static bool emit_op_imm(NodeKind k, long imm) {
    if (!opt) return false;
    switch (k) {
    case ND_ADD: if (!fits12(imm)) return false; emit("addiw a0, a0, %ld", imm); return true;
    case ND_SUB: if (!fits12(-imm)) return false; emit("addiw a0, a0, %ld", -imm); return true;
    case ND_BITAND: if (!fits12(imm)) return false; emit("andi a0, a0, %ld", imm); return true;
    case ND_BITOR: if (!fits12(imm)) return false; emit("ori a0, a0, %ld", imm); return true;
    case ND_BITXOR: if (!fits12(imm)) return false; emit("xori a0, a0, %ld", imm); return true;
    case ND_SHL: emit("slliw a0, a0, %ld", imm & 31); return true;
    case ND_SHR: emit("sraiw a0, a0, %ld", imm & 31); return true;
    case ND_LT: if (!fits12(imm)) return false; emit("slti a0, a0, %ld", imm); return true;
    case ND_MUL: /* strength reduction: x * 2^k -> x << k */
        if (imm > 0 && (imm & (imm - 1)) == 0) {
            int sh = __builtin_ctzl(imm);
            emit("slliw a0, a0, %d", sh);
            return true;
        }
        return false;
    default: return false;
    }
}

/* Evaluate lhs into a1 and rhs into a0. */
static void gen_operands(Node *lhs, Node *rhs) {
    if (is_leaf(rhs)) {
        gen_expr(lhs);
        emit("mv a1, a0");
        gen_leaf(rhs, "a0");
        return;
    }
    gen_expr(lhs);
    push();
    gen_expr(rhs);
    pop("a1");
}

static void gen_arg(Node *a) {
    if (a->kind == ND_STR) emit("la a0, .Lstr%d", a->str_id);
    else if (a->type.kind == TY_ARRAY || a->type.kind == TY_PTR) gen_array_base(a);
    else gen_expr(a);
}

static void gen_call(Node *n) {
    int argc = 0;
    for (Node *a = n->children; a; a = a->next) argc++;
    /* Arguments are evaluated left to right; all but the last are parked on the stack. */
    int i = 0;
    for (Node *a = n->children; a; a = a->next, i++) {
        gen_arg(a);
        if (i < argc - 1) push();
    }
    if (argc > 1) emit("mv %s, a0", argreg[argc - 1]);
    for (int j = argc - 2; j >= 0; j--) pop(argreg[j]);
    bool pad = depth % 2 != 0; /* keep sp 16-byte aligned at calls, per the psABI */
    if (pad) emit("addi sp, sp, -8");
    bool builtin = !strcmp(n->name, "print_int") || !strcmp(n->name, "print_char") || !strcmp(n->name, "print_str");
    if (builtin) emit("call %s", n->name);
    else emit("call f_%s", n->name);
    if (pad) emit("addi sp, sp, 8");
}

static void gen_incdec(Node *n) {
    int delta = (n->kind == ND_PREINC || n->kind == ND_POSTINC) ? 1 : -1;
    bool post = n->kind == ND_POSTINC || n->kind == ND_POSTDEC;
    if (opt && is_scalar_var(n->lhs) && !n->lhs->var->is_global) {
        int off = n->lhs->var->offset;
        s0_mem("lw", "a0", off);
        emit("addiw t0, a0, %d", delta);
        s0_mem("sw", "t0", off);
    } else {
        gen_addr(n->lhs);
        emit("mv a1, a0");
        emit("lw a0, 0(a1)");
        emit("addiw t0, a0, %d", delta);
        emit("sw t0, 0(a1)");
    }
    if (!post) emit("mv a0, t0");
}

static void gen_assign(Node *n) {
    Node *lhs = n->lhs;
    bool fast = opt && is_scalar_var(lhs) && !lhs->var->is_global;

    if (!n->compound_op) {
        gen_expr(n->rhs);
        if (fast) {
            s0_mem("sw", "a0", lhs->var->offset);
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
        s0_mem("lw", "a0", lhs->var->offset);
        emit_op(n->compound_op, "a0", "a0", "a1");
        s0_mem("sw", "a0", lhs->var->offset);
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

/* Branch to `target` when the condition is false, using compare-and-branch where possible. */
static void gen_branch_false(Node *c, int target) {
    if (!opt) {
        gen_expr(c);
        emit("beqz a0, .L%d", target);
        return;
    }
    switch (c->kind) {
    case ND_NOT: {
        /* !x is false when x is true */
        gen_expr(c->lhs);
        emit("bnez a0, .L%d", target);
        return;
    }
    case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_GT: case ND_GE: {
        if (c->rhs->kind == ND_NUM && c->rhs->value == 0) {
            gen_expr(c->lhs);
            static const char *ops[] = {[ND_EQ] = "bnez", [ND_NE] = "beqz", [ND_LT] = "bgez",
                                        [ND_LE] = "bgtz", [ND_GT] = "blez", [ND_GE] = "bltz"};
            emit("%s a0, .L%d", ops[c->kind], target);
            return;
        }
        gen_operands(c->lhs, c->rhs); /* a1 = lhs, a0 = rhs */
        switch (c->kind) {
        case ND_EQ: emit("bne a1, a0, .L%d", target); break;
        case ND_NE: emit("beq a1, a0, .L%d", target); break;
        case ND_LT: emit("bge a1, a0, .L%d", target); break;
        case ND_LE: emit("blt a0, a1, .L%d", target); break;
        case ND_GT: emit("bge a0, a1, .L%d", target); break;
        case ND_GE: emit("blt a1, a0, .L%d", target); break;
        default: break;
        }
        return;
    }
    case ND_LOGAND:
        gen_branch_false(c->lhs, target);
        gen_branch_false(c->rhs, target);
        return;
    default:
        gen_expr(c);
        emit("beqz a0, .L%d", target);
    }
}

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
    case ND_NEG:
        gen_expr(n->lhs);
        emit("negw a0, a0");
        return;
    case ND_NOT:
        gen_expr(n->lhs);
        emit("seqz a0, a0");
        return;
    case ND_BITNOT:
        gen_expr(n->lhs);
        emit("not a0, a0");
        return;
    case ND_PREINC: case ND_PREDEC: case ND_POSTINC: case ND_POSTDEC:
        gen_incdec(n);
        return;
    case ND_ASSIGN:
        gen_assign(n);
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

    /* binary operators */
    if (opt && n->rhs->kind == ND_NUM) {
        gen_expr(n->lhs);
        if (emit_op_imm(n->kind, n->rhs->value)) return;
        emit("li a1, %ld", n->rhs->value);
        emit_op(n->kind, "a0", "a0", "a1");
        return;
    }
    gen_operands(n->lhs, n->rhs);
    emit_op(n->kind, "a0", "a1", "a0");
}

/* ------------------------------------------------------------ statements */

static void gen_stmt(Node *n) {
    switch (n->kind) {
    case ND_EXPR_STMT:
        fprintf(out, "    # line %d\n", n->loc.line);
        gen_expr(n->lhs);
        return;
    case ND_DECL:
        if (n->init) {
            fprintf(out, "    # line %d: int %s = ...\n", n->loc.line, n->name);
            gen_expr(n->init);
            s0_mem("sw", "a0", n->var->offset);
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
        if (n->step) gen_expr(n->step);
        emit("j .L%d", l_begin);
        label(l_end);
        return;
    }
    case ND_RETURN:
        fprintf(out, "    # line %d: return\n", n->loc.line);
        if (n->lhs) gen_expr(n->lhs);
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
    fprintf(out, "\n    .text\n    .align 2\n    .globl f_%s\n    .type f_%s, @function\n", fn->name, fn->name);
    fprintf(out, "# %s %s(", fn->ret.kind == TY_VOID ? "void" : "int", fn->name);
    for (int i = 0; i < fn->nparams; i++)
        fprintf(out, "%sint %s%s", i ? ", " : "", fn->params[i]->name, fn->params[i]->type.kind == TY_PTR ? "[]" : "");
    fprintf(out, ")  frame=%d bytes\n", fn->frame_size + 16);
    fprintf(out, "f_%s:\n", fn->name);
    emit("addi sp, sp, -16");
    emit("sd ra, 8(sp)");
    emit("sd s0, 0(sp)");
    emit("addi s0, sp, 16");
    if (fn->frame_size) {
        if (fits12(fn->frame_size)) {
            emit("addi sp, sp, -%d", fn->frame_size);
        } else {
            emit("li t0, %d", fn->frame_size);
            emit("sub sp, sp, t0");
        }
    }
    for (int i = 0; i < fn->nparams; i++)
        s0_mem(fn->params[i]->type.kind == TY_PTR ? "sd" : "sw", argreg[i], fn->params[i]->offset);
    for (Node *s = fn->body->children; s; s = s->next) gen_stmt(s);
    emit("li a0, 0"); /* falling off the end returns 0 (well-defined for main) */
    fprintf(out, ".L.return.%s:\n", fn->name);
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
