// Pitchy by Hiccup Audio
// SPDX-License-Identifier: AGPL-3.0-or-later
//
// Loads the installed Audio Unit the way Logic does and automates it in every way an Audio Unit can
// be automated, to see whether bends land where they were drawn. macOS only.
#include "measure.h"

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <functional>
#include <map>

namespace
{
constexpr double rate = 48000.0;
constexpr int longest = 2048;

// One mono instance in front of a 440 Hz tone.
class Host
{
public:
    Host()
    {
        AudioComponentDescription wanted { kAudioUnitType_Effect, 'Ptch', 'Hicc', 0, 0 };
        const auto component = AudioComponentFindNext (nullptr, &wanted);
        if (component == nullptr || AudioComponentInstanceNew (component, &unit) != noErr)
            return;
        AudioStreamBasicDescription format {};
        format.mSampleRate = rate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
        format.mBytesPerPacket = format.mBytesPerFrame = sizeof (float);
        format.mFramesPerPacket = format.mChannelsPerFrame = 1;
        format.mBitsPerChannel = 32;
        const UInt32 most = longest;
        const AURenderCallbackStruct input { [] (void*, AudioUnitRenderActionFlags*, const AudioTimeStamp* time, UInt32, UInt32 count, AudioBufferList* to) -> OSStatus
        {
            for (UInt32 b = 0; b < to->mNumberBuffers; ++b)
                for (UInt32 i = 0; i < count; ++i)
                    static_cast<float*> (to->mBuffers[b].mData)[i] = 0.2f * (float) std::sin (2.0 * 3.14159265358979323846 * 440.0 * (time->mSampleTime + i) / rate);
            return noErr;
        }, nullptr };
        ready = set (kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, format) && set (kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, format)
             && set (kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, most) && set (kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, input)
             && AudioUnitInitialize (unit) == noErr;

        UInt32 size = 0;
        AudioUnitGetPropertyInfo (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nullptr);
        std::vector<AudioUnitParameterID> ids (size / sizeof (AudioUnitParameterID));
        AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, ids.data(), &size);
        for (const auto id : ids)
        {
            AudioUnitParameterInfo info {};
            size = sizeof (info);
            if (AudioUnitGetProperty (unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &info, &size) == noErr && info.cfNameString != nullptr)
            {
                char name[64] {};
                CFStringGetCString (info.cfNameString, name, sizeof (name), kCFStringEncodingUTF8);
                parameters[name] = id;
            }
        }
    }
    ~Host()
    {
        if (unit != nullptr)
            AudioComponentInstanceDispose (unit);
    }

    double latency() const
    {
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.2, false);   // it may have a message to deliver first
        Float64 seconds = 0.0;
        UInt32 size = sizeof (seconds);
        AudioUnitGetProperty (unit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &seconds, &size);
        return seconds;
    }

    void move (const char* name, float value, int at = 0) { AudioUnitSetParameter (unit, parameters[name], kAudioUnitScope_Global, 0, value, (UInt32) at); }
    void jump (const char* name, int at, float value)
    {
        AudioUnitParameterEvent e {};
        e.scope = kAudioUnitScope_Global;
        e.parameter = parameters[name];
        e.eventType = kParameterEvent_Immediate;
        e.eventValues.immediate.bufferOffset = (UInt32) at;
        e.eventValues.immediate.value = value;
        AudioUnitScheduleParameters (unit, &e, 1);
    }
    void ramp (const char* name, int at, int over, float from, float to)
    {
        AudioUnitParameterEvent e {};
        e.scope = kAudioUnitScope_Global;
        e.parameter = parameters[name];
        e.eventType = kParameterEvent_Ramped;
        e.eventValues.ramp.startBufferOffset = at;
        e.eventValues.ramp.durationInFrames = (UInt32) over;
        e.eventValues.ramp.startValue = from;
        e.eventValues.ramp.endValue = to;
        AudioUnitScheduleParameters (unit, &e, 1);
    }

    // `ahead` is called before each block, and may shorten it.
    Audio play (double seconds, int block, const std::function<void (int first, int& count)>& ahead)
    {
        Audio out ((size_t) (seconds * rate));
        for (int i = 0; i < (int) out.size();)
        {
            int count = std::min (block, (int) out.size() - i);
            ahead (i, count);
            AudioUnitRenderActionFlags flags = 0;
            AudioTimeStamp time {};
            time.mSampleTime = i;
            time.mFlags = kAudioTimeStampSampleTimeValid;
            AudioBufferList list {};
            list.mNumberBuffers = 1;
            list.mBuffers[0] = { 1, (UInt32) count * (UInt32) sizeof (float), out.data() + i };
            ready = AudioUnitRender (unit, &flags, &time, 0, (UInt32) count, &list) == noErr && ready;
            i += count;
        }
        return out;
    }

    AudioUnit unit = nullptr;
    bool ready = false;
    std::map<std::string, AudioUnitParameterID> parameters;

