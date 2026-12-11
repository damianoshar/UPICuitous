# The WP7 self-test split

The architecture note for R8.4. It describes the split of `SelfTestWP7.cpp`
by behaviour as it is after that phase.

> **R8.4 split the 2,717-line WP7 test by behaviour without changing a
> check.** The file was one `runWP7Checks` function with seven numbered
> section blocks; it is now a 37-line aggregator over six behaviour headers
> plus a shared fixture header. The check bodies, their names and their order
> are unchanged.

## Why header-only

The Android CMake list names `Source/SelfTests/SelfTestWP7.cpp` as the WP7 test
translation unit and cannot be edited in this wave. A new `Source/*.cpp`
would be invisible to that build, so the split is header-only:
`SelfTestWP7.cpp` includes the seven headers and remains the one translation
unit. The `.jucer` lists the headers; B3/B5 still see 90 source files.

## The split

| Header | Sections | Body lines |
|---|---|---|
| `SelfTestWP7Shared.h` | the fixture: temp library root, payload builders, selectors | 313 |
| `SelfTestWP7Library.h` | 1. the five formats round-trip and the exact schema; 2. the refusals | 436 |
| `SelfTestWP7Analysis.h` | 3. the 441 Hz cycle, determinism, the RMS/Peak contours and caps | 149 |
| `SelfTestWP7Panel.h` | 4. the extraction panel: capture, A/B preview, saves, invalidation | 549 |
| `SelfTestWP7Commands.h` | 5. publish, import, one transaction, destination-bound tables, caps | 513 |
| `SelfTestWP7Independence.h` | 6. the piece does not depend on the library | 605 |
| `SelfTestWP7Realtime.h` | 7. the preview snapshot renders without an allocation | 123 |

The section bodies are extracted by line range from the committed file; the
split does not edit a check. Sections 1 and 2 are contiguous, so they share
one header. The other sections each get their own header.

Each behaviour header defines an inline function in `upic`
(`runWP7LibraryChecks`, `runWP7AnalysisChecks`, `runWP7PanelChecks`,
`runWP7CommandsChecks`, `runWP7IndependenceChecks`, `runWP7RealtimeChecks`).
Each function recreates the small `check` lambda that forwards to
`SelfTest::check`; the bodies use it exactly as before.

## The aggregator

`runWP7Checks` keeps its signature and its place in `SelfTest.h`. It calls
the six functions in section order inside the original `try`, and keeps the
original `catch` blocks and the cleanup (`clearRootForTest()` and the temp
folder's removal). An exception in any section therefore still stops the
run and reports `wp7: no exception`, exactly as before.

## The proof

The suite is 4,267/4,267 before and after. The PASS log is compared
line-for-line: all 4,267 check names and their order are identical. The only
textual differences are the measured details in the brackets (block counts,
MB, ms, ratios), which vary from run to run. No check was added, removed or
reordered.

## What stays

The `runWP7Checks` declaration in `SelfTest.h`; the runner's call order; the
check bodies; the test doors; the fixtures; the golden render hash
`0x6d7571bdd80e3cd9`; the legacy fixture.

## What is not covered

This is an organizational split, not a separate test target: the seven
headers still compile into one translation unit. A headless domain-only
target is R089's business and is not part of this wave. The Android list is
not edited; the app and plugin builds compile the same translation unit as
before.

## Files

- `Source/SelfTests/SelfTestWP7.cpp` - the 37-line aggregator.
- `Source/SelfTests/SelfTestWP7Shared.h` - the shared fixture.
- `Source/SelfTests/SelfTestWP7Library.h`, `SelfTestWP7Analysis.h`,
  `SelfTestWP7Panel.h`, `SelfTestWP7Commands.h`,
  `SelfTestWP7Independence.h`, `SelfTestWP7Realtime.h` - the six behaviour
  headers.
