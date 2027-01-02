#include "Station3DPanel.h"
#include "StationObject.h"
#include "PointPathEditor.h"

#include "guerrero/geometry/PointCloudIO.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <map>
#include <set>
#include <sstream>

namespace {

constexpr int kTicksPerBeat = 960;

bool readCoordinates (const juce::String& text, double* values, size_t count)
{
    std::istringstream input (text.toStdString());
    input.imbue (std::locale::classic());
    for (size_t i = 0; i < count; ++i)
        if (! (input >> values[i]) || ! std::isfinite (values[i]))
            return false;
    input >> std::ws;
    return input.eof();
}

guerrero::RationalBeatTime beatFromDouble (double value)
{
    return guerrero::RationalBeatTime (
               static_cast<std::int64_t> (std::llround (value * kTicksPerBeat)),
               kTicksPerBeat)
        .canonical();
}

juce::String polyphonyWarningSummary (
    const guerrero::station::PolyphonyReport& report)
{
    juce::StringArray parts;
    int shown = 0;
    for (const auto& voice : report.voices)
    {
        if (voice.peakPolyphony <= 1)
            continue;
        if (shown < 4)
        {
            parts.add ("voice " + juce::String ((int) voice.voiceId) + " peak "
                       + juce::String ((int) voice.peakPolyphony));
            ++shown;
        }
    }
    juce::String text = parts.joinIntoString (", ");
    const int total = (int) report.overlappingVoiceCount;
    if (total > shown)
        text << " (+" << juce::String (total - shown) << " more)";
    return text;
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
    modelInformationButton.setEnabled (false);
    modelInformationButton.onClick = [this] { showModelInformation(); };
    addAndMakeVisible (modelInformationButton);

    legend.setComponentID ("stationTagLegend");
    legendScroll.setViewedComponent (&legend, false);
    legendScroll.setScrollBarsShown (true, false);
    legendTitle.setFont (juce::FontOptions (12.0f));
    addChildComponent (legendScroll);
    addChildComponent (legendTitle);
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
    pointReadout.setFont (juce::Font (juce::FontOptions (11.0f)));
    pointReadout.setColour (juce::Label::textColourId, compositionlab::ui::labTextColour());
    pointReadout.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (pointReadout);
    view.onPlaneHover = [this] (juce::Point<double> p)
    {
        const auto axis = view.getAxisView();
        const auto value = [] (double n) { return juce::String (std::abs (n) < 0.0005 ? 0.0 : n, 3); };
        pointReadout.setText (juce::String ("Cursor   ") + (axis == Station3DView::AxisView::YZ ? "Y " : "X ")
            + value (p.x) + (axis == Station3DView::AxisView::XY ? "   Y " : "   Z ") + value (p.y),
            juce::dontSendNotification);
    };
    view.onPointHover = [this] (const guerrero::station::StationPoint* point)
    {
        juce::String text;
        if (point != nullptr)
        {
            const auto& p = point->position;
            text << "X " << juce::String (p.x, 3) << "   Y " << juce::String (p.y, 3)
                 << "   Z " << juce::String (p.z, 3);
            if (view.showsZBands())
                text << "   Band " << view.zBandLevel (p.z);
            text << "\nVoice " << juce::String (point->voiceId)
                 << "   Material " << juce::String (point->materialId);
            if (point->sourceId != 0)
                text << "   Source " << juce::String (static_cast<juce::uint64> (point->sourceId));
        }
        pointReadout.setText (text, juce::dontSendNotification);
    };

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

    filterTitle.setText ("Model filters", juce::dontSendNotification);
    filterTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    filterTitle.setColour (juce::Label::textColourId,
                           compositionlab::ui::labTextColour());
    addAndMakeVisible (filterTitle);

    filterVoicesField.setInputRestrictions (32, "0123456789");
    filterVoicesField.setTooltip ("Keep only these voices; leave the list empty for all voices.");
    filterVoicesField.onItemsChanged = [this] { onFilterChanged(); };
    addAndMakeVisible (filterVoicesField);

    filterMaterialsField.setInputRestrictions (32, "0123456789");
    filterMaterialsField.setTooltip ("Keep only these materials; leave the list empty for all materials.");
    filterMaterialsField.onItemsChanged = [this] { onFilterChanged(); };
    addAndMakeVisible (filterMaterialsField);

    auto configureOptionalFilter = [this] (compositionlab::ui::LabNumberField& field,
                                           const juce::String& caption,
                                           const juce::String& tooltip)
    {
        field.setCaption (caption);
        field.setCaptionWidth (70);
        field.setUnitWidth (34);
        field.setOptional (true);
        field.clearValue();
        field.setTooltip (tooltip);
        field.onValueChanged = [this] { onFilterChanged(); };
        field.onValidationError = [this] (const juce::String& message)
        {
            status.setText ("Preview refused: " + message,
                            juce::dontSendNotification);
        };
        addAndMakeVisible (field);
    };
    colourField.setCaptionWidth (150);
    colourField.setOptional (true);
    colourField.clearValue();
    colourField.setTooltip ("Keep only this material colour id (0..255); leave empty for all.");
    colourField.onValueChanged = [this] { onFilterChanged(); };
    colourField.onValidationError = [this] (const juce::String& message)
    {
        status.setText ("Preview refused: " + message,
                        juce::dontSendNotification);
    };
    addAndMakeVisible (colourField);
    configureOptionalFilter (zoneMinXField, "X min", "Minimum X (beats), inclusive.");
    configureOptionalFilter (zoneMaxXField, "X max", "Maximum X (beats), inclusive.");
    configureOptionalFilter (zoneMinYField, "Y min", "Minimum Y (quarter tones), inclusive.");
    configureOptionalFilter (zoneMaxYField, "Y max", "Maximum Y (quarter tones), inclusive.");
    configureOptionalFilter (zoneMinZField, "Z min", "Minimum Z (dynamics), inclusive.");
    configureOptionalFilter (zoneMaxZField, "Z max", "Maximum Z (dynamics), inclusive.");

    viewTitle.setText ("View", juce::dontSendNotification);
    viewTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    viewTitle.setColour (juce::Label::textColourId,
                         compositionlab::ui::labTextColour());
    addAndMakeVisible (viewTitle);

    axisViewChoice.setCaptionWidth (150);
    axisViewChoice.setOptions ({ "XY", "XZ", "YZ", "Arbitrary" }, 1);
    axisViewChoice.setTooltip ("Orthographic axis view; Arbitrary uses yaw and pitch.");
    axisViewChoice.onChange = [this] { applyAxisViewChoice(); };
    addAndMakeVisible (axisViewChoice);

    viewYawField.setCaption ("View yaw");
    viewYawField.setCaptionWidth (70);
    viewYawField.setUnitWidth (30);
    viewYawField.setValue (0.0);
    viewYawField.setTooltip ("Arbitrary-view yaw in degrees (also updated when dragging the viewport).");
    viewYawField.onValueChanged = [this]
    {
        if (! suppressCallbacks)
            view.setViewAngles (viewYawField.getValue(),
                                viewPitchField.getValue());
    };
    viewYawField.onValidationError = [this] (const juce::String& message)
    {
        status.setText ("Preview refused: " + message,
                        juce::dontSendNotification);
    };
    addAndMakeVisible (viewYawField);

    viewPitchField.setCaption ("View pitch");
    viewPitchField.setCaptionWidth (70);
    viewPitchField.setUnitWidth (30);
    viewPitchField.setValue (0.0);
    viewPitchField.setTooltip ("Arbitrary-view pitch in degrees, -90..90.");
    viewPitchField.onValueChanged = [this]
    {
        if (! suppressCallbacks)
            view.setViewAngles (viewYawField.getValue(),
                                viewPitchField.getValue());
    };
    viewPitchField.onValidationError = [this] (const juce::String& message)
    {
        status.setText ("Preview refused: " + message,
                        juce::dontSendNotification);
    };
    addAndMakeVisible (viewPitchField);

    colourModeChoice.setCaptionWidth (70);
    colourModeChoice.setOptions ({ "Voice", "Material", "Dynamics", "Signed Z", "Z x 127" }, 1);
    colourModeChoice.setTooltip ("Signed Z uses raw coordinates. Z x 127 scales normalized score levels before matching the signed palette.");
    colourModeChoice.onChange = [this] { applyColourModeChoice(); };
    addAndMakeVisible (colourModeChoice);

    tracerChoice.setCaptionWidth (70);
    tracerChoice.setOptions ({ "None", "Voice", "Material", "Dynamics" }, 1);
    tracerChoice.setTooltip ("Connect points by voice or material. Dynamics follows each voice from soft blue to loud orange using visible Z values.");
    tracerChoice.onChange = [this] { applyTracerChoice(); };
    addAndMakeVisible (tracerChoice);

    resetViewButton.setTooltip ("Reset zoom, pan and the arbitrary view angles.");
    resetViewButton.onClick = [this] { resetView(); };
    addAndMakeVisible (resetViewButton);

    transformTitle.setText ("Transform", juce::dontSendNotification);
    transformTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    transformTitle.setColour (juce::Label::textColourId,
                              compositionlab::ui::labTextColour());
    addAndMakeVisible (transformTitle);

    rotationStepField.setCaptionWidth (150);
    rotationStepField.setValue (5.0);
    rotationStepField.setTooltip ("Set the angle added or subtracted by each rotation button");
    rotationStepField.onValueChanged = [this]
    {
        for (auto* field : {&rotXField, &rotYField, &rotZField})
            field->setStep (rotationStepField.getValue());
    };
    addAndMakeVisible (rotationStepField);
    moveStepField.setCaptionWidth (150);
    moveStepField.setValue (1.0);
    moveStepField.setTooltip ("Set the distance added or subtracted by each movement button");
    moveStepField.onValueChanged = [this]
    {
        for (auto* field : {&moveXField, &moveYField, &moveZField})
            field->setStep (moveStepField.getValue());
    };
    addAndMakeVisible (moveStepField);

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
    perspectiveField.setTooltip ("Strength of the perspective view or the applied geometry transform (0–1)");
    perspectiveField.onValueChanged = [this]
    {
        if (perspectiveViewToggle.getToggleState())
            view.setPerspective (perspectiveField.getValue());
        if (! suppressCallbacks && hasModel && projectPerspectiveToggle.getToggleState())
            requestPreview();
    };
    perspectiveField.onValidationError = [this] (const juce::String& message)
    {
        status.setText ("Preview refused: " + message,
                        juce::dontSendNotification);
    };
    addAndMakeVisible (perspectiveField);
    perspectiveViewToggle.setTooltip ("Show depth in the Station viewport");
    perspectiveViewToggle.onClick = [this]
    {
        view.setPerspective (perspectiveViewToggle.getToggleState() ? perspectiveField.getValue() : 0.0);
    };
    addAndMakeVisible (perspectiveViewToggle);

    roundButton.setTooltip ("Round transformed X, Y and Z to independent step sizes. Use zero to keep an axis unchanged.");
    roundButton.onClick = [this] { chooseRounding(); };
    goldenButton.setTooltip ("Scale by the golden ratio and rotate XY by the golden angle");
    plasticButton.setTooltip ("Scale by the plastic number and apply a cyclic shear");
    toroidalButton.setTooltip ("Fold the model into the projection region (torus wrap)");
    perspectiveButton.setTooltip ("Transform the working model in XY using Z as depth");
    goldenButton.onClick = [this] { applyGolden(); };
    plasticButton.onClick = [this] { applyPlastic(); };
    toroidalButton.onClick = [this] { applyToroidal(); };
    perspectiveButton.onClick = [this] { applyPerspectiveExtra(); };
    rotationAxisButton.setTooltip ("Rotate around a pivot with optional angle and position increments per point");
    rotationAxisButton.onClick = [this] { chooseRotationAxis(); };
    invertDynamicsButton.setTooltip ("Reflect Z around the midpoint of the current model's Z range");
    invertDynamicsButton.onClick = [this] { invertDynamics(); };
    scaleAxesButton.setTooltip ("Expand or contract each coordinate around the origin");
    scaleAxesButton.onClick = [this] { chooseAxisScale(); };
    for (auto* button : { &roundButton, &goldenButton, &plasticButton, &toroidalButton,
                          &perspectiveButton, &rotationAxisButton, &invertDynamicsButton, &scaleAxesButton })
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
    onsetGridField.setCaptionWidth (150);
    onsetGridField.setValue (1.0);
    onsetGridField.setTooltip ("Snap projected onsets to multiples of this step. 960 ticks = one beat, 240 = a sixteenth note.");
    for (auto* field : { &beatMinField, &beatMaxField, &pitchMinField,
                         &pitchMaxField, &onsetGridField })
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
    addAndMakeVisible (preserveTimeToggle);
    addAndMakeVisible (scaleDurationsToggle);
    addAndMakeVisible (joinChordsToggle);
    addAndMakeVisible (splitVoicesToggle);
    splitVoicesToggle.setTooltip ("Reserve each imported line's peak pitch count from voice 1. Expand for new overlaps. Overrides chord joining.");
    addAndMakeVisible (projectPerspectiveToggle);
    addAndMakeVisible (oneTickDurationsToggle);
    addAndMakeVisible (axesToggle);
    addAndMakeVisible (gridToggle);
    compressToggle.setToggleState (true, juce::dontSendNotification);
    scaleDurationsToggle.setToggleState (true, juce::dontSendNotification);
    axesToggle.setToggleState (true, juce::dontSendNotification);
    gridToggle.setToggleState (true, juce::dontSendNotification);
    joinChordsToggle.setTooltip ("Form chords from distinct pitches with matching onset, duration, voice, material and dynamics");
    projectPerspectiveToggle.setTooltip ("Apply the perspective strength to score transfers while keeping the Station model intact");
    scaleDurationsToggle.onClick = joinChordsToggle.onClick = projectPerspectiveToggle.onClick = [this]
    {
        if (! suppressCallbacks && hasModel)
            requestPreview();
    };
    oneTickDurationsToggle.setTooltip ("Give each projected note a duration of 1/960 beat and keep the projected onsets");
    oneTickDurationsToggle.onClick = [this]
    {
        updateProjectionControls();
        if (! suppressCallbacks && hasModel)
            requestPreview();
    };
    preserveTimeToggle.setTooltip ("Fit pitch and dynamics without resizing the time axis. Points outside the beat range are dropped.");
    splitVoicesToggle.onClick = oneTickDurationsToggle.onClick;
    compressToggle.onClick = preserveTimeToggle.onClick = oneTickDurationsToggle.onClick;
    pitchReadingChoice.setCaptionWidth (150);
    pitchReadingChoice.setOptions ({"Time / pitch / dynamics", "Pitch from X", "Pitch from Y", "Pitch from Z"}, 1);
    pitchReadingChoice.setTooltip ("Read one coordinate as a pitch sequence in model point order");
    pitchReadingChoice.onChange = oneTickDurationsToggle.onClick;
    addAndMakeVisible (pitchReadingChoice);
    axesToggle.onClick = [this]
    { view.setShowAxes (axesToggle.getToggleState()); };
    gridToggle.onClick = [this]
    { view.setShowGrid (gridToggle.getToggleState()); };

    importButton.onClick = [this] { importPassage(); };
    drawModelButton.setTooltip ("Draw a model by clicking time and pitch positions and setting a Z value for each point");
    addAndMakeVisible (traceLevelsToggle);
    traceLevelsToggle.setTooltip ("On the next score import, make a point for each level of each pitch, including silence. Projecting these points creates separate events.");
    drawModelButton.onClick = [this] { drawModel(); };
    importSelectionButton.setTooltip ("Import selected pitched events from either score layer, including all chord tones");
    importSelectionButton.onClick = [this]
    {
        const auto selection = selectedScoreEventsForImport ? selectedScoreEventsForImport()
                                                           : std::vector<guerrero::MusicalEvent> {};
        if (selection.empty())
        {
            status.setText ("Select notes in the score first.", juce::dontSendNotification);
            return;
        }
        importScoreEvents (selection, {});
    };
    loadButton.onClick = [this] { loadFile(); };
    saveButton.onClick = [this] { saveFile(); };
    geometryButton.setTooltip ("Import or export OBJ, ASCII PLY, Max coll or OpenMusic station points");
    geometryButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Import 3D file (Station/OBJ/PLY)...");
        menu.addItem (2, "Export 3D file (OBJ/PLY)...");
        menu.addItem (3, "Import Max coll...");
        menu.addItem (4, "Export Max coll...");
        menu.addItem (8, "Export Max coll with source polyphony...");
        menu.addItem (6, "Import OpenMusic XYZ...");
        menu.addItem (7, "Export OpenMusic XYZ rows...");
        menu.addItem (5, "Remove Station model from score", savedWorkspace != nullptr);
        menu.showMenuAsync (
            juce::PopupMenu::Options().withTargetComponent (&geometryButton),
            [this] (int result)
            {
                if (result == 1)
                    importGeometryFile();
                else if (result == 2)
                    exportGeometryFile();
                else if (result == 3)
                    loadFile (true);
                else if (result == 4)
                    saveFile (SaveFormat::Coll);
                else if (result == 8)
                    saveFile (SaveFormat::CollWithPolyphony);
                else if (result == 5)
                    removeWorkspace();
                else if (result == 6)
                    importGeometryFile (true);
                else if (result == 7)
                    exportGeometryFile (true);
            });
    };
    addAndMakeVisible (geometryButton);
    centreButton.onClick = [this] { centre(); };
    retrievePrimalButton.setEnabled (false);
    retrievePrimalButton.setTooltip ("Restore the imported geometry and clear its transforms and filters");
    retrievePrimalButton.onClick = [this] { retrievePrimalModel(); };
    pointColourButton.setEnabled (false);
    pointColourButton.setTooltip ("Change or remove the material colour of points matching the current filters");
    pointColourButton.onClick = [this] { choosePointColour(); };
    removePointsButton.setEnabled (false);
    removePointsButton.setTooltip ("Remove the matching points from the working model. Retrieve primal recovers the import.");
    removePointsButton.onClick = [this] { removeFilteredPoints(); };
    resetButton.onClick = [this]
    {
        if (! hasModel)
            return;
        resetTransform();
        std::string error;
        if (! refreshModelFromTransform (error))
        {
            previewScheduler.cancel();
            if (! error.empty())
                status.setText ("Preview refused: " + juce::String (error),
                                juce::dontSendNotification);
            return;
        }
        requestPreview();
    };
    previewButton.onClick = [this] { previewBack(); };
    sendButton.onClick = [this] { sendToDocument(); };
    copyForPasteButton.onClick = [this] { copyForPaste(); };
    copyForPasteButton.setTooltip ("Stage the current projection in the score clipboard");
    keepWorkspaceButton.onClick = [this] { keepWorkspace(); };
    keepWorkspaceButton.setTooltip ("Save the source model, transform, filters and projection with the score");
    keepWorkspaceButton.setEnabled (false);
    undoButton.onClick = [this] { undo(); };
    undoModelButton.setEnabled (false);
    undoModelButton.setTooltip ("Restore the model, transform and filters from before the last model edit");
    undoModelButton.onClick = [this] { undoModelEdit(); };
    cancelButton.onClick = [this] { cancelPreview(); };
    for (auto* button : { &importButton, &importSelectionButton, &loadButton, &saveButton,
                          &centreButton, &resetButton, &retrievePrimalButton, &pointColourButton, &removePointsButton, &drawModelButton, &previewButton,
                          &sendButton, &copyForPasteButton, &keepWorkspaceButton, &undoButton, &undoModelButton, &cancelButton })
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

void Station3DPanel::setComposition (guerrero::Composition* newComposition, bool reopen)
{
    const auto workspace = newComposition != nullptr ? newComposition->stationWorkspace : nullptr;
    const bool restore = reopen || newComposition != composition || workspace != savedWorkspace;
    composition = newComposition;
    savedWorkspace = workspace;
    const bool hadPreview = previewActive || previewScheduler.isPending();
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    if (hadPreview)
        notifyPreviewChanged();
    status.setText ("Import, transform, then project it back.",
                    juce::dontSendNotification);
    if (restore)
        restoreWorkspace();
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
    polyphonyOverrideArmed = false;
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

void Station3DPanel::drawModel()
{
    std::string error;
    if (! commitProjectionFields (error))
    {
        status.setText ("Draw model refused: " + juce::String (error), juce::dontSendNotification);
        return;
    }
    const auto projection = projectionOptions();
    if (projection.minBeat >= projection.maxBeat || projection.minPitch >= projection.maxPitch
        || projection.maxPitch > 127)
    {
        status.setText ("Set ascending beat and pitch ranges inside the score limits.", juce::dontSendNotification);
        return;
    }
    using Editor = compositionlab::PointPathEditor;
    const Editor::Bounds bounds {projection.minBeat, projection.maxBeat,
                                 static_cast<double> (projection.minPitch), static_cast<double> (projection.maxPitch)};
    auto editor = std::make_unique<Editor> ("Station model plot",
        "Click to place points. X is beat, Y is quarter-tone pitch, and Z is dynamics.", bounds,
        [safe = juce::Component::SafePointer<Station3DPanel> (this)]
        (const Editor::Points& points, bool) -> juce::String
        {
            if (safe == nullptr)
                return "The Station is closed.";
            safe->loadGeometryPoints (points, "drawing");
            return {};
        });
    editor->setSize (540, 360);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (editor.release());
    options.dialogTitle = "Draw Station model";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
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

    const auto& source = scoreEventsForImport ? scoreEventsForImport() : composition->events;
    importScoreEvents (source, selection);
}

void Station3DPanel::importScoreEvents (const std::vector<guerrero::MusicalEvent>& source,
                                       const guerrero::station::StationSelection& selection)
{
    guerrero::station::StationModel imported;
    std::string error;
    if (! guerrero::station::exportPassage (source, selection, imported, error, traceLevelsToggle.getToggleState()))
    {
        status.setText ("Import refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    baseModel = std::move (imported);
    rememberPrimalModel();
    model = baseModel;
    hasModel = true;
    previewActive = false;
    previewValid = false;
    previewResult = {};
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    resetFilters();
    resetTransform();
    view.setModel (&model);
    updateInfo();
    if (hadPreview)
        notifyPreviewChanged();
    requestPreview();
}

void Station3DPanel::resetFilters()
{
    suppressCallbacks = true;
    filterVoicesField.setItems ({});
    filterMaterialsField.setItems ({});
    colourField.clearValue();
    zoneMinXField.clearValue();
    zoneMaxXField.clearValue();
    zoneMinYField.clearValue();
    zoneMaxYField.clearValue();
    zoneMinZField.clearValue();
    zoneMaxZField.clearValue();
    suppressCallbacks = false;
}

void Station3DPanel::rememberPrimalModel()
{
    primalModel = baseModel;
    priorModel.reset();
    undoModelButton.setEnabled (false);
    retrievePrimalButton.setEnabled (! primalModel.points.empty());
    pointColourButton.setEnabled (! primalModel.points.empty());
    removePointsButton.setEnabled (! primalModel.points.empty());
    lastRotationAxis.reset();
    lastRotationAngle = 90.0;
    view.setRotationGuide (std::nullopt);
}

void Station3DPanel::retrievePrimalModel()
{
    if (primalModel.points.empty())
        return;
    if (commitGeometry (primalModel, "Retrieved primal model", true))
    {
        lastRotationAxis.reset();
        lastRotationAngle = 90.0;
        view.setRotationGuide (std::nullopt);
    }
}

bool Station3DPanel::buildFilter (guerrero::station::StationFilter& filter,
                                  std::string& error)
{
    error.clear();
    const bool previousSuppress = suppressCallbacks;
    suppressCallbacks = true;
    compositionlab::ui::LabNumberField* numberFields[] = {
        &colourField, &zoneMinXField, &zoneMaxXField, &zoneMinYField,
        &zoneMaxYField, &zoneMinZField, &zoneMaxZField};
    bool committed = true;
    for (auto* field : numberFields)
    {
        if (! field->commit())
        {
            if (committed)
                error = field->getValidationError().toStdString();
            committed = false;
        }
    }
    suppressCallbacks = previousSuppress;
    if (! committed)
        return false;

    std::vector<int> voices, materials;
    if (! filterVoicesField.getIntItems (voices)
        || ! filterMaterialsField.getIntItems (materials))
    {
        error = "filter voices and materials must be whole numbers";
        return false;
    }
    for (const int voice : voices)
        filter.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        filter.materials.push_back ((guerrero::MaterialId) material);

    if (colourField.hasValue())
        filter.colour = (guerrero::MaterialId) std::llround (
            colourField.getValue());
    auto optionalValue = [] (const compositionlab::ui::LabNumberField& field)
        -> std::optional<double>
    {
        if (! field.hasValue())
            return std::nullopt;
        return field.getValue();
    };
    filter.zone.minX = optionalValue (zoneMinXField);
    filter.zone.maxX = optionalValue (zoneMaxXField);
    filter.zone.minY = optionalValue (zoneMinYField);
    filter.zone.maxY = optionalValue (zoneMaxYField);
    filter.zone.minZ = optionalValue (zoneMinZField);
    filter.zone.maxZ = optionalValue (zoneMaxZField);
    return true;
}

bool Station3DPanel::refreshModelFromTransform (std::string& error)
{
    error.clear();
    if (! hasModel)
    {
        error = "Import or load a station model first.";
        return false;
    }
    return showFilteredModel (transformedModel(), error);
}

guerrero::station::StationModel Station3DPanel::transformedModel() const
{
    auto candidate = baseModel;
    guerrero::station::transformModel (candidate, modelTransform());
    return candidate;
}

guerrero::geometry::Transform3D Station3DPanel::modelTransform() const
{
    return guerrero::station::workspaceTransform (scaleField.getValue(),
        {rotXField.getValue(), rotYField.getValue(), rotZField.getValue()},
        {moveXField.getValue(), moveYField.getValue(), moveZField.getValue()});
}

bool Station3DPanel::showFilteredModel (const guerrero::station::StationModel& candidate, std::string& error)
{

    guerrero::station::StationFilter filter;
    if (! buildFilter (filter, error))
        return false;
    return showFilteredModel (candidate, filter, error);
}

bool Station3DPanel::showFilteredModel (const guerrero::station::StationModel& candidate,
                                       const guerrero::station::StationFilter& filter, std::string& error)
{
    guerrero::station::StationModel filtered;
    if (! guerrero::station::filterModel (candidate, filter, filtered, error))
        return false;

    model = std::move (filtered);
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    view.setModel (&model);
    updateInfo();
    return true;
}

void Station3DPanel::choosePointColour()
{
    if (! hasModel)
        return;
    auto* window = new juce::AlertWindow ("Point colour",
        "Set a material ID from 1 to 255 for the points matching the current filters.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("material", "1", "Material ID");
    window->addButton ("Change colour", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Remove colour", 2);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<Station3DPanel> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window)] (int choice)
        {
            if (choice == 0 || safe == nullptr || dialog == nullptr)
                return;
            double id = 0;
            if (choice == 1 && (! readCoordinates (dialog->getTextEditorContents ("material"), &id, 1)
                || id < 1 || id > 255 || std::floor (id) != id))
            {
                safe->status.setText ("Enter a whole material ID from 1 to 255.", juce::dontSendNotification);
                return;
            }
            safe->changePointColour (static_cast<guerrero::MaterialId> (id));
        }), true);
}

bool Station3DPanel::changePointColour (guerrero::MaterialId material)
{
    if (! hasModel || material > 255)
        return false;
    auto candidate = transformedModel();
    guerrero::station::StationFilter filter;
    std::vector<std::size_t> indices;
    std::string error;
    if (! findFilteredPoints (candidate, filter, indices, error))
    {
        status.setText ("Colour edit refused: " + juce::String (error), juce::dontSendNotification);
        return false;
    }

    for (const auto index : indices)
        candidate.points[index].materialId = material;
    auto updatedFilter = filter;
    updatedFilter.materials.clear();
    updatedFilter.colour.reset();
    if (! showFilteredModel (candidate, updatedFilter, error))
    {
        status.setText ("Colour edit refused: " + juce::String (error), juce::dontSendNotification);
        return false;
    }
    rememberModelEdit (filter);
    for (const auto index : indices)
        baseModel.points[index].materialId = material;
    filterMaterialsField.setItems ({});
    colourField.clearValue();
    colourModeChoice.setSelectedId (2, false);
    applyColourModeChoice();
    requestPreview();
    return true;
}

bool Station3DPanel::findFilteredPoints (const guerrero::station::StationModel& candidate,
                                        guerrero::station::StationFilter& filter,
                                        std::vector<std::size_t>& indices, std::string& error)
{
    guerrero::station::StationModel selected;
    return buildFilter (filter, error) && guerrero::station::filterModel (candidate, filter, selected, error, &indices);
}

void Station3DPanel::removeFilteredPoints()
{
    if (! hasModel)
        return;
    auto candidate = transformedModel();
    guerrero::station::StationFilter filter;
    std::vector<std::size_t> indices;
    std::string error;
    if (! findFilteredPoints (candidate, filter, indices, error))
    {
        status.setText ("Point removal refused: " + juce::String (error), juce::dontSendNotification);
        return;
    }
    if (indices.size() == candidate.points.size())
    {
        status.setText ("The filter matches every point. Narrow it to leave part of the model.",
                        juce::dontSendNotification);
        return;
    }

    // filterModel returns source indices in order. Compact each geometry in that order.
    const auto remove = [&indices] (auto& points)
    {
        auto marked = indices.begin();
        std::size_t kept = 0;
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            if (marked != indices.end() && *marked == i)
            {
                ++marked;
                continue;
            }
            if (kept != i)
                points[kept] = std::move (points[i]);
            ++kept;
        }
        points.resize (kept);
    };

    remove (candidate.points);
    if (! showFilteredModel (candidate, {}, error))
    {
        status.setText ("Point removal refused: " + juce::String (error), juce::dontSendNotification);
        return;
    }
    rememberModelEdit (filter);
    remove (baseModel.points);
    resetFilters();
    updateInfo();
    requestPreview();
}

void Station3DPanel::onFilterChanged()
{
    if (suppressCallbacks || ! hasModel)
        return;
    std::string error;
    if (! refreshModelFromTransform (error))
    {
        previewScheduler.cancel();
        if (! error.empty())
            status.setText ("Preview refused: " + juce::String (error),
                            juce::dontSendNotification);
        return;
    }
    requestPreview();
}

void Station3DPanel::applyAxisViewChoice()
{
    Station3DView::AxisView axis = Station3DView::AxisView::XY;
    switch (axisViewChoice.getSelectedId())
    {
        case 2: axis = Station3DView::AxisView::XZ; break;
        case 3: axis = Station3DView::AxisView::YZ; break;
        case 4: axis = Station3DView::AxisView::Arbitrary; break;
        default: break;
    }
    view.setAxisView (axis);
    view.setViewAngles (viewYawField.getValue(), viewPitchField.getValue());
}

void Station3DPanel::applyColourModeChoice()
{
    Station3DView::ColourMode mode = Station3DView::ColourMode::Voice;
    switch (colourModeChoice.getSelectedId())
    {
        case 2: mode = Station3DView::ColourMode::Material; break;
        case 3: mode = Station3DView::ColourMode::Dynamics; break;
        case 4: mode = Station3DView::ColourMode::SignedZ; break;
        case 5: mode = Station3DView::ColourMode::UnitZ; break;
        default: break;
    }
    view.setColourMode (mode);
    updateLegend();
}

void Station3DPanel::applyTracerChoice()
{
    Station3DView::TracerMode mode = Station3DView::TracerMode::None;
    switch (tracerChoice.getSelectedId())
    {
        case 2: mode = Station3DView::TracerMode::Voice; break;
        case 3: mode = Station3DView::TracerMode::Material; break;
        case 4: mode = Station3DView::TracerMode::Dynamics; break;
        default: break;
    }
    view.setTracerMode (mode);
}

void Station3DPanel::resetView()
{
    view.resetView();
    suppressCallbacks = true;
    viewYawField.setValue (0.0);
    viewPitchField.setValue (0.0);
    suppressCallbacks = false;
    view.setViewAngles (0.0, 0.0);
}

bool Station3DPanel::applyTransform()
{
    if (! hasModel)
        return false;

    std::string error;
    if (! refreshModelFromTransform (error))
    {
        previewScheduler.cancel();
        if (! error.empty())
            status.setText ("Preview refused: " + juce::String (error),
                            juce::dontSendNotification);
        return false;
    }
    requestPreview();
    return true;
}

void Station3DPanel::centre()
{
    if (! hasModel)
        return;
    auto candidate = baseModel;
    guerrero::station::centreModel (candidate);
    commitGeometry (std::move (candidate), "Centre model");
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

void Station3DPanel::chooseRotationAxis()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.", juce::dontSendNotification);
        return;
    }

    const auto ranges = guerrero::station::rangesOf (model);
    const Station3DView::RotationAxis defaultAxis {
        {ranges.minX * 0.5 + ranges.maxX * 0.5, ranges.minY * 0.5 + ranges.maxY * 0.5,
         ranges.minZ * 0.5 + ranges.maxZ * 0.5}, {0, 0, 1}};
    const auto [pivot, direction] = lastRotationAxis.value_or (defaultAxis);
    const auto format = [] (const auto& point)
    {
        return juce::String (point.x, 12) + " " + juce::String (point.y, 12) + " " + juce::String (point.z, 12);
    };
    auto* window = new juce::AlertWindow ("Rotate about axis",
        "The first point uses the initial angle. Each following point adds one more angle and XYZ step in model order. Translation follows rotation.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("pivot", format (pivot), "Pivot X Y Z");
    window->addTextEditor ("direction", format (direction), "Direction X Y Z");
    window->addTextEditor ("angle", juce::String (lastRotationAngle, 8), "Initial angle (deg)");
    window->addTextEditor ("angleStep", "0", "Degrees per point");
    window->addTextEditor ("shiftStep", "0 0 0", "X Y Z per point");
    window->addButton ("Rotate", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Show guide", 2);
    window->addButton ("Hide guide", 3);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<Station3DPanel> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window)] (int choice)
        {
            if (choice == 0 || safe == nullptr || dialog == nullptr || ! safe->hasModel)
                return;
            if (choice == 3)
            {
                safe->view.setRotationGuide (std::nullopt);
                return;
            }
            double anchor[3], vector[3], angle = 0.0, step = 0.0, shift[3] {};
            if (! readCoordinates (dialog->getTextEditorContents ("pivot"), anchor, 3)
                || ! readCoordinates (dialog->getTextEditorContents ("direction"), vector, 3)
                || (choice == 1 && (! readCoordinates (dialog->getTextEditorContents ("angle"), &angle, 1)
                    || ! readCoordinates (dialog->getTextEditorContents ("angleStep"), &step, 1)
                    || ! readCoordinates (dialog->getTextEditorContents ("shiftStep"), shift, 3))))
            {
                safe->status.setText ("Enter finite coordinates, angles and per-point steps.", juce::dontSendNotification);
                return;
            }
            const auto length = std::hypot (vector[0], vector[1], vector[2]);
            if (! std::isfinite (length) || length == 0.0)
            {
                safe->status.setText ("The axis needs a nonzero direction.", juce::dontSendNotification);
                return;
            }
            const guerrero::geometry::Point3 point {anchor[0], anchor[1], anchor[2]};
            const guerrero::geometry::Point3 unit {vector[0] / length, vector[1] / length, vector[2] / length};
            if (choice == 1)
                safe->rotateAboutAxis (point, unit, angle, step, {shift[0], shift[1], shift[2]});
            else if (choice == 2)
            {
                safe->lastRotationAxis = Station3DView::RotationAxis {point, unit};
                safe->view.setRotationGuide (safe->lastRotationAxis);
            }
        }), true);
}

