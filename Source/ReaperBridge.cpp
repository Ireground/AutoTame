#include "ReaperBridge.h"
#include <pluginterfaces/base/funknown.h>

namespace
{
    // Layout from REAPER SDK's reaper_vst3_interfaces.h (REAPER 5.02+)
    class IReaperHostApplication : public Steinberg::FUnknown
    {
    public:
        virtual void* PLUGIN_API getReaperApi (Steinberg::CStringA funcname) = 0;
        virtual void* PLUGIN_API getReaperParent (Steinberg::uint32 w) = 0; // 1 track, 2 take, 3 project
        virtual void* PLUGIN_API reaperExtended (Steinberg::uint32 call, void* p1, void* p2, void* p3) = 0;
    };

    const Steinberg::TUID reaperHostIID = INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);

    IReaperHostApplication* asReaper (void* p) { return static_cast<IReaperHostApplication*> (p); }

    using CreateAccFn  = void* (*) (void* track);
    using DestroyAccFn = void (*) (void* acc);
    using AccTimeFn    = double (*) (void* acc);
    using AccSamplesFn = int (*) (void* acc, int samplerate, int numchannels, double starttime, int numsamples, double* buf);
}

ReaperBridge::~ReaperBridge()
{
    end();
    if (host != nullptr)
        asReaper (host)->release();
}

void ReaperBridge::setHostContext (Steinberg::FUnknown* hostContext)
{
    if (hostContext == nullptr || host != nullptr)
        return;

    void* obj = nullptr;
    if (hostContext->queryInterface (reaperHostIID, &obj) == Steinberg::kResultOk && obj != nullptr)
        host = obj;   // keep the reference; released in destructor
}

bool ReaperBridge::begin (double sampleRate, juce::String& error)
{
    end();
    if (host == nullptr) { error = "not in REAPER"; return false; }
    auto* h = asReaper (host);
    auto create = reinterpret_cast<CreateAccFn> (h->getReaperApi ("CreateTrackAudioAccessor"));
    auto tStart = reinterpret_cast<AccTimeFn>   (h->getReaperApi ("GetAudioAccessorStartTime"));
    auto tEnd   = reinterpret_cast<AccTimeFn>   (h->getReaperApi ("GetAudioAccessorEndTime"));
    if (create == nullptr || tStart == nullptr || tEnd == nullptr) { error = "this REAPER version can't share track audio"; return false; }

    void* track = h->getReaperParent (1);
    if (track == nullptr) { error = "AutoTame is not on a track (master or input FX?)"; return false; }

    accessor = create (track);
    if (accessor == nullptr) { error = "REAPER couldn't read this track"; return false; }
    rate = sampleRate > 0 ? sampleRate : 48000.0;
    t0 = tStart (accessor);
    t1 = tEnd (accessor);
    pos = t0;
    if (! (t1 - t0 > 5.0)) { end(); error = "no audio items on this track"; return false; }
    return true;
}

bool ReaperBridge::read (std::vector<float>& dest, double secondsPerCall)
{
    if (host == nullptr || accessor == nullptr) return false;
    auto samples = reinterpret_cast<AccSamplesFn> (asReaper (host)->getReaperApi ("GetAudioAccessorSamples"));
    if (samples == nullptr) return false;

    const double until = std::min (t1, pos + secondsPerCall);
    const int chunk = 8192;
    buf.resize ((size_t) chunk * 2);
    while (pos < until)
    {
        const int want = (int) std::min ((double) chunk, std::ceil ((until - pos) * rate));
        if (want <= 0) break;
        const int ok = samples (accessor, (int) rate, 2, pos, want, buf.data());
        for (int i = 0; i < want; ++i)
            dest.push_back (ok > 0 ? (float) (0.5 * (buf[(size_t) i * 2] + buf[(size_t) i * 2 + 1])) : 0.0f);
        pos += want / rate;
    }
    return pos < t1 - 1.0e-6;
}

float ReaperBridge::progress() const
{
    return t1 > t0 ? (float) juce::jlimit (0.0, 1.0, (pos - t0) / (t1 - t0)) : 0.0f;
}

void ReaperBridge::end()
{
    if (accessor != nullptr && host != nullptr)
        if (auto destroy = reinterpret_cast<DestroyAccFn> (asReaper (host)->getReaperApi ("DestroyAudioAccessor")))
            destroy (accessor);
    accessor = nullptr;
}
