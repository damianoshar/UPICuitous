# Composition lab implementation plan

Companion to `gurrero/COMPOSITION-REFERENCE-COMPARISON.md`. This turns every
finding into an ordered, testable programme and answers the architecture
question: **a separate app, the UPIC app, or both?**

Status: proposal, not an acceptance claim. Estimates are planning values.

## 0. Recommendation in one paragraph

**Hybrid.** Keep the **JUCE-free engine** (`gurrero`) as the single home of the
composition model, the generators, the rhythmic model, the reductions and the
geometry. Keep **UPICuitous** as the performance/render/export host and extend
its existing workbench with the cheap score and rhythm editors (tuplet mesh,
multi-layer overlay, second layer). Build **one separate "CompositionLab"
desktop app** for the composition laboratory: the generator lab, the coded
score, the 3D station, condensation/attraction reduction and the L-system. The
two apps share the engine and the versioned composition document; neither owns a
private copy of the model.

In short: **separate app for the composition laboratory, not a separate engine,
and not a second synthesizer.** UPICuitous stays the instrument; CompositionLab
is the sketchbook/analysis desk.

### Why not all-in-UPICuitous

- The UPIC canvas and a coded multi-layer score are different working
  paradigms. The host is already large (canvas, panels, mixer, libraries,
  overlays); a 3D station and a generator lab would make it a monolith.
- The performance host must stay stable for audio. Experimental generators and
  3D belong beside it, not inside its callback path.
- The workbench is a full-window overlay; adding a dozen heavy views would
  degrade the primary drawing workflow.

### Why not a second, independent app

- Duplicating the document, undo, validation and export would drift immediately.
- The engine is already JUCE-free and tested; both front-ends should link it.
- The V7 document is already the integration contract. One model, two UIs.

### Decision matrix

| Criterion | All in UPICuitous | Independent second app | Hybrid (recommended) |
|---|---|---|---|
| UI fit (coded score / 3D / generators) | Poor | Good | Good |
| Reuse of document, engine, export | High | Low | High |
| Risk to the live performance path | High | Low | Low |
| Maintenance cost | One app | Two apps, two models | Two apps, one engine |
| Time to first usable slice | Slow | Medium | Fast (engine + workbench) |
| Distribution | One installer | Two installers | One suite / two targets |

## 1. Target architecture

```
                 +---------------------------+
                 |   gurrero (JUCE-free)     |
                 |  composition V8, A1-A6,   |
                 |  generators, rhythm,      |
                 |  reductions, geometry     |
                 +------------+--------------+
                              |
          +-------------------+-------------------+
          |                                       |
  +-------v--------+                     +--------v-----------+
  | UPICuitous     |  <-- V8 document --> | CompositionLab    |
  | performance,   |      (file/recent)   | composition lab:  |
  | workbench,     |                      | score, generators |
  | renderer,      |                      | 3D, reductions    |
  | MIDI/MusicXML  |                      | L-system          |
  +-------+--------+                     +--------------------+
          |
  +-------v--------+
  | gendyn (opt.)  |
  | synthesis C ABI|
  +----------------+
```

Rules:

- `gurrero` stays JUCE-free. Every new algorithm is a library TU with tests.
- The V8 document is the only shared state. View state (layers, colours, staff)
  is transient and never persisted.
- The host and CompositionLab both link the same engine revision (pinned
  builds).
- A new engine TU must be registered in the host CMake list, the `.jucer`, both
  plugin targets, the Android source list and the boundary gate (the existing
  6-rule gate).
- Experimental features sit behind flags so the 0.38 host still builds alone.

## 2. Document and contract changes (V8)

Add a V8 composition version with in-memory migration from V1-V7. Old documents
remain readable; new fields are written only when non-default (the V7
byte-compatibility discipline continues).

| Field | Purpose | Notes |
|---|---|---|
| `RhythmGrid` subdivisions | Widen from 4 beats x 5-8 to 1..N beats x 4..32 | Old documents keep 4 x 5-8; validation relaxes |
| `DurationSequence.selectionPolicy` | Add deterministic Random/Weighted with a seed | Provenance already carries `selectionSeed` |
| `MeterMap` | Per-measure time signatures (3/4, 3/16, 5/16 ...) | Needed by the score and MusicXML |
| `Phrase` | Architectural/articulation phrases | Score metadata |
| `DensityMap` | Density/regulator layer | Score metadata |
| `GeneratorProvenance` | Generator id, version, params, seed, output refs | Deterministic regeneration |
| `Segmentation` | Second-layer embed/encapsulate records | Source and target structure |
| `CondensationProvenance` | Operation, factor, source/target | Reproducible reductions |
| `Geometry3D` | Source object/transform/mapping | 3D station |
| `MaterialColor`/`InstrumentColor`/`FlavourColor` | Optional document metadata | Only if colours must travel |

Non-goals for V8: storing view state, staff layout or audio settings.

## 3. Phases, in order

Each phase is a vertical slice: engine + UI + tests, usable on its own. Effort
is in developer-weeks for one experienced developer.

