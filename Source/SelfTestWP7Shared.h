#pragma once

//==============================================================================
// The WP7 checks' shared fixture (R8.4).
//
// The temp library root, the payload builders and the panel selectors. The
// checks themselves still live in SelfTestWP7.cpp; this header is the seam
// the split moves them to. The split is header-only because the Android
// source list names SelfTestWP7.cpp as the one translation unit.
