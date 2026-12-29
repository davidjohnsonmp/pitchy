// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The whole pedal: what the treadle asks for, the three sounds, the mix and the switch.
#pragma once

#include "Attacks.h"
#include "ExactNotes.h"
#include "History.h"
#include "PedalLine.h"
#include "Settings.h"
#include "Spectral.h"
#include "Vintage.h"

namespace pitchy
{
enum class Sound { classic, chords, vintage };
enum class Timing { live, studio };

// What a host may say happens during a block, to the sample. Both kinds come in order.
struct PedalMove
{
    int at = 0;                     // samples into the block; less than 0 if it is already under way
    int over = 0;                   // how many samples it takes; 0 is at once
    float from = 0.0f, to = 0.0f;
};
struct Switch
{
    int at = 0;                     // from this sample on, these hold
    int setting = 1;
    Sound sound = Sound::classic;
    bool on = true;
};

// Everything is as it stands when the block starts.
struct Controls
{
    int setting = 1;
    Sound sound = Sound::classic;
    Timing timing = Timing::studio;
    float pedal = 0.0f;             // 0 is toe up, 1 is toe down
    bool on = true;
    bool byHand = false;            // the pedal is moved with the mouse, a jerk at a time, rather than by a drawn line
    bool exact = false;             // where the line is flat, sound the nearest semitone
    const PedalMove* moves = nullptr;   // if there are any, they say it all and `pedal` isn't used
    int moveCount = 0;
    const Switch* switches = nullptr;
    int switchCount = 0;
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

    // How well the host has been seen to pass a drawn line on.
    Told told() const noexcept { return line.told(); }
    int blockLength() const noexcept { return longestBlock; }   // the longest one so far

private:
    struct Voice
    {
        Vintage vintage;
        Spectral spectral;
        Sound sound = Sound::classic;
        Timing timing = Timing::live;
        bool asleep = true;
        float wet = 0.0f, dry = 1.0f;
        float own = 0.0f;       // 0 to 1 while your own note takes over from the bent one
    };

    void wake (Voice&, int64_t now, Sound, Timing, double hang);
    void play (Voice&, int64_t now, float* out) noexcept;
    bool atRest (const Voice&, int64_t) const noexcept;
    void writeControls (int64_t from, int count, const Controls&);
    void put (int64_t, float pedal) noexcept;
    float semitonesAt (int64_t t) const noexcept { return semitonesFor (settings[(size_t) choices[t]], positions[t]); }
    void lean (int64_t, float semitones) noexcept;
    void leanUpTo (int64_t end, int64_t known, bool exact) noexcept;

    double rate = 48000.0;
    int channels = 1, studioDelay = 0;
    History history;
    Attacks attacks;

    // What to do at every moment of the input, so that Studio can line it up with the delayed sound.
    Ring choices, switches, sounds, positions;      // what was asked
    Ring leans;                                     // semitones to add for an exact note
    Ring speeds, wets, drys;                        // and what that comes to
    PedalLine line;
    ExactNotes exactNotes;
    int64_t leant = 0;          // exact notes have been seen to up to here
    int resting = 0;            // Live: how long the pedal hasn't moved, in samples
    float pedalNow = 0.0f, smooth[2] {}, switching = 0.0f, giving = 0.0f;
    bool started = false, drawing = false;
    int lastBlock = 0, longestBlock = 0;

    Voice voices[2];
    int current = 0;
    double swap = 1.0;      // 0 to 1 while the other voice takes over
};
} // namespace pitchy
