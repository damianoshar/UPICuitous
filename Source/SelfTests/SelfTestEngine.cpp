//==============================================================================
// The engine and the maths: the pitch and the envelope curves, the offline
// render, the cursor render path, the continuity of the output and the
// per-arc overrides.
//
// R8.3: the checks are split by behaviour into the headers below. This file
// stays the one translation unit the Android source list names.

#include "SelfTestEngineShared.h"
#include "SelfTestEngineDsp.h"
#include "SelfTestEngineCursor.h"
#include "SelfTestEngineContinuity.h"
#include "SelfTestEngineGolden.h"
