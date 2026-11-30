#pragma once

//==============================================================================
// The audio path's transport checks (R8.3).
//
// The transport (the signed playhead and the tape) and its state machine.
// The checks themselves still live in SelfTestAudio.cpp; this header is the
// seam the split moves them to.
