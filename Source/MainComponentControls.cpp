#include "ExactValue.h"
#include "MainComponent.h"
#include "ApplicationAudio.h"
#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"
#include "TextTheme.h"   // R5.24: the app's text, at an edge of its own
#include "UpicButtonIcons.h"   // U11: the pass that names a panel built on demand
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <iterator>

//==============================================================================
// The controls of the material tabs: the sieve, the step sequencer, the
// frequency spaces, the ambitus, the warp, the PM voice, the samples, the
// live input and the MIDI controls.

void MainComponent::buildMaterialControls()
{
    // --- material controls: oscillator vs realtime sample pitch-shift ---
    addAndMakeVisible(sampleBox);
    addAndMakeVisible(loadSampleBtn); addAndMakeVisible(refSlider); addAndMakeVisible(tempoSlider); addAndMakeVisible(tempoLab); addAndMakeVisible(pmRatioSlider); addAndMakeVisible(pmIndexSlider);
    addAndMakeVisible(samplePitchBox); addAndMakeVisible(samplePitchLab);
    addAndMakeVisible(monBtn); addAndMakeVisible(capBtn);
    addAndMakeVisible(waveFromSlotBtn);
    addAndMakeVisible(sampleExtractBtn);   // WP7
    addAndMakeVisible(inGainSlider); addAndMakeVisible(inGainLab);
    addAndMakeVisible(slotLab); addAndMakeVisible(refLab); addAndMakeVisible(matHintLab);
    // M5: the slot's level and the material's own edits
    addAndMakeVisible(levelSlider); addAndMakeVisible(levelLab);
    addAndMakeVisible(normMatBtn); addAndMakeVisible(fadeMatBtn); addAndMakeVisible(resetMatBtn);
    matHintLab.setName("matHintLab");
    addAndMakeVisible (pmRatioLab); addAndMakeVisible (pmIndexLab);
    addAndMakeVisible (pmIndexEnvLab); addAndMakeVisible (pmIndexEnvBox);
    addAndMakeVisible (pmOpsLab); addAndMakeVisible (pmOpsBox);
    addAndMakeVisible (pmPresetLab); addAndMakeVisible (pmPresetBox);
    addAndMakeVisible (pmFeedbackLab); addAndMakeVisible (pmFeedbackSlider);
    addAndMakeVisible (pmImportBtn); addAndMakeVisible (pmExportBtn);
    // U9g: the Bank tab's card. The widgets are added and bound here, with the
    // other material roles, and configured in buildAdditiveControls - the
    // visibility walk needs a binding for every role the edge declares.
    addAndMakeVisible (addCountLab); addAndMakeVisible (addCountSlider);
    addAndMakeVisible (addBaseLab); addAndMakeVisible (addBaseSlider);
    addAndMakeVisible (addRolloffLab); addAndMakeVisible (addRolloffSlider);
    addAndMakeVisible (addOddBtn); addAndMakeVisible (addNormBtn);

    // R5.6: the material inspector's roles. The edge
    // (Source/MaterialInspector.h) says which control belongs to which
    // material and in which order; here the roles meet the app's widgets.
    // The controls that live in another card (the carrier wave in the voice
    // card, the polyagogy with the sieve's builders) are bound here too -
    // the binding is about the role, not about who adds the widget.
    namespace mi = upic::material_inspector;

    bindMaterialControl (mi::Control::Wave, &waveLab, &waveBox);
    bindMaterialControl (mi::Control::Ref, &refLab, &refSlider);

    // the Osc tab - the polyagogy (the wave page's own)
    bindMaterialControl (mi::Control::ModUse, &modUseLab, &modUseBox);
    bindMaterialControl (mi::Control::ModRate, &modRateLab, &modRateSlider);
    bindMaterialControl (mi::Control::ModDepth, &modDepthLab, &modDepthSlider);

    // the Sample tab - the slot and its own edits
    bindMaterialControl (mi::Control::Slot, &slotLab, &sampleBox);
    bindMaterialControl (mi::Control::LoadSample, nullptr, &loadSampleBtn);
    bindMaterialControl (mi::Control::Reverse, nullptr, &revBtn);
    bindMaterialControl (mi::Control::Level, &levelLab, &levelSlider);
    bindMaterialControl (mi::Control::SamplePitch, &samplePitchLab, &samplePitchBox);
    bindMaterialControl (mi::Control::Grain, &grainLab, &grainSlider);
    bindMaterialControl (mi::Control::Normalise, nullptr, &normMatBtn);
    bindMaterialControl (mi::Control::Fade, nullptr, &fadeMatBtn);
    bindMaterialControl (mi::Control::Reset, nullptr, &resetMatBtn);
    bindMaterialControl (mi::Control::InputGain, &inGainLab, &inGainSlider);
    bindMaterialControl (mi::Control::Monitor, nullptr, &monBtn);
    bindMaterialControl (mi::Control::Capture, nullptr, &capBtn);
    bindMaterialControl (mi::Control::WaveFromSlot, nullptr, &waveFromSlotBtn);
    bindMaterialControl (mi::Control::Extract, nullptr, &sampleExtractBtn);   // WP7

    // the Live tab - the microphone
    bindMaterialControl (mi::Control::LivePitch, &livePitchLab, &livePitchBox);
    bindMaterialControl (mi::Control::LiveGrain, &liveGrainLab, &liveGrainSlider);
    bindMaterialControl (mi::Control::LiveReverseLength, &liveRevLab, &liveRevLenBox);
    bindMaterialControl (mi::Control::LiveReverse, nullptr, &liveRevBtn);

    // the PM tab - the phase modulation
    bindMaterialControl (mi::Control::PmOps, &pmOpsLab, &pmOpsBox);
    bindMaterialControl (mi::Control::PmPreset, &pmPresetLab, &pmPresetBox);
    bindMaterialControl (mi::Control::PmRatio, &pmRatioLab, &pmRatioSlider);
    bindMaterialControl (mi::Control::PmIndex, &pmIndexLab, &pmIndexSlider);
    bindMaterialControl (mi::Control::PmIndexEnv, &pmIndexEnvLab, &pmIndexEnvBox);
    bindMaterialControl (mi::Control::PmFeedback, &pmFeedbackLab, &pmFeedbackSlider);
    bindMaterialControl (mi::Control::PmImport, nullptr, &pmImportBtn);
    bindMaterialControl (mi::Control::PmExport, nullptr, &pmExportBtn);

    // the Bank tab - the additive bank (U9g)
    bindMaterialControl (mi::Control::BankCount,     &addCountLab,   &addCountSlider);
    bindMaterialControl (mi::Control::BankBase,      &addBaseLab,    &addBaseSlider);
    bindMaterialControl (mi::Control::BankRolloff,   &addRolloffLab, &addRolloffSlider);
    bindMaterialControl (mi::Control::BankOdd,       nullptr,        &addOddBtn);
    bindMaterialControl (mi::Control::BankNormalise, nullptr,        &addNormBtn);

    // R5.10: the panels' own descriptions. The material inspector still says
    // where the cells go; these edges own the words, the domains and the
    // lists for the same widgets.
    namespace sm = upic::sample_material;
    bindSampleMaterialControl (sm::Control::Slot,        &slotLab,       &sampleBox);
    bindSampleMaterialControl (sm::Control::LoadSample,  nullptr,        &loadSampleBtn);
    bindSampleMaterialControl (sm::Control::Reverse,     nullptr,        &revBtn);
    bindSampleMaterialControl (sm::Control::Level,       &levelLab,      &levelSlider);
    bindSampleMaterialControl (sm::Control::Pitch,       &samplePitchLab, &samplePitchBox);
    bindSampleMaterialControl (sm::Control::Normalise,   nullptr,        &normMatBtn);
    bindSampleMaterialControl (sm::Control::Fade,        nullptr,        &fadeMatBtn);
    bindSampleMaterialControl (sm::Control::Reset,       nullptr,        &resetMatBtn);
    bindSampleMaterialControl (sm::Control::Extract,     nullptr,        &sampleExtractBtn);

    namespace li = upic::live_input;
    bindLiveInputControl (li::Control::Monitor,        nullptr,       &monBtn);
    bindLiveInputControl (li::Control::Capture,        nullptr,       &capBtn);
    bindLiveInputControl (li::Control::InputGain,      &inGainLab,    &inGainSlider);
    bindLiveInputControl (li::Control::WaveFromSlot,   nullptr,       &waveFromSlotBtn);
    bindLiveInputControl (li::Control::Pitch,          &livePitchLab, &livePitchBox);
    bindLiveInputControl (li::Control::Grain,          &liveGrainLab, &liveGrainSlider);
    bindLiveInputControl (li::Control::Reverse,        nullptr,       &liveRevBtn);
    bindLiveInputControl (li::Control::ReverseLength,  &liveRevLab,   &liveRevLenBox);

    namespace pm = upic::phase_modulation;
    bindPhaseModulationControl (pm::Control::Ops,       &pmOpsLab,       &pmOpsBox);
    bindPhaseModulationControl (pm::Control::Preset,    &pmPresetLab,    &pmPresetBox);
    bindPhaseModulationControl (pm::Control::Ratio,     &pmRatioLab,     &pmRatioSlider);
    bindPhaseModulationControl (pm::Control::Index,     &pmIndexLab,     &pmIndexSlider);
    bindPhaseModulationControl (pm::Control::IndexEnv,  &pmIndexEnvLab,  &pmIndexEnvBox);
    bindPhaseModulationControl (pm::Control::Feedback,  &pmFeedbackLab,  &pmFeedbackSlider);
    bindPhaseModulationControl (pm::Control::Import,    nullptr,         &pmImportBtn);
    bindPhaseModulationControl (pm::Control::Export,    nullptr,         &pmExportBtn);

    // --- v1.31 (U1): the polyagogy. The UPIC's wave page had no fixed
    //     meaning: the same drawn curve could be the carrier's timbre AND a
    //     control signal. Here the arc's own wave can also be an amplitude
    //     LFO (envelope shaping) or a frequency LFO (a fixed pitch or a
    //     glissando), read at its own rate.
    //
    // R5.7: the polyagogy is the Osc material's own control - it is in the
    // material card, beside the carrier wave - so it is built with the
    // material's controls and not with the sieve's.
    addAndMakeVisible(modUseBox); addAndMakeVisible(modRateSlider);
    addAndMakeVisible(modDepthSlider); addAndMakeVisible(modUseLab);
    addAndMakeVisible(modRateLab); addAndMakeVisible(modDepthLab);
    modUseBox.setName("modUseBox");
    modRateSlider.setName("modRateSlider");
    modDepthSlider.setName("modDepthSlider");
    modUseBox.addItem("Oscillator", 1);
    modUseBox.addItem("+ Amplitude LFO", 2);
    modUseBox.addItem("+ Frequency LFO", 3);
    modUseBox.setSelectedId (1, juce::dontSendNotification);
    modUseBox.setTooltip ("What the arc's drawn wave does besides being\n"
                          "the timbre - the UPIC let the same curve be\n"
                          "the sound and a control signal at once.");
    modRateSlider.setRange (0.05, 20.0, 0.05);
    modRateSlider.setValue (1.0, juce::dontSendNotification);
    modRateSlider.setNumDecimalPlacesToDisplay (2);
    modRateSlider.setTextValueSuffix (" Hz");
    modRateSlider.setTooltip ("The LFO's rate: 1 Hz is one sweep over a\n"
                              "second of score time.");
    modDepthSlider.setRange (0.0, 1.0, 0.01);
    modDepthSlider.setValue (0.0, juce::dontSendNotification);
    modDepthSlider.setNumDecimalPlacesToDisplay (2);
    modDepthSlider.setTooltip ("How deep the modulation goes: 1 is an octave\n"
                              "of pitch, or a full swing of the amplitude.");
    // the three controls edit the selected arcs, like the other live editors
    auto applyModToSelection = [this](const juce::String& label){
        runEdit (label, [this]{
            const auto ids = score.getSelectedArcs();
            if (ids.empty()) return;
            {
                const juce::ScopedLock l(dataLock);
                for (auto& a : curPage().arcs)
                    if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                    {
                        a.waveUse = modUseBox.getSelectedId() - 1;
                        a.modRate = modRateSlider.getValue();
                        a.modDepth = modDepthSlider.getValue();
                    }
            }
            publishModelSnapshot();
            markModelChanged();
            score.repaint();
        });
    };
    modUseBox.onChange = [this, applyModToSelection]{
        applyModToSelection ("Wave use");
        flash ("Wave as: " + modUseBox.getText());
    };
    modRateSlider.onValueChange = [applyModToSelection]{ applyModToSelection ("Modulation rate"); };
    modDepthSlider.onValueChange = [applyModToSelection]{ applyModToSelection ("Modulation depth"); };
    modRateSlider.onDragStart = [this]{ beginEdit ("Modulation rate"); };
    modRateSlider.onDragEnd = [this]{ endEdit(); };
    modDepthSlider.onDragStart = [this]{ beginEdit ("Modulation depth"); };
    modDepthSlider.onDragEnd = [this]{ endEdit(); };
}

