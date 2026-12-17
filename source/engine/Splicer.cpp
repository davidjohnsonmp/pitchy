// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Splicer.h"

namespace pitchy
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr float still = 0.0005f;      // closer to normal speed than this counts as not bending
constexpr double oldClock = 31250.0;  // 1989: samples a second inside the box
} // namespace

void Splicer::prepare (double sampleRate, int channelCount)
{
    rate = sampleRate;
    channels = channelCount;
    position = leaving = fade = fadeLength = 0.0;
    period = candidate = 0.0;
    range = 0.0f;
}

void Splicer::begin (const History& h, int64_t now, Style s)
{
    style = s;
    position = (double) now - s.hang - (s.studio ? s.target : ms (4.0));
    fade = fadeLength = 0.0;
    handled = Attacks::none;
    rest = untilFollow = 0;
    wander = 0.0;
    period = candidate = 0.0;
    range = 0.0f;
    for (auto& c : low)
        c[0] = c[1] = 0.0f;
    if (s.vintage)
    {
        followPitch (h, now);
        followPitch (h, now);
    }
}

float Splicer::fitOf (const Ring& ring, int64_t a, int64_t b, int count) const noexcept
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

// The jump between `from` and `to` after which the sound carries on as if nothing happened.
Splicer::Match Splicer::search (const History& h, int64_t now, double from, double to, double favoured, float fussy) const noexcept
{
    const int thin = h.thin;
    if (from > to)
        std::swap (from, to);
    const int64_t centre = (int64_t) std::floor (position);
    const int before = (int) ms (9.0);
    // What comes next matters most, but it has to have been played already, here and there.
    const int64_t room = now - h.half - centre - (int64_t) std::ceil (std::max (0.0, to)) - 2;
    const int after = (int) std::clamp<int64_t> (room, 0, (int64_t) ms (9.0));

    Match best;
    float bestScore = -1.0e9f;
    {
        const int64_t a = (centre - before) / thin;
        const int count = std::max (4, (before + after) / thin);
        const int first = (int) std::ceil (from / thin), last = std::max (first, (int) std::floor (to / thin));
        const float* x = h.coarse.from (a);
        float xx = 1.0e-9f, yy = 1.0e-9f;
        const float* y = h.coarse.from (a + first);
        for (int i = 0; i < count; ++i)
        {
            xx += x[i] * x[i];
            yy += y[i] * y[i];
        }
        for (int j = first; j <= last; ++j)
        {
            y = h.coarse.from (a + j);
            float xy = 0.0f;
            for (int i = 0; i < count; ++i)
                xy += x[i] * y[i];
            const float fit = xy / std::sqrt (xx * std::max (yy, 1.0e-9f));
            const float score = fit - fussy * (float) (std::abs (j * thin - favoured) / ms (1.0));
            if (score > bestScore)
            {
                bestScore = score;
                best.jump = j * thin;
                best.fit = fit;
            }
            yy += y[count] * y[count] - y[0] * y[0];
        }
    }

    // Now to a fraction of a sample, on the bright version, so that the treble lines up too.
    const int64_t a = centre - before;
    const int count = before + after, around = thin + 1;
    float around3[3] = { -1.0f, -1.0f, -1.0f };
    float previous = -1.0f, top = -2.0f;
    int where = 0;
    const int coarseJump = (int) best.jump;
    for (int d = -around; d <= around + 1; ++d)
    {
        const float fit = d <= around ? fitOf (h.bright, a, a + coarseJump + d, count) : -1.0f;
        if (d > -around && where == d - 1)
            around3[2] = fit;
        if (fit > top && d <= around)
        {
            top = fit;
            where = d;
            around3[0] = previous;
            around3[1] = fit;
            around3[2] = -1.0f;
        }
        previous = fit;
    }
    double part = 0.0;
    if (where > -around && where < around)
    {
        const float bend = around3[0] - 2.0f * around3[1] + around3[2];
        if (bend < -1.0e-6f)
            part = std::clamp (0.5 * (double) (around3[0] - around3[2]) / (double) bend, -0.5, 0.5);
    }
    best.jump = std::clamp (coarseJump + where + part, from, to);
    best.fit = fitOf (h.mid, a, a + (int64_t) std::lround (best.jump), count);
    return best;
}

// How far after a pick it is safe to land: past its noise if there is room, or else just past it.
double Splicer::clearOf (double since) const noexcept { return std::clamp (since - ms (2.6), ms (0.4), ms (3.5)); }

void Splicer::hop (double jump, float fit, double fadeSamples) noexcept
{
    leaving = position;
    position += jump;
    fade = 0.0;
    fadeLength = std::max (8.0, fadeSamples);
    fadeFit = std::clamp (fit, 0.0f, 1.0f);
}

