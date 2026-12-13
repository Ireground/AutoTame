#pragma once
// AutoTame - vocal analysis (a C++ port of the Vox Check "Vocal" profile).
// Runs on a background thread. No JUCE dependency, so it can be tested offline.

#include <vector>
#include <array>
#include <complex>
#include <cmath>
#include <algorithm>
#include <cstring>

namespace at
{
constexpr double kPi = 3.14159265358979323846;

inline double dbPow (double p) { return 10.0 * std::log10 (p + 1.0e-20); }
inline double midiHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

inline const char* pcName (int pc)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((pc % 12) + 12) % 12];
}

//==============================================================================
// One correction band, as found by the analysis.
struct BandSpec
{
    enum Type { bell = 0, highShelf = 1 };
    enum Kind { noteResonance = 0, roomResonance = 1, harsh = 2, sibilance = 3 };

    int   type = bell;
    int   kind = noteResonance;
    float freq = 1000.0f;   // Hz
    float q = 4.0f;
    float maxCut = 6.0f;    // dB, positive
    float residual = 0.0f;  // dB above the surrounding spectrum (resonances) or spike size (harsh/sibilance)
    int   note1 = -1, note2 = -1, harmonic = 0;   // MIDI notes that trigger a note resonance
};

struct AnalysisResult
{
    static constexpr int kMax = 10;
    int numBands = 0;
    std::array<BandSpec, kMax> bands {};
    float lowCutHz = 0.0f;
    float lowNoteHz = 0.0f, highNoteHz = 0.0f;
};

//==============================================================================
class FFT
{
public:
    void prepare (int n)
    {
        N = n;
        tw.resize ((size_t) n / 2);
        for (int i = 0; i < n / 2; ++i)
            tw[(size_t) i] = std::polar (1.0, -2.0 * kPi * i / n);
        rev.resize ((size_t) n);
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
    }

    void perform (std::vector<std::complex<double>>& a, bool inverse) const
    {
        for (int i = 0; i < N; ++i)
            if (i < rev[(size_t) i]) std::swap (a[(size_t) i], a[(size_t) rev[(size_t) i]]);
        for (int len = 2; len <= N; len <<= 1)
        {
            const int step = N / len;
            for (int i = 0; i < N; i += len)
                for (int j = 0; j < len / 2; ++j)
                {
                    auto w = tw[(size_t) (j * step)];
                    if (inverse) w = std::conj (w);
                    const auto u = a[(size_t) (i + j)];
                    const auto v = a[(size_t) (i + j + len / 2)] * w;
                    a[(size_t) (i + j)] = u + v;
                    a[(size_t) (i + j + len / 2)] = u - v;
                }
        }
        if (inverse)
            for (auto& x : a) x /= (double) N;
    }

private:
    int N = 0;
    std::vector<std::complex<double>> tw;
    std::vector<int> rev;
};

