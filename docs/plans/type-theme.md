# The app's typography edge

The architecture note for R5.26. It describes the boundary R5.26 introduced -
the app's type - as it is after that phase, not as it is meant to be at the end
of the refactoring.

> **R5.26 gave the app's typography one owner.** Every panel, every label and
> every control still says what it draws; what moved is the *type* - out of
> eighty-two sites in eighteen files, into the theme registry's twelfth slice,
> behind a door that has to speak JUCE, because a font is a JUCE type.

## The boundary

```
Source/ThemeRegistry.h   the roles: TypeStep, TypeLook;
                          one value set per theme
         ^
         |  the active theme's type
         |
Source/TypeTheme.h       the door: using Look = TypeLook; look();
                          options (step), font (step)
         |
         |  the panels, the labels and the controls read the steps
         v
Source/AmpTableEditor.h, Source/ArcListPanel.h, Source/ChannelPanel.h,
Source/EnvelopeEditor.h, Source/FreqTableEditor.h, Source/GroupPanel.h,
Source/Knob.h, Source/MainComponent*.cpp, Source/OverlayPanels.h,
Source/PerformanceView.h, Source/SampleExtractPanel.h,
Source/ScoreRenderer.cpp, Source/ScoreViewBar.h, Source/SequencePanel.h,
Source/UpicLookAndFeel.h, Source/WaveformEditor.h
```

The review's R055 ("Extract LookAndFeel and theme registry") has four halves
in this refactoring. R5.21 took the app's colours - the theme registry, one
value set per theme. R5.22 took the widgets' behaviour - the look and feel
that says what is painted and how. R5.23 took the controls' own look, R5.24
the app's text and R5.25 the arc list's palette. R5.26 took the type.

## The roles

```cpp
namespace upic
{
    /** One type step: a size and a weight. */
    struct TypeStep
    {
        float size = 0.0f;
        bool bold = false;
    };

    struct TypeLook
    {
        TypeStep title;           // the panels' titles
        TypeStep warningTitle;    // the clear page's warning title
        TypeStep warningCaption;  // the clear page's warning caption
        TypeStep heading;         // the MIDI and OSC headings
        TypeStep section;         // the sections' labels
        TypeStep body;            // the rows' text
        TypeStep hint;            // the hints and the status line
        TypeStep small;           // the small text
        TypeStep smallBold;       // the small labels
        TypeStep caption;         // the plots' captions
        TypeStep scoreLabel;      // the score canvas' labels
        TypeStep knobCaption;     // the knob's caption
        TypeStep columnHeader;    // the arc list's column header
        TypeStep arcTag;          // the score canvas' arc tags
        TypeStep control;         // the toggles' design size
        TypeStep button;          // the buttons' design size
    };
}
```

The modern theme's values - sixteen steps, eleven sizes and two weights:

| Role | Type | Who wears it |
|---|---|---|
| `title` | 14 bold | the panels' titles ("Amplitude tables", "Mixer channels", "Arc groups", "Performance", "Performance sequence", the frequency table's title) |
| `warningTitle` | 15 bold | the clear page's "Clear page n?" |
| `warningCaption` | 13 plain | the clear page's "This deletes every arc..." |
| `heading` | 13 bold | the MIDI and OSC headings, the transport's time |
| `section` | 12 bold | the sections' labels (the amplitude tables', the sequences', the OSC labels, the grain labels, the space labels), the score canvas' workspace caption |
| `body` | 12 plain | the rows' text, the OSC status label, the sieve editors' fields, the sample panel's info line |
| `hint` | 12.5 bold | the hints and the status line |
| `small` | 11 plain | the mixer's and the group's labels, the performance view's group names, the score view bar's fields |
| `smallBold` | 11 bold | the small labels (the channel, the sample pitch, the input gain, the tempo, the slot, the voice), the knob's value editor, the score view bar's readout, the score canvas' first hint line |
| `caption` | 10 plain | the plots' axis captions (the amplitude table, the mixer, the frequency table, the groups, the performance view, the sequence panel, the wave, the material and the envelope editors) |
| `scoreLabel` | 10 bold | the score canvas' grid, zone and pitch labels, its second hint line |
| `knobCaption` | 10.5 bold | the knob's caption (and the layout's measurement of it) |
| `columnHeader` | 9.5 bold | the arc list's column header - "id, Hz, time s, page, space" |
| `arcTag` | 9 bold | the score canvas' arc tags ("v1 e2", "live e3") |
| `control` | 15 plain | the toggles' design size (and the layout's measurement of a card header) |
| `button` | 16 plain | the buttons' design size |

Two facts about the values:

- **The steps are all apart.** No two of the sixteen are the same size and
  weight, so a step can be named without ambiguity. Five sizes carry both a
  plain and a bold step (10, 11, 12, 13 and 15), which is what makes the two
  weights worth naming at all.
- **A step is a size and a weight, not a family.** The app paints with the
  platform's default typeface throughout; only the size and the weight are
  the app's business.

The registry is free of JUCE: a step is a number and a flag, so the whole
scale can be checked without a window. The **door** is not - it is the one
door of the twelve that has to speak JUCE, because it hands out
`juce::Font`s:

```cpp
namespace upic::type_theme
{
    inline const Look& look();                  // the active theme's steps
    inline juce::FontOptions options (const Step& step, float scale = 1.0f);
    inline juce::Font font (const Step& step);
}
```

The door is **not** one of the gate's JUCE-free groups. The gate's five
groups are the same five as before this phase; adding the theme headers to
the checker's list is R8's business, and the suite pins the header instead.

## What stays with the type's owners

- **The sizes that scale with their owner.** The look and feel's button and
  toggle fonts are the design sizes scaled by the layout's scale; the score
  view bar's readout and fields are the small steps scaled by the bar's
  scale; the knob's caption is its design size scaled by the knob's scale.
- **The clamps around them.** The button's font is clamped to 8..16 px, the
  toggle's to 8..15 px, the score view bar's to at least 9 px, the knob's
  caption to 7..13 px, the sidebar's hints to 8..12.5 px. Those are the
  owners' rules about how small a control may get.
- **The sizes that are not sizes at all.** The knob's value pill draws its
  number at 46% of the pill's height, and the look and feel draws a label at
  the label's own height times the layout's scale. Neither is a design size,
  so neither is the theme's.
- **JUCE's default font** (14 pt plain) is still the font the sample panel's
  "No material in this slot" message is drawn with: that panel sets no font
  of its own, and it stays that way.

## The suite

The type's own suite (`Source/SelfTests/SelfTestTypeTheme.cpp`) grew by 34 checks at
the characterization and 9 with the move, from 0 checks to 43.

It reads the app's type through the fonts themselves, not through pixels.
JUCE's `Graphics` takes a graphics context, and the context's `setFont` is
virtual, so a context that writes nothing and remembers the type it is given
sees exactly what a panel draws with:

```cpp
struct FontRecorder : juce::LowLevelGraphicsContext
{
    std::vector<Type> types;
    juce::Font current { juce::FontOptions{} };   // JUCE's own default

    void setFont (const juce::Font& f) override
    {
        const Type t { f.getHeight(), f.isBold() };
        if (types.empty() || ! (types.back() == t))
            types.push_back (t);
        current = f;
    }
    ...
};
```

Three notes for anyone writing a check in this area:

- **Only a *change* is remembered.** JUCE sets the font again for every text
  it draws, with the font that is already in force, so a recorder that kept
  every call would see each font twice. What is left is the type the
  component paints with, in order.
- **A recorder starts with JUCE's own default font** - 14 pt plain
  (`FontValues::defaultFontHeight`). A panel that sets no font of its own
  therefore paints with that, and the suite says so.
- **`Graphics::setFont (float)` inherits.** It takes the current font and
  changes its height, so the typeface, the flags and the metrics kind come
  from the font that was in force. The move had to keep that: the wave and
  the envelope editors set their captions' *size* only, and the weight they
  inherit is the weight the panel had before.

The suite reads the panels (the amplitude table, the mixer, the frequency
table, the groups, the performance view, the sequence panel, the sample
panel, the clear page's warning, the arc list, the wave, the material and
the envelope editors, the score canvas with and without its grid), the
labels (the window's sections, hints, headings and OSC labels, the panels'
own labels, the knob's editor, the score view bar's readout and fields), the
look and feel (the button, the toggle, the combo box and the label) and the
knob's caption.

The move added the checks that pin the edge against the app: the panels'
recorded type is the theme's steps, step for step; the labels wear the
theme's steps; the look and feel's controls wear the theme's design sizes;
and the theme's sixteen steps are all apart. The registry's own suite grew by
one - the type's table - and its doors check now covers twelve doors.

## What is not covered yet

- **There is no named typeface.** A step is a size and a weight; the family
  is the platform's default, and a theme may want to name one.
- **There is no line height and no letter spacing.** The app's leading is
  wherever the drawing puts it.
- **The plot's guide lines and the wave and envelope editors' captions** are
  other surfaces' own: the guide lines are drawn, not typed, and the editors'
  captions are the `small` and `caption` steps now.
- **There is one theme.** The historical theme (the review's R056) was
  skipped by instruction; with the values in one table per theme, it would be
  a second value set.