bool Station3DPanel::rotateAboutAxis (guerrero::geometry::Point3 pivot, guerrero::geometry::Point3 axis,
                                     double degrees, double step, guerrero::geometry::Point3 shift)
{
    if (! hasModel)
        return false;
    auto candidate = transformedModel();
    const auto initial = std::remainder (degrees, 360.0);
    const auto increment = std::remainder (step, 360.0);
    auto cosine = std::cos (juce::degreesToRadians (initial));
    auto sine = std::sin (juce::degreesToRadians (initial));
    for (size_t i = 0; i < candidate.points.size(); ++i)
    {
        auto& point = candidate.points[i];
        const auto index = static_cast<double> (i);
        if (increment != 0.0 && i != 0)
        {
            const auto radians = juce::degreesToRadians (std::remainder (initial + index * increment, 360.0));
            cosine = std::cos (radians);
            sine = std::sin (radians);
        }
        const auto x = point.position.x - pivot.x;
        const auto y = point.position.y - pivot.y;
        const auto z = point.position.z - pivot.z;
        const auto along = (axis.x * x + axis.y * y + axis.z * z) * (1.0 - cosine);
        // Rodrigues' formula adds the parallel component and the cross product.
        point.position = {
            pivot.x + x * cosine + (axis.y * z - axis.z * y) * sine + axis.x * along + index * shift.x,
            pivot.y + y * cosine + (axis.z * x - axis.x * z) * sine + axis.y * along + index * shift.y,
            pivot.z + z * cosine + (axis.x * y - axis.y * x) * sine + axis.z * along + index * shift.z};
    }
    if (! commitGeometry (std::move (candidate), "Axis rotation"))
        return false;
    lastRotationAngle = initial;
    lastRotationAxis = Station3DView::RotationAxis {pivot, axis};
    view.setRotationGuide (lastRotationAxis);
    return true;
}

