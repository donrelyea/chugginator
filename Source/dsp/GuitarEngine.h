#pragma once

#include "StringVoice.h"

#include <array>
#include <cstdint>

namespace chug
{

enum class TuningId : int
{
    SixEStandard = 0,
    SixDropD,
    SixDropC,
    BaritoneB,
    SevenBStandard,
    SevenDropA,
    EightFSharp,
    EightFStandard,
    Count
};

enum class PickupVoicing : int
{
    TightActiveBridge = 0,
    HighOutputPassiveBridge,
    Count
};

enum class GuitarModel : int
{
    ThickHumbucker = 0,
    BrightHumbucker,
    Count
};

enum class VelocityMode : int
{
    Normal = 0,
    Riffinator,
    Count
};

struct GuitarParams
{
    TuningId tuning = TuningId::SixEStandard;
    PickupVoicing pickup = PickupVoicing::TightActiveBridge;
    GuitarModel model = GuitarModel::ThickHumbucker;
    VelocityMode velocityMode = VelocityMode::Normal;
    float palmMute = 0.15f;
    float pickPosition = 0.13f;
    float pickHardness = 0.72f;
    float tightness = 0.55f;
    float humanize = 0.18f;
    bool pickGrit = true;
    bool autoPowerChord = false;
    float modWheel = 0.0f;
};

class GuitarEngine
{
public:
    void prepare (double sampleRate);
    void reset();
    void setParams (const GuitarParams& params);
    void noteOn (int midi, int velocity);
    void noteOff (int midi);
    void allNotesOff();
    void setModWheel (float value01);
    float process();
    int activeStrings() const;

    static int stringCount (TuningId tuning) noexcept;
    static int openMidi (TuningId tuning, int stringIndex) noexcept;
    static const char* tuningName (TuningId tuning) noexcept;
    static float scaleLengthInches (TuningId tuning) noexcept;

private:
    struct StringSlot
    {
        StringVoice primary;
        StringVoice secondary;
        int midi = -1;
        bool held = false;
        float velocityMute = 0.0f;
    };

    struct Pending
    {
        int samples = 0;
        int midi = 0;
        int velocity = 0;
        bool powerFifth = false;
    };

    int chooseString (int midi) const;
    int foldMidi (int midi) const;
    void startString (int stringIndex, int midi, int velocity, bool mutedHint);
    float muteAmountFor (int velocity) const;
    float strengthFor (int velocity) const;
    PluckParams makePluck (int stringIndex, int midi, int velocity, uint32_t seed) const;

    double sr = 48000.0;
    GuitarParams params;
    std::array<StringSlot, 8> strings;
    std::array<Pending, 16> pending {};
    int pendingCount = 0;
    uint32_t noteCounter = 1;
    Rng rng { 0x51f15eedu };
};

} // namespace chug
