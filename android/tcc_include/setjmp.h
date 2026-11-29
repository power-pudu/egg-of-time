/* See stdint.h. jmp_buf has bionic's size (_JBLEN): the runtime's setjmp and longjmp fill and read it. */
#pragma once
#ifdef __aarch64__
typedef long jmp_buf[32];
#else
typedef long jmp_buf[64];
#endif
int setjmp(jmp_buf);
void longjmp(jmp_buf, int);
