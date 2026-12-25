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
#include <vector>

class ScoreView : public juce::Component,
                  private juce::Timer
{
public:
    ScoreView() { setWantsKeyboardFocus (true); }

    void setComposition (const guerrero::Composition* newComposition);

    // A preview (generator or reduction) drawn over the score in a distinct
    // colour. Ownership stays with the caller; nullptr clears it.
    void setPreviewEvents (const std::vector<guerrero::MusicalEvent>* events);
    int previewEventCountForTest() const noexcept
    {
        return previewEvents != nullptr ? (int) previewEvents->size() : 0;
    }

    void setShowPitch (bool on)       { showPitch = on; repaint(); }
    void setShowDynamics (bool on)    { showDynamics = on; repaint(); }
    void setShowMaterials (bool on)   { showMaterials = on; repaint(); }
    void setShowMeasures (bool on)    { showMeasures = on; repaint(); }
    void setShowMasses (bool on)      { showMasses = on; repaint(); }
    void setShowSections (bool on)    { showSections = on; repaint(); }
    void setShowDensity (bool on)     { showDensity = on; repaint(); }
    void setShowPhrases (bool on)     { showPhrases = on; repaint(); }
    void setShowNoteNames (bool on)   { showNoteNames = on; repaint(); }
    void setShowTechniques (bool on)  { showTechniques = on; repaint(); }
    void setShowTuplets (bool on)     { showTuplets = on; repaint(); }
    void setShowStaff (bool on)       { showStaff = on; repaint(); }
    void setShowSegments (bool on)    { showSegments = on; repaint(); }
    void setShowSecondLayer (bool on) { showSecondLayer = on; repaint(); }

    void setColourMode (compositionlab::ScoreColourMode mode)
    {
        colourMode = mode;
        repaint();
    }

    // -1 = all voices.
    void setVoiceFilter (int voice)   { voiceFilter = voice; repaint(); }

    // 0..1 across the score's time range; negative hides the playhead.
    void setPlayhead (double fraction) { playhead = fraction; repaint(); }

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
    bool longPressPending() const noexcept { return isTimerRunning(); }
    juce::Rectangle<float> eventBounds (int index, bool secondLayer = false) const;

    std::function<void()> onSelectionChanged;
    std::function<void (bool secondLayer, guerrero::EventId id)> onDeleteEvent;
    std::function<void()> onDeleteSelection;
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
    juce::Rectangle<float> plotArea() const;
    float xForTime (double beats) const;
    float yForPitch (int quarterTone) const;
    void clampView();
    int hitEventAt (float x, float y) const;
    int voiceIndex (int voice) const;
    juce::Rectangle<float> eventRect (const guerrero::MusicalEvent& event) const;
    juce::Colour eventColour (const guerrero::MusicalEvent& event,
                             juce::Colour fallback) const;
    juce::String eventText (const guerrero::MusicalEvent& event) const;
    void computeExtents();
    void timerCallback() override;
    bool findEventAt (juce::Point<float> pos, bool& secondLayer, int& index) const;
    void selectEvent (bool secondLayer, int index, bool toggle = false);
    bool isSelected (bool secondLayer, guerrero::EventId id) const;
    const guerrero::Segmentation* findSelectedSegment() const;
    void beginPinch();
    void updatePinch();

    float staffBandHeight() const;
    float staffLineGap() const;
    float staffBottomLine (int voice) const;
    float staffY (int quarterTone, int voice) const;
    void drawStaff (juce::Graphics& g) const;

    const guerrero::Composition* composition = nullptr;
    const std::vector<guerrero::MusicalEvent>* previewEvents = nullptr;

    bool showPitch = true;
    bool showDynamics = true;
    bool showMaterials = true;
    bool showMeasures = true;
    bool showMasses = true;
    bool showSections = true;
    bool showDensity = false;
    bool showPhrases = true;
    bool showNoteNames = true;
    bool showTechniques = true;
    bool showTuplets = false;
    bool showStaff = false;
    bool showSegments = true;
    bool showSecondLayer = true;

    compositionlab::ScoreColourMode colourMode
        = compositionlab::ScoreColourMode::Material;
    int voiceFilter = -1;
    int hoveredEvent = -1;
    double playhead = -1.0;

    double timeEnd = 4.0;
    int pitchLo = 0;
    int pitchHi = 127;
    std::vector<int> voices;
    std::vector<double> measureStarts;

    // M41: view window and selection.
    double viewTimeZoom = 1.0, viewTimeOffset = 0.0;
    double viewPitchZoom = 1.0, viewPitchOffset = 0.0;
    std::vector<EventRef> selection;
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
    bool longPressEventValid = false;
    bool longPressEventSecond = false;
    guerrero::EventId longPressEventId = 0;
    juce::Point<float> longPressPos;
    double lastTapTime = 0.0;
    juce::Point<float> lastTapPos;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
