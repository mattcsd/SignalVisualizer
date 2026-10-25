#include "AudioEngine.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace sv
{
//==============================================================================
/** Mixes any number of registered callbacks into the device output.
    Each registered callback fills one buffer; the mixer sums them. A single
    registered input provider may also feed the mixer's input channel. */
class AudioEngine::MixingCallback final : public juce::AudioIODeviceCallback
{
public:
    MixingCallback (juce::AudioDeviceManager& dm)
        : deviceManager (dm)
    {
    }

    void addCallback (juce::AudioIODeviceCallback* cb)
    {
        const juce::ScopedLock sl (lock);
        if (! callbacks.contains (cb))
            callbacks.add (cb);
    }

    void removeCallback (juce::AudioIODeviceCallback* cb)
    {
        const juce::ScopedLock sl (lock);
        callbacks.removeAllInstancesOf (cb);
    }

    bool hasCallbacks() const
    {
        const juce::ScopedLock sl (lock);
        return ! callbacks.isEmpty();
    }
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override
    {
        // Sum the outputs of every registered callback.
        juce::AudioBuffer<float> temp (std::max (1, numOutputChannels), numSamples);
        temp.clear();

        {
            const juce::ScopedLock sl (lock);
            for (auto* cb : callbacks)
            {
                juce::AudioBuffer<float> cbOut (numOutputChannels, numSamples);
                cbOut.clear();
                cb->audioDeviceIOCallbackWithContext (inputChannelData, numInputChannels,
                                                      cbOut.getArrayOfWritePointers(), numOutputChannels,
                                                      numSamples, context);
                for (int ch = 0; ch < numOutputChannels; ++ch)
                    temp.addFrom (ch, 0, cbOut, ch, 0, numSamples);
            }
        }

        for (int ch = 0; ch < numOutputChannels; ++ch)
            juce::FloatVectorOperations::copy (outputChannelData[ch], temp.getReadPointer (ch), numSamples);
    }

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        const juce::ScopedLock sl (lock);
        for (auto* cb : callbacks)
            cb->audioDeviceAboutToStart (device);
    }

    void audioDeviceStopped() override
    {
        const juce::ScopedLock sl (lock);
        for (auto* cb : callbacks)
            cb->audioDeviceStopped();
    }

private:
    juce::AudioDeviceManager& deviceManager;
    juce::CriticalSection lock;
    juce::Array<juce::AudioIODeviceCallback*> callbacks;
};

//==============================================================================
AudioEngine::AudioEngine()
    : mixer (std::make_unique<MixingCallback> (deviceManager))
{
    deviceManager.addAudioCallback (mixer.get());
}

AudioEngine::~AudioEngine()
{
    deviceManager.removeAudioCallback (mixer.get());
    deviceManager.closeAudioDevice();
}

juce::String AudioEngine::initialise()
{
    const auto result = deviceManager.initialiseWithDefaultDevices (1, 2);
    if (result.isNotEmpty())
    {
        // Try with no inputs (headphones-only machines).
        const auto retry = deviceManager.initialiseWithDefaultDevices (0, 2);
        if (retry.isNotEmpty())
            return "Audio initialisation failed:\n" + result + "\n" + retry;
    }
    return {};
}

void AudioEngine::addCallback (juce::AudioIODeviceCallback* callback)
{
    mixer->addCallback (callback);
}

void AudioEngine::removeCallback (juce::AudioIODeviceCallback* callback)
{
    mixer->removeCallback (callback);
}

bool AudioEngine::start (juce::AudioIODeviceCallback* callback, bool enableInput)
{
    if (deviceManager.getCurrentAudioDevice() == nullptr)
    {
        const auto error = initialise();
        if (error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "Audio device error", error);
            return false;
        }
    }

    auto* device = deviceManager.getCurrentAudioDevice();
    if (device != nullptr && ! device->isPlaying())
    {
        const int inputChannels = enableInput ? device->getActiveInputChannels().countNumberOfSetBits() : 0;
        if (inputChannels == 0 && enableInput)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                    "No microphone",
                                                    "No microphone input is available. Check your audio input settings.");
            return false;
        }
        deviceManager.restartLastAudioDevice();
    }

    if (enableInput)
        inputSessionActive = true;

    addCallback (callback);
    return true;
}

void AudioEngine::stop (juce::AudioIODeviceCallback* callback)
{
    removeCallback (callback);
    if (mixer->hasCallbacks())
        return;

    // Last callback removed. Output-only sessions keep the device open between
    // playbacks: closing/restarting the hardware stream on every play causes
    // audible clicks. Microphone sessions release the device (and the mic
    // privacy indicator) as soon as they end.
    if (inputSessionActive)
    {
        inputSessionActive = false;
        deviceManager.closeAudioDevice();
    }
}
} // namespace sv
