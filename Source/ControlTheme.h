#pragma once

//==============================================================================
// R5.23 (the review's R055): the controls' look.
//
// The app's interactive chrome used to be written down four times: the
// numeric sliders' five colours, the buttons' face, the knob's disc and the
// knob's value editor. The slider block was copy-pasted into the main window
// and into three panels:
//
//     s.setColour (juce::Slider::backgroundColourId,     juce::Colour (0xff4a4a5c));
//     s.setColour (juce::Slider::trackColourId,          juce::Colour (0xff5ac8fa));
//     s.setColour (juce::Slider::thumbColourId,          juce::Colour (0xffe6f4ff));
//     s.setColour (juce::Slider::textBoxTextColourId,    juce::Colour (0xfff2f2f7));
//     s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a4a5c));
//
// and every panel's buttons were given the same face:
//
//     b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff34343f));
//
// This header is that look: the sliders, the button's face, the knob's disc
// and the knob's value editor. R5.21 moved the values into the theme registry
// (`Source/ThemeRegistry.h`), one value set per theme, and this header is the
// door into the active theme's control roles.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, so the controls can be checked without a window.
//
// The buttons' on colours - the mute's red, the solo's green, the play's
// green, the record's red - are the buttons' meaning, not the app's chrome:
// they stay with the buttons that carry them. The sliders' dimensions and the
// knob's geometry stay with their widgets.
//==============================================================================

#include "ThemeRegistry.h"

namespace upic::control_theme
{
    /** The controls' look: the active theme's control roles. */
    using Look = ControlLook;

    /** The controls' look, as the active theme holds it.

        The roles are the members of `Look`: the slider's groove, track, thumb,
        text and frame; the button's face; the knob's disc, rim, track and
        value pill; and the knob's value editor. */
    inline const Look& look()
    {
        return theme_registry::active().controls;
    }
}
