// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// A window on the recording, and the transform that goes with it.
//
// A long one tells the strings of a chord apart but blurs anything quick. A short one follows
// fast playing but runs low notes together. There are five, each twice as long as the last:
// about 11, 21, 43, 85 and 171 ms.
#pragma once

#include <hiccup/Fft.h>

#include "History.h"

#include <array>

namespace pitchy
{
struct Spectrum
{
    void prepare (int longest)
    {
        for (int c = 0; c < 2; ++c)
        {
            re[c].assign ((size_t) longest / 2 + 1, 0.0f);
            im[c].assign ((size_t) longest / 2 + 1, 0.0f);
        }
    }
    std::vector<float> re[2], im[2];
};

class Lens
{
public:
    static constexpr int count = 5;

    // How far past its centre a window reaches. That is most of what Live has to wait for, so it has a choice of
    // eight for each lens. Studio has time for the last one, which is even-sided.
    static constexpr int liveLooks = 8, looks = liveLooks + 1, studioLook = liveLooks;
    static constexpr int aheads[count][liveLooks] = {   // in samples, at 48 kHz
        { 64, 80, 96, 112, 128, 144, 160, 192 },
        { 160, 176, 192, 208, 224, 256, 288, 320 },
        { 256, 288, 320, 352, 384, 416, 448, 512 },
        { 512, 576, 640, 704, 768, 832, 896, 1024 },
        { 512, 576, 640, 704, 768, 832, 896, 1024 },
    };
    static constexpr int usual[count] = { 7, 5, 4, 0, 7 };      // as far as Live looks where it hears no single note

    // Long enough to tell apart the lowest notes of a chord, which are some 25 Hz from each other.
    static int longest (double sampleRate) noexcept
    {
        int n = 8192;
        while (n < sampleRate * 0.156)
            n *= 2;
        return n;
    }

    // `index` counts from the shortest.
    void prepare (int longestSize, int index)
    {
        size = longestSize >> (count - 1 - index);
        bins = size / 2 + 1;
        fft.prepare (size);
        constexpr double pi = 3.14159265358979323846;
        for (int i = 0; i < looks; ++i)
        {
            const int after = i == studioLook ? std::min (size / 2, longestSize / 4) : aheads[index][i] * (longestSize / 8192);
            const int before = size - after;
            ahead[(size_t) i] = after;
            auto& w = shape[(size_t) i];
            w.resize ((size_t) size);
            double sum = 0.0;
            for (int k = 0; k < size; ++k)
            {
                const double v = k < before ? 0.5 - 0.5 * std::cos (pi * k / before) : 0.5 + 0.5 * std::cos (pi * (k - before) / after);
                w[(size_t) k] = (float) v;
                sum += v * v;
            }
            energy[(size_t) i] = (float) sum;
        }
    }

    // A windowed piece of `sound` around `centre`, without anything before `from`, where the noise of the
    // last pick ends, or after `end`, where the next one starts. Index 0 is the centre; what's before it wraps round.
    void cut (const Ring& sound, int look, int64_t centre, int64_t from, int64_t end, int ease, float* to) const noexcept
    {
        const int before = size - ahead[(size_t) look], mask = size - 1;
        constexpr int soft = 48;
        const int64_t start = centre - before;
        const float* x = sound.from (start);
        const float* w = shape[(size_t) look].data();
        const int first = (int) std::clamp<int64_t> (from - ease - start, 0, size), last = (int) std::clamp<int64_t> (end - start, 0, size);
        for (int i = 0; i < size; ++i)
        {
            float v = 0.0f;
            if (i >= first && i < last)
            {
                v = x[i] * w[i];
                if (first > 0 && i < first + ease)
                    v *= (float) (i - first) / (float) ease;
                if (last < size && i >= last - soft)
                    v *= (float) (last - i) / (float) soft;
            }
            to[(i - before) & mask] = v;
        }
    }

    // Two real signals through one complex transform. Both are used up.
    void transform (float* a, float* b, float* aRe, float* aIm, float* bRe, float* bIm) const noexcept
    {
        fft.forward (a, b);
        for (int k = 0; k < bins; ++k)
        {
            const int m = (size - k) & (size - 1);
            const float r = a[k], i = b[k], mr = a[m], mi = b[m];
            aRe[k] = 0.5f * (r + mr);
            aIm[k] = 0.5f * (i - mi);
            bRe[k] = 0.5f * (i + mi);
            bIm[k] = 0.5f * (mr - r);
        }
    }

    int size = 0, bins = 0;
    hiccup::SplitFft fft;
    std::array<std::vector<float>, looks> shape;
    std::array<int, looks> ahead {};
    std::array<float, looks> energy {};     // of each window
};

using Lenses = std::array<Lens, Lens::count>;
} // namespace pitchy