//==============================================================================
class Analyzer
{
public:
    static constexpr int NN = 64, NOTE0 = 21, MAXB = 256;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        N = sr > 64000 ? 8192 : 4096;
        hop = N / 2;
        fft.prepare (N);
        buf.assign ((size_t) N, {});
        ring.assign ((size_t) N, 0.0f);
        win.resize ((size_t) N);
        win2.resize ((size_t) N / 2);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (N - 1));
        for (int i = 0; i < N / 2; ++i) win2[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / (N / 2 - 1));
        P.assign ((size_t) N / 2 + 1, 0.0);

        const double df = sr / N;
        nb = 0;
        for (int i = 0; i < MAXB; ++i)
        {
            const double c = fmin * std::pow (2.0, i / 24.0);
            if (c >= sr * 0.45) break;
            cen[(size_t) i] = c;
            blo[(size_t) i] = (int) std::ceil (c * std::pow (2.0, -1.0 / 48.0) / df);
            bhi[(size_t) i] = (int) std::floor (c * std::pow (2.0, 1.0 / 48.0) / df);
            bwid[(size_t) i] = c * (std::pow (2.0, 1.0 / 48.0) - std::pow (2.0, -1.0 / 48.0)) / df;
            nb = i + 1;
        }
        tlo = std::max (1, (int) std::lround (150.0 / df));
        thi = std::min (N / 2, (int) std::lround (12000.0 / df));
        lagLo = (int) std::floor (sr / 1000.0);
        lagHi = std::min (N / 2 - 2, (int) std::floor (sr / 60.0));
        reset();
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        pos = 0; fill = 0; hopCount = 0;
        sng.fill (0.0); songn = 0;
        for (auto& n : nsng) n.fill (0.0);
        ncs.fill (0.0);
        for (auto& h : evh) h.fill (0.0);
        evhn.fill (0.0);
        activeFrames = 0; voicedFrames = 0;
    }

    // Keep learning: older frames fade out over about 40 seconds.
    void setForgetting (bool on) { decay = on ? 1.0 - (double) hop / (sr * 40.0) : 1.0; }

    void push (const float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) pos] = x[i];
            pos = (pos + 1) % N;
            if (fill < N) ++fill;
            if (++hopCount >= hop)
            {
                hopCount = 0;
                if (fill >= N) frame();
            }
        }
    }

    double activeSeconds() const { return activeFrames * hop / sr; }
    double voicedSeconds() const { return voicedFrames * hop / sr; }

    bool analyze (AnalysisResult& out)
    {
        out = {};
        if (activeSeconds() < 4.0 || songn <= 0) return false;

        const double W = songn;
        std::array<double, MAXB> ltas {};
        for (int b = 0; b < nb; ++b) ltas[(size_t) b] = dbPow (sng[(size_t) b] / W / bwid[(size_t) b]);

        // pitch percentiles
        double ct = 0;
        for (int n = 0; n < NN; ++n) ct += ncs[(size_t) n];
        double p5 = 0, p90 = 0;
        if (ct > 0)
        {
            double cum = 0;
            for (int n = 0; n < NN; ++n)
            {
                cum += ncs[(size_t) n];
                if (p5 == 0 && cum >= ct * 0.05) p5 = midiHz (n + NOTE0);
                if (p90 == 0 && cum >= ct * 0.90) p90 = midiHz (n + NOTE0);
            }
        }
        out.lowNoteHz = (float) p5;
        out.highNoteHz = (float) p90;

        // resonances: fine smoothing minus 1-octave trend
        std::array<double, MAXB> rfine {}, rtr {};
        residArrays (ltas, rfine, rtr);

        struct Peak { double f = 0, r = 0; int b = 0, kind = 2, n1 = -1, n2 = -1, h = 0; };
        std::vector<Peak> peaks;
        for (int b = 6; b < nb - 6; ++b)
        {
            const double r = rfine[(size_t) b] - rtr[(size_t) b], f = cen[(size_t) b];
            if (! (f >= fmin * 1.4 && f <= 12000 && r >= 3)) continue;
            bool ok = true;
            for (int j = b - sepBands + 1; j <= b + sepBands - 1; ++j)
                if (j != b && rfine[(size_t) j] - rtr[(size_t) j] > r) ok = false;
            if (! ok) continue;
            int near = -1;
            for (size_t k = 0; k < peaks.size(); ++k)
                if (std::abs (peaks[k].b - b) < sepBands) near = (int) k;
            if (near >= 0)
            {
                if (r > peaks[(size_t) near].r) { peaks[(size_t) near].f = f; peaks[(size_t) near].r = r; peaks[(size_t) near].b = b; }
            }
            else if (peaks.size() < 10)
            {
                Peak p; p.f = f; p.r = r; p.b = b; peaks.push_back (p);
            }
            else
            {
                auto mn = std::min_element (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& c) { return a.r < c.r; });
                if (r > mn->r) { mn->f = f; mn->r = r; mn->b = b; }
            }
        }

        // classify: inside the sung range (melody), follows certain notes, or fixed
        for (auto& pk : peaks)
        {
            pk.kind = 2;
            if (p90 > 0 && pk.f <= p90 * 1.12) { pk.kind = 0; continue; }
            if (! (pk.f <= 1500.0 && ct > 0)) continue;

            std::array<double, NN> hitw {};
            std::array<int, NN> hith {};
            double hw = 0;
            for (int n = 0; n < NN; ++n)
            {
                if (ncs[(size_t) n] <= 0) continue;
                const double fn = midiHz (n + NOTE0);
                for (int h = 1; h <= 4; ++h)
                    if (hitw[(size_t) n] == 0 && std::abs (1200.0 * std::log2 (h * fn / pk.f)) < 60.0)
                    {
                        hitw[(size_t) n] = ncs[(size_t) n]; hith[(size_t) n] = h; hw += ncs[(size_t) n];
                    }
            }
            const double frac = hw / ct;
            if (! (frac >= 0.03 && frac < 0.97)) continue;

            const int b = pk.b, lo = std::max (0, b - 28), hi = std::min (nb - 1, b + 28);
            std::array<double, MAXB> exl = ltas;
            for (int j = lo; j <= hi; ++j)
            {
                double m = sng[(size_t) j];
                for (int n = 0; n < NN; ++n)
                    if (hitw[(size_t) n] > 0) m -= nsng[(size_t) n][(size_t) j];
                exl[(size_t) j] = dbPow (std::max (m, 0.0) / std::max (W - hw, 1.0e-6) / bwid[(size_t) j]);
            }
            const double rex = std::max ({ residOne (exl, b - 1), residOne (exl, b), residOne (exl, b + 1) });
            if (pk.r - rex >= 3.0)
            {
                pk.kind = 1;
                int bn = -1; double best = 0;
                for (int n = 0; n < NN; ++n) if (hitw[(size_t) n] > best) { best = hitw[(size_t) n]; bn = n; }
                pk.n1 = bn + NOTE0; pk.h = hith[(size_t) bn];
                const double md = best;
                hitw[(size_t) bn] = 0;
                best = 0; bn = -1;
                for (int n = 0; n < NN; ++n) if (hitw[(size_t) n] > best) { best = hitw[(size_t) n]; bn = n; }
                if (bn >= 0 && best >= md * 0.35) pk.n2 = bn + NOTE0;
            }
        }

        // event bands (0 = harsh 2.2-4.2 kHz, 1 = sibilance 5.5-11 kHz)
        double spike[2] {}, pct[2] {};
        for (int e = 0; e < 2; ++e)
        {
            if (evhn[(size_t) e] <= 10) continue;
            double cum = 0; int lo = -1, hi = -1;
            for (int i = 0; i < 240; ++i)
            {
                cum += evh[(size_t) e][(size_t) i];
                if (lo < 0 && cum >= evhn[(size_t) e] * 0.5) lo = i;
                if (hi < 0 && cum >= evhn[(size_t) e] * 0.95) hi = i;
            }
            spike[e] = (hi - lo) * 0.25;
            double cnt = 0;
            for (int i = std::min (239, lo + 24); i < 240; ++i) cnt += evh[(size_t) e][(size_t) i];
            pct[e] = 100.0 * cnt / evhn[(size_t) e];
        }

        // ---- build the correction bands ----
        std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& c) { return a.r > c.r; });
        int nres = 0;
        for (auto& pk : peaks)
        {
            if (pk.kind == 0 || pk.r < 4.0 || pk.f < 150.0 || pk.f > 1500.0 || nres >= 5) continue;
            BandSpec s;
            s.type = BandSpec::bell;
            const double range = std::min (8.0, std::max (3.0, std::round (pk.r)));
            if (pk.kind == 1)
            {
                s.kind = BandSpec::noteResonance; s.q = 4.0f; s.maxCut = (float) range;
                s.note1 = pk.n1; s.note2 = pk.n2; s.harmonic = pk.h;
            }
            else
            {
                s.kind = BandSpec::roomResonance; s.q = pk.f < 400 ? 3.0f : 4.0f; s.maxCut = (float) std::min (6.0, range);
            }
            s.freq = (float) pk.f;
            s.residual = (float) pk.r;
            out.bands[(size_t) out.numBands++] = s;
            ++nres;
        }

        {   // harsh upper mids
            const Peak* hp = nullptr;
            for (auto& pk : peaks) if (pk.f >= 2200 && pk.f <= 4200 && (hp == nullptr || pk.r > hp->r)) hp = &pk;
            if ((hp != nullptr && hp->r >= 2.5) || pct[0] > 3.0)
            {
                BandSpec s;
                s.type = BandSpec::bell; s.kind = BandSpec::harsh;
                const double f = hp != nullptr ? hp->f : std::sqrt (2200.0 * 4200.0);
                s.freq = (float) (std::round (f / 100.0) * 100.0);
                s.q = 1.4f;
                s.maxCut = (float) std::min (6.0, std::max (4.0, std::round (spike[0] / 2.0)));
                s.residual = (float) spike[0];
                out.bands[(size_t) out.numBands++] = s;
            }
        }
        if (spike[1] >= 8.0)
        {   // spiky sibilance
            BandSpec s;
            s.type = BandSpec::highShelf; s.kind = BandSpec::sibilance;
            s.freq = 6600.0f; s.q = 0.7f;
            s.maxCut = (float) std::min (9.0, std::max (4.0, std::round (spike[1] / 2.0)));
            s.residual = (float) spike[1];
            out.bands[(size_t) out.numBands++] = s;
        }

        // low cut from the lowest sung notes
        out.lowCutHz = p5 > 0 ? (float) std::clamp (std::round (p5 * 0.6 / 10.0) * 10.0, 60.0, 120.0) : 80.0f;
        return true;
    }

