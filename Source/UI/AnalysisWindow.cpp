#include "AnalysisWindow.h"

#include "../App/WindowRegistry.h"
#include "../Dsp/FftEngine.h"
#include "../Dsp/Features.h"
#include "../Dsp/Filter.h"
#include "../Dsp/PitchDetector.h"
#include "../Dsp/Spectrogram.h"
#include "../Dsp/Stft.h"
#include "../Dsp/WindowFunctions.h"
#include "ClosableDialogWindow.h"

#include <algorithm>
#include <cmath>

namespace sv
{
namespace
{
const juce::StringArray analysisMethods {
    "Waveform",
    "Fourier Transform",
    "Short Time Fourier Transform",
    "Spectrogram",
    "STFT + Spectrogram",
    "Short-Time Energy",
    "Pitch",
    "Spectral Centroid",
    "Filtering"
};

juce::String formatFreq (double hz)
{
    if (hz >= 1000.0)
        return juce::String (hz / 1000.0, 2) + " kHz";
    return juce::String (hz, 0) + " Hz";
}

juce::String formatDb (double db)
{
    return juce::String (db, 1) + " dB";
}
} // namespace

//==============================================================================
AnalysisWindow::AnalysisWindow (const juce::String& name, sv::Signal sig, AudioEngine& audioEngine)
    : juce::DocumentWindow (name, juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false),
      signal (std::move (sig)),
      engine (audioEngine)
{
    setResizable (true, true);
    setUsingNativeTitleBar (true);

    midPointSeconds = signal.durationSeconds() / 2.0;

    buildUi();
    setContentNonOwned (&paramPanel, true);

    // Size the window so the whole parameter panel is visible without
    // scrolling (panel height + native title bar allowance).
    setSize (430, paramPanel.getHeight() + 44);

    originalSignal = std::make_shared<const Signal> (signal);
    playbackSignal = originalSignal;
    player.setSignal (originalSignal);

    // Cascade new controller windows so opening a second analysis window
    // doesn't stack it exactly on top of the previous one (which made it look
    // like the old window had been "replaced").
    static juce::Component::SafePointer<AnalysisWindow> lastOpened;
    if (lastOpened != nullptr && lastOpened->isOnDesktop())
        setTopLeftPosition (lastOpened->getPosition() + juce::Point<int> (28, 28));
    lastOpened = this;

    // Show the window (top-level) and register it with the main window so it
    // appears in the "Open windows" menu.
    if (! isOnDesktop())
        addToDesktop (juce::ComponentPeer::windowHasDropShadow);
    setVisible (true);

    if (WindowRegistry::registrar)
        WindowRegistry::registrar (this);

    // Initial analysis (after the window is on the desktop so the plot windows
    // can be positioned relative to it).
    updateUiState ("Spectrogram");
    requestAnalysis();
}

AnalysisWindow::~AnalysisWindow()
{
    stopTimer();
    engine.stop (&player);
    player.stop();
}

void AnalysisWindow::closeButtonPressed()
{
    delete this;
}

void AnalysisWindow::bringAllToFront()
{
    toFront (true);
    for (auto& pw : plotWindows)
        if (pw->isOnDesktop())
            pw->toFront (false); // only the controller takes focus
}

void AnalysisWindow::resized()
{
    paramPanel.setBounds (getLocalBounds());
}

//==============================================================================
void AnalysisWindow::buildUi()
{
    int y = 8;

    auto addLabel = [&] (const juce::String& text) {
        auto* l = new juce::Label ({}, text);
        l->setBounds (8, y, 320, 18);
        l->setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        paramPanel.addAndMakeVisible (l);
        y += 20;
        return l;
    };

    // Category headings: larger and bold.
    auto addGroupLabel = [&] (const juce::String& text) {
        auto* l = new juce::Label ({}, text);
        l->setBounds (8, y, 320, 24);
        l->setFont (juce::Font (juce::FontOptions (17.0f, juce::Font::bold)));
        paramPanel.addAndMakeVisible (l);
        y += 28;
        return l;
    };

    // Method selector (defaults to "Spectrogram", matching the original app).
    addLabel ("Analysis method");
    methodSelector.addItemList (analysisMethods, 1);
    methodSelector.setSelectedItemIndex (3, juce::dontSendNotification); // Spectrogram
    methodSelector.setBounds (8, y, 324, 26);

    // Re-evaluates which controls belong to the current method / filter type /
    // window type / toggles. Attached to every control whose value changes the
    // enabled set (the method selector adds requestAnalysis on top).
    const auto refreshUi = [this] { updateUiState (methodSelector.getText()); };

    methodSelector.onChange = [this, refreshUi] {
        refreshUi();
        requestAnalysis();
    };
    paramPanel.addAndMakeVisible (methodSelector);
    y += 30;

    // Spectrogram group
    addGroupLabel ("Spectrogram parameters");

    auto addCombo = [&] (juce::ComboBox& combo, const juce::StringArray& items, int defaultIdx = 0) {
        combo.addItemList (items, 1);
        combo.setSelectedItemIndex (defaultIdx);
        combo.setBounds (200, y, 132, 24);
        paramPanel.addAndMakeVisible (combo);
        y += 24;
    };

    // Remember each label/control pair so updateUiState() can fade the pair
    // whenever the control is disabled for the current method.
    auto registerPair = [&] (juce::Component* label, juce::Component* control) {
        labelledControls.emplace_back (label, control);
    };

    // Spectrogram group
    registerPair (addGroupLabel ("Spectrogram parameters"), &windowSizeSlider);

    {
        auto* l = new juce::Label ({}, "Window");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        addCombo (windowType, { "Bartlett", "Blackman", "Hamming", "Hanning", "Kaiser" }, 2);
        windowType.onChange = refreshUi; // Kaiser enables the beta slider
        registerPair (l, &windowType);
    }

    {
        auto* l = new juce::Label ({}, "Window size (s)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        windowSizeSlider.setRange (0.001, 0.2, 0.001);
        windowSizeSlider.setValue (0.03);
        windowSizeSlider.setBounds (200, y, 132, 24);
        windowSizeSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        windowSizeSlider.setTextValueSuffix (" s");
        paramPanel.addAndMakeVisible (windowSizeSlider);
        registerPair (l, &windowSizeSlider);
        y += 26;
    }

    {
        auto* l = new juce::Label ({}, "Overlap (s)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        overlapSlider.setRange (0.0, 0.1, 0.001);
        overlapSlider.setValue (0.01);
        overlapSlider.setBounds (200, y, 132, 24);
        overlapSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        overlapSlider.setTextValueSuffix (" s");
        paramPanel.addAndMakeVisible (overlapSlider);
        registerPair (l, &overlapSlider);
        y += 26;
    }

    {
        auto* l = new juce::Label ({}, "NFFT");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        juce::StringArray nffts;
        for (int i = 9; i < 20; ++i)
            nffts.add (juce::String (1 << i));
        addCombo (nfftCombo, nffts, nffts.indexOf (juce::String (2048)));
        registerPair (l, &nfftCombo);
    }

    {
        auto* l = new juce::Label ({}, "Resolution");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        addCombo (resolutionPreset, { "Manual", "Low", "Medium", "High" }, 0);
        registerPair (l, &resolutionPreset);
    }

    {
        auto* l = new juce::Label ({}, "Min freq (Hz)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        minFreqSlider.setRange (0.0, 12000.0, 10.0);
        minFreqSlider.setValue (0.0);
        minFreqSlider.setBounds (200, y, 132, 24);
        minFreqSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        paramPanel.addAndMakeVisible (minFreqSlider);
        registerPair (l, &minFreqSlider);
        y += 26;
    }

    {
        auto* l = new juce::Label ({}, "Max freq (Hz)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        maxFreqSlider.setRange (100.0, 22050.0, 10.0);
        maxFreqSlider.setValue (juce::jmin (22050.0, signal.sampleRate / 2.0));
        maxFreqSlider.setBounds (200, y, 132, 24);
        maxFreqSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        paramPanel.addAndMakeVisible (maxFreqSlider);
        registerPair (l, &maxFreqSlider);
        y += 26;
    }

    {
        auto* l = new juce::Label ({}, "Drawing style");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        addCombo (drawStyle, { "Linear", "Mel" }, 0);
        registerPair (l, &drawStyle);
    }

    showPitchToggle.setButtonText ("Show pitch");
    showPitchToggle.setBounds (8, y, 200, 22);
    paramPanel.addAndMakeVisible (showPitchToggle);
    showPitchToggle.onStateChange = refreshUi; // enables the pitch controls
    registerPair (&showPitchToggle, &showPitchToggle);
    y += 24;

    // Pitch group
    registerPair (addGroupLabel ("Pitch"), &pitchMethod);
    {
        auto* l = new juce::Label ({}, "Method");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        addCombo (pitchMethod, { "Autocorrelation", "Cross-correlation", "Subharmonics", "Cepstrum" }, 0);
        registerPair (l, &pitchMethod);
    }

    {
        auto* l = new juce::Label ({}, "Min pitch (Hz)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        minPitchSlider.setRange (20.0, 500.0, 1.0);
        minPitchSlider.setValue (75.0);
        minPitchSlider.setBounds (200, y, 132, 24);
        minPitchSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        paramPanel.addAndMakeVisible (minPitchSlider);
        registerPair (l, &minPitchSlider);
        y += 26;
    }

    {
        auto* l = new juce::Label ({}, "Max pitch (Hz)");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        maxPitchSlider.setRange (100.0, 2000.0, 1.0);
        maxPitchSlider.setValue (600.0);
        maxPitchSlider.setBounds (200, y, 132, 24);
        maxPitchSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        paramPanel.addAndMakeVisible (maxPitchSlider);
        registerPair (l, &maxPitchSlider);
        y += 26;
    }

    // Filtering group
    registerPair (addGroupLabel ("Filtering"), &filterType);
    {
        auto* l = new juce::Label ({}, "Type");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        addCombo (filterType, { "Harmonic", "Lowpass", "Highpass", "Bandpass", "Bandstop" }, 0);
        filterType.onChange = refreshUi; // enables the sliders belonging to the type
        registerPair (l, &filterType);
    }

    // Filter sliders in two columns to keep the panel compact.
    auto addFilterSliderPair = [&] (juce::Slider& s1, const juce::String& l1, double lo1, double hi1, double v1, double step1,
                                    juce::Slider& s2, const juce::String& l2, double lo2, double hi2, double v2, double step2) {
        auto* lab1 = new juce::Label ({}, l1);
        lab1->setBounds (8, y, 84, 24);
        paramPanel.addAndMakeVisible (lab1);
        s1.setRange (lo1, hi1, step1);
        s1.setValue (v1);
        s1.setBounds (94, y, 94, 24);
        s1.setTextBoxStyle (juce::Slider::TextBoxRight, false, 36, 20);
        paramPanel.addAndMakeVisible (s1);
        registerPair (lab1, &s1);

        auto* lab2 = new juce::Label ({}, l2);
        lab2->setBounds (200, y, 82, 24);
        paramPanel.addAndMakeVisible (lab2);
        s2.setRange (lo2, hi2, step2);
        s2.setValue (v2);
        s2.setBounds (284, y, 130, 24);
        s2.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
        paramPanel.addAndMakeVisible (s2);
        registerPair (lab2, &s2);
        y += 26;
    };

    addFilterSliderPair (fundMultSlider, "Fund. mult.", 0.1, 16.0, 1.0, 0.1,
                         centerFreqSlider, "Center freq.", 20.0, 4000.0, 400.0, 1.0);
    addFilterSliderPair (percentageSlider, "Percentage", 0.5, 50.0, 10.0, 0.5,
                         fcutSlider, "Fcut", 20.0, 20000.0, 1000.0, 1.0);
    addFilterSliderPair (fcut1Slider, "Fcut1", 20.0, 20000.0, 200.0, 1.0,
                         fcut2Slider, "Fcut2", 20.0, 20000.0, 600.0, 1.0);

    filterSpectrogramView.setButtonText ("View spectrograms");
    filterSpectrogramView.setBounds (8, y, 200, 22);
    paramPanel.addAndMakeVisible (filterSpectrogramView);
    filterSpectrogramView.onStateChange = refreshUi; // enables the STFT parameters for this view
    registerPair (&filterSpectrogramView, &filterSpectrogramView);
    y += 24;

    // Kaiser beta (STE / FT when Kaiser is selected)
    {
        auto* l = new juce::Label ({}, "Kaiser beta");
        l->setBounds (8, y, 180, 24);
        paramPanel.addAndMakeVisible (l);
        betaSlider.setRange (0.0, 50.0, 0.5);
        betaSlider.setValue (14.0);
        betaSlider.setBounds (200, y, 132, 24);
        betaSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 46, 20);
        paramPanel.addAndMakeVisible (betaSlider);
        registerPair (l, &betaSlider);
        y += 26;
    }

    // Buttons
    plotButton.setBounds (8, y + 4, 156, 30);
    paramPanel.addAndMakeVisible (plotButton);
    plotButton.onClick = [this] { requestAnalysis(); };

    filterResponseButton.setBounds (172, y + 4, 160, 30);
    paramPanel.addAndMakeVisible (filterResponseButton);
    filterResponseButton.onClick = [this] { showFilterResponse(); };
    registerPair (&filterResponseButton, &filterResponseButton);

    saveCsvButton.setBounds (8, y + 40, 156, 30);
    paramPanel.addAndMakeVisible (saveCsvButton);
    saveCsvButton.onClick = [this] { saveToCsv(); };

    helpButton.setBounds (172, y + 40, 160, 30);
    paramPanel.addAndMakeVisible (helpButton);
    helpButton.onClick = [this] { showHelp(); };

    playButton.setBounds (8, y + 76, 156, 30);
    paramPanel.addAndMakeVisible (playButton);
    playButton.onClick = [this] { playRequested(); };

    stopButton.setBounds (172, y + 76, 160, 30);
    paramPanel.addAndMakeVisible (stopButton);
    stopButton.onClick = [this] { stopPlayback(); };

    statusLabel.setBounds (8, y + 112, 324, 36);
    statusLabel.setFont (juce::Font (juce::FontOptions{}.withHeight (11.0f)));
    statusLabel.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
    statusLabel.setMinimumHorizontalScale (1.0f);
    paramPanel.addAndMakeVisible (statusLabel);

    // ---- parameter-change tracking -----------------------------------------
    // Recolour the Plot button whenever any parameter changes, until the next
    // (re)plot, so it is obvious that the visible plots are stale. Attached at
    // the end of construction so the initial value setup doesn't mark the
    // window dirty.
    plotButtonDefaultColour = plotButton.findColour (juce::TextButton::buttonColourId);

    const auto markDirty = [this] { markParamsDirty(); };
    for (auto* s : { &windowSizeSlider, &overlapSlider, &minFreqSlider, &maxFreqSlider,
                     &minPitchSlider, &maxPitchSlider, &fundMultSlider, &centerFreqSlider,
                     &percentageSlider, &fcutSlider, &fcut1Slider, &fcut2Slider, &betaSlider })
        s->onValueChange = markDirty;

    nfftCombo.onChange = markDirty;
    drawStyle.onChange = markDirty;
    pitchMethod.onChange = markDirty;

    // Preset selection sets the three parameters and explains the choice.
    resolutionPreset.onChange = [this] {
        const juce::String preset = resolutionPreset.getText();
        if (preset == "Low" || preset == "Medium" || preset == "High")
            applyResolutionPreset (preset);
    };

    // These controls also flip enabled states, so compose with the existing
    // handlers.
    const auto dirtyAnd = [this] (std::function<void()> extra) {
        return [this, extra] { markParamsDirty(); if (extra) extra(); };
    };
    windowType.onChange = dirtyAnd (refreshUi);
    filterType.onChange = dirtyAnd (refreshUi);
    showPitchToggle.onStateChange = dirtyAnd (refreshUi);
    filterSpectrogramView.onStateChange = dirtyAnd (refreshUi);

    // The method selector replots immediately; still mark dirty first so a
    // failed validation (no plot produced) leaves the button highlighted.
    methodSelector.onChange = [this, refreshUi] {
        markParamsDirty();
        refreshUi();
        requestAnalysis();
    };

    // Auto-replot when a slider drag ends, but only for the methods whose
    // recomputation is light (Pitch, and Filtering without the spectrogram
    // view). Waveform has no parameters, and the FT/STFT/spectrogram-class
    // analyses are too heavy to recompute live.
    const auto autoReplotIfCheap = [this] {
        const juce::String method = methodSelector.getText();
        if (method == "Pitch"
            || (method == "Filtering" && ! filterSpectrogramView.getToggleState()))
            requestAnalysis();
    };
    for (auto* s : { &minPitchSlider, &maxPitchSlider, &fundMultSlider, &centerFreqSlider,
                     &percentageSlider, &fcutSlider, &fcut1Slider, &fcut2Slider })
        s->onDragEnd = autoReplotIfCheap;

    // The panel's natural height drives the window size (see the constructor).
    paramPanel.setSize (430, y + 156);
}

//==============================================================================
void AnalysisWindow::updateUiState (juce::String method)
{
    const bool isFt = method == "Fourier Transform";
    const bool isStft = method == "Short Time Fourier Transform";
    const bool isSpect = method == "Spectrogram";
    const bool isStftSpect = method == "STFT + Spectrogram";
    const bool isSte = method == "Short-Time Energy";
    const bool isPitch = method == "Pitch";
    const bool isCentroid = method == "Spectral Centroid";
    const bool isFilter = method == "Filtering";
    const bool isWave = method == "Waveform";

    const bool windowed = isStft || isSpect || isStftSpect || isSte || isCentroid
                          || (isFilter && filterSpectrogramView.getToggleState());

    // The Fourier Transform also honours the window selection (windowing
    // makes equal-amplitude tones show equal peak heights).
    windowType.setEnabled (windowed || isFt);
    windowSizeSlider.setEnabled (! isFt && ! isPitch && ! isWave
                                 && (! isFilter || filterSpectrogramView.getToggleState()));
    resolutionPreset.setEnabled (windowSizeSlider.isEnabled());
    overlapSlider.setEnabled (isSpect || isStftSpect || isCentroid || isSte
                              || (isFilter && filterSpectrogramView.getToggleState()));
    nfftCombo.setEnabled (windowed);
    minFreqSlider.setEnabled (isFt || isStft || isSpect || isStftSpect || isCentroid
                              || (isFilter && filterSpectrogramView.getToggleState()));
    maxFreqSlider.setEnabled (minFreqSlider.isEnabled());
    drawStyle.setEnabled (isSpect || isStftSpect || isCentroid
                          || (isFilter && filterSpectrogramView.getToggleState()));
    showPitchToggle.setEnabled (isSpect || isStftSpect || isSte
                          || (isFilter && filterSpectrogramView.getToggleState()));

    // The pitch controls follow the "Show pitch" toggle wherever it applies
    // (Spectrogram, STFT + Spectrogram, Short-Time Energy, Filtering view).
    const bool pitchOn = isPitch || (showPitchToggle.isEnabled() && showPitchToggle.getToggleState());
    pitchMethod.setEnabled (pitchOn);
    minPitchSlider.setEnabled (pitchOn);
    maxPitchSlider.setEnabled (pitchOn);

    const bool kaiser = windowType.getText() == "Kaiser" && (isSte || isFt);
    betaSlider.setEnabled (kaiser);

    filterType.setEnabled (isFilter);
    fundMultSlider.setEnabled (isFilter && filterType.getText() == "Harmonic");
    centerFreqSlider.setEnabled (isFilter && filterType.getText() == "Harmonic");
    percentageSlider.setEnabled (isFilter);
    fcutSlider.setEnabled (isFilter && (filterType.getText() == "Lowpass" || filterType.getText() == "Highpass"));
    fcut1Slider.setEnabled (isFilter && (filterType.getText() == "Bandpass" || filterType.getText() == "Bandstop"));
    fcut2Slider.setEnabled (fcut1Slider.isEnabled());
    filterSpectrogramView.setEnabled (isFilter);
    filterResponseButton.setEnabled (isFilter);

    // Fade every label together with its control whenever the control is
    // disabled for the current method (dimmed = inactive).
    for (const auto& [label, control] : labelledControls)
    {
        const bool active = control->isEnabled();
        label->setAlpha (active ? 1.0f : 0.35f);
        if (control != label)
            control->setAlpha (active ? 1.0f : 0.35f);
    }
}

//==============================================================================
void AnalysisWindow::markParamsDirty()
{
    // A manual tweak invalidates the active resolution preset.
    if (! applyingPreset && resolutionPreset.getText() != "Manual")
        resolutionPreset.setSelectedItemIndex (0, juce::dontSendNotification);

    if (paramsDirty)
        return;
    paramsDirty = true;
    plotButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffe67e22)); // orange
}

sv::StftParams AnalysisWindow::currentStftParams() const
{
    StftParams p;
    p.windowSizeSeconds = windowSizeSlider.getValue();
    p.overlapSeconds = overlapSlider.getValue();
    p.nfft = nfftCombo.getText().getIntValue();
    p.minFrequencyHz = minFreqSlider.getValue();
    p.maxFrequencyHz = maxFreqSlider.getValue();

    const juce::String w = windowType.getText();
    if (w == "Bartlett") p.windowType = WindowType::bartlett;
    else if (w == "Blackman") p.windowType = WindowType::blackman;
    else if (w == "Hamming") p.windowType = WindowType::hamming;
    else if (w == "Hanning") p.windowType = WindowType::hanning;
    else p.windowType = WindowType::kaiser;

    p.kaiserBeta = static_cast<float> (betaSlider.getValue());
    return p;
}

void AnalysisWindow::requestAnalysis()
{
    // Any plot produced from now on reflects the current parameters.
    paramsDirty = false;
    plotButton.setColour (juce::TextButton::buttonColourId, plotButtonDefaultColour);

    // Guard against pathological memory use on very long signals (e.g. a
    // 10-minute recording): most analyses allocate O(n) or more per plot.
    if (signal.samples.size() > 20'000'000)
    {
        statusLabel.setText ("Signal too long - load a shorter segment to analyse it",
                             juce::dontSendNotification);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Signal too long",
                                                "This signal is very long; analysing it would need several GB of memory.\n\n"
                                                "Select a shorter fragment in the Load or Record window before opening it here.");
        return;
    }

    const juce::String method = methodSelector.getText();

    // Every (re)plot starts the movable analysis window at the middle of the
    // signal; clicks on the plots move it from there.
    midPointSeconds = signal.durationSeconds() / 2.0;

    // Re-plotting a method replaces that method's plot windows; other methods
    // stay open side by side.
    clearMethodPlots (method);

    if (method == "Waveform") showWaveform();
    else if (method == "Fourier Transform") showFourierTransform();
    else if (method == "Short Time Fourier Transform") showStft();
    else if (method == "Spectrogram") showSpectrogram (false);
    else if (method == "STFT + Spectrogram") showSpectrogram (true);
    else if (method == "Short-Time Energy") showEnergy();
    else if (method == "Pitch") showPitch();
    else if (method == "Spectral Centroid") showSpectralCentroid();
    else if (method == "Filtering") showFiltering();
}

//==============================================================================
Plot& AnalysisWindow::newPlot (juce::String title, juce::String xLabel, juce::String yLabel,
                               bool timeAxis, bool sideBySide)
{
    auto window = std::make_unique<PlotWindow> (std::move (title), std::move (xLabel), std::move (yLabel));

    // Position the plot windows in a column to the right of the parameter
    // window (restores the original "windows on the side" layout).
    const auto controlBounds = getScreenBounds();
    if (plotWindows.empty())
    {
        nextPlotX = controlBounds.getRight() + 14;
        nextPlotY = controlBounds.getY();
    }

    // sideBySide: place next to the previously opened plot instead of below it
    // (the Filtering view opens its two windows side by side so neither hides
    // the other).
    juce::Point<int> position (nextPlotX, nextPlotY);
    if (sideBySide && ! plotWindows.empty() && plotWindows.back()->isOnDesktop())
    {
        const auto prev = plotWindows.back()->getScreenBounds();
        position = { prev.getRight() + 14, prev.getY() };
    }

    window->setTopLeftPosition (position);
    if (! sideBySide)
        nextPlotY += window->getHeight() + 10;

    if (! window->isOnDesktop())
        window->addToDesktop (juce::ComponentPeer::windowHasDropShadow);
    window->setVisible (true);
    window->toFront (false);

    auto& plot = window->plot;
    plot.setTitle (window->getName()); // in-plot title (the OS title bar can truncate)
    plotWindows.push_back (std::move (window));
    plots.push_back (&plot);
    plotMethodTags.push_back (methodSelector.getText());
    if (timeAxis)
        timePlots.push_back (&plot);
    return plot;
}

void AnalysisWindow::clearPlots()
{
    plots.clear();
    timePlots.clear();
    plotWindows.clear();
    plotMethodTags.clear();
    refreshSpectrum = nullptr;
}

void AnalysisWindow::clearMethodPlots (juce::String method)
{
    for (size_t i = plotMethodTags.size(); i-- > 0; )
    {
        if (plotMethodTags[i] != method)
            continue;

        Plot* p = plots[i];
        timePlots.erase (std::remove (timePlots.begin(), timePlots.end(), p), timePlots.end());

        plots.erase (plots.begin() + static_cast<ptrdiff_t> (i));
        plotWindows.erase (plotWindows.begin() + static_cast<ptrdiff_t> (i)); // deletes the window
        plotMethodTags.erase (plotMethodTags.begin() + static_cast<ptrdiff_t> (i));
    }
}

void AnalysisWindow::enableSpanSelection (Plot& p, std::shared_ptr<const Signal> playSignal)
{
    p.setSpanSelectionEnabled (true);
    p.onSpanSelected = [this, playSignal] (double x0, double x1) {
        spanStartSeconds = x0;
        spanEndSeconds = x1;
        hasSpan = true;
        // Spans on a filtered view play the filtered signal; spans anywhere
        // else fall back to the original signal.
        playbackSignal = playSignal ? playSignal : originalSignal;
        for (auto* plot : timePlots)
            plot->setHighlightRegion (x0, x1);
        playRequested();
    };
}

juce::String AnalysisWindow::autoCorrectParameters (StftParams& params, int winLen)
{
    juce::String corrections;

    // The FFT must be at least as long as the window, otherwise the frame it
    // analyses is longer than the transform itself. Bump NFFT to the next
    // power of two and continue.
    if (params.nfft < winLen)
    {
        int fixed = 512;
        while (fixed < winLen)
            fixed <<= 1;
        corrections << "NFFT " << juce::String (params.nfft) << " -> " << juce::String (fixed)
                    << ": the FFT must be at least as long as the window ("
                    << juce::String (winLen) << " samples).\n";
        params.nfft = fixed;

        const int idx = static_cast<int> (std::log2 (static_cast<double> (fixed))) - 9;
        if (idx >= 0 && idx < nfftCombo.getNumItems())
            nfftCombo.setSelectedItemIndex (idx, juce::dontSendNotification);
    }

    // The minimum frequency must stay below the maximum.
    if (params.minFrequencyHz >= params.maxFrequencyHz)
    {
        const double fixed = std::max (0.0, params.maxFrequencyHz - 100.0);
        corrections << "Min frequency " << juce::String (params.minFrequencyHz, 0) << " -> "
                    << juce::String (fixed, 0) << " Hz: the minimum frequency must be lower than the maximum ("
                    << juce::String (params.maxFrequencyHz, 0) << " Hz).\n";
        params.minFrequencyHz = fixed;
        minFreqSlider.setValue (fixed, juce::dontSendNotification);
    }

    // The overlap must be shorter than the window, otherwise the analysis
    // frames would not advance (a hop of ~1 sample would make the analysis
    // enormous for no benefit).
    if (params.windowSizeSeconds > 0.0 && params.overlapSeconds >= params.windowSizeSeconds)
    {
        const double fixed = params.windowSizeSeconds * 0.5;
        corrections << "Overlap " << juce::String (params.overlapSeconds * 1000.0, 1) << " -> "
                    << juce::String (fixed * 1000.0, 1) << " ms: the overlap must be shorter than the window ("
                    << juce::String (params.windowSizeSeconds * 1000.0, 1) << " ms).\n";
        params.overlapSeconds = fixed;
        overlapSlider.setValue (fixed, juce::dontSendNotification);
    }

    if (corrections.isNotEmpty())
    {
        // The corrected values no longer match any preset.
        resolutionPreset.setSelectedItemIndex (0, juce::dontSendNotification);

        statusLabel.setText ("Parameters adjusted automatically", juce::dontSendNotification);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "Parameters adjusted automatically",
                                                corrections.trimEnd()
                                                    + "\n\nThe plot was computed with the corrected values.");
    }

    return corrections;
}

void AnalysisWindow::applyResolutionPreset (juce::String preset)
{
    double winSeconds = 0.05, overlapSeconds = 0.025;
    juce::String explanation;

    if (preset == "Low")
    {
        winSeconds = 0.1;
        overlapSeconds = 0.05;
        explanation = "Low resolution analyses with a long window (100 ms).\n"
                      "Fast to compute and good for long signals, but rapid changes in time are blurred.";
    }
    else if (preset == "High")
    {
        winSeconds = 0.03;
        overlapSeconds = 0.02;
        explanation = "High resolution analyses with a short window (30 ms) and a large FFT.\n"
                      "The finest frequency detail, but spectrograms need more memory on long signals.";
    }
    else
    {
        explanation = "Medium resolution balances time and frequency detail (50 ms window,\n"
                      "50% overlap) - the default choice for most signals.";
    }

    // The NFFT must always cover the window, so derive it from the actual
    // sample rate instead of a fixed table (a fixed 2048 was too small for the
    // 100 ms "Low" window at common sample rates and triggered an
    // auto-correction).
    const int winSamples = std::max (1, static_cast<int> (std::ceil (winSeconds * signal.sampleRate)));
    int nfft = 512;
    while (nfft < winSamples)
        nfft <<= 1;

    applyingPreset = true;
    windowSizeSlider.setValue (winSeconds, juce::dontSendNotification);
    overlapSlider.setValue (overlapSeconds, juce::dontSendNotification);
    const int idx = static_cast<int> (std::log2 (static_cast<double> (nfft))) - 9;
    if (idx >= 0 && idx < nfftCombo.getNumItems())
        nfftCombo.setSelectedItemIndex (idx, juce::dontSendNotification);

    // The parameters changed: the visible plots are stale until the next Plot.
    // (applyingPreset keeps the combo on the selected preset here)
    markParamsDirty();
    applyingPreset = false;

    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Resolution preset: " + preset,
                                            explanation
                                                + "\n\nWindow size set to " + juce::String (winSeconds * 1000.0, 0)
                                                + " ms, overlap to " + juce::String (overlapSeconds * 1000.0, 0)
                                                + " ms, NFFT to " + juce::String (nfft)
                                                + ".\n\nPress Plot to recompute the analysis.");
}

