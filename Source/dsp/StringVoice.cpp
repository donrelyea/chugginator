#include "StringVoice.h"

#include <cmath>
#include <cstdio>

namespace chug
{
namespace
{
constexpr float kPi = 3.14159265358979323846f;

float pulseShape (int i, int contact) noexcept
{
    const int period = std::max (1, contact);
    const float phase = static_cast<float> (i % period) / static_cast<float> (period);
    return std::sin (kPi * phase);
}

float lagrange3 (float ym1, float y0, float y1, float y2, float frac) noexcept
{
    // 4-point, 3rd-order Lagrange interpolator. frac is the fractional part in [0, 1).
    const float d = frac;
    const float c0 = y0;
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * d + c2) * d + c1) * d + c0;
}
} // namespace

void StringVoice::prepare (double sampleRate)
{
    sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    delay.assign (static_cast<size_t> (kMaxDelay), 0.0f);
    pickupDelay.assign (static_cast<size_t> (kMaxDelay), 0.0f);
    excitation.assign (static_cast<size_t> (static_cast<int> (sr / 20.0) + 8), 0.0f);
    delaySize = kMaxDelay;
    reset();
}

void StringVoice::reset()
{
    std::fill (delay.begin(), delay.end(), 0.0f);
    std::fill (pickupDelay.begin(), pickupDelay.end(), 0.0f);
    writePos = 0;
    pickupWrite = 0;
    apZ = 0;
    pickupApZ = 0;
    dispZ.fill (0.0f);
    lossState = 0;
    pickupResonance.reset();
    pickupLowShelf.reset();
    pickupAir.reset();
    dcX = dcY = 0;
    energyState = 0;
    active = false;
    releasing = false;
    releaseDamp = 1.0f;
    excIndex = excLength = 0;
    midi = -1;
    samplesSounding = 0;
    twoStage = 0;
}

float StringVoice::readDelay (float delaySamplesIn) const noexcept
{
    const float d = clamp (delaySamplesIn, 2.0f, static_cast<float> (delaySize - 4));
    const int i = static_cast<int> (d);
    const float frac = d - static_cast<float> (i);
    auto at = [&] (int behind) noexcept
    {
        int idx = writePos - behind;
        while (idx < 0)
            idx += delaySize;
        return delay[static_cast<size_t> (idx)];
    };
    // Read `d` samples behind the write head. Integer part i, fractional Lagrange.
    return lagrange3 (at (i - 1), at (i), at (i + 1), at (i + 2), frac);
}

void StringVoice::writeDelay (float x) noexcept
{
    delay[static_cast<size_t> (writePos)] = x;
    if (++writePos >= delaySize)
        writePos = 0;
}

float StringVoice::allpassPhaseDelay (float coeff, float freq) const noexcept
{
    // First-order allpass (coeff + z^-1) / (1 + coeff z^-1).
    const float w = 2.0f * kPi * freq / static_cast<float> (sr);
    const float c = std::cos (w);
    const float s = std::sin (w);
    // Phase delay = -phase / w. Compute phase of the transfer function.
    const float re = coeff + c;
    const float im = -s;
    const float reD = 1.0f + coeff * c;
    const float imD = -coeff * s;
    const float phase = std::atan2 (im, re) - std::atan2 (imD, reD);
    if (w < 1.0e-6f)
        return (1.0f - coeff) / (1.0f + coeff);
    return -phase / w;
}

float StringVoice::loopPhaseDelay (float freq) const noexcept
{
    float d = delaySamples;
    // Fractional tuning allpass.
    d += allpassPhaseDelay (apA, freq);
    for (float a : dispA)
        d += allpassPhaseDelay (a, freq);
    // One-pole loss: y += lossCoeff * (x - y). Phase delay from the transfer function.
    const float w = 2.0f * kPi * freq / static_cast<float> (sr);
    const float pole = 1.0f - lossCoeff;
    const float reD = 1.0f - pole * std::cos (w);
    const float imD = pole * std::sin (w);
    const float phase = -std::atan2 (imD, reD);
    const float lossDelay = (w < 1.0e-6f) ? (pole / std::max (1.0e-4f, lossCoeff)) : (-phase / w);
    return d + lossDelay;
}

