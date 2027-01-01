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
#include "WorkbenchControls.h"
#include "guerrero/core/RhythmicRealization.h"

#include <functional>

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
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        std::function<juce::String (int, bool)> onGendynMaterial;
#endif

        // M5: the action bar. The owner binds these to its existing commands
        // (projections, re-bake, export); the workbench adds no second path.
        std::function<void()> onProjectThreads, onProjectForm, onProjectEvents;
        std::function<void()> onRebake, onExport;

        // M6: the document row. The Guerrero file commands and the document
        // history live here now - the app's File menu keeps only the entry that
        // opens the workbench - and they call the host's existing commands.
        std::function<void()> onLoadDocument, onSaveDocument, onImportStation;
        std::function<void()> onUndoDocument, onRedoDocument;
        std::function<void()> onFreezeProjection;   // toggles, the label follows Status::frozen
        std::function<void()> onAdoptArcs;
        // W6: return to the Composition Lab on the same shared document.
        std::function<void()> onOpenInLab;

        // Trigger one action: 0 threads, 1 form, 2 events, 3 re-bake,
        // 4 export, 5 load, 6 save, 7 undo, 8 redo, 9 freeze/unfreeze,
        // 10 adopt, 11 import Station. Returns false when no action is bound.
        bool triggerAction (int index);

        static constexpr int kActionCount = 12;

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

        // The Geometry tab's Apply path: validate the structured knots table
        // (typed columns + inline error) then apply its canonical text.
        bool applyKnotsFromTable (juce::String& error);

        // W6 structured editor test hooks: the knots and layers row tables and
        // the event form build canonical lines from typed controls.
        int knotTableRowCountForTest() const { return knotsTable.getRowCount(); }
        int knotTableColumnCountForTest() const { return knotsTable.getColumnCount(); }
        juce::String knotTableCaptionForTest (int col) const
        {
            return knotsTable.getColumnCaption (col);
        }
        juce::String knotTableTextForTest() const { return knotsTable.getText(); }
        bool knotTableSetCellForTest (int row, int col, const juce::String& text)
        {
            return knotsTable.setCellText (row, col, text);
        }
        bool knotTableAddRowForTest() { knotsTable.addRow(); return true; }
        bool knotTableRemoveRowForTest (int row)
        {
            return knotsTable.removeRowAt (row);
        }
        bool knotTableDuplicateRowForTest (int row)
        {
            knotsTable.selectRow (row);
            return knotsTable.duplicateSelectedRow();
        }
        juce::String knotTableValidationForTest() const
        {
            return knotsTable.getValidationError();
        }
        int layerTableRowCountForTest (int which) const;
        int layerTableColumnCountForTest (int which) const;
        juce::String layerTableTextForTest (int which) const;
        bool layerTableSetCellForTest (int which, int row, int col,
                                       const juce::String& text);
        juce::String layerTableValidationForTest (int which) const;
        bool applyLayerTableForTest (int which, juce::String& error);
        juce::String eventFieldsTextForTest() const { return eventFieldsText(); }
        bool addEventFromFormForTest (juce::String& error)
        {
            if (! commitEventFields())
            {
                error = eventFieldsError();
                return false;
            }
            return addEvent (eventFieldsText(), error);
        }
        bool editEventFromFormForTest (int index, juce::String& error)
        {
            if (! commitEventFields())
            {
                error = eventFieldsError();
                return false;
            }
            return editEvent (index, eventFieldsText(), error);
        }
        bool massFormForTest (int index, juce::String& error)
        {
            if (! commitMassFields())
            {
                error = massFieldsError();
                return false;
            }
            return applyMass (index, massFieldsText(), error);
        }
        bool sectionFormForTest (int index, juce::String& error)
        {
            if (! commitSectionFields())
            {
                error = sectionFieldsError();
                return false;
            }
            return applySection (index, sectionFieldsText(), error);
        }
        juce::String massFieldsTextForTest() const { return massFieldsText(); }
        juce::String sectionFieldsTextForTest() const { return sectionFieldsText(); }
        juce::String gridTextForTest() const { return gridText(); }
        juce::String yacenteTextForTest() const { return yacenteText(); }
        juce::String weightsTextForTest() const { return weightsText(); }
        juce::String transformParamsTextForTest() const { return transformParamsText(); }
        bool rhythmFieldsForTest() { return commitRhythmFields(); }
        juce::String rhythmFieldsErrorForTest() const { return rhythmFieldsError; }
        void setEventFormForTest (int start, int duration, bool rest, int pitch,
                                  double dynamics, int articulation, int flags);
        void setEventChordForTest (const juce::StringArray& chord)
        {
            eventChordField.setItems (chord);
            eventFormError.clear();
        }
        void setMassFormForTest (int start, int duration, double timeScale,
                                 double pitchScale, const juce::StringArray& threads);
        void setSectionFormForTest (const juce::String& name, int start,
                                    int duration, const juce::StringArray& masses);
        void setTransformFormForTest (int kind, double paramA, double paramB);
        bool transformFormForTest (int threadIndex, juce::String& error);
        bool layerTableAddRowForTest (int which);
        bool layerTableRemoveRowForTest (int which, int row);
        bool layerTableDuplicateRowForTest (int which, int row);
        int scheduleTableRowCountForTest() const { return scheduleTable.getRowCount(); }
        bool scheduleTableSetCellForTest (int row, int col, const juce::String& text)
        {
            return scheduleTable.setCellText (row, col, text);
        }
        juce::String scheduleTableTextForTest() const { return scheduleTable.getText(); }
        juce::String scheduleTableValidationForTest() const
        {
            return scheduleTable.getValidationError();
        }
        bool validateScheduleTableForTest (juce::String& error)
        {
            if (! scheduleTable.validate (error))
            {
                scheduleTable.setError (error);
                return false;
            }
            scheduleTable.clearError();
            return true;
        }
        void setGridItemsForTest (const juce::StringArray& items)
        {
            gridField.setItems (items);
            rhythmFieldsError.clear();
        }
        void setYacenteItemsForTest (const juce::StringArray& items)
        {
            yacenteField.setItems (items);
            rhythmFieldsError.clear();
        }
        void setRepeatForTest (int value)
        {
            repeatField.setValue ((double) value, false);
        }
        void setDurationPolicyForTest (int index)
        {
            durationPolicyField.setSelectedId (juce::jlimit (1, 3, index + 1), false);
        }
        int directWritableTextEditorCountForTest() const;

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

        // Preview the formal plan from the total and the transient weights.
        juce::String planSections (int totalMeasures, const juce::String& weights);

        // Replace a section's name/window/references from
        // "name start duration massId...", in one revision.
        bool applySection (int sectionIndex, const juce::String& fields, juce::String& error);

        // The preset schedule in the editor's text form.
        juce::String oleadaScheduleText() const;

        // Parse and validate a schedule against the accepted policy and the
        // form's total. Transient: the schedule is not saved with the score.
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
        // Saved with the thread. For C, zero derives repeats from rhythmic units.
        bool setMaterialAssignment (int threadIndex, int kind, int repeats = 0);
        juce::String materialAssignmentText() const;
        juce::String previewAssignedMaterial (int threadIndex);

        // The strip the Geometry tab reserves for the curve preview.
        juce::Rectangle<int> curvePreviewBounds() const { return previewArea; }

        // The rhythm and mass canvases: the last previews, drawn beside the
        // text. Exposed for the self-test.
        int rhythmLaneCountForTest() const { return (int) rhythmLanes.size(); }
        int threadBoxItemCountForTest() const { return threadBox.getNumItems(); }
        int voiceBoxItemCountForTest() const { return voiceBox.getNumItems(); }

        // U11: the picker and the button its choice re-titles, handed out as the
        // controls themselves so the test can read the words a reader gets and
        // drive a real selection rather than the lambda behind it.
        juce::ComboBox& threadBoxForTest() { return threadBox; }
        juce::TextButton& previewButtonForTest() { return previewButton; }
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
        void loadKnotsForCurve (int curveIndex);
        void loadMaterialAssignment();
        void loadEventForm (int index);
        void loadMassForm (int index);
        void loadSectionForm (int index);
        juce::String gridText() const;
        juce::String yacenteText() const;
        juce::String eventFieldsText() const;
        juce::String massFieldsText() const;
        juce::String sectionFieldsText() const;
        juce::String transformParamsText() const;
        juce::String weightsText() const;
        int repeatCount() const;
        int durationPolicyIndex() const;
        int durationSeedValue() const;
        bool commitRhythmFields();
        bool commitEventFields();
        bool commitMassFields();
        bool commitSectionFields();
        bool commitTransformFields();
        void refreshTransformParamState();
        juce::String currentEventFieldsText() const;
        juce::String eventFieldsError() const { return eventFormError; }
        juce::String massFieldsError() const { return massFormError; }
        juce::String sectionFieldsError() const { return sectionFormError; }
        juce::String transformFieldsError() const { return transformFormError; }
        compositionlab::ui::LabTableField* layerTable (int which);
        const compositionlab::ui::LabTableField* layerTable (int which) const;
        juce::String eventFormError, massFormError, sectionFormError,
                    transformFormError, rhythmFieldsError;

        GuerreroDocument* document = nullptr;

        juce::Label title;
        juce::TextButton tabs[kTabCount];
        juce::Label placeholder;
        juce::Label documentLine, projectionLine, autosaveLine;
        juce::TextButton openInLabButton {"Open in Lab"};
        juce::TextButton closeButton;

        // Layers (V8 metadata inspector and structured row editors)
        juce::TextEditor layersText;
        juce::TextButton layersRefreshButton {"Refresh"};
        compositionlab::ui::LabTableField metersTable {"Meters", "Add meter", "Remove", "Duplicate"};
        compositionlab::ui::LabTableField phrasesTable {"Phrases", "Add phrase", "Remove", "Duplicate"};
        compositionlab::ui::LabTableField gridsTable {"Grids", "Add grid", "Remove", "Duplicate"};
        compositionlab::ui::LabTableField segmentsTable {"Segments", "Add segment", "Remove", "Duplicate"};
        juce::TextButton applyMetersButton {"Apply meters"};
        juce::TextButton applyPhrasesButton {"Apply phrases"};
        juce::TextButton applyGridsButton {"Apply grids"};
        juce::TextButton applySegmentsButton {"Apply segments"};
        juce::TextButton clearSecondLayerButton {"Clear second layer"};
        juce::TextButton clearReductionsButton {"Clear reductions"};
        juce::Label layersResult;

        // Geometry (M2)
        juce::ComboBox curveBox;
        compositionlab::ui::LabTableField knotsTable {"Knots", "Add knot", "Remove", "Duplicate"};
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
        compositionlab::ui::LabNumberField voiceCountField {"Voices", 1.0, 32.0, 1.0, 0};
        juce::TextButton sendSeedButton;

        // Events + material assignment (structured event form)
        juce::ComboBox eventBox, materialBox;
        compositionlab::ui::LabNumberField eventStartField {"Start", 0.0, 1000000.0, 0.25, 6, "beats"};
        compositionlab::ui::LabNumberField eventDurationField {"Duration", 0.0, 1000000.0, 0.25, 6, "beats"};
        compositionlab::ui::LabChoiceField eventPitchMode {"Pitch"};
        compositionlab::ui::LabNumberField eventPitchField {"Pitch", -1000000.0, 1000000.0, 1.0, 0, "q.t."};
        compositionlab::ui::LabNumberField eventDynamicsField {"Dynamics", 0.0, 1.0, 0.1, 2};
        compositionlab::ui::LabNumberField eventArticulationField {"Articulation", 0.0, 65535.0, 1.0, 0};
        compositionlab::ui::LabNumberField eventFlagsField {"Flags", 0.0, 65535.0, 1.0, 0};
        compositionlab::ui::LabListField eventChordField {"Chord pitches"};
        juce::TextButton addEventButton, editEventButton, deleteEventButton,
                        realiseEventsButton, assignButton;
        juce::Label eventResult, materialResult;

        // Rhythm (structured grid/yacente/policy controls)
        juce::ComboBox threadBox;
        compositionlab::ui::LabListField gridField {"Grid subdivisions (4)"};
        compositionlab::ui::LabListField yacenteField {"Yacente (units or units:weight)"};
        compositionlab::ui::LabNumberField repeatField {"Repeat", 0.0, 64.0, 1.0, 0};
        compositionlab::ui::LabChoiceField durationPolicyField {"Policy"};
        compositionlab::ui::LabNumberField durationSeedField {"Seed", 0.0, 2147483647.0, 1.0, 0};
        juce::TextButton previewButton;
        juce::TextEditor previewText;

        // Voices (M3)
        juce::ComboBox voiceBox;
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        juce::ComboBox gendynVoice;
        juce::TextButton assignGendyn {"Assign GENDYN"}, clearGendyn {"Clear assignment"};
