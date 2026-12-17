// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Spectral.h"

namespace pitchy
{
namespace
{
constexpr double pi = 3.14159265358979323846;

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

// Long enough to tell apart the lowest notes of a chord, which are some 25 Hz from each other.
int Spectral::frameSize (double sampleRate) noexcept
{
    int n = 8192;
    while (n < sampleRate * 0.156)
        n *= 2;
    return n;
}

int Spectral::studioDelay (double sampleRate) noexcept
{
    const int n = frameSize (sampleRate) / 2;
    return n + n / 8 + n / 16;
}

void Spectral::prepare (double sampleRate, int channelCount)
{
    rate = sampleRate;
    channels = channelCount;
    size = frameSize (sampleRate);
    fft.prepare (size);

    for (int i = 0; i < looks; ++i)
    {
        auto& w = windows[(size_t) i];
        const int after = lookAhead (i), centre = size - after;
        w.resize ((size_t) size);
        for (int k = 0; k < size; ++k)
            w[(size_t) k] = (float) (k < centre ? 0.5 - 0.5 * std::cos (pi * k / centre) : 0.5 + 0.5 * std::cos (pi * (k - centre) / after));
    }

    const size_t bins = (size_t) size / 2 + 1;
    for (auto* s : { &now2, &now1, &previous, &next })
        for (int c = 0; c < 2; ++c)
        {
            s->re[c].assign (bins, 0.0f);
            s->im[c].assign (bins, 0.0f);
        }
    power.assign (bins, 0.0f);
    peaks.reserve (bins);
    workRe.assign ((size_t) size, 0.0f);
    workIm.assign ((size_t) size, 0.0f);
    for (auto& f : frame)
        f.assign ((size_t) size, 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        sum[c].prepare (size * 4);
        done[c].prepare (size * 4);
    }
    weight.prepare (size * 4);
    look (looks - 1);
}

// How much of a pick to copy before the frames take over.
double Spectral::holdFor (float speed) const noexcept { return std::min (studio ? 0.0215 : 0.018, 0.040 * (double) speed) * rate; }
// And how much of one is noise rather than note.
int Spectral::pickNoise() const noexcept { return (int) (0.005 * rate); }
int Spectral::tailLength() const noexcept { return studio ? std::max (24, (int) (copyEnd - noteAt) / 3) : (int) (0.002 * rate); }
// How far back from its centre a frame is kept. The same stretch of time however fast it's played.
int Spectral::reachFor (float speed) const noexcept { return std::max (24, (int) ((float) spread * std::min (studio ? 2.0f : 4.0f, speed))); }
// Right after a pick, Live keeps less, which lets it wait for more of the note before each frame.
int Spectral::backFor (float speed) const noexcept
{
    const int most = reachFor (speed);
    if (studio || note == Attacks::none)
        return most;
    return std::min (most, hopFor (speed) * 3 / 2 + (int) std::clamp<int64_t> ((nextCentre - copyEnd) / 8, 0, size));
}
int Spectral::hopFor (float speed) const noexcept { return std::max (6, std::min (reachFor (speed) / 4, ahead * 3 / 8)); }

int Spectral::lookAhead (int i) const noexcept { return i == looks - 1 ? size / 4 : size / 16 + i * size / 48; }
void Spectral::look (int i) noexcept
{
    ahead = lookAhead (i);
    window = &windows[(size_t) i];
}

void Spectral::begin (const History&, int64_t, bool inStudio, double targetLag, double hangBack)
{
    studio = inStudio;
    target = targetLag;
    hang = hangBack;
    spread = studio ? size / 4 : size / 16;
    look (studio ? looks - 1 : 0);
    for (int c = 0; c < 2; ++c)
    {
        sum[c].clear();
        done[c].clear();
    }
    weight.clear();
    position = 0.0;
    settled = finished = -size;
    nextCentre = previousCentre = 0;
    fresh = true;
    copying = false;
    note = Attacks::none;
}

// Two real signals through one complex transform.
void Spectral::transform (const float* a, const float* b, float* aRe, float* aIm, float* bRe, float* bIm) noexcept
{
    std::copy (a, a + size, workRe.begin());
    std::copy (b, b + size, workIm.begin());
    fft.forward (workRe.data(), workIm.data());
    for (int k = 0; k <= size / 2; ++k)
    {
        const int m = (size - k) & (size - 1);
        const float r = workRe[(size_t) k], i = workIm[(size_t) k], mr = workRe[(size_t) m], mi = workIm[(size_t) m];
        aRe[k] = 0.5f * (r + mr);
        aIm[k] = 0.5f * (i - mi);
        bRe[k] = 0.5f * (i + mi);
        bIm[k] = 0.5f * (mr - r);
    }
}

// A windowed piece of the recording around `centre`, without the pick of this note, which has been
// copied, or anything before it, or anything after `end`, where the next one starts. Index 0 is the centre; what's before it wraps round.
void Spectral::cut (const History& h, int channel, int64_t centre, int64_t end, float* to) const noexcept
{
    const int before = size - ahead;
    const int64_t start = centre - before;
    const float* x = h.channel[channel].from (start);
    const float* w = window->data();
    const int soft = 48, ease = (int) (0.002 * rate);
    const int from = (int) std::clamp<int64_t> (note == Attacks::none ? 0 : note + pickNoise() - ease - start, 0, size);
    const int upTo = (int) std::clamp<int64_t> (end - start, 0, size);
    for (int i = 0; i < size; ++i)
    {
        float v = 0.0f;
        if (i >= from && i < upTo)
        {
            v = x[i] * w[i];
            if (from > 0 && i < from + ease)
                v *= (float) (i - from) / (float) ease;
            if (upTo < size && i >= upTo - soft)
                v *= (float) (upTo - i) / (float) soft;
        }
        to[(i - before) & (size - 1)] = v;
    }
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
    for (int64_t s = place - soft; s <= std::max (nextCentre, copyEnd) + size; ++s)
    {
        const float w = weight[s], g = s < place ? 0.5f + 0.5f * std::cos ((float) pi * (float) (s - place + soft) / (float) soft) : 0.0f;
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
            g = 0.5f - 0.5f * std::cos ((float) pi * (float) (copied - noteAt + rise) / (float) rise);
        else if (copied >= copyEnd)
            g = 0.5f + 0.5f * std::cos ((float) pi * (float) (copied - copyEnd) / (float) tail);
        const int64_t from = note + (copied - noteAt);
        for (int c = 0; c < channels; ++c)
            sum[c].set (copied, sum[c][copied] + g * h.channel[c][from]);
        weight.set (copied, weight[copied] + g);
    }
    finished = std::min (copied, copyEnd);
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
            look (0);
        const int64_t centre = std::min (note + (copyEnd - noteAt), now - ahead);
        for (int c = 0; c < channels; ++c)
            cut (h, c, centre, INT64_MAX / 4, frame[c].data());
        if (channels == 1)
            std::fill (frame[1].begin(), frame[1].end(), 0.0f);
        transform (frame[0].data(), frame[1].data(), previous.re[0].data(), previous.im[0].data(), previous.re[1].data(), previous.im[1].data());
        previousCentre = noteAt + (centre - note);
        nextCentre = copyEnd + hopFor (speed[0]);
        fresh = false;
    }

