#pragma once

#include <JuceHeader.h>
#include "UiMetrics.h"
#include "UpicButtonIconData.h"

// SVG icons for controls that already exist. Nothing here owns buttons,
// changes their text, callbacks, names, focus or toggle states. The images are
// cached by UpicButtonIconData.h and drawn in LookAndFeel. The one thing it
// does carry is the name a control is read by: P6 made the caption the
// accessibility name, and U11's naming pass below sits beside it.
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
    {"Loop", "repeat"}, {"Pressure", "hand"},
    {"Scrub", "scrub"}, {"Snap", "magnet"},
    {"Stepped", "sequence"}, {"Mute drag", "volume-x"},
    {"monBtn", "radio"}, {"Sieve", "sieve"},
    {"OSC on", "radio"}, {"Multicast", "radio"},
    // P6: the mode toggles' plates carry their icon by NAME. The role says
    // which indicator a toggle plays; the name says which icon that
    // indicator carries. A caption is never asked.
    {"loopBtn", "repeat"}, {"seqBtn", "sequence"}, {"revPlayBtn", "reverse"},
    {"pressBtn", "hand"}, {"scrubBtn", "scrub"}, {"muteDragBtn", "volume-x"},
    {"revBtn", "reverse"}, {"liveRevBtn", "reverse"},
    {"perfScrubToggle", "scrub"}, {"perfReverseToggle", "reverse"},
    {"perfLoopToggle", "repeat"},
    // Material tabs and views
    {"Osc", "wave-sine"}, {"Sample", "file-music"},
    {"Live", "mic"}, {"PM", "audio-lines"},
    // U9h: the additive bank is a stack of plain oscillators sounding at once,
    // which is what the layered plate already says elsewhere in the strip.
    {"Bank", "layers"},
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
    {"normMatBtn", "wave-normalize"},
    // Envelope shape controls
    {"envFlatBtn", "env-flat"}, {"Flat", "env-flat"},
    {"Perc", "env-percussive"}, {"Swell", "env-swell"},
    {"Gate", "env-gate"}, {"Strings", "env-strings"},
    // Model editing and sample input
    {"assignBtn", "check"}, {"delArcBtn", "trash"},
    {"muteArcBtn", "volume-x"},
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

    // The library managers' commands carry their bank in the name ("waveDupBtn",
    // "ampDupBtn", ...), so the duplicate command is matched by suffix.
    if (button.getName().endsWith ("DupBtn"))
        return "copy";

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
        "Osc", "Sample", "Live", "PM", "Bank", "Arcs", "Wave", "Env", "Hints",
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
    // "Amplitude", not "amp". A build site that wrote a sentence of its own
    // keeps it: the mixer's plates are a letter by design, and re-syncing the
    // name to the caption is what made a reader hear "M" instead of "Silence
    // the group". A title that already is the caption still follows a caption
    // that changes.
    const auto caption = t.getButtonText();
    if (t.getTitle().isEmpty() || t.getTitle() == caption)
        t.setTitle (caption);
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

//==============================================================================
// U11: the accessible name of every control.
//
// The system was built for people who could not see the screen - blind
// workshops ran at CEMAMu from 1984, and the CEMAMu by-laws ask for
// "easy-to-use computer tools ... various users (no discrimination)"
// (Médigue :122; Simon-2020 :5-10). The clone had nothing of the sort: an
// audit of Source/ and Plugin/ found no use of the JUCE accessibility API.
//
// JUCE reads a control's name from Component::getTitle() - for sliders (and
// so for the app's knobs), for combos, and for buttons, which fall back to
// their own text. Labels are read from their text. So the work is one pass
// over the tree: give every control that shipped nameless the wording it
// already carries - its own text, the first line of its tooltip, or its id.
namespace upic
{
namespace a11y
{
    /** The wording a control already carries as a tooltip. Tooltips belong to
        TooltipClient, which Component is not - every control here is one. */
    inline juce::String tooltipOf (juce::Component& c)
    {
        if (auto* t = dynamic_cast<juce::TooltipClient*> (&c)) return t->getTooltip();
        return {};
    }

    /** Every component below `root`, the root first: JUCE walks one generation
        at a time (the self-test's own collectAll does the same). */
    inline void collect (juce::Component& root, std::vector<juce::Component*>& out)
    {
        out.push_back (&root);
        for (int i = 0; i < root.getNumChildComponents(); ++i)
            if (auto* child = root.getChildComponent (i)) collect (*child, out);
    }

    /** The first line of a block of wording: a tooltip explains itself on its
        first line, the rest is an essay for the eye. */
    inline juce::String firstLine (const juce::String& text)
    {
        const int br = text.indexOfAnyOf ("\n\r");
        return (br < 0 ? text : text.substring (0, br)).trim();
    }