bool AnalysisWindow::spectrogramSizeIsSafe (const StftParams& params, int winLen, int hop)
{
    // A small window/overlap combined with a large NFFT on a long signal makes
    // the STFT matrix enormous (frames x nfft/2), which can exhaust memory
    // (the original Python version had the same failure mode). Refuse absurd
    // requests instead of crashing.
    const int64_t numFrames = 1 + (static_cast<int64_t> (signal.samples.size()) + params.nfft - winLen)
                                   / std::max (1, hop);
    const int64_t points = numFrames * (params.nfft / 2 + 1);

    constexpr int64_t maxPoints = 24'000'000; // ~96 MB of floats

    if (points > maxPoints)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Spectrogram too large",
                                                "The current NFFT and window size would produce a spectrogram of "
                                                    + juce::String (points / 1'000'000) + " million points for this signal.\n\n"
                                                    "Reduce NFFT or increase the window size.");
        statusLabel.setText ("Spectrogram too large - reduce NFFT or increase window size",
                             juce::dontSendNotification);
        return false;
    }

    return true;
}

void AnalysisWindow::showWaveform()
{

    auto& p = newPlot ("Waveform", "Time (s)", "Amplitude", true);
    p.setXRangesFor (0.0, signal.durationSeconds());
    p.setYRangesFor (-1.1, 1.1);

    Plot::LineSeries wave;
    const size_t n = signal.samples.size();
    wave.x.resize (n);
    wave.y.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        wave.x[i] = static_cast<double> (i) / signal.sampleRate;
        wave.y[i] = signal.samples[i];
    }
    p.addLine (std::move (wave));
    p.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };
    enableSpanSelection (p);
}

