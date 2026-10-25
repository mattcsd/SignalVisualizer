#include "MainWindow.h"

#include "../Audio/AudioEngine.h"

namespace sv
{
/** The JUCE application entry point for Signal Visualizer. */
class SignalVisualizerApplication final : public juce::JUCEApplication
{
public:
    SignalVisualizerApplication() = default;

    const juce::String getApplicationName() override { return "Signal Visualizer"; }
    const juce::String getApplicationVersion() override { return "1.0.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise (const juce::String&) override
    {
        // One audio engine for the whole application.
        audioEngine = std::make_unique<AudioEngine>();
        const auto error = audioEngine->initialise();
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "Audio device error", error);

        mainWindow = std::make_unique<MainWindow> (*audioEngine);
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        mainWindow.reset();
        audioEngine.reset();
    }

    void systemRequestedQuit() override
    {
        quit();
    }

private:
    std::unique_ptr<AudioEngine> audioEngine;
    std::unique_ptr<MainWindow> mainWindow;
};
} // namespace sv

START_JUCE_APPLICATION (sv::SignalVisualizerApplication)
