#include "Station3DPanel.h"

#include "guerrero/geometry/PointCloudIO.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kTicksPerBeat = 960;

bool parseBeat (const juce::String& text, guerrero::RationalBeatTime& out)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty())
        return false;
    const double value = trimmed.getDoubleValue();
    if (! std::isfinite (value))
        return false;
    out = guerrero::RationalBeatTime (
              static_cast<std::int64_t> (std::llround (value * kTicksPerBeat)),
              kTicksPerBeat)
              .canonical();
    return out.isValid();
}

bool parseList (const juce::String& text, std::vector<int>& out)
{
    out.clear();
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || trimmed.equalsIgnoreCase ("all"))
        return true;
    juce::StringArray parts;
    parts.addTokens (trimmed, ",", "");
    for (const auto& part : parts)
    {
        const auto value = part.trim();
        if (value.isEmpty())
            continue;
        if (! value.containsOnly ("0123456789"))
            return false;
        out.push_back (value.getIntValue());
    }
    return true;
}

} // anonymous namespace

Station3DPanel::Station3DPanel()
{
    title.setText ("3D station", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    addAndMakeVisible (view);
    view.onRotate = [this] (double deltaYaw, double deltaPitch)
    {
        const double yaw =
            rotYEditor.getText().getDoubleValue() + deltaYaw;
        const double pitch =
            rotXEditor.getText().getDoubleValue() + deltaPitch;
        rotYEditor.setText (juce::String (yaw, 2), juce::dontSendNotification);
        rotXEditor.setText (juce::String (pitch, 2), juce::dontSendNotification);
        applyTransform();
    };

    info.setFont (juce::Font (juce::FontOptions (10.5f)));
    info.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    info.setJustificationType (juce::Justification::topLeft);
    info.setText ("No station model.", juce::dontSendNotification);
    addAndMakeVisible (info);

    auto makeLabel = [this] (juce::Label& label, const char* text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (11.5f)));
        label.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
        addAndMakeVisible (label);
    };
    auto makeEditor = [this] (juce::TextEditor& editor, const char* text,
                              const char* restriction)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setInputRestrictions (24, restriction);
        editor.setFont (juce::Font (juce::FontOptions (11.5f)));
        addAndMakeVisible (editor);
    };

    selectionTitle.setText ("Import selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);
    makeLabel (voicesLabel, "Voices");
    makeEditor (voicesEditor, "all", "0123456789, ");
    makeLabel (materialsLabel, "Materials");
    makeEditor (materialsEditor, "all", "0123456789, ");
    makeLabel (fromLabel, "From beat");
    makeEditor (fromEditor, "", "-0123456789.");
    makeLabel (toLabel, "To beat");
    makeEditor (toEditor, "", "-0123456789.");

    transformTitle.setText ("Transform", juce::dontSendNotification);
    transformTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    transformTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (transformTitle);
    makeLabel (rotXLabel, "Rot X (deg)");
    makeEditor (rotXEditor, "0", "-0123456789.");
    makeLabel (rotYLabel, "Rot Y (deg)");
    makeEditor (rotYEditor, "0", "-0123456789.");
    makeLabel (rotZLabel, "Rot Z (deg)");
    makeEditor (rotZEditor, "0", "-0123456789.");
    makeLabel (scaleLabel, "Scale");
    makeEditor (scaleEditor, "1", "-0123456789.");
    makeLabel (moveXLabel, "Move X");
    makeEditor (moveXEditor, "0", "-0123456789.");
    makeLabel (moveYLabel, "Move Y");
    makeEditor (moveYEditor, "0", "-0123456789.");
    makeLabel (moveZLabel, "Move Z");
    makeEditor (moveZEditor, "0", "-0123456789.");

    extrasTitle.setText ("Mathematical extras", juce::dontSendNotification);
    extrasTitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    extrasTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (extrasTitle);
    makeEditor (perspectiveEditor, "0.5", "-0123456789.");
    perspectiveEditor.setTooltip ("Perspective strength 0..1; Z is depth");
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
    projectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (projectionTitle);
    makeLabel (beatsLabel, "Beats");
    makeEditor (beatMinEditor, "0", "-0123456789.");
    makeEditor (beatMaxEditor, "16", "-0123456789.");
    makeLabel (pitchLabel, "Pitch");
    makeEditor (pitchMinEditor, "0", "0123456789");
    makeEditor (pitchMaxEditor, "127", "0123456789");

    addAndMakeVisible (compressToggle);
    addAndMakeVisible (scaleDurationsToggle);
    addAndMakeVisible (axesToggle);
    addAndMakeVisible (gridToggle);
    compressToggle.setToggleState (true, juce::dontSendNotification);
    scaleDurationsToggle.setToggleState (true, juce::dontSendNotification);
    axesToggle.setToggleState (true, juce::dontSendNotification);
    gridToggle.setToggleState (true, juce::dontSendNotification);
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
    resetButton.onClick = [this] { resetTransform(); };
    previewButton.onClick = [this] { previewBack(); };
    sendButton.onClick = [this] { sendToDocument(); };
    undoButton.onClick = [this] { undo(); };
    for (auto* button : { &importButton, &loadButton, &saveButton,
                          &centreButton, &resetButton, &previewButton,
                          &sendButton, &undoButton })
        addAndMakeVisible (*button);

    status.setFont (juce::Font (juce::FontOptions (10.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Import, transform, then project it back.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);
}

void Station3DPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    undoStack.clear();
}

void Station3DPanel::importCurrentSelection()
{
    importPassage();
}

const std::vector<guerrero::MusicalEvent>* Station3DPanel::previewEvents() const
{
    return hasPreview ? &previewResult.events : nullptr;
}

double Station3DPanel::number (const juce::TextEditor& editor,
                               double fallback) const
{
    const auto text = editor.getText().trim();
    if (text.isEmpty())
        return fallback;
    const double value = text.getDoubleValue();
    return std::isfinite (value) ? value : fallback;
}

bool Station3DPanel::buildSelection (
    guerrero::station::StationSelection& selection, std::string& error) const
{
    std::vector<int> voices, materials;
    if (! parseList (voicesEditor.getText(), voices)
        || ! parseList (materialsEditor.getText(), materials))
    {
        error = "voices and materials must be 'all' or a comma list";
        return false;
    }
    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    const auto from = fromEditor.getText().trim();
    const auto to = toEditor.getText().trim();
    if (from.isEmpty() != to.isEmpty())
    {
        error = "give both source beats or neither";
        return false;
    }
    if (! from.isEmpty())
    {
        guerrero::RationalBeatTime start, end;
        if (! parseBeat (from, start) || ! parseBeat (to, end))
        {
            error = "the source region is not a number";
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
        status.setText (juce::String (error), juce::dontSendNotification);
        return;
    }

    guerrero::station::StationModel imported;
    if (! guerrero::station::exportPassage (composition->events, selection,
                                            imported, error))
    {
        status.setText ("Import failed: " + juce::String (error),
                        juce::dontSendNotification);
        return;
    }

    baseModel = std::move (imported);
    model = baseModel;
    hasModel = true;
    hasPreview = false;
    resetTransform();
    view.setModel (&model);
    updateInfo();
    status.setText ("Imported " + juce::String ((int) model.points.size())
                        + " points.",
                    juce::dontSendNotification);
}

void Station3DPanel::applyTransform()
{
    if (! hasModel)
        return;

    guerrero::geometry::Transform3D transform;
    transform.scale = number (scaleEditor, 1.0);
    transform.rotateX = number (rotXEditor, 0.0) * 3.14159265358979323846 / 180.0;
    transform.rotateY = number (rotYEditor, 0.0) * 3.14159265358979323846 / 180.0;
    transform.rotateZ = number (rotZEditor, 0.0) * 3.14159265358979323846 / 180.0;
    transform.translate = { number (moveXEditor, 0.0),
                            number (moveYEditor, 0.0),
                            number (moveZEditor, 0.0) };

    model = baseModel;
    guerrero::station::transformModel (model, transform);
    view.setModel (&model);
    updateInfo();
}

void Station3DPanel::centre()
{
    if (! hasModel)
        return;
    guerrero::station::centreModel (baseModel);
    resetTransform();
    view.setModel (&model);
    updateInfo();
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
}

void Station3DPanel::applyToroidal()
{
    if (! hasModel)
        return;
    const double minBeat = number (beatMinEditor, 0.0);
    const double maxBeat = number (beatMaxEditor, 16.0);
    const double minPitch = number (pitchMinEditor, 0.0);
    const double maxPitch = number (pitchMaxEditor, 127.0);
    if (! (maxBeat > minBeat) || ! (maxPitch > minPitch))
    {
        status.setText ("The projection region needs max > min.",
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
}

void Station3DPanel::applyPerspectiveExtra()
{
    if (! hasModel)
        return;
    const double amount = juce::jlimit (
        0.0, 1.0, number (perspectiveEditor, 0.5));
    guerrero::station::applyPerspective (baseModel, amount);
    applyTransform();
    status.setText (extraStatus ("Perspective " + juce::String (amount, 2),
                                 model),
                    juce::dontSendNotification);
}

void Station3DPanel::resetTransform()
{
    rotXEditor.setText ("0", juce::dontSendNotification);
    rotYEditor.setText ("0", juce::dontSendNotification);
    rotZEditor.setText ("0", juce::dontSendNotification);
    scaleEditor.setText ("1", juce::dontSendNotification);
    moveXEditor.setText ("0", juce::dontSendNotification);
    moveYEditor.setText ("0", juce::dontSendNotification);
    moveZEditor.setText ("0", juce::dontSendNotification);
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

guerrero::station::ProjectionOptions
Station3DPanel::projectionOptions() const
{
    guerrero::station::ProjectionOptions options;
    options.minBeat = number (beatMinEditor, 0.0);
    options.maxBeat = number (beatMaxEditor, 16.0);
    options.minPitch = pitchMinEditor.getText().getIntValue();
    options.maxPitch = pitchMaxEditor.getText().getIntValue();
    options.compressOutOfRange = compressToggle.getToggleState();
    options.scaleDurations = scaleDurationsToggle.getToggleState();
    return options;
}

void Station3DPanel::previewBack()
{
    if (! hasModel)
    {
        status.setText ("Import or load a station model first.",
                        juce::dontSendNotification);
        return;
    }

    previewResult =
        guerrero::station::projectBack (model, projectionOptions());
    hasPreview = previewResult.success;
    if (! hasPreview)
        status.setText ("Projection failed: "
                            + juce::String (previewResult.error),
                        juce::dontSendNotification);
    else
        status.setText ("Projected " + juce::String ((int) previewResult.events.size())
                            + " events, dropped "
                            + juce::String ((int) previewResult.dropped),
                        juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void Station3DPanel::sendToDocument()
{
    if (! hasPreview || composition == nullptr)
    {
        status.setText ("Preview the projection first.", juce::dontSendNotification);
        return;
    }

    guerrero::EventId nextId = 1;
    for (const auto& event : composition->events)
        nextId = std::max (nextId, event.id + 1);
    for (const auto& event : composition->secondLayer)
        nextId = std::max (nextId, event.id + 1);

    undoStack.push_back (composition->events);
    if (undoStack.size() > 20)
        undoStack.erase (undoStack.begin());

    for (auto event : previewResult.events)
    {
        event.id = nextId++;
        composition->events.push_back (std::move (event));
    }

    hasPreview = false;
    status.setText ("Sent " + juce::String ((int) previewResult.events.size())
                        + " events to the document.",
                    juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Station import");
}

void Station3DPanel::undo()
{
    if (undoStack.empty() || composition == nullptr)
    {
        status.setText ("There is no station edit to undo.", juce::dontSendNotification);
        return;
    }
    composition->events = std::move (undoStack.back());
    undoStack.pop_back();
    status.setText ("Restored the previous events.", juce::dontSendNotification);
    if (onDocumentChanged)
        onDocumentChanged ("Undo station import");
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
            baseModel = std::move (loaded);
            model = baseModel;
            hasModel = true;
            hasPreview = false;
            resetTransform();
            view.setModel (&model);
            updateInfo();
            status.setText ("Loaded " + juce::String ((int) model.points.size())
                                + " points.",
                            juce::dontSendNotification);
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

            baseModel = guerrero::station::modelFromPoints (points);
            model = baseModel;
            hasModel = true;
            hasPreview = false;
            resetTransform();
            view.setModel (&model);
            updateInfo();
            status.setText ("Imported " + juce::String ((int) points.size())
                                + " points from " + file.getFileName(),
                            juce::dontSendNotification);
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

void Station3DPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (20));
    view.setBounds (area.removeFromTop (145));
    area.removeFromTop (2);
    info.setBounds (area.removeFromTop (30));
    area.removeFromTop (4);

    selectionTitle.setBounds (area.removeFromTop (16));
    auto row = area.removeFromTop (22);
    voicesLabel.setBounds (row.removeFromLeft (70));
    voicesEditor.setBounds (row.removeFromLeft (70));
    row.removeFromLeft (8);
    materialsLabel.setBounds (row.removeFromLeft (70));
    materialsEditor.setBounds (row.removeFromLeft (70));
    row = area.removeFromTop (22);
    fromLabel.setBounds (row.removeFromLeft (70));
    fromEditor.setBounds (row.removeFromLeft (70));
    row.removeFromLeft (8);
    toLabel.setBounds (row.removeFromLeft (70));
    toEditor.setBounds (row.removeFromLeft (70));

    area.removeFromTop (4);
    transformTitle.setBounds (area.removeFromTop (16));
    auto two = [this, &area] (juce::Label& labelA, juce::TextEditor& editorA,
                              juce::Label& labelB, juce::TextEditor* editorB)
    {
        auto row = area.removeFromTop (22);
        labelA.setBounds (row.removeFromLeft (70));
        editorA.setBounds (row.removeFromLeft (70));
        if (editorB != nullptr)
        {
            row.removeFromLeft (8);
            labelB.setBounds (row.removeFromLeft (70));
            editorB->setBounds (row.removeFromLeft (70));
        }
    };
    two (rotXLabel, rotXEditor, rotYLabel, &rotYEditor);
    two (rotZLabel, rotZEditor, scaleLabel, &scaleEditor);
    two (moveXLabel, moveXEditor, moveYLabel, &moveYEditor);
    auto moveZRow = area.removeFromTop (22);
    moveZLabel.setBounds (moveZRow.removeFromLeft (70));
    moveZEditor.setBounds (moveZRow.removeFromLeft (70));

    area.removeFromTop (4);
    extrasTitle.setBounds (area.removeFromTop (16));
    auto extras = area.removeFromTop (22);
    goldenButton.setBounds (extras.removeFromLeft (60).reduced (0, 1));
    extras.removeFromLeft (4);
    plasticButton.setBounds (extras.removeFromLeft (60).reduced (0, 1));
    extras.removeFromLeft (4);
    toroidalButton.setBounds (extras.removeFromLeft (72).reduced (0, 1));
    extras.removeFromLeft (4);
    perspectiveButton.setBounds (extras.removeFromLeft (92).reduced (0, 1));
    extras.removeFromLeft (4);
    perspectiveEditor.setBounds (extras.removeFromLeft (46).reduced (0, 1));

    area.removeFromTop (4);
    projectionTitle.setBounds (area.removeFromTop (16));
    row = area.removeFromTop (22);
    beatsLabel.setBounds (row.removeFromLeft (70));
    beatMinEditor.setBounds (row.removeFromLeft (60));
    row.removeFromLeft (6);
    beatMaxEditor.setBounds (row.removeFromLeft (60));
    row = area.removeFromTop (22);
    pitchLabel.setBounds (row.removeFromLeft (70));
    pitchMinEditor.setBounds (row.removeFromLeft (60));
    row.removeFromLeft (6);
    pitchMaxEditor.setBounds (row.removeFromLeft (60));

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
    resetButton.setBounds (buttons.removeFromLeft (95).reduced (0, 1));
    buttons.removeFromLeft (4);
    previewButton.setBounds (buttons.removeFromLeft (85).reduced (0, 1));
    buttons.removeFromLeft (4);
    sendButton.setBounds (buttons.removeFromLeft (110).reduced (0, 1));
    buttons.removeFromLeft (4);
    undoButton.setBounds (buttons.removeFromLeft (60).reduced (0, 1));
}

void Station3DPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}