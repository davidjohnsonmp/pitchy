// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// One line for each finding of the audit of December 2026 that a program can show: FAIL while the
// fault is there, PASS once it has gone. It returns the number of failures. ctest leaves it alone.
//   cmake --build build --target audit_tests && build/audit_tests
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>
#define private public     // to read where the engine puts the pedal
#include "Engine.h"
#undef private
#define main engineTests   // for its strings of known partials, its Take and its ways of playing them
#include "engine_tests.cpp"
#undef main

#include <ctime>

namespace
{
int found = 0;
void report (const char* id, bool ok, const std::string& what)
{
    found += ok ? 0 : 1;
    std::printf ("%s  %s  %s\n", id, ok ? "PASS" : "FAIL", what.c_str());
    std::fflush (stdout);
}

constexpr double sr = 48000.0;
const auto unbent = [] (double) { return 0.0; };

Take ring (const std::vector<double>& strings, const Take::Line& bend, double length = 1.2)
{
    Take t;
    t.played.resize ((size_t) (sr * (0.2 + length + 0.05)));
    for (const double hz : strings)
        t.add (hz, 0.2, length, bend, unbent, 0.08);
    t.played.resize (t.played.size() + (size_t) (0.2 * sr));
    return t;
}
const std::vector<double> eMajor { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 }, eMinor7 { 82.41, 123.47, 146.83, 196.0, 246.94 }, highE { 659.26 };

// The bent note against yours: when a swell of the strings, 4 times a second, comes through. In ms.
double trail (const std::vector<double>& strings, int setting, float pedal)
{
    const double ratio = ratioOf (moveFor (settings[(size_t) setting], pedal).semitones);
    Audio in ((size_t) (sr * 1.7));
    for (const double hz : strings)
        for (int k = 1; k <= 6; ++k)
            for (size_t i = (size_t) (0.1 * sr); i < in.size(); ++i)
                in[i] += (float) (0.05 / k * (1.0 + 0.2 * std::sin (8.0 * pi * (double) i / sr)) * std::sin (2.0 * pi * hz * k * (double) i / sr + k * k));
    const auto out = run (in, sr, [&] (double) { return with (setting, Sound::classic, Timing::live, pedal); }, 64);
    const auto swell = [] (const Audio& a, double hz)
    {
        double s = 0.0, c = 0.0;
        for (double t = 0.55; t < 1.549; t += 0.004)
        {
            const double g = amount (a, sr, hz, t - 0.03, t + 0.03);
            s += g * std::sin (8.0 * pi * t);
            c += g * std::cos (8.0 * pi * t);
        }
        return std::atan2 (c, s) / (8.0 * pi);
    };
    return 1000.0 * (swell (in, strings[0]) - swell (out, strings[0] * ratio));
}

double processorTime()
{
    timespec t;
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec + 1.0e-9 * (double) t.tv_nsec;
}

// The heaviest block against the mean one. The least of many identical runs, so that other work on the machine doesn't count.
// `change` may turn a knob: it is told the time and the controls.
double heaviest (Timing timing, int block, int runs, const std::function<void (double, Controls&)>& change = {})
{
    Audio in ((size_t) (sr * 1.45));
    // A chord, a high note and a low chord, so that the window has to go from long to short and back.
    for (const double hz : eMajor)
        pluck (in, sr, hz, 0.1, 0.08, 0.44);
    pluck (in, sr, 880.0, 0.55, 0.15, 0.44);
    for (const double hz : { 55.0, 82.41, 110.0 })
        pluck (in, sr, hz, 1.0, 0.12, 0.44);
    const size_t blocks = in.size() / (size_t) block, skip = (size_t) (0.05 * sr) / (size_t) block;
    std::vector<double> least (blocks, 1.0e9);
    Audio left ((size_t) block), right ((size_t) block);
    for (int k = 0; k < runs; ++k)
    {
        Engine e;
        e.prepare (sr, 2);
        auto c = with (1, Sound::classic, timing, 1.0f);
        for (size_t b = 0; b < blocks; ++b)
        {
            if (change)
                change ((double) (b * (size_t) block) / sr, c);
            std::copy_n (in.begin() + (long) (b * (size_t) block), block, left.begin());
            std::copy_n (in.begin() + (long) (b * (size_t) block), block, right.begin());
            float* part[2] = { left.data(), right.data() };
            const double before = processorTime();
            e.process (part, block, c);
            least[b] = std::min (least[b], processorTime() - before);
        }
    }
    double sum = 0.0, most = 0.0;
    for (size_t b = skip; b < blocks; ++b)
    {
        sum += least[b];
        most = std::max (most, least[b]);
    }
    return most * (double) (blocks - skip) / sum;
}

// Attacks the detector reports on `played`, in samples.
std::vector<int64_t> attacksIn (const Audio& played)
{
    Attacks a;
    a.prepare (sr);
    std::vector<int64_t> all;
    for (size_t i = 0; i < played.size(); ++i)
    {
        a.push (played[i], (int64_t) i);
        if (const auto n = a.last ((int64_t) i); n != Attacks::none && (all.empty() || n != all.back()))
            all.push_back (n);
    }
    return all;
}
} // namespace

