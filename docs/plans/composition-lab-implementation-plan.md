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
| `Segmentation` | Second-layer embed/encapsulate records | Source and target structure; destination region, relationship, ordered voices |
| `RhythmGrid` (persisted) | Per-voice underlying mesh | One subdivision count per beat; drives addressing and the mesh overlay |
| `secondLayer` | Dumped second-layer events | Structural copies with no rhythmic provenance |
| Event chord | Additional pitches above the primary | Ascending, at most 16; a rest has none |
| `CondensationProvenance` | Operation, factor, source/target | Reproducible reductions; persisted as `reductions` |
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
- Voice dashboard: the Voices tab lists each voice's event/rest/chord counts,
  chord pitches, pitch range, mean dynamics, materials, span, overlap peak and
  density, with a meter and click-to-filter. `VoiceStats` is a pure function so
  `--voice-check` verifies it headlessly; the score and top-bar filters follow a
  row click, and Show all voices clears the filter.
- Score colour modes: a Colour combo selects Material, Pitch, Voice, Dynamics or
  Duration. The mapping is a pure function (`ScoreColours`) used by both the
  roll and the staff; dynamics brightness is applied to every mode except the
  Dynamics ramp. `--colour-check` covers the modes and `--colour-mode` selects
  one for screenshots.

### Phase 3 - second layer / segmentation (3-4 weeks)

Goal: embed, encapsulate and convert structures into compact rhythmic objects.

- Engine: `Segmentation` records and operations (embed a passage, encapsulate
  into a slot mesh, convert density), with provenance and validation.
- UI (CompositionLab): a segmentation workstation (copy/build/encapsulate),
  with the 16/32 limits documented and tested.
- Acceptance: a passage can be embedded and expanded back; the document
  round-trips; the host projection still works.

Status: the record and the two operations are in the engine
(`core/Segmentation.h`): a sample is taken from a source span (optionally
restricted to an ordered voice list) and mapped onto a destination region with
an explicit length and a slot mesh. `embedSegmentation` performs the mapping and
`expandSegmentation` inverts it. Two relationships are defined:
**proportional** (the source span scales exactly onto the destination region, so
embed -> expand is exact) and **equal mesh** (onsets are quantised onto the
destination slots; deterministic but lossy). A record stores the source start
and duration, the destination start and duration, the mesh size, the
relationship and the ordered source voices.

Slot mesh limits: 1..32 slots. The reference's working encapsulation mesh is
16; 32 is the documented extension the model already accepts and the UI offers
as "32 slots (extension)". The tuplet editor's 4..32 range is a separate
capacity from the encapsulation mesh and remains the rhythmic grid's domain.

The CompositionLab workstation follows the reference vocabulary: **Take
sample** (measure range, mesh, relationship, ordered source voices), **Preview**
(embed + expand, reporting the exact round-trip when proportional), **Dump to
second layer** (append mapped events to the document's second layer and keep the
record) and **Undo poured** (remove the last dump and its record). The score
draws the source and destination bands, the destination slot ticks, hollow
second-layer events, tuplet numerals from the persisted rhythmic grid, and the
hover readout shows the rhythmic address (`measure`, `beat`, `figu`, `pos`,
`slot`, `acc`, `gral`). `--segmentation-check <file>` and
`--second-layer-check <file>` run the same checks headlessly.

Chords: an event may carry a chord as a primary pitch plus additional pitches
(`MusicalEvent::chord`, ascending, at most 16). A rest cannot carry a chord.
This is the deliberate model decision: it preserves the existing single-pitch
semantics and every consumer, while covering the reference's multi-pitch events.
The MusicXML exporter writes the additional tones as `<chord/>` notes.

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

Status (first wave): the framework now carries a `GeneratorDescriptor` (id,
version, summary and typed parameter specs with bounds and defaults) and a
platform-stable SplitMix64 `DeterministicRandom`, so the lab builds its panel
from the engine declaration. The first wave is:

- `cantor-set` v1 - the existing scaffold, unchanged and still golden.
- `bezier-contour` v1 - a cubic Bezier with an optional 2x2 matrix on its
  control points, sampled into one event per step.
- `image-contours` v1 - marching-squares iso-contours at 1..8 luminance
  levels (the lab can decode PNG/JPEG/BMP into the PGM input), one event
  per contour point; `minPoints` drops tiny contours.
