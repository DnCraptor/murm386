/* Multi-unit Frank ABI regression. */
#include <stdio.h>
#include <string.h>
int common[8];                 /* merged with util.c's tentative definition */
int initialized;               /* overridden by util.c's initialized definition */
extern const char *util_text(void);
extern int util_sum(int);
extern int library_add(int);
int main(void)
{
    int failed = 0;
    static const char own[] = "main";
    if (strcmp(own, "main") || strcmp(util_text(), "second unit")) ++failed;
    if (initialized != 37 || common[7] != 0) ++failed;
    common[7] = 19;
    if (util_sum(5) != 61 || common[7] != 24) ++failed;
    if (library_add(10) != 17) ++failed;
    printf("gccmulti: %s (%d failures)\n", failed ? "FAIL" : "PASS", failed);
    return failed != 0;
}
