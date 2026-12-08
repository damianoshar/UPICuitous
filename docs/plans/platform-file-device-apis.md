# The file and device platform APIs

The architecture note for R7.3. It describes the boundary R7.3 introduced -
the folders the app uses, the file chooser and the MIDI device list - as it
is after that phase.

> **R7.3 gave the shell's platform calls two named edges.** The folders come
> from `ApplicationPaths`; every chooser goes through `FilePickerService`.
> The two older edges stay where they were: `PickedFile` is the file's
> content (a local file or a provider document), and `MidiHub` is the MIDI
> device.

## The boundary

```
Source/ApplicationPaths.h       the app's folders: the application-data
                                root, the recovery folder, the library
                                folder, documents, home and temp
Source/FilePickerService.h      the chooser: the request (title, initial
                                folder, pattern, flags), the lifetime, and
                                the URL result
Source/PickedFile.h             the picked content: a local file in place, a
                                provider document copied to a local file
Source/MidiHub.h                the MIDI device list and the open device
```

The review's R078 names four adapters: `FilePickerService`,
`PlatformFileService`, `ApplicationPaths` and `MidiDeviceAdapter`. Two of
them already existed under other names: `PickedFile` is the platform file
service (the desktop file / Android provider split), and `MidiHub` is the
MIDI device adapter (the device list, the open/close and the fake device the
suite uses). R7.3 adds the two that were missing and leaves the two that
were already there alone.

## What moves

- The folder expressions: `recoveryDirectory()` and the library root built
  `<userApplicationData>/UPICuitous/...` themselves; the shell built
  `<userDocuments>` and `<userHome>` at every chooser. They now come from
  `ApplicationPaths`.
- The chooser: eight call sites each built a `juce::FileChooser`, captured
  the `shared_ptr` in the callback to keep it alive, and read
  `getURLResult()`. `FilePickerService` owns the construction, the lifetime
  and the URL read.

## What stays

- The shell's words: every title, initial folder and pattern is unchanged.
- The shell's handling of the result: the safe pointer, the provider copy
  (`PickedFile`), the extension rule (`pickedURLWithExtension`), the
  temporary stems folder and the jobs.
- The MIDI hub: the device list, the open/start rule and the fake device.
- The two path edges: `upic::recoveryDirectory()` and
  `library_repository::rootFolder()` keep their names and delegate to
  `ApplicationPaths`.

## The picker contract

- The request is a title, an initial `juce::File`, a pattern and the
  `FileBrowserComponent` flags. `openFile()` asks for `openMode |
  canSelectFiles`; `saveFile()` for `saveMode | canSelectFiles`;
  `chooseDirectory()` for `openMode | canSelectDirectories`.
- The completion receives a `juce::URL`, never a `juce::File`. A local file
  is a `file://` URL; Android's document provider is a `content://` URL; a
  cancelled chooser is an invalid URL. The service reads `getURLResult()`
  once, so a call site cannot regress to `getResult()`, which drops the
  provider URL.
- The chooser outlives the selection: the default launcher captures the
  `shared_ptr` in JUCE's callback, the same rule the old call sites wrote
  out eight times.

## The lifetime

`FilePickerService` is a header-only namespace, not an object: the shell has
no picker state to own. The test seam is a launcher override; the selftest
installs one that records the request (or completes with a chosen URL) and
never opens a dialog. Production code never calls the seam.

## The suite

`Source/SelfTests/SelfTestPlatformAdapters.cpp` grew from 0 to 9 checks at the
characterization and to 22 with the move (4,245 -> 4,254 -> 4,267).

The characterization wrote the old edges down: the recovery folder, the
library folder, that they are separate and share the app root; a plain file
URL is local, a provider URL is not; the local extension is forced and the
provider name is kept; the MIDI device list is JUCE's list.

The move added the paths' own values (the app-data root, recovery, library,
documents, home, temp), the picker's three requests, the URL the completion
receives, the cancelled chooser, and the two shell dialogs the suite can
reach without a window: the save dialog and the Scala import. Both go
through the picker with the old title, initial folder and pattern.

## The suite has teeth

Two perturbations make 1 check fail each: changing `chooseDirectory()`'s
flags to `saveMode` fails "the file picker asks for a folder"; changing the
shell's save initial file (dropping the `piece.upic.json` name) fails "the
shell's save dialog goes through the file picker". Both were run, then
reverted.

## What is not covered yet

The real chooser is JUCE's and needs a window; the suite records the
request, it does not open the dialog. Because the fake launcher replaces the
default one, the default launcher's `getURLResult()` read is not exercised
by the suite either: the completion contract is pinned, the single URL read
inside the default launcher is not. The provider path is Android's; the
suite classifies a `content://` URL but does not read or write one on this
machine. A live MIDI device is not opened; the suite pins the device list
and the hub's fake device, not a keyboard. The Android window adapter
(R077) is deferred: the Windows-only gate cannot compile the JUCE_ANDROID
branch, and the Android project is frozen/stale.

## Files

- `Source/ApplicationPaths.h` - the folders.
- `Source/FilePickerService.h` - the chooser.
- `Source/SelfTests/SelfTestPlatformAdapters.cpp` - the suite.
