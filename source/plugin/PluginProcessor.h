// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Engine.h"
#include "ExactAutomation.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

namespace ids
{
inline constexpr auto pedal = "pedal";
inline constexpr auto setting = "setting";
inline constexpr auto sound = "sound";
inline constexpr auto timing = "timing";
inline constexpr auto bypass = "bypass";
inline constexpr auto exact = "exact";
} // namespace ids

// The pedal's position in words: "+7.0 semitones", or "58%" for Detune, where it sets a level.
juce::String describePedal (int setting, float pedal);
// Where the pedal would be on the nearest whole semitone.
float exactPedal (int setting, float pedal);
// And back again. Understands semitones and, with a % sign, the position itself.
float parsePedal (int setting, const juce::String& text, float otherwise);

class Processor final : public juce::AudioProcessor,
                        public ExactAutomation,
                        private juce::AudioProcessorValueTreeState::Listener,
                        private juce::AudioProcessorParameter::Listener,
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

    void automated (const juce::AudioProcessorParameter&, int at, int over, float from, float to) override;

    // Playback is running, and the host has just moved the pedal.
    bool isPedalAutomated() const noexcept;
    // Where the pedal is on a ramp that is under way, or less than 0. The parameter is at the ramp's end by then.
    float positionOnRamp() const noexcept { return onRamp.load (std::memory_order_relaxed); }
    // Where the line is flat, the nearest semitone sounds. What was set by hand in the window sounds as it was set.
    bool isExact() const noexcept { return exact->load (std::memory_order_relaxed) > 0.5f && ! movedByHand.load (std::memory_order_relaxed); }
    // How well the host has been seen to pass a drawn line on, and how far apart it says where the line is, in samples.
    pitchy::Told lineIsTold() const noexcept { return told.load (std::memory_order_relaxed); }
    // How late Live follows a drawn line, at most, in milliseconds. With the small buffers of a track that you play through, that is next to nothing.
    double lateInLive() const noexcept { return 1500.0 * lately.load (std::memory_order_relaxed) / juce::jmax (1.0, rate.load (std::memory_order_relaxed)); }
    // What the host has said about the pedal lately, move by move. For finding out why a drawn line isn't followed.
    juce::String automationReport() const;

    std::atomic<float> windowScale { 1.0f };
    std::atomic<bool> cameFromLive { false };   // a project from 1.0 has just been moved to Studio, and nobody has been told
    std::atomic<int> notesClosed { 0 };         // which of the window's warnings have been read and closed, a bit for each

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void render (juce::AudioBuffer<float>&, bool forceBypass);
    void addEvents (pitchy::Controls&, int blockLength);
    void parameterChanged (const juce::String&, float) override;
    void parameterValueChanged (int, float) override;           // of the pedal alone
    void parameterGestureChanged (int, bool starting) override;
    void handleAsyncUpdate() override;

    std::atomic<int> settingNow { 1 };   // before `state`, whose pedal describes itself with it
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* pedal = nullptr;
    std::atomic<float>* setting = nullptr;
    std::atomic<float>* sound = nullptr;
    std::atomic<float>* timing = nullptr;
    std::atomic<float>* bypass = nullptr;
    std::atomic<float>* exact = nullptr;
    juce::AudioParameterBool* bypassParameter = nullptr;

    pitchy::Engine engine;

    // What the host has said about the coming block, in the order it said it, and the same made ready for the engine.
    enum What { movesPedal, picksSetting, picksSound, bypasses, whats };
    std::array<juce::RangedAudioParameter*, whats> automatable {};
    struct Event
    {
        What what = movesPedal;
        int at = 0, over = 0;
        float from = 0.0f, to = 0.0f;   // as the parameter counts, rather than from 0 to 1
    };
    static constexpr int mostEvents = 256;
    std::array<Event, mostEvents> events;
    std::array<pitchy::PedalMove, mostEvents> moves;
    std::array<pitchy::Switch, mostEvents> switches;
    std::atomic<int> eventCount { 0 };
    pitchy::PedalMove unfinished;       // a ramp that runs on into the next block
    std::atomic<float> onRamp { -1.0f };

    std::atomic<bool> held { false }, movedByHand { false }, playing { false };
    std::atomic<juce::uint32> lastAutomated { 0 };
    std::atomic<pitchy::Told> told { pitchy::Told::unknown };

    // The last few times that the pedal moved. The audio thread writes them down, and the report reads them.
    struct Heard
    {
        double time = 0.0;              // of the block's start, in seconds, by the host's clock
        int length = 0, before = 0;     // of this block and the one before it
        float from = 0.0f, to = 0.0f;
        int events = 0, at = 0, over = 0;   // sent for a moment in the block: how many, and the first of them
    };
    void takeDown (const pitchy::Controls&, int length, double time);
    static constexpr juce::uint32 mostHeard = 400;
    std::array<Heard, mostHeard> heard;
    std::atomic<juce::uint32> heardCount { 0 }, blockCount { 0 }, shortCount { 0 };
    std::atomic<int> longest { 0 }, lately { 0 };   // the longest block so far, and in the last half a second or so
    std::atomic<double> rate { 48000.0 };
    int lastLength = 0, half = 0, halfLongest = 0;
    float lastPedal = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Processor)
};
