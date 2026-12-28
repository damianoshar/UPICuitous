#include "guerrero/core/EventHash.h"
#include "ReductionPanel.h"
#include "guerrero/geometry/PointCloudIO.h"
#include "guerrero/geometry/Station3D.h"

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
    previewScheduler.onUpdating = [this]
    {
        status.setText ("Preview updating...", juce::dontSendNotification);
    };
    previewScheduler.onPreview = [this] { refreshPreviewNow(); };

    title.setText ("Reduce the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationField.addOption ("Condense voices", 1);
    operationField.addOption ("Compress to region", 2);
    operationField.addOption ("Basins reduction", 3);
    operationField.addOption ("Migrate material", 4);
    operationField.setSelectedId (1);
    operationField.onChange = [this]
    {
        discardPreview();
        updateFields();
        requestPreview();
    };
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

    destinationVoiceField.setCaptionWidth (170);
    destinationVoiceField.setOptional (true);
    destinationVoiceField.clearValue();
    destinationVoiceField.setTooltip (
        "Send the source region to this voice at the destination beat. Leave blank for normal voice mapping.");
    addAndMakeVisible (destinationVoiceField);

    factorField.setCaptionWidth (170);
    factorField.setValue (0.1);
    factorField.setTooltip ("Target share of source events. Smaller values condense more.");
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

    for (auto* field : { &targetVoicesField, &maxPolyphonyField,
                         &destinationStartField, &destinationDurationField, &destinationVoiceField,
                         &factorField, &attractionBeatsField,
                         &attractionSemitonesField, &attractionForceField,
                         &fromField, &toField })
    {
        field->onValueChanged = [this] { requestPreview(); };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
    }

    destinationVoiceField.onValueChanged = [this]
    {
        updateFields();
        requestPreview();
    };

    for (auto* toggle : { &preserveVoicesToggle, &removeSourceToggle,
                          &remapVoicesToggle })
        toggle->onClick = [this] { requestPreview(); };

    previewButton.setTooltip ("Refresh the preview now");
    previewButton.onClick = [this] { preview(); };
    applyButton.setTooltip ("Apply the previewed reduction as one undo step");
    applyButton.onClick = [this] { apply(); };
    undoButton.setTooltip ("Undo the last document change (shared history)");
    undoButton.onClick = [this] { undo(); };
    clearButton.setTooltip ("Cancel a pending preview and clear the preview overlay");
    clearButton.onClick = [this] { clearPreview(); };
    addAndMakeVisible (previewButton);
    addAndMakeVisible (applyButton);
    addAndMakeVisible (undoButton);
    addAndMakeVisible (clearButton);
    importScoreCopyButton.setTooltip ("Use a snapshot of the score clipboard as the Basins source");
    importScoreCopyButton.onClick = [this] { importScoreCopy(); };
    addChildComponent (importScoreCopyButton);
    useWholeScoreButton.onClick = [this]
    {
        basinsSource.clear();
        basinsSourcePoints.clear();
        updateFields();
        preview();
    };
    addChildComponent (useWholeScoreButton);
    copyBasinsButton.setTooltip ("Copy the condensation to the score clipboard for pasting at a slot");
    copyBasinsButton.onClick = [this] { copyBasinsForPaste(); };
    addChildComponent (copyBasinsButton);
    importBasinsFileButton.onClick = [this] { chooseBasinsFile (false); };
    addChildComponent (importBasinsFileButton);
    exportBasinsFileButton.setTooltip ("Save the current Basins condensation as OBJ or ASCII PLY");
    exportBasinsFileButton.onClick = [this] { chooseBasinsExport(); };
    addChildComponent (exportBasinsFileButton);
    importGuideButton.setTooltip ("Import the score clipboard as a separate Basins guide");
    importGuideButton.onClick = [this] { importGuide(); };
    addChildComponent (importGuideButton);
    importGuideFileButton.setTooltip ("Project OBJ or ASCII PLY vertices into the Basins guide");
    importGuideFileButton.onClick = [this] { chooseBasinsFile (true); };
    addChildComponent (importGuideFileButton);
    pourIntoGuideButton.setTooltip ("Replace the guide with the current condensation");
    pourIntoGuideButton.onClick = [this] { pourIntoGuide(); };
    addChildComponent (pourIntoGuideButton);
    showGuideToggle.setTooltip ("Show the guide in the preview overlay");
    showGuideToggle.onClick = [this] { notifyPreviewChanged(); };
    addChildComponent (showGuideToggle);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Change a value to preview; Apply commits one undo step.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    updateFields();
}

