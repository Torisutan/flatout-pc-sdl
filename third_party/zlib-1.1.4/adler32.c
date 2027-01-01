/* adler32.c -- compute the Adler-32 checksum of a data stream
 * Copyright (C) 1995-2002 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* @(#) $Id$ */

#include "zlib.h"

#define BASE 65521L /* largest prime smaller than 65536 */
#define NMAX 5552
/* NMAX is the largest n such that 255n(n+1)/2 + (n+1)(BASE-1) <= 2^32-1 */

#define DO1(buf,i)  {s1 += buf[i]; s2 += s1;}
#define DO2(buf,i)  DO1(buf,i); DO1(buf,i+1);
#define DO4(buf,i)  DO2(buf,i); DO2(buf,i+2);
#define DO8(buf,i)  DO4(buf,i); DO4(buf,i+4);
#define DO16(buf)   DO8(buf,0); DO8(buf,8);

/* FlatOut SDL: 32 bytes at a time where the processor can (chosen while it runs). The same sums */
#if defined(__GNUC__) && defined(__x86_64__)
#include <immintrin.h>
__attribute__((target("avx2"))) static const Bytef *adler_wide(const Bytef *buf, uInt *len, unsigned long *a, unsigned long *b)
{
    const __m256i weights = _mm256_setr_epi8(32, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    const __m256i ones = _mm256_set1_epi16(1), zero = _mm256_setzero_si256();
    unsigned int s1 = (unsigned int)*a, s2 = (unsigned int)*b;
    while (*len >= 32) {
        uInt blocks = *len / 32 < NMAX / 32 ? *len / 32 : NMAX / 32;
        __m256i v1 = zero, before = zero, v2 = zero;
        __m128i h;
        uInt i;
        *len -= blocks * 32;
        s2 += s1 * (blocks * 32);
        for (i = 0; i < blocks; i++, buf += 32) {
            const __m256i bytes = _mm256_loadu_si256((const __m256i *)buf);
            before = _mm256_add_epi32(before, v1);
            v1 = _mm256_add_epi32(v1, _mm256_sad_epu8(bytes, zero));
            v2 = _mm256_add_epi32(v2, _mm256_madd_epi16(_mm256_maddubs_epi16(bytes, weights), ones));
        }
        v2 = _mm256_add_epi32(v2, _mm256_slli_epi32(before, 5));
        h = _mm_add_epi32(_mm256_castsi256_si128(v1), _mm256_extracti128_si256(v1, 1));
        s1 += (unsigned int)_mm_cvtsi128_si32(_mm_add_epi32(h, _mm_shuffle_epi32(h, 0x4E)));
        h = _mm_add_epi32(_mm256_castsi256_si128(v2), _mm256_extracti128_si256(v2, 1));
        h = _mm_add_epi32(h, _mm_shuffle_epi32(h, 0x4E));
        s2 += (unsigned int)_mm_cvtsi128_si32(_mm_add_epi32(h, _mm_shuffle_epi32(h, 0xB1)));
        s1 %= BASE;
        s2 %= BASE;
    }
    *a = s1;
    *b = s2;
    return buf;
}
#define ADLER_WIDE
#endif

/* ========================================================================= */
uLong ZEXPORT adler32(adler, buf, len)
    uLong adler;
    const Bytef *buf;
    uInt len;
{
    unsigned long s1 = adler & 0xffff;
    unsigned long s2 = (adler >> 16) & 0xffff;
    int k;

    if (buf == Z_NULL) return 1L;
#ifdef ADLER_WIDE
    if (len >= 64 && __builtin_cpu_supports("avx2"))
        buf = adler_wide(buf, &len, &s1, &s2);
#endif

    while (len > 0) {
        k = len < NMAX ? len : NMAX;
        len -= k;
        while (k >= 16) {
            DO16(buf);
	    buf += 16;
            k -= 16;
        }
        if (k != 0) do {
            s1 += *buf++;
	    s2 += s1;
        } while (--k);
        s1 %= BASE;
        s2 %= BASE;
    }
    return (s2 << 16) | s1;
}
