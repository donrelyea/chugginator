#include "GuitarEngine.h"

#include <cmath>

namespace chug
{
namespace
{
constexpr int kOpen[static_cast<int> (TuningId::Count)][8] = {
    { 40, 45, 50, 55, 59, 64, -1, -1 }, // E standard
    { 38, 45, 50, 55, 59, 64, -1, -1 }, // Drop D
    { 36, 43, 48, 53, 57, 62, -1, -1 }, // Drop C
    { 35, 40, 45, 50, 54, 59, -1, -1 }, // Baritone B
    { 35, 40, 45, 50, 55, 59, 64, -1 }, // 7-string B
    { 33, 40, 45, 50, 55, 59, 64, -1 }, // 7-string Drop A
    { 30, 35, 40, 45, 50, 55, 59, 64 }, // 8-string F#
    { 29, 34, 39, 44, 49, 54, 58, 63 }, // 8-string F
};

constexpr int kCounts[static_cast<int> (TuningId::Count)] = { 6, 6, 6, 6, 7, 7, 8, 8 };

// Open-string inharmonicity measured on the dry references, then scaled by
// speaking length. Wound low strings are clearly stretched; plain strings are nearly harmonic.
constexpr float kOpenB6[6] = { 0.000168f, 0.000150f, 0.000070f, 0.000045f, 0.000032f, 0.000022f };

float inharmonicityFor (TuningId tuning, int stringIndex, int fret) noexcept
{
    const int n = GuitarEngine::stringCount (tuning);
    const int fromLow = stringIndex;
    float base = 0.00004f;
    if (n <= 6)
        base = kOpenB6[std::min (fromLow, 5)];
    else if (fromLow == 0)
        base = (tuning == TuningId::EightFStandard || tuning == TuningId::EightFSharp) ? 0.00024f : 0.00020f;
    else if (fromLow == 1)
        base = 0.00017f;
    else
        base = kOpenB6[std::min (fromLow - (n - 6), 5)];

    // Longer scales are slightly less stiff for the same pitch, and fretting shortens the string.
    const float scale = GuitarEngine::scaleLengthInches (tuning) / 25.5f;
    const float fretScale = std::pow (2.0f, static_cast<float> (fret) / 6.0f);
    return base * fretScale / (scale * scale);
}
} // namespace

int GuitarEngine::stringCount (TuningId tuning) noexcept
{
    const int i = static_cast<int> (tuning);
    if (i < 0 || i >= static_cast<int> (TuningId::Count))
        return 6;
    return kCounts[i];
}

int GuitarEngine::openMidi (TuningId tuning, int stringIndex) noexcept
{
    const int i = static_cast<int> (tuning);
    if (i < 0 || i >= static_cast<int> (TuningId::Count) || stringIndex < 0 || stringIndex >= 8)
        return -1;
    return kOpen[i][stringIndex];
}

const char* GuitarEngine::tuningName (TuningId tuning) noexcept
{
    switch (tuning)
    {
        case TuningId::SixEStandard: return "6-string E Standard";
        case TuningId::SixDropD: return "6-string Drop D";
        case TuningId::SixDropC: return "6-string Drop C";
        case TuningId::BaritoneB: return "Baritone B Standard";
        case TuningId::SevenBStandard: return "7-string B Standard";
        case TuningId::SevenDropA: return "7-string Drop A";
        case TuningId::EightFSharp: return "8-string F# Standard";
        case TuningId::EightFStandard: return "8-string F Standard";
        case TuningId::Count: break;
    }
    return "6-string E Standard";
}

float GuitarEngine::scaleLengthInches (TuningId tuning) noexcept
{
    switch (tuning)
    {
        case TuningId::BaritoneB: return 27.0f;
        case TuningId::SevenBStandard:
        case TuningId::SevenDropA: return 26.5f;
        case TuningId::EightFSharp:
        case TuningId::EightFStandard: return 27.0f;
        default: return 25.5f;
    }
}

void GuitarEngine::prepare (double sampleRate)
{
    sr = sampleRate > 8000.0 ? sampleRate : 48000.0;
    for (auto& s : strings)
    {
        s.primary.prepare (sr);
        s.secondary.prepare (sr);
    }
    reset();
}

void GuitarEngine::reset()
{
    for (auto& s : strings)
    {
        s.primary.reset();
        s.secondary.reset();
        s.midi = -1;
        s.held = false;
        s.velocityMute = 0.0f;
    }
    pendingCount = 0;
}

void GuitarEngine::setParams (const GuitarParams& next)
{
    const bool tuningChanged = next.tuning != params.tuning;
    params = next;
    params.palmMute = clamp (params.palmMute, 0.0f, 1.0f);
    params.pickPosition = clamp (params.pickPosition, 0.04f, 0.35f);
    params.pickHardness = clamp (params.pickHardness, 0.0f, 1.0f);
    params.tightness = clamp (params.tightness, 0.0f, 1.0f);
    params.humanize = clamp (params.humanize, 0.0f, 1.0f);
    params.modWheel = clamp (params.modWheel, 0.0f, 1.0f);
    if (tuningChanged)
        allNotesOff();

    const float knob = clamp (params.palmMute + params.modWheel * (1.0f - params.palmMute), 0.0f, 1.0f);
    for (auto& s : strings)
    {
        // Keep a note's velocity mute. Replacing it with the knob on every block
        // would undo Riffinator palm mutes immediately after the pluck.
        const float mute = clamp (std::max (knob, s.velocityMute), 0.0f, 1.0f);
        if (s.primary.isActive())
            s.primary.setPalmMute (mute);
        if (s.secondary.isActive())
            s.secondary.setPalmMute (mute);
    }
}

void GuitarEngine::setModWheel (float value01)
{
    params.modWheel = clamp (value01, 0.0f, 1.0f);
    setParams (params);
}

int GuitarEngine::foldMidi (int midi) const
{
    const int n = stringCount (params.tuning);
    const int low = openMidi (params.tuning, 0);
    const int high = openMidi (params.tuning, n - 1) + 22;
    int note = midi;
    while (note < low)
        note += 12;
    while (note > high)
        note -= 12;
    if (note < low)
        note = low;
    if (note > high)
        note = high;
    return note;
}

int GuitarEngine::chooseString (int midi) const
{
    const int n = stringCount (params.tuning);
    int best = -1;
    int bestFret = 99;
    for (int s = 0; s < n; ++s)
    {
        const int open = openMidi (params.tuning, s);
        const int fret = midi - open;
        if (fret < 0 || fret > 22)
            continue;
        // Lowest fret wins. Ties go to the lower string, which is where chugs live.
        if (fret < bestFret || (fret == bestFret && s < best))
        {
            bestFret = fret;
            best = s;
        }
    }
    if (best >= 0)
        return best;

    // Still nothing: nearest string.
    int nearest = 0;
    int nearestDist = 999;
    for (int s = 0; s < n; ++s)
    {
        const int dist = std::abs (midi - openMidi (params.tuning, s));
        if (dist < nearestDist)
        {
            nearestDist = dist;
            nearest = s;
        }
    }
    return nearest;
}

float GuitarEngine::muteAmountFor (int velocity) const
{
    const float knob = clamp (params.palmMute + params.modWheel * (1.0f - params.palmMute), 0.0f, 1.0f);
    if (params.velocityMode == VelocityMode::Riffinator)
    {
        // Observed Riffinator convention: palm-muted / unaccented notes sit near
        // velocity 70-90, accents and open hits near 108-124.
        float fromVel = 0.0f;
        if (velocity <= 92)
            fromVel = clamp ((100.0f - static_cast<float> (velocity)) / 28.0f, 0.45f, 1.0f);
        else if (velocity < 108)
            fromVel = clamp ((108.0f - static_cast<float> (velocity)) / 30.0f, 0.0f, 0.25f);
        return clamp (std::max (knob * 0.35f, fromVel), 0.0f, 1.0f);
    }
    return knob;
}

float GuitarEngine::strengthFor (int velocity) const
{
    const float v = clamp (static_cast<float> (velocity) / 127.0f, 0.02f, 1.0f);
    if (params.velocityMode == VelocityMode::Riffinator)
    {
        // In Riffinator mode, velocity mainly chooses mute vs accent. Strength stays in a musical range.
        if (velocity <= 92)
            return 0.55f + 0.25f * v;
        return 0.72f + 0.28f * v;
    }
    return 0.18f + 0.82f * std::pow (v, 0.85f);
}

PluckParams GuitarEngine::makePluck (int stringIndex, int midi, int velocity, uint32_t seed) const
{
    const int open = openMidi (params.tuning, stringIndex);
    const int fret = std::max (0, midi - open);
    const float mute = muteAmountFor (velocity);
    const float pitchHz = midiHz (midi);

    // Higher frets and thinner strings decay sooner. Low wound strings ring longer.
    const float lowString = stringIndex <= 1 ? 1.0f : 0.0f;
    PluckParams p;
    p.frequencyHz = pitchHz;
    p.inharmonicityB = inharmonicityFor (params.tuning, stringIndex, fret);
    const bool bright = params.model == GuitarModel::BrightHumbucker;
    if (bright)
        p.inharmonicityB *= 0.78f;
    // Thick PF300 notes drop about 13.5 dB from 50 to 800 ms. RG2820 rings longer
    // and keeps more upper partials.
    const float decayScale = bright ? 2.35f : 1.0f;
    // Open A and D ring longer than low E on the thicker bridge reference.
    // The brighter reference also holds its D string much longer than the first pass.
    const float stringRing = stringIndex == 0 ? 1.0f : (stringIndex == 1 ? 1.78f : (bright ? 2.45f : 1.98f));
    p.t60Low = decayScale * stringRing * (4.40f - 0.018f * static_cast<float> (fret)) * (0.97f + 0.04f * lowString);
    p.t60High = p.t60Low * ((bright ? 0.94f : 0.72f) + 0.04f * static_cast<float> (std::min (stringIndex, 4)));
    p.pickPosition = params.pickPosition;
    // Bridge pickup. Thick model sits a little farther from the bridge so the
    // fundamental and second partial stay closer to the PF300 balance.
    p.pickupPosition = (bright ? 0.080f : 0.086f) + 0.004f * static_cast<float> (stringIndex);
    p.brightModel = bright;
    p.velocity = strengthFor (velocity);
    p.hardness = params.pickHardness;
    p.palmMute = mute;
    p.humanize = params.humanize;
    p.pickGrit = params.pickGrit;
    p.stringIndex = stringIndex;
    p.fret = fret;
    p.seed = seed;
    p.activePickup = params.pickup == PickupVoicing::TightActiveBridge;

    // Small always-on variation keeps repeated chugs from sounding identical.
    // Timing stays on the MIDI event; only level, mute, and decay move a little.
    {
        Rng local (seed ^ 0xA5A5u);
        const float amount = 0.35f + 0.65f * params.humanize;
        p.pickPosition = clamp (p.pickPosition + amount * 0.012f * local.bipolar(), 0.05f, 0.32f);
        p.hardness = clamp (p.hardness + amount * 0.035f * local.bipolar(), 0.0f, 1.0f);
        p.velocity = clamp (p.velocity * (1.0f + amount * 0.045f * local.bipolar()), 0.05f, 1.0f);
        p.t60Low *= 1.0f + amount * 0.035f * local.bipolar();
        p.t60High *= 1.0f + amount * 0.040f * local.bipolar();
        if (p.palmMute > 0.25f)
            p.palmMute = clamp (p.palmMute + amount * 0.030f * local.bipolar(), 0.0f, 1.0f);
    }
    return p;
}

void GuitarEngine::startString (int stringIndex, int midi, int velocity, bool)
{
    auto& slot = strings[static_cast<size_t> (stringIndex)];
    const uint32_t seed = noteCounter * 747796405u + static_cast<uint32_t> (midi * 17 + velocity);
    ++noteCounter;
    auto pluck = makePluck (stringIndex, midi, velocity, seed);
    slot.primary.setMidiNote (midi);
    slot.primary.pluck (pluck);

    // Second polarization: slightly sharper, faster decay, quieter. This is the slow beating
    // heard on a real steel string after the pick attack.
    auto second = pluck;
    second.frequencyHz = pluck.frequencyHz * (1.0f + 0.0007f + 0.0004f * params.humanize);
    second.t60Low *= 0.72f;
    second.t60High *= 0.65f;
    second.velocity *= 0.28f;
    second.seed = seed ^ 0x9e3779b9u;
    second.pickGrit = false;
    slot.secondary.setMidiNote (midi);
    slot.secondary.pluck (second);
    slot.midi = midi;
    slot.held = true;
    slot.velocityMute = muteAmountFor (velocity);
}

void GuitarEngine::noteOn (int midi, int velocity)
{
    if (velocity <= 0)
    {
        noteOff (midi);
        return;
    }
    const int folded = foldMidi (midi);
    const int stringIndex = chooseString (folded);
    startString (stringIndex, folded, velocity, false);

    if (params.autoPowerChord)
    {
        const int fifth = foldMidi (folded + 7);
        if (fifth != folded)
        {
            // Natural downstroke: the fifth arrives a few milliseconds later.
            if (pendingCount < static_cast<int> (pending.size()))
            {
                const float strumMs = 6.0f + 8.0f * params.humanize;
                pending[static_cast<size_t> (pendingCount++)] = {
                    std::max (1, static_cast<int> (strumMs * 0.001 * sr)),
                    fifth,
                    std::max (1, velocity - 6),
                    true
                };
            }
        }
    }
}

void GuitarEngine::noteOff (int midi)
{
    const int folded = foldMidi (midi);
    for (int s = 0; s < 8; ++s)
    {
        auto& slot = strings[static_cast<size_t> (s)];
        if (slot.held && slot.midi == folded)
        {
            slot.primary.release (params.tightness);
            slot.secondary.release (params.tightness);
            slot.held = false;
        }
    }
}

void GuitarEngine::allNotesOff()
{
    for (auto& slot : strings)
    {
        if (slot.primary.isActive())
            slot.primary.release (1.0f);
        if (slot.secondary.isActive())
            slot.secondary.release (1.0f);
        slot.held = false;
        slot.midi = -1;
        slot.velocityMute = 0.0f;
    }
    pendingCount = 0;
}

float GuitarEngine::process()
{
    for (int i = 0; i < pendingCount;)
    {
        auto& p = pending[static_cast<size_t> (i)];
        if (--p.samples <= 0)
        {
            const int stringIndex = chooseString (p.midi);
            startString (stringIndex, p.midi, p.velocity, false);
            pending[static_cast<size_t> (i)] = pending[static_cast<size_t> (pendingCount - 1)];
            --pendingCount;
        }
        else
        {
            ++i;
        }
    }

    float mix = 0.0f;
    const int n = stringCount (params.tuning);
    for (int s = 0; s < n; ++s)
    {
        mix += strings[static_cast<size_t> (s)].primary.process();
        mix += strings[static_cast<size_t> (s)].secondary.process();
    }

    // Passive high-output voicing keeps a little more level variation.
    const float gain = params.pickup == PickupVoicing::TightActiveBridge ? 0.22f : 0.18f;
    return mix * gain;
}

int GuitarEngine::activeStrings() const
{
    int n = 0;
    for (const auto& s : strings)
        if (s.primary.isActive())
            ++n;
    return n;
}

} // namespace chug
