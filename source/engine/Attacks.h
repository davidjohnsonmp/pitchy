// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Finds the moments a string is picked. Every way of bending here has to repeat or skip
// slivers of sound; knowing where the attacks are keeps them from being hit.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pitchy
{
// A pick is a click, so it rises in many bands at once, far above the note under it. Strings that beat
// together come back every 30 to 80 ms, but no band gets much louder than it was a moment ago.
class Attacks
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        hop = std::max (8, (int) std::lround (sampleRate * 0.0007));
        // Everything is heard above 1.2 kHz, without the note itself. The highest of it shows best where a pick starts.
        above = highPass (1200.0);
        edge = highPass (5000.0);
        const double centres[] = { 1800.0, 3000.0, 5000.0, 8000.0, 12500.0 };
        for (size_t b = 0; b < bands; ++b)
        {
            const auto f = bandPass (centres[b]);
            gain[b] = f.gain;
            a1[b] = f.a1;
            a2[b] = f.a2;
        }
        recent.assign ((size_t) (hop * 4), 0.0f);
        reset();
    }

    void reset()
    {
        above.z1 = above.z2 = edge.z1 = edge.z2 = 0.0f;
        z1.fill (0.0f);
        z2.fill (0.0f);
        sum.fill (0.0f);
        for (auto& level : levels)
            level.fill (-120.0f);
        found.fill (none);
        count = 0;
        filled = 0;
        fullSum = 0.0f;
        loudest = -120.0f;
        std::fill (recent.begin(), recent.end(), 0.0f);
        at = 0;
        lastFound = none;
        lastHeight = -120.0f;
    }

    void push (float x, int64_t index) noexcept
    {
        const float y = above (x);
        recent[(size_t) at] = edge (y);
        at = at + 1 == (int) recent.size() ? 0 : at + 1;
        for (size_t b = 0; b < bands; ++b)
        {
            const float in = gain[b] * y, out = in + z1[b];
            z1[b] = z2[b] - a1[b] * out;
            z2[b] = -in - a2[b] * out;
            sum[b] += out * out;
        }
        fullSum += x * x;
        if (++filled == hop)
            judge (index);
    }

    // The first attack after this sample, or the last one at or before it. `none` if there isn't one.
    int64_t next (int64_t after) const noexcept
    {
        int64_t best = none;
        for (const auto f : found)
            if (f != none && f > after && (best == none || f < best))
                best = f;
        return best;
    }
    int64_t last (int64_t upTo) const noexcept
    {
        int64_t best = none;
        for (const auto f : found)
            if (f != none && f <= upTo && f > best)
                best = f;
        return best;
    }

    static constexpr int64_t none = INT64_MIN / 4;

private:
    static constexpr int memory = 96;
    static constexpr size_t bands = 5, counted = 3;
    using Levels = std::array<float, bands>;

    struct HighPass
    {
        float gain = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
        float operator() (float x) noexcept
        {
            const float in = gain * x, out = in + z1;
            z1 = z2 - 2.0f * in - a1 * out;
            z2 = in - a2 * out;
            return out;
        }
    };
    struct BandPass
    {
        float gain, a1, a2;
    };
    // At the low rates that a host may test with, the highest bands move down to where there is still sound.
    HighPass highPass (double hz) const
    {
        hz = std::min (hz, 0.4 * rate);
        const double w = 2.0 * 3.14159265358979 * hz / rate, alpha = std::sin (w) / (2.0 * 0.7071), c = std::cos (w), a0 = 1.0 + alpha;
        return { (float) ((1.0 + c) * 0.5 / a0), (float) (-2.0 * c / a0), (float) ((1.0 - alpha) / a0) };
    }
    BandPass bandPass (double hz) const
    {
        hz = std::min (hz, 0.4 * rate);
        const double w = 2.0 * 3.14159265358979 * hz / rate, alpha = std::sin (w) / (2.0 * 1.4), a0 = 1.0 + alpha;
        return { (float) (alpha / a0), (float) (-2.0 * std::cos (w) / a0), (float) ((1.0 - alpha) / a0) };
    }

    float decibels (float energy) const noexcept { return 10.0f * std::log10 (energy / (float) hop + 1.0e-12f); }

    // How far the bands stand above what they were, as a mean of those that rose most: a ringing note hides
    // the pick from some of them. One band alone isn't enough, and a band 60 dB under the whole isn't heard.
    static float rise (const Levels& now, const Levels& was, float full) noexcept
    {
        Levels up;
        for (size_t b = 0; b < bands; ++b)
            up[b] = std::clamp (now[b] - std::max (was[b], full - 60.0f), -3.0f, 15.0f);
        std::sort (up.begin(), up.end());
        float all = 0.0f;
        for (size_t b = bands - counted; b < bands; ++b)
            all += up[b];
        return all / (float) counted;
    }

    void judge (int64_t index) noexcept
    {
        const float full = decibels (fullSum);
        Levels now, before, lately;
        for (size_t b = 0; b < bands; ++b)
            now[b] = decibels (sum[b]);
        sum.fill (0.0f);
        fullSum = 0.0f;
        filled = 0;
        // The loudest of the last 28 ms, which spans a whole cycle of even a bass string, and of the last
        // 60 ms: a chord takes longer to come round, 36 ms for a fifth on a low A.
        before.fill (-120.0f);
        for (int k = 2; k < 42; ++k)
            hear (before, k);
        lately = before;
        for (int k = 42; k < 86; ++k)
            hear (lately, k);
        levels[(size_t) (count % memory)] = now;
        count = count + 1 == memory * 1024 ? 0 : count + 1;
        loudest = std::max (full, loudest - 0.004f);

        const bool loudEnough = full > -70.0f && full > loudest - 46.0f;
        if (! loudEnough || rise (now, before, full) < 5.0f || rise (now, lately, full) < 1.5f)
            return;
        // The strings of a strum, or a pick that clicks before it plucks, are one attack.
        const int64_t since = lastFound == none ? INT64_MAX / 4 : index - lastFound;
        if (since < (int64_t) (rate * 0.015) || (since < (int64_t) (rate * 0.035) && full < lastHeight + 9.0f))
            return;

        // Walk back to the first sample that rises out of what was there before.
        const int size = (int) recent.size();
        float peak = 0.0f;
        for (int k = 0; k < hop; ++k)
            peak = std::max (peak, std::abs (recent[(size_t) ((at - 1 - k + 2 * size) % size)]));
        const float line = std::clamp (2.0f * std::pow (10.0f, before[3] * 0.05f), 0.2f * peak, 0.7f * peak);
        int back = 0;
        for (int k = 0; k < 3 * hop; ++k)
            if (std::abs (recent[(size_t) ((at - 1 - k + 2 * size) % size)]) > line)
                back = k;
        lastFound = index - back;
        lastHeight = full;
        found[(size_t) slot] = lastFound;
        slot = (slot + 1) % (int) found.size();
    }

    void hear (Levels& most, int ago) const noexcept
    {
        const auto& then = levels[(size_t) ((count - ago + 4 * memory) % memory)];
        for (size_t b = 0; b < bands; ++b)
            most[b] = std::max (most[b], then[b]);
    }

    double rate = 48000.0;
    int hop = 32, filled = 0, count = 0, at = 0, slot = 0;
    HighPass above, edge;
    Levels gain {}, a1 {}, a2 {}, z1 {}, z2 {}, sum {};
    float fullSum = 0.0f, loudest = -120.0f, lastHeight = -120.0f;
    int64_t lastFound = none;
    std::array<Levels, memory> levels {};
    std::array<int64_t, 32> found {};
    std::vector<float> recent;
};
} // namespace pitchy
