#include "TunerWindow.h"

#include "../Dsp/FftEngine.h"
#include "../Dsp/WindowFunctions.h"

namespace sv
{
namespace
{
/** Colour of tuning marker i (matches the free-addition harmonic palette). */
juce::Colour markerColourFor (int index)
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

TunerWindow::TunerWindow (AudioEngine& audioEngine)
    : juce::DocumentWindow ("Live STFT (Tuner)", juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (980, 760);
    setUsingNativeTitleBar (true);

    instruments = {
        { "Guitar (Standard)", { 82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f },
          { "E2", "A2", "D3", "G3", "B3", "E4" } },
        { "Violin", { 196.00f, 293.66f, 440.00f, 659.26f }, { "G3", "D4", "A4", "E5" } },
        { "Cretan Lute", { 110.00f, 146.83f, 196.00f, 359.00f }, { "E", "A", "D", "G" } },
        { "Piano", { 27.50f, 55.00f, 110.00f, 220.00f, 440.00f, 880.00f },
          { "A0", "A1", "A2", "A3", "A4", "A5" } },
    };

    content.addAndMakeVisible (waveformPlot);
    content.addAndMakeVisible (spectrumPlot);
    content.addAndMakeVisible (deviceCombo);
    content.addAndMakeVisible (instrumentCombo);
    content.addAndMakeVisible (gainSlider);
    content.addAndMakeVisible (offsetSlider);
    content.addAndMakeVisible (minFreqSlider);
    content.addAndMakeVisible (maxFreqSlider);
    content.addAndMakeVisible (gainLabel);
    content.addAndMakeVisible (offsetLabel);
    content.addAndMakeVisible (minFreqLabel);
    content.addAndMakeVisible (maxFreqLabel);
    content.addAndMakeVisible (linearFreqButton);
    content.addAndMakeVisible (freezeButton);
    content.addAndMakeVisible (resetButton);
    content.addAndMakeVisible (statusLabel);

    gainLabel.setText ("Gain", juce::dontSendNotification);
    gainLabel.setJustificationType (juce::Justification::centredRight);
    offsetLabel.setText ("Offset", juce::dontSendNotification);
    offsetLabel.setJustificationType (juce::Justification::centredRight);
    minFreqLabel.setText ("Min freq", juce::dontSendNotification);
    minFreqLabel.setJustificationType (juce::Justification::centredRight);
    maxFreqLabel.setText ("Max freq", juce::dontSendNotification);
    maxFreqLabel.setJustificationType (juce::Justification::centredRight);

    instrumentCombo.addItem ("-- Select Instrument --", 1);
    for (const auto& inst : instruments)
        instrumentCombo.addItem (inst.name, instrumentCombo.getNumItems() + 1);
    instrumentCombo.onChange = [this] { updateMarkers(); };

    gainSlider.setRange (10.0, 120.0, 1.0);
    gainSlider.setValue (60.0);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    gainSlider.setTitle ("Gain");
    gainSlider.onValueChange = [this] { updateSpectrum(); };

    offsetSlider.setRange (-40.0, 40.0, 1.0);
    offsetSlider.setValue (0.0);
    offsetSlider.setTextValueSuffix (" dB");
    offsetSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    offsetSlider.setTitle ("Offset");
    offsetSlider.onValueChange = [this] { updateSpectrum(); };

    minFreqSlider.setRange (0.0, 20000.0, 10.0);
    minFreqSlider.setValue (20.0);
    minFreqSlider.setTextValueSuffix (" Hz");
    minFreqSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    minFreqSlider.setTitle ("Minimum frequency");
    minFreqSlider.onValueChange = [this] { updateSpectrum(); };

    maxFreqSlider.setRange (100.0, 22050.0, 10.0);
    maxFreqSlider.setValue (20000.0);
    maxFreqSlider.setTextValueSuffix (" Hz");
    maxFreqSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 22);
    maxFreqSlider.setTitle ("Maximum frequency");
    maxFreqSlider.onValueChange = [this] { updateSpectrum(); };

