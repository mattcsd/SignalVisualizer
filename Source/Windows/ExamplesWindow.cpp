#include "ExamplesWindow.h"

#include "../Dsp/FftEngine.h"
#include "../Dsp/Spectrogram.h"
#include "../Dsp/WindowFunctions.h"
#include "../UI/ClosableDialogWindow.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>

namespace sv
{
ExamplesWindow::ExamplesWindow (AudioEngine& audioEngine)
    : juce::DocumentWindow ("Examples - Beat Frequency Visualizer", juce::Colour (0xff2c3e50),
                            juce::DocumentWindow::allButtons, false),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (1100, 860);
    setUsingNativeTitleBar (true);

    content.addAndMakeVisible (wavePlot);
    content.addAndMakeVisible (envelopePlot);
    content.addAndMakeVisible (spectrogramPlot);
    content.addAndMakeVisible (fftPlot);
    content.addAndMakeVisible (fileCombo);
    content.addAndMakeVisible (playButton);
    content.addAndMakeVisible (stopButton);
    content.addAndMakeVisible (replotButton);
    content.addAndMakeVisible (infoButton);
    content.addAndMakeVisible (maxFreqSlider);
    content.addAndMakeVisible (windowSizeSlider);
    content.addAndMakeVisible (hopSizeSlider);
    content.addAndMakeVisible (maxFreqLabel);
    content.addAndMakeVisible (windowSizeLabel);
    content.addAndMakeVisible (hopSizeLabel);
    content.addAndMakeVisible (statusLabel);

    for (auto* p : { &wavePlot, &envelopePlot, &spectrogramPlot, &fftPlot })
    {
        p->setSpanSelectionEnabled (false);
        p->clearCursor ();
    }

    auto styleSliderLabel = [] (juce::Label& l, const juce::String& text) {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions{}.withHeight (11.0f)));
        l.setJustificationType (juce::Justification::centred);
    };
    styleSliderLabel (windowSizeLabel, "Window size");
    styleSliderLabel (hopSizeLabel, "Hop size");
    styleSliderLabel (maxFreqLabel, "Max freq (Hz)");

    maxFreqSlider.setRange (100.0, 10000.0, 100.0);
    maxFreqSlider.setValue (2000.0);
    maxFreqSlider.setTitle ("Max Freq (Hz)");
    maxFreqSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);

    windowSizeSlider.setRange (256.0, 4096.0, 256.0);
    windowSizeSlider.setValue (1024.0);
    windowSizeSlider.setTitle ("Window Size");
    windowSizeSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);

    hopSizeSlider.setRange (64.0, 1024.0, 64.0);
    hopSizeSlider.setValue (256.0);
    hopSizeSlider.setTitle ("Hop Size");
    hopSizeSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 20);

    playButton.onClick = [this] {
        if (player.isPlaying())
        {
            player.pause(); // fades out
            playButton.setButtonText ("Play");
        }
        else
        {
            player.playAt (player.getPositionSeconds());
            if (! player.isPlaying())
                player.playAt (0.0);
            if (! engine.start (&player, false))
            {
                player.stop();
                playButton.setButtonText ("Play");
                return;
            }
            playbackStartWallSeconds = juce::Time::getMillisecondCounterHiRes() * 0.001;
            playbackStartPosSeconds = player.getPositionSeconds();
            lastAudioPos = -1.0;
            startTimerHz (30);
            playButton.setButtonText ("Pause");
        }
    };

    stopButton.onClick = [this] {
        if (player.isPlaying())
        {
            player.stopWithFade(); // timerCallback stops the engine once the fade ends
            playButton.setButtonText ("Play");
            return;
        }
        engine.stop (&player);
        stopTimer();
        playButton.setButtonText ("Play");
        for (auto* p : { &wavePlot, &envelopePlot, &spectrogramPlot })
            p->clearCursor ();
        updateFftAt (0.0);
    };

    replotButton.onClick = [this] { plotAll(); };
    infoButton.onClick = [this] { showInfo(); };

    fileCombo.onChange = [this] { loadSelectedFile(); };

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
    statusLabel.setJustificationType (juce::Justification::centred);

    setContentNonOwned (&content, true);

    findRecordingsDirectory();
}

