// Sieve of Eratosthenes up to 1,000,000, repeated 15 times (array-heavy).
int composite[1000000];
int main() {
    int count = 0;
    for (int rep = 0; rep < 15; rep++) {
        for (int i = 0; i < 1000000; i++) composite[i] = 0;
        count = 0;
        for (int i = 2; i < 1000000; i++) {
            if (composite[i]) continue;
            count++;
            for (int j = i + i; j < 1000000; j += i) composite[j] = 1;
        }
    }
    print_int(count); print_char('\n');
    return 0;
}