void MainComponent::bindMaterialControl (upic::material_inspector::Control role,
                                         juce::Component* label, juce::Component* widget)
{
    auto& binding = materialControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindSieveControl (upic::sieve_panel::Control role,
                                      juce::Component* label, juce::Component* widget)
{
    auto& binding = sieveControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindFrequencyControl (upic::frequency_inspector::Control role,
                                          juce::Component* label, juce::Component* widget)
{
    auto& binding = frequencyControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindSequenceControl (upic::sequence_transport::Control role,
                                         juce::Component* label, juce::Component* widget)
{
    auto& binding = sequenceControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindChannelControl (upic::channel_controls::Control role,
                                        juce::Component* label, juce::Component* widget)
{
    auto& binding = channelControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindModulationControl (upic::modulation_controls::Control role,
                                           juce::Component* label, juce::Component* widget)
{
    auto& binding = modulationControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
}

void MainComponent::bindSampleMaterialControl (upic::sample_material::Control role,
                                               juce::Component* label, juce::Component* widget)
{
    auto& binding = sampleMaterialControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
    // the edge owns the words; an empty description leaves the widget's own
    // tooltip (the button-text fallback) alone
    const char* tip = upic::sample_material::tooltip (role);
    if (widget != nullptr && tip != nullptr && *tip != '\0')
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (widget))
            tc->setTooltip (tip);
}

void MainComponent::bindLiveInputControl (upic::live_input::Control role,
                                          juce::Component* label, juce::Component* widget)
{
    auto& binding = liveInputControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
    const char* tip = upic::live_input::tooltip (role);
    if (widget != nullptr && tip != nullptr && *tip != '\0')
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (widget))
            tc->setTooltip (tip);
}

void MainComponent::bindPhaseModulationControl (upic::phase_modulation::Control role,
                                                juce::Component* label, juce::Component* widget)
{
    auto& binding = phaseModulationControls[(size_t) role];
    binding.label = label;
    binding.control = widget;
    // the PM panel's controls have no tooltips today; the edge says so with
    // an empty string, and the binding leaves the widget alone
}

void MainComponent::buildSieveControls()
{
    // R5.7: the sieve panel's own edge (Source/SievePanel.h) says which
    // controls the panel holds, what its remainder list looks like as text
    // and what every control says about itself. The app binds the roles to
    // its widgets here, and the layout asks the edge what to draw.
    namespace sp = upic::sieve_panel;

    // --- sieve quantizer (with the preset row) ---
    addAndMakeVisible(sieveBtn); addAndMakeVisible(sieveMEdit); addAndMakeVisible(sieveREdit);
    sieveMEdit.setName("sieveMEdit");
    sieveREdit.setName("sieveREdit");
    sieveBtn.setName("sieveBtn");
    sieveMEdit.setTextToShowWhenEmpty("m=12", juce::Colour(upic::text_theme::look().placeholder));
    sieveREdit.setTextToShowWhenEmpty("0,7", juce::Colour(upic::text_theme::look().placeholder));
    sieveMEdit.setFont (upic::type_theme::font (upic::type_theme::look().body));
    sieveREdit.setFont (upic::type_theme::font (upic::type_theme::look().body));
    sieveMEdit.setText("12");
    sieveREdit.setText("0");
    sieveMEdit.onTextChange = [this]{ pushSieve(); };
    sieveREdit.onTextChange = [this]{ pushSieve(); };
    sieveBtn.onClick = [this]{ pushSieve(); };

    // v1.33: the sieve row says what each control does. The stickiness in
    // particular was a mystery: it is the global knob that says how
    // strongly the drawing is pulled toward whatever magnet is active.
    // v1.33.2: the zones no longer follow it blindly - each zone carries
    // its own stick (the zone menu sets it) and only follows the global
    // value until one is chosen.
    //
    // R5.7: the wording is the panel's own - it lives in the edge.
    sieveBtn.setTooltip (sp::tooltip (sp::Control::On));
    // P6: a parameter switch - the tick box. The caption ("Sieve") matches
    // the icon table, and that no longer decides the indicator. The role
    // is declared after the edge's wording, so that wording stays the
    // tooltip's tail and the state statement goes in front of it.
    upic::buttonIcons::declareToggleRole (sieveBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the arc's own sieve filters it", "the arc plays unfiltered");
    sieveMEdit.setTooltip (sp::tooltip (sp::Control::Modulus));
    sieveREdit.setTooltip (sp::tooltip (sp::Control::Remainders));

    // --- v1.2 magnetic-sieve row: preset library, stickiness, time grid ---
    addAndMakeVisible(sievePresetBox); addAndMakeVisible(stickSlider);
    addAndMakeVisible(gridBox);
    addAndMakeVisible(stickLab); addAndMakeVisible(gridLab);
    addAndMakeVisible(sieveMLab); addAndMakeVisible(sieveRLab);
    sieveMLab.setName("sieveMLab"); sieveRLab.setName("sieveRLab");
    sievePresetBox.setName("sievePresetBox");
    stickSlider.setName("stickSlider");
    gridBox.setName("gridBox");
    sievePresetBox.setTooltip (sp::tooltip (sp::Control::Preset));
    stickSlider.setTooltip (sp::tooltip (sp::Control::Stickiness));
    gridBox.setTooltip (sp::tooltip (sp::Control::TimeGrid));

    // the roles meet the app's widgets here
    bindSieveControl (sp::Control::On, nullptr, &sieveBtn);
    bindSieveControl (sp::Control::Modulus, &sieveMLab, &sieveMEdit);
    bindSieveControl (sp::Control::Remainders, &sieveRLab, &sieveREdit);
    bindSieveControl (sp::Control::Preset, nullptr, &sievePresetBox);
    bindSieveControl (sp::Control::Stickiness, &stickLab, &stickSlider);
    bindSieveControl (sp::Control::TimeGrid, &gridLab, &gridBox);

    sievePresetBox.setTextWhenNothingSelected("Sieve preset");
    {
        auto presets = upic::sievePresets();
        for (int i = 0; i < (int) presets.size(); ++i)
            sievePresetBox.addItem(presets[(size_t) i].name, i + 1);
    }
    sievePresetBox.onChange = [this]{
        const int idx = sievePresetBox.getSelectedId() - 1;
        const auto presets = upic::sievePresets();
        if (idx < 0 || idx >= (int) presets.size()) return;
        const auto& pr = presets[(size_t) idx];
        sieveMEdit.setText(juce::String(pr.m));
        // R5.7: the remainder list's text format is the panel's own.
        sieveREdit.setText(juce::String (upic::sieve_panel::formatRemainders (pr.remainders)));
        sieveBtn.setToggleState (true, juce::dontSendNotification);
        pushSieve();
        flash("Sieve preset: " + pr.name);
        sievePresetBox.setSelectedId(0, juce::dontSendNotification); // back to placeholder
    };

    stickSlider.setRange(0.0, 1.0, 0.05);
    stickSlider.setValue(1.0, juce::dontSendNotification);
    stickSlider.onValueChange = [this]{
        stickiness = stickSlider.getValue();
        score.setStickiness(stickiness);
    };

    // R5.7: the time grid's divisions are ONE list - the dropdown offers
    // them, the command reads them and the loader puts the page's grid back
    // on the right one.
    gridBox.setTextWhenNothingSelected("Time grid");
    for (size_t i = 0; i < sp::timeGridDivisions().size(); ++i)
        gridBox.addItem (sp::timeGridDivisions()[i].label, (int) i + 1);
    gridBox.setSelectedId(1, juce::dontSendNotification);
    gridBox.onChange = [this]{
        const auto& divisions = upic::sieve_panel::timeGridDivisions();
        const int i = juce::jlimit (0, (int) divisions.size() - 1,
                                    gridBox.getSelectedId() - 1);
        timeGrid = divisions[(size_t) i].value;
        score.setTimeGrid(timeGrid);
    };
}

// The tools card's generator and the sidebar's keyboard help. Neither is the
// sieve's: the generator draws arcs and the hint says what the keyboard does.
//
// R5.7: they leave the sieve's builder, which now holds the sieve and the
// global magnets only.
void MainComponent::buildToolsControls()
{
    // M37: the drawing tools are their own card in the first toolbar band,
    // as direct buttons (the old Tool dropdown is removed from the UI).
    {
        static const char* const names[12] = {
            "Draw", "Line", "Sine", "Select", "Erase", "Zone",
            "Polyline", "Shape", "Cut/Join", "Stamp", "Measure", "Points"
        };
        for (int i = 0; i < 12; ++i)
        {
            auto& b = drawToolBtns[(size_t) i];
            b.setName ("drawToolBtn" + juce::String (i));
            b.setButtonText (names[i]);
            b.setTooltip (juce::String ("Drawing tool: ") + names[i]);
            b.setClickingTogglesState (true);
            b.setRadioGroupId (0x4450);
            b.onClick = [this, i] { setDrawingTool (i); };
            addAndMakeVisible (b);
        }
        updateToolButtons();
    }

    addAndMakeVisible(genBox);
    genBox.setName("genBox");
    genBox.setTooltip ("Procedural arc generators.");
    genBox.setTextWhenNothingSelected("Procedural arc generator");
    genBox.addItem("Stochastic arborescence", 1);
    genBox.addItem("Convergent arborescence", 2);
    genBox.addItem("Echelon (Bourbaki)", 3);
    genBox.addItem("Ordinal spine + branches", 4);
#if GUERRERO_INTEGRATION
    genBox.addItem("Guerrero: envelope + seed", 5);
#endif
    genBox.onChange = [this]{
        const int id = genBox.getSelectedId();
        if (id >= 1 && id <= 5)
        {
            // W7: the toolbar dropdown launches the generator sidebar at the
            // chosen generator; the preview is drawn as a ghost until Apply.
#if GUERRERO_INTEGRATION
            showGeneratorSidebar (id - 1);
#else
            runGenerator (id - 1);
#endif
            genBox.setSelectedId (0, juce::dontSendNotification);
            return;
        }
        genBox.setSelectedId(0, juce::dontSendNotification);
    };

    // D2: the Shape tool's options live in a compact card (the Tool options
    // popup), not in the strip. The button opens or closes it.
    addAndMakeVisible (toolOptionsBtn);
    toolOptionsBtn.setName ("toolOptionsBtn");
    toolOptionsBtn.setTooltip ("Drawing tool options: shape, symmetry and stamp settings");
    toolOptionsBtn.onClick = [this]
    {
        if (toolOptionsPopup.isVisible()) closeToolOptions();
        else showToolOptions();
    };

    // NOTE: keep UI string literals ASCII-only: juce::String(const char*) is an
    // ASCII conversion, and non-ASCII bytes trip a Debug-build assertion
    // (juce_String.cpp) and render as mojibake in Release.
    //
    // v1.33.3: the hints live in their own sidebar now, one item per line.
    addAndMakeVisible(kbdHintLab);
    kbdHintLab.setName("kbdHintLab");
    kbdHintLab.setText("Wheel: pan pitch\n"
                       "Alt+wheel: zoom pitch\n"
                       "Ctrl+wheel: zoom time\n"
                       "Shift+wheel: pan time\n"
                       "Arrows: nudge selection\n"
                       "Shift+arrow: grid step / octave\n"
                       "Ctrl+A: select all\n"
                       "Ctrl+D: duplicate\n"
                       "Del: delete\n"
                       "Space: play / stop\n"
                       "R-click: arc menu\n"
                       "centre line: scrub playhead"
                       + juce::String(juce::Desktop::getInstance().getMainMouseSource().isTouch()
                            ? "\nTouch: 1 finger draws\n"
                              "pinch / 2-finger drag: zoom / pan\n"
                              "long-press: menu"
                            : ""),
                       juce::dontSendNotification);
    kbdHintLab.setFont (upic::type_theme::font (upic::type_theme::look().hint));
    kbdHintLab.setJustificationType(juce::Justification::topLeft);
    kbdHintLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().dim));
}

// The keyboard door lives in MainComponentLayout.cpp's keyPressed: Space is
// the transport's play/stop and Escape leaves a focus view, and one override
// owns both.

// v1.32: the discrete frequency space - the UPIC's "discrete/non-discrete"
// function. The frequency space could be the continuum (a diagonal line is
// a glissando) or discrete, with equal temperaments of 1..99 divisions per
// octave: "the same diagonal arc would then sound like discrete steps in a
// defined temperament" (Robindoré, in "From Xenakis's UPIC to Graphic
// Notation Today", Hatje Cantz 2024).
//
// The sieve (the row below) snaps the DRAWN points; this steps the SOUND:
// the curve on the canvas stays smooth, but the pitch that plays moves
// through the temperament, so the glissando is heard as a staircase.
void MainComponent::buildStepControls()
{
    addAndMakeVisible(stepBtn); addAndMakeVisible(stepDivSlider);
    addAndMakeVisible(stepDivLab);
    stepBtn.setName("stepBtn");
    stepDivSlider.setName("stepDivSlider");
    stepBtn.setTooltip ("The UPIC's discrete frequency space: the arc's pitch\n"
                        "is moved through a temperament of equal divisions\n"
                        "per octave, so a glissando is heard as a staircase\n"
                        "of discrete steps. Off = the continuum.");
    // P6: a parameter switch - the tick box. The role is declared after
    // the explanation, so that explanation stays the tooltip's tail.
    upic::buttonIcons::declareToggleRole (stepBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the pitch moves in fixed steps", "the pitch moves continuously");
    stepDivSlider.setRange (1.0, 99.0, 1.0);
    stepDivSlider.setValue (12.0, juce::dontSendNotification);
    stepDivSlider.setTooltip ("Equal divisions per octave: 12 is the\n"
                              "chromatic scale, 19 and 31 the tempered\n"
                              "ones, 7 the diatonic one.");
    stepDivLab.setTooltip ("Equal divisions per octave.");
    stepBtn.onClick = [this]{
        runEdit ("Step the pitch", [this]{ applyStepToSelection(); });
        flash (stepBtn.getToggleState()
                 ? juce::String ("Stepped: ") + juce::String ((int) stepDivSlider.getValue())
                   + " divisions per octave"
                 : juce::String ("The continuum: the pitch glides again"));
    };
    stepDivSlider.onValueChange = [this]{
        runEdit ("Step divisions", [this]{ applyStepToSelection(); });
    };
    stepDivSlider.onDragStart = [this]{ beginEdit ("Step divisions"); };
    stepDivSlider.onDragEnd = [this]{ endEdit(); };
}

// The controls edit the selected arcs, like the other live editors.
void MainComponent::applyStepToSelection()
{
    const int divs = stepBtn.getToggleState()
                       ? juce::jlimit (1, 99, (int) stepDivSlider.getValue()) : 0;
    const auto ids = score.getSelectedArcs();
    if (! ids.empty())
    {
        {
            const juce::ScopedLock l(dataLock);
            for (auto& a : curPage().arcs)
                if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                    a.stepDivisions = divs;
        }
        // U7d: the order U7b found, with the stamp U7c's. The temperament is
        // applied per render inside arcPitch (Source/UpicEngine.cpp:145-146,
        // :165-166), so a new division count is in force on the next block
        // whether or not the engine restarts - and this handler runs on every
        // tick of stepDivSlider's drag (:517-521), where a reset is a dropout
        // on a knob the ear is holding.
        markModelChanged();
        publishModelSnapshot (true);
        score.repaint();
    }
    // a new arc is born with the frequency space on show, even when there
    // was no selection to edit
    score.setCurrentStep (divs);
    // the divisions only mean something when the arc is stepped
    stepDivSlider.setEnabled (divs > 0);
}

// v1.33: the frequency spaces - the UPIC's four frequency tables. "A
// composer could choose to operate within up to four different
// simultaneous tables or grids that could be superimposed on each page.
// These grids were invisible to the eye, however, and accessed by
// assigning one of four tables to whatever arc was being drawn, the same
// way as one would assign the waveform or envelope to it." (Robindoré)
//
// So: the PAGE owns the four spaces, and an arc names the one it is
// played in. A space is a range of the frequency axis - the position on
// the page's vertical axis is mapped into it, so the same drawing can be
// heard in another register, with its intervals scaled.
void MainComponent::buildFrequencyControls()
{
    // R5.7: the frequency inspector's own edge (Source/FrequencyInspector.h)
    // says which controls the inspector holds and what every control says
    // about itself. The app binds the roles to its widgets here, and the
    // layout asks the edge what to draw.
    namespace fi = upic::frequency_inspector;

    // ---- the page's ambitus: the interval its vertical axis covers ----
    addAndMakeVisible(ambitusBox); addAndMakeVisible(ambitusLab);
    ambitusBox.setName("ambitusBox");
    ambitusBox.setTooltip (fi::tooltip (fi::Control::Ambitus));
    {
        const auto& presets = upic::ambitusPresets();
        for (int i = 0; i < (int) presets.size(); ++i)
            ambitusBox.addItem (juce::String (presets[(size_t) i].name), i + 1);
        // "Custom" is the page's own interval - the dropdown cannot set it
        ambitusBox.addItem ("Custom", fi::ambitusCustomItemId ((int) presets.size()));
    }
    // U7f: a builder choosing the box's starting item is not the user choosing
    // it. setSelectedId notifies asynchronously by default (juce_ComboBox.h:209-210)
    // and the handler is attached on the line after the write, so the posted change
    // landed on it at the first pump: six undo steps and a lit unsaved flag before
    // the first edit, four of them restating values the page already held.
    ambitusBox.setSelectedId (1, juce::dontSendNotification);
    ambitusBox.onChange = [this]{ pushAmbitus(); };

    // ---- the page's acceleration: a tempo sweep across the page ----
    addAndMakeVisible(warpSlider); addAndMakeVisible(warpLab);
    warpSlider.setName("warpSlider");
    warpSlider.setRange (fi::kMinWarp, fi::kMaxWarp, fi::kWarpInterval);
    warpSlider.setValue (0.0, juce::dontSendNotification);
    warpSlider.setNumDecimalPlacesToDisplay (2);
    warpSlider.setTooltip (fi::tooltip (fi::Control::Warp));
    warpLab.setTooltip (fi::labelTooltip (fi::Control::Warp));
    warpSlider.onValueChange = [this]{ pushWarp(); };
    warpSlider.onDragStart = [this]{ beginEdit ("Page acceleration"); };
    warpSlider.onDragEnd = [this]{ endEdit(); };

    // ---- the page's grains (U9): the UPIC's pg and ag ----
    // Both knobs count steps, and their lowest stop (0) is "continuous" - the
    // state every piece written before the grain existed is in.
    addAndMakeVisible(pitchGrainKnob); addAndMakeVisible(pitchGrainLab);
    pitchGrainKnob.setName("pitchGrainKnob");
    pitchGrainKnob.setRange (0, fi::maxGrainSteps(), 1);
    pitchGrainKnob.setValue (0.0, juce::dontSendNotification);
    pitchGrainKnob.setTooltip (fi::tooltip (fi::Control::PitchGrain));
    pitchGrainLab.setTooltip (fi::labelTooltip (fi::Control::PitchGrain));
    pitchGrainKnob.onValueChange = [this]{ pushPageGrain(); };
    pitchGrainKnob.onDragStart = [this]{ beginEdit ("Page grain"); };
    pitchGrainKnob.onDragEnd = [this]{ endEdit(); };

    addAndMakeVisible(ampGrainKnob); addAndMakeVisible(ampGrainLab);
    ampGrainKnob.setName("ampGrainKnob");
    ampGrainKnob.setRange (0, fi::maxGrainSteps(), 1);
    ampGrainKnob.setValue (0.0, juce::dontSendNotification);
    ampGrainKnob.setTooltip (fi::tooltip (fi::Control::AmpGrain));
    ampGrainLab.setTooltip (fi::labelTooltip (fi::Control::AmpGrain));
    ampGrainKnob.onValueChange = [this]{ pushPageGrain(); };
    ampGrainKnob.onDragStart = [this]{ beginEdit ("Page grain"); };
    ampGrainKnob.onDragEnd = [this]{ endEdit(); };

    // ---- the page's four frequency spaces ----
    addAndMakeVisible(spaceBox); addAndMakeVisible(spaceLab);
    spaceBox.setName("spaceBox");
    spaceBox.setTooltip (fi::tooltip (fi::Control::Space));
    for (int i = 0; i < fi::kSpaceCount; ++i)
    {
        addAndMakeVisible(spaceDefBox[i]); addAndMakeVisible(spaceDefLab[i]);
        spaceDefBox[i].setName ("spaceDefBox" + juce::String (i));
        spaceDefLab[i].setName ("spaceDefLab" + juce::String (i));
        spaceDefLab[i].setJustificationType (juce::Justification::centredRight);
        spaceDefLab[i].setFont (upic::type_theme::font (upic::type_theme::look().section));
        spaceDefLab[i].setText ("Space " + juce::String (i + 1), juce::dontSendNotification);
        spaceDefLab[i].setTooltip (fi::labelTooltip (
            (fi::Control) ((int) fi::Control::SpaceDef1 + i)));
        const auto& presets = upic::freqSpacePresets();
        for (int p = 0; p < (int) presets.size(); ++p)
            spaceDefBox[i].addItem (juce::String (presets[(size_t) p].name), p + 1);
        spaceDefBox[i].setSelectedId (1, juce::dontSendNotification);
        spaceDefBox[i].onChange = [this]{ pushSpaceDefs(); };
    }

    // the roles meet the app's widgets here
    bindFrequencyControl (fi::Control::Space, &spaceLab, &spaceBox);
    bindFrequencyControl (fi::Control::Ambitus, &ambitusLab, &ambitusBox);
    bindFrequencyControl (fi::Control::Warp, &warpLab, &warpSlider);
    // U9: the grains are the frequency inspector's cells too - the layout asks
    // the description what to draw, so an unbound cell would place a hole.
    bindFrequencyControl (fi::Control::PitchGrain, &pitchGrainLab, &pitchGrainKnob);
    bindFrequencyControl (fi::Control::AmpGrain, &ampGrainLab, &ampGrainKnob);
    for (int i = 0; i < fi::kSpaceCount; ++i)
        bindFrequencyControl ((fi::Control) ((int) fi::Control::SpaceDef1 + i),
                              &spaceDefLab[i], &spaceDefBox[i]);

    spaceBox.onChange = [this]{
        if (refreshingControls) return; // a refresh is not a command
        applySpaceToSelection();
        // R5.7: the page has four spaces - the edge says how many.
        const int s = juce::jlimit (0, upic::frequency_inspector::kSpaceCount - 1,
                                    spaceBox.getSelectedId() - 1);
        flash ("Space " + juce::String (s + 1) + ": "
               + upic::freqSpacePresets()[(size_t) curPage().spaces[(size_t) s]].name);
    };

    // WP1: draw the conversion table of the space on show. The button edits
    // the space the arc's combo points at, so "pick space 2, press Table"
    // is the whole gesture.
    addAndMakeVisible (spaceTableBtn);
    spaceTableBtn.setName ("spaceTableBtn");
    spaceTableBtn.setTooltip (fi::tooltip (fi::Control::Table));
    bindFrequencyControl (fi::Control::Table, nullptr, &spaceTableBtn);
    spaceTableBtn.onClick = [this]{
        showFreqTableEditor (juce::jlimit (0, upic::frequency_inspector::kSpaceCount - 1,
                                           spaceBox.getSelectedId() - 1));
    };

    freqTableEd.setName ("freqTableEd");
    addChildComponent (freqTableEd);
    freqTableEd.onClose = [this]{ closeFreqTableEditor(); };

    // WP7: the frequency table's source-aware library bridge. The model
    // command is wrapped in exactly one undo transaction.
    freqTableEd.library.onPublish = [this] { return libraryPublishFreqTable(); };
    freqTableEd.library.onImport = [this]
    {
        beginEdit ("Import the frequency table");
        const bool ok = libraryImportFreqTable();
        endEdit();
        return ok;
    };
    freqTableEd.library.onReveal = [this] { return libraryRevealFreqTable(); };
    freqTableEd.library.onSourceChanged = [this] (LibraryManager::Source source)
    {
        if (source == LibraryManager::Source::User)
            refreshUserLibraryBoxes (upic::UserAssetKind::FreqTable);
        else
            refreshLibraryBoxes();
    };
    freqTableEd.library.onSelectedId = [] (int) {};

    // WP2: the amplitude conversion tables.
    addAndMakeVisible (ampTableLab);
    addAndMakeVisible (ampTableBox);
    addAndMakeVisible (ampTableBtn);
    ampTableLab.setName ("ampTableLab");
    ampTableBox.setName ("ampTableBox");
    ampTableBtn.setName ("ampTableBtn");
    ampTableLab.setJustificationType (juce::Justification::centredRight);
    ampTableLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    ampTableBox.setTooltip ("The amplitude conversion table this arc plays through.\n"
                            "Envelopes set the shape; the table maps it to gain.");
    ampTableBtn.setTooltip ("The amplitude table bank: draw, duplicate, rename,\n"
                            "delete and assign tables");
    ampTableBox.onChange = [this]{
        if (refreshingControls) return; // a refresh is not a command
        const int item = ampTableBox.getSelectedId();
        if (item <= 1) { document.selection().ampTable = -1; applyAmpTableToSelection (-1); return; }
        const int idx = juce::jlimit (0, (int) ampTables.size() - 1, item - 2);
        if (idx < 0 || idx >= (int) ampTables.size()) return;
        document.selection().ampTable = ampTables[(size_t) idx].id;
        applyAmpTableToSelection (document.selection().ampTable);
    };
    ampTableBtn.onClick = [this]{ showAmpTableEditor(); };
    refreshAmpTableBox();
    addChildComponent (ampTableEd);
    ampTableEd.onClose = [this]{ closeAmpTableEditor(); };

    // WP7: the panel's own New/Dup/Rename/Delete commands stay in the
    // panel. The shared manager is only the Piece/User bridge.
    ampTableEd.library.onPublish = [this] { return libraryPublishAmpTable(); };
    ampTableEd.library.onImport = [this]
    {
        beginEdit ("Import the amplitude table");
        const bool ok = libraryImportAmpTable();
        endEdit();
        return ok;
    };
    ampTableEd.library.onReveal = [this] { return libraryRevealAmpTable(); };
    ampTableEd.library.onSourceChanged = [this] (LibraryManager::Source source)
    {
        if (source == LibraryManager::Source::User)
            refreshUserLibraryBoxes (upic::UserAssetKind::AmpTable);
        else
            refreshLibraryBoxes();
    };
    ampTableEd.library.onSelectedId = [this] (int id)
    {
        document.selection().ampTable = id;
        refreshAmpTableEditor();
        refreshAmpTableBox();
    };

    // WP3: the arc-group panel.
    addAndMakeVisible (groupBtn);
    groupBtn.setName ("groupBtn");
    groupBtn.setTooltip ("Groups: named sets of arcs with shared mute, solo,\n"
                        "gain, transpose and timbre overrides");
    groupBtn.onClick = [this]{ showGroupPanel(); };
    addChildComponent (groupPanel);
    groupPanel.onClose = [this]{ closeGroupPanel(); };

    // WP4: the performance sequences.
    //
    // R5.8: the sequence transport's own edge (Source/SequenceTransport.h)
    // says what the card holds, what its switches say and what a Record or
    // Play press means. The app binds the roles to its widgets here, and the
    // layout asks the edge what to draw.
    namespace st = upic::sequence_transport;
    addAndMakeVisible (seqLab);
    addAndMakeVisible (seqBox);
    for (auto* b : { &seqRecBtn, &seqPlayBtn, &seqLoopBtn, &seqEditBtn })
        addAndMakeVisible (b);
    seqLab.setName ("seqLab");
    seqLab.setJustificationType (juce::Justification::centredRight);
    seqLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    seqBox.setName ("seqBox");
    seqRecBtn.setName ("seqRecBtn");   seqPlayBtn.setName ("seqPlayBtn");
    seqLoopBtn.setName ("seqLoopBtn"); seqEditBtn.setName ("seqEditBtn");
    seqLoopBtn.setClickingTogglesState (true);
    seqBox.setTooltip (st::tooltip (st::Control::Sequence));
    seqRecBtn.setTooltip (st::tooltip (st::Control::Record));
    seqPlayBtn.setTooltip (st::tooltip (st::Control::Play));
    seqLoopBtn.setTooltip (st::tooltip (st::Control::Loop));
    seqEditBtn.setTooltip (st::tooltip (st::Control::Open));
    seqBox.onChange = [this]
    {
        if (refreshingControls) return; // a refresh is not a command
        const int i = seqBox.getSelectedId() - 1;
        if (i >= 0 && i < (int) sequences.size()) document.selection().sequence = sequences[(size_t) i].id;
        refreshSequencePanel();
    };
    seqRecBtn.onClick = [this]{ toggleSequenceRecording(); };
    seqPlayBtn.onClick = [this]{ toggleSequencePlayback(); };
    seqLoopBtn.onClick = [this]{ toggleSequenceLoop(); };
    seqEditBtn.onClick = [this]{ showSequencePanel(); };

    // the roles meet the app's widgets here
    bindSequenceControl (st::Control::Sequence, &seqLab, &seqBox);
    bindSequenceControl (st::Control::Record, nullptr, &seqRecBtn);
    bindSequenceControl (st::Control::Play, nullptr, &seqPlayBtn);
    bindSequenceControl (st::Control::Loop, nullptr, &seqLoopBtn);
    bindSequenceControl (st::Control::Open, nullptr, &seqEditBtn);

    addChildComponent (seqPanel);
    seqPanel.onClose = [this]{ closeSequencePanel(); };

    // WP8: the performance view.
    addAndMakeVisible (perfBtn);
    perfBtn.setName ("perfBtn");
    perfBtn.setTooltip ("The performance view: the page, the groups, the\n"
                        "transport switches and the playhead's path");
    perfBtn.onClick = [this]{ showPerformanceView(); };
    addChildComponent (perfView);
    perfView.onClose = [this]{ closePerformanceView(); };

    // WP7: the panel's own recorder and editing commands stay in the panel.
    // The shared manager is only the Piece/User bridge.
    seqPanel.library.onPublish = [this] { return libraryPublishSequence(); };
    seqPanel.library.onImport = [this]
    {
        beginEdit ("Import the performance sequence");
        const bool ok = libraryImportSequence();
        endEdit();
        return ok;
    };
    seqPanel.library.onReveal = [this] { return libraryRevealSequence(); };
    seqPanel.library.onSourceChanged = [this] (LibraryManager::Source source)
    {
        if (source == LibraryManager::Source::User)
            refreshUserLibraryBoxes (upic::UserAssetKind::Sequence);
        else
            refreshLibraryBoxes();
    };
    seqPanel.library.onSelectedId = [this] (int id)
    {
        document.selection().sequence = id;
        refreshSequencePanel();
    };
    refreshSequencePanel();


    // WP5: the independent modulating arc.
    addAndMakeVisible (arcModLab);
    addAndMakeVisible (arcModBox);
    addAndMakeVisible (arcModTgtLab);
    addAndMakeVisible (arcModTgtBox);
    addAndMakeVisible (arcModDepthLab);
    addAndMakeVisible (arcModSlider);
    arcModLab.setName ("arcModLab");   arcModTgtLab.setName ("arcModTgtLab");
    arcModDepthLab.setName ("arcModDepthLab");
    arcModBox.setName ("arcModBox");   arcModTgtBox.setName ("arcModTgtBox");
    arcModSlider.setName ("arcModSlider");
    for (auto* l : { &arcModLab, &arcModTgtLab, &arcModDepthLab })
    {
        l->setJustificationType (juce::Justification::centredRight);
        l->setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    }
    // R5.9: the modulation card's own edge (Source/ModulationControls.h)
    // says which controls the card holds, what every control says about
    // itself, what the two dropdowns offer and how the depth is scaled. The
    // app binds the roles to its widgets here.
    namespace mc = upic::modulation_controls;

    arcModBox.setTooltip (mc::tooltip (mc::Control::Modulator));
    arcModTgtBox.setTooltip (mc::tooltip (mc::Control::Target));
    arcModSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    arcModSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
    arcModSlider.setRange (mc::kMinDepth, mc::kMaxDepth, mc::kDepthInterval);
    arcModSlider.setTooltip (mc::tooltip (mc::Control::Depth));
    arcModTgtBox.addItem (mc::targetName (mc::kPitchTarget),
                          mc::itemIdForTarget (mc::kPitchTarget));
    arcModTgtBox.addItem (mc::targetName (mc::kAmpTarget),
                          mc::itemIdForTarget (mc::kAmpTarget));
    bindModulationControl (mc::Control::Modulator, &arcModLab, &arcModBox);
    bindModulationControl (mc::Control::Target, &arcModTgtLab, &arcModTgtBox);
    bindModulationControl (mc::Control::Depth, &arcModDepthLab, &arcModSlider);
    arcModBox.onChange = [this]
    {
        if (refreshingControls) return; // a refresh is not a command
        applyModulationControls();
    };
    arcModTgtBox.onChange = [this]
    {
        if (refreshingControls) return; // a refresh is not a command
        applyModulationControls();
    };
    arcModSlider.onDragStart = [this]
    {
        if (! modLevelsEditing) { beginEdit ("Modulation depth"); modLevelsEditing = true; }
    };
    arcModSlider.onValueChange = [this]
    {
        if (refreshingControls) return; // a refresh is not a command
        if (upic::modulation_controls::isNoneItem (arcModBox.getSelectedId())) return;
        const bool standalone = ! modLevelsEditing;
        if (standalone) beginEdit ("Modulation depth");
        { const juce::ScopedLock l (dataLock);
          for (auto& a : curPage().arcs)
              if (std::find (score.getSelectedArcs().begin(), score.getSelectedArcs().end(), a.id)
                  != score.getSelectedArcs().end())
                  a.modArcDepth = arcModSlider.getValue(); }
        markModelChanged();
        if (standalone) endEdit();
        publishModelSnapshot();
    };
    arcModSlider.onDragEnd = [this]
    {
        if (modLevelsEditing) { modLevelsEditing = false; endEdit(); }
    };
    refreshModBox();


    // --- WP6.4: the mixer UI ---
    // NOTE FOR WP7: this block only adds the Ch combo / Mix button. WP7's
    // library and extraction controls belong in their own marked block so a
    // parallel merge keeps both toolbars intact.
    addAndMakeVisible (channelLab);
    addAndMakeVisible (channelBox);
    addAndMakeVisible (channelBtn);
    channelLab.setName ("channelLab");
    channelBox.setName ("channelBox");
    channelBtn.setName ("channelBtn");
    channelLab.setJustificationType (juce::Justification::centredRight);
    channelLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));

    // R5.9: the channel card's own edge (Source/ChannelControls.h) says
    // which controls the card holds, what every control says about itself
    // and how the channel list's items are numbered. The app binds the roles
    // to its widgets here.
    namespace cc = upic::channel_controls;

    channelBox.setTooltip (cc::tooltip (cc::Control::Channel));
    channelBtn.setTooltip (cc::tooltip (cc::Control::Open));
    channelBtn.setButtonText (cc::openButtonText());
    bindChannelControl (cc::Control::Channel, &channelLab, &channelBox);
    bindChannelControl (cc::Control::Open, nullptr, &channelBtn);
    channelBtn.onClick = [this]{ showChannelPanel(); };
    refreshChannelBox();
    channelBox.onChange = [this]
    {
        if (! channelBoxReady || channelBoxRefreshing || refreshingControls) return;
        const int item = channelBox.getSelectedId();
        if (upic::channel_controls::isMainItem (item)) { setChannelOnSelection (0); return; }
        const int idx2 = juce::jlimit (0, (int) channels.size() - 1,
                                       upic::channel_controls::channelIndexForItemId (item));
        if (idx2 >= 0 && idx2 < (int) channels.size())
            setChannelOnSelection (channels[(size_t) idx2].id);
    };
    channelBoxReady = true;
    // --- end WP6.4 ---
}

// The page's four spaces -> the model.
void MainComponent::pushSpaceDefs()
{
    // R5.7: the page has four frequency spaces - the edge says how many,
    // and the page's four tables are named by it.
    namespace fi = upic::frequency_inspector;

    runEdit ("Frequency space", [this]{
        {
            const juce::ScopedLock l(dataLock);
            auto& pg = curPage();
            for (int i = 0; i < fi::kSpaceCount; ++i)
                pg.spaces[(size_t) i] = juce::jlimit (0,
                    (int) upic::freqSpacePresets().size() - 1,
                    spaceDefBox[i].getSelectedId() - 1);
        }
        // U7d: marked first, and continuous. The space an arc is played in is
        // resolved per arc per render - page.spaceMap (arc.space, lut) at
        // Source/UpicEngine.cpp:380 - and a drawn table's LUT is rebuilt on
        // every publication (MainComponentAudio.cpp:208-221), so the continuous
        // stamp cannot strand a stale table. The box is one decision, like the
        // ambitus it sits beside.
        markModelChanged();
        publishModelSnapshot (true);
    });
    refreshSpaceBox();
    score.repaint();
    // say what changed, and whether anything is in that space - a space
    // with no arcs in it changes nothing you can hear
    int which = -1;
    for (int i = 0; i < fi::kSpaceCount; ++i)
        if (spaceDefBox[i].getSelectedId() != 1) { which = i; break; }
    if (which >= 0)
    {
        int n = 0;
        for (auto& a : curPage().arcs) if (a.space == which) ++n;
        flash ("Space " + juce::String (which + 1) + ": "
               + upic::freqSpacePresets()[(size_t) curPage().spaces[(size_t) which]].name
               + (n > 0 ? " - " + juce::String (n) + " arcs in it"
                        : " - no arcs in it yet (put one there with Space)"));
    }
}

// WP1: the drawn frequency-table editor. It edits one page space; every
// commit is one undo transaction and republishes the snapshot so the change
// is audible immediately.
bool MainComponent::freqTableDestinationIsValid() const
{
    const juce::ScopedLock l (dataLock);
    return freqTablePage >= 0 && freqTablePage < (int) pages.size()
        && freqTableSpace >= 0 && freqTableSpace < (int) pages[(size_t) freqTablePage].spaceDefs.size();
}

void MainComponent::invalidateFreqTableDestination()
{
    // The editor belongs to the piece that owned the captured page/space.
    // Closing it on a model replacement prevents a stale callback from
    // indexing a different piece (and keeps undo/redo safe as well).
    freqTableEd.setVisible (false);
    freqTablePage = -1;
    freqTableSpace = -1;
}

void MainComponent::showFreqTableEditor (int space)
{
    // WP7: the destination is captured when the editor opens. A later page
    // change can never redirect an edit or a library import to another
    // page/space by accident.
    freqTablePage = juce::jlimit (0, juce::jmax (0, (int) pages.size() - 1),
                                  currentPage);
    freqTableSpace = juce::jlimit (0, 3, space);
    upic::FreqSpaceDef def;
    double lo = upic::kDefaultPitchLo, hi = upic::kDefaultPitchHi;
    {
        const juce::ScopedLock l (dataLock);
        const auto& pg = pages[(size_t) freqTablePage];
        def = pg.spaceDefs[(size_t) freqTableSpace];
        lo = pg.pitchLo;
        hi = pg.pitchHi;
    }

    freqTableEd.onCommitCurve = [this] (const std::vector<upic::TablePoint>& pts)
    {
        if (! freqTableDestinationIsValid())
        {
            flash ("The frequency-table destination is no longer part of this piece");
            return;
        }
        beginEdit ("Draw the frequency table");
        {
            const juce::ScopedLock l (dataLock);
            auto& d = pages[(size_t) freqTablePage].spaceDefs[(size_t) freqTableSpace];
            d.points = pts;
            d.editable = pts.size() >= 2;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshSpaceBox();
        score.repaint();
        flash ("Space " + juce::String (freqTableSpace + 1) + ": the table is drawn");
    };

    freqTableEd.onCommitFlags = [this] (bool inverted, bool stepped, int divisions)
    {
        if (! freqTableDestinationIsValid())
        {
            flash ("The frequency-table destination is no longer part of this piece");
            return;
        }
        beginEdit ("Edit the frequency table");
        {
            const juce::ScopedLock l (dataLock);
            auto& d = pages[(size_t) freqTablePage].spaceDefs[(size_t) freqTableSpace];
            d.inverted = inverted;
            d.stepped = stepped;
            d.stepDivisions = divisions;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        score.repaint();
    };

    freqTableEd.onReset = [this]
    {
        if (! freqTableDestinationIsValid())
        {
            flash ("The frequency-table destination is no longer part of this piece");
            return;
        }
        beginEdit ("Reset the frequency table");
        {
            const juce::ScopedLock l (dataLock);
            auto& d = pages[(size_t) freqTablePage].spaceDefs[(size_t) freqTableSpace];
            d = upic::FreqSpaceDef {};
            d.preset = pages[(size_t) freqTablePage].spaces[(size_t) freqTableSpace];
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshSpaceBox();
        score.repaint();
        flash ("Space " + juce::String (freqTableSpace + 1) + ": back to the preset");
    };

    refreshLibraryBoxes();
    if (freqTableEd.library.source() == LibraryManager::Source::User)
        refreshUserLibraryBoxes (upic::UserAssetKind::FreqTable);

    freqTableEd.open (def, lo, hi, "Frequency table - page "
                                  + juce::String (freqTablePage + 1) + ", space "
                                  + juce::String (freqTableSpace + 1));
    freqTableEd.setBounds (getLocalBounds());
    freqTableEd.toFront (true);
    raiseCollapseControls();
}

void MainComponent::closeFreqTableEditor()
{
    invalidateFreqTableDestination();
    if (isShowing()) grabKeyboardFocus();
}

//---------------- WP2: the amplitude conversion tables ----------------

int MainComponent::ampTableIndexOfId (int id) const
{
    for (int i = 0; i < (int) ampTables.size(); ++i)
        if (ampTables[(size_t) i].id == id) return i;
    return -1;
}

int MainComponent::ampTableUseCount (int id) const
{
    if (id < 0) return 0;
    int n = 0;
    for (auto& pg : pages)
        for (auto& a : pg.arcs)
            if (a.amplitudeTableId == id) ++n;
    return n;
}

void MainComponent::refreshAmpTableBox()
{
    ampTableBox.clear (juce::dontSendNotification);
    ampTableBox.addItem ("None", 1);
    for (int i = 0; i < (int) ampTables.size(); ++i)
        ampTableBox.addItem (ampTables[(size_t) i].name, i + 2);

    int cur = -1;
    const auto ids = score.getSelectedArcs();
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
            if (! ids.empty() && std::find (ids.begin(), ids.end(), a.id) != ids.end())
            { cur = a.amplitudeTableId; break; }
    }
    if (cur < 0) cur = document.selection().ampTable;
    const int idx = ampTableIndexOfId (cur);
    ampTableBox.setSelectedId (idx < 0 ? 1 : idx + 2, juce::dontSendNotification);
    document.selection().ampTable = cur;
}

void MainComponent::applyAmpTableToSelection (int id)
{
    // WP2: an id the bank does not hold is refused (a piece loaded from a
    // file without its tables, or a stale selection) - never indexed.
    const int tableIndex = ampTableIndexOfId (id);
    if (id >= 0 && tableIndex < 0)
    {
        flash ("That amplitude table is not in the bank");
        return;
    }

    const auto ids = score.getSelectedArcs();
    document.selection().ampTable = id;
    const juce::String tableName = tableIndex >= 0 ? ampTables[(size_t) tableIndex].name
                                                   : juce::String ("none");
    if (ids.empty())
    {
        flash (id < 0 ? juce::String ("Amplitude table: none")
                      : "Amplitude table: " + tableName + " (select arcs to assign it)");
        return;
    }

    beginEdit ("Assign the amplitude table");
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
            if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                a.amplitudeTableId = id;
    }
    markModelChanged();
    endEdit();
    publishModelSnapshot();
    refreshAmpTableBox();
    score.repaint();
    flash (id < 0 ? juce::String ("Amplitude table: none")
                  : "Amplitude table: " + tableName);
}

void MainComponent::refreshAmpTableEditor()
{
    std::vector<int> uses;
    for (auto& t : ampTables) uses.push_back (ampTableUseCount (t.id));
    ampTableEd.setBank (ampTables, uses, juce::jmax (0, ampTableIndexOfId (document.selection().ampTable)));
}

void MainComponent::showAmpTableEditor()
{
    std::vector<int> uses;
    for (auto& t : ampTables) uses.push_back (ampTableUseCount (t.id));
    int idx = ampTableIndexOfId (document.selection().ampTable);
    if (idx < 0 && ! ampTables.empty()) { idx = 0; document.selection().ampTable = ampTables.front().id; }

    ampTableEd.onSelectIndex = [this] (int i)
    {
        if (i < 0 || i >= (int) ampTables.size()) return;
        document.selection().ampTable = ampTables[(size_t) i].id;
        refreshAmpTableBox();
    };
    ampTableEd.onCurve = [this] (int i, const std::vector<upic::EnvPoint>& pts)
    {
        if (i < 0 || i >= (int) ampTables.size()) return;
        beginEdit ("Draw the amplitude table");
        {
            const juce::ScopedLock l (dataLock);
            ampTables[(size_t) i].points = pts;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshAmpTableEditor();
        refreshAmpTableBox();
        score.repaint();
        flash ("Amplitude table: " + ampTables[(size_t) i].name + " redrawn");
    };
    ampTableEd.onRename = [this] (int i, const juce::String& name)
    {
        if (i < 0 || i >= (int) ampTables.size() || name.isEmpty()) return;
        beginEdit ("Rename the amplitude table");
        {
            const juce::ScopedLock l (dataLock);
            ampTables[(size_t) i].name = name;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshAmpTableEditor();
        refreshAmpTableBox();
        flash ("Amplitude table: " + name);
    };
    ampTableEd.onNew = [this]
    {
        if ((int) ampTables.size() >= upic::limits::kMaxAmplitudeTables)
        { flash ("The amplitude table bank is full"); return; }
        const int nextId = upic::nextBankId (ampTables, 1);
        if (nextId < 1 || nextId > upic::limits::kMaxItemId)
        {
            flash ("The amplitude-table bank has no free id left");
            return;
        }
        beginEdit ("New amplitude table");
        {
            const juce::ScopedLock l (dataLock);
            ampTables.push_back (upic::makeAmplitudeTable (nextId,
                                                           "Table " + juce::String (nextId),
                                                           juce::Colour (0xff5aa0c8),
                                                           upic::ampLinear));
        }
        document.selection().ampTable = nextId;
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshAmpTableEditor();
        refreshAmpTableBox();
        flash ("Amplitude table: new table " + juce::String (nextId));
    };
    ampTableEd.onDuplicate = [this]
    {
        const int i = ampTableIndexOfId (document.selection().ampTable);
        if (i < 0 || (int) ampTables.size() >= upic::limits::kMaxAmplitudeTables)
        { flash ("The amplitude table bank is full"); return; }
        const int nextId = upic::nextBankId (ampTables, 1);
        if (nextId < 1 || nextId > upic::limits::kMaxItemId)
        {
            flash ("The amplitude-table bank has no free id left");
            return;
        }
        beginEdit ("Duplicate the amplitude table");
        {
            const juce::ScopedLock l (dataLock);
            auto copy = ampTables[(size_t) i];
            copy.id = nextId;
            copy.name = copy.name + " copy";
            ampTables.push_back (std::move (copy));
        }
        document.selection().ampTable = nextId;
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshAmpTableEditor();
        refreshAmpTableBox();
        flash ("Amplitude table duplicated");
    };
    ampTableEd.onDelete = [this]
    {
        const int i = ampTableIndexOfId (document.selection().ampTable);
        if (i < 0) return;
        if (ampTableUseCount (document.selection().ampTable) > 0)
        { flash ("That table is in use - assign another one first"); return; }
        beginEdit ("Delete the amplitude table");
        {
            const juce::ScopedLock l (dataLock);
            ampTables.erase (ampTables.begin() + i);
        }
        document.selection().ampTable = ampTables.empty() ? -1 : ampTables.front().id;
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshAmpTableEditor();
        refreshAmpTableBox();
        flash ("Amplitude table deleted");
    };
    ampTableEd.onAssign = [this] (int i)
    {
        if (i < 0 || i >= (int) ampTables.size()) return;
        applyAmpTableToSelection (ampTables[(size_t) i].id);
        refreshAmpTableEditor();
    };

    refreshLibraryBoxes();
    if (ampTableEd.library.source() == LibraryManager::Source::User)
        refreshUserLibraryBoxes (upic::UserAssetKind::AmpTable);

    ampTableEd.open (ampTables, uses, juce::jmax (0, idx));
    ampTableEd.setBounds (getLocalBounds());
    ampTableEd.toFront (true);
    raiseCollapseControls();
}

void MainComponent::closeAmpTableEditor()
{
    ampTableEd.setVisible (false);
    grabKeyboardFocus();
}

//---------------- WP3: the groups ----------------

int MainComponent::groupIndexOfId (int id) const
{
    for (int i = 0; i < (int) curPage().groups.size(); ++i)
        if (curPage().groups[(size_t) i].id == id) return i;
    return -1;
}

void MainComponent::refreshGroupPanel()
{
    const auto& page = curPage();
    std::vector<int> counts;
    for (auto& g : page.groups) counts.push_back ((int) g.arcIds.size());
    std::vector<GroupPanel::BankItem> waves, envs, tabs, chans;
    for (auto& w : waveforms) waves.push_back ({ w.id, w.name });
    for (auto& e : envelopes) envs.push_back ({ e.id, e.name });
    for (auto& t : ampTables) tabs.push_back ({ t.id, t.name });
    // WP6.4: the mixer channels are a bank too - the group panel can route
    // a group's arcs to one of them
    for (auto& c : channels) chans.push_back ({ c.id, c.name });
    groupPanel.setBank (page.groups, counts, waves, envs, tabs, chans,
                        juce::jmax (0, groupIndexOfId (document.selection().group)));
}

void MainComponent::showGroupPanel()
{
    // A group's colour follows its id, so the list and the future canvas
    // tint agree without another editable field.
    auto colourFor = [] (int id)
    {
        static const juce::uint32 palette[] = { 0xff5ac8fa, 0xff9a7ad0, 0xff6ac08a,
                                                0xffd0a050, 0xffd07272, 0xff50b8b8 };
        return juce::Colour (palette[(size_t) (juce::jmax (0, id - 1) % 6)]);
    };

    groupPanel.onSelectIndex = [this] (int i)
    {
        if (i >= 0 && i < (int) curPage().groups.size())
            document.selection().group = curPage().groups[(size_t) i].id;
        refreshGroupPanel();
    };
    groupPanel.onNew = [this, colourFor]
    {
        if ((int) curPage().groups.size() >= upic::limits::kMaxGroupsPerPage)
        { flash ("The page is full of groups"); return; }
        int newId = 1;
        beginEdit ("New group");
        {
            const juce::ScopedLock l (dataLock);
            auto& page = curPage();
            newId = juce::jlimit (1, upic::limits::kMaxItemId, page.nextGroupId);
            page.nextGroupId = juce::jmin (upic::limits::kMaxItemId, newId + 1);
            upic::ArcGroup g;
            g.id = newId;
            g.name = "Group " + juce::String (newId);
            g.colour = colourFor (newId);
            page.groups.push_back (g);
        }
        document.selection().group = newId;
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        flash ("Group " + juce::String (newId) + " added");
    };
    groupPanel.onDelete = [this]
    {
        const int idx = groupIndexOfId (document.selection().group);
        if (idx < 0) return;
        beginEdit ("Delete group");
        {
            const juce::ScopedLock l (dataLock);
            auto& gr = curPage().groups;
            gr.erase (gr.begin() + idx);
        }
        document.selection().group = curPage().groups.empty() ? -1 : curPage().groups.front().id;
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        score.repaint();
        flash ("Group deleted - its arcs keep their own data");
    };
    groupPanel.onRename = [this] (int i, const juce::String& name)
    {
        if (i < 0 || i >= (int) curPage().groups.size() || name.isEmpty()) return;
        beginEdit ("Rename group");
        {
            const juce::ScopedLock l (dataLock);
            curPage().groups[(size_t) i].name = name.substring (0, 64);
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        flash ("Group renamed");
    };
    groupPanel.onMuteSolo = [this] (int i, bool muted, bool solo)
    {
        editGroupMuteSolo (i, muted, solo);
    };
    groupPanel.onLevelsBegin = [this] (int)
    {
        editGroupLevelsBegin();
    };
    groupPanel.onLevels = [this] (int i, float gain, double transpose)
    {
        editGroupLevels (i, gain, transpose);
    };
    groupPanel.onLevelsEnd = [this] (int)
    {
        editGroupLevelsEnd();
    };
    groupPanel.onOverride = [this] (int i, int kind, int id)
    {
        if (i < 0 || i >= (int) curPage().groups.size()) return;
        // only ids the banks actually hold (a combo can outlive a deletion)
        if (kind == 0 && id >= 0 && ! upic::hasId (waveforms, id)) return;
        if (kind == 1 && id >= 0 && ! upic::hasId (envelopes, id)) return;
        if (kind == 2 && id >= 0 && ! upic::hasId (ampTables, id)) return;
        // WP6.4: the mixer channel the group's arcs are routed to. The id
        // has to be in the bank - a channel that was deleted leaves the
        // group on "As arc" instead of pointing at nothing.
        if (kind == 3 && id >= 0 && ! upic::hasId (channels, id)) return;
        beginEdit ("Group override");
        {
            const juce::ScopedLock l (dataLock);
            auto& g = curPage().groups[(size_t) i];
            if (kind == 0) g.waveformId = id;
            else if (kind == 1) g.envelopeId = id;
            else if (kind == 2) g.amplitudeTableId = id;
            else g.channelId = id;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        score.repaint();
        flash (id < 0 ? "Group override cleared" : "Group override set");
    };
    groupPanel.onAddSelection = [this]
    {
        const int idx = groupIndexOfId (document.selection().group);
        const auto ids = score.getSelectedArcs();
        if (idx < 0 || ids.empty()) { flash ("Select arcs first"); return; }
        beginEdit ("Add arcs to the group");
        {
            const juce::ScopedLock l (dataLock);
            auto& page = curPage();
            // one group per arc: the selected arcs leave any other group
            for (auto& g : page.groups)
                g.arcIds.erase (std::remove_if (g.arcIds.begin(), g.arcIds.end(),
                                                [&] (int aid)
                                                {
                                                    return std::find (ids.begin(), ids.end(), aid)
                                                           != ids.end();
                                                }),
                                g.arcIds.end());
            auto& g = page.groups[(size_t) idx];
            for (int aid : ids)
                if (std::find (g.arcIds.begin(), g.arcIds.end(), aid) == g.arcIds.end())
                    g.arcIds.push_back (aid);
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        score.repaint();
        flash (juce::String ((int) ids.size()) + " arc(s) added to the group");
    };
    groupPanel.onRemoveSelection = [this]
    {
        const int idx = groupIndexOfId (document.selection().group);
        const auto ids = score.getSelectedArcs();
        if (idx < 0 || ids.empty()) { flash ("Select arcs first"); return; }
        beginEdit ("Remove arcs from the group");
        {
            const juce::ScopedLock l (dataLock);
            auto& g = curPage().groups[(size_t) idx];
            g.arcIds.erase (std::remove_if (g.arcIds.begin(), g.arcIds.end(),
                                            [&] (int aid)
                                            {
                                                return std::find (ids.begin(), ids.end(), aid)
                                                       != ids.end();
                                            }),
                            g.arcIds.end());
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshGroupPanel();
        score.repaint();
        flash ("Arc(s) removed from the group");
    };
    groupPanel.onSelectMembers = [this]
    {
        const int idx = groupIndexOfId (document.selection().group);
        if (idx < 0) return;
        score.setSelectedArcs (curPage().groups[(size_t) idx].arcIds);
        refreshBoxes();
        score.repaint();
        flash ("The group's arcs are selected");
    };

    refreshGroupPanel();
    groupPanel.setVisible (true);
    groupPanel.toFront (true);
    groupPanel.grabKeyboardFocus();
    groupPanel.setBounds (getLocalBounds());
    raiseCollapseControls();
}

void MainComponent::closeGroupPanel()
{
    groupPanel.setVisible (false);
    grabKeyboardFocus();
}

// WP8: the group's performance attributes. The group panel and the
// performance view both edit the groups, so the commands live here and both
// hosts call them - there is one implementation of each.
void MainComponent::editGroupMuteSolo (int index, bool muted, bool solo)
{
    if (index < 0 || index >= (int) curPage().groups.size()) return;
    beginEdit ("Group mute/solo");
    {
        const juce::ScopedLock l (dataLock);
        auto& g = curPage().groups[(size_t) index];
        g.muted = muted;
        g.solo = solo;
    }
    markModelChanged();
    endEdit();
    publishModelSnapshot();
    refreshGroupPanel();
    score.repaint();
    flash (muted ? "Group muted" : (solo ? "Group soloed" : "Group unsilenced"));
}

void MainComponent::editGroupLevelsBegin()
{
    if (! groupLevelsEditing) { beginEdit ("Group levels"); groupLevelsEditing = true; }
}

void MainComponent::editGroupLevels (int index, float gain, double transpose)
{
    if (index < 0 || index >= (int) curPage().groups.size()) return;
    // A drag is one undo transaction: the gesture opens it and closes it.
    const bool standalone = ! groupLevelsEditing;
    if (standalone) beginEdit ("Group levels");
    {
        const juce::ScopedLock l (dataLock);
        auto& g = curPage().groups[(size_t) index];
        g.gain = juce::jlimit (0.0f, 2.0f, gain);
        g.transposeSemitones = juce::jlimit (-48.0, 48.0, transpose);
    }
    markModelChanged();
    if (standalone) endEdit();
    publishModelSnapshot();
    score.repaint();
}

void MainComponent::editGroupLevelsEnd()
{
    if (groupLevelsEditing)
    {
        groupLevelsEditing = false;
        endEdit();
        refreshGroupPanel();
    }
}

//---------------- WP8: the performance view ----------------

void MainComponent::showPerformanceView()
{
    // The view is a window onto the app's transport: every switch here
    // calls the app's own command (the toolbar's switch runs the very same
    // code), so there is one transport and one command per action.
    perfView.onPageChanged = [this] (int page)
    {
        // the app's own page selector does the work
        if (page >= 0 && page < (int) pages.size())
            pageBox.setSelectedId (page + 1, juce::sendNotificationSync);
    };
    perfView.onScrubToggle = [this] (bool on)
    {
        scrubBtn.setToggleState (on, juce::sendNotificationSync);
    };
    perfView.onReverseToggle = [this] (bool on)
    {
        revPlayBtn.setToggleState (on, juce::sendNotificationSync);
    };
    perfView.onLoopToggle = [this] (bool on)
    {
        loopBtn.setToggleState (on, juce::sendNotificationSync);
    };
    perfView.onTempoChange = [this] (double bpm)
    {
        tempoSlider.setValue (bpm, juce::sendNotificationSync);
    };
    // U7g: the overlay's knob drives the same handler through the same slider, so
    // it needs the same two edges - one drag, one undo step. The sendNotificationSync
    // above is deliberate: this is the user turning a knob, not a builder choosing
    // for them, which is the line U7f drew.
    perfView.onTempoDragBegin = [this] { beginEdit ("Tempo"); };
    perfView.onTempoDragEnd   = [this] { endEdit(); };
    perfView.onGroupMuteSolo = [this] (int i, bool muted, bool solo)
    {
        editGroupMuteSolo (i, muted, solo);
    };
    perfView.onGroupLevelsBegin = [this] (int) { editGroupLevelsBegin(); };
    perfView.onGroupLevels = [this] (int i, float gain, double transpose)
    {
        editGroupLevels (i, gain, transpose);
    };
    perfView.onGroupLevelsEnd = [this] (int) { editGroupLevelsEnd(); };
    perfView.onSequenceRecord = [this] { toggleSequenceRecording(); };
    perfView.onSequencePlay = [this] { toggleSequencePlayback(); };
    perfView.onSequenceLoop = [this] { toggleSequenceLoop(); };
    perfView.onClose = [this] { closePerformanceView(); };

    perfView.setBounds (getLocalBounds());
    perfView.open();
    refreshPerformanceView();
    raiseCollapseControls();
}

void MainComponent::closePerformanceView()
{
    perfView.setVisible (false);
    grabKeyboardFocus();
}

void MainComponent::refreshPerformanceView()
{
    if (! perfView.isVisible()) return;

    std::vector<juce::String> names;
    std::vector<double> durations;
    std::vector<PerformanceView::GroupRow> rows;
    {
        const juce::ScopedLock l (dataLock);
        for (size_t i = 0; i < pages.size(); ++i)
        {
            names.push_back ("Page " + juce::String ((int) i + 1));
            durations.push_back (pages[i].durationSec);
        }
        for (const auto& g : curPage().groups)
        {
            PerformanceView::GroupRow r;
            r.name = g.name;
            r.muted = g.muted;
            r.solo = g.solo;
            r.gain = g.gain;
            r.transpose = g.transposeSemitones;
            rows.push_back (r);
        }
    }
    perfView.setPages (names, durations, currentPage);
    perfView.setGroups (rows);
    perfView.setSequenceLoop (seqLoopIsOn());
    refreshPerformanceTransport();
}

void MainComponent::refreshPerformanceTransport()
{
    if (! perfView.isVisible()) return;
    perfView.setTransportState (transportActive(), seqRecording, applicationAudio->seqPlayActive.load(),
                                loopPage, scrubAudition,
                                applicationAudio->playRate.load (std::memory_order_relaxed) < 0.0,
                                curPage().tempoBpm, displayPlayhead());
}

//---------------- WP4: the performance sequences ----------------

int MainComponent::sequenceIndexOfId (int id) const
{
    for (int i = 0; i < (int) sequences.size(); ++i)
        if (sequences[(size_t) i].id == id) return i;
    return -1;
}

bool MainComponent::seqLoopIsOn() const
{
    const int idx = sequenceIndexOfId (document.selection().sequence);
    return idx >= 0 && sequences[(size_t) idx].loop;
}

void MainComponent::refreshSequencePanel()
{
    int idx = sequenceIndexOfId (document.selection().sequence);
    if (idx < 0 && ! sequences.empty())
    {
        idx = 0;
        document.selection().sequence = sequences.front().id;
    }
    if (sequences.empty()) document.selection().sequence = -1;

    seqBox.clear (juce::dontSendNotification);
    for (int i = 0; i < (int) sequences.size(); ++i)
        seqBox.addItem (sequences[(size_t) i].name, i + 1);
    seqBox.setSelectedId (idx < 0 ? 0 : idx + 1, juce::dontSendNotification);

    seqLoopBtn.setToggleState (idx >= 0 && sequences[(size_t) idx].loop,
                               juce::dontSendNotification);
    seqRecBtn.setButtonText (upic::sequence_transport::recordButtonText (seqRecording));
    seqPlayBtn.setButtonText (upic::sequence_transport::playButtonText (applicationAudio->seqPlayActive.load()));

    std::vector<double> durations;
    for (auto& p : pages) durations.push_back (p.durationSec);
    seqPanel.setSequences (sequences, durations, juce::jmax (0, idx),
                           seqRecording, applicationAudio->seqPlayActive.load());
}

void MainComponent::showSequencePanel()
{
    seqPanel.onRecordToggle = [this] { toggleSequenceRecording(); };
    seqPanel.onPlayToggle = [this] { toggleSequencePlayback(); };
    seqPanel.onClear = [this]
    {
        const int i = sequenceIndexOfId (document.selection().sequence);
        if (i < 0 || seqRecording) return;
        beginEdit ("Clear the performance sequence");
        {
            const juce::ScopedLock l (dataLock);
            sequences[(size_t) i].points.clear();
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshSequencePanel();
        flash ("Sequence cleared");
    };
    seqPanel.onLoopToggle = [this]{ toggleSequenceLoop(); };
    seqPanel.onPointsEdited = [this] (const std::vector<upic::PerformancePoint>& pts)
    {
        const int i = sequenceIndexOfId (document.selection().sequence);
        if (i < 0 || seqRecording) return;
        beginEdit ("Move a performance point");
        {
            const juce::ScopedLock l (dataLock);
            sequences[(size_t) i].points = pts;
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshSequencePanel();
        flash ("Performance point moved");
    };
    seqPanel.onTrim = [this]
    {
        const int i = sequenceIndexOfId (document.selection().sequence);
        const int j = seqPanel.selectedPointIndex();
        if (i < 0 || j < 0 || j >= (int) sequences[(size_t) i].points.size() || seqRecording)
            return;
        const double cut = sequences[(size_t) i].points[(size_t) j].t;
        beginEdit ("Trim the performance sequence");
        {
            const juce::ScopedLock l (dataLock);
            auto& pts = sequences[(size_t) i].points;
            pts.erase (std::remove_if (pts.begin(), pts.end(),
                                       [cut] (const upic::PerformancePoint& p)
                                       { return p.t > cut; }),
                       pts.end());
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshSequencePanel();
        flash ("The sequence is trimmed after the selected point");
    };
    seqPanel.onReplace = [this]
    {
        const int i = sequenceIndexOfId (document.selection().sequence);
        const int j = seqPanel.selectedPointIndex();
        if (i < 0 || j < 0 || j >= (int) sequences[(size_t) i].points.size() || seqRecording)
            return;
        seqReplaceFromT = sequences[(size_t) i].points[(size_t) j].t;
        startSequenceRecording();
    };

    refreshLibraryBoxes();
    if (seqPanel.library.source() == LibraryManager::Source::User)
        refreshUserLibraryBoxes (upic::UserAssetKind::Sequence);

    refreshSequencePanel();
    seqPanel.setVisible (true);
    seqPanel.toFront (true);
    seqPanel.grabKeyboardFocus();
    seqPanel.setBounds (getLocalBounds());
    raiseCollapseControls();
}

void MainComponent::closeSequencePanel()
{
    seqPanel.setVisible (false);
    grabKeyboardFocus();
}

void MainComponent::startSequenceRecording()
{
    int idx = -1;
    bool needsConfirm = false;
    {
        const juce::ScopedLock l (dataLock);
        idx = sequenceIndexOfId (document.selection().sequence);
        if (idx < 0)
        {
            if ((int) sequences.size() >= upic::limits::kMaxSequences)
            {
                flash ("The sequence bank is full - delete one first");
                return;
            }
            upic::PerformanceSequence s;
            s.id = upic::nextBankId (sequences, 1);
            if (s.id < 1 || s.id > upic::limits::kMaxItemId)
            {
                flash ("The sequence bank has no free id left");
                return;
            }
            s.name = "Sequence " + juce::String (s.id);
            sequences.push_back (s);
            idx = (int) sequences.size() - 1;
            document.selection().sequence = sequences[(size_t) idx].id;
        }
        needsConfirm = seqReplaceFromT < 0.0 && ! sequences[(size_t) idx].points.empty();
    }

    // WP4 fix: a recording that replaces existing material asks twice; the
    // flash is the confirmation, not a silent overwrite.
    if (needsConfirm)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (seqOverwriteArmedMs < 0.0 || now - seqOverwriteArmedMs > 5000.0)
        {
            seqOverwriteArmedMs = now;
            flash ("Press Record again within 5 s to overwrite the performance");
            return;
        }
    }
    seqOverwriteArmedMs = -1.0;

    // WP4 fix: one undo transaction spans the whole take.
    if (! seqEditOpen)
    {
        beginEdit ("Record the performance");
        seqEditOpen = true;
    }
    {
        const juce::ScopedLock l (dataLock);
        auto& s = sequences[(size_t) idx];
        if (seqReplaceFromT >= 0.0)
        {
            const double cut = seqReplaceFromT;
            s.points.erase (std::remove_if (s.points.begin(), s.points.end(),
                                            [cut] (const upic::PerformancePoint& p)
                                            { return p.t >= cut; }),
                            s.points.end());
            seqRecordTimeOffset = cut;
            // the anchor at the cut: the head ends where the new take
            // begins, so the replaced span is not bridged by a glide
            s.points.push_back ({ cut, currentPage, displayPlayhead() });
        }
        else
        {
            s.points.clear();
            seqRecordTimeOffset = 0.0;
            s.points.push_back ({ 0.0, currentPage, displayPlayhead() });
        }
    }
    seqReplaceFromT = -1.0;
    seqRecording = true;
    seqDecimated = false;
    seqRecordStartMs = juce::Time::getMillisecondCounterHiRes();
    applicationAudio->seqPlayActive.store (false, std::memory_order_relaxed);
    markModelChanged();
    publishModelSnapshot();
    refreshSequencePanel();
    flash ("Recording - play or scrub, then press Stop");
}

void MainComponent::sequenceAppendRecorderPoint (double t, int page, double pos)
{
    const int idx = sequenceIndexOfId (document.selection().sequence);
    if (idx < 0) return;
    auto& s = sequences[(size_t) idx];
    // WP4 fix: at the point cap, thin the take instead of silently refusing
    // the rest of the performance (every other point, keeping the last).
    if ((int) s.points.size() >= upic::limits::kMaxSequencePoints)
    {
        if (s.points.size() < 2) return;
        std::vector<upic::PerformancePoint> kept;
        kept.reserve (s.points.size() / 2 + 1);
        for (size_t i = 0; i < s.points.size(); i += 2) kept.push_back (s.points[i]);
        if (kept.back().t < s.points.back().t) kept.push_back (s.points.back());
        s.points = std::move (kept);
        seqDecimated = true;
    }
    if (! s.points.empty())
    {
        const auto& last = s.points.back();
        if (page == last.page && std::abs (pos - last.pos) < 0.002
            && t - last.t < 0.05)
            return;
    }
    s.points.push_back ({ juce::jmax (0.0, t), page, pos });
}

void MainComponent::sequenceRecordTick()
{
    if (! seqRecording) return;
    const double elapsed = (juce::Time::getMillisecondCounterHiRes() - seqRecordStartMs) * 0.001;
    const double t = seqRecordTimeOffset + juce::jmax (0.0, elapsed);
    if (t > (double) upic::limits::kMaxSequenceSeconds)
    {
        stopSequenceRecording();
        flash ("The sequence reached its length limit");
        return;
    }
    sequenceAppendRecorderPoint (t, currentPage, displayPlayhead());
}

void MainComponent::stopSequenceRecording()
{
    if (! seqRecording) return;
    seqRecording = false;
    const int idx = sequenceIndexOfId (document.selection().sequence);
    if (idx >= 0)
    {
        const juce::ScopedLock l (dataLock);
        auto& s = sequences[(size_t) idx];
        std::sort (s.points.begin(), s.points.end(),
                   [] (const upic::PerformancePoint& a, const upic::PerformancePoint& b)
                   { return a.t < b.t; });
    }
    markModelChanged();
    if (seqEditOpen)
    {
        endEdit();
        seqEditOpen = false;
    }
    seqRecordTimeOffset = 0.0;
    publishModelSnapshot();
    refreshSequencePanel();
    const juce::String note = seqDecimated ? " (thinned to fit the point cap)" : juce::String();
    seqDecimated = false;
    flash (idx >= 0 ? "Performance recorded: "
                        + juce::String ((int) sequences[(size_t) idx].points.size())
                        + " points" + note
                    : juce::String ("Recording stopped"));
}

void MainComponent::startSequencePlayback()
{
    const int idx = sequenceIndexOfId (document.selection().sequence);
    if (idx < 0 || sequences[(size_t) idx].points.size() < 2)
    {
        flash ("Record a performance first");
        return;
    }
    if (seqRecording) stopSequenceRecording();

    applicationAudio->seqActiveId.store (sequences[(size_t) idx].id, std::memory_order_relaxed);
    applicationAudio->seqClock.store (0.0, std::memory_order_relaxed);
    applicationAudio->seqPlayActive.store (true, std::memory_order_relaxed);
    publishModelSnapshot();
    startPlayback();
    refreshSequencePanel();
    flash ("Playing the performance");
}

void MainComponent::stopSequencePlayback()
{
    applicationAudio->seqPlayActive.store (false, std::memory_order_relaxed);
    applicationAudio->seqClock.store (0.0, std::memory_order_relaxed);
    stopPlayback();
    refreshSequencePanel();
}

void MainComponent::toggleSequenceRecording()
{
    // R5.8: the edge says what a Record press means; the shell runs the
    // command. The card, the panel and the view all come through here.
    if (upic::sequence_transport::recordAction (seqRecording)
        == upic::sequence_transport::Action::Stop)
        stopSequenceRecording();
    else
        startSequenceRecording();
}

void MainComponent::toggleSequencePlayback()
{
    // R5.8: the same rule for Play - one transport, one switch.
    if (upic::sequence_transport::playAction (applicationAudio->seqPlayActive.load())
        == upic::sequence_transport::Action::Stop)
        stopSequencePlayback();
    else
        startSequencePlayback();
}

void MainComponent::toggleSequenceLoop()
{
    const int idx = sequenceIndexOfId (document.selection().sequence);
    if (idx < 0) return;
    beginEdit ("Sequence loop");
    {
        const juce::ScopedLock l (dataLock);
        sequences[(size_t) idx].loop = ! sequences[(size_t) idx].loop;
    }
    markModelChanged();
    endEdit();
    publishModelSnapshot();
    refreshSequencePanel();
    flash (sequences[(size_t) idx].loop ? "Sequence loops" : "Sequence plays once");
}
// --- WP6.4: the mixer commands ---
// NOTE FOR WP7: keep the library/extraction host commands in their own
// marked section; these functions only touch the channel bank.

int MainComponent::channelIndexOfId (int id) const
{
    for (int i = 0; i < (int) channels.size(); ++i)
        if (channels[(size_t) i].id == id) return i;
    return -1;
}

void MainComponent::refreshChannelBox()
{
    // R5.9: the list's items and their ids are the channel card's own rule.
    namespace cc = upic::channel_controls;

    channelBoxRefreshing = true;
    channelBox.clear (juce::dontSendNotification);
    channelBox.addItem (cc::mainName(), cc::kMainItemId);
    for (int i = 0; i < (int) channels.size(); ++i)
        channelBox.addItem (channels[(size_t) i].name, cc::itemIdForChannelIndex (i));
    int cur = 0;
    const auto ids = score.getSelectedArcs();
    if (! ids.empty())
        for (auto& a : curPage().arcs)
            if (a.id == ids.front()) { cur = a.channelId; break; }
    const int idx = channelIndexOfId (cur);
    channelBox.setSelectedId (cc::itemIdForChannelIndex (idx), juce::dontSendNotification);
    channelBoxRefreshing = false;
}

void MainComponent::setChannelOnSelection (int channelId)
{
    if (channelId > 0 && channelIndexOfId (channelId) < 0)
    { flash ("That channel is not in the mixer"); return; }
    const auto ids = score.getSelectedArcs();
    if (ids.empty()) { flash ("Select arcs first"); return; }
    beginEdit ("Routing the arcs");
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
            if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                a.channelId = channelId;
    }
    markModelChanged();
    endEdit();
    publishModelSnapshot();
    refreshChannelBox();
    score.repaint();
    flash (channelId == 0 ? "Arcs on Main"
                          : "Arcs on " + channels[(size_t) juce::jmax (0, channelIndexOfId (channelId))].name);
}

void MainComponent::refreshChannelPanel()
{
    if (channelPanel != nullptr)
        channelPanel->setChannels (channels, juce::jmax (0, channelIndexOfId (document.selection().channel)));
}

void MainComponent::showChannelPanel()
{
    auto colourFor = [] (int id)
    {
        static const juce::uint32 palette[] = { 0xff5ac8fa, 0xff9a7ad0, 0xff6ac08a,
                                                0xffd0a050, 0xffd07272, 0xff50b8b8 };
        return juce::Colour (palette[(size_t) (juce::jmax (0, id - 1) % 6)]);
    };

    // WP6.4 safety: construct lazily, on the message thread, once.
    if (channelPanel == nullptr)
    {
        channelPanel = std::make_unique<ChannelPanel>();
        addChildComponent (*channelPanel);
        channelPanel->onClose = [this]{ closeChannelPanel(); };
        channelPanel->themeSliders();
        // U11: built on first open, after the shell's naming pass.
        upic::a11y::nameEverything (*channelPanel);
    }
    channelPanel->onSelectIndex = [this] (int i)
    {
        if (i >= 0 && i < (int) channels.size()) document.selection().channel = channels[(size_t) i].id;
        refreshChannelBox();
    };
    channelPanel->onRename = [this] (int i, const juce::String& name)
    {
        if (i < 0 || i >= (int) channels.size() || name.isEmpty()) return;
        beginEdit ("Rename the channel");
        { const juce::ScopedLock l (dataLock); channels[(size_t) i].name = name.substring (0, 64); }
        markModelChanged(); endEdit(); publishModelSnapshot();
        refreshChannelPanel(); refreshChannelBox();
    };
    channelPanel->onMuteSolo = [this] (int i, bool muted, bool solo)
    {
        if (i < 0 || i >= (int) channels.size()) return;
        beginEdit ("Channel mute/solo");
        { const juce::ScopedLock l (dataLock); channels[(size_t) i].muted = muted; channels[(size_t) i].solo = solo; }
        markModelChanged(); endEdit(); publishModelSnapshot(); refreshChannelPanel(); score.repaint();
    };
    channelPanel->onGainBegin = [this] (int i)
    {
        if (i < 0 || i >= (int) channels.size()) return;
        // The drag is ONE command: the transaction opens here and closes in
        // onGainEnd, so a drag is one undo step (and one model copy) instead
        // of one per mouse-move tick.
        if (! channelGainEditing) { beginEdit ("Channel gain"); channelGainEditing = true; }
    };
    channelPanel->onGain = [this] (int i, float gain)
    {
        if (i < 0 || i >= (int) channels.size()) return;
        // A value change outside a drag (the text box, the keyboard) is a
        // command of its own.
        const bool standalone = ! channelGainEditing;
        if (standalone) beginEdit ("Channel gain");
        bool changed = false;
        {
            const juce::ScopedLock l (dataLock);
            const float g = juce::jlimit (0.0f, 2.0f, gain);
            if (! upic::exactlyEqual (channels[(size_t) i].gain, g))
            {
                channels[(size_t) i].gain = g;
                changed = true;
            }
        }
        // The revision only moves when the value really moved, so a repeated
        // notification (the slider's asynchronous tail) cannot leave an empty
        // undo step behind.
        if (changed) markModelChanged();
        if (standalone) endEdit();
        publishModelSnapshot();
        score.repaint();
    };
    channelPanel->onGainEnd = [this] (int)
    {
        if (channelGainEditing)
        {
            channelGainEditing = false;
            endEdit();
        }
    };
    channelPanel->onCurve = [this] (int i, const std::vector<upic::EnvPoint>& pts)
    {
        if (i < 0 || i >= (int) channels.size()) return;
        beginEdit ("Channel gain curve");
        {
            const juce::ScopedLock l (dataLock);
            // The curve is an envelope, so it obeys the piece format's point
            // cap. A longer curve would be truncated by the loader - the
            // curve would silently change when the piece was reloaded.
            channels[(size_t) i].envelope = pts;
            if ((int) channels[(size_t) i].envelope.size() > upic::limits::kMaxPointsPerEnvelope)
                channels[(size_t) i].envelope.resize ((size_t) upic::limits::kMaxPointsPerEnvelope);
        }
        markModelChanged();
        endEdit();
        publishModelSnapshot();
        refreshChannelPanel();
        score.repaint();
        flash ("Channel gain curve updated");
    };
    channelPanel->onNew = [this, colourFor]
    {
        if ((int) channels.size() >= upic::limits::kMaxChannels) { flash ("The mixer is full"); return; }
        beginEdit ("New channel");
        int newId = 1;
        {
            const juce::ScopedLock l (dataLock);
            newId = juce::jlimit (1, upic::limits::kMaxItemId, nextChannelId);
            nextChannelId = juce::jmin (upic::limits::kMaxItemId, newId + 1);
            upic::Channel c;
            c.id = newId;
            c.name = "Channel " + juce::String (newId);
            c.colour = colourFor (newId);
            channels.push_back (c);
        }
        document.selection().channel = newId;
        markModelChanged(); endEdit(); publishModelSnapshot();
        refreshChannelPanel(); refreshChannelBox();
        flash ("Channel " + juce::String (newId) + " added");
    };
    channelPanel->onDelete = [this]
    {
        const int i = channelIndexOfId (document.selection().channel);
        if (i < 0) return;
        const int removedId = channels[(size_t) i].id;
        beginEdit ("Delete the channel");
        {
            const juce::ScopedLock l (dataLock);
            channels.erase (channels.begin() + i);
            for (auto& pg : pages)
            {
                for (auto& a : pg.arcs) if (a.channelId == removedId) a.channelId = 0;
                for (auto& g : pg.groups) if (g.channelId == removedId) g.channelId = -1;
            }
        }
        document.selection().channel = channels.empty() ? -1 : channels.front().id;
        markModelChanged(); endEdit(); publishModelSnapshot();
        refreshChannelPanel(); refreshChannelBox(); score.repaint();
        flash ("Channel deleted - its arcs return to Main");
    };

    refreshChannelPanel();
    channelPanel->setVisible (true);
    channelPanel->toFront (true);
    channelPanel->setBounds (getLocalBounds());
    raiseCollapseControls();
}

void MainComponent::closeChannelPanel()
{
    if (channelPanel != nullptr) channelPanel->setVisible (false);
    grabKeyboardFocus();
}
// --- end WP6.4 ---
//---------------- WP5: the independent modulating arcs ----------------

bool MainComponent::modWouldCycle (int carrierId, int modId) const
{
    int cur = modId;
    for (int guard = 0; guard < 64 && cur >= 0; ++guard)
    {
        if (cur == carrierId) return true;
        const upic::Arc* a = nullptr;
        for (auto& x : curPage().arcs) if (x.id == cur) { a = &x; break; }
        if (a == nullptr) return false;
        cur = a->modulatorArcId;
    }
    return false;
}

void MainComponent::refreshModBox()
{
    // R5.9: the lists' items, their ids and the depth's domain are the
    // modulation card's own rule.
    namespace mc = upic::modulation_controls;

    arcModBox.clear (juce::dontSendNotification);
    arcModBox.addItem (mc::noneName(), mc::kNoneItemId);
    for (auto& a : curPage().arcs)
        arcModBox.addItem (juce::String (mc::arcName (a.id)), mc::itemIdForArc (a.id));

    int cur = -1, target = mc::kPitchTarget;
    double depth = mc::kDefaultDepth;
    const auto ids = score.getSelectedArcs();
    if (! ids.empty())
        for (auto& a : curPage().arcs)
            if (a.id == ids.front())
            {
                cur = a.modulatorArcId;
                target = a.modTarget;
                depth = a.modArcDepth;
                break;
            }
    arcModBox.setSelectedId (mc::itemIdForArc (cur), juce::dontSendNotification);
    arcModTgtBox.setSelectedId (mc::itemIdForTarget (target), juce::dontSendNotification);
    arcModSlider.setValue (depth, juce::dontSendNotification);
}

// R5.9: the card's two dropdowns read the same way and write the same
// command. Before, the dispatch was copied at both call sites, and the two
// copies could drift apart.
void MainComponent::applyModulationControls()
{
    namespace mc = upic::modulation_controls;

    const int item = arcModBox.getSelectedId();
    setModOnSelection (mc::isNoneItem (item) ? -1 : mc::arcForItemId (item),
                       mc::targetForItemId (arcModTgtBox.getSelectedId()),
                       arcModSlider.getValue());
}

void MainComponent::setModOnSelection (int modId, int target, double depth)
{
    namespace mc = upic::modulation_controls;

    const auto ids = score.getSelectedArcs();
    if (ids.empty()) { flash ("Select an arc first"); return; }
    int applied = 0, refused = 0;
    beginEdit ("Modulating arc");
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
            if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
            {
                if (modId >= 0 && (modId == a.id || modWouldCycle (a.id, modId)))
                { ++refused; continue; }
                const int tgt = juce::jlimit (mc::kPitchTarget, mc::kAmpTarget, target);
                const double dpt = juce::jlimit (mc::kMinDepth, mc::kMaxDepth, depth);
                // U7k: these three fields are the whole edit, so an arc that already carries
                // them is not an apply. A counter alone cannot see that; the comparison can.
                if (a.modulatorArcId == modId && a.modTarget == tgt
                        && std::abs (a.modArcDepth - dpt) < 1e-9)
                    continue;
                a.modulatorArcId = modId;
                a.modTarget = tgt;
                a.modArcDepth = dpt;
                ++applied;
            }
    }
    // U7k: applied is the number of arcs this call really wrote. markModelChanged() is
    // document.reportChange(), and inside an open command the report - not the close - is what
    // books the labelled step (CommandDispatcher.h:83-101, :147-162), so a refused or
    // already-applied call has to stay silent and drop the transaction instead of signing it.
    if (applied > 0)
    {
        markModelChanged();
        endEdit();
        publishModelSnapshot();
    }
    else
        cancelEdit();
    refreshModBox();
    score.repaint();
    if (refused > 0) flash ("A modulator cannot loop back to the arc it drives");
    else if (applied > 0) flash (modId < 0 ? "Modulator cleared" : "Modulator assigned");
    else flash (modId < 0 ? "No modulator to clear" : "Modulator already set");
}
// The arc's space: the assignment, the way a wave or an envelope is
// assigned.
void MainComponent::applySpaceToSelection()
{
    const int s = juce::jlimit (0, upic::frequency_inspector::kSpaceCount - 1,
                                spaceBox.getSelectedId() - 1);
    runEdit ("Arc frequency space", [this, s]{
        const auto ids = score.getSelectedArcs();
        if (ids.empty()) return;
        {
            const juce::ScopedLock l(dataLock);
            for (auto& a : curPage().arcs)
                if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                    a.space = s;
        }
        // U7d: the assignment is a choice of map, not a change of content: the
        // arc's own space index is what the per-render lookup reads
        // (Source/UpicEngine.cpp:380) and the arcs keep their drawn hertz, so a
        // fade and a reset would restart the voices that were not touched.
        markModelChanged();
        publishModelSnapshot (true);
        score.repaint();
    });
    // a new arc is born in the space on show
    score.setCurrentSpace (s);
}

// The arc's combo lists the page's four spaces by name.
void MainComponent::refreshSpaceBox()
{
    namespace fi = upic::frequency_inspector;

    const auto ids = score.getSelectedArcs();
    int cur = -1;
    {
        const juce::ScopedLock l(dataLock);
        for (auto& a : curPage().arcs)
            if (! ids.empty() && std::find (ids.begin(), ids.end(), a.id) != ids.end())
            { cur = juce::jlimit (0, fi::kSpaceCount - 1, a.space); break; }
        if (cur < 0) cur = score.getCurrentSpace();
    }
    spaceBox.clear (juce::dontSendNotification);
    const auto& presets = upic::freqSpacePresets();
    for (int i = 0; i < fi::kSpaceCount; ++i)
    {
        const int p = juce::jlimit (0, (int) presets.size() - 1,
                                    curPage().spaces[(size_t) i]);
        const bool drawn = curPage().spaceDefs[(size_t) i].editable;
        spaceBox.addItem (juce::String (i + 1) + ": " + juce::String (presets[(size_t) p].name)
                            + (drawn ? " (drawn)" : juce::String()),
                          i + 1);
    }
    spaceBox.setSelectedId (cur + 1, juce::dontSendNotification);

    // v1.33: the space labels carry the number of arcs in each space, so
    // it is visible which spaces are in use - changing a space that no arc
    // is in sounds like nothing happened, because nothing did.
    for (int i = 0; i < fi::kSpaceCount; ++i)
    {
        int n = 0;
        for (auto& a : curPage().arcs) if (a.space == i) ++n;
        spaceDefLab[i].setText ("Space " + juce::String (i + 1)
                                + (n > 0 ? " (" + juce::String (n) + ")" : ""),
                                juce::dontSendNotification);
    }
}

// The page's ambitus -> the model.
//
// U7b: marked before it is published, and published as a continuous handover.
// The order is the mark's: publishModelSnapshot stamps the snapshot with the
// epoch the document holds at that moment, so publishing first sent out the
// *previous* epoch - and a change is decided from the epoch, not the
// pointer (:869, :871), so it was heard unsigned - taken, rendered (:639,
// :876), no fade - and the mark moved the epoch under it, so the policy asked
// again on the next 30 Hz tick, and the reload the control had meant to avoid
// arrived late and with the policy's continuous bit instead of this one's. Not
// two dropouts: one, out of the control's order. Continuous is the machine's
// behaviour, not a convenience: McCormack p.131 has the pen changing a page's
// ambitus without a reload, and on a page whose space is "the page's range"
// the bounds cannot be heard at all - the arcs store hertz and Page::spaceMap
// is identity - so a fade and an engine reset was a dropout bought with
// silence. A page on a shifted or scaled space re-maps per render block, so
// the new bounds take effect on the next block without one either.
void MainComponent::pushAmbitus()
{
    const auto& presets = upic::ambitusPresets();
    const int id = ambitusBox.getSelectedId() - 1;
    if (id < 0 || id >= (int) presets.size()) return;   // "Custom": nothing to do
    runEdit ("Page ambitus", [this, id, &presets]{
        {
            const juce::ScopedLock l(dataLock);
            auto& pg = curPage();
            pg.pitchLo = presets[(size_t) id].lo;
            pg.pitchHi = presets[(size_t) id].hi;
        }
        markModelChanged();
        publishModelSnapshot (true);
        score.repaint();
    });
    flash (juce::String (presets[(size_t) id].name));
}

// The page's acceleration -> the model.
//
// U7c: the ambitus's order, for the knob that is held while it changes.
// publishModelSnapshot stamps the snapshot with the epoch the document holds at
// that moment (MainComponentAudio.cpp:237-239), so publishing before the mark
// sent the epoch from before the edit: the handover carried the new warp and the
// old epoch, and the audio thread decides from the epoch (MainComponentAudio.cpp:869),
// so it took the numbers without treating them as a change - and then the 30 Hz
// policy saw the epoch move under it, published again a tick later as an
// ordinary snapshot, and the fade and engine reset arrived there instead. Not
// twice the sound: one dropout, from the publisher rather than from the control.
// Continuous is the host's own rule for exactly this case - "a drag in place
// swaps the model without the model-change fade/reset, so it sounds while it is
// drawn" (MainComponentAudio.cpp:865-867) - and this is a drag: the slider opens
// its gesture on press and closes the command on release (:590-592). A reset
// would buy nothing anyway. The block loop re-derives the page's whole time map
// from the snapshot's page every block (MainComponentAudio.cpp:1582-1593 reading
// snap.pages at :1382), and the playhead it advances is in score time (:1613),
// which a warp does not move.
void MainComponent::pushWarp()
{
    runEdit ("Page acceleration", [this]{
        {
            const juce::ScopedLock l(dataLock);
            curPage().warp = juce::jlimit (upic::frequency_inspector::kMinWarp,
                                          upic::frequency_inspector::kMaxWarp,
                                          warpSlider.getValue());
        }
        markModelChanged();
        publishModelSnapshot (true);
    });
}

// U9: the page's grains -> the model. One command covers both knobs because
// they are one decision (how coarse the page reads a curve), so undo steps back
// over the pair at once.
void MainComponent::pushPageGrain()
{
    runEdit ("Page grain", [this]{
        {
            const juce::ScopedLock l(dataLock);
            curPage().pitchGrain = juce::jlimit (0, upic::frequency_inspector::maxGrainSteps(),
                                                 (int) pitchGrainKnob.getValue());
            curPage().ampGrain = juce::jlimit (0, upic::frequency_inspector::maxGrainSteps(),
                                               (int) ampGrainKnob.getValue());
        }
        // U7d: the strongest case of the four. Both knobs are dragged (:610-611,
        // :620-621) and the grain is read where the sound is actually made - the
        // pitch side inside arcPitch (Source/UpicEngine.cpp:137-139), the
        // amplitude side per sample (:611-612) - off the map the engine builds
        // per arc per render (Source/Page.h:288, :297). The next block has the
        // new steps already; a reset only interrupts the page.
        markModelChanged();
        publishModelSnapshot (true);
    });
}

void MainComponent::buildArcListPanel()
{    // v1.21 (wave 19): the arc list panel - the score's inventory on the
    // right of the display, with the per-arc controls. It is a view (the
    // visibility is session state), like the Wave / Env / Hints toggles.
    arcListBtn.setName("arcListBtn");
    arcListBtn.setClickingTogglesState(true);
    arcListBtn.setTooltip("Show the list of arcs (id, pitch range, time span, page, space)");
    // P6: the strip's buttons are tabs - the filled segmented button.
    upic::buttonIcons::declareRole (arcListBtn,
        upic::ui_metrics::control_roles::tab);
    arcListBtn.onClick = [this]{
        showArcList = arcListBtn.getToggleState();
        arcListDirty = true;
        resized();
        // P5: the panel needs its own width. A window that cannot hold it
        // says so instead of leaving the toggle reading "on" with nothing
        // on the screen - the layout turns the request down and says why.
    };
    addAndMakeVisible(arcListBtn);
    addAndMakeVisible(arcListPanel);
    arcListPanel.setVisible(false);

    // clicking a row selects the arc on the canvas. Ctrl/Cmd/Shift-click
    // toggles it in a multi-selection; a plain click selects just that arc.
    arcListPanel.onArcClicked = [this](int arcId, int page, bool additive){
        int arcMode = -1;
        bool pageChanged = false;
        {
            juce::ScopedLock l(dataLock);
            if (page < 0 || page >= (int) pages.size()) return;
            if (page != currentPage)
            {
                currentPage = page;
                pageChanged = true;
            }
            for (const auto& a : pages[(size_t) page].arcs)
                if (a.id == arcId) { arcMode = a.mode; break; }
        }
        if (arcMode < 0) return;

        // the arc has to be in the current layer to be selected, so the tab
        // follows the arc's material (this also updates the canvas layer)
        if (arcMode != drawMatMode)
            setMaterial(arcMode);
        if (pageChanged)
        {
            refreshBoxes();
            refreshScoreBinding();
            updateWorkspaceMarker();   // WP9: the workspace marks the playing page
        }

        std::vector<int> ids;
        if (additive)
            ids = score.getSelectedArcs();
        const auto it = std::find(ids.begin(), ids.end(), arcId);
        if (it != ids.end()) ids.erase(it);
        else ids.push_back(arcId);
        score.setSelectedArcs(ids);

        document.selection().arc = score.getSelectedArc();
        document.selection().arcSelection = score.getSelectedArcs();
        arcListPanel.setSelectedArcs(page, document.selection().arcSelection);
        if (document.selection().arc >= 0) syncControlsToArc(document.selection().arc);
        updateStatus();
    };
    // the Rev box: a live arc plays the microphone backwards
    arcListPanel.onReverseToggled = [this](int page, int arcId, bool reversed){
        runEdit ("Arc reverse", [this, page, arcId, reversed]{
            juce::ScopedLock l(dataLock);
            if (page < 0 || page >= (int) pages.size()) return;
            for (auto& a : pages[(size_t) page].arcs)
                if (a.id == arcId) a.reversed = reversed;
            markModelChanged();
            publishModelSnapshot();
            arcListDirty = true;
        });
    };
    // the mode dropdown: this arc's algorithm (-1 = follow the tab)
    arcListPanel.onModeChosen = [this](int page, int arcId, int mode){
        runEdit ("Arc pitch mode", [this, page, arcId, mode]{
            juce::ScopedLock l(dataLock);
            if (page < 0 || page >= (int) pages.size()) return;
            for (auto& a : pages[(size_t) page].arcs)
                if (a.id == arcId) a.pitchMode = mode;
            markModelChanged();
            publishModelSnapshot();
            arcListDirty = true;
        });
    };
    arcListPanel.onPageClicked = [this](int page){
        {
            juce::ScopedLock l(dataLock);
            if (page < 0 || page >= (int) pages.size()) return;
            currentPage = page;
        }
        refreshBoxes();
        refreshScoreBinding();
        updateWorkspaceMarker();   // WP9: the workspace marks the playing page
    };
}

void MainComponent::buildMidiControls()
{
    // v1.23 (wave 20): the MIDI input foundation. The device list, the
    // activity monitor and the learn live in the MIDI + OSC settings overlay
    // (v1.30: it is no longer part of the audio settings).
    masterSlider.setName("masterSlider");
    intenSlider.setName("intenSlider");
    midiActLab.setName("midiActLab");
    midiBindGainLab.setName("midiBindGainLab");
    midiBindIntLab.setName("midiBindIntLab");
    midiBindScrubLab.setName("midiBindScrubLab");
    midiBindTransportLab.setName("midiBindTransportLab");
    midiDevBox.setName("midiDevBox");
    midiDevLab.setName("midiDevLab");
    midiGainLab.setName("midiGainLab");
    midiIntLab.setName("midiIntLab");
    midiScrubLab.setName("midiScrubLab");
    midiTransportLab.setName("midiTransportLab");
    // the four Learn buttons keep the name "Learn": the button icons are
    // chosen by the name, and "Learn" is in the icon table.
    // R5.10: the section's words come from the edge (Source/MidiSettings.h).
    namespace ms = upic::midi_settings;
    midiDevLab.setText (ms::deviceCaption(), juce::dontSendNotification);
    midiActLab.setText (ms::noActivityText(), juce::dontSendNotification);
    {
        juce::Label* captions[] = { &midiGainLab, &midiIntLab, &midiScrubLab, &midiTransportLab };
        for (auto& row : ms::rows())
            captions[(int) row.target]->setText (row.caption, juce::dontSendNotification);
    }
    midiDevBox.setTooltip (ms::deviceTooltip());
    midiDevBox.onChange = [this]
    {
        const int id = midiDevBox.getSelectedId();
        // v1.33.4 (H9): the device is opened by its identifier - two devices
        // can have the same name, and a name can change.
        const int devIndex = ms::deviceIndexForItemId (id);
        const juce::String devId = (ms::isNoneItem (id)
                                     || devIndex < 0 || devIndex >= midiDeviceIds.size())
                                    ? juce::String() : midiDeviceIds[devIndex];
        const bool ok = applicationAudio->midi.open (devId);
        if (! ok)
        {
            flash ("Could not open the MIDI input");
            // U7f: this write is the handler falling back on itself. Its posted
            // change re-ran the whole handler on the None item a tick later, which
            // opened the device again and replaced the error above with "MIDI in:
            // none" - the message was the only thing the user was to go on.
            midiDevBox.setSelectedId (ms::kNoneItemId, juce::dontSendNotification);
            applicationAudio->midi.close();
        }
        else
        {
            flash (applicationAudio->midi.isOpen() ? "MIDI in: " + applicationAudio->midi.openDeviceName() : "MIDI in: none");
        }
        updateMidiLabels();
        // UPIC-278: the MIDI device is remembered, so the next launch opens
        // the same one.
        saveDeviceChoice();
    };
    midiLearnGain.onClick = [this]
    {
        if (applicationAudio->midi.isLearning() && applicationAudio->midi.learningTarget() == MidiHub::Target::masterGain)
            applicationAudio->midi.cancelLearn();
        else
            applicationAudio->midi.startLearn (MidiHub::Target::masterGain);
        updateMidiLabels();
    };
    midiLearnTransport.onClick = [this]
    {
        if (applicationAudio->midi.isLearning() && applicationAudio->midi.learningTarget() == MidiHub::Target::transport)
            applicationAudio->midi.cancelLearn();
        else
            applicationAudio->midi.startLearn (MidiHub::Target::transport);
        updateMidiLabels();
    };
    // v1.30: the MIDI section belongs to the MIDI + OSC settings overlay.
    settingsOverlay.addAndMakeVisible (midiDevBox);
    settingsOverlay.addAndMakeVisible (midiDevLab);
    settingsOverlay.addAndMakeVisible (midiGainLab);
    settingsOverlay.addAndMakeVisible (midiIntLab);
    settingsOverlay.addAndMakeVisible (midiActLab);
    settingsOverlay.addAndMakeVisible (midiLearnGain);
    settingsOverlay.addAndMakeVisible (midiLearnInt);
    settingsOverlay.addAndMakeVisible (midiBindGainLab);
    settingsOverlay.addAndMakeVisible (midiBindIntLab);
    settingsOverlay.addAndMakeVisible (midiScrubLab);
    settingsOverlay.addAndMakeVisible (midiLearnScrub);
    settingsOverlay.addAndMakeVisible (midiBindScrubLab);
    settingsOverlay.addAndMakeVisible (midiTransportLab);
    settingsOverlay.addAndMakeVisible (midiLearnTransport);
    settingsOverlay.addAndMakeVisible (midiBindTransportLab);
    refreshMidiDevices();
    updateMidiLabels();
}

void MainComponent::buildMaterialTabs()
{
    // v1.8 the one tab strip above the canvas: each material is its own tab
    // and canvas layer. The tab is the tab of the page too - the tabs share
    // the timeline (zoom/scroll/playhead); Live labels the grid in Hz.
    for (auto* t : { &matOscTog, &matSampleTog, &matLiveTog, &matPmTog, &matBankTog })
    {
        t->setClickingTogglesState(true);
        t->setRadioGroupId(0x7402);
        t->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3a4a6a));
        // P6: the material layers are tabs - the filled segmented button.
        upic::buttonIcons::declareRole (*t,
            upic::ui_metrics::control_roles::tab);
        addAndMakeVisible(t);
    }
    matLiveTog.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff6a4a2a));
    matPmTog.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff6a2a6a));
    // U9h: the bank's own lit colour. The tab strip gives every material the
    // same blue and the exceptions say what the material is - a microphone is
    // warm, phase modulation is violet - so the additive bank, which is many
    // plain oscillators at once, takes the strip's green.
    matBankTog.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2a5a4a));
    // R5.6: the tab's label and its tooltip come from the material
    // inspector's edge (Source/MaterialInspector.h).
    matOscTog.setButtonText (upic::material_inspector::describe (0).name);
    matSampleTog.setButtonText (upic::material_inspector::describe (1).name);
    matLiveTog.setButtonText (upic::material_inspector::describe (2).name);
    matPmTog.setButtonText (upic::material_inspector::describe (3).name);
    matBankTog.setButtonText (upic::material_inspector::describe (5).name);
    matOscTog.setTooltip (upic::material_inspector::describe (0).tooltip);
    matSampleTog.setTooltip (upic::material_inspector::describe (1).tooltip);
    matLiveTog.setTooltip (upic::material_inspector::describe (2).tooltip);
    matPmTog.setTooltip (upic::material_inspector::describe (3).tooltip);
    matBankTog.setTooltip (upic::material_inspector::describe (5).tooltip);
    matOscTog.setToggleState (true, juce::dontSendNotification);
    matOscTog.onClick    = [this]{ setMaterial(0); };
    matSampleTog.onClick = [this]{ setMaterial(1); };
    matLiveTog.onClick   = [this]{ setMaterial(2); };
    matPmTog.onClick    = [this]{ setMaterial(3); };
    // U9h: the mode the button asks for is the arc's own 5 and not a fifth
    // position - setMaterial runs it through canvasModeFor like every other
    // door, so the tab, the layer and the card land together.
    matBankTog.onClick   = [this]{ setMaterial(5); };
    refSlider.setName("refSlider");
    refSlider.setNormalisableRange(juce::NormalisableRange<double>(20.0, 4000.0, 0.01, 0.4));
    refSlider.setValue(upic::kDefaultRefFreq, juce::dontSendNotification);
    refSlider.setTextValueSuffix(" Hz");
    refSlider.setTooltip("Reference pitch: the 1x pitch of the material and the grid's 1x.\n"
                         "On the Sample tab it is the SLOT's Ref (the material's base\n"
                         "pitch - every arc that plays the slot follows it); on the Live\n"
                         "tab it retunes the selected arc(s) and sets the reference for\n"
                         "new strokes.");
    // U7h: the Ref is document state on both tabs - the slot's refFreq
    // (SampleCodec.h:68) and every arc that plays it (ArcCodec.h:49) - and the
    // engine reads it per render (UpicEngine.cpp:1065-1066 for the sample path,
    // :1260 for the arc's own). It had a publish and no mark: the edit was heard
    // and never signed, so it took no undo step and raised no save prompt, while
    // every tick of a drag asked for a reload. Continuous is not a lighter
    // payload - it is the reader's instruction to take the model in place instead
    // of fading the voices a drag is still holding (MainComponentAudio.cpp:230-232).
    refSlider.onValueChange = [this]{
        runEdit ("Ref", [this]{
            drawRef = refSlider.getValue();
            const auto ids = score.getSelectedArcs();
            bool changed = false;
            if (drawMatMode == 1 && document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size())
            {
                // M5: the Sample tab's Ref is the SLOT's - the material's base
                // pitch (the UPIC's per-slot REF). Every arc that plays the
                // slot follows it, on every page: the material has one unity
                // point, so every arc on it shares it.
                const int sid = sampleSlots[(size_t) document.selection().sampleSlot].id;
                {
                    const juce::ScopedLock sl (dataLock);
                    auto& slot = sampleSlots[(size_t) document.selection().sampleSlot];
                    // U7h: `changed` used to mean "this branch ran". A command closes on
                    // the handler's word, not on a comparison of what it captured
                    // (CommandDispatcher.h:83-101), so a tick landing on the Ref the slot
                    // already holds booked a labelled step. Now each write compares - and
                    // 1e-9 sits far under the 0.01 Hz interval the range was built with.
                    if (std::abs (slot.refFreq - drawRef) > 1e-9)
                    {
                        slot.refFreq = drawRef;
                        changed = true;
                    }
                    for (auto& pg : pages)
                        for (auto& a : pg.arcs)
                            if (a.mode == 1 && a.sampleId == sid && std::abs (a.refFreq - drawRef) > 1e-9)
                            {
                                a.refFreq = drawRef;
                                changed = true;
                            }
                }
            }
            else if (! ids.empty())
            {
                // the Live tab: the selected arcs (the old behaviour)
                juce::ScopedLock l(dataLock);
                for (auto& a : curPage().arcs)
                    if (std::find(ids.begin(), ids.end(), a.id) != ids.end()
                        && std::abs (a.refFreq - drawRef) > 1e-9)
                    {
                        a.refFreq = drawRef;
                        changed = true;
                    }
            }
            if (! changed) return;
            // WP7: the slot Ref is part of the captured material's identity.
            // Invalidate an extraction source before publishing the new Ref.
            if (drawMatMode == 1 && document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size())
                invalidateSampleExtractSource();
            markModelChanged();
            publishModelSnapshot (true);
            score.repaint();
        });
        pushVoice();
    };
    // U7h: the mark and the gesture edges are one change, for the reason U7g
    // found - without the edges every tick of one drag opens its own command.
    refSlider.onDragStart = [this]{ beginEdit ("Ref"); };
    refSlider.onDragEnd   = [this]{ endEdit(); };
    tempoSlider.setNormalisableRange
        (juce::NormalisableRange<double> (upic::sequence_transport::kMinTempoBpm,
                                          upic::sequence_transport::kMaxTempoBpm,
                                          upic::sequence_transport::kTempoIntervalBpm,
                                          upic::sequence_transport::kTempoSkew));
    tempoSlider.setValue (120.0, juce::dontSendNotification);
    tempoSlider.setName ("tempoSlider");
    tempoSlider.setTooltip (upic::sequence_transport::tempoTooltip());
    // U7g: the page's tempo is document state - the codec saves it
    // (PageCodec.h:61) and the exporter reads it (MainComponentExport.cpp:310) -
    // but the audio path never does, so this handler needs a mark and no publish.
    // Before it had neither: turning the knob moved the page and left the document
    // looking saved, so the change could not be undone and raised no save prompt.
    // The guard is the other half of the row. A command commits on the handler's
    // word, not on a comparison of what it captured (CommandDispatcher.h:87-91),
    // so a tick landing on the tempo the page already holds would still be a
    // labelled step - the fault U7f named, arriving here by a different door.
    tempoSlider.onValueChange = [this]
    {
        runEdit ("Tempo", [this]
        {
            const double bpm = (double) tempoSlider.getValue();
            {
                const juce::ScopedLock sl (dataLock);
                if (std::abs (curPage().tempoBpm - bpm) < 1e-6) return;
                curPage().tempoBpm = bpm;
            }
            markModelChanged();
        });
        refreshBoxes();
    };
    // A drag is one edit: its ticks join the command the gesture opened, the shape
    // pmFeedbackSlider uses above. The tempo's own interval is 1 BPM, so the
    // tolerance in the guard is far under a real step and far over the noise.
    tempoSlider.onDragStart = [this] { beginEdit ("Tempo"); };
    tempoSlider.onDragEnd   = [this] { endEdit(); };
}

