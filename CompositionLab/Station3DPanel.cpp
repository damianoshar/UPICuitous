#include "Station3DPanel.h"

#include "guerrero/geometry/PointCloudIO.h"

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

Station3DPanel::Station3DPanel()
{
    previewScheduler.onUpdating = [this]
    {
        status.setText ("Preview updating...", juce::dontSendNotification);
    };
    previewScheduler.onPreview = [this] { refreshPreviewNow(); };

    title.setText ("3D station", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId,
                     compositionlab::ui::labTextColour());
    addAndMakeVisible (title);

    addAndMakeVisible (view);
    view.onRotate = [this] (double deltaYaw, double deltaPitch)
    {
        suppressCallbacks = true;
        rotYField.setValue (rotYField.getValue() + deltaYaw);
        rotXField.setValue (rotXField.getValue() + deltaPitch);
        suppressCallbacks = false;
        applyTransform();
    };

    info.setFont (juce::Font (juce::FontOptions (10.5f)));
    info.setColour (juce::Label::textColourId,
                    compositionlab::ui::labDimTextColour());
    info.setJustificationType (juce::Justification::topLeft);
    info.setText ("No station model.", juce::dontSendNotification);
    addAndMakeVisible (info);

    selectionTitle.setText ("Import selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    selectionTitle.setColour (juce::Label::textColourId,
                              compositionlab::ui::labTextColour());
    addAndMakeVisible (selectionTitle);

    voicesField.setInputRestrictions (32, "0123456789");
    voicesField.setTooltip ("Add voice numbers; leave the list empty for all voices.");
    addAndMakeVisible (voicesField);

    materialsField.setInputRestrictions (32, "0123456789");
    materialsField.setTooltip ("Add material numbers; leave the list empty for all materials.");
    addAndMakeVisible (materialsField);

    fromField.setCaptionWidth (150);
    fromField.setOptional (true);
    fromField.clearValue();
    fromField.setTooltip ("Leave empty to start at the beginning of the document.");
    addAndMakeVisible (fromField);

    toField.setCaptionWidth (150);
    toField.setOptional (true);
    toField.clearValue();
    toField.setTooltip ("Leave empty to select to the end of the document.");
    addAndMakeVisible (toField);

    transformTitle.setText ("Transform", juce::dontSendNotification);
    transformTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    transformTitle.setColour (juce::Label::textColourId,
                              compositionlab::ui::labTextColour());
    addAndMakeVisible (transformTitle);

    for (auto* field : { &rotXField, &rotYField, &rotZField, &scaleField,
                         &moveXField, &moveYField, &moveZField })
    {
        field->setCaptionWidth (150);
        field->onValueChanged = [this]
        {
            if (! suppressCallbacks && hasModel)
                applyTransform();
        };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
        addAndMakeVisible (*field);
    }
    scaleField.setValue (1.0);

    extrasTitle.setText ("Mathematical extras", juce::dontSendNotification);
    extrasTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    extrasTitle.setColour (juce::Label::textColourId,
                           compositionlab::ui::labTextColour());
    addAndMakeVisible (extrasTitle);

    perspectiveField.setCaptionWidth (150);
    perspectiveField.setValue (0.5);
    perspectiveField.setTooltip ("Perspective strength 0..1; Z is depth");
    perspectiveField.onValueChanged = [this]
    {
        if (! suppressCallbacks && hasModel)
            requestPreview();
    };
    perspectiveField.onValidationError = [this] (const juce::String& message)
    {
        status.setText ("Preview refused: " + message,
                        juce::dontSendNotification);
    };
    addAndMakeVisible (perspectiveField);

    goldenButton.setTooltip ("Scale by the golden ratio and rotate XY by the golden angle");
    plasticButton.setTooltip ("Scale by the plastic number and apply a cyclic shear");
    toroidalButton.setTooltip ("Fold the model into the projection region (torus wrap)");
    perspectiveButton.setTooltip ("Perspective divide in XY using Z as depth");
    goldenButton.onClick = [this] { applyGolden(); };
    plasticButton.onClick = [this] { applyPlastic(); };
    toroidalButton.onClick = [this] { applyToroidal(); };
    perspectiveButton.onClick = [this] { applyPerspectiveExtra(); };
    for (auto* button : { &goldenButton, &plasticButton, &toroidalButton,
                          &perspectiveButton })
        addAndMakeVisible (*button);

    projectionTitle.setText ("Projection region", juce::dontSendNotification);
    projectionTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    projectionTitle.setColour (juce::Label::textColourId,
                               compositionlab::ui::labTextColour());
    addAndMakeVisible (projectionTitle);

    beatMinField.setCaptionWidth (150);
    beatMinField.setValue (0.0);
    beatMaxField.setCaptionWidth (150);
    beatMaxField.setValue (16.0);
    pitchMinField.setCaptionWidth (150);
    pitchMinField.setValue (0.0);
    pitchMaxField.setCaptionWidth (150);
    pitchMaxField.setValue (127.0);
    for (auto* field : { &beatMinField, &beatMaxField, &pitchMinField,
                         &pitchMaxField })
    {
        field->onValueChanged = [this]
        {
            if (! suppressCallbacks && hasModel)
                requestPreview();
        };
        field->onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
        addAndMakeVisible (*field);
    }

    addAndMakeVisible (compressToggle);
    addAndMakeVisible (scaleDurationsToggle);
    addAndMakeVisible (axesToggle);
    addAndMakeVisible (gridToggle);
    compressToggle.setToggleState (true, juce::dontSendNotification);
    scaleDurationsToggle.setToggleState (true, juce::dontSendNotification);
    axesToggle.setToggleState (true, juce::dontSendNotification);
    gridToggle.setToggleState (true, juce::dontSendNotification);
    compressToggle.onClick = [this]
    {
        if (! suppressCallbacks && hasModel)
            requestPreview();
    };
    scaleDurationsToggle.onClick = [this]
    {
        if (! suppressCallbacks && hasModel)
            requestPreview();
    };
    axesToggle.onClick = [this]
    { view.setShowAxes (axesToggle.getToggleState()); };
    gridToggle.onClick = [this]
    { view.setShowGrid (gridToggle.getToggleState()); };

    importButton.onClick = [this] { importPassage(); };
    loadButton.onClick = [this] { loadFile(); };
    saveButton.onClick = [this] { saveFile(); };
    geometryButton.setTooltip ("Import or export OBJ/ASCII PLY station points");
    geometryButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Import 3D file (OBJ/PLY)...");
        menu.addItem (2, "Export 3D file (OBJ/PLY)...");
        menu.showMenuAsync (
            juce::PopupMenu::Options().withTargetComponent (&geometryButton),
            [this] (int result)
            {
                if (result == 1)
                    importGeometryFile();
                else if (result == 2)
                    exportGeometryFile();
            });
    };
    addAndMakeVisible (geometryButton);
    centreButton.onClick = [this] { centre(); };
    resetButton.onClick = [this]
    {
        if (! hasModel)
            return;
        resetTransform();
        view.setModel (&model);
        updateInfo();
        requestPreview();
    };
    previewButton.onClick = [this] { previewBack(); };
    sendButton.onClick = [this] { sendToDocument(); };
    undoButton.onClick = [this] { undo(); };
    cancelButton.onClick = [this] { cancelPreview(); };
    for (auto* button : { &importButton, &loadButton, &saveButton,
                          &centreButton, &resetButton, &previewButton,
                          &sendButton, &undoButton, &cancelButton })
        addAndMakeVisible (*button);

    status.setFont (juce::Font (juce::FontOptions (10.5f)));
    status.setColour (juce::Label::textColourId,
                      compositionlab::ui::labDimTextColour());
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Import, transform, then project it back.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);
}

