#pragma once
#include <JuceHeader.h>
#include "UpicModel.h"
#include "ScoreCoordinateMapper.h"
#include "ScoreEditingTool.h"
#include "ScoreGestureTransaction.h"
#include "ScoreHitTester.h"
#include "ScoreRenderer.h"
#include "DrawShapes.h"
#include "SymmetryBrush.h"
#include "StampBrush.h"
#include "MeasureReadout.h"
#include "GeometrySnap.h"
#include <optional>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

// R5.4: the editing tools are the canvas's controllers (the review's R046).
// They are declared here so that the canvas can befriend them; their bodies
// are in Source/ScoreEditingTools.h.
namespace upic
{
    namespace reference_image { struct Cache; }

    namespace score_tools
    {
        class FreehandTool;
        class LineTool;
        class PolylineTool;
        class ShapeTool;
        class SelectTool;
        class EraseTool;
        class ZoneTool;
        class CutTool;
        class StampTool;
        class MeasureTool;
        class PointsTool;
    }

    /** U11: one arc said out loud. The system was built for workshops that
        could not see the screen - blind children worked at CEMAMu with a
        tactile screen and a spoken readout (Médigue :122; Simon-2020 :5-10) -
        and the clone's readouts have so far been numbers in a status line for
        eyes only. The canvas's accessibility description is this sentence, and
        its fields are the columns of upic::arcListing (U12): the paper and the
        voice say the same things about the same arc. */
    inline juce::String arcReading (const upic::Arc& a)
    {
        juce::String s = "Arc " + juce::String (a.id);
        if (! a.points.empty())
        {
            s += ", from " + juce::String (a.points.front().t, 2)
               + " to "    + juce::String (a.points.back().t, 2) + " seconds";
            double lo = a.points.front().freq, hi = lo;
            for (const auto& p : a.points)
            {
                lo = juce::jmin (lo, p.freq);
                hi = juce::jmax (hi, p.freq);
            }
            s += hi - lo < 0.5 ? ", at " + juce::String (lo, 1) + " Hz"
                               : ", " + juce::String (lo, 1) + " to "
                                   + juce::String (hi, 1) + " Hz";
            s += ", " + juce::String ((int) a.points.size()) + " points";
        }
        s += ", envelope " + juce::String (a.envelopeId);
        s += ", " + juce::String (upic::dynamics::reading (a.intensity).c_str());
        s += ", channel " + juce::String (a.channelId);
        if (a.muted) s += ", muted";
        return s;
    }
}

//==============================================================================
// Score page canvas: X = time (0..page.duration), Y = pitch log (20Hz..12kHz).
// Tools: Draw (free), Line, Sine, Select/Move, Erase, Sieve zone.
// Left-drag draws with current waveform/envelope/intensity.
//
// Navigation (UPISketch-style wheel behaviour):
//   Ctrl+wheel  = zoom time around cursor      Alt+wheel = zoom pitch around cursor
//   Shift+wheel = pan time                     Wheel     = pan pitch
//
// Selection/editing: right-click = context menu (Duplicate/Mute/Remagnetize/
// Delete/Select all), Shift-click cycles overlapping gestures, Ctrl+A = select
// all, Ctrl+D = duplicate, Del = delete selection, arrow keys nudge the
// selection (Shift = grid-sized / octave steps).
//
// Magnetic sieves (UPISketch 4.5): global sieve + optional translucent ZONES
// drawn with the Zone tool; inside a zone, points snap to the zone's sieve and
// time grid. A stickiness slider softens every snap (0 = free, 1 = magnetic).
//
// A thin line across the plot centre scrubs the playhead when dragged.
//==============================================================================
class ScoreEditor : public juce::Component, public juce::Timer
{
public:
    enum Tool { Draw = 0, Line, SineStroke, Select, Erase, Zone, Polyline, Shape, Cut, Stamp, Measure, Points };

    ScoreEditor();

    // R5.4: the editing tools are held by pointer, so the destructor is
    // defined in the .cpp (where the tools' bodies are).
    ~ScoreEditor() override;

    // v1.33: dragging a zone - moving it, or resizing it by an edge or a
    // corner. The Zone tool used to let you draw a zone and delete it, but
    // not move it or change it - a zone you drew in the wrong place had to
    // be deleted and drawn again.
    bool draggingZone = false;
    int  zoneHandle = 0;          // 0 = move, 1..4 = an edge, 5..8 = a corner
    int  zoneDragId = -1;
    juce::Point<float> zoneDragStart;
    double zoneDragT0 = 0.0, zoneDragT1 = 0.0, zoneDragF0 = 0.0, zoneDragF1 = 0.0;

    // non-owning bindings (set by MainComponent)
    void bind(upic::Page* p, std::vector<upic::Waveform>* w, double* playhead,
              std::function<void()> changed = nullptr);

    // v1.18: while the transport plays, the audio thread owns the playhead
    // and publishes it through MainComponent - the getter lets the editor
    // draw that value, the seek hook tells the audio thread the playhead
    // moved (scrub). Both optional: without them the bound double is used.
    void setPlayheadSource(std::function<double()> getter, std::function<void(double)> seek);

    // Optional: preview audio while scrubbing (used by MainComponent).
    std::function<void(double)> onScrubPreview;
    std::function<void(double)> onScrubFreezeStart;
    std::function<void()> onScrubFreezeStop;
    std::function<void()> onScrubFreezeCancel;
    std::function<void(double)> onScrubDragRelease;
    // The status timer copies the model under this lock to build the audio
    // snapshot; every mutation done by the editor must hold it too, or the
    // snapshot copy can hit a reallocated vector (crash).
    void setModelLock(juce::CriticalSection* l);

    // v1.19: the scrub line runs across the middle of the canvas, so the
    // target is a narrow band at its TOP - a drawing stroke that starts in
    // the middle of the canvas must not move the playhead. Public so the
    // selftest can check the geometry.
    juce::Rectangle<float> timeStripBounds() const;

