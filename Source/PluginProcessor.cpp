#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

//==============================================================================
void AnalysisThread::run()
{
    std::vector<float> tmp (8192);
    int sinceAnalysis = 0;
    bool wasLearning = false;

    while (! threadShouldExit())
    {
        wait (25);

        if (proc.learnResetRequest.exchange (false))
        {
            // drop anything left over from an earlier pass
            proc.fifo.reset();
            proc.analyzer.reset();
            proc.segAnalyzer.reset();
            sinceAnalysis = 0;
            proc.voicedSeconds.store (0.0f);
        }

        const bool keep = proc.pKeep->load() > 0.5f;
        const bool learningNow = proc.learning.load();
        const bool active = learningNow || keep;
        const bool whole = learningNow && proc.learnMode.load() == AutoTameProcessor::modeWhole;
        proc.analyzer.setForgetting (keep && ! learningNow);

        int ready = proc.fifo.getNumReady();
        while (ready > 0)
        {
            const int n = std::min (ready, (int) tmp.size());
            int s1, n1, s2, n2;
            proc.fifo.prepareToRead (n, s1, n1, s2, n2);
            if (n1 > 0) std::copy (proc.fifoBuf.begin() + s1, proc.fifoBuf.begin() + s1 + n1, tmp.begin());
            if (n2 > 0) std::copy (proc.fifoBuf.begin() + s2, proc.fifoBuf.begin() + s2 + n2, tmp.begin() + n1);
            proc.fifo.finishedRead (n1 + n2);
            proc.analyzer.push (tmp.data(), n1 + n2);
            if (whole) proc.segAnalyzer.push (tmp.data(), n1 + n2);
            sinceAnalysis += n1 + n2;
            ready -= n1 + n2;
        }
        proc.voicedSeconds.store ((float) proc.analyzer.activeSeconds());

        auto publish = [this] (const at::AnalysisResult& r, bool lockAfter, bool final)
        {
            const juce::SpinLock::ScopedLockType sl (proc.resultLock);
            proc.pendingResult = r;
            proc.pendingLockAfter = lockAfter;
            proc.pendingFinal = final;
            proc.resultVersion.fetch_add (1);
        };

        const bool finish = proc.learnFinishRequest.exchange (false);
        // New bands every second while learning (every 4 s while keep-learning)
        const int every = (int) (proc.sr * (learningNow ? 1.0 : 4.0));
        if (finish || (wasLearning && ! active))
        {
            // Final word. Whole song: the whole-song view is added beside the sections' bands.
            sinceAnalysis = 0;
            at::AnalysisResult r;
            if (proc.analyzer.analyze (r)) publish (r, false, true);
            else                           publish (at::AnalysisResult(), false, true);
        }
        else if (active && sinceAnalysis >= every)
        {
            sinceAnalysis = 0;
            at::AnalysisResult r;
            if (whole)
            {
                // Whole song, listening: learn 30 s sections one after another and keep each one's bands.
                const bool sectionDone = proc.segAnalyzer.activeSeconds() >= 30.0;
                if (proc.segAnalyzer.analyze (r)) publish (r, sectionDone, false);
                if (sectionDone) proc.segAnalyzer.reset();
            }
            else if (proc.analyzer.analyze (r))
                publish (r, false, false);
        }
        wasLearning = active;
    }
}

//==============================================================================
void WholeSongThread::run()
{
    at::WholeSongResult r;
    const bool ok = at::analyseWholeSong (proc.wholeAudio, proc.sr, r, proc.wholeCancel, proc.wholeProgress);
    proc.wholeAudio.clear();
    proc.wholeAudio.shrink_to_fit();
    if (proc.wholeCancel.load()) { proc.wholeState.store (AutoTameProcessor::wholeIdle); return; }
    if (! ok || r.numBands == 0)
    {
        proc.setWholeMessage (ok ? "Whole song: no resonances strong enough to correct. The vocal is in good shape."
                                 : "Whole song: not enough singing found on this track (it needs at least a few seconds).");
        if (ok) proc.publishBands (r.bands, r.lowCutHz);
    }
    else
    {
        proc.publishBands (r.bands, r.lowCutHz);
        proc.setWholeMessage ({});
    }
    proc.voicedSeconds.store (r.voicedSeconds);
    proc.wholeState.store (AutoTameProcessor::wholeIdle);
}

