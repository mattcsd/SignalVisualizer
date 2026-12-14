#include "Plot.h"
#include "MagmaLut.h"

#include "../Dsp/Spectrogram.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sv
{
//==============================================================================
// Viridis colour map lives in ViridisLut.h (official matplotlib data).

//==============================================================================
Plot::Plot()
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
}

void Plot::clear()
{
    lines.clear();
    spectrogramImage = juce::Image();
    hasSpectrogram = false;
    hasCursor = false;
    hasHighlight = false;
    hasWindowRegion = false;
    markerLabels.clear();
    repaint();
}

void Plot::addLine (LineSeries series)
{
    lines.push_back (std::move (series));
    repaint();
}

Plot::LineSeries& Plot::addLine()
{
    lines.emplace_back();
    return lines.back();
}

void Plot::setLine (size_t i, LineSeries series)
{
    if (i < lines.size())
        lines[i] = std::move (series);
    repaint();
}

void Plot::removeLine (size_t i)
{
    if (i < lines.size())
    {
        lines.erase (lines.begin() + static_cast<ptrdiff_t> (i));
        repaint();
    }
}

void Plot::setSpectrogram (const std::vector<float>& dbValues, int numRows, int numCols,
                           const std::vector<double>& timeEdges,
                           const std::vector<double>& freqEdges,
                           double dbMin, double dbMax,
                           bool melAxis)
{
    specDbValues = dbValues;
    specNumRows = numRows;
    specNumCols = numCols;
    specTimeEdges = timeEdges;
    specFreqEdges = freqEdges;
    specDbMin = dbMin;
    specDbMax = dbMax;
    specMelAxis = melAxis;
    hasSpectrogram = true; // set before the deferred build in paint()
    specDirty = true;
    repaint();
}

void Plot::setXRange (double x0, double x1)
{
    if (x1 <= x0)
        return;
    xMin = x0;
    xMax = x1;
    if (hasSpectrogram)
        specDirty = true;
    repaint();
}

void Plot::setYRange (double y0, double y1)
{
    if (y1 <= y0)
        return;
    yMin = y0;
    yMax = y1;
    if (hasSpectrogram)
        specDirty = true;
    repaint();
}

void Plot::setXRangesFor (double x0, double x1) { homeXMin = x0; homeXMax = x1; homeSet = true; setXRange (x0, x1); }
void Plot::setYRangesFor (double y0, double y1) { homeYMin = y0; homeYMax = y1; setYRange (y0, y1); }

void Plot::resetZoom()
{
    setXRange (homeXMin, homeXMax);
    setYRange (homeYMin, homeYMax);
}

void Plot::setAxisLabels (juce::String xl, juce::String yl)
{
    xLabel = std::move (xl);
    yLabel = std::move (yl);
    repaint();
}

void Plot::setTitle (juce::String t)
{
    title = std::move (t);
    repaint();
}

void Plot::setCursor (double x)
{
    cursorX = x;
    hasCursor = std::isfinite (x);
    repaint();
}

void Plot::clearCursor()
{
    hasCursor = false;
    repaint();
}

void Plot::setHighlightRegion (double x0, double x1)
{
    highlightX0 = x0;
    highlightX1 = x1;
    hasHighlight = true;
    repaint();
}

void Plot::clearHighlight()
{
    hasHighlight = false;
    repaint();
}

void Plot::setWindowRegion (double x0, double x1)
{
    windowX0 = x0;
    windowX1 = x1;
    hasWindowRegion = true;
    repaint();
}

void Plot::clearWindowRegion()
{
    hasWindowRegion = false;
    repaint();
}

void Plot::setMarkerLabels (std::vector<MarkerLabel> labels)
{
    markerLabels = std::move (labels);
    repaint();
}

//==============================================================================
namespace
{
double mapLinear (double v, double lo, double hi) { return (v - lo) / (hi - lo); }
double mapLog (double v, double lo, double hi)
{
    return std::log (v / lo) / std::log (hi / lo);
}
} // namespace

double Plot::dataToPxX (double x) const
{
    const double t = xLog ? mapLog (x, xMin, xMax) : mapLinear (x, xMin, xMax);
    return plotArea.getX() + t * plotArea.getWidth();
}

double Plot::yToFraction (double y) const
{
    if (yLog)
        return mapLog (y, yMin, yMax);

    // Mel spectrograms keep their data coordinates in Hz but are displayed on
    // a mel-warped axis (equal spacing per mel band, like librosa's
    // specshow(y_axis='mel')).
    if (specMelAxis && hasSpectrogram)
        return mapLinear (hzToMel (y), hzToMel (yMin), hzToMel (yMax));

    return mapLinear (y, yMin, yMax);
}