- `spline-contour` v1 - a natural cubic or Catmull-Rom spline through
  time/pitch/dynamics control points, sampled into one event per step; the
  reusable `core/Spline` API also serves any later curve interpolation.
- `chaos-game` v1 - seeded vertices, contractor, rotation and iteration count;
  the point's x maps into the span and y onto the pitch range.
- `l-system` v1 - a two-stage rewrite/turtle with F, f, +, -, [, ], a
  semicolon-separated rule list, an axiom, iteration and angle/step controls;
  written and branch symbols are validated. Four graft slots (`graftA`-`graftD`)
  hold small turtle strings inserted at the current point and heading: `A`-`D`
  draw the graft, `a`-`d` move in silence, and `graftScale` sizes it. Empty
  slots contribute nothing; malformed grafts and unbalanced branches are
  refused.
- `random-structures` v1 - seeded pitches, onsets and durations inside the
  declared bounds.
- `chord-stack` v1 - a root sequence with a fixed interval stack; the extra
  pitches travel in the event chord.

Each generator validates its own parameters, bounds every event (non-negative
start, positive duration, pitch 0..127, a voice) and reports a provenance hash
over the material. The golden fixtures live in `testGenerators` (count, hash,
seed sensitivity, bounds, refusals) and the `composition_lab_probe` covers the
algorithm-level expectations. `CompositionLab --generator-check` runs every
built-in with its descriptor defaults, checks determinism and bounds, and
saves/reloads each result as a V8 document.

The lab UI lists the generators, builds a parameter panel from the descriptor,
runs a preview, draws it over the score in a distinct colour, and appends the
result to the document with fresh ids ("Send to document"). The preview is
transient; the document stores only the sent events.

Deferred from this wave: modulation tools (they need input material, not just
parameters), standalone matrix-transform operations (the Bezier generator
carries the matrix), the Cantor dashboard's extra controls,
chaos "V to voices", and the spectra/biomorphic generators (Phase 7).

Second wave (modulation over selected material): `core/Modulation.h` extends
A3 from whole-thread transforms to event selections. An `EventSelection` names
voices, materials and a half-open beat range (empty lists mean every voice or
material). The operations are transpose pitch, invert pitch around a centre,
retrograde time inside the selection span, scale durations, offset time,
dynamic transpose, dynamic scale and material reassignment. Pitch operations
cover chords, keep them ascending and refuse values outside 0..127; retrograde
is an involution; duration factors and offsets are converted to exact rationals
(1e6 denominator); dynamics are clamped to 0..1; and every result carries a
provenance record with the changed-event count and an output hash. Operations
return the whole event list and never mutate the composition.

The lab gains a "Modulate" tab: operation, amount/centre/material, selection
fields, "Apply to document" and a session undo of the previous event list.
Each apply appends a persisted `ModulationRecord` to the V8 document; Undo
removes the record with the events, and the host Layers tab lists them.
`--modulation-check <file>` transposes, restores, checks the retrograde
involution and reloads the modulated document headlessly.

The lab keeps a document-wide undo/redo history: `CompositionLab/DocumentHistory`
stores up to 40 full V8 snapshots. Every applied operation records the previous
state with a label; the top-bar Undo/Redo buttons and Ctrl+Z / Ctrl+Shift+Z
(and Ctrl+Y) restore snapshots, refresh the views and clear the previews.
Loading or starting a document resets the history. `--history-check` exercises
the stack headlessly.

Deferred from the second wave: "special changes with the materials" (needs a
material palette) and random/weighted modulation. Spline interpolation now
exists as `core/Spline` and the `spline-contour` generator.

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

Status: the reduction seam now carries the real operations and provenance.

- Voice condensation partitions the selection into the fewest voices that
  respect temporal overlap (greedy by start with the earliest-free voice). The
  target is a cap: if the material needs more voices the operation is refused
  with the required count, because dropping or merging events would lose
  material. Every event survives. Two cross-voice constraints are available:
  `preserveSourceVoices` gives every source voice its own consecutive block of
  output voices sized by that voice's peak polyphony (the reference's rule that
  lines keep their polyphony and are distributed consecutively), and
  `maxPolyphony` refuses material that ever has more simultaneous events than
  the ceiling. Neither drops an event.
- Region compression maps the selected events (voice/material filters, onset
  inside the source region) proportionally onto a destination region with exact
  rational scaling, clipping an event that runs past the destination end.
  Unselected events are unchanged.
