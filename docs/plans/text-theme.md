# The app's text edge

The architecture note for R5.24. It describes the boundary R5.24 introduced -
the app's text levels - as it is after that phase, not as it is meant to be
at the end of the refactoring.

> **R5.24 gave the app's text one owner.** The labels and the drawn text
> stay where they are; what moved is their colours - out of twenty-three
> label sites and four drawn-text sites, into the theme registry's tenth
> slice, behind a JUCE-free door.

## The boundary

```
Source/ThemeRegistry.h   the roles: TextLook; one value set per theme
        ^
        |  the active theme's text
        |
Source/TextTheme.h       the door: using Look = TextLook; look()
        |
        |  the labels and the drawn text read the levels
        v
the window's labels, the panels' labels, the lists' row text,
the status line, the hints
```

The review's R055 ("Extract LookAndFeel and theme registry") has three halves
in this refactoring. R5.21 took the app's colours - the theme registry, one
value set per theme. R5.22 took the widgets' behaviour - the look and feel
that says what is painted and how. R5.23 took the controls' own look, and
R5.24 the app's text.

## The levels

```cpp
namespace upic
{
    struct TextLook
    {
        std::uint32_t strong = 0;      // the window's own labels
        std::uint32_t secondary = 0;   // the panels' labels
        std::uint32_t row = 0;         // the lists' row text
        std::uint32_t hint = 0;        // the status line
        std::uint32_t dim = 0;         // the hints
    };
}
```

The modern theme's values:

| Level | Value | Who wears it |
|---|---|---|
| `strong` | `0xffffffff` | the toolbar's labels (the scrub row, the grain, the drag smoothing, the clock), the OSC and live rows, the score view bar's readout |
| `secondary` | `0xffc9c9d4` | the material's labels (the slot, the reference, the pitch, the gain), the voice label, the score view bar's point labels, the sample panel's info label |
| `row` | `0xffd0d0d8` | the three lists' row text - the amplitude tables' bank, the mixer's channels, the group panel's groups |
| `hint` | `0xff9a9aa5` | the status line |
| `dim` | `0xff7a7a86` | the keyboard's and the material's hints, the sample panel's empty message |

The levels are apart: the hint is not the dim, the dim is not the secondary,
and the strong is not the secondary. A text level that could not be told from
another is not a level.

The header is free of JUCE: the colours are ARGB values, so the text can be
checked without a window. It is **not** one of the gate's JUCE-free groups.
The gate's five groups are the same five as before this phase; adding the
theme headers to the checker's list is R8's business, and the suite pins the
header instead.

## What stays with the text's owners

- **The fonts.** They are sizes that scale, and the look and feel owns them
  for now; there is no named family, weight or size in the registry yet.
- **The wording and the placement.** A level says how bright the text is,
  not what it says or where it sits.
- **The outliers**, each for a reason:
  - the OSC status label's `0xff9a9aa6` is one step from the hint level - a
    one-off the app has always painted;
  - the MIDI section label's amber (`0xffe0a040`) and the OSC section
    label's blue (`0xff64d2ff`) are their sections' accents;
  - the wave shape buttons' captions are white on the wave's own colour;
  - the score view bar's editors keep their own empty-text colour - an
    editor's placeholder is drawn over its children, and a headless render
    does not draw it;
  - the arc list has a palette of its own;
  - the plot axis labels are `0xff7a7a88`, one step from the dim level;
  - the sample panel's signal line is `0xff9a9aa5` - a line, not text;
  - the wave and envelope editors' captions belong to those editors.

## The suite

The text's own suite (`Source/SelfTests/SelfTestTextTheme.cpp`) grew by 15 checks at
the characterization and three with the move, from 0 checks to 18.

It reads the text through the components that own it: 23 labels by their
colour id, and the three lists' row text and the sample panel's empty
message by their pixels.

Two notes for anyone writing a check in this area:

- **Read an image after the `Graphics` that drew into it has gone**, and
  count the pixels with a tolerance: a glyph's core is the text's own
  colour, its edges are blends. A one-step drift in a drawn colour is
  therefore caught by the theme's table, not by the pixels.
- **A label is found by its name where the app gives it one, and by what it
  says where it does not** - the app's labels that have no name are found
  as the unnamed label with that text.

## What is not covered yet

- **The typography is not a token.** The panels' text *levels* are named;
  their fonts are not.
- **The arc list has a palette of its own.** Its titles, its columns and its
  header are levels too, and they are not in this slice.
- **The plot's guide lines and axis labels** are not text levels: the lines
  are the plots' guides and the labels are one step from the dim level.
- **There is one theme.** The historical theme (the review's R056) was
  skipped by instruction; with the values in one table per theme, it would be
  a second value set.
