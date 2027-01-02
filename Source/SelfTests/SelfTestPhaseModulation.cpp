#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../PhaseModulation.h"
#include "../ArcCodec.h"

#include <algorithm>
#include <cmath>
#include <memory>

//==============================================================================
// R5.10 (the review's R052, section 28): the phase modulation panel.
//
// The PM tab's arcs modulate the carrier's phase: the ops, the preset, the
// ratio, the index, the index's envelope, the feedback and the preset files.
//
// The review asks for the phase modulation controls to be decomposed:
//
//   "| `buildPmControls()`                                      | PhaseModulationPanel |"
//   (section 28)
//
// This suite is the contract, and it comes before the move, as every phase in
// this wave does. It pins what the panel does today:
//
// - the ops: the two counts, their ids and the count each one names;
// - the presets: the six items, their ids, and the ratio, index, index
//   envelope and feedback each preset writes;
// - the voice: the three knobs' domains and the values the tab starts on;
// - the preset files: the two buttons' words;
// - the selected arc: a preset writes the arc, and the ops box writes the
//   arc's ops.
//
// The suite drives the real component: it picks from the dropdowns the user
// picks from and reads the piece the app saves.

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

    juce::ComboBox* findComboByFirstItem (juce::Component& c, const juce::String& first)
    {
        if (auto* b = dynamic_cast<juce::ComboBox*> (&c))
            if (b->getNumItems() > 0 && b->getItemText (0) == first) return b;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findComboByFirstItem (*c.getChildComponent (i), first)) return r;
        return nullptr;
    }

    // The PM buttons are direct children of the component (the library's
    // Import button lives deeper, inside its editor).
    juce::TextButton* findDirectButton (juce::Component& c, const juce::String& text)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* b = dynamic_cast<juce::TextButton*> (c.getChildComponent (i)))
                if (b->getButtonText() == text) return b;
        return nullptr;
    }

    int arcPropertyInt (const juce::var& piece, int arcIndex, const char* name)
    {
        auto* pages = piece.getProperty ("pages", juce::var()).getArray();
        if (pages == nullptr || pages->isEmpty()) return -1;
        auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray();
        if (arcs == nullptr || arcIndex < 0 || arcIndex >= arcs->size()) return -1;
        return (int) arcs->getReference (arcIndex).getProperty (name, -1);
    }

    double arcPropertyDouble (const juce::var& piece, int arcIndex, const char* name)
    {
        auto* pages = piece.getProperty ("pages", juce::var()).getArray();
        if (pages == nullptr || pages->isEmpty()) return -1.0;
        auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray();
        if (arcs == nullptr || arcIndex < 0 || arcIndex >= arcs->size()) return -1.0;
        return (double) arcs->getReference (arcIndex).getProperty (name, -1.0);
    }
}