//==============================================================================
static juce::NormalisableRange<float> linRange (float lo, float hi, float step) { return { lo, hi, step }; }

APVTS::ParameterLayout AutoTameProcessor::createLayout()
{
    using namespace juce;
    APVTS::ParameterLayout l;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "amount", 1 }, "Amount", linRange (0.0f, 150.0f, 0.1f), 100.0f,
                                                  AudioParameterFloatAttributes().withLabel ("%")));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "speed", 1 }, "Speed", StringArray { "Smooth", "Normal", "Fast" }, 1));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "keep", 1 }, "Keep Learning", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "lowcut", 1 }, "Low Cut", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "autogain", 1 }, "Auto Gain", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "delta", 1 }, "Delta", false));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "out", 1 }, "Output", linRange (-12.0f, 12.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    return l;
}

AutoTameProcessor::AutoTameProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pAmount   = apvts.getRawParameterValue ("amount");
    pSpeed    = apvts.getRawParameterValue ("speed");
    pKeep     = apvts.getRawParameterValue ("keep");
    pLowCut   = apvts.getRawParameterValue ("lowcut");
    pAutoGain = apvts.getRawParameterValue ("autogain");
    pDelta    = apvts.getRawParameterValue ("delta");
    pOut      = apvts.getRawParameterValue ("out");
    for (auto& e : enableCmd) e.store (-1);
    for (auto& r : removeCmd) r.store (false);

    analyzer.prepare (sr);
    segAnalyzer.prepare (sr);
    engine.prepare (sr);
    worker.startThread (juce::Thread::Priority::low);
}

AutoTameProcessor::~AutoTameProcessor()
{
    stopTimer();
    reaper.end();
    wholeCancel.store (true);
    wholeWorker.stopThread (4000);
    worker.stopThread (2000);
}

bool AutoTameProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void AutoTameProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const bool rateChanged = std::abs (sampleRate - sr) > 1.0;
    sr = sampleRate;
    if (rateChanged)
    {
        // the analysis thread must not run while the analyzer is rebuilt
        worker.stopThread (2000);
        analyzer.prepare (sr);
        segAnalyzer.prepare (sr);
        fifo.reset();
        worker.startThread (juce::Thread::Priority::low);
    }
    engine.prepare (sr);
    setLatencySamples (engine.latency());
    monoTmp.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    outSmoothed = juce::Decibels::decibelsToGain (pOut->load());
}

//==============================================================================
void AutoTameProcessor::startLearning (bool addToLearned)
{
    cancelWholeSong();
    setWholeMessage ({});
    lockCmd.store (addToLearned ? 1 : 2);   // Add section keeps what is there; Learn starts over
    learnMode.store (addToLearned ? modeAdd : modeFresh);
    learnResetRequest.store (true);
    learning.store (true);
}

void AutoTameProcessor::stopLearning()
{
    if (wholeState.load() == wholeArmed) { wholeState.store (wholeIdle); learnMode.store (modeNone); return; }
    learning.store (false);
    learnFinishRequest.store (true);
}

void AutoTameProcessor::clearBands()
{
    cancelWholeSong();
    setWholeMessage ({});
    learning.store (false);
    learnMode.store (modeNone);
    clearRequest.store (true);
    learnResetRequest.store (true);
}

void AutoTameProcessor::removeBand (int index)
{
    if (index >= 0 && index < at::Engine::kMaxBands) removeCmd[(size_t) index].store (true);
    if (listenBand.load() == index) listenBand.store (-1);
}

