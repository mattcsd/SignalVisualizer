#include "GeneratorWindows.h"

#include "../UI/AnalysisWindow.h"
#include "../UI/ClosableDialogWindow.h"

#include <algorithm>

namespace sv
{
namespace
{
/** Colour of harmonic pair i in the free-addition plot (and its pair box). */
juce::Colour pairColourFor (int index)
{
    static const juce::Colour palette[] = {
        juce::Colour (0xffd62728), // red
        juce::Colour (0xff2ca02c), // green
        juce::Colour (0xffff7f0e), // orange
        juce::Colour (0xff9467bd), // purple
        juce::Colour (0xff17becf), // cyan
        juce::Colour (0xffe377c2), // pink
    };
    return palette[static_cast<size_t> (index) % 6];
}
} // namespace
//==============================================================================
GeneratorWindow::GeneratorWindow (const juce::String& title, AudioEngine& audioEngine)
    : juce::DocumentWindow (title, juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (900, 720);
    setUsingNativeTitleBar (true);

    // Give the control panel its size before any controls are added:
    // addSlider() positions sliders relative to the panel width, which would
    // otherwise be zero while the window is still being constructed.
    controlPanel.setSize (800, 600);

    // Light panel background (added first, so it stays behind the controls)
    // keeps the black control text readable.
    controlPanel.addAndMakeVisible (panelBackground);

    content.addAndMakeVisible (plot);

    // The control panel lives inside a scrollable viewport: its height is its
    // natural content height and never changes with the window size, so the
    // sliders are always reachable (scroll to them on short windows) and come
    // back when the window grows.
    panelViewport.setViewedComponent (&controlPanel, false);
    panelViewport.setScrollBarsShown (true, false, true, false);
    content.addAndMakeVisible (panelViewport);

    // Latching button that hides the control panel so the plot fills the
    // window. It floats at the top-right of the plot so it stays reachable
    // when the panel is hidden.
    maximizeButton.onClick = [this] {
        controlsVisible = ! controlsVisible;
        maximizeButton.setButtonText (controlsVisible ? "Hide controls" : "Show controls");
        resized();
    };
    content.addAndMakeVisible (maximizeButton);

    loadButton.onClick = [this] { loadToControlWindow(); };
    helpButton.onClick = [this] { showHelp(); };

    plot.setSpanSelectionEnabled (true);
    plot.onSpanSelected = [this] (double x0, double x1) { playSpan (x0, x1); };

    setContentNonOwned (&content, true);
}

GeneratorWindow::~GeneratorWindow()
{
    stopTimer();
    engine.stop (&player);
    player.stop();
    engine.stop (&previewPlayer);
    previewPlayer.stop();
}

void GeneratorWindow::closeButtonPressed()
{
    delete this;
}

void GeneratorWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);

    if (controlsVisible)
    {
        panelViewport.setVisible (true);

        // The viewport takes the bottom strip; the plot always keeps at least
        // 120 px. The panel itself keeps its full height and scrolls.
        const int availH = juce::jmax (80, juce::jmin (controlPanel.getHeight(), area.getHeight() - 120));
        panelViewport.setBounds (area.removeFromBottom (availH));

        // Match the panel's width to the window (sliders follow) while keeping
        // its content-driven height.
        controlPanel.setSize (juce::jmax (120, panelViewport.getWidth()), controlPanel.getHeight());
        panelBackground.setBounds (controlPanel.getLocalBounds());
        relayoutPanel();
    }
    else
    {
        panelViewport.setVisible (false);
    }

    plot.setBounds (area);

    // Floating toggle, always reachable on top of the plot.
    maximizeButton.setBounds (content.getWidth() - 172, 12, 164, 26);
    maximizeButton.toFront (false);
}

juce::Slider& GeneratorWindow::addSlider (const juce::String& label, double lo, double hi, double init,
                                          double step, int* yCursor)
{
    int yPos = (yCursor != nullptr) ? *yCursor : 8;
    auto& s = addSliderTo (controlPanel, label, lo, hi, init, step, yPos);

    panelSliders.push_back (&s);

    yPos += 30;
    if (yCursor != nullptr)
        *yCursor = yPos;
    return s;
}

