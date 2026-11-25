#pragma once

namespace spectra
{
/** Inner oscillator loop: for k < K (multiple of 8) and n < num:
        amp[k] += damp[k];  out[n] += amp[k] * re[k];  (re, im)[k] *= (cr, ci)[k]
    re/im are updated (and renormalised); amp is NOT written back. Arrays 32-byte aligned. */
using SineKernelFn = void (*) (float* re, float* im, const float* cr, const float* ci,
                               const float* amp, const float* damp, int K, int num, float* out);

void sineKernelSSE  (float*, float*, const float*, const float*, const float*, const float*, int, int, float*);
void sineKernelAVX2 (float*, float*, const float*, const float*, const float*, const float*, int, int, float*);

/** Picks the AVX2/FMA kernel when the CPU supports it. */
SineKernelFn bestSineKernel();
}
