cmake_minimum_required(VERSION 3.22)
project(SignalVisualizer VERSION 1.0.0 LANGUAGES C CXX)

# -----------------------------------------------------------------------------
# Options
option(SIGNALVIS_BUILD_TESTS "Build the DSP test suite" ON)
option(SIGNALVIS_BUILD_APP "Build the GUI application" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# -----------------------------------------------------------------------------
# JUCE framework (vendored, pinned to 8.0.15)
add_subdirectory(third_party/JUCE)

# -----------------------------------------------------------------------------
# Core DSP library: UI-independent signal processing (no juce_gui* modules).
add_library(sv_core STATIC
    Source/Dsp/Types.h
    Source/Dsp/Types.cpp
    Source/Dsp/WindowFunctions.h
    Source/Dsp/WindowFunctions.cpp
    Source/Dsp/FftEngine.h
    Source/Dsp/FftEngine.cpp
    Source/Dsp/Stft.h
    Source/Dsp/Stft.cpp
    Source/Dsp/Spectrogram.h
    Source/Dsp/Spectrogram.cpp
    Source/Dsp/PitchDetector.h
    Source/Dsp/PitchDetector.cpp
    Source/Dsp/Features.h
    Source/Dsp/Features.cpp
    Source/Dsp/Filter.h
    Source/Dsp/Filter.cpp
    Source/Dsp/Generators.h
    Source/Dsp/Generators.cpp
)
target_include_directories(sv_core PUBLIC Source)
target_link_libraries(sv_core PUBLIC
    juce::juce_dsp
    juce::juce_audio_basics
)

# -----------------------------------------------------------------------------
# DSP test suite (console app, no GUI)
if(SIGNALVIS_BUILD_TESTS)
    juce_add_console_app(SignalVisualizerTests
        PRODUCT_NAME "SignalVisualizerTests"
    )
    target_sources(SignalVisualizerTests PRIVATE
        Tests/TestsMain.cpp
        Tests/DspTests.cpp
        Tests/SignalPlayerTests.cpp
        Source/Audio/SignalPlayer.cpp
    )
    target_link_libraries(SignalVisualizerTests PRIVATE sv_core juce::juce_core juce::juce_audio_devices)
endif()

# -----------------------------------------------------------------------------
# GUI application
if(SIGNALVIS_BUILD_APP)
    juce_add_gui_app(SignalVisualizer
        PRODUCT_NAME "Signal Visualizer"
        COMPANY_NAME "SignalVisualizer"
        MICROPHONE_PERMISSION_ENABLED TRUE
        MICROPHONE_PERMISSION_TEXT "Signal Visualizer records audio from your microphone."
    )
    target_sources(SignalVisualizer PRIVATE
        Source/App/Main.cpp
        Source/App/MainWindow.cpp
        Source/App/WindowRegistry.cpp
        Source/Audio/AudioEngine.cpp
        Source/Audio/SignalPlayer.cpp
        Source/Audio/Recorder.cpp
        Source/Audio/LiveSpectrumSource.cpp
        Source/UI/Plot.cpp
        Source/UI/AnalysisWindow.cpp
        Source/UI/HelpWindow.cpp
        Source/Windows/GeneratorWindows.cpp
        Source/Windows/LoadWindow.cpp
        Source/Windows/RecordWindow.cpp
        Source/Windows/TunerWindow.cpp
        Source/Windows/ExamplesWindow.cpp
    )
    target_link_libraries(SignalVisualizer PRIVATE
        sv_core
        juce::juce_gui_extra
        juce::juce_audio_devices
        juce::juce_audio_formats
    )
    target_compile_definitions(SignalVisualizer PRIVATE
        JUCE_APPLICATION_NAME_STRING="Signal Visualizer"
        JUCE_APPLICATION_VERSION_STRING="1.0.0"
    )
endif()
