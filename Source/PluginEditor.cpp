#include "PluginEditor.h"

using namespace atui;

static constexpr double kMinHz = 40.0, kMaxHz = 18000.0;
static constexpr double kTopDb = 4.0, kBottomDb = -16.0;

static juce::String noteName (int midi)
{
    if (midi < 0) return {};
    return juce::String (at::pcName (midi)) + juce::String (midi / 12 - 1);
}

static juce::String hzText (double hz)
{
    if (hz >= 1000.0) return juce::String (hz / 1000.0, hz >= 10000.0 ? 1 : (std::fmod (hz, 1000.0) < 1.0 ? 0 : 1)) + " kHz";
    return juce::String ((int) std::lround (hz)) + " Hz";
}

juce::Colour atui::bandColour (int kind)
{
    switch (kind)
    {
        case at::BandSpec::noteResonance: return cNote;
        case at::BandSpec::roomResonance: return cRoom;
        case at::BandSpec::harsh:         return cHarsh;
        default:                          return cSib;
    }
}

juce::String atui::bandName (const at::BandSpec& b)
{
    switch (b.kind)
    {
        case at::BandSpec::noteResonance:
        {
            juce::String n = noteName (b.note1);
            if (b.note2 >= 0) n << ", " << noteName (b.note2);
            return n.isEmpty() ? "Boxy notes" : "Boxy on " + n;
        }
        case at::BandSpec::roomResonance: return "Room resonance";
        case at::BandSpec::harsh:         return "Harshness";
        default:                          return "Sibilance";
    }
}

juce::String atui::bandDetail (const at::BandSpec& b)
{
    switch (b.kind)
    {
        case at::BandSpec::noteResonance: return hzText (b.freq) + "  ·  follows the sung note";
        case at::BandSpec::roomResonance: return hzText (b.freq) + "  ·  on every note";
        case at::BandSpec::harsh:         return hzText (b.freq) + "  ·  only on spikes";
        default:                          return "above " + hzText (b.freq) + "  ·  only on S and T";
    }
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
    setColour (juce::Label::textColourId, text);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, panel);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::TooltipWindow::backgroundColourId, panel.brighter (0.1f));
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, panelEdge);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float start, float end, juce::Slider& s)
{
    auto b = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f * scale);
    const float size = std::min (b.getWidth(), b.getHeight());
    b = b.withSizeKeepingCentre (size, size);
    const auto c = b.getCentre();
    const float r = size * 0.5f;
    const float thick = std::max (2.5f, r * 0.13f);
    const auto col = s.findColour (juce::Slider::rotarySliderFillColourId);

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d3150), c.x, c.y - r,
                                             juce::Colour (0xff0e1828), c.x, c.y + r, false));
    g.fillEllipse (b.reduced (thick * 1.6f));
    g.setColour (panelEdge);
    g.drawEllipse (b.reduced (thick * 1.6f), 1.0f);

    juce::Path track;
    track.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0, start, end, true);
    g.setColour (grid.brighter (0.15f));
    g.strokePath (track, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0;
    const float zeroAng = bipolar ? start + (end - start) * (float) s.valueToProportionOfLength (0.0) : start;
    const float ang = start + pos * (end - start);
    juce::Path val;
    val.addCentredArc (c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0, std::min (zeroAng, ang), std::max (zeroAng, ang), true);
    g.setColour (col.withAlpha (s.isEnabled() ? 1.0f : 0.4f));
    g.strokePath (val, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float pr = r - thick * 2.4f;
    juce::Point<float> p1 (c.x + pr * 0.35f * std::sin (ang), c.y - pr * 0.35f * std::cos (ang));
    juce::Point<float> p2 (c.x + pr * std::sin (ang), c.y - pr * std::cos (ang));
    g.setColour (text);
    g.drawLine ({ p1, p2 }, std::max (2.0f, thick * 0.6f));
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto col = b.findColour (juce::TextButton::buttonOnColourId);
    g.setColour (on ? col.withAlpha (0.22f) : panel.brighter (over ? 0.15f : 0.0f));
    g.fillRoundedRectangle (r, std::min (8.0f * scale, r.getHeight() * 0.3f));
    g.setColour (on ? col : panelEdge.brighter (over ? 0.3f : 0.0f));
    g.drawRoundedRectangle (r, std::min (8.0f * scale, r.getHeight() * 0.3f), 1.2f);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool)
{
    const bool on = b.getToggleState();
    g.setColour (on ? b.findColour (juce::TextButton::buttonOnColourId).brighter (0.3f) : (over ? text : textDim));
    g.setFont (juce::FontOptions (std::min (b.getHeight() * 0.42f, 13.0f * scale), juce::Font::bold));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setColour (juce::Label::textColourId, text);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setFont (juce::FontOptions (12.5f * scale));
    return l;
}

//==============================================================================
void atui::showRemoveMenu (AutoTameProcessor& proc, int slot, const at::BandSpec& spec, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (bandName (spec));
    m.addItem (1, "Remove this correction");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target).withMousePosition(),
                     [&proc, slot] (int r) { if (r == 1) proc.removeBand (slot); });
}