    juce::Rectangle<float> scrubTargetRect() const;

    // v1.25: the playhead's top triangle is also a scrub handle, so the
    // playhead can be dragged directly. Public for the selftest.
    juce::Rectangle<float> playheadHandleRect() const;

    void setTool(Tool t);

    Tool getTool() const;

    // D2: the Shape tool's options. They are session state: the popup edits
    // them, the tool reads them, and the piece never carries them.
    void setShapeSettings (const upic::draw_shapes::ShapeSettings& s);
    const upic::draw_shapes::ShapeSettings& getShapeSettings() const { return shapeSettings; }

    // D4: the symmetry and harmonic brush options. They are session state
    // too: the drawing tools read them at commit time, the popup edits them,
    // and the piece never carries them.
    void setSymmetrySettings (const upic::symmetry::SymmetrySettings& s);
    const upic::symmetry::SymmetrySettings& getSymmetrySettings() const { return symmetrySettings; }

    // D5: the stamp and repeat brush options. Session state, never the piece.
    void setStampSettings (const upic::stamp::StampSettings& s);
    const upic::stamp::StampSettings& getStampSettings() const { return stampSettings; }

    void setCurrentVoice(int wid, int eid, float inten,
                         int matMode = 0, int sampleId = 1, double refFreq = upic::kDefaultRefFreq);

    // U10: the dynamic the NEXT stroke is drawn under. The UPIC's label -
    // wave, envelope, dynamic - was chosen before the line existed (Médigue
    // :129, 134), so the name is pending state like the step and the space,
    // and a stroke carries the named level rather than a dial reading.
    // kContinuous leaves the level to the dial.
    void setCurrentDynamic(int index);
    int getCurrentDynamic() const { return curDyn; }

    // U11: what the canvas says about the object under the pointer. Blind
    // workshops ran at CEMAMu on a tactile screen with a spoken readout
    // (Médigue :122; Simon-2020 :5-10); to a screen reader the canvas is
    // otherwise one silent image. mouseMove refreshes the reading and the
    // accessibility handler repeats it, so the voice follows the hand.
    juce::String accessibilityReading() const { return cursorReading; }
    // U11: step the selection by `dir` arcs in start-time order and say the one
    // that lands; false when there is nowhere to go.
    bool stepSelection (int dir);
    int getArcCount() const { return page != nullptr ? (int) page->arcs.size() : 0; }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // v1.32: the discrete frequency space. Like the PM controls it is
    // per-arc, but a new arc must be born with the value currently shown in
    // the toolbar (the same "what you see is what gets drawn" rule).
    void setCurrentStep(int divisions);

    // v1.33: the frequency space a new arc is born in (the UPIC's four
    // tables). Same rule as the step: what you see is what gets drawn.
    void setCurrentSpace(int space);

    int getCurrentSpace() const;

    // The PM controls are per-arc, but a new PM arc must be born with the
    // values currently shown in the toolbar (the same "what you see is what
    // gets drawn" rule as wave / env / intensity / Ref).
    void setCurrentPmVoice(double ratio, double index, int indexEnv,
                           double feedback, int ops);

    // U9g: the bank a new arc is born with. Same rule as the PM voice above: a
    // bank arc drawn while the card shows eight partials must sound eight
    // partials, not the Arc.h default of none - an empty bank is silent, so a
    // stroke that ignored the card would look drawn and play nothing.
    void setCurrentBankVoice(int count, double ratioBase, double rolloff,
                             bool oddOnly, bool normalise);

    // --- selection ---
    // selection is layer-aware: in the live tab only live arcs are selectable
    void setSelectedArc(int id);

    void setSelectedArcs(const std::vector<int>& ids);

    int getSelectedArc() const;

    const std::vector<int>& getSelectedArcs() const;

    void selectAll();

    int getSelectedZone() const;

    // Zone-menu action ids. applyZoneMenu() is the single place that mutates
    // a zone from the menu, so the menu cannot silently do nothing - the
    // selftest drives the same function.
    static constexpr int zoneMenuDelete       = 1;
    static constexpr int zoneMenuDeleteAll    = 2;
    static constexpr int zoneMenuSieveCurrent = 10;
    static constexpr int zoneMenuSieveOff     = 11;
    static constexpr int zoneMenuSievePreset  = 12;  // + preset index
    static constexpr int zoneMenuGridCurrent  = 30;
    static constexpr int zoneMenuGridOff      = 31;
    static constexpr int zoneMenuGridChoice   = 32;  // + index in grid choices
    static constexpr int zoneMenuStickFollow  = 40;
    static constexpr int zoneMenuStickCurrent = 41;
    static constexpr int zoneMenuStickChoice  = 42;  // + index in stick choices

    // WP8: the geometric transforms of the drawn curve. The app fills the
    // menu (so the File menu and the canvas show the same items) and runs
    // the command. The op is the item's number relative to the first id of
    // the menu.
    std::function<void (juce::PopupMenu& m, int firstId)> fillTransformMenu;
    std::function<void (int op)> onTransformCommand;
    // The arc menu's transform entry, and the first id of the transform
    // menu it opens.
    static constexpr int transformMenuItem = 60;
    static constexpr int transformMenuBase = 200;

    // WP9: the Convert As commands. The app fills the menu (so the File menu
    // and the canvas show the same items) and runs the command. The op is
    // the item's number relative to the first id of the menu.
    std::function<void (juce::PopupMenu& m, int firstId)> fillConvertMenu;
    std::function<void (int op)> onConvertCommand;
    // The arc menu's convert entry, and the first id of the convert menu it
    // opens.
    static constexpr int convertMenuItem = 61;
    static constexpr int convertMenuBase = 300;

