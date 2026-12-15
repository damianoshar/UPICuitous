#pragma once

// Phase 0: the composition lab shell reads the canonical composition document.
// The editing laboratory (score, generators, 3D, reductions) is Phase 2 and
// later.

#include "guerrero/core/Types.h"

#include <JuceHeader.h>

bool loadDocumentFile (const juce::File& file,
                       guerrero::Composition& out,
                       juce::String& error);

juce::String describeDocument (const guerrero::Composition& composition);

// A headless summary of the score data the view draws.
juce::String describeScore (const guerrero::Composition& composition);
