# The Guerrero workbench

**Status:** M1–M6, the polish, the event editor + A/B/C material assignment, the technique slots (articulation/flags) and the event notation canvas are implemented. Remaining: the P3 real-window pass is partial; the workbench items passed on `44cc445` (see `p3-window-record.md` and `p3-acceptance.md`).

The implementation plan for H9, the A3–A6 editing surface. It is a plan, not a
claim that the surface exists: nothing here is implemented yet except the
document bridge and the projections it drives.

> **The workbench edits the canonical document, not the arcs.** The UPIC score
> is a projection of the Guerrero `Composition`; the workbench is where the
> composition itself is read and changed. Every change is one validated
> document edit and one undo step, and the projections are re-run explicitly.

## 1. Where it sits

```
File menu: "Guerrero workbench..."          (present only with the engine)
        |
        v
Source/GuerreroWorkbench.h/.cpp   a full-window overlay owned by MainComponent
        |                         (like settingsOverlay), with its own tab strip
        |
        +-- the document header: identity, revision, undo/redo, load/save
        +-- the six tabs: Geometry | Rhythm | Voices | Masses | Form | Layers
        +-- the inspector: the selected object, its provenance, its validation
        +-- the projection row: threads, form, events, re-bake, export
        +-- the document row: load, save, undo, redo, freeze, adopt
```

The overlay rather than a new material tab: the score's tabs (Osc/Sample/Live/PM)
are material layers of the page, while the workbench is a different document.
The score stays behind the overlay and is not edited by it.

## 2. The editing contract

Every command, from the UI or the self-test, is the same call:

