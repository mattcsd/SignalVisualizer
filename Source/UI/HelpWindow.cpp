#include "HelpWindow.h"

namespace sv
{
namespace
{
const char* css = R"(<style>
body { font-family: -apple-system, Arial, sans-serif; max-width: 720px; margin: 0 auto; padding: 20px; color: #222; }
h1 { color: #2c3e50; border-bottom: 2px solid #3498db; padding-bottom: 6px; }
h2 { color: #2c3e50; }
.note { background-color: #f8f9fa; padding: 12px; border-left: 4px solid #3498db; margin: 12px 0; }
kbd { background: #eee; border-radius: 3px; padding: 1px 5px; }
</style>)";

juce::String page (const juce::String& title, const juce::String& body)
{
    return juce::String ("<html><head><meta charset='utf-8'>") + css + "</head><body><h1>" + title
           + "</h1>" + body + "</body></html>";
}
} // namespace

const juce::StringArray& HelpWindow::topicNames()
{
    static const juce::StringArray names {
        "Pure Tone", "Harmonic Synthesis", "Square Wave", "Sawtooth Wave",
        "Noise Generation", "Load Audio File", "Record Audio", "Visualization Window"
    };
    return names;
}

juce::String HelpWindow::topicHtml (int topic)
{
    switch (topic)
    {
        case 1:
            return page ("Pure tone generator",
                         "<p>A pure tone is the simplest possible sound: a sinusoid</p>"
                         "<p style='text-align:center'><b>y(t) = A &middot; cos(2&pi; f t + &phi;) + offset</b></p>"
                         "<ul><li><b>Duration</b> - length of the signal in seconds.</li>"
                         "<li><b>Amplitude</b> - peak value (volume).</li>"
                         "<li><b>Frequency</b> - pitch in Hz (A4 = 440 Hz).</li>"
                         "<li><b>Phase</b> - starting point of the cycle, in &pi; radians.</li>"
                         "<li><b>Offset</b> - a constant (DC) component added to the signal.</li></ul>"
                         "<div class='note'>Drag over the waveform to listen to a fragment. "
                         "Load it into the control window and look at its Fourier Transform: "
                         "a pure tone has a single spectral line.</div>");
        case 2:
            return page ("Free addition of pure tones",
                         "<p>Any periodic signal can be built by adding pure tones whose frequencies are "
                         "integer multiples of a fundamental (harmonic synthesis). Set up to 6 frequencies "
                         "and amplitudes and observe the resulting waveform.</p>"
                         "<p>Use the <b>Piano</b> button to choose a note: the fundamental and its harmonics "
                         "are filled in automatically with decreasing amplitudes.</p>"
                         "<div class='note'>Adding harmonics changes the timbre. Compare the Fourier "
                         "Transform of one tone vs several tones.</div>");
        case 3:
            return page ("Square wave",
                         "<p>A square wave alternates between two levels. It only contains <b>odd</b> "
                         "harmonics with amplitudes 1/n:</p>"
                         "<p>square(t) = 4/&pi; &middot; (sin t + sin 3t/3 + sin 5t/5 + ...)</p>"
                         "<ul><li><b>Duty cycle</b> - fraction of the period the signal is high (0.5 is symmetric).</li></ul>"
                         "<div class='note'>Check the Fourier Transform: you will see peaks at f, 3f, 5f, ... "
                         "with decreasing amplitude.</div>");
        case 4:
            return page ("Sawtooth wave",
                         "<p>A sawtooth wave rises linearly and then drops sharply. It contains <b>all</b> "
                         "harmonics with amplitudes 1/n (odd and even).</p>"
                         "<p><b>Max position</b> controls the shape of the ramp: 1 gives the classic "
                         "sawtooth, smaller values make it asymmetric.</p>"
                         "<div class='note'>A sawtooth sounds brighter than a square wave because it has "
                         "twice as many harmonics.</div>");
        case 5:
            return page ("Noise",
                         "<ul><li><b>White noise</b> - flat spectrum, equal energy per Hz.</li>"
                         "<li><b>Pink noise</b> - -3 dB/octave, equal energy per octave.</li>"
                         "<li><b>Brown (red) noise</b> - -6 dB/octave, deep rumble.</li></ul>"
                         "<div class='note'>Watch the Fourier Transform of white noise: it is flat on "
                         "average. Pink and brown noise roll off towards high frequencies.</div>");
        case 6:
            return page ("Load audio file",
                         "<p>1. Click <b>Open Audio File</b> and choose a WAV, AIFF, FLAC or MP3 file.</p>"
                         "<p>2. The waveform is displayed; <b>drag</b> over it to select and listen to a fragment.</p>"
                         "<p>3. Click <b>Load to Control Window</b> to analyse the selection (or the whole "
                         "file when nothing is selected).</p>"
                         "<div class='note'>Stereo files are converted to mono for analysis.</div>");
        case 7:
            return page ("Record audio",
                         "<p>1. Click <b>Record</b> to capture audio from your microphone.</p>"
                         "<p>2. Click <b>Stop</b> when finished (or wait for the maximum duration).</p>"
                         "<p>3. Drag over the waveform to select a fragment, then click "
                         "<b>Load to Control Window</b>.</p>");
        case 8:
            return page ("Visualization window",
                         "<p>The control window offers nine analysis methods:</p>"
                         "<ul><li><b>Waveform</b> - the signal in the time domain.</li>"
                         "<li><b>Fourier Transform</b> - magnitude spectrum in dB.</li>"
                         "<li><b>STFT</b> - spectrum of a short window; click the waveform to move it.</li>"
                         "<li><b>Spectrogram</b> - time-frequency representation (linear or mel).</li>"
                         "<li><b>Short-Time Energy</b> - how loud the signal is over time.</li>"
                         "<li><b>Pitch</b> - fundamental frequency contour.</li>"
                         "<li><b>Spectral Centroid</b> - brightness of the spectrum over time.</li>"
                         "<li><b>Filtering</b> - apply a filter and compare original vs filtered.</li></ul>"
                         "<h2>Common parameters</h2>"
                         "<ul><li><b>Window</b> - window function applied to each frame (Hamming, Hanning, ...).</li>"
                         "<li><b>Window size</b> - length of each frame in seconds "
                         "(longer = better frequency resolution, worse time resolution).</li>"
                         "<li><b>Overlap</b> - how much consecutive frames overlap.</li>"
                         "<li><b>NFFT</b> - FFT length (frequency bin width = fs/NFFT).</li></ul>"
                         "<div class='note'>Selecting a suitable window size is the key skill: long windows "
                         "resolve close frequencies, short windows resolve fast changes.</div>");
    }
    return page ("Help", "<p>Topic not found.</p>");
}

HelpWindow::HelpWindow()
    : juce::DocumentWindow ("Help", juce::Colour (0xff2c3e50), juce::DocumentWindow::allButtons, false)
{
    setResizable (true, true);
    setSize (1000, 640);
    setUsingNativeTitleBar (true);

    content.addAndMakeVisible (topicList);

    topicList.setModel (this);
    topicList.setRowHeight (30);
    topicList.selectRow (selectedTopic - 1);

    setContentNonOwned (&content, true);
}

HelpWindow::~HelpWindow() = default;

void HelpWindow::closeButtonPressed()
{
    setVisible (false); // reusable window; main window keeps it alive
}

void HelpWindow::resized()
{
    content.setBounds (getLocalBounds());
    topicList.setBounds (content.getLocalBounds().removeFromLeft (200));
    if (browser != nullptr)
        browser->setBounds (content.getLocalBounds());
}

void HelpWindow::ensureBrowser()
{
    if (browser != nullptr)
        return;

    browser = std::make_unique<juce::WebBrowserComponent> (juce::WebBrowserComponent::Options {});
    content.addAndMakeVisible (browser.get());
    browser->setBounds (content.getLocalBounds().withTrimmedLeft (200));
}

int HelpWindow::getNumRows()
{
    return topicNames().size();
}

void HelpWindow::paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    g.fillAll (rowIsSelected ? juce::Colour (0xff3498db) : juce::Colour (0xff34495e));
    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (juce::FontOptions{}.withHeight (14.0f)));
    g.drawText (topicNames()[rowNumber], juce::Rectangle<int> (8, 0, width - 16, height),
                juce::Justification::centredLeft, false);
}

void HelpWindow::selectedRowsChanged (int lastRowSelected)
{
    if (lastRowSelected >= 0 && lastRowSelected < topicNames().size())
    {
        selectedTopic = lastRowSelected + 1;
        loadPage (topicHtml (selectedTopic));
    }
}

void HelpWindow::loadPage (const juce::String& html)
{
    ensureBrowser();

    // The browser cannot display inline HTML strings directly; write to a
    // temporary file and load it (the content has no external resources).
    const auto tempFile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getChildFile ("signal_visualizer_help.html");
    if (tempFile.replaceWithText (html))
        browser->goToURL (juce::URL (tempFile).toString (true));
}

void HelpWindow::showTopic (int topic)
{
    selectedTopic = juce::jlimit (1, topicNames().size(), topic);
    topicList.selectRow (selectedTopic - 1);

    loadPage (topicHtml (selectedTopic));

    setVisible (true);
    toFront (true);
}
} // namespace sv