//==============================================================================
// Learn whole song. In REAPER: read the track's audio (no playback needed) and analyse it.
// Elsewhere, or if the track can't be read: wait for play, then listen to the whole song.
void AutoTameProcessor::startWholeSong()
{
    if (learning.load()) stopLearning();
    cancelWholeSong();
    setWholeMessage ({});

    juce::String error;
    if (reaper.isReaper() && reaper.begin (sr, error))
    {
        wholeAudio.clear();
        wholeAudio.reserve ((size_t) (sr * 60.0 * 6.0));
        wholeProgress.store (0.0f);
        wholeCancel.store (false);
        wholeState.store (wholeReading);
        startTimerHz (30);
        return;
    }
    if (reaper.isReaper()) setWholeMessage ("Couldn't read the track (" + error + "), so: press play and let the whole song run.");
    wholeState.store (wholeArmed);   // processBlock starts learning when the transport plays
    learnMode.store (modeWhole);
}

void AutoTameProcessor::cancelWholeSong()
{
    stopTimer();
    reaper.end();
    if (wholeWorker.isThreadRunning()) { wholeCancel.store (true); wholeWorker.stopThread (4000); }
    wholeCancel.store (false);
    const int st = wholeState.load();
    if (st != wholeIdle) wholeState.store (wholeIdle);
    if (st == wholeArmed) learnMode.store (modeNone);
}

void AutoTameProcessor::timerCallback()
{
    if (wholeState.load() != wholeReading) { stopTimer(); return; }
    // about 20 seconds of audio per tick keeps REAPER responsive
    const bool more = reaper.read (wholeAudio, 20.0);
    wholeProgress.store (0.25f * reaper.progress());
    if (more) return;

    stopTimer();
    reaper.end();
    wholeState.store (wholeAnalysing);
    wholeCancel.store (false);
    wholeWorker.startThread (juce::Thread::Priority::low);
}

void AutoTameProcessor::publishBands (const std::array<at::BandInfo, at::Engine::kMaxBands>& bands, float lowCut)
{
    {
        const juce::SpinLock::ScopedLockType sl (restoreLock);
        restoreBands = bands;
        restoreLowCut = lowCut;
        restorePending.store (true);
    }
    const juce::SpinLock::ScopedLockType sl (snapLock);
    snap.bands = bands;
    snap.lowCutHz = lowCut;
}

void AutoTameProcessor::setBandEnabled (int index, bool on)
{
    if (index >= 0 && index < at::Engine::kMaxBands) enableCmd[(size_t) index].store (on ? 1 : 0);
}

UiSnapshot AutoTameProcessor::getSnapshot()
{
    const juce::SpinLock::ScopedLockType sl (snapLock);
    return snap;
}