    const double steps = stepsToCover ((double) nextCentre - position, speed, known);
    const float thenSpeed = speed[std::clamp ((int) steps, 0, std::max (0, known - 1))];
    if (! studio)
    {
        const int64_t since = note == Attacks::none ? size : now - note;
        int i = 0;
        while (i < looks - 2 && lookAhead (i + 1) * 2 <= since)
            ++i;
        look (i);
    }
    int64_t centre = now - ahead - (int64_t) hang;
    if (studio)
        centre = std::min (centre, (int64_t) std::llround ((double) now + steps - target - hang));

    int64_t end = INT64_MAX / 4;
    const int64_t pick = attacks.next (note == Attacks::none ? centre - size : note + (copyEnd - noteAt));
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
        centre = std::max (centre, std::min (note + (copyEnd - noteAt), now - ahead));
    addFrame (h, now, centre, end, thenSpeed);
}

void Spectral::addFrame (const History& h, int64_t, int64_t centre, int64_t end, float speed) noexcept
{
    const int bins = size / 2 + 1;
    const int64_t step = nextCentre - previousCentre;
    if (channels == 1)
    {
        cut (h, 0, centre, end, frame[0].data());
        cut (h, 0, centre - step, end, frame[1].data());
        transform (frame[0].data(), frame[1].data(), now2.re[0].data(), now2.im[0].data(), now1.re[0].data(), now1.im[0].data());
    }
    else
    {
        cut (h, 0, centre, end, frame[0].data());
        cut (h, 1, centre, end, frame[1].data());
        transform (frame[0].data(), frame[1].data(), now2.re[0].data(), now2.im[0].data(), now2.re[1].data(), now2.im[1].data());
        cut (h, 0, centre - step, end, frame[0].data());
        cut (h, 1, centre - step, end, frame[1].data());
        transform (frame[0].data(), frame[1].data(), now1.re[0].data(), now1.im[0].data(), now1.re[1].data(), now1.im[1].data());
    }

    if (fresh)
    {
        for (int c = 0; c < channels; ++c)
        {
            next.re[c] = now2.re[c];
            next.im[c] = now2.im[c];
        }
        fresh = false;
    }
    else
    {
        for (int k = 0; k < bins; ++k)
        {
            power[(size_t) k] = now2.re[0][(size_t) k] * now2.re[0][(size_t) k] + now2.im[0][(size_t) k] * now2.im[0][(size_t) k];
            if (channels == 2)
                power[(size_t) k] += now2.re[1][(size_t) k] * now2.re[1][(size_t) k] + now2.im[1][(size_t) k] * now2.im[1][(size_t) k];
        }
        peaks.clear();
        for (int k = 1; k < bins - 1; ++k)
        {
            const float p = power[(size_t) k];
            if (p > power[(size_t) (k - 1)] && p >= power[(size_t) (k + 1)] && (k < 2 || p > power[(size_t) (k - 2)]) && (k > bins - 3 || p >= power[(size_t) (k + 2)]))
                peaks.push_back (k);
        }
        if (peaks.empty())
            peaks.push_back (1);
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
            // The turn that makes this partial carry on from the frame before.
            float re = 0.0f, im = 0.0f;
            for (int k = std::max (0, peak - 2); k <= std::min (bins - 1, peak + 2); ++k)
                for (int c = 0; c < channels; ++c)
                {
                    const size_t i = (size_t) k;
                    re += previous.re[c][i] * now1.re[c][i] + previous.im[c][i] * now1.im[c][i];
                    im += previous.im[c][i] * now1.re[c][i] - previous.re[c][i] * now1.im[c][i];
                }
            const float size2 = re * re + im * im;
            if (size2 > 1.0e-24f)
            {
                const float g = 1.0f / std::sqrt (size2);
                re *= g;
                im *= g;
            }
            else
            {
                re = 1.0f;
                im = 0.0f;
            }
            for (int c = 0; c < channels; ++c)
                for (int k = from; k < to; ++k)
                {
                    const size_t i = (size_t) k;
                    next.re[c][i] = now2.re[c][i] * re - now2.im[c][i] * im;
                    next.im[c][i] = now2.re[c][i] * im + now2.im[c][i] * re;
                }
            from = to;
        }
    }

