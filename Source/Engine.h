#pragma once
// AutoTame - the correction engine: clean dynamic EQ bands driven by the analysis.
// No JUCE dependency, so it can be tested offline.
//
// Why it stays clean:
//  * Each band's filter coefficients never move while it works. The cut is made by
//    mixing a fixed band-pass back into the signal with a time-varying gain
//    (y = x + (G - 1) * bandpass), which is a textbook peaking EQ whose only moving
//    part is one multiplier. Nothing in the filter state gets disturbed.
//  * Gain changes are slow at low frequencies and fast only up top (sibilance),
//    and they are interpolated sample by sample.
//  * Detection is level-independent (band energy relative to its surroundings),
//    so turning the input up does not make it cut harder.
//  * No saturation anywhere, and every band has a maximum cut.

#include "Analyzer.h"
#include <atomic>

namespace at
{
//==============================================================================
// Topology-preserving state variable filter (Andrew Simper).
struct SVF
{
    double ic1 = 0, ic2 = 0, a1 = 1, a2 = 0, a3 = 0, k = 1;

    void reset() { ic1 = ic2 = 0; }
    void set (double sr, double fc, double q)
    {
        fc = std::clamp (fc, 10.0, sr * 0.45);
        const double g = std::tan (kPi * fc / sr);
        k = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    inline void tick (double x, double& lp, double& bp, double& hp)
    {
        const double v3 = x - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    inline double bandNorm (double x) { double l, b, h; tick (x, l, b, h); return k * b; }   // 0 dB at centre
    inline double high (double x)     { double l, b, h; tick (x, l, b, h); return h; }
};

// First-order TPT low-pass; x - lp is the matching high-pass (they always sum to x).
struct OnePole
{
    double G = 0, s = 0;
    void reset() { s = 0; }
    void set (double sr, double fc) { const double g = std::tan (kPi * std::clamp (fc, 10.0, sr * 0.45) / sr); G = g / (1.0 + g); }
    inline double lp (double x) { const double v = (x - s) * G; const double y = v + s; s = y + v; return y; }
};

//==============================================================================
// Real-time vocal pitch tracker (YIN on a ~8 kHz decimated copy).
class PitchTracker
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        decim = std::max (1, (int) std::lround (sr / 8000.0));
        decRate = sr / decim;
        lp1.set (sr, 1300.0, 0.5412);
        lp2.set (sr, 1300.0, 1.3066);
        win    = (int) std::lround (decRate * 0.025);
        tauMax = (int) std::ceil  (decRate / 70.0);
        tauMin = std::max (2, (int) std::floor (decRate / 1100.0));
        hop    = std::max (8, (int) std::lround (decRate * 0.006));
        bufLen = 1;
        while (bufLen < (win + tauMax + 4) * 2) bufLen <<= 1;
        ring.assign ((size_t) bufLen, 0.0);
        frame.assign ((size_t) (win + tauMax + 2), 0.0);
        diff.assign ((size_t) (tauMax + 2), 0.0);
        reset();
    }
    void reset()
    {
        lp1.reset(); lp2.reset();
        std::fill (ring.begin(), ring.end(), 0.0);
        writePos = decCount = hopCount = 0;
        pitch = 0; confidence = 0;
    }
    inline void push (double x)
    {
        double l, b, h;
        lp1.tick (x, l, b, h);
        lp2.tick (l, l, b, h);
        if (++decCount < decim) return;
        decCount = 0;
        ring[(size_t) writePos] = l;
        writePos = (writePos + 1) & (bufLen - 1);
        if (++hopCount >= hop) { hopCount = 0; analyse(); }
    }
    double getPitch() const { return pitch; }
    double getConfidence() const { return confidence; }

private:
    void analyse()
    {
        const int n = win + tauMax;
        int idx = (writePos - n + bufLen) & (bufLen - 1);
        double energy = 0;
        for (int i = 0; i < n; ++i) { frame[(size_t) i] = ring[(size_t) idx]; idx = (idx + 1) & (bufLen - 1); }
        for (int i = n - win; i < n; ++i) energy += frame[(size_t) i] * frame[(size_t) i];
        double found = 0, conf = 0;
        if (10.0 * std::log10 (energy / win + 1.0e-20) > -60.0)
        {
            diff[0] = 1.0;
            double running = 0;
            for (int tau = 1; tau <= tauMax; ++tau)
            {
                double s = 0;
                const double* a = frame.data();
                const double* c = frame.data() + tau;
                for (int j = 0; j < win; ++j) { const double d = a[j] - c[j]; s += d * d; }
                running += s;
                diff[(size_t) tau] = running > 0 ? s * tau / running : 1.0;
            }
            int best = -1;
            for (int tau = tauMin; tau < tauMax; ++tau)
                if (diff[(size_t) tau] < 0.15)
                {
                    while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau]) ++tau;
                    best = tau; break;
                }
            if (best > 0)
            {
                double t = best;
                const double s0 = diff[(size_t) best - 1], s1 = diff[(size_t) best], s2 = diff[(size_t) best + 1];
                const double den = s0 + s2 - 2.0 * s1;
                if (std::abs (den) > 1.0e-12) t += 0.5 * (s0 - s2) / den;
                found = decRate / t;
                conf = std::clamp (1.0 - s1, 0.0, 1.0);
            }
        }
        pitch = found;
        confidence = conf;
    }

    double sr = 48000, decRate = 8000;
    int decim = 6, win = 200, tauMax = 115, tauMin = 7, hop = 48, bufLen = 1024;
    int writePos = 0, decCount = 0, hopCount = 0;
    SVF lp1, lp2;
    std::vector<double> ring, frame, diff;
    double pitch = 0, confidence = 0;
};

