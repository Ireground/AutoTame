#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Engine.h"
#include "WholeSong.h"
#include "ReaperBridge.h"

class AutoTameProcessor;

//==============================================================================
// Runs the Vox Check analysis on a background thread while learning.
class AnalysisThread : public juce::Thread
{
public:
    explicit AnalysisThread (AutoTameProcessor& p) : juce::Thread ("AutoTame analysis"), proc (p) {}
    void run() override;
private:
    AutoTameProcessor& proc;
};

//==============================================================================
// Learn whole song: analyses the audio read from the track, off the audio thread.
class WholeSongThread : public juce::Thread
{
public:
    explicit WholeSongThread (AutoTameProcessor& p) : juce::Thread ("AutoTame whole song"), proc (p) {}
    void run() override;
private:
    AutoTameProcessor& proc;
};

//==============================================================================
struct UiSnapshot
{
    std::array<at::BandInfo, at::Engine::kMaxBands> bands {};
    float lowCutHz = 0.0f, lowCutMix = 0.0f, makeupDb = 0.0f, pitchHz = 0.0f;
};

class AutoTameProcessor : public juce::AudioProcessor,
                          public juce::VST3ClientExtensions,
                          private juce::Timer
{
public:
    AutoTameProcessor();
    ~AutoTameProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "AutoTame"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    void setIHostApplication (Steinberg::FUnknown* h) override { reaper.setHostContext (h); }

    //==========================================================================
    // GUI side
    enum LearnMode { modeNone = 0, modeFresh = 1, modeAdd = 2, modeWhole = 3 };
    enum WholeState { wholeIdle = 0, wholeReading = 1, wholeAnalysing = 2, wholeArmed = 3 };
    void startLearning (bool addToLearned = false);
    void startWholeSong();
    void cancelWholeSong();
    int  getLearnMode() const { return learnMode.load(); }
    int  getWholeState() const { return wholeState.load(); }
    float getWholeProgress() const { return wholeProgress.load(); }
    juce::String getWholeMessage() const { const juce::SpinLock::ScopedLockType sl (msgLock); return wholeMessage; }
    void removeBand (int index);
    void stopLearning();
    bool isLearning() const { return learning.load(); }
    void clearBands();
    void setBandEnabled (int index, bool on);
    void setListenBand (int index) { listenBand.store (index); }
    int  getListenBand() const { return listenBand.load(); }

    UiSnapshot getSnapshot();
    float learnedSeconds() const { return voicedSeconds.load(); }

    juce::ValueTree bandsToTree();
    void bandsFromTree (const juce::ValueTree& t);   // restore (project or profile file)

    // Live input for the spectrum display
    static constexpr int kScopeSize = 4096;
    std::array<float, kScopeSize> scope {};
    std::atomic<int> scopePos { 0 };
    double getSampleRateSafe() const { return sr; }

    std::atomic<int> editorWidth { 940 }, editorHeight { 600 };

private:
    friend class AnalysisThread;
    friend class WholeSongThread;
    void timerCallback() override;          // reads the track for Learn whole song
    void setWholeMessage (const juce::String& m) { const juce::SpinLock::ScopedLockType sl (msgLock); wholeMessage = m; }
    void publishBands (const std::array<at::BandInfo, at::Engine::kMaxBands>& bands, float lowCut);

    double sr = 48000;
    at::Engine engine;
    at::Analyzer analyzer, segAnalyzer;
    AnalysisThread worker { *this };
    WholeSongThread wholeWorker { *this };
    ReaperBridge reaper;
    std::vector<float> wholeAudio;
    std::atomic<bool> wholeCancel { false };
    std::atomic<float> wholeProgress { 0.0f };
    std::atomic<int> wholeState { wholeIdle };
    mutable juce::SpinLock msgLock;
    juce::String wholeMessage;
    bool wasPlaying = false;

    // audio -> analysis
    juce::AbstractFifo fifo { 1 << 18 };
    std::vector<float> fifoBuf = std::vector<float> ((size_t) (1 << 18), 0.0f);
    std::vector<float> monoTmp;

    // analysis -> audio
    juce::SpinLock resultLock;
    at::AnalysisResult pendingResult;
    bool pendingLockAfter = false, pendingFinal = false;
    std::atomic<int> resultVersion { 0 };
    int appliedVersion = 0;

    // restore -> audio
    juce::SpinLock restoreLock;
    std::array<at::BandInfo, at::Engine::kMaxBands> restoreBands {};
    float restoreLowCut = 0.0f;
    std::atomic<bool> restorePending { false };

    // audio -> GUI
    juce::SpinLock snapLock;
    UiSnapshot snap;
    int snapCounter = 0;

    std::atomic<bool> learning { false }, learnResetRequest { false }, learnFinishRequest { false };
    std::atomic<bool> clearRequest { false };
    std::atomic<int> learnMode { modeNone }, lockCmd { 0 };   // lockCmd: 1 lock all, 2 unlock all
    std::array<std::atomic<bool>, at::Engine::kMaxBands> removeCmd;
    std::atomic<float> voicedSeconds { 0.0f };
    std::array<std::atomic<int>, at::Engine::kMaxBands> enableCmd;
    std::atomic<int> listenBand { -1 };

    std::atomic<float>* pAmount, *pSpeed, *pKeep, *pLowCut, *pAutoGain, *pDelta, *pOut;
    float outSmoothed = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoTameProcessor)
};
