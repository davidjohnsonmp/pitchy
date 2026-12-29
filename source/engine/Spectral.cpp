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
    closing = 1.0f - (float) std::exp (-1.0 / (0.001 * rate));
    for (int i = 0; i < Lens::count; ++i)
        lenses[(size_t) i].prepare (longest, i);
    focus.prepare (rate, longest);
    cycles.prepare (rate);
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
    clear();
}

void Spectral::clear()
{
    for (int c = 0; c < 2; ++c)
    {
        sum[c].clear();
        done[c].clear();
    }
    weight.clear();
    position = 0.0;
    settled = finished = nextCentre = previousCentre = copyEnd = written = stale = staleEnd = 0;
}

// How much of a pick to play from the recording at the least. Live waits for as little as it can: the click, and
// then one cycle to repeat. It goes by the last note, because it has to decide before it has heard the new one.
double Spectral::holdFor (float speed) const noexcept
{
    const double most = 0.040 * (double) speed * rate;
    if (studio)
        return std::min (0.0215 * rate, most);
    return std::min (cycle > 0.0 ? 0.0015 * rate + 1.25 * cycle : 0.012 * rate, most);
}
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

void Spectral::begin (const History& h, const Attacks& attacks, int64_t now, bool inStudio, double targetLag, double hangBack, int shortest)
{
    studio = inStudio;
    target = targetLag;
    hang = hangBack;
    look = lastLook = studio ? Lens::studioLook : 0;
    focus.reset (now, studio, shortest);
    last = &lens();
    tone = {};
    single = false;
    agreed = 0;
    toneNext = 0;
    tonePick = Attacks::none;
    drift = 0.0;
    // Clearing it all would take as long as many samples of playing. Start on clean ground further on, and
    // sweep up behind, a little at a time.
    sweep (staleEnd - stale);
    stale = settled;
    staleEnd = std::max (settled, written);
    const int64_t start = staleEnd + 16 * Sinc::zeros;
    settled = finished = start - 8 * Sinc::zeros;   // twice as far back as the fastest bend reads
    position = (double) start;
    nextCentre = previousCentre = copyEnd = start;
    fresh = true;
    lead = cycle = 0.0;
    pending = Attacks::none;
    gate = presence = 1.0f;
    // The recording itself comes first. Frames alone would take several at once to get going.
    const int64_t from = now - (studio ? (int64_t) target : Sinc::reach (1.0f) + liveTail() + 8) - (int64_t) hang;
    open = true;
    opening = attacks.last (from);
    heard = from;
    playFrom (h, now, (double) from, position, studio ? (int) (0.012 * rate) : 1);
}

void Spectral::sweep (int64_t howMany) noexcept
{
    for (const int64_t end = std::min (staleEnd, stale + howMany); stale < end; ++stale)
    {
        for (int c = 0; c < channels; ++c)
            sum[c].set (stale, 0.0f);
        weight.set (stale, 0.0f);
    }
}

void Spectral::settle (int64_t upTo) noexcept
{
    const float step = 1.0f / (float) softness();
    for (; settled < upTo; ++settled)
    {
        const float w = weight[settled];
        float g = w > 1.0e-4f ? 1.0f / std::max (w, 0.02f) : 0.0f;
        // A pedal stamped the moment you pick can leave Live nothing to play for a few milliseconds. Come back from that softly.
        if (g == 0.0f)
            presence = 0.0f;
        else if (presence < 1.0f)
        {
            presence = std::min (1.0f, presence + step);
            g *= 0.5f - 0.5f * std::cos (pi * presence);
        }
        for (int c = 0; c < channels; ++c)
        {
            done[c].set (settled, sum[c][settled] * g);
            sum[c].set (settled, 0.0f);
        }
        weight.set (settled, 0.0f);
    }
}