//==============================================================================
struct Settings
{
    float amount = 1.0f;       // 0..1.5
    float speed = 1.0f;        // time multiplier: 2 = smooth, 1 = normal, 0.5 = fast
    bool  lowCut = true;
    bool  delta = false;
    bool  autoGain = true;
    bool  learning = false;
    bool  keepLearning = false;
    int   listenBand = -1;     // hear only what one band removes
    float outGain = 1.0f;
};

// What the GUI and the saved state see of one band.
struct BandInfo
{
    bool  active = false, enabled = true;
    BandSpec spec;
    float cutDb = 0.0f;        // current cut, positive
    float threshold = 0.0f;
    long  learnTicks = 0;
};

//==============================================================================
class Engine
{
public:
    static constexpr int kMaxBands = 10;
    static constexpr int kTick = 16;     // control rate: every 16 samples
    static constexpr double kLookaheadMs = 5.0;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        pitch.prepare (sr);
        look = std::max (1, (int) std::lround (kLookaheadMs * 0.001 * sr));
        for (auto& d : delay) { d.assign ((size_t) look, 0.0f); }
        dpos = 0;
        bbHp.set (sr, 150.0, 0.7071);
        bbHp.reset();
        for (auto& s : slots) configure (s, false);
        for (auto& h : lowCut) h.reset();
        lcCur = lowCutHz > 0 ? lowCutHz : 80.0;
        for (auto& h : lowCut) h.set (sr, lcCur, 0.7071);
        lcMix = (set.lowCut && lowCutHz > 0) ? 1.0 : 0.0;
        tick = 0; bbFast = bbSlow = 0; peakHold = 0;
        pPre = pPost = 1.0e-9; makeup = 1.0;
    }

    int latency() const { return look; }

    void setSettings (const Settings& s) { set = s; }

    // A new analysis arrived: keep bands that are still there (they keep what they learned),
    // fade out the ones that went away, start new ones.
    // Locked bands (learned in an earlier section, or added on purpose) never fade out here:
    // new bands are added beside them.
    void applyAnalysis (const AnalysisResult& r)
    {
        bool anyLocked = false;
        for (auto& s : slots) if (s.active && s.locked) anyLocked = true;
        if (r.lowCutHz > 0)
            lowCutHz = (anyLocked && lowCutHz > 0) ? std::min (lowCutHz, (double) r.lowCutHz) : (double) r.lowCutHz;

        bool used[kMaxBands] {};
        for (int i = 0; i < r.numBands; ++i)
        {
            const auto& sp = r.bands[(size_t) i];
            int best = -1; double bestD = 1.0 / 6.0;
            for (int j = 0; j < kMaxBands; ++j)
            {
                auto& s = slots[(size_t) j];
                if (! s.active || used[j] || s.spec.type != sp.type) continue;
                const double d = std::abs (std::log2 (sp.freq / s.target.freq));
                if (d < bestD) { bestD = d; best = j; }
            }
            if (best >= 0)
            {
                auto& s = slots[(size_t) best];
                used[best] = true;
                if (s.locked && sp.residual < s.spec.residual) continue;   // keep the stronger reading
                s.target = sp;
                s.spec.kind = sp.kind; s.spec.maxCut = sp.maxCut; s.spec.residual = sp.residual;
                s.spec.note1 = sp.note1; s.spec.note2 = sp.note2; s.spec.harmonic = sp.harmonic;
                s.retiring = false; s.pending = false;
            }
            else
            {
                // queue it on a free slot, on one that is going away, or in place of the weakest locked one
                int free = -1;
                for (int j = 0; j < kMaxBands && free < 0; ++j) if (! slots[(size_t) j].active && ! used[j]) free = j;
                if (free < 0)
                    for (int j = 0; j < kMaxBands && free < 0; ++j)
                        if (! used[j] && ! slots[(size_t) j].locked && ! isInResult (r, slots[(size_t) j])) free = j;
                if (free < 0)
                {
                    double weakest = sp.residual - 1.0;
                    for (int j = 0; j < kMaxBands; ++j)
                    {
                        const auto& s = slots[(size_t) j];
                        if (used[j] || ! s.locked || sameClass (s.spec, sp) == false) continue;
                        if (s.spec.residual < weakest) { weakest = s.spec.residual; free = j; }
                    }
                }
                if (free < 0) continue;
                used[free] = true;
                auto& s = slots[(size_t) free];
                if (s.active) { s.retiring = true; s.pending = true; s.next = sp; s.locked = false; }
                else          { s.spec = sp; s.target = sp; s.enabled = true; s.locked = false; configure (s, true); s.active = true; }
            }
        }
        for (int j = 0; j < kMaxBands; ++j)
            if (! used[j] && slots[(size_t) j].active && ! slots[(size_t) j].locked) slots[(size_t) j].retiring = true;
    }

    // Keep everything learned so far when more is learned (Add section, whole song).
    void lockAll()   { for (auto& s : slots) if (s.active && ! s.retiring) s.locked = true; }
    void unlockAll() { for (auto& s : slots) s.locked = false; }

    // Right-click > Remove: the band fades out and its slot is freed.
    void removeBand (int i)
    {
        if (i < 0 || i >= kMaxBands) return;
        auto& s = slots[(size_t) i];
        if (! s.active) return;
        s.locked = false; s.pending = false; s.retiring = true;
    }

    void clearBands()
    {
        for (auto& s : slots) { s.active = false; s.pending = false; s.retiring = false; s.locked = false; s.cut = 0; s.gPrev = s.gNow = 1; }
        lowCutHz = 0;
    }

    // Restore from a saved project or a profile file.
    void restoreBand (int i, const BandInfo& b)
    {
        auto& s = slots[(size_t) i];
        s.spec = s.target = b.spec;
        s.enabled = b.enabled;
        s.locked = false; s.retiring = false; s.pending = false;
        configure (s, true);
        s.thr = b.threshold;
        s.n = b.learnTicks;
        s.active = b.active;
    }
    void setLowCutHz (float hz) { lowCutHz = hz; }
    float getLowCutHz() const { return (float) lowCutHz; }
    void setBandEnabled (int i, bool on) { slots[(size_t) i].enabled = on; }

    BandInfo info (int i) const
    {
        const auto& s = slots[(size_t) i];
        BandInfo b;
        b.active = s.active && ! (s.retiring && s.cut < 0.05);
        b.enabled = s.enabled;
        b.spec = s.spec;
        b.cutDb = (float) s.cut;
        b.threshold = (float) s.thr;
        b.learnTicks = s.n;
        return b;
    }
    double currentPitch() const { return pitch.getConfidence() > 0.5 ? pitch.getPitch() : 0.0; }
    double makeupDb() const { return 20.0 * std::log10 (makeup); }
    double lowCutMix() const { return lcMix; }

    //==========================================================================
    void process (float* const* ch, int numCh, int n)
    {
        numCh = std::min (numCh, 2);
        const double rampA = 1.0 - std::exp (-1.0 / (0.03 * sr));
        const double agA = 1.0 - std::exp (-1.0 / (2.0 * sr));
        const double mkA = 1.0 - std::exp (-1.0 / (0.4 * sr));

        for (int i = 0; i < n; ++i)
        {
            // ---- side chain (undelayed: the look-ahead lets cuts start early and smoothly)
            double in[2] = { ch[0][i], numCh > 1 ? ch[1][i] : ch[0][i] };
            const double mono = 0.5 * (in[0] + in[1]);
            pitch.push (mono);
            const double bb = bbHp.high (mono);
            const double bb2 = bb * bb;
            bbFast += 0.002 * (bb2 - bbFast);

            for (auto& s : slots)
            {
                if (! s.active) continue;
                double nx;
                if (s.spec.type == BandSpec::highShelf) nx = s.detHp.high (mono);
                else                                     nx = s.det.bandNorm (mono);
                s.pn += s.aDet * (nx * nx - s.pn);
                const double rx = (s.spec.kind <= BandSpec::roomResonance) ? s.ref.bandNorm (mono) : bb;
                s.pr += s.aDet * (rx * rx - s.pr);
            }

            if (++tick >= kTick) { tick = 0; control(); }
            const double frac = (double) (tick + 1) / kTick;

            // ---- audio path (delayed by the look-ahead)
            const double lcTarget = (set.lowCut && lowCutHz > 0) ? 1.0 : 0.0;
            lcMix += rampA * (lcTarget - lcMix);
            const double mk = set.autoGain ? makeup : 1.0;

            double prePow = 0, postPow = 0;
            for (int c = 0; c < numCh; ++c)
            {
                auto& d = delay[(size_t) c];
                const double x = d[(size_t) dpos];
                d[(size_t) dpos] = (float) in[c];

                double l, b, h;
                lowCut[(size_t) c].tick (x, l, b, h);
                double y = x + lcMix * (h - x);
                prePow += y * y;

                double listen = 0;
                for (int k = 0; k < kMaxBands; ++k)
                {
                    auto& s = slots[(size_t) k];
                    if (! s.active) continue;
                    const double g = s.gPrev + (s.gNow - s.gPrev) * frac;
                    double out;
                    if (s.spec.type == BandSpec::highShelf)
                    {
                        // 2nd-order high shelf with a fixed filter: only the mix gains move
                        double lp, bp, hp;
                        auto& f = s.eq[(size_t) c];
                        f.tick (y, lp, bp, hp);
                        out = lp + std::sqrt (g) * f.k * bp + g * hp;
                    }
                    else
                    {
                        out = y + (g - 1.0) * s.eq[(size_t) c].bandNorm (y);
                    }
                    if (k == set.listenBand) listen = out - y;
                    y = out;
                }
                postPow += y * y;

                double o;
                if (set.listenBand >= 0)  o = listen;
                else if (set.delta)       o = y - x;
                else                      o = y * mk;
                ch[c][i] = (float) (o * set.outGain);
            }
            dpos = (dpos + 1) % look;

            if (prePow > 1.0e-9)
            {
                pPre  += agA * (prePow - pPre);
                pPost += agA * (postPow - pPost);
            }
            const double mkT = std::clamp (std::sqrt (pPre / std::max (pPost, 1.0e-12)), 1.0, 2.0);
            makeup += mkA * (mkT - makeup);
        }
    }