double Plot::fractionToY (double t) const
{
    if (yLog)
        return yMin * std::pow (yMax / yMin, t);

    if (specMelAxis && hasSpectrogram)
        return melToHz (hzToMel (yMin) + t * (hzToMel (yMax) - hzToMel (yMin)));

    return yMin + t * (yMax - yMin);
}

double Plot::dataToPxY (double y) const
{
    return plotArea.getBottom() - yToFraction (y) * plotArea.getHeight();
}

double Plot::pxToDataX (double x) const
{
    const double t = (x - plotArea.getX()) / plotArea.getWidth();
    if (xLog)
        return xMin * std::pow (xMax / xMin, t);
    return xMin + t * (xMax - xMin);
}

double Plot::pxToDataY (double y) const
{
    const double t = (plotArea.getBottom() - y) / plotArea.getHeight();
    return fractionToY (t);
}

int Plot::legendHeight() const
{
    for (const auto& s : lines)
        if (s.name.isNotEmpty())
            return 20;
    return 0;
}

void Plot::updatePlotArea()
{
    // Reserve room under the plot for the checkable legend (when any line has
    // a name) and to the right of it for the spectrogram colour bar.
    plotArea = getLocalBounds().reduced (leftMargin, topMargin)
                  .withTrimmedBottom (bottomMargin + legendHeight())
                  .withTrimmedRight (rightMargin + (hasSpectrogram ? colorbarReserveWidth : 0));
}

void Plot::resized()
{
    updatePlotArea();
}

//==============================================================================
void Plot::buildSpectrogramImage (const std::vector<float>& dbValues, int numRows, int numCols,
                                  const std::vector<double>& timeEdges,
                                  const std::vector<double>& freqEdges,
                                  double dbMin, double dbMax)
{
    updatePlotArea();
    if (plotArea.getWidth() <= 0 || plotArea.getHeight() <= 0 || numRows <= 0 || numCols <= 0)
    {
        spectrogramImage = juce::Image(); // invalidate; the caller retries
        return;
    }

    const int w = plotArea.getWidth();
    const int h = plotArea.getHeight();
    spectrogramImage = juce::Image (juce::Image::RGB, w, h, true);
    juce::Graphics g (spectrogramImage);

    const double t0 = timeEdges.front();
    const double t1 = timeEdges.back();
    const double f0 = freqEdges.front();
    const double f1 = freqEdges.back();

    // Rasterise only the VISIBLE time and frequency range so zooming the axes
    // genuinely zooms into the spectrogram (re-sampling the data slice at full
    // pixel resolution).
    const double vt0 = std::max (xMin, t0);
    const double vt1 = std::min (xMax, t1);
    const double vf0 = std::max (yMin, f0);
    const double vf1 = std::min (yMax, f1);
    const double visT = std::max (1e-12, vt1 - vt0);
    const double visF = std::max (1e-12, vf1 - vf0);

    // Mel spectrograms warp the frequency axis through the mel scale: pre-warp
    // the band edges once so each band lands on an equally spaced pixel row.
    std::vector<double> melEdges;
    double melVf0 = vf0, melVf1 = vf1;
    if (specMelAxis)
    {
        melEdges.resize (freqEdges.size());
        for (size_t i = 0; i < freqEdges.size(); ++i)
            melEdges[i] = hzToMel (freqEdges[i]);
        melVf0 = hzToMel (vf0);
        melVf1 = hzToMel (vf1);
    }

    const double melVisF = std::max (1e-12, melVf1 - melVf0);

    const double scale = 1.0 / std::max (1e-12, dbMax - dbMin);

    // Per-pixel-column rendering:
    //  - horizontal bilinear interpolation between adjacent data columns
    //    (smooths the time axis like matplotlib's antialiased imshow),
    //  - vertical max-preserving aggregation: when several frequency bins fall
    //    on the same pixel row (nfft/2 >> image height), the loudest bin wins
    //    instead of a truncation that skipped most rows entirely.
    std::vector<float> rowDb (static_cast<size_t> (numRows));
    std::vector<float> pixelDb (static_cast<size_t> (h));

    for (int px = 0; px < w; ++px)
    {
        const double tt = vt0 + (static_cast<double> (px) + 0.5) / static_cast<double> (w) * visT;
        const double tCol = (tt - t0) / (t1 - t0) * static_cast<double> (numCols);
        int c0 = static_cast<int> (std::floor (tCol));
        int c1 = c0 + 1;
        c0 = juce::jlimit (0, numCols - 1, c0);
        c1 = juce::jlimit (0, numCols - 1, c1);
        const double f = juce::jlimit (0.0, 1.0, tCol - static_cast<double> (c0));

        // dbValues is frame-major: index = frame * numBins + bin.
        // (Here rows = bins and columns = frames.)
        for (int r = 0; r < numRows; ++r)
        {
            const float v0 = dbValues[static_cast<size_t> (c0) * static_cast<size_t> (numRows) + static_cast<size_t> (r)];
            const float v1 = dbValues[static_cast<size_t> (c1) * static_cast<size_t> (numRows) + static_cast<size_t> (r)];
            rowDb[static_cast<size_t> (r)] = v0 + (v1 - v0) * static_cast<float> (f);
        }

        std::fill (pixelDb.begin(), pixelDb.end(), -1e9f);

        for (int r = 0; r < numRows; ++r)
        {
            const double fHi = specMelAxis ? melEdges[static_cast<size_t> (r) + 1]
                                           : freqEdges[static_cast<size_t> (r) + 1];
            const double fLo = specMelAxis ? melEdges[static_cast<size_t> (r)]
                                           : freqEdges[static_cast<size_t> (r)];
            const double fracHi = specMelAxis ? (fHi - melVf0) / melVisF : (fHi - vf0) / visF;
            const double fracLo = specMelAxis ? (fLo - melVf0) / melVisF : (fLo - vf0) / visF;
            const double yHiF = h - fracHi * h;
            const double yLoF = h - fracLo * h;

            const int pyLo = juce::jlimit (0, h - 1, static_cast<int> (std::floor (yHiF)));
            const int pyHi = juce::jlimit (0, h - 1, static_cast<int> (std::ceil (yLoF)) - 1);

            const float db = rowDb[static_cast<size_t> (r)];
            for (int py = pyLo; py <= pyHi; ++py)
                pixelDb[static_cast<size_t> (py)] = std::max (pixelDb[static_cast<size_t> (py)], db);
        }

        for (int py = 0; py < h; ++py)
        {
            if (pixelDb[static_cast<size_t> (py)] <= -1e8f)
                continue;

            const double t = juce::jlimit (0.0, 1.0, (pixelDb[static_cast<size_t> (py)] - dbMin) * scale);
            g.setColour (magmaColour (t)); // matches librosa specshow's default colormap
            g.fillRect (px, py, 1, 1);
        }
    }

    hasSpectrogram = true;
    specDataRect = { timeEdges.front(), freqEdges.front(),
                     timeEdges.back() - timeEdges.front(), freqEdges.back() - freqEdges.front() };
}