private:
    void residArrays (const std::array<double, MAXB>& L, std::array<double, MAXB>& fine, std::array<double, MAXB>& trend) const
    {
        for (int b = 0; b < nb; ++b)
        {
            fine[(size_t) b] = meanRange (L, b - 2, b + 2);
            trend[(size_t) b] = meanRange (L, b - 24, b + 24);
        }
    }
    double residOne (const std::array<double, MAXB>& L, int b) const
    {
        return meanRange (L, b - 2, b + 2) - meanRange (L, b - 24, b + 24);
    }
    double meanRange (const std::array<double, MAXB>& L, int a, int c) const
    {
        a = std::max (0, a); c = std::min (nb - 1, c);
        double s = 0; int n = 0;
        for (int j = a; j <= c; ++j) { s += L[(size_t) j]; ++n; }
        return n > 0 ? s / n : 0.0;
    }

    double pitch()
    {
        const int half = N / 2;
        for (int i = 0; i < N; ++i)
        {
            double v = 0;
            if (i < half) v = ring[(size_t) ((pos + half + i) % N)] * win2[(size_t) i];
            buf[(size_t) i] = { v, 0.0 };
        }
        fft.perform (buf, false);
        for (auto& c : buf) c = { std::norm (c), 0.0 };
        fft.perform (buf, true);
        const double r0 = buf[0].real();
        if (r0 <= 0) return 0;
        double best = -1; int bk = -1;
        for (int k = lagLo; k < lagHi; ++k)
            if (buf[(size_t) k].real() > best) { best = buf[(size_t) k].real(); bk = k; }
        if (! (bk > lagLo && bk < lagHi - 1 && best / r0 >= 0.5)) return 0;
        const double a = buf[(size_t) bk - 1].real(), b = buf[(size_t) bk].real(), c = buf[(size_t) bk + 1].real();
        const double den = a - 2 * b + c;
        return sr / (bk + (den < 0 ? 0.5 * (a - c) / den : 0.0));
    }

    void frame()
    {
        double ms = 0;
        for (int i = 0; i < N; ++i)
        {
            const double m = ring[(size_t) ((pos + i) % N)];
            buf[(size_t) i] = { m * win[(size_t) i], 0.0 };
            ms += m * m;
        }
        ms /= N;
        if (ms <= 1.0e-6) return;   // below about -60 dBFS: silence or breaths

        fft.perform (buf, false);
        for (int k = 0; k <= N / 2; ++k) P[(size_t) k] = std::norm (buf[(size_t) k]);

        double et = 0;
        for (int k = tlo; k <= thi; ++k) et += P[(size_t) k];

        std::array<double, MAXB> fb {};
        for (int b = 0; b < nb; ++b)
        {
            double m;
            if (bhi[(size_t) b] >= blo[(size_t) b])
            {
                m = 0;
                for (int k = blo[(size_t) b]; k <= bhi[(size_t) b]; ++k) m += P[(size_t) k];
                m /= (bhi[(size_t) b] - blo[(size_t) b] + 1);
            }
            else
            {
                const double fi = cen[(size_t) b] / (sr / N);
                const int k0 = (int) fi; const double fr = fi - k0;
                m = P[(size_t) k0] * (1 - fr) + P[(size_t) k0 + 1] * fr;
            }
            fb[(size_t) b] = m * bwid[(size_t) b];
        }

        int mi = -1;
        const double f0 = pitch();
        if (f0 > 0)
        {
            mi = (int) std::floor (69.0 + 12.0 * std::log2 (f0 / 440.0) + 0.5) - NOTE0;
            if (mi < 0 || mi >= NN) mi = -1;
        }

        // forgetting (Keep learning only)
        if (decay < 1.0)
        {
            songn *= decay;
            for (int b = 0; b < nb; ++b) sng[(size_t) b] *= decay;
            for (int n = 0; n < NN; ++n)
            {
                if (ncs[(size_t) n] <= 0) continue;
                ncs[(size_t) n] *= decay;
                for (int b = 0; b < nb; ++b) nsng[(size_t) n][(size_t) b] *= decay;
            }
            for (int e = 0; e < 2; ++e)
            {
                evhn[(size_t) e] *= decay;
                for (auto& v : evh[(size_t) e]) v *= decay;
            }
        }

        songn += 1;
        ++activeFrames;
        for (int b = 0; b < nb; ++b) sng[(size_t) b] += fb[(size_t) b];
        if (mi >= 0)
        {
            ++voicedFrames;
            ncs[(size_t) mi] += 1;
            for (int b = 0; b < nb; ++b) nsng[(size_t) mi][(size_t) b] += fb[(size_t) b];
        }

        const double fdb = dbPow (et);
        static constexpr double elo[2] = { 2200.0, 5500.0 }, ehi[2] = { 4200.0, 11000.0 };
        for (int e = 0; e < 2; ++e)
        {
            double ee = 0;
            for (int b = 0; b < nb; ++b) if (cen[(size_t) b] >= elo[e] && cen[(size_t) b] < ehi[e]) ee += fb[(size_t) b];
            const double ratio = dbPow (ee) - fdb;
            if (ratio > -59)
            {
                const int bin = std::clamp ((int) std::floor ((ratio + 60) * 4), 0, 239);
                evh[(size_t) e][(size_t) bin] += 1;
                evhn[(size_t) e] += 1;
            }
        }
    }

    int sepBands = 4;
    double sr = 48000, fmin = 60.0, decay = 1.0;
    int N = 4096, hop = 2048, nb = 0, tlo = 1, thi = 1, lagLo = 48, lagHi = 800;
    FFT fft;
    std::vector<std::complex<double>> buf;
    std::vector<float> ring;
    std::vector<double> win, win2, P;
    int pos = 0, fill = 0, hopCount = 0;
    std::array<double, MAXB> cen {}, bwid {};
    std::array<int, MAXB> blo {}, bhi {};
    std::array<double, MAXB> sng {};
    double songn = 0;
    std::array<std::array<double, MAXB>, NN> nsng {};
    std::array<double, NN> ncs {};
    std::array<std::array<double, 240>, 2> evh {};
    std::array<double, 2> evhn {};
    long activeFrames = 0, voicedFrames = 0;
};
//==============================================================================
// Joins several analyses (the whole song plus its sections) into one set of bands.
// A resonance found in any section is kept, judged by how strong it is where it shows up,
// so a problem that lives in one chorus is not averaged away by the rest of the song.
inline AnalysisResult mergeResults (const AnalysisResult& whole, const std::vector<AnalysisResult>& parts)
{
    std::vector<BandSpec> res, harsh, sib;
    auto addTo = [] (std::vector<BandSpec>& list, const BandSpec& b, double octaves)
    {
        for (auto& e : list)
            if (e.type == b.type && std::abs (std::log2 (e.freq / b.freq)) < octaves)
            {
                if (b.residual > e.residual) e = b;
                return;
            }
        list.push_back (b);
    };
    auto take = [&] (const AnalysisResult& r)
    {
        for (int i = 0; i < r.numBands; ++i)
        {
            const auto& b = r.bands[(size_t) i];
            if (b.kind == BandSpec::harsh)          addTo (harsh, b, 1.0);   // one harsh band
            else if (b.kind == BandSpec::sibilance) addTo (sib, b, 4.0);     // one sibilance band
            else                                    addTo (res, b, 1.0 / 6.0);
        }
    };
    take (whole);
    for (auto& r : parts) take (r);

    auto byStrength = [] (const BandSpec& a, const BandSpec& b) { return a.residual > b.residual; };
    std::sort (res.begin(), res.end(), byStrength);
    std::sort (harsh.begin(), harsh.end(), byStrength);
    std::sort (sib.begin(), sib.end(), byStrength);

    AnalysisResult out = whole;
    out.numBands = 0;
    const int maxRes = AnalysisResult::kMax - (harsh.empty() ? 0 : 1) - (sib.empty() ? 0 : 1);
    for (size_t i = 0; i < res.size() && (int) i < std::min (maxRes, 8); ++i) out.bands[(size_t) out.numBands++] = res[i];
    if (! harsh.empty()) out.bands[(size_t) out.numBands++] = harsh.front();
    if (! sib.empty())   out.bands[(size_t) out.numBands++] = sib.front();
    if (whole.lowCutHz <= 0)
        for (auto& r : parts) if (r.lowCutHz > 0) out.lowCutHz = out.lowCutHz > 0 ? std::min (out.lowCutHz, r.lowCutHz) : r.lowCutHz;
    return out;
}
} // namespace at
