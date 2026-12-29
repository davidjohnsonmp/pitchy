// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginEditor.h"

#include "BinaryData.h"

namespace
{
const juce::Colour white { 0xffffffff };
const juce::Colour box { 0xfff4f4f4 };
const juce::Colour hover { 0xffe6e6e6 };
const juce::Colour rule { 0xffcfcfcf };
const juce::Colour black { 0xff000000 };
const juce::Colour grey { 0xff606060 };

juce::Font font (float size, bool bold = false)
{
    const juce::SharedResourcePointer<Faces> faces;
    return juce::Font (juce::FontOptions (bold ? faces->bold : faces->regular).withHeight (size));
}
juce::Font spaced (float size, bool bold, float tracking) { return font (size, bold).withExtraKerningFactor (tracking); }

// The face sits high in its line, so capitals and figures need a nudge to look centred.
float nudge (float size) { return size * 0.09f; }

void write (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> area, const juce::Font& f, juce::Justification j)
{
    g.setFont (f);
    g.drawText (t, area.translated (0.0f, nudge (f.getHeight())), j, false);
}

juce::String intervalName (float semitones)
{
    const int s = juce::roundToInt (std::abs (semitones));
    if (s == 0)
        return "your note";
    const char* name = "";
    switch (s)
    {
        case 2: name = "2nd"; break;
        case 3: name = "minor 3rd"; break;
        case 4: name = "3rd"; break;
        case 5: name = "4th"; break;
        case 7: name = "5th"; break;
        case 9: name = "6th"; break;
        case 10: name = "minor 7th"; break;
        case 12: name = "1 octave"; break;
        case 24: name = "2 octaves"; break;
        case 36: name = "3 octaves"; break;
        default: break;
    }
    return juce::String (name) + (semitones > 0.0f ? " up" : " down");
}

juce::StringArray briefs (pitchy::Group group)
{
    juce::StringArray names;
    for (const auto& s : pitchy::settings)
        if (s.group == group)
            names.add (s.brief);
    return names;
}
int firstOf (pitchy::Group group)
{
    for (int i = 0; i < pitchy::settingCount; ++i)
        if (pitchy::settings[(size_t) i].group == group)
            return i;
    return 0;
}
} // namespace

Faces::Faces()
    : regular (juce::Typeface::createSystemTypefaceFor (PitchyData::FaceRegular_ttf, PitchyData::FaceRegular_ttfSize)),
      bold (juce::Typeface::createSystemTypefaceFor (PitchyData::FaceBold_ttf, PitchyData::FaceBold_ttfSize))
{
}

// Look ----------------------------------------------------------------------

Look::Look()
{
    setColour (juce::TextEditor::textColourId, black);
    setColour (juce::TextEditor::highlightColourId, rule);
    setColour (juce::TextEditor::highlightedTextColourId, black);
    setColour (juce::CaretComponent::caretColourId, black);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto area = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();
    g.setColour (on ? black : (over || down ? (down ? rule : box) : white));
    g.fillRect (area);
    g.setColour (black);
    g.drawRect (area, 1.0f);
    if (b.hasKeyboardFocus (false))
    {
        g.setColour (on ? white : black);
        g.drawRect (area.reduced (4.0f), 1.0f);
    }
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setColour (b.getToggleState() ? white : black);
    write (g, b.getButtonText().toUpperCase(), b.getLocalBounds().toFloat(), spaced (13.5f, true, 0.05f), juce::Justification::centred);
}

// A square that is filled when it is on.
void Look::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const auto area = b.getLocalBounds().toFloat();
    const auto square = juce::Rectangle<float> (15.0f, 15.0f).withCentre ({ area.getX() + 9.0f, area.getCentreY() });
    g.setColour (over ? hover : white);
    g.fillRect (square);
    g.setColour (black);
    g.drawRect (square, 1.0f);
    if (b.getToggleState())
        g.fillRect (square.reduced (3.5f));
    write (g, b.getButtonText(), area.withTrimmedLeft (25.0f), font (15.5f), juce::Justification::centredLeft);
    if (b.hasKeyboardFocus (false))
        g.drawRect (area, 1.0f);
}