- Basins reduces (time, pitch) cells scaled by the resolution factor; smaller
  factors keep more points, the representative is the earliest event in the
  cell and the result is deterministic. An optional attraction pass absorbs an
  event within an ellipse (attractionBeats by attractionSemitones) of an
  earlier representative even when it sits in a neighbouring cell; force
  (0..1) scales both radii, and a zero force (or zero radii) keeps the plain
  grid behaviour.
- Migration copies the selected material into a destination region, optionally
  removes the source, and remaps the source voices to 1..N in the selected
  voice order (or first-appearance order when the selection is empty). Fresh
  event ids keep the copy distinct.
- Every operation reports operation, source/result counts, target/used voices,
  factor and an output hash. CompositionLab appends a `ReductionRecord` to the
  persisted V8 `reductions` list (kind, counts, target voices, factor,
  destination region, voices, materials, hash); records are written only when
  non-empty and validated on load.

The Reduce tab offers the four operations, the selection (voices, materials,
source region), the parameters (target voices, max polyphony, keep source
voices, destination region, basins factor, attraction beats/semitones/force,
remove-source and remap toggles), a score preview, Apply and a session
Undo that restores both the events and the record list. `--reduction-check`
runs the four operations headlessly, checks the condensation invariants, the
destination bounds, the factor ordering and the record round-trip.

Recorded design decisions: voice condensation is the max-overlap partition (the
reference does not define its allocation beyond "the fewest lines"); region
compression is proportional with end clipping (the reference's exact quantise
rule is not documented); migration is a non-destructive copy by default (the
reference does not establish whether emigration removes the source); basins uses
a deterministic time/pitch grid representative and an optional normalised
attraction ellipse (the reference's attraction formula is not documented);
source-voice preservation uses consecutive per-voice blocks sized by each
source voice's peak polyphony (the reference states the rule but not the
allocation), and the polyphony ceiling refuses rather than dropping notes.

Deferred: persisted selection ranges inside the reduction record. Spline
interpolation now exists at the curve layer
(`core/Spline`) and as the `spline-contour` generator; a modulation operation
that resamples an existing selection is still open.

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

Status: `geometry/Station3D` implements the station model. A passage is
exported from a voice/material/beat selection into points whose coordinates are
musical (x = beats, y = quarter tones, z = dynamics), carrying the source id,
voice, material and duration; rests and additional chord pitches are not
represented. The model supports the existing `Transform3D` (scale, X/Y/Z
rotation, translation), centring, ranges, and projection back into a beat/pitch
region. Projection either compresses the model's own ranges into the region or
drops points outside it; durations can be scaled by the time factor and are
clipped at the region end. A raw point cloud can be mapped with the
nested-spheres rule (x -> time, z -> dynamics, radius -> pitch). The station
file is a versioned JSON document (`guerrero.station3d`, v1) saved and loaded by
the engine.

The 3D tab shows the model in an orthographic XY viewport (Z by point
size/alpha, axes and grid switchable). Dragging rotates the model (0.5 degrees
per pixel); the rotation fields also accept exact values. The panel imports a
selection, applies scale/rotation/translation, centres, resets, chooses the
projection region (beats and pitch) and the compress/drop and duration-scaling
options, previews the projection over the score, sends it to the document with
fresh ids and undoes the last send. The file buttons round-trip the station.
The Mathematical extras row applies the reference's four operations to the
imported model before the transform sliders: Golden (scale about the centre by
the golden ratio and rotate XY by the golden angle), Plastic (scale by the
plastic number and apply a cyclic shear), Toroidal (fold every coordinate into
the projection region with a triangle-wave torus wrap) and Perspective (an XY
divide from the centre using Z as depth, strength 0..1). Extras mutate the base
model, so the current rotation/scale sits on top and later slider edits keep
them. `--station-check` exports, rotates, projects, applies all four extras,
reloads the file and maps a sphere object headlessly; `--station-extra` applies
one for screenshots. **3D file...** imports OBJ or ASCII PLY vertices as a
station model (voice 1, material 0, quarter-beat durations) and exports the
current model back to either format; the point-cloud parser caps at 20,000
finite vertices.

Recorded design decisions: the station coordinates are musical units rather
than normalised space; the viewport is orthographic; transforms are applied
about the origin in scale-X-Y-Z-translate order; projection quantises time to
1/960 beat and pitch to the quarter tone; source ids are stored in the file but
the document receives fresh ids. The mathematical extras are design choices
(the reference names them but does not publish formulas): golden = phi scale
about the bounds centre plus the golden-angle XY rotation; plastic = plastic
number scale plus the simultaneous cyclic shear x += (rho-1)y, y += (rho-1)z,
z += (rho-1)x; toroidal = triangle-wave folding into the projection region;
perspective = factor 1/(1 + amount*depth) in XY with Z as depth. The lab can
audition the result through its Play button; the host remains the performance
path.

