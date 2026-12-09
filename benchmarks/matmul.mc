// 160x160 integer matrix multiply, 8 times (nested loops, array parameters).
int A[25600];
int B[25600];
int C[25600];
void matmul(int a[], int b[], int c[], int n) {
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            int sum = 0;
            for (int k = 0; k < n; k++) sum += a[i * n + k] * b[k * n + j];
            c[i * n + j] = sum;
        }
}
int main() {
    int n = 160;
    for (int i = 0; i < n * n; i++) { A[i] = i % 17 - 8; B[i] = i % 13 - 6; }
    for (int r = 0; r < 8; r++) {
        matmul(A, B, C, n);
        A[r] = C[r * 7] & 15;
    }
    int check = 0;
    for (int i = 0; i < n * n; i++) check = check * 31 + C[i];
    print_int(check); print_char('\n');
    return 0;
}
