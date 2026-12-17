// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Classic and 1989: bending by changing the playback speed, like tape.
//
// Playing faster runs out of sound and playing slower falls behind, so now and then the
// playing point has to hop back or ahead. Hop by a whole number of the string's cycles and
// nobody hears it. Classic looks for the hop that fits best and keeps clear of the picks.
// 1989 does it the way early pitch shifters could: it follows the pitch by its last couple of
// cycles and is always fading between two playing points, which warbles when you play chords.
#pragma once

#include "Attacks.h"
#include "History.h"

namespace pitchy
{
class Splicer
{
public:
    struct Style
    {
        bool studio = false;    // sits `target` samples behind and uses that time to plan ahead
        bool vintage = false;
        double target = 0.0;
        double hang = 0.0;      // how much later still the bent sound should come
    };

    void prepare (double sampleRate, int channels);
    void begin (const History&, int64_t now, Style);

    // `first` is the newest input sample that out[0] may know about, first + 1 for out[1], and so on.
    void process (const History&, const Attacks&, int64_t first, const float* speed, int count, float* const* out) noexcept;

    void hangBack (double samples) noexcept { style.hang = samples; }
    double lag (int64_t now) const noexcept { return (double) now - position; }

private:
    struct Match
    {
        double jump = 0.0;
        float fit = -1.0f;   // 1 is a perfect match
    };

    Match search (const History&, int64_t now, double from, double to, double favoured, float fussy) const noexcept;
    float fitOf (const Ring&, int64_t a, int64_t b, int count) const noexcept;
    double clearOf (double since) const noexcept;
    void hop (double jump, float fit, double fadeSamples) noexcept;
    void steerLive (const History&, const Attacks&, int64_t now, float speed) noexcept;
    void steerStudio (const History&, const Attacks&, int64_t now, float speed) noexcept;
    void steerVintage (const History&, int64_t now, float speed) noexcept;
    void followPitch (const History&, int64_t now) noexcept;
    void readVintage (const History&, int64_t now, double at, float* out) noexcept;
    double ms (double t) const noexcept { return t * 0.001 * rate; }

    double rate = 48000.0;
    int channels = 1;
    Style style;
    Sinc sinc;

    double position = 0.0, leaving = 0.0;   // where we play, and where we are fading away from
    double fade = 0.0, fadeLength = 0.0;    // in output samples; no fade when fadeLength is 0
    float fadeFit = 1.0f;
    int64_t handled = Attacks::none;
    int rest = 0;                           // output samples until it is worth searching again

    // 1989
    double period = 0.0, candidate = 0.0, wander = 0.0;
    int untilFollow = 0;
    float range = 0.0f;                     // the converter's current range
    float low[2][2] {};
};
} // namespace pitchy
