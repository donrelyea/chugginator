#include "AmpChain.h"

#include <cmath>

namespace chug
{
namespace
{
constexpr float kEqHz[7] = { 80.0f, 160.0f, 320.0f, 640.0f, 1600.0f, 3200.0f, 6400.0f };

float saturate (float x, float drive) noexcept
{
    const float g = x * drive;
    // Asymmetric high-gain curve: even harmonics, soft ceiling.
    const float pos = std::tanh (g);
    const float neg = std::tanh (g * 0.82f);
    return g >= 0.0f ? pos : neg;
}
} // namespace

void AmpChain::prepare (double sampleRate)
{
    sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    updateFilters();
    reset();
}

void AmpChain::reset()
{
    tightHp.reset();
    boostShelf.reset();
    ampHp.reset();
    toneBass.reset();
    toneMid.reset();
    toneTreble.reset();
    for (int c = 0; c < 2; ++c)
    {
        cabHp[c].reset();
        cabBody[c].reset();
        cabPresence[c].reset();
        cabLp[c].reset();
        cabSmooth[c].reset();
        for (auto& band : eq[c])
            band.reset();
    }
    dbl.fill (0.0f);
    dblWrite = 0;
    dblPhase = 0.0f;
    limGain = 1.0f;
    gateEnv = 0.0f;
    gatePeak = 0.0f;
    gateGain = 1.0f;
    inPeak = outPeak = 0.0f;
    dcX = dcY = 0.0f;
}

void AmpChain::setParams (const AmpParams& next)
{
    params = next;
    updateFilters();
}

void AmpChain::updateFilters()
{
    const float srf = static_cast<float> (sr);
    tightHp.setHighpass (srf, 95.0f + 40.0f * params.boost, 0.72f);
    boostShelf.setHighShelf (srf, 1800.0f, 2.0f + 5.0f * params.boost);
    ampHp.setHighpass (srf, 70.0f, 0.7f);
    toneBass.setLowShelf (srf, 140.0f, (params.bass - 0.5f) * 12.0f);
    toneMid.setPeak (srf, 750.0f, 0.8f, (params.mid - 0.5f) * 12.0f);
    toneTreble.setHighShelf (srf, 2800.0f, (params.treble - 0.5f) * 12.0f);

    for (int c = 0; c < 2; ++c)
    {
        // Original cabinet voicing: tight low cut, box resonance, presence, air cut.
        cabHp[c].setHighpass (srf, 85.0f, 0.75f);
        cabBody[c].setPeak (srf, c == 0 ? 120.0f : 128.0f, 1.1f, 3.5f);
        cabPresence[c].setPeak (srf, c == 0 ? 2400.0f : 2550.0f, 1.0f, 2.8f);
        cabLp[c].setLowpass (srf, 5200.0f, 0.8f);
        cabSmooth[c].setCutoff (srf, 6800.0f);
        for (int b = 0; b < 7; ++b)
            eq[c][b].setPeak (srf, kEqHz[b], 1.05f, params.eqDb[static_cast<size_t> (b)]);
    }
}

float AmpChain::processMono (float x)
{
    x *= dbToGain (params.inputTrimDb);
    inPeak = std::max (inPeak * 0.9992f, std::abs (x));

    if (params.diMode)
        return x;

    // Tight boost into the amp.
    float y = tightHp.process (x);
    y = boostShelf.process (y);
    y = saturate (y, 1.2f + 3.5f * params.boost);

    // High-gain amp, two stages.
    y = ampHp.process (y);
    const float drive = 4.0f + 28.0f * params.ampGain;
    y = saturate (y, drive * 0.45f);
    y = saturate (y, drive);
    y = toneBass.process (y);
    y = toneMid.process (y);
    y = toneTreble.process (y);
    y *= 0.35f + 0.9f * params.ampMaster;
    return y;
}

float AmpChain::processCab (float x, int channel)
{
    if (params.diMode || params.cabMix <= 0.001f)
        return x;
    float cab = cabHp[channel].process (x);
    cab = cabBody[channel].process (cab);
    cab = cabPresence[channel].process (cab);
    cab = cabLp[channel].process (cab);
    cab = cabSmooth[channel].process (cab);
    return x + params.cabMix * (cab - x);
}

void AmpChain::process (float* left, float* right, int numSamples, const float* monoIn)
{
    const float width = clamp (params.doubleTrack, 0.0f, 1.0f);
    for (int i = 0; i < numSamples; ++i)
    {
        const float dry = monoIn[i];
        float mono = processMono (dry);

        // DC block before the cabinet.
        const float dc = mono - dcX + 0.995f * dcY;
        dcX = mono;
        dcY = dc;
        mono = dc;

        float l = processCab (mono, 0);
        float r = processCab (mono, 1);

        if (width > 0.001f && ! params.diMode)
        {
            dbl[static_cast<size_t> (dblWrite)] = mono;
            dblPhase += 0.17f / static_cast<float> (sr);
            if (dblPhase > 1.0f)
                dblPhase -= 1.0f;
            const float mod = 0.0018f * std::sin (2.0f * 3.14159265f * dblPhase);
            const float delaySec = 0.014f + 0.010f * width + mod;
            const float delaySamp = clamp (delaySec * static_cast<float> (sr), 2.0f, 8000.0f);
            const int d0 = static_cast<int> (delaySamp);
            int i0 = dblWrite - d0;
            int i1 = i0 - 1;
            while (i0 < 0) i0 += 8192;
            while (i1 < 0) i1 += 8192;
            const float frac = delaySamp - static_cast<float> (d0);
            const float delayed = dbl[static_cast<size_t> (i0)] * (1.0f - frac) + dbl[static_cast<size_t> (i1)] * frac;
            if (++dblWrite >= 8192)
                dblWrite = 0;
            const float side = processCab (delayed, 1);
            l = l * (1.0f - 0.15f * width) + side * (0.15f * width);
            r = r * (1.0f - 0.85f * width) + side * (0.85f * width);
        }

        // High gain holds a dying palm mute at full roar. Follow the dry string
        // so the distorted chug decays with the mute and leaves a short gap.
        if (! params.diMode)
        {
            const float dryAbs = std::abs (dry);
            const float envCoeff = dryAbs > gateEnv ? 0.40f : 0.0035f;
            gateEnv += envCoeff * (dryAbs - gateEnv);
            if (gateEnv > gatePeak)
                gatePeak = gateEnv;
            else
                gatePeak *= 0.9993f;
            const float floor = 0.004f;
            float want = 1.0f;
            if (gatePeak > floor)
            {
                const float follow = clamp (gateEnv / gatePeak, 0.0f, 1.0f);
                // Keep the pick attack open, then let the mute pull the roar down.
                want = follow * follow;
                if (gateEnv < floor)
                    want = 0.0f;
            }
            const float gateCoeff = want > gateGain ? 0.50f : 0.020f;
            gateGain += gateCoeff * (want - gateGain);
            l *= gateGain;
            r *= gateGain;
        }

        for (int b = 0; b < 7; ++b)
        {
            l = eq[0][b].process (l);
            r = eq[1][b].process (r);
        }

        l *= dbToGain (params.outputTrimDb);
        r *= dbToGain (params.outputTrimDb);

        if (params.limiterOn)
        {
            const float peak = std::max (std::abs (l), std::abs (r));
            const float ceiling = 0.89f;
            const float want = peak > ceiling ? ceiling / peak : 1.0f;
            const float coeff = want < limGain ? 0.2f : 0.002f;
            limGain += coeff * (want - limGain);
            l *= limGain;
            r *= limGain;
        }

        if (! std::isfinite (l)) l = 0.0f;
        if (! std::isfinite (r)) r = 0.0f;
        left[i] = l;
        if (right != nullptr)
            right[i] = r;
        outPeak = std::max (outPeak * 0.9992f, std::max (std::abs (l), std::abs (r)));
    }
}

} // namespace chug
