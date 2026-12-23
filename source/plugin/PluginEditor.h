// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <deque>

// The typeface, shared by every open window.
struct Faces
{
    Faces();
    juce::Typeface::Ptr regular, bold;
};

// The look: black on white, square boxes, and nothing else. The same family as Noise Suppression.
class Look final : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override {}
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
};

// A box with a heading and a list to pick one thing from. Several boxes can share one
// parameter, each with its own stretch of the choices.
class Choices final : public juce::Component
{
public:
    Choices (juce::AudioProcessorValueTreeState&, const char* id, juce::String title, const juce::StringArray& names, int firstIndex);

    static constexpr int rowHeight = 28, heading = 44, foot = 10;
    static int heightFor (int rows) { return heading + rows * rowHeight + foot; }
    void paint (juce::Graphics&) override;
    void resized() override;
    void setRowTooltips (const juce::StringArray&);

private:
    class Row final : public juce::Button
    {
    public:
        Row (Choices&, const juce::String& name);
        void paintButton (juce::Graphics&, bool over, bool down) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        Choices& owner;
    };
    void show (int index);
    void step (Row&, int by);

    juce::String title;
    int first;
    juce::OwnedArray<Row> rows;
    juce::ParameterAttachment attachment;
};

// The pedal, and the line it draws. Up is higher and down is lower, whichever way a setting
// bends. Drag anywhere in the box; double-click the number to type; Option-click for toe up.
class Pedal final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Pedal (juce::AudioProcessorValueTreeState&);
    ~Pedal() override;

    void tick();
    void follow (float position) { if (! juce::approximatelyEqual (pedal, position)) { pedal = position; repaint(); } }
    void setBypassed (bool b) { if (bypassed != b) { bypassed = b; repaint(); } }
    void setMessage (const juce::String& m) { if (message != m) { message = m; repaint(); } }
    const juce::String& note() const noexcept { return message; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }
    bool keyPressed (const juce::KeyPress&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    void startTyping();
    juce::TextEditor* typing() const noexcept { return entry.get(); }
    float position() const noexcept { return pedal; }
    juce::Point<float> thumb() const;

private:
    const pitchy::Setting& setting() const noexcept { return pitchy::settings[(size_t) index]; }
    bool isLevel() const noexcept { return setting().group == pitchy::Group::detune; }
    float heightOf (float value) const;     // where a bend, or a level, sits in the box
    float valueAt (float position) const;   // semitones, or 0 to 1 for Detune
    void finishTyping (bool keep);
    juce::Rectangle<float> numberArea() const;

    static constexpr int length = 200;
    juce::ParameterAttachment pedalAttachment, settingAttachment;
    float pedal = 0.0f, dragFrom = 0.0f;
    int index = 1;
    bool dragging = false, bypassed = false;
    juce::String message;
    std::deque<float> line;                 // oldest first
    float drawn = 0.0f;
    std::unique_ptr<juce::TextEditor> entry;
};

class Panel final : public juce::Component, private juce::Timer
{
public:
    explicit Panel (Processor&);
    ~Panel() override;

    static constexpr int width = 1000, height = 568;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    Pedal& treadle() noexcept { return pedal; }

private:
    void timerCallback() override { refresh(); }
    void markTiming (bool isStudio);

    Processor& processor;
    juce::SharedResourcePointer<Faces> faces;
    Look look;
    Choices bend, harmony, detune, sound;
    Pedal pedal;
    juce::TextButton live { "Live" }, studio { "Studio" }, bypass { "Bypass" };
    juce::ParameterAttachment timing;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    int noteTicks = 0, olderTicks = 0;
    juce::TooltipWindow tips;
};

class Editor final : public juce::AudioProcessorEditor
{
public:
    explicit Editor (Processor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    Panel& content() noexcept { return panel; }

private:
    Processor& owner;
    Panel panel;
    juce::ComponentBoundsConstrainer limits;
};