void AnalysisWindow::showFourierTransform()
{

    const size_t n = signal.samples.size();
    if (n == 0)
        return;
    const int fftSize = nextPowerOfTwo (static_cast<int> (n));

    // Apply the selected window function. The original computed a windowless
    // FFT, where a tone's displayed peak height depends on how far its
    // frequency lies from a bin centre ("scalloping"), so two equal-amplitude
    // tones (e.g. 440 + 880 Hz) showed slightly different peaks. Windowing
    // makes the peaks equal, which is what a musician expects to see.
    const auto params = currentStftParams();
    const auto windowFn = makeWindow (params.windowType, n, params.kaiserBeta);
    std::vector<float> windowed (n);
    for (size_t i = 0; i < n; ++i)
        windowed[i] = signal.samples[i] * windowFn[i];

    // We zero-pad to the next power of two and normalise by 1/fftSize (the
    // same normalisation the STFT view uses); the original normalised by
    // 1/lenAudio without padding. realSpectrum zero-pads the input itself,
    // so it never reads past the signal.
    auto spectrum = realSpectrum (windowed.data(), static_cast<int> (n), fftSize,
                                  1.0f / static_cast<float> (fftSize));

    std::vector<double> freqs (spectrum.magnitudes.size() - 1);
    std::vector<float> magDb (spectrum.magnitudes.size() - 1);
    for (size_t k = 0; k < freqs.size(); ++k)
    {
        freqs[k] = static_cast<double> (k) * signal.sampleRate / fftSize;
        magDb[k] = 20.0f * std::log10 (spectrum.magnitudes[k] + 1e-10f);
    }

    const double minF = minFreqSlider.getValue();
    const double maxF = maxFreqSlider.getValue();

    // Spectrum plot (single window; no separate waveform window)
    auto& p1 = newPlot ("Fourier Transform - Magnitude Spectrum", "Frequency (Hz)", "Magnitude (dB)");
    p1.setXLog (true);
    p1.setXRangesFor (std::max (20.0, minF), maxF);
    p1.setYRangesFor (-160.0, 0.0);
    Plot::LineSeries spec;
    spec.x = freqs;
    spec.y.assign (magDb.begin(), magDb.end());
    spec.colour = juce::Colours::darkred;
    spec.envelope = false; // draw the peak line, not a filled band
    p1.addLine (std::move (spec));
    p1.onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + formatFreq (x) + ", magnitude = " + formatDb (y);
    };
}

