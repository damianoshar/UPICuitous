#include "guerrero/core/EventHash.h"
#include "ModulationPanel.h"

#include "CompositionLabDocument.h"
#include "ScoreColours.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kTicksPerBeat = 960;

guerrero::RationalBeatTime beatFromDouble (double value)
{
    return guerrero::RationalBeatTime (
               static_cast<std::int64_t> (std::llround (value * kTicksPerBeat)),
               kTicksPerBeat)
        .canonical();
}

} // anonymous namespace

ModulationPanel::ModulationPanel()
{
    previewScheduler.onUpdating = [this]
    {
        status.setText ("Preview updating...", juce::dontSendNotification);
    };
    previewScheduler.onPreview = [this] { refreshPreviewNow(); };

    title.setText ("Modulate the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationField.addOption ("Transpose pitch",
                              (int) guerrero::ModulationKind::TransposePitch + 1);
    operationField.addOption ("Invert pitch",
                              (int) guerrero::ModulationKind::InvertPitch + 1);
    operationField.addOption ("Retrograde time",
                              (int) guerrero::ModulationKind::RetrogradeTime + 1);
    operationField.addOption ("Scale durations",
                              (int) guerrero::ModulationKind::ScaleDurations + 1);
    operationField.addOption ("Offset time",
                              (int) guerrero::ModulationKind::OffsetTime + 1);
    operationField.addOption ("Dynamic transpose",
                              (int) guerrero::ModulationKind::DynamicTranspose + 1);
    operationField.addOption ("Dynamic scale",
                              (int) guerrero::ModulationKind::DynamicScale + 1);
    operationField.addOption ("Set material",
                              (int) guerrero::ModulationKind::ReassignMaterial + 1);
    operationField.addOption ("Fractalize (Cantor)",
                              (int) guerrero::ModulationKind::Fractalize + 1);
    operationField.addOption ("Cycle material palette",
                              (int) guerrero::ModulationKind::CycleMaterial + 1);
    operationField.addOption ("Random weighted pitch",
                              (int) guerrero::ModulationKind::RandomWeightedPitch + 1);
    operationField.addOption ("Spline resample",
                              (int) guerrero::ModulationKind::SplineResample + 1);
    operationField.addOption ("Reverse pitch",
                              (int) guerrero::ModulationKind::ReversePitch + 1);
    operationField.addOption ("Invert pitch along axis",
                              (int) guerrero::ModulationKind::InvertPitchAlongAxis + 1);
    operationField.setSelectedId (1);
    operationField.onChange = [this]
    {
        updateFields();
        requestPreview();
    };
    operationField.setCaptionWidth (170);
    addAndMakeVisible (operationField);

    amountField.setCaptionWidth (170);
    amountField.setTooltip ("Pitch amounts are in quarter tones (2 = one semitone, "
                            "24 = one octave). Dynamic scale and transpose affect every level of a held note. "
                            "A scale of zero silences the entire note.");
    amountField.setValue (2.0);
    addAndMakeVisible (amountField);

    centreField.setCaptionWidth (170);
    centreField.setValue (72.0);
    addAndMakeVisible (centreField);
    endCentreField.setCaptionWidth (170);
    endCentreField.setValue (72.0);
    endCentreField.setTooltip ("Pitch axis at the end of the selected beat range. "
                               "If no range is entered, use the end of the matching passage.");
    addChildComponent (endCentreField);

    materialField.setCaptionWidth (170);
    materialField.setValue (0.0);
    addAndMakeVisible (materialField);

    for (auto* field : { &amountField, &centreField, &endCentreField, &materialField })
    {
        field->onValueChanged = [this] { requestPreview(); };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
    }

    paletteLabel.setText ("Material palette (click a colour to target)",
                          juce::dontSendNotification);
    paletteLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    paletteLabel.setColour (juce::Label::textColourId,
                            compositionlab::ui::labDimTextColour());
    addAndMakeVisible (paletteLabel);
    for (int i = 0; i < 6; ++i)
    {
        auto& swatch = swatchButtons[i];
        swatch.setButtonText (juce::String (i));
        swatch.setTooltip ("Target material " + juce::String (i)
                           + " (the score's material palette colour)");
        swatch.onClick = [this, i] { selectSwatch (i); };
        addAndMakeVisible (swatch);
    }
    paletteField.setInputRestrictions (32, "0123456789");
    paletteField.setTooltip ("Materials rotated by Cycle material palette; "
                             "leave empty to refuse the preview.");
    paletteField.setItems ({"0", "1", "2", "3", "4", "5"});
    paletteField.onItemsChanged = [this] { requestPreview(); };
    addAndMakeVisible (paletteField);

    seedField.setCaptionWidth (170);
    seedField.setValue (12345.0);
    seedField.setTooltip ("Seed for the weighted random pitch offsets; the same "
                          "seed always gives the same result.");
    addAndMakeVisible (seedField);

    weightField.setCaptionWidth (170);
    weightField.setValue (0.5);
    weightField.setTooltip ("Weight 0 is uniform; higher weights favour small "
                            "pitch offsets.");
    addAndMakeVisible (weightField);

    resampleStepsField.setCaptionWidth (170);
    resampleStepsField.setValue (16.0);
    resampleStepsField.setTooltip ("Number of evenly spaced events written "
                                   "across the selection span (2..256).");
    addAndMakeVisible (resampleStepsField);

    splineField.addOption ("Natural cubic", 1);
    splineField.addOption ("Catmull-Rom", 2);
    splineField.setSelectedId (1);
    splineField.setCaptionWidth (170);
    splineField.onChange = [this]
    {
        updateFields();
        requestPreview();
    };
    addAndMakeVisible (splineField);

    tensionField.setCaptionWidth (170);
    tensionField.setValue (0.5);
    tensionField.setTooltip ("Catmull-Rom tension (0..1).");
    addAndMakeVisible (tensionField);

    for (auto* field : { &seedField, &weightField, &resampleStepsField,
                         &tensionField })
    {
        field->onValueChanged = [this] { requestPreview(); };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
    }

    selectionTitle.setText ("Selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);
    tintButton.setTooltip ("Limit modulation to the selected primary-layer events. Voice, material and beat filters still apply.");
    tintButton.onClick = [this]
    {
        auto ids = getSelectedPrimaryIds ? getSelectedPrimaryIds() : std::vector<guerrero::EventId> {};
        if (ids.empty())
        {
            status.setText ("Select primary-layer events only. The current filters are unchanged.", juce::dontSendNotification);
            return;
        }
        std::sort (ids.begin(), ids.end());
        ids.erase (std::unique (ids.begin(), ids.end()), ids.end());
        cancelPreview();
        setTint (std::move (ids));
        refreshPreviewNow();
    };
    clearTintButton.setEnabled (false);
    clearTintButton.setTooltip ("Cancel the temporary group and restore the original material colours");
    clearTintButton.onClick = [this] { cancelPreview(); };
    addAndMakeVisible (tintButton);
    addAndMakeVisible (clearTintButton);

    voicesField.setInputRestrictions (32, "0123456789");
    voicesField.setTooltip ("Add voice numbers; leave the list empty for all voices.");
    voicesField.onItemsChanged = [this] { requestPreview(); };
    addAndMakeVisible (voicesField);

    materialsField.setInputRestrictions (32, "0123456789");
    materialsField.setTooltip ("Add material numbers; leave the list empty for all materials.");
    materialsField.onItemsChanged = [this] { requestPreview(); };
    addAndMakeVisible (materialsField);

    fromField.setCaptionWidth (170);
    fromField.setOptional (true);
    fromField.clearValue();
    fromField.setTooltip ("Leave empty to start at the beginning of the document.");
    addAndMakeVisible (fromField);

    toField.setCaptionWidth (170);
    toField.setOptional (true);
    toField.clearValue();
    toField.setTooltip ("Leave empty to select to the end of the document.");
    addAndMakeVisible (toField);

    for (auto* field : { &fromField, &toField })
    {
        field->onValueChanged = [this] { requestPreview(); };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
    }

    replayButton.setTooltip ("Choose a recorded modulation and the score saved before it was applied");
    replayButton.onClick = [this] { chooseSavedModulation(); };
    replayButton.setEnabled (false);
    addAndMakeVisible (replayButton);

    applyButton.setTooltip ("Apply the previewed modulation as one undo step");
    applyButton.onClick = [this] { apply(); };
    cancelButton.setTooltip ("Cancel a pending preview and clear the preview overlay");
    cancelButton.onClick = [this] { cancelPreview(); };
    undoButton.setTooltip ("Undo the last document change (shared history)");
    undoButton.onClick = [this] { undo(); };
    addAndMakeVisible (applyButton);
    addAndMakeVisible (cancelButton);
    addAndMakeVisible (undoButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Change a value to preview; Apply commits one undo step.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    updateFields();
}

void ModulationPanel::setTint (std::vector<guerrero::EventId> ids)
{
    if (tintIds == ids)
        return;
    tintIds = std::move (ids);
    clearTintButton.setEnabled (! tintIds.empty());
    selectionTitle.setText (tintIds.empty() ? juce::String ("Selection")
                                            : "Tinted " + juce::String ((int) tintIds.size()),
                            juce::dontSendNotification);
    if (onTintChanged)
        onTintChanged (tintIds);
}

void ModulationPanel::setComposition (guerrero::Composition* newComposition)
{
    setTint ({});
    composition = newComposition;
    ++documentContext;
    replayButton.setEnabled (composition != nullptr && ! composition->modulations.empty());
    const bool hadPreview = previewActive || previewScheduler.isPending();
    previewScheduler.cancel();
    previewActive = false;
    showingReplay = false;
    applyButton.setEnabled (true);
    previewResult = {};
    if (hadPreview)
        notifyPreviewChanged();
    status.setText ("Change a value to preview; Apply commits one undo step.",
                    juce::dontSendNotification);
}

const std::vector<guerrero::MusicalEvent>* ModulationPanel::previewEvents() const
{
    return previewActive ? &previewResult.events : nullptr;
}

std::size_t ModulationPanel::previewAffectedCount() const noexcept
{
    return previewActive ? previewResult.provenance.changedEvents : 0;
}

void ModulationPanel::discardPreview()
{
    setTint ({});
    const bool pending = previewScheduler.isPending();
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    previewActive = false;
    showingReplay = false;
    applyButton.setEnabled (true);
    previewResult = {};
    if (pending && status.getText().startsWith ("Preview updating"))
        status.setText ("Preview cancelled.", juce::dontSendNotification);
    if (hadPreview)
        notifyPreviewChanged();
}

void ModulationPanel::notifyPreviewChanged()
{
    if (onPreviewChanged)
        onPreviewChanged();
}

void ModulationPanel::requestPreview()
{
    previewScheduler.request();
}

void ModulationPanel::updateFields()
{
    const auto kind = (guerrero::ModulationKind) (operationField.getSelectedId() - 1);
    const bool usesAmount = kind == guerrero::ModulationKind::TransposePitch
                            || kind == guerrero::ModulationKind::ScaleDurations
                            || kind == guerrero::ModulationKind::OffsetTime
                            || kind == guerrero::ModulationKind::DynamicTranspose
                            || kind == guerrero::ModulationKind::DynamicScale
                            || kind == guerrero::ModulationKind::Fractalize
                            || kind == guerrero::ModulationKind::CycleMaterial
                            || kind
                                   == guerrero::ModulationKind::RandomWeightedPitch;
    amountField.setFieldEnabled (usesAmount);
    if (kind == guerrero::ModulationKind::OffsetTime)
    {
        amountField.setUnit ("beats");
        amountField.setStep (0.25);
        amountField.setDecimals (2);
    }
    else if (kind == guerrero::ModulationKind::ScaleDurations
             || kind == guerrero::ModulationKind::DynamicScale)
    {
        amountField.setUnit ("x");
        amountField.setStep (0.1);
        amountField.setDecimals (2);
    }
    else if (kind == guerrero::ModulationKind::DynamicTranspose)
    {
        amountField.setUnit ("delta");
        amountField.setStep (0.05);
        amountField.setDecimals (2);
    }
    else if (kind == guerrero::ModulationKind::Fractalize)
    {
        amountField.setUnit ("levels");
        amountField.setStep (1.0);
        amountField.setDecimals (0);
    }
    else if (kind == guerrero::ModulationKind::CycleMaterial)
    {
        amountField.setUnit ("steps");
        amountField.setStep (1.0);
        amountField.setDecimals (0);
    }
    else if (kind == guerrero::ModulationKind::RandomWeightedPitch)
    {
        amountField.setUnit ("q.t.");
        amountField.setStep (1.0);
        amountField.setDecimals (0);
    }
    else
    {
        amountField.setUnit ("q.t.");
        amountField.setStep (1.0);
        amountField.setDecimals (0);
    }
    const bool tilted = kind == guerrero::ModulationKind::InvertPitchAlongAxis;
    amountField.setVisible (! tilted);
    centreField.setCaption (tilted ? "Axis start pitch" : "Invert centre");
    centreField.setFieldEnabled (kind == guerrero::ModulationKind::InvertPitch || tilted);
    endCentreField.setVisible (tilted);
    endCentreField.setFieldEnabled (tilted);
    resized();
    materialField.setFieldEnabled (kind == guerrero::ModulationKind::ReassignMaterial);
    paletteField.setFieldEnabled (kind == guerrero::ModulationKind::CycleMaterial);
    const bool random = kind == guerrero::ModulationKind::RandomWeightedPitch;
    seedField.setFieldEnabled (random);
    weightField.setFieldEnabled (random);
    const bool spline = kind == guerrero::ModulationKind::SplineResample;
    resampleStepsField.setFieldEnabled (spline);
    splineField.setFieldEnabled (spline);
    tensionField.setFieldEnabled (spline);
    refreshSwatches();
}

void ModulationPanel::refreshSwatches()
{
    const int target = (int) std::llround (materialField.getValue());
    for (int i = 0; i < 6; ++i)
    {
        const auto colour = compositionlab::materialColour (i);
        const auto fill = i == target ? colour.brighter (0.35f) : colour;
        swatchButtons[i].setColour (juce::TextButton::buttonColourId, fill);
        swatchButtons[i].setColour (juce::TextButton::textColourOffId, fill.contrasting());
    }
}

void ModulationPanel::selectSwatch (int material)
{
    materialField.setValue ((double) material, true);
    refreshSwatches();
}

bool ModulationPanel::readSelection (guerrero::EventSelection& selection,
                                     juce::String& error)
{
    std::vector<int> voices;
    std::vector<int> materials;
    if (! voicesField.getIntItems (voices)
        || ! materialsField.getIntItems (materials))
    {
        error = "Voices and materials must be whole numbers.";
        return false;
    }
    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    selection.eventIds = tintIds;
    const bool hasFrom = fromField.hasValue();
    const bool hasTo = toField.hasValue();
    if (hasFrom != hasTo)
    {
        error = "Give both beats or neither.";
        return false;
    }
    if (hasFrom)
    {
        if (! fromField.commit() || ! toField.commit())
        {
            error = fromField.hasValidationError()
                        ? fromField.getValidationError()
                        : toField.getValidationError();
            return false;
        }
        const auto start = beatFromDouble (fromField.getValue());
        const auto end = beatFromDouble (toField.getValue());
        if (! (start < end))
        {
            error = "The beat range is empty.";
            return false;
        }
        selection.startBeat = start;
        selection.endBeat = end;
    }
    return true;
}

bool ModulationPanel::prepareOperation (guerrero::ModulationSpec& spec,
                                        guerrero::EventSelection& selection,
                                        juce::String& error)
{
    if (composition == nullptr)
    {
        error = "Load a document first.";
        return false;
    }
    if (amountField.isEnabled() && ! amountField.commit())
    {
        error = amountField.getValidationError();
        return false;
    }
    if (centreField.isEnabled() && ! centreField.commit())
    {
        error = centreField.getValidationError();
        return false;
    }
    if (endCentreField.isEnabled() && ! endCentreField.commit())
    {
        error = endCentreField.getValidationError();
        return false;
    }
    if (materialField.isEnabled() && ! materialField.commit())
    {
        error = materialField.getValidationError();
        return false;
    }
    if (seedField.isEnabled() && ! seedField.commit())
    {
        error = seedField.getValidationError();
        return false;
    }
    if (weightField.isEnabled() && ! weightField.commit())
    {
        error = weightField.getValidationError();
        return false;
    }
    if (resampleStepsField.isEnabled() && ! resampleStepsField.commit())
    {
        error = resampleStepsField.getValidationError();
        return false;
    }
    if (tensionField.isEnabled() && ! tensionField.commit())
    {
        error = tensionField.getValidationError();
        return false;
    }
    if (! readSelection (selection, error))
        return false;

    spec.kind = (guerrero::ModulationKind) (operationField.getSelectedId() - 1);
    spec.amount = (int) std::llround (amountField.getValue());
    spec.scale = amountField.getValue();
    spec.material = (guerrero::MaterialId) std::llround (materialField.getValue());
    if (spec.kind == guerrero::ModulationKind::InvertPitch)
        spec.amount = (int) std::llround (centreField.getValue());
    else if (spec.kind == guerrero::ModulationKind::InvertPitchAlongAxis)
    {
        spec.amount = (int) std::llround (centreField.getValue());
        spec.scale = endCentreField.getValue();
    }
    else if (spec.kind == guerrero::ModulationKind::RandomWeightedPitch)
    {
        spec.amount = (int) std::llround (amountField.getValue());
        spec.scale = weightField.getValue();
        spec.seed = (std::uint64_t) std::llround (seedField.getValue());
    }
    else if (spec.kind == guerrero::ModulationKind::SplineResample)
    {
        spec.amount = 0;
        spec.scale = 1.0;
        spec.resampleSteps = (int) std::llround (resampleStepsField.getValue());
        spec.spline = splineField.getSelectedId() == 2
                          ? guerrero::ModulationSplineKind::CatmullRom
                          : guerrero::ModulationSplineKind::Natural;
        spec.tension = tensionField.getValue();
    }
    else if (spec.kind == guerrero::ModulationKind::CycleMaterial)
    {
        std::vector<int> palette;
        if (! paletteField.getIntItems (palette))
        {
            error = "Palette materials must be whole numbers.";
            return false;
        }
        for (const int material : palette)
            spec.palette.push_back ((guerrero::MaterialId) material);
    }
    return true;
}

void ModulationPanel::refreshPreviewNow()
{
    previewScheduler.cancel();
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    guerrero::ModulationSpec spec;
    guerrero::EventSelection selection;
    juce::String error;
    if (! prepareOperation (spec, selection, error))
    {
        // Keep the last valid preview visible while the inputs are invalid.
        status.setText ("Preview refused: " + error, juce::dontSendNotification);
        return;
    }

    auto result = guerrero::modulateEvents (composition->events, selection, spec);
    if (! result.success)
    {
        status.setText ("Preview refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    previewResult = std::move (result);
    previewActive = true;
    showingReplay = false;
    applyButton.setEnabled (true);
    auto message = "Preview: would change "
                        + juce::String ((int) previewResult.provenance.changedEvents)
                        + " input events after selecting "
                        + juce::String ((int) previewResult.provenance.selectedEvents)
                        + " (" + juce::String (previewResult.provenance.operation)
                        + "), hash "
                        + juce::String (static_cast<juce::int64> (
                              previewResult.provenance.outputHash));
    if (! previewResult.provenance.detachedRhythmicSequences.empty())
        message << ". Applying detaches rhythmic provenance from "
                << (int) previewResult.provenance.detachedRhythmicSequences.size() << " sequences.";
    status.setText (message, juce::dontSendNotification);
    notifyPreviewChanged();
}

void ModulationPanel::apply()
{
    if (showingReplay)
        return;
    previewScheduler.cancel();
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    guerrero::ModulationSpec spec;
    guerrero::EventSelection selection;
    juce::String error;
    if (! prepareOperation (spec, selection, error))
    {
        status.setText ("Modulation refused: " + error,
                        juce::dontSendNotification);
        return;
    }

    const auto result =
        guerrero::modulateEvents (composition->events, selection, spec);
    if (! result.success)
    {
        status.setText ("Modulation failed: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    auto record = guerrero::makeModulationRecord (composition->events, selection, spec, result.provenance);
    record.id = 1;
    for (const auto& existing : composition->modulations)
        record.id = std::max (record.id, existing.id + 1);
    record.name = "modulation " + std::to_string (record.id);
    setTint ({});
    composition->events = result.events;
    composition->modulations.push_back (std::move (record));
    replayButton.setEnabled (true);

    previewActive = false;
    previewResult = {};
    auto message = "Applied: selected " + juce::String ((int) result.provenance.selectedEvents)
                        + ", changed "
                        + juce::String ((int) result.provenance.changedEvents)
                        + " events (" + juce::String (result.provenance.operation)
                        + "), " + juce::String ((int) result.provenance.resultEvents)
                        + " total, hash "
                        + juce::String (static_cast<juce::int64> (
                              result.provenance.outputHash));
    if (! result.provenance.detachedRhythmicSequences.empty())
        message << ". Detached rhythmic provenance from "
                << (int) result.provenance.detachedRhythmicSequences.size() << " sequences.";
    status.setText (message, juce::dontSendNotification);
    notifyPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Modulate");
}

void ModulationPanel::chooseSavedModulation()
{
    if (composition == nullptr || composition->modulations.empty() || replayFileChooser != nullptr)
        return;

    juce::PopupMenu menu;
    std::vector<std::uint32_t> ids;
    for (const auto& record : composition->modulations)
    {
        ids.push_back (record.id);
        menu.addItem ((int) ids.size(), juce::String (record.name) + " · " + juce::String (record.operation));
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&replayButton),
        [safe = juce::Component::SafePointer<ModulationPanel> (this), context = documentContext,
         ids = std::move (ids)] (int item)
        {
            if (safe != nullptr && safe->documentContext == context && item > 0 && (size_t) item <= ids.size())
                safe->chooseOriginalScore (ids[(size_t) item - 1]);
        });
}

void ModulationPanel::chooseOriginalScore (std::uint32_t recordId)
{
    replayFileChooser = std::make_unique<juce::FileChooser> ("Open the score saved before this modulation",
                                                             juce::File {}, "*.json");
    replayFileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<ModulationPanel> (this), context = documentContext, recordId]
        (const juce::FileChooser& chooser)
        {
            if (safe == nullptr)
                return;
            const auto file = chooser.getResult();
            safe->replayFileChooser.reset();
            if (safe->documentContext == context && file != juce::File {})
                safe->replay (recordId, file);
        });
}

bool ModulationPanel::replay (std::uint32_t recordId, const juce::File& originalScore)
{
    if (composition == nullptr)
        return false;

    const auto record = std::find_if (composition->modulations.begin(), composition->modulations.end(),
        [recordId] (const auto& entry) { return entry.id == recordId; });
    if (record == composition->modulations.end())
        return false;

    guerrero::Composition original;
    juce::String error;
    if (! loadDocumentFile (originalScore, original, error))
    {
        status.setText ("Replay refused: " + error, juce::dontSendNotification);
        return false;
    }
    auto result = guerrero::replayModulation (original.events, *record);
    if (! result.success)
    {
        status.setText ("Replay refused: " + juce::String (result.error), juce::dontSendNotification);
        return false;
    }

    const auto differences = guerrero::changedEventIds (composition->events, result.events).size();
    previewScheduler.cancel();
    previewResult = std::move (result);
    previewActive = true;
    setTint ({});
    showingReplay = true;
    applyButton.setEnabled (false);
    status.setText ("Replay matched the saved output. "
                    + (differences == 0 ? juce::String ("The current score matches.")
                                       : "The current score differs at " + juce::String ((int) differences)
                                           + (differences == 1 ? " event ID." : " event IDs.")),
                    juce::dontSendNotification);
    notifyPreviewChanged();
    return true;
}

void ModulationPanel::cancelPreview()
{
    setTint ({});
    previewScheduler.cancel();
    previewActive = false;
    showingReplay = false;
    applyButton.setEnabled (true);
    previewResult = {};
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void ModulationPanel::undo()
{
    if (onUndoRequested)
    {
        onUndoRequested();
        return;
    }
    status.setText ("Undo uses the document history.", juce::dontSendNotification);
}

//==============================================================================
// Headless test hooks: drive the same fields/callbacks the UI uses.

juce::StringArray ModulationPanel::enabledOperationFieldsForTest() const
{
    juce::StringArray fields;
    for (const auto* field : {&amountField, &centreField, &endCentreField, &materialField, &seedField,
                              &weightField, &resampleStepsField, &tensionField})
        if (field->isEnabled())
            fields.add (field->getCaption());
    if (paletteField.isEnabled())
        fields.add ("Material palette");
    if (splineField.isEnabled())
        fields.add ("Spline");
    fields.sort (false);
    return fields;
}

bool ModulationPanel::setOperationForTest (int kindIndex)
{
    const int operationCount = operationField.getComboBox().getNumItems();
    if (kindIndex < 0 || kindIndex >= operationCount)
        return false;
    operationField.setSelectedId (kindIndex + 1, false);
    operationField.onChange();
    previewScheduler.flush();
    return true;
}

bool ModulationPanel::setAmountForTest (double value, bool flush)
{
    amountField.setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setCentreForTest (double value, bool flush)
{
    centreField.setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setEndCentreForTest (double value, bool flush)
{
    endCentreField.setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setMaterialForTest (double value, bool flush)
{
    materialField.setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setVoicesForTest (const juce::StringArray& items, bool flush)
{
    voicesField.setItems (items);
    if (voicesField.onItemsChanged)
        voicesField.onItemsChanged();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setMaterialsForTest (const juce::StringArray& items, bool flush)
{
    materialsField.setItems (items);
    if (materialsField.onItemsChanged)
        materialsField.onItemsChanged();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setBeatRangeForTest (double fromBeat, double toBeat, bool flush)
{
    fromField.setValue (fromBeat, true);
    toField.setValue (toBeat, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::clearBeatRangeForTest (bool flush)
{
    fromField.clearValue (true);
    toField.clearValue (true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setPaletteForTest (const juce::StringArray& items,
                                         bool flush)
{
    paletteField.setItems (items);
    if (paletteField.onItemsChanged)
        paletteField.onItemsChanged();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setSwatchForTest (int material, bool flush)
{
    selectSwatch (material);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setSeedForTest (double seed, bool flush)
{
    seedField.setValue (seed, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setWeightForTest (double weight, bool flush)
{
    weightField.setValue (weight, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setResampleStepsForTest (double steps, bool flush)
{
    resampleStepsField.setValue (steps, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setSplineKindForTest (int index, bool flush)
{
    if (index < 0 || index > 1)
        return false;
    splineField.setSelectedId (index + 1, false);
    updateFields();
    requestPreview();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ModulationPanel::setTensionForTest (double tension, bool flush)
{
    tensionField.setValue (tension, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

void ModulationPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto heading = area.removeFromTop (26);
    replayButton.setBounds (heading.removeFromRight (170));
    heading.removeFromRight (6);
    title.setBounds (heading);
    area.removeFromTop (4);
    operationField.setBounds (area.removeFromTop (26)
                                  .removeFromLeft (juce::jmin (
                                      area.getWidth(),
                                      operationField.getPreferredWidth())));
    area.removeFromTop (6);

    const auto firstValue = area.removeFromTop (24);
    area.removeFromTop (2);
    const auto secondValue = area.removeFromTop (24);
    amountField.setBounds (firstValue);
    centreField.setBounds (endCentreField.isVisible() ? firstValue : secondValue);
    endCentreField.setBounds (secondValue);
    area.removeFromTop (2);
    materialField.setBounds (area.removeFromTop (24));

    area.removeFromTop (4);
    paletteLabel.setBounds (area.removeFromTop (16));
    {
        auto row = area.removeFromTop (26);
        const int gap = 4;
        const int width = juce::jmax (24, (row.getWidth() - gap * 5) / 6);
        for (auto& swatch : swatchButtons)
        {
            swatch.setBounds (row.removeFromLeft (width).reduced (0, 1));
            row.removeFromLeft (gap);
        }
    }
    area.removeFromTop (2);
    paletteField.setBounds (area.removeFromTop (64));
    area.removeFromTop (2);
    seedField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    weightField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    resampleStepsField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    splineField.setBounds (area.removeFromTop (26)
                               .removeFromLeft (juce::jmin (
                                   area.getWidth(),
                                   splineField.getPreferredWidth())));
    area.removeFromTop (2);
    tensionField.setBounds (area.removeFromTop (24));

    area.removeFromTop (6);
    auto selectionRow = area.removeFromTop (22);
    clearTintButton.setBounds (selectionRow.removeFromRight (80).reduced (1, 0));
    tintButton.setBounds (selectionRow.removeFromRight (106).reduced (1, 0));
    selectionTitle.setBounds (selectionRow);
    area.removeFromTop (4);
    voicesField.setBounds (area.removeFromTop (72));
    area.removeFromTop (2);
    materialsField.setBounds (area.removeFromTop (72));
    area.removeFromTop (2);
    fromField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    toField.setBounds (area.removeFromTop (24));

    status.setBounds (area.removeFromBottom (54));
    area.removeFromBottom (2);
    auto buttons = area.removeFromBottom (28);
    applyButton.setBounds (buttons.removeFromLeft (150).reduced (0, 1));
    buttons.removeFromLeft (6);
    cancelButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons.removeFromLeft (6);
    undoButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
}

void ModulationPanel::paint (juce::Graphics& g)
{
    g.setColour (compositionlab::ui::labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (compositionlab::ui::labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