void ReductionPanel::setComposition (guerrero::Composition* newComposition)
{
    if (newComposition != composition)
    {
        basinsChooser.reset();
        basinsSource.clear();
        basinsSourcePoints.clear();
        basinsGuide.clear();
        showGuideToggle.setToggleState (false, juce::dontSendNotification);
    }
    composition = newComposition;
    updateFields();
    const bool hadPreview = previewActive || previewScheduler.isPending();
    previewScheduler.cancel();
    previewActive = false;
    previewResult = {};
    if (hadPreview)
        notifyPreviewChanged();
    status.setText ("Change a value to preview; Apply commits one undo step.",
                    juce::dontSendNotification);
}

const std::vector<guerrero::MusicalEvent>* ReductionPanel::previewEvents() const
{
    if (selectedKind() == guerrero::ReductionKind::Basins && showGuideToggle.getToggleState())
        return &basinsGuide;
    return previewActive ? &previewResult.events : nullptr;
}

std::size_t ReductionPanel::previewAffectedCount() const noexcept
{
    return previewActive ? previewResult.provenance.resultEvents : 0;
}

void ReductionPanel::discardPreview()
{
    const bool pending = previewScheduler.isPending();
    const bool hadPreview = previewActive || showGuideToggle.getToggleState();
    previewScheduler.cancel();
    previewActive = false;
    previewResult = {};
    showGuideToggle.setToggleState (false, juce::dontSendNotification);
    if (pending && status.getText().startsWith ("Preview updating"))
        status.setText ("Preview cancelled.", juce::dontSendNotification);
    if (hadPreview)
        notifyPreviewChanged();
}

void ReductionPanel::notifyPreviewChanged()
{
    if (onPreviewChanged)
        onPreviewChanged();
}

void ReductionPanel::requestPreview()
{
    previewScheduler.request();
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
    const bool imported = basins && ! basinsSource.empty();

    targetVoicesField.setFieldEnabled (condense);
    maxPolyphonyField.setFieldEnabled (condense);
    preserveVoicesToggle.setEnabled (condense);
    destinationStartField.setFieldEnabled (compress || migrate);
    destinationDurationField.setFieldEnabled (compress);
    destinationVoiceField.setFieldEnabled (migrate);
    factorField.setFieldEnabled (basins);
    attractionBeatsField.setFieldEnabled (basins);
    attractionSemitonesField.setFieldEnabled (basins);
    attractionForceField.setFieldEnabled (basins);
    removeSourceToggle.setEnabled (migrate);
    remapVoicesToggle.setEnabled (migrate && ! destinationVoiceField.hasValue());
    importScoreCopyButton.setVisible (basins);
    importScoreCopyButton.setEnabled (composition != nullptr);
    useWholeScoreButton.setVisible (basins);
    useWholeScoreButton.setEnabled (imported);
    copyBasinsButton.setVisible (basins);
    copyBasinsButton.setEnabled (imported);
    importBasinsFileButton.setVisible (basins);
    importBasinsFileButton.setEnabled (composition != nullptr);
    exportBasinsFileButton.setVisible (basins);
    exportBasinsFileButton.setEnabled (composition != nullptr);
    importGuideButton.setVisible (basins);
    importGuideButton.setEnabled (composition != nullptr);
    importGuideFileButton.setVisible (basins);
    importGuideFileButton.setEnabled (composition != nullptr);
    pourIntoGuideButton.setVisible (basins);
    pourIntoGuideButton.setEnabled (composition != nullptr);
    showGuideToggle.setVisible (basins);
    showGuideToggle.setEnabled (! basinsGuide.empty());
    applyButton.setEnabled (! imported);
}