void StringVoice::designDispersion (float f0, float B)
{
    dispA.fill (0.0f);
    if (B < 1.0e-7f || f0 < 20.0f)
        return;

    // Target: partial k should land on f_k = k * f0 * sqrt((1+B k^2)/(1+B)).
    // Required loop phase delay at f_k is k * sr / f_k.
    // We fit a cascade of identical-structure first-order allpasses by coordinate descent.
    auto targetDelay = [&] (float freq) noexcept
    {
        const float k = freq / f0;
        const float stretch = std::sqrt ((1.0f + B * k * k) / (1.0f + B));
        const float fk = freq * stretch; // freq here is the harmonic grid k*f0
        return static_cast<float> (sr) * k / std::max (1.0f, fk);
    };

    // Start from a mild stretch.
    for (int i = 0; i < kDispersionStages; ++i)
        dispA[static_cast<size_t> (i)] = clamp (-0.15f - 0.08f * static_cast<float> (i) * B * 4000.0f, -0.92f, 0.2f);

    const float fundTarget = static_cast<float> (sr) / f0;

    for (int iter = 0; iter < 10; ++iter)
    {
        for (int stage = 0; stage < kDispersionStages; ++stage)
        {
            float bestA = dispA[static_cast<size_t> (stage)];
            float bestErr = 1.0e9f;
            for (int step = -8; step <= 8; ++step)
            {
                const float trial = clamp (bestA + 0.04f * static_cast<float> (step) / static_cast<float> (iter + 1), -0.95f, 0.6f);
                dispA[static_cast<size_t> (stage)] = trial;
                float err = 0.0f;
                // Match delay differences relative to the fundamental so absolute tuning stays free.
                const float dFund = loopPhaseDelay (f0);
                for (int k = 2; k <= 10; ++k)
                {
                    const float harmonic = f0 * static_cast<float> (k);
                    if (harmonic > static_cast<float> (sr) * 0.42f)
                        break;
                    const float want = targetDelay (harmonic) - fundTarget;
                    const float got = loopPhaseDelay (harmonic) - dFund;
                    const float e = got - want;
                    err += e * e * (k <= 6 ? 1.4f : 0.7f);
                }
                if (err < bestErr)
                {
                    bestErr = err;
                    bestA = trial;
                }
            }
            dispA[static_cast<size_t> (stage)] = bestA;
        }
    }
}

