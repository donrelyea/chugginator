#pragma once

#include "DspUtil.h"

#include <array>

namespace chug
{

struct AmpParams
{
    float inputTrimDb = 0.0f;
    float boost = 0.35f;
    float ampGain = 0.62f;
    float ampMaster = 0.55f;
    float bass = 0.48f;
    float mid = 0.42f;
    float treble = 0.58f;
    float cabMix = 1.0f;     // 0 = amp direct, 1 = cabinet
    bool diMode = false;
    float doubleTrack = 0.0f; // 0..1
    std::array<float, 7> eqDb {};
    bool limiterOn = true;
    float outputTrimDb = 0.0f;
};

class AmpChain
{
public:
    void prepare (double sampleRate);
    void reset();
    void setParams (const AmpParams& params);
    void process (float* left, float* right, int numSamples, const float* monoIn);

    float inputPeak() const noexcept { return inPeak; }
    float outputPeak() const noexcept { return outPeak; }

private:
    float processMono (float x);
    float processCab (float x, int channel);
    void updateFilters();

    double sr = 48000.0;
    AmpParams params;

    Biquad tightHp;
    Biquad boostShelf;
    Biquad ampHp;
    Biquad toneBass;
    Biquad toneMid;
    Biquad toneTreble;
    Biquad cabHp[2];
    Biquad cabBody[2];
    Biquad cabPresence[2];
    Biquad cabLp[2];
    Biquad eq[2][7];
    OnePole cabSmooth[2];

    // Stereo double: short modulated delay, opposite side.
    std::array<float, 8192> dbl {};
    int dblWrite = 0;
    float dblPhase = 0.0f;

    float limGain = 1.0f;
    float gateEnv = 0.0f;
    float gatePeak = 0.0f;
    float gateGain = 1.0f;
    float inPeak = 0.0f;
    float outPeak = 0.0f;
    float dcX = 0, dcY = 0;
};

} // namespace chug