void upic::runPhaseModulationChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    {
        namespace pm = upic::phase_modulation;
        upic::Arc arc;
        arc.mode = 3;
        arc.id = 1;
        arc.points = {{0.0, 220.0}, {1.0, 220.0}};
        arc.pmRouting = pm::kMatrixRoutingId;
        arc.pmMatrix.emplace();
        arc.pmMatrix->depth[1][0] = 2.5f;
        arc.pmMatrix->depth[1][1] = 0.1f;
        arc.pmMatrix->depth[4][1] = 0.5f;
        arc.pmMatrix->output[4] = 0.25f;
        arc.pmMatrix->ratio[4] = 3.5f;
        arc.pmLocal[1] = {{0, 0}, {0.5f, 1}, {1, 0}};
        arc.pmLocal[4] = {{0, 1}, {1, 0}};
        const auto roundTrip = [] (const upic::Arc& source)
        {
            return upic::arcFromVar (juce::JSON::parse (juce::JSON::toString (upic::arcToVar (source))));
        };
        const auto loaded = roundTrip (arc);
        check (loaded.pmMatrix == arc.pmMatrix && loaded.pmLocal == arc.pmLocal
               && loaded.pmRouting == arc.pmRouting, "M10 matrix and local curves survive a piece round trip");
        auto render = [] (const upic::Arc& a)
        {
            upic::Page page;
            page.durationSec = 1;
            page.arcs.push_back (a);
            UpicEngine engine;
            engine.prepare (44100.0, 512);
            engine.setOverloadGuardEnabled (false);
            std::vector<float> samples (512);
            engine.render (page, 0.0, upic::defaultWaveforms(), upic::defaultEnvelopes(), {},
                           samples.data(), nullptr, 512, 1.0f);
            return samples;
        };
        const auto expected = render (arc);
        check (expected == render (loaded), "M10 matrix playback survives reloading");
        arc.pmLocal[1].clear();
        check (expected != render (arc), "M10 local modulator curve shapes matrix sound");
        for (int id = 1; id <= (int) pm::routings.size(); ++id)
        {
            arc.pmRouting = id;
            arc.pmLocal[0].clear();
            const auto heard = render (arc);
            arc.pmLocal[0] = {{0, 0}, {1, 0}};
            const auto muted = render (arc);
            check (std::all_of (heard.begin(), heard.end(), [] (float x) { return std::isfinite (x); })
                   && heard != muted && std::all_of (muted.begin(), muted.end(), [] (float x) { return upic::exactlyEqual (x, 0); }),
                   "M10 carrier envelope on routing " + juce::String (id));
        }
    }

    auto mcHolder = std::make_unique<MainComponent>();
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    auto* ops      = dynamic_cast<juce::ComboBox*>  (findByName (mc, "pmOpsBox"));
    auto* preset   = dynamic_cast<juce::ComboBox*>  (findByName (mc, "pmPresetBox"));
    auto* ratio    = dynamic_cast<juce::Slider*>    (findByName (mc, "pmRatioSlider"));
    auto* index    = dynamic_cast<juce::Slider*>    (findByName (mc, "pmIndexSlider"));
    auto* feedback = dynamic_cast<juce::Slider*>    (findByName (mc, "pmFeedbackSlider"));
    auto* indexEnv = findComboByFirstItem (mc, "(amp env)");
    auto* import   = findDirectButton (mc, "Import");
    auto* exportBtn= findDirectButton (mc, "Export");

    check (ops != nullptr && preset != nullptr && ratio != nullptr && index != nullptr
           && feedback != nullptr && indexEnv != nullptr
           && import != nullptr && exportBtn != nullptr,
           "R5.10 the PM panel's controls are there");

    if (ops == nullptr || preset == nullptr || ratio == nullptr || index == nullptr
        || feedback == nullptr || indexEnv == nullptr
        || import == nullptr || exportBtn == nullptr)
        return;

    // --- the ops --------------------------------------------------------------
    check (ops->getNumItems() == 2
           && ops->getItemText (0) == "2-op"
           && ops->getItemText (1) == "4-op",
           "R5.10 the ops list is 2-op and 4-op",
           ops->getItemText (0) + ", " + ops->getItemText (1));

    check (ops->getItemId (0) == 1 && ops->getItemId (1) == 2
           && ops->getSelectedId() == 1,
           "R5.10 the ops list starts at 2-op",
           juce::String (ops->getSelectedId()));

    // --- the presets ----------------------------------------------------------
    check (preset->getNumItems() == 6
           && preset->getItemText (0) == "(manual)"
           && preset->getItemText (1) == "Bell (2.0x, percussive)"
           && preset->getItemText (2) == "Brass (1.0x, flat)"
           && preset->getItemText (3) == "Pluck (3.0x, percussive)"
           && preset->getItemText (4) == "Organ (1.0x, sustain, fb)"
           && preset->getItemText (5) == "Metallic (1.414x, perc, fb)",
           "R5.10 the preset list's items",
           preset->getItemText (0) + ", " + preset->getItemText (1) + ", "
             + preset->getItemText (2) + ", " + preset->getItemText (3) + ", "
             + preset->getItemText (4) + ", " + preset->getItemText (5));

    check (preset->getItemId (0) == 1 && preset->getItemId (1) == 2
           && preset->getItemId (2) == 3 && preset->getItemId (3) == 4
           && preset->getItemId (4) == 5 && preset->getItemId (5) == 6
           && preset->getSelectedId() == 1,
           "R5.10 the preset list's ids are 1..6 and it starts manual",
           juce::String (preset->getSelectedId()));

    // --- the voice ------------------------------------------------------------
    check (std::abs (ratio->getMinimum() - 0.1) < 1e-9
           && std::abs (ratio->getMaximum() - 32.0) < 1e-9
           && std::abs (ratio->getInterval() - 0.01) < 1e-9
           && std::abs (ratio->getSkewFactor() - 0.4) < 1e-9
           && std::abs (ratio->getValue() - 2.0) < 1e-9,
           "R5.10 the ratio covers 0.1..32 and starts at 2",
           juce::String (ratio->getValue()));

    check (std::abs (index->getMinimum() - 0.0) < 1e-9
           && std::abs (index->getMaximum() - 20.0) < 1e-9
           && std::abs (index->getInterval() - 0.01) < 1e-9
           && std::abs (index->getSkewFactor() - 0.4) < 1e-9
           && std::abs (index->getValue() - 1.5) < 1e-9,
           "R5.10 the index covers 0..20 and starts at 1.5",
           juce::String (index->getValue()));

    check (std::abs (feedback->getMinimum() - 0.0) < 1e-9
           && std::abs (feedback->getMaximum() - 1.0) < 1e-9
           && std::abs (feedback->getInterval() - 0.001) < 1e-9
           && std::abs (feedback->getSkewFactor() - 0.4) < 1e-9
           && std::abs (feedback->getValue() - 0.0) < 1e-9,
           "R5.10 the feedback covers 0..1 and starts at 0",
           juce::String (feedback->getValue()));

    check (import->getButtonText() == "Import"
           && exportBtn->getButtonText() == "Export",
           "R5.10 the preset files are Import and Export",
           import->getButtonText() + " / " + exportBtn->getButtonText());

    // --- a preset writes the voice and the selected arc -----------------------
    check (mc.loadFromVar (juce::JSON::parse (
               "{\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
               "{\"id\":1,\"mode\":3,\"pmRatio\":3.5,\"pmIndex\":4.5,"
               "\"pmFeedback\":0.25,\"pmOps\":2,"
               "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]}]}]}")),
           "R5.10 the PM piece loads");

    // the score's layer is the material tab: a PM arc is only selectable on
    // the PM layer (ScoreEditor::setSelectedArcs filters by the layer)
    auto* sc = dynamic_cast<ScoreEditor*> (findByName (mc, "score"));
    check (sc != nullptr, "R5.10 the score editor is there");
    if (sc != nullptr) sc->setLayer (3);

    SelfTestAccess::selectArcsAndSync (mc, { 1 });
    check (SelfTestAccess::selectedArcCount (mc) == 1,
           "R5.10 the PM arc is selected on the PM layer",
           juce::String (SelfTestAccess::selectedArcCount (mc)));

    struct PresetCase
    {
        int itemId;
        double ratio;
        double index;
        int indexEnvItem;
        double feedback;
    };
    // the index envelope ids: env 0 is "Flat" (item 2), env 1 is
    // "Percussive" (item 3) - the bank's own order + 2
    const PresetCase cases[] =
    {
        { 2, 2.0,   2.5, 3, 0.0 },   // Bell: percussive, no feedback
        { 3, 1.0,   1.0, 2, 0.1 },   // Brass: flat, a little feedback
        { 4, 3.0,   4.0, 3, 0.0 },   // Pluck: percussive
        { 5, 1.0,   0.5, 2, 0.3 },   // Organ: flat, sustained feedback
        { 6, 1.41,  5.0, 3, 0.2 }    // Metallic: percussive, feedback (1.414 snaps to 1.41)
    };

    bool everyPreset = true;
    juce::String presetDetail;
    for (auto& c : cases)
    {
        preset->setSelectedId (c.itemId, juce::dontSendNotification);
        preset->onChange();

        if (std::abs (ratio->getValue() - c.ratio) > 1e-9
            || std::abs (index->getValue() - c.index) > 1e-9
            || std::abs (feedback->getValue() - c.feedback) > 1e-9
            || indexEnv->getSelectedId() != c.indexEnvItem)
        {
            everyPreset = false;
            presetDetail += juce::String (c.itemId) + " -> "
                          + juce::String (ratio->getValue()) + "/"
                          + juce::String (index->getValue()) + "/"
                          + juce::String (feedback->getValue()) + "/"
                          + juce::String (indexEnv->getSelectedId()) + "; ";
        }
    }
    check (everyPreset,
           "R5.10 every preset sets the ratio, the index, the envelope and the feedback",
           presetDetail.isNotEmpty() ? presetDetail
                                     : juce::String ((int) (sizeof (cases) / sizeof (cases[0])))
                                         + " presets");

    // the selected arc carries the preset: read it back out of the piece
    {
        const auto piece = mc.pieceToVar();
        check (std::abs (arcPropertyDouble (piece, 0, "pmRatio") - 1.414) < 1e-9
               && std::abs (arcPropertyDouble (piece, 0, "pmIndex") - 5.0) < 1e-9
               && std::abs (arcPropertyDouble (piece, 0, "pmFeedback") - 0.2) < 1e-9
               && arcPropertyInt (piece, 0, "pmIndexEnv") == 1,
               "R5.10 the preset writes the selected PM arc",
               "ratio " + juce::String (arcPropertyDouble (piece, 0, "pmRatio"))
                 + ", index " + juce::String (arcPropertyDouble (piece, 0, "pmIndex"))
                 + ", feedback " + juce::String (arcPropertyDouble (piece, 0, "pmFeedback"))
                 + ", env " + juce::String (arcPropertyInt (piece, 0, "pmIndexEnv")));
    }

    // "(manual)" leaves the voice alone
    {
        const double beforeRatio = ratio->getValue();
        const double beforeIndex = index->getValue();
        const double beforeFeedback = feedback->getValue();
        preset->setSelectedId (1, juce::dontSendNotification);
        preset->onChange();
        check (std::abs (ratio->getValue() - beforeRatio) < 1e-9
               && std::abs (index->getValue() - beforeIndex) < 1e-9
               && std::abs (feedback->getValue() - beforeFeedback) < 1e-9,
               "R5.10 (manual) leaves the voice alone",
               juce::String (ratio->getValue()) + "/" + juce::String (index->getValue()));
    }

    // --- the ops box writes the selected arc ----------------------------------
    ops->setSelectedId (2, juce::dontSendNotification);
    ops->onChange();
    check (arcPropertyInt (mc.pieceToVar(), 0, "pmOps") == 4,
           "R5.10 4-op writes the arc's four operators",
           juce::String (arcPropertyInt (mc.pieceToVar(), 0, "pmOps")));

    ops->setSelectedId (1, juce::dontSendNotification);
    ops->onChange();
    check (arcPropertyInt (mc.pieceToVar(), 0, "pmOps") == 2,
           "R5.10 2-op writes the arc's two operators",
           juce::String (arcPropertyInt (mc.pieceToVar(), 0, "pmOps")));

    // --- the app follows the edge (R5.10) -------------------------------------
    namespace pm = upic::phase_modulation;
    check (SelfTestAccess::phaseModulationControlCount (mc) == (int) pm::allControls().size(),
           "R5.10 every role of the edge is bound",
           juce::String (SelfTestAccess::phaseModulationControlCount (mc)) + " / "
             + juce::String ((int) pm::allControls().size()));

    bool rolesBound = true;
    for (auto role : pm::allControls())
        if (SelfTestAccess::phaseModulationControl (mc, (int) role) == nullptr) rolesBound = false;
    check (rolesBound, "R5.10 every role of the edge has a widget");

    check (SelfTestAccess::phaseModulationControl (mc, (int) pm::Control::Ops) == ops
           && SelfTestAccess::phaseModulationControl (mc, (int) pm::Control::Preset) == preset
           && SelfTestAccess::phaseModulationControl (mc, (int) pm::Control::Ratio) == ratio
           && SelfTestAccess::phaseModulationControl (mc, (int) pm::Control::IndexEnv) == indexEnv
           && SelfTestAccess::phaseModulationControl (mc, (int) pm::Control::Import) == import,
           "R5.10 the roles point at the panel's own widgets");

    bool edgeTooltips = true;
    for (auto role : pm::allControls())
    {
        const char* tip = pm::tooltip (role);
        if (tip == nullptr || *tip == '\0') continue;
        auto* control = SelfTestAccess::phaseModulationControl (mc, (int) role);
        edgeTooltips = edgeTooltips && control != nullptr
                       && tooltipOf (control).startsWith (tip);
    }
    check (edgeTooltips, "R5.10 the panel's words follow the edge");

    bool edgeOps = ops->getNumItems() == (int) pm::opsCounts().size();
    for (int i = 0; i < (int) pm::opsCounts().size() && i < ops->getNumItems(); ++i)
        if (ops->getItemText (i) != pm::opsCounts()[(size_t) i].name
            || ops->getItemId (i) != pm::opsItemId (pm::opsCounts()[(size_t) i].count)
            || pm::opsCountForItemId (ops->getItemId (i)) != pm::opsCounts()[(size_t) i].count)
            edgeOps = false;
    check (edgeOps, "R5.10 the ops list follows the edge's items and ids");
    check (ops->getSelectedId() == pm::opsItemId (2),
           "R5.10 the ops list starts on the edge's item");

    bool edgePresets = preset->getNumItems() == (int) pm::presets().size() + 1
                       && preset->getItemText (0) == pm::manualName()
                       && preset->getItemId (0) == pm::kManualItemId;
    for (int i = 0; i < (int) pm::presets().size() && i + 1 < preset->getNumItems(); ++i)
        if (preset->getItemText (i + 1) != pm::presets()[(size_t) i].name
            || preset->getItemId (i + 1) != pm::presets()[(size_t) i].itemId)
            edgePresets = false;
    check (edgePresets, "R5.10 the preset list follows the edge's items and ids");

    bool edgeVoice = std::abs (ratio->getMinimum() - pm::kRatioMin) < 1e-9
                     && std::abs (ratio->getMaximum() - pm::kRatioMax) < 1e-9
                     && std::abs (ratio->getInterval() - pm::kRatioInterval) < 1e-9
                     && std::abs (ratio->getSkewFactor() - pm::kRatioSkew) < 1e-9
                     && std::abs (index->getMinimum() - pm::kIndexMin) < 1e-9
                     && std::abs (index->getMaximum() - pm::kIndexMax) < 1e-9
                     && std::abs (index->getInterval() - pm::kIndexInterval) < 1e-9
                     && std::abs (index->getSkewFactor() - pm::kIndexSkew) < 1e-9
                     && std::abs (feedback->getMinimum() - pm::kFeedbackMin) < 1e-9
                     && std::abs (feedback->getMaximum() - pm::kFeedbackMax) < 1e-9
                     && std::abs (feedback->getInterval() - pm::kFeedbackInterval) < 1e-9
                     && std::abs (feedback->getSkewFactor() - pm::kFeedbackSkew) < 1e-9;
    check (edgeVoice, "R5.10 the voice's domains follow the edge");

    // the presets the edge names write what it says
    bool edgePresetValues = true;
    for (auto& p : pm::presets())
    {
        preset->setSelectedId (p.itemId, juce::dontSendNotification);
        preset->onChange();
        if (std::abs (ratio->getValue() - p.ratio) > 0.01
            || std::abs (index->getValue() - p.index) > 1e-9
            || std::abs (feedback->getValue() - p.feedback) > 1e-9)
            edgePresetValues = false;
    }
    check (edgePresetValues, "R5.10 the presets write the edge's values");
}