void Look::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor&)
{
    g.setColour (white);
    g.fillRect (0, 0, w, h);
    g.setColour (black);
    g.drawRect (0, 0, w, h);
}

juce::Rectangle<int> Look::getTooltipBounds (const juce::String& t, juce::Point<int> at, juce::Rectangle<int> parent)
{
    juce::GlyphArrangement glyphs;
    glyphs.addJustifiedText (font (16.0f), t, 0.0f, 0.0f, 250.0f, juce::Justification::left);
    const auto size = glyphs.getBoundingBox (0, -1, true).getSmallestIntegerContainer();
    return juce::Rectangle<int> (at.x + 12, at.y + 18, size.getWidth() + 22, size.getHeight() + 16).constrainedWithin (parent);
}

void Look::drawTooltip (juce::Graphics& g, const juce::String& t, int, int)
{
    g.fillAll (black);
    g.setColour (white);
    juce::GlyphArrangement glyphs;
    const auto f = font (16.0f);
    glyphs.addJustifiedText (f, t, 10.0f, 8.0f + f.getAscent(), 250.0f, juce::Justification::left);
    glyphs.draw (g);
}

// Choices -------------------------------------------------------------------

Choices::Row::Row (Choices& c, const juce::String& name) : juce::Button (name), owner (c)
{
    setWantsKeyboardFocus (true);
    setRadioGroupId (1, juce::dontSendNotification);
}

void Choices::Row::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat();
    const bool on = getToggleState();
    if (on || over)
    {
        g.setColour (on ? black : hover);
        g.fillRect (area);
    }
    g.setColour (on ? white : black);
    write (g, getName(), area.withTrimmedLeft (8.0f), font (16.5f), juce::Justification::centredLeft);
    if (hasKeyboardFocus (false))
        g.drawRect (area.reduced (3.0f), 1.0f);
}

bool Choices::Row::keyPressed (const juce::KeyPress& key)
{
    if (key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::downKey))
    {
        owner.step (*this, key.isKeyCode (juce::KeyPress::upKey) ? -1 : 1);
        return true;
    }
    return juce::Button::keyPressed (key);
}

Choices::Choices (juce::AudioProcessorValueTreeState& state, const char* id, juce::String t, const juce::StringArray& names, int firstIndex)
    : title (std::move (t)), first (firstIndex), attachment (*state.getParameter (id), [this] (float v) { show (juce::roundToInt (v)); })
{
    setTitle (title);
    setFocusContainerType (FocusContainerType::focusContainer);
    for (const auto& name : names)
    {
        auto* row = rows.add (new Row (*this, name));
        const int index = first + rows.size() - 1;
        row->setToggleable (true);      // so that VoiceOver says which one is chosen
        // VoiceOver switches a button that is on off again, so put the marks right whatever happened.
        row->onClick = [this, index]
        {
            attachment.setValueAsCompleteGesture ((float) index);
            show (index);
        };
        addAndMakeVisible (row);
    }
    attachment.sendInitialUpdate();
}

void Choices::show (int index)
{
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setToggleState (first + i == index, juce::dontSendNotification);
}

void Choices::step (Row& row, int by)
{
    if (auto* next = rows[rows.indexOf (&row) + by])
    {
        next->grabKeyboardFocus();
        next->onClick();
    }
}

void Choices::setRowTooltips (const juce::StringArray& t)
{
    for (int i = 0; i < juce::jmin (rows.size(), t.size()); ++i)
        rows[i]->setTooltip (t[i]);
}

void Choices::paint (juce::Graphics& g)
{
    g.fillAll (box);
    g.setColour (black);
    write (g, title, { 16.0f, 14.0f, (float) getWidth() - 32.0f, 22.0f }, font (17.0f, true), juce::Justification::centredLeft);
}

void Choices::resized()
{
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (8, heading + i * rowHeight, getWidth() - 16, rowHeight);
}

// Notice --------------------------------------------------------------------