//==============================================================================
void AutoTameProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numCh = std::min (2, getTotalNumInputChannels());
    const int n = buffer.getNumSamples();
    for (int c = numCh; c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);
    if (numCh == 0 || n == 0) return;

    // ---- messages from the GUI / state / analysis
    if (clearRequest.exchange (false)) engine.clearBands();

    // Learn whole song without REAPER's help: start with the transport, stop when it stops
    {
        bool playing = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition()) playing = pos->getIsPlaying();
        if (wholeState.load() == wholeArmed && playing)
        {
            wholeState.store (wholeIdle);
            engine.clearBands();
            learnMode.store (modeWhole);
            learnResetRequest.store (true);
            learning.store (true);
        }
        else if (learnMode.load() == modeWhole && learning.load() && wasPlaying && ! playing)
        {
            learning.store (false);
            learnFinishRequest.store (true);
        }
        wasPlaying = playing;
    }

    {
        const int lc = lockCmd.exchange (0);
        if (lc == 1) engine.lockAll();
        else if (lc == 2) engine.unlockAll();
    }
    for (int i = 0; i < at::Engine::kMaxBands; ++i)
        if (removeCmd[(size_t) i].exchange (false)) engine.removeBand (i);

    if (restorePending.load())
    {
        const juce::SpinLock::ScopedTryLockType tl (restoreLock);
        if (tl.isLocked())
        {
            engine.clearBands();
            for (int i = 0; i < at::Engine::kMaxBands; ++i) engine.restoreBand (i, restoreBands[(size_t) i]);
            engine.setLowCutHz (restoreLowCut);
            restorePending.store (false);
        }
    }

    const int v = resultVersion.load();
    if (v != appliedVersion)
    {
        const juce::SpinLock::ScopedTryLockType tl (resultLock);
        if (tl.isLocked())
        {
            if (pendingResult.numBands > 0 || pendingResult.lowCutHz > 0) engine.applyAnalysis (pendingResult);
            if (pendingLockAfter) engine.lockAll();
            if (pendingFinal) { engine.unlockAll(); learnMode.store (modeNone); }
            appliedVersion = v;
        }
    }

    for (int i = 0; i < at::Engine::kMaxBands; ++i)
    {
        const int cmd = enableCmd[(size_t) i].exchange (-1);
        if (cmd >= 0) engine.setBandEnabled (i, cmd == 1);
    }

    at::Settings s;
    s.amount = pAmount->load() * 0.01f;
    const int sp = (int) pSpeed->load();
    s.speed = sp == 0 ? 2.0f : (sp == 2 ? 0.5f : 1.0f);
    s.lowCut = pLowCut->load() > 0.5f;
    s.autoGain = pAutoGain->load() > 0.5f;
    s.delta = pDelta->load() > 0.5f;
    s.learning = learning.load();
    s.keepLearning = pKeep->load() > 0.5f;
    s.listenBand = listenBand.load();
    s.outGain = 1.0f;
    engine.setSettings (s);

    // ---- feed the analysis and the spectrum display (mono, before processing)
    const float* inL = buffer.getReadPointer (0);
    const float* inR = numCh > 1 ? buffer.getReadPointer (1) : inL;
    if ((int) monoTmp.size() < n) monoTmp.resize ((size_t) n);
    for (int i = 0; i < n; ++i) monoTmp[(size_t) i] = 0.5f * (inL[i] + inR[i]);

    if (s.learning || s.keepLearning)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        if (n1 > 0) std::copy (monoTmp.begin(), monoTmp.begin() + n1, fifoBuf.begin() + s1);
        if (n2 > 0) std::copy (monoTmp.begin() + n1, monoTmp.begin() + n1 + n2, fifoBuf.begin() + s2);
        fifo.finishedWrite (n1 + n2);
    }

    int sp2 = scopePos.load();
    for (int i = 0; i < n; ++i) { scope[(size_t) sp2] = monoTmp[(size_t) i]; sp2 = (sp2 + 1) & (kScopeSize - 1); }
    scopePos.store (sp2);

    // ---- correct
    float* chans[2] = { buffer.getWritePointer (0), numCh > 1 ? buffer.getWritePointer (1) : nullptr };
    engine.process (chans, numCh, n);

    const float outTarget = juce::Decibels::decibelsToGain (pOut->load());
    const float a = 1.0f - std::exp (-1.0f / (0.02f * (float) sr));
    for (int i = 0; i < n; ++i)
    {
        outSmoothed += a * (outTarget - outSmoothed);
        for (int c = 0; c < numCh; ++c) chans[c][i] *= outSmoothed;
    }

    // ---- publish for the GUI (about 40 times a second)
    snapCounter += n;
    if (snapCounter >= (int) (sr / 40.0))
    {
        const juce::SpinLock::ScopedTryLockType tl (snapLock);
        if (tl.isLocked())
        {
            snapCounter = 0;
            for (int i = 0; i < at::Engine::kMaxBands; ++i) snap.bands[(size_t) i] = engine.info (i);
            snap.lowCutHz = engine.getLowCutHz();
            snap.lowCutMix = (float) engine.lowCutMix();
            snap.makeupDb = s.autoGain ? (float) engine.makeupDb() : 0.0f;
            snap.pitchHz = (float) engine.currentPitch();
        }
    }
}

