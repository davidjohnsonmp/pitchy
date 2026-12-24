// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// All JUCE says about automation is where a parameter is when a block starts. A host that uses Audio
// Units can say more: which sample a change falls on, or how a ramp runs. JUCE's wrapper drops the
// first and ignores the second. cmake/juce-automation.patch has it pass both on through this.
#pragma once

namespace juce
{
class AudioProcessorParameter;
}

struct ExactAutomation
{
    virtual ~ExactAutomation() = default;

    // Called on the audio thread, ahead of the block it is about and just before the parameter changes.
    // `at` counts samples from the start of that block, and is less than 0 for a ramp already under way.
    // `over` is how long the ramp is, or 0 for a jump. Values go from 0 to 1.
    virtual void automated (const juce::AudioProcessorParameter&, int at, int over, float from, float to) = 0;
};
