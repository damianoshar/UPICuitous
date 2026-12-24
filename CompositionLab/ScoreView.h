#pragma once

// The multi-layer score view: a read-only coded score over one composition.
// Layers are switchable: pitch/staff, dynamics, materials, measures, masses,
// sections, density, phrases, note names, techniques and the tuplet mesh. The
// structural view (pitch off) uses one lane per voice.

#include "ScoreColours.h"
#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <functional>
#include <vector>

class ScoreView : public juce::Component
{
public:
    ScoreView() { setWantsKeyboardFocus (true); }

    void setComposition (const guerrero::Composition* newComposition);

    // A preview (generator or reduction) drawn over the score in a distinct
    // colour. Ownership stays with the caller; nullptr clears it.
    void setPreviewEvents (const std::vector<guerrero::MusicalEvent>* events);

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

    // M41: navigation (zoom/pan) and event selection/delete.
    void resetView();
    void zoomTime (double factor);
    void zoomPitch (double factor);
    void panTime (double fraction);
    void panPitch (double fraction);
    bool hasSelection() const noexcept { return selectedEventId != 0; }
    bool selectedIsSecondLayer() const noexcept { return selectionSecondLayer; }
    guerrero::EventId selectedEvent() const noexcept { return selectedEventId; }
    void clearSelection();

    std::function<void()> onSelectionChanged;
    std::function<void (bool secondLayer, guerrero::EventId id)> onDeleteEvent;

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
    guerrero::EventId selectedEventId = 0;
    bool selectionSecondLayer = false;
    bool panning = false;
    juce::Point<float> panStart;
    double panTimeStart = 0.0, panPitchStart = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