private:
    struct Slot
    {
        bool active = false, retiring = false, pending = false, enabled = true, locked = false;
        BandSpec spec, target, next;
        double fCur = 1000;
        SVF det, ref, detHp;
        std::array<SVF, 2> eq;
        double pn = 0, pr = 0, aDet = 0.01;
        double thr = 0; long n = 0;
        double gate = 1, cut = 0, gPrev = 1, gNow = 1;
        double att = 0.01, rel = 0.1;
    };

    static bool sameClass (const BandSpec& a, const BandSpec& b)
    {
        auto cls = [] (const BandSpec& x) { return x.kind <= BandSpec::roomResonance ? 0 : x.kind; };
        return cls (a) == cls (b);
    }

    static bool isInResult (const AnalysisResult& r, const Slot& s)
    {
        for (int i = 0; i < r.numBands; ++i)
            if (r.bands[(size_t) i].type == s.spec.type && std::abs (std::log2 (r.bands[(size_t) i].freq / s.target.freq)) < 1.0 / 6.0)
                return true;
        return false;
    }

    void setFilters (Slot& s)
    {
        const double f = s.fCur;
        if (s.spec.type == BandSpec::highShelf)
        {
            s.detHp.set (sr, f, 0.7071);
            for (auto& e : s.eq) e.set (sr, f, 0.7071);
        }
        else
        {
            const double qd = s.spec.kind == BandSpec::harsh ? 2.0 : std::max (2.5, (double) s.spec.q);
            s.det.set (sr, f, qd);
            s.ref.set (sr, f, 0.5);
            for (auto& e : s.eq) e.set (sr, f, s.spec.q);
        }
    }

    void configure (Slot& s, bool resetLearning)
    {
        s.fCur = s.spec.freq;
        setFilters (s);
        s.det.reset(); s.ref.reset(); s.detHp.reset();
        for (auto& e : s.eq) e.reset();
        s.pn = s.pr = 0;
        s.gate = 1; s.cut = 0; s.gPrev = s.gNow = 1;
        if (resetLearning) { s.thr = 0; s.n = 0; }
        // detector smoothing: a few periods of the band, never slower than 20 ms
        double tDet;
        switch (s.spec.kind)
        {
            case BandSpec::sibilance: tDet = 0.002; break;
            case BandSpec::harsh:     tDet = 0.004; break;
            default:                  tDet = std::clamp (4.0 / s.fCur, 0.004, 0.020); break;
        }
        s.aDet = 1.0 - std::exp (-1.0 / (tDet * sr));
    }

    void speeds (const Slot& s, double& attS, double& relS) const
    {
        switch (s.spec.kind)
        {
            case BandSpec::sibilance: attS = 0.002; relS = 0.060; break;
            case BandSpec::harsh:     attS = 0.006; relS = 0.090; break;
            default:
                if (s.fCur < 300)      { attS = 0.030; relS = 0.250; }
                else if (s.fCur < 800) { attS = 0.015; relS = 0.150; }
                else                   { attS = 0.010; relS = 0.120; }
        }
        const double m = std::clamp ((double) set.speed, 0.25, 4.0);
        attS *= m; relS *= m;
    }

    static double softKnee (double e, double w)
    {
        if (e <= -0.5 * w) return 0.0;
        if (e >=  0.5 * w) return e;
        const double t = e + 0.5 * w;
        return t * t / (2.0 * w);
    }

    void control()
    {
        const double dt = kTick / sr;
        bbSlow += (1.0 - std::exp (-dt / 0.05)) * (bbFast - bbSlow);
        const double lev = dbPow (bbSlow);
        peakHold = std::max (lev, peakHold - dt * 3.0);   // falls 3 dB per second
        const bool voice = lev > -60.0 && lev > peakHold - 40.0;

        // note gate for note resonances: does one of the sung note's harmonics land in the band?
        const double f0 = pitch.getConfidence() > 0.5 ? pitch.getPitch() : 0.0;

        // low cut glides to its learned frequency
        if (lowCutHz > 0 && std::abs (lcCur - lowCutHz) > 0.05)
        {
            lcCur += (1.0 - std::exp (-dt / 0.3)) * (lowCutHz - lcCur);
            for (auto& h : lowCut) h.set (sr, lcCur, 0.7071);
        }

        for (auto& s : slots)
        {
            if (! s.active) continue;

            // Note resonances: find the sung note's harmonic that lands on the band. The cut follows that
            // harmonic exactly (within 100 cents of the resonance), like a pitch-tracking EQ.
            double strength = 0, track = s.target.freq;
            if (s.spec.kind == BandSpec::noteResonance && f0 > 0)
                for (int h = 1; h <= 4; ++h)
                {
                    const double cents = 1200.0 * std::log2 (h * f0 / s.target.freq);
                    const double st = std::clamp ((100.0 - std::abs (cents)) / 60.0, 0.0, 1.0);
                    if (st > strength) { strength = st; track = h * f0; }
                }

            // frequency glides (the TPT filters stay clean while they move)
            const double want = strength > 0 ? track : (double) s.target.freq;
            if (std::abs (std::log2 (want / s.fCur)) > 0.0005)
            {
                const double tau = strength > 0 ? 0.012 : 0.4;
                s.fCur *= std::pow (want / s.fCur, 1.0 - std::exp (-dt / tau));
                s.spec.q = s.target.q;
                setFilters (s);
            }

            const double ratio = dbPow (s.pn) - dbPow (s.pr);

            // threshold = the band's normal level relative to its surroundings (running median)
            if (voice && (set.learning || set.keepLearning))
            {
                if (s.n == 0) s.thr = ratio;
                const double step = set.learning ? std::max (0.003, 0.3 / std::sqrt (1.0 + s.n * 0.01)) : 0.0006;
                s.thr += ratio > s.thr ? step : -step;
                ++s.n;
            }

            double offset = 0;
            switch (s.spec.kind)
            {
                case BandSpec::noteResonance: offset = 1.0; break;
                case BandSpec::roomResonance: offset = -0.6 * std::min ((double) s.spec.residual, 8.0); break;
                case BandSpec::harsh:         offset = 2.0; break;
                case BandSpec::sibilance:     offset = 4.0; break;
            }

            const double conf = std::min (1.0, s.n / (0.5 * sr / kTick));   // fade in over the first half second
            double target = 0;
            if (s.spec.kind == BandSpec::noteResonance)
            {
                // A note resonance boosts whatever harmonic lands on it, so it is cut by how much it
                // sticks out whenever the sung note puts a harmonic there.
                s.gate += (1.0 - std::exp (-dt / 0.01)) * (strength - s.gate);
                if (voice && s.enabled && ! s.retiring)
                    target = std::min (std::min ((double) s.spec.maxCut, (double) s.spec.residual) * s.gate * set.amount, 15.0);
            }
            else if (voice && s.enabled && ! s.retiring && s.n > 0)
            {
                const double over = softKnee (ratio - (s.thr + offset), 2.0);
                target = std::min (std::min (over, (double) s.spec.maxCut) * conf * set.amount, 15.0);
            }

            double attS, relS;
            speeds (s, attS, relS);
            const double a = 1.0 - std::exp (-dt / (target > s.cut ? attS : relS));
            s.cut += a * (target - s.cut);

            s.gPrev = s.gNow;
            s.gNow = std::pow (10.0, -s.cut / 20.0);

            if (s.retiring && s.cut < 0.02)
            {
                if (s.pending) { s.spec = s.target = s.next; s.enabled = true; configure (s, true); s.pending = false; s.retiring = false; }
                else           { s.active = false; s.retiring = false; s.cut = 0; s.gPrev = s.gNow = 1; }
            }
        }
    }

    double sr = 48000;
    Settings set;
    PitchTracker pitch;
    std::array<Slot, kMaxBands> slots;
    std::array<std::vector<float>, 2> delay;
    int look = 240, dpos = 0, tick = 0;
    SVF bbHp;
    double bbFast = 0, bbSlow = 0, peakHold = -120;
    std::array<SVF, 2> lowCut;
    double lowCutHz = 0, lcCur = 80, lcMix = 0;
    double pPre = 1.0e-9, pPost = 1.0e-9, makeup = 1.0;
};
} // namespace at
