// Find the starting value below 100000 with the longest Collatz chain.
int collatz_len(int n) {
    int steps = 1;
    while (n != 1) {
        if (n % 2 == 0) n /= 2;
        else n = 3 * n + 1;
        steps++;
    }
    return steps;
}

int main() {
    int best = 1, best_len = 1;
    for (int i = 1; i < 100000; i++) {
        int len = collatz_len(i);
        if (len > best_len) {
            best_len = len;
            best = i;
        }
    }
    print_str("longest chain below 100000 starts at ");
    print_int(best);
    print_str(" (length ");
    print_int(best_len);
    print_str(")\n");
    return 0;
}