void Station3DPanel::invertDynamics()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.", juce::dontSendNotification);
        return;
    }

    auto candidate = transformedModel();
    const auto ranges = guerrero::station::rangesOf (candidate);
    const auto middle = ranges.minZ * 0.5 + ranges.maxZ * 0.5;
    for (auto& point : candidate.points)
        point.position.z = middle + (middle - point.position.z);
    commitGeometry (std::move (candidate), "Invert dynamics");
}

void Station3DPanel::chooseRounding()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.", juce::dontSendNotification);
        return;
    }
    auto* window = new juce::AlertWindow ("Round off",
        "Round the entire transformed model to the nearest multiple of each step. "
        "Zero leaves an axis unchanged. For score points, 0.25 1 0 snaps beats and quarter tones and keeps dynamics.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("steps", "0.25 1 0", "Steps X Y Z");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<Station3DPanel> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window)] (int choice)
        {
            if (choice == 1 && safe != nullptr && dialog != nullptr)
                safe->roundOff (dialog->getTextEditorContents ("steps"));
        }), true);
}

bool Station3DPanel::roundOff (const juce::String& steps)
{
    if (! hasModel)
        return false;
    double grid[3];
    if (! readCoordinates (steps, grid, 3) || grid[0] < 0 || grid[1] < 0 || grid[2] < 0
        || (grid[0] == 0 && grid[1] == 0 && grid[2] == 0))
    {
        status.setText ("Enter three non-negative steps with at least one positive value.", juce::dontSendNotification);
        return false;
    }

    auto candidate = transformedModel();
    const auto snap = [] (double value, double step)
    {
        return step == 0 ? value : std::round (value / step) * step;
    };
    bool changed = false;
    for (auto& point : candidate.points)
    {
        auto& p = point.position;
        const auto old = p;
        p = {snap (p.x, grid[0]), snap (p.y, grid[1]), snap (p.z, grid[2])};
        changed = changed || old.x != p.x || old.y != p.y || old.z != p.z;
    }
    if (! changed)
    {
        status.setText ("The model is already on this grid.", juce::dontSendNotification);
        return false;
    }
    return commitGeometry (std::move (candidate), "Round off");
}

