// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Engine.h"

#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>

using namespace pitchy;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what)
{
    failures += ok ? 0 : 1;
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

using Audio = std::vector<float>;
constexpr double pi = 3.14159265358979323846;

// The standard library's own distributions give different numbers on different systems.
// These don't, so a test that passes on one passes on all.
struct Dice
{
    explicit Dice (unsigned seed) : r (seed) {}
    double even() { return (double) r() / 4294967296.0; }
    double bell() { return std::sqrt (-2.0 * std::log (even() + 1.0e-12)) * std::cos (2.0 * pi * even()); }
    std::mt19937 r;
};

// A plucked string: partials that fade, the high ones faster, and the click of a pick.
void pluck (Audio& a, double rate, double hz, double at, double level = 0.15, double length = 10.0, unsigned seed = 1)
{
    Dice dice (seed * 7919u + (unsigned) (hz * 10.0));
    for (int k = 1; k * hz < 8000.0; ++k)
    {
        const double p = 2.0 * pi * dice.even(), amount = level * std::abs (std::sin (k * 0.44) * std::sin (k * 0.28)) / std::pow (k, 1.1) * 2.0, fade = 4.0 / (1.0 + k * hz / 900.0);
        for (size_t i = (size_t) (at * rate); i < a.size(); ++i)
        {
            const double t = (double) i / rate - at;
            if (t > length)
                break;
            a[i] += (float) (amount * (1.0 - std::exp (-t / 0.001)) * std::exp (-6.9 * t / fade) * std::sin (2.0 * pi * k * hz * t + p));
        }
    }
    for (int i = 0; i < (int) (0.006 * rate); ++i)
        if ((size_t) (at * rate) + (size_t) i < a.size())
            a[(size_t) (at * rate) + (size_t) i] += (float) (level * 0.4 * dice.bell() * std::exp (-i / (0.0012 * rate)));
}

Audio run (const Audio& in, double rate, const std::function<Controls (double)>& at, int block = 256, Audio* right = nullptr)
{
    Engine e;
    e.prepare (rate, right != nullptr ? 2 : 1);
    Audio out = in;
    for (size_t i = 0; i < out.size(); i += (size_t) block)
    {
        float* part[2] = { out.data() + i, right != nullptr ? right->data() + i : nullptr };
        e.process (part, (int) std::min ((size_t) block, out.size() - i), at ((double) i / rate));
    }
    return out;
}

Controls with (int setting, Sound sound, Timing timing, float pedal, bool on = true)
{
    Controls c;
    c.setting = setting;
    c.sound = sound;
    c.timing = timing;
    c.pedal = pedal;
    c.on = on;
    return c;
}

// How much of one frequency there is between two moments.
double amount (const Audio& a, double rate, double hz, double from, double to)
{
    double re = 0.0, im = 0.0, sum = 0.0;
    const int first = (int) (from * rate), last = (int) (to * rate);
    for (int i = first; i < last; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (i - first) / (last - first));
        re += w * a[(size_t) i] * std::cos (2.0 * pi * hz * i / rate);
        im += w * a[(size_t) i] * std::sin (2.0 * pi * hz * i / rate);
        sum += w;
    }
    return 2.0 * std::sqrt (re * re + im * im) / sum;
}

double peakNear (const Audio& a, double rate, double hz, double from, double to)
{
    double best = 0.0, at = hz;
    for (double cents = -80.0; cents <= 80.0; cents += 1.0)
    {
        const double f = hz * std::exp2 (cents / 1200.0), v = amount (a, rate, f, from, to);
        if (v > best)
        {
            best = v;
            at = f;
        }
    }
    return at;
}

double rms (const Audio& a, double rate, double from, double to)
{
    double sum = 0.0;
    const int first = (int) (from * rate), last = (int) (to * rate);
    for (int i = first; i < last; ++i)
        sum += (double) a[(size_t) i] * a[(size_t) i];
    return std::sqrt (sum / (last - first));
}

double decibels (double g) { return 20.0 * std::log10 (std::max (1.0e-9, g)); }

