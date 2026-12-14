#pragma once

#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace sv
{
/** Simple interactive plot widget with cached rendering.

    - line series (data coordinates, decimated at draw time for speed),
    - a single spectrogram image (rows/cols + time/frequency edges),
    - linear or logarithmic axes,
    - grid lines, tick labels, title/axis labels,
    - mouse wheel zoom on the x axis, drag pan, double-click reset,
    - optional span selection (drag with left button) and click callbacks,
    - a playback cursor line and a highlighted region.

    This replaces the matplotlib canvases of the original Python code. Static
    content is re-rasterised only when it changes; interaction just repaints
    from the cached path/image, which is dramatically cheaper than the
    full redraws matplotlib performed at 30-50 FPS.
*/
class Plot final : public juce::Component
{
public:
    struct LineSeries
    {
        std::vector<double> x;
        std::vector<double> y;
        juce::Colour colour = juce::Colours::blue;
        float width = 1.5f;
        /** Envelope (min/max per pixel) is correct for waveforms; spectra
            should draw the peak line only (envelope filling makes a spectrum
            look like a solid band). */
        bool envelope = true;
        /** Toggleable visibility (used by checkboxes, e.g. show/hide the
            filtered signal); the series stays in place so toggling is cheap. */
        bool visible = true;

        /** Display name for the legend drawn under the plot. A non-empty name
            adds a checkable legend entry (colour swatch + text); clicking it
            toggles the line's visibility. */
        juce::String name;
    };

    /** A text label anchored at a data x position (drawn near the top of the
        plot, rotated), e.g. instrument tuning note names. */
    struct MarkerLabel
    {
        double x = 0.0;
        juce::String text;
        juce::Colour colour = juce::Colours::orange;
        double yOffset = 0.0; // pixels down from the top of the plot area
    };

    Plot();

    // ---- content ----------------------------------------------------------
    void clear();

    void addLine (LineSeries series);
    LineSeries& addLine();
    size_t numLines() const noexcept { return lines.size(); }
    LineSeries& getLine (size_t i) { return lines[i]; }
    void setLine (size_t i, LineSeries series);
    void removeLine (size_t i);

    /** Sets the spectrogram content. dbValues is row-major (numRows x numCols).
        The rows are mapped to pixel rows through the current y-axis mapping
        (so log-frequency scales are handled correctly). When melAxis is true
        the y coordinate stays Hz but is warped through the mel scale, so mel
        bands are drawn equally spaced like librosa specshow(y_axis='mel'). */
    void setSpectrogram (const std::vector<float>& dbValues, int numRows, int numCols,
                         const std::vector<double>& timeEdges,
                         const std::vector<double>& freqEdges,
                         double dbMin = -80.0, double dbMax = 0.0,
                         bool melAxis = false);

    // ---- ranges & axis style ---------------------------------------------
    void setXRange (double xMin, double xMax);
    void setYRange (double yMin, double yMax);
    void setXRangesFor (double xMin, double xMax);   // stores as the "home" zoom
    void setYRangesFor (double yMin, double yMax);
    void resetZoom();

    void setXLog (bool log) { xLog = log; repaint(); }
    void setYLog (bool log) { yLog = log; repaint(); }

    void setAxisLabels (juce::String xLabel, juce::String yLabel);
    void setTitle (juce::String title);

    // ---- markers & interaction --------------------------------------------
    void setCursor (double x);                       // vertical cursor line (in data units)
    void clearCursor();                              // removes the cursor line
    void setHighlightRegion (double x0, double x1);  // vertical span highlight
    void clearHighlight();
    void setWindowRegion (double x0, double x1);     // analysis-window extent (grey band)
    void clearWindowRegion();

    /** Replaces the marker labels (drawn at the top of the plot, at their x
        data position). */
    void setMarkerLabels (std::vector<MarkerLabel> labels);

    void setSpanSelectionEnabled (bool enabled) { spanEnabled = enabled; }

    /** Called on a simple click: (x, y) in data coordinates. */
    std::function<void (double x, double y)> onClick;

    /** Called when a span is selected with the mouse: (x0, x1). */
    std::function<void (double x0, double x1)> onSpanSelected;

    /** Hover coordinate readout (formatted by the owner). */
    std::function<juce::String (double x, double y)> onHoverText;

    /** Called when a legend checkbox is toggled: (line name, new visibility).
        Lets the owner keep per-line choices across replots. */
    std::function<void (const juce::String& name, bool visible)> onLegendToggle;

    // ---- transforms -------------------------------------------------------
    double dataToPxX (double x) const;
    double dataToPxY (double y) const;
    double pxToDataX (double x) const;
    double pxToDataY (double y) const;

    juce::Rectangle<double> getDataBounds() const { return { xMin, yMin, xMax - xMin, yMax - yMin }; }

    // ---- painting & interaction -------------------------------------------
    void paint (juce::Graphics& g) override;
    void resized() override;

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    void panX (double fractionOfWidth);
    double yToFraction (double y) const;   // y (data units, Hz) -> [0,1] along the axis
    double fractionToY (double t) const;   // inverse of yToFraction

private:
    // content
    std::vector<LineSeries> lines;
    juce::Image spectrogramImage;
    bool hasSpectrogram = false;
    juce::Rectangle<double> specDataRect; // data coords of the image (for painting)
    double specDbMin = -80.0, specDbMax = 0.0; // dB range of the colour map

    // Spectrogram source data, kept so the image can be re-rasterised when the
    // view is zoomed/panned (the zoom then genuinely zooms into the data).
    std::vector<float> specDbValues;
    int specNumRows = 0, specNumCols = 0;
    std::vector<double> specTimeEdges, specFreqEdges;
    bool specMelAxis = false;   // mel spectrogram: warp the y axis through the mel scale
    bool specDirty = false;

    // ranges (current = zoomed, home = reset)
    double xMin = 0.0, xMax = 1.0, yMin = -1.0, yMax = 1.0;
    double homeXMin = 0.0, homeXMax = 1.0, homeYMin = -1.0, homeYMax = 1.0;
    bool xLog = false, yLog = false;

    // markers
    double cursorX = -std::numeric_limits<double>::infinity();
    bool hasCursor = false;
    double highlightX0 = 0.0, highlightX1 = 0.0;
    bool hasHighlight = false;
    double windowX0 = 0.0, windowX1 = 0.0;
    bool hasWindowRegion = false;
    std::vector<MarkerLabel> markerLabels;

    bool homeSet = false; // whether the home ranges were set via setXRangesFor

    // interaction state
    bool spanEnabled = true;
    bool selecting = false;
    double selectStartX = 0.0, selectCurX = 0.0;
    bool panning = false;
    int panStartX = 0, panStartY = 0;
    double panXMin = 0.0, panXMax = 0.0, panYMin = 0.0, panYMax = 0.0;

    juce::String xLabel, yLabel, title;
    double hoverX = 0.0, hoverY = 0.0;
    bool hoverActive = false;

    juce::Rectangle<int> plotArea;
    int leftMargin = 64, rightMargin = 20, topMargin = 28, bottomMargin = 40;

    // Width reserved to the right of the plot area for the spectrogram colour
    // bar (bar + gap + dB labels). Keeping it outside the plot area means the
    // x axis ends exactly where the data ends.
    static constexpr int colorbarReserveWidth = 58;

    // Legend (checkable line entries under the plot): entry hit rects
    // recomputed in paint() and hit-tested by mouseDown.
    std::vector<juce::Rectangle<int>> legendRects;

    int legendHeight() const;                  // 0 when no line has a name
    void drawLegend (juce::Graphics& g);
    void toggleLegendLine (size_t legendIndex);

    void updatePlotArea();
    void drawColorbar (juce::Graphics& g);
    void buildSpectrogramImage (const std::vector<float>& dbValues, int numRows, int numCols,
                                const std::vector<double>& timeEdges,
                                const std::vector<double>& freqEdges,
                                double dbMin, double dbMax);
    void drawAxes (juce::Graphics& g);
    void drawLineSeries (juce::Graphics& g);
    void drawMarkers (juce::Graphics& g);
    static std::vector<double> niceTicks (double lo, double hi, int maxTicks, bool logarithmic);
};
} // namespace sv
