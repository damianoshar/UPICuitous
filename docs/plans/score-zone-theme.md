# The score zone theme edge

The architecture note for R5.17. It describes the boundary R5.17 introduced -
the score canvas's sieve zones - as it is after that phase, not as it is meant
to be at the end of the refactoring.

> **R5.17 gave the sieve zones one look.** The rectangles, the selection rule,
> the label's text and the border's thickness are still the renderer's; what
> moved is the knowledge of *what each zone role is painted with*.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ScoreZoneTheme.h   the description: the four zone roles
        |
        |  the renderer asks for a role; it keeps the rectangle, the
        |  selection rule, the label's text and the frame's thickness
        v
Source/ScoreRenderer.cpp  the score canvas's render
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvas; R5.15 the list; R5.16 the score's
grid; R5.17 takes the score's zones. The review's R056 (the optional
historical theme) is what makes the score's colours worth naming: a
historical score paints its zones differently, and the roles make that a
change of four values.

The renderer wrote the four colours again:

```cpp
g.setColour (juce::Colour (0x2a5ac8fa));
g.fillRect (rect);
g.setColour (z.id == s.selectedZone ? juce::Colour (0xff8ad4ff)
                                    : juce::Colour (0x805ac8fa));
g.drawRect (rect, z.id == s.selectedZone ? 2.0f : 1.0f);
...
overlay.push_back({ lab, 10.0f, juce::Colour (0xffb8e0ff), ... });
```

## The description

```cpp
namespace upic::score_zone_theme
{
    /** The zone's translucent fill. */
    constexpr std::uint32_t kFill = 0x2a5ac8fa;

    /** The zone's border. */
    constexpr std::uint32_t kBorder = 0x805ac8fa;

    /** The selected zone's border: a brighter frame, twice as thick. */
    constexpr std::uint32_t kBorderSelected = 0xff8ad4ff;

    /** The zone's label. */
    constexpr std::uint32_t kLabel = 0xffb8e0ff;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values, so the zones can be checked without a window. The
renderer converts a role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score zones to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | where it is painted | the value |
|---|---|---|
| `kFill` | the zone's translucent fill | `0x2a5ac8fa` |
| `kBorder` | the zone's frame | `0x805ac8fa` |
| `kBorderSelected` | the selected zone's frame, twice as thick | `0xff8ad4ff` |
| `kLabel` | the zone's label (`m12{0,3} s50%`) | `0xffb8e0ff` |

**The same value can be two roles.** The zone's fill is the arc palette's blue
today. The roles are named here so they can move apart; the arcs keep their
own colours.

## The binding

The renderer asks for the role:

```cpp
g.setColour (juce::Colour (upic::score_zone_theme::kFill));
g.fillRect (rect);
g.setColour (z.id == s.selectedZone ? juce::Colour (upic::score_zone_theme::kBorderSelected)
                                    : juce::Colour (upic::score_zone_theme::kBorder));
g.drawRect (rect, z.id == s.selectedZone ? 2.0f : 1.0f);
...
overlay.push_back({ lab, 10.0f, juce::Colour (upic::score_zone_theme::kLabel), ... });
```

## The suite

The score render's own suite (`Source/SelfTests/SelfTestScoreRender.cpp`) is the zones'
contract: it grew by four checks at the characterization and six with the
move, from 28 checks to 38.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. The zones' checks join the render's suite because they share
its rig: a page, an editor, the mapping and the painted image.

It pins:

- the zone's fill, as the translucent blend it is;
- the zone's border, on the top edge and on the left edge;
- the zone's label.

**The zone is placed on whole pixels.** A frame on a fractional edge is spread
over two rows, and the two rows are blends of the border and of what is behind
it - not the border's colour. The suite places the zone's edges on whole
pixels (the times are whole seconds, the frequencies come from the editor's
own `yToFreq` at whole rows) and reads the rectangle from the editor's
`zoneRectForTest`.

**The translucent blend is compared within one step.** The renderer blends a
translucent colour over the pixel and truncates; `juce::Colour::overlaidWith`
rounds. The two can differ by one in a channel, so the suite's `near` helper
compares the blend within one. The opaque fill and the label are compared
exactly.

The move added the checks that pin the edge against the app: each of the four
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the four roles apart.

The selected zone's border is the one role no check reads from a pixel: the
editor has no public way to select a zone, so the theme's own values check
pins it.

The suite has teeth - a one-step change to the fill makes the fill's two
checks fail (R5.1's translucent fill and R5.17's) and the theme's own values
check with it. Three failures, no others.

## What is not covered yet

- **The zones' geometry is the renderer's.** The rectangle, the selection
  rule, the label's text and position and the frame's thickness stay with the
  renderer.
- **The rest of the score's palette is still the renderer's.** The arcs'
  selection colours, the sample layer's overlays, the playhead, the
  workspace's mark, the gesture and the hints.
- **The arc colours are the waves' data.** `upic::paletteColour` and the
  waveform's own colour are not the theme's; they belong to the piece.
- **The typography is not here.** The label's size and the hint's font stay
  with the renderer; they move with the typography, not with the colours.
