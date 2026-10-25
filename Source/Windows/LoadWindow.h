#pragma once

#include "../Audio/AudioEngine.h"
#include "../Audio/SignalPlayer.h"
#include "../Dsp/Types.h"
#include "../UI/Plot.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** Loads an audio file (WAV/AIFF/FLAC/MP3...), downmixes to mono, resamples to
    the device rate and visualises the waveform with span selection and
    playback. The selected fragment (or the whole file) can be opened in an
    AnalysisWindow.
*/
class LoadWindow final : public juce::DocumentWindow,
                         private juce::Timer
{
public:
    LoadWindow (AudioEngine& engine);
    ~LoadWindow() override;

    void closeButtonPressed() override;
    void resized() override;

private:
    AudioEngine& engine;
    SignalPlayer player;
    juce::Component content;
    Plot plot;
    juce::TextButton openButton { "Open Audio File" };
    juce::TextButton loadButton { "Load to Control Window" };
    juce::TextButton stopButton { "Stop Audio" };
    juce::TextButton helpButton { "Help" };
    juce::Label statusLabel;

    juce::AudioFormatManager formatManager;
    juce::File lastDirectory;

    sv::Signal loaded;
    bool hasSpan = false;
    double spanStartSeconds = 0.0, spanEndSeconds = 0.0;

    void openFile();
    void loadFile (const juce::File& file);
    void loadToControlWindow();
    void updatePlot();
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoadWindow)
};
} // namespace sv
