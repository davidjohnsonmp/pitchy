// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Puts the flat parts of a drawn line on whole semitones. Nobody can draw a line at exactly 7.0 with a mouse, but whoever
// draws it flat at 6.9 wants a fifth. What rises or falls stays as it was drawn, and leans over to the exact note only
// just before it gets there, and back again just after it leaves.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pitchy
{
class ExactNotes
{
public:
    void prepare (double sampleRate)
    {
        half = std::max (1, (int) (0.005 * sampleRate));
        slowly = (int) (0.15 * sampleRate);
        easing = (int) (0.012 * sampleRate);
        reset (0);
    }
    void reset (int64_t from) noexcept
    {
        looked = oldest = begun = due = from;
        level = counted = aimed = met = false;
        waiting = 0;
        value = start = 0.0f;
    }

    // How many semitones to add at this moment. Call it for one moment after the other. `semitones (t)` is where the line is,
    // and won't change any more before `known`.
    template <typename Line>
    float at (int64_t t, int64_t known, Line&& semitones) noexcept
    {
        for (; looked + half < known; ++looked)
            look (looked, semitones);

        if (waiting > 0 && t >= flats[0].to)
        {
            for (int i = 1; i < waiting; ++i)
                flats[(size_t) i - 1] = flats[(size_t) i];
            --waiting;
            aimed = false;
            aim (t, t + easing);
        }
        if (waiting > 0 && ! aimed && t >= flats[0].from - easing)
        {
            // Found out in time, it is there when the flat part starts. Found out late, soon.
            aimed = true;
            aim (t, t < flats[0].from ? flats[0].from : t + easing / 2);
        }
        const float goal = aimed ? flats[0].whole - semitones (std::max (t, flats[0].from)) : 0.0f;
        const float part = t >= due ? 1.0f : (float) (t - begun) / (float) (due - begun);
        value = start + (goal - start) * part * part * (3.0f - 2.0f * part);
        return value;
    }

private:
    struct Flat
    {
        int64_t from = 0, to = 0;   // the first sample of it, and the first after it
        float whole = 0.0f;         // the semitone that it stands for
    };
    static constexpr int64_t noEnd = INT64_MAX / 4;

    void aim (int64_t from, int64_t to) noexcept
    {
        start = value;
        begun = from;
        due = to;
    }

    // Finds where the flat parts start and stop. Flat is less than a semitone in about three seconds, for
    // a hundredth of a second at least: the top of a vibrato is never that.
    template <typename Line>
    void look (int64_t u, Line&& semitones) noexcept
    {
        constexpr float most = 0.0015f;
        const float here = semitones (u);
        const bool now = u - half >= oldest && std::abs (here - semitones (u - half)) < most && std::abs (semitones (u + half) - here) < most;
        if (now && ! level)
        {
            since = u - half;
            counted = false;
        }
        if (now && ! counted)
        {
            // A small step from one flat part to the next is a foot or a hand on its way, unless it stays there.
            const float first = semitones (since);
            const bool small = met && std::abs (first - lastEnd) < 0.5f;
            if (u + half - since >= (small ? slowly : 2 * half) && waiting < (int) flats.size())
            {
                flats[(size_t) waiting++] = { since, noEnd, std::round (first) };
                counted = true;
            }
        }
        else if (now && std::abs (here - flats[(size_t) waiting - 1].whole) > 0.6f && waiting < (int) flats.size())
        {
            // It has crept over to the next one.
            flats[(size_t) waiting - 1].to = u;
            flats[(size_t) waiting++] = { u, noEnd, std::round (here) };
        }
        if (! now && level)
        {
            if (counted)
                flats[(size_t) waiting - 1].to = u - 1 + half;
            lastEnd = semitones (u - 1 + half);
            met = true;
        }
        level = now;
    }

    int half = 240, slowly = 7200, easing = 576;
    int64_t oldest = 0, looked = 0;         // where the line is known from, and how far it has been looked through
    int64_t since = 0;
    bool level = false, counted = false, met = false;
    float lastEnd = 0.0f;
    std::array<Flat, 16> flats;             // the one that sounds now, or comes next, and those after it
    int waiting = 0;

    bool aimed = false;                     // on its way to the first of those, or there
    int64_t begun = 0, due = 0;
    float value = 0.0f, start = 0.0f;
};
} // namespace pitchy
