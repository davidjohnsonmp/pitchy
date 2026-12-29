// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Decides which lens suits each moment: a short one for a fast line up the neck, a long one for a chord.
//
// The test is to look twice, a few milliseconds apart. Through the right lens every partial has
// simply kept turning. Through one that is too short, neighbours run together and beat. Through
// one that is too long, a note that has already changed is still in view. Either way part of the
// sound fails to carry on, and that part is what the lens would cost.
#pragma once

#include "Attacks.h"
#include "Lens.h"

namespace pitchy
{
class Focus
{
public:
    void prepare (double sampleRate, int longest);

    // `shortest` is the first lens it may use.
    void reset (int64_t now, bool inStudio, int shortest);

    // Call for every sample. It does a little of the work each time, so that no one block gets all of it.
    void listen (const History&, const Attacks&, const Lenses&, int64_t now) noexcept;

    // The lens for a frame centred here, in the note that starts at `pick`.
    int choose (int64_t centre, int64_t pick) const noexcept { return studio ? chooseLooking (centre, pick) : chooseLive (pick); }
    void use (int lens, int64_t pick) noexcept
    {
        inUse = lens;
        inUseSince = pick;
    }
    int now() const noexcept { return inUse; }
    int shortestAllowed() const noexcept { return shortest; }
    int64_t since() const noexcept { return inUseSince; }   // the pick of the note it was chosen for

private:
    static constexpr int remembered = 256;
    static constexpr int64_t unheard = Attacks::none - 1;   // no verdict to speak of
    using Costs = std::array<float, Lens::count>;

    int chooseLooking (int64_t centre, int64_t pick) const noexcept;
    int chooseLive (int64_t pick) const noexcept;
    float cost (const History&, const Lens&, int look, int64_t centre, int apart, int64_t from, int64_t end) noexcept;
    int apartFor (const Lens&, int64_t turn) const noexcept;
    void conclude (int64_t pick, int64_t centre) noexcept;
    int ms (double t) const noexcept { return (int) (t * 0.001 * rate); }

    double rate = 48000.0;
    bool studio = true;
    int longest = 8192, grid = 256, shortest = 0;

    int64_t judged = 0;             // verdicts so far, one for every `grid` samples
    int lensNext = 0, rest = 0;     // which lens the coming verdict still needs, and when to go on
    Costs coming {};
    std::array<Costs, remembered> costs {}, habits {};
    std::array<int64_t, remembered> picks {};

    // How each lens has done since the note began.
    Costs habit {};
    int64_t habitPick = unheard;
    int habitLength = 0;
    float settling = 0.05f;

    int inUse = Lens::count - 1;
    int64_t inUseSince = unheard;

    Spectrum first, second;
    std::vector<float> a, b;
};
} // namespace pitchy
