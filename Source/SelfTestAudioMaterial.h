#pragma once

//==============================================================================
// The audio path's material checks (R8.3).
//
// The material's Ref (the UPIC's per-slot REF) and the material's own edits
// (the trim, the fades, the normalise gain and the slot's level). The checks
// themselves still live in SelfTestAudio.cpp; this header is the seam the
// split moves them to.