    // R9.1: the hit tester is the editor's public seam.
    upic::score_hit_test::ScoreHitTester hitTester() const;

    void setSnap(bool s);

    // D7: geometry magnets. Drawing snaps to the existing geometry on the
    // page (arc points and endpoints, guides, playhead, zone borders and
    // page edges) when the snap flag and this view toggle are both on. It is
    // session state, default off, so existing strokes are unchanged.
    void setSnapToGeometry (bool on);

    bool getSnapToGeometry() const;

    void setShowGrid(bool s);
    bool getShowGrid() const;

    // v1.8: one tab strip - each material is a canvas layer (0 osc, 1 sample,
    // 2 live). Same page and timeline as before (time zoom/scroll/playhead
    // are shared, so the tabs stay synchronised), but each tab draws and
    // edits only its own arcs: osc = mode 0, sample = mode 1, live = mode 2.
    // The live layer labels the pitch grid in Hz, osc/sample show note names.
    void setLayer(int m);

    int getLayer() const;

    // v1.7: the instruction lines can be hidden (Hints view toggle)
    void setShowHints(bool on);

    bool getShowHints() const;

    // The guide layers: the sieve's allowed pitches and the zones' own time
    // grids. A view switch takes them down without touching the piece.
    void setShowGuides(bool on);
    void setPitchTracePreview (std::vector<upic::ArcPoint> points);
    // W7: the generator sidebar's live preview arcs. Drawn as a dashed ghost
    // over the page; never part of the page's arcs or the undo history.
    void setGeneratorPreviewArcs (std::vector<upic::Arc> arcs);
    int generatorPreviewArcCount() const { return (int) generatorPreviewArcs.size(); }
    const std::vector<upic::Arc>& generatorPreviewArcsForTest() const
    {
        return generatorPreviewArcs;
    }
    bool commitPitchTrace (std::vector<upic::ArcPoint> points);
    void setReferenceSource (const std::vector<upic::Page>* pages, const upic::score_render::ReferenceLayer* state);
    void refreshUnderlayImage (bool rebind = false);
    bool hasUnderlayImage() const;
    bool setUnderlayFile (const juce::String& path);
    void setUnderlayOpacity (double opacity);
    void setUnderlayLocked (bool locked);
    void fitUnderlay();
    void removeUnderlay();
    void armUnderlayBounds();

    bool getShowGuides() const;

    // v1.1: pen pressure -> per-point intensity multiplier (i, default 1)
    void setShowIntensity (bool on);
    void setLiveAudition (bool on);
    std::function<void (double hz, float intensity)> onDrawingTone;
    void setRecordPressure(bool on);

    // U7: the pen *was* the instrument. The machine's third generation drove
    // everything from a calibrated drawing field - drawing, menus, value entry,
    // the start of playback - and a pen parked on an arc sustained it
    // (McCormack :129-131). JUCE reports a stylus as its own pointer source, so
    // the canvas can tell a pen from a mouse and from a finger and do the two
    // cheap halves of that: hover to hear, and a page that is the whole field.
    enum class PointerKind { mouse, pen, touch };

    // The decision the handlers make, apart from any device: a pen is a pen
    // even when it is also direct, and a finger never outranks a mouse.
    static PointerKind classifyPointer (bool isPenSource, bool isTouchSource);

    // What a hovering pen does at this place: the arc under it, and that arc's
    // own read-out at the pen's time - its pitch as drawn, stepped by the page's
    // grain (U9), and its pressure curve grained and multiplied by its level.
    struct PenHover
    {
        bool sounds = false;
        int arcId = -1;
        double hz = 0.0;
        float level = 0.0f;
    };

    PenHover penHoverAt (juce::Point<float> pos);

    // The behaviour behind the move handler, so it can be driven without a
    // tablet. The pen's tone rides the channel the stroke already uses, so
    // leaving the canvas, losing focus or switching live audition off stops it
    // the same way. Returns whether a tone is sounding afterwards, and never
    // touches the transport.
    bool penHover (PointerKind kind, juce::Point<float> pos);

    // Where a pen press lands: the point itself inside the plot, the nearest
    // point of it when the pen touched in the margin, or the point unchanged
    // when the press is not on this canvas at all.
    juce::Point<float> penLandingFor (juce::Point<float> pos) const;

    void setPenInstrument (bool on);
    bool getPenInstrument() const { return penInstrument; }

    // The pointer this canvas last saw, which is what the reading says.
    PointerKind pointerKind() const { return lastPointer; }

    bool getRecordPressure() const;

    // v1.1: Xenakis sieve quantizer applied at draw time (takes precedence over snap)
    void setSieve(bool on, int m, std::vector<int> remainders);

    bool getSieveOn() const;

    int getSieveM() const;

    const std::vector<int>& getSieveR() const;

    // v1.2: magnetism controls (UPISketch-style)
    void setStickiness(double s);

    double getStickiness() const;

    void setTimeGrid(double div);

    double getTimeGrid() const;

    // M4: the tuning the drawing snaps to. The default (no tuning) is
    // 12-tone equal temperament - the snapping is then exactly what it
    // was before.
    void setTuning (const upic::Tuning& t);

    const upic::Tuning& getTuning() const;

    // --- coordinate mapping (through the view: timeZoom/timeOffset,
    //     freqZoom/freqOffset) ---
    double xToTime(float x) const;

    float timeToX(double t) const;

    // v1.33: the page's ambitus - the interval its vertical axis covers.
    // "The scale of the millimetric surface could be selected, so that the
    // vertical axis could correspond to any interval" (Mache).
    double ambitusLo() const;

    double ambitusHi() const;

    double yToFreq(float y) const;

    float freqToY(double f) const;

    // F4/F6: the view's zoom and scroll state. It is session state (the
    // focus view must not change it, and the piece never carries it).
    double getTimeZoom() const { return timeZoom; }
    double getTimeOffset() const { return timeOffset; }
    double getFreqZoom() const { return freqZoom; }
    double getFreqOffset() const { return freqOffset; }

