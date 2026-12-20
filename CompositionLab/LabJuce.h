#pragma once

// The composition laboratory's JUCE umbrella header.
//
// The lab UI lives in the `upic_lab_ui` static library, which is a plain
// CMake target rather than a juce_add_* target, so it has no generated
// JuceHeader.h of its own. CMakeLists.txt copies this file into the build
// tree as upic_lab_ui_juce/JuceHeader.h; that is the header the laboratory's
// UI sources include. The standalone CompositionLab executable's Main.cpp
// keeps the generated JuceHeader.h. The module list matches the modules the
// lab target links.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>

#if ! DONT_SET_USING_JUCE_NAMESPACE
 using namespace juce;
#endif