//==============================================================================
std::vector<double> Plot::niceTicks (double lo, double hi, int maxTicks, bool logarithmic)
{
    std::vector<double> ticks;
    if (! (lo < hi) || maxTicks <= 0)
        return ticks;

    if (logarithmic)
    {
        if (lo <= 0.0)
            lo = std::max (hi * 1e-6, 1e-9);

        const double logLo = std::log10 (lo);
        const double logHi = std::log10 (hi);
        const int a = static_cast<int> (std::ceil (logLo));
        const int b = static_cast<int> (std::floor (logHi));

        for (int dec = a; dec <= b; ++dec)
        {
            const double base = std::pow (10.0, dec);
            const double candidates[] = { base, base * 2.0, base * 5.0 };
            for (double c : candidates)
                if (c >= lo * 0.999 && c <= hi * 1.001)
                    ticks.push_back (c);
        }

        if (ticks.empty())
            ticks.push_back (lo);
        return ticks;
    }

    const double span = hi - lo;
    const double roughStep = span / maxTicks;
    const double mag = std::pow (10.0, std::floor (std::log10 (roughStep)));

    double step = mag;
    for (double m : { 1.0, 2.0, 5.0, 10.0 })
        if (mag * m < roughStep)
            step = mag * m;

    const double start = std::ceil (lo / step) * step;
    for (double v = start; v <= hi + step * 0.5; v += step)
        ticks.push_back (v);

    return ticks;
}