//==============================================================================
juce::ValueTree AutoTameProcessor::bandsToTree()
{
    const auto sn = getSnapshot();
    juce::ValueTree t ("BANDS");
    t.setProperty ("lowCut", sn.lowCutHz, nullptr);
    for (int i = 0; i < at::Engine::kMaxBands; ++i)
    {
        const auto& b = sn.bands[(size_t) i];
        if (! b.active) continue;
        juce::ValueTree c ("BAND");
        c.setProperty ("slot", i, nullptr);
        c.setProperty ("enabled", b.enabled, nullptr);
        c.setProperty ("type", b.spec.type, nullptr);
        c.setProperty ("kind", b.spec.kind, nullptr);
        c.setProperty ("freq", b.spec.freq, nullptr);
        c.setProperty ("q", b.spec.q, nullptr);
        c.setProperty ("maxCut", b.spec.maxCut, nullptr);
        c.setProperty ("residual", b.spec.residual, nullptr);
        c.setProperty ("note1", b.spec.note1, nullptr);
        c.setProperty ("note2", b.spec.note2, nullptr);
        c.setProperty ("harmonic", b.spec.harmonic, nullptr);
        c.setProperty ("threshold", b.threshold, nullptr);
        c.setProperty ("ticks", (juce::int64) b.learnTicks, nullptr);
        t.appendChild (c, nullptr);
    }
    return t;
}

void AutoTameProcessor::bandsFromTree (const juce::ValueTree& t)
{
    if (! t.hasType ("BANDS")) return;
    std::array<at::BandInfo, at::Engine::kMaxBands> bands {};
    for (const auto& c : t)
    {
        const int i = c.getProperty ("slot", -1);
        if (i < 0 || i >= at::Engine::kMaxBands) continue;
        auto& b = bands[(size_t) i];
        b.active = true;
        b.enabled = c.getProperty ("enabled", true);
        b.spec.type = c.getProperty ("type", 0);
        b.spec.kind = c.getProperty ("kind", 0);
        b.spec.freq = c.getProperty ("freq", 1000.0f);
        b.spec.q = c.getProperty ("q", 4.0f);
        b.spec.maxCut = c.getProperty ("maxCut", 6.0f);
        b.spec.residual = c.getProperty ("residual", 4.0f);
        b.spec.note1 = c.getProperty ("note1", -1);
        b.spec.note2 = c.getProperty ("note2", -1);
        b.spec.harmonic = c.getProperty ("harmonic", 0);
        b.threshold = c.getProperty ("threshold", 0.0f);
        b.learnTicks = (long) (juce::int64) c.getProperty ("ticks", (juce::int64) 0);
    }
    const float lc = t.getProperty ("lowCut", 0.0f);
    {
        const juce::SpinLock::ScopedLockType sl (restoreLock);
        restoreBands = bands;
        restoreLowCut = lc;
        restorePending.store (true);
    }
    {   // show it right away, even before audio runs
        const juce::SpinLock::ScopedLockType sl (snapLock);
        snap.bands = bands;
        snap.lowCutHz = lc;
    }
}

//==============================================================================
juce::AudioProcessorEditor* AutoTameProcessor::createEditor()
{
    return new AutoTameEditor (*this);
}

void AutoTameProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("editorW", editorWidth.load(), nullptr);
    state.setProperty ("editorH", editorHeight.load(), nullptr);
    state.removeChild (state.getChildWithName ("BANDS"), nullptr);
    state.appendChild (bandsToTree(), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void AutoTameProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        auto tree = juce::ValueTree::fromXml (*xml);
        if (tree.hasType (apvts.state.getType()))
        {
            editorWidth.store ((int) tree.getProperty ("editorW", editorWidth.load()));
            editorHeight.store ((int) tree.getProperty ("editorH", editorHeight.load()));
            const auto bands = tree.getChildWithName ("BANDS").createCopy();
            tree.removeChild (tree.getChildWithName ("BANDS"), nullptr);
            apvts.replaceState (tree);
            if (bands.isValid()) bandsFromTree (bands);
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AutoTameProcessor();
}