### Phase 0 - foundations (2-3 weeks)

Goal: a shared engine API and a second front-end target, with no new musical
feature yet.

- Engine: add `generator/`, `geometry/` and `reduction/` namespaces and a
  `Generator` interface (`generate(params, seed) -> GeneratedMaterial` with
  provenance), plus a registry with ids/versions. JUCE-free.
- Engine: add the V8 schema skeleton and migration; add tests for round-trip,
  refusal of unknown keys, and deterministic regeneration.
- Build: add a `CompositionLab` CMake target (JUCE) that links the engine and
  reads a document; add it to the boundary manifest and the source lists.
- Host: expose a `sendDocumentToCompositionLab()` / recent-document path and a
  `composition_lab` build flag; no UI dependency.
- Acceptance: engine tests green; CompositionLab opens a V8 document; host
  unchanged (4,766/0); boundary gate 6/0.

### Phase 1 - rhythmic mesh (3-4 weeks)

Goal: the direct Guerrero overlap, and the clearest reference mechanism.

- Engine: widen `RhythmGrid` (1..N beats, 4..32 subdivisions), keep V7
  documents valid, add per-beat editing validation; add deterministic
  Random/Weighted duration selection with seeds; add a hierarchical address
  (`measure/beat/tuplet/position`, accumulated slot) to the API.
- Engine: tests for the 4-32 range, migration, determinism, and the address.
- Workbench (host): a real tuplet editor (per-beat 4-32), an address readout,
  and the yacente policy selector; keep the existing preview.
- Acceptance: a 6+5+6+4 = 21-slot measure can be authored and realised; the
  provenance survives save/load; host tests green.

### Phase 2 - score views (4-6 weeks)

Goal: the coded score, as views over the model.

- Engine: `MeterMap`, phrase and density metadata; MusicXML export with
  changing meters and tuplets.
- Host/CompositionLab: a multi-layer score view with independently switchable
  layers: timing (measures/tempi/durations), expression
  (dynamics/articulations), structure (phrases), pitch and note names,
  organisation (density/regulators), materials and colours, dynamic colour,
  tuplets. Instruments/voices filter and section navigation. A small note/chord
  readout.
- Staff notation: a simple staff renderer over the same data (optional, last in
  the phase; the piano roll remains the editing surface).
- Acceptance: the same composition renders as a structural score and as a
  pitch score; the host still passes; a real-window pass covers the layers.

### Phase 3 - second layer / segmentation (3-4 weeks)

Goal: embed, encapsulate and convert structures into compact rhythmic objects.

- Engine: `Segmentation` records and operations (embed a passage, encapsulate
  into a slot mesh, convert density), with provenance and validation.
- UI (CompositionLab): a segmentation workstation (copy/build/encapsulate),
  with the 16/32 limits documented and tested.
- Acceptance: a passage can be embedded and expanded back; the document
  round-trips; the host projection still works.

Status: the record and the two operations are in the engine
(`core/Segmentation.h`): `embedSegmentation` maps the events of a source span
onto a destination slot mesh and `expandSegmentation` inverts it. The mapping
is proportional in exact rationals, so the round-trip is exact by construction.
A record stores the source start and duration in beats, the destination start,
and the slot count.

Slot mesh limits: 1..32 slots, with 16 and 32 as the working meshes the
workstation offers (an 8-slot mesh is available for coarse material). One slot
is one quarter beat, so a mesh always spans `slotCount` quarter beats at the
destination: a 16-slot mesh compresses a 12-beat source span to 16 beats, and a
32-slot mesh is the finest working mesh. The record is validated (positive
source duration, non-negative starts, 1..32 slots, unique ids) and written only
when the list is non-empty.

The CompositionLab workstation builds a record from a measure range (start and
last included measure), a slot mesh and the piece end as the destination, and
shows the source and destination bands plus the destination slot ticks in the
score. "Embed / expand" reports how many events the span contains and whether
every one returned to its exact start and duration; "Save document..." writes
the updated V8 document. `--segmentation-check <file>` runs the same check
headlessly.

### Phase 4 - generator framework and first wave (6-8 weeks)

Goal: the generator lab, starting with the best-documented, highest-value
generators.

- Engine: the `Generator` interface is already in Phase 0. Implement:
  - Cantor fractalisation of a curve.
  - Bezier/contour and matrix transforms.
  - Chaos games (vertex count, rotation, contractor, iterations).
  - L-system (alphabet, rules, axiom, branching, grafts, iteration colour).
  - Random structures (pitches and architecture).
  - Modulation tools (extends A3).
- Engine: deterministic seeds, bounds, provenance; each generator has unit
  tests and a golden fixture.
- UI (CompositionLab): a generator lab: a list, a parameter panel per
  generator, a preview, and "send to document"; a shared preview renderer.
- Acceptance: each generator produces a documented, reproducible result; the
  host can load and project the output.

### Phase 5 - reduction and condensation (4-6 weeks)

Goal: the organisers that make generated material usable.

