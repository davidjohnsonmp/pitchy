// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Engine.h"
#include "measure.h"

#include <array>
#include <functional>
#include <random>

using namespace pitchy;

namespace
{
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

// Strings whose every partial is known, before and after bending. Whatever else comes out is an artefact.
struct Take
{
    struct Partial
    {
        size_t from;
        std::vector<double> phase;      // after bending
        std::vector<float> size;
    };
    Audio played;
    std::vector<Partial> partials;
    std::vector<double> picks;
    double rate = 48000.0;

    using Line = std::function<double (double)>;    // semitones at a time

    // `bend` is what the pedal does, over the time of the take. `finger` is what the hand does, over the time of the note.
    void add (double hz, double at, double length, const Line& bend, const Line& finger = [] (double) { return 0.0; }, double level = 0.15)
    {
        Dice dice ((unsigned) (hz * 10.0));
        const auto first = (size_t) (at * rate), count = std::min (played.size() - first, (size_t) (length * rate));
        std::vector<double> own (count), bent (count);
        for (size_t i = 0; i < count; ++i)
        {
            const double t = (double) i / rate;
            own[i] = hz * std::exp2 (finger (t) / 12.0) / rate;
            bent[i] = own[i] * std::exp2 (bend (at + t) / 12.0);
        }
        for (int k = 1; k * hz < 6500.0; ++k)
        {
            const double sharp = k * std::sqrt (1.0 + 1.2e-4 * k * k), start = 2.0 * pi * dice.even();
            const double amount = level * std::abs (std::sin (k * 0.41)) * 1.6 / std::pow (k, 1.15), fade = 5.0 / (1.0 + k * hz / 1100.0);
            Partial p { first, std::vector<double> (count), std::vector<float> (count) };
            double x = start, y = start;
            for (size_t i = 0; i < count; ++i)
            {
                const double t = (double) i / rate, left = length - t;
                p.size[i] = (float) (amount * (1.0 - std::exp (-t / 0.001)) * std::exp (-6.9 * t / fade) * std::min (1.0, left / 0.02));
                p.phase[i] = y;
                played[first + i] += p.size[i] * (float) std::sin (x);
                x += 2.0 * pi * sharp * own[i];
                y += 2.0 * pi * sharp * bent[i];
            }
            partials.push_back (std::move (p));
        }
        for (int i = 0; i < (int) (0.006 * rate); ++i)
            played[first + (size_t) i] += (float) (level * 0.4 * dice.bell() * std::exp (-i / (0.0012 * rate)));
        picks.push_back (at);
    }

