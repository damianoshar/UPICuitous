#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../SampleMaterial.h"

#include <algorithm>
#include <cmath>
#include <memory>

//==============================================================================
// R5.10 (the review's R052, section 28): the sample material panel.
//
// The Sample tab plays the slot: the material's own level, the pitch algorithm
// that transposes it and the material's edits (the normalise, the fades and
// the reset). The tab's card shows the slot, the load button, the reverse, the
// Ref, the level, the pitch mode, the grain and the three edits; this suite is
// about what those controls mean.
//
// The review asks for the sample controls to be decomposed:
//
//   "| `buildSampleControls()`                                  | SampleMaterialPanel |"
//   (section 28)
//
// This suite is the contract, and it comes before the move, as every phase in
// this wave does. It pins what the panel does today:
//
// - the level: its domain (0..2 in steps of 0.01, skewed low), the value it
//   starts at and its tooltip;
// - the slot list: the eight slots, the item ids that go with them, and the
//   slot a selection names;
// - the pitch mode list: its four items, their ids, the mode each one selects
//   in the engine, and its tooltip;
// - the material's edits: the three buttons' words and tooltips, the
//   reverse's word and tooltip, and the extraction button's.
//
// The suite drives the real component: it picks from the dropdowns the user
// picks from and reads the app's engine.

namespace
{
    juce::Component* findByName (juce::Component& c, const juce::String& name)
    {
        if (c.getName() == name) return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findByName (*c.getChildComponent (i), name)) return r;
        return nullptr;
    }

    juce::String tooltipOf (juce::Component* c)
    {
        if (auto* t = dynamic_cast<juce::TooltipClient*> (c)) return t->getTooltip();
        return {};
    }
}

