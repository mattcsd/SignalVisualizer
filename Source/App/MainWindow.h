#pragma once

#include "../Audio/AudioEngine.h"
#include "../UI/HelpWindow.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <memory>

namespace sv
{
/** Dark look for the in-window menu bar (matches the original Python styling:
    #2c3e50 background, #3498db highlight, white text). */
class MainMenuLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MainMenuLookAndFeel()
    {
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff34495e));
        setColour (juce::PopupMenu::textColourId, juce::Colours::white);
        setColour (juce::PopupMenu::headerTextColourId, juce::Colours::white);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3498db));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }

    void drawMenuBarBackground (juce::Graphics& g, int width, int height, bool, juce::MenuBarComponent&) override
    {
        juce::ignoreUnused (width, height);
        g.fillAll (juce::Colour (0xff2c3e50));
    }

    void drawMenuBarItem (juce::Graphics& g, int width, int height, int, const juce::String& itemText,
                          bool isMouseOverItem, bool isMenuOpen, bool, juce::MenuBarComponent&) override
    {
        if (isMouseOverItem || isMenuOpen)
            g.fillAll (juce::Colour (0xff3498db));

        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions().withHeight (15.0f)));
        g.drawFittedText (itemText, juce::Rectangle<int> (10, 0, width - 20, height),
                          juce::Justification::centredLeft, 1);
    }
};

/** Application shell: menu bar, page content and window management
    (port of main.py's Start class, with the window-management bugs fixed -
    every analysis window is tracked centrally, whatever module created it).
*/
class MainWindow final : public juce::DocumentWindow,
                         private juce::MenuBarModel
{
public:
    MainWindow (AudioEngine& engine);
    ~MainWindow() override;

    void closeButtonPressed() override;
    void resized() override;

    /** Opens a new analysis window and tracks it in the "Open windows" menu. */
    void trackWindow (juce::DocumentWindow* window);

    /** Shows one of the application pages inside the main window. */
    void showPage (juce::Component* page);

    void showHelp (int topic);

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int menuIndex, const juce::String& menuName) override;
    void menuItemSelected (int menuItemID, int topLevelMenuIndex) override;

private:
    AudioEngine& engine;
    juce::Component content;
    MainMenuLookAndFeel menuLookAndFeel;
    std::unique_ptr<juce::MenuBarComponent> menuBar;
    juce::Component* currentPage = nullptr;
    std::unique_ptr<juce::Component> startPage;

    HelpWindow helpWindow;
    std::unique_ptr<juce::PropertiesFile> properties;

    // Tracked (analysis) windows + the menu indices they occupy.
    struct TrackedWindow
    {
        juce::Component::SafePointer<juce::DocumentWindow> window;
        juce::String title;
    };
    std::vector<TrackedWindow> trackedWindows;

    // The two window-list submenus are rebuilt on demand.
    enum { MenuSignalVisualizer = 0, MenuGenerate, MenuInput, MenuTuner, MenuExamples, MenuOpenWindows, MenuHelp };

    void buildStartPage();
    void pruneTrackedWindows();
    void showWelcomeIfFirstRun();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
};
} // namespace sv