void SpectrumDisplay::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    int best = -1; float bestD = 12.0f * scale;
    for (int i = 0; i < at::Engine::kMaxBands; ++i)
    {
        const auto& b = snap.bands[(size_t) i];
        if (! b.active) continue;
        const float x = xForHz (b.spec.freq), y = yForDb (-b.cutDb);
        const float d = e.position.getDistanceFrom ({ x, y });
        const float dx = std::abs (e.position.x - x);   // the stem counts too
        const float dd = std::min (d, (e.position.y >= yForDb (0) - 4 * scale && e.position.y <= y + 4 * scale) ? dx : d);
        if (dd < bestD) { bestD = dd; best = i; }
    }
    if (best >= 0) atui::showRemoveMenu (proc, best, snap.bands[(size_t) best].spec, this);
}

//==============================================================================
SpectrumDisplay::SpectrumDisplay (AutoTameProcessor& p) : proc (p)
{
    fftData.assign (4096, 0.0f);
    window.resize (2048);
    for (int i = 0; i < 2048; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * i / 2047.0f);
    smoothDb.assign (1025, -120.0f);
    setInterceptsMouseClicks (false, false);
}

juce::Rectangle<float> SpectrumDisplay::plotArea() const
{
    return getLocalBounds().toFloat().reduced (10.0f * scale, 8.0f * scale).withTrimmedBottom (14.0f * scale).withTrimmedLeft (22.0f * scale);
}
float SpectrumDisplay::xForHz (double hz) const
{
    auto a = plotArea();
    return a.getX() + a.getWidth() * (float) (std::log (hz / kMinHz) / std::log (kMaxHz / kMinHz));
}
float SpectrumDisplay::yForDb (double db) const
{
    auto a = plotArea();
    return a.getY() + a.getHeight() * (float) ((kTopDb - db) / (kTopDb - kBottomDb));
}

double SpectrumDisplay::responseDb (double hz, bool atMax) const
{
    using C = std::complex<double>;
    C h (1.0, 0.0);
    for (const auto& b : snap.bands)
    {
        if (! b.active || ! b.enabled) continue;
        const double cut = atMax ? std::min (15.0, (double) b.spec.maxCut * amount) : (double) b.cutDb;
        const double G = std::pow (10.0, -cut / 20.0);
        const C s (0.0, hz / b.spec.freq);
        if (b.spec.type == at::BandSpec::highShelf)
        {
            const double k = 1.41421356;
            h *= (G * s * s + std::sqrt (G) * k * s + 1.0) / (s * s + k * s + 1.0);
        }
        else
        {
            const double k = 1.0 / b.spec.q;
            h *= (s * s + G * k * s + 1.0) / (s * s + k * s + 1.0);
        }
    }
    if (snap.lowCutHz > 0 && snap.lowCutMix > 0.001f)
    {
        const C s (0.0, hz / snap.lowCutHz);
        const C hp = s * s / (s * s + 1.41421356 * s + 1.0);
        h *= 1.0 + (double) snap.lowCutMix * (hp - 1.0);
    }
    return 20.0 * std::log10 (std::abs (h) + 1.0e-9);
}

void SpectrumDisplay::update (const UiSnapshot& s, float amt)
{
    snap = s;
    amount = amt;

    // live input spectrum
    const int pos = proc.scopePos.load();
    for (int i = 0; i < 2048; ++i)
    {
        const int idx = (pos - 2048 + i + AutoTameProcessor::kScopeSize) & (AutoTameProcessor::kScopeSize - 1);
        fftData[(size_t) i] = proc.scope[(size_t) idx] * window[(size_t) i];
    }
    std::fill (fftData.begin() + 2048, fftData.end(), 0.0f);
    fft.performFrequencyOnlyForwardTransform (fftData.data());
    for (int k = 0; k <= 1024; ++k)
    {
        const float db = juce::Decibels::gainToDecibels (fftData[(size_t) k] * 2.0f / 1024.0f, -120.0f);
        auto& sm = smoothDb[(size_t) k];
        sm = db > sm ? sm + 0.5f * (db - sm) : sm + 0.12f * (db - sm);
    }
    repaint();
}

