// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Finds another moment of the recording at which the strings stood as they do at this one.
//
// A single note repeats itself many times a second. Whoever plays it faster than it was made runs out of it,
// and may go back by a cycle or a few without anybody noticing. Whoever plays it slower may skip some.
// The same goes for two notes a fifth apart, which repeat together. A full chord hardly ever does.
#pragma once

#include "History.h"

#include <array>

namespace pitchy
{
class Cycles
{
public:
    struct Match
    {
        double by = 0.0;        // how far away it is, in samples
        float fit = -1.0f;      // 1 if nobody could tell the two apart
    };

    void prepare (double sampleRate)
    {
        window = (int) (0.008 * sampleRate);
        closer = (int) (0.004 * sampleRate);
        fewest = (int) (0.0012 * sampleRate);
    }

    // Looks from `least` to `most` samples before `at`, or after it if `ahead`. The two are compared by what leads up
    // to them and by `beyond` samples that follow. Nothing outside `first` to `newest` is used.
    Match find (const History& h, int64_t at, bool ahead, int least, int most, int beyond, int64_t first, int64_t newest) const noexcept
    {
        const auto rough = roughly (h, at, ahead, least, most, beyond, first, newest);
        if (rough.best == 0)
            return {};
        // One cycle does as well as five, and is over sooner.
        const auto near = closely (h, at, ahead, rough.nearest, beyond, first, newest);
        if (rough.nearest == rough.best || near.fit > 0.98f)
            return near;
        const auto best = closely (h, at, ahead, rough.best, beyond, first, newest);
        return near.fit > best.fit - 0.02f ? near : best;
    }

    // Whether the strings also come round after that long at another time. Those of a chord agree now and then by chance.
    bool comesRound (const History& h, int64_t at, double by, int64_t first, int64_t newest) const noexcept
    {
        const int middle = (int) std::lround (by), n = std::max (closer, middle + middle / 4), slack = 1 + middle / 60;
        const int64_t end = std::min (newest, at);
        float best = -1.0f;
        for (int k = middle - slack; k <= middle + slack; ++k)      // vibrato may have moved it a little
            if (k > 0 && end - k - n + 1 >= first)
                best = std::max (best, fitOf (h.mid.from (end - n + 1), h.mid.from (end - k - n + 1), n));
        return best > 0.9f;
    }

    // Whether that is the cycle of one string. Two that go together have a common cycle as well, but nothing in them sounds at it.
    bool isOne (const History& h, int64_t at, double by, int64_t first, int64_t newest) const noexcept
    {
        const int thin = h.thin;
        const int64_t end = std::min (h.newestCoarse (newest), at / thin);
        const int n = (int) std::min<int64_t> ((int64_t) (3.0 * by) / thin, end - (first + thin - 1) / thin + 1);
        if ((double) n * thin < 2.0 * by)
            return false;
        const float* x = h.coarse.from (end - n + 1);
        const float turn = (float) (6.28318530718 * thin / by), widen = 6.28318531f / (float) n;
        float re = 0.0f, im = 0.0f, all = 1.0e-12f;
        for (int i = 0; i < n; ++i)
        {
            const float v = x[i] * (0.5f - 0.5f * std::cos (widen * ((float) i + 0.5f)));
            re += v * std::cos (turn * (float) i);
            im += v * std::sin (turn * (float) i);
            all += v * v;
        }
        // For a pure tone, this comes to 1.
        return (re * re + im * im) * 3.0f / ((float) n * all) > 0.008f;
    }

private:
    struct Rough
    {
        int nearest = 0, best = 0;
    };

    // On the thinned-out recording, to within a few samples: the best there is, and the nearest that may turn out to be as good.
    Rough roughly (const History& h, int64_t at, bool ahead, int least, int most, int beyond, int64_t first, int64_t newest) const noexcept
    {
        constexpr int longest = 256;
        constexpr float unknown = -2.0f;
        const int thin = h.thin, from = std::max (1, least / thin - 1), to = std::min (most / thin + 1, longest - 1), few = std::max (4, fewest / thin);
        const int64_t latest = h.newestCoarse (newest), oldest = (first + thin - 1) / thin, end = std::min (latest - (ahead ? from + 1 : 0), (at + beyond) / thin);
        std::array<float, longest> fits;
        for (int j = from; j <= to; ++j)
        {
            const int64_t there = ahead ? end + j : end - j;
            // A whole cycle has to fit. Even strings that don't go together at all may agree for a part of one.
            const int n = (int) std::min<int64_t> (std::max (window / thin, j + j / 4), std::min (end, there) - oldest + 1);
            fits[(size_t) j] = n >= few && there <= latest ? fitOf (h.coarse.from (end - n + 1), h.coarse.from (there - n + 1), n) : unknown;
        }
        // The top of each hill is somewhere between three of these. For a high note, it is a good deal higher than any of them.
        const auto topAt = [&fits] (int j)
        {
            const float l = fits[(size_t) j - 1], c = fits[(size_t) j], r = fits[(size_t) j + 1], bow = l - 2.0f * c + r;
            if (l <= unknown || r <= unknown || c < l || c < r)
                return unknown;
            return bow < -1.0e-6f ? c - 0.125f * (l - r) * (l - r) / bow : c;
        };
        Rough found;
        float highest = -1.0f;
        for (int j = from + 1; j < to; ++j)
            if (const float top = topAt (j); top > highest)
            {
                highest = top;
                found.best = j * thin;
            }
        for (int j = from + 1; j < to && found.nearest == 0; ++j)
            if (topAt (j) > highest - 0.08f)
                found.nearest = j * thin;
        return found;
    }

    // And on the recording itself, to a fraction of a sample.
    Match closely (const History& h, int64_t at, bool ahead, int near, int beyond, int64_t first, int64_t newest) const noexcept
    {
        constexpr int widest = 24;
        const int span = std::min (h.thin + 1, widest);
        const int64_t last = std::min (at + beyond, ahead ? newest - near - span : newest);
        const int n = (int) std::min<int64_t> (closer, last - first + 1 - (ahead ? 0 : near + span));
        if (n < 16)
            return {};
        const float* here = h.mid.from (last - n + 1);
        float fits[2 * widest + 1] {};
        int top = 0;
        for (int k = 0; k <= 2 * span; ++k)
        {
            const int by = near + k - span;
            fits[k] = fitOf (here, h.mid.from (last - n + 1 + (ahead ? by : -by)), n);
            if (fits[k] > fits[top])
                top = k;
        }
        double part = 0.0;
        if (top > 0 && top < 2 * span)
        {
            const double l = fits[top - 1], c = fits[top], r = fits[top + 1], bow = l - 2.0 * c + r;
            if (bow < -1.0e-9)
                part = std::clamp (0.5 * (l - r) / bow, -0.5, 0.5);
        }
        return { near + top - span + part, fits[top] };
    }

    static float fitOf (const float* a, const float* b, int count) noexcept
    {
        float ab = 0.0f, aa = 1.0e-12f, bb = 1.0e-12f;
        for (int i = 0; i < count; ++i)
        {
            ab += a[i] * b[i];
            aa += a[i] * a[i];
            bb += b[i] * b[i];
        }
        return ab / std::sqrt (aa * bb);
    }

    int window = 384, closer = 192, fewest = 58;
};
} // namespace pitchy
