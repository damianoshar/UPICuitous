# Host follow-ups on fix/u-series-followups

This is the branch record for the non-Lab work. The separate documentation repository tracks acceptance on main.

## Host architecture

M33 moves rendering, preparation, voice storage, input and transport state into `ApplicationAudio`. The plugin session starts with a piece model and an audio runtime. The host can restore state and negotiate latency before the first window opens. Audio processing never calls the presentation object.

The first window requests editor content from the processor, which supplies the presentation factory. The editor adopts the existing piece and playhead. After this handoff the processor keeps the editor content alive across window closures, so future edits, state loads and the latency callback reach the same model. The adapter in `PluginPresentation.cpp` is the production plugin file that includes the desktop shell. The host still defaults to internal transport. The headless rendering test starts that transport through a fixture.

M34 moves the host fixtures to `SelfTests/HostTestAccess.h`. The screenshot harness can open a piece, inspect a page, seek and request a preview in shipping builds. Development fixtures also exercise the production projection functions. The standalone shell keeps its controls and editor layout. The visual suites construct real windows through `SelfTests/TestWindow.h`. Tests that access shell internals still rebuild when its header changes.

| Measure | Branch base 4bdfa4f | After extraction |
| --- | ---: | ---: |
| Lines in MainComponent.h | 2850 | 2270 |
| Public or private methods with a ForTest suffix | 48 | 0 |
| Files directly including MainComponent.h in Source and Plugin | 84 | 71 |
| Direct includes from Source/SelfTests | 68 | 55 |

The header forward-declares the runtime. Changes to callback implementation stay in `ApplicationAudio.cpp`. DSP, cursor, pitch and tuning checks compile in `SelfTestEngineCore.cpp` without the desktop header. Boundary rules B13 and B14 check the plugin and shell includes and prevent fixture methods from returning to the shell.

## Other host work

| Items | Branch behavior |
| --- | --- |
| H20 and H21 | Unchanged time fields retain exact values. Oversized blocks clear supplied outputs without advancing the render. |
| M82 through M84 | Pool overflow is reported, exact point times survive serialization and playback IDs are repaired before snapshot publication. |
| M85 through M87 | Offline voices are isolated. Time maps use the same near-zero rule. RIFF output is preflighted with a 64 KiB header reserve and a limit of 2,147,483,647 frames. |
| M10 | PM arcs support local operator envelopes, fixed routing and a custom matrix. |
| M11 | Companion integration is deferred. The opt-in [score sender](score-osc.md) remains available. |
| M73 | The optional ABI 1 adapter is restricted to private development builds. No GENDYN binary ships in the standard package. |
| F7 and F10 | Arc colours are shared by the canvas and list. [Network transport](network-transport.md) coordinates forward playback on a single page. |
| L6 | [Signing setup](windows-signing.md) requires a trusted certificate and protected release environment. The local archive and checksums are unsigned. |
| L19 | Host warning checks use Clang and GCC. Native macOS validation is outstanding. |

## Validation

- Run `scripts/check-boundaries.ps1` to check the fixtures, desktop dependency rules and project source lists.
- Build the Release standalone application with development checks enabled. Run `--selftest`, `--lab-workspace-check`, `--document-check docs/fixtures/compositionlab-alignment.json` and `--export-check docs/fixtures/compositionlab-alignment.json <output-directory>`.
- Build and run `UPICuitousSessionTest` to check state, rendering, release and re-preparation without linking the desktop shell or starting a message loop.
- Build and run `UPICuitousPluginSmokeTest` and validate the Release VST3 with pluginval at strictness 5.
- The Windows archive should contain the standalone executable and the complete VST3 folder. Verify both binaries and module metadata after extraction. A checksum alone cannot establish publisher identity.

## Results for a89e24c

The Windows standalone passed 7,223 checks with the deferred FM8 receiver excluded.
The document, export, workspace and screenshot commands exited successfully with
quoted paths. The plugin passed 67 smoke checks, the independent session test and
pluginval strictness 5. The boundary checker passed its 68 tests and reported no
violations across 14 rules. The separate private build passed 6,988 checks,
including the ABI version, missing-symbol and repeatability tests.

The stress run with 4,000 simultaneous arcs and 1,000 points per arc took
165 ms per 10.67 ms block while other work was running. This passes the suite's
regression threshold but exceeds the audio deadline. The suite does not establish
glitch-free playback at that load.

The Linux C++17 syntax passes for the host used GCC and Clang. Warnings remained
in the generated JUCE header and Composition Lab headers. No native macOS build,
trusted signing run or two-device multicast test was performed.

## Transport and packaging follow-up

With the transport changes through ed1cb3d, a paused follower retains a queued
seek across repeated stopped packets. A running seek accounts for time spent
waiting for the message thread. All 11 Linux transport checks passed, including
the UDP loopback. Windows passed 7,225 standalone checks, 67 plugin smoke checks,
the headless session test and pluginval at strictness 5. The 4,000-arc stress
case with 1,000 points per arc took 114.46 ms per 10.67 ms block.

The architecture checker now follows indirect host includes. Its 70 tests
passed under PowerShell 7 and the tree passed all 14 rules under both
PowerShell 7 and Windows PowerShell. The Windows workflow's packaging steps
passed locally. The verifier rejected eight invalid cases, including an
unsigned archive presented for signed verification. Trusted signing, native
macOS and physical two-device validation remain outstanding.

## Cross-platform host checks

The window fixture moved six visual suites and the test runner off
`MainComponent.h`. Following local includes through Source and Plugin, 61 of
117 translation units now depend on the shell, down from 68 at 470e2fa.
The plugin audio check drives preparation and release through JUCE's
`AudioSource` interface and observes the session's own runtime.

The GCC Release build without the optional Guerrero engine passed 6,414 checks
under Xvfb on Ubuntu 24.04. It used the real bank-sheet renderer, counted
each of 42 chip colours on one sheet and found zero pixels of the last chip
on the first sheet. The scrub probe measures the theme colour across adjacent
rows outside the sieve zone. U40 checks both the platform's accumulator
precision and the original binary64 grid of 98,914 exact sample times.

The Linux warning checks covered the host with the optional engine enabled
using GCC and Clang. Composition Lab and generated headers remain outside the
host cleanup. GCC reported serial link-time optimization. The container had
no physical ALSA sequencer. A separate multicast run used two Linux containers
on a bridge with no default routes. Both endpoints started at 3.002 seconds
and handled one seek and one stop. This leaves physical device latency untested.

Windows Release passed 7,226 checks on repeat. The first run of this binary
measured a 13.69x ratio for 4,000 versus 400 simultaneous 20-point arcs,
above the 13x threshold. The repeat measured 11.13x with no threshold changes.
With 1,000 points per arc the repeat measured 99.24 ms per 10.67 ms block.
The plugin passed 67 smoke checks, the independent session test and pluginval
at strictness 5. The Windows ZIP remains unsigned.
