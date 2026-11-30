#pragma once

//==============================================================================
// The model's format checks (R8.2).
//
// The WP10 format lifts: the envelope bank, the page's arc count, the
// wavetable's sample count and the page duration. The checks themselves still
// live in SelfTestModel.cpp; this header is the seam the split moves them to.
