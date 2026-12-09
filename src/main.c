#include "minicc.h"

#include <stdlib.h>
#include <string.h>

static void usage(FILE *f) {
    fprintf(f,
            "usage: minicc [options] <file.mc>\n"
            "\n"
            "Compiles MiniC to RISC-V RV64IM assembly.\n"
            "\n"
            "options:\n"
            "  -o <file>     write assembly to <file> (default: stdout)\n"
            "  -O0           naive code: no constant folding, no peephole code generation\n"
            "  -O1           optimize (default)\n"
            "  --tokens      print the token stream and exit\n"
            "  --ast         print the checked (and folded) AST and exit\n"
            "  --stats       print compilation statistics to stderr\n"
            "  -h, --help    show this help\n");
}

static char *read_file(const char *path) {
    FILE *f = strcmp(path, "-") ? fopen(path, "rb") : stdin;
    if (!f) fatal("cannot open '%s'", path);
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    size_t n;
    while ((n = fread(buf + len, 1, cap - len - 1, f)) > 0) {
        len += n;
        if (cap - len < 2) buf = realloc(buf, cap *= 2);
    }
    buf[len] = '\0';
    if (f != stdin) fclose(f);
    return buf;
}

int main(int argc, char **argv) {
    const char *input = NULL, *output = NULL;
    bool tokens = false, ast = false, stats = false, optimize = true;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o")) {
            if (++i == argc) fatal("-o requires an argument");
            output = argv[i];
        } else if (!strcmp(argv[i], "-O0")) optimize = false;
        else if (!strcmp(argv[i], "-O1")) optimize = true;
        else if (!strcmp(argv[i], "--tokens")) tokens = true;
        else if (!strcmp(argv[i], "--ast")) ast = true;
        else if (!strcmp(argv[i], "--stats")) stats = true;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            usage(stdout);
            return 0;
        } else if (argv[i][0] == '-' && argv[i][1]) {
            usage(stderr);
            fatal("unknown option '%s'", argv[i]);
        } else {
            if (input) fatal("only one input file may be given");
            input = argv[i];
        }
    }
    if (!input) {
        usage(stderr);
        return 1;
    }

    char *src = read_file(input);
    diag_init(input, src);

    Token *toks = tokenize(src);
    if (tokens) {
        for (Token *t = toks; t; t = t->next)
            printf("%d:%d\t%-8s %.*s\n", t->loc.line, t->loc.col, tok_kind_name(t->kind), t->len, t->text);
        return 0;
    }

    Program *prog = parse(toks);
    sema(prog);
    int folds = optimize ? fold_constants(prog) : 0;

    if (ast) {
        dump_ast(prog, stdout);
        return 0;
    }

    FILE *out = stdout;
    if (output && !(out = fopen(output, "w"))) fatal("cannot write '%s'", output);
    codegen(prog, out, optimize);
    if (out != stdout) fclose(out);

    if (stats) {
        int ntok = 0, nfn = 0;
        for (Token *t = toks; t; t = t->next) ntok++;
        for (Function *f = prog->funcs; f; f = f->next) nfn += !f->is_builtin;
        fprintf(stderr, "minicc: %d tokens, %d functions, %d globals, %d constant folds\n", ntok, nfn,
                prog->nglobals, folds);
    }
    return 0;
}
