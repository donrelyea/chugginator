#include "Presets.h"
#include "Parameters.h"

namespace chug
{
namespace
{
juce::File gPresetOverride;

void setFloat (juce::AudioProcessorValueTreeState& state, const juce::String& id, float value)
{
    if (auto* p = state.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void setChoice (juce::AudioProcessorValueTreeState& state, const juce::String& id, int index)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (state.getParameter (id)))
        p->setValueNotifyingHost (p->convertTo0to1 (static_cast<float> (index)));
}

void setBool (juce::AudioProcessorValueTreeState& state, const juce::String& id, bool on)
{
    setFloat (state, id, on ? 1.0f : 0.0f);
}

struct Patch
{
    int tuning = 2;
    int pickup = 0;
    int model = 0;
    int velMode = 1;
    float palm = 0.22f;
    float pickPos = 0.24f;
    float hard = 0.78f;
    float tight = 0.7f;
    float human = 0.2f;
    bool chord = false;
    float inTrim = 0.0f;
    float boost = 0.5f;
    float gain = 0.72f;
    float master = 0.5f;
    float bass = 0.42f;
    float mid = 0.38f;
    float treble = 0.6f;
    float cab = 1.0f;
    bool di = false;
    float dbl = 0.35f;
    float eq[7] { 0, 0, 0, 0, 0, 0, 0 };
    bool lim = true;
    float outTrim = -1.0f;
};
} // namespace

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> presets {
        { "Thrash", "Rhythm" },
        { "Modern Chug", "Rhythm" },
        { "Djent", "Rhythm" },
        { "Deathcore", "Rhythm" },
        { "Doom", "Rhythm" },
        { "Dry DI", "Utility" },
        { "Chugginez 300", "Guitar" },
        { "Chugginez 2820", "Guitar" },
    };
    return presets;
}

