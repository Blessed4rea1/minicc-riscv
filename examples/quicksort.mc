// In-place quicksort on an array filled by a linear congruential generator.
int seed = 12345;

int next_rand() {
    seed = seed * 1103515245 + 12345;
    return (seed >> 16) & 32767;
}

void swap(int a[], int i, int j) {
    int t = a[i];
    a[i] = a[j];
    a[j] = t;
}

void quicksort(int a[], int lo, int hi) {
    if (lo >= hi) return;
    int pivot = a[(lo + hi) / 2];
    int i = lo, j = hi;
    while (i <= j) {
        while (a[i] < pivot) i++;
        while (a[j] > pivot) j--;
        if (i <= j) {
            swap(a, i, j);
            i++;
            j--;
        }
    }
    quicksort(a, lo, j);
    quicksort(a, i, hi);
}

int is_sorted(int a[], int n) {
    for (int i = 1; i < n; i++)
        if (a[i - 1] > a[i]) return 0;
    return 1;
}

int main() {
    int data[64];
    for (int i = 0; i < 64; i++) data[i] = next_rand() % 1000;
    quicksort(data, 0, 63);
    for (int i = 0; i < 64; i++) {
        print_int(data[i]);
        print_char(i % 16 == 15 ? '\n' : ' ');
    }
    if (is_sorted(data, 64)) print_str("sorted\n");
    else print_str("NOT sorted\n");
    return !is_sorted(data, 64);
}
