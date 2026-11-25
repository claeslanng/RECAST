#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>

namespace spectra::fast
{
/** log2 with ~1e-4 absolute error (enough for envelope lookups). */
inline float log2 (float x) noexcept
{
    uint32_t i;
    std::memcpy (&i, &x, 4);
    const float e = (float) ((int) ((i >> 23) & 255) - 127);
    i = (i & 0x007FFFFFu) | 0x3F800000u;
    float m;
    std::memcpy (&m, &i, 4);   // mantissa in [1, 2)
    return e + (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m);
}

/** 2^x with ~2e-5 relative error. */
inline float exp2 (float x) noexcept
{
    x = x < -126.0f ? -126.0f : (x > 126.0f ? 126.0f : x);
    const float fl = std::floor (x);
    const float f = x - fl;
    const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    const int32_t bits = ((int32_t) fl + 127) << 23;
    float scale;
    std::memcpy (&scale, &bits, 4);
    return p * scale;
}
}
