#pragma once

#include "../Audio/AudioEngine.h"
#include "../Audio/Recorder.h"
#include "../Audio/SignalPlayer.h"
#include "../Dsp/Types.h"
#include "../UI/Plot.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** Records audio from the microphone into memory, shows the waveform, allows
    span selection with playback, and loads the recording (or a fragment) into
    an AnalysisWindow.
*/
class RecordWindow final : public juce::DocumentWindow,
                           private juce::Timer
{
public:
    RecordWindow (AudioEngine& engine);
    ~RecordWindow() override;

    void closeButtonPressed() override;
    void resized() override;

private:
    AudioEngine& engine;
    Recorder recorder;
    SignalPlayer player;
    juce::Component content;
    Plot plot;
    juce::TextButton recordButton { "Record" };
    juce::TextButton stopButton { "Stop" };
    juce::TextButton loadButton { "Load to Control Window" };
    juce::TextButton helpButton { "Help" };
    juce::Label timeLabel;
    juce::Slider maxTimeSlider;

    std::shared_ptr<const Signal> recording;
    bool hasSpan = false;
    double spanStartSeconds = 0.0, spanEndSeconds = 0.0;

    void startRecording();
    void stopRecording();
    void loadToControlWindow();
    void updatePlot();
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecordWindow)
};
} // namespace sv
