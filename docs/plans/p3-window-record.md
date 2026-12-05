# P3 real-window record (stand-alone, Windows)

**Class:** W (real window)
**Build:** UPICuitous 0.38.0, host `d9942aa` (Release, `UPIC_ALLOW_TEST_HOOKS=ON`)
**Engine:** `1cc5b58` (`gurrero`, master)
**Date:** 2026-12-03
**Observer:** Damianos
**Machine / OS / display scaling:** _fill in per DPI pass_

A line is filled only from a W observation on this build. Anything not run stays
"not run"; a partial pass stays partial.

## 4. Real-window checklist

| # | Item | Result | Notes |
|---|---|---|---|
| 1 | Launch and layout (100/150/200 % DPI, minimum size) | partial | Pass at the current DPI: default window, toolbar/score/panels and the workbench lay out without clipping or overlap; actions reachable at the minimum size. The 150 % and 200 % DPI sweep and a separate minimum-size measurement were **not run**. Two workbench defects found here were fixed in `6f7aa55`: an empty Geometry/Rhythm/Masses tab reserved a blank canvas band (a "gap above the textbox"), and a tab switch did not repaint, leaving the previous canvas/buttons ghosted for ~2 s. Both re-checked: the band is content-gated and the switch is immediate. |
| 2 | Audio (device opens, click-free, a page renders, SR/buffer changes) | pass | The output device opens; the sample rate and the buffer size change and take effect; Play/Stop are click-free and the loaded composition renders. |
| 3 | Document flow (load, header counts/revision/identity, project threads/form/events, stale badge + re-bake, undo/redo) | pass | Loaded `p3-document.json` (1 envelope, 1 seed, 1 thread, 2 events, 1 mass, 1 section); the header reports the counts, revision and identity. The projections add one arc each: threads +1, form +1 (the form arc lies on the thread arc — same geometry), events +1 (the 440 Hz note; the rest is counted and omitted). A knot edit makes the projection stale and Re-bake clears it; a **thread**-knot edit plus Re-bake changes the arc (an envelope edit correctly leaves the thread arc alone — a thread stores its own knots). Undo/redo step one edit each. A defect found here was fixed in `af986d9`: loading published the event layer, which played an invisible 440 Hz note on every Play from beat zero; it now follows the playhead and the score draws the sounded events as markers. |
| 4 | Workbench (open, five tabs, one edit per tab, a refusal, Escape) | pass | All five tabs lay out and edit; the Geometry knot edit, Rhythm preview/event/material, Voices transform/undo, Masses apply/preview, and Form plan/section/schedule/provenance all apply. A refused knot edit shows a message and changes nothing; Escape closes. Three defects found and fixed: the pickers were not all rebuilt, so threads duplicated and Voices reported no thread (`d06e4e1`); a thread added from Geometry had voice 0, so the Rhythm realisation refused it (`c097d65`); and the preview's generated ids started at 1 and collided with existing rhythm provenance (`c097d65`). The mass canvas draws the realised knots; the fixture's straight two-point thread is linear by nature. |
| 5 | Export (MIDI + MusicXML, the inspector's losses, open in a named DAW and notation app) | partial | The inspector opened and listed the arcs/notes and the loss matrix. Both files wrote: the MIDI is format 1 — a tempo track plus five `Arc N (Osc)` tracks, 120 BPM, 480 ppq, 82 note-ons; the MusicXML is five parts × 15 measures of 4/4 at 120 BPM, 125 pitched notes and 24 rests. The extra pitched notes over the MIDI's 82 are the documented bar-crossing ties (86 tie elements = 43 continuations). Opening the files in a named DAW/notation app was **not run**. |
| 6 | Files (save/reopen with projected arcs, sidecar + provenance survive, failed load leaves state) | pass | Saved a piece with the projected arcs and reopened it: the arcs, the document sidecar and the provenance survive. Opening a broken file is refused and the piece is kept; the refusal now shows a warning dialog (`ce9a9a4`) rather than only a four-second status line. |
| 7 | Keyboard and focus (shortcut map, overlay focus, no typing leaks to the canvas) | pass | Space toggles play/stop (`d9942aa` — it was never bound); Ctrl+Z / Ctrl+Shift+Z, Ctrl+A and Del work. Typing in a workbench text box stays in the box, Escape closes the workbench, and the Audio and MIDI + OSC overlays take focus and dismiss cleanly. |

## 7. Profiling records

| Scenario | Metric | Value | Build / date |
|---|---|---|---|
| Worst-case page | audio callback time, GUI frame time | not measured | |
| Dense Guerrero projection (hundreds of arcs) | projection time, undo time | not measured | |
| PM voices at the 64-voice pool | render time per block | not measured | |
| Idle GUI with the workbench open | frame time, memory | not measured | |

## Notes

_One line per observation, describing what was actually seen._
