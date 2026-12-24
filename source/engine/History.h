// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// The last few seconds of guitar, and a way to read it between samples and at any speed.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pitchy
{
// A ring that is stored twice, back to back, so any stretch of it reads as a plain array.
class Ring
{
public:
    void prepare (int minimumLength)
    {
        int size = 1;
        while (size < minimumLength)
            size <<= 1;
        mask = size - 1;
        data.assign ((size_t) size * 2, 0.0f);
    }
    void clear() { std::fill (data.begin(), data.end(), 0.0f); }
    int length() const noexcept { return (int) mask + 1; }
    void set (int64_t index, float v) noexcept
    {
        const size_t i = (size_t) (index & mask);
        data[i] = data[i + (size_t) mask + 1] = v;
    }
    float operator[] (int64_t index) const noexcept { return data[(size_t) (index & mask)]; }
    // Good for length() samples from here.
    const float* from (int64_t index) const noexcept { return data.data() + (size_t) (index & mask); }

private:
    int64_t mask = 0;
    std::vector<float> data;
};

// The input, plus two versions of it: a low-rate one, which makes following the pitch cheap,
// and a bright one, in which the upper partials count for as much as the note under them.
struct History
{
    void prepare (double sampleRate, int channelCount, int minimumLength)
    {
        channels = channelCount;
        for (auto& c : channel)
            c.prepare (minimumLength);
        mid.prepare (minimumLength);
        bright.prepare (minimumLength);
        level.prepare (minimumLength);
        lately.prepare (minimumLength);
        window = (int) (0.014 * sampleRate);
        easing = 1.0f - (float) std::exp (-1.0 / (0.008 * sampleRate));
        thin = std::max (1, (int) std::lround (sampleRate / 11500.0));
        coarse.prepare (minimumLength / thin + 1);
        half = 4 * thin;
        filter.resize ((size_t) (2 * half + 1));
        float sum = 0.0f;
        for (int k = -half; k <= half; ++k)
        {
            const double t = (double) k / thin, w = 0.5 + 0.5 * std::cos (3.14159265358979 * k / (half + 1));
            sum += filter[(size_t) (k + half)] = (float) (w * (k == 0 ? 0.8 : std::sin (3.14159265358979 * 0.8 * t) / (3.14159265358979 * t)));
        }
        for (auto& f : filter)
            f /= sum;
        clear();
    }
    void clear()
    {
        for (auto& c : channel)
            c.clear();
        mid.clear();
        bright.clear();
        level.clear();
        lately.clear();
        running = 0.0;
        coarse.clear();
        written = 0;
    }
    void push (float left, float right) noexcept
    {
        channel[0].set (written, left);
        channel[1].set (written, right);
        const float m = 0.5f * (left + right);
        bright.set (written, m - 0.92f * mid[written - 1]);
        mid.set (written, m);
        level.set (written, level[written - 1] + easing * (m * m - level[written - 1]));
        const float gone = mid[written - window];
        running = std::max (0.0, running + (double) m * m - (double) gone * gone);
        lately.set (written, (float) (running / window));
        if (written >= half && (written - half) % thin == 0)
        {
            const float* x = mid.from (written - 2 * half);
            float sum = 0.0f;
            for (size_t k = 0; k < filter.size(); ++k)
                sum += filter[k] * x[k];
            coarse.set ((written - half) / thin, sum);
        }
        ++written;
    }
    // The newest coarse sample that could be made from samples up to and including `newest`.
    int64_t newestCoarse (int64_t newest) const noexcept { return (newest - half) / thin; }

    int channels = 1, thin = 4, half = 16;
    Ring channel[2], mid, bright;
    Ring level;             // how loud it is, as power
    Ring lately;            // the same, but of the last 14 ms and nothing before them, so that silence shows at once
    Ring coarse;            // coarse[k] sits at sample k * thin
    int64_t written = 0;    // samples so far; the newest is written - 1

private:
    float easing = 0.0f;
    int window = 672;
    double running = 0.0;
    std::vector<float> filter;
};

// Windowed-sinc reading. Reading faster than normal would fold treble back down as
// aliasing, so the filter closes in step with the speed.
class Sinc
{
public:
    static constexpr int zeros = 16, steps = 512;

    Sinc()
    {
        table.resize ((size_t) (zeros * steps + 2));
        constexpr double pi = 3.14159265358979323846, cutoff = 0.93, beta = 8.6;
        const auto bessel = [] (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k)
            {
                term *= (x * 0.5 / k) * (x * 0.5 / k);
                sum += term;
            }
            return sum;
        };
        for (int i = 0; i <= zeros * steps + 1; ++i)
        {
            const double t = (double) i / steps, u = std::min (1.0, t / zeros);
            const double s = i == 0 ? cutoff : std::sin (pi * cutoff * t) / (pi * t);
            table[(size_t) i] = (float) (s * bessel (beta * std::sqrt (1.0 - u * u)) / bessel (beta));
        }
    }

    // How many samples either side a read needs.
    static int reach (float speed) noexcept { return (int) std::ceil ((float) zeros * std::max (1.0f, speed)) + 1; }

    void read (const Ring* channel, int channels, double position, float speed, float* out) const noexcept
    {
        const float squeeze = speed > 1.0f ? 1.0f / speed : 1.0f;
        const int64_t base = (int64_t) std::floor (position);
        const float part = (float) (position - (double) base);
        const int half = speed > 1.0f ? (int) std::ceil ((float) zeros * speed) : zeros;
        const int first = -half + 1, taps = 2 * half;
        float weight[2 * 16 * 9];
        for (int k = 0; k < taps; ++k)
        {
            const float at = std::min (std::abs ((float) (first + k) - part) * squeeze, (float) zeros) * (float) steps;
            const int i = (int) at;
            const float f = at - (float) i;
            weight[k] = (table[(size_t) i] + f * (table[(size_t) i + 1] - table[(size_t) i])) * squeeze;
        }
        for (int c = 0; c < channels; ++c)
        {
            const float* x = channel[c].from (base + first);
            float sum = 0.0f;
            for (int k = 0; k < taps; ++k)
                sum += weight[k] * x[k];
            out[c] = sum;
        }
    }

private:
    std::vector<float> table;
};
} // namespace pitchy
