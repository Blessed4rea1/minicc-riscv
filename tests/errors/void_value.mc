// expect-error: void value used as an assigned value
void f() { }
int main() { int x; x = f(); return 0; }
