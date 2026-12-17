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
class Attacks
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        hop = std::max (8, (int) std::lround (sampleRate * 0.0007));
        // Second-order high-pass at 1.2 kHz: the pick, without the note under it.
        const double w = 2.0 * 3.14159265358979 * 1200.0 / sampleRate, q = 0.7071;
        const double alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        b0 = (float) ((1.0 + c) * 0.5 / a0);
        a1 = (float) (-2.0 * c / a0);
        a2 = (float) ((1.0 - alpha) / a0);
        recent.assign ((size_t) (hop * 4), 0.0f);
        reset();
    }

    void reset()
    {
        z1 = z2 = 0.0f;
        found.fill (none);
        count = 0;
        filled = 0;
        highSum = fullSum = 0.0f;
        highDb.fill (-120.0f);
        fullDb.fill (-120.0f);
        loudest = -120.0f;
        std::fill (recent.begin(), recent.end(), 0.0f);
        at = 0;
        lastFound = none;
        lastHeight = -120.0f;
    }

    void push (float x, int64_t index) noexcept
    {
        const float y = b0 * x + z1;
        z1 = -2.0f * b0 * x - a1 * y + z2;
        z2 = b0 * x - a2 * y;
        recent[(size_t) at] = y;
        at = at + 1 == (int) recent.size() ? 0 : at + 1;
        highSum += y * y;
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
    static constexpr int memory = 48;

    void judge (int64_t index) noexcept
    {
        const float high = 10.0f * std::log10 (highSum / (float) hop + 1.0e-12f), full = 10.0f * std::log10 (fullSum / (float) hop + 1.0e-12f);
        highSum = fullSum = 0.0f;
        filled = 0;
        // The loudest of the last 28 ms, which spans a whole cycle of even a bass string.
        float highBefore = -120.0f, fullBefore = -120.0f;
        for (int k = 2; k < 42; ++k)
        {
            highBefore = std::max (highBefore, highDb[(size_t) ((count - k + 4 * memory) % memory)]);
            fullBefore = std::max (fullBefore, fullDb[(size_t) ((count - k + 4 * memory) % memory)]);
        }
        highDb[(size_t) (count % memory)] = high;
        fullDb[(size_t) (count % memory)] = full;
        count = count + 1 == memory * 1024 ? 0 : count + 1;
        loudest = std::max (full, loudest - 0.004f);

        const bool loudEnough = full > -70.0f && full > loudest - 46.0f;
        const bool picked = high > highBefore + 6.0f && high > full - 50.0f;
        const bool swelled = full > fullBefore + 3.0f && high > highBefore + 1.0f;
        if (! loudEnough || ! (picked || swelled))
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
        const float line = std::max (0.2f * peak, 2.0f * std::pow (10.0f, highBefore * 0.05f));
        int back = 0;
        for (int k = 0; k < 3 * hop; ++k)
            if (std::abs (recent[(size_t) ((at - 1 - k + 2 * size) % size)]) > line)
                back = k;
        lastFound = index - back;
        lastHeight = full;
        found[(size_t) slot] = lastFound;
        slot = (slot + 1) % (int) found.size();
    }

    double rate = 48000.0;
    int hop = 32, filled = 0, count = 0, at = 0, slot = 0;
    float b0 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
    float highSum = 0.0f, fullSum = 0.0f, loudest = -120.0f, lastHeight = -120.0f;
    int64_t lastFound = none;
    std::array<float, memory> highDb {}, fullDb {};
    std::array<int64_t, 32> found {};
    std::vector<float> recent;
};
} // namespace pitchy
