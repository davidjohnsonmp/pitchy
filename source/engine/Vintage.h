// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// 1989: bending by changing the playback speed, like tape.
//
// Playing faster runs out of sound and playing slower falls behind, so now and then the
// playing point has to hop back or ahead. The first pedals followed the pitch by its last couple
// of cycles and were always fading between two playing points, which warbles when you play chords.
#pragma once

#include "History.h"

namespace pitchy
{
class Vintage
{
public:
    struct Style
    {
        bool studio = false;    // sits `target` samples behind
        double target = 0.0;
        double hang = 0.0;      // how much later still the bent sound should come
    };

    void prepare (double sampleRate, int channels);
    void begin (const History&, int64_t now, Style);
    void hangBack (double samples) noexcept { style.hang = samples; }

    // `first` is the newest input sample that out[0] may know about, first + 1 for out[1], and so on.
    void process (const History&, int64_t first, const float* speed, int count, float* const* out) noexcept;

private:
    void steer (const History&, int64_t now, float speed) noexcept;
    void hop (double jump, double fadeSamples) noexcept;
    void followPitch (const History&, int64_t now) noexcept;
    float fitOf (const Ring&, int64_t a, int64_t b, int count) const noexcept;
    void read (const History&, int64_t now, double at, float* out) noexcept;
    double ms (double t) const noexcept { return t * 0.001 * rate; }

    double rate = 48000.0;
    int channels = 1;
    Style style;
    Sinc sinc;

    double position = 0.0, leaving = 0.0;   // where we play, and where we are fading away from
    double fade = 0.0, fadeLength = 0.0;    // in output samples; no fade when fadeLength is 0

    double period = 0.0, candidate = 0.0, wander = 0.0;
    int untilFollow = 0;
    float range = 0.0f;                     // the converter's current range
    float low[2][2] {};
};
} // namespace pitchy
