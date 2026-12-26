/* frank-dev: <assert.h> */
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#ifdef __cplusplus
extern "C" void __fk_assert_fail(const char *expr, const char *file, int line);
#else
void __fk_assert_fail(const char *expr, const char *file, int line);
#endif
#define assert(e) ((e) ? (void)0 : __fk_assert_fail(#e, __FILE__, __LINE__))
#endif
