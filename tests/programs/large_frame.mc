// Frames larger than a 12-bit immediate exercise the large-offset code paths.
int sum_big() {
    int big[3000];
    int last = 7;
    for (int i = 0; i < 3000; i++) big[i] = i;
    int s = 0;
    for (int i = 0; i < 3000; i++) s += big[i];
    return s + last;
}

int main() {
    print_int(sum_big());
    print_char('\n');
    return 0;
}