juce::Slider& GeneratorWindow::addSliderTo (juce::Component& parent, const juce::String& label,
                                            double lo, double hi, double init, double step, int localY)
{
    auto* l = new juce::Label ({}, label);
    l->setBounds (4, localY, 172, 24);
    l->setColour (juce::Label::textColourId, juce::Colours::black);
    l->setInterceptsMouseClicks (false, false); // clicks reach the pair container
    parent.addAndMakeVisible (l);

    auto* s = new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    s->setRange (lo, hi, step);
    s->setValue (init);
    s->setBounds (184, localY, juce::jmax (120, parent.getWidth() - 200), 24);
    s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    s->setColour (juce::Slider::textBoxTextColourId, juce::Colours::black);
    parent.addAndMakeVisible (s);

    s->onValueChange = [this] { updateSignal(); };
    return *s;
}

void GeneratorWindow::updateSignal()
{
    generated = regenerate();

    // Retain the current x zoom/pan when a parameter changes, so the user
    // keeps looking at the same time region of the (new) waveform...
    const bool hadData = plot.numLines() > 0;
    const double oldX0 = plot.getDataBounds().getX();
    const double oldWidth = plot.getDataBounds().getWidth();

    // ...EXCEPT when the duration changed: the retained view would show the
    // identical first N seconds of the new signal and the plot would appear
    // not to have updated at all.
    const double duration = generated.durationSeconds();
    const bool durationChanged = lastDurationSeconds > 0.0
                                 && std::abs (duration - lastDurationSeconds) > 1e-9;
    lastDurationSeconds = duration;

    plot.clear();

    if (hadData && ! durationChanged && std::isfinite (oldX0) && oldWidth > 0.0)
    {
        // Clamp the retained view into [0, duration] (the duration may have
        // changed).
        double width = juce::jmin (oldWidth, duration);
        const double x0 = juce::jlimit (0.0, duration - width, oldX0);
        plot.setXRange (x0, x0 + width);
    }
    else
    {
        plot.setXRangesFor (0.0, duration);
    }

    const float peak = *std::max_element (generated.samples.begin(), generated.samples.end(),
                                          [] (float a, float b) { return std::abs (a) < std::abs (b); });
    const float limit = std::max (1.0f, std::abs (peak) * 1.1f);
    plot.setYRangesFor (-limit, limit);
    plot.setAxisLabels ("Time (s)", "Amplitude");
    plot.setTitle (describe());
    plot.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };

    populatePlot (plot, generated, duration);

    player.setSignal (std::make_shared<const Signal> (generated));
}

void GeneratorWindow::populatePlot (Plot& p, const sv::Signal& sig, double /*durationSeconds*/)
{
    Plot::LineSeries wave;
    const size_t n = sig.samples.size();
    wave.x.resize (n);
    wave.y.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        wave.x[i] = static_cast<double> (i) / sig.sampleRate;
        wave.y[i] = sig.samples[i];
    }
    p.addLine (std::move (wave));
}

void GeneratorWindow::relayoutPanel()
{
    // Keep the sliders spanning the (possibly resized) panel width.
    const int panelW = controlPanel.getWidth();
    for (auto* s : panelSliders)
        s->setBounds (184, s->getY(), juce::jmax (120, panelW - 200), 24);
}

void GeneratorWindow::playSpan (double x0, double x1)
{
    spanStartSeconds = x0;
    spanEndSeconds = x1;
    hasSpan = true;
    plot.setHighlightRegion (x0, x1);
    plot.setCursor (x0);

    player.playAt (x0);
    if (! engine.start (&player, false))
    {
        player.stop();
        return;
    }
    startTimerHz (30);
}

void GeneratorWindow::stopPlayback()
{
    stopTimer();
    player.stop();
    engine.stop (&player);
    plot.clearCursor ();
}

void GeneratorWindow::timerCallback()
{
    if (! player.isPlaying())
    {
        stopPlayback();
        return;
    }

    double pos = player.getPositionSeconds();

    // The cursor stops exactly at the span boundary.
    if (hasSpan && pos >= spanEndSeconds)
    {
        pos = spanEndSeconds;
        player.stopWithFade(); // fades out; timerCallback tears down on the next tick
    }

    plot.setCursor (pos);
}

