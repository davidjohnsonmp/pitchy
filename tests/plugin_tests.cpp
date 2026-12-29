// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Tests of the real plug-in class and its window.
//   pitchy_plugin_tests snapshot <folder>   also renders the window to PNG files
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "measure.h"

#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace
{
void set (Processor& p, const char* id, float v)
{
    auto* q = p.parameters().getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}
float get (Processor& p, const char* id) { return p.parameters().getRawParameterValue (id)->load(); }
bool is (Processor& p, const char* id, float v) { return std::abs (get (p, id) - v) < 0.001f; }

juce::AudioBuffer<float> tone (double seconds, int channels, double hz, double rate = 48000.0)
{
    juce::AudioBuffer<float> b (channels, (int) (seconds * rate));
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < channels; ++c)
            b.setSample (c, i, 0.2f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * i / rate));
    return b;
}

void run (juce::AudioProcessor& p, juce::AudioBuffer<float>& audio, int block = 512)
{
    juce::MidiBuffer midi;
    for (int s = 0; s < audio.getNumSamples(); s += block)
    {
        juce::AudioBuffer<float> part (audio.getArrayOfWritePointers(), audio.getNumChannels(), s, juce::jmin (block, audio.getNumSamples() - s));
        p.processBlock (part, midi);
    }
}

// Counts cycles over the second half.
double pitchOf (const juce::AudioBuffer<float>& b, double rate = 48000.0)
{
    int crossings = 0, first = -1, last = -1;
    for (int i = b.getNumSamples() / 2; i < b.getNumSamples(); ++i)
        if (b.getSample (0, i - 1) < 0.0f && b.getSample (0, i) >= 0.0f)
        {
            if (first < 0)
                first = i;
            last = i;
            ++crossings;
        }
    return crossings < 2 ? 0.0 : (crossings - 1) * rate / (last - first);
}

template <typename T>
void findAll (juce::Component& root, std::vector<T*>& found)
{
    for (auto* c : root.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (c))
            found.push_back (t);
        findAll (*c, found);
    }
}

juce::Button* button (juce::Component& root, const juce::String& name)
{
    std::vector<juce::Button*> all;
    findAll (root, all);
    for (auto* b : all)
        if (b->getName() == name || b->getButtonText() == name)
            return b;
    return nullptr;
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> from, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), at, mods, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, at != from };
}

struct Running final : public juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo now;
        now.setIsPlaying (true);
        return now;
    }
};

