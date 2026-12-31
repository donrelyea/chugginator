# Chugginator

Chugginator is a metal rhythm guitar instrument by Relyea. Version 1 focuses on tight palm-muted chugs, ringing open notes, and power chords. The dry guitar is synthesized from a physical model of a picked steel string and a magnetic pickup. No guitar samples are played back.

Formats: VST3, AU, and Standalone. macOS builds are universal (`arm64` + `x86_64`). The AU is a music device, so hosts such as Reason can load it as an instrument.

## Sound

Each note is assigned to a real string and fret for the selected tuning. The string model includes:

- pick attack, pick position, and pick hardness
- string stiffness and the resulting stretched partials
- pitch-dependent damping and a two-stage decay
- a magnetic pickup comb and pickup resonance
- palm muting, fret release, and small variations between repeated notes

Two bridge pickup voicings are included:

- **Tight Active Bridge** — higher output, tighter low end, less pickup resonance
- **High-Output Passive Bridge** — more dynamics and note separation, stronger pickup resonance

## Tunings

- 6-string E Standard, Drop D, Drop C
- Baritone 6-string B Standard
- 7-string B Standard and Drop A
- 8-string F# Standard and F Standard

Notes outside the selected range are folded by octaves into the playable range.

## Playing

- **Palm Mute**, **Pick Position**, **Pick Hardness**, **Tightness**, and **Humanize** shape the articulation.
- **Pick Grit** is on by default. It adds a short, randomized pick scrape to the first few milliseconds of each note, including palm-muted notes. Turn it off for a smoother attack.
- Mod wheel (CC1) adds palm muting.
- **Normal** velocity mode uses velocity mainly for pick strength.
- **Riffinator** velocity mode treats lower velocities as palm mutes and higher velocities as accents. Riffinator commonly writes muted or unaccented notes around velocity 70–90 and accents around 108–124.
- **Auto Power Chord** is off by default. When enabled, a note also sounds a fifth a few milliseconds later.
- **Audition Riff** plays a short built-in chug pattern. The on-screen keyboard plays the instrument directly.

## Signal chain

Guitar input trim and meter, tight boost, high-gain amp, cabinet, optional stereo double-tracking, graphic EQ, limiter, then output meter and output trim.

**Dry DI** bypasses the boost, amp, cabinet, and doubler so the synthesized guitar can feed an external amp.

## Presets

Factory presets: Thrash, Modern Chug, Djent, Deathcore, Doom, Dry DI, Chugginez 300, and Chugginez 2820.

Chugginez 300 uses the thicker, darker humbucker string model. Chugginez 2820 uses the brighter 25.5-inch humbucker string model. Those two presets change the synthesized string and pickup, not only the amp.

User presets save as `.chugpreset` files in:

- macOS: `~/Library/Application Support/Relyea/Chugginator/Presets/`
- Other platforms: the user application-data folder under `Relyea/Chugginator/Presets/`

## Build

Requirements: CMake 3.22+, a C++20 compiler. JUCE 8 is fetched automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build --output-on-failure
```

On macOS the configure step produces universal VST3, AU, and Standalone binaries.

## Identity

- Product: Chugginator
- Vendor: Relyea
- Bundle ID: `com.relyea.chugginator`
- Manufacturer code: `Rely`
- Plugin code: `Chug`
