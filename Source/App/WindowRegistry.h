#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include <functional>

namespace sv
{
/** Central registration point for analysis windows.

    The original Python code scattered window tracking across the modules
    (and only tracked windows created by Load/Record - generator-created
    windows never appeared in the navigation menu). Here every AnalysisWindow
    registers itself through this hook, and the main window installs the
    callback, so the "Open windows" menu is always complete.
*/
class WindowRegistry
{
public:
    /** Installed by MainWindow; called by every newly created AnalysisWindow. */
    static std::function<void (juce::DocumentWindow*)> registrar;
};
} // namespace sv