void upic::runSampleMaterialChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto mcHolder = std::make_unique<MainComponent>();
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    auto* level   = dynamic_cast<juce::Slider*>    (findByName (mc, "levelSlider"));
    auto* pitch   = dynamic_cast<juce::ComboBox*>  (findByName (mc, "samplePitchBox"));
    auto* slot    = dynamic_cast<juce::ComboBox*>  (findByName (mc, "sampleBox"));
    auto* rev     = dynamic_cast<juce::Button*>    (findByName (mc, "revBtn"));
    auto* norm    = dynamic_cast<juce::TextButton*> (findByName (mc, "normMatBtn"));
    auto* fade    = dynamic_cast<juce::TextButton*> (findByName (mc, "fadeMatBtn"));
    auto* reset   = dynamic_cast<juce::TextButton*> (findByName (mc, "resetMatBtn"));
    auto* extract = dynamic_cast<juce::TextButton*> (findByName (mc, "sampleExtractBtn"));

    check (level != nullptr && pitch != nullptr && slot != nullptr && rev != nullptr
           && norm != nullptr && fade != nullptr && reset != nullptr && extract != nullptr,
           "R5.10 the sample panel's controls are there");

    if (level == nullptr || pitch == nullptr || slot == nullptr || rev == nullptr
        || norm == nullptr || fade == nullptr || reset == nullptr || extract == nullptr)
        return;

    // --- the level ------------------------------------------------------------
    check (std::abs (level->getMinimum() - 0.0) < 1e-9
           && std::abs (level->getMaximum() - 2.0) < 1e-9
           && std::abs (level->getInterval() - 0.01) < 1e-9
           && std::abs (level->getSkewFactor() - 0.2) < 1e-9,
           "R5.10 the level covers 0..2 in hundredths, skewed low",
           juce::String (level->getMinimum()) + ".." + juce::String (level->getMaximum())
             + " / " + juce::String (level->getInterval()) + " / " + juce::String (level->getSkewFactor()));

    check (std::abs (level->getValue() - 1.0) < 1e-9,
           "R5.10 the level starts at 1 (as loaded)", juce::String (level->getValue()));

    check (tooltipOf (level) == "The slot's level - how loud the material is "
                                "(1 = as it was loaded)\n1.00",
           "R5.10 the level says what it does", tooltipOf (level));

    // --- the slot list --------------------------------------------------------
    check (slot->getNumItems() == 8
           && slot->getItemId (0) == 1
           && slot->getItemId (7) == 8,
           "R5.10 the slot list is the eight slots, id 1..8",
           juce::String (slot->getNumItems()) + " item(s)");

    slot->setSelectedId (3, juce::dontSendNotification);
    slot->onChange();
    check (SelfTestAccess::document (mc).selection().sampleSlot == 2,
           "R5.10 the slot list's item names the slot at index - 1",
           juce::String (SelfTestAccess::document (mc).selection().sampleSlot));

    // --- the pitch mode list --------------------------------------------------
    check (pitch->getNumItems() == 4
           && pitch->getItemText (0) == "Varispeed (tape)"
           && pitch->getItemText (1) == "Granular (stretch)"
           && pitch->getItemText (2) == "Phase vocoder"
           && pitch->getItemText (3) == "Granular (no stretch)",
           "R5.10 the pitch mode list's items",
           pitch->getItemText (0) + ", " + pitch->getItemText (1) + ", "
             + pitch->getItemText (2) + ", " + pitch->getItemText (3));

    check (pitch->getItemId (0) == 1 && pitch->getItemId (1) == 2
           && pitch->getItemId (2) == 3 && pitch->getItemId (3) == 4,
           "R5.10 the pitch mode list's ids are 1..4",
           juce::String (pitch->getItemId (0)) + ".." + juce::String (pitch->getItemId (3)));

    check (pitch->getSelectedId() == 1,
           "R5.10 the pitch mode starts at varispeed",
           juce::String (pitch->getSelectedId()));

    check (tooltipOf (pitch) == "Sample-tab arcs: how the slot is transposed.\n"
                                "At 1x (the arc sits on Ref) the pitch is unchanged; "
                                "draw above/below Ref to transpose.\n"
                                "Varispeed and Granular (no stretch) change the slot's "
                                "playback length with pitch; Granular (stretch) fits "
                                "the slot to the arc length; Phase vocoder keeps the "
                                "slot's length and shifts pitch only.",
           "R5.10 the pitch mode says what it does", tooltipOf (pitch));

    struct Mode { int itemId; int engineMode; };
    const Mode modes[] = { { 1, 0 }, { 2, 1 }, { 3, 2 }, { 4, 3 } };
    bool everyMode = true;
    for (auto& m : modes)
    {
        pitch->setSelectedId (m.itemId, juce::dontSendNotification);
        pitch->onChange();
        if (SelfTestAccess::samplePitchMode (mc) != m.engineMode)
            everyMode = false;
    }
    check (everyMode,
           "R5.10 the pitch mode's item id is the engine's mode + 1",
           juce::String (SelfTestAccess::samplePitchMode (mc)));

    pitch->setSelectedId (1, juce::dontSendNotification);
    pitch->onChange();
    check (SelfTestAccess::samplePitchMode (mc) == 0,
           "R5.10 the pitch mode goes back to varispeed",
           juce::String (SelfTestAccess::samplePitchMode (mc)));

    // --- the material's edits -------------------------------------------------
    check (rev->getButtonText() == "Reverse"
           && norm->getButtonText() == "Normalise"
           && fade->getButtonText() == "Fade"
           && reset->getButtonText() == "Reset"
           && extract->getButtonText() == "Extract",
           "R5.10 the material's edits are named",
           norm->getButtonText() + ", " + fade->getButtonText() + ", " + reset->getButtonText());

    check (tooltipOf (rev) == "Play the selected slot backwards",
           "R5.10 the reverse says what it does", tooltipOf (rev));

    check (tooltipOf (norm) == "Normalize the material: the gain is set so the "
                               "loudest point of the material is just under full scale",
           "R5.10 the normalise says what it does", tooltipOf (norm));

    check (tooltipOf (fade) == "Fade the material in and out over a tenth of its "
                               "length, so the loop does not click",
           "R5.10 the fade says what it does", tooltipOf (fade));

    check (tooltipOf (reset) == "Undo the material's edits (the trim, the fades "
                                "and the normalise gain)",
           "R5.10 the reset says what it does", tooltipOf (reset));

    check (tooltipOf (extract) == "Find the repeating cycle in the selected material,\n"
                                  "preview it, and save it as a wavetable or envelope",
           "R5.10 the extraction says what it does", tooltipOf (extract));

    // --- the app follows the edge (R5.10) -------------------------------------
    namespace sm = upic::sample_material;
    check (SelfTestAccess::sampleMaterialControlCount (mc) == (int) sm::allControls().size(),
           "R5.10 every role of the edge is bound",
           juce::String (SelfTestAccess::sampleMaterialControlCount (mc)) + " / "
             + juce::String ((int) sm::allControls().size()));

    bool rolesBound = true;
    for (auto role : sm::allControls())
        if (SelfTestAccess::sampleMaterialControl (mc, (int) role) == nullptr) rolesBound = false;
    check (rolesBound, "R5.10 every role of the edge has a widget");

    check (SelfTestAccess::sampleMaterialControl (mc, (int) sm::Control::Slot) == slot
           && SelfTestAccess::sampleMaterialControl (mc, (int) sm::Control::Level) == level
           && SelfTestAccess::sampleMaterialControl (mc, (int) sm::Control::Pitch) == pitch
           && SelfTestAccess::sampleMaterialControl (mc, (int) sm::Control::Extract) == extract,
           "R5.10 the roles point at the panel's own widgets");

    bool edgeTooltips = true;
    for (auto role : sm::allControls())
    {
        const char* tip = sm::tooltip (role);
        if (tip == nullptr || *tip == '\0') continue;
        auto* control = SelfTestAccess::sampleMaterialControl (mc, (int) role);
        // a knob shows its value under the tooltip, so the edge's words are
        // the head of it
        edgeTooltips = edgeTooltips && control != nullptr
                       && tooltipOf (control).startsWith (tip);
    }
    check (edgeTooltips, "R5.10 the panel's words follow the edge");

    check (std::abs (level->getMinimum() - sm::kLevelMin) < 1e-9
           && std::abs (level->getMaximum() - sm::kLevelMax) < 1e-9
           && std::abs (level->getInterval() - sm::kLevelInterval) < 1e-9
           && std::abs (level->getSkewFactor() - sm::kLevelSkew) < 1e-9
           && std::abs (level->getValue() - sm::kDefaultLevel) < 1e-9,
           "R5.10 the level's domain follows the edge");

    bool edgePitch = pitch->getNumItems() == (int) sm::pitchModes().size();
    for (int i = 0; i < (int) sm::pitchModes().size() && i < pitch->getNumItems(); ++i)
        if (pitch->getItemText (i) != sm::pitchModes()[(size_t) i].name
            || pitch->getItemId (i) != sm::pitchItemId (sm::pitchModes()[(size_t) i].mode)
            || sm::pitchModeForItemId (pitch->getItemId (i)) != sm::pitchModes()[(size_t) i].mode)
            edgePitch = false;
    check (edgePitch, "R5.10 the pitch list follows the edge's items and ids");
    check (pitch->getSelectedId() == sm::kDefaultPitchItemId,
           "R5.10 the pitch list starts on the edge's item");

    bool edgeSlots = true;
    for (int i = 0; i < slot->getNumItems(); ++i)
        if (slot->getItemId (i) != sm::itemIdForSlotIndex (i)
            || sm::slotIndexForItemId (slot->getItemId (i)) != i)
            edgeSlots = false;
    check (edgeSlots, "R5.10 the slot list follows the edge's item ids");
}
