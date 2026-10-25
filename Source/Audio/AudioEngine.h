#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace sv
{
/** Owns the application's single audio device manager.

    The original Python code used two PortAudio bindings (sounddevice and
    pyaudio) with global stop/play state. Here there is exactly one engine,
    and each producer/consumer registers itself as an AudioIODeviceCallback
    routed through a mixer (see MixingCallback).
*/
class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }

    /** Initialises the device manager with a sensible default setup and the
        standard error handling UI. Returns the error string, or empty on success. */
    juce::String initialise();

    /** Adds a callback to the mixer graph (non-owning; caller keeps it alive). */
    void addCallback (juce::AudioIODeviceCallback* callback);
    void removeCallback (juce::AudioIODeviceCallback* callback);

    /** Convenience: starts playback or recording using the given callback.
        Returns false (and shows an alert) if no usable audio device could be
        started - callers should abort playback in that case. */
    bool start (juce::AudioIODeviceCallback* callback, bool enableInput);
    void stop (juce::AudioIODeviceCallback* callback);

private:
    juce::AudioDeviceManager deviceManager;
    bool inputSessionActive = false; // true while a mic session (tuner/recorder) is running
    class MixingCallback;
    std::unique_ptr<MixingCallback> mixer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioEngine)
};
} // namespace sv