// Takes up the recording at `from`, to be heard at `at`, and plays at least this much of it.
void Spectral::playFrom (const History& h, int64_t now, double from, double at, int length) noexcept
{
    const int soft = softness();
    const int64_t place = std::max ((int64_t) std::llround (at), settled + soft);
    // Fade out whatever the last note still had to say.
    for (int64_t s = place - soft; s < written; ++s)
    {
        const float w = weight[s], g = s < place ? 0.5f + 0.5f * std::cos (pi * (float) (s - place + soft) / (float) soft) : 0.0f;
        for (int c = 0; c < channels; ++c)
            sum[c].set (s, w > 1.0e-4f ? sum[c][s] * g / w : 0.0f);
        weight.set (s, w > 1.0e-4f ? g : 0.0f);
    }
    note = (int64_t) std::floor (from);
    part = from - (double) note;
    offGrid = part > 1.0e-6;
    if (offGrid)
    {
        // Eight samples around tell what is between the middle two.
        float all = 0.0f;
        for (int k = 0; k < (int) between.size(); ++k)
        {
            const double x = (double) (k - 3) - part, wide = std::cos (0.125 * pi * x);
            all += between[(size_t) k] = std::abs (x) < 1.0e-9 ? 1.0f : (float) (std::sin (pi * x) / (pi * x) * wide * wide);
        }
        for (auto& b : between)
            b /= all;
    }
    noteAt = place;
    copied = place - soft;
    copyEnd = place + length;
    tail = liveTail();
    copying = true;
    eased = false;
    hearing = note - place;
    copyNote (h, now);
}

void Spectral::startNote (const History& h, const Attacks& attacks, int64_t now, int64_t pick, double at, float speed) noexcept
{
    // If the recording is still playing, it goes on until the new note is there, but never into the new pick.
    if (copying)
    {
        const int64_t until = std::min (std::max ((int64_t) std::llround (at), settled + softness()), pick - hearing);
        if (until > copyEnd)
        {
            copyEnd = until;
            open = true;
            copyNote (h, now);
        }
    }
    int length = std::max (scaled (48), (int) holdFor (speed));
    // The detector takes whatever comes within 15 ms for the same attack.
    heard = pick + std::min (length, (int) (0.015 * rate));
    if (studio)
        if (const int64_t following = attacks.next (heard); following != Attacks::none)
            length = std::clamp ((int) ((double) (following - pick) * std::min (1.0f, speed)) - scaled (160), scaled (48), length);
    open = true;
    opening = pick;
    pending = Attacks::none;
    tone = {};
    single = false;
    agreed = 0;
    toneNext = pick + (int64_t) (0.004 * rate);
    playFrom (h, now, (double) pick, at, length);
}

// Live, and the pedal went up while the start of a note was still coming in: there won't be enough of it.
// Fade out what there is, and let the frames take over.
void Spectral::endEarly() noexcept
{
    copyEnd = std::max (copied - liveTail(), std::max (noteAt, settled));
    tail = (int) (copied - copyEnd);
    for (int64_t s = copyEnd; s < copied; ++s)
    {
        const float g = 0.5f + 0.5f * std::cos (pi * (float) (s - copyEnd) / (float) std::max (1, tail));
        for (int c = 0; c < channels; ++c)
            sum[c].set (s, sum[c][s] * g);
        weight.set (s, weight[s] * g);
    }
    open = false;
    finished = std::min (finished, copyEnd);
}

// Where a pick has to be put to be heard on time. Bending up plays it faster than it arrives, so Live starts
// it late enough not to run dry before there is a cycle to repeat.
double Spectral::dueAt (int64_t pick, int64_t now, const float* speed, int known) const noexcept
{
    if (studio)
        return position + covered ((double) pick + target + hang - (double) now, speed, known);
    const double wait = hang + liveLeast (speed[0]) + std::max (0.0, holdFor (speed[0]) * (1.0 - 1.0 / speed[0]));
    return position + std::max (((double) pick + wait - (double) now) * speed[0], Sinc::reach (speed[0]) + 1.0);
}

