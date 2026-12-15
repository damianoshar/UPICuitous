# Merging `origin/main` back into the stabilization branch

The branch (`damianoshar-document-v1-2-stabilization`) forked at `88f8bb1`
(0.38.0) and carried 123 commits of host and CompositionLab work while
`origin/main` moved 50 commits ahead (`ec08737`, 0.38.1 — withdrawn). The
branch is the line that still has the app, the plugin and the lab together;
main is the app/plugin line with the self-tests moved out of the flat
`Source/` tree.

This record covers the merge, the three conflicts it raised, the port of the
added checks onto the new test-hook boundary, and the gates that were run.

## What upstream did

- `c2c6186` moved every self-test into `Source/SelfTests/` (95 renames).
- `6be9d34`..`5a62b7b` collapsed the `*ForTest` mirrors: one
  `friend struct SelfTestAccess;` in `MainComponent` and the bodies in
  `Source/SelfTests/SelfTestAccess.h`. B7 (`8a5d27b`) enforces the rule.
- `7d3b63b` removed the FPGA golden dump (`--golden-dump`) from the app.
- `a9b6d55`, `7b25d63`, `166f041` withdrew 0.38.1 and moved the version
  numbers to a script.

Git followed all 95 renames by itself, so the branch did not need to move
its suite first.

## The merge

`git merge --no-ff origin/main` on top of `7eb46b7` (a merge, not a rebase:
the 123 local commits keep their ids and nothing is rewritten). Three files
conflicted; the rest auto-merged, including our Guerrero registrations in
`Source/SelfTests/SelfTest.cpp` and the `GuerreroImport` allowance in the
boundary script.

| file | resolution |
| --- | --- |
| `Source/MainComponent.h` | Take upstream's deletion of the 496-hook block; keep `pageIdForTest` and `pageCountWithIdsForTest` (they read the page ids, not the UI, and the branch's page-identity checks need them). |
| `Source/Main.cpp` | Take upstream (no `--golden-dump`); keep `--document-check` and `--device-check`; the include is `"SelfTests/SelfTest.h"`. |
| `UPICuitous.jucer` | Take upstream's `SelfTests` group; add the 17 Guerrero production entries and `SelfTestGuerrero.cpp` (now `Source/SelfTests/`). |

`SelfTestGuerrero.cpp` moved into `Source/SelfTests/`, its includes became
`../…`, and the root and Android source lists point at the new path.

## Porting the added checks

The removed hooks the added checks used now go through `SelfTestAccess`:

| old hook | now |
| --- | --- |
| `arcCountForTest()` | `SelfTestAccess::pageArcCount (mc, currentPage (mc))` |
| `scoreEditorForTest()` | `SelfTestAccess::scoreEditor (mc)` |
| `selectArcsAndSyncForTest (ids)` | `SelfTestAccess::selectArcsAndSync (mc, ids)` |
| `transportStoppingForTest()` | `SelfTestAccess::stopPending (mc)` |
| `clickPlayForTest()` / `isPlayingForTest()` | `clickPlay` / `isPlaying` |
| `stopPlaybackForTest()` | `clickStop` |
| `pageCountForTest()` / `pageDurationForTest()` | `pageCount` / the new `pageDuration` helper |

`SelfTestAccess` already had `scoreEditor`; the duplicate the port added was
removed. The `*ForTest` names that remain are ours on the Guerrero classes
(`GuerreroWorkbench`, `GuerreroDialog`, `ScoreEditor`) and on the shell
(`addPageCopyForTest`, `transformPageForTest`, the page dates and the
screenshot harness's `pageForTest`/`seekPlayheadForTest`).

## A latent stack overflow, found by the merge

With the tests moved and the merged suite compiled, the Release app's
`--selftest` died with `0xc00000fd` (stack overflow) before printing a
single Guerrero check. The trace (added to `SelfTest::writeLine` behind
`UPIC_SELFTEST_ECHO`, and kept: it costs one `getenv` per log line and
shows where a run died) put the crash at the prologue of
`runGuerreroChecks`.

The cause was ours: `runGuerreroChecks` held 26 `MainComponent` locals in
one function, and the whole suite 31. `MainComponent` owns the editors,
panels and buffers, so the release frame outgrew the stock 1 MB stack. The
ASan build hid it (that pass links `/STACK:16777216`).

All 31 Guerrero fixtures are now heap-owned and driven through a reference:

```cpp
auto mcOwner = std::make_unique<MainComponent>();
auto& mc = *mcOwner;   // the call sites below are unchanged
```

No shipping-binary flag was changed to paper over it.

## Gates

| gate | result |
| --- | --- |
| Release `--selftest` (stock 1 MB stack) | 4,788 passed, 0 failed |
| ASan host `--selftest` | 4,786 passed, 0 failed (the two WP10 working-set ceilings are skipped under `UPIC_ASAN`) |
| `check-boundaries.ps1` | 37/37 rule self-tests, 7 rules, 0 violations |
| Engine `guerrero_test` | 101 passed, 0 failed |
| Engine CTest | 3/3 |
| VST3 build + 39-check smoke | 39/39 |
| pluginval strictness 5 | SUCCESS |

The Release pass also ran the capacity benches (4,000 arcs × 20 and × 1000
points) inside the suite's own budgets.
