// Global/local arrays, array parameters, global initializers, deep recursion.
int counter = 100;
int neg = -7;
int table[10];
int folded = (3 + 4) * 6 - (1 << 3);

void fill(int a[], int n, int start) {
    for (int i = 0; i < n; i++) a[i] = start + i * i;
}

int sum(int a[], int n) {
    int s = 0;
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}

int pass_through(int a[], int n) { return sum(a, n); }

int depth(int n) { return n == 0 ? 0 : 1 + depth(n - 1); }

int many(int a, int b, int c, int d, int e, int f, int g, int h) {
    return a - b + c - d + e - f + g - h * 2;
}

int main() {
    int local[20];
    fill(table, 10, 1);
    fill(local, 20, -50);
    print_int(sum(table, 10)); print_char(' ');
    print_int(pass_through(local, 20)); print_char(' ');
    print_int(counter + neg + folded); print_char('\n');
    table[3] += 1000; table[table[0]] = 42;
    local[19]++; --local[0];
    print_int(table[3]); print_char(' '); print_int(table[1]); print_char(' ');
    print_int(local[19]); print_char(' '); print_int(local[0]); print_char('\n');
    print_int(depth(10000)); print_char('\n');
    print_int(many(1, 2, 3, 4, 5, 6, 7, 8)); print_char('\n');
    counter = counter * 2;
    print_int(counter); print_char('\n');
    int i = 0;
    while (i < 10) { table[i] = i * 3; i++; }
    print_int(sum(table, 10)); print_char('\n');
    return 0;
}
