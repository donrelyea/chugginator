#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace chug
{

inline float clamp (float x, float lo, float hi) noexcept
{
    return std::max (lo, std::min (hi, x));
}

inline float midiHz (int midi) noexcept
{
    return 440.0f * std::pow (2.0f, (static_cast<float> (midi) - 69.0f) / 12.0f);
}

inline float dbToGain (float db) noexcept
{
    return std::pow (10.0f, db / 20.0f);
}

inline float gainToDb (float g) noexcept
{
    return 20.0f * std::log10 (std::max (g, 1.0e-9f));
}

inline float flushDenorm (float x) noexcept
{
    return std::abs (x) < 1.0e-20f ? 0.0f : x;
}

struct Rng
{
    uint32_t state = 0xC0FFEEu;

    explicit Rng (uint32_t seed = 0xC0FFEEu) : state (seed ? seed : 1u) {}

    uint32_t next() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    float bipolar() noexcept
    {
        return (static_cast<int> (next() >> 8) / 8388608.0f) - 1.0f;
    }

    float uni() noexcept
    {
        return static_cast<float> (next() >> 8) / 16777215.0f;
    }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    float z1 = 0, z2 = 0;

    void reset() noexcept { z1 = z2 = 0; }

    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void setLowpass (float sr, float hz, float q) noexcept
    {
        hz = clamp (hz, 20.0f, sr * 0.45f);
        q = std::max (0.2f, q);
        const float w = 2.0f * 3.14159265358979323846f * hz / sr;
        const float c = std::cos (w);
        const float s = std::sin (w);
        const float alpha = s / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f - c) * 0.5f) / a0;
        b1 = (1.0f - c) / a0;
        b2 = b0;
        a1 = (-2.0f * c) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setHighpass (float sr, float hz, float q) noexcept
    {
        hz = clamp (hz, 10.0f, sr * 0.45f);
        q = std::max (0.2f, q);
        const float w = 2.0f * 3.14159265358979323846f * hz / sr;
        const float c = std::cos (w);
        const float s = std::sin (w);
        const float alpha = s / (2.0f * q);
        const float a0 = 1.0f + alpha;
        b0 = ((1.0f + c) * 0.5f) / a0;
        b1 = -(1.0f + c) / a0;
        b2 = b0;
        a1 = (-2.0f * c) / a0;
        a2 = (1.0f - alpha) / a0;
    }

    void setPeak (float sr, float hz, float q, float gainDb) noexcept
    {
        hz = clamp (hz, 20.0f, sr * 0.45f);
        q = std::max (0.2f, q);
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * 3.14159265358979323846f * hz / sr;
        const float c = std::cos (w);
        const float s = std::sin (w);
        const float alpha = s / (2.0f * q);
        const float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * c) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = (-2.0f * c) / a0;
        a2 = (1.0f - alpha / A) / a0;
    }

    void setLowShelf (float sr, float hz, float gainDb) noexcept
    {
        hz = clamp (hz, 20.0f, sr * 0.45f);
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * 3.14159265358979323846f * hz / sr;
        const float c = std::cos (w);
        const float s = std::sin (w);
        const float alpha = s / 2.0f * std::sqrt (2.0f);
        const float twoSqrtAAlpha = 2.0f * std::sqrt (A) * alpha;
        const float a0 = (A + 1.0f) + (A - 1.0f) * c + twoSqrtAAlpha;
        b0 = (A * ((A + 1.0f) - (A - 1.0f) * c + twoSqrtAAlpha)) / a0;
        b1 = (2.0f * A * ((A - 1.0f) - (A + 1.0f) * c)) / a0;
        b2 = (A * ((A + 1.0f) - (A - 1.0f) * c - twoSqrtAAlpha)) / a0;
        a1 = (-2.0f * ((A - 1.0f) + (A + 1.0f) * c)) / a0;
        a2 = ((A + 1.0f) + (A - 1.0f) * c - twoSqrtAAlpha) / a0;
    }

    void setHighShelf (float sr, float hz, float gainDb) noexcept
    {
        hz = clamp (hz, 20.0f, sr * 0.45f);
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w = 2.0f * 3.14159265358979323846f * hz / sr;
        const float c = std::cos (w);
        const float s = std::sin (w);
        const float alpha = s / 2.0f * std::sqrt (2.0f);
        const float twoSqrtAAlpha = 2.0f * std::sqrt (A) * alpha;
        const float a0 = (A + 1.0f) - (A - 1.0f) * c + twoSqrtAAlpha;
        b0 = (A * ((A + 1.0f) + (A - 1.0f) * c + twoSqrtAAlpha)) / a0;
        b1 = (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * c)) / a0;
        b2 = (A * ((A + 1.0f) + (A - 1.0f) * c - twoSqrtAAlpha)) / a0;
        a1 = (2.0f * ((A - 1.0f) - (A + 1.0f) * c)) / a0;
        a2 = ((A + 1.0f) - (A - 1.0f) * c - twoSqrtAAlpha) / a0;
    }
};

struct OnePole
{
    float z = 0;
    float a = 0; // y += a * (x - y); larger a = brighter / faster

    void reset() noexcept { z = 0; }

    void setCutoff (float sr, float hz) noexcept
    {
        hz = clamp (hz, 20.0f, sr * 0.45f);
        a = 1.0f - std::exp (-2.0f * 3.14159265358979323846f * hz / sr);
    }

    float process (float x) noexcept
    {
        z += a * (x - z);
        return z;
    }
};

} // namespace chug
