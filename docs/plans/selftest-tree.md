# The self-test tree

The architecture note for the phase that moved the headless checks out of
the flat `Source/` directory. It describes the tree as it is after that
phase, and the build machinery that keeps the move invisible to the gate.

> **The 95 `SelfTest*` files moved to `Source/SelfTests/` without changing a
> check.** The suite is still the app's `--selftest` mode; the runner, the
> check bodies, their names and their order are unchanged.

## Why the move

Before the phase `Source/` held 90 `.cpp` files, 69 of them `SelfTest*.cpp`,
and 142 headers, 26 of them test headers. The production tree was the
minority of the directory, and the Projucer project was one flat `Source`
group. The naming made the test files findable, but the directory and the
IDE did not separate them.

The move gives the checks their own directory and their own group in
`UPICuitous.jucer`. It does not split the build target: `--selftest` is
still a mode of the app, so the standalone and Debug builds link the checks
and the VST3 target does not. A separate test target is a later phase; it
needs the Projucer app target split and an Android list that leaves the
checks out.

## The tree

```
Source/                 the app and the shared engine/UI
  SelfTests/            the headless checks
    SelfTest.cpp/.h     the runner (the checks register here)
    SelfTest*.cpp       69 check translation units
    SelfTest*.h         26 check headers
```

The `.jucer` carries a `SelfTests` group inside the existing `Source` group.
The file ids, the `compile` flags and the file names are the old ones; only
the `file=` path gained the `SelfTests/` segment. The WP7 check block, which
sat after the MainComponent files, moved into the group as well, so the
whole suite is one contiguous group. The build does not depend on the order.

## The includes

A moved check file reaches the production headers through `../`:

```cpp
#include "SelfTest.h"          // the runner, in the same directory
#include "../MainComponent.h"  // a production header, one level up
#include "../UpicModel.h"
```

The alternative - adding `Source/` to the include path of every build -
was rejected in this phase because `Builds/Android/app/CMakeLists.txt` must
not be edited. The generated Android file would not see a new include path,
and a Projucer resave would not be the only writer of that file. `../`
is resolved relative to the including file, so it works in the Projucer
MSBuild project, the root CMake build and the Android CMake build with no
new setting anywhere. `Source/Main.cpp` includes `SelfTests/SelfTest.h`.

## The build machinery

- **Root `CMakeLists.txt`** uses `file(GLOB_RECURSE ... Source/*.cpp
  Source/*.h)`, so the moved files are already in the app target. The
  Windows, Linux and macOS CI builds need no change.
- **`Plugin/CMakeLists.txt`** lists the 20 production translation units
  explicitly and never named a `SelfTest*` file, so the VST3 target is
  unchanged.
- **`UPICuitous.jucer`** is the source of truth. Its `SelfTests` group holds
  the 95 files, and the generated Visual Studio project follows on the next
  resave.
- **`scripts/android_sources.ps1`** now keeps the path under `Source/`
  (`SelfTests/SelfTest.cpp`) instead of the leaf name, so a synced
  `Builds/Android/app/CMakeLists.txt` points at the moved files. The
  committed snapshot is deliberately left untouched: the Android CI runs
  `fix_android.ps1 -SyncSources` before the build.
- **`scripts/check-boundaries.ps1`** recurses into `Source/SelfTests/` for
  the source list, reads a Visual Studio entry with a subdirectory, and
  compares the Android and Visual Studio lists by leaf name. B3/B5/B6 still
  see the same 90 `.cpp` files.

## What did not change

- The 4,305 checks and their order.
- The runner and the `--selftest` entry point in `Source/Main.cpp`.
- The app and plugin targets: the app still links the checks, the VST3
  still does not.
- `.upic.json` compatibility and the legacy v0.29 fixture.
- The check counts in the README and the `.jucer`'s file count.

## The gate

- App selftest: 4,305/4,305.
- Legacy v0.29 fixture: `8BF28ABA7975825321703D61D5E984B7280757523665424162BAD4D11EDB7BB9`.
- Plugin: 0.38.0.
- Plugin smoke test: 39/39.
- pluginval, strictness 5: SUCCESS.
- Dependency boundaries: 31/31 checker self-tests, 6 rules / 0 violations,
  90 source files.

The Windows gate builds the Projucer-generated project. The `.jucer` group
and paths are the source of truth; the local generated project was brought
to the same paths for the gate, and a Projucer resave reproduces them.
