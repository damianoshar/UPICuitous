#pragma once

//==============================================================================
// R5.1 (the review's R043): the score canvas's render.
//
// ScoreEditor paints the page: the frame, the grid, the sieve zones, the
// arcs, the in-progress stroke, the selection marquee, the playhead, the
// workspace's mark and the hint lines. The review asks for the render to be
// a thing of its own - "Separate ScoreRenderer from ScoreEditor" (R043) -
// so that the drawing can be read and tested on its own, and so that the
// hit testing (R045) and the coordinate mapping (R044) can agree with the
// drawing instead of being one operation with it.
//
// This is that render. It draws what it is handed: a mapper (where the plot
// is, and how the page's time and pitch map onto the screen) and a State
// (the page, the waves, the layers, the flags and the in-progress gesture).
// It owns nothing and it changes nothing: the editor keeps the gesture, the
// selection and the model.
//
// The bodies are the editor's paint(), body for body. The colours, the
// order of the passes (the zones under the grid, the arcs over it, the
// labels above them, the playhead over the labels) and the wording of the
// hint lines do not change by a character; the suite
// (Source/SelfTestScoreRender.cpp) pins the picture.
//
// The mapper is the mapping the editor and the render share, so the drawing
// and the hit testing cannot drift apart. R044 gave the mapping a name and
// a home of its own: Source/ScoreCoordinateMapper.h.
#include <JuceHeader.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "ScoreHitTester.h"

#include "ScoreCoordinateMapper.h"
#include "UpicModel.h"

namespace upic
{
    namespace score_render
    {
        juce::Colour paletteColour (int index);
        juce::Colour arcColour (const Page&, const Arc&, const std::vector<Waveform>*);

        struct ReferenceLayer
        {
            enum class Source { previous, next, page };
            bool onionEnabled = false;
            Source source = Source::previous;
            int pageId = 0;
            float opacity = 0.25f;

            const Page* resolve (const std::vector<Page>& pages, int currentId) const
            {
                if (! onionEnabled || opacity <= 0.0f) return nullptr;
                const auto find = [&] (int id)
                {
                    return std::find_if (pages.begin(), pages.end(), [id] (const Page& page) { return page.id == id; });
                };
                if (source == Source::page)
                {
                    if (pageId == currentId || pageId <= 0) return nullptr;
                    const auto chosen = find (pageId);
                    return chosen != pages.end() ? &*chosen : nullptr;
                }
                const auto current = find (currentId);
                if (current == pages.end()) return nullptr;
                if (source == Source::previous)
                    return current != pages.begin() ? &*std::prev (current) : nullptr;
                const auto next = std::next (current);
                return next != pages.end() ? &*next : nullptr;
            }
        };

        //================ what is drawn ======================================
        // One point of the stroke in progress.
        struct StrokePoint
        {
            juce::Point<float> pos;
            float press = 1.0f;
        };

        // A Guerrero composition event, drawn on the page so the audible
        // event layer is visible. `rest` markers have no pitch.
        struct EventMarker
        {
            double startSec = 0.0;
            double endSec = 0.0;
            double hz = 0.0;
            bool rest = false;
        };

        // The state the render draws. The pointers borrow the editor's data
        // (the page, the waves, the tuning, the selection, the sieve's
        // remainders and the stroke); the render reads them and writes
        // nothing.
        struct State
        {
            score_coordinates::ScoreCoordinateMapper mapper;

            const Page* page = nullptr;
            const Page* onionPage = nullptr;
            float onionOpacity = 0.0f;
            const std::vector<ArcPoint>* pitchTrace = nullptr;
            // W7: the generator sidebar's live preview arcs. They are drawn
            // as a dashed ghost over the page and are never model arcs.
            const std::vector<Arc>* generatorPreviewArcs = nullptr;
            juce::Image underlayImage;
            juce::Rectangle<float> underlayPreview;
            const std::vector<Waveform>* waves = nullptr;
            const Tuning* tuning = nullptr;
            const std::vector<int>* selArcs = nullptr;
            const std::vector<int>* sieveR = nullptr;

