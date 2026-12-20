// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Chords: every partial of every string is bent on its own.
//
// The sound is stretched or squeezed in time first, then played faster or slower to match, so
// the pitch can sweep as smoothly as tape. Stretching works on overlapping frames: each new
// frame is cut from the right moment of the recording, and each spectral peak in it is turned
// in phase until it carries on from the frame before. Picks are never stretched. They are
// copied straight from the recording, and the frames take over once the strings are ringing.
#pragma once

#include <hiccup/Fft.h>

#include "Attacks.h"
#include "History.h"

#include <array>

namespace pitchy
{
using hiccup::SplitFft;

class Spectral
{
public:
    void prepare (double sampleRate, int channels);

    // How far behind Studio has to sit, in samples.
    static int studioDelay (double sampleRate) noexcept;

    // `target` is Studio's delay. `hang` is how much later still the bent sound should come.
    void begin (const History&, int64_t now, bool studio, double target, double hang);
    void hangBack (double samples) noexcept { hang = samples; }

    // `known` says how many values of `speed` hold, counting from the first. Beyond `count`
    // they are the future, which Studio knows.
    void process (const History&, const Attacks&, int64_t first, const float* speed, int count, int known, float* const* out) noexcept;

private:
    struct Spectrum
    {
        std::vector<float> re[2], im[2];
    };

    static int frameSize (double sampleRate) noexcept;
    void advance (const History&, const Attacks&, int64_t now, const float* speed, int known) noexcept;
    void startNote (const History&, int64_t now, int64_t pick, double at, float speed) noexcept;
    void copyNote (const History&, int64_t now) noexcept;
    void addFrame (const History&, int64_t now, int64_t centre, int64_t end, float speed) noexcept;
    void transform (const float* a, const float* b, float* aRe, float* aIm, float* bRe, float* bIm) noexcept;
    void cut (const History&, int channel, int64_t centre, int64_t end, float* to) const noexcept;
    void settle (int64_t upTo) noexcept;
    int hopFor (float speed) const noexcept;
    int reachFor (float speed) const noexcept;
    int backFor (float speed) const noexcept;
    int lookAhead (int) const noexcept;
    void look (int) noexcept;
    double holdFor (float speed) const noexcept;
    int pickNoise() const noexcept;
    int tailLength() const noexcept;

    double rate = 48000.0;
    int channels = 1;
    bool studio = false;
    double target = 0.0, hang = 0.0;
    Sinc sinc;

    // A frame looks back a long way and ahead only as far as it must. Live starts with a short
    // look ahead and lengthens it while the strings ring on.
    static constexpr int looks = 5;
    int size = 8192, spread = 2048;
    int ahead = 2048;                               // of the frame in hand
    SplitFft fft;
    std::array<std::vector<float>, looks> windows;  // looking ahead 1/16 of a frame and up, to 1/4
    const std::vector<float>* window = nullptr;

    Spectrum now2, now1, previous, next;
    std::vector<float> power, workRe, workIm, frame[2];
    std::vector<int> peaks;

    // The stretched sound. `position` is where we play it.
    Ring sum[2], weight, done[2];
    double position = 0.0;
    int64_t finished = 0;         // nothing more will be added before this
    int64_t settled = 0;          // and up to here it is ready to play
    int64_t previousCentre = 0, nextCentre = 0;
    int64_t hearing = 0;          // add this to `position` for the moment of the recording it holds
    bool fresh = true;            // no previous frame to carry on from

    // The note being played: where its pick is in the recording, and where in the stretched sound.
    int64_t note = Attacks::none, noteAt = 0, copied = 0, copyEnd = 0;
    bool copying = false;
};
} // namespace pitchy
