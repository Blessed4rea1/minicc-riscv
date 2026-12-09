// expect-error: non-void function 'f' must return a value
int f() { return; }
int main() { return f(); }
