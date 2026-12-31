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
    lossState2 = 0;
    pickupResonance.reset();
    pickupPresence.reset();
    pickupLowShelf.reset();
    pickupAir.reset();
    muteTone.reset();
    dcX = dcY = 0;
    energyState = 0;
    active = false;
    releasing = false;
    releaseDamp = 1.0f;
    excIndex = excLength = 0;
    gritLeft = 0;
    gritOn = false;
    midi = -1;
    samplesSounding = 0;
    twoStage = 0;
    muteBlend = 0;
    muteFade = 1.0f;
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
    brightModel = params.brightModel;
    activePickup = params.activePickup;
    stringIndex = params.stringIndex;
    baseT60Low = std::max (0.4f, params.t60Low);
    baseT60High = std::max (0.2f, params.t60High);
    pendingMute = clamp (params.palmMute, 0.0f, 1.0f);
    // The pick strike stays bright for the first ~22 ms. Palm damping starts after that.
    palmMute = 0.0f;

    // Low E stays dark, including fretted notes. A and D open up so their bodies
    // keep the measured upper partials. The brighter model stays ahead of the thick one.
    const float stringLift = params.stringIndex <= 0 ? 0.0f
        : (params.stringIndex == 1 ? 0.22f : 0.38f);
    const float fretDark = params.stringIndex <= 0 ? 0.10f * clamp (static_cast<float> (params.fret) / 7.0f, 0.0f, 1.0f) : 0.0f;
    const float freqNorm = clamp ((freqHz - 80.0f) / 120.0f, 0.0f, 1.0f);
    const float openBright = brightModel
        ? clamp (0.36f + 0.28f * freqNorm + 0.55f * stringLift - 0.4f * fretDark, 0.30f, 0.94f)
        : clamp (0.25f + 0.22f * freqNorm + 0.85f * stringLift - fretDark, 0.22f, 0.94f);
    brightness = openBright;
    const float highRatio = clamp (baseT60High / std::max (0.05f, baseT60Low), 0.18f, 1.0f);
    openLossCoeff = brightModel
        ? clamp (0.26f + 0.50f * brightness * (0.52f + 0.48f * highRatio), 0.22f, 0.92f)
        : clamp (0.20f + 0.54f * brightness * (0.48f + 0.52f * highRatio), 0.17f, 0.88f);
    applyMuteDamping (0.0f);
    lossState = 0.0f;
    lossState2 = 0.0f;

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
    retuneFundamental();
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

    // Bridge humbucker: mild resonance, then a dark top that matches the reference DI.
    // Thick model follows the darker bridge reference. Bright model keeps more upper
    // partials, closer to the brighter 25.5-inch bridge reference.
    const float modelLift = brightModel ? 980.0f : 0.0f;
    const float resHz = (activePickup ? 1560.0f : 1380.0f) + modelLift + 3.0f * freqHz;
    const float resQ = activePickup ? 0.80f : 1.00f;
    pickupResonance.setLowpass (static_cast<float> (sr), clamp (resHz, 1200.0f, 5200.0f), resQ);
    // A and D need the upper-mid partials that the thicker and brighter references keep.
    // Low E stays without this lift so its body does not get brighter.
    if (stringIndex <= 0)
        pickupPresence.setPeak (static_cast<float> (sr), 700.0f, 0.8f, 0.0f);
    else if (stringIndex == 1)
        pickupPresence.setPeak (static_cast<float> (sr), 640.0f, 0.85f, brightModel ? 1.2f : 4.2f);
    else
        pickupPresence.setPeak (static_cast<float> (sr), 740.0f, 0.62f, brightModel ? 1.6f : 8.0f);
    pickupLowShelf.setLowShelf (static_cast<float> (sr), activePickup ? 165.0f : 135.0f,
                                brightModel ? 3.0f : (activePickup ? 2.4f : 3.2f));
    const float airLift = params.stringIndex <= 0 ? 0.0f : (params.stringIndex == 1 ? 420.0f : 780.0f);
    const float air = (brightModel ? 1760.0f : 1240.0f) + (brightModel ? 4.4f : 6.2f) * freqHz + airLift;
    pickupAir.setCutoff (static_cast<float> (sr), clamp (air, brightModel ? 1680.0f : 1280.0f, 7200.0f));
    pickupResonance.reset();
    pickupPresence.reset();
    pickupLowShelf.reset();
    pickupAir.reset();
    muteTone.reset();
}