void SpectrumDisplay::paint (juce::Graphics& g)
{
    const float s = scale;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 8.0f * s);
    g.setColour (panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f * s, 1.0f);

    const auto a = plotArea();
    g.setFont (juce::FontOptions (10.0f * s));

    // grid
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 })
    {
        const float x = xForHz (f);
        g.setColour (grid);
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
        g.setColour (textDim.withAlpha (0.8f));
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 20 * s, a.getBottom() + 1 * s, 40 * s, 12 * s), juce::Justification::centred);
    }
    for (double db = 0; db >= kBottomDb; db -= 4.0)
    {
        const float y = yForDb (db);
        g.setColour (db == 0 ? panelEdge.brighter (0.25f) : grid);
        g.drawHorizontalLine ((int) y, a.getX(), a.getRight());
        g.setColour (textDim.withAlpha (0.8f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (a.getX() - 22 * s, y - 6 * s, 19 * s, 12 * s), juce::Justification::centredRight);
    }

    // input spectrum, drawn faintly behind (its own scale: -84..0 dBFS over the full height)
    {
        const double sr = proc.getSampleRateSafe();
        juce::Path sp;
        bool started = false;
        float lastX = -1;
        for (int k = 1; k <= 1024; ++k)
        {
            const double hz = k * sr / 2048.0;
            if (hz < kMinHz || hz > kMaxHz) continue;
            const float x = xForHz (hz);
            if (x - lastX < 1.5f && k > 1) continue;
            lastX = x;
            const float db = juce::jlimit (-84.0f, 0.0f, smoothDb[(size_t) k] + 4.5f * (float) std::log2 (hz / 1000.0));   // tilt so a voice reads flat
            const float y = a.getBottom() - a.getHeight() * (db + 84.0f) / 84.0f;
            if (! started) { sp.startNewSubPath (x, a.getBottom()); started = true; }
            sp.lineTo (x, y);
        }
        if (started)
        {
            sp.lineTo (lastX, a.getBottom());
            sp.closeSubPath();
            g.setColour (accent.withAlpha (0.10f));
            g.fillPath (sp);
            g.setColour (accent.withAlpha (0.25f));
            g.strokePath (sp, juce::PathStrokeType (1.0f));
        }
    }

    // what the bands can do at most (dim) and what they do right now (bright)
    for (int pass = 0; pass < 2; ++pass)
    {
        juce::Path p;
        for (float x = a.getX(); x <= a.getRight(); x += 2.0f)
        {
            const double hz = kMinHz * std::pow (kMaxHz / kMinHz, (double) ((x - a.getX()) / a.getWidth()));
            const float y = juce::jlimit (a.getY(), a.getBottom(), yForDb (responseDb (hz, pass == 0)));
            if (x == a.getX()) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        if (pass == 0)
        {
            g.setColour (textDim.withAlpha (0.45f));
            const float dashes[] = { 4.0f * s, 4.0f * s };
            juce::Path dashed;
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, p, dashes, 2);
            g.fillPath (dashed);
        }
        else
        {
            juce::Path fill (p);
            fill.lineTo (a.getRight(), yForDb (0)); fill.lineTo (a.getX(), yForDb (0)); fill.closeSubPath();
            g.setColour (cNote.withAlpha (0.12f));
            g.fillPath (fill);
            g.setColour (text);
            g.strokePath (p, juce::PathStrokeType (2.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // band markers
    for (const auto& b : snap.bands)
    {
        if (! b.active) continue;
        const auto col = bandColour (b.spec.kind).withAlpha (b.enabled ? 1.0f : 0.35f);
        const float x = xForHz (b.spec.freq);
        const float y = yForDb (-b.cutDb);
        g.setColour (col.withAlpha (b.enabled ? 0.5f : 0.2f));
        g.drawLine (x, yForDb (0), x, y, 1.5f);
        g.setColour (col);
        g.fillEllipse (x - 5 * s, y - 5 * s, 10 * s, 10 * s);
        g.setColour (bgBottom);
        g.drawEllipse (x - 5 * s, y - 5 * s, 10 * s, 10 * s, 1.2f);
    }
    if (snap.lowCutHz > 0)
    {
        const float x = xForHz (snap.lowCutHz);
        g.setColour (cLow.withAlpha (snap.lowCutMix > 0.5f ? 0.9f : 0.3f));
        g.fillEllipse (x - 4 * s, yForDb (-3) - 4 * s, 8 * s, 8 * s);
    }

    // live pitch
    if (snap.pitchHz > 0)
    {
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (snap.pitchHz / 440.0));
        g.setColour (textDim);
        g.setFont (juce::FontOptions (11.0f * s, juce::Font::bold));
        g.drawText ("NOTE " + noteName (midi), a.reduced (6 * s), juce::Justification::topRight);
    }
}

//==============================================================================
void BandList::update (const UiSnapshot& s, float amt, bool lc)
{
    snap = s;
    amount = amt;
    lowCutOn = lc;
    rows.clear();
    if (snap.lowCutHz > 0) rows.push_back ({ -1, true });
    std::vector<int> order;
    for (int i = 0; i < at::Engine::kMaxBands; ++i) if (snap.bands[(size_t) i].active) order.push_back (i);
    std::sort (order.begin(), order.end(), [this] (int a, int b) { return snap.bands[(size_t) a].spec.freq < snap.bands[(size_t) b].spec.freq; });
    for (int i : order) rows.push_back ({ i, false });
    repaint();
}

float BandList::rowHeight() const
{
    auto a = getLocalBounds().toFloat().reduced (8.0f * scale);
    a.removeFromTop (22.0f * scale);
    const float fit = a.getHeight() / (float) std::max<size_t> (1, rows.size());
    return juce::jlimit (26.0f * scale, 40.0f * scale, fit);
}

juce::Rectangle<float> BandList::rowBounds (int r) const
{
    auto a = getLocalBounds().toFloat().reduced (8.0f * scale);
    a.removeFromTop (22.0f * scale);
    return { a.getX(), a.getY() + r * rowHeight(), a.getWidth(), rowHeight() - 4.0f * scale };
}
juce::Rectangle<float> BandList::switchArea (juce::Rectangle<float> row) const
{
    return row.withWidth (40.0f * scale);
}
juce::Rectangle<float> BandList::listenArea (juce::Rectangle<float> row) const
{
    return row.withTrimmedLeft (row.getWidth() - 34.0f * scale);
}

int BandList::partAt (juce::Point<float> p, int& row) const
{
    for (int r = 0; r < (int) rows.size(); ++r)
    {
        const auto rb = rowBounds (r);
        if (! rb.contains (p)) continue;
        row = r;
        if (switchArea (rb).contains (p)) return 1;
        if (! rows[(size_t) r].lowCut && listenArea (rb).contains (p)) return 2;
        return 0;
    }
    row = -1;
    return 0;
}

void BandList::mouseMove (const juce::MouseEvent& e)
{
    int r; const int part = partAt (e.position, r);
    if (r != hoverRow || part != hoverPart) { hoverRow = r; hoverPart = part; repaint(); }
    setMouseCursor (part > 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void BandList::mouseDown (const juce::MouseEvent& e)
{
    int r; const int part = partAt (e.position, r);
    if (r >= 0 && e.mods.isPopupMenu())
    {
        const auto& row = rows[(size_t) r];
        if (! row.lowCut) atui::showRemoveMenu (proc, row.slot, snap.bands[(size_t) row.slot].spec, this);
        return;
    }
    if (r < 0 || part == 0) return;
    const auto& row = rows[(size_t) r];
    if (row.lowCut)
    {
        if (auto* p = proc.apvts.getParameter ("lowcut")) p->setValueNotifyingHost (lowCutOn ? 0.0f : 1.0f);
        return;
    }
    if (part == 1)
    {
        const bool on = ! snap.bands[(size_t) row.slot].enabled;
        proc.setBandEnabled (row.slot, on);
        snap.bands[(size_t) row.slot].enabled = on;
    }
    else
    {
        proc.setListenBand (proc.getListenBand() == row.slot ? -1 : row.slot);
    }
    repaint();
}

void BandList::paint (juce::Graphics& g)
{
    const float s = scale;
    auto bounds = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (bounds, 8.0f * s);
    g.setColour (panelEdge);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 8.0f * s, 1.0f);

    auto head = bounds.reduced (12.0f * s, 8.0f * s).removeFromTop (16.0f * s);
    g.setColour (textDim);
    g.setFont (juce::FontOptions (10.5f * s, juce::Font::bold));
    g.drawText ("CORRECTIONS", head, juce::Justification::centredLeft);
    g.drawText ("CUT NOW", head.withTrimmedRight (40.0f * s), juce::Justification::centredRight);

    if (rows.empty())
    {
        g.setColour (textDim);
        g.setFont (juce::FontOptions (13.0f * s));
        g.drawFittedText ("Nothing learned yet.\nPress WHOLE SONG, or LEARN and play the vocal.", bounds.reduced (16 * s).toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    const int listen = proc.getListenBand();
    for (int r = 0; r < (int) rows.size(); ++r)
    {
        const auto rb = rowBounds (r);
        if (rb.getBottom() > bounds.getBottom() + 1.0f) break;
        const auto& row = rows[(size_t) r];

        bool enabled; juce::Colour col; juce::String name, detail; float cut = 0, maxCut = 0;
        if (row.lowCut)
        {
            enabled = lowCutOn; col = cLow; name = "Low cut";
            detail = hzText (snap.lowCutHz) + "  ·  12 dB/oct, below the lowest notes";
        }
        else
        {
            const auto& b = snap.bands[(size_t) row.slot];
            enabled = b.enabled; col = bandColour (b.spec.kind);
            name = bandName (b.spec); detail = bandDetail (b.spec);
            cut = b.cutDb; maxCut = std::min (15.0f, b.spec.maxCut * amount);
        }

        g.setColour (r == hoverRow ? grid.brighter (0.1f) : grid.withAlpha (0.6f));
        g.fillRoundedRectangle (rb, 6.0f * s);

        // on/off switch
        auto sw = switchArea (rb).withSizeKeepingCentre (26.0f * s, 14.0f * s);
        g.setColour (enabled ? col.withAlpha (0.85f) : panelEdge);
        g.fillRoundedRectangle (sw, sw.getHeight() * 0.5f);
        const float kx = enabled ? sw.getRight() - sw.getHeight() + 2 * s : sw.getX() + 2 * s;
        g.setColour (enabled ? bgBottom : textDim);
        g.fillEllipse (kx, sw.getY() + 2 * s, sw.getHeight() - 4 * s, sw.getHeight() - 4 * s);

        auto body = rb.withTrimmedLeft (44.0f * s).withTrimmedRight (row.lowCut ? 8.0f * s : 38.0f * s);
        auto meter = body.removeFromRight (96.0f * s);
        g.setColour (enabled ? text : textDim);
        g.setFont (juce::FontOptions (13.0f * s, juce::Font::bold));
        if (rb.getHeight() < 31.0f * s)
        {
            // compact row (many corrections): name and detail on one line
            const float nw = juce::GlyphArrangement::getStringWidth (juce::FontOptions (13.0f * s, juce::Font::bold), name) + 10.0f * s;
            g.drawText (name, body, juce::Justification::centredLeft, true);
            g.setColour (textDim);
            g.setFont (juce::FontOptions (10.5f * s));
            g.drawText (detail, body.withTrimmedLeft (nw), juce::Justification::centredLeft, true);
        }
        else
        {
            g.drawText (name, body.withTrimmedBottom (body.getHeight() * 0.45f), juce::Justification::bottomLeft, true);
            g.setColour (textDim);
            g.setFont (juce::FontOptions (10.5f * s));
            g.drawText (detail, body.withTrimmedTop (body.getHeight() * 0.55f), juce::Justification::topLeft, true);
        }

        if (row.lowCut)
        {
            g.setColour (enabled ? cLow.withAlpha (0.8f) : textDim);
            g.setFont (juce::FontOptions (11.0f * s, juce::Font::bold));
            g.drawText (enabled ? "ON" : "OFF", meter, juce::Justification::centredRight);
        }
        else
        {
            // cut meter: 0..12 dB, with a tick at this band's limit
            auto bar = meter.withSizeKeepingCentre (meter.getWidth(), 6.0f * s).withTrimmedRight (36.0f * s);
            g.setColour (bgBottom);
            g.fillRoundedRectangle (bar, 3.0f * s);
            const float fullDb = 12.0f;
            g.setColour (col.withAlpha (enabled ? 0.95f : 0.3f));
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, cut / fullDb)), 3.0f * s);
            const float tx = bar.getX() + bar.getWidth() * juce::jlimit (0.0f, 1.0f, maxCut / fullDb);
            g.setColour (textDim);
            g.drawVerticalLine ((int) tx, bar.getY() - 3 * s, bar.getBottom() + 3 * s);
            g.setColour (enabled ? text : textDim);
            g.setFont (juce::FontOptions (11.0f * s));
            g.drawText (cut >= 0.05f ? "-" + juce::String (cut, 1) : "0.0", meter.withTrimmedLeft (meter.getWidth() - 34.0f * s), juce::Justification::centredRight);

            // listen (solo what this band removes)
            auto la = listenArea (rb).withSizeKeepingCentre (24.0f * s, 20.0f * s);
            const bool on = listen == row.slot;
            g.setColour (on ? col.withAlpha (0.3f) : (hoverRow == r && hoverPart == 2 ? panelEdge : juce::Colours::transparentBlack));
            g.fillRoundedRectangle (la, 4.0f * s);
            g.setColour (on ? col : textDim);
            // little headphones
            juce::Path hp;
            const auto c = la.getCentre();
            const float rr = 6.0f * s;
            hp.addCentredArc (c.x, c.y + 1 * s, rr, rr, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
            g.strokePath (hp, juce::PathStrokeType (1.6f * s));
            g.fillRoundedRectangle (c.x - rr - 1.5f * s, c.y, 3.5f * s, 6 * s, 1.2f * s);
            g.fillRoundedRectangle (c.x + rr - 2.0f * s, c.y, 3.5f * s, 6 * s, 1.2f * s);
        }
    }
}

//==============================================================================
AutoTameEditor::AutoTameEditor (AutoTameProcessor& p)
    : AudioProcessorEditor (p), proc (p), spectrum (p), bandList (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (spectrum);
    addAndMakeVisible (bandList);

    auto setupKnob = [this] (Knob& k, const char* id, const char* name, juce::Colour col)
    {
        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 18);
        k.slider.setColour (juce::Slider::rotarySliderFillColourId, col);
        k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.slider);
        k.label.setText (name, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, textDim);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    };
    setupKnob (amount, "amount", "AMOUNT", cNote);
    setupKnob (output, "out", "OUTPUT", accent);
    amount.slider.textFromValueFunction = [] (double v) { return juce::String ((int) std::lround (v)) + " %"; };
    amount.slider.updateText();
    amount.slider.setDoubleClickReturnValue (true, 100.0);
    output.slider.setDoubleClickReturnValue (true, 0.0);
    amount.slider.setTooltip ("How hard AutoTame corrects. 100% brings each problem back to normal; above that it cuts deeper (each band has a limit).");
    output.slider.setTooltip ("Output level.");

    learnBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    learnBtn.setTooltip ("Starts over: press, then play a part of the vocal. Press again when it's done.");
    learnBtn.onClick = [this]
    {
        if (proc.isLearning() && proc.getLearnMode() == AutoTameProcessor::modeFresh) proc.stopLearning();
        else proc.startLearning (false);
    };
    addBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    addBtn.setTooltip ("Learn another section and ADD its corrections to the ones you have. Nothing learned before is lost.");
    addBtn.onClick = [this]
    {
        if (proc.isLearning() && proc.getLearnMode() == AutoTameProcessor::modeAdd) proc.stopLearning();
        else proc.startLearning (true);
    };
    wholeBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    wholeBtn.setTooltip ("Learns the whole song in one go. In REAPER it reads this track's audio, no playback needed. "
                         "Otherwise press play and let the song run: it stops by itself at the end.");
    wholeBtn.onClick = [this]
    {
        const int ws = proc.getWholeState();
        if (ws != AutoTameProcessor::wholeIdle) proc.cancelWholeSong();
        else if (proc.isLearning() && proc.getLearnMode() == AutoTameProcessor::modeWhole) proc.stopLearning();
        else proc.startWholeSong();
    };
    keepBtn.setClickingTogglesState (true);
    keepBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    keepBtn.setTooltip ("Keeps adjusting slowly to the last 40 seconds or so, for songs whose sections sound very different.");
    keepAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "keep", keepBtn);
    clearBtn.setColour (juce::TextButton::buttonOnColourId, cNote);
    clearBtn.setTooltip ("Forget everything learned.");
    clearBtn.onClick = [this] { proc.clearBands(); };

    saveBtn.setTooltip ("Save what was learned to a file, to reuse it on other takes from the same singer and room.");
    loadBtn.setTooltip ("Load a saved profile.");
    saveBtn.onClick = [this] { saveProfile(); };
    loadBtn.onClick = [this] { loadProfile(); };

    deltaBtn.setClickingTogglesState (true);
    deltaBtn.setColour (juce::TextButton::buttonOnColourId, cRoom);
    deltaBtn.setTooltip ("Listen only to what AutoTame removes.");
    deltaAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "delta", deltaBtn);

    lowCutBtn.setClickingTogglesState (true);
    lowCutBtn.setColour (juce::TextButton::buttonOnColourId, cLow);
    lowCutBtn.setTooltip ("High-pass just below the lowest sung notes (set by Learn).");
    lowCutAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "lowcut", lowCutBtn);
    autoGainBtn.setClickingTogglesState (true);
    autoGainBtn.setColour (juce::TextButton::buttonOnColourId, cSib);
    autoGainBtn.setTooltip ("Makes up the level the cuts remove (up to +6 dB), so bypass comparisons are fair.");
    autoGainAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "autogain", autoGainBtn);

    const char* speedNames[] = { "SMOOTH", "NORMAL", "FAST" };
    const char* speedTips[] = { "Slower, gentler moves. Best for slow songs and long notes.",
                                "The default.",
                                "Quicker moves for fast, busy vocals and rap." };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = speedBtns[(size_t) i];
        b.setButtonText (speedNames[i]);
        b.setTooltip (speedTips[i]);
        b.setColour (juce::TextButton::buttonOnColourId, accent);
        b.onClick = [this, i]
        {
            if (auto* prm = proc.apvts.getParameter ("speed")) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        };
    }

    for (auto* b : { &learnBtn, &addBtn, &wholeBtn, &keepBtn, &clearBtn, &saveBtn, &loadBtn, &deltaBtn, &lowCutBtn, &autoGainBtn })
        addAndMakeVisible (*b);
    for (auto& b : speedBtns) addAndMakeVisible (b);

    // Read the remembered size BEFORE anything can resize the window.
    const int savedW = juce::jlimit (720, 2000, proc.editorWidth.load());
    const int savedH = juce::jlimit (460, 1300, proc.editorHeight.load());
    setResizable (true, true);
    setResizeLimits (720, 460, 2000, 1300);
    setSize (savedW, savedH);
    sizeRestored = true;
    startTimerHz (30);
}