//==============================================================================
void Plot::drawColorbar (juce::Graphics& g)
{
    // A vertical colour bar to the right of the plot area (outside the axis),
    // mirroring the colorbar matplotlib drew for spectrograms (dB scale, magma
    // colormap). Keeping it outside the plot area leaves the time axis ending
    // exactly where the data ends instead of under the bar.
    const int barW = 14;
    const int gap = 6;
    const int labelW = 34;

    const auto bar = juce::Rectangle<int> (plotArea.getRight() + gap, plotArea.getY(),
                                           barW, plotArea.getHeight());

    if (bar.getHeight() <= 2 || bar.getWidth() <= 0)
        return;

    for (int y = 0; y < bar.getHeight(); ++y)
    {
        const double t = bar.getHeight() > 1
                             ? 1.0 - static_cast<double> (y) / static_cast<double> (bar.getHeight() - 1)
                             : 1.0;
        g.setColour (magmaColour (t));
        g.fillRect (bar.getX(), bar.getY() + y, barW, 1);
    }

    g.setColour (juce::Colours::black);
    g.drawRect (bar.toFloat(), 1.0f);

    g.setFont (juce::Font (juce::FontOptions{}.withHeight (10.0f)));
    const juce::String top = juce::String (static_cast<int> (specDbMax));
    const juce::String mid = juce::String (static_cast<int> ((specDbMin + specDbMax) * 0.5));
    const juce::String bot = juce::String (static_cast<int> (specDbMin));

    g.drawText (top, juce::Rectangle<int> (bar.getRight() + 2, bar.getY() - 7, labelW, 14),
                juce::Justification::left, false);
    g.drawText (mid, juce::Rectangle<int> (bar.getRight() + 2, bar.getCentreY() - 7, labelW, 14),
                juce::Justification::left, false);
    g.drawText (bot, juce::Rectangle<int> (bar.getRight() + 2, bar.getBottom() - 7, labelW, 14),
                juce::Justification::left, false);
}

void Plot::drawAxes (juce::Graphics& g)
{
    g.setColour (juce::Colours::black);
    g.drawRect (plotArea.toFloat(), 1.0f);

    const auto font = juce::Font (juce::FontOptions{}.withHeight (11.0f));
    g.setFont (font);

    auto formatValue = [&] (double v) {
        const double a = std::abs (v);
        if (a >= 10000.0)            return juce::String (v / 1000.0, 1) + "k";
        if (a >= 1000.0 && a < 10000.0) return juce::String (v, 0);
        if (a >= 100.0)              return juce::String (v, 0);
        if (a >= 10.0)               return juce::String (v, 1);
        if (a == 0.0)                return juce::String ("0");
        if (a >= 0.01)               return juce::String (v, 2);
        return juce::String (v, 3);
    };

    // X ticks (grid lines are skipped for spectrograms - matplotlib's
    // specshow draws a clean image without a grid).
    {
        const bool grid = ! hasSpectrogram;
        const auto ticks = niceTicks (xMin, xMax, std::max (3, plotArea.getWidth() / 90), xLog);
        for (double v : ticks)
        {
            const float px = static_cast<float> (dataToPxX (v));
            if (px < plotArea.getX() || px > plotArea.getRight())
                continue;
            if (grid)
            {
                g.setColour (juce::Colours::grey);
                g.drawVerticalLine (static_cast<int> (px), plotArea.getY(), plotArea.getBottom());
            }
            g.setColour (juce::Colours::black);
            g.drawText (formatValue (v),
                        juce::Rectangle<int> (static_cast<int> (px) - 40, plotArea.getBottom() + 2, 80, 14),
                        juce::Justification::centredTop, false);
        }

        if (xLabel.isNotEmpty())
            g.drawText (xLabel, juce::Rectangle<int> (plotArea.getX(), plotArea.getBottom() + 18,
                                                     plotArea.getWidth(), 16),
                        juce::Justification::centredTop, false);
    }

    // Y ticks
    {
        const bool grid = ! hasSpectrogram;

        // Mel spectrograms tick at mel band edges (evenly spaced visually),
        // labelled with their Hz frequency - matching librosa's mel axis.
        std::vector<double> ticks;
        if (specMelAxis && hasSpectrogram && specFreqEdges.size() > 1)
        {
            const int maxTicks = std::max (3, plotArea.getHeight() / 50);
            const size_t n = specFreqEdges.size();
            const int stride = static_cast<int> (std::ceil (static_cast<double> (n) / maxTicks));
            for (size_t i = 0; i < n; i += static_cast<size_t> (stride))
                ticks.push_back (specFreqEdges[i]);
            if (ticks.back() != specFreqEdges.back())
                ticks.push_back (specFreqEdges.back());
        }
        else
        {
            ticks = niceTicks (yMin, yMax, std::max (3, plotArea.getHeight() / 50), yLog);
        }

        for (double v : ticks)
        {
            const float py = static_cast<float> (dataToPxY (v));
            if (py < plotArea.getY() || py > plotArea.getBottom())
                continue;
            if (grid)
            {
                g.setColour (juce::Colours::grey);
                g.drawHorizontalLine (static_cast<int> (py), plotArea.getX(), plotArea.getRight());
            }
            g.setColour (juce::Colours::black);
            g.drawText (formatValue (v),
                        juce::Rectangle<int> (plotArea.getX() - 58, static_cast<int> (py) - 7, 52, 14),
                        juce::Justification::centredRight, false);
        }

        if (yLabel.isNotEmpty())
        {
            juce::Graphics::ScopedSaveState save (g);

            // Rotate the label text 90 degrees so it reads bottom-to-top along
            // the y axis. The text box is centred horizontally on the pivot
            // (so after rotation the label is centred vertically on the plot
            // area and lands fully inside the left margin).
            const float pivotX = static_cast<float> (plotArea.getX() - 32);
            const float pivotY = static_cast<float> (plotArea.getCentreY());
            g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi,
                                                             pivotX, pivotY));
            g.drawText (yLabel,
                        juce::Rectangle<int> (static_cast<int> (pivotX) - 100, static_cast<int> (pivotY) - 20, 200, 20),
                        juce::Justification::centred, false);
        }
    }

    // Bold zero line (x-axis) whenever the y range spans zero - makes the
    // zero crossing clearly visible on waveform plots.
    if (yMin < 0.0 && yMax > 0.0 && ! yLog)
    {
        const float py = static_cast<float> (dataToPxY (0.0));
        if (py >= plotArea.getY() && py <= plotArea.getBottom())
        {
            g.setColour (juce::Colours::black);
            g.fillRect (plotArea.getX(), static_cast<int> (py) - 1, plotArea.getWidth(), 2);
        }
    }

    if (title.isNotEmpty())
    {
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText (title, juce::Rectangle<int> (plotArea.getX(), 4, plotArea.getWidth(), 20),
                    juce::Justification::centredTop, false);
    }
}