Notice::Notice()
{
    addAndMakeVisible (button);
    addAndMakeVisible (cross);
    button.onClick = [this] { if (onButton) onButton(); };
    cross.onClick = [this] { if (onClose) onClose(); };
    cross.setTooltip ("Closes this for good, in this project.");
    for (juce::Button* b : { (juce::Button*) &button, (juce::Button*) &cross })
        b->setWantsKeyboardFocus (true);
    setVisible (false);
}

void Notice::say (const juce::String& words, const juce::String& more, const juce::String& name)
{
    if (text == words)
        return;
    text = words;
    setTooltip (more);
    button.setButtonText (name);
    button.setVisible (name.isNotEmpty());
    setVisible (words.isNotEmpty());
    if (words.isNotEmpty())
        juce::AccessibilityHandler::postAnnouncement (words + " " + more, juce::AccessibilityHandler::AnnouncementPriority::medium);
    resized();
    repaint();
}

void Notice::Cross::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat();
    const auto at = juce::Rectangle<float> (10.0f, 10.0f).withCentre (area.getCentre());
    g.setColour (over || hasKeyboardFocus (false) ? white : rule);
    g.drawLine ({ at.getTopLeft(), at.getBottomRight() }, 1.5f);
    g.drawLine ({ at.getBottomLeft(), at.getTopRight() }, 1.5f);
    if (hasKeyboardFocus (false))
        g.drawRect (area.reduced (4.0f), 1.0f);
}

void Notice::paint (juce::Graphics& g)
{
    g.fillAll (black);
    g.setColour (white);
    write (g, text, getLocalBounds().toFloat().withTrimmedLeft (12.0f).withRight ((float) (button.isVisible() ? button : (juce::Component&) cross).getX()), font (16.0f), juce::Justification::centredLeft);
}

void Notice::resized()
{
    auto area = getLocalBounds();
    cross.setBounds (area.removeFromRight (area.getHeight()));
    button.setBounds (area.removeFromRight (120).reduced (0, 4));
}

// Pedal ---------------------------------------------------------------------

namespace
{
constexpr float lineLeft = 18.0f, lineTop = 112.0f, lineFoot = 44.0f, labelWidth = 138.0f, thumbSize = 24.0f;
}

void Trail::reset (float place)
{
    pedal = place;
    round.fill (place);
    spare = 0.0;
    steps = 0;
    resting = 1.0e9;
    marks.assign ((size_t) std::ceil ((length + late) / spacing) + 2, { place, 0.0f });
}

void Trail::advance (double seconds, float place)
{
    seconds = juce::jlimit (0.0, length + late, seconds);
    resting = juce::approximatelyEqual (place, pedal) ? resting + seconds : 0.0;
    static const float follow = 1.0f - (float) std::exp (-step / pen);
    const int count = (int) ((spare + seconds) / step);
    for (int i = 1; i <= count; ++i)
    {
        float towards = pedal + (place - pedal) * (float) i / (float) count;
        for (auto& r : round)
            towards = r += follow * (towards - r);
        if (++steps * step >= spacing - 0.5 * step)
        {
            marks.pop_front();
            marks.push_back (mark());
            steps = 0;
        }
    }
    spare += seconds - count * step;
    pedal = place;
}

std::vector<Trail::Point> Trail::points() const
{
    std::vector<Point> all;
    all.reserve (marks.size() + 1);
    double age = spare + steps * step + spacing * (double) (marks.size() - 1);
    for (const auto& m : marks)
    {
        all.push_back ({ age, m.place, m.slope });
        age -= spacing;
    }
    if (steps > 0)
        all.push_back ({ spare, mark().place, mark().slope });
    return all;
}

Pedal::Pedal (juce::AudioProcessorValueTreeState& s)
    : pedalAttachment (*s.getParameter (ids::pedal), [this] (float v)
      {
          pedal = v;
          repaint();
          if (hasKeyboardFocus (false))
              if (auto* handler = getAccessibilityHandler())
                  handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
      }),
      settingAttachment (*s.getParameter (ids::setting), [this] (float v)
      {
          index = juce::jlimit (0, pitchy::settingCount - 1, juce::roundToInt (v));
          finishTyping (false);
          repaint();
      })
{
    setWantsKeyboardFocus (true);
    setTitle ("Pedal");
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    settingAttachment.sendInitialUpdate();
    pedalAttachment.sendInitialUpdate();
    line.reset (pedal);
}

