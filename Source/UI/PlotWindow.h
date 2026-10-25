#pragma once

#include "Plot.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace sv
{
/** A top-level window containing a single Plot.

    This restores the original application's architecture: every plot lives in
    its own window (like the matplotlib figure dialogs), while the analysis
    window keeps only the parameters. Closing the window hides it; it is
    deleted when the owning AnalysisWindow re-plots or closes.
*/
class PlotWindow final : public juce::DocumentWindow
{
public:
    PlotWindow (juce::String title, juce::String xLabel, juce::String yLabel)
        : juce::DocumentWindow (std::move (title), juce::Colour (0xff2c3e50),
                                juce::DocumentWindow::allButtons, false)
    {
        setResizable (true, true);
        setUsingNativeTitleBar (true);

        plot.setAxisLabels (std::move (xLabel), std::move (yLabel));
        plot.setSpanSelectionEnabled (false);

        // Give the content its size before attaching: with the native title
        // bar the window adopts the content's size, and attaching a 0x0
        // component collapsed the window to nothing.
        plot.setSize (720, 400);
        setContentNonOwned (&plot, true);
    }

    void closeButtonPressed() override
    {
        setVisible (false); // hidden, not deleted (owned by the analysis window)
    }

    Plot plot;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlotWindow)
};
} // namespace sv