//==============================================================================
namespace
{
/** Peak-preserving min/max decimation of the part of a monotonic x series that
    lies within [xMin, xMax] (the currently visible range) to ~width pixels.
    When the visible range has few enough points they are drawn raw, so a deep
    zoom always renders the true curve instead of coarse min/max steps. */
void decimate (const std::vector<double>& x, const std::vector<double>& y,
               double xMin, double xMax, int width,
               std::vector<double>& outX, std::vector<double>& outY)
{
    outX.clear();
    outY.clear();

    const size_t n = std::min (x.size(), y.size());
    if (n < 2 || width <= 0)
        return;

    // Restrict to the visible range (x is monotonically increasing).
    size_t i0 = 0, i1 = n;
    {
        const auto lo = std::lower_bound (x.begin(), x.end(), xMin);
        const auto hi = std::upper_bound (x.begin(), x.end(), xMax);
        i0 = static_cast<size_t> (lo - x.begin());
        i1 = static_cast<size_t> (hi - x.begin());
        i1 = std::min (i1, n);

        // Include one extra point on each side so the curve reaches the edges.
        if (i0 > 0) --i0;
        if (i1 < n) ++i1;
        i0 = std::min (i0, i1);
    }

    if (i1 <= i0 + 1)
        return; // nothing visible

    const size_t m = i1 - i0;

    if (m <= static_cast<size_t> (width) * 2)
    {
        // Few enough points: draw them exactly.
        outX.assign (x.begin() + static_cast<ptrdiff_t> (i0), x.begin() + static_cast<ptrdiff_t> (i1));
        outY.assign (y.begin() + static_cast<ptrdiff_t> (i0), y.begin() + static_cast<ptrdiff_t> (i1));
        return;
    }

    const double vx0 = x[i0];
    const double vx1 = x[i1 - 1];
    const double perPx = (vx1 - vx0) / width;
    if (perPx <= 0.0)
    {
        outX.assign (x.begin() + static_cast<ptrdiff_t> (i0), x.begin() + static_cast<ptrdiff_t> (i1));
        outY.assign (y.begin() + static_cast<ptrdiff_t> (i0), y.begin() + static_cast<ptrdiff_t> (i1));
        return;
    }

    outX.reserve (static_cast<size_t> (width) * 4);
    outY.reserve (static_cast<size_t> (width) * 4);

    size_t i = i0;
    while (i < i1)
    {
        const double binEnd = vx0 + perPx * static_cast<double> (outX.size() / 2 + 1);

        size_t j = i;
        double lo = y[i], hi = y[i];
        while (j < i1 && x[j] <= binEnd)
        {
            lo = std::min (lo, y[j]);
            hi = std::max (hi, y[j]);
            ++j;
        }
        if (j == i) // protect against empty bins (non-monotonic data)
            j = i + 1;

        const double xMid = (x[i] + x[j - 1]) * 0.5;
        outX.push_back (xMid);
        outY.push_back (hi);
        outX.push_back (xMid);
        outY.push_back (lo);

        i = j;
    }
}
} // namespace