void snapshot (juce::Component& c, const juce::File& file, float scale = 2.0f)
{
    const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat().writeImageToStream (image, out);
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;

    {
        Processor p;
        using Set = juce::AudioChannelSet;
        const auto layout = [] (Set in, Set out) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add (in); l.outputBuses.add (out); return l; };
        check (p.isBusesLayoutSupported (layout (Set::stereo(), Set::stereo())), "stereo tracks");
        check (p.isBusesLayoutSupported (layout (Set::mono(), Set::mono())), "mono tracks");
        check (! p.isBusesLayoutSupported (layout (Set::create5point1(), Set::create5point1())), "no surround");
        check (p.getName() == "Pitchy", "is called Pitchy");
        p.prepareToPlay (48000.0, 512);
        check (p.getLatencySamples() > 4000, "starts out in Studio, and says how far it is behind");
        set (p, ids::timing, 0.0f);
        p.prepareToPlay (48000.0, 512);
        check (p.getLatencySamples() == 0, "Live reports no delay");
        juce::StringArray automatable;
        for (auto* q : p.getParameters())
            if (q->isAutomatable())
                automatable.add (q->getName (50));
        check (automatable == juce::StringArray { "Pedal", "Setting", "Sound", "Bypass" }, "Logic can automate " + automatable.joinIntoString (", ").toStdString());
    }

    // What Logic prints beside the automation line.
    {
        Processor p;
        auto* pedal = p.parameters().getParameter (ids::pedal);
        check (pedal->getText (0.5f, 0) == "+6.0 semitones", "halfway up an octave reads " + pedal->getText (0.5f, 0).toStdString());
        set (p, ids::setting, 9.0f);
        check (pedal->getText (1.0f, 0) == "-36.0 semitones", "toe down on 3 octaves down reads " + pedal->getText (1.0f, 0).toStdString());
        check (pedal->getText (0.0f, 0) == "0.0 semitones", "toe up reads " + pedal->getText (0.0f, 0).toStdString());
        set (p, ids::setting, 20.0f);
        check (pedal->getText (0.5f, 0) == "50%", "Detune reads as a level, " + pedal->getText (0.5f, 0).toStdString());
        set (p, ids::setting, 1.0f);
        check (std::abs (pedal->getValueForText ("7 semitones") - 7.0f / 12.0f) < 0.001f, "typing 7 semitones gives a 5th");
        check (std::abs (pedal->getValueForText ("25%") - 0.25f) < 0.001f, "typing 25% gives a quarter of the way");
        check (std::abs (parsePedal (7, "5", 0.0f) - 5.0f / 12.0f) < 0.001f && std::abs (parsePedal (7, "-5", 0.0f) - 5.0f / 12.0f) < 0.001f, "typing 5 or -5 on 1 octave down are the same");
        check (std::abs (parsePedal (1, "what", 0.3f) - 0.3f) < 0.001f, "typing nonsense changes nothing");
    }

    // It bends, switches off, and comes back as it was.
    juce::MemoryBlock saved;
    {
        Processor p;
        p.prepareToPlay (48000.0, 512);
        set (p, ids::pedal, 1.0f);
        auto a = tone (1.0, 2, 220.0);
        run (p, a);
        check (std::abs (pitchOf (a) - 440.0) < 1.0, "toe down, an octave up: 220 Hz comes out at " + text (pitchOf (a)));
        set (p, ids::bypass, 1.0f);
        a = tone (1.0, 2, 220.0);
        run (p, a);
        check (std::abs (pitchOf (a) - 220.0) < 0.5, "bypassed: 220 Hz");
        check (p.getBypassParameter() == p.parameters().getParameter (ids::bypass), "Logic's own switch works the same one");
        set (p, ids::bypass, 0.0f);
        set (p, ids::setting, 14.0f);
        set (p, ids::sound, 1.0f);
        set (p, ids::timing, 1.0f);
        set (p, ids::pedal, 0.4f);
        p.getStateInformation (saved);
    }
    {
        Processor p;
        p.setStateInformation (saved.getData(), (int) saved.getSize());
        check (is (p, ids::setting, 14.0f) && is (p, ids::sound, 1.0f) && is (p, ids::timing, 1.0f) && is (p, ids::pedal, 0.4f), "reopening a project restores everything");
        p.prepareToPlay (44100.0, 512);
        check (p.getLatencySamples() > 4000, "including Studio's delay");
        check (p.parameters().getParameter (ids::pedal)->getText (0.5f, 0) == "+8.0 semitones", "and the automation text");
        const char junk[] = "not a state at all";
        p.setStateInformation (junk, sizeof (junk));
        check (is (p, ids::setting, 14.0f), "a damaged project is ignored");
    }
    {
        Processor p;
        p.setPlayConfigDetails (1, 1, 44100.0, 256);
        p.prepareToPlay (44100.0, 256);
        set (p, ids::pedal, 1.0f);
        auto a = tone (1.0, 1, 220.0, 44100.0);
        run (p, a, 256);
        check (std::abs (pitchOf (a, 44100.0) - 440.0) < 1.0, "a mono track at 44.1 kHz");
    }

    // Version 1.0 saved everybody's projects in Live, where it started out.
    {
        Processor p;
        const auto open = [&p] (const char* project)
        {
            juce::MemoryBlock data;
            juce::AudioProcessor::copyXmlToBinary (*juce::parseXML (project), data);
            p.setStateInformation (data.getData(), (int) data.getSize());
        };
        open (R"(<Pitchy windowScale="1.0"><PARAM id="pedal" value="0.25"/><PARAM id="timing" value="0.0"/></Pitchy>)");
        check (is (p, ids::timing, 1.0f) && is (p, ids::pedal, 0.25f), "a project from 1.0 opens in Studio");
        check (p.cameFromLive.load(), "and the window will say so");
        set (p, ids::timing, 0.0f);
        p.getStateInformation (saved);
        Processor q;
        q.setStateInformation (saved.getData(), (int) saved.getSize());
        check (is (q, ids::timing, 0.0f), "a newer one stays in Live if you chose it");
        check (is (p, ids::exact, 0.0f) && is (q, ids::exact, 0.0f), "and what was drawn by ear stays as it was: no exact notes");
        open (R"(<Pitchy version="2" windowScale="1.0"><PARAM id="pedal" value="0.575"/><PARAM id="timing" value="0.0"/></Pitchy>)");
        check (is (p, ids::timing, 0.0f) && is (p, ids::exact, 0.0f), "a project from 1.1 opens as it was, without them too");
    }

    // Exact notes: for what the host says, and not for what was set by hand in the window.
    {
        Processor p;
        check (is (p, ids::exact, 1.0f), "a new one starts out with exact notes");
        const auto pitchAt = [] (Processor& q, float position, bool byHand)
        {
            q.setPlayConfigDetails (1, 1, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            auto& pedal = *q.parameters().getParameter (ids::pedal);
            if (byHand)
                pedal.beginChangeGesture();
            pedal.setValueNotifyingHost (position);
            if (byHand)
                pedal.endChangeGesture();
            auto a = tone (1.0, 1, 220.0);
            run (q, a);
            return 12.0 * std::log2 (pitchOf (a) / 220.0);
        };
        for (const float timing : { 1.0f, 0.0f })
        {
            const std::string name = timing > 0.5f ? "Studio" : "Live";
            set (p, ids::timing, timing);
            const double drawn = pitchAt (p, 6.8f / 12.0f, false), byHand = pitchAt (p, 6.7f / 12.0f, true);
            check (std::abs (drawn - 7.0) < 0.01, name + ", drawn at 6.8: " + text (drawn, 2) + " semitones");
            check (std::abs (byHand - 6.7) < 0.01, name + ", set to 6.7 by hand: " + text (byHand, 2) + " semitones");
            p.getStateInformation (saved);
            Processor q;
            q.setStateInformation (saved.getData(), (int) saved.getSize());
            auto a = tone (1.0, 1, 220.0);
            q.setPlayConfigDetails (1, 1, 48000.0, 512);
            q.prepareToPlay (48000.0, 512);
            run (q, a);
            const double again = 12.0 * std::log2 (pitchOf (a) / 220.0);
            check (std::abs (again - 6.7) < 0.01, "and that is what it is when the project is opened again, " + text (again, 2));
        }
        set (p, ids::exact, 0.0f);
        const double off = pitchAt (p, 6.8f / 12.0f, false);
        check (std::abs (off - 6.8) < 0.01, "switched off, 6.8 is " + text (off, 2));
    }

    // What an Audio Unit host can say about a block: where in it a change falls, and how a ramp runs.
    {
        constexpr int block = 1024, start = 48147, over = 2880;
        enum class Host { eachBlock, once, steps, corners };
        const auto play = [&] (float timing, const char* id, const std::function<void (Processor&, juce::RangedAudioParameter&, int)>& say)
        {
            Processor p;
            set (p, ids::timing, timing);
            if (juce::String (id) != ids::pedal)
                set (p, ids::pedal, 1.0f);
            auto& q = *p.parameters().getParameter (id);
            auto a = tone (1.6, 1, 440.0);
            p.setPlayConfigDetails (1, 1, 48000.0, block);
            p.prepareToPlay (48000.0, block);
            juce::MidiBuffer midi;
            for (int first = 0; first < a.getNumSamples(); first += block)
            {
                say (p, q, first);
                juce::AudioBuffer<float> part (a.getArrayOfWritePointers(), 1, first, juce::jmin (block, a.getNumSamples() - first));
                p.processBlock (part, midi);
            }
            return std::pair { Audio (a.getReadPointer (0), a.getReadPointer (0) + a.getNumSamples()), p.getLatencySamples() };
        };
        // JUCE's wrapper sets the parameter straight after passing each event on.
        const auto send = [] (Processor& p, juce::RangedAudioParameter& q, int at, int length, float from, float to)
        {
            p.automated (q, at, length, from, to);
            q.setValueNotifyingHost (to);
        };
        for (const float timing : { 1.0f, 0.0f })
            for (const auto host : { Host::eachBlock, Host::once, Host::steps, Host::corners })
            {
                const auto [out, delay] = play (timing, ids::pedal, [&] (Processor& p, juce::RangedAudioParameter& q, int first)
                {
                    const int at = start - first;
                    if (host == Host::corners)
                    {
                        // Where the line is when the block starts, and after that wherever it turns.
                        const auto line = [&] (int i) { return (float) juce::jlimit (0.0, 1.0, (double) (i - start) / over); };
                        q.setValueNotifyingHost (line (first));
                        for (const int corner : { start, start + over })
                            if (corner > first && corner < first + block)
                                send (p, q, corner - first, 0, 0.0f, line (corner));
                    }
                    else if (host != Host::steps)
                    {
                        if (at < block && (host == Host::once ? at >= 0 : at + over > 0))
                            send (p, q, at, over, 0.0f, 1.0f);
                    }
                    else
                        for (int i = 0; i <= over; i += 48)
                            if (at + i >= 0 && at + i < block)
                                send (p, q, at + i, 0, 0.0f, (float) i / over);
                });
                double worst = 0.0;
                for (const double part : { 0.25, 0.5, 0.75 })
                    worst = std::max (worst, 1000.0 * std::abs (timeOf (out, 48000.0, 0.9, 12.0 * part, true) - (start + part * over + delay) / 48000.0));
                const char* names[] = { "a ramp sent with every block", "a ramp sent once", "a ramp sent in steps", "a ramp sent as its two ends" };
                if (timing < 0.5f && host == Host::corners)
                    continue;       // Live can't know where the line is going
                check (worst < (timing > 0.5f ? 1.0 : 4.0), std::string (timing > 0.5f ? "Studio, " : "Live, ") + names[(int) host] + ": within " + text (worst) + " ms");
            }
        for (const auto& [id, to] : { std::pair { ids::bypass, 1.0f }, std::pair { ids::setting, 5.0f } })
        {
            // Off, or from an octave up to a 4th down: either way it falls.
            const auto [out, delay] = play (1.0f, id, [&, value = to] (Processor& p, juce::RangedAudioParameter& q, int first)
            {
                if (start >= first && start < first + block)
                    send (p, q, start - first, 0, 0.0f, q.convertTo0to1 (value));
            });
            const double late = 1000.0 * (timeOf (out, 48000.0, 0.9, 6.0, false) - (start + delay) / 48000.0);
            check (std::abs (late) < 4.0, std::string (id) + " switches on its sample, " + text (late) + " ms late");
        }
    }

    // The window.
    {
        Processor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto& panel = dynamic_cast<Editor*> (editor.get())->content();
        auto& pedal = panel.treadle();
        button (*editor, "2 octaves down")->onClick();
        check (is (p, ids::setting, 8.0f) && button (*editor, "2 octaves down")->getToggleState() && ! button (*editor, "1 octave up")->getToggleState(), "picking a bend");
        button (*editor, "5th to 6th up")->onClick();
        check (is (p, ids::setting, 14.0f) && button (*editor, "5th to 6th up")->getToggleState() && ! button (*editor, "2 octaves down")->getToggleState(), "picking a harmony lets go of the bend");
        button (*editor, "1989")->onClick();
        check (is (p, ids::sound, 2.0f), "picking a sound");
        button (*editor, "Studio")->onClick();
        check (is (p, ids::timing, 1.0f) && button (*editor, "Studio")->getToggleState() && ! button (*editor, "Live")->getToggleState(), "Live and Studio");

        const auto drag = [&] (juce::Point<float> from, float by)
        {
            pedal.mouseDown (mouse (pedal, from, from));
            pedal.mouseDrag (mouse (pedal, from.translated (0.0f, by), from));
            pedal.mouseUp (mouse (pedal, from.translated (0.0f, by), from));
        };
        set (p, ids::setting, 1.0f);
        set (p, ids::pedal, 0.0f);
        const auto rest = pedal.thumb();
        drag ({ 100.0f, 300.0f }, -100.0f);
        check (std::abs (pedal.thumb().y - (rest.y - 100.0f)) < 1.0f, "the square follows the mouse, wherever you grab");
        check (get (p, ids::pedal) > 0.2f, "dragging up bends up");
        drag ({ 100.0f, 300.0f }, -900.0f);
        check (is (p, ids::pedal, 1.0f), "and stops at toe down");
        set (p, ids::setting, 7.0f);
        set (p, ids::pedal, 0.0f);
        drag ({ 100.0f, 300.0f }, 100.0f);
        check (get (p, ids::pedal) > 0.2f, "on a setting that bends down, dragging down bends down");
        const juce::ModifierKeys alt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
        pedal.mouseDown (mouse (pedal, { 100.0f, 300.0f }, { 100.0f, 300.0f }, alt));
        pedal.mouseUp (mouse (pedal, { 100.0f, 300.0f }, { 100.0f, 300.0f }, alt));
        check (is (p, ids::pedal, 0.0f), "Option-click is toe up");
        set (p, ids::setting, 1.0f);
        pedal.keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        check (is (p, ids::pedal, 1.0f / 12.0f), "arrow keys move one semitone");
        pedal.mouseDoubleClick (mouse (pedal, { 40.0f, 40.0f }, { 40.0f, 40.0f }, juce::ModifierKeys::leftButtonModifier, 2));
        check (pedal.typing() != nullptr, "double-click the number to type");
        if (pedal.typing() != nullptr)
        {
            pedal.typing()->setText ("7");
            pedal.typing()->onReturnKey();
        }
        check (is (p, ids::pedal, 7.0f / 12.0f) && pedal.typing() == nullptr, "typing 7 bends a 5th");

        // What VoiceOver does to press a button is to switch it over, even one that is on already.
        const auto pressAgain = [&] (const char* name)
        {
            auto* b = button (*editor, name);
            b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
            return b->getToggleState();
        };
        check (pressAgain ("1 octave up") && is (p, ids::setting, 1.0f), "pressing the chosen setting again leaves it chosen");
        check (pressAgain ("Studio") && ! button (*editor, "Live")->getToggleState() && is (p, ids::timing, 1.0f), "and so with Studio");

        // Playing a drawn bend.
        Running running;
        p.setPlayHead (&running);
        p.prepareToPlay (48000.0, 512);
        const auto moveTo = [&] (float position)
        {
            set (p, ids::pedal, position);
            auto a = tone (0.02, 2, 220.0);
            run (p, a);
            panel.refresh();
        };
        auto& band = panel.band();
        moveTo (0.2f);
        check (pedal.note() == "Pedal 20%" && ! band.isVisible(), "Studio has nothing to say about a drawn bend");
        button (*editor, "Live")->onClick();
        for (int i = 0; i < 810; ++i)
            panel.refresh();
        moveTo (0.3f);
        check (band.isVisible() && band.words() == "Live plays this line up to 16 ms late.", "Live warns of a drawn bend: " + band.words().toStdString());
        for (int i = 0; i < 200; ++i)
            panel.refresh();
        check (band.isVisible(), "for long enough to do something about it");
        button (*editor, "Use Studio")->onClick();
        panel.refresh();
        check (is (p, ids::timing, 1.0f) && button (*editor, "Studio")->getToggleState() && ! band.isVisible() && pedal.note().contains ("playback once"), "and the button in the warning changes to Studio");
        button (*editor, "Live")->onClick();
        for (int i = 0; i < 810; ++i)
            panel.refresh();
        moveTo (0.35f);
        check (band.isVisible(), "back in Live, it warns again");
        {
            // On a track that you play through, buffers are small, and it is hardly late at all.
            auto a = tone (1.1, 2, 220.0);
            run (p, a, 64);
            for (int i = 0; i < 600; ++i)
                panel.refresh();
            check (! band.isVisible(), "a warning goes away after a while");
            set (p, ids::pedal, 0.36f);
            a = tone (0.02, 2, 220.0);
            run (p, a, 64);
            panel.refresh();
            check (! band.isVisible() && pedal.note().startsWith ("Pedal"), "with buffers of 64, there is nothing to warn of");
            moveTo (0.37f);
            moveTo (0.38f);
        }
        check (band.isVisible(), "with longer ones, there is again");
        button (*editor, "Close")->onClick();
        moveTo (0.4f);
        check (! band.isVisible() && pedal.note().contains ("late in Live"), "until it is closed. A small note stays");
        {
            p.getStateInformation (saved);
            Processor q;
            q.setStateInformation (saved.getData(), (int) saved.getSize());
            check (q.notesClosed.load() == p.notesClosed.load() && q.notesClosed.load() != 0, "it stays closed when the project is opened again");
        }

        // Jumps, from a host that says where the pedal is once a block. After a few, it is clear that it does no better.
        button (*editor, "Studio")->onClick();
        for (int i = 0; i < 810; ++i)
            panel.refresh();
        p.prepareToPlay (48000.0, 512);
        for (int i = 0; i < 16; ++i)
        {
            set (p, ids::pedal, i % 2 == 0 ? 0.0f : 0.5f);
            auto a = tone (0.032, 2, 220.0);    // three whole blocks
            run (p, a);
            panel.refresh();
        }
        check (band.isVisible() && band.words().contains ("Sample Accurate"), "Studio says so if the host sends the line in steps");
        button (*editor, "Close")->onClick();
        moveTo (0.1f);
        check (! band.isVisible(), "until that is closed");

        set (p, ids::pedal, 6.9f / 12.0f);
        for (int i = 0; i < 8; ++i)
            panel.refresh();
        check (std::abs (pedal.sounding() - 7.0f / 12.0f) < 0.0001f && pedal.position() < 6.95f / 12.0f, "with exact notes, the window shows what you hear");
        button (*editor, "Exact notes on flat parts")->setToggleState (false, juce::sendNotificationSync);
        panel.refresh();
        check (is (p, ids::exact, 0.0f) && std::abs (pedal.sounding() - 6.9f / 12.0f) < 0.0001f, "and without them");
        const auto report = p.automationReport();
        check (report.contains ("once a block") && report.contains ("blocks of up to 512") && report.contains ("0.50000"), "the automation report says what the host has said");
        button (*editor, "Live")->onClick();
        p.automated (*p.parameters().getParameter (ids::pedal), 0, 48000, 0.5f, 1.0f);
        moveTo (1.0f);
        check (pedal.position() > 0.5f && pedal.position() < 0.52f, "the square follows a ramp that is under way");
        p.setPlayHead (nullptr);
    }

    // Once drawn, the pedal's line only slides to the left. Nothing in it moves up or down any more.
    {
        Processor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto& panel = dynamic_cast<Editor*> (editor.get())->content();
        auto& pedal = panel.treadle();
        const auto points = [&]
        {
            std::vector<juce::Point<float>> all;
            const auto path = pedal.trail();
            for (juce::PathFlatteningIterator i (path, {}, 0.02f); i.next();)
            {
                if (all.empty())
                    all.push_back ({ i.x1, i.y1 });
                all.push_back ({ i.x2, i.y2 });
            }
            return all;
        };
        const auto heightAt = [] (const std::vector<juce::Point<float>>& all, float x)
        {
            size_t k = 1;
            while (k + 1 < all.size() && all[k].x < x)
                ++k;
            const auto a = all[k - 1], b = all[k];
            return b.x > a.x ? a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x) : b.y;
        };
        // What a hand does: drags, stops, a stamp down, a stamp up, and a quick shake.
        const auto hand = [] (double t)
        {
            t = std::fmod (t, 4.0);
            return (float) (t < 0.4 ? 0.3 + 1.6 * t : t < 1.0 ? 0.94 - 1.4 * (t - 0.4) : t < 1.5 ? 0.1 : t < 1.6 ? 1.0 : t < 2.2 ? 0.45 : t < 2.5 ? 0.45 - (t - 2.2) : t < 3.2 ? 0.15 + 0.1 * std::sin (18.0 * t) : 0.3);
        };
        double now = 0.0;
        for (; now < 6.0; now += 0.025)
        {
            set (p, ids::pedal, hand (now));
            panel.refresh();
        }
        // The square, 24 across, covers the place where the line is being drawn.
        const float left = 20.0f, right = pedal.thumb().x - 12.0f, speed = pedal.trailSpeed();
        const auto worstWith = [&] (std::initializer_list<double> frames)
        {
            float worst = 0.0f;
            auto before = points();
            for (int turn = 0; turn < 100; ++turn)
                for (const double wait : frames)
                {
                    now += wait;
                    set (p, ids::pedal, hand (now));
                    panel.refresh (wait);
                    const auto after = points();
                    const float moved = speed * (float) wait;
                    for (float x = left + moved; x < right; x += 0.5f)
                        worst = std::max (worst, std::abs (heightAt (after, x - moved) - heightAt (before, x)));
                    before = after;
                }
            return worst;
        };
        const float even = worstWith ({ 0.025 });
        check (even < 0.25f, "the pedal's line keeps its shape as it slides, to " + std::to_string (even) + " points");
        const float screen = worstWith ({ 1.0 / 60.0, 1.0 / 60.0, 1.0 / 30.0, 1.0 / 120.0 });
        check (screen < 0.25f, "and on a screen that misses a frame now and then, to " + std::to_string (screen) + " points");
        const auto line = points();
        check (line.back().getDistanceFrom (pedal.thumb()) < 0.01f, "the line meets the square");
        bool forwards = true;
        for (size_t k = 1; k < line.size(); ++k)
            forwards = forwards && line[k].x >= line[k - 1].x;
        check (forwards, "the line never doubles back");
    }

    if (argc > 2 && juce::String (argv[1]) == "snapshot")
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        folder.createDirectory();
        Processor p;
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        auto& panel = dynamic_cast<Editor*> (editor.get())->content();
        snapshot (*editor, folder.getChildFile ("fresh.png"));
        const auto play = [&] (std::initializer_list<std::pair<double, double>> points, double until)
        {
            for (double t = 0.0; t < until; t += 0.025)
            {
                double v = points.begin()->second;
                for (auto* q = points.begin(); q + 1 != points.end(); ++q)
                    if (t >= q->first)
                        v = q->second + ((q + 1)->second - q->second) * juce::jlimit (0.0, 1.0, (t - q->first) / ((q + 1)->first - q->first));
                set (p, ids::pedal, (float) v);
                panel.refresh();
            }
        };
        play ({ { 0.0, 0.0 }, { 0.6, 0.0 }, { 1.3, 1.0 }, { 2.0, 1.0 }, { 2.7, 0.15 }, { 3.2, 0.3 }, { 4.2, 0.62 }, { 5.0, 0.583 } }, 5.0);
        snapshot (*editor, folder.getChildFile ("window.png"));
        {
            Running running;
            p.setPlayHead (&running);
            set (p, ids::timing, 0.0f);
            auto a = tone (0.1, 2, 220.0);
            p.prepareToPlay (48000.0, 512);
            run (p, a);
            play ({ { 0.0, 0.0 }, { 8.0, 1.0 } }, 8.0);
            snapshot (*editor, folder.getChildFile ("late.png"));
            set (p, ids::timing, 1.0f);
            for (int i = 0; i < 16; ++i)
            {
                set (p, ids::pedal, i % 2 == 0 ? 0.0f : 0.5f);
                auto b = tone (0.032, 2, 220.0);
                run (p, b);
                panel.refresh();
            }
            snapshot (*editor, folder.getChildFile ("steps.png"));
            p.setPlayHead (nullptr);
            auto b = tone (0.1, 2, 220.0);
            run (p, b);
        }
        button (*editor, "2 octaves down")->onClick();
        play ({ { 0.0, 0.0 }, { 1.0, 0.0 }, { 3.6, 1.0 }, { 4.0, 1.0 }, { 4.4, 0.5 }, { 5.0, 0.5 } }, 5.0);
        button (*editor, "Chords")->onClick();
        button (*editor, "Studio")->onClick();
        panel.refresh();
        snapshot (*editor, folder.getChildFile ("down.png"));
        button (*editor, "5th to 6th up")->onClick();
        play ({ { 0.0, 0.0 }, { 1.0, 0.0 }, { 1.4, 1.0 }, { 2.4, 1.0 }, { 2.8, 0.0 }, { 3.6, 0.0 }, { 4.0, 1.0 }, { 5.0, 1.0 } }, 11.0);
        snapshot (*editor, folder.getChildFile ("harmony.png"));
        button (*editor, "Deep")->onClick();
        play ({ { 0.0, 0.0 }, { 1.0, 0.0 }, { 3.0, 0.6 }, { 5.0, 0.6 } }, 5.0);
        snapshot (*editor, folder.getChildFile ("detune.png"));
        button (*editor, "1 octave up")->onClick();
        set (p, ids::bypass, 1.0f);
        play ({ { 0.0, 0.0 }, { 1.0, 0.0 }, { 3.0, 0.6 }, { 5.0, 0.6 } }, 5.0);
        snapshot (*editor, folder.getChildFile ("bypassed.png"));
        editor->setSize (Panel::width * 3 / 4, Panel::height * 3 / 4);
        snapshot (*editor, folder.getChildFile ("small.png"));
    }

    // Last, because the message loop can only be stopped once.
    {
        Processor p;
        set (p, ids::timing, 0.0f);
        p.prepareToPlay (48000.0, 512);
        set (p, ids::timing, 1.0f);
       #if JUCE_MAC
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.3, false);   // a command-line program has no application to run
       #else
        juce::MessageManager::callAsync ([] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
       #endif
        check (p.getLatencySamples() > 4000, "switching to Studio tells Logic about its delay, " + std::to_string (p.getLatencySamples()) + " samples");
    }

    return finish();
}
