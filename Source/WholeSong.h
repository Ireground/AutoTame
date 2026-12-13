#pragma once
// AutoTame - learn a whole song in one go, from audio read straight off the track.
// No JUCE dependency, so it can be tested offline.
//
//  1. The whole song is analysed, and so is every 30-second section on its own.
//  2. The results are joined (mergeResults): a resonance that shows up in only one
//     section is still kept, judged by how strong it is where it appears.
//  3. A private engine plays the song through those bands with Learn on, so each band
//     learns its normal level (threshold) exactly as it would during playback.

#include "Engine.h"
#include <atomic>
#include <memory>

namespace at
{
struct WholeSongResult
{
    std::array<BandInfo, Engine::kMaxBands> bands {};
    float lowCutHz = 0.0f;
    float voicedSeconds = 0.0f;
    int numBands = 0;
};

inline bool analyseWholeSong (const std::vector<float>& mono, double sr, WholeSongResult& out,
                              const std::atomic<bool>& cancel, std::atomic<float>& progress)
{
    out = {};
    if (mono.empty() || sr <= 0) return false;
    const size_t n = mono.size();
    const size_t sectionLen = (size_t) (sr * 30.0);
    const size_t block = 4096;

    // ---- 1. analysis: whole song + 30 s sections
    auto whole = std::make_unique<Analyzer>();
    auto section = std::make_unique<Analyzer>();
    whole->prepare (sr);
    section->prepare (sr);
    std::vector<AnalysisResult> parts;
    size_t inSection = 0;

    for (size_t p = 0; p < n; p += block)
    {
        if (cancel.load()) return false;
        const int len = (int) std::min (block, n - p);
        whole->push (mono.data() + p, len);
        section->push (mono.data() + p, len);
        inSection += (size_t) len;
        if (inSection >= sectionLen || p + (size_t) len >= n)
        {
            AnalysisResult r;
            if (section->activeSeconds() >= 6.0 && section->analyze (r)) parts.push_back (r);
            section->reset();
            inSection = 0;
        }
        progress.store (0.4f * (float) (p + (size_t) len) / (float) n);
    }

    AnalysisResult wr;
    const bool haveWhole = whole->analyze (wr);
    if (! haveWhole && parts.empty()) return false;
    if (! haveWhole) { wr = parts.front(); }
    const AnalysisResult merged = mergeResults (wr, parts);
    out.voicedSeconds = (float) whole->activeSeconds();

    // ---- 2. let each band learn its threshold over the whole song
    auto eng = std::make_unique<Engine>();
    eng->prepare (sr);
    Settings s;
    s.learning = true;
    s.autoGain = false;
    eng->setSettings (s);
    eng->applyAnalysis (merged);

    std::vector<float> tmp (block);
    for (size_t p = 0; p < n; p += block)
    {
        if (cancel.load()) return false;
        const int len = (int) std::min (block, n - p);
        std::copy (mono.begin() + (long) p, mono.begin() + (long) (p + (size_t) len), tmp.begin());
        float* ch[1] = { tmp.data() };
        eng->process (ch, 1, len);
        progress.store (0.4f + 0.6f * (float) (p + (size_t) len) / (float) n);
    }

    for (int i = 0; i < Engine::kMaxBands; ++i)
    {
        out.bands[(size_t) i] = eng->info (i);
        if (out.bands[(size_t) i].active) ++out.numBands;
    }
    out.lowCutHz = eng->getLowCutHz();
    progress.store (1.0f);
    return true;
}
} // namespace at