ExamplesWindow::~ExamplesWindow()
{
    stopTimer();
    engine.stop (&player);
}

void ExamplesWindow::closeButtonPressed()
{
    delete this;
}

void ExamplesWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);
    auto controls = area.removeFromTop (58);
    auto labelRow = controls.removeFromTop (16);

    windowSizeLabel.setBounds (labelRow.removeFromRight (140));
    hopSizeLabel.setBounds (labelRow.removeFromRight (140));
    maxFreqLabel.setBounds (labelRow.removeFromRight (140));

    fileCombo.setBounds (controls.removeFromLeft (280));
    playButton.setBounds (controls.removeFromLeft (90));
    stopButton.setBounds (controls.removeFromLeft (90));
    replotButton.setBounds (controls.removeFromLeft (90));
    infoButton.setBounds (controls.removeFromLeft (70));
    windowSizeSlider.setBounds (controls.removeFromRight (140));
    hopSizeSlider.setBounds (controls.removeFromRight (140));
    maxFreqSlider.setBounds (controls.removeFromRight (140));
    statusLabel.setBounds (controls);

    const int panelHeight = area.getHeight() / 4;
    wavePlot.setBounds (area.removeFromTop (panelHeight));
    envelopePlot.setBounds (area.removeFromTop (panelHeight));
    spectrogramPlot.setBounds (area.removeFromTop (panelHeight));
    fftPlot.setBounds (area);
}

void ExamplesWindow::findRecordingsDirectory()
{
    // Resources/recordings next to the executable or the project root.
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

    juce::Array<juce::File> candidates;
    for (int up = 0; up < 8; ++up)
    {
        auto dir = exe;
        for (int i = 0; i < up; ++i)
            dir = dir.getParentDirectory();
        candidates.add (dir.getChildFile ("Resources").getChildFile ("recordings"));
    }

    const auto cwd = juce::File::getCurrentWorkingDirectory();
    for (int up = 0; up < 8; ++up)
    {
        auto dir = cwd;
        for (int i = 0; i < up; ++i)
            dir = dir.getParentDirectory();
        candidates.add (dir.getChildFile ("Resources").getChildFile ("recordings"));
    }

    for (auto c : candidates)
    {
        if (c.isDirectory())
        {
            recordingsDir = c;
            break;
        }
    }

    if (recordingsDir == juce::File())
    {
        statusLabel.setText ("Recordings directory not found (expected Resources/recordings next to the app).",
                             juce::dontSendNotification);
        return;
    }

    auto files = recordingsDir.findChildFiles (juce::File::findFiles, false, "*.wav");
    files.sort();
    fileCombo.clear();
    for (auto f : files)
        fileCombo.addItem (f.getFileName(), fileCombo.getNumItems() + 1);

    if (fileCombo.getNumItems() > 0)
    {
        const int beat = fileCombo.getItemText (0).containsIgnoreCase ("beat") ? 0
                          : std::max (0, std::min (fileCombo.getNumItems() - 1, 0));
        fileCombo.setSelectedItemIndex (beat, juce::dontSendNotification);
        loadSelectedFile();
    }
    else
    {
        statusLabel.setText ("No WAV files found in " + recordingsDir.getFullPathName(),
                             juce::dontSendNotification);
    }
}

