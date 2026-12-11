//==============================================================================
// The audio path: the lock-free snapshot, the audio thread (no allocation),
// the long jobs, the live input and the reverse, the realtime render and the
// transport (the signed playhead and the tape).
//
// R8.3: the checks are split by behaviour into the headers below. This file
// stays the one translation unit the Android source list names.

#include "SelfTestAudioThread.h"
#include "SelfTestAudioLive.h"
#include "SelfTestAudioRealtime.h"
#include "SelfTestAudioTransport.h"
#include "SelfTestAudioMaterial.h"