void Spectral::follow (const History& h, const Attacks& attacks, int64_t now, bool blending) noexcept
{
    const double at = position + Sinc::reach (1.0f) + 1.0;
    int64_t from = now - liveTail() * 2 / 3;
    if (blending)
    {
        // Your own note is about to fade into this one. Hang back by up to 2.3 ms more, to where the strings stand as they do now. That fits a note from
        // about G3 up. Lower ones would need so much more that a pick could be heard twice.
        const int thin = h.thin, count = (int) (0.010 * rate) / thin, most = (int) (0.0023 * rate) / thin;
        const int64_t newest = h.newestCoarse (now), least = std::llround ((double) (now - from) + std::max (std::ceil (at), (double) (settled + softness())) - position) / thin;
        const float* here = h.coarse.from (newest - count + 1);
        float best = -2.0f;
        int back = 0;
        for (int k = 0; k <= most; ++k)
        {
            const float* there = h.coarse.from (newest - count + 1 - least - k);
            float xy = 0.0f, yy = 1.0e-12f;
            for (int i = 0; i < count; ++i)
            {
                xy += here[i] * there[i];
                yy += there[i] * there[i];
            }
            const float fit = xy / std::sqrt (yy);
            if (fit > best)
            {
                best = fit;
                back = k;
            }
        }
        from -= back * thin;
        // What is playing now has to last until the other has faded in.
        if (following())
        {
            copyEnd = std::max (copyEnd, std::max ((int64_t) std::llround (at), settled + softness()));
            copyNote (h, now);
        }
    }
    open = true;
    opening = attacks.last (now);
    heard = now;
    pending = Attacks::none;
    playFrom (h, now, (double) from, at, 1);
}

// Studio: the moment of the recording that ought to sound at this place.
double Spectral::clockAt (int64_t place, int64_t now, const float* speed, int known) const noexcept
{
    return (double) now + stepsToCover ((double) place - position, speed, known) - target - hang;
}

// Live: goes on with the recording for as long as that is any good, and says no when frames had better take over.
// A small bend down may fall behind by a hundredth of a second. Any other goes over to the frames once the note has rung for
// long enough to fill them. If it runs dry before that, it crosses over to another cycle of the note.
bool Spectral::keepUp (const History& h, int64_t now, int64_t need, float speed) noexcept
{
    const int soft = softness(), shortest = soft + scaled (8), most = (int) (0.0125 * rate);
    const bool waiting = pending != Attacks::none;
    const int64_t newest = waiting ? std::min (now, pending - 1) : now;
    const int64_t place = std::max (need, settled) + soft, at = place + hearing;   // where a crossing would be over, and what would be playing there
    // How much recording comes after that. A pick that nobody knows of yet mustn't be in it, and that takes up to a millisecond to find.
    const double beyond = (double) (newest - at) - (waiting ? 0.0 : hang), spare = waiting ? scaled (4) : scaled (44);
    const bool dry = beyond < spare + std::max (1.0f, speed), behind = beyond > spare + most;
    if (dry || behind || speed > 1.0f || speed < 0.845f)
    {
        aim (h, opening, now, speed);
        const int64_t rung = opening == Attacks::none ? INT64_MAX / 4 : at - opening;
        const bool full = rung > (single ? pickNoise + lens().size * 7 / 10 : (int) (0.012 * rate));
        if (full && ! (waiting && dry))
            return false;
        if (dry || behind)
        {
            const int64_t first = opening == Attacks::none ? at - 4 * most : opening + (int64_t) (0.0015 * rate);
            const int room = (int) std::clamp<int64_t> (dry ? at - first : (int64_t) (beyond - spare), 0, 2 * most);
            auto other = cycles.find (h, at, ! dry, shortest, room, soft, first, newest);
            if (other.fit < 0.0f && ! full && room > shortest)
                other = { (double) room, 0.0f };        // too soon to tell. Anything is better than a hole
            if (other.fit > 0.9f || (other.fit >= 0.0f && ! full))
            {
                copyEnd = place;
                copyNote (h, now);
                if (copied >= place)
                {
                    playFrom (h, now, (double) at + part + (dry ? -other.by : other.by), (double) place, 1);
                    return true;
                }
            }
            if (dry)
                return false;
        }
    }
    copyEnd = std::max (copyEnd, need);
    return true;
}