Pedal::~Pedal() { entry.reset(); }

float Pedal::valueAt (float p) const { return isLevel() ? p : pitchy::moveFor (setting(), p).semitones; }

float Pedal::heightOf (float value) const
{
    const float top = lineTop, bottom = (float) getHeight() - lineFoot;
    const float low = isLevel() ? 0.0f : juce::jmin (0.0f, setting().toeUp, setting().toeDown), high = isLevel() ? 1.0f : juce::jmax (0.0f, setting().toeUp, setting().toeDown);
    return juce::jmap (juce::jlimit (low, high, value), low, high, bottom, top);
}

juce::Point<float> Pedal::thumb() const { return { (float) getWidth() - labelWidth - thumbSize * 0.5f, heightOf (valueAt (pedal)) }; }
juce::Rectangle<float> Pedal::numberArea() const { return { 18.0f, 14.0f, 330.0f, 48.0f }; }

void Pedal::tick (double seconds)
{
    rested = juce::approximatelyEqual (lastPedal, pedal) ? rested + seconds : 0.0;
    lastPedal = pedal;
    line.advance (seconds, pedal);
    if (! line.still())
        repaint();
}

float Pedal::trailSpeed() const { return (thumb().x - lineLeft) / (float) Trail::length; }

juce::Path Pedal::trail() const
{
    // The pen is late, and is drawn that much to the left, so that the line shows when you did what. The square covers the
    // piece in between. Each piece is a curve that depends on its own two ends only.
    const auto at = thumb();
    const float speed = trailSpeed(), up = heightOf (valueAt (0.0f)), down = heightOf (valueAt (1.0f));
    const auto points = line.points();
    juce::Path path;
    const auto piece = [&path] (juce::Point<float> a, float slopeA, juce::Point<float> b, float slopeB)
    {
        const float third = (b.x - a.x) / 3.0f;
        juce::Point<float> c { a.x + third, a.y + slopeA * third }, d { b.x - third, b.y - slopeB * third };
        if (b.x <= lineLeft)
            return;
        if (a.x < lineLeft)
        {
            // The paper ends within this piece. Keep the right-hand part of the same curve.
            const float cut = (lineLeft - a.x) / (b.x - a.x);
            const auto ab = a + (c - a) * cut, bc = c + (d - c) * cut, cd = d + (b - d) * cut, abc = ab + (bc - ab) * cut, bcd = bc + (cd - bc) * cut;
            a = abc + (bcd - abc) * cut;
            c = bcd;
            d = cd;
        }
        if (path.isEmpty())
            path.startNewSubPath (a);
        path.cubicTo (c, d, b);
    };
    const auto placeOf = [&] (const Trail::Point& p) { return juce::Point<float> { at.x - speed * (float) (p.age + Trail::late), up + (down - up) * p.place }; };
    const float slope = (down - up) / speed;
    for (size_t k = 0; k + 1 < points.size(); ++k)
        piece (placeOf (points[k]), slope * points[k].slope, placeOf (points[k + 1]), slope * points[k + 1].slope);
    const auto pen = placeOf (points.back());
    piece (pen, slope * points.back().slope, at, (at.y - pen.y) / (at.x - pen.x));
    return path;
}

