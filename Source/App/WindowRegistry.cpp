#include "WindowRegistry.h"

namespace sv
{
std::function<void (juce::DocumentWindow*)> WindowRegistry::registrar;
} // namespace sv