void Splicer::steerLive (const History& h, const Attacks& attacks, int64_t now, float speed) noexcept
{
    const double lagNow = lag (now), drift = speed - 1.0;
    const double fadeFor = std::clamp (ms (5.5) / std::max (0.01, drift), ms (2.0), ms (4.0));
    const double need = style.hang + Sinc::reach (speed) + std::max (0.0, drift) * fadeFor + 2.0;

    const int64_t pick = attacks.next ((int64_t) position);
    if (pick != Attacks::none && pick != handled && pick <= now && drift > still && pick - handled < (int64_t) ms (30.0))
        handled = pick;   // going back for this one would hit the last one twice
    else if (pick != Attacks::none && pick != handled && pick <= now)
    {
        handled = pick;
        const double remaining = ((double) pick - position) / speed;
        if (drift > still)
        {
            // Hang back a little now, so the whole pick gets through before anything has to repeat.
            const double want = need + ms (9.5) * drift / speed, then = lagNow - drift * remaining;
            if (then < want - ms (1.0))
            {
                const auto m = search (h, now, -(want - then) - ms (5.0), -(want - then) * 0.7, -(want - then), 0.02f);
                hop (m.jump, m.fit, std::min (fadeFor, std::max (ms (0.4), remaining * 0.9)));
                return;
            }
        }
        else
        {
            // Skip straight to the new note.
            const double quick = ms (1.5), landing = (double) pick - quick * speed - ms (0.5) - style.hang;
            if (landing - position > ms (1.0) && (double) now - landing > Sinc::reach (speed))
            {
                hop (landing - position, 0.0f, quick);
                return;
            }
        }
    }

    if (drift > still && lagNow < need + 1.0)
    {
        double longest = ms (18.0);
        const double since = position - (double) attacks.last ((int64_t) position);
        if (since > ms (2.6))
            longest = std::min (longest, since - clearOf (since));
        auto m = search (h, now, -longest, -ms (2.2), -ms (9.0), 0.004f);
        if (m.fit < 0.85f && since > ms (28.0))
        {
            const auto wider = search (h, now, -ms (28.0), -ms (18.0), -ms (18.0), 0.0f);
            if (wider.fit > m.fit + 0.08f)
                m = wider;
        }
        // Arriving here with no room at all means the pedal was stamped: fade as long as there is sound.
        const double possible = (lagNow - Sinc::zeros - 2.0) / drift;
        hop (m.jump, m.fit, std::min (fadeFor, std::max (ms (0.3), possible)));
    }
    else if (drift < -still && lagNow > need + ms (14.0) && --rest <= 0)
    {
        const auto m = search (h, now, ms (2.2), lagNow - need, std::min (ms (13.0), lagNow - need), 0.004f);
        if (m.fit > 0.9f || lagNow > need + ms (20.0))
            hop (m.jump, m.fit, ms (4.0));
        else
            rest = (int) ms (1.0);
    }
}

void Splicer::steerStudio (const History& h, const Attacks& attacks, int64_t now, float speed) noexcept
{
    const double drift = speed - 1.0, goal = style.target + style.hang, late = lag (now) - goal;
    const double quick = ms (3.0), lead = ms (5.0);

    // Every pick should sound at exactly the right moment.
    const int64_t pick = attacks.next ((int64_t) position);
    if (pick != Attacks::none && pick != handled && drift > still && pick - handled < (int64_t) ms (30.0))
        handled = pick;   // going back for this one would hit the last one twice
    else if (pick != Attacks::none && pick != handled)
    {
        const double remaining = ((double) pick - position) / speed, due = (double) pick + goal - (double) now;
        if (std::min (remaining, due) <= lead)
        {
            handled = pick;
            const double wish = (remaining - due) * speed;
            if (std::abs (wish) > ms (0.25))
            {
                const double slack = ms (1.5) * std::min (1.0f, speed);
                auto m = search (h, now, wish - slack, std::min (wish + slack, (double) pick - position - quick * speed), wish, 0.03f);
                const double left = ((double) pick - position - m.jump) / speed;
                hop (m.jump, m.fit, std::clamp (std::min (left, std::abs (wish) > ms (3.0) ? left : remaining) * 0.8, ms (0.5), quick));
                return;
            }
        }
        // Don't start anything that would still be going when it arrives.
        if (std::min (remaining, due) <= lead + quick)
            return;
    }

    if (std::abs (drift) <= still || --rest > 0)
        return;
    const double swing = ms (24.0), over = drift > 0.0 ? -late : late;   // how far we have wandered
    if (over < swing * 0.2)
        return;
    const double fadeFor = std::clamp (ms (9.0) / std::abs (drift), ms (2.5), ms (6.0));
    double shortest = ms (2.2), longest = over + swing * 0.55;
    if (drift > 0.0)
    {
        const double since = position - (double) attacks.last ((int64_t) position);
        longest = std::min (longest, since - clearOf (since));
        if (longest < shortest)
        {
            if (over < swing)
                return;
            longest = swing;
        }
    }
    const double middle = std::clamp (over + swing * 0.2, shortest, longest);
    const auto m = drift > 0.0 ? search (h, now, -longest, -shortest, -middle, 0.0015f) : search (h, now, shortest, longest, middle, 0.0015f);
    if (m.fit > 0.985f || over > swing * 0.5)
        hop (m.jump, m.fit, fadeFor);
    else
        rest = (int) (ms (1.2) / std::max (1.0, std::abs (drift)));
}

