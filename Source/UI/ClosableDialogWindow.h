#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** DialogWindow with a working close button.

    DocumentWindow::closeButtonPressed() is empty by default, so a raw
    DialogWindow ignores the title-bar X. This subclass deletes itself on
    close (its owned content goes with it). */
struct ClosableDialogWindow final : juce::DialogWindow
{
    explicit ClosableDialogWindow (const juce::String& name)
        : juce::DialogWindow (name, juce::Colours::lightgrey, true, true)
    {
    }

    void closeButtonPressed() override
    {
        delete this;
    }
};
} // namespace sv