void StringVoice::configureLoop (const PluckParams& params)
{
    freqHz = clamp (params.frequencyHz, 27.0f, static_cast<float> (sr) * 0.2f);
    const float B = clamp (params.inharmonicityB, 0.0f, 0.0025f);

    // Frequency-dependent loss. Higher partials decay faster, matching steel strings.
    const float mute = clamp (params.palmMute, 0.0f, 1.0f);
    palmMute = mute;
    const float t60Low = params.t60Low * (1.0f - 0.92f * mute) + 0.07f * mute;
    const float t60High = params.t60High * (1.0f - 0.94f * mute) + 0.045f * mute;

    // Map T60 to a loop gain at the fundamental, then let the loss filter shorten the highs.
    const float period = 1.0f / freqHz;
    const float loopsPerT60 = std::max (1.0f, t60Low / period);
    loopGainTarget = std::pow (10.0f, -3.0f / loopsPerT60); // -60 dB over t60Low
    loopGain = loopGainTarget;

    // Flatwound-dark reference still keeps partials 2-7 strong. The loop must stay
    // bright enough for those partials; the pickup and pick comb do the darkening.
    const float brightBias = params.brightModel ? 0.16f : 0.0f;
    const float openBright = clamp (0.48f + brightBias + 0.34f * (freqHz / 500.0f), 0.42f, 0.96f);
    brightness = openBright * (1.0f - 0.62f * mute) + 0.12f * mute;
    const float highRatio = clamp (t60High / std::max (0.05f, t60Low), 0.18f, 1.0f);
    lossCoeff = clamp (0.35f + 0.58f * brightness * (0.55f + 0.45f * highRatio), 0.22f, 0.97f);
    lossState = 0.0f;

    // Preliminary delay, then compensate filter delays at the fundamental.
    delaySamples = static_cast<float> (sr) / freqHz;
    apA = 0.0f;
    designDispersion (freqHz, B);

    // Tune the delay line and fractional allpass so the fundamental loop delay is sr/f0.
    const float target = static_cast<float> (sr) / freqHz;
    delaySamples = target;
    apA = 0.0f;
    const float filterDelay = std::max (0.0f, loopPhaseDelay (freqHz) - delaySamples);
    const float centre = clamp (target - filterDelay, 3.0f, static_cast<float> (delaySize - 8));
    float bestDelay = centre;
    float bestA = 0.0f;
    float bestErr = 1.0e9f;
    for (int n = 0; n < 48; ++n)
    {
        delaySamples = clamp (centre - 3.0f + 0.125f * static_cast<float> (n), 3.0f, static_cast<float> (delaySize - 8));
        for (int k = 0; k < 25; ++k)
        {
            apA = -0.85f + 1.45f * static_cast<float> (k) / 24.0f;
            const float err = std::abs (loopPhaseDelay (freqHz) - target);
            if (err < bestErr)
            {
                bestErr = err;
                bestDelay = delaySamples;
                bestA = apA;
            }
        }
    }
    delaySamples = bestDelay;
    apA = bestA;
    // Fine adjustment of the allpass coefficient.
    for (int pass = 0; pass < 8; ++pass)
    {
        const float step = 0.02f / static_cast<float> (pass + 1);
        for (float delta : { -step, step })
        {
            const float trial = clamp (apA + delta, -0.95f, 0.75f);
            apA = trial;
            const float err = std::abs (loopPhaseDelay (freqHz) - target);
            if (err < bestErr)
                bestErr = err;
            else
                apA -= delta;
        }
    }

    // Pickup sits a short distance from the bridge. The comb delay is twice the
    // one-way travel time from bridge to pickup, shortened slightly by stiffness.
    const float pickupPos = clamp (params.pickupPosition, 0.035f, 0.16f);
    const float periodSamples = static_cast<float> (sr) / freqHz;
    pickupDelaySamples = clamp (2.0f * pickupPos * periodSamples, 1.5f, periodSamples * 0.45f);
    pickupApA = 0.0f;

    // Bridge humbucker: mild resonance, then a dark top that matches the flatwound DI.
    // Thick model follows the darker bridge-humbucker reference. Bright model keeps
    // more upper partials, closer to a 25.5-inch bridge humbucker on roundwound strings.
    const float modelLift = params.brightModel ? 900.0f : 0.0f;
    const float resHz = (params.activePickup ? 1650.0f : 1450.0f) + modelLift + 3.2f * freqHz;
    const float resQ = params.activePickup ? 0.85f : 1.05f;
    pickupResonance.setLowpass (static_cast<float> (sr), clamp (resHz, 1400.0f, 4800.0f), resQ);
    pickupLowShelf.setLowShelf (static_cast<float> (sr), params.activePickup ? 150.0f : 120.0f,
                                params.brightModel ? 0.2f : (params.activePickup ? 1.5f : 2.4f));
    const float air = (params.brightModel ? 3400.0f : 1450.0f) + (params.brightModel ? 4.0f : 2.2f) * freqHz;
    pickupAir.setCutoff (static_cast<float> (sr), clamp (air, 1600.0f, 6200.0f));
    pickupResonance.reset();
    pickupLowShelf.reset();
    pickupAir.reset();
}

