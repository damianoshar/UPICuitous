#pragma once

//==============================================================================
// R5.26 (the review's R055): the app's typography.
//
// The app writes its type down as literals, over and over: a size and a
// weight at every site that draws or sets a font:
//
//     g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
//     l->setFont (juce::Font (juce::FontOptions (11.0f)));
//     g.setFont (10.0f);
//
// Eighteen type steps - eleven sizes, two weights, a family, a line height
// and a letter spacing - are spread over eighteen files.
//
// This header is that type: the steps the app paints in, by role. R5.21 moved
// the values into the theme registry (`Source/ThemeRegistry.h`), one value
// set per theme, and this header is the door into the active theme's type.
//
// It is the one door that cannot be free of JUCE: a font is a JUCE type, so
// the door builds the font the app paints with. The values themselves stay
// plain data in the registry - a size, a weight, a family, a line height and a
// letter spacing - so the whole scale can be checked without a window.
//
// P9: the font is built from the registry's step: the family (when it names
// one), the letter spacing (as JUCE's extra kerning factor) and the size and
// weight. The line height is the step's leading multiple, exposed through
// lineHeight() for the text that lays out more than one line; most modern
// steps use 1.0, so their drawing keeps the font's own height, and the
// editors' heading and caption carry their own leading.
//
// What stays with the type's owners: the sizes that scale with their owner
// (the knob's face and pill, the sidebar's hints, the score view bar's
// fields, the controls) and the clamps around them. The design sizes - the
// ones the app writes down - are the theme's.
//==============================================================================

#include "ExactValue.h"
#include <JuceHeader.h>
#include "ThemeRegistry.h"

namespace upic::type_theme
{
    /** The app's type: the active theme's type steps. */
    using Look = TypeLook;

    /** One step of the app's type: a size, a weight, a family, a line height
        and a letter spacing. */
    using Step = TypeStep;

    /** The app's type, as the active theme holds it.

        The steps are the members of `Look`: `title` (the panels' titles),
        `warningTitle` and `warningCaption` (the clear page's warning),
        `heading` (the MIDI and OSC headings), `section` (the sections'
        labels), `body` (the rows' text), `hint` (the hints and the status
        line), `small` and `smallBold` (the small text and the small labels),
        `caption` (the plots' captions), `editorHeading` and `editorCaption`
        (the wave and envelope editors' heading and caption), `scoreLabel`
        (the score canvas' labels), `knobCaption` (the knob's caption),
        `columnHeader` (the arc list's column header), `arcTag` (the score
        canvas' arc tags), `interactive` (the controls' step: one per row) and
        `primary` (the primary action's row's step). */
    inline const Look& look()
    {
        return theme_registry::active().type;
    }

    /** A copy of a step with another size, keeping the step's weight, family,
        line height and letter spacing. An owner that scales a step (the look
        and feel, the score view bar, the knob, the hints) uses this so the
        whole step travels with the scaled size. */
    inline Step scaled (const Step& step, float size)
    {
        Step out = step;
        out.size = size;
        return out;
    }

    /** The font options for a step: its size, weight, family and letter
        spacing.

        The scale is the owner's: a step's size times the owner's scale. An
        empty family leaves the platform's default typeface in place; a zero
        letter spacing leaves JUCE's default kerning in place. */
    inline juce::FontOptions options (const Step& step, float scale = 1.0f)
    {
        juce::FontOptions out (step.size * scale,
                               step.bold ? juce::Font::bold : juce::Font::plain);
        if (step.family != nullptr && step.family[0] != '\0')
            out = out.withName (juce::String::fromUTF8 (step.family));
        if (! upic::exactlyEqual (step.letterSpacing, 0.0f))
            out = out.withKerningFactor (step.letterSpacing);
        return out;
    }

    /** The font for a step: its size, weight, family and letter spacing. */
    inline juce::Font font (const Step& step)
    {
        return juce::Font (options (step));
    }

    /** A step's line height in pixels: its size times its leading multiple,
        times the owner's scale. A font itself has no line height - JUCE lays
        wrapped text out by the font's height - so this is the value the
        multi-line layout reads. */
    inline float lineHeight (const Step& step, float scale = 1.0f)
    {
        return step.size * scale * step.lineHeight;
    }

    /** The line height for a font the owner already scaled: the font's height
        times the step's leading multiple. A 1.0 step gives the font's own
        height, so the modern drawing is unchanged. */
    inline float lineHeightForFont (const Step& step, const juce::Font& font)
    {
        return font.getHeight() * step.lineHeight;
    }
}
