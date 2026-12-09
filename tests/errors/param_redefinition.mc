// expect-error: redefinition of 'a'
int f(int a) { int a = 3; return a; }
int main() { return f(1); }
