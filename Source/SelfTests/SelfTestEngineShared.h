#pragma once

//==============================================================================
// The engine checks' shared fixture (R8.3).
//
// The material's Ref is the slot's, so a test that means 'the arc is at ratio 1..8' puts the Ref on every slot.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include <cstdint>
#include <cstring>
#include "../AllocCounter.h"
#include "../PageCodec.h"


// M5: the material's Ref is the SLOT's (the material's base pitch - the
// UPIC's per-slot REF), so the engine's ratio is arcPitch / slotRef. A
// test that means "the arc is at ratio 1..8" therefore has to put the Ref
// on the slot, not on the arc. This gives every slot the same Ref.
static std::vector<upic::SampleSlot> withSlotRef (const std::vector<upic::SampleSlot>& in,
                                                   double ref)
{
    std::vector<upic::SampleSlot> out = in;
    for (auto& s : out) s.refFreq = ref;
    return out;
}