private:
    template <typename T>
    bool set (AudioUnitPropertyID id, AudioUnitScope scope, const T& value) { return AudioUnitSetProperty (unit, id, scope, 0, &value, sizeof (value)) == noErr; }
};
} // namespace

int main()
{
    constexpr int start = 48147, over = 2880;   // a swoop of an octave, 60 ms long, that starts in the middle of nowhere
    const auto line = [] (int i) { return (float) std::clamp ((double) (i - start) / over, 0.0, 1.0); };
    {
        Host h;
        check (h.unit != nullptr, "the Audio Unit is installed");
        check (h.ready, "and starts up");
        if (! h.ready)
            return finish();
        check (h.parameters.count ("Pedal") == 1 && h.parameters.count ("Bypass") == 1, "it has a Pedal and a Bypass to automate");
        check (std::abs (h.latency() - 4864.0 / rate) < 1.0e-6, "it says how far it is behind, " + text (h.latency() * 1000.0) + " ms");
    }

    enum class Way { everyBlock, cutBlocks, corners, steps, ramps };
    const char* names[] = { "a value for every block", "blocks cut at the corners", "values with their place in the block", "values sent to the sample", "ramps" };
    for (const int block : { 128, 1024 })
        for (const auto way : { Way::everyBlock, Way::cutBlocks, Way::corners, Way::steps, Way::ramps })
        {
            Host h;
            const double late = h.latency();
            const auto out = h.play (1.6, block, [&] (int first, int& count)
            {
                if (way == Way::cutBlocks)
                    for (const int corner : { start, start + over })
                        if (corner > first && corner < first + count)
                            count = corner - first;
                if (way == Way::everyBlock || way == Way::cutBlocks || way == Way::corners)
                    h.move ("Pedal", line (first));
                if (way == Way::everyBlock || way == Way::cutBlocks)
                    return;
                if (way == Way::corners)
                {
                    for (const int corner : { start, start + over })
                        if (corner > first && corner < first + count)
                            h.move ("Pedal", line (corner), corner - first);
                }
                else if (way == Way::steps)
                {
                    for (int i = start; i <= start + over; i += 48)
                        if (i >= first && i < first + count)
                            h.jump ("Pedal", i - first, line (i));
                }
                else if (first < start + over && first + count > start)
                    h.ramp ("Pedal", start - first, over, 0.0f, 1.0f);
            });
            double worst = 0.0;
            for (const double part : { 0.25, 0.5, 0.75 })
                worst = std::max (worst, 1000.0 * std::abs (timeOf (out, rate, 0.9, 12.0 * part, true) - (start + part * over) / rate - late));
            check (h.ready && worst < 1.0, std::string ("a drawn swoop, ") + names[(int) way] + ", blocks of " + std::to_string (block) + ": within " + text (worst) + " ms");
        }

    // Jumps, one of them on the edge of a block, and heights that a mouse can't get quite right.
    for (const int block : { 128, 1024 })
        for (const bool cut : { true, false })
        {
            const std::vector<std::pair<int, float>> jumps { { 0, 0.01f }, { 20147, 0.575f }, { 31001, 0.24f }, { 40960, 0.99f }, { 52345, 0.42f } };   // 0.1, 6.9, 2.9, 11.9 and 5.0 semitones
            Host h;
            const double late = h.latency();
            const auto out = h.play (1.5, block, [&] (int first, int& count)
            {
                for (const auto& [at, height] : jumps)
                {
                    if (at == first)
                        h.move ("Pedal", height);
                    else if (at > first && at < first + count)
                    {
                        if (cut)
                            count = at - first;
                        else
                            h.move ("Pedal", height, at - first);
                    }
                }
            });
            double worst = 0.0;
            for (size_t i = 1; i < jumps.size(); ++i)
            {
                const double when = jumps[i].first / rate + late, from = std::round (12.0 * jumps[i - 1].second), to = std::round (12.0 * jumps[i].second);
                worst = std::max (worst, 1000.0 * std::abs (timeOf (out, rate, when - 0.02, 0.5 * (from + to), to > from) - when));
            }
            check (h.ready && worst < 1.5, std::string ("drawn jumps, ") + names[cut ? 1 : 2] + ", blocks of " + std::to_string (block) + ": within " + text (worst) + " ms");
        }
    {
        Host h;
        const double late = h.latency();
        h.move ("Pedal", 1.0f);
        const auto out = h.play (1.6, 1024, [&] (int first, int& count)
        {
            if (start >= first && start < first + count)
                h.jump ("Bypass", start - first, 1.0f);
        });
        const double by = 1000.0 * (timeOf (out, rate, 0.9, 6.0, false) - start / rate - late);
        check (h.ready && std::abs (by) < 4.0, "a drawn switch: " + text (by) + " ms late");
    }
    return finish();
}