void ExamplesWindow::loadSelectedFile()
{
    const auto file = recordingsDir.getChildFile (fileCombo.getText());
    if (! file.existsAsFile())
        return;

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
        return;

    const double targetRate = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                                  ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                                  : 44100.0;

    const int numSamples = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), numSamples);
    reader->read (buffer.getArrayOfWritePointers(), static_cast<int> (reader->numChannels), 0, numSamples);

    // Downmix to mono and resample to the device rate.
    sv::Signal mono;
    mono.sampleRate = targetRate;
    mono.samples.resize (static_cast<size_t> (numSamples));

    if (std::abs (reader->sampleRate - targetRate) < 1e-6)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            float acc = 0.0f;
            for (int ch = 0; ch < static_cast<int> (reader->numChannels); ++ch)
                acc += buffer.getReadPointer (ch)[i];
            mono.samples[static_cast<size_t> (i)] = acc / static_cast<float> (reader->numChannels);
        }
    }
    else
    {
        // Simple linear resampling (sufficient for example playback).
        const double ratio = reader->sampleRate / targetRate;
        const size_t outLength = static_cast<size_t> (static_cast<double> (numSamples) / ratio);
        mono.samples.resize (outLength);
        for (size_t i = 0; i < outLength; ++i)
        {
            const double src = static_cast<double> (i) * ratio;
            const int i0 = static_cast<int> (src);
            const int i1 = std::min (numSamples - 1, i0 + 1);
            const double frac = src - i0;
            float acc0 = 0.0f, acc1 = 0.0f;
            for (int ch = 0; ch < static_cast<int> (reader->numChannels); ++ch)
            {
                acc0 += buffer.getReadPointer (ch)[i0];
                acc1 += buffer.getReadPointer (ch)[i1];
            }
            acc0 /= static_cast<float> (reader->numChannels);
            acc1 /= static_cast<float> (reader->numChannels);
            mono.samples[i] = static_cast<float> (acc0 + (acc1 - acc0) * frac);
        }
    }

    loaded = std::move (mono);
    player.stop();
    player.setSignal (std::make_shared<const Signal> (loaded));
    plotAll();
}

void ExamplesWindow::plotAll()
{
    if (loaded.isEmpty())
        return;

    const size_t n = loaded.samples.size();
    std::vector<double> time (n);
    for (size_t i = 0; i < n; ++i)
        time[i] = static_cast<double> (i) / loaded.sampleRate;

    // The sliders' editable text boxes accept arbitrary values: sanitise
    // them. A non-power-of-two window size would overflow the FFT work
    // buffer (heap corruption), and a huge frame count would exhaust memory.
    int winLen = static_cast<int> (windowSizeSlider.getValue());
    winLen = nextPowerOfTwo (juce::jlimit (256, 4096, winLen));
    if (static_cast<double> (winLen) != windowSizeSlider.getValue())
        windowSizeSlider.setValue (static_cast<double> (winLen), juce::dontSendNotification);

    const int hop = juce::jlimit (64, 1024, static_cast<int> (hopSizeSlider.getValue()));

    // 1. Waveform
    {
        wavePlot.clear();
        wavePlot.setTitle ("Waveform");
        wavePlot.setAxisLabels ("Time (s)", "Amplitude");
        wavePlot.setXRangesFor (0.0, loaded.durationSeconds());
        wavePlot.setYRangesFor (-1.1, 1.1);
        Plot::LineSeries wave;
        wave.colour = juce::Colours::blue;
        wave.width = 1.0f;
        wave.x = time;
        wave.y.assign (loaded.samples.begin(), loaded.samples.end());
        wavePlot.addLine (std::move (wave));
    }

    // 2. Amplitude envelope (20 ms moving average of |x|)
    {
        envelopePlot.clear();
        envelopePlot.setTitle ("Amplitude Envelope");
        envelopePlot.setAxisLabels ("Time (s)", "Amplitude");
        envelopePlot.setXRangesFor (0.0, loaded.durationSeconds());

        const int smooth = std::max (1, static_cast<int> (0.02 * loaded.sampleRate));
        std::vector<float> env (n);
        double acc = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            acc += std::abs (loaded.samples[i]);
            if (i >= static_cast<size_t> (smooth))
                acc -= std::abs (loaded.samples[i - static_cast<size_t> (smooth)]);
            env[i] = static_cast<float> (acc / std::min<size_t> (i + 1, static_cast<size_t> (smooth)));
        }

        envelopePlot.setYRangesFor (0.0, *std::max_element (env.begin(), env.end()) * 1.1f);
        Plot::LineSeries line;
        line.colour = juce::Colours::blue;
        line.x = time;
        line.y.assign (env.begin(), env.end());
        envelopePlot.addLine (std::move (line));
    }

    // 3. Spectrogram. Guarded by the same size policy as the analysis window
    //    (long recordings with a small hop would allocate hundreds of MB and
    //    crash). When it trips, the panel is cleared and labelled instead of
    //    silently keeping the previous track's image - the other panels always
    //    update, so a track change never leaves stale plots behind.
    {
        spectrogramPlot.clear();
        spectrogramPlot.setTitle ("Spectrogram");
        spectrogramPlot.setAxisLabels ("Time (s)", "Frequency (Hz)");

        const int64_t numFrames = 1 + static_cast<int64_t> (n) / hop;
        const int64_t points = numFrames * static_cast<int64_t> (winLen / 2 + 1);
        if (points > 24'000'000)
        {
            statusLabel.setText ("Spectrogram too large - increase Hop or reduce Window size, then Replot",
                                 juce::dontSendNotification);
            spectrogramPlot.setTitle ("Spectrogram (too large - increase Hop or reduce Window size)");
        }
        else
        {
            StftParams params;
            params.nfft = winLen;
            params.windowType = WindowType::hamming;
            auto spec = spectrogramLinear (loaded, params, winLen, hop);

            spectrogramPlot.setXRangesFor (0.0, spec.timeEdges.empty() ? 1.0 : spec.timeEdges.back());
            const double maxF = maxFreqSlider.getValue();
            spectrogramPlot.setYRangesFor (0.0, maxF);
            spectrogramPlot.setSpectrogram (spec.dbValues, spec.numBins, spec.numFrames,
                                            spec.timeEdges, spec.freqEdges, -60.0, 0.0);
        }
    }

    // 4. FFT panel setup
    {
        fftPlot.clear();
        fftPlot.setTitle ("High-Resolution Frequency Spectrum");
        fftPlot.setAxisLabels ("Frequency (Hz)", "Magnitude (dB)");
        fftPlot.setXLog (true);
        fftPlot.setXRangesFor (20.0, 10000.0);
        fftPlot.setYRangesFor (-80.0, 0.0);
        fftPlot.addLine ({});

        fftWindow = makeBlackmanHarris (static_cast<size_t> (winLen));
    }

    updateFftAt (0.0);
}

