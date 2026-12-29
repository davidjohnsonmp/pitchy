// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Works out where the pedal was at every sample from the little a host says about it.
//
// Hosts don't send an automation line. They send where the pedal is at the start of each block, and some
// cut a block short where the line has a corner. Studio runs a tenth of a second behind, so it can wait
// for the positions that follow and put the line back together: straight between points, with each corner
// where the lines on either side of it meet, and jumps as jumps.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pitchy
{
// How well a host has been seen to pass the line on.
enum class Told
{
    unknown,        // nothing has moved in a way that would show it
    onceABlock,     // it says where the pedal is when a block starts, and no more
    exactly         // it cuts blocks where the line turns, or sends the line itself
};

class PedalLine
{
public:
    void prepare (double sampleRate)
    {
        jump = std::max (1, (int) (0.0003 * sampleRate));
        reset();
    }
    void reset() noexcept { count = block = seen = 0; }
    bool empty() const noexcept { return count == 0; }

    // The pedal is here at this sample. `straight` if the host said it got here in a straight line.
    // `draw (sample, position)` is then called for every sample that this settles, or settles better than before.
    template <typename Draw>
    void add (int64_t at, float position, bool straight, Draw&& draw)
    {
        auto& newest = points[kept - 1];
        if (count > 0 && at <= newest.at)
        {
            // Two positions at one moment: a jump. Come from the first, go on from the second.
            if (std::abs (position - newest.position) > 1.0e-4f)
            {
                newest.position = position;
                newest.jumped = true;
            }
            return;
        }
        if (count > 0)
            block = (int) std::max<int64_t> (block, at - newest.at);
        for (int i = 0; i + 1 < kept; ++i)
            points[i] = points[i + 1];
        points[kept - 1] = { at, position, straight, false, position };
        count = std::min (count + 1, kept);
        if (count >= 3)
        {
            weigh();
            join (kept - 3, true, draw);
        }
        if (count >= 2)
            join (kept - 2, false, draw);
    }

    // The host has said when, to the sample.
    void sent() noexcept { seen = sure; }
    // Hosts cut blocks for other reasons too, such as the end of a cycle, so once isn't enough to go by.
    Told told() const noexcept { return seen >= enough ? Told::exactly : (seen <= -enough ? Told::onceABlock : Told::unknown); }

    float latest() const noexcept { return points[kept - 1].position; }
    int64_t newestAt() const noexcept { return points[kept - 1].at; }
    // Nothing before this will change any more.
    int64_t settledTo() const noexcept { return count >= 3 ? points[kept - 2].at : INT64_MIN / 4; }

private:
    struct Point
    {
        int64_t at = 0;
        float position = 0.0f;      // from here on
        bool straight = false;      // the way here from the point before is known
        bool jumped = false;
        float arrived = 0.0f;       // and where the line was when it got here, if it jumped
    };
    static constexpr int kept = 4, enough = 2, sure = 4;
    static constexpr double still = 1.0e-4, turn = 2.0e-3;      // less than this is no movement, and no corner

    double slope (int i) const noexcept   // of the line from point i to the next
    {
        return (double) (points[i + 1].arrived - points[i].position) / (double) (points[i + 1].at - points[i].at);
    }

    // The line before and after a piece, where it is known.
    struct Around { double before, after; };
    Around around (int i) const noexcept { return { kept - count < i ? slope (i - 1) : 0.0, points[i + 1].jumped ? 0.0 : slope (i + 1) }; }

    // Where in the piece from point i the line turns, if it does so once and somewhere inside. Less than 0 if not.
    double cornerIn (int i, Around w) const noexcept
    {
        const double length = (double) (points[i + 1].at - points[i].at), travel = points[i + 1].arrived - points[i].position;
        if (std::abs (w.before - w.after) < 1.0e-9)
            return -1.0;
        const double corner = (travel - w.after * length) / (w.before - w.after);
        return corner > 0.0 && corner < length ? corner : -1.0;
    }
    bool isJump (int i, Around w) const noexcept
    {
        const double length = (double) (points[i + 1].at - points[i].at);
        return std::abs (w.before * length) < still && std::abs (w.after * length) < still && std::abs (points[i + 1].arrived - points[i].position) > 0.04f;
    }

    // Learns from the piece before the newest how much this host lets on.
    void weigh() noexcept
    {
        constexpr int i = kept - 3;
        const auto w = around (i);
        const double length = (double) (points[i + 1].at - points[i].at), mid = slope (i);
        if (length < block)
        {
            // It was cut short. Did the line turn right there?
            if (points[i + 1].jumped || isJump (i, w) || std::abs (mid - w.after) * std::min (length, (double) (points[i + 2].at - points[i + 1].at)) > turn)
                seen = std::min (seen + 1, sure);
            return;
        }
        const double corner = cornerIn (i, w);
        const bool inside = corner > 0.05 * length && corner < 0.95 * length && std::abs (mid - w.before) * length > turn && std::abs (mid - w.after) * length > turn;
        if (inside || isJump (i, w))
            seen = std::max (seen - 1, -sure);
    }

    // Draws from point i to the next. With `settled`, the point after that is known as well.
    template <typename Draw>
    void join (int i, bool settled, Draw&& draw) const
    {
        const auto& a = points[i];
        const auto& b = points[i + 1];
        const double length = (double) (b.at - a.at), from = a.position, to = b.arrived;
        const auto line = [&] (int64_t first, int64_t last, double x, double y, double t0, double t1)
        {
            for (int64_t t = first; t < last; ++t)
                draw (t, (float) std::clamp (x + (y - x) * ((double) t - t0) / (t1 - t0), 0.0, 1.0));
        };
        const double start = (double) a.at, end = (double) b.at;
        if (settled && ! b.straight)
        {
            const auto w = around (i);
            if (isJump (i, w))
            {
                // It stood still, moved, and stood still again. If the host cuts blocks, it did so for the jump, or the
                // jump falls on the end of this one. If not, the jump could be anywhere in it, so take the middle.
                const double middle = length < block || told() == Told::exactly ? end : start + 0.5 * length;
                const double t0 = std::max (start, middle - jump), t1 = std::min (end, middle + jump);
                line (a.at, (int64_t) std::ceil (t0), from, from, 0.0, 1.0);
                line ((int64_t) std::ceil (t0), (int64_t) std::ceil (t1), from, to, t0, std::max (t0 + 1.0, t1));
                line ((int64_t) std::ceil (t1), b.at, to, to, 0.0, 1.0);
                return;
            }
            // One corner in between, which may be a peak: carry on as before, until it meets what comes after.
            if (const double corner = cornerIn (i, w); corner > 0.0 && told() != Told::exactly)
            {
                const double at = start + corner, height = from + w.before * corner;
                const auto split = (int64_t) std::ceil (at);
                line (a.at, split, from, height, start, at);
                line (split, b.at, height, to, at, end);
                return;
            }
        }
        line (a.at, b.at, from, to, start, end);
    }

    Point points[kept];
    int count = 0, jump = 14;
    int block = 0;      // the longest wait between two points so far, which is a whole block
    int seen = 0;       // of the host: more than 0 if it cuts blocks where the line turns, less if the line turns within them
};
} // namespace pitchy
