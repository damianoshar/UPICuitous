#pragma once

//==============================================================================
// The WP7 independence checks (R8.4).
//
// The piece does not depend on the library: deleting the folder changes
// neither the piece nor its banks. The checks themselves still live in
// SelfTestWP7.cpp; this header is the seam the split moves them to.