void Pedal::paint (juce::Graphics& g)
{
    g.fillAll (box);
    if (hasKeyboardFocus (true) && entry == nullptr)
    {
        g.setColour (black);
        g.drawRect (getLocalBounds(), 1);
    }
    const auto at = thumb();
    const float w = (float) getWidth();

    // What you will hear.
    if (entry == nullptr)
    {
        const auto words = describePedal (index, sounding());
        const auto number = isLevel() ? words.upToFirstOccurrenceOf ("%", false, false) : words.upToFirstOccurrenceOf (" ", false, false).replaceCharacter ('-', 0x2212);
        const auto big = font (43.0f);
        g.setColour (bypassed ? grey : black);
        write (g, number, numberArea(), big, juce::Justification::centredLeft);
        const float used = juce::GlyphArrangement::getStringWidth (big, number);
        g.setColour (grey);
        write (g, isLevel() ? "% detuned copy" : "semitones", numberArea().withTrimmedLeft (used + 8.0f).translated (0.0f, 7.0f), font (19.0f), juce::Justification::centredLeft);
    }
    g.setColour (grey);
    write (g, message, { w - 318.0f, 12.0f, 300.0f, 22.0f }, font (16.0f), juce::Justification::centredRight);

    // Where your own note is, and where the pedal can go.
    const float own = heightOf (0.0f), up = heightOf (valueAt (0.0f)), down = heightOf (valueAt (1.0f));
    g.setColour (rule);
    g.fillRect (lineLeft, own - 0.5f, at.x - lineLeft, 1.0f);
    g.fillRect (at.x - 1.0f, juce::jmin (up, down), 2.0f, std::abs (down - up));
    g.setColour (grey);
    const auto label = [&] (const juce::String& t, float y) { write (g, t, { at.x + thumbSize * 0.5f + 12.0f, y - 10.0f, labelWidth - 12.0f, 20.0f }, font (15.5f), juce::Justification::centredLeft); };
    if (isLevel())
    {
        label ("your note", own);
        label (index == firstOf (pitchy::Group::detune) ? "4 cents flat" : "30 cents flat", down);
    }
    else
    {
        label ("your note", own);
        if (std::abs (up - own) > 1.0f)
            label (intervalName (setting().toeUp), up);
        label (intervalName (setting().toeDown), down);
    }

    g.setColour (bypassed ? rule : black);
    g.strokePath (trail(), juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float grow = isMouseOverOrDragging() ? 2.0f : 0.0f;
    g.setColour (bypassed ? grey : black);
    g.fillRect (juce::Rectangle<float> (thumbSize, thumbSize).withCentre (at).expanded (grow));
}

void Pedal::resized()
{
    if (entry != nullptr)
        entry->setBounds (numberArea().toNearestInt().withWidth (130));
}

void Pedal::mouseDown (const juce::MouseEvent& e)
{
    finishTyping (true);
    grabKeyboardFocus();
    if (e.mods.isAltDown())
    {
        pedalAttachment.setValueAsCompleteGesture (0.0f);
        return;
    }
    dragging = true;
    dragFrom = pedal;
    pedalAttachment.beginGesture();
}

void Pedal::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    const float travel = heightOf (valueAt (1.0f)) - heightOf (valueAt (0.0f));
    // A short hop between two harmonies still deserves a decent drag.
    const float reach = std::copysign (juce::jmax (120.0f, std::abs (travel)), travel);
    pedalAttachment.setValueAsPartOfGesture (juce::jlimit (0.0f, 1.0f, dragFrom + (float) e.getDistanceFromDragStartY() / reach));
}

void Pedal::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
        pedalAttachment.endGesture();
    dragging = false;
}

void Pedal::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isAltDown() && numberArea().contains (e.position))
        startTyping();
}

bool Pedal::keyPressed (const juce::KeyPress& key)
{
    const bool up = key.isKeyCode (juce::KeyPress::upKey) || key.isKeyCode (juce::KeyPress::rightKey);
    if (up || key.isKeyCode (juce::KeyPress::downKey) || key.isKeyCode (juce::KeyPress::leftKey))
    {
        // One semitone at a time, or a tenth with Shift.
        const float range = isLevel() ? 10.0f : setting().toeDown - setting().toeUp;
        const float step = (key.getModifiers().isShiftDown() ? 0.1f : 1.0f) / range;
        pedalAttachment.setValueAsCompleteGesture (juce::jlimit (0.0f, 1.0f, pedal + (up ? step : -step)));
        return true;
    }
    if (key == juce::KeyPress::returnKey)
    {
        startTyping();
        return true;
    }
    return false;
}

