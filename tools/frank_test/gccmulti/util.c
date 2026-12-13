int common[8];
int initialized = 37;
const char *util_text(void) { return "second unit"; }
int util_sum(int delta)
{
    common[7] += delta;
    return common[7] + initialized;
}
