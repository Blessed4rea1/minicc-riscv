// expect-error: initializer of global 'b' is not a compile-time constant
int a = 1;
int b = a + 1;
int main() { return b; }
