// Compiled with /arch:AVX2 (see CMakeLists.txt). Only called after a runtime CPU check.
#include "SineKernel.h"
#include <immintrin.h>

namespace spectra
{
static inline float hsum256 (__m256 v) noexcept
{
    __m128 lo = _mm256_castps256_ps128 (v), hi = _mm256_extractf128_ps (v, 1);
    lo = _mm_add_ps (lo, hi);
    __m128 shuf = _mm_movehdup_ps (lo);
    __m128 sums = _mm_add_ps (lo, shuf);
    shuf = _mm_movehl_ps (shuf, sums);
    sums = _mm_add_ss (sums, shuf);
    return _mm_cvtss_f32 (sums);
}

void sineKernelAVX2 (float* re, float* im, const float* cr, const float* ci,
                     const float* amp, const float* damp, int K, int num, float* out)
{
    alignas (32) __m256 acc[64];
    for (int n = 0; n < num; ++n) acc[n] = _mm256_setzero_ps();

    int k = 0;
    // Two groups of 8 per pass for instruction-level parallelism.
    for (; k + 16 <= K; k += 16)
    {
        __m256 r0 = _mm256_load_ps (re + k),     i0 = _mm256_load_ps (im + k);
        __m256 r1 = _mm256_load_ps (re + k + 8), i1 = _mm256_load_ps (im + k + 8);
        const __m256 c0 = _mm256_load_ps (cr + k), s0 = _mm256_load_ps (ci + k);
        const __m256 c1 = _mm256_load_ps (cr + k + 8), s1 = _mm256_load_ps (ci + k + 8);
        __m256 a0 = _mm256_load_ps (amp + k), a1 = _mm256_load_ps (amp + k + 8);
        const __m256 d0 = _mm256_load_ps (damp + k), d1 = _mm256_load_ps (damp + k + 8);
        for (int n = 0; n < num; ++n)
        {
            a0 = _mm256_add_ps (a0, d0);
            a1 = _mm256_add_ps (a1, d1);
            acc[n] = _mm256_fmadd_ps (a0, r0, _mm256_fmadd_ps (a1, r1, acc[n]));
            const __m256 n0 = _mm256_fmsub_ps (r0, c0, _mm256_mul_ps (i0, s0));
            const __m256 n1 = _mm256_fmsub_ps (r1, c1, _mm256_mul_ps (i1, s1));
            i0 = _mm256_fmadd_ps (r0, s0, _mm256_mul_ps (i0, c0));
            i1 = _mm256_fmadd_ps (r1, s1, _mm256_mul_ps (i1, c1));
            r0 = n0; r1 = n1;
        }
        const __m256 half = _mm256_set1_ps (0.5f), threeHalf = _mm256_set1_ps (1.5f);
        __m256 g0 = _mm256_fnmadd_ps (half, _mm256_fmadd_ps (r0, r0, _mm256_mul_ps (i0, i0)), threeHalf);
        __m256 g1 = _mm256_fnmadd_ps (half, _mm256_fmadd_ps (r1, r1, _mm256_mul_ps (i1, i1)), threeHalf);
        _mm256_store_ps (re + k, _mm256_mul_ps (r0, g0));
        _mm256_store_ps (im + k, _mm256_mul_ps (i0, g0));
        _mm256_store_ps (re + k + 8, _mm256_mul_ps (r1, g1));
        _mm256_store_ps (im + k + 8, _mm256_mul_ps (i1, g1));
    }
    for (; k < K; k += 8)
    {
        __m256 r = _mm256_load_ps (re + k), i = _mm256_load_ps (im + k);
        const __m256 c = _mm256_load_ps (cr + k), s = _mm256_load_ps (ci + k);
        __m256 a = _mm256_load_ps (amp + k);
        const __m256 d = _mm256_load_ps (damp + k);
        for (int n = 0; n < num; ++n)
        {
            a = _mm256_add_ps (a, d);
            acc[n] = _mm256_fmadd_ps (a, r, acc[n]);
            const __m256 nr = _mm256_fmsub_ps (r, c, _mm256_mul_ps (i, s));
            i = _mm256_fmadd_ps (r, s, _mm256_mul_ps (i, c));
            r = nr;
        }
        const __m256 g = _mm256_fnmadd_ps (_mm256_set1_ps (0.5f), _mm256_fmadd_ps (r, r, _mm256_mul_ps (i, i)), _mm256_set1_ps (1.5f));
        _mm256_store_ps (re + k, _mm256_mul_ps (r, g));
        _mm256_store_ps (im + k, _mm256_mul_ps (i, g));
    }
    for (int n = 0; n < num; ++n) out[n] += hsum256 (acc[n]);
    _mm256_zeroupper();
}
}
