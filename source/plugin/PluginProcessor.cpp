// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::String describePedal (int index, float position)
{
    const auto& s = pitchy::settings[(size_t) juce::jlimit (0, pitchy::settingCount - 1, index)];
    if (s.group == pitchy::Group::detune)
        return juce::String (juce::roundToInt (position * 100.0f)) + "%";
    const float semitones = pitchy::moveFor (s, position).semitones;
    const juce::String sign (semitones > 0.04f ? "+" : (semitones < -0.04f ? "-" : ""));
    return sign + juce::String (std::abs (semitones), 1) + " semitones";
}

float exactPedal (int index, float position)
{
    const auto& s = pitchy::settings[(size_t) juce::jlimit (0, pitchy::settingCount - 1, index)];
    return s.group == pitchy::Group::detune ? position : juce::jlimit (0.0f, 1.0f, (std::round (pitchy::semitonesFor (s, position)) - s.toeUp) / (s.toeDown - s.toeUp));
}

float parsePedal (int index, const juce::String& text, float otherwise)
{
    const auto& s = pitchy::settings[(size_t) juce::jlimit (0, pitchy::settingCount - 1, index)];
    const auto plain = text.replaceCharacter (',', '.').replace (juce::String::charToString (0x2212), "-").trim();
    if (! plain.containsAnyOf ("0123456789"))
        return otherwise;
    const float number = plain.retainCharacters ("+-.0123456789").getFloatValue();
    if (s.group == pitchy::Group::detune || plain.containsChar ('%'))
        return juce::jlimit (0.0f, 1.0f, number * 0.01f);
    // "7" on a setting that bends down means 7 down.
    const bool unsignedDown = ! plain.containsAnyOf ("+-") && juce::jmax (s.toeUp, s.toeDown) <= 0.0f;
    return juce::jlimit (0.0f, 1.0f, ((unsignedDown ? -number : number) - s.toeUp) / (s.toeDown - s.toeUp));
}

juce::AudioProcessorValueTreeState::ParameterLayout Processor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    // Logic shows this text beside the automation line, so it says what you will hear.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ids::pedal, 1 }, "Pedal", NormalisableRange<float> (0.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([this] (float v, int) { return describePedal (settingNow.load (std::memory_order_relaxed), v); })
            .withValueFromStringFunction ([this] (const String& t) { return parsePedal (settingNow.load (std::memory_order_relaxed), t, 0.0f); })));
    StringArray names;
    for (const auto& s : pitchy::settings)
        names.add (s.name);
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::setting, 1 }, "Setting", names, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::sound, 1 }, "Sound", StringArray { "Classic", "Chords", "1989" }, 0));
    // Changing this changes the delay, which Logic only takes in when playback starts. Not one to automate.
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::timing, 1 }, "Timing", StringArray { "Live", "Studio" }, 1, AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::bypass, 1 }, "Bypass", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::exact, 2 }, "Exact notes", true, AudioParameterBoolAttributes().withAutomatable (false)));
    return layout;
}

Processor::Processor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "Pitchy", createLayout())
{
    pedal = state.getRawParameterValue (ids::pedal);
    setting = state.getRawParameterValue (ids::setting);
    sound = state.getRawParameterValue (ids::sound);
    timing = state.getRawParameterValue (ids::timing);
    bypass = state.getRawParameterValue (ids::bypass);
    exact = state.getRawParameterValue (ids::exact);
    bypassParameter = dynamic_cast<juce::AudioParameterBool*> (state.getParameter (ids::bypass));
    automatable = { state.getParameter (ids::pedal), state.getParameter (ids::setting), state.getParameter (ids::sound), state.getParameter (ids::bypass) };
    state.addParameterListener (ids::setting, this);
    state.addParameterListener (ids::timing, this);
    automatable[movesPedal]->addListener (this);
    engine.prepare (48000.0, 2);
}

Processor::~Processor()
{
    cancelPendingUpdate();
    automatable[movesPedal]->removeListener (this);
    state.removeParameterListener (ids::setting, this);
    state.removeParameterListener (ids::timing, this);
}

void Processor::parameterChanged (const juce::String& id, float value)
{
    if (id == ids::setting)
        settingNow.store (juce::roundToInt (value), std::memory_order_relaxed);
    else
        triggerAsyncUpdate();
}

// The window says when it takes hold of the pedal. Any other move comes from the host.
void Processor::parameterGestureChanged (int, bool starting) { held = starting; }
void Processor::parameterValueChanged (int, float)
{
    movedByHand = held.load();
    if (! held)
        lastAutomated = juce::Time::getMillisecondCounter();
}
bool Processor::isPedalAutomated() const noexcept { return playing && juce::Time::getMillisecondCounter() - lastAutomated < 1500; }

void Processor::handleAsyncUpdate()
{
    setLatencySamples (engine.latency (timing->load() > 0.5f ? pitchy::Timing::studio : pitchy::Timing::live));
}

