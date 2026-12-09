#pragma once

// The 3D station panel: import a passage, transform it in 3D, inspect the
// coordinates and project it back into a valid score region. The station file
// is saved/loaded through the engine's versioned format.

#include <JuceHeader.h>

#include "Station3DView.h"
#include "guerrero/core/Types.h"
#include "guerrero/geometry/Station3D.h"

#include <functional>
#include <memory>
#include <vector>

class Station3DPanel : public juce::Component
{
public:
    Station3DPanel();

    void setComposition (guerrero::Composition* composition);
    void importCurrentSelection();
    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    void applyGolden();
    void applyPlastic();
    void applyToroidal();
    void applyPerspectiveExtra();
    void importGeometryFile();
    void exportGeometryFile();

    std::function<void()> onPreviewChanged;
    std::function<void (const juce::String&)> onDocumentChanged;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void importPassage();
    void loadFile();
    void saveFile();
    void applyTransform();
    void centre();
    void resetTransform();
    void previewBack();
    void sendToDocument();
    void undo();
    void updateInfo();
    bool buildSelection (guerrero::station::StationSelection& selection,
                         std::string& error) const;
    guerrero::station::ProjectionOptions projectionOptions() const;
    double number (const juce::TextEditor& editor, double fallback) const;

    juce::Label title;
    Station3DView view;
    juce::Label info;

    juce::Label selectionTitle;
    juce::Label voicesLabel;
    juce::TextEditor voicesEditor;
    juce::Label materialsLabel;
    juce::TextEditor materialsEditor;
    juce::Label fromLabel;
    juce::TextEditor fromEditor;
    juce::Label toLabel;
    juce::TextEditor toEditor;

    juce::Label transformTitle;
    juce::Label rotXLabel;
    juce::TextEditor rotXEditor;
    juce::Label rotYLabel;
    juce::TextEditor rotYEditor;
    juce::Label rotZLabel;
    juce::TextEditor rotZEditor;
    juce::Label scaleLabel;
    juce::TextEditor scaleEditor;
    juce::Label moveXLabel;
    juce::TextEditor moveXEditor;
    juce::Label moveYLabel;
    juce::TextEditor moveYEditor;
    juce::Label moveZLabel;
    juce::TextEditor moveZEditor;

    juce::Label extrasTitle;
    juce::TextButton goldenButton {"Golden"};
    juce::TextButton plasticButton {"Plastic"};
    juce::TextButton toroidalButton {"Toroidal"};
    juce::TextButton perspectiveButton {"Perspective"};
    juce::TextEditor perspectiveEditor;

    juce::Label projectionTitle;
    juce::Label beatsLabel;
    juce::TextEditor beatMinEditor;
    juce::TextEditor beatMaxEditor;
    juce::Label pitchLabel;
    juce::TextEditor pitchMinEditor;
    juce::TextEditor pitchMaxEditor;
    juce::ToggleButton compressToggle {"Compress out of range"};
    juce::ToggleButton scaleDurationsToggle {"Scale durations"};
    juce::ToggleButton axesToggle {"Axes"};
    juce::ToggleButton gridToggle {"Grid"};

    juce::TextButton importButton {"Import passage"};
    juce::TextButton loadButton {"Load file..."};
    juce::TextButton saveButton {"Save file..."};
    juce::TextButton geometryButton {"3D file..."};
    juce::TextButton centreButton {"Centre"};
    juce::TextButton resetButton {"Reset transform"};
    juce::TextButton previewButton {"Preview back"};
    juce::TextButton sendButton {"Send to document"};
    juce::TextButton undoButton {"Undo"};
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    guerrero::station::StationModel baseModel;
    guerrero::station::StationModel model;
    bool hasModel = false;
    guerrero::station::ProjectionResult previewResult;
    bool hasPreview = false;
    std::vector<std::vector<guerrero::MusicalEvent>> undoStack;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Station3DPanel)
};