void MainComponent::buildPmControls()
{
    // R5.10: the phase modulation panel's description
    // (Source/PhaseModulation.h) owns the words, the domains and the lists.
    namespace pm = upic::phase_modulation;
    pmRatioSlider.setName ("pmRatioSlider");
    pmRatioSlider.setNormalisableRange (juce::NormalisableRange<double> (pm::kRatioMin, pm::kRatioMax,
                                                                       pm::kRatioInterval, pm::kRatioSkew));
    pmRatioSlider.setValue (pm::kDefaultRatio, juce::dontSendNotification);
    pmIndexSlider.setName ("pmIndexSlider");
    pmIndexSlider.setNormalisableRange (juce::NormalisableRange<double> (pm::kIndexMin, pm::kIndexMax,
                                                                        pm::kIndexInterval, pm::kIndexSkew));
    pmIndexSlider.setValue (pm::kDefaultIndex, juce::dontSendNotification);
    pmFeedbackSlider.setNormalisableRange (juce::NormalisableRange<double> (pm::kFeedbackMin, pm::kFeedbackMax,
                                                                             pm::kFeedbackInterval, pm::kFeedbackSkew));
    pmFeedbackSlider.setValue (pm::kDefaultFeedback, juce::dontSendNotification);
    // U7e: the mark comes first and the stamp says continuous. The feedback tap is
    // re-derived from the snapshot's arc on every render (UpicEngine.cpp:476), so the
    // handover needs no engine restart, and this handler runs on every tick of a drag -
    // where a restart is a dropout on a control the ear is holding. The lock closes
    // before the mark, the shape applyStepToSelection ships at :532-545.
    pmFeedbackSlider.onValueChange = [this]{
        runEdit ("PM feedback", [this]{
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                        if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                            a.pmFeedback = pmFeedbackSlider.getValue();
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
        });
    };
    pmFeedbackSlider.onDragStart = [this]{ beginEdit ("PM feedback"); };
    pmFeedbackSlider.onDragEnd = [this]{ endEdit(); };
    pmPresetBox.addItem (pm::manualName(), pm::kManualItemId);
    for (auto& preset : pm::presets())
        pmPresetBox.addItem (preset.name, preset.itemId);
    pmPresetBox.setSelectedId (pm::kManualItemId, juce::dontSendNotification);
    for (auto& ops : pm::opsCounts())
        pmOpsBox.addItem (ops.name, pm::opsItemId (ops.count));
    pmOpsBox.setSelectedId (pm::opsItemId (2), juce::dontSendNotification);
    // names used by the selftest and UI automation
    waveBox.setName ("waveBox");
    sampleBox.setName ("sampleBox");
    pmOpsBox.setName ("pmOpsBox");
    pmPresetBox.setName ("pmPresetBox");
    pmFeedbackSlider.setName ("pmFeedbackSlider");
    // U7e: same order, and continuous for a reason the engine gives rather than by
    // analogy - the chain's topology is built per render from the snapshot's arc
    // (UpicEngine.cpp:466 reads pmOps, :518 and :537 build the chain from the local
    // ops), and the voice's own ops latch (UpicEngine.h:356, written at :475) is read
    // by nobody, so a new count is in force without a restart.
    pmOpsBox.onChange = [this]
    {
        runEdit ("PM operators", [this]{
            const int ops = pm::opsCountForItemId (pmOpsBox.getSelectedId());
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                        if (std::find (ids.begin(), ids.end(), a.id) != ids.end() && a.mode == 3)
                            a.pmOps = ops;
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
        });
    };
    pmImportBtn.onClick = [this]{
        // R7.3: the picker keeps the chooser alive; the safe pointer covers
        // the case that the window is gone before the selection arrives.
        juce::Component::SafePointer<MainComponent> sp (this);
        upic::file_picker::openFile ("Import PM preset", juce::File(), "*.upicpm;*.preset",
                                     [sp] (const juce::URL& url) {
            if (sp == nullptr) return;
            // v1.33.4 (M17): the chooser can return a document-provider URL
            // (Android); a provider document is copied into a local file
            // first.
            upic::PickedFile picked;
            juce::String error;
            if (! upic::readPickedFile (url, picked,
                                        1024 * 1024, error))
            {
                sp->flash (error);
                return;
            }
            sp->applyPmPresetFile (picked.file);
        });
    };
    pmExportBtn.onClick = [this]{
        if (score.getSelectedArcs().empty()) { flash ("Select a PM arc first"); return; }
        const auto nativeText = buildPmPresetText (true);
        const auto legacyText = buildPmPresetText();
        if (nativeText.isEmpty() && legacyText.isEmpty()) { flash ("Selected arc is not PM"); return; }
        juce::Component::SafePointer<MainComponent> sp (this);
        const auto chooseFile = [sp] (juce::String text, juce::String extension)
        {
            if (sp == nullptr)
                return;
            upic::file_picker::saveFile ("Export PM preset", juce::File(), "*." + extension,
                [sp, text, extension] (const juce::URL& picked)
                {
                    if (sp == nullptr)
                        return;
                    const auto url = upic::pickedURLWithExtension (picked, extension);
                    if (! url.isWellFormed())
                        return;
                    juce::String error;
                    if (! upic::writePickedBytes (url, text.toRawUTF8(),
                                                  (size_t) text.getNumBytesAsUTF8(), error))
                    {
                        sp->flash (error);
                        return;
                    }
                    sp->flash ("Exported " + upic::pickedFileName (url));
                });
        };
        juce::PopupMenu formats;
        formats.addItem ("UPIC PM preset...", nativeText.isNotEmpty(), false,
                         [chooseFile, nativeText] { chooseFile (nativeText, "upicpm"); });
        formats.addItem ("Legacy 2-operator preset...", legacyText.isNotEmpty(), false,
                         [chooseFile, legacyText] { chooseFile (legacyText, "preset"); });
        formats.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pmExportBtn));
    };

    // U7e: one pick, one step, one snapshot. The four widget writes move to
    // dontSendNotification because the preset writes the arcs itself, just below: as
    // they were they left the ratio, index and feedback sliders' own handlers queued on
    // the message thread (juce::Slider's default notification is async -
    // JUCE/modules/juce_gui_basics/widgets/juce_Slider.cpp:351-361, with onValueChange
    // invoked from handleAsyncUpdate at :374), and now that those handlers mark as well,
    // each deferred call would open a command of its own and undo would need four steps
    // for one pick. refreshLibraryBoxes used to arrive through the envelope box's
    // handler; the pick still needs it, so the preset says it itself. The two guards
    // stay outside the command: picking "Manual" is not an edit and must not leave an
    // empty step on the history.
    pmPresetBox.onChange = [this]
    {
        const int sel = pmPresetBox.getSelectedId();
        if (pm::isManualItem (sel)) return;
        const auto* preset = pm::presetForItemId (sel);
        if (preset == nullptr) return;
        runEdit ("PM preset", [this, preset]{
            const double ratio = preset->ratio, idx = preset->index, fb = preset->feedback;
            const int envId = preset->indexEnv;
            // the preset also sets the current voice, so the next PM arc drawn
            // is born with it (whether or not an arc is selected)
            pmRatioSlider.setValue (ratio, juce::dontSendNotification);
            pmIndexSlider.setValue (idx, juce::dontSendNotification);
            { int ei = 1; for (size_t j = 0; j < envelopes.size(); ++j) if (envelopes[j].id == envId) { ei = (int) j + 2; break; } pmIndexEnvBox.setSelectedId (ei, juce::dontSendNotification); }
            pmFeedbackSlider.setValue (fb, juce::dontSendNotification);
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                    {
                        if (std::find (ids.begin(), ids.end(), a.id) == ids.end()) continue;
                        if (a.mode != 3) continue;
                        a.pmRatio = ratio; a.pmIndex = idx; a.pmIndexEnv = envId; a.pmFeedback = fb;
                    }
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
            refreshLibraryBoxes();
        });
    };
    // U7e: the ratio is read from the snapshot's arc every render
    // (UpicEngine.cpp:478-485), so continuous is the right stamp, and the drag hooks
    // keep a sweep of the knob as one step instead of one step per tick.
    pmRatioSlider.onValueChange = [this]{
        runEdit ("PM ratio", [this]{
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                        if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                            a.pmRatio = pmRatioSlider.getValue();
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
        });
    };
    pmRatioSlider.onDragStart = [this]{ beginEdit ("PM ratio"); };
    pmRatioSlider.onDragEnd = [this]{ endEdit(); };
    // U7e: the index is re-derived the same way (UpicEngine.cpp:478-485).
    pmIndexSlider.onValueChange = [this]{
        runEdit ("PM index", [this]{
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                        if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                            a.pmIndex = pmIndexSlider.getValue();
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
        });
    };
    pmIndexSlider.onDragStart = [this]{ beginEdit ("PM index"); };
    pmIndexSlider.onDragEnd = [this]{ endEdit(); };
}