void Plot::drawLineSeries (juce::Graphics& g)
{
    // Clip to the plot area: series values can legitimately exceed the visible
    // range (e.g. a spectrum dipping below the dB floor), and without clipping
    // they draw over the margins/window below the grid.
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (plotArea);

    for (const auto& s : lines)
    {
        if (! s.visible || s.x.size() < 2)
            continue;

        std::vector<double> dx, dy;
        decimate (s.x, s.y, xMin, xMax, std::max (8, plotArea.getWidth()), dx, dy);

        // Non-envelope series (spectra) draw only the per-pixel peak points:
        // decimate returns them interleaved (max, min, max, min, ...).
        const size_t stride = s.envelope ? 1 : 2;

        juce::Path p;
        const size_t n = std::min (dx.size(), dy.size());
        bool started = false;
        for (size_t i = 0; i < n; i += stride)
        {
            // Skip non-finite points (e.g. log of 0): a single NaN coordinate
            // would otherwise invalidate the whole path.
            if (! std::isfinite (dx[i]) || ! std::isfinite (dy[i]))
                continue;

            const float px = static_cast<float> (dataToPxX (dx[i]));
            const float py = static_cast<float> (dataToPxY (dy[i]));

            // A finite data point can still map to an infinite pixel on a
            // logarithmic axis (e.g. x = 0 Hz with a log x axis): skip it,
            // otherwise the whole path fails to render.
            if (! std::isfinite (px) || ! std::isfinite (py))
                continue;

            if (! started)
            {
                p.startNewSubPath (px, py);
                started = true;
            }
            else
            {
                p.lineTo (px, py);
            }
        }

        g.setColour (s.colour);
        g.strokePath (p, juce::PathStrokeType (s.width));
    }
}

void Plot::drawMarkers (juce::Graphics& g)
{
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (plotArea);

    if (hasHighlight)
    {
        const float x0 = static_cast<float> (dataToPxX (highlightX0));
        const float x1 = static_cast<float> (dataToPxX (highlightX1));
        g.setColour (juce::Colours::lightblue.withAlpha (0.35f));
        g.fillRect (juce::Rectangle<float> (std::min (x0, x1), static_cast<float> (plotArea.getY()),
                                           std::abs (x1 - x0), static_cast<float> (plotArea.getHeight())));
    }

    // The analysis-window extent: the faint green band shows which samples
    // feed the spectrum (the original drew this as a light-blue axvspan).
    if (hasWindowRegion)
    {
        const float x0 = static_cast<float> (dataToPxX (windowX0));
        const float x1 = static_cast<float> (dataToPxX (windowX1));
        g.setColour (juce::Colours::lightgreen.withAlpha (0.4f));
        g.fillRect (juce::Rectangle<float> (std::min (x0, x1), static_cast<float> (plotArea.getY()),
                                           std::abs (x1 - x0), static_cast<float> (plotArea.getHeight())));
    }

    // Marker labels (e.g. tuning note names): rotated text anchored at each
    // label's data x position, near the top of the plot.
    if (! markerLabels.empty())
    {
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        for (const auto& ml : markerLabels)
        {
            const float px = static_cast<float> (dataToPxX (ml.x));
            if (! std::isfinite (px) || px < plotArea.getX() || px > plotArea.getRight())
                continue;

            const int ty = static_cast<int> (plotArea.getY() + 4.0 + ml.yOffset);

            juce::Graphics::ScopedSaveState save (g);
            g.addTransform (juce::AffineTransform::rotation (-0.45f, px,
                                                            static_cast<float> (ty + 12.0f)));
            g.setColour (ml.colour);
            g.drawText (ml.text,
                        juce::Rectangle<int> (static_cast<int> (px) - 60, ty, 120, 18),
                        juce::Justification::centred, false);
        }
    }

    if (hasCursor)
    {
        const float px = static_cast<float> (dataToPxX (cursorX));
        if (px >= plotArea.getX() && px <= plotArea.getRight())
        {
            g.setColour (juce::Colours::red);
            g.drawVerticalLine (static_cast<int> (px), plotArea.getY(), plotArea.getBottom());
        }
    }

    if (selecting)
    {
        const float x0 = static_cast<float> (dataToPxX (selectStartX));
        const float x1 = static_cast<float> (dataToPxX (selectCurX));
        g.setColour (juce::Colours::red.withAlpha (0.25f));
        g.fillRect (juce::Rectangle<float> (std::min (x0, x1), static_cast<float> (plotArea.getY()),
                                           std::abs (x1 - x0), static_cast<float> (plotArea.getHeight())));
    }
}

