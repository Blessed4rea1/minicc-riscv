// 6x6 integer matrix multiplication with flattened arrays, plus a trace check.
int A[36];
int B[36];
int C[36];

void matmul(int a[], int b[], int c[], int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            int sum = 0;
            for (int k = 0; k < n; k++) sum += a[i * n + k] * b[k * n + j];
            c[i * n + j] = sum;
        }
}

int main() {
    int n = 6;
    for (int i = 0; i < n * n; i++) {
        A[i] = i % 7 - 3;
        B[i] = (i * 5) % 11 - 5;
    }
    matmul(A, B, C, n);
    int trace = 0;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            print_int(C[i * n + j]);
            print_char(j == n - 1 ? '\n' : '\t');
        }
        trace += C[i * n + i];
    }
    print_str("trace = ");
    print_int(trace);
    print_char('\n');
    return 0;
}