void Station3DPanel::chooseAxisScale()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.", juce::dontSendNotification);
        return;
    }

    auto* window = new juce::AlertWindow ("Scale X/Y/Z",
        "Enter three positive factors. Values below 1 contract an axis. Values above 1 expand it.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("factors", "1 1 1", "Factors X Y Z");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<Station3DPanel> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window)] (int choice)
        {
            if (choice != 1 || safe == nullptr || dialog == nullptr || ! safe->hasModel)
                return;
            double values[3];
            if (! readCoordinates (dialog->getTextEditorContents ("factors"), values, 3))
            {
                safe->status.setText ("Enter three positive scale factors.", juce::dontSendNotification);
                return;
            }
            safe->scaleAxes ({values[0], values[1], values[2]});
        }), true);
}

bool Station3DPanel::scaleAxes (guerrero::geometry::Point3 factors)
{
    if (! hasModel)
        return false;
    if (! (factors.x > 0.0 && factors.y > 0.0 && factors.z > 0.0)
        || ! (std::isfinite (factors.x) && std::isfinite (factors.y) && std::isfinite (factors.z)))
    {
        status.setText ("Enter three positive scale factors.", juce::dontSendNotification);
        return false;
    }
    auto candidate = transformedModel();
    for (auto& point : candidate.points)
    {
        point.position.x *= factors.x;
        point.position.y *= factors.y;
        point.position.z *= factors.z;
    }
    return commitGeometry (std::move (candidate), "Scale X/Y/Z");
}