AutoTameEditor::~AutoTameEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void AutoTameEditor::saveProfile()
{
    chooser = std::make_unique<juce::FileChooser> ("Save AutoTame profile",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AutoTame profile.autotame"),
                                                   "*.autotame");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension ("autotame")) f = f.withFileExtension ("autotame");
                              auto t = proc.bandsToTree();
                              if (auto xml = t.createXml()) xml->writeTo (f);
                          });
}

void AutoTameEditor::loadProfile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load AutoTame profile",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   "*.autotame");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              if (auto xml = juce::XmlDocument::parse (f))
                              {
                                  if (proc.isLearning()) proc.stopLearning();
                                  proc.bandsFromTree (juce::ValueTree::fromXml (*xml));
                              }
                          });
}

static juce::String timeText (float sec)
{
    const int s = (int) sec;
    return s >= 60 ? juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2) : juce::String (s) + " s";
}

void AutoTameEditor::timerCallback()
{
    const auto snap = proc.getSnapshot();
    const float amt = proc.apvts.getRawParameterValue ("amount")->load() * 0.01f;
    const bool lc = proc.apvts.getRawParameterValue ("lowcut")->load() > 0.5f;
    spectrum.update (snap, amt);
    bandList.update (snap, amt, lc);

    const int sp = (int) proc.apvts.getRawParameterValue ("speed")->load();
    for (int i = 0; i < 3; ++i) speedBtns[(size_t) i].setToggleState (i == sp, juce::dontSendNotification);

    int nb = 0;
    for (auto& b : snap.bands) if (b.active) ++nb;
    const bool learning = proc.isLearning();
    const int mode = proc.getLearnMode();
    const int ws = proc.getWholeState();
    const bool fresh = learning && mode == AutoTameProcessor::modeFresh;
    const bool adding = learning && mode == AutoTameProcessor::modeAdd;
    const bool wholeListening = learning && mode == AutoTameProcessor::modeWhole;
    const bool wholeBusy = ws != AutoTameProcessor::wholeIdle || wholeListening;

    learnBtn.setToggleState (fresh, juce::dontSendNotification);
    learnBtn.setButtonText (fresh ? "STOP LEARNING" : (nb > 0 ? "LEARN AGAIN" : "LEARN"));
    addBtn.setToggleState (adding, juce::dontSendNotification);
    addBtn.setButtonText (adding ? "STOP ADDING" : "ADD SECTION");
    wholeBtn.setToggleState (wholeBusy, juce::dontSendNotification);
    wholeBtn.setButtonText (wholeListening ? "STOP" : (ws != AutoTameProcessor::wholeIdle ? "CANCEL" : "WHOLE SONG"));

    const float secs = proc.learnedSeconds();
    const juce::String bandsSoFar = juce::String (nb) + (nb == 1 ? " band" : " bands") + " so far.";
    juce::String st;
    if (ws == AutoTameProcessor::wholeReading)
        st = "Reading the vocal from this track... " + juce::String ((int) (proc.getWholeProgress() * 100)) + "%";
    else if (ws == AutoTameProcessor::wholeAnalysing)
        st = "Learning the whole song... " + juce::String ((int) (proc.getWholeProgress() * 100)) + "%";
    else if (ws == AutoTameProcessor::wholeArmed)
        st = "Press play: AutoTame listens to the whole song and stops by itself when playback stops.";
    else if (wholeListening)
        st = "Listening to the whole song: " + timeText (secs) + " of voice, " + bandsSoFar + " Stops when playback stops.";
    else if (learning)
    {
        if (secs < 4.0f) st = adding ? "Adding: play the section. Earlier corrections stay."
                                     : "Listening... play the vocal. Bands appear after a few seconds of singing.";
        else st = (adding ? "Adding: " : "Listening: ") + timeText (secs) + " of voice, " + bandsSoFar
                  + (adding ? " Press STOP ADDING when the section is done." : " Press STOP LEARNING when the part is done.");
    }
    else if (proc.getWholeMessage().isNotEmpty())
        st = proc.getWholeMessage();
    else if (nb > 0 || snap.lowCutHz > 0)
    {
        st = juce::String (nb) + (nb == 1 ? " correction" : " corrections") + " learned";
        if (secs > 0) st << " from " << timeText (secs) << " of voice";
        st << ". Tweak AMOUNT to taste. Right-click one to remove it.";
        if (proc.getListenBand() >= 0) st = "Listening to what one band removes. Click the headphones again to go back.";
    }
    else
        st = "Press WHOLE SONG to learn it all, or LEARN and play one part.";
    if (snap.makeupDb > 0.05f && ! learning && ws == AutoTameProcessor::wholeIdle && proc.getListenBand() < 0)
        st << "   Auto gain +" << juce::String (snap.makeupDb, 1) << " dB";
    if (st != status) { status = st; repaint (learnStrip); }

    pulse += 0.12f;
    const auto pulsing = accent.interpolatedWith (text, 0.25f + 0.25f * std::sin (pulse));
    learnBtn.setColour (juce::TextButton::buttonOnColourId, fresh ? pulsing : accent);
    addBtn.setColour (juce::TextButton::buttonOnColourId, adding ? pulsing : accent);
    wholeBtn.setColour (juce::TextButton::buttonOnColourId, wholeBusy ? pulsing : accent);
}

void AutoTameEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0, 0, bgBottom, 0, (float) getHeight(), false));
    g.fillAll();

    const float s = scale;
    auto header = getLocalBounds().removeFromTop ((int) (46 * s)).reduced ((int) (16 * s), 0);
    const auto titleFont = juce::Font (juce::FontOptions (22.0f * s, juce::Font::bold));
    g.setFont (titleFont);
    g.setColour (text);
    g.drawText ("Auto", header, juce::Justification::centredLeft);
    const int w1 = juce::GlyphArrangement::getStringWidthInt (titleFont, "Auto");
    g.setColour (accent);
    g.drawText ("Tame", header.withTrimmedLeft (w1), juce::Justification::centredLeft);
    const int w2 = juce::GlyphArrangement::getStringWidthInt (titleFont, "Tame");
    g.setColour (textDim);
    g.setFont (juce::FontOptions (12.0f * s));
    g.drawText ("automatic vocal resonance tamer", header.withTrimmedLeft (w1 + w2 + (int) (12 * s)), juce::Justification::centredLeft);

    // learn strip
    g.setColour (panel);
    g.fillRoundedRectangle (learnStrip.toFloat(), 8.0f * s);
    g.setColour (panelEdge);
    g.drawRoundedRectangle (learnStrip.toFloat().reduced (0.5f), 8.0f * s, 1.0f);
    auto stText = learnStrip.reduced ((int) (12 * s), 0)
                            .withTrimmedLeft (wholeBtn.getRight() - learnStrip.getX())
                            .withTrimmedRight (learnStrip.getRight() - keepBtn.getX() + (int) (8 * s));
    g.setColour (proc.isLearning() || proc.getWholeState() != AutoTameProcessor::wholeIdle ? text : textDim.brighter (0.25f));
    g.setFont (juce::FontOptions (12.0f * s));
    g.drawFittedText (status, stText, juce::Justification::centredLeft, 3, 0.85f);

    // controls panel
    g.setColour (panel);
    g.fillRoundedRectangle (controlPanel.toFloat(), 8.0f * s);
    g.setColour (panelEdge);
    g.drawRoundedRectangle (controlPanel.toFloat().reduced (0.5f), 8.0f * s, 1.0f);
    g.setColour (textDim);
    g.setFont (juce::FontOptions (10.5f * s, juce::Font::bold));
    g.drawText ("SPEED", speedArea.withHeight ((int) (16 * s)).translated (0, -(int) (20 * s)), juce::Justification::centred);
}