void MainComponent::buildAdditiveControls()
{
    // U9g: the Bank tab's card. The domains are the voice's own
    // (Source/AdditiveVoice.h), so a dial cannot offer a value the codec would
    // refuse on the way back in.
    namespace additive = upic::additive;

    addCountSlider.setName ("addCountSlider");
    addCountSlider.setNormalisableRange (juce::NormalisableRange<double> (1.0,
                                          (double) additive::kMaxPartials, 1.0));
    addCountSlider.setValue (8.0, juce::dontSendNotification);

    addBaseSlider.setName ("addBaseSlider");
    addBaseSlider.setNormalisableRange (juce::NormalisableRange<double> (additive::kRatioMin,
                                          additive::kRatioMax, 0.01, 0.35));
    addBaseSlider.setValue (1.0, juce::dontSendNotification);
    addBaseSlider.setTextValueSuffix ("x");

    addRolloffSlider.setName ("addRolloffSlider");
    addRolloffSlider.setNormalisableRange (juce::NormalisableRange<double> (additive::kRolloffMin,
                                          additive::kRolloffMax, 0.01, 0.6));
    addRolloffSlider.setValue (0.5, juce::dontSendNotification);

    addOddBtn.setName ("addOddBtn");
    addNormBtn.setName ("addNormBtn");
    addOddBtn.setClickingTogglesState (true);
    addNormBtn.setClickingTogglesState (true);
    addNormBtn.setToggleState (true, juce::dontSendNotification);

    // Every write is filtered on mode 5. The bank fields are part of
    // Arc::operator==, so an unfiltered sweep of a dial would mark arcs changed
    // that the dial cannot sound - and put them in the undo history for it.
    auto applyBank = [this] (const char* what, std::function<void (upic::Arc&)> write)
    {
        if (score.getSelectedArcs().empty())
        {
            // U9g: nothing selected means no arc to write, but the card still
            // holds the bank the next one is born with - the same half of the rule
            // the PM dials follow, so it is pushed either way.
            flash ("Select a Bank arc first");
            pushVoice();
            return;
        }
        runEdit (what, [this, write]
        {
            const auto ids = score.getSelectedArcs();
            {
                const juce::ScopedLock sl (dataLock);
                for (auto& a : curPage().arcs)
                    if (a.mode == 5
                        && std::find (ids.begin(), ids.end(), a.id) != ids.end())
                        write (a);
            }
            markModelChanged();
            publishModelSnapshot (true);
            pushVoice();
        });
    };

    // The bank is rebuilt from the snapshot's arc on every render (the engine's
    // mode-5 branch makes its Preset per block), so a dial is continuous and a
    // drag is one undo step rather than one per tick. pushVoice carries the card to
    // the score so a stroke drawn afterwards is born with the bank on show; the
    // host's own material is a separate domain and takes the bank through
    // material_inspector::hostMaterialModeFor.
    addCountSlider.onValueChange = [this, applyBank]
    {
        applyBank ("Bank partials", [this] (upic::Arc& a)
            { a.addCount = (int) addCountSlider.getValue(); });
    };
    addCountSlider.onDragStart = [this] { beginEdit ("Bank partials"); };
    addCountSlider.onDragEnd   = [this] { endEdit(); };

    addBaseSlider.onValueChange = [this, applyBank]
    {
        applyBank ("Bank ratio base", [this] (upic::Arc& a)
            { a.addRatioBase = addBaseSlider.getValue(); });
    };
    addBaseSlider.onDragStart = [this] { beginEdit ("Bank ratio base"); };
    addBaseSlider.onDragEnd   = [this] { endEdit(); };

    addRolloffSlider.onValueChange = [this, applyBank]
    {
        applyBank ("Bank rolloff", [this] (upic::Arc& a)
            { a.addRolloff = addRolloffSlider.getValue(); });
    };
    addRolloffSlider.onDragStart = [this] { beginEdit ("Bank rolloff"); };
    addRolloffSlider.onDragEnd   = [this] { endEdit(); };

    addOddBtn.onClick = [this, applyBank]
    {
        const bool on = addOddBtn.getToggleState();
        applyBank ("Bank odd partials only", [on] (upic::Arc& a) { a.addOddOnly = on; });
    };
    addNormBtn.onClick = [this, applyBank]
    {
        const bool on = addNormBtn.getToggleState();
        applyBank ("Bank normalisation", [on] (upic::Arc& a) { a.addNormalise = on; });
    };
}