    // --- F6 (2026-11-17): the view commands and the drawing precision ---
    // The commands work on the same zoom/offset fields the cursor-anchored
    // wheel zoom uses, so the anchoring still works after them.
    void zoomIn();
    void zoomOut();
    void fitPage();       // the whole page, from its start
    void fitSelection();  // the selection fills the view
    void resetZoom();     // back to 1x, the view's centre stays
    void zoomBy (double factor);

    // The Fine drawing mode: the stroke is not simplified, so every
    // sampled point is kept.
    void setFineDrawing (bool on);
    bool getFineDrawing() const { return fineDrawing; }

    // WP9: the workspace's mark. The workspace is not above the canvases
    // (it only arranges them), so the canvas that shows the page the
    // transport plays paints the mark itself.
    void setWorkspaceMarked (bool marked, const juce::String& caption = {});
    bool isWorkspaceMarked() const { return workspaceMarked; }

    // The numeric edit of the selection: it moves the selected arcs the
    // same way a drag does (a time shift and a frequency ratio), so the
    // undo transaction and the model revision see it.
    bool selectionAnchor (double& tSec, double& hz) const;
    bool setSelectionTime (double tSec);
    bool setSelectionFreq (double hz);

    // The live readout: the cursor's position in the editor's own mapping.
    std::function<void(double tSec, double fHz)> onCursorMove;
    // The view changed (the app refreshes its view bar).
    std::function<void()> onViewChanged;

    // --- quantization used by draw/line/remagnetize (zone-aware, sticky) ---
    // D7: `allowGeometry` lets the shared commit path try the geometry
    // magnets first; the two-argument call keeps the original behaviour (and
    // remagnetize never self-snaps to the selected arcs).
    void quantizeXY(double& t, double& f, bool allowGeometry = false) const;

    // --- editing operations (also used by the context menu / shortcuts) ---
    void deleteSelected();

    void duplicateSelected();

    // D3: join the two selected arcs into one, in time order. The later arc
    // is removed and its id does not come back; an odd gap gets one
    // log-interpolated bridge point.
    void joinSelectedArcs();

    void toggleMuteSelected();

    // "Remagnetize" (UPISketch): re-apply the current sieve/zone/grid to all
    // points of the selection (e.g. after changing the sieve).
    void remagnetizeSelected();

    // Arrow-key nudge of the selection: dt seconds (Shift = grid-sized step)
    // and +/-1 semitone via the next magnetically allowed pitch (Shift = octave).
    void nudgeSelected(double dt, int dSemi);

    // Zone tool: create a magnetic region from two corner times/freqs.
    // The zone inherits the current sieve (m/R), time grid and stickiness.
    int addZone(double ta, double tb, double fa, double fb);

    void deleteZone(int id);

    // Time-strip scrub: set the playhead from a canvas x position.
    void scrubTo(float x);

    // v1.29: scrub to an absolute time. The external controller (phone/OSC)
    // uses this too, so it goes through exactly the same seek + preview path.
    void scrubToTime(double t);

    // v1.29: an external controller behaves like a scrub drag. Positions keep
    // arriving while the phone slider moves; MainComponent ends the gesture
    // after a short timeout, so releasing never starts playback.
    void externalScrubStart(double t);

    void externalScrubTo(double t);

    void externalScrubEnd();

    void timerCallback() override;

    //==========================================================================
    void paint(juce::Graphics& g) override;

    void resized() override;

    //==========================================================================
    void mouseDown(const juce::MouseEvent& e) override;

    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent&) override;
    void focusLost (FocusChangeType) override;
    void visibilityChanged() override;

    void mouseUp(const juce::MouseEvent& e) override;

    // F6: the live readout of the cursor's position.
    void mouseMove(const juce::MouseEvent& e) override;

    bool keyPressed(const juce::KeyPress& k) override;

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;

    std::function<void(int)> onSelect;
    std::function<void(bool)> onArcEditingChanged;
    // v1.33.4 (L15, part 2): the undo transaction. The editor tells the app
    // when a change starts - the app keeps the state from before it - and
    // when it is over; the app keeps that state only if something really
    // changed. A pointer drag is one transaction, so a drag is one undo step
    // (the review: "coalesce pointer drags into one undo action").
    std::function<void (const juce::String& what)> onEditStart;
    // Guerrero: regenerate this arc's geometry from its stored recipe.
    std::function<void (int arcId)> onRegenerateGuerrero;
    // Guerrero: open the recipe editor for this arc and regenerate on accept.
    std::function<void (int arcId)> onEditGuerreroRecipe;
    std::function<void()> onEditEnd;
    // R5.5: the gesture's third exit. A gesture that was cancelled (the
    // layer switched under it, a pinch took the pointer over) closes its
    // transaction without keeping it: there is no undo step, and the
    // document ends where it started.
    std::function<void()> onEditCancel;
    // v1.33.4 (L15, part 2): the undo and redo keys (Ctrl+Z / Ctrl+Shift+Z).
    // The editor has the keyboard focus while the user draws, so it hands
    // the keys to the app.
    std::function<void()> onUndo;
    std::function<void()> onRedo;
    // v1.33.4 (M22): a lightweight "the model changed" hook. It is called
    // while a drag edits the model in place, where the full onChange (which
    // refreshes every combo box) would be far too heavy to run on every
    // mouse move. The app uses it to mark the model as changed, so the
    // status timer publishes the new model.
    std::function<void()> onModelEdited;
    // v1.33.4 (H13): a short message for the user - the editor refuses to
    // create something the piece format cannot hold, and says so instead of
    // letting the loader drop it later.
    std::function<void(const juce::String&)> onNotice;
    // sample-duration snapping (granular mode)
    std::map<int,double> sampleDurations;
    bool sampleGranularTab = false;
    void setPlaying(bool p);

    // The Guerrero composition's event layer: drawn over the page as short
    // markers so the notes the event renderer plays are visible. The markers
    // are in score seconds and Hz; a rest has no pitch.
    void setGuerreroEventMarkers (std::vector<upic::score_render::EventMarker> markers);
    int guerreroEventMarkerCountForTest() const { return (int) guerreroEventMarkers.size(); }

