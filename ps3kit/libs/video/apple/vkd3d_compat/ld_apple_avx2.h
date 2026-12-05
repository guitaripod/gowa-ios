/* The AVX2 operations the engine's optional index pass (W2_IDX) is written
 * with, as two 128-bit halves on sse2neon. The pass only runs when
 * IsProcessorFeaturePresent says AVX2 is there, which it never does on Apple;
 * these keep it compiling and correct should that change. */
#ifndef PS3_LD_APPLE_AVX2_H
#define PS3_LD_APPLE_AVX2_H
typedef struct { __m128i lo, hi; } __m256i;

static inline __m256i ld_m256(__m128i lo, __m128i hi) { __m256i r; r.lo = lo; r.hi = hi; return r; }
static inline __m256i _mm256_setzero_si256(void) { return ld_m256(_mm_setzero_si128(), _mm_setzero_si128()); }
static inline __m256i _mm256_set1_epi16(short v) { return ld_m256(_mm_set1_epi16(v), _mm_set1_epi16(v)); }
static inline __m256i _mm256_setr_epi8(char a0, char a1, char a2, char a3, char a4, char a5, char a6, char a7,
                                       char a8, char a9, char a10, char a11, char a12, char a13, char a14, char a15,
                                       char b0, char b1, char b2, char b3, char b4, char b5, char b6, char b7,
                                       char b8, char b9, char b10, char b11, char b12, char b13, char b14, char b15)
{
    return ld_m256(_mm_setr_epi8(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15),
                   _mm_setr_epi8(b0, b1, b2, b3, b4, b5, b6, b7, b8, b9, b10, b11, b12, b13, b14, b15));
}
static inline __m256i _mm256_loadu_si256(const __m256i* p)
{
    const __m128i* q = (const __m128i*)(const void*)p;
    return ld_m256(_mm_loadu_si128(q), _mm_loadu_si128(q + 1));
}
static inline void _mm256_storeu_si256(__m256i* p, __m256i v)
{
    __m128i* q = (__m128i*)(void*)p;
    _mm_storeu_si128(q, v.lo);
    _mm_storeu_si128(q + 1, v.hi);
}
static inline __m256i _mm256_shuffle_epi8(__m256i a, __m256i b)
{ return ld_m256(_mm_shuffle_epi8(a.lo, b.lo), _mm_shuffle_epi8(a.hi, b.hi)); }
static inline __m256i _mm256_or_si256(__m256i a, __m256i b) { return ld_m256(_mm_or_si128(a.lo, b.lo), _mm_or_si128(a.hi, b.hi)); }
static inline __m256i _mm256_cmpeq_epi16(__m256i a, __m256i b)
{ return ld_m256(_mm_cmpeq_epi16(a.lo, b.lo), _mm_cmpeq_epi16(a.hi, b.hi)); }
static inline __m256i _mm256_min_epu16(__m256i a, __m256i b)
{ return ld_m256(_mm_min_epu16(a.lo, b.lo), _mm_min_epu16(a.hi, b.hi)); }
static inline __m256i _mm256_max_epu16(__m256i a, __m256i b)
{ return ld_m256(_mm_max_epu16(a.lo, b.lo), _mm_max_epu16(a.hi, b.hi)); }
static inline int _mm256_testz_si256(__m256i a, __m256i b)
{ return _mm_testz_si128(a.lo, b.lo) & _mm_testz_si128(a.hi, b.hi); }
static inline __m128i _mm256_castsi256_si128(__m256i a) { return a.lo; }
#define _mm256_extracti128_si256(a, i) ((i) ? (a).hi : (a).lo)
#endif
