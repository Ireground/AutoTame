#pragma once
// Talks to REAPER through its VST3 extension so AutoTame can read the audio of the
// track it sits on (Learn whole song). In other hosts this simply does nothing.

#include <juce_core/juce_core.h>
#include <vector>

namespace Steinberg { class FUnknown; }

class ReaperBridge
{
public:
    ReaperBridge() = default;
    ~ReaperBridge();

    void setHostContext (Steinberg::FUnknown* hostContext);
    bool isReaper() const noexcept { return host != nullptr; }

    // Reads the audio items of this plugin's track (before the track's FX), as mono.
    // Call begin() then read() repeatedly on the message thread until it returns false.
    bool begin (double sampleRate, juce::String& error);
    bool read (std::vector<float>& dest, double secondsPerCall);   // false when finished
    float progress() const;
    void end();

private:
    void* host = nullptr;   // reaper::IReaperHostApplication*
    void* accessor = nullptr;
    double rate = 48000, t0 = 0, t1 = 0, pos = 0;
    std::vector<double> buf;
    JUCE_DECLARE_NON_COPYABLE (ReaperBridge)
};