void Plot::drawLegend (juce::Graphics& g)
{
    legendRects.clear();

    std::vector<const LineSeries*> entries;
    for (const auto& s : lines)
        if (s.name.isNotEmpty())
            entries.push_back (&s);

    if (entries.empty())
        return;

    const auto font = juce::Font (juce::FontOptions{}.withHeight (12.0f));
    g.setFont (font);

    const int cb = 12;    // checkbox
    const int sw = 16;    // colour swatch
    const int gap = 5;
    const int entryGap = 14;

    int totalW = -entryGap;
    for (const auto* s : entries)
        totalW += entryGap + cb + gap + sw + gap
                  + static_cast<int> (juce::GlyphArrangement::getStringWidth (font, s->name));

    int x = plotArea.getCentreX() - totalW / 2;
    const int y = plotArea.getBottom() + 36; // below the x tick labels + axis label

    for (const auto* s : entries)
    {
        const auto cbRect = juce::Rectangle<int> (x, y, cb, cb);
        g.setColour (juce::Colours::black);
        g.drawRect (cbRect.toFloat(), 1.0f);
        if (s->visible)
        {
            g.setColour (s->colour);
            g.fillRect (cbRect.reduced (3));
        }

        g.setColour (s->visible ? s->colour : juce::Colours::lightgrey);
        g.fillRect (x + cb + gap, y + cb / 2 - 1, sw, 3);

        const auto textRect = juce::Rectangle<int> (x + cb + gap + sw + gap, y - 1,
                                                    static_cast<int> (juce::GlyphArrangement::getStringWidth (font, s->name)) + 4,
                                                    cb + 2);
        g.setColour (s->visible ? juce::Colours::black : juce::Colours::grey);
        g.drawText (s->name, textRect, juce::Justification::left, false);

        legendRects.push_back (juce::Rectangle<int> (x, y, textRect.getRight() - x, cb));
        x = textRect.getRight() + entryGap;
    }
}

void Plot::toggleLegendLine (size_t legendIndex)
{
    size_t idx = 0;
    for (auto& s : lines)
    {
        if (s.name.isEmpty())
            continue;
        if (idx++ == legendIndex)
        {
            s.visible = ! s.visible;
            if (onLegendToggle)
                onLegendToggle (s.name, s.visible);
            repaint();
            return;
        }
    }
}

void Plot::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::white);

    // The plot area depends on the legend (line names) and the spectrogram
    // colour bar, which can both change after the last resize.
    updatePlotArea();

    if (hasSpectrogram)
    {
        if (specDirty)
        {
            buildSpectrogramImage (specDbValues, specNumRows, specNumCols,
                                   specTimeEdges, specFreqEdges, specDbMin, specDbMax);

            // If the build failed (e.g. the window was not sized yet), keep
            // the dirty flag so the next paint retries.
            if (spectrogramImage.isValid())
                specDirty = false;
        }

        if (spectrogramImage.isValid())
        {
            // The image was rasterised for the current view; draw it.
            g.drawImage (spectrogramImage, plotArea.toFloat());
            drawColorbar (g);
        }
    }

    drawAxes (g);
    drawLineSeries (g);
    drawMarkers (g);
    drawLegend (g);

    if (hoverActive && ! selecting && onHoverText)
    {
        const auto text = onHoverText (hoverX, hoverY);
        if (text.isNotEmpty())
        {
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.setFont (juce::Font (juce::FontOptions{}.withHeight (12.0f)));
            juce::GlyphArrangement ga;
            ga.addLineOfText (juce::Font (juce::FontOptions{}.withHeight (12.0f)), text, 0, 0);
            const int tw = static_cast<int> (ga.getBoundingBox (0, -1, false).getWidth()) + 12;
            auto box = juce::Rectangle<int> (static_cast<int> (dataToPxX (hoverX)) + 8,
                                             static_cast<int> (dataToPxY (hoverY)) - 24, tw, 20);
            box = box.constrainedWithin (getLocalBounds());
            g.fillRoundedRectangle (box.toFloat(), 4.0f);
            g.setColour (juce::Colours::white);
            g.drawText (text, box, juce::Justification::centred, false);
        }
    }
}

//==============================================================================
void Plot::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! plotArea.contains (e.getPosition()))
        return;

    // Never zoom or pan while the user is dragging a span selection: trackpad
    // scroll events arrive during drags and previously corrupted the span.
    if (selecting)
        return;

    // Horizontal scroll (or the dominant axis of a diagonal gesture) pans the
    // view; vertical scroll zooms around the cursor.
    if (std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        panX (wheel.deltaX * 0.15);
        return;
    }

    if (std::abs (wheel.deltaY) <= 1e-6)
        return;

    const double zoomFactor = wheel.deltaY > 0 ? 0.8 : 1.25;
    const double cx = pxToDataX (e.x);
    const double newWidth = (xMax - xMin) * zoomFactor;
    const double frac = (cx - xMin) / (xMax - xMin);

    double x0 = cx - newWidth * frac;
    double x1 = cx + newWidth * (1.0 - frac);

    // Never zoom out beyond the home range: otherwise a logarithmic axis can
    // cross zero and every data->pixel mapping becomes NaN (the plot visibly
    // vanishes).
    if (homeSet)
    {
        const double homeWidth = homeXMax - homeXMin;
        if (newWidth >= homeWidth)
        {
            setXRange (homeXMin, homeXMax);
            return;
        }

        x0 = juce::jlimit (homeXMin, homeXMax - newWidth, x0);
        x1 = x0 + newWidth;
    }

    setXRange (x0, x1);
}