void Pedal::startTyping()
{
    if (entry != nullptr)
        return;
    entry = std::make_unique<juce::TextEditor>();
    entry->setFont (font (34.0f));
    entry->setJustification (juce::Justification::centredLeft);
    entry->setIndents (8, 0);
    entry->setTitle (isLevel() ? "Level" : "Semitones");
    entry->setInputRestrictions (7, "+-0123456789.,%");
    const auto words = describePedal (index, pedal);
    entry->setText (isLevel() ? words : words.upToFirstOccurrenceOf (" ", false, false), false);
    entry->setSelectAllWhenFocused (true);
    entry->onReturnKey = [this] { finishTyping (true); };
    entry->onEscapeKey = [this] { finishTyping (false); };
    entry->onFocusLost = [this] { finishTyping (true); };
    addAndMakeVisible (*entry);
    resized();
    entry->grabKeyboardFocus();
    entry->selectAll();
    repaint();
}

void Pedal::finishTyping (bool keep)
{
    if (entry == nullptr)
        return;
    const auto typed = entry->getText();
    entry->onFocusLost = nullptr;
    removeChildComponent (entry.get());
    // The editor may be what called this, so let it finish before it goes.
    juce::MessageManager::callAsync ([old = std::shared_ptr<juce::TextEditor> (entry.release())] {});
    if (keep)
        pedalAttachment.setValueAsCompleteGesture (parsePedal (index, typed, pedal));
    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> Pedal::createAccessibilityHandler()
{
    struct Value final : public juce::AccessibilityValueInterface
    {
        explicit Value (Pedal& p) : owner (p) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return owner.pedal; }
        juce::String getCurrentValueAsString() const override { return describePedal (owner.index, owner.sounding()); }
        void setValue (double v) override { owner.pedalAttachment.setValueAsCompleteGesture (juce::jlimit (0.0f, 1.0f, (float) v)); }
        void setValueAsString (const juce::String& t) override { setValue (parsePedal (owner.index, t, owner.pedal)); }
        AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; }
        Pedal& owner;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions {}, juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

// Panel ---------------------------------------------------------------------

Panel::Panel (Processor& p)
    : processor (p),
      bend (p.parameters(), ids::setting, "Bend", briefs (pitchy::Group::bend), firstOf (pitchy::Group::bend)),
      harmony (p.parameters(), ids::setting, "Harmony", briefs (pitchy::Group::harmony), firstOf (pitchy::Group::harmony)),
      detune (p.parameters(), ids::setting, "Detune", briefs (pitchy::Group::detune), firstOf (pitchy::Group::detune)),
      sound (p.parameters(), ids::sound, "Sound", { "Classic", "Chords", "1989" }, 0),
      pedal (p.parameters()),
      timing (*p.parameters().getParameter (ids::timing), [this] (float v)
      {
          const bool isStudio = v > 0.5f;
          if (studio.getToggleState() != isStudio)
              noteFor = 20.0;
          markTiming (isStudio);
      }),
      tips (this, 600)
{
    setLookAndFeel (&look);
    tips.setLookAndFeel (&look);
    setSize (width, height);
    for (auto* c : { &bend, &harmony, &detune, &sound })
        addAndMakeVisible (*c);
    addAndMakeVisible (pedal);
    pedal.setExplicitFocusOrder (1);    // the first stop for the Tab key
    addAndMakeVisible (exactNotes);
    addChildComponent (notice);
    notice.onButton = [this] { useStudio(); };
    notice.onClose = [this]
    {
        processor.notesClosed |= (int) warning;
        warnFor = 0.0;
        refresh (0.0);
    };
    exactNotes.setWantsKeyboardFocus (true);
    exactNotes.setTooltip ("Where the line in Logic is flat, you hear the nearest semitone: draw it at 6.9 and it plays 7. What rises or falls stays as you drew it. What you set by hand in this window does too.");
    exactAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.parameters(), ids::exact, exactNotes);
    for (auto* b : { &live, &studio, &bypass })
    {
        b->setWantsKeyboardFocus (true);
        b->setToggleable (true);
        addAndMakeVisible (*b);
    }

    sound.setRowTooltips ({ "The one to start with. Adapts to what you play, from a fast line to a chord.",
                            "Always listens long enough for a full chord. Fast lines smear a little.",
                            "After descriptions of the first pedals: darker and rougher, wobbly on chords." });
    live.setTooltip ("For playing through. A bent note follows 3 to 5 ms behind on high single notes, and up to 30 ms on low strings and chords. On a track that only plays back, drawn bends land late.");
    studio.setTooltip ("For recorded tracks. The cleaner of the two, and drawn bends land where you drew them, once Logic is set up for it: see the manual. Too slow to play through.");
    bypass.setTooltip ("Switches the pedal off. You can automate this, like stepping on the switch.");

    live.setConnectedEdges (juce::Button::ConnectedOnRight);
    studio.setConnectedEdges (juce::Button::ConnectedOnLeft);
    live.onClick = [this]
    {
        timing.setValueAsCompleteGesture (0.0f);
        markTiming (false);
    };
    studio.onClick = [this] { useStudio(); };
    bypass.setClickingTogglesState (true);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.parameters(), ids::bypass, bypass);
    timing.sendInitialUpdate();
    noteFor = 0.0;
    if (processor.cameFromLive.exchange (false))
        olderFor = 30.0;

    refresh();
    screen = { this, [this] (double now) { frame (now); } };
    startTimerHz (40);
}