void AnalysisWindow::showStft()
{

    auto params = currentStftParams();
    const int winLen = std::max (1, static_cast<int> (params.windowSizeSeconds * signal.sampleRate));
    autoCorrectParameters (params, winLen); // fixes invalid values, informs the user
    const int nfft = params.nfft;

    const auto window = makeWindow (params.windowType, static_cast<size_t> (winLen), params.kaiserBeta);

    // Sample range (clamped to the signal) covered by the analysis window at
    // the current midpoint - used both by the spectrum and the grey band.
    const auto currentFrameSamples = [this, winLen] {
        const int centre = juce::jlimit (0, static_cast<int> (signal.samples.size()) - 1,
                                         static_cast<int> (midPointSeconds * signal.sampleRate));
        const int start = std::max (0, centre - winLen / 2);
        const int end = std::min (static_cast<int> (signal.samples.size()), start + winLen);
        return std::pair<int, int> { start, end };
    };

    const auto updateSpectrum = [this, winLen, nfft, window, params, currentFrameSamples] (Plot& p) {
        const auto [start, end] = currentFrameSamples();

        std::vector<float> frame (static_cast<size_t> (nfft), 0.0f);
        int count = 0;
        for (int i = start; i < end; ++i)
            frame[static_cast<size_t> (count++)] = signal.samples[static_cast<size_t> (i)] * window[static_cast<size_t> (i - start)];

        const auto spectrum = oneSidedSpectrum (frame.data(), nfft, 1.0f / static_cast<float> (count));

        Plot::LineSeries spec;
        spec.colour = juce::Colours::darkred;
        spec.envelope = false;
        for (int k = 0; k < nfft / 2; ++k)
        {
            spec.x.push_back (static_cast<double> (k) * signal.sampleRate / nfft);
            spec.y.push_back (20.0 * std::log10 (spectrum.magnitudes[static_cast<size_t> (k)] + 1e-10));
        }
        p.setLine (0, std::move (spec));
    };

    // Waveform window: click to move the analysis window (the original's
    // STFT view did exactly this on its time-domain axis).
    auto& p0 = newPlot ("Waveform", "Time (s)", "Amplitude", true);
    p0.setXRangesFor (0.0, signal.durationSeconds());
    p0.setYRangesFor (-1.1, 1.1);
    {
        Plot::LineSeries wave;
        const size_t m = signal.samples.size();
        wave.x.resize (m);
        wave.y.resize (m);
        for (size_t i = 0; i < m; ++i)
        {
            wave.x[i] = static_cast<double> (i) / signal.sampleRate;
            wave.y[i] = signal.samples[i];
        }
        p0.addLine (std::move (wave));
    }
    p0.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };
    p0.onClick = [this] (double x, double) {
        midPointSeconds = juce::jlimit (0.0, signal.durationSeconds(), x);
        if (refreshSpectrum)
            refreshSpectrum();
    };
    enableSpanSelection (p0);
    p0.setCursor (midPointSeconds);

    // Grey band over the samples the spectrum window covers.
    const auto updateWindowRegion = [this, currentFrameSamples, wavePlot = &p0] {
        const auto [start, end] = currentFrameSamples();
        wavePlot->setWindowRegion (static_cast<double> (start) / signal.sampleRate,
                                   static_cast<double> (end) / signal.sampleRate);
    };
    updateWindowRegion();

    // Spectrum window.
    auto& p1 = newPlot ("Frequency Spectrum at Selected Window", "Frequency (Hz)", "Magnitude (dB)");
    p1.setXLog (true);
    p1.setXRangesFor (std::max (20.0, params.minFrequencyHz),
                      std::min (params.maxFrequencyHz, signal.sampleRate / 2.0));
    p1.setYRangesFor (-160.0, 0.0);
    p1.addLine ({});

    Plot* spectrumPlot = &p1;
    refreshSpectrum = [this, updateSpectrum, spectrumPlot, updateWindowRegion] {
        for (auto* plot : timePlots)
            plot->setCursor (midPointSeconds); // keep the waveform cursor on the window
        updateWindowRegion();
        updateSpectrum (*spectrumPlot);
    };
    updateSpectrum (p1);
    p1.onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + formatFreq (x) + ", magnitude = " + formatDb (y);
    };
}

