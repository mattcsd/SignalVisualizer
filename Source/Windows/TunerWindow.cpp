#include "TunerWindow.h"

#include "../Dsp/FftEngine.h"
#include "../Dsp/WindowFunctions.h"

namespace sv
{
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
    content.addAndMakeVisible (linearFreqButton);
    content.addAndMakeVisible (freezeButton);
    content.addAndMakeVisible (resetButton);
    content.addAndMakeVisible (statusLabel);

    instrumentCombo.addItem ("-- Select Instrument --", 1);
    for (const auto& inst : instruments)
        instrumentCombo.addItem (inst.name, instrumentCombo.getNumItems() + 1);
    instrumentCombo.onChange = [this] { updateMarkers(); };

    gainSlider.setRange (10.0, 120.0, 1.0);
    gainSlider.setValue (60.0);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setTitle ("Gain");

    offsetSlider.setRange (-40.0, 40.0, 1.0);
    offsetSlider.setValue (0.0);
    offsetSlider.setTextValueSuffix (" dB");
    offsetSlider.setTitle ("Offset");

    linearFreqButton.setButtonText ("Linear Frequency");
    freezeButton.setButtonText ("Freeze Plots");
    freezeButton.onClick = [this] {
        freezeButton.setButtonText (freezeButton.getToggleState() ? "Unfreeze Display" : "Freeze Plots");
    };
    resetButton.setButtonText ("Reset Values");
    resetButton.onClick = [this] {
        gainSlider.setValue (60.0);
        offsetSlider.setValue (0.0);
        linearFreqButton.setToggleState (false, juce::dontSendNotification);
    };

    waveformPlot.setTitle ("Time Domain - Microphone Input");
    waveformPlot.setAxisLabels ("Time (s)", "Amplitude");
    waveformPlot.setXRangesFor (0.0, static_cast<double> (chunkSize) / 44100.0);
    waveformPlot.setYRangesFor (-1.0, 1.0);
    waveformPlot.addLine ({});
    waveformPlot.setSpanSelectionEnabled (false);

    spectrumPlot.setTitle ("Frequency Domain - FFT Analysis");
    spectrumPlot.setAxisLabels ("Frequency (Hz)", "Magnitude (dB)");
    spectrumPlot.setXLog (true);
    spectrumPlot.setXRangesFor (20.0, 20000.0);
    spectrumPlot.setYRangesFor (-60.0, 0.0);
    spectrumPlot.addLine ({});
    spectrumPlot.setSpanSelectionEnabled (false);

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
    statusLabel.setJustificationType (juce::Justification::centred);

    setContentNonOwned (&content, true);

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

void TunerWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);
    auto controls = area.removeFromBottom (36);

    deviceCombo.setBounds (controls.removeFromLeft (240));
    instrumentCombo.setBounds (controls.removeFromLeft (200));
    resetButton.setBounds (controls.removeFromRight (110));
    freezeButton.setBounds (controls.removeFromRight (110));
    linearFreqButton.setBounds (controls.removeFromRight (130));
    gainSlider.setBounds (controls.removeFromRight (130));
    offsetSlider.setBounds (controls.removeFromRight (130));
    statusLabel.setBounds (controls);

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

    const juce::String name = instrumentCombo.getText();
    for (const auto& inst : instruments)
    {
        if (name != juce::String (inst.name))
            continue;

        for (size_t i = 0; i < inst.frequencies.size(); ++i)
        {
            const float f = inst.frequencies[i];
            Plot::LineSeries marker;
            marker.x = { static_cast<double> (f), static_cast<double> (f) };
            marker.y = { -100.0, 20.0 };
            marker.colour = juce::Colours::orange;
            marker.width = 1.2f;
            spectrumPlot.addLine (std::move (marker));

            // Frequency label is drawn as a line title - keep names via status.
        }
        juce::StringArray labels;
        for (const auto& l : inst.labels)
            labels.add (l);
        statusLabel.setText ("Tuning markers: " + labels.joinIntoString (", "),
                             juce::dontSendNotification);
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
    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;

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
            if (freqs[k] < 20.0f || freqs[k] > 20000.0f)
                continue;
            spec.x.push_back (freqs[k]);
            spec.y.push_back (smoothed[k]);
        }
        spectrumPlot.setLine (0, std::move (spec));

        if (linearFreqButton.getToggleState())
        {
            spectrumPlot.setXLog (false);
            spectrumPlot.setXRangesFor (0.0, fs / 2.0);
        }
        else
        {
            spectrumPlot.setXLog (true);
            spectrumPlot.setXRangesFor (20.0, 20000.0);
        }

        spectrumPlot.setYRangesFor (-60.0 - std::abs (offsetSlider.getValue()) * 0.5,
                                    0.0 + std::abs (offsetSlider.getValue()) * 0.5);
    }

    // Ensure marker lines exist when redrawing (they were cleared by setLine(0)?)
    // setLine only replaces series 0; markers are series 1..N and survive.
}
} // namespace sv