bool Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    return in == layouts.getMainOutputChannelSet() && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void Processor::prepareToPlay (double sampleRate, int)
{
    const juce::ScopedLock lock (getCallbackLock());
    eventCount = 0;
    unfinished = {};
    heardCount = blockCount = shortCount = 0;
    longest = lately = 0;
    lastLength = half = halfLongest = 0;
    rate = sampleRate;
    engine.prepare (sampleRate, juce::jlimit (1, 2, getMainBusNumInputChannels()));
    setLatencySamples (engine.latency (timing->load() > 0.5f ? pitchy::Timing::studio : pitchy::Timing::live));
}

void Processor::reset()
{
    const juce::ScopedLock lock (getCallbackLock());
    eventCount = 0;
    unfinished = {};
    engine.reset();
}

void Processor::automated (const juce::AudioProcessorParameter& parameter, int at, int over, float from, float to)
{
    const int i = eventCount.load (std::memory_order_relaxed);
    if (i == mostEvents)
        return;     // the parameter still gets there, if only at the start of a block
    for (size_t w = 0; w < automatable.size(); ++w)
        if (const auto* p = automatable[w]; p == &parameter)
        {
            const float before = over > 0 ? from : p->getValue();
            events[(size_t) i] = { (What) w, at, over, p->convertFrom0to1 (before), p->convertFrom0to1 (to) };
            eventCount.store (i + 1, std::memory_order_release);
        }
}

// Turns `c` back to how things stood when the block started, and adds what happens in it.
void Processor::addEvents (pitchy::Controls& c, int length)
{
    const int count = eventCount.exchange (0, std::memory_order_acquire);
    int moveCount = 0, switchCount = 0;
    bool placed = false;     // somewhere in the block, rather than at its start
    pitchy::Switch now { 0, c.setting, c.sound, c.on };
    const auto turn = [&now] (What what, float value)
    {
        if (what == picksSetting)
            now.setting = juce::jlimit (0, pitchy::settingCount - 1, juce::roundToInt (value));
        else if (what == picksSound)
            now.sound = (pitchy::Sound) juce::jlimit (0, 2, juce::roundToInt (value));
        else if (what == bypasses)
            now.on = value < 0.5f;
    };
    for (int i = count; --i >= 0;)
        turn (events[(size_t) i].what, events[(size_t) i].from);
    c.setting = now.setting;
    c.sound = now.sound;
    c.on = now.on;

    // They come in order, or close to it.
    for (int i = 1; i < count; ++i)
        for (auto k = (size_t) i; k > 0 && events[k].at < events[k - 1].at; --k)
            std::swap (events[k], events[k - 1]);
    for (int i = 0; i < count; ++i)
    {
        const auto& e = events[(size_t) i];
        if (e.what == movesPedal)
        {
            moves[(size_t) moveCount++] = { e.at, e.over, e.from, e.to };
            placed = placed || e.at > 0 || e.over > 0;
        }
        else
        {
            turn (e.what, e.to);
            now.at = e.at;
            switches[(size_t) switchCount++] = now;
        }
    }
    // A single value for the start of the block says no more than the parameter itself. And a ramp
    // that was sent once, for more than one block, carries on until the host says something else.
    if (moveCount > 0 && ! placed)
        moveCount = 0;
    else if (moveCount == 0 && unfinished.over > 0 && juce::approximatelyEqual (unfinished.to, c.pedal))
        moves[(size_t) moveCount++] = unfinished;
    unfinished = {};
    if (moveCount > 0)
    {
        lastAutomated = juce::Time::getMillisecondCounter();
        if (auto last = moves[(size_t) moveCount - 1]; last.at + last.over > length)
        {
            last.at -= length;
            unfinished = last;
        }
    }
    onRamp = unfinished.over > 0 ? unfinished.from - (unfinished.to - unfinished.from) * (float) unfinished.at / (float) unfinished.over : -1.0f;

    c.moves = moves.data();
    c.moveCount = moveCount;
    c.switches = switches.data();
    c.switchCount = switchCount;
}

void Processor::render (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int channels = juce::jmin (2, getMainBusNumInputChannels(), buffer.getNumChannels());
    for (int c = channels; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, total);
    if (channels == 0 || total == 0)
        return;

    pitchy::Controls c;
    c.setting = juce::jlimit (0, pitchy::settingCount - 1, juce::roundToInt (setting->load (std::memory_order_relaxed)));
    c.sound = (pitchy::Sound) juce::jlimit (0, 2, juce::roundToInt (sound->load (std::memory_order_relaxed)));
    c.timing = timing->load (std::memory_order_relaxed) > 0.5f ? pitchy::Timing::studio : pitchy::Timing::live;
    c.pedal = juce::jlimit (0.0f, 1.0f, pedal->load (std::memory_order_relaxed));
    c.on = bypass->load (std::memory_order_relaxed) < 0.5f;
    c.byHand = movedByHand.load (std::memory_order_relaxed);
    c.exact = isExact();
    addEvents (c, total);
    if (forceBypass)
    {
        c.on = false;
        c.switchCount = 0;
    }
    double time = 0.0;
    if (const auto* head = getPlayHead())
        if (const auto position = head->getPosition())
        {
            playing = position->getIsPlaying();
            time = position->getTimeInSeconds().orFallback (0.0);
        }
    takeDown (c, total, time);

    float* pointers[2] = { buffer.getWritePointer (0), channels > 1 ? buffer.getWritePointer (1) : nullptr };
    engine.process (pointers, total, c);
    told.store (engine.told(), std::memory_order_relaxed);
}

