# The canvas theme edge

The architecture note for R5.14. It describes the boundary R5.14 introduced -
the canvases' look - as it is after that phase, not as it is meant to be at
the end of the refactoring.

> **R5.14 gave the canvases one look.** The widgets, the plots' contents and
> the surfaces' gestures are still the surfaces'; what moved is the knowledge
> of *what a canvas is painted with* - its surface and its border.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/CanvasTheme.h    the description: the two roles' fill and border, and
                        the border's width
        |
        |  the surfaces convert the role into a colour and paint their own
        |  plot; they keep their grids, curves, lanes and labels
        v
Source/AmpTableEditor.h       the transfer curve: the overlay role
Source/ChannelPanel.h         the mixer's envelope: the overlay role
Source/FreqTableEditor.h      the frequency plot: the overlay role
Source/SequencePanel.h        the sequence's plot: the overlay role
Source/PerformanceView.h      the performance trajectory: the overlay role
Source/EnvelopeEditor.h       the envelope inspector: the inspector role
Source/WaveformEditor.h       the waveform editor: the inspector role
Source/ScoreRenderer.cpp      the score canvas: the inspector role
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing and the score palette among the tokens to
centralize. R5.12 took the card's frame; R5.14 takes the canvas. The review's
R053 also lists the curve canvas among the facilities that repeat.

Eight surfaces wrote the canvas again:

```cpp
g.setColour (juce::Colour (fill));
g.fillRect (plot);
g.setColour (juce::Colour (border));
g.drawRect (plot, 1);
```

The overlay cards' canvases - the amplitude tables' transfer curve, the
mixer's envelope, the frequency table's plot, the sequence's plot and the
performance view's trajectory - share the dark fill and the blue frame. The
main window's inspector canvases - the score, the envelope and the waveform -
share the card's surface and the card's border.

Nothing made the eight copies agree, and a new plotting surface would have had
to copy the look a ninth time.

## The description

```cpp
namespace upic::canvas_theme
{
    /** One canvas role's look: its surface and its border. */
    struct Look
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
    };

    /** The overlay cards' plotting surfaces. */
    constexpr Look kOverlay { 0xff14141a, 0xff3a4a6a };

    /** The main window's inspector surfaces. */
    constexpr Look kInspector { 0xff1e1e26, 0xff34343f };

    /** The border's width, in pixels. */
    constexpr float kBorderWidth = 1.0f;
}
```

The header holds no widget and no document, and it is free of JUCE: a role is
two ARGB values and a width is a number, so the look can be checked without a
window. The surfaces convert the role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the canvas theme to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | the surfaces | the fill | the border |
|---|---|---|---|
| `kOverlay` | the amplitude tables, the mixer, the frequency table, the sequence, the performance view | `0xff14141a` | `0xff3a4a6a` |
| `kInspector` | the score, the envelope, the waveform | `0xff1e1e26` | `0xff34343f` |

**The same value can be two roles.** The inspector canvas's fill is the card's
surface today (`0xff1e1e26`), and the overlay canvas's fill is the lists' fill
today (`0xff14141a`). The roles are named here so they can move apart. The
lists are not canvases, and their fill and border keep their own literals.

**The frame is one pixel.** The old surfaces drew a one-pixel `drawRect` on
the plot. The edge says the width once; the surfaces still draw the frame.

## The binding

The overlay surfaces ask for the overlay role:

```cpp
g.setColour (juce::Colour (upic::canvas_theme::kOverlay.fill));
g.fillRect (plot);
...
g.setColour (juce::Colour (upic::canvas_theme::kOverlay.border));
g.drawRect (plot, upic::canvas_theme::kBorderWidth);
```

The inspector surfaces ask for the inspector role:

```cpp
g.setColour(juce::Colour(upic::canvas_theme::kInspector.fill)); g.fillRect(plot);
g.setColour(juce::Colour(upic::canvas_theme::kInspector.border)); g.drawRect(plot, upic::canvas_theme::kBorderWidth);
```

## The suite

`Source/SelfTests/SelfTestCanvasTheme.cpp` is the look's contract: 18 checks were
written against the old code; 10 more came with the move, for 28.

It paints each surface off-screen and reads the pixels - no window, no device
and no message loop. It takes each plot from the surface's own accessor where
that is public (the amplitude tables, the mixer, the frequency table and the
sequence panel) and reconstructs it from the layout rule where it is private
(the envelope inspector, the waveform editor and the performance view).

It pins:

- the fill of each surface at a point away from the grid, the curve, the
  lanes and the labels;
- the frame at the plot's corner, exactly;
- the two roles being different.

The move added the checks that pin the edge against the app: each surface
paints the theme's role, the theme holds the values the surfaces have always
painted, and the theme keeps the two roles apart.

The suite has teeth - a one-step change to the overlay border makes all five
overlay border checks fail, and the theme's own values check with them. The
first border probe allowed an eight-step difference and let the change
through; it is exact now, because the one-pixel frame lands on the plot's
corner exactly.

## What is not covered yet

- **The lists are not canvases.** Their fill (`0xff14141a`) and border
  (`0xff34343f`) stay with the shells. They move with the theme registry's
  list role, not the canvas role.
- **The grid, the text and the playhead are still the surfaces'.** The grid's
  `0xff2a2a36`, the labels' `0xff7a7a88`, the selected row and the playhead
  are content, not the canvas's surface and frame.
- **The canvas's geometry is still the surfaces'.** The edge describes the
  look; the plot rectangles are the surfaces' layout. The card's geometry is
  `Source/OverlayCard.h`; the plot's geometry is each surface's.
- **The theme registry has more roles.** Typography, spacing, the lists and
  the score palette are still ahead. R5.14 is the canvas's role, not the whole
  registry.