void Station3DPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    const bool hadPreview = previewActive || previewScheduler.isPending();
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    if (hadPreview)
        notifyPreviewChanged();
    status.setText ("Import, transform, then project it back.",
                    juce::dontSendNotification);
}

void Station3DPanel::importCurrentSelection()
{
    importPassage();
}

const std::vector<guerrero::MusicalEvent>* Station3DPanel::previewEvents() const
{
    return previewActive ? &previewResult.events : nullptr;
}

void Station3DPanel::discardPreview()
{
    const bool pending = previewScheduler.isPending();
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    if (pending && status.getText().startsWith ("Preview updating"))
        status.setText ("Preview cancelled.", juce::dontSendNotification);
    if (hadPreview)
        notifyPreviewChanged();
}

void Station3DPanel::notifyPreviewChanged()
{
    if (onPreviewChanged)
        onPreviewChanged();
}

void Station3DPanel::requestPreview()
{
    previewScheduler.request();
}

bool Station3DPanel::buildSelection (
    guerrero::station::StationSelection& selection, std::string& error)
{
    std::vector<int> voices, materials;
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
    if (hasFrom)
    {
        if (! fromField.commit() || ! toField.commit())
        {
            error = (fromField.hasValidationError()
                         ? fromField.getValidationError()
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
    }
    return true;
}

void Station3DPanel::importPassage()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    guerrero::station::StationSelection selection;
    std::string error;
    if (! buildSelection (selection, error))
    {
        status.setText ("Preview refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    guerrero::station::StationModel imported;
    if (! guerrero::station::exportPassage (composition->events, selection,
                                            imported, error))
    {
        status.setText ("Import refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    baseModel = std::move (imported);
    model = baseModel;
    hasModel = true;
    previewActive = false;
    previewValid = false;
    previewResult = {};
    resetTransform();
    view.setModel (&model);
    updateInfo();
    if (hadPreview)
        notifyPreviewChanged();
    requestPreview();
}

void Station3DPanel::applyTransform()
{
    if (! hasModel)
        return;

    guerrero::geometry::Transform3D transform;
    transform.scale = scaleField.getValue();
    transform.rotateX = rotXField.getValue() * 3.14159265358979323846 / 180.0;
    transform.rotateY = rotYField.getValue() * 3.14159265358979323846 / 180.0;
    transform.rotateZ = rotZField.getValue() * 3.14159265358979323846 / 180.0;
    transform.translate = { moveXField.getValue(), moveYField.getValue(),
                            moveZField.getValue() };

    model = baseModel;
    guerrero::station::transformModel (model, transform);
    view.setModel (&model);
    updateInfo();
    requestPreview();
}

void Station3DPanel::centre()
{
    if (! hasModel)
        return;
    guerrero::station::centreModel (baseModel);
    resetTransform();
    view.setModel (&model);
    updateInfo();
    requestPreview();
}

namespace {

juce::String extraStatus (const juce::String& what,
                          const guerrero::station::StationModel& model)
{
    const auto ranges = guerrero::station::rangesOf (model);
    return juce::String (what) + " -> x " + juce::String (ranges.minX, 2) + ".."
           + juce::String (ranges.maxX, 2) + "  y "
           + juce::String (ranges.minY, 1) + ".."
           + juce::String (ranges.maxY, 1);
}

} // anonymous namespace

void Station3DPanel::applyGolden()
{
    if (! hasModel)
        return;
    guerrero::station::applyGoldenNumber (baseModel);
    resetTransform();
    view.setModel (&model);
    updateInfo();
    status.setText (extraStatus ("Golden number", model),
                    juce::dontSendNotification);
    requestPreview();
}

void Station3DPanel::applyPlastic()
{
    if (! hasModel)
        return;
    guerrero::station::applyPlasticNumber (baseModel);
    resetTransform();
    view.setModel (&model);
    updateInfo();
    status.setText (extraStatus ("Plastic number", model),
                    juce::dontSendNotification);
    requestPreview();
}

void Station3DPanel::applyToroidal()
{
    if (! hasModel)
        return;
    std::string error;
    if (! commitProjectionFields (error))
    {
        status.setText ("Preview refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }
    const double minBeat = beatMinField.getValue();
    const double maxBeat = beatMaxField.getValue();
    const double minPitch = pitchMinField.getValue();
    const double maxPitch = pitchMaxField.getValue();
    if (! (maxBeat > minBeat) || ! (maxPitch > minPitch))
    {
        status.setText ("Preview refused: The projection region needs max > min.",
                        juce::dontSendNotification);
        return;
    }

    guerrero::geometry::Bounds3 frame;
    frame.empty = false;
    frame.min = { minBeat, minPitch, 0.0 };
    frame.max = { maxBeat, maxPitch, 1.0 };
    guerrero::station::toroidalCompress (baseModel, frame);
    resetTransform();
    view.setModel (&model);
    updateInfo();
    status.setText (extraStatus ("Toroidal compress", model),
                    juce::dontSendNotification);
    requestPreview();
}

void Station3DPanel::applyPerspectiveExtra()
{
    if (! hasModel)
        return;
    if (! perspectiveField.commit())
    {
        status.setText ("Preview refused: " + perspectiveField.getValidationError(),
                        juce::dontSendNotification);
        return;
    }
    const double amount = juce::jlimit (0.0, 1.0, perspectiveField.getValue());
    guerrero::station::applyPerspective (baseModel, amount);
    applyTransform();
    status.setText (extraStatus ("Perspective " + juce::String (amount, 2),
                                 model),
                    juce::dontSendNotification);
    requestPreview();
}

void Station3DPanel::resetTransform()
{
    suppressCallbacks = true;
    rotXField.setValue (0.0);
    rotYField.setValue (0.0);
    rotZField.setValue (0.0);
    scaleField.setValue (1.0);
    moveXField.setValue (0.0);
    moveYField.setValue (0.0);
    moveZField.setValue (0.0);
    suppressCallbacks = false;
    model = baseModel;
}

void Station3DPanel::updateInfo()
{
    if (! hasModel)
    {
        info.setText ("No station model.", juce::dontSendNotification);
        return;
    }
    const auto ranges = guerrero::station::rangesOf (model);
    info.setText ("points " + juce::String ((int) model.points.size())
                      + "  voices " + juce::String ((int) ranges.voices)
                      + "\nx " + juce::String (ranges.minX, 2) + ".."
                      + juce::String (ranges.maxX, 2)
                      + "  y " + juce::String (ranges.minY, 1) + ".."
                      + juce::String (ranges.maxY, 1)
                      + "  z " + juce::String (ranges.minZ, 2) + ".."
                      + juce::String (ranges.maxZ, 2),
                  juce::dontSendNotification);
}

bool Station3DPanel::commitProjectionFields (std::string& error)
{
    compositionlab::ui::LabNumberField* fields[] = {
        &beatMinField, &beatMaxField, &pitchMinField, &pitchMaxField};
    for (auto* field : fields)
    {
        if (! field->commit())
        {
            error = field->getValidationError().toStdString();
            return false;
        }
    }
    return true;
}

guerrero::station::ProjectionOptions
Station3DPanel::projectionOptions() const
{
    guerrero::station::ProjectionOptions options;
    options.minBeat = beatMinField.getValue();
    options.maxBeat = beatMaxField.getValue();
    options.minPitch = (int) std::llround (pitchMinField.getValue());
    options.maxPitch = (int) std::llround (pitchMaxField.getValue());
    options.compressOutOfRange = compressToggle.getToggleState();
    options.scaleDurations = scaleDurationsToggle.getToggleState();
    return options;
}

void Station3DPanel::refreshPreviewNow()
{
    previewScheduler.cancel();
    if (! hasModel)
    {
        previewValid = false;
        status.setText ("Preview refused: Import or load a station model first.",
                        juce::dontSendNotification);
        return;
    }
    std::string error;
    if (! commitProjectionFields (error))
    {
        // Keep the last valid preview visible; the invalid field is inline.
        previewValid = false;
        status.setText ("Preview refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    auto result = guerrero::station::projectBack (model, projectionOptions());
    if (! result.success)
    {
        previewValid = false;
        status.setText ("Preview refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    previewResult = std::move (result);
    previewActive = true;
    previewValid = true;
    status.setText ("Preview: projects "
                        + juce::String ((int) previewResult.events.size())
                        + " events, dropped "
                        + juce::String ((int) previewResult.dropped)
                        + " - not applied",
                    juce::dontSendNotification);
    notifyPreviewChanged();
}

void Station3DPanel::previewBack()
{
    previewScheduler.flush();
}

void Station3DPanel::sendToDocument()
{
    previewScheduler.cancel();
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }
    if (! hasModel)
    {
        status.setText ("Preview refused: Import or load a station model first.",
                        juce::dontSendNotification);
        return;
    }

    std::string error;
    if (! commitProjectionFields (error))
    {
        previewValid = false;
        status.setText ("Preview refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    auto result = guerrero::station::projectBack (model, projectionOptions());
    if (! result.success)
    {
        previewValid = false;
        status.setText ("Preview refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    guerrero::EventId nextId = 1;
    for (const auto& event : composition->events)
        nextId = std::max (nextId, event.id + 1);
    for (const auto& event : composition->secondLayer)
        nextId = std::max (nextId, event.id + 1);

    const int sent = (int) result.events.size();
    for (auto event : result.events)
    {
        event.id = nextId++;
        composition->events.push_back (std::move (event));
    }

    previewResult = {};
    previewActive = false;
    previewValid = false;
    status.setText ("Sent " + juce::String (sent)
                        + " events to the document.",
                    juce::dontSendNotification);
    notifyPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Station import");
}

void Station3DPanel::cancelPreview()
{
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void Station3DPanel::undo()
{
    if (onUndoRequested)
    {
        onUndoRequested();
        return;
    }
    status.setText ("Undo uses the document history.", juce::dontSendNotification);
}

void Station3DPanel::loadFile()
{
    chooser = std::make_unique<juce::FileChooser> (
        "Load a 3D station file", juce::File(), "*.station3d;*.json");
    chooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (! file.existsAsFile())
                return;
            guerrero::station::StationModel loaded;
            std::string error;
            if (! guerrero::station::loadStationModel (
                    file.loadFileAsString().toStdString(), loaded, error))
            {
                status.setText ("Load failed: " + juce::String (error),
                                juce::dontSendNotification);
                return;
            }
            const bool hadPreview = previewActive;
            previewScheduler.cancel();
            baseModel = std::move (loaded);
            model = baseModel;
            hasModel = true;
            previewActive = false;
            previewValid = false;
            previewResult = {};
            resetTransform();
            view.setModel (&model);
            updateInfo();
            if (hadPreview)
                notifyPreviewChanged();
            requestPreview();
        });
}

void Station3DPanel::saveFile()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.",
                        juce::dontSendNotification);
        return;
    }
    chooser = std::make_unique<juce::FileChooser> (
        "Save the 3D station file", juce::File(), "*.station3d");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;
            const auto text = guerrero::station::saveStationModel (model);
            if (! file.replaceWithText (juce::String::fromUTF8 (text.c_str())))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }
            status.setText ("Saved " + file.getFileName(),
                            juce::dontSendNotification);
        });
}

void Station3DPanel::importGeometryFile()
{
    chooser = std::make_unique<juce::FileChooser> (
        "Import a 3D point cloud", juce::File(), "*.obj;*.ply");
    chooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (! file.existsAsFile())
                return;
            const auto text = file.loadFileAsString().toStdString();
            std::vector<guerrero::geometry::Point3> points;
            std::string error;
            const bool ply = file.hasFileExtension ("ply");
            const bool ok = ply
                ? guerrero::geometry::parsePlyPoints (text, points, error)
                : guerrero::geometry::parseObjPoints (text, points, error);
            if (! ok)
            {
                status.setText ("3D import failed: " + juce::String (error),
                                juce::dontSendNotification);
                return;
            }

            const bool hadPreview = previewActive;
            previewScheduler.cancel();
            baseModel = guerrero::station::modelFromPoints (points);
            model = baseModel;
            hasModel = true;
            previewActive = false;
            previewValid = false;
            previewResult = {};
            resetTransform();
            view.setModel (&model);
            updateInfo();
            if (hadPreview)
                notifyPreviewChanged();
            status.setText ("Imported " + juce::String ((int) points.size())
                                + " points from " + file.getFileName(),
                            juce::dontSendNotification);
            requestPreview();
        });
}

void Station3DPanel::exportGeometryFile()
{
    if (! hasModel)
    {
        status.setText ("Import a model first.", juce::dontSendNotification);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> (
        "Export the station points", juce::File ("station.obj"),
        "*.obj;*.ply");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;
            const auto points = guerrero::station::pointsOfModel (model);
            const auto text = file.hasFileExtension ("ply")
                ? guerrero::geometry::writePlyPoints (points)
                : guerrero::geometry::writeObjPoints (points);
            if (! file.replaceWithText (juce::String::fromUTF8 (text.c_str())))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }
            status.setText ("Exported " + juce::String ((int) points.size())
                                + " points to " + file.getFileName(),
                            juce::dontSendNotification);
        });
}

//==============================================================================
// Headless test hooks: drive the same fields/callbacks the UI uses.

bool Station3DPanel::setNumberForTest (const juce::String& key, double value,
                                       bool flush)
{
    compositionlab::ui::LabNumberField* field = nullptr;
    if (key == "rotX") field = &rotXField;
    else if (key == "rotY") field = &rotYField;
    else if (key == "rotZ") field = &rotZField;
    else if (key == "scale") field = &scaleField;
    else if (key == "moveX") field = &moveXField;
    else if (key == "moveY") field = &moveYField;
    else if (key == "moveZ") field = &moveZField;
    else if (key == "beatMin") field = &beatMinField;
    else if (key == "beatMax") field = &beatMaxField;
    else if (key == "pitchMin") field = &pitchMinField;
    else if (key == "pitchMax") field = &pitchMaxField;
    else if (key == "perspective") field = &perspectiveField;
    else if (key == "fromBeat") field = &fromField;
    else if (key == "toBeat") field = &toField;
    if (field == nullptr)
        return false;
    field->setValue (value, true);
    if (flush)
        previewScheduler.flush();
    return true;
}

bool Station3DPanel::setToggleForTest (const juce::String& key, bool value,
                                       bool flush)
{
    juce::ToggleButton* toggle = nullptr;
    if (key == "compress") toggle = &compressToggle;
    else if (key == "scaleDurations") toggle = &scaleDurationsToggle;
    else if (key == "axes") toggle = &axesToggle;
    else if (key == "grid") toggle = &gridToggle;
    if (toggle == nullptr)
        return false;
    toggle->setToggleState (value, juce::dontSendNotification);
    if (toggle->onClick)
        toggle->onClick();
    if (flush)
        previewScheduler.flush();
    return true;
}

bool Station3DPanel::setSelectionListsForTest (const juce::StringArray& voices,
                                               const juce::StringArray& materials)
{
    voicesField.setItems (voices);
    materialsField.setItems (materials);
    return true;
}

bool Station3DPanel::setSelectionRangeForTest (double fromBeat, double toBeat)
{
    fromField.setValue (fromBeat);
    toField.setValue (toBeat);
    return true;
}

bool Station3DPanel::clearSelectionRangeForTest()
{
    fromField.clearValue();
    toField.clearValue();
    return true;
}

void Station3DPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (20));
    view.setBounds (area.removeFromTop (145));
    area.removeFromTop (2);
    info.setBounds (area.removeFromTop (30));
    area.removeFromTop (4);

    selectionTitle.setBounds (area.removeFromTop (16));
    voicesField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    materialsField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    fromField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    toField.setBounds (area.removeFromTop (24));

    area.removeFromTop (4);
    transformTitle.setBounds (area.removeFromTop (16));
    auto fieldRow = [&area] (compositionlab::ui::LabNumberField& field)
    {
        field.setBounds (area.removeFromTop (24));
        area.removeFromTop (2);
    };
    fieldRow (rotXField);
    fieldRow (rotYField);
    fieldRow (rotZField);
    fieldRow (scaleField);
    fieldRow (moveXField);
    fieldRow (moveYField);
    moveZField.setBounds (area.removeFromTop (24));

    area.removeFromTop (4);
    extrasTitle.setBounds (area.removeFromTop (16));
    auto extras = area.removeFromTop (24);
    goldenButton.setBounds (extras.removeFromLeft (60).reduced (0, 1));
    extras.removeFromLeft (4);
    plasticButton.setBounds (extras.removeFromLeft (60).reduced (0, 1));
    extras.removeFromLeft (4);
    toroidalButton.setBounds (extras.removeFromLeft (72).reduced (0, 1));
    extras.removeFromLeft (4);
    perspectiveButton.setBounds (extras.removeFromLeft (92).reduced (0, 1));
    area.removeFromTop (2);
    perspectiveField.setBounds (area.removeFromTop (24));

    area.removeFromTop (4);
    projectionTitle.setBounds (area.removeFromTop (16));
    fieldRow (beatMinField);
    fieldRow (beatMaxField);
    fieldRow (pitchMinField);
    pitchMaxField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);

    auto toggles = area.removeFromTop (22);
    compressToggle.setBounds (toggles.removeFromLeft (150));
    scaleDurationsToggle.setBounds (toggles.removeFromLeft (130));
    toggles = area.removeFromTop (22);
    axesToggle.setBounds (toggles.removeFromLeft (70));
    gridToggle.setBounds (toggles.removeFromLeft (70));

    area.removeFromTop (4);
    status.setBounds (area.removeFromBottom (34));
    auto buttons = area.removeFromBottom (26);
    importButton.setBounds (buttons.removeFromLeft (85).reduced (0, 1));
    buttons.removeFromLeft (4);
    loadButton.setBounds (buttons.removeFromLeft (70).reduced (0, 1));
    buttons.removeFromLeft (4);
    saveButton.setBounds (buttons.removeFromLeft (70).reduced (0, 1));
    buttons.removeFromLeft (4);
    centreButton.setBounds (buttons.removeFromLeft (55).reduced (0, 1));
    buttons.removeFromLeft (4);
    geometryButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons = area.removeFromBottom (26);
    resetButton.setBounds (buttons.removeFromLeft (90).reduced (0, 1));
    buttons.removeFromLeft (4);
    previewButton.setBounds (buttons.removeFromLeft (82).reduced (0, 1));
    buttons.removeFromLeft (4);
    sendButton.setBounds (buttons.removeFromLeft (104).reduced (0, 1));
    buttons.removeFromLeft (4);
    undoButton.setBounds (buttons.removeFromLeft (56).reduced (0, 1));
    buttons.removeFromLeft (4);
    cancelButton.setBounds (buttons.removeFromLeft (58).reduced (0, 1));
}

void Station3DPanel::paint (juce::Graphics& g)
{
    g.setColour (compositionlab::ui::labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (compositionlab::ui::labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
