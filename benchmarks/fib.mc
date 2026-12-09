// Naive recursive Fibonacci (call-heavy).
int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
int main() { print_int(fib(32)); print_char('\n'); return 0; }