void StringVoice::injectExcitation (const PluckParams& params)
{
    rng = Rng (params.seed ? params.seed : 1u);
    const float vel = clamp (params.velocity, 0.02f, 1.0f);
    const float hard = clamp (params.hardness, 0.0f, 1.0f);
    const float mute = clamp (params.palmMute, 0.0f, 1.0f);

    // Contact time: a hard pick leaves the string sooner and keeps more high partials.
    const float contactMs = (1.35f - 0.85f * hard) * (1.0f + 0.35f * (1.0f - vel)) * (1.0f + 0.25f * mute);
    const int contact = std::max (4, static_cast<int> (contactMs * 0.001 * sr));
    const int scrape = std::max (contact + 2, static_cast<int> ((0.0045f + 0.004f * (1.0f - hard)) * sr));
    // One full period so the pickup speaks immediately and the loop is filled
    // before the first reflection returns.
    const int period = std::max (scrape + 4, static_cast<int> (std::round (static_cast<float> (sr) / freqHz)));
    if (static_cast<int> (excitation.size()) < period + 4)
        excitation.resize (static_cast<size_t> (period + 4), 0.0f);
    excLength = std::min (static_cast<int> (excitation.size()) - 1, period);
    excIndex = 0;

    // Pick-position comb: a pluck a fraction beta from the bridge suppresses harmonics
    // near multiples of 1/beta. Implemented as the excitation minus a delayed copy.
    const float beta = clamp (params.pickPosition, 0.06f, 0.22f);
    const int comb = std::max (1, static_cast<int> (std::round (beta * static_cast<float> (sr) / freqHz)));

    std::vector<float> raw (static_cast<size_t> (excLength), 0.0f);
    OnePole scrapeLp;
    scrapeLp.setCutoff (static_cast<float> (sr), 1800.0f + 5200.0f * hard + 1800.0f * vel);

    for (int i = 0; i < excLength; ++i)
    {
        const float t = static_cast<float> (i) / static_cast<float> (std::max (1, contact));
        // Displacement release: a smooth half-cosine while the pick is in contact, then zero.
        float pulse = 0.0f;
        if (i < contact)
        {
            const float phase = static_cast<float> (i) / static_cast<float> (contact);
            pulse = 0.5f - 0.5f * std::cos (kPi * phase); // 0 -> 1
            // Differentiate-ish shape: the string is released, so the excitation is the slope.
            pulse = std::sin (kPi * phase);
        }
        const float noiseAmt = (0.03f + 0.06f * hard) * (0.35f + 0.65f * vel) * (i < scrape ? 1.0f : 0.0f);
        const float n = scrapeLp.process (rng.bipolar()) * noiseAmt;
        const float amp = (0.22f + 0.78f * vel) * (0.75f + 0.35f * hard);
        // A short displacement tail fills the first period without adding a pure sine,
        // which would swamp the upper partials of the higher strings.
        float body = 0.0f;
        if (i >= contact)
        {
            const float decay = std::exp (-4.5f * static_cast<float> (i - contact) / static_cast<float> (std::max (1, excLength - contact)));
            body = 0.18f * amp * decay * pulseShape (i, contact);
        }
        raw[static_cast<size_t> (i)] = (pulse * amp + body + n) * (1.0f - 0.12f * mute);
        (void) t;
    }

    for (int i = 0; i < excLength; ++i)
    {
        const float delayed = (i >= comb) ? raw[static_cast<size_t> (i - comb)] : 0.0f;
        excitation[static_cast<size_t> (i)] = raw[static_cast<size_t> (i)] - 0.92f * delayed;
    }

    // Humanize: tiny amplitude and a one-sample shift already handled by the caller.
    if (params.humanize > 0.0f)
    {
        const float g = 1.0f + params.humanize * 0.06f * rng.bipolar();
        for (int i = 0; i < excLength; ++i)
            excitation[static_cast<size_t> (i)] *= g;
    }
}

float StringVoice::nextExcitation() noexcept
{
    if (excIndex >= excLength)
        return 0.0f;
    return excitation[static_cast<size_t> (excIndex++)];
}

void StringVoice::pluck (const PluckParams& params)
{
    // Fast retrigger: keep a little of the previous vibration so the new pick
    // interrupts the old note without a click, then overwrite the loop.
    if (active)
    {
        for (float& s : delay)
            s *= 0.18f;
        for (float& s : pickupDelay)
            s *= 0.18f;
        lossState *= 0.18f;
        energyState *= 0.18f;
    }
    else
    {
        std::fill (delay.begin(), delay.end(), 0.0f);
        std::fill (pickupDelay.begin(), pickupDelay.end(), 0.0f);
        lossState = 0;
        energyState = 0;
    }

    configureLoop (params);
    injectExcitation (params);
    dispZ.fill (0.0f);
    apZ = 0;
    pickupApZ = 0;
    dcX = dcY = 0;
    releasing = false;
    releaseDamp = 1.0f;
    releaseCoeff = 1.0f;
    active = true;
    samplesSounding = 0;
    twoStage = 0.0f;
}

void StringVoice::release (float tightness)
{
    if (! active)
        return;
    releasing = true;
    // Tightness 0 lets the note ring; 1 stops it quickly but still fades, so no click.
    const float t = clamp (tightness, 0.0f, 1.0f);
    const float releaseMs = 90.0f - 72.0f * t;
    const float samples = std::max (8.0f, releaseMs * 0.001f * static_cast<float> (sr));
    releaseCoeff = std::pow (0.001f, 1.0f / samples);
}

