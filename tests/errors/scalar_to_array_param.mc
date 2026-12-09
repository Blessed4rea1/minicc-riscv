// expect-error: argument 1 of 's' must be an array
int s(int a[]) { return a[0]; }
int main() { int x = 1; return s(x); }
