// Count solutions to the N-queens problem with backtracking (bitmask version).
int solutions;

void place(int n, int row, int cols, int diag1, int diag2) {
    if (row == n) {
        solutions++;
        return;
    }
    int free = ~(cols | diag1 | diag2) & ((1 << n) - 1);
    while (free) {
        int bit = free & -free;       // lowest set bit
        free ^= bit;
        place(n, row + 1, cols | bit, (diag1 | bit) << 1, (diag2 | bit) >> 1);
    }
}

int main() {
    for (int n = 1; n <= 9; n++) {
        solutions = 0;
        place(n, 0, 0, 0, 0);
        print_int(n);
        print_str(" queens: ");
        print_int(solutions);
        print_char('\n');
    }
    return 0;
}
