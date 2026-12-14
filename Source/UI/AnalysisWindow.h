#pragma once

#include "../App/WindowRegistry.h"
#include "../Audio/AudioEngine.h"
#include "../Audio/SignalPlayer.h"
#include "../Dsp/Types.h"
#include "Plot.h"
#include "PlotWindow.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <map>
#include <memory>
#include <vector>

namespace sv
{
/** Simple Component that forwards its resized() callback to a lambda
    (avoids subclassing the whole window for layout logic). */
class ResizableContent : public juce::Component
{
public:
    std::function<void()> onResized;
    void resized() override
    {
        if (onResized)
            onResized();
    }
};

/** The analysis window (port of ControlMenu): keeps the parameters of the
    nine analysis methods and opens one plot window per view, restoring the
    original application's multi-window architecture (a column of plot windows
    appears next to the parameter window).
*/
class AnalysisWindow final : public juce::DocumentWindow,
                             private juce::Timer
{
public:
    AnalysisWindow (const juce::String& name, sv::Signal signal, AudioEngine& engine);
    ~AnalysisWindow() override;

    void closeButtonPressed() override;
    void resized() override;

    /** Brings this window and all of its plot windows to the front (used by
        the "Open windows" menu so a controller brings its plots with it). */
    void bringAllToFront();

private:
    // ---- state ------------------------------------------------------------
    sv::Signal signal;
    AudioEngine& engine;
    SignalPlayer player;

    double midPointSeconds = 0.0;    // analysis window centre (STFT-style views)
    double spanStartSeconds = 0.0;   // selected span (playback)
    double spanEndSeconds = 0.0;
    bool hasSpan = false;

    std::vector<std::unique_ptr<PlotWindow>> plotWindows;
    std::vector<Plot*> plots;        // non-owning view of plotWindows' plots
    std::vector<Plot*> timePlots;    // plots whose x-axis is time (cursor/highlight)
    std::vector<juce::String> plotMethodTags; // analysis method that opened each plot
    int nextPlotX = 0, nextPlotY = 0;
    std::function<void()> refreshSpectrum; // re-computes the STFT spectrum at midPointSeconds

    std::shared_ptr<const Signal> originalSignal;   // the analysis window's own signal
    std::shared_ptr<const Signal> playbackSignal;   // what the player plays (span selections on filtered views swap it)

    // ---- controls ---------------------------------------------------------
    juce::Component paramPanel;

    juce::ComboBox methodSelector;
    juce::ComboBox windowType;
    juce::Slider windowSizeSlider;
    juce::Slider overlapSlider;
    juce::ComboBox nfftCombo;
    juce::Slider minFreqSlider;
    juce::Slider maxFreqSlider;
    juce::ComboBox drawStyle;
    juce::ToggleButton showPitchToggle;

    juce::ComboBox pitchMethod;
    juce::Slider minPitchSlider;
    juce::Slider maxPitchSlider;

    juce::ComboBox filterType;
    juce::Slider fundMultSlider;
    juce::Slider centerFreqSlider;
    juce::Slider percentageSlider;
    juce::Slider fcutSlider;
    juce::Slider fcut1Slider;
    juce::Slider fcut2Slider;
    juce::ToggleButton filterSpectrogramView;

    juce::Slider betaSlider;

    juce::ComboBox resolutionPreset;   // Low/Medium/High presets for window/overlap/NFFT
    bool applyingPreset = false;       // guards markParamsDirty while a preset sets values

    juce::TextButton plotButton { "Plot" };
    juce::TextButton playButton { "Play" };
    juce::TextButton stopButton { "Stop" };
    juce::TextButton saveCsvButton { "Save to CSV" };
    juce::TextButton helpButton { "Help" };
    juce::TextButton filterResponseButton { "Show Filter Response" };

    juce::Label statusLabel;

    // Parameter-change tracking: the Plot button changes colour while the
    // displayed plots are stale (any parameter changed since the last plot).
    bool paramsDirty = false;
    juce::Colour plotButtonDefaultColour;
    void markParamsDirty();

    // Label/control pairs collected by buildUi. updateUiState() fades (dims)
    // each pair whenever the control is disabled for the current method, so
    // inactive sections are visually obvious.
    std::vector<std::pair<juce::Component*, juce::Component*>> labelledControls;

    // Filtering view: per-line show/hide choices made through the legend
    // checkboxes under the plots, keyed by line name so they survive replots.
    std::map<juce::String, bool> lineVisibility;

    // ---- helpers ----------------------------------------------------------
    void buildUi();
    void updateUiState (juce::String method);

    StftParams currentStftParams() const;
    void requestAnalysis();

    // per-method analysis
    void showWaveform();
    void showFourierTransform();
    void showStft();
    void showSpectrogram (bool withStft);
    void showEnergy();
    void showPitch();
    void showSpectralCentroid();
    void showFiltering();

    Plot& newPlot (juce::String title, juce::String xLabel, juce::String yLabel,
                   bool timeAxis = false, bool sideBySide = false);
    void clearPlots();

    /** Removes the plot windows opened for one analysis method. Re-plotting a
        method replaces its own windows while other methods stay side by side. */
    void clearMethodPlots (juce::String method);
    void enableSpanSelection (Plot& plot, std::shared_ptr<const Signal> playSignal = {});
    bool spectrogramSizeIsSafe (const StftParams& params, int winLen, int hop);

    /** Applies a resolution preset to the window/overlap/NFFT controls and
        explains it to the user. */
    void applyResolutionPreset (juce::String preset);

    /** Fixes invalid STFT parameters in place (NFFT < window, min freq >= max
        freq, overlap >= window), updates the corresponding controls and shows
        an informative message. Returns the list of corrections applied. */
    juce::String autoCorrectParameters (StftParams& params, int winLen);

    juce::String formatTimestamp (double seconds) const;

    // playback
    void playRequested();
    void stopPlayback();
    void timerCallback() override;

    // cursor position tracking (audio-driven with wall-clock fallback)
    double playbackStartWallSeconds = 0.0;
    double playbackStartPosSeconds = 0.0;
    double lastAudioPos = -1.0;

    void saveToCsv();
    void writeCsv (const juce::File& file);
    void showHelp();
    void showFilterResponse();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnalysisWindow)
};
} // namespace sv