    /** "intenSlider" is an identifier; a reader wants it as words. */
    inline juce::String spaced (const juce::String& id)
    {
        juce::String out;
        for (int i = 0; i < id.length(); ++i)
        {
            const juce::juce_wchar ch = id[i];
            const bool upper = ch >= 'A' && ch <= 'Z';
            const bool prevUpper = i > 0 && id[i - 1] >= 'A' && id[i - 1] <= 'Z';
            if (i > 0 && upper && ! prevUpper) out += " ";
            out += ch;
        }
        return out;
    }

    /** The name a control would be read by, out of the wording it has. */
    inline juce::String nameFor (juce::Component& c)
    {
        if (auto* b = dynamic_cast<juce::Button*> (&c))
            if (b->getButtonText().isNotEmpty())
                return firstLine (b->getButtonText());
        if (auto* l = dynamic_cast<juce::Label*> (&c))
            if (l->getText().isNotEmpty())
                return firstLine (l->getText());
        const auto tip = firstLine (tooltipOf (c));
        if (tip.isNotEmpty()) return tip;
        if (c.getName().isNotEmpty()) return spaced (c.getName());
        return {};
    }

    /** The controls a reader can be moved onto, and is therefore owed a name. */
    inline bool isInteractive (juce::Component& c)
    {
        return dynamic_cast<juce::Slider*> (&c) != nullptr
            || dynamic_cast<juce::ComboBox*> (&c) != nullptr
            || dynamic_cast<juce::Button*> (&c) != nullptr;
    }

    /** The caption a control belongs to, read off the tree. The layout's own
        helpers (FL, FK, FI) put a label immediately left of, or just above,
        the control it names, and the app's icon-only combos carry no text of
        their own - so the label beside them is their name. Two readings: the
        geometry once the panel has been laid out, and - for a panel that has
        never been on the screen, whose bounds are therefore empty - the
        nearest label declared before the control, which is the order every
        card in this app builds its rows in. */
    inline juce::String labelBeside (juce::Component& c)
    {
        auto* parent = c.getParentComponent();
        if (parent == nullptr) return {};
        const auto here = c.getBounds();

        if (! here.isEmpty())
        {
            juce::String best;
            int bestGap = 0;
            bool found = false;
            for (int i = 0; i < parent->getNumChildComponents(); ++i)
            {
                auto* lab = dynamic_cast<juce::Label*> (parent->getChildComponent (i));
                if (lab == nullptr || lab->getText().isEmpty()) continue;
                const auto there = lab->getBounds();
                if (there == here) continue;
                const bool sameRow = there.getY() < here.getBottom()
                                  && there.getBottom() > here.getY();
                const int gap = here.getX() - there.getRight();
                if (sameRow && gap >= -4 && gap <= 24 && (! found || gap < bestGap))
                {
                    found = true;
                    bestGap = gap;
                    best = firstLine (lab->getText());
                }
            }
            if (best.isNotEmpty()) return best;
        }

        for (int i = 0; i < parent->getNumChildComponents(); ++i)
        {
            auto* sib = parent->getChildComponent (i);
            if (sib == &c)
            {
                for (int k = i - 1; k >= 0 && i - k <= 2; --k)
                {
                    auto* lab = dynamic_cast<juce::Label*> (parent->getChildComponent (k));
                    if (lab == nullptr) continue;
                    const auto text = firstLine (lab->getText());
                    if (text.isNotEmpty() && text.length() <= 24) return text;
                }
                return {};
            }
        }
        return {};
    }

    /** Name everything under `root` that shipped nameless. Returns how many
        were named; the self-test asks how many interactive controls are left
        anonymous, and the answer must be none - the way it asks which control
        shipped without a width (M16). */
    inline int nameEverything (juce::Component& root)
    {
        std::vector<juce::Component*> comps;
        collect (root, comps);
        int named = 0;
        for (auto* c : comps)
        {
            if (c == nullptr || c->getTitle().isNotEmpty()) continue;
            if (dynamic_cast<juce::Label*> (c) != nullptr) continue; // read from its text
            auto name = nameFor (*c);
            if (name.isEmpty()) name = labelBeside (*c);
            if (name.isEmpty()) continue;
            c->setTitle (name);
            ++named;
        }
        return named;
    }

    /** How many interactive controls under `root` still have no name. */
    inline int countAnonymous (juce::Component& root)
    {
        std::vector<juce::Component*> comps;
        collect (root, comps);
        int anonymous = 0;
        for (auto* c : comps)
            if (c != nullptr && isInteractive (*c) && c->getTitle().isEmpty()
                                  && c->isVisible())
                ++anonymous;
        return anonymous;
    }
}

} // namespace upic (the a11y half; buttonIcons closed above)
