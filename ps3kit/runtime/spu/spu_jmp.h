#pragma once
#include <setjmp.h>

/** SPU halt landing pads jump often (every policy run ends in one), and
 *  Darwin's setjmp/longjmp save and restore the signal mask with a
 *  sigprocmask system call each time: about 7% of every SPU worker. The
 *  underscore pair keeps the registers and skips the mask, which nothing on
 *  the SPU threads changes. */
#if defined(__APPLE__)
#  define spu_setjmp(env)      _setjmp(env)
#  define spu_longjmp(env, v)  _longjmp(env, v)
#else
#  define spu_setjmp(env)      setjmp(env)
#  define spu_longjmp(env, v)  longjmp(env, v)
#endif