    linearFreqButton.setButtonText ("Linear Frequency");
    linearFreqButton.onClick = [this] { updateSpectrum(); };
    freezeButton.setButtonText ("Freeze Plots (Space)");
    freezeButton.onClick = [this] {
        freezeButton.setButtonText (freezeButton.getToggleState() ? "Unfreeze Display (Space)" : "Freeze Plots (Space)");
    };
    resetButton.setButtonText ("Reset Values");
    resetButton.onClick = [this] {
        gainSlider.setValue (60.0);
        offsetSlider.setValue (0.0);
        minFreqSlider.setValue (20.0);
        maxFreqSlider.setValue (20000.0);
        linearFreqButton.setToggleState (false, juce::dontSendNotification);
        updateSpectrum(); // the slider callbacks above fire before this replot
    };

    waveformPlot.setTitle ("Time Domain - Microphone Input");
    waveformPlot.setAxisLabels ("Time (s)", "Amplitude");
    waveformPlot.setXRangesFor (0.0, static_cast<double> (chunkSize) / 44100.0);
    waveformPlot.setYRangesFor (-1.0, 1.0);
    waveformPlot.addLine ({});
    waveformPlot.setSpanSelectionEnabled (false);
    waveformPlot.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };

    spectrumPlot.setTitle ("Frequency Domain - FFT Analysis");
    spectrumPlot.setAxisLabels ("Frequency (Hz)", "Magnitude (dB)");
    spectrumPlot.setXLog (true);
    spectrumPlot.setXRangesFor (20.0, 20000.0);
    spectrumPlot.setYRangesFor (-60.0, 0.0);
    spectrumPlot.addLine ({});
    spectrumPlot.setSpanSelectionEnabled (false);
    spectrumPlot.onHoverText = [] (double x, double y) {
        return juce::String ("freq = ") + juce::String (x, 0) + " Hz, magnitude = " + juce::String (y, 1) + " dB";
    };

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
    statusLabel.setJustificationType (juce::Justification::centred);

    setContentNonOwned (&content, true);

    // Space toggles the freeze, from anywhere in the window.
    addKeyListener (this);

    populateDevices();
    updateMarkers();

    source.prepare (chunkSize);
    if (! engine.start (&source, true))
        statusLabel.setText ("Could not start the audio input.", juce::dontSendNotification);
    startTimerHz (50);
}

TunerWindow::~TunerWindow()
{
    stopTimer();
    engine.stop (&source);
}

void TunerWindow::closeButtonPressed()
{
    delete this;
}

bool TunerWindow::keyPressed (const juce::KeyPress& key, juce::Component* origin)
{
    if (key == juce::KeyPress::spaceKey)
    {
        // Leave the space bar alone while text is being typed or a button
        // already owns the key (it handles its own space).
        if (dynamic_cast<juce::TextEditor*> (origin) != nullptr
            || dynamic_cast<juce::TextButton*> (origin) != nullptr)
            return false;

        freezeButton.triggerClick();
        return true;
    }

    return false;
}

void TunerWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);

    // Two control rows: selection/buttons on top, sliders + status below.
    auto bottom = area.removeFromBottom (68);
    auto sliderRow = bottom.removeFromBottom (32);

    auto row1 = bottom;
    deviceCombo.setBounds (row1.removeFromLeft (240));
    instrumentCombo.setBounds (row1.removeFromLeft (200));
    resetButton.setBounds (row1.removeFromRight (110));
    freezeButton.setBounds (row1.removeFromRight (110));
    linearFreqButton.setBounds (row1.removeFromRight (130));

    auto row2 = sliderRow.reduced (0, 2);
    gainLabel.setBounds (row2.removeFromLeft (48));
    gainSlider.setBounds (row2.removeFromLeft (140));
    offsetLabel.setBounds (row2.removeFromLeft (52));
    offsetSlider.setBounds (row2.removeFromLeft (140));
    minFreqLabel.setBounds (row2.removeFromLeft (52));
    minFreqSlider.setBounds (row2.removeFromLeft (130));
    maxFreqLabel.setBounds (row2.removeFromLeft (52));
    maxFreqSlider.setBounds (row2.removeFromLeft (130));
    statusLabel.setBounds (row2);

    waveformPlot.setBounds (area.removeFromTop (area.getHeight() / 2));
    spectrumPlot.setBounds (area);
}