    // How loud the artefacts are next to the rest, in dB. Every partial is fitted at once, 56 ms at a time.
    // Live's bent note follows yours by a little: up to `lag`. The delay that fits best is taken, but it is one
    // delay for the whole take, and the pieces overlap. Otherwise a fault that comes back regularly could be
    // stepped round, or hide in between.
    double artefacts (const Audio& out, double delay, double lag) const
    {
        const int size = (int) (0.056 * rate), late = (int) std::lround (delay * rate), later = (int) std::lround (lag * rate), step = (int) (0.003 * rate);
        std::vector<double> wrong ((size_t) (later / step + 1)), all (wrong.size(), 1.0e-12);
        for (int start = 0; start + size + late + later < (int) out.size() && start + size < (int) played.size(); start += size / 2)
        {
            bool clear = true;
            for (const double p : picks)
                clear = clear && (p < start / rate - 0.018 || p > (start + size) / rate);
            if (! clear)
                continue;
            std::vector<std::vector<double>> basis;
            for (const auto& p : partials)
            {
                const int64_t offset = start - (int64_t) p.from;
                if (offset < 0 || offset + size > (int64_t) p.phase.size() || p.size[(size_t) offset + (size_t) size / 2] < 5.0e-5f)
                    continue;
                std::vector<double> a ((size_t) size), b ((size_t) size);
                for (int i = 0; i < size; ++i)
                {
                    const double w = (0.5 - 0.5 * std::cos (2.0 * pi * i / size)) * p.size[(size_t) (offset + i)] / p.size[(size_t) offset + (size_t) size / 2];
                    a[(size_t) i] = w * std::sin (p.phase[(size_t) (offset + i)]);
                    b[(size_t) i] = w * std::cos (p.phase[(size_t) (offset + i)]);
                }
                basis.push_back (std::move (a));
                basis.push_back (std::move (b));
            }
            if (basis.empty())
                continue;
            const auto dot = [] (const std::vector<double>& x, const std::vector<double>& y)
            {
                double sum = 0.0;
                for (size_t i = 0; i < x.size(); ++i)
                    sum += x[i] * y[i];
                return sum;
            };
            // Least squares, by way of Cholesky.
            const size_t n = basis.size();
            std::vector<double> m (n * n);
            double trace = 0.0;
            for (size_t r = 0; r < n; ++r)
            {
                for (size_t c = 0; c <= r; ++c)
                    m[r * n + c] = dot (basis[r], basis[c]);
                trace += m[r * n + r];
            }
            for (size_t r = 0; r < n; ++r)
                for (size_t c = 0; c <= r; ++c)
                {
                    double sum = m[r * n + c] + (r == c ? 1.0e-6 * trace / (double) n : 0.0);
                    for (size_t k = 0; k < c; ++k)
                        sum -= m[r * n + k] * m[c * n + k];
                    m[r * n + c] = r == c ? std::sqrt (std::max (1.0e-12, sum)) : sum / m[c * n + c];
                }
            for (int extra = 0; extra <= later; extra += step)
            {
                std::vector<double> rest ((size_t) size), v (n);
                for (int i = 0; i < size; ++i)
                    rest[(size_t) i] = (0.5 - 0.5 * std::cos (2.0 * pi * i / size)) * out[(size_t) (start + late + extra + i)];
                const double loud = dot (rest, rest) + 1.0e-12;
                for (size_t r = 0; r < n; ++r)
                {
                    v[r] = dot (basis[r], rest);
                    for (size_t k = 0; k < r; ++k)
                        v[r] -= m[r * n + k] * v[k];
                    v[r] /= m[r * n + r];
                }
                for (size_t r = n; r-- > 0;)
                {
                    for (size_t k = r + 1; k < n; ++k)
                        v[r] -= m[k * n + r] * v[k];
                    v[r] /= m[r * n + r];
                }
                for (size_t r = 0; r < n; ++r)
                    for (size_t i = 0; i < rest.size(); ++i)
                        rest[i] -= v[r] * basis[r][i];
                wrong[(size_t) (extra / step)] += dot (rest, rest);
                all[(size_t) (extra / step)] += loud;
            }
        }
        double least = 1.0e9;
        for (size_t i = 0; i < wrong.size(); ++i)
            least = std::min (least, wrong[i] / all[i]);
        return 10.0 * std::log10 (least + 1.0e-12);
    }
};

// Plays a take through, asking about every block before it goes. The answer may shorten the block.
Audio play (const Audio& in, double rate, int block, const std::function<Controls (int first, int& count)>& ask)
{
    Engine e;
    e.prepare (rate, 1);
    Audio out = in;
    for (int i = 0; i < (int) out.size();)
    {
        int count = std::min (block, (int) out.size() - i);
        const auto c = ask (i, count);
        float* part[2] = { out.data() + i, nullptr };
        e.process (part, count, c);
        i += count;
    }
    return out;
}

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