void AnalysisWindow::showSpectrogram (bool withStft)
{

    auto params = currentStftParams();
    const int winLen = std::max (1, static_cast<int> (params.windowSizeSeconds * signal.sampleRate));
    autoCorrectParameters (params, winLen); // may adjust nfft/overlap/min freq
    const int hop = std::max (1, winLen - static_cast<int> (params.overlapSeconds * signal.sampleRate));
    const double minF = std::max (0.0, params.minFrequencyHz);
    const double maxF = std::min (params.maxFrequencyHz, signal.sampleRate / 2.0);

    if (! spectrogramSizeIsSafe (params, winLen, hop))
        return;

    SpectrogramResult spec;
    if (drawStyle.getText() == "Mel")
        spec = spectrogramMel (signal, params, winLen, hop);
    else
        spec = spectrogramLinear (signal, params, winLen, hop);


    // Optional pitch curve overlay.
    PitchResult pitch;
    bool havePitch = false;
    if (showPitchToggle.getToggleState())
    {
        pitch = estimatePitch (signal, PitchMethod::crossCorrelation,
                               minPitchSlider.getValue(), maxPitchSlider.getValue(),
                               2048, hop > 0 ? hop : 512);
        havePitch = true;
    }

    // Spectrogram window (single window; span selection happens directly on
    // the spectrogram, whose x-axis is time).
    auto& p1 = newPlot ("Spectrogram", "Time (s)", "Frequency (Hz)", true);
    // The padded last frame can extend past the signal end; end the time axis
    // at the signal duration so the axis stops where the data does.
    p1.setXRangesFor (0.0, signal.durationSeconds());
    p1.setYRangesFor (minF > 0.0 ? minF : 0.0, maxF);
    p1.setSpectrogram (spec.dbValues, spec.numBins, spec.numFrames,
                       spec.timeEdges, spec.freqEdges, -80.0, 0.0, spec.mel);

    p1.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
    };

    if (hasSpan)
        p1.setHighlightRegion (spanStartSeconds, spanEndSeconds);

    // Without STFT the spectrogram is the interaction surface: drag a span to
    // listen to it.
    if (! withStft)
        enableSpanSelection (p1);

    // Pitch contour in its own window next to the spectrogram (instead of
    // overlaying it).
    if (havePitch)
    {
        auto& pPitch = newPlot ("Pitch", "Time (s)", "Frequency (Hz)", true);
        pPitch.setXRangesFor (0.0, signal.durationSeconds());
        pPitch.setYRangesFor (minPitchSlider.getValue(), maxPitchSlider.getValue());
        Plot::LineSeries curve;
        curve.colour = juce::Colours::lime;
        curve.width = 2.0f;
        for (size_t i = 0; i < pitch.times.size(); ++i)
            if (pitch.voiced[i])
            {
                curve.x.push_back (pitch.times[i]);
                curve.y.push_back (pitch.f0Hz[i]);
            }
        pPitch.addLine (std::move (curve));
        pPitch.onHoverText = [] (double x, double y) {
            return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
        };
    }

    // STFT panel (window analysis) when requested.
    if (withStft)
    {
        const auto window = makeWindow (params.windowType, static_cast<size_t> (winLen), params.kaiserBeta);

        auto& p2 = newPlot ("Frequency Spectrum at Selected Window", "Frequency (Hz)", "Magnitude (dB)");
        p2.setXLog (true);
        p2.setXRangesFor (std::max (20.0, minF), maxF);
        p2.setYRangesFor (-160.0, 0.0);
        p2.addLine ({});

        const auto updateWindowRegion = [this, winLen, &p1] {
            const int centre = juce::jlimit (0, static_cast<int> (signal.samples.size()) - 1,
                                             static_cast<int> (midPointSeconds * signal.sampleRate));
            const int start = std::max (0, centre - winLen / 2);
            const int end = std::min (static_cast<int> (signal.samples.size()), start + winLen);
            // Grey band over the spectrogram showing which time span the
            // spectrum window covers.
            p1.setWindowRegion (static_cast<double> (start) / signal.sampleRate,
                                static_cast<double> (end) / signal.sampleRate);
        };

        const auto updateSpectrum = [this, winLen, params, window] (Plot& plot) {
            const int centre = juce::jlimit (0, static_cast<int> (signal.samples.size()) - 1,
                                             static_cast<int> (midPointSeconds * signal.sampleRate));
            const int start = std::max (0, centre - winLen / 2);
            const int end = std::min (static_cast<int> (signal.samples.size()), start + winLen);

            std::vector<float> frame (static_cast<size_t> (params.nfft), 0.0f);
            int count = 0;
            for (int i = start; i < end; ++i)
                frame[static_cast<size_t> (count++)] = signal.samples[static_cast<size_t> (i)] * window[static_cast<size_t> (i - start)];

            const auto spectrum = oneSidedSpectrum (frame.data(), params.nfft, 1.0f / static_cast<float> (count));
            Plot::LineSeries specLine;
            specLine.colour = juce::Colours::darkred;
            specLine.envelope = false;
            for (int k = 0; k < params.nfft / 2; ++k)
            {
                specLine.x.push_back (static_cast<double> (k) * signal.sampleRate / params.nfft);
                specLine.y.push_back (20.0 * std::log10 (spectrum.magnitudes[static_cast<size_t> (k)] + 1e-10));
            }
            plot.setLine (0, std::move (specLine));
        };

        p1.setCursor (midPointSeconds);
        updateWindowRegion();
        Plot* spectrumPlotPtr = &p2;

        // Click the spectrogram to move the analysis window.
        p1.onClick = [this, updateSpectrum, updateWindowRegion, spectrumPlotPtr] (double x, double) {
            midPointSeconds = juce::jlimit (0.0, signal.durationSeconds(), x);
            for (auto* plot : timePlots)
                plot->setCursor (midPointSeconds);
            updateWindowRegion();
            updateSpectrum (*spectrumPlotPtr);
        };

        refreshSpectrum = [this, updateSpectrum, updateWindowRegion, spectrumPlotPtr] {
            updateWindowRegion();
            updateSpectrum (*spectrumPlotPtr);
        };
        updateSpectrum (p2);
        p2.onHoverText = [] (double x, double y) {
            return juce::String ("freq = ") + formatFreq (x) + ", magnitude = " + formatDb (y);
        };
    }
}

