// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Vintage.h"

namespace pitchy
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr float still = 0.0005f;      // closer to normal speed than this counts as not bending
constexpr double oldClock = 31250.0;  // samples a second inside the box
} // namespace

void Vintage::prepare (double sampleRate, int channelCount)
{
    rate = sampleRate;
    channels = channelCount;
    position = leaving = fade = fadeLength = 0.0;
    period = candidate = 0.0;
    range = 0.0f;
}

void Vintage::begin (const History& h, int64_t now, Style s)
{
    style = s;
    position = (double) now - s.hang - (s.studio ? s.target : ms (4.0));
    fade = fadeLength = 0.0;
    untilFollow = 0;
    wander = 0.0;
    period = candidate = 0.0;
    range = 0.0f;
    for (auto& c : low)
        c[0] = c[1] = 0.0f;
    followPitch (h, now);
    followPitch (h, now);
}

float Vintage::fitOf (const Ring& ring, int64_t a, int64_t b, int count) const noexcept
{
    const float* x = ring.from (a);
    const float* y = ring.from (b);
    float xy = 0.0f, xx = 1.0e-9f, yy = 1.0e-9f;
    for (int i = 0; i < count; ++i)
    {
        xy += x[i] * y[i];
        xx += x[i] * x[i];
        yy += y[i] * y[i];
    }
    return xy / std::sqrt (xx * yy);
}

void Vintage::hop (double jump, double fadeSamples) noexcept
{
    leaving = position;
    position += jump;
    fade = 0.0;
    fadeLength = std::max (8.0, fadeSamples);
}

// What an early chip could do: compare the last two cycles, believe an answer once it has
// seen it twice, and keep the old one until then.
void Vintage::followPitch (const History& h, int64_t now) noexcept
{
    const int thin = h.thin, shortest = std::max (2, (int) (ms (0.8) / thin)), longest = (int) (ms (19.0) / thin), count = (int) (ms (13.0) / thin);
    const int64_t end = h.newestCoarse (now) + 1;
    float fits[400];
    float top = 0.0f;
    const int lags = std::min (longest, 398);
    for (int j = shortest - 1; j <= lags + 1; ++j)
        top = std::max (top, fits[j] = fitOf (h.coarse, end - count, end - count - j, count));
    if (top < 0.6f)
        return;
    for (int j = shortest; j <= lags; ++j)
    {
        if (fits[j] >= 0.88f * top && fits[j] >= fits[j - 1] && fits[j] > fits[j + 1])
        {
            const float bend = fits[j - 1] - 2.0f * fits[j] + fits[j + 1];
            const double part = bend < -1.0e-6f ? 0.5 * (double) (fits[j - 1] - fits[j + 1]) / (double) bend : 0.0;
            const double tick = rate / oldClock;
            const double seen = std::round ((j + part) * thin / tick) * tick;
            if (std::abs (seen - candidate) < 0.03 * seen)
                period = seen;
            candidate = seen;
            return;
        }
    }
}

void Vintage::steer (const History& h, int64_t now, float speed) noexcept
{
    if (--untilFollow <= 0)
    {
        followPitch (h, now);
        untilFollow = (int) ms (8.0);
    }
    if (fadeLength > 0.0)
        return;
    const double drift = std::abs (speed - 1.0);
    if (drift < still)
        return;
    const double cycle = period > 0.0 ? period : ms (9.0);
    const double sweep = cycle * std::ceil (ms (6.5) / cycle);
    const double fadeFor = std::clamp (sweep / drift, ms (2.0), ms (45.0));
    const double home = style.hang + (style.studio ? style.target : Sinc::reach (2.0f) + sweep + 2.0);
    const double lagNow = (double) now - position;
    // While one point drifts from home to the far end and fades, the other drifts in to home.
    const double aim = speed > 1.0f ? home + sweep : home - sweep;
    double jump = std::round ((lagNow - aim) / cycle) * cycle;
    if (std::abs (jump) < 0.5 * cycle)
    {
        if (fadeFor > ms (44.0))
            return;
        jump = speed > 1.0f ? -cycle : cycle;
    }
    if (lagNow - jump < Sinc::reach (2.0f) + std::max (0.0, speed - 1.0) * fadeFor)
        jump = -std::ceil ((Sinc::reach (2.0f) + std::max (0.0, speed - 1.0) * fadeFor - lagNow) / cycle) * cycle;
    if (std::abs (jump) > 0.5)
        hop (jump, fadeFor);
}

// Read the way the box did: a slower clock, straight lines between samples, and a converter
// with few steps whose range follows how hard you play.
void Vintage::read (const History& h, int64_t now, double at, float* out) noexcept
{
    const double tick = rate / oldClock, limit = (double) now - Sinc::reach (1.6f);
    const double u = at / tick, base = std::floor (u);
    const float part = (float) (u - base);
    float a[2], b[2];
    sinc.read (h.channel, channels, std::min (base * tick, limit), 2.0f, a);
    sinc.read (h.channel, channels, std::min ((base + 1.0) * tick, limit), 2.0f, b);
    const float step = std::exp2 (std::ceil (std::log2 (std::max (range, 1.0e-4f)))) / 1024.0f;
    for (int c = 0; c < channels; ++c)
    {
        const float x = step * std::round (a[c] / step), y = step * std::round (b[c] / step);
        out[c] = x + part * (y - x);
    }
}

void Vintage::process (const History& h, int64_t first, const float* speeds, int count, float* const* out) noexcept
{
    const float close = (float) std::exp (-1.0 / (0.05 * rate)), softening = 1.0f - (float) std::exp (-2.0 * pi * 7000.0 / rate);
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = first + i;
        float speed = speeds[i];
        if (style.hang > 0.0)
        {
            // Detune never sat still in the first pedals. Let it drift by a few cents, never quite the same way twice.
            const double t = wander / rate;
            wander += 1.0;
            speed *= 1.0f + 0.0034f * (float) (0.5 * std::sin (2.0 * pi * 0.37 * t) + 0.32 * std::sin (2.0 * pi * 0.89 * t + 1.0) + 0.18 * std::sin (2.0 * pi * 1.71 * t + 2.0));
        }
        steer (h, now, speed);

        float a[2] = {}, b[2] = {};
        range = std::max (std::abs (h.mid[(int64_t) position]), range * close);
        read (h, now, position, a);
        if (fadeLength > 0.0)
        {
            read (h, now, leaving, b);
            const float t = (float) ((fade + 0.5) / fadeLength), s = std::sin (1.57079633f * t);
            const float in = s * s;
            for (int c = 0; c < channels; ++c)
                a[c] = in * a[c] + (1.0f - in) * b[c];
            leaving += speed;
            fade += 1.0;
            if (fade >= fadeLength)
                fadeLength = 0.0;
        }
        for (int c = 0; c < channels; ++c)
        {
            low[c][0] += softening * (a[c] - low[c][0]);
            low[c][1] += softening * (low[c][0] - low[c][1]);
            out[c][i] = low[c][1];
        }
        position += speed;
    }
}
} // namespace pitchy