private:
    // R5.4: the editing tools are the canvas's controllers - they act on the
    // gesture state below and call the canvas's commands, so they are
    // friends.
    friend class upic::score_tools::FreehandTool;
    friend class upic::score_tools::LineTool;
    friend class upic::score_tools::PolylineTool;
    friend class upic::score_tools::ShapeTool;
    friend class upic::score_tools::SelectTool;
    friend class upic::score_tools::EraseTool;
    friend class upic::score_tools::ZoneTool;
    friend class upic::score_tools::CutTool;
    friend class upic::score_tools::StampTool;
    friend class upic::score_tools::MeasureTool;
    friend class upic::score_tools::PointsTool;

    // The suites drive the canvas through this friend; its definition lives
    // with the tests (Source/SelfTests/ScoreTestAccess.h).
    friend struct ScoreTestAccess;

    upic::Page* page = nullptr;
    std::vector<upic::Waveform>* waves = nullptr;
    double* playheadSec = nullptr;
    std::vector<upic::score_render::EventMarker> guerreroEventMarkers;
    // v1.18: the playhead the audio thread owns is read through the getter;
    // scrubbing goes back through the seek hook.
    std::function<double()> playheadGetter;
    std::function<void(double)> onSeek;

    double playheadNow() const;

    std::function<void()> onChange;
    juce::CriticalSection* modelLock = nullptr;
    juce::CriticalSection dummyLock; // used when no model lock was provided
    Tool tool = Draw;
    int curWave = 0, curEnv = 0;
    float curInten = 0.8f;
    int curDyn = upic::dynamics::kContinuous;   // U10: the pending dynamic name
    juce::String cursorReading;  // U11: the sentence the canvas is told to say
    int curMatMode = 0, curSampleId = 1;
    double curRef = upic::kDefaultRefFreq;
    double curPmRatio = 2.0, curPmIndex = 1.5, curPmFeedback = 0.0;
    int curPmIndexEnv = 0, curPmOps = 2;
    // U9g: the bank the next stroke is drawn with. These mirror the Bank card's
    // own starting values rather than Arc.h's, because the card is what the user
    // sees and an arc born at Arc.h's addCount 0 would be silent.
    int curAddCount = 8;
    double curAddRatioBase = 1.0, curAddRolloff = 0.5;
    bool curAddOddOnly = false, curAddNormalise = true;
    int curStep = 0;             // v1.32: the discrete frequency space (0 = continuum)
    int curSpace = 0;            // v1.33: the frequency space (0..3)
    std::vector<int> selArcs;   // multi-selection (sorted by insertion)
    int lastTouchedArcId = -1;  // D5: the stamp fallback when nothing is selected
    int selectedZone = -1;
    bool snap = true, showGrid = true, isPlaying = false;
    // D7: geometry magnets (session view toggle, default off).
    bool snapToGeometry = false;
    // D7: Shift's 0/45/90 lock on Line/Polyline owns the gesture's exact
    // angle, so geometry snapping is suppressed for that commit.
    bool angleLockedGesture = false;
    int layer = 0;               // v1.8: the tab is the material (0 osc / 1 sample / 2 live / 3 PM / 5 bank)
    bool showHints = true;       // v1.7: instruction lines on/off
    bool showGuides = true;      // the sieve's pitches and the zones' time grids
    double timeZoom = 1.0, timeOffset = 0.0;
    double freqZoom = 1.0, freqOffset = 0.0; // pitch view window in norm space
    bool fineDrawing = false;   // F6: the stroke is not simplified
    // WP9: the workspace's mark on the canvas that shows the page the
    // transport plays.
    bool workspaceMarked = false;
    juce::String workspaceCaption;

    bool drawing = false, movingArc = false;
    bool selectingMarquee = false, marqueeAdditive = false;
    juce::Point<float> marqueeStart, marqueeCur;
    bool drawingZone = false, scrubbing = false, scrubDragged = false, freezeAfterDrag = false;
    double lastDragMs = 0.0;

    // R5.4: the editing tools. The canvas asks the active tool; the tool
    // that began the gesture owns it until the pointer is released.
    std::unique_ptr<upic::score_tools::EditingTool> freehandTool;   // Draw and SineStroke
    std::unique_ptr<upic::score_tools::EditingTool> lineTool;
    std::unique_ptr<upic::score_tools::EditingTool> polylineTool;
    std::unique_ptr<upic::score_tools::EditingTool> shapeTool;
    std::unique_ptr<upic::score_tools::SelectTool> selectTool;
    std::unique_ptr<upic::score_tools::EditingTool> eraseTool;
    std::unique_ptr<upic::score_tools::EditingTool> zoneTool;
    std::unique_ptr<upic::score_tools::EditingTool> cutTool;
    std::unique_ptr<upic::score_tools::StampTool> stampTool;
    std::unique_ptr<upic::score_tools::EditingTool> measureTool;
    std::unique_ptr<upic::score_tools::PointsTool> pointsTool;
    upic::score_tools::EditingTool* gestureTool = nullptr;

    // D3: the Cut tool's preview state, read by the renderer.
    int cutArcId = -1;
    bool cutDragging = false;
    double cutTime0 = 0.0, cutTime1 = 0.0;
    bool cutHasJoinFrom = false;
    juce::Point<float> cutJoinFrom;
    bool cutHasJoinTo = false;
    juce::Point<float> cutJoinTo;

    // R5.5: the gesture's transaction. The canvas opens it when a gesture
    // begins and closes it when the gesture ends - by committing it (the
    // gesture produced a command) or by cancelling it (it did not).
    upic::score_gesture::GestureTransaction gestureTransaction;

    upic::score_tools::EditingTool* activeTool() const;
    upic::score_tools::PointerInput pointerInput (const juce::MouseEvent& e) const;

    // The right button's command: the arc's context menu. Every tool but
    // the Zone tool opens it (the Zone tool has its own menu).
    void beginArcMenu (juce::Point<float> pos);
    // The stroke in progress. The point is the render's type too (the render
    // draws the stroke), so it lives in the renderer's header.
    using StrokePt = upic::score_render::StrokePoint;
    std::vector<StrokePt> strokePts;
    std::optional<juce::Point<float>> lineAnchor;
    // D1: the polyline in progress - the vertices placed so far and the
    // pointer's rubber-band position. Non-empty vertices = a gesture is open.
    std::vector<juce::Point<float>> polylinePts;
    std::optional<juce::Point<float>> polylineHover;

    // D2: the Shape tool's gesture. `shapePts` are the placed points of a
    // three-point shape; `shapeAnchor` is the press of a drag shape; and
    // `shapePreviewPts` is the sampled curve in screen coordinates, which
    // the renderer draws while the gesture is still open.
    std::vector<juce::Point<float>> shapePts;
    std::optional<juce::Point<float>> shapeAnchor;
    std::optional<juce::Point<float>> shapeHover;
    std::vector<juce::Point<float>> shapePreviewPts;
    upic::draw_shapes::ShapeSettings shapeSettings;

    // D4: the symmetry and harmonic brush. `symmetryGhostPts` is the picture
    // of the copies the open gesture would add, in screen coordinates (the
    // renderer draws it; the model is not touched). The axis flags say
    // whether the renderer draws the mirror lines and where.
    upic::symmetry::SymmetrySettings symmetrySettings;
    std::vector<std::vector<juce::Point<float>>> symmetryGhostPts;
    bool symmetryShowTimeAxis = false, symmetryShowPitchAxis = false;
    float symmetryTimeAxisX = 0.0f, symmetryPitchAxisY = 0.0f;

    // D5: the stamp and repeat brush. `stampPreviewPts` is the outline of the
    // next copy at the pointer, in screen coordinates; the preview never
    // touches the model.
    upic::stamp::StampSettings stampSettings;
    bool stampPreviewShown = false;
    std::optional<juce::Point<float>> stampPreviewPos;
    double stampPreviewBasePitch = 0.0;
    std::vector<juce::Point<float>> stampPreviewPts;

    // D6: the Measure tool's overlay. Two screen points; the readout is
    // computed from them with the canvas's coordinate mapper and drawn by
    // the renderer. View-only: no arc, selection, undo step or revision.
    bool measureShown = false;
    bool measureDragging = false;
    juce::Point<float> measureA, measureB;
    // D7: which geometry target each measured endpoint snapped to.
    upic::geom_snap::Kind measureSnapA = upic::geom_snap::Kind::none;
    upic::geom_snap::Kind measureSnapB = upic::geom_snap::Kind::none;

    // D7: the geometry snap marker. View-only transient state: shown while a
    // drawing gesture or the Measure overlay has a geometry target in range.
    bool snapMarkerShown = false;
    juce::Point<float> snapMarkerPos;
    juce::String snapMarkerLabel;

    juce::Point<float> lastMouse, moveStartPos, zoneStart, zoneCur;
    std::map<int, std::vector<upic::ArcPoint>> moveStartMap;

    // --- multi-touch view gesture (pinch = zoom, 2-finger drag = pan) ---
    struct TouchPt { int id; juce::Point<float> pos; };
    std::vector<TouchPt> touches;
    bool pinchMode = false;
    bool touchSeen = false;              // a touch pointer has used this editor
    juce::Point<float> pinchCentroid0, touchDownPos;
    float pinchDist0 = 1.0f;
    double pinchTime0 = 0.0, pinchNorm0 = 0.0;
    double pinchTimeZoom0 = 1.0, pinchFreqZoom0 = 1.0;
    unsigned int touchDownMs = 0;

    bool recordPressure = false;
    bool sieveOn = false;
    int sieveM = 12;
    std::vector<int> sieveR { 0 };
    double stickiness = 1.0; // 0..1 magnetic strength
    double timeGrid = 0.0;   // divisions per second, 0 = off
    // M4: the tuning the drawing snaps to (12-TET by default).
    upic::Tuning tuning;
    static constexpr double kSimplifyEps = 0.006; // RDP tolerance (normalized box)
    // F6: the tolerance never falls below this (a stroke always keeps a
    // reasonable shape, however far the view is zoomed in).
    static constexpr double kMinSimplifyEps = 0.0004;

    // pen pressure of an event -> intensity multiplier (1 = no pressure info)
    static float pressureOf(const juce::MouseEvent& e);

    float curPress(const juce::MouseEvent& e) const;

    juce::Rectangle<float> plotArea() const;

    // D1: clamp a screen position to the plot (polyline vertices and hover).
    juce::Point<float> clampToPlot (juce::Point<float> p) const;

    // D1: the multi-click polyline's state and exits. The tool places the
    // vertices; the canvas owns the gesture transaction and the commit.
    bool polylineInProgress() const;
    bool commitPolyline (const std::vector<juce::Point<float>>& pts);
    bool finishPolyline();
    void cancelPolyline();
    bool removeLastPolylineVertex();

    // D2: the Shape tool's state and exits. The geometry lives in screen
    // coordinates; the samplers turn it into the page's time and pitch.
    bool shapeInProgress() const;
    bool shapeIsThreePoint() const;
    bool shapeIsGenerator() const;
    juce::String shapeGestureLabel() const;
    juce::String shapeShortNotice() const;
    upic::draw_shapes::SampleOptions shapeSampleOptions() const;
    upic::draw_shapes::Point shapeNorm (juce::Point<float> p) const;
    juce::Point<float> shapeScreen (upic::draw_shapes::Point p) const;
    std::vector<upic::ArcPoint> sampleShapeGesture (juce::Point<float> a,
                                                    std::optional<juce::Point<float>> b,
                                                    std::optional<juce::Point<float>> c) const;
    void updateShapePreview();
    bool finishShape();
    bool commitShapeDrag (juce::Point<float> a, juce::Point<float> b);
    void cancelShape();
    bool removeLastShapePoint();

    // D4: the symmetry and harmonic brush helpers. `gestureLabel` names the
    // gesture's undo step: the base when the brush is off, "Draw with
    // symmetry" when a mirror is on, "Draw with harmonics" when only the
    // interval copies are on.
    bool symmetryActive() const;
    juce::String gestureLabel (const juce::String& base) const;
    upic::symmetry::Axis resolveSymmetryAxis() const;
    bool symmetryGesturePoints (std::vector<upic::ArcPoint>& out) const;
    void buildSymmetryPreview();

    // D5: the stamp and repeat brush helpers. The source is the first selected
    // arc, else `lastTouchedArcId`; copies clone the source and receive fresh
    // ids from `page->nextArcId`.
    int pickStampArcId() const;
    void touchArc (int id);
    std::vector<upic::ArcPoint> stampCopyPointsFor (const upic::Arc& source,
                                                    double pointerTime,
                                                    double pointerFreq) const;
    bool appendStampCopy (const upic::Arc& source,
                          std::vector<upic::ArcPoint> points,
                          int& newId);
    void buildStampPreview();

    // D6: the Measure tool's readout and clear. The overlay is transient
    // view state; clearing it touches neither the page nor the transaction.
    upic::measure::Readout measureReadout() const;
    juce::String measureReadoutText() const;
    void clearMeasure();

    // D7: geometry magnets. Build the candidate targets from the page and
    // snap a page-space point to the best target within the screen-space
    // radius; stickiness softens the result. The marker helpers are
    // view-only and never touch the page or the transaction.
    upic::geom_snap::Scale geometrySnapScale() const;
    void buildGeometryTargets (std::vector<upic::geom_snap::Target>& out) const;
    double geometryStickinessAt (double t, double f) const;
    bool geometrySnapWithTargets (const std::vector<upic::geom_snap::Target>& targets,
                                  double& t, double& f,
                                  upic::geom_snap::Result* result = nullptr) const;
    bool geometrySnapPoint (double& t, double& f,
                            upic::geom_snap::Result* result = nullptr) const;
    juce::Point<float> snapMeasurePoint (juce::Point<float> p,
                                         upic::geom_snap::Kind& kind) const;
    void showGeometrySnapMarker (const upic::geom_snap::Result& result,
                                 double t, double f);
    void updateGeometrySnapHover (const juce::Point<float>& pointer);
    void updateMeasureSnapMarker();
    void clearGeometrySnapMarker();

    // D3: the Cut tool's model commands. Each validates first, refuses with
    // a notice (and changes nothing) or mutates in one labelled undo step.
    bool splitArcAt (int id, double t);
    bool trimArc (int id, double t0, double t1);
    bool joinArcs (int idA, int idB);

    // The mapper the renderer draws with: the plot's rectangle and the
    // mapping between the page's time/pitch and the screen. The editor and
    // the render share it, so the drawing and the hit testing agree.
    upic::score_coordinates::ScoreCoordinateMapper coordinateMapper() const;

    juce::Rectangle<float> timeStripRect() const;

    // The scrub target is the TOP of the line. It runs across the middle of
    // the canvas (the pitch-centre line), so a drawing stroke that starts
    // there used to scrub instead of draw - and the grab band reached 10 dp
    // beyond the strip, straight into the drawing area. The target is now a
    // narrow band at the top of the line and it never leaves it, so the
    // canvas stays free for drawing.
    juce::Rectangle<float> timeStripHitRect() const;

    //==========================================================================
    // the gesture's transaction (R5.5)
    //
    // Every model command the canvas makes goes through these three doors:
    // the gesture opens a transaction, and it ends in exactly one of two
    // ways - a command (commit: one labelled undo step) or nothing (cancel:
    // no step, and the document ends where it started). The lifecycle itself
    // is in Source/ScoreGestureTransaction.h; the doors are the canvas's
    // hooks, which the app fills in.
    void beginGesture (const juce::String& label);
    void commitGesture();
    void cancelGesture();

    //==========================================================================
    // multi-touch helpers
    void upsertTouch(const juce::MouseEvent& e);

    void removeTouch(int id);

    juce::Point<float> touchCentroid() const;

    float touchSpread() const;

    // A 2nd finger cancels whatever the 1st was doing (no half-drawn arcs),
    // then the pair becomes a view gesture: pinch = zoom (anchored at the
    // original centroid), centroid drag = pan. Mirrors the wheel bindings.
    void cancelInteraction();
    void updateDrawingTone (const juce::MouseEvent&, bool dragging);
    void stopDrawingTone();
    bool showIntensity = false;
    bool liveAudition = false;
    bool drawingToneActive = false;
    bool drawingToneCancelled = false;
    double drawingToneUpdateMs = 0.0;
    bool penInstrument = true;        // U7: the pen draws, hovers and lands
    PointerKind lastPointer { PointerKind::mouse };
    int penToneArcId = -1;            // the arc a parked pen is sustaining
    bool commitUnderlay (std::optional<upic::Underlay> underlay, const juce::String& label);
    void cancelUnderlayBounds();
    void finishUnderlayBounds (juce::Point<float> end);
    std::vector<upic::ArcPoint> pitchTracePreview;
    std::vector<upic::Arc> generatorPreviewArcs;
    const std::vector<upic::Page>* referencePages = nullptr;
    const upic::score_render::ReferenceLayer* referenceLayer = nullptr;
    std::unique_ptr<upic::reference_image::Cache> underlayCache;
    bool underlayBoundsArmed = false;
    std::optional<juce::Point<float>> underlayStart;
    juce::Rectangle<float> underlayPreview;

    void beginPinch();

    void updatePinch();

    // long-press menu: arc menu on an arc, zone menu inside a zone,
    // otherwise the page-level "select all" menu
    void showTouchMenu(juce::Point<float> pos);

    juce::Rectangle<float> zoneScreenRect() const;

    juce::Rectangle<float> zoneRect(const upic::SieveZone& z) const;

    juce::String toolName() const;

    bool arcInLayer(const upic::Arc& a) const;

    bool arcInLayer(int id) const;

    bool isSel(int id) const;

    juce::Rectangle<float> marqueeRect() const;

    int curMode() const;

    upic::Arc* findArc(int id);

    // v1.33: the zone by id.
    upic::SieveZone* findZone (int id);

    // v1.33: start a zone drag - the zone under the pointer is moved (or
    // resized by the edge or corner under the pointer).
    void beginZoneDrag (juce::Point<float> pos);

    // v1.33: the drag itself.
    void dragZoneTo (juce::Point<float> pos);

    void showArcMenu(int id);
    bool setSelectedInterpolation (int mode);
    using BeautifyRanges = std::map<int, std::pair<int, int>>;
    static void addBeautifyMenu (juce::PopupMenu&, bool enabled);
    bool applyBeautify (int command, const BeautifyRanges* ranges = nullptr);
    bool layoutShortcut (const juce::KeyPress&);
    void layoutArcs (upic::arc_layout::Command);
    void showArrayDialog();
    void showHarmonicsDialog();
    bool generateHarmonics (int highest, bool includeFundamental, const juce::String& name);
    void arrayArcs (int totalCount, double seconds, double semitones);
    upic::ArcRefs layoutSelection();
    unsigned layoutContext = 0;

    // Zone-menu action ids are declared with the public test hooks above.

    static juce::String remaindersText (const std::vector<int>& r);

    void showZoneMenu(int id);

    void applyZoneMenu (int id, int action);

    // Active pitch magnet at (t, f): zone > sieve > chromatic snap.
    // Returns false when pitch is free (no snap / inert sieve).
    bool pitchMagnet(int& m, std::vector<int>& R, double t, double f) const;

    // Next magnetically allowed pitch strictly above (dir>0) or below (dir<0)
    // the current one — so arrow steps always land ON the sieve.
    // v1.33: the steps stay inside the page's ambitus, like the drawing.
    double nextAllowedPitch(double f, int dir, double t) const;

    double nudgePitch(double t, double f, int dSemi) const;

    // v1.33.4 (L12): the page's time resolution. The minimum spacing between
    // two points of a stroke used to be a fixed 15 ms (and a line 50 ms), so
    // on a micro-time page (the shortest page the app allows is 5 ms) a
    // stroke kept a single point and the arc was dropped. The thresholds
    // scale with the page: a long page keeps the old values, a short one
    // gets a finer resolution. The stroke sampler (3 px) already bounds the
    // point count, and the piece format caps the points per arc anyway.
    double pageTimeResolution() const;

    double minPointSpacingSec() const;

    double minLineLengthSec() const;

    // v1.33: the quantisers, applied to a finished stroke or a finished line.
    //
    // The sieve (and the chromatic snap, and a zone's own sieve) quantise
    // the drawn curve into STEPS. The UPIC's pen stayed at the grid pitch
    // and jumped at the corner, so the drawing - and the sound - were a
    // staircase. Here the points became the snapped pitches joined by
    // straight ramps, which is "just lines connected to each other", not
    // stairs. The points are now the step corners: the pitch HOLDS until
    // the next step, and the jump is two points at the same time (the
    // engine's segment search reads a zero-width segment as the jump).
    //
    // The time grid quantises the times, and it can pull a later point in
    // front of an earlier one: the points have to be re-sorted, and the
    // ones that landed on the same time merged, or the engine's segment
    // search (which assumes they are sorted) reads the wrong segment and
    // the curve comes out distorted.
    void quantiseArcPoints (upic::Arc& a, const std::vector<bool>& magnetised);

    // Was the pitch at (t, f) pulled toward a magnet? (The sieve, a zone's
    // sieve, or the chromatic snap.) Asked BEFORE the quantisation, at the
    // drawn position.
    bool pitchMagnetAt (double t, double f) const;

    // D1: the one commit path for sampled curves. `points` are in page
    // coordinates; the helper checks the arc cap, applies the current
    // material defaults, sorts/clamps/spaces the points, simplifies only
    // when asked (freehand), thins to kMaxPointsPerArc, applies the sine
    // overlay when asked, runs the magnets/quantisation and pushes the arc.
    // `noun` names the curve in the thinning notice ("stroke", "polyline").
    upic::Arc makeDefaultArc() const;
    void quantiseArcWithMagnets (upic::Arc& a);
    bool commitCurve (std::vector<upic::ArcPoint> points,
                      const juce::String& noun,
                      const juce::String& shortNotice,
                      bool simplify,
                      bool sineOverlay = false);

    bool commitStroke();

    bool commitLine(juce::Point<float> p0, juce::Point<float> p1, float press = 1.0f);

    void notify();

    // v1.33.4 (H13): tell the user why an edit was refused.
    void notice (const juce::String& m);

    // v1.33.4 (H13): the page's arc count is capped by the piece format
    // (kMaxArcsPerPage). The editor refuses the arc that does not fit, so
    // the app never writes a piece it cannot read back.
    bool atArcLimit() const;

    bool atZoneLimit() const;

};
