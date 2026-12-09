// Towers of Hanoi: print the moves for 4 discs and the total for 1..20 discs.
int moves;

void hanoi(int n, int from, int to, int via, int verbose) {
    if (n == 0) return;
    hanoi(n - 1, from, via, to, verbose);
    moves++;
    if (verbose) {
        print_str("move disc ");
        print_int(n);
        print_str(": ");
        print_char('A' + from);
        print_str(" -> ");
        print_char('A' + to);
        print_char('\n');
    }
    hanoi(n - 1, via, to, from, verbose);
}

int main() {
    hanoi(4, 0, 2, 1, 1);
    for (int n = 16; n <= 20; n++) {
        moves = 0;
        hanoi(n, 0, 2, 1, 0);
        print_int(n);
        print_str(" discs: ");
        print_int(moves);
        print_str(" moves\n");
    }
    return 0;
}