void AnalysisWindow::showEnergy()
{

    const auto params = currentStftParams();
    const int winLen = std::max (1, static_cast<int> (params.windowSizeSeconds * signal.sampleRate));
    const int hop = std::max (1, winLen - static_cast<int> (params.overlapSeconds * signal.sampleRate));

    auto ste = shortTimeEnergy (signal, winLen, hop, params.windowType, params.kaiserBeta);

    auto& p1 = newPlot ("Short-Time Energy", "Time (s)", "Short-Time Energy (dB)", true);
    p1.setXRangesFor (0.0, signal.durationSeconds());
    float lo = 0.0f, hi = -120.0f;
    for (float v : ste.energyDb)
    {
        lo = std::min (lo, v);
        hi = std::max (hi, v);
    }
    p1.setYRangesFor (lo - 5.0, hi + 5.0);
    {
        Plot::LineSeries energy;
        energy.colour = juce::Colours::blue;
        energy.x = ste.times;
        energy.y.assign (ste.energyDb.begin(), ste.energyDb.end());
        p1.addLine (std::move (energy));
    }

    enableSpanSelection (p1);

    if (showPitchToggle.getToggleState())
    {
        auto pitch = estimatePitch (signal, PitchMethod::crossCorrelation,
                                    minPitchSlider.getValue(), maxPitchSlider.getValue(),
                                    2048, std::max (1, hop));
        auto& p2 = newPlot ("Pitch", "Time (s)", "Frequency (Hz)", true);
        p2.setXRangesFor (0.0, signal.durationSeconds());
        p2.setYRangesFor (minPitchSlider.getValue(), maxPitchSlider.getValue());
        Plot::LineSeries curve;
        curve.colour = juce::Colours::red;
        for (size_t i = 0; i < pitch.times.size(); ++i)
            if (pitch.voiced[i])
            {
                curve.x.push_back (pitch.times[i]);
                curve.y.push_back (pitch.f0Hz[i]);
            }
        p2.addLine (std::move (curve));
        p2.onHoverText = [] (double x, double y) {
            return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
        };
    }

    p1.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, energy = " + juce::String (y, 3) + " dB";
    };
}

void AnalysisWindow::showPitch()
{

    const juce::String method = pitchMethod.getText();
    PitchMethod m = PitchMethod::autocorrelation;
    if (method == "Cross-correlation") m = PitchMethod::crossCorrelation;
    else if (method == "Subharmonics") m = PitchMethod::subharmonics;
    else if (method == "Cepstrum") m = PitchMethod::cepstrum;

    auto pitch = estimatePitch (signal, m, minPitchSlider.getValue(), maxPitchSlider.getValue(), 2048, 512);

    auto& p1 = newPlot ("Pitch Contour (" + method + ")", "Time (s)", "Frequency (Hz)", true);
    p1.setXRangesFor (0.0, signal.durationSeconds());
    p1.setYRangesFor (minPitchSlider.getValue(), maxPitchSlider.getValue());
    Plot::LineSeries curve;
    curve.colour = juce::Colours::darkgreen;
    curve.width = 2.0f;
    for (size_t i = 0; i < pitch.times.size(); ++i)
        if (pitch.voiced[i])
        {
            curve.x.push_back (pitch.times[i]);
            curve.y.push_back (pitch.f0Hz[i]);
        }
    p1.addLine (std::move (curve));

    enableSpanSelection (p1);

    p1.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
    };
}

void AnalysisWindow::showSpectralCentroid()
{

    auto params = currentStftParams();
    const int winLen = std::max (1, static_cast<int> (params.windowSizeSeconds * signal.sampleRate));
    autoCorrectParameters (params, winLen); // may adjust nfft/overlap/min freq
    const int hop = std::max (1, winLen - static_cast<int> (params.overlapSeconds * signal.sampleRate));
    const auto window = makeWindow (params.windowType, static_cast<size_t> (winLen), params.kaiserBeta);

    // PSD of the windowed segment (like matplotlib ax.psd) with centroid line.
    auto& p1 = newPlot ("Spectral Centroid", "Frequency (Hz)", "Power");
    p1.setXRangesFor (0.0, signal.sampleRate / 2.0);
    p1.setYRangesFor (0.0, 1.0);
    p1.addLine ({});
    p1.addLine ({});
    p1.onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + formatFreq (x) + ", power = " + juce::String (y, 5);
    };

    Plot* psdPlot = &p1;

    // Spectrogram + centroid curve (created before the update lambda so the
    // analysis-window band can be drawn on it).
    if (! spectrogramSizeIsSafe (params, winLen, hop))
        return;

    SpectrogramResult spec;
    if (drawStyle.getText() == "Mel")
        spec = spectrogramMel (signal, params, winLen, hop);
    else
        spec = spectrogramLinear (signal, params, winLen, hop);

    auto& p2 = newPlot ("Spectrogram", "Time (s)", "Frequency (Hz)", true);
    // End the time axis at the signal duration (the padded last frame can
    // extend past it).
    p2.setXRangesFor (0.0, signal.durationSeconds());
    const double minF = std::max (0.0, params.minFrequencyHz);
    const double maxF = std::min (params.maxFrequencyHz, signal.sampleRate / 2.0);
    p2.setYRangesFor (minF, maxF);
    p2.setSpectrogram (spec.dbValues, spec.numBins, spec.numFrames, spec.timeEdges, spec.freqEdges, -80.0, 0.0, spec.mel);

    // Click the spectrogram to move the centroid window; drag to select a span.
    enableSpanSelection (p2);
    p2.onClick = [this] (double x, double) {
        midPointSeconds = juce::jlimit (0.0, signal.durationSeconds(), x);
        if (refreshSpectrum)
            refreshSpectrum();
    };
    p2.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
    };

    auto centroidCurve = spectralCentroidCurve (signal, winLen, hop);
    Plot::LineSeries curve;
    curve.colour = juce::Colours::white;
    curve.width = 1.5f;
    for (size_t i = 0; i < centroidCurve.size(); ++i)
    {
        curve.x.push_back (static_cast<double> (i) * hop / signal.sampleRate);
        curve.y.push_back (centroidCurve[i]);
    }
    p2.addLine (std::move (curve));

    const auto updateCentroid = [this, winLen, window, psdPlot, &p2] {
        const int centreSample = static_cast<int> (midPointSeconds * signal.sampleRate);
        const int start = std::max (0, centreSample - winLen / 2);
        const int end = std::min (static_cast<int> (signal.samples.size()), start + winLen);
        std::vector<float> frame (static_cast<size_t> (winLen), 0.0f);
        for (int i = start; i < end; ++i)
            frame[static_cast<size_t> (i - start)] = signal.samples[static_cast<size_t> (i)] * window[static_cast<size_t> (i - start)];

        const double centroid = spectralCentroid (frame.data(), winLen, signal.sampleRate);

        const int fftSize = nextPowerOfTwo (winLen);
        auto spectrum = realSpectrum (frame.data(), winLen, fftSize, 1.0f / static_cast<float> (winLen));

        Plot::LineSeries psd;
        psd.colour = juce::Colours::darkblue;
        psd.envelope = false;
        for (int k = 1; k <= fftSize / 2; ++k)
        {
            psd.x.push_back (static_cast<double> (k) * signal.sampleRate / fftSize);
            psd.y.push_back (spectrum.magnitudes[static_cast<size_t> (k)] * spectrum.magnitudes[static_cast<size_t> (k)]);
        }
        psdPlot->setLine (0, std::move (psd));
        psdPlot->setTitle ("Spectral Centroid: " + formatFreq (centroid));

        Plot::LineSeries marker;
        marker.colour = juce::Colours::red;
        marker.x = { centroid, centroid };
        marker.y = { 0.0, 1.0 };
        psdPlot->setLine (1, std::move (marker));

        // Grey band over the spectrogram showing the centroid window extent.
        p2.setWindowRegion (static_cast<double> (start) / signal.sampleRate,
                            static_cast<double> (end) / signal.sampleRate);
    };

    updateCentroid();
    refreshSpectrum = updateCentroid;
}