- Engine: condensation and migration - voice condensation (fewer voices, no
  voice lost), horizontal/time compression, colour/material filtering;
  attraction reduction - point reduction with a resolution factor.
- Provenance for every operation; deterministic results.
- UI (CompositionLab): a selection/filter workflow, a factor/parameter panel,
  and before/after previews; "send to document".
- Acceptance: the documented 3-voice condensation and the factor-dependent
  reduction behaviour are reproduced (as far as the reference defines them;
  the rest is an explicit design decision and must be recorded).

### Phase 6 - 3D station (5-8 weeks)

Goal: the 3D workstation and 3D-to-music.

- Engine: `Geometry3D` (points, rotation/translation/scale, bounds, projection),
  3D file import/export, and the `r = distance to origin -> pitch` mapping
  (with X -> time, Z -> dynamics as the L-system evidence suggests).
- UI (CompositionLab): the 3D station - import, axes, point thickness,
  5-degree and continuous rotation, coordinate readout, fit-to-score region,
  send back.
- Acceptance: a two-voice passage can be exported, rotated, projected back into
  a valid score region, and auditioned; a 3D file round-trips.

### Phase 7 - spectra, biomorphic and the remaining generators (4-6 weeks)

Goal: close the generator survey.

- Engine: chemical spectra to pitch, biomorphic/image input, recursive
  inflorescences (toroidal), Mandelbrot/Julia escape-time and fractal
  generators, 3D curve transforms, fractal transformations of document
  material.
- UI: parameter panels and previews in the CompositionLab.
- Acceptance: each is deterministic, bounded and documented; the whole survey
  in `COMPOSITION-REFERENCE-COMPARISON.md` is covered or explicitly deferred.

### Phase 8 - audition, export and interop (3-4 weeks)

Goal: a coherent workflow across the two apps.

- Shared offline renderer for CompositionLab audition (quarter-tone notes)
  using the engine/host render code; no second audio engine.
- "Send to UPICuitous" writes/opens the V8 document; recent-document handoff.
- 3D file export; MIDI/MusicXML export from the score (meters, tuplets,
  phrases where representable, with the loss matrix).
- Acceptance: round-trip CompositionLab -> host -> export; the loss inspector
  reports what the formats cannot say.

### Phase 9 - acceptance and hardening (ongoing)

- Real-window pass for the new views (CompositionLab and the host workbench).
- Device and plugin passes for the host; sanitizer pass; profiling.
- Documentation: update `PRODUCT_GAP_ANALYSIS.md`, the plans and the
  comparison; keep the evidence classes.

## 4. Effort and sequencing summary

| Phase | Theme | Estimate | Depends on |
|---|---|---:|---|
| 0 | foundations, V8 skeleton, CompositionLab target | 2-3 w | - |
| 1 | rhythmic mesh 4-32, tuplet editor | 3-4 w | 0 |
| 2 | multi-layer score, meters, phrases | 4-6 w | 0-1 |
| 3 | second layer / segmentation | 3-4 w | 1 |
| 4 | generator framework + first wave | 6-8 w | 0 |
| 5 | condensation + attraction reduction | 4-6 w | 4 |
| 6 | 3D station + 3D-to-pitch | 5-8 w | 0 |
| 7 | spectra, biomorphic, remaining | 4-6 w | 4 |
| 8 | audition, export, interop | 3-4 w | 1-6 |
| 9 | acceptance/hardening | ongoing | all |

Rough total: **34-49 developer-weeks** for the full survey, with Phase 1 and
Phase 0 delivering value early. Phases 1-3 (the Guerrero/score core) are the
highest value per week; Phases 6-7 are the highest risk.

## 5. Risks and controls

| Risk | Control |
|---|---|
| Scope creep into a second product | Phase gates; each phase usable alone; the host stays shippable |
| Document drift between apps | One V8 schema, one engine, pinned revisions, round-trip tests |
| Undocumented reference behaviour | Prototype, record the design decision, mark it as a design choice not a reconstruction |
| 3D complexity | A small, tested geometry module first; the UI last |
| Staff notation rabbit hole | Optional, last in Phase 2; piano roll remains the editor |
| New engine TUs breaking the boundary gate | Register every TU; run the gate each phase |
| Licensing/IP | The reference is a secondary source only; reimplement ideas independently, do not copy code, names or assets |

## 6. First three concrete actions

1. Land Phase 0: the V8 skeleton, the `Generator`/`Geometry3D`/reduction
   interfaces, the `CompositionLab` CMake target and the boundary registration.
2. Land Phase 1 in the engine + workbench: `RhythmGrid` 4-32, the address
   readout and the yacente policies, with tests and a save/load check.
3. Prototype the multi-layer score view (Phase 2) as a read-only overlay over
   one document, so the visual language is agreed before the editors land.

## 7. Non-claims

- The estimates are planning values, not commitments.
- The archive is a secondary source; several algorithms are not documented by
  the tutorials and will be explicit design decisions.
- This plan does not change the open acceptance items (device, plugin,
  sanitizer, profiling) or the GENDYN G2+ licensing gate.
