#pragma once

//==============================================================================
// The WP7 realtime checks (R8.4).
//
// The extraction preview snapshot renders with no allocation on the audio
// thread. The checks themselves still live in SelfTestWP7.cpp; this header
// is the seam the split moves them to.
