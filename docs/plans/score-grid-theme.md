# The score grid theme edge

The architecture note for R5.16. It describes the boundary R5.16 introduced -
the score canvas's grid - as it is after that phase, not as it is meant to be
at the end of the refactoring.

> **R5.16 gave the score's grid one look.** The branches, the geometry, the
> labels and the rest of the score's palette are still the renderer's; what
> moved is the knowledge of *what each grid role is painted with*.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ScoreGridTheme.h    the description: the five grid roles
        |
        |  the renderer asks for a role in each branch; it keeps the time
        |  step, the pitch range, the octave rule and the label text
        v
Source/ScoreRenderer.cpp   the score canvas's render
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvas; R5.15 the list; R5.16 takes the
first slice of the score's palette - its grid. The review's R056 (the optional
historical theme) is what makes the score's colours worth naming: a
historical palette can replace the roles without touching the branches.

The grid wrote the five colours in every branch:

```cpp
g.setColour (juce::Colour (0xff2a2a35));   // the time lines
g.setColour (juce::Colour (0xff26262f));   // the faint lines
g.setColour (juce::Colour (0xff3a3a4d));   // the strong lines
g.setColour (juce::Colour (0xffff9f0a));   // A440 / Ref
g.setColour (juce::Colour (0xff8a8a99));   // the labels
```

The same five appear in the osc layer's chromatic lines, the sample and live
layers' ratio lines and the custom tuning's degrees. Nothing made the branches
agree, and a historical palette would have had to find them all.

## The description

```cpp
namespace upic::score_grid_theme
{
    /** The time grid's lines. */
    constexpr std::uint32_t kGrid = 0xff2a2a35;

    /** The faint pitch lines: the half-octaves and the non-C lines. */
    constexpr std::uint32_t kFaintLine = 0xff26262f;

    /** The strong pitch lines: the Cs and the ratio lines. */
    constexpr std::uint32_t kStrongLine = 0xff3a3a4d;

    /** The reference line: A440 on the osc layer, the Ref on the sample one. */
    constexpr std::uint32_t kReferenceLine = 0xffff9f0a;

    /** The grid's labels. */
    constexpr std::uint32_t kLabel = 0xff8a8a99;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values, so the grid can be checked without a window. The
renderer converts a role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score grid to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | where it is painted | the value |
|---|---|---|
| `kGrid` | the time lines, every step | `0xff2a2a35` |
| `kFaintLine` | the half-octaves, the non-C pitch lines, the scale's other degrees | `0xff26262f` |
| `kStrongLine` | the C lines, the ratio lines, the scale's base | `0xff3a3a4d` |
| `kReferenceLine` | the A440 line, the sample layer's Ref line | `0xffff9f0a` |
| `kLabel` | the time labels, the note names, the ratio labels | `0xff8a8a99` |

**The same value can be two roles.** The reference line's orange is the arc
palette's orange too (`upic::paletteColour`), and the labels' grey is the
lists' text grey today. The roles are named here so they can move apart; the
other roles keep their own values until the theme registry says otherwise.

## The binding

The renderer asks for the role:

```cpp
g.setColour (juce::Colour (upic::score_grid_theme::kGrid));
...
g.setColour (juce::Colour (upic::score_grid_theme::kFaintLine));
...
g.setColour (juce::Colour (upic::score_grid_theme::kStrongLine));
...
g.setColour (juce::Colour (upic::score_grid_theme::kReferenceLine));
...
g.setColour (juce::Colour (upic::score_grid_theme::kLabel));
```

The branches still choose which role to paint; the edge only says what each
role is.

## The suite

The score render's own suite (`Source/SelfTests/SelfTestScoreRender.cpp`) is the grid's
contract: it grew by three checks at the characterization and seven with the
move, from 18 checks to 28.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. The grid's checks join the render's suite because they share
its rig: a page, an editor, the mapping and the painted image.

It pins:

- the time grid's colour, on and off;
- the faint pitch lines, by count and at a known line;
- a C line's strong colour and the A440 line's orange;
- the labels' colour.

The move added the checks that pin the edge against the app: each of the five
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the five roles apart.

The suite has teeth - a one-step change to the time grid makes the grid's own
check fail, and the theme's own values check with it.

## What is not covered yet

- **The grid's geometry is the renderer's.** The time step, the pitch range,
  the octave rule, the label text and the label positions stay with the
  renderer.
- **The rest of the score's palette is still the renderer's.** The zones'
  fill, border and label, the arcs' selection colours, the sample layer's
  overlays, the playhead, the workspace's mark, the gesture and the hints.
  They move with the next slices of the score's palette.
- **The arc colours are the waves' data.** `upic::paletteColour` and the
  waveform's own colour are not the theme's; they belong to the piece.
- **The typography is not here.** The labels' size and the hint's font stay
  with the renderer; they move with the typography, not with the colours.
