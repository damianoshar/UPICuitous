# Real-window visual pass

This pass captures the **live desktop windows** (not the offscreen
`--screenshot` path) at three sizes, so the layout can be judged on the real
window frame. The captures and OCR checks are evidence for the human visual
verdict; they are not a substitute for it.

Environment: Windows 11, 96 DPI, Visual Studio 18 2026 build, JUCE 8.0.16.
Both apps were open with a document loaded (the lab was started with
`--document docs/fixtures/compositionlab-two-voices.json`).

## Captures

`scripts/capture-windows.ps1` brings the window forward, resizes it, renders
it with `PrintWindow(PW_RENDERFULLCONTENT)`, writes a PNG and restores the
original bounds. All captures report `printwindow=True` and the requested
size (no window-manager clamping).

| File | App | Size | Result |
|---|---|---|---|
| `window-host-1440x900.png` | UPICuitous | 1440x900 | full toolbar and panels |
| `window-host-1280x800.png` | UPICuitous | 1280x800 | full toolbar and panels |
| `window-host-1024x700.png` | UPICuitous | 1024x700 | compact reflow |
| `window-lab-1440x860.png` | CompositionLab | 1440x860 | score + all six tabs |
| `window-lab-1280x800.png` | CompositionLab | 1280x800 | score + all six tabs |
| `window-lab-1024x700.png` | CompositionLab | 1024x700 | score + all six tabs |

```powershell
& scripts/capture-windows.ps1 -ProcessName UPICuitous -Prefix host `
    -Sizes 1440x900,1280x800,1024x700
& scripts/capture-windows.ps1 -ProcessName CompositionLab -Prefix lab `
    -Sizes 1440x860,1280x800,1024x700
```

## Automated observations (2x OCR)

- **Lab, all three sizes**: window title `CompositionLab`, the top bar
  (`New composition`, `Load document...`, `Import MIDI...`,
  `Export MusicXML...`, `Save document...`, `Play`, `Undo`/`Redo`, the recent
  and voice boxes), the playhead row, the layer toggles, and the tabs
  **Generate / Modulate / Reduce / 3D station / Export / Voices** are all
  present. The status line reports the loaded fixture (`4 events, 2 voices,
  2 measures` at 1024x700). OCR tokens: 47 at 1440, 38 at 1024 (the score
  shrinks; no control group disappears).
- **Host, 1440/1280**: the menu/toolbar (`File`, `Play`, `Tool`, `Draw`,
  `Restore`), transport, page panel (`Pages`, `Page I (5 arcs)`, `Sieve`),
  voice panel (`Voice`, `Wave 0: Sine`, `Env 0: Flat`, `Generator`), tempo and
  pitch controls are visible. OCR tokens: 98 at 1440, 77 at 1280.
- **Host, 1024x700**: the layout switches to its compact reflow. Functional
  groups remain (File, Sieve, Pitch, Wave, Envelope, Wavetable), but most of
  the captions are intentionally dropped (33 OCR tokens). This is the one
  point to judge by eye in the human pass: whether the compact mode stays
  legible at 1024x700 (the app's documented minimum is 460x360).
- Pixel statistics show no blank/black capture: the lab frames are 88.6% dark
  at 1440 (score background dominates) with 3.9% bright text/notes; the host
  frames are about 67% dark. Neither capture is an empty window.

## Human checklist (passed 2026-12-23)

Open the six PNGs and the live windows and judge:

- [x] Spacing and alignment of the top bar, layer toggles and tabs.
- [x] Score legibility: note heads, stems, labels, staff at 100% and after
      zooming the window.
- [x] The five colour modes and their contrast against the score background.
- [x] The 3D station viewport: point size/depth, axes/grid, rotation feel.
- [x] The export report and handoff status text.
- [x] Start screen, recent-document list and the new-document form.
- [x] Playback controls: playhead slider, position label and score playhead.
- [x] Host compact reflow at 1024x700 (the token drop above).
- [x] Overall colour, typography and visual hierarchy.

## Verdict

The automated captures and OCR checks pass: both windows render at all three
sizes, the lab keeps its full navigation and tabs, and the host keeps its
functional groups in compact mode. The **aesthetic verdict remains human**;
the checklist above is the sign-off form. No layout defect was fixed in this
pass because the captures showed no blank regions, clipped window frames or
missing top-level navigation.

**Human verdict (2026-12-23, build `62d937e`, app 0.38.0, observer:
Damianos).** Live-window pass accepted: all checklist items passed on the
CMake Guerrero build from `build-local` (Performance | Lab switch, lab
layout, score legibility, colour modes, 3D station viewport, export/status
text, start/recent/new form, playback controls, host compact reflow and
overall hierarchy). No visual defect was reported.