            int layer = 0;            // 0 osc / 1 sample / 2 live
            bool showGrid = true;
            // The guide layers: the sieve's allowed pitches and the zones'
            // own time grids. The view can switch them off without touching
            // the page - the sieve and the zones are the piece's.
            bool showGuides = true;
            bool showHints = true;
            bool sieveOn = false;
            int sieveM = 12;
            double timeGrid = 0.0;    // divisions per second (0 = off)
            double stickiness = 1.0;  // 0..1 magnetic strength
            bool recordPressure = false;
            bool showIntensity = false;
            bool workspaceMarked = false;
            juce::String workspaceCaption;
            juce::String toolName;
            bool zoneTool = false;    // the Zone tool has its own hint
            bool polylineTool = false; // the Polyline tool has its own hint
            bool shapeTool = false;    // the Shape tool has its own hint
            bool cutTool = false;      // D3: the Cut tool has its own hint
            bool stampTool = false;    // D5: the Stamp tool has its own hint
            juce::String shapeKind;    // the Shape tool's current kind (the hint)
            double curRef = kDefaultRefFreq;
            int selectedZone = -1;

            // the in-progress gesture
            const std::vector<EventMarker>* eventMarkers = nullptr;
            const std::vector<StrokePoint>* strokePts = nullptr;
            bool hasLineAnchor = false;
            juce::Point<float> lineAnchor;
            const std::vector<juce::Point<float>>* polylinePts = nullptr;
            bool hasPolylineHover = false;
            juce::Point<float> polylineHover;
            // D2: the sampled shape in progress, in screen coordinates.
            const std::vector<juce::Point<float>>* shapePreviewPts = nullptr;
            const std::vector<juce::Point<float>>* shapePoints = nullptr;
            std::optional<juce::Point<float>> shapeDragAnchor;
            // D5: the next stamp copy's outline at the pointer (screen coordinates).
            const std::vector<juce::Point<float>>* stampPreviewPts = nullptr;
            // D6: the Measure tool's overlay - two screen points and the
            // readout label drawn near the second point.
            bool measureTool = false;
            bool measureShown = false;
            bool measureDragging = false;
            juce::Point<float> measureA, measureB;
            juce::String measureLabel;
            juce::Rectangle<float> selectionBox;
            const std::map<int, std::vector<ArcPoint>>* selectionPreview = nullptr;
            const std::set<score_hit_test::PointRef>* selectedPoints = nullptr;
            const std::map<score_hit_test::PointRef, ArcPoint>* pointPreview = nullptr;
            juce::String pointIntensityLabel;
            juce::Point<float> pointIntensityPosition;

            // D7: the geometry snap marker - drawn only while a drawing
            // gesture or the Measure tool has a geometry target in range.
            bool snapMarkerShown = false;
            juce::Point<float> snapMarkerPos;
            juce::String snapMarkerLabel;
            // D4: the symmetry/harmonic ghost copies of the gesture in
            // progress (screen coordinates) and the mirror axis lines.
            const std::vector<std::vector<juce::Point<float>>>* symmetryGhostPts = nullptr;
            bool symmetryShowTimeAxis = false;
            float symmetryTimeAxisX = 0.0f;
            bool symmetryShowPitchAxis = false;
            float symmetryPitchAxisY = 0.0f;
            // D3: the Cut tool's preview - the hit arc, the split time or the
            // trim range, and the endpoints of a join drag.
            int cutArcId = -1;
            bool cutDragging = false;
            double cutTime0 = 0.0;
            double cutTime1 = 0.0;
            bool cutHasJoinFrom = false;
            juce::Point<float> cutJoinFrom;
            bool cutHasJoinTo = false;
            juce::Point<float> cutJoinTo;
            juce::Point<float> lastMouse;
            bool drawingZone = false;
            juce::Rectangle<float> zoneRubberRect;
            bool selectingMarquee = false;
            juce::Rectangle<float> marqueeRect;
            juce::Rectangle<float> scrubGrip;

            // the transport
            bool hasPlayhead = false;
            double playhead = 0.0;
            bool isPlaying = false;
            bool scrubbing = false;
        };

        //================ the render =========================================
        // Draws the page into the graphics.
        void paint (juce::Graphics& g, const State& s);
    }
}
