/* The host's float-mode register and cycle counter, as the SPU recorder reads
 * them. x86 keeps MXCSR (the lifted SPU code's fast float mode lives there)
 * and the TSC. arm64 runs the lifted SPU float ops on the exact path, so it
 * has no mode to save or restore, and counts with the virtual timer. */
#ifndef ASCENSION_SPU_FNREC_HOST_H
#define ASCENSION_SPU_FNREC_HOST_H

#include <stdint.h>

#if defined(_M_X64) || defined(__x86_64__)
#  ifndef _WIN32
#    include <x86intrin.h>
#  endif
#  define fnr_getcsr()  _mm_getcsr()
#  define fnr_setcsr(v) _mm_setcsr(v)
#  define fnr_tsc()     __rdtsc()
#else
static inline uint32_t fnr_getcsr(void) { return 0; }
static inline void fnr_setcsr(uint32_t v) { (void)v; }
static inline unsigned long long fnr_tsc(void)
{
    unsigned long long t;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(t));
    return t;
}
#endif

#endif
