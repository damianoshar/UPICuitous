# The score chrome theme edge

The architecture note for R5.18. It describes the boundary R5.18 introduced -
the score canvas's own chrome - as it is after that phase, not as it is meant
to be at the end of the refactoring.

> **R5.18 gave the score's chrome one look.** The playhead's position, the
> triangle's shape, the grip's row, the plate's inset and the hints' text are
> still the renderer's; what moved is the knowledge of *what each chrome role
> is painted with*.

> **R5.21 moved the values.** They live in the theme registry now
> (`Source/ThemeRegistry.h`), one value set per theme; the constants below
> are the ones this phase wrote, and the edge is now a door into the active
> theme's roles. See [`theme-registry.md`](theme-registry.md).

## The boundary

```
Source/ScoreChromeTheme.h  the description: the six chrome roles
        |
        |  the renderer asks for a role; it keeps the playhead's position,
        |  the triangle's shape, the grip's row, the plate's inset and the
        |  hints' text
        v
Source/ScoreRenderer.cpp   the score canvas's render
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvas; R5.15 the list; R5.16 the score's
grid; R5.17 the score's zones; R5.18 takes the score's chrome. The review's
R056 (the optional historical theme) is what makes the score's colours worth
naming: a historical score has its own playhead and its own hints, and the
roles make that a change of six values.

The renderer wrote the six colours again:

```cpp
g.setColour (juce::Colour (0x5042506a));   // the centre scrub line
g.setColour (juce::Colour (0xcc0e0e14));   // the plate under the labels
g.setColour (juce::Colour (0xffff375f));   // the playhead
g.setColour (juce::Colour (0xff30d158));   // the workspace's mark
drawHintRight (hint, 11.0f, juce::Colour (0xff9a9aa5), ...);
drawHintRight (help, 10.0f, juce::Colour (0xff6f7080), ...);
```

## The description

```cpp
namespace upic::score_chrome_theme
{
    /** The playhead: its line and its triangle. */
    constexpr std::uint32_t kPlayhead = 0xffff375f;

    /** The workspace's mark: the canvas's frame and its caption. */
    constexpr std::uint32_t kWorkspaceMark = 0xff30d158;

    /** The centre scrub line: the grip that moves the playhead. */
    constexpr std::uint32_t kScrubGrip = 0x5042506a;

    /** The plate under the canvas's labels, so they stay readable. */
    constexpr std::uint32_t kLabelPlate = 0xcc0e0e14;

    /** The hint line. */
    constexpr std::uint32_t kHint = 0xff9a9aa5;

    /** The second hint line. */
    constexpr std::uint32_t kHintSub = 0xff6f7080;
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values, so the chrome can be checked without a window. The
renderer converts a role into a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the score chrome to the
checker's list is R8's business, and the suite pins the header instead.

## The roles

| the role | where it is painted | the value |
|---|---|---|
| `kPlayhead` | the playhead's line and its triangle | `0xffff375f` |
| `kWorkspaceMark` | the canvas's frame and its caption, when the workspace marks it | `0xff30d158` |
| `kScrubGrip` | the centre scrub line (translucent) | `0x5042506a` |
| `kLabelPlate` | the plate under the canvas's labels (translucent) | `0xcc0e0e14` |
| `kHint` | the hint line | `0xff9a9aa5` |
| `kHintSub` | the second hint line | `0xff6f7080` |

**The same value can be two roles.** The playhead's red is the arc palette's
pink today (`upic::paletteColour`), and the hint's grey is the status label's
grey in the toolbar. The roles are named here so they can move apart; the
other roles keep their own values.

## The binding

The renderer asks for the role:

```cpp
g.setColour (juce::Colour (upic::score_chrome_theme::kScrubGrip));
...
g.setColour (juce::Colour (upic::score_chrome_theme::kLabelPlate));
...
g.setColour (juce::Colour (upic::score_chrome_theme::kPlayhead));
...
g.setColour (juce::Colour (upic::score_chrome_theme::kWorkspaceMark));
...
drawHintRight (hint, 11.0f, juce::Colour (upic::score_chrome_theme::kHint), ...);
drawHintRight (help, 10.0f, juce::Colour (upic::score_chrome_theme::kHintSub), ...);
```

## The suite

The score render's own suite (`Source/SelfTests/SelfTestScoreRender.cpp`) is the
chrome's contract: it grew by six checks at the characterization and nine
with the move, from 38 checks to 53.

It paints the score off-screen and reads the pixels - no window, no device and
no message loop. The chrome's checks join the render's suite because they
share its rig: a page, an editor, the mapping and the painted image.

It pins:

- the playhead's line and its triangle;
- the workspace's mark;
- the centre scrub line;
- the plate under the labels;
- the two hint lines.

**The probes are where the renderer actually draws.**

- The playhead's triangle is read one column to the left of the line: the
  triangle's own pixels, not the line's, and not the antialiased edge between
  them. (JUCE's pixel grid is offset by half a pixel, so the triangle's
  interior is one column left of the line's column.)
- The scrub line is read clear of the note labels' plates at the plot's left
  end, which sit on top of it.
- The plate and the scrub line are translucent, so they are read as the blend
  they are - within one step, because the renderer blends and truncates while
  `juce::Colour::overlaidWith` rounds.

The move added the checks that pin the edge against the app: each of the six
roles is painted where the suite reads it, the theme holds the values the
renderer has always painted, and the theme keeps the six roles apart.

The suite has teeth - a one-step change to the playhead makes the playhead's
two pixel checks fail (R5.1's playhead and R5.18's triangle) and the theme's
own values check with it. Three failures, no others.

## What is not covered yet

- **The chrome's geometry is the renderer's.** The playhead's position, the
  triangle's shape, the grip's row, the plate's inset and the hints' text and
  positions stay with the renderer.
- **The rest of the score's palette is still the renderer's.** The sieve's
  pitch guides (the page's own hatch and the zone's own), the in-progress
  gesture (the stroke, the rubber band, the zone's rubber rectangle) and the
  marquee.
- **The arcs' colours are the waves' data.** `upic::paletteColour` and the
  waveform's own colour are not the theme's; they belong to the piece.
- **The typography is not here.** The hints' sizes and the labels' font stay
  with the renderer; they move with the typography, not with the colours.