void StringVoice::injectExcitation (const PluckParams& params)
{
    rng = Rng (params.seed ? params.seed : 1u);
    const float vel = clamp (params.velocity, 0.02f, 1.0f);
    const float hard = clamp (params.hardness, 0.0f, 1.0f);
    const float mute = clamp (params.palmMute, 0.0f, 1.0f);

    // Contact time: a hard pick leaves the string sooner and keeps more high partials.
    // Reference attacks rise in about 1.7 ms, with a short pick scrape rather than a dull click.
    const float contactMs = (1.62f - 0.88f * hard) * (1.0f + 0.28f * (1.0f - vel)) * (1.0f + 0.30f * mute);
    const int contact = std::max (6, static_cast<int> (contactMs * 0.001 * sr));
    const int scrape = std::max (contact + 2, static_cast<int> ((0.0032f + 0.0028f * (1.0f - hard)) * sr));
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
    OnePole bodyLp;
    const float scrapeHz = params.brightModel ? (860.0f + 1900.0f * hard + 420.0f * vel)
                                              : (900.0f + 1650.0f * hard + 460.0f * vel);
    scrapeLp.setCutoff (static_cast<float> (sr), scrapeHz);
    const float stringAir = params.stringIndex <= 0 ? 0.0f : (params.stringIndex == 1 ? 280.0f : 520.0f);
    bodyLp.setCutoff (static_cast<float> (sr), params.brightModel ? (860.0f + 1400.0f * hard + 1.2f * freqHz + stringAir)
                                                                  : (760.0f + 980.0f * hard + 1.6f * freqHz + stringAir));

    for (int i = 0; i < excLength; ++i)
    {
        // Displacement release: a smooth half-cosine while the pick is in contact, then zero.
        float pulse = 0.0f;
        if (i < contact)
        {
            const float phase = static_cast<float> (i) / static_cast<float> (contact);
            // Slope of a raised-cosine displacement: strongest in the middle of contact.
            pulse = std::sin (kPi * phase);
        }
        const float noiseAmt = (params.brightModel ? (0.016f + 0.034f * hard) : (0.012f + 0.026f * hard))
            * (0.40f + 0.60f * vel) * (i < scrape ? 1.0f : 0.0f);
        const float n = scrapeLp.process (rng.bipolar()) * noiseAmt;
        const float amp = (0.24f + 0.76f * vel) * (0.78f + 0.28f * hard);
        // A short, lowpassed tail fills the first period so the fundamental speaks
        // without a bright periodic buzz.
        float body = 0.0f;
        if (i >= contact)
        {
            const float decay = std::exp (-5.2f * static_cast<float> (i - contact) / static_cast<float> (std::max (1, excLength - contact)));
            body = (params.brightModel ? 0.14f : 0.20f) * amp * decay * pulseShape (i, std::max (contact, period / 3));
        }
        raw[static_cast<size_t> (i)] = bodyLp.process (pulse * amp + body + n);
    }

    for (int i = 0; i < excLength; ++i)
    {
        const float delayed = (i >= comb) ? raw[static_cast<size_t> (i - comb)] : 0.0f;
        excitation[static_cast<size_t> (i)] = raw[static_cast<size_t> (i)] - 0.82f * delayed;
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

float StringVoice::nextPickGrit() noexcept
{
    if (! gritOn || gritLeft <= 0 || gritLength <= 0)
        return 0.0f;
    const int i = gritLength - gritLeft;
    --gritLeft;
    const float t = static_cast<float> (i) / static_cast<float> (gritLength);
    const float rise = clamp (static_cast<float> (i) / std::max (1.0f, 0.0004f * static_cast<float> (sr)), 0.0f, 1.0f);
    const float env = rise * std::exp (-3.2f * t)
        * (0.68f + 0.32f * std::sin (2.0f * kPi * (gritChatter * t + gritPhase)));
    const float noise = gritRng.bipolar();
    gritLp += gritLpCoeff * (noise - gritLp);
    gritHp += gritHpCoeff * (gritLp - gritHp);
    const float knockIn = (i < static_cast<int> (0.0012 * sr)) ? noise : 0.0f;
    const float knock = knockIn - knockA1 * knockZ1 - knockA2 * knockZ2;
    knockZ2 = knockZ1;
    knockZ1 = knock;
    const float knockEnv = std::exp (-static_cast<float> (i) / std::max (1.0f, 0.006f * static_cast<float> (sr)));
    return (gritLp - gritHp) * env * gritGain + knock * knockGain * knockEnv;
}

void StringVoice::pluck (const PluckParams& params)
{
    // Fast retrigger: keep a little of the previous vibration so the new pick
    // interrupts the old note without a click, then overwrite the loop.
    if (active)
    {
        // A new pick replaces the old vibration. Muted retriggers keep only a
        // trace of the previous chug so the notes do not melt together.
        const float keep = params.palmMute > 0.35f ? 0.035f : 0.10f;
        for (float& s : delay)
            s *= keep;
        for (float& s : pickupDelay)
            s *= keep;
        lossState *= keep;
        lossState2 *= keep;
        energyState *= keep;
    }
    else
    {
        std::fill (delay.begin(), delay.end(), 0.0f);
        std::fill (pickupDelay.begin(), pickupDelay.end(), 0.0f);
        lossState = 0;
        lossState2 = 0;
        energyState = 0;
    }

    configureLoop (params);
    injectExcitation (params);
    gritOn = params.pickGrit;
    gritRng = Rng ((params.seed ? params.seed : 1u) ^ 0x51ed270bu);
    const float mute = clamp (params.palmMute, 0.0f, 1.0f);
    const float hard = clamp (params.hardness, 0.0f, 1.0f);
    const float vel = clamp (params.velocity, 0.02f, 1.0f);
    const float gritMs = (mute > 0.45f ? 4.8f : 6.4f) + 1.8f * gritRng.uni();
    gritLength = std::max (8, static_cast<int> (gritMs * 0.001 * sr));
    gritLeft = gritOn ? gritLength : 0;
    gritGain = gritOn ? (0.085f + 0.070f * hard) * (0.55f + 0.45f * vel) * (0.84f + 0.28f * gritRng.uni()) : 0.0f;
    const float gritHz = ((params.brightModel ? 5600.0f : 4800.0f) + 1200.0f * hard) * (mute > 0.45f ? 0.86f : 1.0f);
    gritLpCoeff = clamp (1.0f - std::exp (-2.0f * 3.14159265f * gritHz / static_cast<float> (sr)), 0.05f, 0.95f);
    gritHpCoeff = clamp (1.0f - std::exp (-2.0f * 3.14159265f * (1100.0f + 500.0f * hard) / static_cast<float> (sr)), 0.02f, 0.6f);
    gritChatter = 2.2f + 3.2f * gritRng.uni();
    gritPhase = gritRng.uni();
    gritHp = 0.0f;
    gritLp = 0.0f;
    knockZ1 = 0.0f;
    knockZ2 = 0.0f;
    // A short mid knock gives the pick attack the 600-1500 Hz body heard on the references.
    const float knockHz = 980.0f + 280.0f * hard + 80.0f * gritRng.bipolar();
    const float w = 2.0f * 3.14159265f * knockHz / static_cast<float> (sr);
    const float r = 0.992f;
    knockA1 = -2.0f * r * std::cos (w);
    knockA2 = r * r;
    knockGain = gritOn ? (0.020f + 0.016f * hard) * (0.6f + 0.4f * vel) : 0.0f;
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
    muteBlend = 0.0f;
    muteFade = 1.0f;
    muteTone.reset();
}

void StringVoice::release (float tightness)
{
    if (! active)
        return;
    releasing = true;
    // Tightness 0 lets the note ring; 1 stops it quickly but still fades, so no click.
    const float t = clamp (tightness, 0.0f, 1.0f);
    // Muted notes must clear before the next 16th. Open notes keep the longer release.
    const float releaseMs = pendingMute > 0.35f ? (16.0f - 8.0f * t) : (90.0f - 72.0f * t);
    const float samples = std::max (8.0f, releaseMs * 0.001f * static_cast<float> (sr));
    releaseCoeff = std::pow (0.001f, 1.0f / samples);
}

void StringVoice::applyMuteDamping (float amount) noexcept
{
    palmMute = clamp (amount, 0.0f, 1.0f);
    const float mute = palmMute;
    // Palm contact shortens the tail and strips upper partials, but a muted low E
    // still has a residual fundamental after a few hundred milliseconds.
    // Tight palm mutes decay fast enough to leave a short gap before the next
    // 16th at chug tempos. Light mute stays closer to an open note.
    const float tight = mute * mute;
    const float t60Low = baseT60Low * (1.0f - 0.78f * mute) + (0.42f - 0.22f * tight) * mute;
    const float period = 1.0f / std::max (20.0f, freqHz);
    const float loopsPerT60 = std::max (1.0f, t60Low / period);
    loopGainTarget = std::pow (10.0f, -3.0f / loopsPerT60);
    loopGain = loopGainTarget;
    // Keep the loop loss from becoming so dark that the one-pole phase delay
    // pulls muted notes flat. Extra mute darkness is applied after the pickup.
    const float mutedLoss = brightModel ? 0.20f : 0.17f;
    lossCoeff = clamp (openLossCoeff * (1.0f - 0.55f * mute) + mutedLoss * mute, 0.14f, 0.95f);
    const float muteHz = (brightModel ? 340.0f : 230.0f) + 0.70f * freqHz;
    muteTone.setLowpass (static_cast<float> (sr), muteHz, 0.75f);
}

void StringVoice::retuneFundamental() noexcept
{
    const float target = static_cast<float> (sr) / std::max (20.0f, freqHz);
    delaySamples = clamp (delaySamples + (target - loopPhaseDelay (freqHz)), 3.0f, static_cast<float> (delaySize - 8));
}

void StringVoice::setPalmMute (float amount)
{
    const float next = clamp (amount, 0.0f, 1.0f);
    if (! active)
    {
        palmMute = next;
        return;
    }
    pendingMute = next;
    if (samplesSounding < static_cast<int> (0.022 * sr))
        return;
    if (std::abs (next - palmMute) < 0.002f)
        return;
    applyMuteDamping (next);
    retuneFundamental();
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
    // A mild second pole on the lowest thick-model notes keeps low E dark
    // without crushing the A and D strings.
    if (! brightModel && freqHz < 96.0f && palmMute < 0.2f)
    {
        const float c2 = clamp (lossCoeff * 1.22f, 0.10f, 0.94f);
        lossState2 += c2 * (lossState - lossState2);
        return lossState2;
    }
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
    comb = pickupPresence.process (comb);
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

    // Two-stage decay: the first ~140 ms loses energy a little faster, then the
    // fundamental settles into the tail measured on the dry references.
    twoStage += (1.0f - twoStage) * (1.0f - std::exp (-1.0f / (0.14f * static_cast<float> (sr))));
    const float early = (brightModel ? 0.99945f : 0.99905f) + (brightModel ? 0.00048f : 0.00082f) * twoStage;
    float g = loopGainTarget * early;

    if (releasing)
    {
        releaseDamp *= releaseCoeff;
        g *= releaseDamp;
    }

    // A light mute bleed keeps chugs tight without killing the residual body.
    if (palmMute > 0.001f)
        g *= (1.0f - 0.0024f * palmMute);

    wave *= g;
    wave = flushDenorm (wave);

    const float exc = nextExcitation();
    writeDelay (wave + exc);

    // Observe the wave that includes the pick, so the attack is not delayed by one period.
    float out = processPickup (wave + exc);
    // Pick scrape is heard at the pickup, after the dark string filters, and only
    // for the first few milliseconds so the body of the note stays unchanged.
    out += nextPickGrit();

    if (palmMute > 0.02f)
    {
        // Leave the first ~24 ms bright, including the pick scrape, then darken the muted body.
        const float held = samplesSounding < static_cast<int> (0.024 * sr) ? 0.0f : 1.0f;
        muteBlend += (held - muteBlend) * (1.0f - std::exp (-1.0f / (0.030f * static_cast<float> (sr))));
        const float muted = muteTone.process (out);
        const float mix = palmMute * muteBlend;
        out = out + mix * (muted - out);
    }

    // DC blocker.
    const float dc = out - dcX + 0.995f * dcY;
    dcX = out;
    dcY = dc;
    out = dc;

    // After the pick attack, a tight mute fades the tail so consecutive chugs
    // stay separate, including through a distorted amp.
    if (palmMute > 0.40f)
    {
        const float t = static_cast<float> (samplesSounding) / static_cast<float> (sr);
        const float start = 0.030f;
        if (t > start)
        {
            // Deep enough that a high-gain amp still leaves a short gap between chugs.
            const float fadeSec = 0.026f + 0.016f * (1.0f - palmMute);
            const float target = std::exp (-(t - start) / fadeSec);
            muteFade += 0.12f * (target - muteFade);
            out *= muteFade;
        }
    }

    energyState = 0.995f * energyState + 0.005f * std::abs (out);
    ++samplesSounding;
    if (pendingMute > 0.02f && palmMute < pendingMute - 0.002f
        && samplesSounding >= static_cast<int> (0.022 * sr))
    {
        applyMuteDamping (pendingMute);
        retuneFundamental();
    }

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