Deferred: arbitrary axes, voice/colour/zonal filters and tracers, the
polyphony-allocation warning, and the model-by-mouse workflow.

### Phase 7 - spectra, biomorphic and the remaining generators (4-6 weeks)

Goal: close the generator survey.

- Engine: chemical spectra to pitch, biomorphic/image input, recursive
  inflorescences (toroidal), Mandelbrot/Julia escape-time and fractal
  generators, 3D curve transforms, fractal transformations of document
  material.
- UI: parameter panels and previews in the CompositionLab.
- Acceptance: each is deterministic, bounded and documented; the whole survey
  in `COMPOSITION-REFERENCE-COMPARISON.md` is covered or explicitly deferred.

Status: the survey is closed in the generator framework, and the lab shows the
new generators automatically from their descriptors.

- `spectra-to-pitch` folds chemical spectral lines (illustrative built-in line
  tables for hydrogen, helium, carbon, oxygen, sodium and iron, or an explicit
  nm list) by octaves into the pitch range, optionally dropping repeated
  pitches. The optical frequencies are folded 24 quarter tones at a time; a
  range narrower than an octave clamps the line.
- `fractal-scape` samples a Mandelbrot or Julia escape-time grid, keeps cells
  whose escape-iteration class matches `iteration % modulo == remainder`, maps
  columns to time and rows to pitch, and drops interior cells. The default
  Mandelbrot window keeps 326 of 384 cells.
- `image-biomorph` reads a luminance grid (rows separated by `;` or newlines;
  digits and letters are brightness), keeps cells at or above a threshold and
  maps column to time, brightness to pitch and dynamics. It is a text-image
  input; the lab can decode image files into the grid.
- `image-pgm` reads a PGM image (P2 ASCII or P5 binary, comments and max
  values included), downsamples to a working grid, maps rows to pitch (top
  high), columns to time and ink darkness to dynamics, with dark/light ink and
  a threshold. An empty path uses a small built-in pattern. The lab's
  **Load image...** picker decodes PNG/JPEG through JUCE and BMP through
  `image/Bmp` into a downsampled PGM; the engine itself stays codec-free.
- `inflorescence` builds a recursive toroidal flower (petals per level, depth,
  angle, radius, torus radius), maps x to time, y to pitch and z to a dynamics
  shading.
- `ModulationKind::Fractalize` extends the modulation operation set: a selected
  event is replaced by the Cantor thirds of its span, `2^depth` copies with
  fresh ids and the same pitch/voice/material/dynamics, up to depth 5 and the
  event cap. The Modulate tab exposes it as "Fractalize (Cantor)".
- 3D curve transforms are covered by the Phase 6 station: a passage exported to
  the station, transformed and projected back is the 3D transform of document
  material; a second curve-specific path is not needed.

Each generator validates its parameters, bounds every event, refuses malformed
input and participates in the golden fixtures (`testGenerators`: thirteen ids,
counts, hashes, seed sensitivity, bounds, refusals), the probe and
`--generator-check`. The modulation check also exercises the fractal expansion.

Deferred: iteration colour in the L-system, and a
dedicated curve-object 3D path beyond the station's points.

### Phase 8 - audition, export and interop (3-4 weeks)

Goal: a coherent workflow across the two apps.

- Shared offline renderer for CompositionLab audition (quarter-tone notes)
  using the engine/host render code; no second audio engine.
- "Send to UPICuitous" writes/opens the V8 document; recent-document handoff.
- 3D file export; MIDI/MusicXML export from the score (meters, tuplets,
  phrases where representable, with the loss matrix).
- Acceptance: round-trip CompositionLab -> host -> export; the loss inspector
  reports what the formats cannot say.

Status: the shared offline renderer and the export/handoff path are in place.

- `core/OfflineRender` renders composition events with the tempo map,
  quarter-tone pitches, chord tones, dynamics and a simple attack/release
  envelope, at a configurable sample rate (mono or stereo) and with a tail.
  `writeWavPcm16` writes a RIFF/WAVE file. This is the only renderer: the lab
  does not start a second audio engine. The audition artifact is the WAV, and
  Play streams the same rendered buffer through a JUCE audio device (the host
  plays the same V8 document).