void GeneratorWindow::loadToControlWindow()
{
    if (generated.isEmpty())
        updateSignal();

    sv::Signal toLoad = generated;
    if (hasSpan)
    {
        int64_t start = static_cast<int64_t> (spanStartSeconds * generated.sampleRate);
        int64_t end = static_cast<int64_t> (spanEndSeconds * generated.sampleRate);
        start = juce::jlimit (int64_t (0), std::max<int64_t> (0, static_cast<int64_t> (generated.samples.size()) - 1), start);
        end = juce::jlimit (start + 1, static_cast<int64_t> (generated.samples.size()), end);

        toLoad.samples.assign (generated.samples.begin() + static_cast<ptrdiff_t> (start),
                               generated.samples.begin() + static_cast<ptrdiff_t> (end));
    }

    new AnalysisWindow (describe() + (hasSpan ? juce::String::formatted (" %05.2fs-%05.2fs",
                                                                         spanStartSeconds, spanEndSeconds)
                                              : juce::String()),
                        std::move (toLoad), engine);
}

void GeneratorWindow::setExtraHelpText (const juce::String& help)
{
    helpText = help;
}

void GeneratorWindow::showHelp()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, getName(), helpText);
}

//==============================================================================
PureToneWindow::PureToneWindow (AudioEngine& engine)
    : GeneratorWindow ("Generate pure tone", engine)
{
    int y = 8;
    duration = &addSlider ("Duration (s)", 0.01, 30.0, 0.2, 0.01, &y);
    amplitude = &addSlider ("Amplitude", 0.0, 1.0, 0.5, 0.01, &y);
    frequency = &addSlider ("Frequency (Hz)", 1, 20000, 440, 1, &y);
    phase = &addSlider ("Phase (pi rad)", -1.0, 1.0, 0.0, 0.01, &y);
    offset = &addSlider ("Offset", -1.0, 1.0, 0.0, 0.01, &y);

    int by = y + 6;
    loadButton.setBounds (8, by, 190, 28);
    helpButton.setBounds (206, by, 60, 28);
    controlPanel.addAndMakeVisible (loadButton);
    controlPanel.addAndMakeVisible (helpButton);
    controlPanel.setSize (800, by + 40);

    setExtraHelpText ("Generates a pure sine wave: y(t) = A cos(2 pi f t + phase pi) + offset.\n\n"
                      "Drag over the waveform to listen to a fragment.");
    updateSignal();
}

sv::Signal PureToneWindow::regenerate()
{
    return pureTone (duration->getValue(), amplitude->getValue(), frequency->getValue(),
                     phase->getValue() * juce::MathConstants<double>::pi, offset->getValue(),
                     engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                         ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                         : 44100.0);
}

juce::String PureToneWindow::describe() const
{
    return juce::String::formatted ("Pure Tone %.0fHz", frequency->getValue());
}

//==============================================================================
FreeAddWindow::FreeAddWindow (AudioEngine& engine)
    : GeneratorWindow ("Free addition of pure tones", engine)
{
    int y = 8;
    duration = &addSlider ("Duration (s)", 0.01, 30.0, 0.3, 0.01, &y);

    for (int i = 0; i < 6; ++i)
    {
        const int pairTop = y;

        // Clickable pair container: freq + amplitude together, toggle on click.
        auto* pair = new PairContainer();
        pair->setBounds (4, pairTop - 3, juce::jmax (100, controlPanel.getWidth() - 8), 57);
        controlPanel.addAndMakeVisible (pair);

        frequencies[static_cast<size_t> (i)] = &addSliderTo (*pair,
                                                             juce::String::formatted ("Frequency %d (Hz)", i + 1),
                                                             0, 24000, 440.0 * (i + 1), 1, 3);
        amplitudes[static_cast<size_t> (i)] = &addSliderTo (*pair,
                                                            juce::String::formatted ("Amplitude %d", i + 1),
                                                            0.0, 1.0, 1.0 - 0.17 * i, 0.01, 30);

        pair->setAccentColour (pairColourFor (i));
        pairContainers[static_cast<size_t> (i)] = pair;
        const int index = i;
        pair->onToggle = [this, pair, index] {
            pairEnabled[static_cast<size_t> (index)] = ! pairEnabled[static_cast<size_t> (index)];
            pair->setPairEnabled (pairEnabled[static_cast<size_t> (index)]);
            updateSignal();
        };

        y += 60;
    }

    int by = y + 6;
    loadButton.setBounds (8, by, 190, 28);
    helpButton.setBounds (206, by, 60, 28);
    pianoButton.setBounds (274, by, 80, 28);
    controlPanel.addAndMakeVisible (loadButton);
    controlPanel.addAndMakeVisible (helpButton);
    controlPanel.addAndMakeVisible (pianoButton);
    pianoButton.onClick = [this] { showPiano(); };
    controlPanel.setSize (800, by + 40);

    setExtraHelpText ("Combines up to 6 pure tones (harmonic synthesis).\n\n"
                      "Use the Piano button to set the fundamental and its harmonics from a keyboard.\n"
                      "Drag over the waveform to listen to a fragment.");
    updateSignal();
}