// Studio: whether the recording may be played on a little further, and if so, sets its end there. Played faster or
// slower than it was made, it drifts away from its proper time, and the next pick must not come early.
bool Spectral::playOn (int64_t now, int64_t need, int64_t pick, const float* speed, int known) noexcept
{
    // Only small bends, up to two and a half semitones, including what is about to come.
    const double most = 0.0125 * rate;
    const auto small = [] (float v) { return std::abs (v - 1.0f) < 0.155f; };
    // A tenth of a second is what the start of a note needs. After that the frames are as clean, and on time.
    const int64_t further = std::max (copyEnd + scaled (64), need), moment = further + hearing;
    if (further - noteAt > (int64_t) (0.130 * rate) || std::abs ((double) moment - clockAt (further, now, speed, known)) > most || (pick != Attacks::none && moment + (int) (0.0072 * rate) + scaled (48) > pick))
        return false;
    for (int i = 0, end = std::min (known, (int) stepsToCover ((double) further - position, speed, known) + (int) (0.035 * rate)); i < end; i += 64)
        if (! small (speed[i]))
            return false;
    copyEnd = further;
    return true;
}

// The recording as it is, as far as it has been played and is wanted.
void Spectral::copyNote (const History& h, int64_t now) noexcept
{
    const int rise = softness();
    const int64_t available = noteAt + (now - note) + (offGrid ? -3 : 1), end = std::min (available, open ? copyEnd : copyEnd + tail);
    for (; copied < end; ++copied)
    {
        float g = 1.0f;
        if (copied < noteAt)
            g = 0.5f - 0.5f * std::cos (pi * (float) (copied - noteAt + rise) / (float) rise);
        else if (copied >= copyEnd)
            g = 0.5f + 0.5f * std::cos (pi * (float) (copied - copyEnd) / (float) tail);
        const int64_t from = note + (copied - noteAt);
        for (int c = 0; c < channels; ++c)
        {
            float v = h.channel[c][from];
            if (offGrid)
            {
                const float* x = h.channel[c].from (from - 3);
                v = 0.0f;
                for (size_t k = 0; k < between.size(); ++k)
                    v += between[k] * x[k];
            }
            sum[c].set (copied, sum[c][copied] + g * v);
        }
        weight.set (copied, weight[copied] + g);
    }
    finished = std::min (copied, copyEnd);
    written = std::max (written, copied);
}

// Both channels of the recording around `centre`, without the pick, which has been copied.
void Spectral::view (const History& h, const Lens& l, int through, int64_t centre, int64_t end, Spectrum& to) noexcept
{
    const int ease = (int) (0.002 * rate);
    l.cut (h.channel[0], through, centre, noteStart(), end, ease, workRe.data());
    if (channels == 2)
        l.cut (h.channel[1], through, centre, noteStart(), end, ease, workIm.data());
    else
        std::fill (workIm.begin(), workIm.begin() + l.size, 0.0f);
    l.transform (workRe.data(), workIm.data(), to.re[0].data(), to.im[0].data(), to.re[1].data(), to.im[1].data());
}

// The shortest lens that holds enough cycles of a single note, which are five or so. That tells its partials apart. Any longer,
// and vibrato runs together in it, most of all low down. It is slow to change its mind.
int Spectral::lensFor (double cycleNow, const double (&enough)[Lens::count]) const noexcept
{
    const auto holds = [&] (int l, double slack) { return (double) lenses[(size_t) l].size > enough[(size_t) l] * slack * cycleNow; };
    const int used = focus.now();
    if (holds (used, 0.93) && (used == 0 || ! holds (used - 1, 1.07)))
        return used;
    int l = 0;
    while (l < Lens::count - 1 && ! holds (l, 1.0))
        ++l;
    return l;
}

