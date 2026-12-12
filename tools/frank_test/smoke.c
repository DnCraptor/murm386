/* Standalone Frank ELF ABI smoke test; also builds with frank-dev/tools/fkcc.
 * No FDOS headers, crt0, EZ conversion or firmware addresses are used. */
typedef __SIZE_TYPE__ size_t;
extern int printf(const char *, ...);
extern int puts(const char *);
extern void *malloc(size_t);
extern void free(void *);
extern void *memcpy(void *, const void *, size_t);
extern size_t strlen(const char *);
extern void exit(int) __attribute__((noreturn));
extern unsigned long long fk_time_us(void);
extern void fk_yield(void);
extern void fk_sleep_ms(unsigned);
extern void *fk_sym(const char *);

/* A data relocation to an imported function; indirect calls must resolve to
 * the actual Thumb function, not an offset or an index in the DOS API. */
static int (*volatile print_line)(const char *) = puts;
static volatile unsigned count;
static const char message[] = "Frank ELF heap OK";

int main(int argc, char **argv)
{
    puts("Frank ELF stage 1");
    printf("argc=%d\n", argc);
    for (int i = 0; i < argc; ++i)
        printf("argv[%d]=%s\n", i, argv[i]);
    char *p = malloc(sizeof message);
    if (!p)
        return 1;
    memcpy(p, message, sizeof message);
    count = (unsigned)strlen(p);
    print_line(p);
    free(p);
    if (count != sizeof message - 1 || !fk_sym("puts") ||
        fk_sym("frank_test_missing_symbol"))
        return 2;
    unsigned long long t = fk_time_us();
    fk_yield();
    fk_sleep_ms(10);
    if (fk_time_us() - t < 10000u)
        return 3;
    printf("time/symbols OK, len=%u\n", count);
    if (argc > 1 && argv[1][0] == 'x') {
        puts("exit(43)");
        exit(43);
    }
    puts("return 42");
    return 42;
}
