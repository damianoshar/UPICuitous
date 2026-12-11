# The score gesture theme edge

The architecture note for R5.20. It describes the boundary R5.20 introduced -
the score canvas's gesture - as it is after that phase, not as it is meant to
be at the end of the refactoring.

> **R5.20 gave the score's gesture one look.** The stroke's path, the band's
> anchor, the rubber rectangle's corners, the marquee's rectangle and the
> three opacities are still the renderer's; what moved is the knowledge of
> *what each gesture role is painted with*.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ScoreGestureTheme.h  the description: the three gesture roles
        |
        |  the renderer asks for a role; it keeps the paths, the anchor, the
        |  corners, the rectangle and the three opacities
        v
Source/ScoreRenderer.cpp    the score canvas's render
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvas; R5.15 the list; R5.16 the score's
grid; R5.17 the score's zones; R5.18 the score's chrome; R5.19 the score's
guides; R5.20 takes the score's gesture - the last of its palette. The
review's R056 (the optional historical theme) is what makes the score's
colours worth naming: a historical score draws its gestures differently, and
the roles make that a change of three values.

The renderer wrote the colours again:

```cpp
g.setColour (juce::Colours::white.withAlpha (0.9f));   // the stroke
g.setColour (juce::Colours::white.withAlpha (0.7f));   // the rubber band
g.setColour (juce::Colours::white.withAlpha (0.5f));   // the rubber rectangle
g.setColour (juce::Colour (0x30ffffff));               // the marquee's fill
g.setColour (juce::Colour (0xff8ab0ff));               // the marquee's frame
```

## The description

```cpp
namespace upic::score_gesture_theme
{
    /** The gesture's ink: the stroke, the rubber band and the rubber rectangle. */
    constexpr std::uint32_t kInk = 0xffffffff;

    /** The selection marquee's fill. */
    constexpr std::uint32_t kMarqueeFill = 0x30ffffff;

    /** The selection marquee's frame. */
    constexpr std::uint32_t kMarqueeBorder = 0xff8ab0ff;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values, so the gesture can be checked without a window. The
renderer converts a role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score gesture to
the checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | where it is painted | the value |
|---|---|---|
| `kInk` | the freehand stroke, the rubber band and the rubber rectangle | `0xffffffff` |
| `kMarqueeFill` | the selection marquee's fill | `0x30ffffff` |
| `kMarqueeBorder` | the selection marquee's frame | `0xff8ab0ff` |

**The opacities stay with the renderer.** The stroke is drawn at 90%, the
rubber band at 70% and the rubber rectangle at 50%. Those three numbers are
the gesture's own meaning - the strongest thing the pointer is doing, and two
progressively fainter echoes of it - and not a colour, so they stay where they
are:

```cpp
g.setColour (juce::Colour (upic::score_gesture_theme::kInk).withAlpha (0.9f));
```

## The binding

The renderer asks for the role:

```cpp
g.setColour (juce::Colour (upic::score_gesture_theme::kInk).withAlpha (0.9f));
...
g.setColour (juce::Colour (upic::score_gesture_theme::kInk).withAlpha (0.7f));
...
g.setColour (juce::Colour (upic::score_gesture_theme::kInk).withAlpha (0.5f));
...
g.setColour (juce::Colour (upic::score_gesture_theme::kMarqueeFill));
g.fillRect (mr);
g.setColour (juce::Colour (upic::score_gesture_theme::kMarqueeBorder));
g.drawRect (mr, 1.0f);
```

## The suite

The score render's own suite (`Source/SelfTests/SelfTestScoreRender.cpp`) is the
gesture's contract: it grew by five checks at the characterization and seven
with the move, from 61 checks to 73.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. The gesture's checks join the render's suite because they
share its rig: a page, an editor, the mapping and the painted image.

It pins:

- the freehand stroke in progress;
- the line's rubber band;
- the zone's rubber rectangle;
- the selection marquee's fill and its frame.

**The pointer drives the gesture.** The gesture is the one thing the canvas
draws that the pointer has to start, so the suite drives the pointer the way
the app's own UI tests do: a `juce::MouseEvent` down and a drag, through the
editor's own mouse handlers and the tools that own them (R5.4's
`Source/ScoreEditingTools.h`), with the gesture left in progress - no release,
so the canvas is painted mid-gesture.

Each gesture is driven with its own tool - Draw, Line, Zone, Select - and the
grid is off, so the backdrop is the canvas.

**The probes are where the renderer actually draws.**

- The stroke and the band are 1.5 px wide, so they are read on a half-pixel
  row (100.5), where the row is fully covered instead of split over two.
- The rubber rectangle's frame is read on its top edge, clear of the corners.
- The marquee's frame is read on its top edge and its fill inside it.
- The three inks are translucent, so they are read as the blend they are -
  within one step, because the renderer blends and truncates while
  `juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the three
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the three roles apart.

The suite has teeth - a one-step change to the marquee's frame
(`0xff8ab0ff` to `0xff8ab0fe`) makes the frame's own check fail and the
theme's own values check with it. Two failures, no others.

## What is not covered yet

- **The gesture's geometry is the renderer's.** The stroke's path, the band's
  anchor, the rubber rectangle's corners, the marquee's rectangle and the
  three opacities stay with the renderer.
- **The arcs' colours are the waves' data.** `upic::paletteColour`, the
  waveform's own colour and the live arc's neutral white are not the theme's;
  they belong to the piece.
- **The typography is not here.** The arc tags' font stays with the renderer;
  it moves with the typography, not with the colours.
- **The score's palette is now whole.** The grid (R5.16), the zones (R5.17),
  the chrome (R5.18), the guides (R5.19) and the gesture (R5.20) are the
  score's five slices. What is left of the theme registry is the typography,
  the spacing and the rest of the app's colours - the card, the canvas and
  the lists are already there.