const char* nameOf (Sound s) { return s == Sound::classic ? "Classic" : (s == Sound::chords ? "Chords" : "1989"); }
const char* nameOf (Timing t) { return t == Timing::live ? "Live" : "Studio"; }
} // namespace

int main()
{
    constexpr double rate = 48000.0;
    const Sound sounds[] = { Sound::classic, Sound::chords, Sound::vintage };
    const Timing timings[] = { Timing::live, Timing::studio };

    Audio a3 ((size_t) (rate * 1.6));
    pluck (a3, rate, 220.0, 0.2);

    // Every setting lands where the pedal's manual says it should, toe up and toe down.
    for (const auto sound : sounds)
        for (const auto timing : timings)
        {
            double worst = 0.0;
            std::string where;
            for (int s = 0; s < settingCount; ++s)
            {
                const auto& setting = settings[(size_t) s];
                if (setting.group == Group::detune)
                    continue;
                for (const float pedal : { 0.0f, 1.0f })
                {
                    const double semitones = pedal > 0.5f ? setting.toeDown : setting.toeUp, wanted = 220.0 * std::exp2 (semitones / 12.0);
                    const auto out = run (a3, rate, [&] (double) { return with (s, sound, timing, pedal); });
                    const double found = peakNear (out, rate, wanted, 0.6, 1.5), cents = 1200.0 * std::abs (std::log2 (found / wanted));
                    if (cents > worst)
                    {
                        worst = cents;
                        where = std::string (setting.name) + (pedal > 0.5f ? ", toe down" : ", toe up");
                    }
                }
            }
            check (worst <= (sound == Sound::vintage ? 12.0 : 4.0), std::string (nameOf (sound)) + " " + nameOf (timing) + ": all bends and harmonies in tune, worst " + std::to_string ((int) worst) + " cents " + (worst > 0 ? "(" + where + ")" : ""));
        }

    // Harmony keeps your own note and adds the other as loud. Detune brings in its copy with the pedal.
    {
        const auto out = run (a3, rate, [] (double) { return with (14, Sound::chords, Timing::studio, 0.0f); });
        const double own = amount (out, rate, 220.0, 0.6, 1.5), other = amount (out, rate, 220.0 * std::exp2 (7.0 / 12.0), 0.6, 1.5);
        check (std::abs (decibels (own / other)) < 1.0, "harmony: both voices equally loud");
        const auto up = run (a3, rate, [] (double) { return with (20, Sound::classic, Timing::live, 0.0f); });
        double difference = 0.0;
        for (size_t i = 0; i < up.size(); ++i)
            difference = std::max (difference, (double) std::abs (up[i] - a3[i]));
        check (difference < 1.0e-6, "detune: toe up is your guitar alone");
        Audio tone ((size_t) (rate * 4.0));
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float) std::sin (2.0 * pi * 880.0 * (double) i / rate);
        for (const auto& [s, cents] : { std::pair<int, double> { 19, -4.0 }, { 20, -30.0 } })
        {
            const auto down = run (tone, rate, [s = s] (double) { return with (s, Sound::classic, Timing::studio, 1.0f); });
            // Two tones that close beat. Count the beat.
            const double hz = 880.0 * (1.0 - std::exp2 (cents / 1200.0));
            double low = 1.0, high = 0.0;
            for (double t = 1.0; t < 1.0 + 1.05 / hz && t < 3.9; t += 0.01)
            {
                const double v = rms (down, rate, t, t + 0.01);
                low = std::min (low, v);
                high = std::max (high, v);
            }
            check (low < 0.35 * high, std::string (settings[(size_t) s].name) + ": beats as " + std::to_string ((int) -cents) + " cents should");
        }
    }

    // The switch, and the timing Logic relies on.
    for (const auto timing : timings)
    {
        Engine e;
        e.prepare (rate, 1);
        const int delay = e.latency (timing);
        const auto off = run (a3, rate, [&] (double) { return with (1, Sound::chords, timing, 1.0f, false); });
        double difference = 0.0;
        for (size_t i = (size_t) delay; i < off.size(); ++i)
            difference = std::max (difference, (double) std::abs (off[i] - a3[i - (size_t) delay]));
        check (difference < 1.0e-6, std::string ("switched off, ") + nameOf (timing) + ": untouched, " + std::to_string (delay) + " samples later");
    }
    // Picks, many of them, because whether one goes wrong can come down to chance.
    const auto brightness = [] (const Audio& a, int i)
    {
        double v = 0.0;
        for (int k = 0; k < 48; ++k)
            v += std::abs (a[(size_t) (i + k)] - 3.0 * a[(size_t) (i + k - 1)] + 3.0 * a[(size_t) (i + k - 2)] - a[(size_t) (i + k - 3)]);
        return v;
    };
    const auto brightest = [&] (const Audio& a, double from, double to)
    {
        std::pair<double, int> best { 0.0, 0 };
        for (int i = (int) (from * rate); i < (int) (to * rate); ++i)
            best = std::max (best, { brightness (a, i), i });
        return best;
    };
    for (const auto sound : { Sound::classic, Sound::chords })
    {
        Engine e;
        e.prepare (rate, 1);
        const double delay = e.latency (Timing::studio) / rate;
        double worst = 0.0;
        for (unsigned seed = 1; seed <= 8; ++seed)
            for (const int s : { 0, 1, 3, 5, 7 })
            {
                Audio two ((size_t) (rate * 1.2));
                pluck (two, rate, 196.0, 0.2, 0.15, 0.55, seed);
                pluck (two, rate, 293.7, 0.75, 0.15, 10.0, seed);
                const auto out = run (two, rate, [&] (double) { return with (s, sound, Timing::studio, 1.0f); });
                const double meant = brightest (two, 0.72, 0.78).second / rate + delay, found = brightest (out, 0.72 + delay, 0.78 + delay).second / rate;
                worst = std::max (worst, std::abs (found - meant) * 1000.0);
            }
        check (worst < 4.0, std::string (nameOf (sound)) + " Studio: picks sound on time, within " + std::to_string (worst).substr (0, 3) + " ms");

        for (const auto timing : timings)
        {
            double loudest = 0.0;
            for (unsigned seed = 1; seed <= 8; ++seed)
                for (const int s : { 0, 1, 2, 5, 7 })
                {
                    // A dull note under a bright click, so that a second click has nothing to hide behind.
                    Audio one ((size_t) (rate * 0.7), 0.0f);
                    Dice dice (seed);
                    for (size_t i = (size_t) (0.2 * rate); i < one.size(); ++i)
                    {
                        const double t = (double) i / rate - 0.2;
                        one[i] = (float) (0.12 * (1.0 - std::exp (-t / 0.004)) * std::exp (-2.0 * t) * std::sin (2.0 * pi * 196.0 * t + seed) + (t < 0.01 ? 0.1 * dice.bell() * std::exp (-t / 0.0012) : 0.0));
                    }
                    const auto out = run (one, rate, [&] (double) { return with (s, sound, timing, 1.0f); });
                    const auto first = brightest (out, 0.19 + (timing == Timing::studio ? delay : 0.0), 0.23 + (timing == Timing::studio ? delay : 0.0));
                    const double after = first.second / rate + 0.006 + 0.006 / ratioOf (settings[(size_t) s].toeDown);
                    loudest = std::max (loudest, brightest (out, after, after + 0.06).first / first.first);
                }
            check (decibels (loudest) < -20.0, std::string (nameOf (sound)) + " " + nameOf (timing) + ": a pick sounds once, anything after it is " + std::to_string ((int) -decibels (loudest)) + " dB down");
        }
    }

    // Toe up is the note you played.
    for (const auto sound : { Sound::classic, Sound::chords })
    {
        const auto out = run (a3, rate, [&] (double) { return with (1, sound, Timing::studio, 0.0f); });
        Engine e;
        e.prepare (rate, 1);
        const int delay = e.latency (Timing::studio);
        double wrong = 0.0, all = 0.0;
        for (size_t i = (size_t) (0.3 * rate) + (size_t) delay; i < out.size(); ++i)
        {
            const double d = out[i] - a3[i - (size_t) delay];
            wrong += d * d;
            all += (double) a3[i - (size_t) delay] * a3[i - (size_t) delay];
        }
        check (decibels (std::sqrt (wrong / all)) < -50.0, std::string (nameOf (sound)) + " Studio: toe up leaves the note as it was, " + std::to_string ((int) decibels (std::sqrt (wrong / all))) + " dB off");
    }

    // A line drawn in Logic: halfway up it, the bend is half.
    for (const auto sound : { Sound::classic, Sound::chords })
    {
        const auto line = [] (double t) { return (float) std::clamp ((t - 0.5) / 0.8, 0.0, 1.0); };
        for (const int block : { 64, 1024 })
        {
            Audio longer ((size_t) (rate * 2.2));
            pluck (longer, rate, 220.0, 0.2, 0.2);
            const auto out = run (longer, rate, [&] (double t) { return with (1, sound, Timing::studio, line (t)); }, block);
            Engine e;
            e.prepare (rate, 1);
            const double late = e.latency (Timing::studio) / rate;
            double worst = 0.0;
            for (const double t : { 0.7, 0.9, 1.1 })
            {
                // Over 30 ms, the note should be centred on where the line is.
                double best = 0.0, at = 0.0;
                for (double semitones = 0.0; semitones <= 12.0; semitones += 0.05)
                {
                    double re = 0.0, im = 0.0, phase = 0.0;
                    const int first = (int) ((t + late - 0.02) * rate), count = (int) (0.04 * rate);
                    for (int i = 0; i < count; ++i)
                    {
                        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * i / count), slope = 12.0 / 0.8 * ((double) i / rate - 0.02);
                        phase += 2.0 * pi * 220.0 * std::exp2 ((semitones + slope) / 12.0) / rate;
                        re += w * out[(size_t) (first + i)] * std::cos (phase);
                        im += w * out[(size_t) (first + i)] * std::sin (phase);
                    }
                    if (re * re + im * im > best)
                    {
                        best = re * re + im * im;
                        at = semitones;
                    }
                }
                worst = std::max (worst, std::abs (at - 12.0 * line (t)));
            }
            check (worst < 0.3, std::string (nameOf (sound)) + " Studio, blocks of " + std::to_string (block) + ": follows a drawn line within " + std::to_string (worst).substr (0, 4) + " semitones");
        }
    }

    // Nothing depends on how the host slices time.
    for (const auto sound : sounds)
        for (const auto timing : timings)
        {
            const auto whole = run (a3, rate, [&] (double) { return with (0, sound, timing, 1.0f); }, 512);
            double difference = 0.0;
            for (const int block : { 1, 37, 4096 })
            {
                const auto other = run (a3, rate, [&] (double) { return with (0, sound, timing, 1.0f); }, block);
                for (size_t i = 0; i < whole.size(); ++i)
                    difference = std::max (difference, (double) std::abs (whole[i] - other[i]));
            }
            check (difference < 1.0e-6, std::string (nameOf (sound)) + " " + nameOf (timing) + ": the same at any buffer size");
        }

    // No clicks, whatever you do with your feet.
    {
        Audio steady ((size_t) (rate * 6.0));
        for (size_t i = 0; i < steady.size(); ++i)
            steady[i] = 0.2f * (float) std::sin (2.0 * pi * 196.0 * (double) i / rate);
        for (const auto sound : sounds)
            for (const auto timing : timings)
            {
                std::mt19937 r (5);
                Controls c = with (1, sound, timing, 0.0f);
                int until = 0;
                const auto out = run (steady, rate, [&] (double)
                {
                    if (--until <= 0)
                    {
                        until = 5 + (int) (r() % 40);
                        switch (r() % 3)
                        {
                            case 0: c.pedal = (float) (r() % 1000) / 999.0f; break;
                            case 1: c.on = ! c.on; break;
                            default: c.setting = (int) (r() % settingCount); break;
                        }
                    }
                    return c;
                }, 128);
                // A 196 Hz tone bent two octaves up has no business above 5 kHz. A click does.
                double worst = 0.0, x1 = 0.0, x2 = 0.0, x3 = 0.0;
                for (const float x : out)
                {
                    const double d = x - 3.0 * x1 + 3.0 * x2 - x3;
                    x3 = x2;
                    x2 = x1;
                    x1 = x;
                    worst = std::max (worst, std::abs (d));
                }
                check (worst < 0.05, std::string (nameOf (sound)) + " " + nameOf (timing) + ": random stamping doesn't click, " + std::to_string (worst).substr (0, 6));
            }
        // And changing sound or timing while it plays.
        int step = 0;
        const auto out = run (steady, rate, [&] (double) { const int k = step++ / 60; return with (1, sounds[k % 3], timings[(k / 3) % 2], 0.6f); }, 128);
        double worst = 0.0, x1 = 0.0, x2 = 0.0, x3 = 0.0;
        for (const float x : out)
        {
            const double d = x - 3.0 * x1 + 3.0 * x2 - x3;
            x3 = x2;
            x2 = x1;
            x1 = x;
            worst = std::max (worst, std::abs (d));
        }
        check (worst < 0.05, "changing sound and timing doesn't click, " + std::to_string (worst).substr (0, 6));
    }

    // Stereo stays stereo.
    for (const auto sound : sounds)
    {
        Audio left = a3, silent (a3.size(), 0.0f), same = a3;
        const auto l = run (left, rate, [&] (double) { return with (1, sound, Timing::studio, 1.0f); }, 256, &silent);
        check (rms (silent, rate, 0.2, 1.5) < 1.0e-4 && rms (l, rate, 0.3, 1.5) > 0.005, std::string (nameOf (sound)) + ": a guitar on the left stays on the left");
        const auto both = run (a3, rate, [&] (double) { return with (1, sound, Timing::studio, 1.0f); }, 256, &same);
        double difference = 0.0;
        for (size_t i = 0; i < both.size(); ++i)
            difference = std::max (difference, (double) std::abs (both[i] - same[i]));
        check (difference < 1.0e-5, std::string (nameOf (sound)) + ": a centred guitar stays centred");
    }

    // Rubbish in, nothing dangerous out. Any sample rate.
    for (const double other : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        bool sane = true, tuned = true;
        for (const auto sound : sounds)
            for (const auto timing : timings)
            {
                Audio in ((size_t) (other * 1.2));
                pluck (in, other, 220.0, 0.1);
                const auto out = run (in, other, [&] (double) { return with (2, sound, timing, 1.0f); });
                const double wanted = 220.0 * std::exp2 (7.0 / 12.0);
                tuned = tuned && std::abs (1200.0 * std::log2 (peakNear (out, other, wanted, 0.5, 1.15) / wanted)) < 12.0;
                for (size_t i = 0; i < in.size(); i += 977)
                    in[i] = i % 2 == 0 ? NAN : INFINITY;
                for (const float x : run (in, other, [&] (double) { return with (0, sound, timing, 1.0f); }))
                    sane = sane && std::isfinite (x) && std::abs (x) < 200.0f;
            }
        check (tuned, std::to_string ((int) other) + " Hz: in tune");
        check (sane, std::to_string ((int) other) + " Hz: broken input can't get through");
    }
    {
        const Audio nothing ((size_t) rate, 0.0f);
        double loudest = 0.0;
        for (const auto sound : sounds)
            for (const auto timing : timings)
                for (const float x : run (nothing, rate, [&] (double t) { return with (0, sound, timing, (float) std::fmod (t * 3.0, 1.0)); }))
                    loudest = std::max (loudest, (double) std::abs (x));
        check (loudest == 0.0, "silence stays silent");
    }

    std::printf ("\n%s\n", failures == 0 ? "All good." : "There were failures.");
    return failures == 0 ? 0 : 1;
}
