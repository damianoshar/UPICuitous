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
    // P6: the mode toggles' plates carry their icon by NAME. The role says
    // which indicator a toggle plays; the name says which icon that
    // indicator carries. A caption is never asked.
    {"loopBtn", "repeat"}, {"seqBtn", "sequence"}, {"revPlayBtn", "reverse"},
    {"pressBtn", "hand"}, {"scrubBtn", "scrub"}, {"muteDragBtn", "volume-x"},
    {"perfScrubToggle", "scrub"}, {"perfReverseToggle", "reverse"},
    {"perfLoopToggle", "repeat"},
    // Material tabs and views
    {"Osc", "wave-sine"}, {"Sample", "file-music"},
    {"Live", "mic"}, {"PM", "audio-lines"},
    {"Wave", "wave-sine"}, {"Env", "env-percussive"}, {"Hints", "eye"},
    {"Arcs", "arc"}, {"arcListBtn", "arc"},
    // D2: the drawing tools' options opener
    {"toolOptionsBtn", "settings"},
    // D16: the waveform editor's compact tools opener
    {"waveToolsBtn", "more-horizontal"},
    // D17: the envelope editor's compact tools opener
    {"envToolsBtn", "more-horizontal"},
    // The collapse controls (the permanent strip)
    {"closePanelsBtn", "x"}, {"collapseToolsBtn", "panel-bottom"},
    {"hideLayersBtn", "layers"}, {"closeAllToolsBtn", "x"},
    // The snap-UI overflow: the 3-dot that shows the groups that do not fit
    {"overflowBtn", "more-horizontal"}, {"viewOverflowBtn", "more-horizontal"},
    {"waveOverflowBtn", "more-horizontal"}, {"envOverflowBtn", "more-horizontal"},
    {"waveLibOverflowBtn", "more-horizontal"}, {"envLibOverflowBtn", "more-horizontal"},
    {"tabOverflowBtn", "more-horizontal"},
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
    // The per-group snap-UI 3-dots share one pictogram and carry their group
    // in the name, so they are matched by prefix before the exact table.
    if (button.getName().startsWith ("bandOverflowBtn_"))
        return "more-horizontal";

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
    const char* keys[] = { "pencil", "line-tool", "wave-sine", "move", "eraser",
                           "zone", "polyline", "shape", "cut", "stamp", "measure", "polyline" };
    const int i = box.getSelectedId() - 1;
    return juce::isPositiveAndBelow (i, (int) std::size (keys)) ? find (keys[i]) : nullptr;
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

/** True when the control plays this role. */
inline bool hasRole (const juce::Component& c, const char* role)
{
    return declaredRole (c) == role;
}

// --- the named surface roles (P10) ------------------------------------------
// A surface names what it IS the way a control names its role: a card, a
// section, a plot, a table, a header. The name travels in the component's
// own property set, and the role's whole style lives in the theme registry
// (Source/SurfaceTheme.h).
inline void declareSurfaceRole (juce::Component& c, const char* role)
{
    c.getProperties().set (
        juce::Identifier (upic::ui_metrics::surface_roles::property),
        juce::var (role));
}

inline juce::String declaredSurfaceRole (const juce::Component& c)
{
    return c.getProperties()[
        juce::Identifier (upic::ui_metrics::surface_roles::property)].toString();
}

/** True when the surface plays this role. */
inline bool hasSurfaceRole (const juce::Component& c, const char* role)
{
    return declaredSurfaceRole (c) == role;
}

// --- the on/off grammar (P6) -----------------------------------------------
// The indicator a toggle draws is the ROLE's, never the caption's. The File
// and the Sieve group headers are disclosures whatever their titles say, and
// the Sieve parameter switch is a tick box whatever the icon table says.
enum class ToggleIndicator
{
    tickBox,       // the parameter switch: a setting that is on or off
    iconPlate,     // the mode toggle: a transport or a mode
    disclosure,    // the group's header: a chevron and the title
    letterPlate    // the mixer's M/S pair: its own letter in a small plate
};

/** The indicator the control's role plays. A control with no role plays the
    tick box: the plain, unemphatic on/off.
*/
inline ToggleIndicator indicatorFor (const juce::Component& c)
{
    const auto role = declaredRole (c);
    if (role == upic::ui_metrics::control_roles::disclosure)
        return ToggleIndicator::disclosure;
    if (role == upic::ui_metrics::control_roles::modeToggle)
        return ToggleIndicator::iconPlate;
    if (role == upic::ui_metrics::control_roles::mixerSwitch)
        return ToggleIndicator::letterPlate;
    return ToggleIndicator::tickBox;
}

/** The icon a mode toggle's plate carries. Only the mode toggle asks the
    icon table: the other roles own their indicator, so a caption that
    happens to match an entry cannot turn a tick box into a plate.
*/
inline const juce::Drawable* toggleDrawableFor (const juce::Button& button)
{
    if (indicatorFor (button) != ToggleIndicator::iconPlate)
        return nullptr;
    return drawableFor (button);
}

// --- the type step (P6) ----------------------------------------------------
// A row's interactive controls wear one type step. The step travels in the
// control's own property set, like the role.
namespace action_row_properties
{
    // the component property that carries the row's name
    constexpr const char* rowProperty = "upic.actionRow";
}

