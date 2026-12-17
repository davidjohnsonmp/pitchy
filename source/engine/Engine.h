// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The whole pedal: what the treadle asks for, the three sounds, the mix and the switch.
#pragma once

#include "Attacks.h"
#include "History.h"
#include "Settings.h"
#include "Spectral.h"
#include "Splicer.h"

namespace pitchy
{
enum class Sound { classic, chords, vintage };
enum class Timing { live, studio };

struct Controls
{
    int setting = 1;
    Sound sound = Sound::classic;
    Timing timing = Timing::studio;
    float pedal = 0.0f;   // 0 is toe up, 1 is toe down
    bool on = true;
};

class Engine
{
public:
    void prepare (double sampleRate, int channels);
    void reset();

    // Samples the host has to make up for. Live doesn't report any, so that monitoring stays
    // quick: your own note passes straight through, and the bent one follows as it does on a pedal.
    int latency (Timing t) const noexcept { return t == Timing::studio ? studioDelay : 0; }

    void process (float* const* audio, int count, const Controls&);

    // For the window: the bend you are hearing at the end of the last block.
    float bendNow() const noexcept { return shownBend; }
    float wetNow() const noexcept { return shownWet; }

private:
    struct Voice
    {
        Splicer splicer;
        Spectral spectral;
        Sound sound = Sound::classic;
        Timing timing = Timing::live;
        bool asleep = true;
    };

    void wake (Voice&, int64_t now, Sound, Timing, double hang);
    void play (Voice&, int64_t now, float* out) noexcept;
    void writeControls (int64_t from, int count, const Controls&);

    double rate = 48000.0;
    int channels = 1, studioDelay = 0;
    History history;
    Attacks attacks;

    // What to do at every moment of the input, so that Studio can line it up with the delayed sound.
    Ring semitones, speeds, wets, drys, sounds, hangs;
    float lastPedal = -1.0f, smooth[2] {}, wet = 0.0f, dry = 1.0f;
    int lastCount = 0;
    Controls last;

    Voice voices[2];
    int current = 0;
    double swap = 1.0;      // 0 to 1 while the other voice takes over
    float shownBend = 0.0f, shownWet = 0.0f;
};
} // namespace pitchy