bool Station3DPanel::commitGeometry (guerrero::station::StationModel candidate, const juce::String& label, bool clearFilters)
{
    if (std::any_of (candidate.points.begin(), candidate.points.end(), [] (const auto& point)
        {
            const auto& p = point.position;
            return ! std::isfinite (p.x) || ! std::isfinite (p.y) || ! std::isfinite (p.z);
        }))
    {
        status.setText (label + " would produce an unrepresentable coordinate.", juce::dontSendNotification);
        return false;
    }
    std::string error;
    guerrero::station::StationFilter filter;
    const bool validFilter = buildFilter (filter, error);
    if ((! validFilter && ! clearFilters) || ! showFilteredModel (candidate,
            clearFilters ? guerrero::station::StationFilter {} : filter, error))
    {
        status.setText (label + " refused: " + juce::String (error), juce::dontSendNotification);
        return false;
    }
    rememberModelEdit (validFilter ? filter : guerrero::station::StationFilter {});
    baseModel = std::move (candidate);
    resetTransform();
    if (clearFilters)
        resetFilters();
    status.setText (extraStatus (label, model), juce::dontSendNotification);
    requestPreview();
    return true;
}

void Station3DPanel::applyGolden()
{
    if (! hasModel)
        return;
    auto candidate = baseModel;
    guerrero::station::applyGoldenNumber (candidate);
    commitGeometry (std::move (candidate), "Golden number");
}

void Station3DPanel::applyPlastic()
{
    if (! hasModel)
        return;
    auto candidate = baseModel;
    guerrero::station::applyPlasticNumber (candidate);
    commitGeometry (std::move (candidate), "Plastic number");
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
    auto candidate = baseModel;
    guerrero::station::toroidalCompress (candidate, frame);
    commitGeometry (std::move (candidate), "Toroidal compress");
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
    auto candidate = baseModel;
    guerrero::station::applyPerspective (candidate, amount);
    auto transformed = candidate;
    guerrero::station::transformModel (transformed, modelTransform());
    guerrero::station::StationFilter filter;
    std::string error;
    if (! buildFilter (filter, error) || ! showFilteredModel (transformed, filter, error))
    {
        status.setText ("Perspective refused: " + juce::String (error), juce::dontSendNotification);
        return;
    }
    rememberModelEdit (filter);
    baseModel = std::move (candidate);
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
}

void Station3DPanel::TagLegend::fitWidth (int width)
{
    columns = width >= 32 * 23 ? 32 : 16;
    for (const auto id : ids)
        if (id > 999)
        {
            columns = std::max (1, width / 72);
            break;
        }
    setSize (std::max (1, width), 19 * (((int) ids.size() + columns - 1) / columns));
}

void Station3DPanel::TagLegend::paint (juce::Graphics& g)
{
    g.setFont (juce::FontOptions (11.0f));
    const auto clip = g.getClipBounds();
    const int first = std::max (0, clip.getY() / 19) * columns;
    const int last = std::min ((int) ids.size(), (clip.getBottom() / 19 + 1) * columns);
    for (int i = first; i < last; ++i)
    {
        const int col = i % columns;
        const int left = getWidth() * col / columns;
        const auto cell = juce::Rectangle<int> (left, i / columns * 19, getWidth() * (col + 1) / columns - left - 1, 18);
        const auto id = ids[(size_t) i];
        const bool active = counts[(size_t) i] != 0;
        const auto fill = active ? Station3DView::tagColour (mode, id) : juce::Colour (0xff272b33);
        g.setColour (fill);
        g.fillRect (cell);
        g.setColour (active ? fill.contrasting() : juce::Colour (0xffaeb4c4));
        g.drawText (juce::String (id), cell, juce::Justification::centred, false);
    }
}

void Station3DPanel::updateLegend()
{
    const auto mode = view.getColourMode();
    const bool visible = hasModel && (mode == Station3DView::ColourMode::Voice
                                      || mode == Station3DView::ColourMode::Material);
    const bool reset = ! legendScroll.isVisible() || mode != legend.mode;
    legendScroll.setVisible (visible);
    legendTitle.setVisible (visible);
    if (visible)
    {
        legend.mode = mode;
        std::map<std::uint32_t, int> counts;
        for (const auto& point : model.points)
            ++counts[mode == Station3DView::ColourMode::Voice ? point.voiceId : point.materialId];
        const auto name = mode == Station3DView::ColourMode::Voice ? "Voices" : "Materials";
        legendTitle.setText (juce::String (name) + " in view (" + juce::String ((int) counts.size())
                             + ")    Coloured cells have visible points", juce::dontSendNotification);
        legend.setTitle (juce::String (name) + " in the Station");
        legend.ids.clear();
        legend.counts.clear();
        for (std::uint32_t i = 1; i <= 128; ++i)
        {
            legend.ids.push_back (i);
            const auto found = counts.find (i);
            legend.counts.push_back (found == counts.end() ? 0 : found->second);
        }
        for (const auto& [id, count] : counts)
            if (id == 0 || id > 128)
            {
                legend.ids.push_back (id);
                legend.counts.push_back (count);
            }
        legend.repaint();
        if (reset)
            legendScroll.setViewPosition (0, 0);
    }
    resized();
}

void Station3DPanel::updateInfo()
{
    updateLegend();
    keepWorkspaceButton.setEnabled (hasModel && composition != nullptr && onWorkspaceChange != nullptr);
    modelInformationButton.setEnabled (hasModel);
    if (! hasModel)
    {
        info.setText ("No station model.", juce::dontSendNotification);
        return;
    }
    const auto ranges = guerrero::station::rangesOf (model);
    juce::String pointsText = "points "
                              + juce::String ((int) model.points.size());
    if (model.points.size() != baseModel.points.size())
        pointsText << " (of " << juce::String ((int) baseModel.points.size())
                   << ")";
    info.setText (pointsText
                      + "  voices " + juce::String ((int) ranges.voices)
                      + "\nx " + juce::String (ranges.minX, 2) + ".."
                      + juce::String (ranges.maxX, 2)
                      + "  y " + juce::String (ranges.minY, 1) + ".."
                      + juce::String (ranges.maxY, 1)
                      + "  z " + juce::String (ranges.minZ, 2) + ".."
                      + juce::String (ranges.maxZ, 2),
                  juce::dontSendNotification);
}

