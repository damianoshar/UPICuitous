# CompositionLab headless checks

This command table is generated from `CompositionLab/Main.cpp`. To refresh it,
run `./scripts/check-boundaries.ps1 -UpdateLabChecks` from the application
repository root. The boundary check verifies the table in CI.

Run the standalone CompositionLab executable with a check flag. For checks
that require a fixture, pass an absolute path to a Lab composition JSON file.
Fixtures are available in `docs/fixtures/`. Missing fixture arguments print
usage and exit with code 2.

For an additional rendering check, pass the absolute path of
`docs/fixtures/compositionlab-julia-180407.json` after `--fractal-matrix-check`.
This optional generator preset exercises settings import, the preview event
count and the colours in both Work matrix and See source.

| Flag | Required argument |
| --- | --- |
| `--a11y-check` | None |
| `--check` | `<fixture.json>` |
| `--chord-projection-check` | None |
| `--colour-check` | None |
| `--composition-tree-check` | None |
| `--contour-modes-check` | None |
| `--control-check` | None |
| `--density-map-check` | None |
| `--device-check` | None |
| `--elements-check` | None |
| `--elements-transfer-check` | None |
| `--emigration-check` | None |
| `--encapsulation-check` | None |
| `--enharmony-check` | None |
| `--eraser-check` | None |
| `--export-check` | `<fixture.json>` |
| `--first-measure-check` | None |
| `--fractal-matrix-check` | None |
| `--fractal-mosaic-check` | None |
| `--fractal-score-model-check` | None |
| `--generator-check` | None |
| `--gesture-check` | None |
| `--grace-check` | None |
| `--history-check` | None |
| `--ifs-object-check` | None |
| `--image-check` | None |
| `--inverse-julia-check` | None |
| `--layout-check` | None |
| `--long-session-check` | None |
| `--lsystem-branch-check` | None |
| `--lsystem-colour-check` | None |
| `--lsystem-growth-check` | None |
| `--lsystem-models-check` | None |
| `--lsystem-object-check` | None |
| `--lsystem-rotation-check` | None |
| `--lsystem-rules-check` | None |
| `--lsystem-score-graft-check` | None |
| `--mandelbulb-check` | None |
| `--midi-import-check` | `<fixture.json>` |
| `--modulation-check` | `<fixture.json>` |
| `--paste-score-check` | None |
| `--pitch-information-check` | None |
| `--playback-check` | None |
| `--profiling-check` | None |
| `--recent-check` | None |
| `--reduction-check` | `<fixture.json>` |
| `--repeated-notes-check` | None |
| `--reverse-pitch-check` | `<fixture.json>` |
| `--rhythm-grid-check` | None |
| `--score-check` | `<fixture.json>` |
| `--score-layer-check` | None |
| `--score-matrix-check` | None |
| `--screen-colour-check` | None |
| `--second-layer-check` | `<fixture.json>` |
| `--section-navigation-check` | None |
| `--segmentation-check` | `<fixture.json>` |
| `--slot-edit-check` | None |
| `--staff-guide-check` | None |
| `--station-check` | `<fixture.json>` |
| `--systems-check` | None |
| `--visual-contract-check` | None |
| `--voice-check` | None |
