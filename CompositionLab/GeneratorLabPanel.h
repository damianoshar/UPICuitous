#pragma once

// The generator lab: choose a generator, edit its declared parameters, preview
// the material over the score and send it into the document. The panel is
// built from the engine's GeneratorDescriptor, so a new generator appears
// without touching the UI.

#include <JuceHeader.h>

#include "LabControls.h"
#include "guerrero/core/Types.h"
#include "guerrero/generator/Generator.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class GeneratorLabPanel : public juce::Component
{
public:
    GeneratorLabPanel();

    void setComposition (guerrero::Composition* composition);
    void selectGenerator (const juce::String& id, bool flush = true);
    void discardPreview();
    bool setParameterNumber (const std::string& key, double value,
                             bool flush = true);

    // Regression check: every numeric parameter control must have a positive
    // step, otherwise its +/- buttons move by zero.
    std::vector<std::string> sliderStepProblems();

    const guerrero::generator::GeneratedMaterial* preview() const;
    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    bool hasPreview() const noexcept { return previewActive; }
    bool isPreviewPendingForTest() const { return previewScheduler.isPending(); }
    void flushPreviewForTest() { previewScheduler.flush(); }
    void cancelPreviewForTest() { cancelPreview(); }
    void sendToDocumentForTest() { sendToDocument(); }
    juce::String statusTextForTest() const { return status.getText(); }

    std::function<void()> onPreviewChanged;
    std::function<void (const juce::String&)> onDocumentChanged;

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    struct ParamRow
    {
        std::string key;
        juce::Rectangle<int> bounds;
        bool isInteger = false;
        bool isText = false;
        bool isBoolean = false;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<compositionlab::ui::LabNumberField> number;
        std::unique_ptr<juce::TextEditor> text;
        std::unique_ptr<juce::TextButton> browse;
        std::unique_ptr<juce::ToggleButton> toggle;
    };

    void rebuildForGenerator();
    void layoutRows();
    void requestPreview();
    void refreshPreviewNow();
    void cancelPreview();
    void notifyPreviewChanged();
    void sendToDocument();
    void clearPreview();
    guerrero::generator::GeneratorParams collectParams() const;
    std::string selectedId() const;

    guerrero::generator::GeneratorRegistry registry;
    guerrero::Composition* composition = nullptr;
    guerrero::generator::GeneratorResult previewResult;
    bool previewActive = false;
    bool previewValid = false;
    bool autoPreview = true;
    bool suppressPreview = false;
    compositionlab::ui::LabPreviewScheduler previewScheduler;

    juce::Label title;
    compositionlab::ui::LabChoiceField generatorField;
    juce::Label summary;
    compositionlab::ui::LabNumberField seedField {"Seed", 0.0,
                                                   9007199254740991.0, 1.0, 0};
    juce::Viewport viewport;
    juce::Component content;
    std::vector<ParamRow> rows;
    juce::TextButton runButton {"Refresh preview"};
    juce::TextButton sendButton {"Send to document"};
    juce::TextButton clearButton {"Clear preview"};
    juce::TextButton cancelButton {"Cancel"};
    juce::Label status;
    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GeneratorLabPanel)
};