#endif
        compositionlab::ui::LabChoiceField transformField {"Transform"};
        compositionlab::ui::LabNumberField transformParamAField {"Param A", -1000000.0, 1000000.0, 0.25, 4};
        compositionlab::ui::LabNumberField transformParamBField {"Param B", -1000000.0, 1000000.0, 0.25, 4};
        juce::TextButton applyTransformButton, undoButton;
        juce::Label voiceResult;

        // Masses (M3)
        juce::ComboBox massBox;
        compositionlab::ui::LabNumberField massStartField {"Start", 0.0, 1000000.0, 1.0, 0};
        compositionlab::ui::LabNumberField massDurationField {"Duration", 1.0, 1000000.0, 1.0, 0};
        compositionlab::ui::LabNumberField massTimeScaleField {"Time scale", -1000000.0, 1000000.0, 0.1, 3};
        compositionlab::ui::LabNumberField massPitchScaleField {"Pitch scale", -1000000.0, 1000000.0, 0.1, 3};
        compositionlab::ui::LabListField massThreadsField {"Thread ids"};
        juce::TextButton applyMassButton;
        juce::TextEditor massResult;

        // The action bar (M5)
        juce::TextButton actionThreads, actionForm, actionEvents, actionRebake, actionExport;

        // The document row (M6): the Guerrero file commands and the history
        juce::TextButton actionLoad, actionSave, actionImportStation, actionUndo, actionRedo,
                         actionFreeze, actionAdopt;

        // Form, textures and provenance (M4) - structured form controls
        juce::ComboBox sectionBox;
        compositionlab::ui::LabNumberField formTotalField {"Total", 0.0, 1000000.0, 1.0, 0, "measures"};
        compositionlab::ui::LabListField formWeightsField {"Section weights"};
        compositionlab::ui::LabTextField sectionNameField {"Name", "I"};
        compositionlab::ui::LabNumberField sectionStartField {"Start", 0.0, 1000000.0, 1.0, 0};
        compositionlab::ui::LabNumberField sectionDurationField {"Duration", 1.0, 1000000.0, 1.0, 0};
        compositionlab::ui::LabListField sectionMassesField {"Mass ids"};
        compositionlab::ui::LabTableField scheduleTable {"Schedule", "Add segment", "Remove", "Duplicate"};
        juce::TextButton planButton, applySectionButton, presetButton, validateScheduleButton;
        juce::Label planResult, sectionResult, scheduleResult;
        juce::TextEditor provenanceView;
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
