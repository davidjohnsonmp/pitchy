// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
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
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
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

// A black band with something you ought to know, perhaps a button that sees to it, and a cross to close it.
class Notice final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Notice();
    void say (const juce::String& words, const juce::String& more, const juce::String& button);  // it goes away when there is nothing to say
    const juce::String& words() const noexcept { return text; }
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onButton, onClose;

private:
    struct Cross final : public juce::Button
    {
        Cross() : juce::Button ("Close") {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };
    juce::String text;
    juce::TextButton button;
    Cross cross;
};

// What the pen has drawn. It follows the pedal and takes corners the way a foot would. What is on the paper stays as
// it is: only the paper moves. So the line is kept as points with a slope each, at fixed moments, and never smoothed again.
class Trail final
{
public:
    struct Point
    {
        double age;             // in seconds
        float place, slope;     // of the pedal, 0 to 1, and per second
    };

    static constexpr double length = 5.0;                   // of paper, in seconds
    static constexpr int stages = 4;                        // of rounding. Four make a corner look alike on both sides
    static constexpr double pen = 0.033, late = stages * pen;   // how slow each is, and how far that leaves the pen behind

    void reset (float place);
    void advance (double seconds, float place);     // where the pedal has gone in that time
    bool still() const noexcept { return resting > length + 20.0 * pen; }   // and the whole line is level
    std::vector<Point> points() const;              // oldest first; the last is the pen itself

private:
    static constexpr double step = 0.0025, spacing = 0.025;
    struct Mark { float place, slope; };
    std::deque<Mark> marks;
    Mark mark() const noexcept { return { round[stages - 1], (round[stages - 2] - round[stages - 1]) / (float) pen }; }
    std::array<float, (size_t) stages> round {};
    float pedal = 0.0f;
    double spare = 0.0, resting = 0.0;
    int steps = 0;
};

// The pedal, and the line it draws. Up is higher and down is lower, whichever way a setting
// bends. Drag anywhere in the box; double-click the number to type; Option-click for toe up.
class Pedal final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Pedal (juce::AudioProcessorValueTreeState&);
    ~Pedal() override;

    void tick (double seconds);
    void follow (float position) { if (! juce::approximatelyEqual (pedal, position)) { pedal = position; repaint(); } }
    void setBypassed (bool b) { if (bypassed != b) { bypassed = b; repaint(); } }
    void setMessage (const juce::String& m) { if (message != m) { message = m; repaint(); } }
    void setExact (bool b) { if (exact != b) { exact = b; repaint(); } }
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
    float sounding() const { return exact && rested > 0.05 ? exactPedal (index, pedal) : pedal; }   // on the nearest semitone if that is what you hear
    juce::Point<float> thumb() const;
    juce::Path trail() const;               // the line, as it is drawn
    float trailSpeed() const;               // how fast it slides, in points a second

private:
    const pitchy::Setting& setting() const noexcept { return pitchy::settings[(size_t) index]; }
    bool isLevel() const noexcept { return setting().group == pitchy::Group::detune; }
    float heightOf (float value) const;     // where a bend, or a level, sits in the box
    float valueAt (float position) const;   // semitones, or 0 to 1 for Detune
    void finishTyping (bool keep);
    juce::Rectangle<float> numberArea() const;

    juce::ParameterAttachment pedalAttachment, settingAttachment;
    float pedal = 0.0f, dragFrom = 0.0f;
    int index = 1;
    bool dragging = false, bypassed = false, exact = false;
    double rested = 1.0;            // how long it hasn't moved, in seconds
    float lastPedal = 0.0f;
    juce::String message;
    Trail line;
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
    void mouseDown (const juce::MouseEvent&) override;
    void refresh (double seconds = 0.025);  // since the last time
    Pedal& treadle() noexcept { return pedal; }
    Notice& band() noexcept { return notice; }

private:
    void timerCallback() override;
    void frame (double now);
    void markTiming (bool isStudio);
    void useStudio();
    void warn (bool automated, double seconds);

    Processor& processor;
    juce::SharedResourcePointer<Faces> faces;
    Look look;
    Choices bend, harmony, detune, sound;
    Pedal pedal;
    Notice notice;
    juce::ToggleButton exactNotes { "Exact notes on flat parts" };
    juce::TextButton live { "Live" }, studio { "Studio" }, bypass { "Bypass" };
    juce::ParameterAttachment timing;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment, exactAttachment;
    enum Warning { none = 0, lateInLive = 1, toldRoughly = 2 };     // a bit each, for Processor::notesClosed
    Warning warning = none;
    double warnFor = 0.0, latest = 0.0;     // seconds left to show it, and how many milliseconds it speaks of
    double noteFor = 0.0, olderFor = 0.0, copiedFor = 0.0;  // seconds left to show a message
    double shown = 0.0;                     // when the last picture was made, by the screen's clock
    int missed = 0;
    juce::TooltipWindow tips;
    juce::VBlankAttachment screen;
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