void Plot::panX (double fractionOfWidth)
{
    const double width = xMax - xMin;
    double x0 = xMin + width * fractionOfWidth;
    double x1 = xMax + width * fractionOfWidth;

    // Keep the view inside the data range (when it fits) so panning cannot
    // wander into empty space.
    if (homeSet && width <= homeXMax - homeXMin)
    {
        if (x1 > homeXMax)
        {
            x1 = homeXMax;
            x0 = homeXMax - width;
        }
        if (x0 < homeXMin)
        {
            x0 = homeXMin;
            x1 = homeXMin + width;
        }
    }

    setXRange (x0, x1);
}

bool Plot::keyPressed (const juce::KeyPress& key)
{
    const double width = xMax - xMin;
    const double cx = (xMin + xMax) * 0.5;

    if (key == juce::KeyPress::leftKey)
    {
        panX (-0.1);
        return true;
    }

    if (key == juce::KeyPress::rightKey)
    {
        panX (0.1);
        return true;
    }

    if (key == juce::KeyPress::upKey)
    {
        // zoom in around the centre
        setXRange (cx - width * 0.4, cx + width * 0.4);
        return true;
    }

    if (key == juce::KeyPress::downKey)
    {
        // zoom out around the centre
        setXRange (cx - width * 0.625, cx + width * 0.625);
        return true;
    }

    return false;
}

void Plot::mouseDown (const juce::MouseEvent& e)
{
    // Legend checkboxes (below the plot area) toggle their line's visibility.
    if (e.mods.isLeftButtonDown() && ! legendRects.empty())
        for (size_t i = 0; i < legendRects.size(); ++i)
            if (legendRects[i].contains (e.getPosition()))
            {
                toggleLegendLine (i);
                return;
            }

    if (! plotArea.contains (e.getPosition()))
        return;

    // Take keyboard focus so the arrow keys can pan/zoom this plot.
    grabKeyboardFocus();

    if (e.mods.isLeftButtonDown())
    {
        if (spanEnabled)
        {
            selecting = true;
            selectStartX = pxToDataX (e.x);
            selectCurX = selectStartX;
            repaint();
        }
        else if (onClick)
        {
            onClick (pxToDataX (e.x), pxToDataY (e.y));
        }
    }
    else if (e.mods.isMiddleButtonDown() || e.mods.isRightButtonDown())
    {
        panning = true;
        panStartX = e.x;
        panStartY = e.y;
        panXMin = xMin;
        panXMax = xMax;
        panYMin = yMin;
        panYMax = yMax;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }
}

void Plot::mouseDrag (const juce::MouseEvent& e)
{
    if (selecting)
    {
        selectCurX = pxToDataX (e.x);
        repaint();
    }
    else if (panning)
    {
        const double dx = (panStartX - e.x) * (panXMax - panXMin) / plotArea.getWidth();
        const double dy = (e.y - panStartY) * (panYMax - panYMin) / plotArea.getHeight();
        setXRange (panXMin + dx, panXMax + dx);
        setYRange (panYMin + dy, panYMax + dy);
    }
}

void Plot::mouseUp (const juce::MouseEvent& e)
{
    if (selecting)
    {
        selecting = false;
        repaint();
        if (onSpanSelected && std::abs (selectCurX - selectStartX) > (xMax - xMin) * 0.002)
            onSpanSelected (std::min (selectStartX, selectCurX), std::max (selectStartX, selectCurX));
    }

    if (panning)
    {
        panning = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    // Simple click (no drag) when selection is enabled: still report clicks.
    if (e.mods.isLeftButtonDown() && onClick && spanEnabled && ! e.mouseWasDraggedSinceMouseDown())
        onClick (pxToDataX (e.x), pxToDataY (e.y));
}

void Plot::mouseDoubleClick (const juce::MouseEvent&)
{
    resetZoom();
}

void Plot::mouseMove (const juce::MouseEvent& e)
{
    if (plotArea.contains (e.getPosition()))
    {
        hoverX = pxToDataX (e.x);
        hoverY = pxToDataY (e.y);
        hoverActive = true;
        repaint();
    }
}

void Plot::mouseExit (const juce::MouseEvent&)
{
    hoverActive = false;
    repaint();
}
} // namespace sv
