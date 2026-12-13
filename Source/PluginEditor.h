#pragma once
#include "PluginProcessor.h"

namespace atui
{
// StageDeck-style dark blue palette
const juce::Colour bgTop    { 0xff0f1a2c };
const juce::Colour bgBottom { 0xff09111d };
const juce::Colour panel    { 0xff122036 };
const juce::Colour panelEdge{ 0xff22385a };
const juce::Colour grid     { 0xff1b2d48 };
const juce::Colour text     { 0xffcfdced };
const juce::Colour textDim  { 0xff6f86a6 };
const juce::Colour accent   { 0xff3fa7ff };
const juce::Colour cNote    { 0xffff8a3d };   // note resonance (boxy)
const juce::Colour cRoom    { 0xffb48cff };   // room resonance
const juce::Colour cHarsh   { 0xffffc94d };   // harsh
const juce::Colour cSib     { 0xff38e0c0 };   // sibilance
const juce::Colour cLow     { 0xff7fb2e5 };   // low cut

juce::Colour bandColour (int kind);
juce::String bandName (const at::BandSpec&);
juce::String bandDetail (const at::BandSpec&);
void showRemoveMenu (AutoTameProcessor&, int slot, const at::BandSpec&, juce::Component* target);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    float scale = 1.0f;
};
}

//==============================================================================
class SpectrumDisplay : public juce::Component
{
public:
    explicit SpectrumDisplay (AutoTameProcessor& p);
    void update (const UiSnapshot& s, float amount);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    float scale = 1.0f;

private:
    juce::Rectangle<float> plotArea() const;
    float xForHz (double hz) const;
    float yForDb (double db) const;
    double responseDb (double hz, bool atMax) const;

    AutoTameProcessor& proc;
    UiSnapshot snap;
    float amount = 1.0f;
    juce::dsp::FFT fft { 11 };
    std::vector<float> fftData, window, smoothDb;
};

//==============================================================================
class BandList : public juce::Component
{
public:
    explicit BandList (AutoTameProcessor& p) : proc (p) {}
    void update (const UiSnapshot& s, float amount, bool lowCutOn);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverRow = -1; hoverPart = 0; repaint(); }
    float scale = 1.0f;

private:
    struct Row { int slot = -1; bool lowCut = false; };
    float rowHeight() const;
    juce::Rectangle<float> rowBounds (int r) const;
    juce::Rectangle<float> switchArea (juce::Rectangle<float> row) const;
    juce::Rectangle<float> listenArea (juce::Rectangle<float> row) const;
    int partAt (juce::Point<float> p, int& row) const;

    AutoTameProcessor& proc;
    UiSnapshot snap;
    std::vector<Row> rows;
    float amount = 1.0f;
    bool lowCutOn = true;
    int hoverRow = -1, hoverPart = 0;
};

//==============================================================================
class AutoTameEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AutoTameEditor (AutoTameProcessor&);
    ~AutoTameEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void saveProfile();
    void loadProfile();

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };

    AutoTameProcessor& proc;
    atui::LookAndFeel lnf;
    SpectrumDisplay spectrum;
    BandList bandList;
    Knob amount, output;
    juce::TextButton learnBtn { "LEARN" }, addBtn { "ADD SECTION" }, wholeBtn { "WHOLE SONG" };
    juce::TextButton keepBtn { "KEEP LEARNING" }, clearBtn { "CLEAR" };
    juce::TextButton saveBtn { "SAVE PROFILE" }, loadBtn { "LOAD PROFILE" }, deltaBtn { "DELTA" };
    juce::TextButton lowCutBtn { "LOW CUT" }, autoGainBtn { "AUTO GAIN" };
    std::array<juce::TextButton, 3> speedBtns;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keepAtt, deltaAtt, lowCutAtt, autoGainAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Rectangle<int> learnStrip, controlPanel, speedArea;
    juce::String status;
    float scale = 1.0f;
    float pulse = 0.0f;
    bool sizeRestored = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AutoTameEditor)
};
