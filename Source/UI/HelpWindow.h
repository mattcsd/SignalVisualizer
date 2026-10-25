#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <memory>

namespace sv
{
/** Context-sensitive help window with a topic list and an embedded browser.
    Replaces the QWebEngineView-based help of the Python version; content is
    inline HTML so the app is fully self-contained.

    The web view is created lazily when the window is first shown: creating a
    WKWebView during application startup is heavy and was observed to crash on
    some macOS versions.
*/
class HelpWindow final : public juce::DocumentWindow,
                         private juce::ListBoxModel
{
public:
    HelpWindow();
    ~HelpWindow() override;

    void closeButtonPressed() override;
    void resized() override;

    /** Shows the window with the given topic selected (1-based). */
    void showTopic (int topic);

    static const juce::StringArray& topicNames();
    static juce::String topicHtml (int topic);

private:
    juce::Component content;
    juce::ListBox topicList;
    std::unique_ptr<juce::WebBrowserComponent> browser;
    int selectedTopic = 1;

    void ensureBrowser();
    void loadPage (const juce::String& html);

    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged (int lastRowSelected) override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HelpWindow)
};
} // namespace sv