void ExamplesWindow::updateFftAt (double positionSeconds)
{
    // Use the cached window size: the slider may have moved since the last
    // Replot, and the cached fftWindow is what the data was prepared with.
    if (loaded.isEmpty() || fftPlot.numLines() == 0 || fftWindow.empty())
        return;

    const size_t winLen = fftWindow.size();
    if (winLen > loaded.samples.size())
        return;

    const int startSample = std::min (static_cast<int> (loaded.samples.size()) - static_cast<int> (winLen),
                                      static_cast<int> (positionSeconds * loaded.sampleRate));
    if (startSample < 0)
        return;

    std::vector<float> frame (winLen);
    for (size_t i = 0; i < winLen; ++i)
        frame[i] = loaded.samples[static_cast<size_t> (startSample) + i] * fftWindow[i];

    auto spectrum = realSpectrum (frame.data(), static_cast<int> (winLen), fftSize);

    Plot::LineSeries spec;
    spec.colour = juce::Colours::blue;
    spec.width = 1.0f;
    spec.envelope = false;

    float peakDb = -1000.0f;
    std::vector<float> db (spectrum.magnitudes.size());
    for (size_t k = 0; k < spectrum.magnitudes.size(); ++k)
    {
        db[k] = 20.0f * std::log10 (spectrum.magnitudes[k] + 1e-8f);
        peakDb = std::max (peakDb, db[k]);
    }
    for (size_t k = 0; k < spectrum.magnitudes.size(); ++k)
    {
        const double f = static_cast<double> (k) * loaded.sampleRate / fftSize;
        if (f < 20.0 || f > 10000.0)
            continue;
        spec.x.push_back (f);
        spec.y.push_back (juce::jlimit (-60.0f, 0.0f, db[k] - peakDb));
    }
    fftPlot.setLine (0, std::move (spec));

    // Peak markers: local maxima above -40 dB.
    Plot::LineSeries peaks;
    peaks.colour = juce::Colours::red;
    peaks.width = 4.0f;
    for (size_t k = 1; k + 1 < spec.y.size(); ++k)
    {
        const float y = spec.y[k];
        if (y > -40.0f && y > spec.y[k - 1] && y >= spec.y[k + 1] && y - spec.y[k - 1] > 6.0f)
        {
            peaks.x.push_back (spec.x[k]);
            peaks.y.push_back (y);
        }
    }
    if (peaks.x.empty())
    {
        peaks.x = { 0.0 };
        peaks.y = { -1000.0 };
    }
    fftPlot.addLine (std::move (peaks));
}

