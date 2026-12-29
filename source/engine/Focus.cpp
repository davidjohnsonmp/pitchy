// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Focus.h"

namespace pitchy
{
namespace
{
// Being a size too short does more harm than being a size too long. Two notes that ring together show it late: it takes
// a long lens a tenth of a second to fill. Live would have to wait for that, so it doesn't lean that way as much.
constexpr float shortPenalty[Lens::count] = { 6.5536f, 4.096f, 2.56f, 1.6f, 1.0f };
constexpr float shortPenaltyLive[Lens::count] = { 2.0736f, 1.728f, 1.44f, 1.2f, 1.0f };
constexpr float floorCost = 0.003f;
} // namespace

void Focus::prepare (double sampleRate, int longestSize)
{
    rate = sampleRate;
    longest = longestSize;
    grid = longest / 32;
    settling = 1.0f - (float) std::exp (-(double) grid / (0.1 * rate));
    first.prepare (longest);
    second.prepare (longest);
    a.assign ((size_t) longest, 0.0f);
    b.assign ((size_t) longest, 0.0f);
    reset (0, true, 0);
}

void Focus::reset (int64_t now, bool inStudio, int shortestLens)
{
    studio = inStudio;
    shortest = shortestLens;
    // Studio starts a little way back, to have an opinion by the time the first frame is due.
    judged = studio ? std::max<int64_t> (0, (now - longest) / grid) : now / grid + 1;
    lensNext = rest = 0;
    picks.fill (unheard);
    habitPick = unheard;
    habitLength = 0;
    use (Lens::count - 1, unheard);
}

// How far apart the two looks are. It changes from one verdict to the next, because two cycles
// that happen to fit exactly in between would hide that a lens is too short.
int Focus::apartFor (const Lens& lens, int64_t turn) const noexcept
{
    constexpr float spread[3] = { 1.0f, 0.81f, 0.64f };
    return std::max (2, (int) ((float) std::min (lens.size / 4, longest / 8) * spread[turn % 3]));
}

float Focus::cost (const History& h, const Lens& lens, int look, int64_t centre, int apart, int64_t from, int64_t end) noexcept
{
    // Both looks lose the same part of the window, or the window itself would seem to have changed.
    lens.cut (h.bright, look, centre - apart / 2, from, end - apart, ms (2.0), a.data());
    lens.cut (h.bright, look, centre + apart / 2, from + apart, end, ms (2.0), b.data());
    float* const xr = first.re[0].data();
    float* const xi = first.im[0].data();
    float* const yr = second.re[0].data();
    float* const yi = second.im[0].data();
    lens.transform (a.data(), b.data(), xr, xi, yr, yi);

    // One partial at a time, from dip to dip: how much of the second look is the first one turned?
    float kept = 1.0e-20f, all = 1.0e-20f, re = 0.0f, im = 0.0f, xx = 0.0f, yy = 0.0f;
    float before = 0.0f, here = xr[1] * xr[1] + xi[1] * xi[1] + yr[1] * yr[1] + yi[1] * yi[1];
    for (int k = 1; k < lens.bins - 1; ++k)
    {
        const float x = xr[k] * xr[k] + xi[k] * xi[k], y = yr[k] * yr[k] + yi[k] * yi[k];
        re += xr[k] * yr[k] + xi[k] * yi[k];
        im += xr[k] * yi[k] - xi[k] * yr[k];
        xx += x;
        yy += y;
        const float after = xr[k + 1] * xr[k + 1] + xi[k + 1] * xi[k + 1] + yr[k + 1] * yr[k + 1] + yi[k + 1] * yi[k + 1];
        if ((here < before && here <= after) || k == lens.bins - 2)
        {
            kept += std::sqrt (re * re + im * im);
            all += std::sqrt (xx * yy);
            re = im = xx = yy = 0.0f;
        }
        before = here;
        here = after;
    }
    const float lost = std::max (0.0f, 1.0f - kept / all);
    // Between two notes every lens looks bad. Don't let such a moment outvote the notes themselves.
    return lost / (lost + 0.03f);
}

void Focus::listen (const History& h, const Attacks& attacks, const Lenses& lenses, int64_t now) noexcept
{
    if (--rest > 0)
        return;
    const auto& lens = lenses[(size_t) lensNext];
    int64_t pick, centre;
    if (studio)
    {
        centre = judged * grid;
        if (centre + longest / 4 + longest / 16 + 1 > now)
            return;
        pick = attacks.last (centre);
        const int64_t next = attacks.next (centre);
        const int64_t from = pick == Attacks::none ? pick : pick + std::min<int64_t> (ms (20.0), std::max<int64_t> (ms (5.0), centre - pick));
        coming[(size_t) lensNext] = h.level[centre] > 1.0e-10f
            ? cost (h, lens, Lens::studioLook, centre, apartFor (lens, judged), from, next == Attacks::none ? INT64_MAX / 4 : next) : 0.0f;
    }
    else
    {
        // Nothing later than now, and nothing at all while the pick is still sounding.
        centre = judged * grid;
        if (centre > now)
            return;
        pick = attacks.last (centre);
        if (h.level[centre] <= 1.0e-10f || (pick != Attacks::none && centre - pick <= ms (14.0)))
            pick = unheard;
        else
        {
            const int apart = apartFor (lens, judged);
            const int look = Lens::usual[lensNext];
            coming[(size_t) lensNext] = cost (h, lens, look, centre - lens.ahead[(size_t) look] - std::min (lens.size / 4, longest / 8) / 2 - 1,
                                              apart, pick == Attacks::none ? pick : pick + ms (8.0), INT64_MAX / 4);
        }
    }
    // Twice as fast as needed, to catch up after a change.
    rest = grid / (2 * Lens::count);
    if (++lensNext < Lens::count && pick != unheard)
        return;
    lensNext = 0;
    conclude (pick, centre);
}

void Focus::conclude (int64_t pick, int64_t centre) noexcept
{
    const auto i = (size_t) (judged % remembered);
    if (studio)
    {
        if (pick != habitPick)
        {
            habitPick = pick;
            habitLength = 0;
        }
        // The noise of the pick says nothing about the note.
        if (pick == Attacks::none || centre - pick > ms (10.0))
            ++habitLength;
        const float ease = std::max (settling, 1.0f / (float) std::max (1, habitLength));
        for (size_t s = 0; s < habit.size(); ++s)
            habit[s] = habitLength <= 1 ? coming[s] : habit[s] + ease * (coming[s] - habit[s]);
        habits[i] = habit;
    }
    costs[i] = coming;
    picks[i] = pick;
    ++judged;
}

// Studio: weigh what is heard for 50 ms either side, but only in the same note.
int Focus::chooseLooking (int64_t centre, int64_t pick) const noexcept
{
    constexpr int span = 10;
    const int64_t here = centre / grid, oldest = std::max<int64_t> (0, judged - remembered + 1);
    Costs sum {};
    float weight = 0.0f;
    int64_t latest = -1;
    for (int64_t k = std::max (oldest, here - span); k < judged && k <= here + 4 * span && (k <= here + span || weight <= 0.0f); ++k)
    {
        const auto i = (size_t) (k % remembered);
        if (picks[i] != pick || (pick != Attacks::none && k * grid - pick <= ms (10.0)))
            continue;
        const float w = std::max (0.1f, 1.0f - (float) std::abs (k - here) / (float) (span + 1));
        for (size_t s = 0; s < sum.size(); ++s)
            sum[s] += w * costs[i][s];
        weight += w;
        if (k <= here || latest < 0)
            latest = k;
    }
    if (weight <= 0.0f)
        return inUse;
    const auto& past = habits[(size_t) (latest % remembered)];
    int best = Lens::count - 1;
    float least = 1.0e9f;
    for (int s = shortest; s < Lens::count; ++s)
    {
        // Changing lenses in the middle of a note has to be worth it.
        const float change = inUseSince == pick ? 1.0f + 0.3f * (float) std::abs (s - inUse) : 1.0f;
        const float score = shortPenalty[s] * change * (sum[(size_t) s] / weight + past[(size_t) s] + floorCost);
        if (score < least)
        {
            least = score;
            best = s;
        }
    }
    return best;
}

// Live: go by the last 20 ms, and be slow to change your mind.
int Focus::chooseLive (int64_t pick) const noexcept
{
    Costs sum {};
    int heard = 0;
    for (int64_t k = judged - 1; k >= std::max<int64_t> (0, judged - 4); --k)
    {
        if (picks[(size_t) (k % remembered)] != pick)
            break;
        for (size_t s = 0; s < sum.size(); ++s)
        {
            float worst = 0.0f;
            for (int64_t j = k; j >= std::max<int64_t> (0, k - 2) && picks[(size_t) (j % remembered)] == pick; --j)
                worst = std::max (worst, costs[(size_t) (j % remembered)][s]);
            sum[s] += worst;
        }
        ++heard;
    }
    if (heard < 2)
        return std::max (shortest, inUse);
    int best = Lens::count - 1;
    float least = 1.0e9f;
    for (int s = shortest; s < Lens::count; ++s)
    {
        const float score = shortPenaltyLive[s] * (1.0f + 2.5f * (float) std::abs (s - inUse)) * (sum[(size_t) s] / (float) heard + floorCost);
        if (score < least)
        {
            least = score;
            best = s;
        }
    }
    return best;
}
} // namespace pitchy