void Station3DPanel::showModelInformation()
{
    if (! hasModel)
        return;

    const auto ranges = guerrero::station::rangesOf (model);
    std::set<guerrero::MaterialId> materials;
    for (const auto& point : model.points)
        materials.insert (point.materialId);

    juce::String report;
    report << "Points: " << (int) model.points.size() << " of " << (int) baseModel.points.size()
           << "\nVoices: " << (int) ranges.voices << "\nMaterials: " << (int) materials.size();
    const auto appendRange = [&report] (const char* axis, double minimum, double maximum)
    {
        report << "\n" << axis << ": " << juce::String (minimum, 3) << " to " << juce::String (maximum, 3)
               << "  (span " << juce::String (maximum - minimum, 3) << ")";
    };
    if (! ranges.empty)
    {
        report << "\n";
        appendRange ("X", ranges.minX, ranges.maxX);
        appendRange ("Y", ranges.minY, ranges.maxY);
        appendRange ("Z", ranges.minZ, ranges.maxZ);
    }

    const auto projection = guerrero::station::projectBack (model, projectionOptions());
    report << "\n\nScore projection";
    if (projection.success)
    {
        const auto polyphony = guerrero::station::polyphonyOf (projection.events, guerrero::station::PolyphonyUnit::Pitches);
        report << "\nEvents: " << (int) projection.events.size()
               << "\nDropped points: " << (int) projection.dropped
               << "\nPeak simultaneous pitches: " << (int) polyphony.peakPolyphony;
        if (projection.allocatedVoices > 0)
            report << "\nVoices allocated: " << (int) projection.allocatedVoices
                   << " (" << (int) polyphony.voicesUsed << " sounding)";
    }
    else
    {
        report << "\n" << juce::String (projection.error);
    }

    auto content = std::make_unique<juce::TextEditor>();
    content->setMultiLine (true);
    content->setReadOnly (true);
    content->setText (report, false);
    content->setSize (400, 246);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Station information";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

bool Station3DPanel::commitProjectionFields (std::string& error)
{
    compositionlab::ui::LabNumberField* fields[] = {
        &beatMinField, &beatMaxField, &pitchMinField, &pitchMaxField, &onsetGridField};
    for (auto* field : fields)
    {
        if (! field->commit())
        {
            error = field->getValidationError().toStdString();
            return false;
        }
    }
    if (projectPerspectiveToggle.getToggleState() && ! perspectiveField.commit())
    {
        error = perspectiveField.getValidationError().toStdString();
        return false;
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
    options.joinCoincidentPitches = joinChordsToggle.getToggleState();
    options.onsetGridTicks = static_cast<std::uint32_t> (std::llround (onsetGridField.getValue()));
    options.perspective = projectPerspectiveToggle.getToggleState() ? perspectiveField.getValue() : 0.0;
    options.oneTickDurations = oneTickDurationsToggle.getToggleState();
    options.pitchReading = static_cast<guerrero::station::PitchReading> (pitchReadingChoice.getSelectedId() - 1);
    options.preserveTime = preserveTimeToggle.getToggleState();
    options.splitVoices = splitVoicesToggle.getToggleState();
    return options;
}

void Station3DPanel::refreshPreviewNow()
{
    previewScheduler.cancel();
    polyphonyOverrideArmed = false;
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
    polyphonyReport = guerrero::station::polyphonyOf (previewResult.events);
    juce::String message = "Preview: projects "
                               + juce::String ((int) previewResult.events.size())
                               + " events, dropped "
                               + juce::String ((int) previewResult.dropped)
                               + " - not applied";
    if (previewResult.allocatedVoices > 0)
        message << " / " << (int) previewResult.allocatedVoices << " voices allocated";
    if (polyphonyReport.needsAllocationWarning)
        message << "; allocation warning: "
                << polyphonyWarningSummary (polyphonyReport);
    status.setText (message, juce::dontSendNotification);
    notifyPreviewChanged();
}

void Station3DPanel::previewBack()
{
    previewScheduler.flush();
}

bool Station3DPanel::copyForPaste()
{
    if (! onCopyForPaste)
        return false;
    refreshPreviewNow();
    if (! previewValid || previewResult.events.empty())
        return false;

    onCopyForPaste (previewResult.events);
    auto message = "Copied " + juce::String (static_cast<int> (previewResult.events.size()))
        + " projected events. Choose a score voice and slot, then Paste.";
    if (previewResult.dropped != 0)
        message << " Dropped points: " << previewResult.dropped << ".";
    if (polyphonyReport.needsAllocationWarning)
        message << " Allocation warning: " << polyphonyWarningSummary (polyphonyReport);
    status.setText (message, juce::dontSendNotification);
    return true;
}

bool Station3DPanel::keepWorkspace()
{
    if (! hasModel || composition == nullptr || onWorkspaceChange == nullptr)
        return false;

    guerrero::station::Workspace workspace;
    std::string error;
    suppressCallbacks = true;
    for (auto* field : {&rotXField, &rotYField, &rotZField, &scaleField, &moveXField, &moveYField, &moveZField})
        if (! field->commit())
        {
            error = field->getValidationError().toStdString();
            break;
        }
    if (error.empty())
        commitProjectionFields (error);
    if (error.empty())
        buildFilter (workspace.filter, error);
    suppressCallbacks = false;
    if (! error.empty())
    {
        status.setText ("Station model was not saved: " + juce::String (error), juce::dontSendNotification);
        return false;
    }

    workspace.source = baseModel;
    workspace.rotationDegrees = {rotXField.getValue(), rotYField.getValue(), rotZField.getValue()};
    workspace.translation = {moveXField.getValue(), moveYField.getValue(), moveZField.getValue()};
    workspace.scale = scaleField.getValue();
    workspace.projection = projectionOptions();
    const auto snapshot = std::make_shared<const guerrero::station::Workspace> (std::move (workspace));
    if (! onWorkspaceChange (snapshot, error))
    {
        status.setText ("Station model was not saved: " + juce::String (error), juce::dontSendNotification);
        return false;
    }

    savedWorkspace = composition->stationWorkspace;
    status.setText ("Station model kept with the score. Save the document to keep it on disk.",
                    juce::dontSendNotification);
    return true;
}

void Station3DPanel::removeWorkspace()
{
    if (! savedWorkspace || composition == nullptr || onWorkspaceChange == nullptr)
        return;
    std::string error;
    if (! onWorkspaceChange (nullptr, error))
    {
        status.setText ("Station model was not removed: " + juce::String (error), juce::dontSendNotification);
        return;
    }
    setComposition (composition, true);
    status.setText ("Station model removed from the score.", juce::dontSendNotification);
}

void Station3DPanel::setProjection (const guerrero::station::ProjectionOptions& p)
{
    beatMinField.setValue (p.minBeat);
    beatMaxField.setValue (p.maxBeat);
    pitchMinField.setValue (p.minPitch);
    pitchMaxField.setValue (p.maxPitch);
    onsetGridField.setValue (p.onsetGridTicks);
    compressToggle.setToggleState (p.compressOutOfRange, juce::dontSendNotification);
    preserveTimeToggle.setToggleState (p.preserveTime, juce::dontSendNotification);
    splitVoicesToggle.setToggleState (p.splitVoices, juce::dontSendNotification);
    scaleDurationsToggle.setToggleState (p.scaleDurations, juce::dontSendNotification);
    joinChordsToggle.setToggleState (p.joinCoincidentPitches, juce::dontSendNotification);
    projectPerspectiveToggle.setToggleState (p.perspective > 0.0, juce::dontSendNotification);
    oneTickDurationsToggle.setToggleState (p.oneTickDurations, juce::dontSendNotification);
    pitchReadingChoice.setSelectedId (static_cast<int> (p.pitchReading) + 1, false);
    updateProjectionControls();
    if (p.perspective > 0.0)
    {
        perspectiveField.setValue (p.perspective);
        if (perspectiveViewToggle.getToggleState())
            view.setPerspective (perspectiveField.getValue());
    }
}

void Station3DPanel::updateProjectionControls()
{
    const bool spatial = pitchReadingChoice.getSelectedId() == 1;
    const bool compress = compressToggle.getToggleState();
    preserveTimeToggle.setEnabled (spatial && compress);
    oneTickDurationsToggle.setEnabled (spatial);
    scaleDurationsToggle.setEnabled (spatial && ! oneTickDurationsToggle.getToggleState()
                                    && (! compress || ! preserveTimeToggle.getToggleState()));
    joinChordsToggle.setEnabled (spatial && ! splitVoicesToggle.getToggleState());
}

void Station3DPanel::restoreWorkspace()
{
    hasModel = savedWorkspace != nullptr;
    baseModel = hasModel ? savedWorkspace->source : guerrero::station::StationModel {};
    model = baseModel;
    rememberPrimalModel();
    resetFilters();
    resetTransform();
    setProjection (hasModel ? savedWorkspace->projection : guerrero::station::ProjectionOptions {});
    if (! hasModel)
    {
        view.setModel (nullptr);
        updateInfo();
        return;
    }

    restoreModelControls (*savedWorkspace);
    std::string error;
    if (refreshModelFromTransform (error))
        status.setText ("Restored the Station model from the score.", juce::dontSendNotification);
    else
    {
        view.setModel (&model);
        updateInfo();
        status.setText ("Station view could not restore the filter: " + juce::String (error), juce::dontSendNotification);
    }
}

void Station3DPanel::restoreModelControls (const guerrero::station::Workspace& workspace)
{
    resetFilters();
    rotXField.setValue (workspace.rotationDegrees.x);
    rotYField.setValue (workspace.rotationDegrees.y);
    rotZField.setValue (workspace.rotationDegrees.z);
    moveXField.setValue (workspace.translation.x);
    moveYField.setValue (workspace.translation.y);
    moveZField.setValue (workspace.translation.z);
    scaleField.setValue (workspace.scale);
    auto toItems = [] (const auto& ids)
    {
        juce::StringArray items;
        for (const auto id : ids)
            items.add (juce::String (id));
        return items;
    };
    filterVoicesField.setItems (toItems (workspace.filter.voices));
    filterMaterialsField.setItems (toItems (workspace.filter.materials));
    if (workspace.filter.colour)
        colourField.setValue (*workspace.filter.colour);
    const auto& z = workspace.filter.zone;
    for (const auto& bound : {std::pair {&zoneMinXField, z.minX}, std::pair {&zoneMaxXField, z.maxX},
                              std::pair {&zoneMinYField, z.minY}, std::pair {&zoneMaxYField, z.maxY},
                              std::pair {&zoneMinZField, z.minZ}, std::pair {&zoneMaxZField, z.maxZ}})
        if (bound.second)
            bound.first->setValue (*bound.second);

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
        polyphonyOverrideArmed = false;
        status.setText ("Preview refused: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    auto result = guerrero::station::projectBack (model, projectionOptions());
    if (! result.success)
    {
        previewValid = false;
        polyphonyOverrideArmed = false;
        status.setText ("Preview refused: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    const auto report = guerrero::station::polyphonyOf (result.events);
    polyphonyReport = report;
    if (report.needsAllocationWarning && ! polyphonyOverrideArmed)
    {
        polyphonyOverrideArmed = true;
        status.setText ("Allocation warning: "
                            + polyphonyWarningSummary (report)
                            + " - Send again to confirm.",
                        juce::dontSendNotification);
        return;
    }

    guerrero::EventId nextId = 1;
    for (const auto& event : composition->events)
        nextId = std::max (nextId, event.id + 1);
    for (const auto& event : composition->secondLayer)
        nextId = std::max (nextId, event.id + 1);

    const int sent = (int) result.events.size();
    for (auto& event : result.events)
        event.id = nextId++;
    if (prepareScoreTiming)
    {
        const auto timingError = prepareScoreTiming (result.events);
        if (timingError.isNotEmpty())
        {
            status.setText ("Send refused: " + timingError, juce::dontSendNotification);
            return;
        }
    }
    for (auto& event : result.events)
        composition->events.push_back (std::move (event));

    previewResult = {};
    previewActive = false;
    previewValid = false;
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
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
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void Station3DPanel::rememberModelEdit (const guerrero::station::StationFilter& filter)
{
    priorModel.emplace();
    priorModel->source = baseModel;
    priorModel->filter = filter;
    priorModel->rotationDegrees = {rotXField.getValue(), rotYField.getValue(), rotZField.getValue()};
    priorModel->translation = {moveXField.getValue(), moveYField.getValue(), moveZField.getValue()};
    priorModel->scale = scaleField.getValue();
    undoModelButton.setEnabled (true);
}

void Station3DPanel::undoModelEdit()
{
    if (! priorModel)
        return;
    auto candidate = priorModel->source;
    const auto& previous = *priorModel;
    guerrero::station::transformModel (candidate, guerrero::station::workspaceTransform (
        previous.scale, previous.rotationDegrees, previous.translation));
    std::string error;
    // A prior filter may have matched nothing before the edit that repaired the view.
    if (! showFilteredModel (candidate, previous.filter, error))
    {
        if (! showFilteredModel (candidate, {}, error))
        {
            status.setText ("Model undo refused: " + juce::String (error), juce::dontSendNotification);
            return;
        }
        priorModel->filter = {};
    }
    restoreModelControls (previous);
    baseModel = std::move (priorModel->source);
    priorModel.reset();
    undoModelButton.setEnabled (false);
    view.setRotationGuide (std::nullopt);
    updateInfo();
    requestPreview();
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

void Station3DPanel::loadFile (bool collOnly)
{
    chooser = std::make_unique<juce::FileChooser> (
        collOnly ? "Import a Max coll trajectory" : "Load a 3D station file",
        juce::File(), collOnly ? "*.coll;*.txt" : "*.station3d;*.json");
    chooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this, collOnly] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (! file.existsAsFile())
                return;
            readStationFile (file, collOnly);
        });
}

bool Station3DPanel::readStationFile (const juce::File& file, bool collOnly)
{
    guerrero::station::StationModel loaded;
    std::string error;
    const auto text = file.loadFileAsString().toStdString();
    std::optional<guerrero::station::ProjectionOptions> projection;
    const bool valid = collOnly ? guerrero::station::loadStationColl (text, loaded, error)
                                : guerrero::station::loadStationModel (text, loaded, error, &projection);
    if (! valid)
    {
        status.setText ("Load failed: " + juce::String (error),
                        juce::dontSendNotification);
        return false;
    }
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    baseModel = std::move (loaded);
    rememberPrimalModel();
    model = baseModel;
    hasModel = true;
    previewActive = false;
    previewValid = false;
    previewResult = {};
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    resetFilters();
    resetTransform();
    if (projection)
        setProjection (*projection);
    view.setModel (&model);
    updateInfo();
    if (hadPreview)
        notifyPreviewChanged();
    requestPreview();
    if (collOnly)
        status.setText ("Imported " + file.getFileName(), juce::dontSendNotification);
    return true;
}

void Station3DPanel::saveFile (SaveFormat format)
{
    const bool coll = format != SaveFormat::Native;
    if (! hasModel || (coll && model.points.empty()))
    {
        status.setText ("Import or load a station model first.",
                        juce::dontSendNotification);
        return;
    }
    const auto suggested = coll
        ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
              .getChildFile (format == SaveFormat::CollWithPolyphony ? "trajectory-poly.coll" : "trajectory.coll")
        : juce::File();
    chooser = std::make_unique<juce::FileChooser> (
        coll ? "Export a Max coll trajectory" : "Save the 3D station file",
        suggested, coll ? "*.coll" : "*.station3d");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, format] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;
            writeStationFile (file, format);
        });
}

bool Station3DPanel::writeStationFile (const juce::File& file, SaveFormat format)
{
    const bool coll = format != SaveFormat::Native;
    std::string error;
    if (! coll && ! commitProjectionFields (error))
    {
        status.setText ("Save refused: " + juce::String (error), juce::dontSendNotification);
        return false;
    }
    const auto projection = projectionOptions();
    const auto text = coll ? guerrero::station::saveStationColl (model, format == SaveFormat::CollWithPolyphony)
                           : guerrero::station::saveStationModel (model, &projection);
    if (! file.replaceWithText (juce::String::fromUTF8 (text.c_str())))
    {
        status.setText ("Could not write " + file.getFullPathName(),
                        juce::dontSendNotification);
        return false;
    }
    status.setText ("Saved " + file.getFileName(),
                    juce::dontSendNotification);
    return true;
}

void Station3DPanel::importGeometryFile (bool openMusic)
{
    chooser = std::make_unique<juce::FileChooser> (
        openMusic ? "Import OpenMusic XYZ" : "Import a 3D point cloud",
        juce::File(), openMusic ? "*.txt;*.xyz" : "*.station3d;*.obj;*.ply");
    chooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file != juce::File())
                loadGeometryFile (file);
        });
}

