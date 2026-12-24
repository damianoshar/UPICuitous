#pragma once

//==============================================================================
// P2/H9: the Guerrero workbench.
//
// The workbench edits the canonical Guerrero document, not the arc projection.
// M1 is the shell (header, tabs, status, stale count); M2 adds the Geometry
// tab (the curve list and knot editing) and the Rhythm tab (the grid/yacente
// inputs and the resultant + material previews). The later tabs stay
// placeholders until their milestones.
//
// The component holds a pointer to the owner's document (set before showing)
// and edits it through GuerreroDocument::editComposition, so every change is
// one validated, undoable revision. It never mutates a composition directly.
//==============================================================================

#if GUERRERO_INTEGRATION

#include <JuceHeader.h>

#include "GuerreroDocument.h"
#include "UpicCaptionTooltips.h"
#include "guerrero/core/RhythmicRealization.h"

#include <functional>
#include <map>

namespace upic
{
    class GuerreroWorkbench : public juce::Component
    {
    public:
        static constexpr int kTabCount = 6;

        static const char* tabName (int index) noexcept;

        struct Status
        {
            juce::String document;
            juce::String projection;
            // W6: the working document's autosave state and timestamp.
            juce::String autosave;

            // The action row reads these: whether the document can be saved or
            // undone, and whether there is anything to re-bake.
            int  staleArcs = 0;
            bool frozen = false;
            bool hasDocument = false;
            bool canUndo = false;
            bool canRedo = false;
        };

        // The three status lines, built from the document and the page's stale
        // arc count. Pure, so the self-test checks the text without a window.
        static Status statusFor (const GuerreroDocument& document, int staleArcs,
                                 bool frozen = false,
                                 const juce::String& autosaveText = {});

        // The read-only Layers tab summary: chords, second layer, meters,
        // phrases, rhythm grids, segments and reduction records.
        static juce::String layersSummary (const guerrero::Composition& composition);

        // Layers tab editing doors (text formats documented in the tab).
        bool applyMeters (const juce::String& text, juce::String& error);
        bool applyPhrases (const juce::String& text, juce::String& error);
        bool applyGrids (const juce::String& text, juce::String& error);
        bool applySegments (const juce::String& text, juce::String& error);
        bool clearSecondLayer (juce::String& error);
        bool clearReductions (juce::String& error);

        GuerreroWorkbench();

        // The owner sets the document before showing the workbench.
        void setDocument (GuerreroDocument* document);
        GuerreroDocument* getDocument() const noexcept { return document; }

        void setStatus (Status newStatus);
        Status getStatus() const { return status; }
        juce::String statusText() const;

        void setTab (int index);
        int getTab() const noexcept { return currentTab; }

        std::function<void()> onClose;

        // Called after a committed edit, so the owner can republish the
        // schedule and refresh the status (the stale count is its knowledge).
        std::function<void()> onDocumentEdited;

        // M5: the action bar. The owner binds these to its existing commands
        // (projections, re-bake, export); the workbench adds no second path.
        std::function<void()> onProjectThreads, onProjectForm, onProjectEvents;
        std::function<void()> onRebake, onExport;

        // M6: the document row. The Guerrero file commands and the document
        // history live here now - the app's File menu keeps only the entry that
        // opens the workbench - and they call the host's existing commands.
        std::function<void()> onLoadDocument, onSaveDocument;
        std::function<void()> onUndoDocument, onRedoDocument;
        std::function<void()> onFreezeProjection;   // toggles, the label follows Status::frozen
        std::function<void()> onAdoptArcs;
        // W6: return to the Composition Lab on the same shared document.
        std::function<void()> onOpenInLab;

        // Trigger one action: 0 threads, 1 form, 2 events, 3 re-bake,
        // 4 export, 5 load, 6 save, 7 undo, 8 redo, 9 freeze/unfreeze,
        // 10 adopt. Returns false when no action is bound.
        bool triggerAction (int index);

        static constexpr int kActionCount = 11;

        // The action bar's button, for the self-test's text and enable checks.
        juce::TextButton& actionButton (int index);

        //--------------------------------------------------------------------------
        // M2 doors. The tab buttons call these; the self-test calls them too.
        //--------------------------------------------------------------------------

        // "Envelope 1 | Seed 2 | Thread 3" in document order.
        juce::String curveListText() const;

        // Replace the selected curve's knots from text lines of
        // "time log2Hz amplitude [flags]". One validated revision on success;
        // on failure the document and the revision are untouched.
        bool applyKnots (int curveIndex, const juce::String& text, juce::String& error);

        // Run the resultant and the three material behaviours on explicit
        // inputs and return the preview text ("Resultant: N event(s)" ...).
        juce::String previewRhythmAndMaterials (int threadIndex,
                                                const juce::String& gridText,
                                                const juce::String& yacenteText,
                                                int repeatCount,
                                                int policy = 0,
                                                const juce::String& seedText = {});