void MainComponent::applyBankVoice (upic::Arc& a) const
{
    // U9g: the door every "an arc is being made on the bank layer" site uses. The
    // reading is the card's, because the card is what the user sees; the count is
    // clamped the way the dial was built, so a card left untouched at its floor
    // still gives an arc with one partial rather than the silent none.
    a.addCount     = juce::jlimit (1, upic::additive::kMaxPartials, (int) addCountSlider.getValue());
    a.addRatioBase = addBaseSlider.getValue();
    a.addRolloff   = addRolloffSlider.getValue();
    a.addOddOnly   = addOddBtn.getToggleState();
    a.addNormalise = addNormBtn.getToggleState();
}

void MainComponent::buildSampleControls()
{
    // R5.10: the panel's description (Source/SampleMaterial.h) owns the
    // words, the domains and the lists.
    namespace sm = upic::sample_material;
    sampleBox.onChange = [this]
    {
        int i = sm::slotIndexForItemId (sampleBox.getSelectedId());
        if (i >= 0 && i < (int) sampleSlots.size()) document.selection().sampleSlot = i;
        // v1.26: the slot is an arc setting too - changing it with a
        // multi-selection assigns the slot to every selected sample arc.
        const auto ids = score.getSelectedArcs();
        if (! ids.empty() && document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size())
        {
            const int sid = sampleSlots[(size_t) document.selection().sampleSlot].id;
            {
                const juce::ScopedLock sl (dataLock);
                for (auto& a : curPage().arcs)
                    if (a.mode == 1
                        && std::find (ids.begin(), ids.end(), a.id) != ids.end())
                        a.sampleId = sid;
            }
            publishModelSnapshot();
        }
        updateSampleView(); pushVoice();
        // M5: the Sample tab's Ref is the slot's, and the material's
        // buttons follow the slot.
        syncRefToSlot();
        updateMaterialButtons();
        levelSlider.setValue (document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size()
                                ? (double) sampleSlots[(size_t) document.selection().sampleSlot].level
                                : sm::kDefaultLevel,
                              juce::dontSendNotification);
        updateRevButton(); // v1.19: the button shows the selected slot's state
    };
    loadSampleBtn.onClick = [this]{ loadSampleIntoSlot(document.selection().sampleSlot); };

    // WP7: the cycle-aware extraction panel. The panel is built lazily when
    // it opens; this button only asks for it.
    sampleExtractBtn.setName ("sampleExtractBtn");
    sampleExtractBtn.onClick = [this]{ openSampleExtractPanel(); };

    // v1.19 (wave 17): the selected slot plays backwards. The engine mirrors
    // the material read, so the pitch modes all work unchanged. Session-only:
    // the piece format is untouched (FUTURE_IDEAS.md, UPIC-25).
    addAndMakeVisible(revBtn);
    revBtn.setName("revBtn");
    revBtn.setClickingTogglesState(true);
    revBtn.onClick = [this]{
        if (document.selection().sampleSlot < 0 || document.selection().sampleSlot >= (int) sampleSlots.size()) return;
        const bool on = revBtn.getToggleState();
        runEdit ("Reverse the material", [this, on]{
            // v1.26: the slot direction applies to the selected sample arcs too
            // (a multi-selection may use more than one slot). The selected slot
            // and the arcs' slots change under one model lock.
            const auto ids = score.getSelectedArcs();
            {
                const juce::ScopedLock sl (dataLock);
                sampleSlots[(size_t) document.selection().sampleSlot].reversed = on;
                if (! ids.empty())
                {
                    for (auto& a : curPage().arcs)
                    {
                        if (a.mode != 1
                            || std::find (ids.begin(), ids.end(), a.id) == ids.end())
                            continue;
                        for (auto& s : sampleSlots)
                            if (s.id == a.sampleId) { s.reversed = on; break; }
                    }
                }
            }
            updateRevButton();
            // WP7: reversing the material changes the captured audio. The
            // extraction source is stale until the user captures it again.
            invalidateSampleExtractSource();
            markModelChanged();  // v1.15: the material changes -> fade across it
            publishModelSnapshot(); // v1.18: the audio thread must see it now
        });
        flash(on ? "Selected slot(s): reversed" : "Selected slot(s): forward");
    };
    updateRevButton();

    // --- M5: the slot's level and the material's own edits ---
    //
    // The level is the slot's own knob (the material's loudness). It
    // changes the sound, so it travels with the piece.
    levelSlider.setName("levelSlider");
    levelSlider.setNormalisableRange (juce::NormalisableRange<double> (sm::kLevelMin, sm::kLevelMax,
                                                                     sm::kLevelInterval, sm::kLevelSkew));
    // The slot's level is already 1.0 in the model, so this is a view-only
    // initialisation. It must not notify: a notifying setValue defers the
    // handler to a later message-thread turn, and that stale callback would
    // then invalidate a sample-extraction preview armed after the widget was
    // built (WP7: the extraction follows the material's identity).
    levelSlider.setValue (sm::kDefaultLevel, juce::dontSendNotification);
    levelSlider.setTooltip ("The slot's level - how loud the material is "
                            "(1 = as it was loaded)");
    levelSlider.onValueChange = [this]{
        if (document.selection().sampleSlot < 0 || document.selection().sampleSlot >= (int) sampleSlots.size()) return;
        const float v = (float) levelSlider.getValue();
        runEdit ("Slot level", [this, v]{
            {
                juce::ScopedLock l (dataLock);
                sampleSlots[(size_t) document.selection().sampleSlot].level = v;
            }
            // WP7: the level is part of the captured material's identity. Do
            // not leave an extraction preview pointing at the old take.
            invalidateSampleExtractSource();
            markModelChanged();       // the level changes the sound
            publishModelSnapshot();   // the audio thread must see it now
        });
    };
    levelSlider.onDragStart = [this]{ beginEdit ("Slot level"); };
    levelSlider.onDragEnd = [this]{ endEdit(); };

    // The material's edits. They are not a rewrite of the audio: the
    // normalise is a gain, the fades and the trim are read parameters, so
    // they can be undone (the app's undo stack and the Reset button).
    normMatBtn.setName ("normMatBtn");
    normMatBtn.onClick = [this]{ editMaterial (1); };
    fadeMatBtn.setName ("fadeMatBtn");
    fadeMatBtn.onClick = [this]{ editMaterial (2); };
    resetMatBtn.setName ("resetMatBtn");
    resetMatBtn.onClick = [this]{ editMaterial (3); };
    updateMaterialButtons();

    // v1.10: the sample pitch mode mirrors the live pitch selector - the
    // original varispeed stays the default; granular (stretch) maps the slot
    // onto the arc, granular (no stretch) changes the length with pitch, and
    // the phase vocoder keeps the slot's playback length intact.
    // Session-only, like the live pitch mode.
    samplePitchLab.setName("samplePitchLab");
    samplePitchBox.setName("samplePitchBox");
    for (auto& mode : sm::pitchModes())
        samplePitchBox.addItem (mode.name, sm::pitchItemId (mode.mode));
    samplePitchBox.setSelectedId (sm::kDefaultPitchItemId, juce::dontSendNotification);
    score.sampleGranularTab = sm::usesGranularTab (samplePitchBox.getSelectedId());
    samplePitchBox.onChange = [this]
    {
        const int pm = sm::pitchModeForItemId (samplePitchBox.getSelectedId());
        runEdit ("Sample pitch", [this, pm]{
            // v1.33.4 (M21): the vocoder's working memory is prepared BEFORE the
            // audio thread can see the new mode
            prepareVocodersIfNeeded (pm, applicationAudio->engine.getLivePitchMode());
            applicationAudio->engine.setSamplePitchMode(pm);
            applicationAudio->scrubEngine.setSamplePitchMode(pm);
            score.sampleGranularTab = sm::usesGranularTab (samplePitchBox.getSelectedId());
            markModelChanged(); // v1.15: the sample voices re-anchor -> fade across it
        });
        flash("Sample pitch: " + samplePitchBox.getText());
    };
}

