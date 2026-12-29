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
    switching = 1.0f - (float) std::exp (-1.0 / (0.0015 * rate));
    giving = (float) (1.0 / (0.005 * rate));
    const int memory = (int) (rate * 0.75) + studioDelay * 2;
    history.prepare (rate, channels, memory);
    attacks.prepare (rate);
    line.prepare (rate);
    exactNotes.prepare (rate);
    for (auto* r : { &choices, &switches, &sounds, &positions, &leans, &speeds, &wets, &drys })
        r->prepare (memory);
    for (auto& v : voices)
    {
        v.vintage.prepare (rate, channels);
        v.spectral.prepare (rate, channels);
    }
    reset();
}

void Engine::reset()
{
    history.clear();
    attacks.reset();
    line.reset();
    started = drawing = false;
    lastBlock = longestBlock = resting = 0;
    leant = 0;
    exactNotes.reset (0);
    swap = 1.0;
    for (auto& v : voices)
    {
        v.asleep = true;
        v.spectral.clear();
    }
}

// The pedal is here at this moment, whatever setting was chosen then.
void Engine::put (int64_t t, float pedal) noexcept
{
    pedal = pedal > 0.0f ? std::min (pedal, 1.0f) : 0.0f;   // whatever a host may send, even no number at all
    const auto m = moveFor (settings[(size_t) choices[t]], pedal);
    const bool on = switches[t] > 0.5f;
    positions.set (t, pedal);
    wets.set (t, on ? m.wet : 0.0f);
    drys.set (t, on ? m.dry : 1.0f);
    lean (t, leans[t]);
}

// Moves the bend at this moment over by a part of a semitone.
void Engine::lean (int64_t t, float by) noexcept
{
    const float semitones = semitonesAt (t) + by, whole = std::round (semitones);
    leans.set (t, by);
    speeds.set (t, ratioOf (by != 0.0f && std::abs (semitones - whole) < 1.0e-3f ? whole : semitones));     // 0 has to be 0, or it isn't rest
}

// Exact notes from where they have been seen to up to `end`. The line is settled up to `known`.
void Engine::leanUpTo (int64_t end, int64_t known, bool exact) noexcept
{
    if (! exact)
        exactNotes.reset (end);
    else
        for (; leant < end; ++leant)
        {
            const float by = exactNotes.at (leant, known, [this] (int64_t t) { return semitonesAt (t); });
            if (settings[(size_t) choices[leant]].group != Group::detune)
                lean (leant, by);
        }
    leant = std::max (leant, end);
}

