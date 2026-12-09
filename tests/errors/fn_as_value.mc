// expect-error: function 'f' used as a value
int f() { return 1; }
int main() { return f + 1; }
