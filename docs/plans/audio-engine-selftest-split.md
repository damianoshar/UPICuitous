# The audio and engine self-test split

The architecture note for R8.3. It describes the split of `SelfTestAudio.cpp`
and `SelfTestEngine.cpp` into subsystem headers as it is after that phase.

> **R8.3 split the 2,982-line audio test and the 1,585-line engine test by
> behaviour without changing a check.** Each file is now a 13-line
> aggregator over five headers; the check bodies, their names and their order
> are unchanged.

## Why header-only

The Android CMake list names `Source/SelfTests/SelfTestAudio.cpp` and
`Source/SelfTests/SelfTestEngine.cpp` as the audio and engine test translation units
and cannot be edited in this wave. A new `Source/*.cpp` would be invisible to
that build, so the split is header-only: each `.cpp` includes its five
headers and remains the one translation unit. The `.jucer` lists the
headers; B3/B5 still see 90 source files.

## The split

### Audio (`SelfTestAudio.cpp`, 2,982 lines)

| Header | Checks | Lines (body) |
|---|---|---|
| `SelfTestAudioThread.h` | the audio thread (no allocation), the thread-shared values | 636 |
| `SelfTestAudioLive.h` | the live input, its reverse and the live path | 653 |
| `SelfTestAudioRealtime.h` | the realtime render and the allocation guard | 225 |
| `SelfTestAudioTransport.h` | the transport (the signed playhead and the tape) and its state machine | 958 |
| `SelfTestAudioMaterial.h` | the material's Ref and the material's own edits | 496 |

The transport header carries two non-contiguous ranges: the material checks
sit between the transport checks and the transport state checks in the
source file. The extraction reads the two ranges in order.

### Engine (`SelfTestEngine.cpp`, 1,585 lines)

| Header | Checks | Lines (body) |
|---|---|---|
| `SelfTestEngineShared.h` | the shared fixture (`withSlotRef`) | 11 |
| `SelfTestEngineDsp.h` | the pitch and envelope curves and the offline render | 388 |
| `SelfTestEngineCursor.h` | the cursor render path | 84 |
| `SelfTestEngineContinuity.h` | the continuity of the output and the per-arc overrides | 401 |
| `SelfTestEngineGolden.h` | the golden render and the channel routing | 687 |

`withSlotRef` is used by two check groups, so it moves to its own header
rather than being duplicated. `SelfTestEngineDsp.h` and
`SelfTestEngineContinuity.h` include it.

The bodies are extracted by line range from the committed files; the split
does not edit a check. Each header is self-contained: it includes the JUCE
umbrella, `SelfTest.h`, the model headers it needs and the standard headers.
Each `.cpp` keeps its file comment and includes its headers in their
original order.

## The proof

The suite is 4,267/4,267 before and after. The PASS log is compared
line-for-line: all 4,267 check names and their order are identical. The only
textual differences are the measured details in the brackets (block counts,
MB, ms, ratios), which vary from run to run. No check was added, removed or
reordered.

## What stays

The runner (`SelfTest.cpp`) calls the same `run*Checks` functions in the same
order: seven audio functions and six engine functions. The function
declarations in `SelfTest.h` are unchanged. The check bodies are the
committed ones. The test doors, the fixtures, the golden render hash
`0x6d7571bdd80e3cd9` and the legacy fixture are untouched.

## What is not covered

This is an organizational split, not a separate test target: each pair of
headers still compiles into one translation unit. A headless domain-only
target is R089's business and is not part of this wave. The Android list is
not edited; the app and plugin builds compile the same translation units as
before.

## Files

- `Source/SelfTests/SelfTestAudio.cpp` - the 13-line aggregator.
- `Source/SelfTests/SelfTestAudioThread.h`, `SelfTestAudioLive.h`,
  `SelfTestAudioRealtime.h`, `SelfTestAudioTransport.h`,
  `SelfTestAudioMaterial.h` - the five audio headers.
- `Source/SelfTests/SelfTestEngine.cpp` - the 13-line aggregator.
- `Source/SelfTests/SelfTestEngineShared.h`, `SelfTestEngineDsp.h`,
  `SelfTestEngineCursor.h`, `SelfTestEngineContinuity.h`,
  `SelfTestEngineGolden.h` - the five engine headers.
