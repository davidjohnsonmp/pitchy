// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Classic and Chords: every partial of every string is bent on its own.
//
// The sound is stretched or squeezed in time first, then played faster or slower to match, so
// the pitch can sweep as smoothly as tape. Stretching works on overlapping frames: each new
// frame is cut from the right moment of the recording, and each spectral peak in it is turned
// in phase until it carries on from the frame before. How long a frame is changes with what
// you play (see Focus.h). Picks are never stretched. They are copied straight from the
// recording, and the frames take over once the strings are ringing.
#pragma once

#include "Attacks.h"
#include "Focus.h"
#include "History.h"
#include "Lens.h"

namespace pitchy
{
class Spectral
{
public:
    void prepare (double sampleRate, int channels);

    // How far behind Studio has to sit, in samples.
    static int studioDelay (double sampleRate) noexcept;

    // `target` is Studio's delay. `hang` is how much later still the bent sound should come.
    // `shortest` is the first lens it may use: 0 for all of them, more to keep to the longer ones.
    void begin (const History&, int64_t now, bool studio, double target, double hang, int shortest);
    void hangBack (double samples) noexcept { hang = samples; }

    // `known` says how many values of `speed` hold, counting from the first. Beyond `count`
    // they are the future, which Studio knows.
    void process (const History&, const Attacks&, int64_t first, const float* speed, int count, int known, float* const* out) noexcept;

private:
    void advance (const History&, const Attacks&, int64_t now, const float* speed, int known) noexcept;
    void startNote (const History&, int64_t now, int64_t pick, double at, float speed) noexcept;
    void copyNote (const History&, int64_t now) noexcept;
    void addFrame (const History&, int64_t centre, int64_t end, float speed) noexcept;
    void view (const History&, const Lens&, int64_t centre, int64_t end, Spectrum&) noexcept;
    void turn (const Lens&, const Lens& older) noexcept;
    float loudness (const History&, const Lens&, int64_t centre) const noexcept;
    void settle (int64_t upTo) noexcept;
    int hopFor (const Lens&, float speed) const noexcept;
    int reachFor (const Lens&, float speed) const noexcept;
    int backFor (const Lens&, float speed) const noexcept;
    double holdFor (float speed) const noexcept;
    int tailLength() const noexcept;
    int64_t noteStart() const noexcept { return note == Attacks::none ? note : note + pickNoise; }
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
    int look = Lens::studioLook;
    const Lens* last = nullptr;     // the one the frame before was seen through

    Spectrum now2, now1, previous, next;
    std::vector<float> power, workRe, workIm;
    std::vector<int> peaks;

    // The stretched sound. `position` is where we play it.
    Ring sum[2], weight, done[2];
    double position = 0.0;
    int64_t finished = 0;           // nothing more will be added before this
    int64_t settled = 0;            // and up to here it is ready to play
    int64_t previousCentre = 0, nextCentre = 0;
    int64_t hearing = 0;            // add this to `position` for the moment of the recording it holds
    bool fresh = true;              // no previous frame to carry on from

    // The note being played: where its pick is in the recording, and where in the stretched sound.
    int64_t note = Attacks::none, noteAt = 0, copied = 0, copyEnd = 0;
    bool copying = false;
};
} // namespace pitchy
