// Nested loops, break/continue, dangling else, early return, scopes and shadowing.
int classify(int n) {
    if (n < 0) return -1;
    else if (n == 0) return 0;
    else if (n < 10) return 1;
    return 2;
}

int main() {
    for (int i = -2; i <= 12; i += 3) { print_int(classify(i)); print_char(' '); }
    print_char('\n');

    int total = 0;
    for (int i = 0; i < 10; i++) {
        if (i == 7) break;
        if (i % 2) continue;
        for (int j = 0; ; j++) {
            if (j > i) break;
            total += j;
        }
    }
    print_int(total); print_char('\n');

    int n = 0;
    while (1) {
        n++;
        if (n < 5) continue;
        if (n >= 8) break;
    }
    print_int(n); print_char('\n');

    int x = 1;
    {
        int x = 2;
        { int x = 3; print_int(x); }
        print_int(x);
    }
    print_int(x); print_char('\n');

    if (x) if (0) print_str("wrong"); else print_str("dangling-else-ok\n");

    int k = 0;
    for (;;) { if (++k == 3) break; }
    print_int(k); print_char('\n');

    int a = 0;
    if (a != 0 && 10 / a > 1) print_str("no short circuit!\n");
    if (a == 0 || 10 / a > 1) print_str("short circuit ok\n");
    return 0;
}
