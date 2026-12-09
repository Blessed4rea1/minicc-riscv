// N-queens solution count for N = 12 (recursion + bit manipulation).
int solutions;
void place(int n, int cols, int d1, int d2) {
    if (cols == (1 << n) - 1) { solutions++; return; }
    int free = ~(cols | d1 | d2) & ((1 << n) - 1);
    while (free) {
        int bit = free & -free;
        free ^= bit;
        place(n, cols | bit, (d1 | bit) << 1, (d2 | bit) >> 1);
    }
}
int main() { place(12, 0, 0, 0); print_int(solutions); print_char('\n'); return 0; }
