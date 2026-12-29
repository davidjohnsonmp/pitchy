// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The 21 settings. Toe up and toe down are in semitones away from the note you play.
#pragma once

#include <array>
#include <cmath>

namespace pitchy
{
enum class Group { bend, harmony, detune };

struct Setting
{
    Group group;
    const char* name;       // as Logic shows it
    const char* brief;      // as the window lists it, under its group
    float toeUp, toeDown;   // semitones
};

inline constexpr int settingCount = 21;
inline constexpr std::array<Setting, settingCount> settings { {
    { Group::bend, "2 octaves up", "2 octaves up", 0.0f, 24.0f },
    { Group::bend, "1 octave up", "1 octave up", 0.0f, 12.0f },
    { Group::bend, "5th up", "5th up", 0.0f, 7.0f },
    { Group::bend, "4th up", "4th up", 0.0f, 5.0f },
    { Group::bend, "2nd down", "2nd down", 0.0f, -2.0f },
    { Group::bend, "4th down", "4th down", 0.0f, -5.0f },
    { Group::bend, "5th down", "5th down", 0.0f, -7.0f },
    { Group::bend, "1 octave down", "1 octave down", 0.0f, -12.0f },
    { Group::bend, "2 octaves down", "2 octaves down", 0.0f, -24.0f },
    { Group::bend, "3 octaves down", "3 octaves down", 0.0f, -36.0f },
    { Group::harmony, "Harmony, octave down to octave up", "Octave down to up", -12.0f, 12.0f },
    { Group::harmony, "Harmony, 5th down to 4th down", "5th to 4th down", -7.0f, -5.0f },
    { Group::harmony, "Harmony, 4th down to minor 3rd down", "4th to minor 3rd down", -5.0f, -3.0f },
    { Group::harmony, "Harmony, 5th up to minor 7th up", "5th to minor 7th up", 7.0f, 10.0f },
    { Group::harmony, "Harmony, 5th up to 6th up", "5th to 6th up", 7.0f, 9.0f },
    { Group::harmony, "Harmony, 4th up to 5th up", "4th to 5th up", 5.0f, 7.0f },
    { Group::harmony, "Harmony, 3rd up to 4th up", "3rd to 4th up", 4.0f, 5.0f },
    { Group::harmony, "Harmony, minor 3rd up to 3rd up", "Minor 3rd to 3rd up", 3.0f, 4.0f },
    { Group::harmony, "Harmony, 2nd up to 3rd up", "2nd to 3rd up", 2.0f, 4.0f },
    { Group::detune, "Detune, shallow", "Shallow", -0.04f, -0.04f },
    { Group::detune, "Detune, deep", "Deep", -0.30f, -0.30f },
} };

// What the pedal does at a given position, 0 (toe up) to 1 (toe down).
struct Move
{
    float semitones;
    float wet, dry;   // gains
};

inline float semitonesFor (const Setting& s, float pedal) noexcept { return s.toeUp + (s.toeDown - s.toeUp) * pedal; }
inline Move moveFor (const Setting& s, float pedal) noexcept
{
    constexpr float half = 0.70710678f;   // two voices as loud together as one alone
    Move m { semitonesFor (s, pedal), 1.0f, 0.0f };
    if (s.group == Group::harmony)
        m.wet = m.dry = half;
    else if (s.group == Group::detune)
    {
        // Toe up is your guitar alone. Rocking forward brings the detuned copy up to equal.
        m.wet = half * std::sin (1.57079633f * pedal);
        m.dry = std::sqrt (1.0f - m.wet * m.wet);
    }
    return m;
}

inline float ratioOf (float semitones) noexcept { return std::exp2 (semitones * (1.0f / 12.0f)); }
} // namespace pitchy