void TunerWindow::populateDevices()
{
    deviceCombo.clear();
    devices.clear();

    const auto& deviceTypes = engine.getDeviceManager().getAvailableDeviceTypes();
    for (auto* type : deviceTypes)
    {
        for (const auto& deviceName : type->getDeviceNames (true))
        {
            devices.push_back ({ type->getTypeName(), deviceName });
            deviceCombo.addItem (deviceName + " (input)", deviceCombo.getNumItems() + 1);
        }
    }

    // Preselect the currently active input device if it appears in the list.
    const auto setup = engine.getDeviceManager().getAudioDeviceSetup();
    for (size_t i = 0; i < devices.size(); ++i)
        if (devices[i].typeName == setup.inputDeviceName
            && devices[i].deviceName == setup.inputDeviceName)
            deviceCombo.setSelectedItemIndex (static_cast<int> (i), juce::dontSendNotification);

    deviceCombo.onChange = [this] {
        const int idx = deviceCombo.getSelectedItemIndex();
        if (idx < 0 || idx >= static_cast<int> (devices.size()))
            return;

        auto setup = engine.getDeviceManager().getAudioDeviceSetup();
        setup.inputDeviceName = devices[static_cast<size_t> (idx)].deviceName;

        const auto error = engine.getDeviceManager().setAudioDeviceSetup (setup, true);
        statusLabel.setText (error.isNotEmpty()
                                 ? "Device error: " + error
                                 : "Input device: " + devices[static_cast<size_t> (idx)].deviceName,
                             juce::dontSendNotification);
    };

    if (deviceCombo.getNumItems() > 0 && deviceCombo.getSelectedItemIndex() < 0)
        deviceCombo.setSelectedItemIndex (0, juce::dontSendNotification);
}

void TunerWindow::updateMarkers()
{
    // Markers live in series 1..N; series 0 is the live spectrum.
    while (spectrumPlot.numLines() > 1)
        spectrumPlot.removeLine (spectrumPlot.numLines() - 1);
    spectrumPlot.setMarkerLabels ({});

    const juce::String name = instrumentCombo.getText();
    for (const auto& inst : instruments)
    {
        if (name != juce::String (inst.name))
            continue;

        std::vector<Plot::MarkerLabel> labels;
        for (size_t i = 0; i < inst.frequencies.size(); ++i)
        {
            const float f = inst.frequencies[i];
            const juce::Colour colour = markerColourFor (static_cast<int> (i));

            Plot::LineSeries marker;
            marker.x = { static_cast<double> (f), static_cast<double> (f) };
            marker.y = { -100.0, 20.0 };
            marker.colour = colour;
            marker.width = 1.2f;
            spectrumPlot.addLine (std::move (marker));

            // Readable note name + frequency beside the marker line; staggered
            // heights keep adjacent labels from crossing.
            Plot::MarkerLabel label;
            label.x = static_cast<double> (f);
            label.text = inst.labels[static_cast<size_t> (i)] + " (" + juce::String (f, 1) + " Hz)";
            label.colour = colour;
            label.yOffset = static_cast<double> ((i % 3) * 18);
            labels.push_back (std::move (label));
        }
        spectrumPlot.setMarkerLabels (std::move (labels));
        break;
    }
}

void TunerWindow::timerCallback()
{
    if (! source.readNewestChunk (chunk))
        return;

    // Frozen: keep the last plot on screen (just skip updates).
    if (freezeButton.getToggleState())
        return;

    updateSpectrum();
}

