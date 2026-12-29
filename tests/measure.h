// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// What the tests share.
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using Audio = std::vector<float>;

inline int failures = 0;
inline void check (bool ok, const std::string& what)
{
    failures += ok ? 0 : 1;
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}
inline int finish()
{
    std::printf ("\n%s\n", failures == 0 ? "All good." : "There were failures.");
    return failures == 0 ? 0 : 1;
}

inline std::string text (double v, int decimals = 1)
{
    char s[32];
    std::snprintf (s, sizeof (s), "%.*f", decimals, v);
    return s;
}

// When a tone that starts at 440 Hz first gets this many semitones up, or back down.
inline double timeOf (const Audio& a, double rate, double from, double semitones, bool rising)
{
    double crossed = -1.0, then = 0.0, thenHeight = 0.0;
    for (int i = (int) (from * rate) + 1; i < (int) a.size(); ++i)
    {
        const float x = a[(size_t) i - 1], y = a[(size_t) i];
        if ((x < 0.0f) == (y < 0.0f))
            continue;
        const double here = (i - 1 + x / (double) (x - y)) / rate;
        if (crossed >= 0.0)
        {
            const double t = 0.5 * (crossed + here), height = 12.0 * std::log2 (0.5 / (here - crossed) / 440.0);
            if (then > 0.0 && (rising ? height >= semitones && thenHeight < semitones : height <= semitones && thenHeight > semitones))
                return then + (t - then) * (semitones - thenHeight) / (height - thenHeight);
            then = t;
            thenHeight = height;
        }
        crossed = here;
    }
    return 1.0e9;
}
