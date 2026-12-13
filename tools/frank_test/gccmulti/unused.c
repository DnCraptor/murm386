/* This archive member must not be pulled in by an indexed static link. */
extern int gccmulti_intentionally_missing(void);
int unused_member(void) { return gccmulti_intentionally_missing(); }
