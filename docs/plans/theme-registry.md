# The theme registry edge

The architecture note for R5.21. It describes the boundary R5.21 introduced -
the app's whole named look - as it is after that phase, not as it is meant to
be at the end of the refactoring.

> **R5.21 gave the app's look one owner.** The card's frame, the canvases,
> the lists and the score's five slices are still the surfaces that draw
> themselves; what moved is the knowledge of *what each role is painted with*
> out of eight headers and into one registry.

## The boundary

```
Source/ThemeRegistry.h   the description: the roles, the themes' values
        |                and the lookup
        |
        |  the app asks an edge for its surface's look; the edge asks the
        |  registry which theme is active and hands back that theme's slice
        v
Source/CardTheme.h       the eight doors: one per surface
Source/CanvasTheme.h
Source/ListTheme.h
Source/ScoreGridTheme.h
Source/ScoreZoneTheme.h
Source/ScoreChromeTheme.h
Source/ScoreGuideTheme.h
Source/ScoreGestureTheme.h
        |
        |  the surfaces draw themselves; the geometry and the meaning stay
        v
Source/ScoreRenderer.cpp, the eight card shells, the editors
```

The review's R055 ("Extract LookAndFeel and theme registry") lists colours,
typography, corner radii, spacing, card padding, slider dimensions, icon sizes,
touch targets and score palette colors among the tokens to centralize. R5.12
took the card's frame; R5.14 the canvases; R5.15 the lists; R5.16 the score's
grid; R5.17 the score's zones; R5.18 the score's chrome; R5.19 the score's
guides; R5.20 the score's gesture. R5.21 gives those eight slices a registry.

The review's R056 ("Add optional historical theme boundary") is what the
registry is for: a historical score draws its sieves differently, and with
the values in one table per theme, that becomes a table - not a hunt through
the renderer.

## The description

```cpp
namespace upic
{
    struct CardLook        { std::uint32_t backdrop, fill, border;
                             float borderWidth, radius, borderInset; };
    struct CanvasLook      { std::uint32_t fill, border; };
    struct CanvasLooks     { CanvasLook overlay, inspector; float borderWidth; };
    struct ListLook        { std::uint32_t fill, border, selectedRow;
                             int borderWidth; };
    struct ScoreGridLook   { std::uint32_t grid, faintLine, strongLine,
                             referenceLine, label; };
    struct ScoreZoneLook   { std::uint32_t fill, border, borderSelected, label; };
    struct ScoreChromeLook { std::uint32_t playhead, workspaceMark, scrubGrip,
                             labelPlate, hint, hintSub; };
    struct ScoreGuideLook  { std::uint32_t sieveGuide, zoneSieveGuide, zoneTimeGrid; };
    struct ScoreGestureLook{ std::uint32_t ink, marqueeFill, marqueeBorder; };

    struct Theme
    {
        CardLook card;      CanvasLooks canvas;    ListLook list;
        ScoreGridLook grid; ScoreZoneLook zones;  ScoreChromeLook chrome;
        ScoreGuideLook guides; ScoreGestureLook gesture;
    };

    namespace theme_registry
    {
        enum class ThemeId { modern = 0 };

        constexpr Theme kModern { ... };

        inline const Theme& forId (ThemeId);
        inline ThemeId& activeId();
        inline void setTheme (ThemeId);
        inline const Theme& active();
    }
}
```

The header holds no widget and no document, and it is free of JUCE: the
colours are ARGB values and the metrics are numbers, so the whole palette can
be checked without a window. The renderer and the shells convert a role into
a `juce::Colour` at the boundary.

The header is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme registry to
the checker's list is R8's business, and the suite pins the header instead.

## The roles

| the slice | the roles it holds |
|---|---|
| `card` | the backdrop, the card's surface, its border, the border's width, the corner radius, the border's inset |
| `canvas` | the overlay canvas's fill and border, the inspector canvas's fill and border, the border's width |
| `list` | the surface, the border, the selected row's fill, the border's width |
| `grid` | the time grid's lines, the faint pitch lines, the strong pitch lines, the reference line, the labels |
| `zones` | the zone's fill, its border, the selected zone's border, the zone's label |
| `chrome` | the playhead, the workspace's mark, the centre scrub line, the label's plate, the two hint lines |
| `guides` | the page's sieve's pitch guides, a zone's sieve's pitch guides, a zone's time grid |
| `gesture` | the gesture's ink, the marquee's fill, the marquee's frame |

**Some roles share a value today, and that is a fact, not an accident.** The
card's fill is the inspector canvas's fill; the list's fill is the overlay
canvas's fill; the list's border is the card's border. The registry keeps
them apart as *roles*, so a theme is free to let the values differ.

**Some roles must stay apart.** The selected row is neither the list's
surface nor its border; the two canvases are different surfaces; a zone's
fill is not its border; the grid's lines are different colours; the chrome's
roles are different colours; the marquee's fill is not the gesture's ink; the
three guides are different colours.

## The binding

The app asks its own surface's edge, and the edge asks the registry:

```cpp
g.setColour (juce::Colour (upic::card_theme::look().fill));
g.setColour (juce::Colour (upic::canvas_theme::look().overlay.fill));
g.setColour (juce::Colour (upic::score_chrome_theme::look().playhead));
```

and the edge is a door:

```cpp
namespace upic::card_theme
{
    using Look = CardLook;

    inline const Look& look() { return theme_registry::active().card; }
}
```

The door returns the registry's slice of the **active** theme - not a copy of
it. That is what makes a second theme a table rather than a refactor: the
value the app paints is read at paint time, so changing the active theme
changes the pixels.

## The suite

The registry's own suite (`Source/SelfTests/SelfTestThemeRegistry.cpp`) is the palette's
contract: it grew by nineteen checks at the characterization and four with the
move, from 0 checks to 23.

It writes the whole named palette down as one table - the eight slices, the
values they hold - and it writes down the two kinds of relationship between
the roles: the coincidences and the separations. It also pins that the arcs'
colours are the waves' data: `upic::paletteColour` belongs to the piece, not
to a theme.

The move added the checks that pin the registry against the app: the active
theme is the modern one, the active theme *is* the modern theme's table, the
lookup gives the modern theme, and the eight doors read the registry's theme
rather than a copy of it.

The eight surfaces' own suites (`Source/SelfTests/SelfTestCardTheme.cpp`,
`Source/SelfTests/SelfTestCanvasTheme.cpp`, `Source/SelfTests/SelfTestListTheme.cpp` and the
score's `Source/SelfTests/SelfTestScoreRender.cpp`) keep their pixel checks. They now
read their expectations through the registry, so those checks are the
registry's edge against the app as well.

## The teeth

The suite has teeth. A one-step change to the card's fill in the registry
makes two checks fail: the registry's own table check and the card's own
pixel check - the card shell paints the registry's value, so the pixel moves
with it.

## What is not covered yet

- **The app's other colours are not in the registry.** The panels' text, the
  knobs, the buttons, the arc list's selected row and the sample panel's
  signal line are still their own literals: they are roles without a name.
  Naming them is the rest of R055.
- **The typography is not here.** The fonts, the sizes and the weights are
  still the LookAndFeel's business.
- **The arcs' colours are the waves' data.** `upic::paletteColour` and the
  waveform's own colour belong to the piece.
- **There is one theme.** The historical theme (the review's R056) is a
  second value set in the registry and a preference that sets the active
  theme; neither exists yet.
- **The LookAndFeel is still nested** in `Source/MainComponent.h`. The
  review's §27 wants it in a file of its own, next to the registry.
