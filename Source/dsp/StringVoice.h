#pragma once

#include "DspUtil.h"

#include <array>
#include <vector>

namespace chug
{

struct PluckParams
{
    float frequencyHz = 82.41f;
    float inharmonicityB = 0.00016f;
    float t60Low = 8.0f;
    float t60High = 2.4f;
    float pickPosition = 0.14f;   // fraction of speaking length from the bridge
    float pickupPosition = 0.12f; // fraction of speaking length from the bridge
    float velocity = 0.8f;        // 0..1
    float hardness = 0.65f;       // 0 soft .. 1 hard
    float palmMute = 0.0f;        // 0 open .. 1 tight mute
    float humanize = 0.0f;
    uint32_t seed = 1;
    bool activePickup = true;
    bool brightModel = false;
    bool pickGrit = true;
    int stringIndex = 0;
    int fret = 0;
};

// Digital-waveguide model of one picked steel string, observed by a magnetic pickup.
// The loop carries dispersion, pitch-dependent loss, and a two-stage decay.
// The pickup is a dispersive position comb plus the pickup's electrical resonance.
class StringVoice
{
public:
    void prepare (double sampleRate);
    void reset();
    void pluck (const PluckParams& params);
    void release (float tightness);
    void setPalmMute (float amount);
    void setFrequency (float hz);
    float process();
    bool isActive() const noexcept { return active; }
    float energy() const noexcept { return energyState; }
    int midiNote() const noexcept { return midi; }
    void setMidiNote (int n) noexcept { midi = n; }

private:
    static constexpr int kDispersionStages = 6;
    static constexpr int kMaxDelay = 8192;

    float readDelay (float delaySamples) const noexcept;
    void writeDelay (float x) noexcept;
    float processDispersion (float x) noexcept;
    float processLoss (float x) noexcept;
    float processPickup (float x) noexcept;
    void configureLoop (const PluckParams& params);
    void designDispersion (float f0, float B);
    float loopPhaseDelay (float freq) const noexcept;
    float allpassPhaseDelay (float coeff, float freq) const noexcept;
    void injectExcitation (const PluckParams& params);
    float nextExcitation() noexcept;
    float nextPickGrit() noexcept;

    double sr = 48000.0;
    std::vector<float> delay;
    int writePos = 0;
    int delaySize = 0;

    float delaySamples = 100.0f;
    float fracDelay = 0.0f;
    float apZ = 0.0f; // first-order allpass state for fractional delay
    float apA = 0.0f;

    std::array<float, kDispersionStages> dispA {};
    std::array<float, kDispersionStages> dispZ {};

    float lossState = 0.0f;
    float lossState2 = 0.0f;
    float lossCoeff = 0.2f;
    float loopGain = 0.999f;
    float loopGainTarget = 0.999f;
    float brightness = 0.5f;
    float baseT60Low = 3.4f;
    float baseT60High = 1.6f;
    float openLossCoeff = 0.28f;
    bool brightModel = false;
    bool activePickup = true;
    void applyMuteDamping (float amount) noexcept;
    void retuneFundamental() noexcept;

    // Pickup comb with a short dispersive delay.
    std::vector<float> pickupDelay;
    int pickupWrite = 0;
    float pickupDelaySamples = 8.0f;
    float pickupApZ = 0.0f;
    float pickupApA = 0.0f;
    Biquad pickupResonance;
    Biquad pickupPresence;
    Biquad pickupLowShelf;
    int stringIndex = 0;
    OnePole pickupAir;
    Biquad muteTone;
    float pickupMix = 1.0f;

    // Excitation playback.
    std::vector<float> excitation;
    int excIndex = 0;
    int excLength = 0;
    bool gritOn = false;
    int gritLeft = 0;
    int gritLength = 0;
    float gritGain = 0.0f;
    float gritHp = 0.0f;
    float gritLp = 0.0f;
    float knockZ1 = 0.0f;
    float knockZ2 = 0.0f;
    float knockA1 = 0.0f;
    float knockA2 = 0.0f;
    float knockGain = 0.0f;
    float gritLpCoeff = 0.2f;
    float gritHpCoeff = 0.08f;
    float gritChatter = 2.5f;
    float gritPhase = 0.0f;
    Rng gritRng;

    float dcX = 0, dcY = 0;
    float energyState = 0;
    float palmMute = 0;
    float pendingMute = 0;
    float releaseDamp = 1.0f;
    float releaseCoeff = 1.0f;
    bool releasing = false;
    bool active = false;
    int midi = -1;
    int samplesSounding = 0;
    float twoStage = 0.0f;
    float muteBlend = 0.0f;
    float muteFade = 1.0f;
    float freqHz = 82.41f;
    Rng rng;
};

} // namespace chug