inline void declareTypeStep (juce::Component& c, const char* step)
{
    c.getProperties().set (
        juce::Identifier (upic::ui_metrics::type_steps::property),
        juce::var (step));
}

/** The step the control wears. A control that says nothing wears the
    interactive step.
*/
inline juce::String declaredTypeStep (const juce::Component& c)
{
    const auto step = c.getProperties()[
        juce::Identifier (upic::ui_metrics::type_steps::property)].toString();
    return step.isEmpty() ? juce::String (upic::ui_metrics::type_steps::interactive)
                           : step;
}

/** Mark a row of action buttons. If one of them is the primary action, the
    whole row wears the primary type step - a row never mixes the two sizes.

    The row's own name travels in the controls' property sets, so the
    self-test can read the row back and see that it wears one step.
*/
inline void declareActionRow (std::initializer_list<juce::Component*> row)
{
    bool primary = false;
    for (auto* c : row)
        if (c != nullptr
            && hasRole (*c, upic::ui_metrics::control_roles::primaryAction))
            primary = true;

    // the row's name: the first control's own address, so two rows never
    // share one and the row does not need a counter.
    juce::String rowName;
    for (auto* c : row)
        if (c != nullptr)
        {
            rowName = juce::String ((juce::int64) reinterpret_cast<std::uintptr_t> (c));
            break;
        }

    for (auto* c : row)
        if (c != nullptr)
        {
            declareTypeStep (*c, primary ? upic::ui_metrics::type_steps::primary
                                         : upic::ui_metrics::type_steps::interactive);
            c->getProperties().set (
                juce::Identifier (action_row_properties::rowProperty),
                juce::var (rowName));
        }
}

/** The row a control belongs to: empty when it is not in a declared row. */
inline juce::String actionRowOf (const juce::Component& c)
{
    return c.getProperties()[
        juce::Identifier (action_row_properties::rowProperty)].toString();
}

// --- the tooltip that states the state (P6) --------------------------------
// A toggle's tooltip says what the toggle is, what state it is in and what
// that state does - not just its name. The two texts travel in the
// control's own property set, so the tooltip can be rebuilt whenever the
// state changes.
struct ToggleStateTexts
{
    juce::String on, off;

    bool valid() const { return on.isNotEmpty() || off.isNotEmpty(); }

    /** The tooltip: the caption, the state and what the state does. */
    juce::String text (const juce::String& caption, bool isOn) const
    {
        return caption + " - " + (isOn ? "on: " + on : "off: " + off);
    }
};

namespace toggle_text_properties
{
    constexpr const char* onProperty = "upic.toggleText.on";
    constexpr const char* offProperty = "upic.toggleText.off";
    constexpr const char* baseProperty = "upic.toggleText.base";
}

/** The two texts a toggle wears. */
inline ToggleStateTexts toggleTexts (const juce::Component& c)
{
    const auto& p = c.getProperties();
    return { p[juce::Identifier (toggle_text_properties::onProperty)].toString(),
             p[juce::Identifier (toggle_text_properties::offProperty)].toString() };
}

/** The app's own wording for a toggle: the explanation that lives
    somewhere else (the sieve panel's edge), which the state statement is
    put in front of.
*/
inline juce::String toggleBaseText (const juce::Component& c)
{
    return c.getProperties()[
        juce::Identifier (toggle_text_properties::baseProperty)].toString();
}

/** The tooltip a toggle wears: the caption, the state it is in, what that
    state does, and the app's own wording after it. The wording is the
    tail, so the explanations that live in the edge keep their place.
*/
inline juce::String toggleTooltip (const juce::Component& c, bool isOn)
{
    const auto texts = toggleTexts (c);
    if (! texts.valid()) return {};

    juce::String caption;
    if (auto* t = dynamic_cast<const juce::ToggleButton*> (&c))
        caption = t->getButtonText();

    const auto state = caption + " - " + (isOn ? "on: " + texts.on
                                              : "off: " + texts.off);
    const auto base = toggleBaseText (c);
    return base.isEmpty() ? state : state + "\n" + base;
}

/** Write the tooltip a toggle's own texts make. */
inline void applyToggleTooltip (juce::ToggleButton& t)
{
    const auto texts = toggleTexts (t);
    if (! texts.valid()) return;
    t.setTooltip (toggleTooltip (t, t.getToggleState()));
    // P6: the accessibility name is the caption - the group's header says
    // "Amplitude", not "amp".
    if (t.getTitle() != t.getButtonText()) t.setTitle (t.getButtonText());
}

/** Give a toggle its role and the two texts its tooltip is made of. The
    tooltip follows the state: the control says which state it is in and
    what that state does.

    The app's own wording - the tooltip the control already carries - is
    kept as the base, so an explanation that lives in the edge stays the
    tooltip's tail.
*/
inline void declareToggleRole (juce::ToggleButton& t, const char* role,
                               const juce::String& onText,
                               const juce::String& offText)
{
    declareRole (t, role);
    t.getProperties().set (juce::Identifier (toggle_text_properties::onProperty),
                            juce::var (onText));
    t.getProperties().set (juce::Identifier (toggle_text_properties::offProperty),
                            juce::var (offText));
    t.getProperties().set (juce::Identifier (toggle_text_properties::baseProperty),
                            juce::var (t.getTooltip()));
    t.onStateChange = [&t] { applyToggleTooltip (t); };
    applyToggleTooltip (t);
}

}} // namespace upic::buttonIcons
