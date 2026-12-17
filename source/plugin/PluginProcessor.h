// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Engine.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace ids
{
inline constexpr auto pedal = "pedal";
inline constexpr auto setting = "setting";
inline constexpr auto sound = "sound";
inline constexpr auto timing = "timing";
inline constexpr auto bypass = "bypass";
} // namespace ids

// The pedal's position in words: "+7.0 semitones", or "58%" for Detune, where it sets a level.
juce::String describePedal (int setting, float pedal);
// And back again. Understands semitones and, with a % sign, the position itself.
float parsePedal (int setting, const juce::String& text, float otherwise);

class Processor final : public juce::AudioProcessor,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::AsyncUpdater
{
public:
    Processor();
    ~Processor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Pitchy"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.1; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParameter; }

    juce::AudioProcessorValueTreeState& parameters() noexcept { return state; }

    std::atomic<float> windowScale { 1.0f };

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void render (juce::AudioBuffer<float>&, bool forceBypass);
    void parameterChanged (const juce::String&, float) override;
    void handleAsyncUpdate() override;

    std::atomic<int> settingNow { 1 };   // before `state`, whose pedal describes itself with it
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* pedal = nullptr;
    std::atomic<float>* setting = nullptr;
    std::atomic<float>* sound = nullptr;
    std::atomic<float>* timing = nullptr;
    std::atomic<float>* bypass = nullptr;
    juce::AudioParameterBool* bypassParameter = nullptr;

    pitchy::Engine engine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
