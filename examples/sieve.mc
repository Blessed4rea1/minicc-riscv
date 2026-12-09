// Sieve of Eratosthenes: count and print the primes below 200.
int is_composite[200];

int main() {
    int n = 200, count = 0;
    for (int i = 2; i * i < n; i++)
        if (!is_composite[i])
            for (int j = i * i; j < n; j += i)
                is_composite[j] = 1;
    for (int i = 2; i < n; i++) {
        if (is_composite[i]) continue;
        print_int(i);
        print_char(' ');
        count++;
    }
    print_str("\ncount: ");
    print_int(count);
    print_char('\n');
    return count;
}