void TunerWindow::updateSpectrum()
{
    if (chunk.empty())
        return;

    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;

    double minF = minFreqSlider.getValue();
    double maxF = maxFreqSlider.getValue();
    if (maxF <= minF)
        maxF = minF + 100.0; // keep a usable range when the sliders cross

    const double zoomFactor = gainSlider.getValue() / 60.0;
    const auto window = makeWindow (WindowType::hanning, chunk.size());

    std::vector<float> windowed (chunk.size());
    for (size_t i = 0; i < chunk.size(); ++i)
        windowed[i] = chunk[i] * window[i] * static_cast<float> (zoomFactor);

    auto spectrum = realSpectrum (windowed.data(), static_cast<int> (chunk.size()), chunkSize);

    std::vector<float> magDb (spectrum.magnitudes.size());
    std::vector<float> freqs (spectrum.magnitudes.size());
    for (size_t k = 0; k < spectrum.magnitudes.size(); ++k)
    {
        freqs[k] = static_cast<float> (static_cast<double> (k) * fs / chunkSize);
        const float magLin = 2.0f / chunkSize * spectrum.magnitudes[k];
        magDb[k] = 20.0f * std::log10 (magLin + 1e-8f) + static_cast<float> (offsetSlider.getValue());
    }

    // Light 3-tap smoothing (1-2-1) makes the live spectrum look steadier
    // without hiding genuine spectral detail.
    std::vector<float> smoothed (magDb.size());
    for (size_t k = 0; k < magDb.size(); ++k)
    {
        const float prev = k > 0 ? magDb[k - 1] : magDb[k];
        const float next = k + 1 < magDb.size() ? magDb[k + 1] : magDb[k];
        smoothed[k] = 0.25f * prev + 0.5f * magDb[k] + 0.25f * next;
    }

    // Waveform plot (time axis in seconds)
    {
        Plot::LineSeries wave;
        wave.colour = juce::Colours::blue;
        wave.width = 1.0f;
        for (size_t i = 0; i < chunk.size(); ++i)
        {
            wave.x.push_back (static_cast<double> (i) / fs);
            wave.y.push_back (windowed[i]);
        }
        waveformPlot.setLine (0, std::move (wave));
    }

    // Spectrum plot
    {
        Plot::LineSeries spec;
        spec.colour = juce::Colours::red;
        spec.width = 1.0f;
        spec.envelope = false;
        for (size_t k = 0; k < freqs.size(); ++k)
        {
            if (freqs[k] < minF || freqs[k] > maxF)
                continue;
            spec.x.push_back (freqs[k]);
            spec.y.push_back (smoothed[k]);
        }
        spectrumPlot.setLine (0, std::move (spec));

        // Only touch the axis ranges when they actually change: pushing them on
        // every 50 Hz refresh used to reset the user's zoom/pan constantly
        // (the waveform plot keeps its zoom because its ranges are never
        // refreshed by the timer).
        const bool linear = linearFreqButton.getToggleState();
        if (linear != lastLinearFreq || minF != lastMinF || maxF != lastMaxF)
        {
            spectrumPlot.setXLog (! linear);
            spectrumPlot.setXRangesFor (linear ? minF : std::max (1.0, minF), maxF);
            lastLinearFreq = linear;
            lastMinF = minF;
            lastMaxF = maxF;
        }

        const double offsetValue = offsetSlider.getValue();
        if (offsetValue != lastOffsetValue)
        {
            spectrumPlot.setYRangesFor (-60.0 - std::abs (offsetValue) * 0.5,
                                        0.0 + std::abs (offsetValue) * 0.5);
            lastOffsetValue = offsetValue;
        }
    }

    // Ensure marker lines exist when redrawing (they were cleared by setLine(0)?)
    // setLine only replaces series 0; markers are series 1..N and survive.
}
} // namespace sv
