#pragma once

#include <JuceHeader.h>
#include "UiMetrics.h"
#include "UpicButtonIconData.h"

// SVG icons for controls that already exist. Nothing here owns buttons,
// changes their text, callbacks, names, focus, toggle states or accessibility.
// The images are cached by UpicButtonIconData.h and drawn in LookAndFeel.
namespace upic { namespace buttonIcons {

struct ButtonMapping { const char* name; const char* icon; };

inline const ButtonMapping buttonMappings[] = {
    // Transport and file/page actions
    {"Play", "play"}, {"Stop", "stop"},
    {"File", "file"}, {"Settings", "settings"}, {"settingsBtn", "settings"},
    {"Clear", "trash"}, {"clearBtn", "trash"},
    {"Save", "save"}, {"Load", "folder-open"}, {"Render WAV", "file-music"},
    {"Stems", "layers"}, {"Audio", "headphones"},
    {"pageAddBtn", "plus"}, {"pageDupBtn", "copy"}, {"pageDelBtn", "minus"},
    {"Dup", "copy"},
    {"Loop", "repeat"}, {"Seq", "sequence"}, {"Pressure", "hand"},
    {"Scrub", "scrub"}, {"Snap", "magnet"}, {"Rev", "reverse"},
    {"Stepped", "sequence"}, {"Mute drag", "volume-x"},
    {"Mon", "radio"}, {"Sieve", "sieve"},
    {"OSC on", "radio"}, {"Multicast", "radio"},
    // Material tabs and views
    {"Osc", "wave-sine"}, {"Sample", "file-music"},
    {"Live", "mic"}, {"PM", "audio-lines"},
    {"Wave", "wave-sine"}, {"Env", "env-percussive"}, {"Hints", "eye"},
    {"Arcs", "arc"}, {"arcListBtn", "arc"},
    // Wavetable shape controls (pictograms plus original captions)
    {"wSine", "wave-sine"}, {"Sine", "wave-sine"},
    {"Saw", "wave-saw"}, {"Sqr", "wave-square"},
    {"Tri", "wave-triangle"}, {"Noise", "wave-noise"},
    {"Smooth", "wave-smooth"}, {"Norm", "wave-normalize"},
    // Envelope shape controls
    {"envFlatBtn", "env-flat"}, {"Flat", "env-flat"},
    {"Perc", "env-percussive"}, {"Swell", "env-swell"},
    {"Gate", "env-gate"}, {"Strings", "env-strings"},
    // Model editing and sample input
    {"Assign to sel.", "check"}, {"Del sel.", "trash"},
    {"Mute sel.", "volume-x"},
    {"capBtn", "mic"}, {"Capture", "mic"},
    {"waveFromSlotBtn", "audio-lines"}, {"Slot -> Wave", "audio-lines"},
    {"Load sample", "folder-open"},
    {"Import", "download"}, {"Export", "upload"},
    {"Fade", "fade"}, {"Reset", "reverse"},
    {"Learn", "radio"}, {"Apply", "check"}, {"OK", "check"},
    {"Clear page", "trash"}, {"Cancel", "x"},
    {"Exit", "x"},
};

inline juce::String iconName (const juce::Button& button)
{
    // Explicitly assigned component names win over a temporary label change
    // (e.g. Capture -> Stop and Play -> Playing...).
    for (const auto& mapping : buttonMappings)
        if (button.getName() == mapping.name) return mapping.icon;
    for (const auto& mapping : buttonMappings)
        if (button.getButtonText() == mapping.name) return mapping.icon;
    return {};
}

inline bool compactShapeButton (const juce::TextButton& button)
{
    // These shape buttons are deliberately narrow. Their original captions
    // are always painted together with the miniature diagram, and tooltips
    // continue to expose the full action.
    const juce::String name = button.getName();
    const juce::String label = button.getButtonText();
    return name == "wSine" || name == "envFlatBtn"
        || label == "Sine" || label == "Saw" || label == "Sqr"
        || label == "Tri" || label == "Noise" || label == "Smooth"
        || label == "Norm" || label == "Flat" || label == "Perc"
        || label == "Swell" || label == "Gate" || label == "Strings";
}

// v1.34.3: the user asked for these buttons to keep the icon on the same
// row as the caption, even when JUCE would stack a small symbol above the
// text. The list is explicit; every other button keeps the adaptive rule.
//
// P3: the exceptions that remain are drawing ROLES, not per-label width
// workarounds:
//   - the shape presets draw their miniature shape with the caption;
//   - the inline captions keep their icon on the caption's row;
//   - the caption-only control has no icon at all.
// The one that existed only because a caption wrapped onto a second line
// (singleLineText) is gone: every caption is one line now, with an
// ellipsis and a tooltip when it does not fit.
inline bool inlineIcon (const juce::Button& button)
{
    static const char* const labels[] = {
        "Osc", "Sample", "Live", "PM", "Arcs", "Wave", "Env", "Hints",
        "Reset", "Flat", "Perc", "Swell", "Gate", "Strings",
        "Sine", "Saw", "Sqr", "Tri", "Noise", "Smooth", "Norm"
    };
    for (auto* l : labels)
        if (button.getButtonText() == l || button.getName() == l)
            return true;
    return false;
}

// v1.34.4: the zoom bar's Reset keeps its caption alone - the button is
// too narrow for an icon and a caption side by side.
inline bool noIcon (const juce::Button& button)
{
    return button.getName() == "resetZoomBtn";
}

inline const juce::Drawable* drawableFor (const juce::Button& button)
{
    if (noIcon (button)) return nullptr;
    const auto name = iconName (button);
    return name.isNotEmpty() ? find (name) : nullptr;
}

inline const juce::Drawable* toolDrawable (const juce::ComboBox& box)
{
    if (box.getName() != "toolBox") return nullptr;
    const char* keys[] = { "pencil", "line-tool", "wave-sine", "move", "eraser", "zone" };
    const int i = box.getSelectedId() - 1;
    return juce::isPositiveAndBelow (i, 6) ? find (keys[i]) : nullptr;
}

// --- the named control roles (P3) -------------------------------------------
// A control that plays a role other than the one its type implies says so
// here, and the look and feel's measurement reads the name. The name says
// what the control IS, not which text it happens to carry.
//
// The name travels in the control's own property set, so every reader - the
// measurement, the paint and the self-tests - reads the same one.
inline void declareRole (juce::Component& c, const char* role)
{
    c.getProperties().set (
        juce::Identifier (upic::ui_metrics::control_roles::property),
        juce::var (role));
}

inline juce::String declaredRole (const juce::Component& c)
{
    return c.getProperties()[
        juce::Identifier (upic::ui_metrics::control_roles::property)].toString();
}

}} // namespace upic::buttonIcons
