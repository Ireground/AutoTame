#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Engine.h"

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
struct UiSnapshot
{
    std::array<at::BandInfo, at::Engine::kMaxBands> bands {};
    float lowCutHz = 0.0f, lowCutMix = 0.0f, makeupDb = 0.0f, pitchHz = 0.0f;
};

class AutoTameProcessor : public juce::AudioProcessor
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

    //==========================================================================
    // GUI side
    void startLearning();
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

    double sr = 48000;
    at::Engine engine;
    at::Analyzer analyzer;
    AnalysisThread worker { *this };

    // audio -> analysis
    juce::AbstractFifo fifo { 1 << 18 };
    std::vector<float> fifoBuf = std::vector<float> ((size_t) (1 << 18), 0.0f);
    std::vector<float> monoTmp;

    // analysis -> audio
    juce::SpinLock resultLock;
    at::AnalysisResult pendingResult;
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
    std::atomic<float> voicedSeconds { 0.0f };
    std::array<std::atomic<int>, at::Engine::kMaxBands> enableCmd;
    std::atomic<int> listenBand { -1 };

    std::atomic<float>* pAmount, *pSpeed, *pKeep, *pLowCut, *pAutoGain, *pDelta, *pOut;
    float outSmoothed = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoTameProcessor)
};
