# The score guide theme edge

The architecture note for R5.19. It describes the boundary R5.19 introduced -
the score canvas's sieve guides - as it is after that phase, not as it is meant
to be at the end of the refactoring.

> **R5.19 gave the score's guides one look.** Which pitches the sieve lets
> through, the tuning's axis, the zone's clip and the time grid's step are
> still the renderer's; what moved is the knowledge of *what each guide role
> is painted with*.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ScoreGuideTheme.h  the description: the three guide roles
        |
        |  the renderer asks for a role; it keeps the pitches the sieve lets
        |  through, the tuning's axis, the zone's clip and the grid's step
        v
Source/ScoreRenderer.cpp  the score canvas's render
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvas; R5.15 the list; R5.16 the score's
grid; R5.17 the score's zones; R5.18 the score's chrome; R5.19 takes the
score's guides. The review's R056 (the optional historical theme) is what makes
the score's colours worth naming: a historical score draws its sieves
differently, and the roles make that a change of three values.

The renderer wrote the three colours again:

```cpp
drawSievePitches (..., juce::Colour (0x2438bdf8));   // the page's sieve
drawSievePitches (..., juce::Colour (0x3048e0a0));   // the zone's sieve
g.setColour (juce::Colour (0x2848e0a0));             // the zone's grid
```

## The description

```cpp
namespace upic::score_guide_theme
{
    /** The page's sieve: the pitches it lets through, as faint guides. */
    constexpr std::uint32_t kSieveGuide = 0x2438bdf8;

    /** A zone's sieve: the pitches it lets through, inside the zone. */
    constexpr std::uint32_t kZoneSieveGuide = 0x3048e0a0;

    /** A zone's time grid: the divisions it snaps to, inside the zone. */
    constexpr std::uint32_t kZoneTimeGrid = 0x2848e0a0;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values, so the guides can be checked without a window. The
renderer converts a role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score guides to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | where it is painted | the value |
|---|---|---|
| `kSieveGuide` | the page's sieve's pitch guides, across the plot | `0x2438bdf8` |
| `kZoneSieveGuide` | a zone's sieve's pitch guides, inside the zone | `0x3048e0a0` |
| `kZoneTimeGrid` | a zone's time grid, inside the zone | `0x2848e0a0` |

All three are translucent: the renderer blends them over what is behind them -
the canvas, the grid's lines, or a zone's own fill.

## The binding

The renderer asks for the role:

```cpp
drawSievePitches (..., juce::Colour (upic::score_guide_theme::kSieveGuide));
...
drawSievePitches (..., juce::Colour (upic::score_guide_theme::kZoneSieveGuide));
...
g.setColour (juce::Colour (upic::score_guide_theme::kZoneTimeGrid));
```

## The suite

The score render's own suite (`Source/SelfTests/SelfTestScoreRender.cpp`) is the guides'
contract: it grew by three checks at the characterization and five with the
move, from 53 checks to 61.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. The guides' checks join the render's suite because they share
its rig: a page, an editor, the mapping and the painted image.

It pins:

- the page's sieve's pitch guides, with the sieve on;
- a zone's sieve's pitch guides;
- a zone's time grid.

**The probes are where the renderer actually draws.**

- The page's guide is read on a C pitch with the grid off, so the backdrop is
  the canvas and nothing else.
- The zone's pitch guide is read on a column that is not one of the zone's
  time grid lines (they are every half second) - otherwise the probe reads
  both guides and their blend, which is not either role.
- The zone's time grid is read on a row that is not one of the pitch guides.
- All three are translucent, so they are read as the blend they are - within
  one step, because the renderer blends and truncates while
  `juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the three
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the three roles apart.

## The teeth, and what the translucency hides

The suite has teeth - but a translucent role is read through a blend, and a
blend hides small changes:

- A **one-step change** to the page's guide (`0x2438bdf8` to `0x2438bdf9`)
  leaves the rendered blend untouched - the guide is drawn at 14% alpha, so
  one step of one channel is a fraction of a step of a pixel - and **only the
  theme's own values check fails**. One failure, no others.
- A **larger step** (the alpha from `0x24` to `0x30`) moves the blend and
  makes the guide's own pixel check fail with it. Two failures, no others.

That is why the theme's values check is part of the suite and not a comment:
for the translucent roles it is the check that sees a one-step change at all.

## What is not covered yet

- **The guides' geometry is the renderer's.** Which pitches the sieve lets
  through, the tuning's axis, the zone's clip, the time grid's step and the
  guard on the number of lines stay with the renderer.
- **The in-progress gesture and the marquee are still the renderer's.** The
  stroke, the rubber band, the zone's rubber rectangle and the selection
  marquee.
- **The arcs' colours are the waves' data.** `upic::paletteColour` and the
  waveform's own colour are not the theme's; they belong to the piece.
- **The typography is not here.** The guides have no text; the labels' font
  stays with the renderer.