void AutoTameEditor::resized()
{
    if (sizeRestored)
    {
        proc.editorWidth.store (getWidth());
        proc.editorHeight.store (getHeight());
    }

    scale = std::min (getWidth() / 940.0f, getHeight() / 600.0f);
    lnf.scale = scale;
    spectrum.scale = bandList.scale = scale;
    const float s = scale;
    const auto S = [s] (float v) { return (int) std::lround (v * s); };

    auto r = getLocalBounds();
    auto header = r.removeFromTop (S (46)).reduced (S (16), S (10));
    deltaBtn.setBounds (header.removeFromRight (S (74)));
    header.removeFromRight (S (8));
    loadBtn.setBounds (header.removeFromRight (S (112)));
    header.removeFromRight (S (6));
    saveBtn.setBounds (header.removeFromRight (S (112)));

    r.reduce (S (12), 0);
    r.removeFromBottom (S (12));

    learnStrip = r.removeFromTop (S (60));
    {
        auto ls = learnStrip.reduced (S (10), S (12));
        learnBtn.setBounds (ls.removeFromLeft (S (128)));
        ls.removeFromLeft (S (6));
        addBtn.setBounds (ls.removeFromLeft (S (118)));
        ls.removeFromLeft (S (6));
        wholeBtn.setBounds (ls.removeFromLeft (S (112)));
        clearBtn.setBounds (ls.removeFromRight (S (64)));
        ls.removeFromRight (S (6));
        keepBtn.setBounds (ls.removeFromRight (S (122)));
    }
    r.removeFromTop (S (10));

    controlPanel = r.removeFromBottom (S (124));
    r.removeFromBottom (S (10));

    auto listArea = r.removeFromRight (juce::jmax (S (330), (int) (r.getWidth() * 0.4f)));
    r.removeFromRight (S (10));
    spectrum.setBounds (r);
    bandList.setBounds (listArea);

    auto cp = controlPanel.reduced (S (12), S (8));
    auto knobCell = [&] (Knob& k, int w)
    {
        auto cell = cp.removeFromLeft (w);
        k.label.setFont (juce::FontOptions (10.5f * s, juce::Font::bold));
        k.label.setBounds (cell.removeFromTop (S (16)));
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, w, S (18));
        k.slider.setBounds (cell);
        k.slider.sendLookAndFeelChange();
    };
    knobCell (amount, S (120));
    cp.removeFromLeft (S (16));

    {   // speed: three buttons
        auto sa = cp.removeFromLeft (S (300));
        speedArea = sa.withSizeKeepingCentre (sa.getWidth(), S (34)).translated (0, S (8));
        auto b = speedArea;
        const int bw = (b.getWidth() - S (12)) / 3;
        for (auto& btn : speedBtns) { btn.setBounds (b.removeFromLeft (bw)); b.removeFromLeft (S (6)); }
    }
    cp.removeFromLeft (S (16));

    knobCell (output, S (100));
    {
        auto tg = cp.reduced (S (8), 0);
        tg = tg.withSizeKeepingCentre (juce::jmin (tg.getWidth(), S (170)), S (80));
        lowCutBtn.setBounds (tg.removeFromTop (S (34)));
        tg.removeFromTop (S (12));
        autoGainBtn.setBounds (tg.removeFromTop (S (34)));
    }
}