void Engine::writeControls (int64_t from, int count, const Controls& c)
{
    Switch now { 0, c.setting, c.sound, c.on };
    const auto choose = [&] (int64_t t)
    {
        choices.set (t, (float) now.setting);
        switches.set (t, now.on ? 1.0f : 0.0f);
        sounds.set (t, (float) (int) now.sound);
    };
    // A switch that has moved since the last block did so somewhere in it. If the host cut that block
    // short, it was at the end. If not, Studio can still go back and take the middle.
    const bool wasWhole = lastBlock >= longestBlock && line.told() != Told::exactly;
    if (started && c.timing == Timing::studio && wasWhole
        && ((int) choices[from - 1] != c.setting || (switches[from - 1] > 0.5f) != c.on || (int) sounds[from - 1] != (int) c.sound))
        for (int64_t t = from - std::min (lastBlock, studioDelay) / 2; t < from; ++t)
        {
            choose (t);
            put (t, positions[t]);
        }
    if (! started)
    {
        // As if it had always been like this.
        pedalNow = smooth[0] = smooth[1] = c.pedal;
        for (int64_t t = from - studioDelay; t < from; ++t)
        {
            choose (t);
            leans.set (t, 0.0f);
            put (t, c.pedal);
        }
        leant = from - studioDelay / 2;
        exactNotes.reset (leant);
    }
    for (int i = 0, next = 0; i < count; ++i)
    {
        for (; next < c.switchCount && c.switches[next].at <= i; ++next)
            now = c.switches[next];
        choose (from + i);
        leans.set (from + i, 0.0f);
    }
    const int blockBefore = lastBlock;
    lastBlock = count;
    longestBlock = std::max (longestBlock, count);
    started = true;

    // Studio has time to wait for what comes next, and puts a drawn line back together.
    const bool drawn = c.timing == Timing::studio && ! c.byHand;
    if (drawn != drawing || c.byHand)
        line.reset();
    drawing = drawn;
    if (c.moveCount > 0)
        line.sent();
    if (drawn)
    {
        const auto draw = [this] (int64_t t, float pedal) { put (t, pedal); };
        if (c.moveCount == 0)
            line.add (from, c.pedal, false, draw);
        else if (const auto& first = c.moves[0]; first.at > 0)
            line.add (from, first.from, line.empty() || std::abs (first.from - line.latest()) < 1.0e-4f, draw);  // it may have rested until now
        for (int i = 0; i < c.moveCount; ++i)
        {
            const auto& m = c.moves[i];
            if (m.at >= count && m.over > 0)
                break;      // that one is for another block
            if (m.over <= 0)
            {
                line.add (from + std::clamp (m.at, 0, count - 1), m.to, false, draw);
                continue;
            }
            const auto along = [&m] (int s) { return m.from + (m.to - m.from) * (float) (s - m.at) / (float) m.over; };
            const int first = std::clamp (m.at, 0, count), last = std::clamp (m.at + m.over, 0, count);
            line.add (from + first, along (first), false, draw);
            line.add (from + last, along (last), true, draw);
        }
        pedalNow = smooth[0] = smooth[1] = line.latest();
        resting = 0;
        // Until more is known, it stays where it was last seen.
        for (int64_t t = std::max (from, line.newestAt()); t < from + count; ++t)
            put (t, pedalNow);
        // The voice looks half of Studio's delay ahead. By then, the line has long been settled.
        const int64_t due = from + count - studioDelay / 2;
        leanUpTo (due, std::max (due, line.settledTo()), c.exact);
        return;
    }

    // Go where the pedal is now. A drawn line is smooth already. A hand on the mouse isn't.
    const float easing = 1.0f - (float) std::exp (-1.0 / ((c.byHand ? 0.004 : 0.0004) * rate)), before = pedalNow, change = std::abs (c.pedal - before);
    if (c.moveCount == 0 && ! c.byHand)
        line.add (from, c.pedal, false, [] (int64_t, float) {});    // only to see what the host lets on
    // If it stood still for the whole block before and is elsewhere as soon as this one starts, it may have jumped: if the host
    // cuts blocks to say so, or if even the quickest swoop doesn't go that far in a block. Anything else glides there over the
    // block, which keeps it smooth and makes it late.
    const bool jumps = c.moveCount == 0 && ! c.byHand && resting >= blockBefore && change > (wasWhole ? std::max (0.02f, (float) blockBefore / (0.025f * (float) rate)) : 0.02f);
    const int still = (int) (0.005 * rate);
    for (int i = 0, next = 0; i < count; ++i)
    {
        const float was = pedalNow;
        if (c.moveCount == 0)
            pedalNow = jumps ? c.pedal : before + (c.pedal - before) * (float) (i + 1) / (float) count;
        for (; next < c.moveCount && i >= c.moves[next].at + c.moves[next].over; ++next)
            pedalNow = c.moves[next].to;
        if (next < c.moveCount && i >= c.moves[next].at)
        {
            const auto& m = c.moves[next];
            pedalNow = m.from + (m.to - m.from) * (float) (i - m.at) / (float) m.over;
        }
        if ((jumps && i == 0) || (c.moveCount > 0 && resting > still && std::abs (pedalNow - was) > 0.02f))
            smooth[0] = smooth[1] = pedalNow;
        resting = std::abs (pedalNow - was) > 1.0e-6f ? 0 : std::min (resting + 1, 1 << 24);
        smooth[0] += easing * (pedalNow - smooth[0]);
        smooth[1] += easing * (smooth[0] - smooth[1]);
        if (std::abs (smooth[1] - pedalNow) < 1.0e-5f)
            smooth[1] = pedalNow;
        put (from + i, smooth[1]);
    }
    leanUpTo (from + count, from + count, c.exact && ! c.byHand);
}

void Engine::wake (Voice& v, int64_t now, Sound sound, Timing timing, double hang)
{
    v.sound = sound;
    v.timing = timing;
    v.asleep = false;
    const bool studio = timing == Timing::studio;
    if (sound == Sound::vintage)
        v.vintage.begin (history, now, { studio, (double) studioDelay, hang });
    else
        v.spectral.begin (history, attacks, now, studio, studioDelay, hang, sound == Sound::chords ? Lens::count - 2 : 0);
}

// Toe up on a bend is your own note, and Live has no need to work on that, or to wait for it. 1989 colours
// even that note, as it does in Studio.
bool Engine::atRest (const Voice& v, int64_t at) const noexcept
{
    return v.timing == Timing::live && v.sound != Sound::vintage && speeds[at] == 1.0f && settings[(size_t) choices[at]].group == Group::bend;
}

void Engine::play (Voice& v, int64_t now, float* out) noexcept
{
    const bool studio = v.timing == Timing::studio;
    const int64_t at = now - (studio ? studioDelay : 0);
    const float wet = wets[at], dry = drys[at];
    v.wet += switching * (wet - v.wet);
    v.dry += switching * (dry - v.dry);
    if (std::abs (v.wet - wet) < 1.0e-4f && std::abs (v.dry - dry) < 1.0e-4f)
    {
        v.wet = wet;
        v.dry = dry;
    }
    for (int c = 0; c < channels; ++c)
        out[c] = v.dry * history.channel[c][at];

    if (v.wet <= 0.0f)
    {
        v.asleep = true;
        return;
    }
    // A detuned copy at the same moment as your own note would only colour it. A little later, it widens.
    const double hang = settings[(size_t) choices[at]].group == Group::detune ? 0.011 * rate : 0.0;
    if (v.asleep)
        wake (v, now, v.sound, v.timing, hang);
    float a = 0.0f, b = 0.0f;
    float* const bent[2] = { &a, &b };
    if (v.sound == Sound::vintage)
    {
        v.vintage.hangBack (hang);
        v.vintage.process (history, now, speeds.from (at), 1, bent);
    }
    else
    {
        v.spectral.hangBack (hang);
        v.spectral.process (history, attacks, now, speeds.from (at), 1, studio ? studioDelay / 2 : 1, bent);
    }
    out[0] += v.wet * a;
    if (channels == 2)
        out[1] += v.wet * b;

    // The bent voice goes on underneath your own note, so that it is ready when the pedal moves.
    const bool rests = atRest (v, at);
    if (v.own >= 1.0f && (! rests || ! v.spectral.following()))
        v.spectral.follow (history, attacks, now, ! rests);
    v.own = std::clamp (v.own + (rests ? giving : -giving), 0.0f, 1.0f);
    if (v.own > 0.0f)
        for (int c = 0; c < channels; ++c)
        {
            const float g = v.own * v.own * (3.0f - 2.0f * v.own);
            out[c] = g >= 1.0f ? history.channel[c][at] : out[c] + g * (history.channel[c][at] - out[c]);
        }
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
        const auto become = [&] (Voice& v)
        {
            v.sound = sound;
            v.timing = timing;
            v.asleep = true;
            v.wet = wets[at];
            v.dry = drys[at];
            v.own = atRest (v, at) ? 1.0f : 0.0f;
        };
        if (now == 0)
            become (voices[current]);
        if (swap >= 1.0 && (voices[current].sound != sound || voices[current].timing != timing))
        {
            current ^= 1;
            swap = 0.0;
            become (voices[current]);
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
}
} // namespace pitchy
