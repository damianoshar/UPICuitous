#pragma once

//==============================================================================
// The audio path's threading checks (R8.3).
//
// The lock-free snapshot, the audio thread (no allocation) and the
// thread-shared values. The checks themselves still live in
// SelfTestAudio.cpp; this header is the seam the split moves them to. The
// split is header-only because the Android source list names
// SelfTestAudio.cpp as the one translation unit.