bool Station3DPanel::loadGeometryFile (const juce::File& file)
{
    if (file.hasFileExtension ("station3d"))
        return readStationFile (file, false);
    const bool openMusic = file.hasFileExtension ("txt;xyz");
    std::string text;
    if (openMusic)
    {
        juce::FileInputStream stream (file);
        if (! stream.openedOk())
        {
            status.setText ("Could not open " + file.getFileName(), juce::dontSendNotification);
            return false;
        }
        juce::MemoryBlock bytes;
        stream.readIntoMemoryBlock (bytes, guerrero::geometry::kMaxOpenMusicPointBytes + 1);
        if (bytes.getSize() > 0)
            text.assign (static_cast<const char*> (bytes.getData()), bytes.getSize());
    }
    else
        text = file.loadFileAsString().toStdString();
    std::vector<guerrero::geometry::Point3> points;
    std::string error;
    const bool ok = openMusic ? guerrero::geometry::parseOpenMusicPoints (text, points, error)
        : file.hasFileExtension ("ply")
        ? guerrero::geometry::parsePlyPoints (text, points, error)
        : guerrero::geometry::parseObjPoints (text, points, error);
    if (! ok)
    {
        status.setText ("3D import failed: " + juce::String (error),
                        juce::dontSendNotification);
        return false;
    }

    loadGeometryPoints (points, file.getFileName());
    return true;
}

void Station3DPanel::loadGeometryPoints (const std::vector<guerrero::geometry::Point3>& points,
                                        const juce::String& source,
                                        const std::vector<guerrero::VoiceId>& pointVoices,
                                        const std::vector<guerrero::MaterialId>& pointMaterials)
{
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    baseModel = compositionlab::stationObject (points, pointVoices, pointMaterials);
    rememberPrimalModel();
    model = baseModel;
    hasModel = true;
    previewActive = false;
    previewValid = false;
    previewResult = {};
    polyphonyOverrideArmed = false;
    polyphonyReport = {};
    resetFilters();
    resetTransform();
    view.setModel (&model);
    // Material-only generator clouds have no voice distinctions to display.
    if (pointVoices.empty() && ! pointMaterials.empty() && pointMaterials.size() == points.size()
        && view.getColourMode() == Station3DView::ColourMode::Voice)
    {
        colourModeChoice.setSelectedId (2, false);
        applyColourModeChoice();
    }
    updateInfo();
    if (hadPreview)
        notifyPreviewChanged();
    status.setText ("Imported " + juce::String ((int) points.size())
                        + " points from " + source,
                    juce::dontSendNotification);
    requestPreview();
}

void Station3DPanel::exportGeometryFile (bool openMusic)
{
    if (! hasModel)
    {
        status.setText ("Import a model first.", juce::dontSendNotification);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> (
        openMusic ? "Export OpenMusic XYZ rows" : "Export the station points",
        juce::File (openMusic ? "station.txt" : "station.obj"),
        openMusic ? "*.txt;*.xyz" : "*.obj;*.ply");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file != juce::File())
                writeGeometryFile (file);
        });
}

bool Station3DPanel::writeGeometryFile (const juce::File& file)
{
    if (! hasModel)
        return false;
    const auto points = guerrero::station::pointsOfModel (model);
    const bool openMusic = file.hasFileExtension ("txt;xyz");
    if (openMusic && points.empty())
    {
        status.setText ("No points to export.", juce::dontSendNotification);
        return false;
    }
    const auto text = openMusic ? guerrero::geometry::writeOpenMusicPoints (points)
        : file.hasFileExtension ("ply") ? guerrero::geometry::writePlyPoints (points)
                                        : guerrero::geometry::writeObjPoints (points);
    if (! file.replaceWithText (juce::String::fromUTF8 (text.c_str())))
    {
        status.setText ("Could not write " + file.getFullPathName(), juce::dontSendNotification);
        return false;
    }
    status.setText ("Exported " + juce::String ((int) points.size())
                        + " points to " + file.getFileName(), juce::dontSendNotification);
    return true;
}

//==============================================================================
// Headless test hooks: drive the same fields/callbacks the UI uses.

