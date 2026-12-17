// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Tests of the real plug-in class and its window.
//   pitchy_plugin_tests snapshot <folder>   also renders the window to PNG files
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cstdio>

#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    failures += ok ? 0 : 1;
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
}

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
        check (p.getLatencySamples() == 0, "Live reports no delay");
        juce::StringArray automatable;
        for (auto* q : p.getParameters())
            if (q->isAutomatable())
                automatable.add (q->getName (50));
        check (automatable == juce::StringArray { "Pedal", "Setting", "Sound", "Bypass" }, "Logic can automate " + automatable.joinIntoString (", "));
    }

    // What Logic prints beside the automation line.
    {
        Processor p;
        auto* pedal = p.parameters().getParameter (ids::pedal);
        check (pedal->getText (0.5f, 0) == "+6.0 semitones", "halfway up an octave reads " + pedal->getText (0.5f, 0));
        set (p, ids::setting, 9.0f);
        check (pedal->getText (1.0f, 0) == "-36.0 semitones", "toe down on 3 octaves down reads " + pedal->getText (1.0f, 0));
        check (pedal->getText (0.0f, 0) == "0.0 semitones", "toe up reads " + pedal->getText (0.0f, 0));
        set (p, ids::setting, 20.0f);
        check (pedal->getText (0.5f, 0) == "50%", "Detune reads as a level, " + pedal->getText (0.5f, 0));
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
        check (std::abs (pitchOf (a) - 440.0) < 1.0, "toe down, an octave up: 220 Hz comes out at " + juce::String (pitchOf (a), 1));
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
        p.prepareToPlay (48000.0, 512);
        set (p, ids::timing, 1.0f);
       #if JUCE_MAC
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.3, false);   // a command-line program has no application to run
       #else
        juce::MessageManager::callAsync ([] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
        juce::MessageManager::getInstance()->runDispatchLoop();
       #endif
        check (p.getLatencySamples() > 4000, "switching to Studio tells Logic about its delay, " + juce::String (p.getLatencySamples()) + " samples");
    }

    std::printf ("\n%s\n", failures == 0 ? "All good." : "There were failures.");
    return failures == 0 ? 0 : 1;
}
