#pragma once

// The generator lab: choose a generator, edit its declared parameters, preview
// the material over the score and send it into the document. The panel is
// built from the engine's GeneratorDescriptor, so a new generator appears
// without touching the UI.

#include <JuceHeader.h>

#include "LabControls.h"
#include "Station3DView.h"
#include "guerrero/core/OfflineRender.h"
#include "guerrero/core/Types.h"
#include "guerrero/generator/Generator.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct FractalCursor
{
    juce::Point<int> index;
    juce::Point<double> coordinate;

    static FractalCursor at (juce::Point<int>, juce::Rectangle<int>,
                             const guerrero::generator::FractalWorkMatrix&);
};

class GeneratorLabPanel : public juce::Component
{
public:
    GeneratorLabPanel();
    Station3DView& chaosObjectViewForTest() { return chaosObjectView; }

    void setComposition (guerrero::Composition* composition);
    void selectGenerator (const juce::String& id, bool flush = true);
    void discardPreview();
    void refreshReplayTiming();
    bool setParameterNumber (const std::string& key, double value,
                             bool flush = true);
    bool setParameterChoice (const std::string& key,
                             const juce::String& valueOrLabel,
                             bool flush = true);
    bool setParameterList (const std::string& key,
                           const juce::StringArray& items,
                           bool flush = true);
    bool setParameterText (const std::string& key, const juce::String& value,
                           bool flush = true);
    bool setParameterBoolean (const std::string& key, bool value,
                              bool flush = true);

    // Regression check: every numeric parameter control must have a positive
    // step, otherwise its +/- buttons move by zero.
    std::vector<std::string> sliderStepProblems();

    // Descriptor-driven control inspection used by the headless checks.
    std::vector<std::string> parameterKeysForTest() const;
    std::string parameterControlKindForTest (const std::string& key) const;
    bool getParameterBooleanForTest (const std::string& key) const
    {
        const auto params = collectParams();
        const auto it = params.find (key);
        return it != params.end() && it->second.boolean;
    }
    double getParameterNumberForTest (const std::string& key) const;
    juce::StringArray getParameterListForTest (const std::string& key) const;
    juce::String getParameterUnitForTest (const std::string& key) const;
    juce::String getParameterChoiceTextForTest (const std::string& key) const;
    std::uint64_t previewHashForTest() const
    {
        return previewResult.provenance.outputHash;
    }

    // Bezier 2x2 matrix preset control.
    int getMatrixPresetCountForTest() const;
    juce::String getMatrixPresetTextForTest() const;
    bool applyMatrixPresetForTest (const juce::String& presetText);

    const guerrero::generator::GeneratedMaterial* preview() const;
    const std::vector<guerrero::MusicalEvent>* previewEvents() const;
    bool previewUsesPassColours() const;
    const guerrero::generator::GeneratorProvenance* previewRecipe() const
    {
        return previewActive && ! showingMosaic ? &previewResult.provenance : nullptr;
    }
    bool hasPreview() const noexcept { return previewActive; }
    bool isPreviewPendingForTest() const { return previewScheduler.isPending(); }
    void flushPreviewForTest() { previewScheduler.flush(); }
    void cancelPreviewForTest() { cancelPreview(); }
    void sendToDocumentForTest() { sendToDocument(); }
    juce::String statusTextForTest() const { return status.getText(); }
    bool saveObjectForTest (const juce::File& file) { return saveObject (file); }
    bool openObjectForTest() { return openObject(); }
    bool loadBrownianModelForTest (const juce::File& file) { return loadBrownianModel (file); }
    bool pickElementForTest (int atomicNumber) { return pickElement (atomicNumber); }
    bool addToMosaicForTest (std::optional<guerrero::MaterialId> colour = {}) { return addToMosaic (colour); }
    bool seeMosaicForTest() { return seeMosaic(); }
    void clearMosaicForTest() { clearMosaic(); }
    bool growRulesForTest() { return growRules(); }
    void reserveRulesForTest() { reserveRules(); }
    void restoreRulesForTest() { restoreRules(); }
    bool addGrammarModelForTest() { return addGrammarModel(); }
    bool loadGrammarPresetForTest (int passes, bool radial = false) { return loadGrammarPreset (passes, radial); }
    bool captureGraftForTest (size_t slot) { return captureGraft (slot); }
    bool seeGraftForTest (size_t slot) { return seeGraft (slot); }
    bool replayPassageForTest (std::size_t index) { return replayPassage (index); }
    bool copyTerritoryColourForTest (int source, int destination) { return copyTerritory (source, destination, false); }
    bool copyTerritoryContourForTest (int source, int destination) { return copyTerritory (source, destination, true); }
    bool saveGeneratorSettingsForTest (const juce::File& file) { return saveGeneratorSettings (file); }
    bool loadGeneratorSettingsForTest (const juce::File& file) { return loadGeneratorSettings (file); }
    std::unique_ptr<juce::Component> makeFractalMatrixForTest() { return makeFractalMatrix(); }
    bool loadGrammarModelForTest (size_t index) { return loadGrammarModel (index); }
    bool removeGrammarModelForTest (size_t index) { return removeGrammarModel (index); }
    bool writeExpandedGrammarForTest (const juce::File& file);
    static bool saveDraftForTest (juce::Component&, const juce::File&);
    juce::String validateGrammarForTest (bool rules)
    {
        validateGrammar (rules);
        return grammarReport.getText();
    }