void StringVoice::setPalmMute (float amount)
{
    palmMute = clamp (amount, 0.0f, 1.0f);
    if (! active)
        return;
    // Live mute changes the decay while the string is ringing.
    const float mute = palmMute;
    const float baseT60 = 6.5f;
    const float t60 = baseT60 * (1.0f - 0.92f * mute) + 0.07f * mute;
    const float period = 1.0f / std::max (20.0f, freqHz);
    loopGainTarget = std::pow (10.0f, -3.0f / std::max (1.0f, t60 / period));
    lossCoeff = clamp (lossCoeff * (1.0f - 0.55f * mute) + 0.05f * mute, 0.03f, 0.95f);
}

void StringVoice::setFrequency (float hz)
{
    freqHz = clamp (hz, 27.0f, static_cast<float> (sr) * 0.2f);
}

float StringVoice::processDispersion (float x) noexcept
{
    for (int i = 0; i < kDispersionStages; ++i)
    {
        const float a = dispA[static_cast<size_t> (i)];
        const float y = a * x + dispZ[static_cast<size_t> (i)];
        dispZ[static_cast<size_t> (i)] = x - a * y;
        x = y;
    }
    return x;
}

float StringVoice::processLoss (float x) noexcept
{
    lossState += lossCoeff * (x - lossState);
    return lossState;
}

float StringVoice::processPickup (float x) noexcept
{
    // Write current sample, read a delayed copy, form the position comb.
    pickupDelay[static_cast<size_t> (pickupWrite)] = x;
    const float d = clamp (pickupDelaySamples, 1.2f, static_cast<float> (delaySize - 4));
    const int i = static_cast<int> (d);
    const float frac = d - static_cast<float> (i);
    auto at = [&] (int behind) noexcept
    {
        int idx = pickupWrite - behind;
        while (idx < 0)
            idx += delaySize;
        return pickupDelay[static_cast<size_t> (idx)];
    };
    float delayed = lagrange3 (at (i - 1), at (i), at (i + 1), at (i + 2), frac);
    if (++pickupWrite >= delaySize)
        pickupWrite = 0;

    // Mild dispersion on the pickup delay so comb notches follow the stretched partials.
    const float a = -0.25f;
    const float y = a * delayed + pickupApZ;
    pickupApZ = delayed - a * y;
    delayed = y;

    float comb = x - 0.96f * delayed;
    comb = pickupLowShelf.process (comb);
    comb = pickupResonance.process (comb);
    comb = pickupAir.process (comb);
    return comb;
}

float StringVoice::process()
{
    if (! active)
        return 0.0f;

    float wave = readDelay (delaySamples);

    // Fractional-delay allpass for fine tuning.
    {
        const float y = apA * wave + apZ;
        apZ = wave - apA * y;
        wave = y;
    }

    wave = processDispersion (wave);
    wave = processLoss (wave);

    // Two-stage decay: the first ~180 ms loses energy a little faster, then the
    // fundamental settles into the longer tail measured on the dry references.
    twoStage += (1.0f - twoStage) * (1.0f - std::exp (-1.0f / (0.18f * static_cast<float> (sr))));
    const float early = 0.9982f + 0.0016f * twoStage;
    float g = loopGainTarget * early;

    if (releasing)
    {
        releaseDamp *= releaseCoeff;
        g *= releaseDamp;
    }

    // Palm mute also bleeds energy every sample, not only through the loop gain.
    if (palmMute > 0.001f)
        g *= (1.0f - 0.015f * palmMute);

    wave *= g;
    wave = flushDenorm (wave);

    const float exc = nextExcitation();
    writeDelay (wave + exc);

    // Observe the wave that includes the pick, so the attack is not delayed by one period.
    float out = processPickup (wave + exc);

    // DC blocker.
    const float dc = out - dcX + 0.995f * dcY;
    dcX = out;
    dcY = dc;
    out = dc;

    energyState = 0.995f * energyState + 0.005f * std::abs (out);
    ++samplesSounding;

    if (releasing && releaseDamp < 0.0008f)
    {
        active = false;
        midi = -1;
    }
    else if (! releasing && samplesSounding > static_cast<int> (sr * 0.05) && energyState < 1.0e-5f && excIndex >= excLength)
    {
        active = false;
        midi = -1;
    }

    if (! std::isfinite (out))
    {
        reset();
        return 0.0f;
    }
    return out;
}

} // namespace chug
