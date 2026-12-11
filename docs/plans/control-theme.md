# The controls' look edge

The architecture note for R5.23. It describes the boundary R5.23 introduced -
the interactive chrome's colours - as it is after that phase, not as it is
meant to be at the end of the refactoring.

> **R5.23 gave the controls' look one owner.** The widgets stay where they
> are; what moved is their colours - out of four slider blocks, seven panels
> and `Source/Knob.h`, into the theme registry's ninth slice, behind a
> JUCE-free door.

## The boundary

```
Source/ThemeRegistry.h   the roles: SliderLook, KnobLook, EditorLook,
                         ControlLook; one value set per theme
        ^
        |  the active theme's controls
        |
Source/ControlTheme.h    the door: using Look = ControlLook; look()
        |
        |  the widgets read the roles
        v
the sliders, the buttons, the knob, the knob's value editor
```

The review's R055 ("Extract LookAndFeel and theme registry") has three
halves in this refactoring. R5.21 took the app's colours - the theme registry,
one value set per theme. R5.22 took the widgets' behaviour - the look and
feel that says what is painted and how. R5.23 takes the controls' own look -
the colours the interactive chrome wears.

## The roles

```cpp
namespace upic
{
    struct SliderLook
    {
        std::uint32_t background;   // the groove
        std::uint32_t track;        // the filled track, and the knob's value arc
        std::uint32_t thumb;
        std::uint32_t text;         // the value box's text
        std::uint32_t outline;      // the value box's frame
    };

    struct KnobLook
    {
        std::uint32_t bodyTop;      // the disc's gradient at its top
        std::uint32_t bodyBottom;   // the disc's gradient at its bottom
        std::uint32_t rim;
        std::uint32_t track;        // the track's arc
        std::uint32_t pill;         // the value pill's fill
        std::uint32_t pillBorder;   // the value pill's frame
    };

    struct EditorLook
    {
        std::uint32_t background;   // the knob's value editor
        std::uint32_t text;
        std::uint32_t outline;
        std::uint32_t highlight;    // the selection
    };

    struct ControlLook
    {
        SliderLook slider;
        std::uint32_t buttonFace;
        KnobLook knob;
        EditorLook editor;
    };
}
```

The modern theme's values:

| Role | Value |
|---|---|
| slider.background | `0xff4a4a5c` |
| slider.track | `0xff5ac8fa` |
| slider.thumb | `0xffe6f4ff` |
| slider.text | `0xfff2f2f7` |
| slider.outline | `0xff4a4a5c` |
| buttonFace | `0xff34343f` |
| knob.bodyTop | `0xff313146` |
| knob.bodyBottom | `0xff1a1a26` |
| knob.rim | `0xff3e3e58` |
| knob.track | `0xff3a3a4c` |
| knob.pill | `0xff15151f` |
| knob.pillBorder | `0xff33334a` |
| editor.background | `0xff2a2a32` |
| editor.text | `0xfff2f2f7` |
| editor.outline | `0xff5ac8fa` |
| editor.highlight | `0x335ac8fa` |

Some roles share a value today: the slider's groove is its frame, the knob's
editor repeats the slider's text and accent, and its selection is that accent
at `0x33` alpha. Those are facts about the look, and a theme is free to let
them differ - so the registry keeps them as separate roles.

The header is free of JUCE: the colours are ARGB values, so the controls can
be checked without a window. It is **not** one of the gate's JUCE-free
groups. The gate's five groups are the same five as before this phase;
adding the theme headers to the checker's list is R8's business, and the
suite pins the header instead.

## What stays with the widgets

- **The buttons' on colours.** The mute's red, the solo's green, the play's
  green, the stop's and the record's reds, the tab and capture accents - they
  are the buttons' *meaning*, not the app's chrome, and they stay with the
  buttons that carry them.
- **The dimensions.** The slider's text-box sizes, the knob's geometry (the
  disc's side, the arc's thickness, the pill's radius) and the button's
  layout are the widgets' business.
- **The knob's value arc.** It reads the slider's track colour
  (`findColour (juce::Slider::trackColourId)`), so it follows the theme
  without a second role.
- **The panels' text levels.** They are the typography's, and the typography
  is not a token yet.

The plot surface (`0xff2a2a36`), the arc list's selected row (`0x30ffffff`)
and the sample panel's signal line (`0xff9a9aa5`) are other surfaces' roles
and are not in this slice.

## The suite

The controls' own suite (`Source/SelfTests/SelfTestControlTheme.cpp`) grew by 27 checks
at the characterization and four with the move, from 0 checks to 31.

It reads the controls through the components that own them:

- six sliders, by their five colour ids: the mixer's gain, the group panel's
  gain and transpose, the performance view's tempo, the window's master and
  the settings overlay's OSC port;
- ten button faces across the seven panels that paint one;
- the knob's disc, by four pixels - the body's top and bottom, the rim and
  the track's arc;
- the knob's value pill, by two pixels - its fill and its frame;
- the knob's value editor, by its four colour ids.

The move added the four checks that the theme's table holds the look the
controls paint. The registry's own suite grew by one - the controls' table -
and its doors check now covers nine doors.

Three notes for anyone writing a check in this area:

- **Read an image after the `Graphics` that drew into it has gone.** A pixel
  read while the graphics is still alive reads the image before the draw.
- **The disc's gradient is not exact at the bottom.** JUCE's packed-byte
  tween biases the dark end by a few steps, so the bottom pixel reads a
  little darker than the role's value. The suite pins the top exactly and the
  bottom with a tolerance of 4; the role's exact value is the table's
  business.
- **The old check still earns its keep.** `SelfTestUi.cpp`'s "all the numeric
  sliders wear the same colours" covers all 28 sliders, beyond the suite's
  six named probes.

## What is not covered yet

- **The typography is not a token.** The panels' text levels are still their
  own values; there is no named family, weight or size in the registry yet.
- **The other surfaces.** The plot, the arc list's selected row and the
  sample panel's signal line are roles without a name in this slice.
- **The buttons' on colours are semantic.** They stay with their buttons on
  purpose; a theme that changes them would change what the buttons mean.
- **There is one theme.** The historical theme (the review's R056) was
  skipped by instruction; with the values in one table per theme, it would be
  a second value set.
- **`Source/UpicTheme.h` is still small.** It holds the arcs' palette and the
  window's background colour; the arcs' colours are the waves' data.
