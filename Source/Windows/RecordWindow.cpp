#include "RecordWindow.h"

#include "../UI/AnalysisWindow.h"

namespace sv
{
RecordWindow::RecordWindow (AudioEngine& audioEngine)
    : juce::DocumentWindow ("Record audio", juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (900, 680);
    setUsingNativeTitleBar (true);

    content.addAndMakeVisible (plot);
    content.addAndMakeVisible (recordButton);
    content.addAndMakeVisible (stopButton);
    content.addAndMakeVisible (loadButton);
    content.addAndMakeVisible (helpButton);
    content.addAndMakeVisible (timeLabel);
    content.addAndMakeVisible (maxTimeSlider);

    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffff4444));
    recordButton.onClick = [this] { startRecording(); };
    stopButton.setEnabled (false);
    stopButton.onClick = [this] { stopRecording(); };
    loadButton.setEnabled (false);
    loadButton.onClick = [this] { loadToControlWindow(); };
    helpButton.onClick = [this] {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Record audio",
                                                "1. Click Record to capture audio from your microphone\n"
                                                "   (up to the selected maximum duration).\n"
                                                "2. Click Stop when finished.\n"
                                                "3. Drag over the waveform to select and listen to a fragment.\n"
                                                "4. Click 'Load to Control Window' to analyse it.");
    };

    timeLabel.setText ("00:00", juce::dontSendNotification);
    timeLabel.setJustificationType (juce::Justification::centred);
    timeLabel.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));

    maxTimeSlider.setRange (1.0, 600.0, 1.0);
    maxTimeSlider.setValue (30.0);
    maxTimeSlider.setTextValueSuffix (" s");

    plot.setSpanSelectionEnabled (true);
    plot.onSpanSelected = [this] (double x0, double x1) {
        if (recording == nullptr)
            return;
        spanStartSeconds = x0;
        spanEndSeconds = x1;
        hasSpan = true;
        plot.setHighlightRegion (x0, x1);
        player.playAt (x0);
        if (! engine.start (&player, false))
            player.stop();
    };

    setContentNonOwned (&content, true);
}

RecordWindow::~RecordWindow()
{
    stopTimer();
    recorder.stopRecording();
    engine.stop (&recorder);
    engine.stop (&player);
}

void RecordWindow::closeButtonPressed()
{
    delete this;
}

void RecordWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);
    auto controls = area.removeFromTop (44);
    recordButton.setBounds (controls.removeFromLeft (120));
    stopButton.setBounds (controls.removeFromLeft (120));
    loadButton.setBounds (controls.removeFromLeft (200));
    helpButton.setBounds (controls.removeFromLeft (70));
    maxTimeSlider.setBounds (controls.removeFromRight (140));
    timeLabel.setBounds (controls);
    plot.setBounds (area);
}

void RecordWindow::startRecording()
{
    const double fs = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                          ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                          : 44100.0;

    recorder.startRecording (fs, maxTimeSlider.getValue());
    if (! engine.start (&recorder, true))
    {
        recorder.stopRecording();
        return;
    }

    recordButton.setEnabled (false);
    stopButton.setEnabled (true);
    loadButton.setEnabled (false);
    recording = nullptr;
    hasSpan = false;
    plot.clear();

    startTimerHz (5);
}

void RecordWindow::stopRecording()
{
    recorder.stopRecording();
    engine.stop (&recorder);
    stopTimer();

    recording = recorder.getSignal();

    recordButton.setEnabled (true);
    stopButton.setEnabled (false);
    loadButton.setEnabled (recording != nullptr && ! recording->samples.empty());
    timeLabel.setText ("00:00", juce::dontSendNotification);

    player.setSignal (recording);
    updatePlot();
}

void RecordWindow::timerCallback()
{
    timeLabel.setText (juce::String::formatted ("%02d:%02d",
                                                static_cast<int> (recorder.getRecordedSeconds()) / 60,
                                                static_cast<int> (recorder.getRecordedSeconds()) % 60),
                       juce::dontSendNotification);
}

void RecordWindow::updatePlot()
{
    if (recording == nullptr || recording->samples.empty())
        return;

    const size_t n = recording->samples.size();
    Plot::LineSeries wave;
    wave.x.resize (n);
    wave.y.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        wave.x[i] = static_cast<double> (i) / recording->sampleRate;
        wave.y[i] = recording->samples[i];
    }

    plot.clear();
    plot.setXRangesFor (0.0, recording->durationSeconds());
    float peak = 0.0f;
    for (float v : recording->samples)
        peak = std::max (peak, std::abs (v));
    plot.setYRangesFor (-std::max (1.0f, peak * 1.1f), std::max (1.0f, peak * 1.1f));
    plot.setAxisLabels ("Time (s)", "Amplitude");
    plot.setTitle ("Recording");
    plot.addLine (std::move (wave));
    plot.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };
}

void RecordWindow::loadToControlWindow()
{
    if (recording == nullptr || recording->samples.empty())
        return;

    sv::Signal toLoad = *recording;
    juce::String title = "Recording";

    if (hasSpan)
    {
        int64_t start = static_cast<int64_t> (spanStartSeconds * recording->sampleRate);
        int64_t end = static_cast<int64_t> (spanEndSeconds * recording->sampleRate);
        start = juce::jlimit (int64_t (0), std::max<int64_t> (0, static_cast<int64_t> (recording->samples.size()) - 1), start);
        end = juce::jlimit (start + 1, static_cast<int64_t> (recording->samples.size()), end);

        toLoad.samples.assign (recording->samples.begin() + static_cast<ptrdiff_t> (start),
                               recording->samples.begin() + static_cast<ptrdiff_t> (end));
        title = juce::String::formatted ("Recording %05.2fs-%05.2fs", spanStartSeconds, spanEndSeconds);
    }

    new AnalysisWindow (title, std::move (toLoad), engine);
}
} // namespace sv
