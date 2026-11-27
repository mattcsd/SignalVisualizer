#pragma once

#include "../Audio/AudioEngine.h"
#include "../Audio/SignalPlayer.h"
#include "../Dsp/Types.h"
#include "../UI/Plot.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** Multi-panel analysis of the demo recordings (port of the "Cretan Lute"
    examples module): waveform, amplitude envelope, spectrogram and a
    real-time FFT that follows playback, with educational explanations for
    each recording.
*/
class ExamplesWindow final : public juce::DocumentWindow,
                             private juce::Timer
{
public:
    ExamplesWindow (AudioEngine& engine);
    ~ExamplesWindow() override;

    void closeButtonPressed() override;
    void resized() override;

private:
    AudioEngine& engine;
    SignalPlayer player;
    juce::Component content;
    Plot wavePlot;
    Plot envelopePlot;
    Plot spectrogramPlot;
    Plot fftPlot;

    juce::ComboBox fileCombo;
    juce::TextButton playButton { "Play" };
    juce::TextButton stopButton { "Stop" };
    juce::TextButton replotButton { "Replot" };
    juce::TextButton infoButton { "Info" };
    juce::Slider maxFreqSlider;
    juce::Slider windowSizeSlider;
    juce::Slider hopSizeSlider;
    juce::Label maxFreqLabel;
    juce::Label windowSizeLabel;
    juce::Label hopSizeLabel;
    juce::Label statusLabel;

    juce::File recordingsDir;
    sv::Signal loaded;
    std::vector<float> fftWindow; // blackman-harris cache

    static constexpr int fftSize = 16384;

    void findRecordingsDirectory();
    void loadSelectedFile();
    void plotAll();
    void timerCallback() override;
    void showInfo();
    void updateFftAt (double positionSeconds);

    double playbackStartWallSeconds = 0.0;
    double playbackStartPosSeconds = 0.0;
    double lastAudioPos = -1.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExamplesWindow)
};
} // namespace sv