Panel::~Panel()
{
    tips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void Panel::useStudio()
{
    timing.setValueAsCompleteGesture (1.0f);
    markTiming (true);
}

void Panel::markTiming (bool isStudio)
{
    live.setToggleState (! isStudio, juce::dontSendNotification);
    studio.setToggleState (isStudio, juce::dontSendNotification);
}

void Panel::frame (double now)
{
    // Move the line once for each picture that the screen shows, and as far as the time that has passed. Sixty a second will do.
    missed = 0;
    if (shown > 0.0 && now - shown < 0.012)
        return;
    if (shown > 0.0)
        refresh (now - shown);
    shown = now;
}

void Panel::timerCallback()
{
    // Only if the screen has stopped asking for pictures.
    if (++missed > 4)
    {
        shown = 0.0;
        refresh();
    }
}

// What to say about the line that Logic is playing, in the black band. It stays for a while after the line has ended.
void Panel::warn (bool automated, double seconds)
{
    const double late = processor.lateInLive();
    const auto now = ! automated ? none : (live.getToggleState() ? (late > 5.0 ? lateInLive : none) : (processor.lineIsTold() == pitchy::Told::onceABlock ? toldRoughly : none));
    if (now != none && (processor.notesClosed.load() & (int) now) == 0)
    {
        latest = warning == now ? juce::jmax (latest, late) : late;
        warning = now;
        warnFor = 12.0;
    }
    warnFor = juce::jmax (0.0, warnFor - seconds);
    if (warnFor <= 0.0 || live.getToggleState() != (warning == lateInLive))
        warning = none;
    if (warning == lateInLive)
        notice.say ("Live plays this line up to " + juce::String (juce::roundToInt (latest)) + " ms late.", "Live can't know where a line is going, so it follows a buffer behind. Studio works 0.1 seconds late, which Logic makes up for, and plays the line where you drew it.", "Use Studio");
    else if (warning == toldRoughly)
        notice.say ("Exact jumps need Sample Accurate Automation in Logic.", "Choose Logic Pro > Settings > Audio > General, and set it to Volume, Pan, Sends, Plug-in Parameters. Until then, Logic only says where the line is once a buffer.", {});
    else
        notice.say ({}, {}, {});
}

void Panel::refresh (double seconds)
{
    const float onRamp = processor.positionOnRamp();
    const bool automated = processor.isPedalAutomated();
    pedal.follow (automated && onRamp >= 0.0f ? onRamp : processor.parameters().getRawParameterValue (ids::pedal)->load());
    pedal.setExact (processor.isExact());
    pedal.tick (seconds);
    exactNotes.setVisible (processor.parameters().getRawParameterValue (ids::setting)->load() < (float) firstOf (pitchy::Group::detune) - 0.5f);
    warn (automated, seconds);
    const bool off = bypass.getToggleState();
    pedal.setBypassed (off);
    noteFor = juce::jmax (0.0, noteFor - seconds);
    olderFor = juce::jmax (0.0, olderFor - seconds);
    copiedFor = juce::jmax (0.0, copiedFor - seconds);
    juce::String message;
    bool matters = true;
    if (copiedFor > 0.0)
        message = "Automation report copied";
    else if (noteFor > 0.0)
        message = "Now stop and start playback once";
    else if (off)
        message = "Bypassed";
    else if (olderFor > 0.0 && studio.getToggleState())
        message = "Now in Studio. To play live, press Live";
    else if (live.getToggleState() && automated && warning == none && processor.lateInLive() > 5.0)
        message = "Drawn bends are late in Live. Use Studio";
    else if (pedal.position() <= 0.0f)
    {
        message = "Drag the square to bend";
        matters = false;
    }
    else
    {
        message = "Pedal " + juce::String (juce::roundToInt (pedal.position() * 100.0f)) + "%";
        matters = false;
    }
    if (matters && message != pedal.note())
        juce::AccessibilityHandler::postAnnouncement (message, juce::AccessibilityHandler::AnnouncementPriority::medium);
    pedal.setMessage (message);
}

void Panel::paint (juce::Graphics& g)
{
    g.fillAll (white);
    const auto wordmark = spaced (23.5f, true, 0.27f);
    g.setColour (black);
    write (g, "PITCHY", { 28.0f, 20.0f, 300.0f, 34.0f }, wordmark, juce::Justification::centredLeft);
    const float used = juce::GlyphArrangement::getStringWidth (wordmark, "PITCHY");
    g.setColour (grey);
    write (g, "by hiccup audio  " JucePlugin_VersionString, { 28.0f + used + 12.0f, 21.5f, 260.0f, 34.0f }, font (17.0f), juce::Justification::centredLeft);
}

// Option-click the version for a report on the automation, to paste wherever it can be looked into.
void Panel::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isAltDown() || ! juce::Rectangle<int> (28, 20, 330, 36).contains (e.getPosition()))
        return;
    juce::SystemClipboard::copyTextToClipboard (processor.automationReport());
    copiedFor = 5.0;
    refresh (0.0);
}