bool ReductionPanel::commitFields (std::string& error)
{
    compositionlab::ui::LabNumberField* fields[] = {
        &targetVoicesField, &maxPolyphonyField, &destinationStartField,
        &destinationDurationField, &destinationVoiceField, &factorField, &attractionBeatsField,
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

    if (kind == guerrero::ReductionKind::Basins)
    {
        BasinsOptions options;
        options.retainedFraction = factorField.getValue();
        options.attractionBeats = attractionBeatsField.getValue();
        options.attractionSemitones = attractionSemitonesField.getValue();
        options.attractionForce = attractionForceField.getValue();
        return reduceBasins (basinsSource.empty() ? composition->events : basinsSource, options);
    }

    guerrero::EventSelection selection;
    const bool toNamedVoice = kind == guerrero::ReductionKind::Migration
                              && destinationVoiceField.hasValue();
    if (! readSelection (selection, kind == guerrero::ReductionKind::TimeCompression
                                    || toNamedVoice, result.error))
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
    if (toNamedVoice)
        options.destinationVoice =
            (guerrero::VoiceId) std::llround (destinationVoiceField.getValue());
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
    record.destinationVoice = result.provenance.destinationVoice;
    record.migratedMaterials = result.provenance.migratedMaterials;

    guerrero::EventSelection selection;
    std::string ignored;
    readSelection (selection, false, ignored);
    record.voices = selection.voices;
    record.materials = selection.materials;
    record.selectionStart = selection.startBeat;
    record.selectionEnd = selection.endBeat;
    return record;
}

void ReductionPanel::preview()
{
    previewScheduler.flush();
}

void ReductionPanel::refreshPreviewNow()
{
    previewScheduler.cancel();
    auto result = compute();
    if (! result.success)
    {
        // Keep the last valid preview on screen; report the refusal inline.
        status.setText ("Preview refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }
    previewResult = std::move (result);
    previewActive = true;
    status.setText ("Preview: "
                        + juce::String ((int) previewResult.provenance.sourceEvents)
                        + " -> "
                        + juce::String ((int) previewResult.provenance.resultEvents)
                        + " events, "
                        + juce::String ((int) previewResult.provenance.usedVoices)
                        + " voices - not applied",
                    juce::dontSendNotification);
    notifyPreviewChanged();
}

void ReductionPanel::apply()
{
    if (selectedKind() == guerrero::ReductionKind::Basins && ! basinsSource.empty())
    {
        status.setText ("Copy the condensation for pasting into the score.", juce::dontSendNotification);
        return;
    }
    previewScheduler.cancel();
    auto result = compute();
    if (! result.success)
    {
        status.setText ("Reduction refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }
    if (composition == nullptr)
        return;

    auto record = makeRecord (result);
    record.affectedEvents = guerrero::changedEventIds (composition->events, result.events);
    composition->events = std::move (result.events);
    composition->reductions.push_back (std::move (record));
    previewActive = false;
    previewResult = {};
    status.setText ("Applied: " + kindName (selectedKind())
                        + ", " + juce::String ((int) composition->events.size())
                        + " events, record "
                        + juce::String ((int) composition->reductions.back().id),
                    juce::dontSendNotification);
    notifyPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Reduce");
}

bool ReductionPanel::importScoreCopy()
{
    if (selectedKind() != guerrero::ReductionKind::Basins || composition == nullptr || ! getScoreCopy)
        return false;
    auto incoming = getScoreCopy();
    if (incoming.empty())
    {
        status.setText ("Copy a score selection before importing it.", juce::dontSendNotification);
        return false;
    }
    basinsSourcePoints.clear();
    setBasinsSource (std::move (incoming));
    return true;
}

bool ReductionPanel::copyBasinsForPaste()
{
    if (selectedKind() != guerrero::ReductionKind::Basins || basinsSource.empty() || ! onCopyForPaste)
        return false;
    auto result = compute();
    if (! result.success)
    {
        status.setText ("Copy refused: " + juce::String (result.error), juce::dontSendNotification);
        return false;
    }
    const auto count = result.events.size();
    onCopyForPaste (std::move (result.events));
    status.setText ("Copied " + juce::String (count) + " events. Paste at a score slot.",
                    juce::dontSendNotification);
    return true;
}

bool ReductionPanel::importGuide()
{
    if (selectedKind() != guerrero::ReductionKind::Basins || composition == nullptr || ! getScoreCopy)
        return false;
    auto incoming = getScoreCopy();
    if (incoming.empty())
    {
        status.setText ("Copy a score selection before importing the guide.", juce::dontSendNotification);
        return false;
    }
    setGuide (std::move (incoming));
    return true;
}

void ReductionPanel::chooseBasinsFile (bool guide)
{
    basinsChooser = std::make_unique<juce::FileChooser> (
        guide ? "Import a Basins guide" : "Import a Basins source", juce::File(), "*.obj;*.ply");
    const auto safe = juce::Component::SafePointer<ReductionPanel> (this);
    basinsChooser->launchAsync (juce::FileBrowserComponent::openMode
                                   | juce::FileBrowserComponent::canSelectFiles,
        [safe, guide] (const juce::FileChooser& chooser)
        {
            if (safe != nullptr && chooser.getResult() != juce::File())
                safe->loadBasinsFile (chooser.getResult(), guide);
        });
}

bool ReductionPanel::loadBasinsFile (const juce::File& file, bool guide)
{
    if (selectedKind() != guerrero::ReductionKind::Basins || composition == nullptr)
        return false;
    if (! file.hasFileExtension ("obj;ply") || ! file.existsAsFile())
    {
        status.setText ("Choose an OBJ or ASCII PLY file.", juce::dontSendNotification);
        return false;
    }

    const auto text = file.loadFileAsString().toStdString();
    std::vector<guerrero::geometry::Point3> points;
    std::string error;
    const bool parsed = file.hasFileExtension ("ply")
        ? guerrero::geometry::parsePlyPoints (text, points, error)
        : guerrero::geometry::parseObjPoints (text, points, error);
    if (! parsed)
    {
        status.setText ("3D import failed: " + juce::String (error), juce::dontSendNotification);
        return false;
    }

    using namespace guerrero::station;
    auto model = modelFromPoints (points);
    for (size_t i = 0; i < model.points.size(); ++i)
        model.points[i].sourceId = static_cast<guerrero::EventId> (i + 1);
    auto projection = projectBack (model, ProjectionOptions {});
    if (! projection.success)
    {
        status.setText ("3D projection failed: " + juce::String (projection.error), juce::dontSendNotification);
        return false;
    }
    if (guide)
    {
        setGuide (std::move (projection.events));
        status.setText ("Imported guide from " + file.getFileName(), juce::dontSendNotification);
    }
    else
    {
        basinsSourcePoints = std::move (points);
        setBasinsSource (std::move (projection.events));
    }
    return true;
}

void ReductionPanel::setBasinsSource (std::vector<guerrero::MusicalEvent> events)
{
    basinsSource = std::move (events);
    showGuideToggle.setToggleState (false, juce::dontSendNotification);
    updateFields();
    preview();
}

void ReductionPanel::chooseBasinsExport()
{
    basinsChooser = std::make_unique<juce::FileChooser> (
        "Save the Basins condensation", juce::File ("basins.obj"), "*.obj;*.ply");
    const auto safe = juce::Component::SafePointer<ReductionPanel> (this);
    basinsChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                   | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe] (const juce::FileChooser& chooser)
        {
            if (safe != nullptr && chooser.getResult() != juce::File())
                safe->saveBasinsFile (chooser.getResult());
        });
}

bool ReductionPanel::saveBasinsFile (const juce::File& file)
{
    if (selectedKind() != guerrero::ReductionKind::Basins)
        return false;
    auto result = compute();
    if (! result.success)
    {
        status.setText ("Export refused: " + juce::String (result.error), juce::dontSendNotification);
        return false;
    }
    using namespace guerrero::geometry;
    std::vector<Point3> points;
    for (const auto& event : result.events)
    {
        if (! basinsSourcePoints.empty())
            points.push_back (basinsSourcePoints.at (static_cast<size_t> (event.id - 1)));
        else if (event.pitch)
        {
            const auto addPitch = [&] (guerrero::QuarterTonePitch pitch)
            {
                points.push_back ({event.startTime.toDouble(), static_cast<double> (pitch.value), event.dynamics});
            };
            addPitch (*event.pitch);
            for (const auto pitch : event.chord)
                addPitch (pitch);
        }
        if (points.size() > kMaxPointCloudVertices)
        {
            status.setText ("The condensation exceeds the 3D vertex limit.", juce::dontSendNotification);
            return false;
        }
    }
    if (points.empty())
    {
        status.setText ("The condensation has no pitched points to export.", juce::dontSendNotification);
        return false;
    }
    if (! file.hasFileExtension ("obj;ply"))
    {
        status.setText ("Choose an OBJ or ASCII PLY filename.", juce::dontSendNotification);
        return false;
    }
    const auto text = file.hasFileExtension ("ply") ? writePlyPoints (points) : writeObjPoints (points);
    const bool saved = file.replaceWithText (juce::String::fromUTF8 (text.c_str()));
    status.setText (saved ? "Saved " + file.getFileName() : "Could not save the condensation.",
                    juce::dontSendNotification);
    return saved;
}

void ReductionPanel::setGuide (std::vector<guerrero::MusicalEvent> events)
{
    basinsGuide = std::move (events);
    updateFields();
    showGuideToggle.setToggleState (true, juce::dontSendNotification);
    notifyPreviewChanged();
}

bool ReductionPanel::pourIntoGuide()
{
    if (selectedKind() != guerrero::ReductionKind::Basins)
        return false;
    auto result = compute();
    if (! result.success)
    {
        status.setText ("Pour refused: " + juce::String (result.error), juce::dontSendNotification);
        return false;
    }
    setGuide (std::move (result.events));
    return true;
}

void ReductionPanel::undo()
{
    if (onUndoRequested)
    {
        onUndoRequested();
        return;
    }
    status.setText ("Undo uses the document history.", juce::dontSendNotification);
}

void ReductionPanel::clearPreview()
{
    previewScheduler.cancel();
    previewActive = false;
    previewResult = {};
    showGuideToggle.setToggleState (false, juce::dontSendNotification);
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

//==============================================================================
// Headless test hooks: drive the same fields/callbacks the UI uses.

bool ReductionPanel::setOperationForTest (int operationId, bool flush)
{
    operationField.setSelectedId (operationId, false);
    operationField.onChange();
    if (flush)
        previewScheduler.flush();
    return true;
}

juce::StringArray ReductionPanel::enabledOperationFieldsForTest() const
{
    juce::StringArray fields;
    for (const auto* field : {&targetVoicesField, &maxPolyphonyField, &destinationStartField,
                              &destinationDurationField, &destinationVoiceField, &factorField,
                              &attractionBeatsField, &attractionSemitonesField, &attractionForceField})
        if (field->isEnabled())
            fields.add (field->getCaption());
    for (const auto* toggle : {&preserveVoicesToggle, &removeSourceToggle, &remapVoicesToggle})
        if (toggle->isEnabled())
            fields.add (toggle->getButtonText());
    fields.sort (false);
    return fields;
}

bool ReductionPanel::setNumberForTest (const juce::String& key, double value,
                                       bool flush)
{
    compositionlab::ui::LabNumberField* field = nullptr;
    if (key == "targetVoices") field = &targetVoicesField;
    else if (key == "maxPolyphony") field = &maxPolyphonyField;
    else if (key == "destinationStart") field = &destinationStartField;
    else if (key == "destinationDuration") field = &destinationDurationField;
    else if (key == "destinationVoice") field = &destinationVoiceField;
    else if (key == "factor") field = &factorField;
    else if (key == "attractionBeats") field = &attractionBeatsField;
    else if (key == "attractionSemitones") field = &attractionSemitonesField;
    else if (key == "attractionForce") field = &attractionForceField;
    else if (key == "fromBeat") field = &fromField;
    else if (key == "toBeat") field = &toField;
    if (field == nullptr)
        return false;
    field->setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ReductionPanel::setToggleForTest (const juce::String& key, bool value,
                                       bool flush)
{
    juce::ToggleButton* toggle = nullptr;
    if (key == "preserveVoices") toggle = &preserveVoicesToggle;
    else if (key == "removeSource") toggle = &removeSourceToggle;
    else if (key == "remapVoices") toggle = &remapVoicesToggle;
    if (toggle == nullptr)
        return false;
    toggle->setToggleState (value, juce::dontSendNotification);
    if (toggle->onClick)
        toggle->onClick();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ReductionPanel::setVoicesForTest (const juce::StringArray& items, bool flush)
{
    voicesField.setItems (items);
    if (voicesField.onItemsChanged)
        voicesField.onItemsChanged();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ReductionPanel::setMaterialsForTest (const juce::StringArray& items, bool flush)
{
    materialsField.setItems (items);
    if (materialsField.onItemsChanged)
        materialsField.onItemsChanged();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool ReductionPanel::clearBeatRangeForTest (bool flush)
{
    fromField.clearValue (true);
    toField.clearValue (true);
    if (flush)
        previewScheduler.flush();
    return true;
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
    numberRow (destinationVoiceField);
    numberRow (factorField);
    numberRow (attractionBeatsField);
    numberRow (attractionSemitonesField);
    attractionForceField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);

    auto basinsButtons = area.removeFromTop (28);
    importScoreCopyButton.setBounds (basinsButtons.removeFromLeft (116).reduced (2, 1));
    importBasinsFileButton.setBounds (basinsButtons.removeFromLeft (86).reduced (2, 1));
    useWholeScoreButton.setBounds (basinsButtons.removeFromLeft (98).reduced (2, 1));
    copyBasinsButton.setBounds (basinsButtons.removeFromLeft (102).reduced (2, 1));
    auto guideButtons = area.removeFromTop (28);
    importGuideButton.setBounds (guideButtons.removeFromLeft (104).reduced (2, 1));
    importGuideFileButton.setBounds (guideButtons.removeFromLeft (90).reduced (2, 1));
    pourIntoGuideButton.setBounds (guideButtons.removeFromLeft (108).reduced (2, 1));
    showGuideToggle.setBounds (guideButtons.removeFromLeft (86).reduced (2, 1));
    exportBasinsFileButton.setBounds (guideButtons.removeFromLeft (76).reduced (2, 1));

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
    g.setColour (compositionlab::ui::labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (compositionlab::ui::labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