void MainComponent::buildLiveInputControls()
{
    // --- v1.4 live input: monitor toggle, capture toggle, input gain ---
    // P6: a parameter switch - the tick box. The name is set so the caption
    // can say what the switch does without moving the control's identity.
    monBtn.setName ("monBtn");
    upic::buttonIcons::declareToggleRole (monBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the input is monitored", "the input is not monitored");
    monBtn.onClick = [this]{
        if (! monBtn.getToggleState()) { applicationAudio->monitoring = false; return; }
        ensureLiveInputFor([this](bool ok){
            if (ok) applicationAudio->monitoring = true;
            else monBtn.setToggleState (false, juce::dontSendNotification);
        });
    };
    capBtn.setClickingTogglesState(true);
    capBtn.setName("capBtn");
    // v1.33.3: the capture button is green, and red while it records - the
    // button's text turns into "Stop" and the toggle state is on.
    capBtn.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2a6a3a));
    capBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff6a2a2a));
    capBtn.onClick = [this]{
        if (! capBtn.getToggleState())
        {
            if (applicationAudio->capturing.load()) requestCaptureStop(1);
            capBtn.setButtonText(upic::live_input::captureText());
            return;
        }
        ensureLiveInputFor([this](bool ok){
            if (ok) startCapture();
            else capBtn.setToggleState (false, juce::dontSendNotification);
        });
    };
    inGainSlider.setName("inGainSlider");
    inGainSlider.setRange(upic::live_input::kInputGainMin, upic::live_input::kInputGainMax,
                           upic::live_input::kInputGainInterval);
    inGainSlider.setValue(upic::live_input::kDefaultInputGain, juce::dontSendNotification);
    inGainSlider.onValueChange = [this]{ applicationAudio->inputGain = (float) inGainSlider.getValue(); };

    // v1.31 (U4): the digitised wave page. The real UPIC could fill the
    // wavetable from a recording (Xenakis sampled the bulls for
    // Taurhiphanie). Here the selected sample slot becomes a wavetable: the
    // whole take is resampled into one loop of the oscillator.
    waveFromSlotBtn.setName("waveFromSlotBtn");
    waveFromSlotBtn.onClick = [this]{ waveFromSelectedSlot(); };

    slotLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    slotLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().secondary));
    pmRatioLab.setText ("Ratio", juce::dontSendNotification); pmIndexLab.setText ("Index", juce::dontSendNotification);
    // F11: the tempo group's disclosure toggle is captioned "Tempo", so the
    // control's own label carries the unit instead of repeating it.
    tempoLab.setText ("BPM", juce::dontSendNotification); tempoLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    refLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().secondary));
    samplePitchLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    samplePitchLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().secondary));
    inGainLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    inGainLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().secondary));
    matHintLab.setText("Osc: draw arcs on the wavetable\n"
                       "Wave = carrier, Env = amplitude",
                       juce::dontSendNotification);
    matHintLab.setFont (upic::type_theme::font (upic::type_theme::look().hint));
    matHintLab.setJustificationType(juce::Justification::topLeft);
    matHintLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().dim));

    timeLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    timeLab.setFont (upic::type_theme::font (upic::type_theme::look().heading));
    timeLab.setJustificationType(juce::Justification::centredRight);
    statusLab.setName ("statusLab");
    statusLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().hint));
    statusLab.setFont (upic::type_theme::font (upic::type_theme::look().hint));
    statusLab.setJustificationType(juce::Justification::centredRight);
}

