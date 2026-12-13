#pragma once

#include "../Audio/AudioEngine.h"
#include "../Audio/SignalPlayer.h"
#include "../Dsp/Generators.h"
#include "../Dsp/Types.h"
#include "../UI/Plot.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>
#include <memory>

namespace sv
{
/** Light background for generator control panels (keeps black text readable). */
class PanelBackground : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xfff4f6f8));
    }
};

/** Clickable container for a frequency/amplitude pair in the free-addition
    window. Clicking it toggles the pair on/off; a disabled pair is drawn at
    reduced opacity (the whole subtree dims) and excluded from the sum. The
    border is tinted with the same colour the pair's component uses in the
    plot. */
class PairContainer : public juce::Component
{
public:
    std::function<void()> onToggle;
    bool enabled = true;
    juce::Colour accentColour { juce::Colour (0xffc9d4de) };

    void setAccentColour (juce::Colour c)
    {
        accentColour = c;
        repaint();
    }

    void setPairEnabled (bool e)
    {
        enabled = e;
        setAlpha (e ? 1.0f : 0.4f);
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isLeftButtonDown() && onToggle)
            onToggle();
    }

    void resized() override
    {
        // Keep the sliders spanning the (possibly resized) pair box.
        for (auto* child : getChildren())
            if (auto* s = dynamic_cast<juce::Slider*> (child))
                s->setBounds (184, s->getY(), juce::jmax (120, getWidth() - 200), 24);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (accentColour.withAlpha (0.10f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        g.setColour (accentColour.withAlpha (0.8f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f, 1.5f);
    }
};

/** Shared base for the signal generator windows (port of the generator modules).

    Each generator provides a waveform plot with interactive span selection
    (drag to hear the selected fragment, as in the original) and a
    "Load to Control Window" button that opens an AnalysisWindow.
*/
class GeneratorWindow : public juce::DocumentWindow,
                        private juce::Timer
{
public:
    GeneratorWindow (const juce::String& title, AudioEngine& engine);
    ~GeneratorWindow() override;

    void closeButtonPressed() override;
    void resized() override;

protected:
    AudioEngine& engine;
    SignalPlayer player;
    SignalPlayer previewPlayer; // separate from the span player: used for piano notes
    juce::Component content;
    PanelBackground panelBackground;
    juce::Viewport panelViewport; // scrolls the control panel when the window is short
    std::vector<juce::Slider*> panelSliders; // sliders laid out by relayoutPanel()
    Plot plot;
    juce::Component controlPanel;
    juce::TextButton loadButton { "Load to Control Window" };
    juce::TextButton helpButton { "Help" };
    juce::TextButton maximizeButton { "Hide controls" };
    bool controlsVisible = true;

    sv::Signal generated;
    bool hasSpan = false;
    double spanStartSeconds = 0.0, spanEndSeconds = 0.0;
    double lastDurationSeconds = 0.0; // detects duration changes (view reset)

    /** Subclasses implement: return the generated signal for current parameters. */
    virtual sv::Signal regenerate() = 0;
    /** Subclasses implement: title describing the current parameters. */
    virtual juce::String describe() const = 0;

    /** Regenerates the signal and refreshes the plot. */
    void updateSignal();

    /** Fills the plot with the generated signal. FreeAddWindow overrides this
        to draw each enabled harmonic component in its own colour plus the sum
        in blue. */
    virtual void populatePlot (Plot& p, const sv::Signal& sig, double durationSeconds);

    /** Re-lays out panel controls after the panel changed size (window
        resize). FreeAddWindow overrides this to also resize its pair boxes. */
    virtual void relayoutPanel();

    /** Adds a slider to the control panel; changes trigger regeneration. */
    juce::Slider& addSlider (const juce::String& label, double lo, double hi, double init,
                             double step = 1.0, int* yCursor = nullptr);

    /** Adds a slider to an arbitrary parent component (used for pair groups). */
    juce::Slider& addSliderTo (juce::Component& parent, const juce::String& label, double lo, double hi,
                               double init, double step, int localY);

    void loadToControlWindow();

    /** Optional extra content (e.g. the piano button). */
    void setExtraHelpText (const juce::String& help);

private:
    juce::String helpText;
    void showHelp();
    void playSpan (double x0, double x1);
    void stopPlayback();
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GeneratorWindow)
};

//==============================================================================
class PureToneWindow final : public GeneratorWindow
{
public:
    PureToneWindow (AudioEngine& engine);

private:
    juce::Slider* duration = nullptr;
    juce::Slider* amplitude = nullptr;
    juce::Slider* frequency = nullptr;
    juce::Slider* phase = nullptr;
    juce::Slider* offset = nullptr;

    sv::Signal regenerate() override;
    juce::String describe() const override;
};

//==============================================================================
class FreeAddWindow final : public GeneratorWindow
{
public:
    FreeAddWindow (AudioEngine& engine);

private:
    juce::Slider* duration = nullptr;
    std::array<juce::Slider*, 6> amplitudes {};
    std::array<juce::Slider*, 6> frequencies {};
    std::array<bool, 6> pairEnabled { true, true, true, true, true, true };
    std::array<PairContainer*, 6> pairContainers {};
    juce::TextButton pianoButton { "Piano" };

    void populatePlot (Plot& p, const sv::Signal& sig, double durationSeconds) override;
    void relayoutPanel() override;

    void showPiano();
    sv::Signal regenerate() override;
    juce::String describe() const override;
};

//==============================================================================
class NoiseWindow final : public GeneratorWindow
{
public:
    NoiseWindow (AudioEngine& engine);

private:
    juce::ComboBox typeCombo;
    juce::Slider* amplitude = nullptr;
    juce::Slider* duration = nullptr;
    juce::Slider* sampleRate = nullptr;

    sv::Signal regenerate() override;
    juce::String describe() const override;
};

//==============================================================================
class SquareWindow final : public GeneratorWindow
{
public:
    SquareWindow (AudioEngine& engine);

private:
    juce::Slider* duration = nullptr;
    juce::Slider* amplitude = nullptr;
    juce::Slider* frequency = nullptr;
    juce::Slider* phase = nullptr;
    juce::Slider* duty = nullptr;
    juce::Slider* offset = nullptr;

    sv::Signal regenerate() override;
    juce::String describe() const override;
};

//==============================================================================
class SawtoothWindow final : public GeneratorWindow
{
public:
    SawtoothWindow (AudioEngine& engine);

private:
    juce::Slider* duration = nullptr;
    juce::Slider* amplitude = nullptr;
    juce::Slider* frequency = nullptr;
    juce::Slider* phase = nullptr;
    juce::Slider* maxPosition = nullptr;
    juce::Slider* offset = nullptr;

    sv::Signal regenerate() override;
    juce::String describe() const override;
};
} // namespace sv
