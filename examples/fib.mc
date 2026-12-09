// Recursive and iterative Fibonacci.
int fib_rec(int n) {
    if (n < 2) return n;
    return fib_rec(n - 1) + fib_rec(n - 2);
}

int fib_iter(int n) {
    int a = 0, b = 1;
    for (int i = 0; i < n; i++) {
        int t = a + b;
        a = b;
        b = t;
    }
    return a;
}

int main() {
    for (int i = 0; i <= 25; i += 5) {
        print_str("fib(");
        print_int(i);
        print_str(") = ");
        print_int(fib_rec(i));
        print_str(" / ");
        print_int(fib_iter(i));
        print_char('\n');
    }
    return 0;
}