- `upic/MidiImport` reads formats 0 and 1 (running status, tempo and meter
  meta events included), pairs note on/off per channel and imports each channel
  as a voice with velocity as dynamics. Pitch bend and the RPN bend range are
  applied, so a quarter-tone MIDI export round-trips its pitches; percussion is
  reported as pitched import.
- `upic/MidiExport` writes a format-0 SMF at 960 ticks per quarter: tempo
  markers from the tempo map, time signatures from the meter map, one note per
  pitch (chords become simultaneous notes), a channel per voice (voices above 16
  fold) and velocity from dynamics. The loss report counts quarter-tone
  roundings, clamped pitches and folded voices, and records the non-representable
  items (phrases, tuplet provenance, segments/reduction records). An opt-in
  quarter-tone mode gives each sounding note its own channel, sets the RPN
  pitch-bend range to 2 semitones on first use and bends by up to +/-0.5
  semitone; the 17th simultaneous note is dropped and counted.
- The MusicXML result notates architectural phrases as `<rehearsal>` marks,
  articulation phrases as `<words>` and dynamics changes as `<dynamics>`
  (pppp..fff). Its loss list still carries quantised durations, tuplet
  notation, segments/reduction records and articulations/techniques.
- Export tab: Render WAV, Export MIDI (with the quarter-tone toggle) and
  Export MusicXML write the files and show the loss report; Save handoff writes
  the current V8 document to `guerrero-handoff.json` in the temp folder, with
  Reveal and Copy path. The host opens the handoff in its workbench. The 3D
  station file export is the Phase 6 path.
- The top bar's **Import MIDI...** reads a `.mid`/`.midi` file into the
  document, and **Play** streams the rendered composition through a lazily
  opened audio device (`PlaybackEngine`, stopped on every edit); `Stop` resets
  it and a timer returns the button to Play at the end. A playhead slider seeks the rendered buffer while
playing, the timer moves it and a position/length label, and the score draws
the playhead line.
- `--export-check` renders, writes the WAV, exports MIDI/MusicXML and
  round-trips the document headlessly.

Recorded design decisions: the lab auditions the same offline renderer's buffer
through a JUCE device (no second synth engine); MIDI is
semitone-quantised by default with an explicit loss count, and the optional
quarter-tone mode uses MPE-style channel-per-note pitch bends (16-note ceiling);
the handoff is a file rather than a live process handshake, because the shared
V8 document is the contract.

Deferred: a graphical loss diff, MIDI file-format 2, and recent-file lists
beyond the single handoff path.

### Phase 9 - acceptance and hardening (ongoing)

- Real-window pass for the new views (CompositionLab and the host workbench).
  Automated captures at 1440/1280/1024 are recorded in
  `real-window-visual-pass.md`; the aesthetic sign-off remains human.
- Device and plugin passes for the host; profiling. The MSVC ASan host pass is
  recorded (`UPIC_ENABLE_ASAN`, `scripts/host-asan.ps1`, 4,786 / 0). The device
  pass (`--device-check` in both apps), the VST3 pluginval pass and the
  `--profiling-check` benchmark are recorded in
  `device-plugin-profiling-pass.md`, together with the VST3 pluginval pass
  (strictness 5, SUCCESS) and the 38-check plugin smoke test; a human
  plugin-host session and the real-window verdict remain user-driven.
- Documentation: update `PRODUCT_GAP_ANALYSIS.md`, the plans and the
  comparison; keep the evidence classes.

Status: the headless acceptance and hardening pass is recorded in
`composition-lab-phase9-acceptance.md`: engine 101/101, CTest 3/3, host 4,788/0,
boundary 6/0, all lab headless checks, six 1440x860 tab screenshots, a Debug
engine pass (101/101), an MSVC AddressSanitizer engine pass (101/101, no
reports) and an MSVC AddressSanitizer host pass (4,786/0, no reports)
and timing records. The host's device and pluginval passes are recorded in
`device-plugin-profiling-pass.md`; a human plugin-host session and the
human visual verdict remain user-driven; the screenshots and the `--screenshot`
mode support that pass. `PRODUCT_GAP_ANALYSIS.md` carries a dated addendum with
the CompositionLab state and the revised estimates.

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
  profiling) or the GENDYN G2+ licensing gate; the host sanitizer pass is
now recorded.