// What an early chip could do: compare the last two cycles, believe an answer once it has
// seen it twice, and keep the old one until then.
void Splicer::followPitch (const History& h, int64_t now) noexcept
{
    const int thin = h.thin, shortest = std::max (2, (int) (ms (0.8) / thin)), longest = (int) (ms (19.0) / thin), count = (int) (ms (13.0) / thin);
    const int64_t end = h.newestCoarse (now) + 1;
    const float* x = h.coarse.from (end - count);
    float fits[400];
    float top = 0.0f;
    const int lags = std::min (longest, 398);
    for (int j = shortest - 1; j <= lags + 1; ++j)
        top = std::max (top, fits[j] = fitOf (h.coarse, end - count, end - count - j, count));
    (void) x;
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

void Splicer::steerVintage (const History& h, int64_t now, float speed) noexcept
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
    const double lagNow = lag (now);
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
        hop (jump, 1.0f, fadeFor);
}

// Read the way the box did: a slower clock, straight lines between samples, and a converter
// with few steps whose range follows how hard you play.
void Splicer::readVintage (const History& h, int64_t now, double at, float* out) noexcept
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

void Splicer::process (const History& h, const Attacks& attacks, int64_t first, const float* speeds, int count, float* const* out) noexcept
{
    const float close = (float) std::exp (-1.0 / (0.05 * rate)), softening = 1.0f - (float) std::exp (-2.0 * pi * 7000.0 / rate);
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = first + i;
        float speed = speeds[i];
        if (style.vintage)
        {
            if (style.hang > 0.0)
            {
                // Detune never sat still in the first pedals. Let it drift by a few cents, never quite the same way twice.
                const double t = wander / rate;
                wander += 1.0;
                speed *= 1.0f + 0.0034f * (float) (0.5 * std::sin (2.0 * pi * 0.37 * t) + 0.32 * std::sin (2.0 * pi * 0.89 * t + 1.0) + 0.18 * std::sin (2.0 * pi * 1.71 * t + 2.0));
            }
            steerVintage (h, now, speed);
        }
        else if (fadeLength == 0.0)
        {
            if (style.studio)
                steerStudio (h, attacks, now, speed);
            else
                steerLive (h, attacks, now, speed);
        }

        float a[2] = {}, b[2] = {};
        // The filter that guards against aliasing needs samples on both sides. Right behind the
        // newest one, make do with what there is.
        const auto read = [&] (double at, float* to)
        {
            if (style.vintage)
                return readVintage (h, now, at, to);
            const double behind = (double) now - at;
            const float safe = (float) std::max (1.0, (behind - 1.0) / Sinc::zeros);
            sinc.read (h.channel, channels, behind < Sinc::zeros + 1 ? (double) now - Sinc::zeros - 1 : at, std::min (speed, safe), to);
        };
        if (style.vintage)
            range = std::max (std::abs (h.mid[(int64_t) position]), range * close);
        read (position, a);
        if (fadeLength > 0.0)
        {
            read (leaving, b);
            const float t = (float) ((fade + 0.5) / fadeLength), s = std::sin (1.57079633f * t);
            const float in = s * s, away = 1.0f - in;
            // Two waves that only half agree add up quieter. Make up for it.
            const float level = 1.0f / std::sqrt (in * in + away * away + 2.0f * fadeFit * in * away);
            for (int c = 0; c < channels; ++c)
                a[c] = level * (in * a[c] + away * b[c]);
            leaving += speed;
            fade += 1.0;
            if (fade >= fadeLength)
                fadeLength = 0.0;
        }
        for (int c = 0; c < channels; ++c)
        {
            if (style.vintage)
            {
                low[c][0] += softening * (a[c] - low[c][0]);
                low[c][1] += softening * (low[c][0] - low[c][1]);
                a[c] = low[c][1];
            }
            out[c][i] = a[c];
        }
        position += speed;
    }
}
} // namespace pitchy