void applyFactoryPreset (juce::AudioProcessorValueTreeState& state, int index)
{
    Patch p;
    switch (index)
    {
        case 0: // Thrash
            p.tuning = 0; p.pickup = 1; p.palm = 0.28f; p.pickPos = 0.22f; p.hard = 0.82f;
            p.tight = 0.74f; p.gain = 0.62f; p.boost = 0.4f; p.mid = 0.55f; p.treble = 0.66f;
            p.bass = 0.4f; p.dbl = 0.25f; p.eq[1] = -1.5f; p.eq[4] = 1.5f; p.eq[5] = 2.0f;
            break;
        case 1: // Modern Chug
            p.tuning = 2; p.pickup = 0; p.palm = 0.2f; p.pickPos = 0.2f; p.hard = 0.8f;
            p.tight = 0.78f; p.gain = 0.74f; p.boost = 0.58f; p.mid = 0.34f; p.bass = 0.4f;
            p.treble = 0.62f; p.dbl = 0.45f; p.eq[0] = -2.0f; p.eq[2] = -1.5f; p.eq[5] = 1.5f;
            break;
        case 2: // Djent
            p.tuning = 6; p.pickup = 0; p.palm = 0.34f; p.pickPos = 0.16f; p.hard = 0.88f;
            p.tight = 0.86f; p.gain = 0.7f; p.boost = 0.66f; p.mid = 0.3f; p.bass = 0.36f;
            p.treble = 0.64f; p.dbl = 0.3f; p.human = 0.12f; p.eq[0] = -3.0f; p.eq[3] = -2.0f; p.eq[5] = 2.5f;
            break;
        case 3: // Deathcore
            p.tuning = 5; p.pickup = 0; p.palm = 0.26f; p.pickPos = 0.18f; p.hard = 0.84f;
            p.tight = 0.8f; p.gain = 0.8f; p.boost = 0.6f; p.mid = 0.32f; p.bass = 0.44f;
            p.treble = 0.55f; p.dbl = 0.5f; p.eq[1] = -2.0f; p.eq[4] = 1.0f;
            break;
        case 4: // Doom
            p.tuning = 3; p.pickup = 1; p.palm = 0.12f; p.pickPos = 0.34f; p.hard = 0.55f;
            p.tight = 0.4f; p.gain = 0.58f; p.boost = 0.28f; p.mid = 0.52f; p.bass = 0.62f;
            p.treble = 0.42f; p.dbl = 0.2f; p.human = 0.3f; p.eq[0] = 2.0f; p.eq[5] = -1.5f;
            break;
        case 5: // Dry DI
            p.tuning = 0; p.pickup = 0; p.model = 0; p.di = true; p.cab = 0.0f; p.dbl = 0.0f;
            p.gain = 0.2f; p.boost = 0.0f; p.lim = true; p.outTrim = 0.0f; p.palm = 0.1f;
            p.velMode = 0;
            break;
        case 6: // Chugginez 300: thicker, darker bridge-humbucker string
            p.tuning = 0; p.pickup = 1; p.model = 0; p.palm = 0.16f; p.pickPos = 0.30f;
            p.hard = 0.62f; p.tight = 0.58f; p.human = 0.2f; p.gain = 0.66f; p.boost = 0.38f;
            p.bass = 0.56f; p.mid = 0.48f; p.treble = 0.46f; p.dbl = 0.28f;
            p.eq[0] = 1.5f; p.eq[2] = 1.0f; p.eq[5] = -1.0f; p.velMode = 1;
            break;
        case 7: // Chugginez 2820: brighter 25.5-inch bridge humbucker
        default:
            p.tuning = 0; p.pickup = 0; p.model = 1; p.palm = 0.2f; p.pickPos = 0.18f;
            p.hard = 0.84f; p.tight = 0.74f; p.human = 0.16f; p.gain = 0.72f; p.boost = 0.55f;
            p.bass = 0.4f; p.mid = 0.36f; p.treble = 0.68f; p.dbl = 0.34f;
            p.eq[0] = -1.5f; p.eq[4] = 1.5f; p.eq[5] = 2.0f; p.velMode = 1;
            break;
    }

    setChoice (state, Param::tuning, p.tuning);
    setChoice (state, Param::pickup, p.pickup);
    setChoice (state, Param::guitarModel, p.model);
    setChoice (state, Param::velMode, p.velMode);
    setFloat (state, Param::palmMute, p.palm);
    setFloat (state, Param::pickPos, p.pickPos);
    setFloat (state, Param::pickHard, p.hard);
    setFloat (state, Param::tightness, p.tight);
    setFloat (state, Param::humanize, p.human);
    setBool (state, Param::pickGrit, true);
    setBool (state, Param::autoChord, p.chord);
    setFloat (state, Param::inputTrim, p.inTrim);
    setFloat (state, Param::boost, p.boost);
    setFloat (state, Param::ampGain, p.gain);
    setFloat (state, Param::ampMaster, p.master);
    setFloat (state, Param::bass, p.bass);
    setFloat (state, Param::mid, p.mid);
    setFloat (state, Param::treble, p.treble);
    setFloat (state, Param::cab, p.cab);
    setBool (state, Param::diMode, p.di);
    setFloat (state, Param::doubleTrack, p.dbl);
    for (int i = 0; i < 7; ++i)
        setFloat (state, eqParamId (i), p.eq[i]);
    setBool (state, Param::limiter, p.lim);
    setFloat (state, Param::outputTrim, p.outTrim);
}

juce::File userPresetDirectory()
{
    if (gPresetOverride != juce::File())
        return gPresetOverride;
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Relyea")
        .getChildFile ("Chugginator")
        .getChildFile ("Presets");
}

void setUserPresetDirectoryOverride (const juce::File& dir)
{
    gPresetOverride = dir;
}

juce::Array<juce::File> scanUserPresets()
{
    auto dir = userPresetDirectory();
    dir.createDirectory();
    return dir.findChildFiles (juce::File::findFiles, false, "*.chugpreset");
}

bool saveUserPreset (juce::AudioProcessorValueTreeState& state, const juce::File& file)
{
    auto xml = state.copyState().createXml();
    if (xml == nullptr)
        return false;
    file.getParentDirectory().createDirectory();
    return xml->writeTo (file);
}

bool loadUserPreset (juce::AudioProcessorValueTreeState& state, const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return false;
    state.replaceState (juce::ValueTree::fromXml (*xml));
    return true;
}

} // namespace chug
