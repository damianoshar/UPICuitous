# The look and feel edge

The architecture note for R5.22. It describes the boundary R5.22 introduced -
the app's widget styling - as it is after that phase, not as it is meant to
be at the end of the refactoring.

> **R5.22 gave the app's look and feel an edge of its own.** The window
> still installs it and the layout still feeds it the scale; what moved is
> the class itself - out of the window's shell, into a file of its own.

## The boundary

```
Source/UpicLookAndFeel.h   the description: the fonts, the icons, the
                            status line and the knob's fallback track
        |
        |  the window installs it; the layout feeds it the scale
        v
Source/MainComponent.h      upic::UpicLookAndFeel appLaf;
        |
        |  the widgets draw themselves through it
        v
the buttons, the combo boxes, the toggles, the labels, the knob
```

The review's R055 ("Extract LookAndFeel and theme registry") listed two
halves. R5.21 took the colours - the theme registry, one value set per
theme. R5.22 takes the widgets' behaviour - the class that says what is
painted and how.

The review's R056 ("Add optional historical theme boundary") is what the
registry is for: a historical score draws its sieves differently, and with
the values in one table per theme, that becomes a table - not a hunt through
the renderer. The historical theme itself was skipped by instruction.

## The class

```cpp
namespace upic
{
    class UpicLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        float uiScale = 1.0f;

        juce::Font buttonFont() const;
        juce::Font toggleFont() const;

        juce::Font getTextButtonFont (juce::TextButton&, int) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
        void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int,
                           juce::ComboBox&) override;
        void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getLabelFont (juce::Label&) override;
        void drawLabel (juce::Graphics&, juce::Label&) override;
        juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    };
}
```

The class knows two things about the app and nothing else: the button icons
(`Source/UpicButtonIcons.h`) and the knob's fallback track
(`Source/Knob.h`). It holds no widget, no document and no model.

The header is **not** one of the gate's JUCE-free groups: it is a JUCE class
by nature. The gate's five groups are the same five as before this phase;
adding the look and feel to the checker's list is R8's business, and the
suite pins the class instead.

## The fonts and the scale

The app's fonts follow the layout's scale factor. JUCE's `LookAndFeel_V4`
derives a button's font from its *height*, which the shrink-to-fit layout
capped - so a small window made the text wrap or clip. The app's fonts scale
with the layout instead:

```cpp
juce::Font buttonFont() const
{ return withDefaultMetrics (juce::FontOptions (juce::jlimit (8.0f, 16.0f, 16.0f * uiScale))); }
```

`uiScale` is the layout's scale, and the layout writes it:

```cpp
appLaf.uiScale = s;   // the fonts follow the layout's scale
```

The scale is the layout's own fit-shrink factor. It starts at 1.0 and falls
to 0.55 as the toolbar stops fitting - so at 1280x800 it is **0.779**, and
the app's button font is 12.46 px there. The design size (16 px) is reached
only in a window tall enough for the toolbar to fit whole.

The clamp is part of the rule: the font never shrinks below 8 px, however
small the window gets.

## The icons

The icons are an *addition* to the original visible label, never a
replacement. The rule is the app's, and it has three cases:

- a wide enough button: the icon and the caption side by side;
- a short button: a small symbol above the caption;
- a button too small for both: the original JUCE text wins.

The captions stay: a button named `Play` still says "Play", and the icon
sits to its left.

## The knob's fallback

When the layout decides a knob is too small to read, the knob falls back to a
horizontal slider and draws its own track and its own value text. The
look and feel gives that slider the knob's track as its area, so the drag
and the drawing agree:

```cpp
juce::Slider::SliderLayout getSliderLayout (juce::Slider& slider) override
{
    if (auto* knob = dynamic_cast<upic::Knob*> (&slider))
        if (knob->isFallback())
        {
            juce::Slider::SliderLayout layout;
            layout.sliderBounds = knob->fallbackTrackArea()
                                          .reduced (upic::Knob::kTrackInset, 0);
            layout.textBoxBounds = {};
            return layout;
        }

    return juce::LookAndFeel_V4::getSliderLayout (slider);
}
```

Every other slider keeps JUCE's layout: the fallback is the knob's business
alone.

## The suite

The look and feel's own suite (`Source/SelfTests/SelfTestLookAndFeel.cpp`) grew by
twelve checks at the characterization and one with the move, from 0 checks to
13.

It reads the look and feel through the one door there is - the one the
window has installed - and it pins the fonts, the scale, the knob's fallback
and the icons. The move added the check that pins the edge against the app:
the window's look and feel is the app's own class and not a copy of it.

Two notes for anyone writing a check in this area:

- **Read an image after the `Graphics` that drew into it has gone.** A pixel
  read while the graphics is still alive reads the image before the draw -
  the suite's first draft found nothing at all that way.
- **The layout's scale is not 1.0 at 1280x800.** It is 0.779: the toolbar
  does not fit at that height. A check that expects "the design size" has to
  expect the design size *times the scale*.

## What is not covered yet

- **The colours are not here.** The theme registry
  (`Source/ThemeRegistry.h`) owns the named roles; the app's other colours -
  the panels' text, the knobs, the buttons - are still their own literals.
- **The typography is not a token.** The fonts are sizes that scale; there is
  no named family, no named weight and no named size in the registry yet.
- **There is one theme.** The historical theme (the review's R056) is a
  second value set in the registry and a preference that sets the active
  theme, and neither exists yet.
- **`Source/UpicTheme.h` is still small.** It holds the arcs' palette and the
  window's background colour; the review's "clearly scoped theme
  definitions" are the registry's job, and the registry has them.