void ExamplesWindow::timerCallback()
{
    if (! player.isPlaying())
    {
        stopTimer();
        engine.stop (&player);
        playButton.setButtonText ("Play");
        return;
    }

    // Audio-driven position with a wall-clock fallback (device may stall).
    double pos = player.getPositionSeconds();
    if (pos <= lastAudioPos + 1e-6)
        pos = playbackStartPosSeconds
              + (juce::Time::getMillisecondCounterHiRes() * 0.001 - playbackStartWallSeconds);
    lastAudioPos = pos;

    for (auto* p : { &wavePlot, &envelopePlot, &spectrogramPlot })
        p->setCursor (pos);

    updateFftAt (pos);
}

void ExamplesWindow::showInfo()
{
    const juce::String file = fileCombo.getText().toLowerCase();

    // Educational page per recording; overview for anything else.
    juce::String topic = "overview";
    juce::String fallbackText;
    if (file.contains ("beat"))
    {
        topic = "beats";
        fallbackText = "Beats: two strings slightly detuned interfere; the amplitude modulates at the "
                       "difference frequency |f1 - f2|. As the strings approach the same pitch the beats "
                       "slow down and disappear when they are in tune.\n\nWatch the envelope plot - the "
                       "modulation you see IS the beat.";
    }
    else if (file.contains ("combo"))
    {
        topic = "combos";
        fallbackText = "Resonance: open strings vibrate sympathetically when other strings are played, "
                       "especially when they share harmonic relationships. Look for resonances in the "
                       "spectrogram after each pluck.";
    }
    else if (file.contains ("harmonics"))
    {
        topic = "harmonics";
        fallbackText = "Harmonics: lightly touching a string at a fractional division (1/2, 1/3, ...) "
                       "produces a pure tone at a multiple of the fundamental. Check the FFT panel while "
                       "playing - the peaks are the harmonics.";
    }
    else if (file.contains ("eigen"))
    {
        topic = "eigen";
        fallbackText = "Eigenfrequencies: every instrument has its own resonant frequencies. The impulse "
                       "response of an acoustic body reveals its eigenmodes as decaying sinusoids.";
    }
    else if (file.contains ("tapedelay"))
    {
        topic = "tapedelay";
        fallbackText = "Tape delay: a delayed copy of a signal summed with the original produces comb "
                       "filtering - regularly spaced notches in the spectrum. The notch spacing is 1/delay.";
    }
    else
    {
        fallbackText = "Four synchronised panels: waveform, amplitude envelope, spectrogram and a "
                       "real-time FFT that follows playback. Use Play to see them in sync.";
    }

    // Locate Resources/help/<topic>.html next to the executable or project root.
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    auto search = [] (juce::File dir, const juce::String& t) {
        for (int up = 0; up < 8; ++up)
        {
            const auto candidate = dir.getChildFile ("Resources").getChildFile ("help").getChildFile (t + ".html");
            if (candidate.existsAsFile())
                return candidate;
            dir = dir.getParentDirectory();
        }
        return juce::File();
    };

    juce::File page = search (exe, topic);
    if (page == juce::File())
        page = search (juce::File::getCurrentWorkingDirectory(), topic);
    if (page == juce::File() && topic != "overview")
    {
        page = search (exe, "overview");
        if (page == juce::File())
            page = search (juce::File::getCurrentWorkingDirectory(), "overview");
    }

    if (page == juce::File())
    {
        // Fallback when the help pages are not installed: the plain-text popup.
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "About " + fileCombo.getText(), fallbackText);
        return;
    }

    auto* dialog = new ClosableDialogWindow ("Info - " + fileCombo.getText());
    auto* browser = new juce::WebBrowserComponent (juce::WebBrowserComponent::Options{});
    dialog->setContentOwned (browser, true);
    dialog->setResizable (true, true);
    dialog->centreWithSize (780, 660);
    dialog->setVisible (true);
    browser->goToURL (juce::URL (page).toString (true));
}
} // namespace sv