void AnalysisWindow::showFiltering()
{

    FilterParams fp;
    const juce::String type = filterType.getText();
    if (type == "Harmonic") fp.type = FilterType::harmonic;
    else if (type == "Lowpass") fp.type = FilterType::lowpass;
    else if (type == "Highpass") fp.type = FilterType::highpass;
    else if (type == "Bandpass") fp.type = FilterType::bandpass;
    else fp.type = FilterType::bandstop;

    fp.fundamentalMult = fundMultSlider.getValue();
    fp.centerFrequency = centerFreqSlider.getValue();
    fp.percentage = percentageSlider.getValue();
    fp.fcut = fcutSlider.getValue();
    fp.fcut1 = fcut1Slider.getValue();
    fp.fcut2 = fcut2Slider.getValue();

    auto sections = designFilter (fp, signal.sampleRate);
    SosFilter filter (std::move (sections));

    std::vector<float> filtered (signal.samples.size());
    filter.process (signal.samples.data(), filtered.data(), static_cast<int> (signal.samples.size()));

    const size_t n = signal.samples.size();
    std::vector<double> time (n);
    for (size_t i = 0; i < n; ++i)
        time[i] = static_cast<double> (i) / signal.sampleRate;

    // Legend-driven show/hide choices, per line name. Each plot gets its own
    // checkboxes (drawn under the plot) and the choices survive replots.
    const auto visibleFor = [this] (const juce::String& name) {
        const auto it = lineVisibility.find (name);
        return it == lineVisibility.end() ? true : it->second;
    };
    const auto legendToggle = [this] (const juce::String& name, bool visible) {
        lineVisibility[name] = visible;
    };

    if (! filterSpectrogramView.getToggleState())
    {
        // One merged plot with the original and filtered signals in different
        // colours; the legend under the plot shows/hides each curve.
        auto& p0 = newPlot ("Original vs Filtered Signal (" + type + ")", "Time (s)", "Amplitude", true);
        p0.setXRangesFor (0.0, signal.durationSeconds());
        p0.setYRangesFor (-1.1, 1.1);
        p0.onHoverText = [] (double x, double y) {
            return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
        };

        Plot::LineSeries orig;
        orig.name = "Original";
        orig.visible = visibleFor ("Original");
        orig.x = time;
        orig.y.assign (signal.samples.begin(), signal.samples.end());
        orig.colour = juce::Colours::blue;
        p0.addLine (std::move (orig));

        Plot::LineSeries filt;
        filt.name = "Filtered";
        filt.visible = visibleFor ("Filtered");
        filt.x = time;
        filt.y.assign (filtered.begin(), filtered.end());
        filt.colour = juce::Colours::darkred;
        p0.addLine (std::move (filt));

        enableSpanSelection (p0);
        p0.onLegendToggle = legendToggle;
    }
    else
    {
        auto params = currentStftParams();
        const int winLen = std::max (1, static_cast<int> (params.windowSizeSeconds * signal.sampleRate));
        autoCorrectParameters (params, winLen); // may adjust nfft/overlap/min freq
        const int hop = std::max (1, winLen - static_cast<int> (params.overlapSeconds * signal.sampleRate));

        if (! spectrogramSizeIsSafe (params, winLen, hop))
            return;

        auto filteredShared = std::make_shared<const Signal> (filtered, signal.sampleRate);
        const Signal& filteredSignal = *filteredShared;

        SpectrogramResult specOrig, specFilt;
        if (drawStyle.getText() == "Mel")
        {
            specOrig = spectrogramMel (signal, params, winLen, hop);
            specFilt = spectrogramMel (filteredSignal, params, winLen, hop);
        }
        else
        {
            specOrig = spectrogramLinear (signal, params, winLen, hop);
            specFilt = spectrogramLinear (filteredSignal, params, winLen, hop);
        }

        const double minF = std::max (0.0, params.minFrequencyHz);
        const double maxF = std::min (params.maxFrequencyHz, signal.sampleRate / 2.0);

        // Optional pitch overlay (the original honoured "Show pitch" here).
        auto pitchCurve = [&] (const Signal& s, juce::Colour colour) {
            Plot::LineSeries curve;
            curve.colour = colour;
            curve.width = 1.5f;
            const auto pitch = estimatePitch (s, PitchMethod::crossCorrelation,
                                              minPitchSlider.getValue(), maxPitchSlider.getValue(),
                                              2048, std::max (1, hop));
            for (size_t i = 0; i < pitch.times.size(); ++i)
                if (pitch.voiced[i])
                {
                    curve.x.push_back (pitch.times[i]);
                    curve.y.push_back (pitch.f0Hz[i]);
                }
            return curve;
        };

        auto& p0 = newPlot ("Original Signal Spectrogram", "Time (s)", "Frequency (Hz)", true);
        // The padded last frame can extend past the signal end; end the time
        // axis at the signal duration so the plot stops where the data does.
        p0.setXRangesFor (0.0, signal.durationSeconds());
        p0.setYRangesFor (minF, maxF);
        p0.setSpectrogram (specOrig.dbValues, specOrig.numBins, specOrig.numFrames,
                           specOrig.timeEdges, specOrig.freqEdges, -80.0, 0.0, specOrig.mel);
        if (showPitchToggle.getToggleState())
            p0.addLine (pitchCurve (signal, juce::Colours::lime));
        p0.onHoverText = [] (double x, double y) {
            return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
        };
        enableSpanSelection (p0);

        auto& p1 = newPlot ("Filtered Signal Spectrogram (" + type + ")", "Time (s)", "Frequency (Hz)",
                            true, true); // side by side with the original spectrogram
        p1.setXRangesFor (0.0, signal.durationSeconds());
        p1.setYRangesFor (minF, maxF);
        p1.setSpectrogram (specFilt.dbValues, specFilt.numBins, specFilt.numFrames,
                           specFilt.timeEdges, specFilt.freqEdges, -80.0, 0.0, specFilt.mel);
        if (showPitchToggle.getToggleState())
            p1.addLine (pitchCurve (filteredSignal, juce::Colours::cyan));
        p1.onHoverText = [] (double x, double y) {
            return juce::String ("time = ") + juce::String (x, 2) + " s, freq = " + formatFreq (y);
        };
        enableSpanSelection (p1, filteredShared);
    }

    // DAW-style overlay: the filter's magnitude response curve drawn on top of
    // the original and filtered spectra, like an EQ curve over an analyser.
    // (The spectra use a Hanning window, matching the Fourier Transform view.)
    {
        std::vector<double> respFreqs, respDb;
        {
            const int numPoints = 1000;
            const double f0 = 10.0, f1 = signal.sampleRate / 2.0;
            respFreqs.resize (static_cast<size_t> (numPoints));
            respDb.resize (static_cast<size_t> (numPoints));
            for (int i = 0; i < numPoints; ++i)
            {
                const double f = f0 * std::pow (f1 / f0, static_cast<double> (i) / (numPoints - 1));
                double m = 0.0, ph = 0.0;
                filter.response (f, signal.sampleRate, m, ph);
                respFreqs[static_cast<size_t> (i)] = f;
                respDb[static_cast<size_t> (i)] = m;
            }
        }

        const auto spectrumOf = [this] (const float* samples, size_t n) {
            const int fftSize = nextPowerOfTwo (static_cast<int> (n));
            const auto windowFn = makeWindow (WindowType::hanning, n, 0.0f);
            std::vector<float> windowed (n);
            for (size_t i = 0; i < n; ++i)
                windowed[i] = samples[i] * windowFn[i];

            const auto spectrum = realSpectrum (windowed.data(), static_cast<int> (n), fftSize,
                                                1.0f / static_cast<float> (fftSize));
            Plot::LineSeries line;
            line.envelope = false;
            for (size_t k = 1; k + 1 < spectrum.magnitudes.size(); ++k)
            {
                line.x.push_back (static_cast<double> (k) * signal.sampleRate / fftSize);
                line.y.push_back (20.0 * std::log10 (spectrum.magnitudes[k] + 1e-10f));
            }
            return line;
        };

        auto& p2 = newPlot ("Filter Response & Spectra", "Frequency (Hz)", "Magnitude (dB)",
                            false, true); // side by side with the merged signal plot
        p2.setXLog (true);
        p2.setXRangesFor (20.0, signal.sampleRate / 2.0);
        p2.setYRangesFor (-160.0, 0.0);

        auto origLine = spectrumOf (signal.samples.data(), signal.samples.size());
        origLine.name = "Original";
        origLine.visible = visibleFor ("Original");
        origLine.colour = juce::Colours::blue;
        origLine.width = 1.0f;
        p2.addLine (std::move (origLine));

        auto filtLine = spectrumOf (filtered.data(), filtered.size());
        filtLine.name = "Filtered";
        filtLine.visible = visibleFor ("Filtered");
        filtLine.colour = juce::Colours::darkred;
        filtLine.width = 1.0f;
        p2.addLine (std::move (filtLine));

        Plot::LineSeries response;
        response.name = "Filter response";
        response.colour = juce::Colours::orange;
        response.width = 2.0f;
        response.x = respFreqs;
        response.y = respDb;
        response.envelope = false;
        p2.addLine (std::move (response));

        p2.onLegendToggle = legendToggle;

        p2.onHoverText = [] (double x, double y) {
            return juce::String ("freq = ") + formatFreq (x) + ", magnitude = " + formatDb (y);
        };
    }
}

