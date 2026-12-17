// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Engine.h"

namespace pitchy
{
void Engine::prepare (double sampleRate, int channelCount)
{
    rate = sampleRate;
    channels = std::clamp (channelCount, 1, 2);
    studioDelay = Spectral::studioDelay (rate);
    const int memory = (int) (rate * 0.75) + studioDelay * 2;
    history.prepare (rate, channels, memory);
    attacks.prepare (rate);
    for (auto* r : { &semitones, &speeds, &wets, &drys, &sounds, &hangs })
        r->prepare (memory);
    for (auto& v : voices)
    {
        v.splicer.prepare (rate, channels);
        v.spectral.prepare (rate, channels);
    }
    reset();
}

void Engine::reset()
{
    history.clear();
    attacks.reset();
    for (auto* r : { &semitones, &wets, &sounds, &hangs })
        r->clear();
    for (int i = 0; i < speeds.length(); ++i)
    {
        speeds.set (i, 1.0f);
        drys.set (i, 1.0f);
    }
    lastPedal = -1.0f;
    lastCount = 0;
    swap = 1.0;
    for (auto& v : voices)
        v.asleep = true;
}

void Engine::writeControls (int64_t from, int count, const Controls& c)
{
    const bool first = lastPedal < 0.0f;
    if (first)
    {
        lastPedal = smooth[0] = smooth[1] = c.pedal;
        last = c;
        const auto m = moveFor (settings[(size_t) c.setting], c.pedal);
        wet = c.on ? m.wet : 0.0f;
        dry = c.on ? m.dry : 1.0f;
    }

    const auto& now = settings[(size_t) c.setting];
    const float switching = 1.0f - (float) std::exp (-1.0 / (0.0015 * rate)), easing = 1.0f - (float) std::exp (-1.0 / (0.004 * rate));
    const auto put = [&] (int64_t t, const Setting& s, float pedal, bool on, Sound sound)
    {
        const auto m = moveFor (s, pedal);
        wet += switching * ((on ? m.wet : 0.0f) - wet);
        dry += switching * ((on ? m.dry : 1.0f) - dry);
        if (! on && wet < 1.0e-4f)
        {
            wet = 0.0f;
            dry = 1.0f;
        }
        semitones.set (t, m.semitones);
        speeds.set (t, ratioOf (m.semitones));
        wets.set (t, wet);
        drys.set (t, dry);
        sounds.set (t, (float) (int) sound);
        hangs.set (t, s.group == Group::detune ? (float) (0.011 * rate) : 0.0f);
    };

    if (c.timing == Timing::studio)
    {
        // The host gives one pedal position per block. Now that the next one is known, draw the
        // straight line between them over the block that has just gone by. Studio hasn't played it yet.
        const auto& before = settings[(size_t) last.setting];
        if (lastCount > 0 && lastCount < studioDelay / 2 && c.pedal != lastPedal)
            for (int i = 0; i < lastCount; ++i)
            {
                const float pedal = lastPedal + (c.pedal - lastPedal) * (float) i / (float) lastCount;
                const int64_t t = from - lastCount + i;
                const auto m = moveFor (before, pedal);
                semitones.set (t, m.semitones);
                speeds.set (t, ratioOf (m.semitones));
                if (last.on && before.group == Group::detune)
                {
                    wets.set (t, m.wet);
                    drys.set (t, m.dry);
                }
            }
        for (int i = 0; i < count; ++i)
            put (from + i, now, c.pedal, c.on, c.sound);
        smooth[0] = smooth[1] = c.pedal;
    }
    else
    {
        for (int i = 0; i < count; ++i)
        {
            const float target = lastPedal + (c.pedal - lastPedal) * (float) (i + 1) / (float) count;
            smooth[0] += easing * (target - smooth[0]);
            smooth[1] += easing * (smooth[0] - smooth[1]);
            if (std::abs (smooth[1] - c.pedal) < 1.0e-5f)
                smooth[1] = c.pedal;
            put (from + i, now, smooth[1], c.on, c.sound);
        }
    }
    lastPedal = c.pedal;
    lastCount = count;
    last = c;
}

void Engine::wake (Voice& v, int64_t now, Sound sound, Timing timing, double hang)
{
    v.sound = sound;
    v.timing = timing;
    v.asleep = false;
    const bool studio = timing == Timing::studio;
    if (sound == Sound::chords)
        v.spectral.begin (history, now, studio, studioDelay, hang);
    else
        v.splicer.begin (history, now, { studio, sound == Sound::vintage, (double) studioDelay, hang });
}

void Engine::play (Voice& v, int64_t now, float* out) noexcept
{
    const bool studio = v.timing == Timing::studio;
    const int64_t at = now - (studio ? studioDelay : 0);
    const float wetGain = wets[at], dryGain = drys[at];
    for (int c = 0; c < channels; ++c)
        out[c] = dryGain * history.channel[c][at];

    if (wetGain <= 0.0f)
    {
        v.asleep = true;
        return;
    }
    if (v.asleep)
        wake (v, now, v.sound, v.timing, hangs[at]);
    float a = 0.0f, b = 0.0f;
    float* const bent[2] = { &a, &b };
    if (v.sound == Sound::chords)
    {
        v.spectral.hangBack (hangs[at]);
        v.spectral.process (history, attacks, now, speeds.from (at), 1, studio ? studioDelay / 2 : 1, bent);
    }
    else
    {
        v.splicer.hangBack (hangs[at]);
        v.splicer.process (history, attacks, now, speeds.from (at), 1, bent);
    }
    out[0] += wetGain * a;
    if (channels == 2)
        out[1] += wetGain * b;
}

void Engine::process (float* const* audio, int count, const Controls& controls)
{
    if (count <= 0)
        return;
    writeControls (history.written, count, controls);
    const double swapStep = 1.0 / (0.020 * rate);
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = history.written;
        const auto safe = [] (float x) { return std::isfinite (x) ? std::clamp (x, -64.0f, 64.0f) : 0.0f; };
        const float left = safe (audio[0][i]), right = channels == 2 ? safe (audio[1][i]) : left;
        history.push (left, right);
        attacks.push (history.mid[now], now);

        const Timing timing = controls.timing;
        const int64_t at = now - latency (timing);
        const Sound sound = (Sound) (int) sounds[at];
        if (now == 0)
        {
            voices[current].sound = sound;
            voices[current].timing = timing;
        }
        if (swap >= 1.0 && (voices[current].sound != sound || voices[current].timing != timing))
        {
            current ^= 1;
            swap = 0.0;
            wake (voices[current], now, sound, timing, hangs[at]);
        }

        float out[2] = {};
        play (voices[current], now, out);
        if (swap < 1.0)
        {
            float old[2] = {};
            play (voices[current ^ 1], now, old);
            const float t = (float) swap, in = t * t * (3.0f - 2.0f * t);
            for (int c = 0; c < channels; ++c)
                out[c] = in * out[c] + (1.0f - in) * old[c];
            swap += swapStep;
            if (swap >= 1.0)
                voices[current ^ 1].asleep = true;
        }
        for (int c = 0; c < channels; ++c)
            audio[c][i] = out[c];
    }
    const int64_t at = history.written - 1 - latency (controls.timing);
    shownBend = semitones[at];
    shownWet = wets[at];
}
} // namespace pitchy