sv::Signal FreeAddWindow::regenerate()
{
    std::vector<double> freqs (6), amps (6);
    for (int i = 0; i < 6; ++i)
    {
        freqs[static_cast<size_t> (i)] = frequencies[static_cast<size_t> (i)]->getValue();
        // Disabled pairs are excluded from the sum.
        amps[static_cast<size_t> (i)] = pairEnabled[static_cast<size_t> (i)]
                                            ? amplitudes[static_cast<size_t> (i)]->getValue()
                                            : 0.0;
    }

    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;

    return freeAddition (duration->getValue(), freqs, amps, fs);
}

juce::String FreeAddWindow::describe() const
{
    return "Free Addition";
}

void FreeAddWindow::populatePlot (Plot& p, const sv::Signal& sig, double durationSeconds)
{
    const double fs = sig.sampleRate;
    const size_t n = sig.samples.size();

    std::vector<double> time (n);
    for (size_t i = 0; i < n; ++i)
        time[i] = static_cast<double> (i) / fs;

    // One coloured wave per enabled harmonic component...
    for (int i = 0; i < 6; ++i)
    {
        if (! pairEnabled[static_cast<size_t> (i)])
            continue;

        const double f = frequencies[static_cast<size_t> (i)]->getValue();
        const double a = amplitudes[static_cast<size_t> (i)]->getValue();
        if (f <= 0.0 || a == 0.0)
            continue;

        auto component = freeAddition (durationSeconds, { f }, { a }, fs);

        Plot::LineSeries s;
        s.x = time;
        s.y.assign (component.samples.begin(), component.samples.end());
        s.colour = pairColourFor (i);
        s.width = 1.0f;
        p.addLine (std::move (s));
    }

    // ...and the addition of them all in blue on top.
    Plot::LineSeries sum;
    sum.x = time;
    sum.y.assign (sig.samples.begin(), sig.samples.end());
    sum.colour = juce::Colours::blue;
    sum.width = 1.6f;
    p.addLine (std::move (sum));
}

void FreeAddWindow::relayoutPanel()
{
    GeneratorWindow::relayoutPanel();

    // Resize the pair boxes to the panel width (their sliders follow via
    // PairContainer::resized).
    const int panelW = controlPanel.getWidth();
    for (auto* c : pairContainers)
        if (c != nullptr)
            c->setBounds (4, c->getY(), juce::jmax (100, panelW - 8), c->getHeight());
}