int main()
{
    // PI-01: README, "Your own note has no added delay." At toe up, on a bend, your own note is all there is.
    {
        const double chord = trail (eMajor, 1, 0.0f), line = trail (highE, 1, 0.0f);
        report ("PI-01", chord < 1.0 && line < 1.0, "Live, a bend at toe up: your own note comes " + text (chord) + " ms late on a chord, " + text (line) + " ms late on a high E");
    }
    // PI-02: README, "the bent one follows a few milliseconds behind".
    {
        const double chord = trail (eMajor, 2, 1.0f), line = trail (highE, 2, 1.0f);
        report ("PI-02", chord < 10.0, "Live, a 5th up: the bent sound trails by " + text (chord) + " ms on a chord, " + text (line) + " ms on a high E");
    }
    // PI-03: chords struck once and held. Nothing after the pick is a pick. Tunings a tenth of a hertz apart give other phases.
    {
        const std::vector<double> chords[] = { { 61.74, 92.50, 123.47 }, { 55.0, 82.41, 110.0 }, { 82.41, 123.47, 146.83, 196.0, 246.94 }, { 82.41, 123.47, 164.81 } };
        const char* names[] = { "B1 power", "A1 power", "E minor 7", "E2 power" };
        std::string each;
        int wrong = 0;
        for (int c = 0; c < 4; ++c)
        {
            int here = 0;
            for (int k = 0; k < 8; ++k)
            {
                auto strings = chords[c];
                for (auto& hz : strings)
                    hz += 0.1 * k;
                for (const auto n : attacksIn (ring (strings, unbent, 2.3).played))
                    here += n > (int64_t) (0.25 * sr) && n < (int64_t) (2.45 * sr) ? 1 : 0;
            }
            wrong += here;
            each += std::string (c > 0 ? ", " : "") + names[c] + " " + std::to_string (here);
        }
        report ("PI-03", wrong <= 1, std::to_string (wrong) + " picks found that were not played, in 32 chords held 2.3 s (" + each + ")");
    }
    // PI-04: README, "Picks are kept in one piece." Only those that are found. A line of even picks, eight to the second.
    {
        const double step[] = { 0, 3, 5, 7, 10, 12, 15, 12, 10, 7, 5, 3 };
        int played = 0, heard = 0;
        for (int k = 0; k < 6; ++k)
        {
            Take t;
            t.played.resize ((size_t) (sr * 2.0));
            int i = 0;
            for (double at = 0.1; at < 1.8; at += 0.125)
                t.add ((164.8 + 0.1 * k) * std::exp2 (step[i++ % 12] / 12.0), at, 0.1225, unbent);
            const auto got = attacksIn (t.played);
            for (const double p : t.picks)
            {
                ++played;
                heard += std::any_of (got.begin(), got.end(), [p] (int64_t n) { return (double) n / sr > p - 0.004 && (double) n / sr < p + 0.045; }) ? 1 : 0;
            }
        }
        report ("PI-04", heard >= played * 8 / 10, std::to_string (heard) + " of " + std::to_string (played) + " even picks in a line, 125 ms apart, are found and so kept whole");
    }
    // PI-05: work bunched into single blocks. PI-06: and when a switch is thrown.
    {
        const double live = heaviest (Timing::live, 64, 8), studio = heaviest (Timing::studio, 64, 8);
        report ("PI-05", live < 4.0 && studio < 4.0, "blocks of 64: the heaviest costs " + text (live) + " times the mean in Live, " + text (studio) + " in Studio");
        const double off = heaviest (Timing::live, 64, 8, [] (double t, Controls& c) { c.on = t < 0.3 || t > 0.35; });
        const double swap = heaviest (Timing::live, 64, 8, [] (double t, Controls& c) { c.sound = t < 0.3 || t > 0.35 ? Sound::classic : Sound::vintage; });
        report ("PI-06", off < 4.0 && swap < 4.0, "blocks of 64: the heaviest costs " + text (off) + " times the mean when bypass goes off, " + text (swap) + " when Sound goes to 1989 and back");
    }
    // PI-07: README, "Without it, Studio still puts every straight line back exactly", at Logic's usual 1024 samples.
    {
        std::string each;
        double worst = 0.0;
        for (const double apart : { 0.060, 0.040, 0.030 })
        {
            Dice dice (3);
            std::vector<double> corners;
            for (int i = 0; i < 400; ++i)
                corners.push_back (dice.even());
            const auto drawn = [&] (double t)
            {
                const double x = std::max (0.0, t / apart);
                const auto i = std::min (corners.size() - 2, (size_t) x);
                return corners[i] + (corners[i + 1] - corners[i]) * (x - (double) i);
            };
            Engine e;
            e.prepare (sr, 1);
            double off = 0.0;
            Audio nothing (1024);
            for (int first = 0; first < (int) (6.0 * sr); first += 1024)
            {
                float* part[2] = { nothing.data(), nullptr };
                e.process (part, 1024, with (1, Sound::classic, Timing::studio, (float) drawn (first / sr)));
                for (int64_t t = first - e.studioDelay; t < first - e.studioDelay + 1024; ++t)
                    if (t > (int64_t) (0.5 * sr))
                        off = std::max (off, 12.0 * std::abs (e.positions[t] - drawn ((double) t / sr)));
            }
            worst = std::max (worst, off);
            each += (each.empty() ? "" : ", ") + text (off, 2) + " with corners " + text (1000.0 * apart, 0) + " ms apart";
        }
        report ("PI-07", worst < 0.1, "Studio, one position for each 1024 samples, 1 octave up: semitones off the drawn line at worst: " + each);
    }
    // PI-08: strings stopped dead have to stop. The project asks 38 dB of Studio 15 to 60 ms on; here the same is asked of Live.
    {
        Take take;
        take.played.resize ((size_t) (sr * 1.2));
        for (const double hz : { 82.4, 123.5, 164.8 })
            take.add (hz, 0.1, 0.5, unbent);
        const auto out = run (take.played, sr, [] (double) { return with (1, Sound::classic, Timing::live, 1.0f); });
        const double left = decibels (rms (out, sr, 0.615, 0.66) / rms (out, sr, 0.4, 0.55));
        report ("PI-08", left < -38.0, "Live, a damped chord is " + text (-left) + " dB down 15 to 60 ms later");
    }
    // PI-09: the project's own measure for Live, on the right answer with 5 ms cut out of every 56.
    {
        const auto take = ring (eMajor, [] (double) { return 7.0; });
        Audio right (take.played.size());
        for (const auto& p : take.partials)
            for (size_t i = 0; i < p.phase.size(); ++i)
                right[p.from + i] += p.size[i] * (float) std::sin (p.phase[i]);
        for (size_t i = 0; i < right.size(); ++i)
            if (i % (size_t) (0.056 * sr) < (size_t) (0.005 * sr))
                right[i] = 0.0f;
        const double live = take.artefacts (right, 0.0, 0.040), studio = take.artefacts (right, 0.0, 0.0);
        report ("PI-09", live > -40.0, "a chord with 5 ms missing out of every 56: the measure for Live finds artefacts " + text (-live) + " dB down, the one for Studio " + text (-studio));
    }
    // PI-10: 1989 in tune up the neck, by the 12 cents the project allows it on an A3.
    {
        Audio note ((size_t) (sr * 1.6));
        pluck (note, sr, 659.26, 0.2);
        double worst = 0.0;
        std::string where;
        for (int s = 0; s < 9; ++s)
        {
            const double wanted = 659.26 * ratioOf (settings[(size_t) s].toeDown);
            const auto out = run (note, sr, [s] (double) { return with (s, Sound::vintage, Timing::studio, 1.0f); });
            const double cents = 1200.0 * std::log2 (peakNear (out, sr, wanted, 0.6, 1.5) / wanted);
            if (std::abs (cents) > std::abs (worst))
            {
                worst = cents;
                where = settings[(size_t) s].name;
            }
        }
        report ("PI-10", std::abs (worst) <= 12.0, "1989, a high E: " + text (worst, 0) + " cents off at worst (" + where + ")");
    }
    std::printf ("\n%d of 10 faults are there\n", found);
    return found;
}