//==============================================================================
// The collapse controls: four buttons in the permanent strip that put the
// tool surfaces away.
//
// They are view state only - nothing here is a command, an undo step or a
// model change. The piece, the undo history and the audio are untouched.
//
//   closeToolPanels()       every floating tool surface goes, each through
//                           its own close path, and the bottom envelope and
//                           waveform editor panels go through their Wave/Env
//                           view toggles; the destructive clear-page
//                           confirmation is a question, not a tool, and stays.
//   toggleToolPanels()      the Panels button: when a panel is open it is the
//                           close path above; when the panels are already
//                           closed it brings the envelope and waveform panels
//                           back. The button face follows the closed state.
//   setToolsCollapsed(on)   every toolbar card folds to its header without
//                           touching the user's fold levels; a second press
//                           brings the cards back exactly as they were.
//   setCanvasLayersHidden   the canvas's guide layers (the grid, the
//                           on-canvas hints and the sieve/zone guides) go.
//   closeAllTools()         the three at once.

void MainComponent::raiseCollapseControls()
{
    // An open tool surface is a full-window child brought to the front. The
    // four collapse controls are the way out of it, so they stand above it.
    // The modal questions stay above the strip.
    //
    // Opening a surface changes what Panels has to close, so the Panels face
    // is refreshed here too - every tool-show path already calls this.
    syncPanelsToggle();
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Phase 3: the lab workspace is a full-window surface above the shell's
    // strip. Lifting the collapse controls here would put them over the lab.
    if (activeWorkspace == Workspace::lab)
        return;
#endif
    if (clearOverlay.isVisible())
        return;
#if GUERRERO_INTEGRATION
    if (guerreroOverlay != nullptr && guerreroOverlay->isVisible())
        return;
#endif
    // The amplitude-table and arc-group overlays cover the whole window and
    // have their own Close/backdrop dismissal. Lifting the strip's collapse
    // controls above them made the disabled-looking background buttons
    // highlight on hover while the overlay was open (M38), so keep them below
    // the overlay.
    if (ampTableEd.isVisible() || groupPanel.isVisible())
        return;
    for (auto* b : { &closePanelsBtn, &collapseToolsBtn, &hideLayersBtn, &closeAllToolsBtn })
        b->toFront (false);
}