void FreeAddWindow::showPiano()
{
    auto* dialog = new ClosableDialogWindow ("Piano Keyboard");
    auto* content = new juce::Component();
    content->setSize (820, 240);

    auto* octaveLabel = new juce::Label ({}, "Octave:");
    octaveLabel->setBounds (10, 8, 60, 24);
    content->addAndMakeVisible (octaveLabel);

    auto* octaveSpin = new juce::Slider (juce::Slider::IncDecButtons, juce::Slider::TextBoxRight);
    octaveSpin->setRange (1, 8, 1);
    octaveSpin->setValue (4);
    octaveSpin->setBounds (76, 8, 80, 24);
    content->addAndMakeVisible (octaveSpin);

    const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int offsets[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };

    juce::Component::SafePointer<FreeAddWindow> safeThis (this);

    auto setFrequencies = [safeThis, octaveSpin] (int semitone) {
        auto* self = safeThis.getComponent();
        if (self == nullptr)
            return;

        const int octave = static_cast<int> (octaveSpin->getValue());
        const int midi = semitone + octave * 12;
        const double f0 = 440.0 * std::pow (2.0, (midi - 69) / 12.0);

        self->frequencies[0]->setValue (f0);
        self->amplitudes[0]->setValue (1.0);
        for (int i = 1; i < 6; ++i)
        {
            self->frequencies[static_cast<size_t> (i)]->setValue (f0 * (i + 1));
            self->amplitudes[static_cast<size_t> (i)]->setValue (1.0 - 0.17 * i);
        }
        self->updateSignal();

        // Preview the note on the first click: start the device BEFORE playing
        // so the sound is ready, and use the dedicated preview player (the span
        // player is repeatedly reset by the slider-update regeneration above).
        // The note is the same mix the plot shows: only the enabled pairs,
        // with their current amplitudes, played for a fixed short duration.
        const double fs = self->engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                              ? self->engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                              : 44100.0;

        std::vector<double> noteFreqs (6), noteAmps (6);
        for (int i = 0; i < 6; ++i)
        {
            noteFreqs[static_cast<size_t> (i)] = self->frequencies[static_cast<size_t> (i)]->getValue();
            noteAmps[static_cast<size_t> (i)] = self->pairEnabled[static_cast<size_t> (i)]
                                                    ? self->amplitudes[static_cast<size_t> (i)]->getValue()
                                                    : 0.0;
        }

        auto note = freeAddition (0.5, noteFreqs, noteAmps, fs);
        self->previewPlayer.setSignal (std::make_shared<const Signal> (std::move (note)));
        if (self->engine.start (&self->previewPlayer, false))
            self->previewPlayer.play();
    };

    int x = 10;
    for (int i = 0; i < 12; ++i)
    {
        auto* btn = new juce::TextButton (juce::String (names[i]));
        btn->setBounds (x, 44, 62, 180);
        content->addAndMakeVisible (btn);
        const int semi = offsets[i];
        btn->onClick = [setFrequencies, semi] { setFrequencies (semi); };
        x += 66;
    }

    dialog->setContentOwned (content, true);
    dialog->setResizable (false, false);
    dialog->centreWithSize (820, 260);
    dialog->setVisible (true);
}

//==============================================================================
NoiseWindow::NoiseWindow (AudioEngine& engine)
    : GeneratorWindow ("Generate noise", engine)
{
    int y = 8;
    auto* typeLabel = new juce::Label ({}, "Noise type");
    typeLabel->setBounds (8, y, 170, 24);
    controlPanel.addAndMakeVisible (typeLabel);
    typeCombo.addItemList ({ "White noise", "Pink noise", "Brown noise" }, 1);
    typeCombo.setBounds (184, y, 160, 24);
    controlPanel.addAndMakeVisible (typeCombo);
    typeCombo.onChange = [this] { updateSignal(); };
    y += 30;

    amplitude = &addSlider ("Max. amplitude", 0.0, 1.0, 0.5, 0.01, &y);
    duration = &addSlider ("Total duration (s)", 0.01, 30.0, 1.0, 0.01, &y);
    sampleRate = &addSlider ("Fs (Hz)", 8000, 48000, 44100, 100, &y);

    int by = y + 6;
    loadButton.setBounds (8, by, 190, 28);
    helpButton.setBounds (206, by, 60, 28);
    controlPanel.addAndMakeVisible (loadButton);
    controlPanel.addAndMakeVisible (helpButton);
    controlPanel.setSize (800, by + 40);

    setExtraHelpText ("Generates white, pink or brown (red) noise.\n\n"
                      "White: flat spectrum. Pink: -3 dB/octave. Brown: -6 dB/octave.\n"
                      "Drag over the waveform to listen to a fragment.");
    updateSignal();
}

