// expect-error: function 'add' expects 2 arguments but 1 was given
int add(int a, int b) { return a + b; }
int main() { return add(1); }
