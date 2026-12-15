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
// Sixteen type steps - eleven sizes and two weights - are spread over
// eighteen files.
//
// This header is that type: the steps the app paints in, by role. R5.21 moved
// the values into the theme registry (`Source/ThemeRegistry.h`), one value
// set per theme, and this header is the door into the active theme's type.
//
// It is the one door that cannot be free of JUCE: a font is a JUCE type, so
// the door builds the font the app paints with. The values themselves stay
// plain numbers in the registry - a size and a weight - so the whole scale
// can be checked without a window.
//
// What stays with the type's owners: the sizes that scale with their owner
// (the knob's face and pill, the sidebar's hints, the score view bar's
// fields, the controls) and the clamps around them. The design sizes - the
// ones the app writes down - are the theme's.
//==============================================================================

#include <JuceHeader.h>
#include "ThemeRegistry.h"

namespace upic::type_theme
{
    /** The app's type: the active theme's type steps. */
    using Look = TypeLook;

    /** One step of the app's type: a size and a weight. */
    using Step = TypeStep;

    /** The app's type, as the active theme holds it.

        The steps are the members of `Look`: `title` (the panels' titles),
        `warningTitle` and `warningCaption` (the clear page's warning),
        `heading` (the MIDI and OSC headings), `section` (the sections'
        labels), `body` (the rows' text), `hint` (the hints and the status
        line), `small` and `smallBold` (the small text and the small labels),
        `caption` (the plots' captions), `scoreLabel` (the score canvas'
        labels), `knobCaption` (the knob's caption), `columnHeader` (the arc
        list's column header), `arcTag` (the score canvas' arc tags),
        `interactive` (the controls' step: one per row) and `primary` (the
        primary action's row's step). */
    inline const Look& look()
    {
        return theme_registry::active().type;
    }

    /** The font options for a step: its size and its weight.

        The scale is the owner's: a step's size times the owner's scale. */
    inline juce::FontOptions options (const Step& step, float scale = 1.0f)
    {
        return juce::FontOptions (step.size * scale,
                                  step.bold ? juce::Font::bold : juce::Font::plain);
    }

    /** The font for a step: its size and its weight. */
    inline juce::Font font (const Step& step)
    {
        return juce::Font (options (step));
    }
}
