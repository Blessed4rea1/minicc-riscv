// main's return value becomes the process exit status.
int main() {
    print_str("tabs\tand \"quotes\" and \\ backslash\n");
    print_char('\'');
    print_char('\n');
    return 42 + 0x10;
}