        //--------------------------------------------------------------------------
        // M3 doors: Voices + Masses.
        //--------------------------------------------------------------------------

        juce::String threadListText() const;
        juce::String massListText() const;

        // Append one typed transform to the selected thread and bake it into the
        // geometry, in one validated revision. `kind`: 0 invert, 1 retrograde,
        // 2 compress pitch, 3 scale time, 4 transpose. `params` are the
        // operation's numbers ("center", "anchor scale", ...).
        bool applyTransform (int threadIndex, int kind, const juce::String& params,
                             juce::String& error);

        // Undo the last document edit (one history step) and refresh.
        bool undoEdit (juce::String& error);

        // Replace a mass's window/scales/references from
        // "start duration timeScale pitchScale threadId...", in one revision.
        bool applyMass (int massIndex, const juce::String& fields, juce::String& error);

        // Realise the mass and report its instances, span, ambitus and ratio.
        juce::String previewMass (int massIndex);

        //--------------------------------------------------------------------------
        // M4 doors: Form, textures and provenance.
        //--------------------------------------------------------------------------

        // Preview the formal plan (transient: the plan's weights are not V7
        // data) from the total and the weights.
        juce::String planSections (int totalMeasures, const juce::String& weights);

        // Replace a section's name/window/references from
        // "name start duration massId...", in one revision.
        bool applySection (int sectionIndex, const juce::String& fields, juce::String& error);

        // The preset schedule in the editor's text form.
        juce::String oleadaScheduleText() const;

        // Parse and validate a schedule against the accepted policy and the
        // form's total. Transient: the schedule is not V7 data.
        juce::String validateSchedule (const juce::String& scheduleText, int totalMeasures);

        // The versioned generation-provenance record for the schedule (JSON).
        juce::String provenanceText (const juce::String& scheduleText);

        //--------------------------------------------------------------------------
        // Workbench polish: curve add/delete, send-to-voices, curve preview.
        //--------------------------------------------------------------------------

        // Add a curve (0 envelope, 1 seed, 2 thread) with a fresh id. A seed
        // needs an envelope to lower-bound it and a thread a seed, so the
        // refusal names the missing parent.
        bool addCurve (int kind, juce::String& error);

        // Delete the indexed curve. The engine's validation refuses a curve
        // that is still referenced (the document is untouched then).
        bool deleteCurve (int curveIndex, juce::String& error);

        // Derive N threads from the selected seed (round-robin voice ids).
        bool sendSeedToVoices (int seedIndex, int voiceCount, juce::String& error);

        //--------------------------------------------------------------------------
        // Event editing (A4) and material assignment (A/B/C).
        //--------------------------------------------------------------------------

        int eventCountForTest() const;
        juce::String eventListText() const;

        // "start duration pitch|rest dynamics" (beats, quarter-tone pitch).
        bool addEvent (const juce::String& fields, juce::String& error);
        bool editEvent (int index, const juce::String& fields, juce::String& error);
        bool deleteEvent (int index, juce::String& error);

        // Replace the document's events with the selected thread's realisation
        // of the current grid/yacente inputs (A4), in one revision.
        bool realiseSelectedThreadToEvents (juce::String& error);

        // Per-line material kind: 0 counterpoint A, 1 held B, 2 repeated C.
        // Transient composer data (the provenance sidecar carries it; V7 does not).
        bool setMaterialAssignment (int threadIndex, int kind);
        juce::String materialAssignmentText() const;
        juce::String previewAssignedMaterial (int threadIndex);

        // The strip the Geometry tab reserves for the curve preview.
        juce::Rectangle<int> curvePreviewBounds() const { return previewArea; }

        // The rhythm and mass canvases: the last previews, drawn beside the
        // text. Exposed for the self-test.
        int rhythmLaneCountForTest() const { return (int) rhythmLanes.size(); }
        int threadBoxItemCountForTest() const { return threadBox.getNumItems(); }
        int voiceBoxItemCountForTest() const { return voiceBox.getNumItems(); }
        int massLineCountForTest() const { return (int) massLines.size(); }
        juce::Rectangle<int> rhythmCanvasBoundsForTest() const { return rhythmCanvas; }
        juce::Rectangle<int> massCanvasBoundsForTest() const { return massCanvas; }
        juce::Rectangle<int> eventsCanvasBoundsForTest() const { return eventsCanvas; }

        void paint (juce::Graphics& g) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;

    private:
        void refreshFromDocument();
        // Enables the action row from the status: save/undo/redo need a
        // document and a history, re-bake needs something stale.
        void updateActionStates();
        void layoutGeometry (juce::Rectangle<int> area);
        void layoutRhythm (juce::Rectangle<int> area);
        bool hasCurvePreview() const;
        bool buildRealisation (int threadIndex, const juce::String& gridText,
                               const juce::String& yacenteText,
                               int policy, const juce::String& seedText,
                               guerrero::RhythmicRealizationResult& out,
                               juce::String& error,
                               guerrero::RhythmicAddress* address = nullptr) const;
        void layoutVoices (juce::Rectangle<int> area);
        void layoutMasses (juce::Rectangle<int> area);
        void layoutForm (juce::Rectangle<int> area);
        void layoutLayers (juce::Rectangle<int> area);
        void updatePlaceholder();

