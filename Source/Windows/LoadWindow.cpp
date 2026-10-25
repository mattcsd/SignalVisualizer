#include "LoadWindow.h"

#include "../Dsp/Resample.h"
#include "../UI/AnalysisWindow.h"

namespace sv
{
namespace
{
juce::File defaultLibraryDirectory()
{
    // Prefer the project's Resources folder (walk up from the executable and
    // the working directory; the .app inside build/ can be several levels
    // below the project root).
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

    auto firstResourcesDir = [] (juce::File dir) {
        for (int up = 0; up < 8; ++up)
        {
            const auto candidate = dir.getChildFile ("Resources");
            if (candidate.isDirectory())
                return candidate;
            dir = dir.getParentDirectory();
        }
        return juce::File();
    };

    if (auto c = firstResourcesDir (exe.getParentDirectory()); c != juce::File())
        return c;
    if (auto c = firstResourcesDir (juce::File::getCurrentWorkingDirectory()); c != juce::File())
        return c;

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory);
}
} // namespace

LoadWindow::LoadWindow (AudioEngine& audioEngine)
    : juce::DocumentWindow ("Load audio file", juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (900, 680);
    setUsingNativeTitleBar (true);

    formatManager.registerBasicFormats();

    content.addAndMakeVisible (plot);
    content.addAndMakeVisible (openButton);
    content.addAndMakeVisible (loadButton);
    content.addAndMakeVisible (stopButton);
    content.addAndMakeVisible (helpButton);
    content.addAndMakeVisible (statusLabel);

    openButton.onClick = [this] { openFile(); };
    loadButton.onClick = [this] { loadToControlWindow(); };
    stopButton.onClick = [this] {
        if (player.isPlaying())
        {
            player.stopWithFade();
            startTimerHz (30); // timerCallback stops the engine once the fade ends
            return;
        }
        engine.stop (&player);
        stopTimer();
    };
    helpButton.onClick = [this] {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Load audio file",
                                                "1. Click 'Open Audio File' and choose a WAV, AIFF, FLAC or MP3 file.\n"
                                                "2. Drag over the waveform to select and listen to a fragment.\n"
                                                "3. Click 'Load to Control Window' to analyse the selection\n"
                                                "   (or the whole file when nothing is selected).");
    };

    lastDirectory = defaultLibraryDirectory();

    plot.setSpanSelectionEnabled (true);
    plot.onSpanSelected = [this] (double x0, double x1) {
        if (loaded.isEmpty())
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

    statusLabel.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
    statusLabel.setJustificationType (juce::Justification::centred);
}

LoadWindow::~LoadWindow()
{
    engine.stop (&player);
    player.stop();
}

void LoadWindow::closeButtonPressed()
{
    delete this;
}

void LoadWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds().reduced (8);
    auto controls = area.removeFromTop (44);
    openButton.setBounds (controls.removeFromLeft (200));
    loadButton.setBounds (controls.removeFromLeft (200));
    stopButton.setBounds (controls.removeFromLeft (120));
    helpButton.setBounds (controls.removeFromLeft (70));
    statusLabel.setBounds (controls);
    plot.setBounds (area);
}

void LoadWindow::openFile()
{
    auto* chooser = new juce::FileChooser ("Open Audio File", lastDirectory,
                                           "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
    juce::Component::SafePointer<LoadWindow> safeThis (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safeThis, chooser] (const juce::FileChooser& fc) {
                              std::unique_ptr<juce::FileChooser> deleter (chooser);
                              if (auto* self = safeThis.getComponent())
                                  self->loadFile (fc.getResult());
                          });
}

void LoadWindow::loadFile (const juce::File& file)
{
    if (file == juce::File())
        return;

    lastDirectory = file.getParentDirectory();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Could not load file",
                                                "The selected file is not a supported audio format.");
        return;
    }

    const int numSamples = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), numSamples);
    if (! reader->read (buffer.getArrayOfWritePointers(), static_cast<int> (reader->numChannels),
                        0, numSamples))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Could not load file", "Failed to read the audio data.");
        return;
    }

    const double targetRate = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
                                  ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
                                  : 44100.0;

    // Downmix to mono (average of channels, scaled to preserve peak level).
    sv::Signal mono;
    mono.sampleRate = reader->sampleRate;
    mono.samples.resize (static_cast<size_t> (numSamples));
    for (int i = 0; i < numSamples; ++i)
    {
        float acc = 0.0f;
        for (int ch = 0; ch < static_cast<int> (reader->numChannels); ++ch)
            acc += buffer.getReadPointer (ch)[i];
        mono.samples[static_cast<size_t> (i)] = acc / static_cast<float> (reader->numChannels);
    }

    loaded = resample (mono, targetRate);
    hasSpan = false;
    player.setSignal (std::make_shared<const Signal> (loaded));

    updatePlot();
    statusLabel.setText ("Loaded: " + file.getFileName() + " (" + juce::String (reader->numChannels)
                             + "ch, " + juce::String (loaded.sampleRate, 0) + " Hz)",
                         juce::dontSendNotification);
}

void LoadWindow::timerCallback()
{
    // Called while a stop-fade is in flight: finish the teardown once the
    // playback has actually ended.
    if (! player.isPlaying())
    {
        stopTimer();
        engine.stop (&player);
    }
}

void LoadWindow::updatePlot()
{    if (loaded.isEmpty())
        return;

    const size_t n = loaded.samples.size();
    Plot::LineSeries wave;
    wave.x.resize (n);
    wave.y.resize (n);
    for (size_t i = 0; i < n; ++i)
    {
        wave.x[i] = static_cast<double> (i) / loaded.sampleRate;
        wave.y[i] = loaded.samples[i];
    }

    plot.clear();
    plot.setXRangesFor (0.0, loaded.durationSeconds());
    float peak = 0.0f;
    for (float v : loaded.samples)
        peak = std::max (peak, std::abs (v));
    plot.setYRangesFor (-std::max (1.0f, peak * 1.1f), std::max (1.0f, peak * 1.1f));
    plot.setAxisLabels ("Time (s)", "Amplitude");
    plot.setTitle ("Waveform");
    plot.addLine (std::move (wave));
    plot.onHoverText = [] (double x, double y) {
        return juce::String ("time = ") + juce::String (x, 2) + " s, amplitude = " + juce::String (y, 3);
    };
}

void LoadWindow::loadToControlWindow()
{
    if (loaded.isEmpty())
        return;

    sv::Signal toLoad = loaded;
    juce::String title = "Audio";

    if (hasSpan)
    {
        int64_t start = static_cast<int64_t> (spanStartSeconds * loaded.sampleRate);
        int64_t end = static_cast<int64_t> (spanEndSeconds * loaded.sampleRate);
        start = juce::jlimit (int64_t (0), std::max<int64_t> (0, static_cast<int64_t> (loaded.samples.size()) - 1), start);
        end = juce::jlimit (start + 1, static_cast<int64_t> (loaded.samples.size()), end);

        toLoad.samples.assign (loaded.samples.begin() + static_cast<ptrdiff_t> (start),
                               loaded.samples.begin() + static_cast<ptrdiff_t> (end));
        title = juce::String::formatted ("Audio %05.2fs-%05.2fs", spanStartSeconds, spanEndSeconds);
    }

    new AnalysisWindow (title, std::move (toLoad), engine);
}
} // namespace sv
