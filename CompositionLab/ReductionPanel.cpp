#include "ReductionPanel.h"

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

juce::String kindName (guerrero::ReductionKind kind)
{
    switch (kind)
    {
        case guerrero::ReductionKind::VoiceCondensation:
            return "voice-condensation";
        case guerrero::ReductionKind::TimeCompression:
            return "time-compression";
        case guerrero::ReductionKind::Basins:
            return "basins";
        case guerrero::ReductionKind::Migration:
            return "migration";
    }
    return "unknown";
}

} // anonymous namespace

ReductionPanel::ReductionPanel()
{
    title.setText ("Reduce the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationField.addOption ("Condense voices", 1);
    operationField.addOption ("Compress to region", 2);
    operationField.addOption ("Basins reduction", 3);
    operationField.addOption ("Migrate material", 4);
    operationField.setSelectedId (1);
    operationField.onChange = [this] { updateFields(); };
    operationField.setCaptionWidth (170);
    addAndMakeVisible (operationField);

    targetVoicesField.setCaptionWidth (170);
    targetVoicesField.setValue (3.0);
    addAndMakeVisible (targetVoicesField);

    maxPolyphonyField.setCaptionWidth (170);
    maxPolyphonyField.setValue (0.0);
    maxPolyphonyField.setTooltip (
        "Refuse a condensation whose simultaneous events exceed this");
    addAndMakeVisible (maxPolyphonyField);

    destinationStartField.setCaptionWidth (170);
    destinationStartField.setValue (8.0);
    addAndMakeVisible (destinationStartField);

    destinationDurationField.setCaptionWidth (170);
    destinationDurationField.setValue (2.0);
    addAndMakeVisible (destinationDurationField);

    factorField.setCaptionWidth (170);
    factorField.setValue (0.1);
    addAndMakeVisible (factorField);

    attractionBeatsField.setCaptionWidth (170);
    attractionBeatsField.setValue (0.0);
    addAndMakeVisible (attractionBeatsField);

    attractionSemitonesField.setCaptionWidth (170);
    attractionSemitonesField.setValue (0.0);
    addAndMakeVisible (attractionSemitonesField);

    attractionForceField.setCaptionWidth (170);
    attractionForceField.setValue (1.0);
    addAndMakeVisible (attractionForceField);

    preserveVoicesToggle.setTooltip (
        "Give each source voice its own consecutive block of output voices");
    addAndMakeVisible (preserveVoicesToggle);
    addAndMakeVisible (removeSourceToggle);
    addAndMakeVisible (remapVoicesToggle);
    remapVoicesToggle.setToggleState (true, juce::dontSendNotification);

    selectionTitle.setText ("Selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);

    voicesField.setInputRestrictions (32, "0123456789");
    voicesField.setTooltip ("Add voice numbers; leave the list empty for all voices.");
    addAndMakeVisible (voicesField);

    materialsField.setInputRestrictions (32, "0123456789");
    materialsField.setTooltip ("Add material numbers; leave the list empty for all materials.");
    addAndMakeVisible (materialsField);

    fromField.setCaptionWidth (170);
    fromField.setOptional (true);
    fromField.setTooltip ("Leave empty to start at the beginning of the document.");
    addAndMakeVisible (fromField);

    toField.setCaptionWidth (170);
    toField.setOptional (true);
    toField.setTooltip ("Leave empty to select to the end of the document.");
    addAndMakeVisible (toField);

    previewButton.onClick = [this] { preview(); };
    applyButton.onClick = [this] { apply(); };
    undoButton.onClick = [this] { undo(); };
    clearButton.onClick = [this] { clearPreview(); };
    addAndMakeVisible (previewButton);
    addAndMakeVisible (applyButton);
    addAndMakeVisible (undoButton);
    addAndMakeVisible (clearButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Preview, then apply; Undo restores the document.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    updateFields();
}

void ReductionPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    undoStack.clear();
    hasPreview = false;
}

const std::vector<guerrero::MusicalEvent>* ReductionPanel::previewEvents() const
{
    return hasPreview ? &previewResult.events : nullptr;
}

guerrero::ReductionKind ReductionPanel::selectedKind() const
{
    switch (operationField.getSelectedId())
    {
        case 2: return guerrero::ReductionKind::TimeCompression;
        case 3: return guerrero::ReductionKind::Basins;
        case 4: return guerrero::ReductionKind::Migration;
        default: return guerrero::ReductionKind::VoiceCondensation;
    }
}

void ReductionPanel::updateFields()
{
    const auto kind = selectedKind();
    const bool condense = kind == guerrero::ReductionKind::VoiceCondensation;
    const bool compress = kind == guerrero::ReductionKind::TimeCompression;
    const bool basins = kind == guerrero::ReductionKind::Basins;
    const bool migrate = kind == guerrero::ReductionKind::Migration;

    targetVoicesField.setFieldEnabled (condense);
    maxPolyphonyField.setFieldEnabled (condense);
    preserveVoicesToggle.setEnabled (condense);
    destinationStartField.setFieldEnabled (compress || migrate);
    destinationDurationField.setFieldEnabled (compress);
    factorField.setFieldEnabled (basins);
    attractionBeatsField.setFieldEnabled (basins);
    attractionSemitonesField.setFieldEnabled (basins);
    attractionForceField.setFieldEnabled (basins);
    removeSourceToggle.setEnabled (migrate);
    remapVoicesToggle.setEnabled (migrate);
}

bool ReductionPanel::commitFields (std::string& error)
{
    compositionlab::ui::LabNumberField* fields[] = {
        &targetVoicesField, &maxPolyphonyField, &destinationStartField,
        &destinationDurationField, &factorField, &attractionBeatsField,
        &attractionSemitonesField, &attractionForceField};
    for (auto* field : fields)
    {
        if (! field->isEnabled())
            continue;
        if (! field->commit())
        {
            error = field->getValidationError().toStdString();
            return false;
        }
    }
    return true;
}

bool ReductionPanel::readSelection (guerrero::EventSelection& selection,
                                    bool requireRange, std::string& error)
{
    std::vector<int> voices;
    std::vector<int> materials;
    if (! voicesField.getIntItems (voices)
        || ! materialsField.getIntItems (materials))
    {
        error = "voices and materials must be whole numbers";
        return false;
    }

    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    const bool hasFrom = fromField.hasValue();
    const bool hasTo = toField.hasValue();
    if (hasFrom != hasTo)
    {
        error = "give both source beats or neither";
        return false;
    }
    if (! hasFrom)
    {
        if (requireRange)
        {
            error = "this operation needs a source region";
            return false;
        }
        return true;
    }

    if (! fromField.commit() || ! toField.commit())
    {
        error = (fromField.hasValidationError() ? fromField.getValidationError()
                                                : toField.getValidationError())
                    .toStdString();
        return false;
    }
    const auto start = beatFromDouble (fromField.getValue());
    const auto end = beatFromDouble (toField.getValue());
    if (! (start < end))
    {
        error = "the source region is empty";
        return false;
    }
    selection.startBeat = start;
    selection.endBeat = end;
    return true;
}

guerrero::reduction::ReductionResult ReductionPanel::compute()
{
    using namespace guerrero::reduction;

    ReductionResult result;
    if (composition == nullptr)
    {
        result.error = "load a document first";
        return result;
    }

    const auto kind = selectedKind();
    if (! commitFields (result.error))
        return result;

    guerrero::EventSelection selection;
    if (! readSelection (selection,
                         kind == guerrero::ReductionKind::TimeCompression,
                         result.error))
        return result;

    if (kind == guerrero::ReductionKind::VoiceCondensation)
    {
        CondenseVoicesOptions options;
        options.targetVoices = (std::uint32_t) juce::jlimit (
            1, 128, (int) std::llround (targetVoicesField.getValue()));
        options.maxPolyphony = (std::uint32_t) juce::jlimit (
            0, 128, (int) std::llround (maxPolyphonyField.getValue()));
        options.preserveSourceVoices = preserveVoicesToggle.getToggleState();
        return reduceVoices (composition->events, options);
    }

    if (kind == guerrero::ReductionKind::Basins)
    {
        BasinsOptions options;
        options.factor = factorField.getValue();
        options.attractionBeats = attractionBeatsField.getValue();
        options.attractionSemitones = attractionSemitonesField.getValue();
        options.attractionForce = attractionForceField.getValue();
        return reduceBasins (composition->events, options);
    }

    if (kind == guerrero::ReductionKind::TimeCompression)
    {
        CompressRegionOptions options;
        options.sourceStart = *selection.startBeat;
        options.sourceEnd = *selection.endBeat;
        options.destinationStart = beatFromDouble (destinationStartField.getValue());
        options.destinationDuration =
            beatFromDouble (destinationDurationField.getValue());
        options.voices = selection.voices;
        options.materials = selection.materials;
        return compressToRegion (composition->events, options);
    }

    MigrateOptions options;
    options.voices = selection.voices;
    options.materials = selection.materials;
    options.sourceStart = selection.startBeat.value_or (
        guerrero::RationalBeatTime (0, 1));
    if (selection.startBeat.has_value())
        options.sourceDuration =
            (*selection.endBeat - *selection.startBeat).canonical();
    options.destinationStart = beatFromDouble (destinationStartField.getValue());
    options.removeFromSource = removeSourceToggle.getToggleState();
    options.remapVoices = remapVoicesToggle.getToggleState();
    return migrateEvents (composition->events, options);
}

guerrero::ReductionRecord ReductionPanel::makeRecord (
    const guerrero::reduction::ReductionResult& result)
{
    guerrero::ReductionRecord record;
    record.id = 1;
    if (composition != nullptr)
        for (const auto& existing : composition->reductions)
            record.id = std::max (record.id, existing.id + 1);
    record.name = "reduction " + std::to_string (record.id);

    const auto kind = selectedKind();
    if (kind == guerrero::ReductionKind::VoiceCondensation)
        record.kind = guerrero::ReductionKind::VoiceCondensation;
    else if (kind == guerrero::ReductionKind::TimeCompression)
        record.kind = guerrero::ReductionKind::TimeCompression;
    else if (kind == guerrero::ReductionKind::Basins)
        record.kind = guerrero::ReductionKind::Basins;
    else
        record.kind = guerrero::ReductionKind::Migration;

    record.sourceEvents = result.provenance.sourceEvents;
    record.resultEvents = result.provenance.resultEvents;
    record.targetVoices = result.provenance.targetVoices;
    record.factor = result.provenance.factor;
    if (kind == guerrero::ReductionKind::TimeCompression
        || kind == guerrero::ReductionKind::Migration)
    {
        record.destinationStart = beatFromDouble (destinationStartField.getValue());
        if (kind == guerrero::ReductionKind::TimeCompression)
            record.destinationDuration =
                beatFromDouble (destinationDurationField.getValue());
    }
    record.outputHash = result.provenance.outputHash;

    guerrero::EventSelection selection;
    std::string ignored;
    readSelection (selection, false, ignored);
    record.voices = selection.voices;
    record.materials = selection.materials;
    return record;
}

void ReductionPanel::preview()
{
    previewResult = compute();
    hasPreview = previewResult.success;
    if (! hasPreview)
        status.setText ("Preview failed: " + juce::String (previewResult.error),
                        juce::dontSendNotification);
    else
        status.setText ("Preview: "
                            + juce::String ((int) previewResult.provenance.sourceEvents)
                            + " -> "
                            + juce::String ((int) previewResult.provenance.resultEvents)
                            + " events, "
                            + juce::String ((int) previewResult.provenance.usedVoices)
                            + " voices",
                        juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void ReductionPanel::apply()
{
    previewResult = compute();
    if (! previewResult.success)
    {
        hasPreview = false;
        status.setText ("Reduction failed: " + juce::String (previewResult.error),
                        juce::dontSendNotification);
        if (onPreviewChanged)
            onPreviewChanged();
        return;
    }
    if (composition == nullptr)
        return;

    undoStack.push_back ({ composition->events, composition->reductions.size() });
    if (undoStack.size() > 20)
        undoStack.erase (undoStack.begin());

    composition->events = previewResult.events;
    composition->reductions.push_back (makeRecord (previewResult));
    hasPreview = false;
    status.setText ("Applied: " + kindName (selectedKind())
                        + ", " + juce::String ((int) composition->events.size())
                        + " events, record "
                        + juce::String ((int) composition->reductions.back().id),
                    juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Reduce");
}

void ReductionPanel::undo()
{
    if (undoStack.empty() || composition == nullptr)
    {
        status.setText ("There is no reduction to undo.", juce::dontSendNotification);
        return;
    }
    auto entry = std::move (undoStack.back());
    undoStack.pop_back();
    composition->events = std::move (entry.events);
    if (composition->reductions.size() > entry.reductionCount)
        composition->reductions.resize (entry.reductionCount);
    hasPreview = false;
    status.setText ("Restored the previous document.", juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Undo reduction");
}

void ReductionPanel::clearPreview()
{
    hasPreview = false;
    previewResult = {};
    status.setText ("Preview cleared.", juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void ReductionPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    operationField.setBounds (area.removeFromTop (26)
                                  .removeFromLeft (juce::jmin (
                                      area.getWidth(),
                                      operationField.getPreferredWidth())));
    area.removeFromTop (6);

    auto numberRow = [&area] (juce::Component& field)
    {
        field.setBounds (area.removeFromTop (24));
        area.removeFromTop (2);
    };
    numberRow (targetVoicesField);
    numberRow (maxPolyphonyField);
    numberRow (destinationStartField);
    numberRow (destinationDurationField);
    numberRow (factorField);
    numberRow (attractionBeatsField);
    numberRow (attractionSemitonesField);
    attractionForceField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);

    preserveVoicesToggle.setBounds (area.removeFromTop (22).removeFromLeft (200));
    removeSourceToggle.setBounds (area.removeFromTop (22).removeFromLeft (200));
    remapVoicesToggle.setBounds (area.removeFromTop (22).removeFromLeft (200));

    area.removeFromTop (8);
    selectionTitle.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);
    voicesField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    materialsField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    numberRow (fromField);
    toField.setBounds (area.removeFromTop (24));

    status.setBounds (area.removeFromBottom (44));
    auto buttons = area.removeFromBottom (28);
    previewButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons.removeFromLeft (4);
    applyButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons.removeFromLeft (4);
    undoButton.setBounds (buttons.removeFromLeft (90).reduced (0, 1));
    buttons.removeFromLeft (4);
    clearButton.setBounds (buttons.removeFromLeft (70).reduced (0, 1));
}

void ReductionPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