bool MainComponent::anyToolSurfaceOpen() const
{
    // Every floating tool surface Panels closes, in the order closeToolPanels
    // closes them. The hints are not counted: they have their own toggle, and
    // the Panels face is about the tool panels.
    return freqTableEd.isVisible()
        || ampTableEd.isVisible()
        || groupPanel.isVisible()
        || seqPanel.isVisible()
        || perfView.isVisible()
        || (channelPanel != nullptr && channelPanel->isVisible())
        || (sampleExtractPanel != nullptr && sampleExtractPanel->isVisible())
        || audioOverlay.isVisible()
        || settingsOverlay.isVisible()
        || toolOptionsPopup.isVisible()
        || waveToolsPopup.isVisible()
        || envToolsPopup.isVisible()
#if GUERRERO_INTEGRATION
        || guerreroWorkbench.isVisible()
#endif
        ;
}

bool MainComponent::anyPanelOpen() const
{
    // What a Panels press acts on: the editor panels, the hints and every
    // floating tool surface. Only when none of them is open does the press
    // read as "bring the envelope and waveform panels back".
    return showWaveEd || showEnvEd || showHints || hintsDrawer.isVisible()
        || anyToolSurfaceOpen();
}

bool MainComponent::toolPanelsClosed() const
{
    // The face's own state: the tool panels it puts away (the envelope and
    // waveform editor panels and every floating tool surface) are closed.
    // The hints have their own toggle and do not hold the face dark.
    return ! showWaveEd && ! showEnvEd && ! anyToolSurfaceOpen();
}

void MainComponent::syncPanelsToggle()
{
    closePanelsBtn.setToggleState (toolPanelsClosed(), juce::dontSendNotification);
}

void MainComponent::toggleToolPanels()
{
    if (! anyPanelOpen())
    {
        // Nothing is open: the press brings the envelope and waveform panels
        // back the way the Wave and Env toggles do.
        showWaveEd = true;
        showEnvEd  = true;
        waveTog.setToggleState (true, juce::dontSendNotification);
        envTog.setToggleState  (true, juce::dontSendNotification);
        resized();
        flash ("The envelope and waveform panels are back");
        return;
    }

    closeToolPanels();
}

void MainComponent::applyCanvasLayers()
{
    // The grid and the guides follow the Layers switch; the on-canvas hint
    // text follows the Layers switch AND the Hints toggle. The workspace
    // canvases show the same view layers as the app's own canvas.
    const bool gridOn  = ! canvasLayersHidden;
    const bool hintsOn = showHints && ! canvasLayersHidden;
    const bool geomOn  = score.getSnapToGeometry();
    auto apply = [gridOn, hintsOn, geomOn] (ScoreEditor& ed)
    {
        ed.setShowGrid (gridOn);
        ed.setShowGuides (gridOn);
        ed.setShowHints (hintsOn);
        ed.setSnapToGeometry (geomOn);
    };
    apply (score);
    for (auto& c : workspaceScores)
        if (c != nullptr) apply (*c);
}

void MainComponent::setSnapToGeometryUi (bool on)
{
    snapToGeoBtn.setToggleState (on, juce::dontSendNotification);
    toolOptionsPopup.setSnapToGeometry (on);
    score.setSnapToGeometry (on);
    for (auto& c : workspaceScores)
        if (c != nullptr) c->setSnapToGeometry (on);
}

void MainComponent::applyDrawingFeedback()
{
    const bool audible = liveAuditionBtn.getToggleState() && ! pluginMode_;
    score.setShowIntensity (intensityDisplayBtn.getToggleState());
    score.setLiveAudition (audible);
    for (auto& canvas : workspaceScores)
    {
        canvas->setShowIntensity (intensityDisplayBtn.getToggleState());
        canvas->setLiveAudition (audible);
    }
    if (! audible)
    {
        applicationAudio->audioRuntime.stopDrawingTone();
        drawingToneCanvas = nullptr;
    }
}

void MainComponent::applyBandVisibility()
{
    workspace.setBandShown (pieceBandBtn.getToggleState());
}

void MainComponent::applyBandVoice()
{
    // A separate order from the one above: this moves no rect, changes no page and hides
    // nothing. Whether the band's room is on offer and whether its voice is are two
    // questions a musician answers differently.
    workspace.setBandSpoken (pieceVoiceBtn.getToggleState());
}

void MainComponent::wireDrawingFeedback (ScoreEditor& canvas)
{
    canvas.setShowIntensity (intensityDisplayBtn.getToggleState());
    canvas.setLiveAudition (! pluginMode_ && liveAuditionBtn.getToggleState());
    canvas.onDrawingTone = [this, &canvas] (double hz, float intensity)
    {
        updateDrawingTone (canvas, hz, intensity);
    };
}

void MainComponent::updateDrawingTone (ScoreEditor& canvas, double hz, float intensity)
{
    if (hz <= 0.0)
    {
        if (drawingToneCanvas.getComponent() == &canvas)
        {
            applicationAudio->audioRuntime.stopDrawingTone();
            drawingToneCanvas = nullptr;
        }
        return;
    }
    if (pluginMode_ || canvas.getPeer() == nullptr || ! canvas.isShowing()
        || ! liveAuditionBtn.getToggleState() || ! applicationAudio->audioRuntime.audioIsPrepared()) return;
    drawingToneCanvas = &canvas;
    applicationAudio->audioRuntime.setDrawingTone (hz, intensity);
}

void MainComponent::repaintReferenceLayers()
{
    score.repaint();
    for (auto& canvas : workspaceScores) canvas->repaint();
}

void MainComponent::showReferenceLayers()
{
    using Source = upic::score_render::ReferenceLayer::Source;
    enum { toggleOnion = 1, previous, next, loadImage, lockImage, fitImage, placeImage, removeImage,
           firstOnionOpacity = 20, firstImageOpacity = 40, firstPage = 100 };
    juce::PopupMenu menu, sources, onionOpacity, imageOpacity;
    std::vector<int> pageIds;
    std::optional<upic::Underlay> underlay;
    int pageId = 0;
    {
        const juce::ScopedLock lock (dataLock);
        pageId = curPage().id;
        underlay = curPage().underlay;
        sources.addItem (previous, "Previous page", true, referenceLayer.source == Source::previous);
        sources.addItem (next, "Next page", true, referenceLayer.source == Source::next);
        for (size_t i = 0; i < pages.size(); ++i)
        {
            const int id = pages[i].id;
            if (id == pageId) continue;
            sources.addItem (firstPage + (int) pageIds.size(), "Page " + juce::String ((int) i + 1), true,
                             referenceLayer.source == Source::page && referenceLayer.pageId == id);
            pageIds.push_back (id);
        }
    }

    const std::array<int, 9> percentages { 10, 15, 25, 35, 50, 65, 75, 90, 100 };
    for (size_t i = 0; i < percentages.size(); ++i)
    {
        const int percent = percentages[i];
        const juce::String text = juce::String (percent) + "%";
        onionOpacity.addItem (firstOnionOpacity + (int) i, text, true,
                              percent == (int) std::lround (referenceLayer.opacity * 100.0));
        imageOpacity.addItem (firstImageOpacity + (int) i, text, true,
                              underlay && percent == (int) std::lround (underlay->opacity * 100.0));
    }

    menu.addItem (toggleOnion, "Onion skin", true, referenceLayer.onionEnabled);
    menu.addSubMenu ("Onion source", sources);
    menu.addSubMenu ("Onion opacity", onionOpacity);
    menu.addSeparator();
    menu.addItem (loadImage, ! underlay ? "Load reference image..." : score.hasUnderlayImage()
                               ? "Replace reference image..." : "Relocate reference image...");
    menu.addSubMenu ("Image opacity", imageOpacity, underlay.has_value());
    menu.addItem (lockImage, "Lock reference image", underlay.has_value(), underlay && underlay->locked);
    menu.addItem (fitImage, "Fit image to page", underlay && ! underlay->locked);
    menu.addItem (placeImage, "Drag image bounds", underlay && ! underlay->locked && ! canvasLayersHidden);
    menu.addItem (removeImage, "Remove reference image", underlay.has_value());

    const juce::Component::SafePointer<MainComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolOptionsPopup.referenceBtn),
        [safe, pageId, targetIds = std::move (pageIds), percentages] (int item)
        {
            if (safe == nullptr || item == 0 || safe->curPage().id != pageId) return;
            auto& view = safe->referenceLayer;
            if (item == toggleOnion) view.onionEnabled = ! view.onionEnabled;
            else if (item == previous || item == next)
            {
                view.source = item == previous ? Source::previous : Source::next;
                view.onionEnabled = true;
            }
            else if (item >= firstPage && (size_t) (item - firstPage) < targetIds.size())
            {
                view.source = Source::page;
                view.pageId = targetIds[(size_t) (item - firstPage)];
                view.onionEnabled = true;
            }
            else if (item >= firstOnionOpacity && item < firstOnionOpacity + (int) percentages.size())
                view.opacity = (float) percentages[(size_t) (item - firstOnionOpacity)] / 100.0f;
            else if (item >= firstImageOpacity && item < firstImageOpacity + (int) percentages.size())
                safe->score.setUnderlayOpacity (percentages[(size_t) (item - firstImageOpacity)] / 100.0);
            else if (item == loadImage) safe->chooseReferenceImage();
            else if (item == lockImage && safe->curPage().underlay)
                safe->score.setUnderlayLocked (! safe->curPage().underlay->locked);
            else if (item == fitImage) safe->score.fitUnderlay();
            else if (item == placeImage)
            {
                safe->closeToolOptions();
                safe->score.armUnderlayBounds();
            }
            else if (item == removeImage) safe->score.removeUnderlay();
            safe->repaintReferenceLayers();
        });
}

void MainComponent::chooseReferenceImage()
{
    const juce::Component::SafePointer<MainComponent> safe (this);
    const int pageId = curPage().id;
    const auto revision = document.revision();
    closeToolOptions();
    upic::file_picker::openFile ("Choose a reference image", upic::paths::documentsDirectory(),
                              "*.png;*.jpg;*.jpeg;*.bmp",
        [safe, pageId, revision] (const juce::URL& url)
        {
            if (safe == nullptr || url.isEmpty() || safe->curPage().id != pageId || safe->document.revision() != revision)
                return;
           #if JUCE_ANDROID
            if (url.getScheme() == "content") juce::AndroidDocumentPermission::takePersistentReadWriteAccess (url);
           #endif
            const auto path = upic::isPlainFileURL (url) ? url.getLocalFile().getFullPathName() : url.toString (true);
            safe->score.setUnderlayFile (path);
        });
}

void MainComponent::showToolOptions()
{
    toolOptionsPopup.setSettings (score.getShapeSettings());
    toolOptionsPopup.setSymmetrySettings (score.getSymmetrySettings());
    toolOptionsPopup.setStampSettings (score.getStampSettings());
    toolOptionsPopup.setSnapToGeometry (score.getSnapToGeometry());
    toolOptionsPopup.setBounds (getLocalBounds());
    toolOptionsPopup.setVisible (true);
    resized();
    toolOptionsPopup.toFront (false);
    toolOptionsPopup.grabKeyboardFocus();
    raiseCollapseControls();
}

void MainComponent::closeToolOptions()
{
    if (! toolOptionsPopup.isVisible()) return;
    toolOptionsPopup.setVisible (false);
    resized();
    syncPanelsToggle();
}

void MainComponent::showWaveTools()
{
    // D16: the editor may be hidden (a focus view on the envelope), so the
    // card is brought up over the whole window like the drawing tools' card.
    waveToolsPopup.setBounds (getLocalBounds());
    waveToolsPopup.setVisible (true);
    resized();
    waveToolsPopup.toFront (false);
    waveToolsPopup.grabKeyboardFocus();
    raiseCollapseControls();
}

void MainComponent::closeWaveTools()
{
    if (! waveToolsPopup.isVisible()) return;
    waveToolsPopup.setVisible (false);
    resized();
    syncPanelsToggle();
}

void MainComponent::showEnvTools()
{
    // D17: the editor may be hidden (a focus view on the wave), so the card
    // is brought up over the whole window like the other tool cards.
    envToolsPopup.setBounds (getLocalBounds());
    envToolsPopup.setVisible (true);
    resized();
    envToolsPopup.toFront (false);
    envToolsPopup.grabKeyboardFocus();
    raiseCollapseControls();
}

void MainComponent::closeEnvTools()
{
    if (! envToolsPopup.isVisible()) return;
    envToolsPopup.setVisible (false);
    resized();
    syncPanelsToggle();
}

void MainComponent::closeToolPanels()
{
    // Each surface closes the way its own close button closes it.
    closeAudioSettings();
    closeSettings();
    closeToolOptions();
    closeWaveTools();
    closeEnvTools();
    closeFreqTableEditor();
    closeAmpTableEditor();
    closeGroupPanel();
    closeSequencePanel();
    closePerformanceView();
    closeChannelPanel();
    // The panel is lazy: when it was never opened there is nothing to
    // close (and nothing to publish).
    if (sampleExtractPanel != nullptr)
        closeSampleExtractPanel();
#if GUERRERO_INTEGRATION
    closeGuerreroWorkbench();
#endif
    // The envelope and waveform panels are the bottom editor view toggles:
    // closing the panels turns both off, and their own Wave/Env toggles
    // bring them back.
    if (showWaveEd || showEnvEd || waveTog.getToggleState() || envTog.getToggleState())
    {
        showWaveEd = false;
        showEnvEd  = false;
        waveTog.setToggleState (false, juce::dontSendNotification);
        envTog.setToggleState  (false, juce::dontSendNotification);
    }
    // The hints are one view toggle: the sidebar and the drawer go together
    // when the toggle is taken down.
    if (showHints || hintsDrawer.isVisible())
    {
        showHints = false;
        hintsTog.setToggleState (false, juce::dontSendNotification);
        hintsDrawer.setVisible (false);
    }
    applyCanvasLayers();
    syncPanelsToggle();
    resized();
    flash ("Closed every open tool panel");
}

void MainComponent::setToolsCollapsed (bool on)
{
    collapseToolsBtn.setToggleState (on, juce::dontSendNotification);
    if (toolsCollapsed == on)
    {
        // A card opened from its header while Collapse is on is folded
        // again even when Collapse itself does not change state (Close all).
        if (on && ! collapsedExpandedGroups.empty())
        {
            collapsedExpandedGroups.clear();
            resized();
        }
        return;
    }

    // Collapse is the toolbar cards' view toggle only: the layout folds
    // every card (File, Transport, Sequences, ...) to its header while
    // toolsCollapsed is on, without touching the user's own fold levels,
    // the bottom editors, the open tool panels or the canvas layers. Any
    // card the user opened individually while collapsed is folded again.
    toolsCollapsed = on;
    collapsedExpandedGroups.clear();
    resized();
    flash (on ? "The toolbar cards are collapsed" : "The toolbar cards are back");
}

void MainComponent::setCanvasLayersHidden (bool on)
{
    hideLayersBtn.setToggleState (on, juce::dontSendNotification);
    if (canvasLayersHidden == on)
        return;

    canvasLayersHidden = on;
    applyCanvasLayers();
    resized();
    flash (on ? "The canvas layers are hidden" : "The canvas layers are back");
}

void MainComponent::closeAllTools()
{
    closeToolPanels();
    setToolsCollapsed (true);
    setCanvasLayersHidden (true);
    flash ("Closed every tool, collapsed the toolbar cards and hid the canvas layers");
}

//==============================================================================
// The snap-UI overflow: one 3-dot per toolbar band. The band's hidden cards
// are listed in its menu; choosing one pins it to the front of the band, so
// it comes back with as many other cards as fit. No per-card button and no
// panel: the cards themselves are the overflow.
//
// Like the rest of the view state, the pin and the menu never touch the
// piece, the undo history, the audio or the sieve.

void MainComponent::buildBandOverflowControls()
{
    for (auto& hidden : bandHiddenCards) hidden.clear();
    for (auto& b : bandOverflowBtns)
        if (b != nullptr) b->setVisible (false);
}

juce::TextButton& MainComponent::ensureBandOverflowBtn (int band)
{
    band = juce::jlimit (0, 3, band);
    auto& slot = bandOverflowBtns[(size_t) band];
    if (slot == nullptr)
    {
        slot = std::make_unique<juce::TextButton>();
        slot->setName ("bandOverflowBtn_" + juce::String (band));
        slot->setTitle ("Toolbar band " + juce::String (band + 1) + " options");
        slot->setTooltip ("Show the cards in this band that do not fit this window");
        slot->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
        upic::buttonIcons::declareRole (*slot, upic::ui_metrics::control_roles::tab);
        slot->onClick = [this, band]{ showBandOverflowMenu (band); };
        addChildComponent (*slot);
        slot->setVisible (false);
    }
    return *slot;
}

void MainComponent::showBandOverflowMenu (int band)
{
    if (band < 0 || band >= 4) return;
    const auto& hidden = bandHiddenCards[(size_t) band];
    if (hidden.empty()) return;

    juce::PopupMenu m;
    for (size_t i = 0; i < hidden.size(); ++i)
        m.addItem ((int) i + 1, groupCaption (hidden[i]));
    if (bandPins[(size_t) band].isNotEmpty())
        m.addItem (1000, "Show the band's own order again");

    auto& owner = ensureBandOverflowBtn (band);
    juce::Component::SafePointer<MainComponent> sp (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&owner),
        [sp, band] (int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r == 1000)
                sp->bandPins[(size_t) band].clear();
            else if (r >= 1 && r <= (int) sp->bandHiddenCards[(size_t) band].size())
                sp->bandPins[(size_t) band] = sp->bandHiddenCards[(size_t) band][(size_t) (r - 1)];
            sp->resized();
        });
}

void MainComponent::showTabOverflowMenu()
{
    if (tabHiddenButtons.empty())
        return;

    juce::PopupMenu m;
    for (size_t i = 0; i < tabHiddenButtons.size(); ++i)
        if (auto* b = dynamic_cast<juce::TextButton*> (tabHiddenButtons[i]))
            m.addItem ((int) i + 1, b->getButtonText(), true,
                       b->getClickingTogglesState() && b->getToggleState());

    juce::Component::SafePointer<MainComponent> sp (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tabOverflowBtn),
        [sp] (int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r >= 1 && r <= (int) sp->tabHiddenButtons.size())
                if (auto* b = dynamic_cast<juce::Button*> (
                        sp->tabHiddenButtons[(size_t) (r - 1)]))
                    b->triggerClick();
        });
}

void MainComponent::showEditorOverflowMenu (juce::TextButton& owner,
                                            const std::vector<juce::Component*>& hidden)
{
    if (hidden.empty())
        return;

    juce::PopupMenu m;
    for (size_t i = 0; i < hidden.size(); ++i)
    {
        auto* b = dynamic_cast<juce::TextButton*> (hidden[i]);
        m.addItem ((int) i + 1, b != nullptr ? b->getButtonText() : juce::String ("Preset"));
    }

    juce::Component::SafePointer<MainComponent> sp (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&owner),
        [sp, hidden] (int r)
        {
            if (sp == nullptr || r == 0) return;
            if (r >= 1 && r <= (int) hidden.size())
                if (auto* b = dynamic_cast<juce::Button*> (hidden[(size_t) (r - 1)]))
                    b->triggerClick();
        });
}