        GuerreroDocument* document = nullptr;

        juce::Label title;
        juce::TextButton tabs[kTabCount];
        juce::Label placeholder;
        juce::Label documentLine, projectionLine, autosaveLine;
        juce::TextButton openInLabButton {"Open in Lab"};
        juce::TextButton closeButton;

        // Layers (V8 metadata inspector and editors)
        juce::TextEditor layersText;
        juce::TextButton layersRefreshButton {"Refresh"};
        juce::Label metersLabel, phrasesLabel, gridsLabel, segmentsLabel;
        juce::TextEditor metersEditor, phrasesEditor, gridsEditor, segmentsEditor;
        juce::TextButton applyMetersButton {"Apply meters"};
        juce::TextButton applyPhrasesButton {"Apply phrases"};
        juce::TextButton applyGridsButton {"Apply grids"};
        juce::TextButton applySegmentsButton {"Apply segments"};
        juce::TextButton clearSecondLayerButton {"Clear second layer"};
        juce::TextButton clearReductionsButton {"Clear reductions"};
        juce::Label layersResult;

        // Geometry (M2)
        juce::ComboBox curveBox;
        juce::TextEditor knotsEditor;
        juce::TextButton applyKnotsButton;
        juce::Label errorLabel;
        juce::TextButton addEnvButton, addSeedButton, addThreadButton, deleteCurveButton;
        juce::Rectangle<int> previewArea;
        void drawCurvePreview (juce::Graphics& g) const;

        // The rhythm canvas: three lanes (counterpoint, held, repeated) of the
        // last preview's events; the mass canvas: the realised instance lines.
        struct RhythmLane
        {
            juce::String name;
            std::vector<guerrero::MusicalEvent> events;
        };
        std::vector<RhythmLane> rhythmLanes;
        std::vector<std::vector<guerrero::CurveKnot>> massLines;
        juce::Rectangle<int> rhythmCanvas, massCanvas, eventsCanvas;
        void drawRhythmCanvas (juce::Graphics& g) const;
        void drawMassCanvas (juce::Graphics& g) const;
        // The event notation: the document's events as a piano roll (time x
        // quarter-tone pitch; a rest is a marker on the floor).
        void drawEventsCanvas (juce::Graphics& g) const;

        // Voices (M3 polish)
        juce::ComboBox seedBox;
        juce::TextEditor voiceCountEditor;
        juce::TextButton sendSeedButton;

        // Events + material assignment
        juce::ComboBox eventBox, materialBox;
        juce::TextEditor eventFieldsEditor;
        juce::TextButton addEventButton, editEventButton, deleteEventButton,
                        realiseEventsButton, assignButton;
        juce::Label eventResult, materialResult;
        std::vector<guerrero::MusicalEvent> lastPreviewEvents;
        std::map<guerrero::ThreadId, guerrero::MaterialType> materialAssignments;

        // Rhythm (M2)
        juce::ComboBox threadBox;
        juce::TextEditor gridEditor, yacenteEditor, repeatEditor;
        juce::ComboBox durationPolicyBox;
        juce::TextEditor durationSeedEditor;
        juce::TextButton previewButton;
        juce::TextEditor previewText;

        // Voices (M3)
        juce::ComboBox voiceBox, transformBox;
        juce::TextEditor transformParamEditor;
        juce::TextButton applyTransformButton, undoButton;
        juce::Label voiceResult;

        // Masses (M3)
        juce::ComboBox massBox;
        juce::TextEditor massFieldsEditor;
        juce::TextButton applyMassButton;
        juce::TextEditor massResult;

        // The action bar (M5)
        juce::TextButton actionThreads, actionForm, actionEvents, actionRebake, actionExport;

        // The document row (M6): the Guerrero file commands and the history
        juce::TextButton actionLoad, actionSave, actionUndo, actionRedo,
                         actionFreeze, actionAdopt;

        // Form, textures and provenance (M4)
        juce::ComboBox sectionBox;
        juce::TextEditor formTotalEditor, formWeightsEditor, sectionFieldsEditor;
        juce::TextButton planButton, applySectionButton, presetButton, validateScheduleButton;
        juce::Label planResult, sectionResult, scheduleResult;
        juce::TextEditor scheduleEditor, provenanceView;
        juce::TextButton exportProvenanceButton;

        Status status;
        int currentTab = 0;

        // P7: the caption-tooltip rule, the same one the shell runs. The
        // workbench keeps its own memory of it: two surfaces must not
        // share one.
        upic::CaptionTooltipRule captionTooltips;
    };
}

#endif // GUERRERO_INTEGRATION
