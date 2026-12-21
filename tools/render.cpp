// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// pitchy-render in.wav out.wav [setting] [classic|chords|1989] [live|studio] [pedal] [block]
//
// The pedal is one position from 0 to 1, or a line of time:position points, such as 0:0,1.5:1,2:0.
// As in most hosts, the engine hears where it is once per block.
#include "../source/engine/Engine.h"
#include <hiccup/WavFile.h>

#include <chrono>
#include <cstdlib>
#include <string>

int main (int argc, char** argv)
{
    hiccup::wav::Audio audio;
    if (argc < 3 || ! hiccup::wav::readWav (argv[1], audio))
    {
        std::fprintf (stderr, "usage: pitchy-render in.wav out.wav [setting 0-20] [classic|chords|1989] [live|studio] [pedal] [block]\n");
        for (int i = 0; i < pitchy::settingCount; ++i)
            std::fprintf (stderr, "  %2d  %s\n", i, pitchy::settings[(size_t) i].name);
        return 1;
    }
    const auto word = [&] (int i, const char* d) { return std::string (argc > i ? argv[i] : d); };
    pitchy::Controls c;
    c.setting = std::min (pitchy::settingCount - 1, std::max (0, std::atoi (word (3, "1").c_str())));
    const auto sound = word (4, "classic");
    c.sound = sound == "chords" ? pitchy::Sound::chords : (sound == "1989" ? pitchy::Sound::vintage : pitchy::Sound::classic);
    c.timing = word (5, "studio") == "live" ? pitchy::Timing::live : pitchy::Timing::studio;
    const auto line = word (6, "1");
    const int block = std::max (1, std::atoi (word (7, "512").c_str()));

    std::vector<std::pair<double, double>> points;
    for (size_t at = 0; at < line.size();)
    {
        const size_t comma = std::min (line.find (',', at), line.size()), colon = line.find (':', at);
        if (colon != std::string::npos && colon < comma)
            points.push_back ({ std::atof (line.substr (at, colon - at).c_str()), std::atof (line.substr (colon + 1, comma - colon - 1).c_str()) });
        else
            points.push_back ({ 0.0, std::atof (line.substr (at, comma - at).c_str()) });
        at = comma + 1;
    }
    const auto pedalAt = [&] (double t)
    {
        if (t <= points.front().first)
            return points.front().second;
        for (size_t i = 1; i < points.size(); ++i)
            if (t < points[i].first)
                return points[i - 1].second + (points[i].second - points[i - 1].second) * (t - points[i - 1].first) / (points[i].first - points[i - 1].first);
        return points.back().second;
    };

    pitchy::Engine engine;
    const int channels = std::min (2, audio.channels);
    engine.prepare (audio.rate, channels);
    const size_t length = audio.samples[0].size(), delay = (size_t) engine.latency (c.timing);
    for (auto& s : audio.samples)
        s.resize (length + delay, 0.0f);
    audio.samples.resize ((size_t) channels);
    audio.channels = channels;
    const auto began = std::chrono::steady_clock::now();
    double worst = 0.0;
    for (size_t i = 0; i < length + delay; i += (size_t) block)
    {
        float* part[2] = { audio.samples[0].data() + i, channels > 1 ? audio.samples[1].data() + i : nullptr };
        c.pedal = (float) pedalAt ((double) i / audio.rate);
        const auto b = std::chrono::steady_clock::now();
        engine.process (part, (int) std::min ((size_t) block, length + delay - i), c);
        worst = std::max (worst, std::chrono::duration<double> (std::chrono::steady_clock::now() - b).count());
    }
    const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
    for (auto& s : audio.samples)
        s.erase (s.begin(), s.begin() + (long) delay);
    hiccup::wav::writeWav (argv[2], audio);
    std::printf ("cpu %.2f%%, worst block %.2f ms, delay %.1f ms\n", 100.0 * took * audio.rate / (double) (length + delay), worst * 1000.0, 1000.0 * (double) delay / audio.rate);
    return 0;
}
