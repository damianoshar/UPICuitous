#pragma once

// The multi-layer score view: a read-only coded score over one composition.
// Layers are switchable: pitch/staff, dynamics, materials, measures, masses,
// sections, density, phrases, note names, techniques and the tuplet mesh. The
// structural view (pitch off) uses one lane per voice.

#include "ScoreColours.h"
#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

class ScoreView : public juce::Component,
                  private juce::Timer
{
public:
    ScoreView() { setWantsKeyboardFocus (true); }

    void setComposition (const guerrero::Composition* newComposition, bool keepView = false);

    // A preview (generator or reduction) drawn over the score in a distinct
    // colour. Ownership stays with the caller; nullptr clears it.
    void setShowSealed (bool on) { showSealed = on; refreshHoveredEvent(); }
    bool showsSealed() const noexcept { return showSealed; }
    void setModulationTint (const std::vector<guerrero::EventId>& ids);
    void setPreviewEvents (const std::vector<guerrero::MusicalEvent>* events, bool useMaterials = false,
                           const guerrero::generator::GeneratorProvenance* recipe = nullptr);
    void setShowBrownianPoints (bool on);
    bool showsBrownianPoints() const noexcept { return showBrownianPoints; }
    int previewEventCountForTest() const noexcept
    {
        return previewEvents != nullptr ? (int) previewEvents->size() : 0;
    }

    void setShowPitch (bool on)       { showPitch = on; refreshHoveredEvent(); }
    void setShowDurationOverview (bool on) { showDurationOverview = on; repaint(); }
    void setPitchLines (bool on) { pitchLines = on; repaint(); }
    bool showsPitchLines() const noexcept { return pitchLines; }
    void setDurationLines (bool on) { durationLines = on; refreshHoveredEvent(); }
    bool showsDurationLines() const noexcept { return durationLines; }
    bool showsDurationOverview() const noexcept { return showDurationOverview; }
    juce::Rectangle<float> durationOverviewBoundsForTest() const { return durationOverviewArea(); }
    void setShowDynamics (bool on)    { showDynamics = on; refreshHoveredEvent(); }
    void setDynamicsBesideNotes (bool on) { dynamicsBesideNotes = on; refreshHoveredEvent(); }
    void setDynamicHairpins (bool on) { dynamicHairpins = on; repaint(); }
    bool showsDynamicHairpins() const { return dynamicHairpins; }
    bool showsDynamicsBesideNotes() const { return dynamicsBesideNotes; }
    void setShowMaterials (bool on)   { showMaterials = on; repaint(); }
    void setShowMeasures (bool on)    { showMeasures = on; repaint(); }
    void setMeasureBarBelowScore (bool below) { measureBarBelowScore = below; repaint(); }
    bool isMeasureBarBelowScore() const noexcept { return measureBarBelowScore; }
    void setShowMasses (bool on)      { showMasses = on; repaint(); }
    void setShowSections (bool on)    { showSections = on; repaint(); }
    void setShowDensity (bool on)     { showDensity = on; repaint(); }
    void setShowArchitecturalPhrases (bool on) { showArchitecturalPhrases = on; repaint(); }
    void setShowNoteNames (bool on)   { showNoteNames = on; repaint(); }
    void setCompletePitchInformation (bool on);
    bool hasCompletePitchInformation() const { return completePitchInformation; }
    void setShowTechniques (bool on)  { showTechniques = on; repaint(); }
    void setShowArticulations (bool on) { showArticulations = on; repaint(); }
    void setShowTuplets (bool on)     { showTuplets = on; repaint(); }
    void setShowStaff (bool on)       { showStaff = on; refreshHoveredEvent(); }
    void setShowVerticalStaff (bool on);
    void setCombineStaffVoices (bool on);
    bool combinesStaffVoices() const noexcept { return combineStaffVoices; }
    void showVerticalStaffWindow();
    void setPlotTint (std::optional<juce::Colour> tint);
    std::optional<juce::Colour> getPlotTint() const noexcept { return plotTint; }
    void setBassClef (bool on) { bassClef = on; refreshHoveredEvent(); }
    void setShowSegments (bool on)    { showSegments = on; repaint(); }
    void setShowSecondLayer (bool on);
    void setShowArticulationPhrases (bool on) { showArticulationPhrases = on; repaint(); }
    void setShowTempi (bool on)       { showTempi = on; repaint(); }
    void setShowTupletMesh (bool on)  { showTupletMesh = on; repaint(); }
    void setShowGraceNotes (bool on);

    void setColourMode (compositionlab::ScoreColourMode mode);
    void setShowPointerPitch (bool on) { showPointerPitch = on; repaint(); }
    void setShowPointerTime (bool on) { showPointerTime = on; repaint(); }
    bool showsPointerTime() const noexcept { return showPointerTime; }
    void setPlotPointerForTest (juce::Point<float> point) { plotPointer = point; }
    juce::String pointerPitchText() const;
    juce::String pointerTimeText() const;
    juce::String pointerTupletTextForTest() const { return pointerTupletText (visibleTupletGuides()); }
    juce::String selectedPitchInformation() const;
    juce::String polyphonySummary() const;
    struct VoiceAttributes
    {
        using Voices = std::set<guerrero::VoiceId>;
        std::map<int, Voices> pitches;
        std::map<juce::String, Voices> dynamics, articulations;
        std::map<guerrero::RationalBeatTime, Voices> durations;
    };
    VoiceAttributes voiceAttributes() const;
    std::map<guerrero::VoiceId, std::uint32_t> voicePitchPeaks() const;
    using ScoreMatrixColumn = std::pair<guerrero::VoiceId, bool>;
    struct ScoreMatrixCell
    {
        double low = 0.0, high = 0.0;
        std::size_t count = 0, unmarked = 0;
        std::size_t rests = 0;
        std::vector<int> pitches;
        std::vector<guerrero::RationalBeatTime> durations;
    };
    using ScoreMatrixRow = std::map<ScoreMatrixColumn, ScoreMatrixCell>;
    std::map<guerrero::RationalBeatTime, ScoreMatrixRow> scoreMatrix() const;
    std::vector<std::uint32_t> densityCounts() const;
    juce::String eventReadoutForTest() const;
    juce::String selectionRangeText() const;
    juce::Colour eventColourForTest (const guerrero::MusicalEvent& event) const
    {
        return eventColour (event, juce::Colours::grey);
    }

    // -1 = all voices.
    // A peak of -1 selects all polyphonic voices. Zero disables peak filtering.
    void setVoiceFilter (int voice, int peak = 0);
    using IdRanges = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
    // An absent voice filter shows all voices. An empty selection shows none.
    void setScoreFilters (std::optional<IdRanges> voiceRanges, IdRanges materialRanges, IdRanges instrumentRanges);
    const std::optional<IdRanges>& scoreVoiceFilter() const noexcept { return scoreVoiceRanges; }
    const IdRanges& scoreMaterialFilter() const noexcept { return scoreMaterialRanges; }
    const IdRanges& scoreInstrumentFilter() const noexcept { return scoreInstrumentRanges; }
    void setSystemVoices (std::optional<std::vector<guerrero::VoiceId>> voices);

    // Seconds since playback began. A negative value hides the playhead.
    void setPlayheadSeconds (double seconds);
    bool saveEventTimingCsv (const juce::File& target, bool selectionOnly = false, bool traceLevels = false) const;
    float playheadXForTest() const { return xForTime (playheadBeat); }

    struct RhythmAddress
    {
        std::uint32_t slot = 0;       // One-based across the voice's whole grid.
        std::uint32_t measure = 0;    // Zero-based model indices.
        std::uint32_t beat = 0;
        std::uint32_t subdivision = 0;
        std::uint32_t subdivisions = 0;
        guerrero::RationalBeatTime start;
        guerrero::RationalBeatTime duration;
    };
    std::optional<RhythmAddress> positionForSlot (guerrero::VoiceId voice,
                                                  std::uint32_t slot) const;
    std::optional<RhythmAddress> positionAtBeat (guerrero::VoiceId voice,
                                                 guerrero::RationalBeatTime time) const;
    std::vector<std::uint32_t> subdivisionsForMeasure (guerrero::VoiceId voice, std::uint32_t measure) const;
    void moveEditCursor (const RhythmAddress& position);
    std::optional<RhythmAddress> editPosition() const { return editCursor; }

    // M41/W2: navigation (zoom/pan) and multi-event selection/delete.
    struct EventRef
    {
        bool secondLayer = false;
        guerrero::EventId id = 0;
        bool operator== (const EventRef& other) const noexcept
        {
            return secondLayer == other.secondLayer && id == other.id;
        }
    };
    void resetView();
    bool frameTimeRange (guerrero::RationalBeatTime start, guerrero::RationalBeatTime duration);
    void zoomTime (double factor);
    void zoomPitch (double factor);
    void panTime (double fraction);
    void panPitch (double fraction);
    bool hasSelection() const noexcept { return ! selection.empty(); }
    bool selectedIsSecondLayer() const noexcept
    {
        return ! selection.empty() && selection.back().secondLayer;
    }
    guerrero::EventId selectedEvent() const noexcept
    {
        return selection.empty() ? 0 : selection.back().id;
    }
    int selectedEventCount() const noexcept { return (int) selection.size(); }
    const std::vector<EventRef>& selectedEvents() const noexcept
    {
        return selection;
    }
    void clearSelection();
    void selectTreeEvents (const std::vector<EventRef>& events, bool isolate);

    // The segment chosen in the Lab's segment list: its source/destination
    // bands and the second-layer events it poured are highlighted. 0 = none.
    void setSelectedSegment (guerrero::EventId segmentId)
    {
        if (selectedSegmentId != segmentId)
        {
            selectedSegmentId = segmentId;
            repaint();
        }
    }
    guerrero::EventId selectedSegment() const noexcept { return selectedSegmentId; }
    // Headless checks select a poured event through the same path as a click.
    void selectSecondLayerEventForTest (int index)
    {
        selectEvent (true, index);
    }
    void selectEventForTest (bool secondLayer, int index, bool toggle = false)
    {
        selectEvent (secondLayer, index, toggle);
    }

    // Touch/mouse gesture entry points: shared by the desktop mouse handlers
    // and by the synthetic gesture checks. `mods` carries Shift/Ctrl for a
    // modifier tap that toggles an event in the multi-selection.
    void pointerDown (int pointerIndex, juce::Point<float> pos,
                      juce::ModifierKeys mods = juce::ModifierKeys());
    void pointerMove (int pointerIndex, juce::Point<float> pos);
    void pointerUp (int pointerIndex, juce::Point<float> pos);

    double timeZoom() const noexcept { return viewTimeZoom; }
    double pitchZoom() const noexcept { return viewPitchZoom; }
    double timeOffset() const noexcept { return viewTimeOffset; }
    double pitchOffset() const noexcept { return viewPitchOffset; }
    int activePointerCount() const noexcept { return (int) activePointers.size(); }
    void fireLongPressForTest() { timerCallback(); }
    bool longPressPending() const noexcept { return isTimerRunning(); }
    juce::Rectangle<float> eventBounds (int index, bool secondLayer = false) const;
    guerrero::RationalBeatTime verticalStaffBeat() const;
    using StaffNoteColours = std::map<std::pair<int, bool>, juce::Colour>;
    std::map<guerrero::VoiceId, StaffNoteColours> verticalStaffVoicesAt (guerrero::RationalBeatTime beat) const;
    std::vector<std::pair<int, bool>> verticalStaffNotesAt (guerrero::RationalBeatTime beat) const;

    std::function<void()> onSelectionChanged;
    std::function<void (bool secondLayer, guerrero::EventId id)> onDeleteEvent;
    std::function<void()> onDeleteSelection;
    std::function<void()> onCopySelection;
    std::function<void()> onPasteSelection;
    std::function<void (bool pitches)> onRedrawScore;
    std::function<void()> onToggleMeasures;
    std::function<bool (const juce::KeyPress&)> onToolShortcut;
    std::function<void(int)> onDurationDrag;
    std::function<void()> onNoteTap;
    std::function<void (bool secondLayer, guerrero::EventId id)> onLongPressEvent;

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e,
                         const juce::MouseWheelDetails& wheel) override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    bool inSystem (guerrero::VoiceId voice) const;
    bool eventIsVisible (const guerrero::MusicalEvent& event, bool secondLayer) const;
    bool voiceIsVisible (guerrero::VoiceId voice) const;
    std::vector<guerrero::MusicalEvent> collectSoundingNotes (bool visibleOnly) const;
    void cachePolyphonicVoices();
    std::uint32_t instrumentForVoice (guerrero::VoiceId voice) const;
    std::optional<RhythmAddress> resolveRhythmAddress (
        guerrero::VoiceId voice, std::uint32_t slot,
        std::optional<guerrero::RationalBeatTime> time) const;
    void cacheInferredMesh();
    struct TupletGuide
    {
        guerrero::VoiceId voice;
        std::uint32_t count;
    };
    using TupletGuides = std::map<std::pair<std::uint32_t, std::uint32_t>, TupletGuide>;
    TupletGuides visibleTupletGuides() const;
    juce::String pointerTupletText (const TupletGuides& guides) const;
    std::uint32_t subdivisionCount (const guerrero::RhythmGrid* grid, guerrero::VoiceId voice,
                                    std::uint32_t measure, std::uint32_t beat) const;
    juce::Rectangle<float> plotArea() const;
    juce::Rectangle<float> timelineArea() const;
    juce::Rectangle<float> bottomMeasureBarArea() const;
    juce::Rectangle<float> tempoRulerArea() const;
    void drawTempoRuler (juce::Graphics&) const;
    void drawBottomMeasureBar (juce::Graphics&, juce::Rectangle<float>) const;
    juce::Rectangle<float> durationOverviewArea() const;
    juce::Rectangle<float> durationGraceRing (const guerrero::MusicalEvent&, juce::Rectangle<float>) const;
    juce::Rectangle<float> durationLaneBounds (const guerrero::MusicalEvent&, juce::Rectangle<float> area,
                                                bool compact) const;
    void drawPitchLines (juce::Graphics&, const guerrero::MusicalEvent&) const;
    void drawDurationLine (juce::Graphics&, const guerrero::MusicalEvent&, juce::Rectangle<float> bounds,
                           juce::Rectangle<float> area, bool overlay) const;
    void drawDurationOverview (juce::Graphics&, juce::Rectangle<float> area) const;
    float xForTime (double beats) const;
    float yForPitch (int quarterTone) const;
    void clampView();
    int voiceIndex (int voice) const;
    juce::Rectangle<float> eventRect (const guerrero::MusicalEvent& event) const;
    void drawPitchLabels (juce::Graphics& g, const guerrero::MusicalEvent& event,
                          juce::Rectangle<float> bounds, juce::Colour ink) const;
    void drawGraceNote (juce::Graphics& g, const guerrero::MusicalEvent& event,
                        juce::Colour colour, bool selected) const;
    void drawStaffOverlayEvent (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                juce::Colour colour, float strokeWidth) const;
    void drawEventMarks (juce::Graphics& g, const guerrero::MusicalEvent& event,
                         juce::Rectangle<float> bounds) const;
    juce::Colour eventColour (const guerrero::MusicalEvent& event,
                             juce::Colour fallback, bool secondLayer = false,
                             std::optional<guerrero::RationalBeatTime> at = std::nullopt) const;
    juce::Colour primaryNoteColour (const guerrero::MusicalEvent& event) const;
    void cacheMonoDynamics();
    template <typename Draw>
    void drawLevelSpans (juce::Graphics&, const guerrero::MusicalEvent&, juce::Colour attack,
                         bool secondLayer, bool owned, Draw draw) const;
    juce::String eventText (const guerrero::MusicalEvent& event) const;
    const std::vector<guerrero::QuarterTonePitch>& displayedChordTones (const guerrero::MusicalEvent& event) const;
    juce::String eventSummary (const guerrero::MusicalEvent& event, bool secondLayer) const;
    const guerrero::MusicalEvent* inspectedEvent (bool& secondLayer) const;
    void computeExtents();
    void timerCallback() override;
    void refreshHoveredEvent();
    bool findEventAt (juce::Point<float> pos, bool& secondLayer, int& index) const;
    void selectEvent (bool secondLayer, int index, bool toggle = false);
    bool isSelected (bool secondLayer, guerrero::EventId id) const;
    const guerrero::Segmentation* findSelectedSegment() const;
    void beginPinch();
    void updatePinch();

    float staffBandHeight() const;
    float staffLineGap() const;
    float staffBottomLine (int voice) const;
    float staffY (int quarterTone, int voice, bool preferFlats) const;
    void drawStaff (juce::Graphics& g) const;
    juce::Rectangle<float> verticalStaffArea() const;
    struct VerticalStaffRow
    {
        guerrero::VoiceId voice;
        int octaveOffset;
        struct Head
        {
            int line, accidental;
            juce::Colour colour;
            juce::Rectangle<float> slot;
        };
        std::vector<Head> heads;
        int part = 1, parts = 1;
    };
    int staffBottomPitch() const noexcept { return bassClef ? 18 : 30; }
    std::vector<VerticalStaffRow> verticalStaffRows (guerrero::RationalBeatTime beat,
                                                     juce::Rectangle<float> area, bool compact) const;
    void drawVerticalStaffVoice (juce::Graphics& g, juce::Rectangle<float> music,
                                 const VerticalStaffRow& row, bool compact) const;
    class VerticalStaffWindow;
    void drawVerticalStaff (juce::Graphics& g, juce::Rectangle<float> area, int& firstRow, bool compact = false) const;
    juce::Rectangle<float> staffPinBounds (juce::Rectangle<float> area) const;
    juce::Rectangle<int> staffStepBounds (juce::Rectangle<float> area, bool forward) const;
    bool handleStaffHeading (juce::Rectangle<float> area, juce::Point<float> pos);
    void resetStaffRows();
    void stepStaff (bool forward);
    void toggleStaffPin();
    void scrollStaff (juce::Rectangle<float> area, int& firstRow, double amount, bool compact = false) const;
    enum class DynamicPlacement { Ruler, Notes, Duration, Overview };
    void drawDynamicMarks (juce::Graphics&, juce::Rectangle<float>, DynamicPlacement) const;

    const guerrero::Composition* composition = nullptr;
    std::vector<guerrero::EventId> modulationTint;
    const std::vector<guerrero::MusicalEvent>* previewEvents = nullptr;
    bool usePreviewMaterials = false;
    bool showBrownianPoints = false;
    std::vector<size_t> modelPoints, previewModelPoints;
    void cacheBrownianPoints();

    bool showPitch = true;
    bool measureBarBelowScore = false;
    bool showDurationOverview = false;
    bool pitchLines = false;
    bool durationLines = false;
    bool showPointerPitch = false;
    bool showPointerTime = false;
    bool showDynamics = true;
    bool dynamicsBesideNotes = false;
    bool dynamicHairpins = false;
    bool showSealed = false;
    bool showMaterials = true;
    bool showMeasures = true;
    bool showMasses = true;
    bool showSections = true;
    bool showDensity = false;
    bool showArchitecturalPhrases = true;
    bool showArticulationPhrases = true;
    bool showNoteNames = true;
    bool completePitchInformation = true;
    bool showTechniques = true;
    bool showArticulations = true;
    bool showGraceNotes = true;
    bool showTuplets = false;
    bool showTupletMesh = false;
    bool showStaff = false;
    bool showVerticalStaff = false;
    bool combineStaffVoices = false;
    bool showSegments = true;
    bool showTempi = false;
    bool showSecondLayer = true;

    compositionlab::ScoreColourMode colourMode
        = compositionlab::ScoreColourMode::Material;
    std::map<guerrero::RationalBeatTime, double> monoDynamics;
    int voiceFilter = -1;
    int voicePeakFilter = 0;
    std::vector<guerrero::VoiceId> polyphonicVoices;
    std::optional<IdRanges> scoreVoiceRanges;
    IdRanges scoreMaterialRanges;
    IdRanges scoreInstrumentRanges;
    std::optional<std::vector<guerrero::VoiceId>> systemVoices;
    int hoveredEvent = -1;
    bool hoveredSecondLayer = false;
    std::optional<juce::Colour> plotTint;
    bool bassClef = false;
    int verticalStaffFirstRow = 0;
    std::optional<guerrero::RationalBeatTime> verticalStaffHeldBeat;
    std::optional<guerrero::RationalBeatTime> verticalStaffPinnedBeat;
    std::unique_ptr<juce::DocumentWindow> verticalStaffWindow;
    std::optional<juce::Point<float>> plotPointer;
    struct PlaybackTempo
    {
        double beat, seconds, bpm;
        bool explicitMarker = false;
    };
    std::vector<PlaybackTempo> playbackTempi;
    void cachePlaybackTempi();
    double elapsedSeconds (double beat) const;
    double playheadBeat = -1.0;
    std::optional<RhythmAddress> editCursor;
    // A zero count means two realised events disagreed about the beat's mesh.
    std::map<std::tuple<guerrero::VoiceId, std::uint32_t, std::uint32_t>, std::uint32_t> inferredMesh;

    double timeEnd = 4.0;
    int pitchLo = 0;
    int pitchHi = 127;
    std::vector<int> voices;
    std::vector<double> measureStarts;

    // M41: view window and selection.
    double viewTimeZoom = 1.0, viewTimeOffset = 0.0;
    double viewPitchZoom = 1.0, viewPitchOffset = 0.0;
    std::vector<EventRef> selection;
    mutable std::optional<juce::String> cachedSelectionRange;
    std::set<std::pair<bool, guerrero::EventId>> treeFilter;
    guerrero::EventId selectedSegmentId = 0;

    // Gesture state: one-finger pan/tap/long-press and two-finger pan/pinch.
    std::map<int, juce::Point<float>> activePointers;
    juce::Point<float> pressStart;
    bool gestureMoved = false;
    bool longPressFired = false;
    double pressTimeStart = 0.0, pressPitchStart = 0.0;
    juce::Point<float> pinchStartCentroid;
    float pinchStartDx = 1.0f, pinchStartDy = 1.0f;
    double pinchStartTimeZoom = 1.0, pinchStartPitchZoom = 1.0;
    double pinchStartTimeOffset = 0.0, pinchStartPitchOffset = 0.0;
    std::optional<EventRef> durationTarget;
    int durationSteps = 0;
    bool plainPress = false;
    bool longPressEventValid = false;
    bool longPressEventSecond = false;
    guerrero::EventId longPressEventId = 0;
    juce::Point<float> longPressPos;
    double lastTapTime = 0.0;
    juce::Point<float> lastTapPos;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
