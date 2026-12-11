# The list theme edge

The architecture note for R5.15. It describes the boundary R5.15 introduced -
the lists' look - as it is after that phase, not as it is meant to be at the
end of the refactoring.

> **R5.15 gave the lists one look.** The rows, the chips, the text and the
> scroll position are still the panels'; what moved is the knowledge of *what
> a list is painted with* - its surface, its border and its selected row.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ListTheme.h      the description: the surface, the border, the
                        selected row and the border's width
        |
        |  the panels convert the role into a colour and paint their own
        |  list; they keep their rows, chips, text and scrolling
        v
Source/AmpTableEditor.h       the amplitude tables' bank
Source/ChannelPanel.h         the mixer's channel list
Source/GroupPanel.h           the arc-group panel's list
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colours among the tokens to centralize. R5.12
took the card's frame; R5.14 took the canvas; R5.15 takes the list.

Three lists wrote the look again:

```cpp
g.setColour (juce::Colour (0xff14141a));
g.fillRect (list);
g.setColour (juce::Colour (0xff34343f));
g.drawRect (list, 1);
...
if (i == sel)
{
    g.setColour (juce::Colour (0xff2c3e58));
    g.fillRect (row);
}
```

The amplitude tables' bank, the mixer's channel list and the arc-group panel's
list share the dark surface, the frame and the blue selected row. Nothing made
the three copies agree, and a fourth list would have had to copy the look
again.

## The description

```cpp
namespace upic::list_theme
{
    /** The list's surface. */
    constexpr std::uint32_t kFill = 0xff14141a;

    /** The list's border. */
    constexpr std::uint32_t kBorder = 0xff34343f;

    /** The selected row's fill. */
    constexpr std::uint32_t kSelectedRow = 0xff2c3e58;

    /** The border's width, in pixels. */
    constexpr int kBorderWidth = 1;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values and the width is a number, so the look can be checked
without a window. The panels convert the role into a `juce::Colour` at the
boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the list theme to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | the lists | the value |
|---|---|---|
| `kFill` | the amplitude tables, the mixer, the arc groups | `0xff14141a` |
| `kBorder` | the amplitude tables, the mixer, the arc groups | `0xff34343f` |
| `kSelectedRow` | the amplitude tables, the mixer, the arc groups | `0xff2c3e58` |

**The same value can be two roles.** The list's surface is the overlay
canvas's fill today, and the list's border is the card's border today. The
roles are named here so they can move apart. The canvases and the card keep
their own roles.

**The rows are not the look.** The row height, the colour chip, the row's
inset and the text stay with the panels. The text's colour (`0xffd0d0d8`)
moves with the typography, not with the list's surface. The mixer's scrollbar
keeps its own colours.

## The binding

The three lists ask for the theme's role:

```cpp
g.setColour (juce::Colour (upic::list_theme::kFill));
g.fillRect (list);
g.setColour (juce::Colour (upic::list_theme::kBorder));
g.drawRect (list, upic::list_theme::kBorderWidth);
...
if (i == sel)
{
    g.setColour (juce::Colour (upic::list_theme::kSelectedRow));
    g.fillRect (row);
}
```

## The suite

`Source/SelfTests/SelfTestListTheme.cpp` is the look's contract: 13 checks were written
against the old code; 11 more came with the move, for 24.

It paints each shell off-screen and reads the pixels - no window, no device
and no message loop. It takes each list from the panel's own `listRect()`.

It pins:

- the surface below the last row, away from the rows and the text;
- the frame at the list's top-left corner, exactly;
- the selected row's fill at its right edge, past the chip and the text;
- the three lists agreeing on all three colours, and the selected row being a
  third colour.

The move added the checks that pin the edge against the app: each list paints
the theme's surface, border and selected row; the theme holds the values the
lists have always painted; and the theme keeps the selected row apart from the
surface and the frame.

The suite has teeth - a one-step change to the selected row makes the three
selected-row checks fail, and the theme's own values check with them.

## What is not covered yet

- **The rows are not the look.** The row height, the colour chip, the row's
  inset and the text stay with the panels. They move with the layout metrics
  (the review's R054) and the typography, not the list's surface.
- **The text's colour is typography.** `0xffd0d0d8` is the same in the three
  lists, but it belongs with the other text colours, not with the surface.
- **The mixer's scrollbar is its own.** Its background, track and thumb
  colours stay with the widget.
- **The theme registry has more roles.** Typography, spacing, the score
  palette and the remaining colours are still ahead. R5.15 is the list's role,
  not the whole registry.