void Processor::takeDown (const pitchy::Controls& c, int length, double time)
{
    ++blockCount;
    if (length > longest)
        longest = length;
    else if (length < longest)
        ++shortCount;
    half += length;
    halfLongest = juce::jmax (halfLongest, length);
    if (length > lately || 2 * half > rate)
        lately = halfLongest;
    if (2 * half > rate)
        half = halfLongest = 0;
    if (c.moveCount > 0 || ! juce::approximatelyEqual (c.pedal, lastPedal))
    {
        const auto n = heardCount.load (std::memory_order_relaxed);
        auto& h = heard[n % mostHeard];
        h = { time, length, lastLength, lastPedal, c.pedal, c.moveCount, 0, 0 };
        if (c.moveCount > 0)
        {
            h.at = c.moves[0].at;
            h.over = c.moves[0].over;
        }
        heardCount.store (n + 1, std::memory_order_release);
    }
    lastPedal = c.pedal;
    lastLength = length;
}

juce::String Processor::automationReport() const
{
    const auto how = lineIsTold();
    juce::StringArray lines {
        "Pitchy " JucePlugin_VersionString ", what " + juce::String (juce::PluginHostType().getHostDescription()) + " has said about the pedal",
        juce::String (timing->load() > 0.5f ? "Studio" : "Live") + ", " + juce::String (rate.load(), 0) + " Hz, blocks of up to " + juce::String (longest.load()) + " samples; " + juce::String (shortCount.load()) + " of " + juce::String (blockCount.load()) + " are shorter",
        how == pitchy::Told::exactly ? "The line comes to the sample." : (how == pitchy::Told::onceABlock ? "The line comes once a block." : "Not clear yet how the line comes."),
        "seconds    block  before  pedal from  to      sent for a moment in the block"
    };
    const auto count = heardCount.load (std::memory_order_acquire);
    for (auto i = count > mostHeard ? count - mostHeard : 0; i < count; ++i)
    {
        const auto& h = heard[i % mostHeard];
        lines.add (juce::String (h.time, 5).paddedRight (' ', 11) + juce::String (h.length).paddedRight (' ', 7) + juce::String (h.before).paddedRight (' ', 8) + juce::String (h.from, 5).paddedRight (' ', 12) + juce::String (h.to, 5).paddedRight (' ', 8)
                   + (h.events > 0 ? juce::String (h.events) + ", the first at " + juce::String (h.at) + " over " + juce::String (h.over) : juce::String ("-")));
    }
    return lines.joinIntoString ("\n") + "\n";
}

void Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) { render (buffer, false); }
void Processor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) { render (buffer, true); }

void Processor::getStateInformation (juce::MemoryBlock& destination)
{
    auto tree = state.copyState();
    tree.setProperty ("version", 3, nullptr);
    tree.setProperty ("windowScale", windowScale.load(), nullptr);
    tree.setProperty ("byHand", movedByHand.load(), nullptr);
    tree.setProperty ("notesClosed", notesClosed.load(), nullptr);
    if (const auto xml = tree.createXml())
        copyXmlToBinary (*xml, destination);
}

void Processor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    windowScale = juce::jlimit (0.9f, 2.0f, (float) tree.getProperty ("windowScale", 1.0f));
    notesClosed = tree.getProperty ("notesClosed", 0);
    // Version 1.0 started out in Live, where a drawn bend can't be on time, and saved no version number.
    if (! tree.hasProperty ("version"))
    {
        auto saved = tree.getChildWithProperty ("id", ids::timing);
        cameFromLive = saved.isValid() && (float) saved.getProperty ("value") < 0.5f;
        saved.setProperty ("value", 1.0f, nullptr);
    }
    // What was drawn by ear before there were exact notes stays as it was.
    if (! tree.getChildWithProperty ("id", ids::exact).isValid())
        tree.appendChild ({ "PARAM", { { "id", ids::exact }, { "value", 0.0f } } }, nullptr);
    state.replaceState (tree);
    movedByHand = tree.getProperty ("byHand", false);
}

juce::AudioProcessorEditor* Processor::createEditor() { return new Editor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }
