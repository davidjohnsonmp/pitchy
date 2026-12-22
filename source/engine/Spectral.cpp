// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Spectral.h"

namespace pitchy
{
namespace
{
constexpr float pi = 3.14159265358979f;

// How many output samples until the playing point has moved this far.
double stepsToCover (double distance, const float* speed, int known) noexcept
{
    double covered = 0.0;
    for (int i = 0; i < known; ++i)
    {
        if (covered + speed[i] >= distance)
            return i + (distance - covered) / speed[i];
        covered += speed[i];
    }
    return known + (distance - covered) / speed[std::max (0, known - 1)];
}

// And how far it moves in that many.
double covered (double steps, const float* speed, int known) noexcept
{
    double sum = 0.0;
    const int whole = (int) std::min (std::max (0.0, steps), (double) known);
    for (int i = 0; i < whole; ++i)
        sum += speed[i];
    return sum + (steps - whole) * speed[std::clamp (whole, 0, std::max (0, known - 1))];
}
} // namespace

int Spectral::studioDelay (double sampleRate) noexcept
{
    const int n = Lens::longest (sampleRate) / 2;
    return n + n / 8 + n / 16;
}

void Spectral::prepare (double sampleRate, int channelCount)
{
    rate = sampleRate;
    channels = channelCount;
    longest = Lens::longest (sampleRate);
    pickNoise = (int) (0.005 * rate);
    for (int i = 0; i < Lens::count; ++i)
        lenses[(size_t) i].prepare (longest, i);
    focus.prepare (rate, longest);
    last = &lens();

    for (auto* s : { &now2, &now1, &previous, &next })
        s->prepare (longest);
    power.assign ((size_t) longest / 2 + 1, 0.0f);
    peaks.reserve ((size_t) longest / 2 + 1);
    workRe.assign ((size_t) longest, 0.0f);
    workIm.assign ((size_t) longest, 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        sum[c].prepare (longest * 4);
        done[c].prepare (longest * 4);
    }
    weight.prepare (longest * 4);
}

// How much of a pick to copy before the frames take over. Live can't spare as much time for
// a single note as for a strum.
double Spectral::holdFor (float speed) const noexcept
{
    return std::min (studio ? 0.0215 : (focus.now() >= Lens::count - 2 ? 0.018 : 0.010), 0.040 * (double) speed) * rate;
}
int Spectral::tailLength() const noexcept { return studio ? std::max (24, (int) (copyEnd - noteAt) / 3) : (int) (0.002 * rate); }
// How far back from its centre a frame is kept. The same stretch of time however fast it's played.
int Spectral::reachFor (const Lens& l, float speed) const noexcept
{
    return std::max (24, (int) ((float) (l.size / (studio ? 4 : 16)) * std::min (studio ? 2.0f : 4.0f, speed)));
}
// Right after a pick, Live keeps less, which lets it wait for more of the note before each frame.
int Spectral::backFor (const Lens& l, float speed) const noexcept
{
    const int most = reachFor (l, speed);
    if (studio || note == Attacks::none)
        return most;
    return std::min (most, hopFor (l, speed) * 3 / 2 + (int) std::clamp<int64_t> ((nextCentre - copyEnd) / 8, 0, l.size));
}
int Spectral::hopFor (const Lens& l, float speed) const noexcept
{
    return std::max (6, std::min (reachFor (l, speed) / 4, l.ahead[(size_t) look] * 3 / 8));
}

void Spectral::begin (const History&, int64_t now, bool inStudio, double targetLag, double hangBack, int shortest)
{
    studio = inStudio;
    target = targetLag;
    hang = hangBack;
    look = studio ? Lens::studioLook : 0;
    focus.reset (now, studio, shortest);
    last = &lens();
    for (int c = 0; c < 2; ++c)
    {
        sum[c].clear();
        done[c].clear();
    }
    weight.clear();
    position = 0.0;
    settled = finished = -longest;
    nextCentre = previousCentre = 0;
    fresh = true;
    copying = false;
    note = Attacks::none;
}

void Spectral::settle (int64_t upTo) noexcept
{
    for (; settled < upTo; ++settled)
    {
        const float w = weight[settled], g = w > 1.0e-4f ? 1.0f / std::max (w, 0.02f) : 0.0f;
        for (int c = 0; c < channels; ++c)
        {
            done[c].set (settled, sum[c][settled] * g);
            sum[c].set (settled, 0.0f);
        }
        weight.set (settled, 0.0f);
    }
}

void Spectral::startNote (const History& h, int64_t now, int64_t pick, double at, float speed) noexcept
{
    const int soft = studio ? 96 : 40;
    const int64_t place = std::max ((int64_t) std::llround (at), settled + soft);
    // Fade out whatever the last note still had to say.
    for (int64_t s = place - soft; s <= std::max (nextCentre, copyEnd) + longest; ++s)
    {
        const float w = weight[s], g = s < place ? 0.5f + 0.5f * std::cos (pi * (float) (s - place + soft) / (float) soft) : 0.0f;
        for (int c = 0; c < channels; ++c)
            sum[c].set (s, w > 1.0e-4f ? sum[c][s] * g / w : 0.0f);
        weight.set (s, w > 1.0e-4f ? g : 0.0f);
    }
    note = pick;
    noteAt = place;
    copied = place - soft;
    copyEnd = place + std::max (48, (int) holdFor (speed));
    copying = true;
    hearing = pick - place;
    copyNote (h, now);
}

// The pick itself, straight from the recording, as far as it has been played.
void Spectral::copyNote (const History& h, int64_t now) noexcept
{
    const int tail = tailLength(), rise = studio ? 96 : 40;
    const int64_t available = noteAt + (now - note) + 1, end = std::min (available, copyEnd + tail);
    for (; copied < end; ++copied)
    {
        float g = 1.0f;
        if (copied < noteAt)
            g = 0.5f - 0.5f * std::cos (pi * (float) (copied - noteAt + rise) / (float) rise);
        else if (copied >= copyEnd)
            g = 0.5f + 0.5f * std::cos (pi * (float) (copied - copyEnd) / (float) tail);
        const int64_t from = note + (copied - noteAt);
        for (int c = 0; c < channels; ++c)
            sum[c].set (copied, sum[c][copied] + g * h.channel[c][from]);
        weight.set (copied, weight[copied] + g);
    }
    finished = std::min (copied, copyEnd);
}

// Both channels of the recording around `centre`, without the pick, which has been copied.
void Spectral::view (const History& h, const Lens& l, int64_t centre, int64_t end, Spectrum& to) noexcept
{
    const int ease = (int) (0.002 * rate);
    l.cut (h.channel[0], look, centre, noteStart(), end, ease, workRe.data());
    if (channels == 2)
        l.cut (h.channel[1], look, centre, noteStart(), end, ease, workIm.data());
    else
        std::fill (workIm.begin(), workIm.begin() + l.size, 0.0f);
    l.transform (workRe.data(), workIm.data(), to.re[0].data(), to.im[0].data(), to.re[1].data(), to.im[1].data());
}

void Spectral::advance (const History& h, const Attacks& attacks, int64_t now, const float* speed, int known) noexcept
{
    if (copying)
    {
        copyNote (h, now);
        if (copied < copyEnd + tailLength())
            return;
        // The strings are ringing. Hand over to the frames.
        copying = false;
        if (! studio)
            look = 0;
        const int64_t ringing = note + (copyEnd - noteAt);
        focus.use (focus.choose (ringing, note), note);
        last = &lens();
        const int64_t centre = std::min (ringing, now - lookAhead()), pick = attacks.next (note);
        view (h, lens(), centre, pick == Attacks::none || pick <= centre ? INT64_MAX / 4 : pick, previous);
        previousCentre = noteAt + (centre - note);
        nextCentre = copyEnd + hopFor (lens(), speed[0]);
        fresh = false;
    }

    const double steps = stepsToCover ((double) nextCentre - position, speed, known);
    const float thenSpeed = speed[std::clamp ((int) steps, 0, std::max (0, known - 1))];
    int64_t centre;
    if (studio)
        centre = std::min (now - lookAhead() - (int64_t) hang, (int64_t) std::llround ((double) now + steps - target - hang));
    else
    {
        const int64_t mine = attacks.last (now);
        focus.use (focus.choose (now, mine), mine);
        // A note that has rung on for a while can wait a little longer for each frame.
        const int64_t since = note == Attacks::none ? lens().size : now - note;
        look = 0;
        while (look < Lens::longestLiveLook && lens().ahead[(size_t) look + 1] * 2 <= since)
            ++look;
        // The older lens has to see this frame too, one step earlier.
        centre = now - std::max<int64_t> (lookAhead(), last->ahead[(size_t) look] - (nextCentre - previousCentre)) - (int64_t) hang;
    }

    int64_t end = INT64_MAX / 4;
    const int64_t pick = attacks.next (note == Attacks::none ? centre - longest : note + (copyEnd - noteAt));
    if (pick != Attacks::none && studio)
    {
        if (pick <= centre)
        {
            startNote (h, now, pick, position + covered ((double) pick + target + hang - (double) now, speed, known), thenSpeed);
            return;
        }
        end = pick;
    }
    // A pick that was played faster than it was recorded has used up some of the note. Wait there
    // for the clock to catch up, instead of going back.
    if (studio && note != Attacks::none)
        centre = std::max (centre, std::min (note + (copyEnd - noteAt), now - lookAhead()));
    if (studio)
    {
        const int64_t mine = attacks.last (centre);
        focus.use (focus.choose (centre, mine), mine);
    }
    addFrame (h, centre, end, thenSpeed);
}

// Turns every partial in `now2` so that it carries on from `previous`, into `next`. `now1` is the
// recording as it was one step earlier, seen as `previous` was, through the older lens.
void Spectral::turn (const Lens& l, const Lens& older) noexcept
{
    const int bins = l.bins, oldBins = older.bins;
    peaks.clear();
    for (int k = 1; k < bins - 1; ++k)
    {
        const auto i = (size_t) k;
        const float p = power[i];
        if (p > power[i - 1] && p >= power[i + 1] && (k < 2 || p > power[i - 2]) && (k > bins - 3 || p >= power[i + 2]))
            peaks.push_back (k);
    }
    if (peaks.empty())
        peaks.push_back (1);

    // A peak covers two bins either side of its top, in whichever lens has the wider bins.
    const double narrower = (double) older.size / l.size;
    const int around = std::max (2, (int) (2.0 * narrower));
    int from = 0;
    for (size_t p = 0; p < peaks.size(); ++p)
    {
        const int peak = peaks[p];
        int to = bins;
        if (p + 1 < peaks.size())
        {
            // Each peak owns the bins down to the dip between it and the next.
            to = peak + 1;
            for (int k = peak + 1; k < peaks[p + 1]; ++k)
                if (power[(size_t) k] < power[(size_t) to])
                    to = k;
        }
        const int there = (int) (narrower * peak + 0.5);
        float re = 0.0f, im = 0.0f;
        for (int k = std::max (0, there - around); k <= std::min (oldBins - 1, there + around); ++k)
            for (int c = 0; c < channels; ++c)
            {
                const auto i = (size_t) k;
                re += previous.re[c][i] * now1.re[c][i] + previous.im[c][i] * now1.im[c][i];
                im += previous.im[c][i] * now1.re[c][i] - previous.re[c][i] * now1.im[c][i];
            }
        const float size2 = re * re + im * im;
        const float g = size2 > 1.0e-24f ? 1.0f / std::sqrt (size2) : 0.0f;
        re = g > 0.0f ? re * g : 1.0f;
        im *= g;
        for (int c = 0; c < channels; ++c)
            for (int k = from; k < to; ++k)
            {
                const auto i = (size_t) k;
                next.re[c][i] = now2.re[c][i] * re - now2.im[c][i] * im;
                next.im[c][i] = now2.re[c][i] * im + now2.im[c][i] * re;
            }
        from = to;
    }
}

// A long lens still has a note in view after you have damped it, and would let it ring on. So a frame
// is only as loud as the guitar is at its centre.
float Spectral::loudness (const History& h, const Lens& l, int64_t centre) const noexcept
{
    float seen = 0.0f, here = 0.0f;
    for (int k = 0; k < l.bins; ++k)
        seen += power[(size_t) k];
    seen *= 2.0f / ((float) l.size * l.energy[(size_t) look]);
    const int before = (int) (0.006 * rate), after = std::min (before, lookAhead());
    for (int c = 0; c < channels; ++c)
    {
        const float* x = h.channel[c].from (centre - before);
        for (int i = 0; i < before + after; ++i)
            here += x[i] * x[i];
    }
    // Within a cycle of a low string the loudness comes and goes by itself. That much is let through.
    here *= 4.0f / (float) (before + after);
    return here < seen ? std::sqrt (here / seen) : 1.0f;
}

void Spectral::addFrame (const History& h, int64_t centre, int64_t end, float speed) noexcept
{
    const auto& l = lens();
    const int bins = l.bins, size = l.size;
    const int64_t step = nextCentre - previousCentre;
    if (channels == 1 && &l == last)
    {
        // One channel leaves room for both moments in a single transform.
        const int ease = (int) (0.002 * rate);
        l.cut (h.channel[0], look, centre, noteStart(), end, ease, workRe.data());
        l.cut (h.channel[0], look, centre - step, noteStart(), end, ease, workIm.data());
        l.transform (workRe.data(), workIm.data(), now2.re[0].data(), now2.im[0].data(), now1.re[0].data(), now1.im[0].data());
    }
    else
    {
        view (h, l, centre, end, now2);
        view (h, *last, centre - step, end, now1);
    }
    for (int k = 0; k < bins; ++k)
    {
        const auto i = (size_t) k;
        power[i] = now2.re[0][i] * now2.re[0][i] + now2.im[0][i] * now2.im[0][i];
        if (channels == 2)
            power[i] += now2.re[1][i] * now2.re[1][i] + now2.im[1][i] * now2.im[1][i];
    }

    if (fresh)
        for (int c = 0; c < channels; ++c)
        {
            std::copy (now2.re[c].begin(), now2.re[c].begin() + bins, next.re[c].begin());
            std::copy (now2.im[c].begin(), now2.im[c].begin() + bins, next.im[c].begin());
        }
    else
        turn (l, *last);
    fresh = false;

    // Back to sound. Two real signals again share one transform.
    for (int k = 0; k < bins; ++k)
    {
        const auto i = (size_t) k;
        const float aRe = next.re[0][i], aIm = k == 0 || k == bins - 1 ? 0.0f : next.im[0][i];
        const float bRe = channels == 2 ? next.re[1][i] : 0.0f, bIm = channels == 2 && k != 0 && k != bins - 1 ? next.im[1][i] : 0.0f;
        const auto m = (size_t) ((size - k) & (size - 1));
        workRe[i] = aRe - bIm;
        workIm[i] = aIm + bRe;
        workRe[m] = aRe + bIm;
        workIm[m] = bRe - aIm;
    }
    l.fft.forward (workIm.data(), workRe.data());

    // Stay clear of the pick. It has been copied already, and must not be heard a second time.
    int back = note == Attacks::none ? backFor (l, speed) : (int) std::clamp<int64_t> (centre - note - pickNoise, 24, backFor (l, speed));
    if (&l != last && nextCentre - finished > 24)
        back = (int) std::min<int64_t> (back, nextCentre - finished);   // a longer lens has to fade in where the shorter one left off
    const int ahead = lookAhead(), before = size - ahead, tail = tailLength();
    const int on = std::min (ahead, std::max (24, (int) ((float) ahead * std::min (1.0f, speed))));
    const float scale = loudness (h, l, centre) / (float) size;
    const auto& window = l.shape[(size_t) look];
    const int64_t start = centre - before;
    for (int d = -back + 1; d < on; ++d)
    {
        const int64_t s = nextCentre + d;
        if (s < finished || (note != Attacks::none && s < copyEnd))
            continue;
        const int i = d + before;
        if (i < 0 || i >= size || start + i < noteStart() || start + i >= end)
            continue;
        float keep = 0.5f + 0.5f * std::cos (pi * (float) d / (float) (d < 0 ? back : on));
        if (note != Attacks::none && s < copyEnd + tail)
            keep *= (float) (s - copyEnd + 1) / (float) (tail + 1);
        const auto m = (size_t) (d & (size - 1));
        sum[0].set (s, sum[0][s] + keep * scale * workRe[m]);
        if (channels == 2)
            sum[1].set (s, sum[1][s] + keep * scale * workIm[m]);
        weight.set (s, weight[s] + keep * window[(size_t) i]);
    }

    std::swap (previous, next);
    last = &l;
    hearing = centre - nextCentre;
    previousCentre = nextCentre;
    const int hop = hopFor (l, speed);
    nextCentre += hop;
    // Leave the next frame the room it will want, which Studio can tell already.
    const int coming = studio ? focus.choose (centre + (int64_t) ((float) hop / std::max (0.1f, speed)), focus.since()) : focus.now();
    finished = std::max (finished, nextCentre - backFor (lenses[(size_t) coming], speed));
}

void Spectral::process (const History& h, const Attacks& attacks, int64_t first, const float* speeds, int count, int known, float* const* out) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = first + i;
        const float speed = speeds[i];
        focus.listen (h, attacks, lenses, now);
        if (! studio && (i & 7) == 0)
        {
            const int64_t pick = attacks.next (note == Attacks::none ? now - longest : note + (copyEnd - noteAt));
            if (pick != Attacks::none && pick <= now)
            {
                // Bending up plays the pick faster than it arrives, so start it late enough not to run dry.
                const double wait = hang + Sinc::reach (speed) + tailLength() + std::max (0.0, holdFor (speed) * (1.0 - 1.0 / speed));
                startNote (h, now, pick, position + std::max (((double) pick + wait - (double) now) * speed, Sinc::reach (speed) + 1.0), speed);
            }
        }
        const int64_t need = (int64_t) std::floor (position) + Sinc::reach (speed) + 2;
        for (int guard = 0; finished < need && guard < 200; ++guard)
            advance (h, attacks, now, speeds + i, known - i);
        settle (std::min (finished, need));
        // Never read past what is finished, however the pedal was stamped.
        position = std::min (position, (double) (settled - Sinc::reach (speed) - 1));

        float v[2] = {};
        sinc.read (done, channels, position, speed, v);
        if (! studio)
        {
            // While strings ring, Live runs a little behind. When you damp them, don't let that show.
            const float then = h.level[(int64_t) position + hearing], level = h.level[now];
            const float g = 2.5f * level < then ? std::sqrt (2.5f * level / then) : 1.0f;
            v[0] *= g;
            v[1] *= g;
        }
        for (int c = 0; c < channels; ++c)
            out[c][i] = v[c];
        position += speed;
    }
}
} // namespace pitchy
