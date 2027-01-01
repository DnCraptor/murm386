/* setjmp for cc1 on frank-dev (port/setjmp.S): r4-r11, sp, lr, s16-s31 */
#ifndef _SETJMP_H
#define _SETJMP_H
typedef unsigned long jmp_buf[26];
int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val) __attribute__((noreturn));
#endif
