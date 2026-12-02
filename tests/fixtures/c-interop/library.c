/* This fixture builds separately. The Bolt consumer receives only the archive. */
static char text[] = "first";
static int calls;

const char *borrow_text(const char *value, int unused) {
    (void)unused;
    ++calls;
    return value ? value : "unexpected null argument";
}

int call_count(void) { return calls; }
const char *get_text(void) { return text; }
void change_text(void) { text[0] = 'F'; }
const char *null_text(void) { return 0; }
const char *invalid_text(void) { return "\xc3\x28"; }

int change_numbers(int *values, int count) {
    if (count == 0) return values == 0;
    values[1] += 7;
    return values[1];
}

int check_bytes(const unsigned char *values, int count) {
    return count == 3 && values[0] == 0 && values[1] == 255 && values[2] == 42;
}

void copy_double(double *dest, const double *source) { dest[1] = source[0]; }