// Studio: which lens suits the frame centred here. A single note says so by itself. For anything else, go by what Focus has found.
int Spectral::lensThen (const History& h, const Attacks& attacks, int64_t centre, int64_t pick, int64_t now, float speed) noexcept
{
    if (focus.shortestAllowed() > 0)
        return focus.choose (centre, pick);
    if (centre >= toneNext || pick != tonePick)
    {
        const int most = (int) (0.0165 * rate);
        const int64_t after = attacks.next (centre), newest = after == Attacks::none ? now : std::min (now, after - 1);
        const int64_t first = pick == Attacks::none ? centre - 4 * most : pick + (int64_t) (0.0015 * rate);
        // Listen to either side of it, and just after a pick, for long enough to hear a low note come round.
        const int64_t until = std::min (newest, std::max (centre + (int64_t) (0.008 * rate), first + (int64_t) (0.028 * rate)));
        const double before = single && pick == tonePick ? tone.by : 0.0;
        tone = cycles.find (h, until, false, (int) (0.0007 * rate), most, 0, first, newest);
        single = tone.fit > (single && pick == tonePick ? 0.85f : 0.94f);
        if (const auto apart = (int64_t) (0.015 * rate); single)
            single = cycles.comesRound (h, until + apart <= newest ? until + apart : until - apart, tone.by, first, newest) && cycles.isOne (h, until + apart <= newest ? until + apart : until, tone.by, first, newest);
        toneNext = centre + (int64_t) (0.004 * rate);
        tonePick = pick;
        const double moved = before > 0.0 ? std::min (0.02, std::abs (tone.by / before - 1.0)) : 0.0;
        drift += 0.3 * (moved - drift);
    }
    // Where the note is stretched far, or a finger bends it, what changes within the lens does the most harm.
    constexpr double usual[Lens::count] = { 5.2, 5.0, 4.6, 4.4, 0.0 }, brief[Lens::count] = { 4.1, 4.1, 4.1, 4.1, 0.0 };
    return single ? lensFor (tone.by, speed > 2.8f || drift > 0.0022 ? brief : usual) : focus.choose (centre, pick);
}

// Live: which lens to look through, and how far ahead. A single note answers both with the length of its cycle: the lens
// has to hold five of them, and two of them, or less than that low down, are worth waiting for. Where several strings
// ring, go by what Focus has found out, and wait a little longer once they have rung on for a while.
void Spectral::aim (const History& h, int64_t pick, int64_t now, float speed) noexcept
{
    if (now >= toneNext && pending == Attacks::none)
    {
        const int most = (int) (0.0165 * rate);     // the low B of seven strings
        tone = cycles.find (h, now, false, (int) (0.0007 * rate), most, 0, pick == Attacks::none ? now - 4 * most : pick + (int64_t) (0.0015 * rate), now);
        toneNext = now + (int64_t) (0.004 * rate);
        // Frames that are under way don't change for a passing likeness.
        agreed = tone.fit > (single ? 0.85f : 0.94f) ? std::max (agreed, 0) + 1 : std::min (agreed, 0) - 1;
        single = agreed > (single || copying ? 0 : 2);
        if (single || agreed < -8)
            cycle = single ? tone.by : 0.0;     // for the next pick, which may be at the door already
    }
    if (single && focus.shortestAllowed() == 0)
    {
        constexpr double enough[Lens::count] = { 5.2, 5.2, 5.2, 5.2, 0.0 };
        const int l = lensFor (tone.by, enough);
        // Two cycles ahead will do, less for a low note. More than an octave and a half up, that is rough on a high one.
        const double one = (double) longest / 8192.0, will = std::min (2.0 * tone.by, 213.0 * one + 1.05 * tone.by), wanted = speed > 2.8f ? std::max (will, 192.0 * one) : will;
        const auto off = [&] (int k) { return std::abs (lenses[(size_t) l].ahead[(size_t) k] - wanted); };
        if (l != focus.now() || off (look) > 0.15 * wanted)
            for (look = 0; look < Lens::liveLooks - 1 && off (look + 1) < off (look);)
                ++look;
        focus.use (l, pick);
        return;
    }
    focus.use (focus.choose (now, pick), pick);
    // The longest window makes a chord wait longest. Bent up, it needs that. Bent down or by a little, it hardly gains from it.
    const int64_t since = opening == Attacks::none ? lens().size : now - opening;
    const int most = focus.now() == Lens::count - 1 && speed < 1.2f ? 1 : Lens::usual[focus.now()];
    look = 0;
    while (look < most && lens().ahead[(size_t) look + 1] * 2 <= since)
        ++look;
}

