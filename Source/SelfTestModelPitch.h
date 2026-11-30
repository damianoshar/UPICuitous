#pragma once

//==============================================================================
// The model's pitch checks (R8.2).
//
// The pitch transformations, the model's math and the sieve. The checks
// themselves still live in SelfTestModel.cpp; this header is the seam the
// split moves them to. The split is header-only because the Android source
// list names SelfTestModel.cpp as the one translation unit.