    // 1989 joins its two playing points a whole number of cycles apart. High up the neck a cycle is so short that
    // the least error in it is heard as a wrong pitch, most of all on the widest bends.
    for (const double hz : { 659.26, 987.77 })
    {
        Audio high ((size_t) (rate * 1.6));
        pluck (high, rate, hz, 0.2);
        for (const auto timing : timings)
        {
            double worst = 0.0;
            for (int i = 0; i < 10; ++i)
            {
                const double wanted = hz * ratioOf (settings[(size_t) i].toeDown);
                const auto out = run (high, rate, [&] (double) { return with (i, Sound::vintage, timing, 1.0f); });
                worst = std::max (worst, std::abs (1200.0 * std::log2 (peakNear (out, rate, wanted, 0.6, 1.5) / wanted)));
            }
            check (worst <= 12.0, std::string ("1989 ") + nameOf (timing) + ", a note of " + text (hz, 0) + " Hz: ten bends in tune, worst " + text (worst, 1) + " cents");
        }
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

    // Live has nothing to do to your own note at toe up, and doesn't touch it. A bend and back leaves it as it was.
    for (const auto sound : { Sound::classic, Sound::chords })
    {
        const auto out = run (a3, rate, [&] (double t) { return with (4, sound, Timing::live, t > 0.7 && t < 0.9 ? 1.0f : 0.0f); }, 64);
        double difference = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
            if (i < (size_t) (0.69 * rate) || i > (size_t) (0.93 * rate))
                difference = std::max (difference, (double) std::abs (out[i] - a3[i]));
        check (difference < 1.0e-6, std::string (nameOf (sound)) + " Live: toe up is your guitar alone, with no delay");
    }

    // What counts as a pick. A chord that is left to ring comes round to its loudest again and again, and isn't one.
    {
        const auto picksIn = [&] (const Audio& played)
        {
            Attacks a;
            a.prepare (rate);
            std::vector<double> all;
            int64_t last = Attacks::none;
            for (size_t i = 0; i < played.size(); ++i)
            {
                a.push (played[i], (int64_t) i);
                if (const auto n = a.last ((int64_t) i); n != last)
                    all.push_back ((double) (last = n) / rate);
            }
            return all;
        };
        const auto unbent = [] (double) { return 0.0; };
        int extra = 0, played = 0, heard = 0;
        for (const auto& strings : { std::vector<double> { 61.74, 92.5, 123.47 }, { 55.0, 82.41, 110.0 }, { 82.41, 123.47, 146.83, 196.0, 246.94 }, { 65.41, 98.0, 130.81, 164.81, 246.94 }, { 61.74, 82.41 } })
            for (int k = 0; k < 6; ++k)
            {
                Take t;
                t.played.resize ((size_t) (rate * 2.4));
                for (const double hz : strings)
                    t.add (hz + 0.13 * k, 0.1, 2.25, unbent, unbent, 0.1);
                extra += (int) picksIn (t.played).size() - 1;
            }
        for (int k = 0; k < 4; ++k)
        {
            Take t;
            t.played.resize ((size_t) (rate * 2.0));
            const double step[] = { 0, 3, 5, 7, 10, 12, 15, 12, 10, 7, 5, 3 };
            for (int i = 0; i < 14; ++i)
                t.add ((164.8 + 0.1 * k) * std::exp2 (step[i % 12] / 12.0), 0.1 + 0.125 * i, 0.1225, unbent);
            const auto got = picksIn (t.played);
            for (const double p : t.picks)
            {
                ++played;
                heard += std::any_of (got.begin(), got.end(), [p] (double g) { return std::abs (g - p) < 0.005; }) ? 1 : 0;
            }
        }
        check (extra == 0, "held chords: " + std::to_string (extra) + " picks heard that weren't played, in 30 chords");
        check (heard >= played * 9 / 10, "a line of even picks: " + std::to_string (heard) + " of " + std::to_string (played) + " heard within 5 ms");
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

    // How clean it is, for a line up the neck, a wide bend with vibrato lower down, and a chord.
    {
        const auto lead = [] (Take& t, const Take::Line& bend)
        {
            const auto vibrato = [] (double s) { return 0.2 * std::clamp ((s - 0.15) / 0.15, 0.0, 1.0) * std::sin (2.0 * pi * 5.5 * s); };
            t.add (493.9, 0.1, 0.42, bend, vibrato);
            t.add (740.0, 0.55, 0.2, bend);
            t.add (987.8, 0.78, 0.9, bend, vibrato);
        };
        const auto solo = [] (Take& t, const Take::Line& bend)
        {
            t.add (196.0, 0.1, 0.8, bend, [] (double s) { return 2.0 * std::clamp ((s - 0.15) / 0.15, 0.0, 1.0) + 0.3 * std::clamp ((s - 0.4) / 0.15, 0.0, 1.0) * std::sin (2.0 * pi * 5.5 * s); });
            t.add (146.8, 0.95, 0.75, bend);
        };
        const auto chord = [] (Take& t, const Take::Line& bend)
        {
            int i = 0;
            for (const double hz : { 82.4, 123.5, 164.8, 207.7, 246.9, 329.6 })
                t.add (hz, 0.1 + 0.008 * i++, 1.5, bend, [] (double) { return 0.0; }, 0.08);
        };
        const auto still = [] (double semitones) { return [semitones] (double) { return semitones; }; };
        const auto swoop = [] (double t) { return 12.0 * std::clamp ((t - 1.0) / 0.06, 0.0, 1.0); };
        struct Case { const char* name; std::function<void (Take&, const Take::Line&)> notes; int setting; Take::Line bend; double studio, live; };   // at worst, in dB
        const Case cases[] = {
            { "a lead line, 1 octave up", lead, 1, still (12.0), -37.0, -29.0 },
            { "a lead line, 1 octave down", lead, 7, still (-12.0), -44.0, -39.0 },
            { "a wide finger bend low down, 1 octave up", solo, 1, still (12.0), -32.0, -17.0 },
            { "a chord, 5th up", chord, 2, still (7.0), -30.0, -21.0 },
            { "a chord, 1 octave down", chord, 7, still (-12.0), -37.0, -33.0 },
            { "a held note, swept 1 octave up in 60 ms", lead, 1, swoop, -43.0, -21.0 },
        };
        for (const auto& c : cases)
        {
            Take take;
            take.played.resize ((size_t) (rate * 1.75));
            c.notes (take, c.bend);
            take.played.resize ((size_t) (rate * 1.9));
            const double end = settings[(size_t) c.setting].toeDown;
            for (const auto timing : timings)
            {
                const auto out = run (take.played, rate, [&] (double t) { return with (c.setting, Sound::classic, timing, (float) (c.bend (t) / end)); }, 64);
                Engine e;
                e.prepare (rate, 1);
                const double worst = timing == Timing::studio ? c.studio : c.live;
                double found = take.artefacts (out, e.latency (timing) / rate, timing == Timing::studio ? 0.0 : 0.040);
                if (timing == Timing::live && &c == std::end (cases) - 1)
                    for (double early = -0.004; early < 0.0045; early += 0.0005)
                    {
                        // In Live, the note comes later than the sweep does. How much later is measured further down, and is no artefact.
                        Take other;
                        other.played.resize (take.played.size() - (size_t) (rate * 0.15));
                        c.notes (other, [&] (double t) { return c.bend (t + early); });
                        found = std::min (found, other.artefacts (out, 0.0, 0.040));
                    }
                check (found < worst, std::string (nameOf (timing)) + ", " + c.name + ": artefacts " + text (-found) + " dB down");
            }
        }
    }

    // The first tenth of a second of a small bend, as in a guitar that is tuned down. The recording itself can be
    // played for that long, which is far cleaner than frames can be so soon after a pick. The measure
    // finds two pieces here, 18 to 74 and 46 to 102 ms after the pick. Live can't do this upwards.
    for (const auto timing : timings)
        for (const double semitones : { -2.0, -1.0, 1.0, 2.0 })
        {
            if (timing == Timing::live && semitones > 0.0)
                continue;
            double worst = -1000.0;
            for (const auto& strings : { std::vector<double> { 82.41, 123.47, 146.83, 196.0, 246.94 }, { 61.74, 92.5, 123.47 } })
            {
                Take take;
                take.played.resize ((size_t) (rate * 0.278));
                for (const double hz : strings)
                    take.add (hz, 0.15, 0.128, [semitones] (double) { return semitones; }, [] (double) { return 0.0; }, 0.1);
                take.played.resize ((size_t) (rate * 0.5));
                const auto out = run (take.played, rate, [&] (double) { return with (semitones < 0.0 ? 4 : 1, Sound::classic, timing, (float) (semitones < 0.0 ? semitones / -2.0 : semitones / 12.0)); }, 64);
                Engine e;
                e.prepare (rate, 1);
                worst = std::max (worst, take.artefacts (out, e.latency (timing) / rate, timing == Timing::studio ? 0.0 : 0.012));
            }
            check (worst < -50.0, std::string (nameOf (timing)) + ", a chord just picked, " + text (semitones, 0) + " semitones: artefacts " + text (-worst) + " dB down");
        }

    // Notes that ring until the next pick, as when one string is picked again and again. The bent sound has to go on until
    // the new pick is heard, however far the bend has carried it. The measure above leaves out every piece with a pick in it.
    for (const auto timing : timings)
    {
        int holes = 0, played = 0;
        double longest = 0.0;
        for (const auto sound : { Sound::classic, Sound::chords })
            for (const int s : { 0, 1, 2, 4, 7 })
                for (const double gap : { 0.08, 0.1, 0.18, 0.26 })
                {
                    Audio in ((size_t) (rate * 1.7));
                    const double notes[] = { 196.0, 220.0, 246.9, 261.6, 293.7 };
                    int k = 0;
                    for (double t = 0.2; t < 1.45; t += gap, ++k)
                        pluck (in, rate, notes[k % 5], t, 0.2, gap, 5u + (unsigned) k);
                    played += k - 1;
                    const auto out = run (in, rate, [&] (double) { return with (s, sound, timing, 1.0f); });
                    Engine e;
                    e.prepare (rate, 1);
                    std::vector<double> sum (out.size() + 1, 0.0);
                    for (size_t i = 0; i < out.size(); ++i)
                        sum[i + 1] = sum[i] + (double) out[i] * out[i];
                    // 12 samples or more in a row that are 60 dB under the 20 ms around them
                    const auto around = (size_t) (rate * 0.01);
                    int quiet = 0;
                    for (size_t i = (size_t) (rate * 0.3) + (size_t) e.latency (timing); i < (size_t) (rate * 1.4) + (size_t) e.latency (timing); ++i)
                    {
                        if (std::abs (out[i]) < 0.001 * std::sqrt ((sum[i + around] - sum[i - around]) / (2.0 * (double) around)))
                        {
                            ++quiet;
                            continue;
                        }
                        holes += quiet >= 12 ? 1 : 0;
                        longest = std::max (longest, quiet * 1000.0 / rate);
                        quiet = 0;
                    }
                }
        check (holes == 0, std::string (nameOf (timing)) + ", notes that ring until the next pick: " + std::to_string (holes) + " silences in " + std::to_string (played) + " notes, longest " + text (longest, 2) + " ms");
    }

    // The pedal is stamped just after a pick, when Live has taken up the note expecting no bend, or a bend down.
    for (const auto sound : { Sound::classic, Sound::chords })
    {
        double latest = 0.0;
        for (const double after : { 0.002, 0.005, 0.01 })
        {
            Audio in ((size_t) (rate * 0.6));
            pluck (in, rate, 440.0, 0.2, 0.2);
            const auto out = run (in, rate, [&] (double t) { return with (10, sound, Timing::live, t < 0.2 + after ? 0.0f : 1.0f); }, 16);
            Audio bent = out;   // Harmony plays your own note as well
            for (size_t i = 0; i < bent.size(); ++i)
                bent[i] -= 0.70710678f * in[i];
            double at = 1.0;
            for (double t = 0.2 + after; t < 0.3 && at >= 1.0; t += 0.0005)
                if (std::abs (1200.0 * std::log2 (peakNear (bent, rate, 880.0, t, t + 0.015) / 880.0)) < 60.0)
                    at = t - 0.2 - after;
            latest = std::max (latest, at);
        }
        check (latest < 0.005, std::string (nameOf (sound)) + " Live, the pedal stamped just after a pick: an octave up is there within " + text (latest * 1000.0, 1) + " ms");
    }

    // Strings stopped dead have to stop. Nothing may ring on because the engine still has it in view, or, in Live,
    // because it is still on its way.
    for (const auto sound : { Sound::classic, Sound::chords })
        for (const auto timing : timings)
            for (const int s : { 1, 7 })
            {
                Take take;
                take.played.resize ((size_t) (rate * 1.2));
                for (const double hz : { 82.4, 123.5, 164.8 })
                    take.add (hz, 0.1, 0.5, [] (double) { return 0.0; });
                const auto out = run (take.played, rate, [&] (double) { return with (s, sound, timing, 1.0f); });
                Engine e;
                e.prepare (rate, 1);
                const double stop = 0.6 + e.latency (timing) / rate, left = decibels (rms (out, rate, stop + 0.015, stop + 0.06) / rms (out, rate, stop - 0.2, stop - 0.05));
                check (left < -38.0, std::string (nameOf (sound)) + " " + nameOf (timing) + ", " + settings[(size_t) s].name + ": a damped chord is " + text (-left) + " dB down 15 ms later");
            }

    // When a bend lands, against when it was drawn. Hosts say where the pedal is once per block, some cut
    // a block short at a corner or a jump, and some send the line itself.
    {
        Audio tone ((size_t) (rate * 1.6));
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float) std::sin (2.0 * pi * 440.0 * (double) i / rate);
        enum class Host { plain, cuts, sends };
        const auto lateness = [&] (Timing timing, int block, int over, Host host)
        {
            constexpr int start = 48147;
            const auto at = [over] (int i) { return (float) std::clamp ((double) (i - start + (over == 0)) / std::max (1, over), 0.0, 1.0); };
            PedalMove move;
            const auto out = play (tone, rate, block, [&] (int first, int& count)
            {
                auto c = with (1, Sound::classic, timing, at (first));
                for (const int corner : { start, start + over })
                    if (host == Host::cuts && corner > first && corner < first + count)
                        count = corner - first;
                if (host == Host::sends && first < start + std::max (1, over) && first + count > start)
                {
                    move = { start - first, over, 0.0f, 1.0f };
                    c.moves = &move;
                    c.moveCount = 1;
                }
                return c;
            });
            Engine e;
            e.prepare (rate, 1);
            std::pair<double, double> range { 1.0e9, -1.0e9 };
            for (const double part : { 0.25, 0.5, 0.75 })
            {
                const double late = 1000.0 * (timeOf (out, rate, 0.9, 12.0 * part, true) - (start + part * over + e.latency (timing)) / rate);
                range = { std::min (range.first, late), std::max (range.second, late) };
            }
            return range;
        };
        const auto report = [&] (const std::string& what, std::pair<double, double> r, double soonest, double latest)
        {
            check (r.first > soonest && r.second < latest, what + ": " + text (r.first) + " to " + text (r.second) + " ms late");
        };
        for (const int block : { 64, 512, 1024 })
        {
            const double length = 1000.0 * block / rate;
            const std::string size = ", blocks of " + std::to_string (block);
            report ("Studio, a drawn swoop" + size, lateness (Timing::studio, block, 2880, Host::plain), -1.0, 1.0);
            report ("Studio, a drawn jump" + size, lateness (Timing::studio, block, 0, Host::plain), -0.5 * length - 2.0, 0.5 * length + 2.0);
            report ("Studio, a jump the block was cut for" + size, lateness (Timing::studio, block, 0, Host::cuts), -2.0, 2.0);
            report ("Studio, a swoop the block was cut for" + size, lateness (Timing::studio, block, 2880, Host::cuts), -1.0, 1.0);
            report ("Studio, a swoop sent as a line" + size, lateness (Timing::studio, block, 2880, Host::sends), -1.0, 1.0);
            report ("Studio, a jump sent to the sample" + size, lateness (Timing::studio, block, 0, Host::sends), -2.0, 2.0);
            report ("Live, a drawn swoop" + size, lateness (Timing::live, block, 2880, Host::plain), 0.0, length + 6.0);
            report ("Live, a swoop sent as a line" + size, lateness (Timing::live, block, 2880, Host::sends), 0.0, 4.0);
            report ("Live, a jump sent to the sample" + size, lateness (Timing::live, block, 0, Host::sends), 0.0, 6.0);
            report ("Live, a jump the block was cut for" + size, lateness (Timing::live, block, 0, Host::cuts), 0.0, 6.0);
        }

        // A part from Logic, drawn with a mouse: notes that aren't quite on the note, and jumps and quick swoops between them.
        // One of the jumps falls on the edge of a block, where nothing gives it away.
        {
            struct Point { int at; double semitones; };
            std::vector<Point> points;
            double height = 0.1;
            const double notes[] = { 6.9, 4.2, 11.8, 9.1, 0.2, 7.1, 2.8, 12.0, 4.9, 0.1 };
            for (int i = 0; i < 10; ++i)
            {
                const int start = i == 3 ? 40 * 1024 : 9000 + 11 * i + i * 10000;
                points.push_back ({ start, height });
                height = notes[i];
                points.push_back ({ i % 2 == 1 ? start : start + 1344, height });    // 28 ms
            }
            const auto line = [&] (int i, bool exactly)
            {
                size_t k = 0;
                while (k < points.size() && points[k].at <= i)
                    ++k;
                const auto noteOf = [&] (size_t n) { return exactly ? std::round (points[n].semitones) : points[n].semitones; };
                return k == 0 ? noteOf (0) : (k == points.size() ? noteOf (k - 1) : noteOf (k - 1) + (noteOf (k) - noteOf (k - 1)) * (i - points[k - 1].at) / (double) (points[k].at - points[k - 1].at));
            };
            Audio longer ((size_t) 115000);
            for (size_t i = 0; i < longer.size(); ++i)
                longer[i] = 0.2f * (float) std::sin (2.0 * pi * 440.0 * (double) i / rate);
            for (const auto timing : timings)
                for (const int block : { 64, 512, 1024 })
                    for (const bool exact : { false, true })
                    {
                        const auto out = play (longer, rate, block, [&] (int first, int& count)
                        {
                            for (const auto& p : points)
                                if (p.at > first && p.at < first + count)
                                    count = p.at - first;
                            auto c = with (1, Sound::classic, timing, (float) (line (first, false) / 12.0));
                            c.exact = exact;
                            return c;
                        });
                        Engine e;
                        e.prepare (rate, 1);
                        const double delay = e.latency (timing) / rate;
                        double jump = 0.0, swoop = 0.0, off = 0.0;
                        for (size_t k = 0; k + 1 < points.size(); k += 2)
                        {
                            const auto a = points[k], b = points[k + 1];
                            const double middle = 0.5 * (a.at + b.at) / rate, from = line (a.at - 1, exact), to = line (b.at, exact);
                            const double late = 1000.0 * (timeOf (out, rate, middle + delay - 0.014, 0.5 * (from + to), to > from) - middle - delay);
                            (a.at == b.at ? jump : swoop) = std::max (a.at == b.at ? jump : swoop, std::abs (late));
                            // From 40 ms into the note to 10 ms before its end.
                            const double start = b.at / rate + 0.04 + delay, end = (k + 2 < points.size() ? points[k + 2].at : b.at + 9000) / rate - 0.01 + delay, hz = 440.0 * std::exp2 (to / 12.0);
                            off = std::max (off, 1200.0 * std::abs (std::log2 (peakNear (out, rate, hz, start, end) / hz)));
                        }
                        const bool studio = timing == Timing::studio;
                        check (jump < (studio ? 1.0 : 6.0) && swoop < (studio ? 1.0 : 1000.0 * block / rate + 6.0) && off <= 2.0,
                               std::string (nameOf (timing)) + ", a part drawn with a mouse" + (exact ? ", with exact notes" : "") + ", blocks of " + std::to_string (block) + ": jumps within " + text (jump) + " ms, swoops within "
                                   + text (swoop) + " ms, notes within " + text (off, 0) + " cents");
                    }
        }

        // With exact notes, a slow bend is still a bend, and so is what a foot does.
        for (const auto timing : timings)
        {
            Audio longer ((size_t) (rate * 3.2));
            for (size_t i = 0; i < longer.size(); ++i)
                longer[i] = 0.2f * (float) std::sin (2.0 * pi * 440.0 * (double) i / rate);
            const auto slow = [] (double t) { return std::clamp ((t - 0.5) / 2.0, 0.0, 1.0) * 2.0; };                 // two semitones in 2 s
            const auto foot = [&] (double t) { return std::floor (slow (t) * 127.0 / 12.0) * 12.0 / 127.0; };         // the same from a controller, in steps
            for (const bool steps : { false, true })
            {
                const auto out = run (longer, rate, [&] (double t) { auto c = with (1, Sound::classic, timing, (float) ((steps ? foot (t) : slow (t)) / 12.0)); c.exact = true; return c; }, 512);
                Engine e;
                e.prepare (rate, 1);
                double worst = 0.0;
                for (const double t : { 0.8, 1.0, 1.25, 1.4, 1.6, 2.0, 2.3 })
                {
                    const double hz = 440.0 * std::exp2 (slow (t) / 12.0), at = t + e.latency (timing) / rate;
                    worst = std::max (worst, 1200.0 * std::abs (std::log2 (peakNear (out, rate, hz, at - 0.05, at + 0.05) / hz)));
                }
                check (worst < 12.0, std::string (nameOf (timing)) + ", with exact notes, a slow bend" + (steps ? " from a foot" : "") + ": within " + text (worst, 0) + " cents of where it is");
            }
        }

        // What the host lets on. It takes a few turns to be sure, and a cycle that starts over isn't one.
        {
            const auto toldBy = [&] (Host host, bool turns)
            {
                Engine e;
                e.prepare (rate, 1);
                Audio some (1024);
                float* part[1] = { some.data() };
                for (int i = 0; i < 40; ++i)
                {
                    const float before = turns && (i / 4) % 2 ? 0.6f : 0.0f, after = turns && ((i + 1) / 4) % 2 ? 0.6f : 0.0f;
                    auto c = with (1, Sound::classic, Timing::studio, before);
                    if (host == Host::cuts && after != before)
                    {
                        e.process (part, 300, c);
                        c.pedal = after;
                        e.process (part, 724, c);
                    }
                    else if (! turns && i == 20)
                    {
                        e.process (part, 300, c);
                        c.pedal = 0.3f;
                        e.process (part, 1024, c);
                    }
                    else
                        e.process (part, 1024, c);
                }
                return e.told();
            };
            check (toldBy (Host::plain, true) == Told::onceABlock && toldBy (Host::cuts, true) == Told::exactly && toldBy (Host::plain, false) == Told::unknown, "it can tell how well the host passes the line on");
        }

        // Up and straight back down, with the turn somewhere inside a block. Where, is down to luck, so try a few.
        for (const int block : { 512, 1024 })
        {
            double worst = 0.0;
            for (int start = 48000; start < 48000 + block; start += block / 8 + 1)
            {
                constexpr int over = 1920;
                constexpr double top = 0.8;
                const auto out = play (tone, rate, block, [&] (int first, int&) { return with (1, Sound::classic, Timing::studio, (float) (top * std::clamp (1.0 - std::abs (first - start - over) / (double) over, 0.0, 1.0))); });
                Engine e;
                e.prepare (rate, 1);
                const double turn = (start + over + e.latency (Timing::studio)) / rate, flank = 0.25 * over / rate;
                worst = std::max (worst, std::abs (timeOf (out, rate, 0.9, 12.0 * top * 0.75, true) - (turn - flank)));
                worst = std::max (worst, std::abs (timeOf (out, rate, turn, 12.0 * top * 0.75, false) - (turn + flank)));
            }
            check (worst < 0.003, "Studio, up and down in 80 ms, blocks of " + std::to_string (block) + ": within " + text (1000.0 * worst) + " ms");
        }

        // The switch, too.
        for (const bool cut : { false, true })
        {
            constexpr int start = 48147, block = 1024;
            const auto out = play (tone, rate, block, [&] (int first, int& count)
            {
                if (cut && first < start && first + count > start)
                    count = start - first;
                return with (1, Sound::classic, Timing::studio, 1.0f, first < start);
            });
            Engine e;
            e.prepare (rate, 1);
            const double late = 1000.0 * (timeOf (out, rate, 0.9, 6.0, false) - (start + e.latency (Timing::studio)) / rate);
            const double most = cut ? 4.0 : 500.0 * block / rate + 4.0;
            check (std::abs (late) < most, std::string ("Studio, switching off") + (cut ? " where the block was cut" : "") + ": " + text (late) + " ms late");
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
        // A low chord that beats, with the pedal leaving rest and coming back again and again, in 20 ms. Live changes
        // over between your own note, the recording and the frames all the time.
        Audio beating ((size_t) (rate * 6.0));
        for (const double hz : { 61.74, 92.5, 123.47 })
            for (int k = 1; k <= 8; ++k)
                for (size_t i = 0; i < beating.size(); ++i)
                    beating[i] += (float) (0.2 / 3.0 / k * std::sin (2.0 * pi * hz * k * (double) i / rate + k * k + hz));
        for (const auto sound : { Sound::classic, Sound::chords })
            for (const int s : { 1, 2, 4 })
            {
                const auto out = run (beating, rate, [s, sound] (double t) { const double x = std::fmod (t, 0.473); return with (s, sound, Timing::live, (float) std::clamp (x < 0.24 ? x / 0.02 : (0.26 - x) / 0.02, 0.0, 1.0)); }, 32);
                double worst = 0.0;
                for (size_t i = (size_t) (0.3 * rate); i < out.size(); ++i)
                    worst = std::max (worst, std::abs (out[i] - 3.0 * out[i - 1] + 3.0 * out[i - 2] - (double) out[i - 3]));
                check (worst < 0.003, std::string (nameOf (sound)) + " Live, " + settings[(size_t) s].name + ": leaving rest and coming back doesn't click, " + std::to_string (worst).substr (0, 6));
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
    // Nor can a host that has lost its way: moves out of range, out of order and out of the block.
    for (const auto timing : timings)
    {
        Audio tone ((size_t) (rate * 1.5));
        for (size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.2f * (float) std::sin (2.0 * pi * 440.0 * (double) i / rate);
        Dice dice (7);
        std::array<PedalMove, 5> moves;
        const auto out = play (tone, rate, 256, [&] (int first, int&)
        {
            auto c = with (0, Sound::classic, timing, 0.5f);
            if (first < (int) (0.7 * rate))
            {
                for (auto& m : moves)
                    m = { (int) (2000.0 * dice.even()) - 700, (int) (900.0 * dice.even()) * (dice.even() < 0.5), (float) (9.0 * dice.even() - 4.0), (float) (9.0 * dice.even() - 4.0) };
                c.moves = moves.data();
                c.moveCount = (int) moves.size();
            }
            return c;
        });
        double loudest = 0.0;
        for (const float x : out)
            loudest = std::max (loudest, std::isfinite (x) ? (double) std::abs (x) : 1.0e9);
        check (loudest < 0.4 && std::abs (1200.0 * std::log2 (peakNear (out, rate, 880.0, 1.1, 1.45) / 880.0)) < 4.0, std::string (nameOf (timing)) + ": nonsense from the host does no harm");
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

    return finish();
}
