# The arc list's palette edge

The architecture note for R5.25. It describes the boundary R5.25 introduced -
the arc list's palette - as it is after that phase, not as it is meant to be
at the end of the refactoring.

> **R5.25 gave the arc list's palette one owner.** The panel still draws
> every pixel by hand; what moved is its colours - out of thirteen literal
> sites, into the theme registry's eleventh slice, behind a JUCE-free door.

## The boundary

```
Source/ThemeRegistry.h   the roles: ArcListLook, RevLook, ModeLook;
                          one value set per theme
        ^
        |  the active theme's palette
        |
Source/ArcListTheme.h    the door: using Look = ArcListLook; look()
        |
        |  the panel reads the roles
        v
Source/ArcListPanel.h    the frame, the column header, the selected row,
                         the rows' titles and their columns,
                         the Rev box and the mode box
```

The review's R055 ("Extract LookAndFeel and theme registry") has four halves
in this refactoring. R5.21 took the app's colours - the theme registry, one
value set per theme. R5.22 took the widgets' behaviour - the look and feel
that says what is painted and how. R5.23 took the controls' own look, R5.24
the app's text and R5.25 the arc list's palette.

## The roles

```cpp
namespace upic
{
    struct RevLook
    {
        std::uint32_t on = 0;      // the face when the arc is reversed
        std::uint32_t off = 0;     // the face when it is not
        std::uint32_t frame = 0;   // the box's one-pixel frame
        std::uint32_t text = 0;    // the ink of its "R"
    };

    struct ModeLook
    {
        std::uint32_t face = 0;    // the box's face
        std::uint32_t frame = 0;   // the box's one-pixel frame
        std::uint32_t text = 0;    // the caption's colour
    };

    struct ArcListLook
    {
        std::uint32_t frame = 0;              // the panel's frame
        std::uint32_t header = 0;             // the column header
        std::uint32_t selectedRow = 0;        // the selected row's wash
        std::uint32_t rowTitle = 0;           // a row's title
        std::uint32_t rowTitleSelected = 0;   // a chosen row's title
        std::uint32_t rowColumn = 0;          // a row's columns
        std::uint32_t rowColumnSelected = 0;  // a chosen row's columns
        RevLook rev;
        ModeLook mode;
    };
}
```

The modern theme's values:

| Role | Value | Who wears it |
|---|---|---|
| `frame` | `0xff24242c` | the panel's border |
| `header` | `0xff6a6a76` | the column header - "id, Hz, time s, page, space" |
| `selectedRow` | `0x30ffffff` | the wash behind the chosen arc |
| `rowTitle` | `0xffd6d6e0` | an arc's "#id" |
| `rowTitleSelected` | `0xffffffff` | the chosen arc's "#id" |
| `rowColumn` | `0xff9a9aa8` | a row's Hz, time, page and space |
| `rowColumnSelected` | `0xffe8e8f0` | the chosen row's four |
| `rev.on` | `0xff64d2ff` | the Rev box when the arc is reversed |
| `rev.off` | `0xff3a3a46` | the Rev box when it is not |
| `rev.frame` | `0xff8a8a99` | the Rev box's frame |
| `rev.text` | `0xff10101a` | the Rev box's "R" |
| `mode.face` | `0xff23232b` | the mode box's face |
| `mode.frame` | `0xff4a4a56` | the mode box's frame |
| `mode.text` | `0xffc7d2e0` | the mode box's caption |

Two facts about the values:

- **`selectedRow` is a wash, not a colour.** It is white at 19% over the
  panel's background, and it is read as a blend - the panel's background is
  `upic::uiBackground()`, and the two are multiplied.
- **`rev.on` is the OSC group's accent too.** That is a coincidence: the Rev
  box's cyan says "this arc runs backwards", and the OSC group's blue says
  "these arcs are oscillators". A theme is free to let them differ.

The header is free of JUCE: the colours are ARGB values, so the palette can
be checked without a window. It is **not** one of the gate's JUCE-free
groups. The gate's five groups are the same five as before this phase;
adding the theme headers to the checker's list is R8's business, and the
suite pins the header instead.

## What stays with the arc list

- **The layout.** The columns' widths, the row heights, the header's titles,
  the padding and the panel's scale are the panel's own.
- **The group's accent.** The group header wears the group's own colour -
  the OSC group's blue, the sample group's amber, the live group's red, the
  PM group's violet. Those are the *kinds'* data, as the arcs' palette is the
  *waves'* data: they say which kind of arc a group holds, and they are set
  by the model (`MainComponent::rebuildArcList`), not by the theme.
- **The rows' wording**, and the row's own data - the arc's id, its pitch
  range, its time span, its page and its frequency space.

## The suite

The arc list's own suite (`Source/SelfTests/SelfTestArcListTheme.cpp`) grew by 18
checks at the characterization and one with the move, from 0 checks to 19.

It paints the panel off-screen and reads the palette by its pixels. The
panel's scale is one when it is 620 tall, so the rows land where the probes
expect them: the column header is 14 tall, a row is 20, a group header is 22,
and the first row starts at y = 20.

Three notes for anyone writing a check in this area:

- **Read an image after the `Graphics` that drew into it has gone**, and read
  the *filled* rectangles exactly - the faces are opaque.
- **A drawn glyph's core is the text's own colour and its edges are blends**,
  so the text is read with a tolerance of one; a filled face is read exactly.
- **A one-pixel frame is read where it is drawn**: a rounded box's frame is a
  stroke over its own face, at half coverage, so the frame's colour is read
  as the blend of the two - `face.overlaidWith (frame.withAlpha (0.5f))` -
  and the software renderer agrees with that arithmetic exactly.

The suite also writes down the palette's relationships: the rows' two levels
are apart, the selected row's fill is a wash rather than a colour of its own,
the two boxes wear different faces, and the group header wears the group's
own accent rather than one of the list's roles.

## What is not covered yet

- **The fonts are not named.** They are sizes that scale, and the look and
  feel owns them for now; there is no named family, weight or size in the
  registry yet.
- **The panel's background is the window's background** (`upic::uiBackground`),
  not a role of its own.
- **The arc list's rows are not the three lists' rows.** R5.15's list roles
  belong to the amplitude tables' bank, the mixer's channels and the group
  panel's groups; this panel is the score's inventory and has its own
  palette.
- **There is one theme.** The historical theme (the review's R056) was
  skipped by instruction; with the values in one table per theme, it would be
  a second value set.
