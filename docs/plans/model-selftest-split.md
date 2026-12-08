# The model self-test split

The architecture note for R8.2. It describes the split of
`SelfTestModel.cpp` into subsystem headers as it is after that phase.

> **R8.2 split the 4,831-line model test by subsystem without changing a
> check.** The file is now a 16-line aggregator over eight headers; the
> check bodies, their names and their order are unchanged.

## Why header-only

The Android CMake list names `Source/SelfTests/SelfTestModel.cpp` as the one model-test
translation unit and cannot be edited in this wave. A new `Source/*.cpp`
would be invisible to that build, so the split is header-only:
`SelfTestModel.cpp` includes the eight headers and remains the one
translation unit. The `.jucer` lists the headers; B3/B5 still see 90 source
files.

## The split

| Header | Checks | Lines (body) |
|---|---|---|
| `SelfTestModelPitch.h` | transform, model math, sieve | 927 |
| `SelfTestModelTuning.h` | tuning | 191 |
| `SelfTestModelLibrary.h` | wavetable/envelope library, frequency tables, amplitude tables | 841 |
| `SelfTestModelStructure.h` | groups, sequences | 557 |
| `SelfTestModelModulation.h` | modulation, modulation semantics, channel model, channel commands | 584 |
| `SelfTestModelPerformance.h` | WP8 transforms, commands, performance view | 425 |
| `SelfTestModelWorkspace.h` | WP9 curve, Convert As, workspace | 647 |
| `SelfTestModelFormat.h` | WP10 envelope, arc, wave, page | 639 |

The bodies are extracted by line range from the committed file; the split
does not edit a check. Each header is self-contained: it includes the JUCE
umbrella, `SelfTest.h`, the model headers and `<set>`. `SelfTestModel.cpp`
keeps the model's comment and includes the eight headers in their original
order.

## The proof

The suite is 4,267/4,267 before and after. The PASS log is compared
line-for-line: all 4,267 check names and their order are identical. The only
textual differences are the measured details in the brackets (block counts,
MB, ms, ratios), which vary from run to run. No check was added, removed or
reordered.

## What stays

The runner (`SelfTest.cpp`) calls the same 23 `run*Checks` functions in the
same order. The function declarations in `SelfTest.h` are unchanged. The
check bodies are the committed ones. The test doors, the fixtures and the
golden render are untouched.

## What is not covered

This is an organizational split, not a separate test target: the eight
headers still compile into one translation unit. A headless domain-only
target is R089's business and is not part of this wave. The Android list is
not edited; the app and plugin builds compile the same translation unit as
before.

## Files

- `Source/SelfTests/SelfTestModel.cpp` - the 16-line aggregator.
- `Source/SelfTests/SelfTestModelPitch.h`, `SelfTestModelTuning.h`,
  `SelfTestModelLibrary.h`, `SelfTestModelStructure.h`,
  `SelfTestModelModulation.h`, `SelfTestModelPerformance.h`,
  `SelfTestModelWorkspace.h`, `SelfTestModelFormat.h` - the eight subsystem
  headers.