//==============================================================================
void AnalysisWindow::showFilterResponse()
{
    FilterParams fp;
    const juce::String type = filterType.getText();
    if (type == "Harmonic") fp.type = FilterType::harmonic;
    else if (type == "Lowpass") fp.type = FilterType::lowpass;
    else if (type == "Highpass") fp.type = FilterType::highpass;
    else if (type == "Bandpass") fp.type = FilterType::bandpass;
    else fp.type = FilterType::bandstop;

    fp.fundamentalMult = fundMultSlider.getValue();
    fp.centerFrequency = centerFreqSlider.getValue();
    fp.percentage = percentageSlider.getValue();
    fp.fcut = fcutSlider.getValue();
    fp.fcut1 = fcut1Slider.getValue();
    fp.fcut2 = fcut2Slider.getValue();

    auto sections = designFilter (fp, signal.sampleRate);
    const SosFilter filter (std::move (sections));

    auto* dialog = new ClosableDialogWindow ("Filter Frequency Response (" + type + ")");
    auto* content = new ResizableContent();
    content->setSize (900, 620);

    auto* magPlot = new Plot();
    auto* phasePlot = new Plot();
    content->addAndMakeVisible (magPlot);
    content->addAndMakeVisible (phasePlot);

    const int numPoints = 2000;
    std::vector<double> freqs (static_cast<size_t> (numPoints));
    std::vector<double> magDb (static_cast<size_t> (numPoints));
    std::vector<double> phase (static_cast<size_t> (numPoints));

    const double f0 = 10.0, f1 = signal.sampleRate / 2.0;
    double prevPhase = 0.0;
    double unwrap = 0.0;

    for (int i = 0; i < numPoints; ++i)
    {
        const double f = f0 * std::pow (f1 / f0, static_cast<double> (i) / (numPoints - 1));
        double m = 0.0, ph = 0.0;
        filter.response (f, signal.sampleRate, m, ph);

        // unwrap phase
        double d = ph - prevPhase;
        while (d > 3.14159265358979) { d -= 2.0 * 3.14159265358979; }
        while (d < -3.14159265358979) { d += 2.0 * 3.14159265358979; }
        unwrap += d;
        prevPhase = ph;

        freqs[static_cast<size_t> (i)] = f;
        magDb[static_cast<size_t> (i)] = m;
        phase[static_cast<size_t> (i)] = unwrap;
    }

    magPlot->setTitle ("Magnitude Response");
    magPlot->setAxisLabels ("Frequency (Hz)", "Amplitude (dB)");
    magPlot->setXLog (true);
    magPlot->setXRangesFor (f0, f1);
    magPlot->setYRangesFor (-80.0, 5.0);
    magPlot->onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + formatFreq (x) + ", amplitude = " + formatDb (y);
    };
    {
        Plot::LineSeries s;
        s.x = freqs;
        s.y = magDb;
        s.colour = juce::Colours::darkblue;
        s.envelope = false; // draw the response curve, not a min/max band
        magPlot->addLine (std::move (s));
    }

    phasePlot->setTitle ("Phase Response");
    phasePlot->setAxisLabels ("Frequency (Hz)", "Phase (radians)");
    phasePlot->setXLog (true);
    phasePlot->setXRangesFor (f0, f1);
    phasePlot->onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + formatFreq (x) + ", phase = " + juce::String (y, 2) + " rad";
    };
    {
        Plot::LineSeries s;
        s.x = freqs;
        s.y = phase;
        s.colour = juce::Colours::darkgreen;
        s.envelope = false; // draw the response curve, not a min/max band
        phasePlot->addLine (std::move (s));
    }

    dialog->setContentOwned (content, true);
    dialog->setResizable (true, true);
    dialog->centreWithSize (900, 640);

    // Position plots inside the dialog content.
    auto layoutPlots = [content, magPlot, phasePlot] {
        auto area = content->getLocalBounds();
        magPlot->setBounds (area.removeFromTop (area.getHeight() / 2));
        phasePlot->setBounds (area);
    };
    content->onResized = layoutPlots;
    layoutPlots();

    dialog->setVisible (true);
}

//==============================================================================
juce::String AnalysisWindow::formatTimestamp (double seconds) const
{
    const int minutes = static_cast<int> (seconds) / 60;
    const double secs = std::fmod (seconds, 60.0);
    return juce::String::formatted ("%02d:%06.3f", minutes, secs);
}

void AnalysisWindow::playRequested()
{
    player.setSignal (playbackSignal);

    // Without a position slider, Play starts at the beginning of the signal
    // (or of the selected span).
    player.playAt (hasSpan ? spanStartSeconds : 0.0);

    if (! player.isPlaying())
        return;

    if (! engine.start (&player, false))
    {
        player.stop();
        return;
    }

    playbackStartWallSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
    playbackStartPosSeconds = hasSpan ? spanStartSeconds : 0.0;
    lastAudioPos = -1.0;
    startTimerHz (30);
}

void AnalysisWindow::stopPlayback()
{
    if (player.isPlaying())
    {
        // Fade out; the timerCallback branch below finishes the teardown once
        // playback has actually stopped (avoids the click of a hard cut).
        player.stopWithFade();
        return;
    }

    stopTimer();
    engine.stop (&player);
    for (auto* plot : timePlots)
        plot->clearCursor ();
}

void AnalysisWindow::timerCallback()
{
    if (! player.isPlaying())
    {
        stopTimer();
        engine.stop (&player);
        playButton.setButtonText ("Play");
        for (auto* plot : timePlots)
            plot->clearCursor ();
        return;
    }

    // Cursor position: audio-driven, with a wall-clock fallback so the cursor
    // never freezes if the audio device failed to start (or stalls).
    const double audioPos = player.getPositionSeconds();
    double pos = audioPos;

    if (audioPos <= lastAudioPos + 1e-6)
    {
        pos = playbackStartPosSeconds
              + (juce::Time::getMillisecondCounterHiRes() * 0.001 - playbackStartWallSeconds);
    }

    lastAudioPos = audioPos;

    // Never advance past the end of the signal or the selected span: the
    // cursor must stop exactly at the span boundary, not a tick beyond it.
    pos = juce::jmin (pos, signal.durationSeconds());
    if (hasSpan)
        pos = juce::jmin (pos, spanEndSeconds);

    for (auto* plot : timePlots)
        plot->setCursor (pos);

    if (pos >= signal.durationSeconds() - 1e-6 || (hasSpan && pos >= spanEndSeconds))
        player.stopWithFade(); // timerCallback stops the engine once the fade ends
}

void AnalysisWindow::saveToCsv()
{
    auto* chooser = new juce::FileChooser ("Save audio data to CSV",
                                           juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                           "*.csv");
    juce::Component::SafePointer<AnalysisWindow> safeThis (this);

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safeThis, chooser] (const juce::FileChooser& fc) {
                              std::unique_ptr<juce::FileChooser> deleter (chooser);
                              if (auto* self = safeThis.getComponent())
                                  self->writeCsv (fc.getResult());
                          });
}

void AnalysisWindow::writeCsv (const juce::File& target)
{
    auto file = target;
    if (file == juce::File())
        return;
    if (file.getFileExtension().isEmpty())
        file = file.withFileExtension (".csv");

    const size_t n = signal.samples.size();
    juce::MemoryOutputStream out;
    out << "Time (s),Amplitude\n";
    for (size_t i = 0; i < n; ++i)
    {
        out << juce::String (static_cast<double> (i) / signal.sampleRate, 10) << ","
            << juce::String (signal.samples[i], 10) << "\n";
    }

    if (! file.replaceWithData (out.getData(), out.getDataSize()))
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Save failed", "Could not write the CSV file.");
}

void AnalysisWindow::showHelp()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                            "Analysis window",
                                            "Choose an analysis method, adjust its parameters and press Plot.\n\n"
                                            "Waveform: the signal in the time domain.\n"
                                            "Fourier Transform: windowed magnitude spectrum (dB) of the whole signal.\n"
                                            "STFT: spectrum of a windowed segment; click the waveform to move the window.\n"
                                            "Spectrogram: time-frequency representation (linear or mel).\n"
                                            "Short-Time Energy: windowed RMS energy curve, optionally with pitch.\n"
                                            "Pitch: fundamental frequency contour.\n"
                                            "Spectral Centroid: brightness centroid of each window.\n"
                                            "Filtering: apply a Butterworth filter and compare original vs filtered.\n\n"
                                            "Drag on the waveform to select a span and play it back.");
}
} // namespace sv