bool Station3DPanel::setNumberForTest (const juce::String& key, double value,
                                       bool flush)
{
    compositionlab::ui::LabNumberField* field = nullptr;
    if (key == "rotX") field = &rotXField;
    else if (key == "rotationStep") field = &rotationStepField;
    else if (key == "rotY") field = &rotYField;
    else if (key == "rotZ") field = &rotZField;
    else if (key == "scale") field = &scaleField;
    else if (key == "moveStep") field = &moveStepField;
    else if (key == "moveX") field = &moveXField;
    else if (key == "moveY") field = &moveYField;
    else if (key == "moveZ") field = &moveZField;
    else if (key == "beatMin") field = &beatMinField;
    else if (key == "beatMax") field = &beatMaxField;
    else if (key == "pitchMin") field = &pitchMinField;
    else if (key == "pitchMax") field = &pitchMaxField;
    else if (key == "onsetGridTicks") field = &onsetGridField;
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
    if (key == "traceLevels") toggle = &traceLevelsToggle;
    else if (key == "compress") toggle = &compressToggle;
    else if (key == "preserveTime") toggle = &preserveTimeToggle;
    else if (key == "splitVoices") toggle = &splitVoicesToggle;
    else if (key == "scaleDurations") toggle = &scaleDurationsToggle;
    else if (key == "joinCoincidentPitches") toggle = &joinChordsToggle;
    else if (key == "axes") toggle = &axesToggle;
    else if (key == "grid") toggle = &gridToggle;
    else if (key == "perspectiveView") toggle = &perspectiveViewToggle;
    else if (key == "perspectiveTransfer") toggle = &projectPerspectiveToggle;
    else if (key == "oneTickDurations") toggle = &oneTickDurationsToggle;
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

bool Station3DPanel::setFilterListsForTest (const juce::StringArray& voices,
                                            const juce::StringArray& materials,
                                            bool flush)
{
    suppressCallbacks = true;
    filterVoicesField.setItems (voices);
    filterMaterialsField.setItems (materials);
    suppressCallbacks = false;
    onFilterChanged();
    if (flush && previewScheduler.isPending())
        previewScheduler.flush();
    return true;
}

bool Station3DPanel::setOptionalNumberForTest (const juce::String& key,
                                               std::optional<double> value,
                                               bool flush)
{
    compositionlab::ui::LabNumberField* field = nullptr;
    if (key == "colour") field = &colourField;
    else if (key == "zoneMinX") field = &zoneMinXField;
    else if (key == "zoneMaxX") field = &zoneMaxXField;
    else if (key == "zoneMinY") field = &zoneMinYField;
    else if (key == "zoneMaxY") field = &zoneMaxYField;
    else if (key == "zoneMinZ") field = &zoneMinZField;
    else if (key == "zoneMaxZ") field = &zoneMaxZField;
    if (field == nullptr)
        return false;
    if (value.has_value())
        field->setValue (*value, true);
    else
        field->clearValue (true);
    if (flush && previewScheduler.isPending())
        previewScheduler.flush();
    return true;
}

bool Station3DPanel::setViewChoiceForTest (const juce::String& key,
                                           const juce::String& text)
{
    compositionlab::ui::LabChoiceField* field = nullptr;
    if (key == "axis" || key == "axisView") field = &axisViewChoice;
    else if (key == "colourMode" || key == "colour") field = &colourModeChoice;
    else if (key == "tracer") field = &tracerChoice;
    else if (key == "pitchReading") field = &pitchReadingChoice;
    if (field == nullptr)
        return false;
    const auto& combo = field->getComboBox();
    int found = 0;
    for (int i = 0; i < combo.getNumItems(); ++i)
        if (combo.getItemText (i) == text)
        {
            found = i + 1;
            break;
        }
    if (found == 0)
        return false;
    field->setSelectedId (found, false);
    if (field == &axisViewChoice)
        applyAxisViewChoice();
    else if (field == &colourModeChoice)
        applyColourModeChoice();
    else if (field == &tracerChoice)
        applyTracerChoice();
    else
        pitchReadingChoice.onChange();
    return true;
}

bool Station3DPanel::setViewAngleForTest (const juce::String& key, double value)
{
    compositionlab::ui::LabNumberField* field = nullptr;
    if (key == "yaw" || key == "viewYaw") field = &viewYawField;
    else if (key == "pitch" || key == "viewPitch") field = &viewPitchField;
    if (field == nullptr)
        return false;
    field->setValue (value, true);
    view.setViewAngles (viewYawField.getValue(), viewPitchField.getValue());
    return true;
}

int Station3DPanel::directTextEditorCountForTest() const
{
    int count = 0;
    for (int i = 0; i < getNumChildComponents(); ++i)
        if (dynamic_cast<juce::TextEditor*> (getChildComponent (i)) != nullptr)
            ++count;
    return count;
}

double Station3DPanel::getNumberForTest (const juce::String& key) const
{
    const compositionlab::ui::LabNumberField* field = nullptr;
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
    else if (key == "colour") field = &colourField;
    else if (key == "zoneMinX") field = &zoneMinXField;
    else if (key == "zoneMaxX") field = &zoneMaxXField;
    else if (key == "zoneMinY") field = &zoneMinYField;
    else if (key == "zoneMaxY") field = &zoneMaxYField;
    else if (key == "zoneMinZ") field = &zoneMinZField;
    else if (key == "zoneMaxZ") field = &zoneMaxZField;
    else if (key == "yaw" || key == "viewYaw") field = &viewYawField;
    else if (key == "pitch" || key == "viewPitch") field = &viewPitchField;
    return field != nullptr ? field->getValue() : 0.0;
}

void Station3DPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    auto heading = area.removeFromTop (24);
    modelInformationButton.setBounds (heading.removeFromRight (110).reduced (0, 1));
    title.setBounds (heading);
    view.setBounds (area.removeFromTop (200));
    area.removeFromTop (2);
    info.setBounds (area.removeFromTop (30));
    pointReadout.setBounds (area.removeFromTop (28));
    if (legendScroll.isVisible())
    {
        legendTitle.setBounds (area.removeFromTop (20));
        legendScroll.setBounds (area.removeFromTop (76));
        legend.fitWidth (legendScroll.getWidth() - legendScroll.getScrollBarThickness());
        area.removeFromTop (4);
    }
    area.removeFromTop (4);

    auto selectionHeading = area.removeFromTop (24);
    importSelectionButton.setBounds (selectionHeading.removeFromRight (152).reduced (0, 1));
    selectionTitle.setBounds (selectionHeading);
    auto importOptions = area.removeFromTop (24);
    drawModelButton.setBounds (importOptions.removeFromLeft (122).reduced (0, 1));
    traceLevelsToggle.setBounds (importOptions.reduced (4, 0));
    voicesField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    materialsField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    fromField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    toField.setBounds (area.removeFromTop (24));

    auto pairRow = [&area] (juce::Component& left, juce::Component& right,
                            int height = 24)
    {
        auto row = area.removeFromTop (height);
        const int gap = 6;
        const int width = (row.getWidth() - gap) / 2;
        left.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (gap);
        right.setBounds (row);
        area.removeFromTop (2);
    };

    area.removeFromTop (4);
    auto filterHeading = area.removeFromTop (24);
    removePointsButton.setBounds (filterHeading.removeFromRight (150).reduced (0, 1));
    filterTitle.setBounds (filterHeading);
    pairRow (filterVoicesField, filterMaterialsField, 76);
    colourField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    pairRow (zoneMinXField, zoneMaxXField);
    pairRow (zoneMinYField, zoneMaxYField);
    pairRow (zoneMinZField, zoneMaxZField);

    area.removeFromTop (4);
    viewTitle.setBounds (area.removeFromTop (16));
    axisViewChoice.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    pairRow (viewYawField, viewPitchField);
    pairRow (colourModeChoice, tracerChoice);
    resetViewButton.setBounds (area.removeFromTop (24).removeFromLeft (130));

    area.removeFromTop (4);
    auto transformHeading = area.removeFromTop (24);
    undoModelButton.setBounds (transformHeading.removeFromRight (122).reduced (0, 1));
    transformTitle.setBounds (transformHeading);
    auto fieldRow = [&area] (compositionlab::ui::LabNumberField& field)
    {
        field.setBounds (area.removeFromTop (24));
        area.removeFromTop (2);
    };
    fieldRow (rotationStepField);
    fieldRow (rotXField);
    fieldRow (rotYField);
    fieldRow (rotZField);
    fieldRow (scaleField);
    fieldRow (moveStepField);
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
    perspectiveButton.setBounds (extras.removeFromLeft (113).reduced (0, 1));
    extras.removeFromLeft (4);
    roundButton.setBounds (extras.removeFromLeft (83).reduced (0, 1));
    area.removeFromTop (2);
    auto axisRow = area.removeFromTop (24);
    rotationAxisButton.setBounds (axisRow.removeFromRight (142).reduced (2, 1));
    perspectiveField.setBounds (axisRow);
    area.removeFromTop (2);
    auto extraActions = area.removeFromTop (24);
    invertDynamicsButton.setBounds (extraActions.removeFromLeft (122).reduced (0, 1));
    extraActions.removeFromLeft (4);
    scaleAxesButton.setBounds (extraActions.removeFromLeft (122).reduced (0, 1));
    perspectiveViewToggle.setBounds (extraActions.reduced (4, 0));

    area.removeFromTop (4);
    projectionTitle.setBounds (area.removeFromTop (16));
    fieldRow (beatMinField);
    fieldRow (beatMaxField);
    fieldRow (pitchMinField);
    fieldRow (pitchMaxField);
    onsetGridField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    pitchReadingChoice.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);

    auto toggles = area.removeFromTop (22);
    compressToggle.setBounds (toggles.removeFromLeft (150));
    preserveTimeToggle.setBounds (toggles.removeFromLeft (130));
    toggles = area.removeFromTop (22);
    scaleDurationsToggle.setBounds (toggles.removeFromLeft (130));
    oneTickDurationsToggle.setBounds (toggles.removeFromLeft (128));
    toggles = area.removeFromTop (22);
    joinChordsToggle.setBounds (toggles.removeFromLeft (164));
    axesToggle.setBounds (toggles.removeFromLeft (70));
    gridToggle.setBounds (toggles.removeFromLeft (70));
    toggles = area.removeFromTop (22);
    projectPerspectiveToggle.setBounds (toggles.removeFromLeft (172));
    splitVoicesToggle.setBounds (toggles.removeFromLeft (110));

    area.removeFromTop (4);
    status.setBounds (area.removeFromBottom (34));
    auto buttons = area.removeFromBottom (26);
    retrievePrimalButton.setBounds (buttons.removeFromLeft (122).reduced (0, 1));
    buttons.removeFromLeft (4);
    pointColourButton.setBounds (buttons.removeFromLeft (110).reduced (0, 1));
    buttons = area.removeFromBottom (26);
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
    copyForPasteButton.setBounds (buttons.removeFromLeft (112).reduced (0, 1));
    buttons.removeFromLeft (4);
    undoButton.setBounds (buttons.removeFromLeft (56).reduced (0, 1));
    buttons.removeFromLeft (4);
    cancelButton.setBounds (buttons.removeFromLeft (58).reduced (0, 1));
    buttons.removeFromLeft (4);
    keepWorkspaceButton.setBounds (buttons.removeFromLeft (128).reduced (0, 1));
    buttons = area.removeFromBottom (26);
    resetButton.setBounds (buttons.removeFromLeft (90).reduced (0, 1));
    buttons.removeFromLeft (4);
    previewButton.setBounds (buttons.removeFromLeft (82).reduced (0, 1));
    buttons.removeFromLeft (4);
    sendButton.setBounds (buttons.removeFromLeft (104).reduced (0, 1));
}

void Station3DPanel::paint (juce::Graphics& g)
{
    g.setColour (compositionlab::ui::labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (compositionlab::ui::labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
