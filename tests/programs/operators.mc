// Every operator, including precedence, wrap-around and signed division rules.
int show(int x) { print_int(x); print_char(' '); return x; }

int main() {
    int a = 17, b = -5, big = 2147483647;
    show(a + b); show(a - b); show(a * b); show(a / b); show(a % b);
    show(-a / 5); show(-a % 5); show(b / 2); show(b % 2);
    show(a << 3); show(b >> 1); show(-1 >> 31); show(a & 12); show(a | 12); show(a ^ 12); show(~a);
    print_char('\n');
    show(a < b); show(a <= 17); show(a > b); show(a >= 18); show(a == 17); show(a != 17);
    show(!a); show(!0); show(-(-a));
    print_char('\n');
    show(1 + 2 * 3 - 4 / 2); show((1 + 2) * (3 - 4) / 2); show(1 << 2 + 1); show(7 & 3 | 8 ^ 2);
    show(1 < 2 == 1); show(a > 0 && b < 0 || 0); show(a ? b : 99); show(0 ? 1 : 2 ? 3 : 4);
    print_char('\n');
    show(big + 1); show(big * 2); show(-big - 1); show(big * big);
    print_char('\n');
    int x = 10;
    x += 5; show(x); x -= 3; show(x); x *= 4; show(x); x /= 5; show(x); x %= 5; show(x);
    x = 6; x <<= 4; show(x); x >>= 2; show(x); x &= 13; show(x); x |= 16; show(x); x ^= 5; show(x);
    print_char('\n');
    int i = 5;
    show(i++); show(i); show(++i); show(i--); show(--i);
    print_char('\n');
    // signed division / remainder by powers of two (strength-reduced at -O1)
    int m = -37;
    show(m / 2); show(m % 2); show(m / 8); show(m % 8); show(m / 1024); show(m % 1024);
    show(37 / 4 + a / 4); show(a % 16); show(b / 4); show(b % 4); show(big / 65536); show((-big - 1) / 2);
    show((-big - 1) % 1024); show((-big - 1) / 1073741824);
    print_char('\n');
    return 0;
}
