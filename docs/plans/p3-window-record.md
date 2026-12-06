# P3 real-window record (stand-alone, Windows)

**Class:** W (real window)
**Build:** UPICuitous 0.38.0, host `0856389` (Release, `UPIC_ALLOW_TEST_HOOKS=ON`)
**Engine:** `1cc5b58` (`gurrero`, master)
**Date:** 2026-12-03 to 2026-12-05
**Observer:** Damianos
**Machine / OS / display scaling:** Windows stand-alone; layout checked at the current scaling and at 150 % and 200 %

> **Rebase note (2026-12-06).** The branch was rebased onto
> `origin/main` (`88f8bb1`); the commit ids below are the rebased
> equivalents. The pre-rebase history is preserved at tag
> `pre-rebase-20261206`, and the rebased tree re-passes the headless
> gate at 4,766 checks.

A line is filled only from a W observation on this build. Anything not run stays
"not run"; a partial pass stays partial.

## 4. Real-window checklist

| # | Item | Result | Notes |
|---|---|---|---|
| 1 | Launch and layout (100/150/200 % DPI, minimum size) | pass | The window opens at the default size and the toolbar, score, panels and workbench lay out without clipping or overlap, at the current DPI and at 150 % and 200 %; the actions stay reachable at the minimum size. Two workbench defects found here were fixed: an empty Geometry/Rhythm/Masses tab reserved a blank canvas band, and a tab switch did not repaint (`3531446`). |
| 2 | Audio (device opens, click-free, a page renders, SR/buffer changes) | pass | The output device opens; the sample rate and the buffer size change and take effect; Play/Stop are click-free and the loaded composition renders. |
| 3 | Document flow (load, header counts/revision/identity, project threads/form/events, stale badge + re-bake, undo/redo) | pass | Loaded `p3-document.json` (1 envelope, 1 seed, 1 thread, 2 events, 1 mass, 1 section); the header reports the counts, revision and identity. The projections add one arc each: threads +1, form +1 (the form arc lies on the thread arc — same geometry), events +1 (the 440 Hz note; the rest is counted and omitted). A knot edit makes the projection stale and Re-bake clears it; a **thread**-knot edit plus Re-bake changes the arc (an envelope edit correctly leaves the thread arc alone — a thread stores its own knots). Undo/redo step one edit each. A defect found here was fixed in `a46271b`: loading published the event layer, which played an invisible 440 Hz note on every Play from beat zero; it now follows the playhead and the score draws the sounded events as markers. |
| 4 | Workbench (open, five tabs, one edit per tab, a refusal, Escape) | pass | All five tabs lay out and edit; the Geometry knot edit, Rhythm preview/event/material, Voices transform/undo, Masses apply/preview, and Form plan/section/schedule/provenance all apply. A refused knot edit shows a message and changes nothing; Escape closes. Three defects found and fixed: the pickers were not all rebuilt, so threads duplicated and Voices reported no thread (`183d400`); a thread added from Geometry had voice 0, so the Rhythm realisation refused it (`c5e9ec9`); and the preview's generated ids started at 1 and collided with existing rhythm provenance (`c5e9ec9`). The mass canvas draws the realised knots; the fixture's straight two-point thread is linear by nature. |
| 5 | Export (MIDI + MusicXML, the inspector's losses, open in a named DAW and notation app) | partial | The inspector opened and listed the arcs/notes and the loss matrix. Both files wrote: the MIDI is format 1 — a tempo track plus five `Arc N (Osc)` tracks, 120 BPM, 480 ppq, 82 note-ons; the MusicXML is five parts × 15 measures of 4/4 at 120 BPM, 125 pitched notes and 24 rests. The extra pitched notes over the MIDI's 82 are the documented bar-crossing ties (86 tie elements = 43 continuations). Opening the files in a named DAW/notation app was **not run**. |
| 6 | Files (save/reopen with projected arcs, sidecar + provenance survive, failed load leaves state) | pass | Saved a piece with the projected arcs and reopened it: the arcs, the document sidecar and the provenance survive. Opening a broken file is refused and the piece is kept; the refusal now shows a warning dialog (`226a253`) rather than only a four-second status line. |
| 7 | Keyboard and focus (shortcut map, overlay focus, no typing leaks to the canvas) | pass | Space toggles play/stop (`0856389` — it was never bound); Ctrl+Z / Ctrl+Shift+Z, Ctrl+A and Del work. Typing in a workbench text box stays in the box, Escape closes the workbench, and the Audio and MIDI + OSC overlays take focus and dismiss cleanly. |

## 7. Profiling records

| Scenario | Metric | Value | Build / date |
|---|---|---|---|
| Worst-case page | audio callback time, GUI frame time | not measured | |
| Dense Guerrero projection (hundreds of arcs) | projection time, undo time | not measured | |
| PM voices at the 64-voice pool | render time per block | not measured | |
| Idle GUI with the workbench open | frame time, memory | not measured | |

## Notes

_One line per observation, describing what was actually seen._
