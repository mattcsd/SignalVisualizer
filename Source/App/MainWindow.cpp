#include "MainWindow.h"
#include "WindowRegistry.h"

#include "../Dsp/Types.h"
#include "../UI/AnalysisWindow.h"
#include "../Windows/ExamplesWindow.h"
#include "../Windows/GeneratorWindows.h"
#include "../Windows/LoadWindow.h"
#include "../Windows/RecordWindow.h"
#include "../Windows/TunerWindow.h"

namespace sv
{
namespace
{
class StartPage : public juce::Component
{
public:
    StartPage()
    {
        title.setFont (juce::Font (juce::FontOptions (28.0f, juce::Font::bold)));
        title.setJustificationType (juce::Justification::centred);
        addAndMakeVisible (title);

        intro.setFont (juce::Font (juce::FontOptions{}.withHeight (15.0f)));
        intro.setJustificationType (juce::Justification::centred);
        intro.setColour (juce::Label::textColourId, juce::Colours::darkgrey);
        addAndMakeVisible (intro);

        credits.setFont (juce::Font (juce::FontOptions{}.withHeight (13.0f)));
        credits.setJustificationType (juce::Justification::centred);
        credits.setColour (juce::Label::textColourId, juce::Colours::grey);
        addAndMakeVisible (credits);
    }

    void resized() override
    {
        title.setBounds (getLocalBounds().withHeight (60));
        intro.setBounds (getLocalBounds().withTrimmedTop (90).withHeight (120));
        credits.setBounds (getLocalBounds().withTrimmedTop (240));
    }

    juce::Label title { {}, "Signal Visualizer" };
    juce::Label intro { {},
                        "Introducing signal processing concepts into musical education.\n\n"
                        "Generate signals, load or record sounds, and analyse them with "
                        "waveforms, Fourier transforms, spectrograms, pitch tracking and filtering.\n"
                        "Use the menu bar at the top of this window to get started." };
    juce::Label credits { {},
                          "A collaboration between University of the Basque Country (UPV/EHU)\n"
                          "and Musikene, Higher School of Music of the Basque Country.\n\n"
                          "Project leaders: Inma Hernáez Rioja, José María Bretos\n"
                          "Developers: Matteo Tsikalakis Reeder, Leire Varela Aranguren,\n"
                          "Valentin Lurier, Eder del Blanco Sierra, Mikel Díez García\n"
                          "Icon and logo: Sergio Santamaría Martínez\n\n"
                          "HiTZ Basque Center for Language Technologies - Aholab Signal Processing Laboratory (UPV/EHU)." };
};
} // namespace

MainWindow::MainWindow (AudioEngine& audioEngine)
    : juce::DocumentWindow ("Signal Visualizer", juce::Colour (0xff2c3e50),
                            juce::DocumentWindow::allButtons, true),
      engine (audioEngine)
{
    setResizable (true, true);
    setSize (1000, 700);
    setUsingNativeTitleBar (true);

    // In-window menu bar - like the original Python application, the menus are
    // rendered inside the window. (The native macOS system menu bar is not
    // used: JUCE's MenuBarModel + NSMenu bridge has been observed to crash
    // intermittently in CoreFoundation on recent macOS versions.)
    menuBar.reset (new juce::MenuBarComponent (static_cast<juce::MenuBarModel*> (this)));
    menuBar->setLookAndFeel (&menuLookAndFeel);
    content.addAndMakeVisible (menuBar.get());

    WindowRegistry::registrar = [this] (juce::DocumentWindow* window) { trackWindow (window); };

    buildStartPage();
    content.addAndMakeVisible (startPage.get());
    setContentNonOwned (&content, true);

    showWelcomeIfFirstRun();
}

MainWindow::~MainWindow()
{
    WindowRegistry::registrar = nullptr;
}

void MainWindow::closeButtonPressed()
{
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
}

void MainWindow::resized()
{
    content.setBounds (getLocalBounds());
    auto area = content.getLocalBounds();

    if (menuBar != nullptr)
        menuBar->setBounds (area.removeFromTop (30));

    if (currentPage != nullptr)
        currentPage->setBounds (area);
    if (startPage != nullptr)
        startPage->setBounds (area);
}

//==============================================================================
void MainWindow::buildStartPage()
{
    startPage = std::make_unique<StartPage>();
    currentPage = startPage.get();
}

void MainWindow::showWelcomeIfFirstRun()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "SignalVisualizer";
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;

    properties.reset (new juce::PropertiesFile (options));

    if (! properties->getBoolValue ("welcomeShown", false))
    {
        properties->setValue ("welcomeShown", true);
        properties->saveIfNeeded();

        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
            "Welcome to Signal Visualizer (Beta)",
            "Some notes:\n\n"
            "- The program's menus are at the top of the main window\n"
            "  (Generate, Input, Tuner, Examples, ...).\n"
            "- Drag over any waveform to select and listen to a fragment.\n"
            "- In the control window you can save the signal to CSV.\n"
            "- Generators use short durations by default so signals are easy to visualise; "
            "increase the duration to hear them clearly.");
    }
}

