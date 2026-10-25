#include "TestRunner.h"

#include <juce_core/juce_core.h>

int main (int argc, char** argv)
{
    juce::ignoreUnused (argc, argv);
    return test::Registry::get().runAll();
}
