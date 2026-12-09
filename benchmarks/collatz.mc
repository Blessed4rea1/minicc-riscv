// Longest Collatz chain below 100,000, ten times (division/modulo by 2, tight loop).
// (Above ~110,000 some chains exceed INT_MAX, so the bound is kept below that.)
int main() {
    int best = 1, best_len = 1;
    for (int rep = 0; rep < 10; rep++)
    for (int i = 1; i < 100000; i++) {
        int n = i, len = 1;
        while (n != 1) {
            if (n % 2 == 0) n = n / 2;
            else n = 3 * n + 1;
            len++;
        }
        if (len > best_len) { best_len = len; best = i; }
    }
    print_int(best); print_char(' '); print_int(best_len); print_char('\n');
    return 0;
}