//==============================================================================
void MainWindow::showPage (juce::Component* page)
{
    if (page == nullptr)
    {
        // Show the start page.
        if (currentPage != startPage.get())
        {
            if (currentPage != nullptr)
                currentPage->setVisible (false);
            currentPage = startPage.get();
        }
        currentPage->setVisible (true);
        currentPage->setBounds (content.getLocalBounds());
        return;
    }

    // Pages are top-level windows (as the original's dialogs were); make sure
    // the window is on the desktop and bring it to the front.
    if (auto* window = dynamic_cast<juce::DocumentWindow*> (page))
    {
        if (! window->isOnDesktop())
            window->addToDesktop (juce::ComponentPeer::windowHasDropShadow);
        window->setVisible (true);
        window->toFront (true);
    }
}

void MainWindow::trackWindow (juce::DocumentWindow* window)
{
    if (window == nullptr)
        return;

    pruneTrackedWindows();
    trackedWindows.push_back ({ juce::Component::SafePointer<juce::DocumentWindow> (window), window->getName() });
}

void MainWindow::pruneTrackedWindows()
{
    trackedWindows.erase (std::remove_if (trackedWindows.begin(), trackedWindows.end(),
                                          [] (const TrackedWindow& w) { return w.window == nullptr; }),
                          trackedWindows.end());
}

void MainWindow::showHelp (int topic)
{
    helpWindow.showTopic (topic);
}

//==============================================================================
juce::StringArray MainWindow::getMenuBarNames()
{
    return { "Signal Visualizer", "Generate", "Input", "Tuner", "Examples", "Open windows", "Help" };
}

juce::PopupMenu MainWindow::getMenuForIndex (int menuIndex, const juce::String&)
{
    juce::PopupMenu menu;

    if (true)
    {
        switch (menuIndex)
        {
            case MenuSignalVisualizer:
                menu.addItem (101, "Info");
                menu.addSeparator();
                menu.addItem (199, "Exit");
                break;

            case MenuGenerate:
                menu.addItem (201, "Pure tone");
                menu.addItem (202, "Free addition of pure tones");
                menu.addItem (203, "Noise");
                menu.addSeparator();
                menu.addItem (204, "Square wave");
                menu.addItem (205, "Sawtooth wave");
                break;

            case MenuInput:
                menu.addItem (301, "Load audio file");
                menu.addItem (302, "Record audio");
                break;

            case MenuTuner:
                menu.addItem (401, "Live STFT (tuner)");
                break;

            case MenuExamples:
                menu.addItem (501, "Cretan Lute (beats, harmonics, eigenfrequencies)");
                break;

            case MenuOpenWindows:
            {
                pruneTrackedWindows();
                if (trackedWindows.empty())
                    menu.addItem (0, "(no windows open)", false);
                else
                {
                    for (size_t i = 0; i < trackedWindows.size(); ++i)
                    {
                        const juce::String title = juce::String (i + 1) + ". "
                            + (trackedWindows[i].window != nullptr ? trackedWindows[i].window->getName() : juce::String ("(closed)"));
                        menu.addItem (1000 + static_cast<int> (i), title, trackedWindows[i].window != nullptr);
                    }
                }
                break;
            }

            case MenuHelp:
                for (int t = 1; t <= HelpWindow::topicNames().size(); ++t)
                    menu.addItem (600 + t, HelpWindow::topicNames()[t - 1]);
                break;

            default:
                break;
        }
    }

    return menu;
}

void MainWindow::menuItemSelected (int menuItemID, int)
{
    if (menuItemID >= 600 && menuItemID < 700)
    {
        showHelp (menuItemID - 600);
        return;
    }

    if (menuItemID >= 1000)
    {
        pruneTrackedWindows();
        const int idx = menuItemID - 1000;
        if (idx >= 0 && idx < static_cast<int> (trackedWindows.size()))
        {
            // Analysis windows own plot windows: bring those along so the
            // whole "window group" appears on top, not just the controller.
            if (auto* window = trackedWindows[static_cast<size_t> (idx)].window.getComponent())
            {
                if (auto* analysis = dynamic_cast<AnalysisWindow*> (window))
                    analysis->bringAllToFront();
                else
                    window->toFront (true);
            }
        }
        return;
    }

    switch (menuItemID)
    {
        case 101:
            showPage (nullptr);
            break;

        case 199:
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
            break;

        case 201:
            showPage (new PureToneWindow (engine));
            break;

        case 202:
            showPage (new FreeAddWindow (engine));
            break;

        case 203:
            showPage (new NoiseWindow (engine));
            break;

        case 204:
            showPage (new SquareWindow (engine));
            break;

        case 205:
            showPage (new SawtoothWindow (engine));
            break;

        case 301:
            showPage (new LoadWindow (engine));
            break;

        case 302:
            showPage (new RecordWindow (engine));
            break;

        case 401:
            showPage (new TunerWindow (engine));
            break;

        case 501:
            showPage (new ExamplesWindow (engine));
            break;

        default:
            break;
    }
}
} // namespace sv