1. **copy** the document's composition (or edit a scratch copy);
2. **mutate** it through one typed command;
3. **validate** the whole composition (`Composition::validate()` and the
   command's own contract, e.g. `realizeTextureSchedule`);
4. **commit** the result with `GuerreroDocument::setComposition` (one revision,
   one history entry);
5. **republish** the schedule and mark the projection stale.

A refusal leaves the document, the revision and the history untouched, and the
message goes to the inspector. The UI never mutates in place.

`GuerreroDocument` therefore gains one generic door, used by every tab:

```cpp
// Edit a copy; commit only when `edit` returns true and the result validates.
bool editComposition (const std::function<bool (guerrero::Composition&,
                                               std::string& error)>& edit,
                      std::string& error);
```

## 3. The tabs

Each tab is a `Component` with a list on the left, an editor on the right and
the inspector below; the split is the one the existing `LibraryManager` and
`GroupPanel` already use, so the theme and the layout tests carry over.

### Geometry (A1/A2)

- The curves of the document: envelopes, seeds and threads, typed and
  filtered.
- The selected curve's knots: the existing `EnvelopeEditor`/wave editor style,
  or a simple table (time in beats, log2(Hz), amplitude, flags) for the first
  milestone.
- The A1 generator (Brownian envelope, seed) and the A2 confinement plan
  reuse the existing dialog's validation.
- One undo step per knot change or generator apply.
- Tests: add/remove/reorder a knot; a NaN or non-finite value is refused; undo
  restores the curve and the revision.

### Rhythm (A4)

- The `RhythmGrid` editor: the per-measure, per-voice subdivision series
  (5/6/7/8 in the source examples), not a global cyclic pattern.
- The yacente count sequence (variable length, the source's 2–5 and 5–11
  examples) with its explicit selection policy and seed.
- The resultant preview: `realizeThreadToEvents` for the selected thread.
- The material kind per line (A/B/C, `MaterialType`) and the behaviour options
  (`MaterialBehaviourOptions`), with the resulting event list preview
  (`applyMaterialBehaviour`).
- Tests: a rhythm edit changes the realised event count; the resultant keeps
  exact rational durations; the material preview merges/repeats as the options
  say; a custom kind without an explicit kind is refused.

### Voices (A3/A4)

- The threads with their source seeds, transform stacks and anchors.
- Apply a transform (`ThreadTransforms`) with its parameters; the stack is
  shown in order, each step removable, with the live/baked distinction.
- "Send to voices": the existing round-robin assignment, with the voice count.
- Tests: applying a transform changes the geometry and one revision; a
  retrograde does not invert pitch; undo removes the transform step.

### Masses (A5)

- The masses: ordered thread references (multiplicity preserved), the
  destination window (exact rational beats), the time and pitch scales.
- The realisation preview: `realizeSoundMass` → one line per referenced thread.
- The A5 ratio readout (aggregate duration / aggregate ambitus) and the
  register policy (`rest` for the preset).
- Tests: a mass with a repeated reference keeps its multiplicity; the preview
  count equals the instances; an out-of-window mass is refused.

### Form (A6)

- The formal plan: total measures, the weights, the `planFormalSections`
  result, and the manual overrides recorded as edits (the source's 93/60/21/14
  with the α2 +3 inside the 188).
- The sections: exact windows, mass references, proportions.
- The **texture schedule**: a horizontal bar of segments
  (texture, measures, group mask, mass placements), with boundary dragging as a
  manual override; the policy options beside it (`TextureRealisationOptions`);
  the validator's message when a schedule cannot be realised.
- The preset selector: "Oleada" loads `oleadaTextureSchedule()` and
  `oleadaTextureOptions()` into the editor (still data; still validated).
- The provenance: `GenerationProvenance` shown read-only with its version,
  algorithm version and content hash, and an "Export provenance..." action.
- Tests: the preset loads and validates at 188; an edited schedule that does
  not fill the form is refused; the provenance round-trips and its hash is
  shown; the α2 adjustment does not change the total.

## 4. The inspector and the status line

- **Document**: path or "(unsaved)", revision, identity (the content hash), undo
  and redo availability.
- **Selection**: the selected object's kind, id, provenance (source/derived)
  and the last validation message.
- **Projection**: the stale arc count (`staleGuerreroArcCount`) and a "Re-bake"
  action, so the workbench and the score agree about what is fresh.

## 5. The action bar

- **Validate** (the whole document, with the first error shown).
- **Project**: threads, realized form, events (the existing commands; events
  remain approximate and say so).
- **Re-bake** (the stale projection).
- **Export**: MIDI / MusicXML through the existing inspector, or the provenance
  sidecar.

Projection and export are the existing commands; the workbench adds no second
implementation.

## 6. Files and registration

- `Source/GuerreroWorkbench.h/.cpp` — the overlay, the tabs, the binding to the
  document and the commands. One translation unit per screen is unnecessary
  until the tabs grow; start with one.
- Register the new files in `UPICuitous.jucer`, both plugin targets and the
  Android source list (the boundary gate enforces this).
- Tests stay in `Source/SelfTestGuerrero.cpp`; no new test file.

## 7. Milestones

Each milestone is independently testable headless; the UI is opened by a
`ForTest` hook and driven by the same commands the buttons call.

| Milestone | Content | Acceptance |
|---|---|---|
| **M1 — shell** | The overlay, the tab strip, the header, the inspector, the status line; read-only. | It opens and closes; the tabs switch; the header reports the document/revision/identity; the stale count matches. |
| **M2 — geometry + rhythm** | Curve list and knot editing; the rhythm grid and yacente editors; the resultant and material previews. | A knot edit is one undo; a refusal changes nothing; the material preview matches the options. |
| **M3 — voices + masses** | Transform stacks; send-to-voices; mass editing and the realisation preview. | A transform is one revision; the preview count matches; an out-of-window mass is refused. |
| **M4 — form + textures + provenance** | The plan, the sections, the schedule editor, the preset, the provenance view/export. | The preset is 188 and valid; a bad schedule is refused; the provenance round-trips. |
| **M5 — projections + export** | The action bar wired to the existing commands; the stale badge and re-bake. | Projecting from the workbench inserts the same arcs as the host's own commands; re-bake clears the badge. |
| **M6 — the document row** | The Guerrero file commands move out of the app's File menu and into a second action row: load, save, undo, redo, freeze/unfreeze and adopt; the states follow the document and the page. | Load answers the picker and reloads the lists; Save is offered only with a document; Undo/Redo follow the history; Freeze toggles and re-labels; Adopt clears the unbound arcs. |

## 8. Non-goals and open decisions

**Non-goals.** No real-window acceptance claim (that is P3); no changes to V7
(the provenance is a sidecar); no audio in the workbench; no second document
model; no reimplementation of the projections.

**Decisions to confirm before M1:**

1. **Presentation**: a full-window overlay (proposed) or a main-window tab.
2. **First milestone scope**: read-only shell first (proposed) or editing in M1.
3. **The knot editor**: a table for M2 (proposed) or reuse the wave/envelope
   editor immediately.
4. **The preview**: text/counts for the first milestones (proposed) or an
   embedded canvas.
5. **Provenance in the UI**: read-only + export (proposed) or editable fields.

Estimated size, for planning only: M1 ~600 lines, M2 ~900, M3 ~800, M4 ~1000,
M5 ~300, plus tests; each milestone one commit with its own PASS/FAIL count.
