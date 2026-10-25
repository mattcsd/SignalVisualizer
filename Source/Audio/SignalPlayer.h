#pragma once

#include "../Dsp/Types.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <memory>

namespace sv
{
/** Non-blocking, real-time-safe playback of an in-memory Signal.

    The signal is swapped in/out using std::atomic_load/atomic_store on a
    shared_ptr (the audio callback only ever touches const data), and the
    playback position is published as an atomic sample counter that the UI can
    poll from a timer.

    To avoid clicks, playback applies a short fade-in when starting and a
    short fade-out when stopping (naturally at the end of the signal, or on
    stopWithFade()/pause()). No allocation, no locking and no blocking calls
    happen inside the audio callback.
*/
class SignalPlayer final : public juce::AudioIODeviceCallback
{
public:
    SignalPlayer() = default;
    ~SignalPlayer() override;

    /** Replaces the signal to play (thread-safe; does not start playback). */
    void setSignal (std::shared_ptr<const Signal> signal);

    /** Starts playback from sample `startSample` (default 0), with a fade-in. */
    void play (int64_t startSample = 0);
    void playAt (double startTimeSeconds);

    /** Hard stop (immediate; for teardown - use stopWithFade() in the UI). */
    void stop();

    /** Fades out over ~5 ms and then pauses, keeping the position (resume
        continues from there). */
    void pause();

    /** Fades out over ~5 ms and then stops (position resets to 0). */
    void stopWithFade();

    /** Resumes from the current position with a fade-in. */
    void resume();

    bool isPlaying() const noexcept { return playing.load (std::memory_order_acquire); }

    /** Current playback position in seconds (0 when stopped). */
    double getPositionSeconds() const noexcept;

    /** Length of the loaded signal in seconds. */
    double getLengthSeconds() const noexcept;

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override {}

private:
    std::shared_ptr<const Signal> currentSignal; // accessed via std::atomic_load/store

    std::atomic<bool> playing { false };
    std::atomic<int64_t> positionSamples { 0 };
    std::atomic<int64_t> signalLength { 0 };
    std::atomic<double> sampleRate { 44100.0 };

    // Fade state: > 0 fading in (counts down), < 0 fading out (counts up to 0),
    // 0 = no fade. All samples of the fade are gain-ramped linearly.
    std::atomic<int> fadeRemaining { 0 };
    std::atomic<bool> fadeKeepsPosition { false };
    std::atomic<int> fadeLength { 480 }; // ~10 ms at 48 kHz; set from the device rate

    void beginFadeInFromCurrentGain();
    void beginFadeOutFromCurrentGain();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SignalPlayer)
};
} // namespace sv