void Panel::resized()
{
    constexpr int left = 28, top = 84, gap = 12, narrow = 150, wide = 200;
    bypass.setBounds (width - left - 92, 19, 92, 36);
    studio.setBounds (width - left - 92 - 10 - 92, 19, 92, 36);
    live.setBounds (studio.getX() - 75, 19, 76, 36);
    bend.setBounds (left, top, narrow, Choices::heightFor (10));
    detune.setBounds (left, bend.getBottom() + gap, narrow, Choices::heightFor (2));
    harmony.setBounds (left + narrow + gap, top, wide, Choices::heightFor (9));
    sound.setBounds (harmony.getX(), harmony.getBottom() + gap, wide, Choices::heightFor (3));
    pedal.setBounds (harmony.getRight() + gap, top, width - left - harmony.getRight() - gap, detune.getBottom() - top);
    exactNotes.setBounds (pedal.getX() + 16, pedal.getBottom() - 34, 210, 24);
    notice.setBounds (pedal.getX() + 18, pedal.getY() + 64, pedal.getWidth() - 36, 32);
}

// Editor --------------------------------------------------------------------

Editor::Editor (Processor& p) : AudioProcessorEditor (p), owner (p), panel (p)
{
    addAndMakeVisible (panel);
    limits.setFixedAspectRatio ((double) Panel::width / Panel::height);
    limits.setSizeLimits (Panel::width * 9 / 10, Panel::height * 9 / 10, Panel::width * 2, Panel::height * 2);
    setConstrainer (&limits);
    setResizable (true, true);
    const float scale = owner.windowScale.load();
    setSize (juce::roundToInt ((float) Panel::width * scale), juce::roundToInt ((float) Panel::height * scale));
}

void Editor::paint (juce::Graphics& g) { g.fillAll (white); }

void Editor::resized()
{
    const float scale = (float) getWidth() / (float) Panel::width;
    panel.setTransform (juce::AffineTransform::scale (scale));
    panel.setBounds (0, 0, Panel::width, Panel::height);
    owner.windowScale = scale;
}