void Spectral::advance (const History& h, const Attacks& attacks, int64_t now, int64_t need, const float* speed, int known) noexcept
{
    if (copying)
    {
        if (open && copied >= copyEnd)
        {
            const int64_t pick = studio ? attacks.next (heard) : Attacks::none;
            if (pick != Attacks::none)
            {
                // Bending down, the next pick is due before the recording gets there.
                const double due = dueAt (pick, now, speed, known);
                if (due < (double) copyEnd + scaled (160))
                {
                    startNote (h, attacks, now, pick, due, speed[std::clamp ((int) stepsToCover (due - position, speed, known), 0, std::max (0, known - 1))]);
                    return;
                }
            }
            open = studio ? playOn (now, need, pick, speed, known) : keepUp (h, now, need, speed[0]);
            eased = eased || (studio && open);
            if (! open && ! studio && copied > copyEnd)
                endEarly();     // some of it has been put down already
            else if (! open)
            {
                // The longer it has been playing, the longer it may take to fade, but not into the next pick,
                // and in Live not past what has been played.
                const int64_t slowest = studio ? std::min<int64_t> ((copyEnd - noteAt) / 3, (int64_t) (0.030 * rate)) : liveTail();
                const int64_t room = studio ? (pick == Attacks::none ? slowest : pick - scaled (48) - (copyEnd + hearing)) : noteAt + (now - note) + 1 - copyEnd;
                tail = (int) std::max<int64_t> (scaled (24), std::min (slowest, room));
            }
        }
        copyNote (h, now);
        if (open || copied < copyEnd + tail)
            return;
        // The strings are ringing. Hand over to the frames.
        copying = false;
        lead = studio ? (double) (copyEnd + hearing) - clockAt (copyEnd, now, speed, known) : 0.0;
        const int64_t ringing = note + (copyEnd - noteAt);
        if (studio)
            focus.use (lensThen (h, attacks, ringing, opening, now, speed[0]), opening);
        else
            aim (h, opening, now, speed[0]);
        last = &lens();
        lastLook = look;
        const int64_t centre = std::min (ringing, now - lookAhead()), pick = attacks.next (heard);
        view (h, lens(), look, centre, pick == Attacks::none || pick <= centre ? INT64_MAX / 4 : pick, previous);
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
        aim (h, attacks.last (now), now, thenSpeed);
        // The older lens has to see this frame too, one step earlier.
        centre = now - std::max<int64_t> (lookAhead(), last->ahead[(size_t) lastLook] - (nextCentre - previousCentre)) - (int64_t) hang;
    }

    int64_t end = INT64_MAX / 4;
    const int64_t pick = attacks.next (note == Attacks::none ? centre - longest : heard);
    double due = 0.0;
    if (pick != Attacks::none && (studio || pick <= now))
    {
        due = dueAt (pick, now, speed, known);
        if (studio && pick <= centre)
        {
            startNote (h, attacks, now, pick, due, thenSpeed);
            return;
        }
        end = pick;
    }
    // Played faster or slower than it was made, the recording ended ahead of its proper time or behind it.
    if (studio && eased)
    {
        // Make that up little by little.
        const double left = std::max (0.0, 1.0 - (double) (nextCentre - copyEnd) / (0.25 * rate * (double) thenSpeed));
        centre = std::min (centre + (int64_t) std::llround (lead * left), now - lookAhead());
    }
    else if (studio && note != Attacks::none)
        centre = std::max (centre, std::min (copyEnd + note - noteAt, now - lookAhead()));   // wait for the clock to catch up, instead of going back
    if (end == pick)
    {
        // A frame ends where the next pick begins, and bending up, that comes sooner than the pick may be heard. So look at a
        // moment that is as far from the pick as this frame has to reach, or there would be silence in between.
        const double reach = std::min (due - (double) nextCentre, 2.0 * hopFor (lens(), thenSpeed));
        if (reach > 0.0)
            centre = std::min (centre, std::max (pick - (int64_t) (0.002 * rate) - (int64_t) std::ceil (reach), note == Attacks::none ? centre - longest : std::min (centre, copyEnd + note - noteAt)));
    }
    if (studio)
    {
        const int64_t mine = attacks.last (centre);
        focus.use (lensThen (h, attacks, centre, mine, now, thenSpeed), mine);
    }
    addFrame (h, attacks, now, centre, end, thenSpeed);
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

void Spectral::addFrame (const History& h, const Attacks& attacks, int64_t now, int64_t centre, int64_t end, float speed) noexcept
{
    const auto& l = lens();
    const int bins = l.bins, size = l.size;
    const int64_t step = nextCentre - previousCentre;
    if (channels == 1 && &l == last && look == lastLook)
    {
        // One channel leaves room for both moments in a single transform.
        const int ease = (int) (0.002 * rate);
        l.cut (h.channel[0], look, centre, noteStart(), end, ease, workRe.data());
        l.cut (h.channel[0], look, centre - step, noteStart(), end, ease, workIm.data());
        l.transform (workRe.data(), workIm.data(), now2.re[0].data(), now2.im[0].data(), now1.re[0].data(), now1.im[0].data());
    }
    else
    {
        view (h, l, look, centre, end, now2);
        view (h, *last, lastLook, centre - step, end, now1);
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
    int back = opening == Attacks::none ? backFor (l, speed) : (int) std::clamp<int64_t> (centre - noteStart(), 24, backFor (l, speed));
    if (&l != last && nextCentre - finished > 24)
        back = (int) std::min<int64_t> (back, nextCentre - finished);   // a longer lens has to fade in where the shorter one left off
    const int ahead = lookAhead(), before = size - ahead;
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

    written = std::max (written, nextCentre + on);
    std::swap (previous, next);
    last = &l;
    lastLook = look;
    hearing = centre - nextCentre;
    previousCentre = nextCentre;
    const int hop = hopFor (l, speed);
    nextCentre += hop;
    // Leave the next frame the room it will want, which Studio can tell already.
    const int coming = studio ? lensThen (h, attacks, centre + (int64_t) ((float) hop / std::max (0.1f, speed)), focus.since(), now, speed) : focus.now();
    finished = std::max (finished, nextCentre - backFor (lenses[(size_t) coming], speed));
}

void Spectral::process (const History& h, const Attacks& attacks, int64_t first, const float* speeds, int count, int known, float* const* out) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const int64_t now = first + i;
        const float speed = speeds[i];
        sweep (48);
        focus.listen (h, attacks, lenses, now);
        if (! studio && (i & 7) == 0)
        {
            // What was playing goes on until the pick is due.
            pending = attacks.next (note == Attacks::none ? now - longest : heard);
            if (pending != Attacks::none && pending <= now)
                if (const double due = dueAt (pending, now, &speeds[i], 1); due < (double) settled + softness() + 8.0 * speed + 2.0)
                    startNote (h, attacks, now, pending, due, speed);
            if (copying && speed > 1.0f && copied < copyEnd)
            {
                // The pedal went up while the start of a note was still coming in: there won't be as much of it as was meant.
                copyNote (h, now);
                if (copied < copyEnd && (double) (copied - Sinc::reach (speed) - softness() - scaled (20)) < position)
                    copyEnd = std::max (noteAt, (int64_t) std::floor (position) + Sinc::reach (speed) + 2);
            }
        }
        const int64_t need = (int64_t) std::floor (position) + Sinc::reach (speed) + 2;
        for (int guard = 0; finished < need && guard < 200; ++guard)
            advance (h, attacks, now, need, speeds + i, known - i);
        // Frames come in a bunch when a pick has just played. Studio can make them a little early, one at a time.
        if (studio && now % (longest / 128) == 0 && finished < need + (int64_t) (0.008 * rate * (double) speed))
            advance (h, attacks, now, need, speeds + i, known - i);
        settle (std::min (finished, need));
        // Never read past what is finished, however the pedal was stamped.
        position = std::min (position, (double) (settled - Sinc::reach (speed) - 1));

        float v[2] = {};
        sinc.read (done, channels, position, speed, v);
        if (! studio)
        {
            // While strings ring, Live runs a little behind. When you damp them, don't let that show: never be much
            // louder than you are now, and stop when you have stopped. The beating of a chord does neither.
            const float then = h.level[(int64_t) position + hearing] + 1.0e-20f;
            const float wish = std::min (1.0f, std::sqrt (2.5f * h.level[now] / then)) * std::min (1.0f, 250.0f * h.lately[now] / then);
            gate += closing * (wish - gate);
            v[0] *= gate;
            v[1] *= gate;
        }
        for (int c = 0; c < channels; ++c)
            out[c][i] = v[c];
        position += speed;
    }
}
} // namespace pitchy