    std::function<void()> onPreviewChanged;
    std::function<std::vector<guerrero::MusicalEvent>()> getSelectedScoreEvents;
    std::function<void (const juce::String&)> onDocumentChanged;
    std::function<juce::String (std::vector<guerrero::MusicalEvent>&)> prepareScoreTiming;
    std::function<juce::String (std::vector<guerrero::MusicalEvent>&)> prepareReplayTiming;
    std::function<juce::String (const guerrero::Composition&, guerrero::OfflineRenderTimbre, bool)> onAuditionRequested;
    std::function<void()> onAuditionStopped;
    std::function<void (const guerrero::generator::GeneratedMaterial&,
                        const juce::String&)> onObjectOpened;
    std::function<void()> onObjectFileRequested;
    using SectionSender = std::function<juce::String (guerrero::MassId,
        const std::vector<guerrero::generator::LSystemGenerator::SectionPlanEntry>&)>;
    std::function<SectionSender()> makeSectionSender;
    std::function<void (std::vector<guerrero::MusicalEvent>, const juce::String&)> onCopyForPaste;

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
        bool isChoice = false;
        bool isList = false;
        bool isPitch = false;
        bool isMatrix = false;
        char listSeparator = ';';
        juce::String unit;
        std::vector<std::string> choiceValues;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<compositionlab::ui::LabNumberField> number;
        std::unique_ptr<compositionlab::ui::LabChoiceField> choice;
        std::unique_ptr<compositionlab::ui::LabListField> list;
        std::unique_ptr<juce::TextEditor> text;
        std::unique_ptr<juce::TextButton> browse;
        std::unique_ptr<juce::TextButton> capture;
        std::unique_ptr<juce::ToggleButton> toggle;
    };

    void rebuildForGenerator();
    void layoutRows();
    void requestPreview();
    void refreshPreviewNow (guerrero::generator::FractalWorkMatrix* matrix = nullptr,
                            std::optional<size_t> graftSlot = {});
    void cancelPreview();
    void notifyPreviewChanged();
    void showSavedGenerations();
    bool replayPassage (std::size_t index);
    bool regeneratePassage (std::size_t index);
    void sendToDocument();
    void copyScorePreviewForPaste (const juce::String& name, const char* mode = nullptr);
    juce::String appendGeneratedEvents (const std::vector<guerrero::MusicalEvent>& events,
                                        const juce::String& editName,
                                        const guerrero::generator::GeneratorProvenance* recipe,
                                        std::optional<guerrero::MaterialId> materialOverride = {});
    void clearPreview();
    void syncMatrixPreset();
    void applyMatrixPresetIndex (int index, bool flush);
    void validateGrammar (bool rules);
    void clearGrammarReport();
    bool growRules();
    void reserveRules();
    void restoreRules();
    void applyRules (const guerrero::generator::GeneratorParams& params, bool includeAxiom = false);
    void showGrammarModels();
    bool loadGrammarPreset (int passes, bool radial = false);
    void showLSystemWork();
    void showLSystemMaterialPicker();
    void showLSystemGrammarGuide();
    void showGeneratorSettingsMenu (juce::Component* target, std::function<void (bool, bool)> completed = {});
    void chooseGeneratorSettingsFile (bool save, std::function<void (bool, bool)> completed = {});
    bool saveGeneratorSettings (const juce::File& file);
    bool loadGeneratorSettings (const juce::File& file);
    void showGraftSlots (bool capture);
    bool captureGraft (size_t slot);
    struct GraftSelection
    {
        std::string text;
        juce::String summary;
    };
    GraftSelection readScoreGraftSelection();
    bool storeCapturedGraft (size_t slot, const GraftSelection& selection);
    void captureScoreSeeds();
    void captureBrownianScoreModel();
    void captureCantorCurve (const std::string& key);
    juce::String captureFractalScoreModel();
    void captureIfsScoreModel();
    void captureBezierPitches();
    void showIfsMapEditor();
    void showCantorCurve (bool dynamics);
    void showBrownianPathEditor();
    void chooseBrownianModel();
    bool loadBrownianModel (const juce::File& file);
    bool seeGraft (size_t slot);
    bool addGrammarModel();
    bool loadGrammarModel (size_t index);
    bool removeGrammarModel (size_t index);
    void updateGrammarModelNavigation();
    void chooseExpandedGrammarFile();
    bool collectExpandedGrammar (std::string& text);
    bool writeExpandedGrammar (const juce::File& file, const std::string& text);
    void chooseObjectFile();
    bool saveObject (const juce::File& file);
    bool saveObject (const juce::File& file, const guerrero::generator::GeneratedMaterial& cloud);
    bool openObject();
    void resetMandelbulbSettings();
    void syncBulbPlanes (int step = 0);
    void showElementPicker();
    void showSpectrumChart();
    void showImageContourView (bool startInMatrix = false);
    void showTerritoryPicker();
    void showTerritoryCopyMenu (bool contour);
    bool copyTerritory (int source, int destination, bool contour);
    struct TerritoryEdits
    {
        int levels;
        juce::StringArray materials, contours;
        bool operator== (const TerritoryEdits& other) const
        {
            return levels == other.levels && materials == other.materials && contours == other.contours;
        }
    };
    static TerritoryEdits territoryEdits (const guerrero::generator::GeneratorParams& params);
    void syncTerritoryEditButtons (const TerritoryEdits& current);
    void applyTerritoryEdits (const TerritoryEdits& current, const TerritoryEdits& next);
    void writeTerritoryEdits (const TerritoryEdits& edits);
    void clearTerritoryEdits();
    void undoTerritoryEdit();
    bool pickElement (int atomicNumber);
    void showFractalMatrix();
    std::unique_ptr<juce::Component> makeFractalMatrix();
    void syncFractalControlMode();
    void applyFractalViewport (const guerrero::generator::GeneratorParams& parameters);
    int fractalCloudScanOrder = 1;
    void showMosaicMenu();
    void chooseMosaicColour();
    bool addToMosaic (std::optional<guerrero::MaterialId> colour);
    juce::String appendMosaicTile (const std::vector<guerrero::MusicalEvent>& events,
                                  const guerrero::generator::GeneratorProvenance& recipe,
                                  std::optional<guerrero::MaterialId> colour,
                                  std::optional<guerrero::MaterialId> sourceOverride = {});
    bool seeMosaic();
    void clearMosaic();
    void leaveMosaic();
    guerrero::generator::GeneratorParams collectParams() const;
    std::string selectedId() const;

    guerrero::generator::GeneratorRegistry registry;
    guerrero::Composition* composition = nullptr;
    guerrero::generator::GeneratorResult previewResult;
    std::vector<guerrero::MusicalEvent> storedReplayEvents;
    std::optional<guerrero::generator::GeneratorParams> reservedRules;
    guerrero::generator::GeneratorParams linkedFractalViewport;
    guerrero::generator::GeneratorParams suspendedFractalViewport;
    std::string fractalControlMode;
    std::vector<guerrero::generator::GeneratorParams> grammarModels;
    std::optional<size_t> grammarModelIndex;
    struct TerritoryEdit
    {
        TerritoryEdits before, after;
    };
    std::vector<TerritoryEdit> territoryHistory;
    guerrero::generator::GeneratedMaterial mosaic;
    struct MosaicTile
    {
        guerrero::generator::GeneratorProvenance recipe;
        std::size_t count;
        std::optional<guerrero::MaterialId> colour;
    };
    std::vector<MosaicTile> mosaicTiles;
    std::optional<guerrero::MaterialId> previewMaterialOverride;
    bool showingMosaic = false;
    bool previewActive = false;
    std::optional<size_t> previewGraftSlot;
    bool previewValid = false;
    bool autoPreview = true;
    bool suppressPreview = false;
    compositionlab::ui::LabPreviewScheduler previewScheduler;

    juce::Label title;
    compositionlab::ui::LabChoiceField generatorField;
    juce::Label summary;
    compositionlab::ui::LabNumberField seedField {"Seed", 0.0,
                                                   9007199254740991.0, 1.0, 0};
    juce::TextButton validateRulesButton {"Validate rules"};
    juce::TextButton validateAxiomButton {"Validate axiom"};
    juce::TextButton grammarGuideButton {"Grammar guide"};
    std::unique_ptr<juce::DocumentWindow> grammarGuideWindow;
    juce::TextButton growRulesButton {"Grow"};
    juce::TextButton reserveRulesButton {"Reserve rules"};
    juce::TextButton restoreRulesButton {"Return to reserved"};
    juce::TextButton grammarModelsButton {"Models..."};
    juce::TextButton previousGrammarModelButton {"<"};
    juce::TextButton nextGrammarModelButton {">"};
    juce::TextButton lSystemWorkButton {"Work L-system..."};
    juce::TextButton lSystemCopyButton {"Copy for paste"};
    juce::TextButton captureGraftButton {"From Campos..."};
    juce::TextButton seeGraftButton {juce::String (L"See graft\u2026")};
    juce::TextButton generatorSettingsButton {juce::String (L"Settings\u2026")};
    juce::TextButton saveGrammarButton {"Save resulting text..."};
    juce::Label grammarReport;
    juce::TextButton saveObjectButton {"Save 3D object..."};
    juce::TextButton openObjectFileButton {"Open 3D file..."};
    juce::TextButton imageContourViewButton {"Inspect contours..."};
    juce::TextButton imageContourMatrixButton {"Pour into matrix..."};
    juce::TextButton territoryPickerButton {"Territories..."};
    juce::TextButton copyTerritoryColourButton {"Copy colour..."};
    juce::TextButton copyTerritoryContourButton {"Copy contour..."};
    juce::TextButton clearTerritoryEditsButton {"Clear territory edits"};
    juce::TextButton undoTerritoryEditButton {"Undo territory edit"};
    juce::TextButton openObjectButton {"Open in 3D Station"};
    juce::TextButton brownianModelFileButton {"From 3D file..."};
    juce::TextButton drawBrownianPathButton {"Draw path..."};
    juce::TextButton resetMandelbulbButton {"3D defaults"};
    juce::TextButton planeDown {"Plane -"}, planeUp {"Plane +"};
    juce::Label planeRange;
    juce::TextButton elementsButton {"Periodic table..."};
    juce::TextButton spectrumButton {"Spectrum..."};
    juce::TextButton mosaicButton {"Mosaic..."};
    juce::TextButton matrixButton {"Work matrix..."};
    juce::Viewport viewport;
    juce::Component content;
    guerrero::station::StationModel chaosObjectModel;
    Station3DView chaosObjectView;
    juce::ComboBox chaosObjectPlane;
    std::vector<ParamRow> rows;
    compositionlab::ui::LabChoiceField matrixPresetField {"Matrix preset"};
    juce::TextButton runButton {"Refresh preview"};
    juce::TextButton replayButton {juce::String (L"Saved generations\u2026")};
    juce::TextButton sendButton {"Send to document"};
    juce::TextButton clearButton {"Clear preview"};
    juce::TextButton cancelButton {"Cancel"};
    juce::Label status;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::TemporaryFile> recipeImage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GeneratorLabPanel)
};