    // Back to sound. Two real signals again share one transform.
    for (int k = 0; k < bins; ++k)
    {
        const size_t i = (size_t) k;
        const float aRe = next.re[0][i], aIm = k == 0 || k == bins - 1 ? 0.0f : next.im[0][i];
        const float bRe = channels == 2 ? next.re[1][i] : 0.0f, bIm = channels == 2 && k != 0 && k != bins - 1 ? next.im[1][i] : 0.0f;
        const size_t m = (size_t) ((size - k) & (size - 1));
        workRe[i] = aRe - bIm;
        workIm[i] = aIm + bRe;
        workRe[m] = aRe + bIm;
        workIm[m] = bRe - aIm;
    }
    fft.forward (workIm.data(), workRe.data());

    // Stay clear of the pick. It has been copied already, and must not be heard a second time.
    const int back = note == Attacks::none ? backFor (speed) : (int) std::clamp<int64_t> (centre - note - pickNoise(), 24, backFor (speed));
    const int on = std::min (ahead, std::max (24, (int) ((float) ahead * std::min (1.0f, speed))));
    const int before = size - ahead, tail = tailLength();
    const float scale = 1.0f / (float) size;
    const int64_t start = centre - before;
    const int64_t noteStart = note == Attacks::none ? INT64_MIN / 8 : note + pickNoise();
    for (int d = -back + 1; d < on; ++d)
    {
        const int64_t s = nextCentre + d;
        if (s < finished || (note != Attacks::none && s < copyEnd))
            continue;
        const int i = d + before;
        if (i < 0 || i >= size || start + i < noteStart || start + i >= end)
            continue;
        float keep = 0.5f + 0.5f * std::cos ((float) pi * (float) d / (float) (d < 0 ? back : on));
        if (note != Attacks::none && s < copyEnd + tail)
            keep *= (float) (s - copyEnd + 1) / (float) (tail + 1);
        const float w = keep * (*window)[(size_t) i];
        const size_t m = (size_t) (d & (size - 1));
        sum[0].set (s, sum[0][s] + keep * scale * workRe[m]);
        if (channels == 2)
            sum[1].set (s, sum[1][s] + keep * scale * workIm[m]);
        weight.set (s, weight[s] + w);
    }
    std::swap (previous, next);
    hearing = centre - nextCentre;
    previousCentre = nextCentre;
    nextCentre += hopFor (speed);
    finished = std::max (finished, nextCentre - backFor (speed));
}

void Spectral::process (const History& h, const Attacks& attacks, int64_t first, const float* speeds, int count, int known, float* const* out) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = first + i;
        const float speed = speeds[i];
        if (! studio && (i & 7) == 0)
        {
            const int64_t pick = attacks.next (note == Attacks::none ? now - size : note + (copyEnd - noteAt));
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
            // While strings ring, Live runs some 30 ms behind. When you damp them, don't let that show.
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
