// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Classic and Chords: every partial of every string is bent on its own.
//
// The sound is stretched or squeezed in time first, then played faster or slower to match, so
// the pitch can sweep as smoothly as tape. Stretching works on overlapping frames: each new
// frame is cut from the right moment of the recording, and each spectral peak in it is turned
// in phase until it carries on from the frame before. How long a frame is changes with what
// you play (see Focus.h). Picks are never stretched. From a pick on, the recording itself is
// played, for as long as the bend has not carried it far from its proper time. A small bend takes
// a tenth of a second to do that. Then the frames take over.
#pragma once

#include "Attacks.h"
#include "Cycles.h"
#include "Focus.h"
#include "History.h"
#include "Lens.h"

namespace pitchy
{
class Spectral
{
public:
    void prepare (double sampleRate, int channels);
    void clear();       // as if nothing had ever been played. Not for while it plays

    // How far behind Studio has to sit, in samples.
    static int studioDelay (double sampleRate) noexcept;

    // `target` is Studio's delay. `hang` is how much later still the bent sound should come.
    // `shortest` is the first lens it may use: 0 for all of them, more to keep to the longer ones.
    void begin (const History&, const Attacks&, int64_t now, bool studio, double target, double hang, int shortest);
    void hangBack (double samples) noexcept { hang = samples; }

    // Live, while nobody hears it: get right behind the guitar again, on the recording itself.
    // `blending` is for when it is about to be heard with the guitar for a moment.
    void follow (const History&, const Attacks&, int64_t now, bool blending) noexcept;
    bool following() const noexcept { return copying && open; }

    // `known` says how many values of `speed` hold, counting from the first. Beyond `count`
    // they are the future, which Studio knows.
    void process (const History&, const Attacks&, int64_t first, const float* speed, int count, int known, float* const* out) noexcept;

private:
    void advance (const History&, const Attacks&, int64_t now, int64_t need, const float* speed, int known) noexcept;
    void startNote (const History&, const Attacks&, int64_t now, int64_t pick, double at, float speed) noexcept;
    void playFrom (const History&, int64_t now, double from, double at, int length) noexcept;
    void copyNote (const History&, int64_t now) noexcept;
    bool playOn (int64_t now, int64_t need, int64_t pick, const float* speed, int known) noexcept;
    bool keepUp (const History&, int64_t now, int64_t need, float speed) noexcept;
    double dueAt (int64_t pick, int64_t now, const float* speed, int known) const noexcept;
    void endEarly() noexcept;
    double clockAt (int64_t place, int64_t now, const float* speed, int known) const noexcept;
    void addFrame (const History&, const Attacks&, int64_t now, int64_t centre, int64_t end, float speed) noexcept;
    void view (const History&, const Lens&, int through, int64_t centre, int64_t end, Spectrum&) noexcept;
    void turn (const Lens&, const Lens& older) noexcept;
    float loudness (const History&, const Lens&, int64_t centre) const noexcept;
    void settle (int64_t upTo) noexcept;
    int hopFor (const Lens&, float speed) const noexcept;
    int reachFor (const Lens&, float speed) const noexcept;
    int backFor (const Lens&, float speed) const noexcept;
    double holdFor (float speed) const noexcept;
    int liveTail() const noexcept { return (int) (0.002 * rate); }
    int liveLeast (float speed) const noexcept { return Sinc::reach (speed) + 2 + softness() + scaled (44); }
    int scaled (int samples) const noexcept { return (int) (samples * rate / 48000.0 + 0.5); }   // at 48 kHz, the number itself
    int softness() const noexcept { return scaled (studio ? 96 : 40); }
    void aim (const History&, int64_t pick, int64_t now, float speed) noexcept;
    int lensThen (const History&, const Attacks&, int64_t centre, int64_t pick, int64_t now, float speed) noexcept;
    int lensFor (double cycleNow, const double (&enough)[Lens::count]) const noexcept;
    void sweep (int64_t howMany) noexcept;
    int64_t noteStart() const noexcept { return opening == Attacks::none ? opening : opening + pickNoise; }
    const Lens& lens() const noexcept { return lenses[(size_t) focus.now()]; }
    int lookAhead() const noexcept { return lens().ahead[(size_t) look]; }

    double rate = 48000.0;
    int channels = 1, longest = 8192;
    int pickNoise = 240;            // how much of a pick is noise rather than note
    bool studio = false;
    double target = 0.0, hang = 0.0;
    Sinc sinc;

    Lenses lenses;
    Focus focus;
    Cycles cycles;
    int look = Lens::studioLook;
    const Lens* last = nullptr;     // the one the frame before was seen through
    int lastLook = Lens::studioLook;
    Cycles::Match tone;             // the cycle of what is ringing
    bool single = false;            // whether that is one note on its own
    int agreed = 0;                 // and how many times in a row it has seemed so, or, less than 0, hasn't
    int64_t toneNext = 0;           // and when to go over it again
    int64_t tonePick = Attacks::none;
    double drift = 0.0;             // Studio: how much a finger is bending it, as a share of its cycle in 4 ms

    Spectrum now2, now1, previous, next;
    std::vector<float> power, workRe, workIm;
    std::vector<int> peaks;

    // The stretched sound. `position` is where we play it.
    Ring sum[2], weight, done[2];
    double position = 0.0;
    int64_t finished = 0;           // nothing more will be added before this
    int64_t settled = 0;            // and up to here it is ready to play
    int64_t written = 0;            // nothing has been put from here on
    int64_t stale = 0, staleEnd = 0;    // what is left between these is from before the last start, and has to go
    int64_t previousCentre = 0, nextCentre = 0;
    int64_t hearing = 0;            // add this to `position` for the moment of the recording it holds
    bool fresh = true;              // no previous frame to carry on from

    // The recording as it is: from where it is played, and where that is in the stretched sound.
    int64_t note = Attacks::none, noteAt = 0, copied = 0, copyEnd = 0;
    std::array<float, 8> between {};    // how to read it between two samples
    bool offGrid = false;               // whether that is needed
    double part = 0.0;                  // how far between
    double cycle = 0.0;                 // Live: that of the last note, or 0 if it was a chord
    int64_t pending = Attacks::none;    // Live: a pick that has been heard, but isn't due yet
    static constexpr float closeEnough = 0.9f;
    int64_t opening = Attacks::none;    // the pick of the note, which the frames don't look back past
    int64_t heard = Attacks::none;      // a pick up to here belongs to the same attack
    int tail = 0;                       // how long the recording takes to fade once it has ended
    float presence = 1.0f;          // comes back softly after a hole
    float gate = 1.0f, closing = 0.02f; // Live: shuts when the strings are damped, and how quickly
    double lead = 0.0;                  // how far ahead of its proper time it was by then
    bool eased = false;                 // whether the frames make that up little by little
    bool copying = false, open = false; // open while it may still go on
};
} // namespace pitchy
