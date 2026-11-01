#pragma once

#include "../Audio/AudioEngine.h"
#include "../Audio/LiveSpectrumSource.h"
#include "../UI/Plot.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** Real-time microphone FFT display with instrument tuning markers
    (port of the FFT tuner module).

    The audio callback fills a FIFO; a 20 ms UI timer pulls the newest chunk,
    computes the FFT and repaints. Plot content is cached, so repainting only
    updates the two line series - much cheaper than the original's full
    matplotlib redraw at 50 FPS.
*/
class TunerWindow final : public juce::DocumentWindow,
                          private juce::Timer,
                          public juce::KeyListener
{
public:
    TunerWindow (AudioEngine& engine);
    ~TunerWindow() override;

    void closeButtonPressed() override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key, juce::Component* origin) override;

private:
    static constexpr int chunkSize = 8192;

    AudioEngine& engine;
    LiveSpectrumSource source;
    juce::Component content;
    Plot waveformPlot;
    Plot spectrumPlot;

    juce::ComboBox deviceCombo;
    juce::ComboBox instrumentCombo;
    juce::Slider gainSlider;
    juce::Slider offsetSlider;
    juce::Slider minFreqSlider;
    juce::Slider maxFreqSlider;
    juce::Label gainLabel;
    juce::Label offsetLabel;
    juce::Label minFreqLabel;
    juce::Label maxFreqLabel;
    juce::ToggleButton linearFreqButton;
    juce::ToggleButton freezeButton;
    juce::TextButton resetButton;
    juce::Label statusLabel;

    std::vector<float> chunk;
    std::vector<float> frozenWave, frozenDb, frozenFreqs;

    // Last-applied axis settings: the ranges are only pushed to the plot when
    // they change, so the 50 Hz refresh does not keep resetting the user's
    // zoom/pan on the spectrum.
    bool lastLinearFreq = false;
    double lastMinF = -1.0, lastMaxF = -1.0;
    double lastOffsetValue = -999.0;

    struct Instrument
    {
        const char* name;
        std::vector<float> frequencies;
        std::vector<juce::String> labels;
    };
    std::vector<Instrument> instruments;

    struct DeviceEntry
    {
        juce::String typeName;
        juce::String deviceName;
    };
    std::vector<DeviceEntry> devices;

    void timerCallback() override;
    void updateSpectrum();
    void populateDevices();
    void updateMarkers();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TunerWindow)
};
} // namespace sv
