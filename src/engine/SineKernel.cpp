#include "SineKernel.h"
#include <juce_core/juce_core.h>
#include <emmintrin.h>

namespace spectra
{
static inline float hsum (__m128 v) noexcept
{
    __m128 shuf = _mm_shuffle_ps (v, v, _MM_SHUFFLE (2, 3, 0, 1));
    __m128 sums = _mm_add_ps (v, shuf);
    shuf = _mm_movehl_ps (shuf, sums);
    sums = _mm_add_ss (sums, shuf);
    return _mm_cvtss_f32 (sums);
}

void sineKernelSSE (float* re, float* im, const float* cr, const float* ci,
                    const float* amp, const float* damp, int K, int num, float* out)
{
    alignas (16) __m128 acc[64];
    for (int n = 0; n < num; ++n) acc[n] = _mm_setzero_ps();
    for (int k = 0; k < K; k += 4)
    {
        __m128 r = _mm_load_ps (re + k), i = _mm_load_ps (im + k);
        const __m128 vc = _mm_load_ps (cr + k), vs = _mm_load_ps (ci + k);
        __m128 a = _mm_load_ps (amp + k);
        const __m128 da = _mm_load_ps (damp + k);
        for (int n = 0; n < num; ++n)
        {
            a = _mm_add_ps (a, da);
            acc[n] = _mm_add_ps (acc[n], _mm_mul_ps (a, r));
            const __m128 nr = _mm_sub_ps (_mm_mul_ps (r, vc), _mm_mul_ps (i, vs));
            i = _mm_add_ps (_mm_mul_ps (r, vs), _mm_mul_ps (i, vc));
            r = nr;
        }
        const __m128 mag2 = _mm_add_ps (_mm_mul_ps (r, r), _mm_mul_ps (i, i));
        const __m128 g = _mm_sub_ps (_mm_set1_ps (1.5f), _mm_mul_ps (_mm_set1_ps (0.5f), mag2));
        _mm_store_ps (re + k, _mm_mul_ps (r, g));
        _mm_store_ps (im + k, _mm_mul_ps (i, g));
    }
    for (int n = 0; n < num; ++n) out[n] += hsum (acc[n]);
}

SineKernelFn bestSineKernel()
{
    static const SineKernelFn fn = (juce::SystemStats::hasAVX2() && juce::SystemStats::hasFMA3())
                                       ? &sineKernelAVX2 : &sineKernelSSE;
    return fn;
}
}