sv::Signal NoiseWindow::regenerate()
{
    NoiseType type = NoiseType::white;
    if (typeCombo.getText() == "Pink noise") type = NoiseType::pink;
    else if (typeCombo.getText() == "Brown noise") type = NoiseType::brown;

    const uint32_t seed = juce::Random::getSystemRandom().nextInt();
    return noise (type, duration->getValue(), amplitude->getValue(), sampleRate->getValue(), seed);
}

juce::String NoiseWindow::describe() const
{
    return typeCombo.getText();
}

//==============================================================================
SquareWindow::SquareWindow (AudioEngine& engine)
    : GeneratorWindow ("Generate square wave", engine)
{
    int y = 8;
    duration = &addSlider ("Duration (s)", 0.01, 30.0, 0.2, 0.01, &y);
    amplitude = &addSlider ("Amplitude", 0.0, 1.0, 0.8, 0.01, &y);
    frequency = &addSlider ("Frequency (Hz)", 1, 20000, 440, 1, &y);
    phase = &addSlider ("Phase (pi rad)", -1.0, 1.0, 0.0, 0.01, &y);
    duty = &addSlider ("Duty cycle", 0.01, 0.99, 0.5, 0.01, &y);
    offset = &addSlider ("Offset", -1.0, 1.0, 0.0, 0.01, &y);

    int by = y + 6;
    loadButton.setBounds (8, by, 190, 28);
    helpButton.setBounds (206, by, 60, 28);
    controlPanel.addAndMakeVisible (loadButton);
    controlPanel.addAndMakeVisible (helpButton);
    controlPanel.setSize (800, by + 40);

    setExtraHelpText ("Generates a square wave (a sum of odd harmonics).\n"
                      "The duty cycle controls the fraction of the period the signal is high.\n"
                      "Drag over the waveform to listen to a fragment.");
    updateSignal();
}

sv::Signal SquareWindow::regenerate()
{
    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;
    return squareWave (duration->getValue(), amplitude->getValue(), frequency->getValue(),
                       phase->getValue() * juce::MathConstants<double>::pi, duty->getValue(),
                       offset->getValue(), fs);
}

juce::String SquareWindow::describe() const
{
    return juce::String::formatted ("Square Wave %.0fHz (Duty: %.2f)", frequency->getValue(), duty->getValue());
}

//==============================================================================
SawtoothWindow::SawtoothWindow (AudioEngine& engine)
    : GeneratorWindow ("Generate sawtooth wave", engine)
{
    int y = 8;
    duration = &addSlider ("Duration (s)", 0.01, 30.0, 0.3, 0.01, &y);
    amplitude = &addSlider ("Amplitude", 0.0, 1.0, 0.8, 0.01, &y);
    frequency = &addSlider ("Frequency (Hz)", 1, 20000, 440, 1, &y);
    phase = &addSlider ("Phase (pi rad)", -1.0, 1.0, 0.0, 0.01, &y);
    maxPosition = &addSlider ("Max position", 0.01, 1.0, 1.0, 0.01, &y);
    offset = &addSlider ("Offset", -1.0, 1.0, 0.0, 0.01, &y);

    int by = y + 6;
    loadButton.setBounds (8, by, 190, 28);
    helpButton.setBounds (206, by, 60, 28);
    controlPanel.addAndMakeVisible (loadButton);
    controlPanel.addAndMakeVisible (helpButton);
    controlPanel.setSize (800, by + 40);

    setExtraHelpText ("Generates a sawtooth wave (all harmonics).\n"
                      "Max position controls the shape of the ramp (1 = classic sawtooth).\n"
                      "Drag over the waveform to listen to a fragment.");
    updateSignal();
}

sv::Signal SawtoothWindow::regenerate()
{
    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;
    return sawtoothWave (duration->getValue(), amplitude->getValue(), frequency->getValue(),
                         phase->getValue() * juce::MathConstants<double>::pi, maxPosition->getValue(),
                         offset->getValue(), fs);
}

juce::String SawtoothWindow::describe() const
{
    return juce::String::formatted ("Sawtooth Wave %.0fHz (MaxPos: %.2f)", frequency->getValue(),
                                    maxPosition->getValue());
}
} // namespace sv
