#include "ExactValue.h"
#include "ScoreEditor.h"

#include <cstdlib>
#include <algorithm>

// R5.4: the editing tools - the canvas's controllers. Their bodies are in
// the header, and the header needs the canvas's own definition.
#include "ScoreEditingTools.h"
#include "MaterialInspector.h"   // U9g: the layer IS the material, so the gap at 4 is the edge's rule
#include "AdditiveVoice.h"       // U9g: the bank a stroke is born inside the voice's own domains
#include "FreqSpace.h"      // U7: the hovering pen says the pitch the grain reads
#include "ReferenceImage.h"
#include "CurveBeautify.h"

//==============================================================================
// The ScoreEditor implementation. It used to live inside the class in the
// header; moving it here keeps the header (and every translation unit that
// includes MainComponent.h) from parsing the editor's bodies.
//==============================================================================

ScoreEditor::ScoreEditor()
{
        setWantsKeyboardFocus(true);

        // R5.4: the canvas's tools - one per drawing mode.
        freehandTool = std::make_unique<upic::score_tools::FreehandTool> (*this);
        lineTool     = std::make_unique<upic::score_tools::LineTool> (*this);
        polylineTool = std::make_unique<upic::score_tools::PolylineTool> (*this);
        shapeTool    = std::make_unique<upic::score_tools::ShapeTool> (*this);
        selectTool   = std::make_unique<upic::score_tools::SelectTool> (*this);
        eraseTool    = std::make_unique<upic::score_tools::EraseTool> (*this);
        zoneTool     = std::make_unique<upic::score_tools::ZoneTool> (*this);
        cutTool      = std::make_unique<upic::score_tools::CutTool> (*this);
        stampTool    = std::make_unique<upic::score_tools::StampTool> (*this);
        measureTool  = std::make_unique<upic::score_tools::MeasureTool> (*this);

        pointsTool   = std::make_unique<upic::score_tools::PointsTool> (*this);

        // R5.5: the gesture's transaction. The doors reach the app's hooks
        // when the gesture needs them (the app fills them in after the
        // canvas is built), so the lambdas read them at the time of the call.
        gestureTransaction.setDoors (
            [this] (const juce::String& label) { if (onEditStart) onEditStart (label); },
            [this] { if (onEditEnd) onEditEnd(); },
            [this] { if (onEditCancel) onEditCancel(); });
}

ScoreEditor::~ScoreEditor() = default;

void ScoreEditor::beginGesture (const juce::String& label)
{
        gestureTransaction.begin (label);
}

void ScoreEditor::commitGesture()
{
        gestureTransaction.commit();
}

void ScoreEditor::cancelGesture()
{
        gestureTransaction.cancel();
}

upic::score_tools::EditingTool* ScoreEditor::activeTool() const
{
        switch (tool)
        {
            case Draw: case SineStroke: return freehandTool.get();
            case Line:                   return lineTool.get();
            case Polyline:               return polylineTool.get();
            case Shape:                  return shapeTool.get();
            case Select:                 return selectTool.get();
            case Erase:                  return eraseTool.get();
            case Zone:                   return zoneTool.get();
            case Cut:                    return cutTool.get();
            case Stamp:                  return stampTool.get();
            case Measure:                return measureTool.get();
            case Points:                 return pointsTool.get();
        }
        return nullptr;
}

upic::score_tools::PointerInput ScoreEditor::pointerInput (const juce::MouseEvent& e) const
{
        upic::score_tools::PointerInput in;
        in.isPen          = e.source.isPen();
        // U7: the tablet's field *is* the page, so every point of a pen gesture
        // is on the page - a stroke that runs into the margin keeps drawing at
        // the edge instead of dropping samples, which is what makes the pen
        // usable as the sole controller. A mouse and a finger keep their edges.
        const auto where = in.isPen ? penLandingFor (e.position) : (juce::Point<float>) e.position;
        in.position     = where;
        in.downPosition = in.isPen ? penLandingFor (e.getMouseDownPosition().toFloat())
                                   : e.getMouseDownPosition().toFloat();
        in.pressure     = curPress (e);
        in.mods         = e.mods;
        in.pointerId    = e.source.getIndex();
        in.isTouch      = e.source.isTouch();
        in.clickCount   = e.getNumberOfClicks();
        return in;
}

// U7: the pen as instrument. Three functions hold the behaviour, and none of
// them needs a tablet: what the pointer is, what hovering does, and where a
// press lands.
ScoreEditor::PointerKind ScoreEditor::classifyPointer (bool isPenSource, bool isTouchSource)
{
        if (isPenSource) return PointerKind::pen;
        if (isTouchSource) return PointerKind::touch;
        return PointerKind::mouse;
}

juce::Point<float> ScoreEditor::penLandingFor (juce::Point<float> pos) const
{
        if (! getLocalBounds().toFloat().contains (pos)) return pos;
        return clampToPlot (pos);
}

ScoreEditor::PenHover ScoreEditor::penHoverAt (juce::Point<float> pos)
{
        PenHover r;
        if (page == nullptr || ! plotArea().contains (pos)) return r;

        const double t = xToTime (pos.x);
        const int grain = page->pitchGrain;
        const int levels = page->ampGrain;

        // Everything read from the model is read inside the lock, so the
        // hovering pen cannot be handed an arc the audio thread is editing.
        {
            const juce::ScopedLock sl (modelLock != nullptr ? *modelLock : dummyLock);
            const auto hits = hitTester().arcsNear (pos);
            if (hits.empty()) return r;
            for (const auto& a : page->arcs)
            {
                if (a.id != hits.front ()) continue;

                // The pen sounds the *arc*, not the row it happens to be over:
                // a hovering stylus sustains the curve it is on, so its pitch is
                // the arc's own read-out at the pen's time (Arc::freqAt, which
                // walks log2 pitch like the engine does). The page's grain steps
                // it before anything hears it (U9), and the level is the arc's
                // pressure curve, grained, with the arc's own level multiplied in
                // - the order UpicEngine uses, so the hover and the playback
                // agree to the cent and the decibel.
                double hz = a.freqAt (t);
                if (grain > 0)
                    hz = upic::applyTemperament (hz, grain, upic::kDefaultRefFreq);

                float level = a.intensityAt (t);
                if (levels > 0)
                    level = upic::applyAmplitudeGrain (level, levels);
                level *= a.intensity;

                r.sounds = true;
                r.arcId = a.id;
                r.hz = hz;
                r.level = level;
                break;
            }
        }
        return r;
}

bool ScoreEditor::penHover (PointerKind kind, juce::Point<float> pos)
{
        if (kind != PointerKind::pen || ! penInstrument) return false;

        const auto hov = penHoverAt (pos);
        if (! hov.sounds || ! liveAudition || onDrawingTone == nullptr)
        {
            penToneArcId = -1;
            stopDrawingTone();
            return false;
        }

        // One tone, the same channel the stroke uses, and the stroke's own
        // throttle: moving along the arc must not re-attack every pixel.
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (drawingToneActive && penToneArcId == hov.arcId
            && now - drawingToneUpdateMs < 8.0) return true;
        penToneArcId = hov.arcId;
        drawingToneUpdateMs = now;
        drawingToneActive = true;
        onDrawingTone (hov.hz, hov.level);
        return true;
}

void ScoreEditor::setPenInstrument (bool on)
{
        penInstrument = on;
        if (! on)
        {
            penToneArcId = -1;
            stopDrawingTone();
        }
}

void ScoreEditor::bind(upic::Page* p, std::vector<upic::Waveform>* w, double* playhead, std::function<void()> changed)
{
        stopDrawingTone();
        cancelUnderlayBounds();
        ++layoutContext;
        if (selectTool->cancelBoxDrag() && gestureTool == selectTool.get()) gestureTool = nullptr;
        pointsTool->reset();
        if (gestureTool == pointsTool.get()) gestureTool = nullptr;
        page = p; waves = w; playheadSec = playhead; onChange = changed;
        refreshUnderlayImage (true);
        // page-local selection must not leak across pages (zone ids are
        // page-local; arc ids repeat between pages)
        selectedZone = -1;
        selArcs.clear();
        lastTouchedArcId = -1;
        if (polylineInProgress()) cancelPolyline();
        if (shapeInProgress()) cancelShape();
        if (cutTool) cutTool->cancel();
        if (stampTool) stampTool->cancel();
        if (measureTool) measureTool->cancel();
        clearGeometrySnapMarker();
        angleLockedGesture = false;
        drawingZone = false; movingArc = false; scrubbing = false;
        draggingZone = false; zoneHandle = 0; zoneDragId = -1;
        repaint();
    }

void ScoreEditor::setWorkspaceMarked (bool marked, const juce::String& caption)
{
    if (workspaceMarked == marked && workspaceCaption == caption) return;
    workspaceMarked = marked;
    workspaceCaption = caption;
    repaint();
}

void ScoreEditor::setPlayheadSource(std::function<double()> getter, std::function<void(double)> seek)
{ playheadGetter = std::move(getter); onSeek = std::move(seek); }

void ScoreEditor::setGeneratorPreviewArcs (std::vector<upic::Arc> arcs)
{
    generatorPreviewArcs = std::move (arcs);
    repaint();
}

void ScoreEditor::setModelLock(juce::CriticalSection* l)
{ modelLock = l; }

juce::Rectangle<float> ScoreEditor::timeStripBounds() const
{ return timeStripRect(); }

juce::Rectangle<float> ScoreEditor::scrubTargetRect() const
{ return timeStripHitRect(); }

juce::Rectangle<float> ScoreEditor::playheadHandleRect() const
{
        auto r = plotArea();
        const float x = timeToX(playheadNow());
        const float w = touchSeen ? 32.0f : 24.0f;
        const float h = touchSeen ? 24.0f : 16.0f;
        return { x - w * 0.5f, r.getY(), w, h };
    }

void ScoreEditor::setTool(Tool t)
{
        if (t != tool)
        {
            stopDrawingTone();
            ++layoutContext;
            if (selectTool->cancelBoxDrag() && gestureTool == selectTool.get()) gestureTool = nullptr;
        }
        if (t != tool && polylineInProgress()) cancelPolyline();
        if (t != tool && shapeInProgress()) cancelShape();
        if (t != tool && cutTool) cutTool->cancel();
        if (t != tool && stampTool) stampTool->cancel();
        if (t != tool && measureTool) measureTool->cancel();
        if (t != tool && tool == Points)
        {
            pointsTool->reset();
            if (gestureTool == pointsTool.get()) gestureTool = nullptr;
        }
        if (t != tool) { clearGeometrySnapMarker(); angleLockedGesture = false; }
        tool = t; if (t != Zone) selectedZone = -1; repaint();
}

ScoreEditor::Tool ScoreEditor::getTool() const
{ return tool; }

void ScoreEditor::setShapeSettings (const upic::draw_shapes::ShapeSettings& s)
{
        using Kind = upic::draw_shapes::Kind;
        shapeSettings = s;
        shapeSettings.kind = (Kind) juce::jlimit (0, (int) Kind::count - 1, (int) s.kind);
        shapeSettings.cycles = juce::jlimit (1.0, 32.0, s.cycles);
        shapeSettings.phase = juce::jlimit (0.0, 1.0, s.phase);
        shapeSettings.seed = juce::jlimit (1, 1000000000, s.seed);
        shapeSettings.walkStep = juce::jlimit (0.01, 1.0, s.walkStep);
        shapeSettings.direction = juce::jlimit (-1, 1, s.direction);
        if (shapeInProgress()) updateShapePreview();
        repaint();
    }

void ScoreEditor::setSymmetrySettings (const upic::symmetry::SymmetrySettings& s)
{
        symmetrySettings = s;
        symmetrySettings.mode = (upic::symmetry::Mode) juce::jlimit (
            0, (int) upic::symmetry::Mode::count - 1, (int) s.mode);
        symmetrySettings.axisTime = juce::jlimit (0.0, 1.0, s.axisTime);
        symmetrySettings.axisPitch = juce::jlimit (0.0, 1.0, s.axisPitch);
        symmetrySettings.intervals = upic::symmetry::normaliseIntervals (s.intervals);
        repaint();
    }

void ScoreEditor::setStampSettings (const upic::stamp::StampSettings& s)
{
        stampSettings = upic::stamp::normalise (s);
        repaint();
    }

bool ScoreEditor::symmetryActive() const
{
        return upic::symmetry::isActive (symmetrySettings);
    }

juce::String ScoreEditor::gestureLabel (const juce::String& base) const
{
        if (! symmetryActive()) return base;
        if (symmetrySettings.mode != upic::symmetry::Mode::Off)
            return "Draw with symmetry";
        return "Draw with harmonics";
    }

upic::symmetry::Axis ScoreEditor::resolveSymmetryAxis() const
{
        if (page == nullptr) return {};
        return upic::symmetry::resolveAxis (symmetrySettings, page->durationSec,
                                            page->pitchLo, page->pitchHi);
    }

void ScoreEditor::setCurrentVoice(int wid, int eid, float inten, int matMode, int sampleId, double refFreq)
{ curWave = wid; curEnv = eid; curInten = inten;
      // U10: a level that is one of the named dynamics is a label; a dial
      // reading between them is not, and stays unnamed.
      curDyn = upic::dynamics::indexOf (inten);
      const bool refChanged = (! upic::exactlyEqual (curRef, refFreq));
      curMatMode = matMode; curSampleId = sampleId; curRef = refFreq;
      // the Sample and Live grids are both Ref-relative ratio grids
      if (refChanged && (layer == 1 || layer == 2)) repaint(); }

void ScoreEditor::setCurrentDynamic(int index)
{
    curDyn = (index >= 0 && index < upic::dynamics::count())
                 ? index : upic::dynamics::kContinuous;
    if (curDyn != upic::dynamics::kContinuous)
        curInten = (float) upic::dynamics::level (curDyn);
}

void ScoreEditor::setCurrentStep(int divisions)
{ curStep = juce::jlimit(0, 99, divisions); }

void ScoreEditor::setCurrentSpace(int space)
{ curSpace = juce::jlimit(0, 3, space); }

int ScoreEditor::getCurrentSpace() const
{ return curSpace; }

void ScoreEditor::setCurrentPmVoice(double ratio, double index, int indexEnv, double feedback, int ops)
{
        curPmRatio = juce::jlimit(0.1, 32.0, ratio);
        curPmIndex = juce::jlimit(0.0, 20.0, index);
        curPmIndexEnv = juce::jmax(0, indexEnv);
        curPmFeedback = juce::jlimit(0.0, 1.0, feedback);
        curPmOps = (ops == 4 ? 4 : 2);
    }

void ScoreEditor::setCurrentBankVoice(int count, double ratioBase, double rolloff,
                                      bool oddOnly, bool normalise)
{
        // The voice's own domains (Source/AdditiveVoice.h), so the bank a stroke
        // is born with is one the engine can actually be handed.
        curAddCount = juce::jlimit(1, upic::additive::kMaxPartials, count);
        curAddRatioBase = juce::jlimit(upic::additive::kRatioMin, upic::additive::kRatioMax, ratioBase);
        curAddRolloff = juce::jlimit(upic::additive::kRolloffMin, upic::additive::kRolloffMax, rolloff);
        curAddOddOnly = oddOnly;
        curAddNormalise = normalise;
    }

void ScoreEditor::setSelectedArc(int id)
{
        selArcs.clear();
        if (arcInLayer(id)) { selArcs.push_back(id); touchArc(id); }
        repaint();
    }

void ScoreEditor::setSelectedArcs(const std::vector<int>& ids)
{
        selArcs.clear();
        int last = -1;
        for (int id : ids) if (arcInLayer(id)) { selArcs.push_back(id); last = id; }
        if (last >= 0) touchArc(last);
        repaint();
    }

void ScoreEditor::touchArc (int id)
{
        if (page != nullptr && id >= 0)
            for (auto& a : page->arcs)
                if (a.id == id) { lastTouchedArcId = id; return; }
    }

int ScoreEditor::getSelectedArc() const
{ return selArcs.empty() ? -1 : selArcs.front(); }

const std::vector<int>& ScoreEditor::getSelectedArcs() const
{ return selArcs; }

void ScoreEditor::selectAll()
{
        selArcs.clear();
        if (page) for (auto& a : page->arcs) if (arcInLayer(a)) selArcs.push_back(a.id);
        repaint();
    }

int ScoreEditor::getSelectedZone() const
{ return selectedZone; }

void ScoreEditor::setSnap(bool s)
{
    snap = s;
    if (! snap) clearGeometrySnapMarker();
}

void ScoreEditor::setSnapToGeometry (bool on)
{
    if (snapToGeometry == on) return;
    snapToGeometry = on;
    if (! on) clearGeometrySnapMarker();
    repaint();
}

bool ScoreEditor::getSnapToGeometry() const
{ return snapToGeometry; }

void ScoreEditor::setShowGrid(bool s)
{ showGrid = s; repaint(); }

bool ScoreEditor::getShowGrid() const
{ return showGrid; }

void ScoreEditor::setLayer(int m)
{
        m = upic::material_inspector::canvasModeFor (m);
        if (layer == m) return;
        stopDrawingTone();
        layer = m;
        ++layoutContext;
        pointsTool->reset();
        selArcs.clear();
        lastTouchedArcId = -1;
        // R5.4: the gesture in progress is abandoned - the tool that began
        // it gives it up.
        if (gestureTool != nullptr) gestureTool->cancel();
        gestureTool = nullptr;
        if (polylineInProgress()) cancelPolyline();
        if (shapeInProgress()) cancelShape();
        if (cutTool) cutTool->cancel();
        if (measureTool) measureTool->cancel();
        clearGeometrySnapMarker();
        scrubbing = false;
        if (onSelect) onSelect(-1);
        repaint();
    }

int ScoreEditor::getLayer() const
{ return layer; }

void ScoreEditor::setShowHints(bool on)
{ showHints = on; repaint(); }

bool ScoreEditor::getShowHints() const
{ return showHints; }

void ScoreEditor::setShowGuides(bool on)
{
        showGuides = on;
        if (! on) cancelUnderlayBounds();
        repaint();
}

void ScoreEditor::setReferenceSource (const std::vector<upic::Page>* pages,
                                      const upic::score_render::ReferenceLayer* state)
{
        referencePages = pages;
        referenceLayer = state;
        repaint();
}

void ScoreEditor::refreshUnderlayImage (bool rebind)
{
        juce::String path;
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            if (page != nullptr && page->underlay) path = juce::String::fromUTF8 (page->underlay->path.c_str());
        }
        if (path.isEmpty())
        {
            if (underlayCache) { underlayCache.reset(); repaint(); }
            return;
        }
        if (! underlayCache) underlayCache = std::make_unique<upic::reference_image::Cache>();
        const bool changed = underlayCache->refresh (path, rebind);
        if ((changed || rebind) && underlayCache->error.isNotEmpty())
            notice (underlayCache->error + ". Use Reference layers to relocate the image.");
        if (changed) repaint();
}

bool ScoreEditor::hasUnderlayImage() const
{
        return underlayCache != nullptr && underlayCache->image.isValid();
}

bool ScoreEditor::setUnderlayFile (const juce::String& path)
{
        if (page == nullptr || path.isEmpty()) return false;
        auto candidate = std::make_unique<upic::reference_image::Cache>();
        candidate->refresh (path, true);
        if (! candidate->image.isValid())
        {
            notice (candidate->error);
            return false;
        }
        auto data = page->underlay.value_or (upic::Underlay{});
        const bool replacing = page->underlay.has_value();
        if (! replacing) data.fit (page->frame());
        data.path = path.toStdString();
        underlayCache = std::move (candidate);
        repaint();
        return commitUnderlay (data, replacing ? "Replace reference image" : "Set reference image");
}

bool ScoreEditor::commitUnderlay (std::optional<upic::Underlay> underlay, const juce::String& label)
{
        if (page == nullptr) return false;
        if (underlay) underlay->clampTo (page->frame());
        if (page->underlay == underlay) return false;
        beginGesture (label);
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            page->underlay = std::move (underlay);
        }
        refreshUnderlayImage();
        notify();
        commitGesture();
        return true;
}

void ScoreEditor::setUnderlayOpacity (double opacity)
{
        if (page == nullptr || ! page->underlay) return;
        auto data = *page->underlay;
        data.opacity = opacity;
        commitUnderlay (data, "Change reference image opacity");
}

void ScoreEditor::setUnderlayLocked (bool locked)
{
        if (page == nullptr || ! page->underlay) return;
        if (locked) cancelUnderlayBounds();
        auto data = *page->underlay;
        data.locked = locked;
        commitUnderlay (data, locked ? "Lock reference image" : "Unlock reference image");
}

void ScoreEditor::fitUnderlay()
{
        if (page == nullptr || ! page->underlay || page->underlay->locked) return;
        auto data = *page->underlay;
        data.fit (page->frame());
        commitUnderlay (data, "Fit reference image to page");
}

void ScoreEditor::removeUnderlay()
{
        cancelUnderlayBounds();
        commitUnderlay ({}, "Remove reference image");
}

void ScoreEditor::armUnderlayBounds()
{
        if (page == nullptr || ! page->underlay || page->underlay->locked || ! showGuides) return;
        cancelInteraction();
        underlayBoundsArmed = true;
        grabKeyboardFocus();
        notice ("Drag the reference image bounds on the score. Escape cancels.");
}

void ScoreEditor::cancelUnderlayBounds()
{
        underlayBoundsArmed = false;
        underlayStart.reset();
        underlayPreview = {};
}

void ScoreEditor::finishUnderlayBounds (juce::Point<float> end)
{
        if (! underlayStart) return;
        const juce::Rectangle<float> box (*underlayStart, clampToPlot (end));
        underlayStart.reset();
        underlayPreview = {};
        repaint();
        if (box.getWidth() < 3.0f || box.getHeight() < 3.0f) return;
        cancelUnderlayBounds();
        if (page == nullptr || ! page->underlay || page->underlay->locked) return;
        auto data = *page->underlay;
        data.t0 = xToTime (box.getX());
        data.t1 = xToTime (box.getRight());
        data.f0 = yToFreq (box.getBottom());
        data.f1 = yToFreq (box.getY());
        commitUnderlay (data, "Place reference image");
}

bool ScoreEditor::getShowGuides() const
{ return showGuides; }

void ScoreEditor::setShowIntensity (bool on)
{
        showIntensity = on;
        repaint();
}

void ScoreEditor::setLiveAudition (bool on)
{
        liveAudition = on;
        if (! on) stopDrawingTone();
}

void ScoreEditor::stopDrawingTone()
{
        if (! drawingToneActive) return;
        drawingToneActive = false;
        if (onDrawingTone) onDrawingTone (0.0, 0.0f);
}

void ScoreEditor::updateDrawingTone (const juce::MouseEvent& e, bool dragging)
{
        // U7: a pen is on the page wherever the tablet's field says it is, so
        // the tone follows where the stroke lands instead of dropping out in
        // the margin. A mouse keeps the plot's edge as its own limit.
        const auto where = e.source.isPen() ? penLandingFor (e.position)
                                            : (juce::Point<float>) e.position;
        if (! liveAudition || drawingToneCancelled || ! onDrawingTone || gestureTool == nullptr || gestureTool != activeTool()
            || e.mods.isRightButtonDown() || ! plotArea().contains (where))
        {
            stopDrawingTone();
            return;
        }

        float intensity = curInten * curPress (e);
        auto position = where;
        switch (tool)
        {
            case Draw: case SineStroke:
                if (! drawing) return;
                break;
            case Line:
                if (! lineAnchor) return;
                position = lastMouse;
                break;
            case Polyline:
                if (! polylineInProgress() || ! polylineHover) return;
                position = *polylineHover;
                break;
            case Shape:
                if (! shapeInProgress() || ! shapeHover) return;
                position = *shapeHover;
                break;
            case Stamp:
                if (! stampTool->gestureInProgress()) return;
                break;
            case Points:
            {
                const auto pressure = pointsTool->auditionIntensity();
                if (! dragging || ! pressure) return;
                intensity = *pressure;
                break;
            }
            case Select: case Erase: case Zone: case Cut: case Measure:
            default: return;
        }

        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (drawingToneActive && now - drawingToneUpdateMs < 8.0) return;
        drawingToneUpdateMs = now;
        drawingToneActive = true;
        onDrawingTone (yToFreq (position.y), intensity);
}

void ScoreEditor::mouseExit (const juce::MouseEvent&) { stopDrawingTone(); }
void ScoreEditor::focusLost (FocusChangeType) { stopDrawingTone(); }
void ScoreEditor::visibilityChanged() { if (! isShowing()) stopDrawingTone(); }

void ScoreEditor::setRecordPressure(bool on)
{ recordPressure = on; }

bool ScoreEditor::getRecordPressure() const
{ return recordPressure; }

void ScoreEditor::setSieve(bool on, int m, std::vector<int> remainders)
{
        sieveOn = on;
        sieveM = juce::jmax(2, m);
        // the global sieve's empty remainder list is the *off* state, not a
        // sieve: keep the previous set, so a cleared field cannot turn the
        // checkbox into a no-op (a zone may still be empty = free pitch there)
        if (! remainders.empty()) sieveR = std::move(remainders);
        repaint();
    }

bool ScoreEditor::getSieveOn() const
{ return sieveOn; }

int ScoreEditor::getSieveM() const
{ return sieveM; }

const std::vector<int>& ScoreEditor::getSieveR() const
{ return sieveR; }

void ScoreEditor::setStickiness(double s)
{ stickiness = juce::jlimit(0.0, 1.0, s); }

double ScoreEditor::getStickiness() const
{ return stickiness; }

void ScoreEditor::setTimeGrid(double div)
{ timeGrid = juce::jlimit(0.0, 64.0, div); repaint(); }

double ScoreEditor::getTimeGrid() const
{ return timeGrid; }

void ScoreEditor::setTuning (const upic::Tuning& t)
{
    tuning = t;
    repaint();
}

const upic::Tuning& ScoreEditor::getTuning() const
{ return tuning; }

//==============================================================================
// R5.2: the coordinate mapper.
//
// The editor and the renderer share one mapping, so the drawing and the hit
// testing cannot drift apart. The mapper is built for every use - it is a
// small value, and it always carries the live plot rectangle, the page's
// length and ambitus and the editor's zoom and scroll.
upic::score_coordinates::ScoreCoordinateMapper ScoreEditor::coordinateMapper() const
{
    upic::score_coordinates::ScoreCoordinateMapper m;
    m.plot = plotArea();
    m.durationSec = page ? page->durationSec : 30.0;
    m.pitchLo = ambitusLo();
    m.pitchHi = ambitusHi();
    m.timeZoom = timeZoom;
    m.timeOffset = timeOffset;
    m.freqZoom = freqZoom;
    m.freqOffset = freqOffset;
    return m;
}

double ScoreEditor::xToTime(float x) const
{
    return coordinateMapper().xToTime (x);
}

float ScoreEditor::timeToX(double t) const
{
    return coordinateMapper().timeToX (t);
}

double ScoreEditor::ambitusLo() const
{ return page != nullptr ? page->pitchLo : upic::kDefaultPitchLo; }

double ScoreEditor::ambitusHi() const
{ return page != nullptr ? page->pitchHi : upic::kDefaultPitchHi; }

double ScoreEditor::yToFreq(float y) const
{
    return coordinateMapper().yToFreq (y);
}

float ScoreEditor::freqToY(double f) const
{
    return coordinateMapper().freqToY (f);
}

//==============================================================================
// F6 (2026-11-17): the view commands.
//
// They work on the same fields the cursor-anchored wheel zoom uses, so the
// anchoring still works after them - and the view's centre is kept, so a
// zoom in and out returns to where it started.
void ScoreEditor::zoomBy (double factor)
{
    if (page == nullptr) return;
    const double dur = page->durationSec;
    const double cT = timeOffset + dur / (2.0 * timeZoom);
    const double cN = freqOffset + 0.5 / freqZoom;
    timeZoom = juce::jlimit (1.0, 16.0, timeZoom * factor);
    freqZoom = juce::jlimit (1.0, 8.0, freqZoom * factor);
    timeOffset = cT - dur / (2.0 * timeZoom);
    freqOffset = cN - 0.5 / freqZoom;
    if (onViewChanged) onViewChanged();
    repaint();
}

void ScoreEditor::zoomIn()  { zoomBy (1.25); }
void ScoreEditor::zoomOut() { zoomBy (1.0 / 1.25); }

void ScoreEditor::fitPage()
{
    timeZoom = 1.0; timeOffset = 0.0;
    freqZoom = 1.0; freqOffset = 0.0;
    if (onViewChanged) onViewChanged();
    repaint();
}

void ScoreEditor::resetZoom()
{
    if (page == nullptr) return;
    // back to 1x, but the view's centre stays where it was (unlike Fit
    // Page, which goes to the start of the page)
    const double dur = page->durationSec;
    const double cT = timeOffset + dur / (2.0 * timeZoom);
    const double cN = freqOffset + 0.5 / freqZoom;
    timeZoom = 1.0; freqZoom = 1.0;
    timeOffset = cT - dur / 2.0;
    freqOffset = cN - 0.5;
    if (onViewChanged) onViewChanged();
    repaint();
}

void ScoreEditor::fitSelection()
{
    if (page == nullptr) { fitPage(); return; }

    double t0 = 0.0, t1 = 0.0, f0 = 0.0, f1 = 0.0;
    bool any = false;
    for (auto& a : page->arcs)
    {
        if (! isSel (a.id)) continue;
        for (auto& p : a.points)
        {
            if (! any) { t0 = t1 = p.t; f0 = f1 = p.freq; any = true; continue; }
            t0 = juce::jmin (t0, p.t); t1 = juce::jmax (t1, p.t);
            f0 = juce::jmin (f0, p.freq); f1 = juce::jmax (f1, p.freq);
        }
    }
    if (! any) { fitPage(); return; }

    // the selection fills 80% of the view (a margin on each side)
    const double dur = page->durationSec;
    const double tSpan = juce::jmax (1e-6, t1 - t0);
    timeZoom = juce::jlimit (1.0, 16.0, 0.8 * dur / tSpan);
    timeOffset = t0 - 0.1 * (dur / timeZoom);

    // the pitch: the norm space (logarithmic) the editor maps through
    const double n0 = upic::freqToNormYIn (f0, ambitusLo(), ambitusHi());
    const double n1 = upic::freqToNormYIn (f1, ambitusLo(), ambitusHi());
    const double nSpan = juce::jmax (1e-6, n1 - n0);
    freqZoom = juce::jlimit (1.0, 8.0, 0.8 / nSpan);
    freqOffset = n0 - 0.1 * (1.0 / freqZoom);

    if (onViewChanged) onViewChanged();
    repaint();
}

void ScoreEditor::setFineDrawing (bool on)
{
    fineDrawing = on;
    if (onViewChanged) onViewChanged();
}

//==============================================================================
// F6: the numeric edit of the selection.
//
// The fields move the selected arcs the same way a drag does: the time is
// shifted and the frequency is scaled by a ratio. The undo transaction and
// the model revision see it, because it goes through the same path.
bool ScoreEditor::selectionAnchor (double& tSec, double& hz) const
{
    if (page == nullptr) return false;
    for (auto& a : page->arcs)
    {
        if (! isSel (a.id) || a.points.empty()) continue;
        tSec = a.points.front().t;
        hz = a.points.front().freq;
        return true;
    }
    return false;
}

bool ScoreEditor::setSelectionTime (double tSec)
{
    if (page == nullptr || selArcs.empty()) return false;
    double aT = 0.0, aF = 0.0;
    if (! selectionAnchor (aT, aF)) return false;
    const double dt = tSec - aT;
    if (std::abs (dt) < 1e-9) return false;

    {
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        for (auto& a : page->arcs)
        {
            if (! isSel (a.id)) continue;
            for (auto& p : a.points)
                p.t = juce::jlimit (0.0, page->durationSec, p.t + dt);
            std::stable_sort (a.points.begin(), a.points.end(),
                              [] (const upic::ArcPoint& x, const upic::ArcPoint& y){ return x.t < y.t; });
        }
    }
    notify();
    if (onViewChanged) onViewChanged();
    return true;
}

bool ScoreEditor::setSelectionFreq (double hz)
{
    if (page == nullptr || selArcs.empty()) return false;
    double aT = 0.0, aF = 0.0;
    if (! selectionAnchor (aT, aF)) return false;
    const double ratio = hz / juce::jmax (1e-6, aF);
    if (std::abs (ratio - 1.0) < 1e-9) return false;

    {
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        for (auto& a : page->arcs)
        {
            if (! isSel (a.id)) continue;
            for (auto& p : a.points)
                p.freq = juce::jlimit (upic::kMinFreq, upic::kMaxFreq, p.freq * ratio);
        }
    }
    notify();
    if (onViewChanged) onViewChanged();
    return true;
}

namespace
{
// U11: the canvas as a reader hears it. JUCE gives a plain component the
// "unspecified" role and reads only its title, so an editor drawn entirely by
// hand is one silent rectangle. The canvas is an image whose description is
// the arc under the pointer; mouseMove keeps that sentence current, so the
// voice follows the hand across the page. (The headless self-test cannot ask
// for the handler - Component::getAccessibilityHandler() answers nullptr
// without a window handle - so it tests ScoreEditor::accessibilityReading()
// and the sentence builder behind it instead.)
struct ScoreCanvasHandler : juce::AccessibilityHandler
{
    explicit ScoreCanvasHandler (ScoreEditor& ed)
        : juce::AccessibilityHandler (ed, juce::AccessibilityRole::image), editor (ed) {}

    juce::String getTitle() const override
    {
        return "Score page, " + juce::String (editor.getArcCount())
             + (editor.getArcCount() == 1 ? " arc" : " arcs");
    }

    juce::String getDescription() const override
    {
        return editor.accessibilityReading();
    }

    juce::String getHelp() const override
    {
        return "Draw with the pen tools; move the pointer over a line to hear "
               "where it goes.";
    }

    ScoreEditor& editor;
};
} // namespace

std::unique_ptr<juce::AccessibilityHandler> ScoreEditor::createAccessibilityHandler()
{
    return std::make_unique<ScoreCanvasHandler> (*this);
}

void ScoreEditor::mouseMove (const juce::MouseEvent& e)
{
    // F6: the live readout - the cursor's position through the editor's
    // own mapping (the same one the hit tests use).
    if (onCursorMove != nullptr && page != nullptr)
    {
        const auto r = plotArea();
        if (r.contains (e.position))
            onCursorMove (xToTime (e.position.x), yToFreq (e.position.y));
    }

    // U11: the object under the pointer, said in words. The canvas's
    // accessibility handler repeats this sentence, so a reader hears the arc
    // its pointer is on rather than a bare coordinate; over empty paper the
    // reading is the place itself, in the units the page is measured in.
    if (page != nullptr)
    {
        juce::String reading;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            const auto hits = hitTester().arcsNear (e.position);
            if (! hits.empty())
                for (const auto& a : page->arcs)
                    if (a.id == hits.front()) { reading = upic::arcReading (a); break; }
        }
        if (reading.isEmpty() && plotArea().contains (e.position))
            reading = juce::String (xToTime (e.position.x), 2) + " s, "
                    + juce::String (yToFreq (e.position.y), 1) + " Hz";
        if (reading != cursorReading)
            cursorReading = reading;
    }

    // U7: a pen parked on an arc sustains it - the machine's own hovering
    // behaviour, on the channel the stroke already uses. Hovering is not
    // transport: the playhead does not move, and nothing is seeked. With no
    // button down this is the only handler a moving pen reaches.
    lastPointer = classifyPointer (e.source.isPen(), e.source.isTouch());
    if (lastPointer == PointerKind::pen && ! e.mods.isAnyMouseButtonDown())
        penHover (lastPointer, e.position);
    else if (lastPointer != PointerKind::pen && penToneArcId >= 0)
    {
        // the pen went back to the mouse: the parked tone goes with it
        penToneArcId = -1;
        stopDrawingTone();
    }

    // D1: the polyline's rubber band follows the pointer between clicks.
    if (tool == Polyline && polylineInProgress())
    {
        auto p = clampToPlot (e.position);
        if (e.mods.isShiftDown())
            p = clampToPlot (upic::score_tools::constrainAngle45 (polylinePts.back(), p));
        polylineHover = p;
        updateGeometrySnapHover (p);
        lastMouse = p;
        repaint();
    }

    // D2: the three-point shape's preview follows the pointer between clicks.
    if (tool == Shape && shapeInProgress() && shapeIsThreePoint())
    {
        const auto p = clampToPlot (e.position);
        shapeHover = p;
        lastMouse = p;
        updateGeometrySnapHover (p);
        updateShapePreview();
        repaint();
    }
}

void ScoreEditor::quantizeXY(double& t, double& f, bool allowGeometry) const
{
        if (! page) return;
        // D7: the geometry magnets win over the coarse grid when a target is
        // in range; outside the radius the old quantizer runs unchanged.
        if (allowGeometry && snap && snapToGeometry)
            if (geometrySnapPoint (t, f, nullptr))
                return;
        upic::quantizePoint(snap, sieveOn, sieveM, sieveR, timeGrid, stickiness,
                            page->zones, tuning, t, f);
        // v1.33: the page's ambitus - the drawing lives inside the page's
        // interval, so a stroke cannot leave the paper.
        f = juce::jlimit (page->pitchLo, page->pitchHi, f);
    }

//==============================================================================
// D7: geometry magnets.
upic::geom_snap::Scale ScoreEditor::geometrySnapScale() const
{
        const auto m = coordinateMapper();
        upic::geom_snap::Scale sc;
        const double dur = page != nullptr ? page->durationSec : m.durationSec;
        sc.pxPerSec = (double) m.plot.getWidth() * timeZoom / std::max (1.0e-6, dur);
        const double lo = std::log2 (std::max (1.0, m.pitchLo));
        const double hi = std::log2 (std::max (1.0, m.pitchHi));
        sc.pxPerLog2 = (double) m.plot.getHeight() * freqZoom / std::max (1.0e-6, hi - lo);
        sc.radiusPx = upic::geom_snap::kDefaultRadiusPx;
        return sc;
    }

void ScoreEditor::buildGeometryTargets (std::vector<upic::geom_snap::Target>& out) const
{
        using Kind = upic::geom_snap::Kind;
        using Target = upic::geom_snap::Target;
        out.clear();
        if (page == nullptr) return;

        // The arcs on the current layer: their endpoints are the strongest
        // targets, their interior points the next.
        for (const auto& a : page->arcs)
        {
            if (a.mode != layer) continue;
            const size_t n = a.points.size();
            for (size_t i = 0; i < n; ++i)
            {
                const Kind k = (i == 0 || i + 1 == n) ? Kind::arcEndpoint : Kind::arcPoint;
                out.push_back (Target::point (k, a.points[i].t, a.points[i].freq));
            }
        }
        // The user guides: vertical fixes time, horizontal pitch.
        for (const auto& g : page->guides)
            out.push_back (g.vertical ? Target::verticalLine (Kind::guide, g.value)
                                      : Target::horizontalLine (Kind::guide, g.value));
        // The playhead.
        const double ph = playheadNow();
        if (std::isfinite (ph) && ph >= 0.0 && ph <= page->durationSec)
            out.push_back (Target::verticalLine (Kind::playhead, ph));
        // Zone borders: both time edges and both pitch edges.
        for (const auto& z : page->zones)
        {
            const double t0 = std::min (z.t0, z.t1), t1 = std::max (z.t0, z.t1);
            const double f0 = std::min (z.f0, z.f1), f1 = std::max (z.f0, z.f1);
            out.push_back (Target::verticalLine (Kind::zoneBorder, t0));
            out.push_back (Target::verticalLine (Kind::zoneBorder, t1));
            out.push_back (Target::horizontalLine (Kind::zoneBorder, f0));
            out.push_back (Target::horizontalLine (Kind::zoneBorder, f1));
        }
        // The page's own edges.
        out.push_back (Target::verticalLine (Kind::pageEdge, 0.0));
        out.push_back (Target::verticalLine (Kind::pageEdge, page->durationSec));
        out.push_back (Target::horizontalLine (Kind::pageEdge, page->pitchLo));
        out.push_back (Target::horizontalLine (Kind::pageEdge, page->pitchHi));
    }

double ScoreEditor::geometryStickinessAt (double t, double f) const
{
        if (page != nullptr)
            if (const auto* z = upic::zoneAt (page->zones, t, f))
                return z->effectiveStickiness (stickiness);
        return juce::jlimit (0.0, 1.0, stickiness);
    }

bool ScoreEditor::geometrySnapWithTargets (const std::vector<upic::geom_snap::Target>& targets,
                                           double& t, double& f,
                                           upic::geom_snap::Result* result) const
{
        if (! snap || ! snapToGeometry || page == nullptr || targets.empty())
            return false;
        const auto r = upic::geom_snap::snap (targets, t, f, geometrySnapScale());
        if (! r.snapped) return false;
        const double stick = geometryStickinessAt (t, f);
        upic::geom_snap::blend (r, t, f, stick);
        t = juce::jlimit (0.0, page->durationSec, t);
        f = juce::jlimit (page->pitchLo, page->pitchHi, f);
        if (result != nullptr) *result = r;
        return true;
    }

bool ScoreEditor::geometrySnapPoint (double& t, double& f,
                                     upic::geom_snap::Result* result) const
{
        if (! snap || ! snapToGeometry || page == nullptr) return false;
        std::vector<upic::geom_snap::Target> targets;
        buildGeometryTargets (targets);
        return geometrySnapWithTargets (targets, t, f, result);
    }

juce::Point<float> ScoreEditor::snapMeasurePoint (juce::Point<float> p,
                                                  upic::geom_snap::Kind& kind) const
{
        kind = upic::geom_snap::Kind::none;
        if (! snap || ! snapToGeometry || page == nullptr) return p;
        double t = xToTime (p.x);
        double f = yToFreq (p.y);
        std::vector<upic::geom_snap::Target> targets;
        buildGeometryTargets (targets);
        upic::geom_snap::Result r;
        if (! geometrySnapWithTargets (targets, t, f, &r)) return p;
        kind = r.target.kind;
        return { timeToX (t), freqToY (f) };
    }

void ScoreEditor::showGeometrySnapMarker (const upic::geom_snap::Result& result,
                                          double t, double f)
{
        if (! result.snapped) { clearGeometrySnapMarker(); return; }
        double mt = result.target.t;
        double mf = result.target.f;
        if (result.target.line)
        {
            if (result.target.vertical) mf = f;
            else mt = t;
        }
        snapMarkerShown = true;
        snapMarkerPos = { timeToX (mt), freqToY (mf) };
        snapMarkerLabel = juce::String (upic::geom_snap::kindName (result.target.kind));
    }

void ScoreEditor::updateGeometrySnapHover (const juce::Point<float>& pointer)
{
        if (! snap || ! snapToGeometry || page == nullptr)
        {
            clearGeometrySnapMarker();
            return;
        }
        const double t = xToTime (pointer.x);
        const double f = yToFreq (pointer.y);
        std::vector<upic::geom_snap::Target> targets;
        buildGeometryTargets (targets);
        const auto r = upic::geom_snap::snap (targets, t, f, geometrySnapScale());
        if (! r.snapped) { clearGeometrySnapMarker(); return; }
        showGeometrySnapMarker (r, t, f);
    }

void ScoreEditor::updateMeasureSnapMarker()
{
        clearGeometrySnapMarker();
        if (! snap || ! snapToGeometry || (! measureShown && ! measureDragging)) return;
        if (measureSnapB != upic::geom_snap::Kind::none)
        {
            snapMarkerShown = true;
            snapMarkerPos = measureB;
            snapMarkerLabel = juce::String (upic::geom_snap::kindName (measureSnapB));
        }
        else if (measureSnapA != upic::geom_snap::Kind::none)
        {
            snapMarkerShown = true;
            snapMarkerPos = measureA;
            snapMarkerLabel = juce::String (upic::geom_snap::kindName (measureSnapA));
        }
    }

void ScoreEditor::clearGeometrySnapMarker()
{
        snapMarkerShown = false;
        snapMarkerPos = {};
        snapMarkerLabel = {};
    }

void ScoreEditor::deleteSelected()
{
        if (! page || selArcs.empty()) return;
        // v1.33.4 (L15, part 2): the undo transaction - the app keeps the
        // state from before the change.
        // R5.5: the transaction goes through the canvas's own door.
        beginGesture ("Delete");
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            auto& v = page->arcs;
            v.erase(std::remove_if(v.begin(), v.end(),
                    [&](auto& a){ return std::find(selArcs.begin(), selArcs.end(), a.id) != selArcs.end(); }),
                    v.end());
        }
        if (std::find (selArcs.begin(), selArcs.end(), lastTouchedArcId) != selArcs.end())
            lastTouchedArcId = -1;
        selArcs.clear();
        if (selectedZone >= 0 && tool != Zone) selectedZone = -1;
        // The callback refreshes the controls and takes the model lock itself;
        // it must never run while that lock is held.
        notify();
        commitGesture();
    }

void ScoreEditor::duplicateSelected()
{
        if (! page || selArcs.empty()) return;
        std::vector<int> created;
        // v1.33.4 (L15, part 2): the undo transaction
        // R5.5: the transaction goes through the canvas's own door.
        beginGesture ("Duplicate");
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            const double off = juce::jlimit(0.1, 1.0, page->durationSec * 0.05);
            std::vector<upic::Arc> copies;
            for (auto& id : selArcs)
                for (auto& a : page->arcs)
                    if (a.id == id)
                    {
                        // v1.33.4 (H13): the page's arc count is capped (the
                        // piece format refuses more), so the copy that does
                        // not fit is not made - the loader would drop it
                        // silently on the next open.
                        if ((int) page->arcs.size() + (int) copies.size()
                                >= upic::limits::kMaxArcsPerPage)
                        {
                            notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                                    + " arcs (the limit) - delete one before duplicating");
                            break;
                        }
                        upic::Arc c = a;
                        c.id = page->nextArcId++;
                        for (auto& pt : c.points)
                            pt.t = juce::jlimit(0.0, page->durationSec, pt.t + off);
                        created.push_back(c.id);
                        copies.push_back(std::move(c));
                        break;
                    }
            for (auto& c : copies) page->arcs.push_back(std::move(c));
        }
        if (! created.empty()) { selArcs = created; touchArc (created.back()); } // selection follows the copies
        notify();
        commitGesture();
    }

// D3: split an arc at time t. The left side keeps the original arc's id and
// fields; the right side is a full copy with a new id. Both sides get the
// log-interpolated point at the cut, so the union reproduces the original
// curve. Refused (with a notice) when the arc is not on the layer, has fewer
// than two points, the cut is too close to an end, or the page is at the arc
// limit.
bool ScoreEditor::splitArcAt (int id, double t)
{
        if (! page) return false;
        upic::Arc* src = findArc (id);
        if (src == nullptr || ! arcInLayer (*src))
        {
            notice ("Only an arc on the current layer can be cut");
            return false;
        }
        if (src->points.size() < 2)
        {
            notice ("A one-point arc has no span to cut");
            return false;
        }
        const double minSpacing = minPointSpacingSec();
        if (t <= src->startTime() + minSpacing || t >= src->endTime() - minSpacing)
        {
            notice ("The cut is too close to an arc end - cut inside the arc");
            return false;
        }
        if (atArcLimit())
        {
            notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                    + " arcs (the limit) - delete one before cutting");
            return false;
        }

        const upic::ArcPoint boundary { t, src->freqAt (t), src->intensityAt (t) };
        std::vector<upic::ArcPoint> leftPts, rightPts;
        leftPts.reserve (src->points.size() + 1);
        rightPts.reserve (src->points.size() + 1);
        for (const auto& p : src->points)
        {
            if (p.t < t) leftPts.push_back (p);
            else if (p.t > t) rightPts.push_back (p);
        }
        leftPts.push_back (boundary);
        rightPts.insert (rightPts.begin(), boundary);
        if ((int) leftPts.size() < 2 || (int) rightPts.size() < 2)
        {
            notice ("Each side of the cut needs at least two points");
            return false;
        }

        upic::Arc right = *src;   // every other field travels to the right side
        right.points = std::move (rightPts);

        beginGesture ("Cut the arc");
        int newId = -1;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            if (auto* a = findArc (id))
            {
                a->points = std::move (leftPts);
                right.id = page->nextArcId++;
                newId = right.id;
                page->arcs.push_back (std::move (right));
            }
        }
        if (newId < 0)
        {
            cancelGesture();
            return false;
        }
        selArcs = { id, newId };
        touchArc (newId);
        notify();
        commitGesture();
        return true;
}

// D3: remove the time span [t0, t1] from one arc, inserting the interpolated
// boundary points where the span cuts a segment. One remaining span shortens
// the arc (same id, "Trim the arc"); two spans split it into two arcs (the
// second with a new id); fewer than two points deletes the arc ("Erase
// points").
bool ScoreEditor::trimArc (int id, double t0, double t1)
{
        if (! page) return false;
        if (t1 < t0) std::swap (t0, t1);
        upic::Arc* src = findArc (id);
        if (src == nullptr || ! arcInLayer (*src))
        {
            notice ("Only an arc on the current layer can be trimmed");
            return false;
        }
        if (src->points.size() < 2)
        {
            notice ("The arc has too few points to trim");
            return false;
        }
        const double start = src->startTime(), end = src->endTime();
        if (t1 <= t0)
        {
            notice ("Drag across an arc to trim or erase it");
            return false;
        }
        t0 = juce::jlimit (start, end, t0);
        t1 = juce::jlimit (start, end, t1);
        if (t1 <= t0)
        {
            notice ("Drag across an arc to trim or erase it");
            return false;
        }

        std::vector<upic::ArcPoint> left, right;
        if (t0 > start)
        {
            for (const auto& p : src->points)
                if (p.t < t0) left.push_back (p);
            if (t0 < end) left.push_back ({ t0, src->freqAt (t0), src->intensityAt (t0) });
        }
        if (t1 < end)
        {
            if (t1 > start) right.push_back ({ t1, src->freqAt (t1), src->intensityAt (t1) });
            for (const auto& p : src->points)
                if (p.t > t1) right.push_back (p);
        }
        const bool hasLeft = left.size() >= 2;
        const bool hasRight = right.size() >= 2;

        if (hasLeft && hasRight && atArcLimit())
        {
            notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                    + " arcs (the limit) - delete one before splitting another");
            return false;
        }

        const juce::String label = (! hasLeft && ! hasRight) || (hasLeft && hasRight)
                                       ? "Erase points" : "Trim the arc";
        upic::Arc rightArc;
        if (hasLeft && hasRight)
        {
            rightArc = *src;   // every other field travels to the right side
            rightArc.points = std::move (right);
        }

        beginGesture (label);
        int newId = -1;
        bool mutated = false;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            if (hasLeft && hasRight)
            {
                if (auto* a = findArc (id))
                {
                    a->points = std::move (left);
                    rightArc.id = page->nextArcId++;
                    newId = rightArc.id;
                    page->arcs.push_back (std::move (rightArc));
                    mutated = true;
                }
            }
            else if (hasLeft || hasRight)
            {
                if (auto* a = findArc (id))
                {
                    a->points = hasLeft ? std::move (left) : std::move (right);
                    mutated = true;
                }
            }
            else
            {
                auto& v = page->arcs;
                const auto before = v.size();
                v.erase (std::remove_if (v.begin(), v.end(),
                                         [id] (const upic::Arc& x) { return x.id == id; }), v.end());
                mutated = v.size() != before;
            }
        }
        if (! mutated)
        {
            cancelGesture();
            return false;
        }

        if (newId >= 0)
        {
            selArcs = { id, newId };
        }
        else if (hasLeft || hasRight)
        {
            selArcs = { id };
        }
        else
        {
            selArcs.erase (std::remove (selArcs.begin(), selArcs.end(), id), selArcs.end());
            if (lastTouchedArcId == id) lastTouchedArcId = -1;
        }
        if (newId >= 0) touchArc (newId); else if (hasLeft || hasRight) touchArc (id);
        notify();
        commitGesture();
        return true;
}

// D3: join two arcs into one, in time order. The earlier arc keeps its id and
// fields; the later arc is removed and its id does not come back. A gap of at
// most the minimum point spacing keeps both endpoints; a wider gap gets one
// log-interpolated bridge point. Over the point cap the merged points are
// thinned evenly, with a notice.
bool ScoreEditor::joinArcs (int idA, int idB)
{
        if (! page || idA == idB)
        {
            notice ("Select two different arcs to join");
            return false;
        }
        upic::Arc* a = findArc (idA);
        upic::Arc* b = findArc (idB);
        if (a == nullptr || b == nullptr)
        {
            notice ("Select two arcs to join");
            return false;
        }
        if (a->mode != b->mode)
        {
            notice ("Only arcs on the same layer can be joined");
            return false;
        }
        if (a->points.empty() || b->points.empty())
        {
            notice ("An empty arc cannot be joined");
            return false;
        }

        upic::Arc* first = a;
        upic::Arc* second = b;
        const auto earlier = [] (const upic::Arc& x, const upic::Arc& y)
        {
            if (! upic::exactlyEqual (x.startTime(), y.startTime())) return x.startTime() < y.startTime();
            if (! upic::exactlyEqual (x.endTime(), y.endTime())) return x.endTime() < y.endTime();
            return x.id < y.id;
        };
        if (! earlier (*first, *second)) std::swap (first, second);

        const double gap = second->startTime() - first->endTime();
        const double minSpacing = minPointSpacingSec();
        std::vector<upic::ArcPoint> merged = first->points;
        if (gap <= minSpacing)
        {
            merged.insert (merged.end(), second->points.begin(), second->points.end());
            if (gap <= 0.0)
                std::stable_sort (merged.begin(), merged.end(),
                                  [] (const upic::ArcPoint& x, const upic::ArcPoint& y) { return x.t < y.t; });
        }
        else
        {
            const auto& p = first->points.back();
            const auto& q = second->points.front();
            upic::ArcPoint bridge;
            bridge.t = 0.5 * (p.t + q.t);
            bridge.freq = std::pow (2.0, 0.5 * (std::log2 (std::max (1.0, p.freq))
                                                + std::log2 (std::max (1.0, q.freq))));
            bridge.i = 0.5f * (p.i + q.i);
            merged.push_back (bridge);
            merged.insert (merged.end(), second->points.begin(), second->points.end());
        }

        bool thinned = false;
        if ((int) merged.size() > upic::limits::kMaxPointsPerArc)
        {
            std::vector<upic::ArcPoint> thin;
            thin.reserve ((size_t) upic::limits::kMaxPointsPerArc);
            const int n = (int) merged.size();
            for (int i = 0; i < upic::limits::kMaxPointsPerArc; ++i)
                thin.push_back (merged[(size_t) ((int) ((double) i * (n - 1)
                                                         / (upic::limits::kMaxPointsPerArc - 1)) + 0.5)]);
            merged = std::move (thin);
            thinned = true;
        }
        if ((int) merged.size() < 2)
        {
            notice ("The arcs have too few points to join");
            return false;
        }

        const int keepId = first->id;
        const int dropId = second->id;
        beginGesture ("Join the arcs");
        bool mutated = false;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            for (auto& x : page->arcs)
                if (x.id == keepId)
                {
                    x.points = std::move (merged);
                    mutated = true;
                    break;
                }
            if (mutated)
            {
                auto& v = page->arcs;
                v.erase (std::remove_if (v.begin(), v.end(),
                                         [dropId] (const upic::Arc& x) { return x.id == dropId; }), v.end());
            }
        }
        if (! mutated)
        {
            cancelGesture();
            return false;
        }
        selArcs = { keepId };
        touchArc (keepId);
        notify();
        commitGesture();
        if (thinned)
            notice ("The joined arc had more than " + juce::String (upic::limits::kMaxPointsPerArc)
                    + " points (the limit) - it was thinned out");
        return true;
}

void ScoreEditor::joinSelectedArcs()
{
        if (! page) return;
        if (selArcs.size() != 2)
        {
            notice ("Select exactly two arcs to join");
            return;
        }
        joinArcs (selArcs[0], selArcs[1]);
}

void ScoreEditor::toggleMuteSelected()
{
        if (! page || selArcs.empty()) return;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            bool muteTo = false;
            for (auto& a : page->arcs)
                if (std::find(selArcs.begin(), selArcs.end(), a.id) != selArcs.end())
                    { muteTo = ! a.muted; break; } // unify on the first selected arc
            for (auto& a : page->arcs)
                if (std::find(selArcs.begin(), selArcs.end(), a.id) != selArcs.end())
                    a.muted = muteTo;
        }
        notify();
    }

void ScoreEditor::remagnetizeSelected()
{
        if (! page || selArcs.empty()) return;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            for (auto& a : page->arcs)
            {
                if (std::find(selArcs.begin(), selArcs.end(), a.id) == selArcs.end()) continue;
                for (auto& pt : a.points) quantizeXY(pt.t, pt.freq);
                std::stable_sort(a.points.begin(), a.points.end(),
                                 [](auto& x, auto& y){ return x.t < y.t; });
            }
        }
        notify();
    }

void ScoreEditor::nudgeSelected(double dt, int dSemi)
{
        if (! page || selArcs.empty()) return;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            for (auto& a : page->arcs)
            {
                if (std::find(selArcs.begin(), selArcs.end(), a.id) == selArcs.end()) continue;
                for (auto& pt : a.points)
                {
                    pt.t = juce::jlimit(0.0, page->durationSec, pt.t + dt);
                    if (dSemi != 0) pt.freq = nudgePitch(pt.t, pt.freq, dSemi);
                }
                std::stable_sort(a.points.begin(), a.points.end(),
                                 [](auto& x, auto& y){ return x.t < y.t; });
            }
        }
        notify();
    }

int ScoreEditor::addZone(double ta, double tb, double fa, double fb)
{
        if (! page) return -1;
        // v1.33.4 (H13): the page's zone count is capped by the piece format.
        if (atZoneLimit())
        {
            notice ("This page already holds " + juce::String (upic::limits::kMaxSieveZones)
                    + " sieve zones (the limit) - delete one before drawing another");
            return -1;
        }
        upic::SieveZone z;
        // v1.33.4 (L15, part 2): the undo transaction
        // R5.5: the transaction goes through the canvas's own door.
        beginGesture ("Add a sieve zone");
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            z.id = page->nextZoneId++;
            z.t0 = juce::jlimit(0.0, page->durationSec, juce::jmin(ta, tb));
            z.t1 = juce::jlimit(0.0, page->durationSec, juce::jmax(ta, tb));
            z.f0 = juce::jlimit(upic::kMinFreq, upic::kMaxFreq, juce::jmin(fa, fb));
            z.f1 = juce::jlimit(upic::kMinFreq, upic::kMaxFreq, juce::jmax(fa, fb));
            z.m = sieveM;
            z.remainders = sieveR;
            z.timeGrid = timeGrid;
            z.stickiness = juce::jlimit(0.0, 1.0, stickiness);
            page->zones.push_back(z);
        }
        selectedZone = z.id;
        selArcs.clear();
        notify();
        commitGesture();
        return z.id;
    }

void ScoreEditor::deleteZone(int id)
{
        if (! page) return;
        // v1.33.4 (L15, part 2): the undo transaction
        // R5.5: the transaction goes through the canvas's own door.
        beginGesture ("Delete a sieve zone");
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            auto& v = page->zones;
            v.erase(std::remove_if(v.begin(), v.end(),
                    [&](auto& z){ return z.id == id; }), v.end());
        }
        if (selectedZone == id) selectedZone = -1;
        notify();
        commitGesture();
    }

void ScoreEditor::scrubTo(float x)
{ scrubToTime(xToTime(x)); }

void ScoreEditor::scrubToTime(double t)
{
        if (!page || !playheadSec) return;
        t = juce::jlimit(0.0, page->durationSec, t);
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            *playheadSec = t;
        }
        if (onSeek != nullptr) onSeek(t); // v1.18: the audio thread must move too
        if (onScrubPreview != nullptr) onScrubPreview(t);
        repaint();
    }

void ScoreEditor::externalScrubStart(double t)
{
        if (!page || !playheadSec) return;
        scrubbing = true;
        scrubDragged = true;
        freezeAfterDrag = true;
        lastDragMs = juce::Time::getMillisecondCounterHiRes();
        startTimer(40);
        scrubToTime(t);
    }

void ScoreEditor::externalScrubTo(double t)
{
        if (!scrubbing) { externalScrubStart(t); return; }
        scrubToTime(t);
    }

void ScoreEditor::externalScrubEnd()
{
        if (!scrubbing) return;
        stopTimer();
        scrubbing = false;
        scrubDragged = false;
        freezeAfterDrag = false;
        if (onScrubFreezeStop != nullptr) onScrubFreezeStop();
        repaint();
    }

void ScoreEditor::timerCallback()
{
        if (!scrubbing) { stopTimer(); return; }
        if (scrubDragged && !freezeAfterDrag)
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (now - lastDragMs > 80.0)
            {
                freezeAfterDrag = true;
                if (onScrubFreezeStart != nullptr)
                    onScrubFreezeStart(playheadNow());
            }
        }
    }

void ScoreEditor::setGuerreroEventMarkers (std::vector<upic::score_render::EventMarker> markers)
{
    guerreroEventMarkers = std::move (markers);
    repaint();
}

void ScoreEditor::paint(juce::Graphics& g)
{
    // R5.1: the editor hands the render what it draws and keeps the
    // gesture, the selection and the model. The picture is the render's.
    upic::score_render::State s;
    s.mapper = coordinateMapper();
    s.page = page;
    s.waves = waves;
    s.tuning = &tuning;
    s.selArcs = &selArcs;
    s.sieveR = &sieveR;
    s.layer = layer;
    s.showGrid = showGrid;
    s.showHints = showHints;
    s.showGuides = showGuides;
    if (showGuides)
    {
        if (underlayCache) s.underlayImage = underlayCache->image;
        s.underlayPreview = underlayPreview;
    }
    s.sieveOn = sieveOn;
    s.sieveM = sieveM;
    s.timeGrid = timeGrid;
    s.stickiness = stickiness;
    s.recordPressure = recordPressure;
    s.showIntensity = showIntensity;
    s.workspaceMarked = workspaceMarked;
    s.workspaceCaption = workspaceCaption;
    s.toolName = toolName();
    s.zoneTool = (tool == Zone);
    s.polylineTool = (tool == Polyline);
    s.shapeTool = (tool == Shape);
    s.shapeKind = upic::draw_shapes::kindName (shapeSettings.kind);
    s.curRef = curRef;
    s.selectedZone = selectedZone;
    s.eventMarkers = &guerreroEventMarkers;

    // the gesture in progress
    s.strokePts = &strokePts;
    s.hasLineAnchor = lineAnchor.has_value();
    if (lineAnchor) s.lineAnchor = *lineAnchor;
    s.polylinePts = &polylinePts;
    s.hasPolylineHover = polylineHover.has_value();
    if (polylineHover) s.polylineHover = *polylineHover;
    s.shapePreviewPts = &shapePreviewPts;
    if (tool == Shape)
    {
        s.shapePoints = &shapePts;
        s.shapeDragAnchor = shapeAnchor;
    }
    s.cutTool = (tool == Cut);
    s.cutArcId = cutArcId;
    s.cutDragging = cutDragging;
    s.cutTime0 = cutTime0;
    s.cutTime1 = cutTime1;
    s.cutHasJoinFrom = cutHasJoinFrom;
    s.cutJoinFrom = cutJoinFrom;
    s.cutHasJoinTo = cutHasJoinTo;
    s.cutJoinTo = cutJoinTo;
    s.lastMouse = lastMouse;
    s.drawingZone = drawingZone;
    s.zoneRubberRect = zoneScreenRect();
    s.selectingMarquee = selectingMarquee;
    s.marqueeRect = marqueeRect();
    if (tool == Points) pointsTool->applyRenderState (s);
    else s.scrubGrip = timeStripHitRect();
    if (tool == Select) selectTool->applyRenderState (s);

    // D4: the symmetry copies the open gesture would add, and the mirror
    // axes. This only builds the preview; the model is never touched.
    buildSymmetryPreview();
    s.symmetryGhostPts = &symmetryGhostPts;
    buildStampPreview();
    s.stampTool = (tool == Stamp);
    s.stampPreviewPts = &stampPreviewPts;
    s.measureTool = (tool == Measure);
    s.measureShown = measureShown;
    s.measureDragging = measureDragging;
    s.measureA = measureA;
    s.measureB = measureB;
    s.measureLabel = measureShown ? measureReadoutText() : juce::String();
    s.snapMarkerShown = snapMarkerShown;
    s.snapMarkerPos = snapMarkerPos;
    s.snapMarkerLabel = snapMarkerShown ? snapMarkerLabel : juce::String();
    s.symmetryShowTimeAxis = symmetryShowTimeAxis;
    s.symmetryTimeAxisX = symmetryTimeAxisX;
    s.symmetryShowPitchAxis = symmetryShowPitchAxis;
    s.symmetryPitchAxisY = symmetryPitchAxisY;

    // the transport
    s.hasPlayhead = (playheadSec != nullptr && page != nullptr);
    s.playhead = playheadNow();
    s.isPlaying = isPlaying;
    s.scrubbing = scrubbing;
    if (! pitchTracePreview.empty()) s.pitchTrace = &pitchTracePreview;
    s.generatorPreviewArcs = &generatorPreviewArcs;

    if (showGuides && page != nullptr && referencePages != nullptr && referenceLayer != nullptr
        && referenceLayer->onionEnabled)
    {
        const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
        s.onionPage = referenceLayer->resolve (*referencePages, page->id);
        s.onionOpacity = referenceLayer->opacity;
        upic::score_render::paint (g, s);
    }
    else
        upic::score_render::paint (g, s);
}

void ScoreEditor::resized()
{ repaint(); }

void ScoreEditor::beginArcMenu (juce::Point<float> pos)
{
        int id = hitTester().pickArc (pos);
        if (id < 0 && tool == Select && selectTool->boxHit (pos)) id = getSelectedArc();
        if (id >= 0)
        {
                // D3: a right-click on one of several selected arcs keeps the
                // selection, so commands over a pair (Join selected arcs) can
                // be reached from the menu.
                if (! isSel (id)) setSelectedArc (id);
                touchArc (id);
                if (onSelect) onSelect (id);
                repaint();
                showArcMenu (id);
        }
        else
        {
                selArcs.clear();
                repaint();
                if (onSelect) onSelect (-1);
        }
}

void ScoreEditor::mouseDown(const juce::MouseEvent& e)
{
        if (!page) return;
        drawingToneCancelled = false;
        grabKeyboardFocus(); // so Del/Ctrl+A/arrows reach keyPressed()
        lastMouse = e.position;

        // --- multi-touch (tablet/phone): 1st finger behaves like the mouse;
        //     a 2nd finger switches to the pinch/pan view gesture ---
        if (e.source.isTouch())
        {
            touchSeen = true;
            upsertTouch(e);
            if (touches.size() >= 2) { beginPinch(); return; }
            touchDownMs = juce::Time::getMillisecondCounter();
            touchDownPos = e.position;
        }

        lastPointer = classifyPointer (e.source.isPen(), e.source.isTouch());

        auto r = plotArea();
        if (! r.contains (e.position)
            && ! (lastPointer == PointerKind::pen
                  && getLocalBounds().toFloat().contains (e.position)))
        {
            // U7: the tablet's field is the page, so a pen that touches in the
            // margin begins its stroke at the nearest point of the page (the
            // landing is clamped in pointerInput). A mouse or a finger is
            // dropped outside the plot exactly as it always was.
            return;
        }

        if (underlayBoundsArmed)
        {
            if (e.mods.isRightButtonDown()) cancelUnderlayBounds();
            else underlayStart = clampToPlot (e.position);
            repaint();
            return;
        }

        // v1.25: drag the playhead by its top triangle
        if (! e.mods.isRightButtonDown() && playheadHandleRect().contains(e.position)
            && (tool != Points || ! hitTester().pickPoint (e.position)))
        {
            scrubbing = true;
            scrubDragged = false;
            freezeAfterDrag = false;
            lastDragMs = juce::Time::getMillisecondCounterHiRes();
            startTimer(40);
            scrubTo(e.position.x);
            if (onScrubFreezeStart != nullptr)
                onScrubFreezeStart(xToTime(e.position.x));
            return;
        }

        // centre line: press inside the scrub target (any tool)
        if (tool != Points && ! e.mods.isRightButtonDown() && timeStripHitRect().contains(e.position)
            && (tool != Select || ! selectTool->boxHit (e.position)))
        {
            scrubbing = true;
            scrubDragged = false;
            freezeAfterDrag = false;
            lastDragMs = juce::Time::getMillisecondCounterHiRes();
            startTimer(40);
            scrubTo(e.position.x);
            if (onScrubFreezeStart != nullptr)
                onScrubFreezeStart(xToTime(e.position.x));
            return;
        }

        // R5.4: the tool decides what a press means. The tool that takes the
        // gesture owns it until the pointer is released (the bodies are in
        // Source/ScoreEditingTools.h).
        gestureTool = activeTool();
        if (gestureTool != nullptr)
        {
            gestureTool->begin (pointerInput (e));
            updateDrawingTone (e, false);
            const bool geomTool = (tool == Draw || tool == SineStroke || tool == Line
                                   || tool == Polyline || tool == Shape);
            if (geomTool && ! e.mods.isRightButtonDown())
            {
                updateGeometrySnapHover (e.position);
                repaint();
            }
        }
    }

void ScoreEditor::mouseDrag(const juce::MouseEvent& e)
{
        if (!page) return;
        lastMouse = e.position;

        if (e.source.isTouch())
        {
            upsertTouch(e);
            if (touches.size() >= 2 || pinchMode) { updatePinch(); return; }
        }

        if (underlayStart)
        {
            underlayPreview = juce::Rectangle<float> (*underlayStart, clampToPlot (e.position));
            repaint();
            return;
        }
        if (underlayBoundsArmed) return;

        if (scrubbing) {
            if (! scrubDragged) {
                scrubDragged = true;
                if (onScrubFreezeCancel != nullptr) onScrubFreezeCancel();
            } else if (freezeAfterDrag) {
                freezeAfterDrag = false;
                if (onScrubFreezeCancel != nullptr) onScrubFreezeCancel();
            }
            lastDragMs = juce::Time::getMillisecondCounterHiRes();
            scrubTo(e.position.x); // also publishes the scrub preview/rate
            return;
        }

        // R5.4: the tool that began the gesture follows the pointer.
        if (gestureTool != nullptr)
        {
            gestureTool->update (pointerInput (e));
            updateDrawingTone (e, true);
            if (tool != Measure && (tool == Draw || tool == SineStroke || tool == Line
                                    || tool == Polyline || tool == Shape))
            {
                juce::Point<float> preview = e.position;
                if (tool == Line && lineAnchor) preview = lastMouse;
                else if (tool == Polyline && polylineHover) preview = *polylineHover;
                else if (tool == Shape && shapeHover) preview = *shapeHover;
                updateGeometrySnapHover (preview);
                repaint();
            }
        }
    }

void ScoreEditor::mouseUp(const juce::MouseEvent& e)
{
        stopDrawingTone();
        if (!page) { cancelInteraction(); touches.clear(); pinchMode = false; gestureTool = nullptr; return; }

        if (e.source.isTouch())
        {
            const bool wasPinch = pinchMode;
            removeTouch(e.source.getIndex());
            if (touches.size() < 2) { pinchMode = false; }
            if (wasPinch) { repaint(); return; } // gesture consumed: no click/commit
            if (underlayBoundsArmed) { finishUnderlayBounds (e.position); return; }

            // long-press in Select/Zone tool = context menu (the touch twin of right-click)
            if (! scrubbing && ! drawing && ! movingArc && ! drawingZone
                && (tool == Select || tool == Zone)
                && juce::Time::getMillisecondCounter() - touchDownMs >= 450
                && (e.position - touchDownPos).getDistanceFromOrigin() < 8.0f)
            {
                showTouchMenu(e.position);
                return;
            }
        }

        if (underlayBoundsArmed) { finishUnderlayBounds (e.position); return; }
        if (scrubbing) {
            stopTimer();
            const bool wasDrag = scrubDragged;
            scrubbing = false;
            scrubDragged = false;
            freezeAfterDrag = false;
            if (! wasDrag) {
                if (onScrubFreezeStop != nullptr) onScrubFreezeStop();
            } else {
                if (freezeAfterDrag) { /* already stopped? */ }
                // ensure any freeze tail stops
                if (onScrubFreezeStop != nullptr) onScrubFreezeStop();
            }
            repaint();
            return;
        }

        // R5.4: the tool that began the gesture finishes it.
        if (gestureTool != nullptr) gestureTool->end (pointerInput (e));
        gestureTool = nullptr;
        if (tool != Measure && snapMarkerShown)
        {
            clearGeometrySnapMarker();
            repaint();
        }
    }

// U11: the selection, stepped without the pointer. Ctrl+Left and Ctrl+Right
// move it through the page in the order the arcs sound, and the arc that lands
// is announced in the one sentence the pointer's readout and the printed
// listing give (upic::arcReading). A blind workshop cannot see which line is
// highlighted, so the canvas has to say it out loud as the selection moves.
bool ScoreEditor::stepSelection (int dir)
{
    if (page == nullptr || page->arcs.empty()) return false;

    std::vector<const upic::Arc*> order;
    for (const auto& a : page->arcs)
        if (! a.points.empty()) order.push_back (&a);
    std::sort (order.begin(), order.end(),
               [] (const upic::Arc* x, const upic::Arc* y)
               { return x->points.front().t < y->points.front().t; });
    if (order.empty()) return false;

    const int cur = getSelectedArc();
    int at = dir >= 0 ? -1 : (int) order.size();
    for (int i = 0; i < (int) order.size(); ++i)
        if (order[(size_t) i]->id == cur) { at = i; break; }

    const int next = at + (dir >= 0 ? 1 : -1);
    if (next < 0 || next >= (int) order.size()) return false;

    const upic::Arc& landed = *order[(size_t) next];
    setSelectedArc (landed.id);
    if (onSelect) onSelect (landed.id);
    cursorReading = upic::arcReading (landed);
    juce::AccessibilityHandler::postAnnouncement (
        cursorReading, juce::AccessibilityHandler::AnnouncementPriority::medium);
    repaint();
    return true;
}

bool ScoreEditor::keyPressed(const juce::KeyPress& k)
{
        const bool cmd = k.getModifiers().isCommandDown();
        const bool shift = k.getModifiers().isShiftDown();
        const int code = k.getKeyCode();
        if (code == juce::KeyPress::escapeKey)
        {
            drawingToneCancelled = true;
            stopDrawingTone();
        }

        if (underlayBoundsArmed && code == juce::KeyPress::escapeKey)
        {
            cancelUnderlayBounds();
            repaint();
            return true;
        }
        if (tool == Points && pointsTool->keyPressed (k)) return true;
        if (tool == Select)
        {
            if (code == juce::KeyPress::escapeKey)
            {
                if (selectTool->cancelBoxDrag() || movingArc)
                {
                    if (movingArc) selectTool->cancel();
                    gestureTool = nullptr;
                    repaint();
                    return true;
                }
            }
            if (layoutShortcut (k)) return true;
        }

        // D1: while a polyline is being placed, its keys own the gesture.
        if (polylineInProgress())
        {
            if (code == juce::KeyPress::escapeKey) { cancelPolyline(); return true; }
            if (code == juce::KeyPress::returnKey) { finishPolyline(); return true; }
            if (code == juce::KeyPress::backspaceKey) { removeLastPolylineVertex(); return true; }
        }

        // D2: while a shape is being placed, its keys own the gesture.
        if (shapeInProgress())
        {
            if (code == juce::KeyPress::escapeKey) { cancelShape(); return true; }
            if (code == juce::KeyPress::returnKey)
            {
                if ((int) shapePts.size() >= 3) finishShape();
                return true;
            }
            if (code == juce::KeyPress::backspaceKey) { removeLastShapePoint(); return true; }
        }

        // D6: Esc clears the Measure tool's overlay.
        if (code == juce::KeyPress::escapeKey && measureShown)
        {
            clearMeasure();
            return true;
        }

        if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        {
            if (tool == Zone && selectedZone >= 0) { deleteZone(selectedZone); return true; }
            if (! selArcs.empty()) { deleteSelected(); return true; }
            return false;
        }
        if (cmd && (code == 'A' || code == 'a')) { selectAll(); if (onSelect) onSelect(getSelectedArc()); return true; }
        if (cmd && (code == 'D' || code == 'd')) { if (! selArcs.empty()) duplicateSelected(); return true; }
        // v1.33.4 (L15, part 2): the undo and redo keys. The editor has the
        // keyboard focus while the user draws, so it hands them to the app.
        if (cmd && (code == 'Z' || code == 'z'))
        {
            if (shift) { if (onRedo) onRedo(); }
            else       { if (onUndo) onUndo(); }
            return true;
        }
        if (cmd && (code == 'Y' || code == 'y')) { if (onRedo) onRedo(); return true; }

        // U11: with Ctrl held the arrows step the *selection* instead of moving
        // what is selected, so the canvas is steppable without the pointer.
        if (cmd && (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey
                 || code == juce::KeyPress::upKey   || code == juce::KeyPress::downKey))
            return stepSelection (code == juce::KeyPress::leftKey
                                  || code == juce::KeyPress::upKey ? -1 : 1);

        // arrow nudge: fine steps, Shift = grid-sized time / octave pitch
        const bool arrow = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey
                        || code == juce::KeyPress::upKey   || code == juce::KeyPress::downKey;
        if (arrow && ! selArcs.empty())
        {
            double dt = 0.0; int dsemi = 0;
            if (shift && timeGrid > 0) dt = 1.0 / timeGrid;
            else if (shift) dt = 0.25;
            if (code == juce::KeyPress::leftKey)  dt = -dt;
            if (code == juce::KeyPress::leftKey  || code == juce::KeyPress::rightKey)
            {
                if (! shift) dt = (code == juce::KeyPress::rightKey ? 0.02 : -0.02);
                nudgeSelected(dt, 0);
            }
            else
            {
                dsemi = (code == juce::KeyPress::upKey) ? (shift ? 12 : 1)
                                                       : (shift ? -12 : -1);
                nudgeSelected(0.0, dsemi);
            }
            return true;
        }
        return false;
    }

void ScoreEditor::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
        if (! page) return;
        const float d = (std::abs(w.deltaY) >= std::abs(w.deltaX)) ? w.deltaY : w.deltaX;
        if (upic::exactlyEqual (d, 0.0f)) return;
        const double dur = page->durationSec;
        constexpr double kStep = 1.12;

        if (e.mods.isCommandDown() && ! e.mods.isShiftDown())
        {
            // Ctrl+wheel: zoom time around the cursor
            const double tCur = xToTime(e.position.x);
            const double oldZoom = timeZoom;
            timeZoom = juce::jlimit(1.0, 16.0, timeZoom * (d > 0 ? kStep : 1.0 / kStep));
            timeOffset = tCur - (tCur - timeOffset) * (timeZoom / oldZoom);
        }
        else if (e.mods.isShiftDown())
        {
            // Shift+wheel: pan time
            timeOffset -= (double) d * 0.12 * dur / timeZoom;
        }
        else if (e.mods.isAltDown())
        {
            // Alt+wheel: zoom pitch around the cursor
            auto r = plotArea();
            const double sN = 1.0 - juce::jlimit(0.0f, 1.0f,
                        (e.position.y - r.getY()) / juce::jmax(1.0f, r.getHeight()));
            const double nCur = sN / freqZoom + freqOffset;
            const double oldZoom = freqZoom;
            freqZoom = juce::jlimit(1.0, 8.0, freqZoom * (d > 0 ? kStep : 1.0 / kStep));
            freqOffset = nCur - (nCur - freqOffset) * (freqZoom / oldZoom);
        }
        else
        {
            // plain wheel: pan pitch (window bottom moves in norm space)
            freqOffset += (double) d * 0.10 / freqZoom;
        }

        timeOffset = juce::jlimit(0.0, juce::jmax(0.0, dur - dur / timeZoom), timeOffset);
        freqOffset = juce::jlimit(0.0, juce::jmax(0.0, 1.0 - 1.0 / freqZoom), freqOffset);
        repaint();
    }

void ScoreEditor::setPlaying(bool p)
{ isPlaying = p; repaint(); }

double ScoreEditor::playheadNow() const
{
        if (playheadGetter != nullptr) return playheadGetter();
        return playheadSec != nullptr ? *playheadSec : 0.0;
    }

float ScoreEditor::pressureOf(const juce::MouseEvent& e)
{
        return (e.isPressureValid() && e.pressure > 0.0f)
                 ? juce::jlimit(0.02f, 1.0f, e.pressure) : 1.0f;
    }

float ScoreEditor::curPress(const juce::MouseEvent& e) const
{ return recordPressure ? pressureOf(e) : 1.0f; }

juce::Rectangle<float> ScoreEditor::plotArea() const
{
        auto b = getLocalBounds().toFloat();
        b.removeFromTop(4); b.removeFromBottom(6); b.removeFromLeft(6); b.removeFromRight(6);
        return b;
    }

juce::Point<float> ScoreEditor::clampToPlot (juce::Point<float> p) const
{
        const auto r = plotArea();
        return { juce::jlimit (r.getX(), r.getRight(), p.x),
                 juce::jlimit (r.getY(), r.getBottom(), p.y) };
}

bool ScoreEditor::polylineInProgress() const
{
        return ! polylinePts.empty();
}

juce::Rectangle<float> ScoreEditor::timeStripRect() const
{
        auto r = plotArea();
        const float cy = r.getCentreY();
        return { r.getX(), cy - 7.0f, r.getWidth(), 14.0f };
    }

juce::Rectangle<float> ScoreEditor::timeStripHitRect() const
{
        auto s = timeStripRect();
        const float h = touchSeen ? 6.0f : 4.0f;
        return { s.getX(), s.getY(), s.getWidth(), h };
    }

void ScoreEditor::upsertTouch(const juce::MouseEvent& e)
{
        for (auto& t : touches)
            if (t.id == e.source.getIndex()) { t.pos = e.position; return; }
        touches.push_back({ e.source.getIndex(), e.position });
    }

void ScoreEditor::removeTouch(int id)
{
        touches.erase(std::remove_if(touches.begin(), touches.end(),
                                     [&](const TouchPt& t){ return t.id == id; }),
                      touches.end());
    }

juce::Point<float> ScoreEditor::touchCentroid() const
{
        if (touches.empty()) return {};
        juce::Point<float> s;
        for (auto& t : touches) s += t.pos;
        return s / (float) touches.size();
    }

float ScoreEditor::touchSpread() const
{
        if (touches.empty()) return 1.0f;
        const auto c = touchCentroid();
        float sum = 0.0f;
        for (auto& t : touches) sum += (t.pos - c).getDistanceFromOrigin();
        return juce::jmax(1.0f, sum / (float) touches.size());
    }

void ScoreEditor::cancelInteraction()
{
        stopDrawingTone();
        cancelUnderlayBounds();
        // R5.4: the tool that began the gesture gives it up (it undoes what
        // it did and closes its transaction); the canvas keeps the model and
        // the commands.
        //
        // R5.5: the transaction is closed and dropped - a gesture that was
        // cancelled produces no command, so the document ends where it
        // started.
        if (gestureTool != nullptr) gestureTool->cancel();
        gestureTool = nullptr;
        if (polylineInProgress()) cancelPolyline();
        if (shapeInProgress()) cancelShape();
        if (cutTool) cutTool->cancel();
        if (stampTool) stampTool->cancel();
        if (measureTool) measureTool->cancel();
        clearGeometrySnapMarker();
        angleLockedGesture = false;
        scrubbing = false;
    }

void ScoreEditor::beginPinch()
{
        if (pinchMode || touches.size() < 2) return;
        cancelInteraction();
        auto r = plotArea();
        pinchCentroid0  = touchCentroid();
        pinchDist0      = touchSpread();
        pinchTime0      = xToTime(pinchCentroid0.x);
        pinchTimeZoom0  = timeZoom;
        pinchFreqZoom0  = freqZoom;
        const double sN0 = 1.0 - juce::jlimit(0.0, 1.0,
            (double) ((pinchCentroid0.y - r.getY()) / juce::jmax(1.0f, r.getHeight())));
        pinchNorm0 = sN0 / freqZoom + freqOffset;   // pitch under the fingers
        pinchMode = true;
        repaint();
    }

void ScoreEditor::updatePinch()
{
        beginPinch(); // idempotent: also starts one if the flag got cleared
        if (! page || ! pinchMode) return;
        auto r = plotArea();
        const auto c = touchCentroid();
        const double ratio = (double) (touchSpread() / pinchDist0);
        const double ntz = juce::jlimit(1.0, 16.0, pinchTimeZoom0 * ratio);
        const double nfz = juce::jlimit(1.0,  8.0, pinchFreqZoom0 * ratio);
        const double dur = page->durationSec;
        const double invW = 1.0 / juce::jmax(1.0f, r.getWidth());
        const double invH = 1.0 / juce::jmax(1.0f, r.getHeight());
        const double u = juce::jlimit(0.0, 1.0, (double) ((pinchCentroid0.x - r.getX()) * invW));

        timeZoom = ntz;
        const double panDx = (double) (c.x - pinchCentroid0.x);
        timeOffset = pinchTime0 - u * dur / ntz - panDx * dur * invW / ntz;
        timeOffset = juce::jlimit(0.0, juce::jmax(0.0, dur - dur / ntz), timeOffset);

        const double sN0 = 1.0 - juce::jlimit(0.0, 1.0,
            (double) ((pinchCentroid0.y - r.getY()) * invH));
        const double sNnew = juce::jlimit(0.0, 1.0,
            sN0 - (double) (c.y - pinchCentroid0.y) * invH);
        freqZoom = nfz;
        freqOffset = juce::jlimit(0.0, juce::jmax(0.0, 1.0 - 1.0 / nfz),
                                  pinchNorm0 - sNnew / nfz);
        repaint();
    }

void ScoreEditor::showTouchMenu(juce::Point<float> pos)
{
        if (tool == Zone)
        {
            const int zid = hitTester().pickZone(pos);
            selectedZone = zid;
            repaint();
            if (zid >= 0) showZoneMenu(zid);
            return;
        }
        const int id = hitTester().pickArc(pos);
        if (id >= 0)
        {
            setSelectedArc(id);
            if (onSelect) onSelect(id);
            repaint();
            showArcMenu(id);
            return;
        }
        juce::PopupMenu m;
        m.addItem(1, "Select all arcs");
        juce::Component::SafePointer<ScoreEditor> sp(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                        [sp](int result)
        {
            if (sp == nullptr || result != 1) return;
            sp->selectAll();
            if (sp->onSelect) sp->onSelect(sp->getSelectedArc());
            sp->repaint();
        });
    }

juce::Rectangle<float> ScoreEditor::zoneScreenRect() const
{
        return { juce::jmin(zoneStart.x, zoneCur.x), juce::jmin(zoneStart.y, zoneCur.y),
                 std::abs(zoneCur.x - zoneStart.x), std::abs(zoneCur.y - zoneStart.y) };
    }

juce::Rectangle<float> ScoreEditor::zoneRect(const upic::SieveZone& z) const
{
    return coordinateMapper().zoneRect (z);
}

juce::String ScoreEditor::toolName() const
{
        switch (tool) { case Draw: return "Draw"; case Line: return "Line"; case SineStroke: return "Sine";
                        case Select: return "Select"; case Erase: return "Erase"; case Zone: return "Zone";
                        case Polyline: return "Polyline"; case Shape: return "Shape";
                        case Cut: return "Cut"; case Stamp: return "Stamp"; case Measure: return "Measure"; case Points: return "Points"; }
        return "?";
    }

bool ScoreEditor::arcInLayer(const upic::Arc& a) const
{ return a.mode == layer; }

bool ScoreEditor::arcInLayer(int id) const
{
        if (! page) return false;
        for (auto& a : page->arcs) if (a.id == id) return arcInLayer(a);
        return false;
    }

bool ScoreEditor::isSel(int id) const
{ return std::find(selArcs.begin(), selArcs.end(), id) != selArcs.end(); }

juce::Rectangle<float> ScoreEditor::marqueeRect() const
{
        const float x0 = juce::jmin(marqueeStart.x, marqueeCur.x);
        const float x1 = juce::jmax(marqueeStart.x, marqueeCur.x);
        const float y0 = juce::jmin(marqueeStart.y, marqueeCur.y);
        const float y1 = juce::jmax(marqueeStart.y, marqueeCur.y);
        return { x0, y0, juce::jmax(1.0f, x1 - x0), juce::jmax(1.0f, y1 - y0) };
    }

int ScoreEditor::curMode() const
{ return layer; }

upic::Arc* ScoreEditor::findArc(int id)
{
        if (!page) return nullptr;
        for (auto& a : page->arcs) if (a.id == id) return &a;
        return nullptr;
    }

//==============================================================================
// R5.3: the hit tester.
//
// The editor asks the hit tester what is under the cursor; the hit tester
// answers from the mapper, the page, the layer and the touch's grab band.
// The editor acts on the answer - it keeps the gesture.
upic::score_hit_test::ScoreHitTester ScoreEditor::hitTester() const
{
    upic::score_hit_test::ScoreHitTester h;
    h.mapper = coordinateMapper();
    h.page = page;
    h.layer = layer;
    h.touchSeen = touchSeen;
    return h;
}

upic::SieveZone* ScoreEditor::findZone(int id)
{
    if (! page) return nullptr;
    for (auto& z : page->zones) if (z.id == id) return &z;
    return nullptr;
}

void ScoreEditor::beginZoneDrag(juce::Point<float> pos)
{
        const int zid = hitTester().pickZone (pos);
        if (zid < 0) return;
        auto* z = findZone (zid);
        if (z == nullptr) return;
        zoneHandle = hitTester().zoneHandleAt (*z, pos);
        draggingZone = true;
        zoneDragId = zid;
        zoneDragStart = pos;
        zoneDragT0 = z->t0; zoneDragT1 = z->t1;
        zoneDragF0 = z->f0; zoneDragF1 = z->f1;
        // v1.33.4 (L15, part 2): the whole drag is one undo step
        // R5.5: the transaction goes through the canvas's own door.
        beginGesture ("Move the sieve zone");
    }

void ScoreEditor::dragZoneTo(juce::Point<float> pos)
{
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        if (auto* z = findZone (zoneDragId))
        {
            const double t = xToTime (pos.x);
            const double f = yToFreq (pos.y);
            double t0 = zoneDragT0, t1 = zoneDragT1;
            double f0 = zoneDragF0, f1 = zoneDragF1;
            switch (zoneHandle)
            {
                case 1: t0 = t; break;
                case 2: t1 = t; break;
                case 3: f0 = f; break;
                case 4: f1 = f; break;
                case 5: t0 = t; f0 = f; break;
                case 6: t1 = t; f0 = f; break;
                case 7: t0 = t; f1 = f; break;
                case 8: t1 = t; f1 = f; break;
                default:
                {
                    // move: the whole zone follows the pointer
                    const double dt = t - xToTime (zoneDragStart.x);
                    const double f0p = juce::jmax (1.0, yToFreq (zoneDragStart.y));
                    const double f1p = juce::jmax (1.0, yToFreq (pos.y));
                    const double ratio = f1p / f0p;
                    t0 = zoneDragT0 + dt; t1 = zoneDragT1 + dt;
                    f0 = zoneDragF0 * ratio; f1 = zoneDragF1 * ratio;
                    break;
                }
            }
            // keep the zone inside the page and inside its interval
            const double lo = juce::jmin (t0, t1), hi = juce::jmax (t0, t1);
            const double flo = juce::jmin (f0, f1), fhi = juce::jmax (f0, f1);
            if (hi - lo > 0.02 && fhi > flo * 1.0001)
            {
                z->t0 = juce::jlimit (0.0, page->durationSec, lo);
                z->t1 = juce::jlimit (0.0, page->durationSec, hi);
                z->f0 = juce::jlimit (ambitusLo(), ambitusHi(), flo);
                z->f1 = juce::jlimit (ambitusLo(), ambitusHi(), fhi);
            }
        }
    }

namespace
{
    using LayoutCommand = upic::arc_layout::Command;
    constexpr int harmonicMenuItem = 62;

    constexpr struct
    {
        LayoutCommand command;
        char key;
        const char* text;
        size_t minimumSelection;
        bool needsGrid;
    } selectionLayoutCommands[] {
        { LayoutCommand::playhead,   'L', "Align starts to playhead", 1, false },
        { LayoutCommand::grid,       'G', "Align starts to time grid", 1, true },
        { LayoutCommand::earliest,   'J', "Align starts to each other", 2, false },
        { LayoutCommand::distribute, 'E', "Distribute starts evenly", 3, false },
        { LayoutCommand::quantise,   'Q', "Quantise starts to time grid", 1, true },
        { LayoutCommand::array,      'R', "Array / echo...", 1, false }
    };

    std::optional<double> arrayParameter (const juce::String& text)
    {
        const auto trimmed = text.trim();
        const auto* start = trimmed.toRawUTF8();
        char* end = nullptr;
        const double value = std::strtod (start, &end);
        if (end == start || *end != '\0' || ! std::isfinite (value)) return {};
        return value;
    }
}

upic::ArcRefs ScoreEditor::layoutSelection()
{
        upic::ArcRefs arcs;
        if (! page) return arcs;
        for (auto& arc : page->arcs)
            if (arcInLayer (arc) && isSel (arc.id) && ! arc.points.empty()) arcs.push_back (&arc);
        return arcs;
}

bool ScoreEditor::layoutShortcut (const juce::KeyPress& key)
{
        const auto mods = key.getModifiers();
        if (! mods.isShiftDown() || ! (mods.isCommandDown() || mods.isCtrlDown()) || mods.isAltDown())
            return false;
        const int code = key.getKeyCode();
        if (code == 'H' || code == 'h')
        {
            showHarmonicsDialog();
            return true;
        }
        for (const auto& entry : selectionLayoutCommands)
        {
            if (code != entry.key && code != entry.key + ('a' - 'A')) continue;
            layoutArcs (entry.command);
            return true;
        }
        return false;
}

void ScoreEditor::layoutArcs (LayoutCommand command)
{
        if (selectTool->cancelBoxDrag() && gestureTool == selectTool.get()) gestureTool = nullptr;
        if (movingArc && gestureTool == selectTool.get())
        {
            selectTool->cancel();
            gestureTool = nullptr;
        }
        const auto arcs = layoutSelection();
        const auto entry = std::find_if (std::begin (selectionLayoutCommands), std::end (selectionLayoutCommands),
                                        [command] (const auto& row) { return row.command == command; });
        if (entry == std::end (selectionLayoutCommands) || arcs.size() < entry->minimumSelection) return;
        if (entry->needsGrid && timeGrid <= 0.0)
        {
            notice ("Set a time grid first");
            return;
        }
        if (command == LayoutCommand::array)
        {
            showArrayDialog();
            return;
        }

        std::vector<upic::arc_layout::Timing> timings;
        for (const auto* arc : arcs) timings.push_back ({ arc->startTime(), arc->endTime() });
        const double playhead = playheadNow();
        if (command == LayoutCommand::playhead && ! std::isfinite (playhead)) return;
        const auto starts = upic::arc_layout::starts (timings, command, page->durationSec, playhead, timeGrid);
        std::vector<double> shifts;
        for (size_t i = 0; i < arcs.size(); ++i) shifts.push_back (starts[i] - timings[i].start);
        if (std::none_of (shifts.begin(), shifts.end(), [] (double dt) { return std::abs (dt) > 1e-12; })) return;
        beginGesture (entry->text);
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            for (size_t i = 0; i < arcs.size(); ++i)
            {
                if (std::abs (shifts[i]) <= 1e-12) continue;
                for (auto& point : arcs[i]->points)
                    point.t = std::clamp (point.t + shifts[i], 0.0, page->durationSec);
            }
        }
        notify();
        commitGesture();
}

void ScoreEditor::showArrayDialog()
{
        auto* window = new juce::AlertWindow ("Array / echo", "Count includes the original selection.",
                                              juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor ("count", "1", "Count");
        window->addTextEditor ("interval", juce::String (timeGrid > 0.0 ? 1.0 / timeGrid : 0.25, 6), "Interval (seconds)");
        window->addTextEditor ("pitch", "0", "Pitch step (semitones)");
        window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
        window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<ScoreEditor> safe (this);
        const juce::Component::SafePointer<juce::AlertWindow> dialog (window);
        const auto context = layoutContext;
        const auto selected = selArcs;
        window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, dialog, context, selected] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr
                || safe->layoutContext != context || safe->selArcs != selected) return;
            const auto count = arrayParameter (dialog->getTextEditorContents ("count"));
            const auto interval = arrayParameter (dialog->getTextEditorContents ("interval"));
            const auto pitch = arrayParameter (dialog->getTextEditorContents ("pitch"));
            if (! count || *count < 1.0 || ! upic::exactlyEqual (*count, std::floor (*count))
                || *count > upic::limits::kMaxArcsPerPage || ! interval || *interval < 0.0
                || ! pitch || std::abs (*pitch) > 120.0)
            {
                safe->notice ("Enter a whole count of 1 to 4000, a nonnegative interval and a pitch step within 120 semitones");
                return;
            }
            safe->arrayArcs ((int) *count, *interval, *pitch);
        }), true);
}

void ScoreEditor::showHarmonicsDialog()
{
        if (selArcs.size() != 1)
        {
            notice ("Select one arc to generate its harmonics");
            return;
        }
        const int sourceId = selArcs.front();
        const auto* source = findArc (sourceId);
        if (! source || ! arcInLayer (*source) || source->points.empty()) return;

        auto* window = new juce::AlertWindow ("Generate harmonics", "Create a group of copies from the selected arc.",
                                              juce::MessageBoxIconType::NoIcon, this);
        juce::StringArray harmonics;
        for (int i = upic::minHarmonic; i <= upic::maxHarmonic; ++i) harmonics.add (juce::String (i));
        window->addComboBox ("highest", harmonics, "Highest harmonic");
        window->getComboBoxComponent ("highest")->setSelectedId (8 - upic::minHarmonic + 1, juce::dontSendNotification);
        window->addComboBox ("fundamental", { "Omit", "Include a copy" }, "Fundamental");
        window->getComboBoxComponent ("fundamental")->setSelectedId (1, juce::dontSendNotification);
        window->addTextEditor ("name", "Harmonics", "Group name");
        window->addButton ("Generate", 1, juce::KeyPress (juce::KeyPress::returnKey));
        window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<ScoreEditor> safe (this);
        const juce::Component::SafePointer<juce::AlertWindow> dialog (window);
        const auto context = layoutContext;
        window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, dialog, context, sourceId] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || safe->layoutContext != context
                || safe->selArcs.size() != 1 || safe->selArcs.front() != sourceId) return;
            const int highest = dialog->getComboBoxComponent ("highest")->getSelectedId() + upic::minHarmonic - 1;
            const bool include = dialog->getComboBoxComponent ("fundamental")->getSelectedId() == 2;
            safe->generateHarmonics (highest, include, dialog->getTextEditorContents ("name"));
        }), true);
}

bool ScoreEditor::generateHarmonics (int highest, bool includeFundamental, const juce::String& name)
{
        if (! page || selArcs.size() != 1 || highest < upic::minHarmonic || highest > upic::maxHarmonic) return false;
        const auto* source = findArc (selArcs.front());
        if (! source || ! arcInLayer (*source) || source->points.empty()) return false;
        const size_t count = (size_t) (highest - (includeFundamental ? 0 : 1));
        if (count + page->arcs.size() > (size_t) upic::limits::kMaxArcsPerPage
            || page->groups.size() >= (size_t) upic::limits::kMaxGroupsPerPage)
        {
            notice ("The harmonic series would exceed the page's arc or group limit");
            return false;
        }

        // IDs at the codec limit are legal, but counters may still hold the
        // last used ID after loading or after an older group creation path.
        int firstId = std::max (1, page->nextArcId);
        int groupId = std::max (1, page->nextGroupId);
        for (const auto& arc : page->arcs) firstId = std::max (firstId, arc.id + 1);
        for (const auto& group : page->groups) groupId = std::max (groupId, group.id + 1);
        if (firstId > upic::limits::kMaxItemId - (int) count + 1 || groupId > upic::limits::kMaxItemId)
        {
            notice ("The harmonic series would exceed the page's arc or group ID limit");
            return false;
        }

        auto series = upic::generateHarmonicSeries (*source, page->frame(), highest, includeFundamental, firstId);
        upic::ArcGroup group;
        group.id = groupId;
        group.name = name.trim().substring (0, 64);
        if (group.name.isEmpty()) group.name = "Harmonics";
        for (const auto& copy : series.arcs) group.arcIds.push_back (copy.id);
        auto selected = group.arcIds;

        beginGesture ("Generate harmonics");
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            page->arcs.reserve (page->arcs.size() + count);
            page->groups.reserve (page->groups.size() + 1);
            for (auto& copy : series.arcs) page->arcs.push_back (std::move (copy));
            page->groups.push_back (std::move (group));
            page->nextArcId = firstId + (int) count;
            page->nextGroupId = groupId + 1;
        }
        selArcs = std::move (selected);
        touchArc (selArcs.back());
        notify();
        if (onSelect) onSelect (getSelectedArc());
        commitGesture();
        if (series.clamped) notice ("Generated harmonics. Some pitches were clamped to the page range.");
        return true;
}

void ScoreEditor::arrayArcs (int totalCount, double seconds, double semitones)
{
        if (totalCount <= 1 || ! std::isfinite (seconds) || seconds < 0.0
            || ! std::isfinite (semitones) || std::abs (semitones) > 120.0
            || (upic::exactlyEqual (seconds, 0.0) && upic::exactlyEqual (semitones, 0.0))) return;
        const auto arcs = layoutSelection();
        if (arcs.empty()) return;
        const size_t count = arcs.size() * (size_t) (totalCount - 1);
        if (count + page->arcs.size() > (size_t) upic::limits::kMaxArcsPerPage
            || page->nextArcId < 1 || page->nextArcId > upic::limits::kMaxItemId
            || count > (size_t) (upic::limits::kMaxItemId - page->nextArcId + 1))
        {
            notice ("The array would exceed the page's arc or ID limit");
            return;
        }

        const auto frame = page->frame();
        std::vector<upic::Arc> copies;
        std::vector<int> selected;
        copies.reserve (count);
        selected.reserve (count);
        int nextId = page->nextArcId;
        for (int repeat = 1; repeat < totalCount; ++repeat)
        {
            // Offsets beyond the page have the same bounded destination.
            const double offset = std::min (seconds, frame.duration) * repeat;
            for (const auto* source : arcs)
            {
                copies.push_back (upic::arc_layout::arrayCopy (*source, frame, nextId, offset, semitones * repeat));
                selected.push_back (nextId++);
            }
        }
        beginGesture ("Array selected arcs");
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            page->arcs.reserve (page->arcs.size() + copies.size());
            for (auto& copy : copies) page->arcs.push_back (std::move (copy));
            page->nextArcId = nextId;
        }
        selArcs = std::move (selected);
        touchArc (selArcs.back());
        notify();
        if (onSelect) onSelect (getSelectedArc());
        commitGesture();
}

namespace
{
    namespace beautify = upic::curve_beautify;

    struct BeautifyItem
    {
        const char* text;
        const char* label;
        beautify::Options options;
    };

    constexpr int firstBeautifyItem = 70;
    constexpr BeautifyItem beautifyItems[] {
        { "Auto fit", "Beautify drawing", { beautify::Kind::automatic } },
        { "Beautify as line", "Beautify as line", { beautify::Kind::line } },
        { "Beautify as arc", "Beautify as arc", { beautify::Kind::circle } },
        { "Beautify as sine", "Beautify as sine", { beautify::Kind::sine } },
        { "Light", "Beautify as smooth curve", { beautify::Kind::smooth, beautify::Strength::light } },
        { "Medium", "Beautify as smooth curve", { beautify::Kind::smooth, beautify::Strength::medium } },
        { "Heavy", "Beautify as smooth curve", { beautify::Kind::smooth, beautify::Strength::heavy } },
        { "1 px", "Reduce points", { beautify::Kind::reduce, beautify::Strength::medium, 1.0 } },
        { "2 px", "Reduce points", { beautify::Kind::reduce, beautify::Strength::medium, 2.0 } },
        { "4 px", "Reduce points", { beautify::Kind::reduce, beautify::Strength::medium, 4.0 } },
        { "8 px", "Reduce points", { beautify::Kind::reduce, beautify::Strength::medium, 8.0 } }
    };
}

void ScoreEditor::addBeautifyMenu (juce::PopupMenu& menu, bool enabled)
{
        juce::PopupMenu commands, smoothing, reduction;
        for (size_t i = 0; i < std::size (beautifyItems); ++i)
        {
            const auto& item = beautifyItems[i];
            auto& target = item.options.kind == beautify::Kind::smooth ? smoothing
                         : item.options.kind == beautify::Kind::reduce ? reduction : commands;
            target.addItem (firstBeautifyItem + (int) i, item.text);
        }
        commands.addSubMenu ("Beautify as smooth curve", smoothing);
        commands.addSubMenu ("Reduce points", reduction);
        menu.addSubMenu ("Beautify", commands, enabled);
}

bool ScoreEditor::applyBeautify (int command, const BeautifyRanges* ranges)
{
        const int index = command - firstBeautifyItem;
        if (! juce::isPositiveAndBelow (index, (int) std::size (beautifyItems))) return false;
        if (! page) return true;
        const auto& item = beautifyItems[(size_t) index];
        const auto frame = page->frame();
        const auto mapper = coordinateMapper();
        const beautify::Scale scale { mapper.plot.getWidth() * mapper.timeZoom,
                                      mapper.plot.getHeight() * mapper.freqZoom };
        std::map<int, std::vector<upic::ArcPoint>> changes;
        bool refused = false;
        for (const auto& arc : page->arcs)
        {
            if (! arcInLayer (arc)) continue;
            int first = 0, last = (int) arc.points.size() - 1;
            if (ranges != nullptr)
            {
                const auto found = ranges->find (arc.id);
                if (found == ranges->end()) continue;
                first = found->second.first;
                last = found->second.second;
            }
            else if (! isSel (arc.id)) continue;

            if (first < 0 || last <= first || last >= (int) arc.points.size())
            {
                refused = true;
                continue;
            }
            const auto begin = arc.points.begin() + first;
            const auto end = arc.points.begin() + last + 1;
            const size_t outside = arc.points.size() - (size_t) (end - begin);
            const size_t cap = (size_t) upic::limits::kMaxPointsPerArc;
            const auto fit = beautify::rewrite (std::vector<upic::ArcPoint> (begin, end),
                                                 frame, scale, item.options, cap - std::min (cap, outside));
            if (! fit)
            {
                refused = true;
                continue;
            }
            const auto samePoint = [] (const upic::ArcPoint& a, const upic::ArcPoint& b)
            {
                return upic::exactlyEqual (a.t, b.t) && upic::exactlyEqual (a.freq, b.freq) && upic::exactlyEqual (a.i, b.i);
            };
            if (std::equal (fit->points.begin(), fit->points.end(), begin, end, samePoint)) continue;

            auto& rewritten = changes[arc.id];
            rewritten.reserve (outside + fit->points.size());
            rewritten.insert (rewritten.end(), arc.points.begin(), begin);
            rewritten.insert (rewritten.end(), fit->points.begin(), fit->points.end());
            rewritten.insert (rewritten.end(), end, arc.points.end());
            // A legacy range may have been outside the page. Keep the
            // untouched neighbours and never change their relative order.
            if (! std::is_sorted (rewritten.begin(), rewritten.end(),
                                  [] (const upic::ArcPoint& a, const upic::ArcPoint& b) { return a.t < b.t; }))
            {
                changes.erase (arc.id);
                refused = true;
            }
        }

        if (! changes.empty())
        {
            beginGesture (item.label);
            {
                const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
                for (auto& arc : page->arcs)
                    if (auto changed = changes.find (arc.id); changed != changes.end())
                        arc.points = std::move (changed->second);
            }
            if (ranges != nullptr) pointsTool->reset();
            notify();
            commitGesture();
        }
        if (refused) notice (changes.empty() ? "The selection does not have enough suitable points for this fit"
                                             : "Some selected arcs did not have enough suitable points for this fit");
        return true;
}

namespace
{
    constexpr int firstInterpolationItem = 90;
    constexpr const char* interpolationNames[] { "Linear", "Smooth (Catmull-Rom)", "Stepped", "Monotone (PCHIP)" };
}

bool ScoreEditor::setSelectedInterpolation (int mode)
{
        if (! juce::isPositiveAndBelow (mode, (int) std::size (interpolationNames))) return false;
        if (! page) return true;
        const auto inScope = [&] (const upic::Arc& arc) { return arcInLayer (arc) && isSel (arc.id); };
        const auto needsChange = [&] (const upic::Arc& arc) { return inScope (arc) && arc.interp != mode; };
        if (std::none_of (page->arcs.begin(), page->arcs.end(), needsChange)) return true;

        beginGesture ("Set arc interpolation to " + juce::String (interpolationNames[mode]));
        {
            const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
            for (auto& arc : page->arcs)
                if (inScope (arc)) arc.interp = mode;
        }
        notify();
        commitGesture();
        return true;
}

void ScoreEditor::showArcMenu(int id)
{
        touchArc (id);
        juce::PopupMenu m;
        m.addItem(1, "Duplicate");
        const auto count = layoutSelection().size();
        juce::PopupMenu layout;
        for (const auto& entry : selectionLayoutCommands)
        {
#if JUCE_MAC
            const juce::String shortcut = "Cmd+Shift+";
#else
            const juce::String shortcut = "Ctrl+Shift+";
#endif
            const juce::String label = juce::String (entry.text) + "  (" + shortcut + juce::String::charToString ((juce::juce_wchar) entry.key) + ")";
            layout.addItem ((int) entry.command, label, count >= entry.minimumSelection && (! entry.needsGrid || timeGrid > 0.0));
        }
        m.addSubMenu ("Layout", layout, count != 0);
        juce::PopupMenu interpolation;
        int commonMode = -1;
        if (const auto* clicked = findArc (id)) commonMode = clicked->interp;
        if (page && std::any_of (page->arcs.begin(), page->arcs.end(), [&] (const upic::Arc& arc)
            { return arcInLayer (arc) && isSel (arc.id) && arc.interp != commonMode; })) commonMode = -1;
        for (int i = 0; i < (int) std::size (interpolationNames); ++i)
            interpolation.addItem (firstInterpolationItem + i, interpolationNames[i], true, i == commonMode);
        m.addSubMenu ("Interpolation", interpolation, ! selArcs.empty());

        const auto scope = layoutSelection();
        m.addItem (harmonicMenuItem, "Generate harmonics...", selArcs.size() == 1 && scope.size() == 1);
        addBeautifyMenu (m, std::any_of (scope.begin(), scope.end(), [] (const auto* arc) { return arc->points.size() >= 2; }));
        {
            bool muted = false;
            if (auto* a = findArc(id)) muted = a->muted;
            m.addItem(2, muted ? "Unmute" : "Mute");
        }
        m.addItem(3, "Remagnetize (re-apply sieve)");
#if GUERRERO_INTEGRATION
        // Only arcs that actually carry Guerrero provenance get the Guerrero
        // commands. Showing them on a hand-drawn arc - or in a build without the
        // engine - would offer actions that cannot run.
        if (const upic::Arc* menuArc = findArc(id))
            if (menuArc->hasGuerrero)
            {
                m.addItem(6, "Regenerate Guerrero arc (from recipe)");
                m.addItem(7, "Edit Guerrero recipe...");
            }
#endif
        m.addSeparator();
        m.addItem(4, "Delete");
        m.addItem(5, "Select all");
        // D3: join the two selected arcs into one.
        m.addItem(8, "Join selected arcs", selArcs.size() == 2);
        // WP8: the geometric transforms of the drawn curve. The app fills
        // the sub-menu, so the canvas and the File menu show the same items.
        if (fillTransformMenu && onTransformCommand)
            m.addItem(transformMenuItem, "Transform the drawing...");
        // WP9: the Convert As commands - the drawn shape can become a
        // wavetable, an envelope or a frequency table.
        if (fillConvertMenu && onConvertCommand)
            m.addItem(convertMenuItem, "Convert as...");
        juce::Component::SafePointer<ScoreEditor> sp(this);
        const auto context = layoutContext;
        const auto selected = selArcs;
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                        [sp, id, context, selected](int result)
        {
            if (sp == nullptr || result == 0) return;
            if (result >= (int) LayoutCommand::playhead && result <= (int) LayoutCommand::array)
            {
                if (sp->layoutContext == context && sp->selArcs == selected)
                    sp->layoutArcs ((LayoutCommand) result);
                return;
            }
            if (sp->layoutContext == context && sp->selArcs == selected)
            {
                if (result == harmonicMenuItem) { sp->showHarmonicsDialog(); return; }
                if (sp->applyBeautify (result) || sp->setSelectedInterpolation (result - firstInterpolationItem)) return;
            }
            switch (result)
            {
                case 1: sp->duplicateSelected(); break;
                case 2: sp->toggleMuteSelected(); break;
                case 3: sp->remagnetizeSelected(); break;
                case 6: if (sp->onRegenerateGuerrero) sp->onRegenerateGuerrero (id); break;
                case 7: if (sp->onEditGuerreroRecipe) sp->onEditGuerreroRecipe (id); break;
                case 4: sp->setSelectedArc(id); sp->deleteSelected(); break;
                case 5: sp->selectAll(); if (sp->onSelect) sp->onSelect(sp->getSelectedArc()); break;
                case 8: sp->joinSelectedArcs(); break;
                case transformMenuItem:
                {
                    if (! sp->fillTransformMenu || ! sp->onTransformCommand) break;
                    juce::PopupMenu sub;
                    sp->fillTransformMenu(sub, transformMenuBase);
                    juce::Component::SafePointer<ScoreEditor> sp2(sp);
                    sub.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(sp),
                                      [sp2](int r)
                    {
                        if (sp2 == nullptr || r == 0) return;
                        if (r >= transformMenuBase) sp2->onTransformCommand(r - transformMenuBase);
                    });
                    break;
                }
                case convertMenuItem:
                {
                    if (! sp->fillConvertMenu || ! sp->onConvertCommand) break;
                    juce::PopupMenu sub;
                    sp->fillConvertMenu(sub, convertMenuBase);
                    juce::Component::SafePointer<ScoreEditor> sp2(sp);
                    sub.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(sp),
                                      [sp2](int r)
                    {
                        if (sp2 == nullptr || r == 0) return;
                        if (r >= convertMenuBase) sp2->onConvertCommand(r - convertMenuBase);
                    });
                    break;
                }
                default: break;
            }
            sp->repaint();
        });
    }

juce::String ScoreEditor::remaindersText(const std::vector<int>& r)
{
        juce::String s;
        for (size_t i = 0; i < r.size(); ++i)
            s += (i > 0 ? "," : "") + juce::String (r[i]);
        return s;
    }

void ScoreEditor::showZoneMenu(int id)
{
        const upic::SieveZone* z = findZone (id);
        const auto presets = upic::sievePresets();
        auto pct = [](double v) { return juce::String ((int) std::round (v * 100.0)) + "%"; };
        auto sameR = [](const upic::SieveZone* zz, int mm, const std::vector<int>& rr)
        {
            return zz != nullptr && zz->m == mm && zz->remainders == rr;
        };

        juce::PopupMenu m;
        m.addItem (zoneMenuDelete, "Delete zone");
        m.addItem (zoneMenuDeleteAll, "Delete all zones");
        m.addSeparator();

        // v1.33.2: the zone's sieve, time grid and stick are three submenus.
        // The tick shows what the zone actually uses now, so a change (or a
        // no-op) is visible instead of being a guess.
        juce::PopupMenu sieve;
        sieve.addItem (zoneMenuSieveCurrent,
                       "Use the current m" + juce::String (sieveM) + " {"
                           + remaindersText (sieveR) + "}",
                       true, sameR (z, sieveM, sieveR));
        sieve.addItem (zoneMenuSieveOff, "Off (free pitch)", true,
                       z != nullptr && z->remainders.empty());
        sieve.addSeparator();
        for (int i = 0; i < (int) presets.size(); ++i)
            sieve.addItem (zoneMenuSievePreset + i, presets[(size_t) i].name, true,
                           sameR (z, presets[(size_t) i].m, presets[(size_t) i].remainders));
        m.addSubMenu ("Sieve", sieve);

        juce::PopupMenu grid;
        grid.addItem (zoneMenuGridCurrent,
                      "Use the current (" + (timeGrid > 0.0
                          ? juce::String (timeGrid, 0) + "/s" : juce::String ("off")) + ")",
                      true, z != nullptr && std::abs (z->timeGrid - timeGrid) < 1e-9);
        grid.addItem (zoneMenuGridOff, "Off", true, z != nullptr && z->timeGrid <= 0.0);
        grid.addSeparator();
        static const double gridChoices[] = { 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
        for (int i = 0; i < 6; ++i)
            grid.addItem (zoneMenuGridChoice + i, juce::String (gridChoices[i], 0) + "/s",
                          true, z != nullptr && std::abs (z->timeGrid - gridChoices[i]) < 1e-9);
        m.addSubMenu ("Time grid", grid);

        juce::PopupMenu stick;
        stick.addItem (zoneMenuStickFollow, "Follow the global (" + pct (stickiness) + ")",
                       true, z != nullptr && z->stickiness < 0.0);
        stick.addItem (zoneMenuStickCurrent, "Use the current (" + pct (stickiness) + ")",
                       true, z != nullptr && z->stickiness >= 0.0
                               && std::abs (z->stickiness - stickiness) < 1e-9);
        stick.addSeparator();
        static const double stickChoices[] = { 0.0, 0.25, 0.5, 0.75, 1.0 };
        for (int i = 0; i < 5; ++i)
            stick.addItem (zoneMenuStickChoice + i, pct (stickChoices[i]), true,
                           z != nullptr && z->stickiness >= 0.0
                               && std::abs (z->stickiness - stickChoices[i]) < 1e-9);
        m.addSubMenu ("Stickiness", stick);

        juce::Component::SafePointer<ScoreEditor> sp(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                        [sp, id](int result)
        {
            if (sp == nullptr || result == 0) return;
            sp->applyZoneMenu (id, result);
        });
    }

void ScoreEditor::applyZoneMenu(int id, int action)
{
        if (page == nullptr) return;
        if (action == zoneMenuDelete) { deleteZone (id); return; }
        if (action == zoneMenuDeleteAll)
        {
            std::vector<int> ids;
            for (auto& z : page->zones) ids.push_back (z.id);
            for (int zid : ids) deleteZone (zid);
            return;
        }

        bool changed = false;
        {
            const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
            auto* z = findZone (id);
            if (z == nullptr) return;

            if (action == zoneMenuSieveCurrent)
            {
                z->m = sieveM; z->remainders = sieveR; changed = true;
            }
            else if (action == zoneMenuSieveOff)
            {
                z->remainders.clear(); changed = true;
            }
            else if (action >= zoneMenuSievePreset
                     && action < zoneMenuSievePreset + (int) upic::sievePresets().size())
            {
                // copy: the vector returned by sievePresets() is a temporary,
                // so a reference into it would dangle (it freed m/R).
                const auto pr = upic::sievePresets()[(size_t) (action - zoneMenuSievePreset)];
                z->m = pr.m; z->remainders = pr.remainders; changed = true;
            }
            else if (action == zoneMenuGridCurrent)
            {
                z->timeGrid = timeGrid; changed = true;
            }
            else if (action == zoneMenuGridOff)
            {
                z->timeGrid = 0.0; changed = true;
            }
            else if (action >= zoneMenuGridChoice && action < zoneMenuGridChoice + 6)
            {
                static const double gridChoices[] = { 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };
                z->timeGrid = gridChoices[action - zoneMenuGridChoice]; changed = true;
            }
            else if (action == zoneMenuStickFollow)
            {
                z->stickiness = -1.0; changed = true;
            }
            else if (action == zoneMenuStickCurrent)
            {
                z->stickiness = juce::jlimit (0.0, 1.0, stickiness); changed = true;
            }
            else if (action >= zoneMenuStickChoice && action < zoneMenuStickChoice + 5)
            {
                static const double stickChoices[] = { 0.0, 0.25, 0.5, 0.75, 1.0 };
                z->stickiness = stickChoices[action - zoneMenuStickChoice]; changed = true;
            }
        }
        if (changed)
        {
            notify();
            repaint();
        }
    }

bool ScoreEditor::pitchMagnet(int& m, std::vector<int>& R, double t, double f) const
{
        if (! page) return false;
        if (const upic::SieveZone* z = upic::zoneAt(page->zones, t, f))
        {
            m = z->m; R = z->remainders;
            return ! R.empty(); // empty zone remainders = free inside the zone
        }
        if (sieveOn) { m = sieveM; R = sieveR; return ! R.empty(); }
        if (snap)
        {
            // M4: the chromatic magnet is the axis's own steps - the
            // semitones in 12-tone equal temperament (unchanged), the
            // scale's degrees in a tuning.
            m = tuning.degrees();
            R.clear();
            for (int i = 0; i < m; ++i) R.push_back (i);
            return true;
        }
        return false;
    }

double ScoreEditor::nextAllowedPitch(double f, int dir, double t) const
{
        int m = 12; std::vector<int> R;
        if (! pitchMagnet(m, R, t, f))
        {
            // no magnet: one step of the axis up or down - a semitone in
            // 12-tone equal temperament, a degree of the scale in a tuning.
            const double target = tuning.stepToFreq (tuning.freqToStep (f) + (double) dir);
            return juce::jlimit(ambitusLo(), ambitusHi(), target);
        }
        const double n = tuning.freqToStep(f);
        double best = dir > 0 ? 1.0e18 : -1.0e18;
        for (int r : R)
        {
            const double rr = (double) (((r % m) + m) % m);
            double q = std::floor((n - rr) / (double) m);
            double cand = q * m + rr;
            if (dir > 0) { if (cand <= n + 1e-9) cand += m; best = juce::jmin(best, cand); }
            else         { if (cand >= n - 1e-9) cand -= m; best = juce::jmax(best, cand); }
        }
        if (! tuning.stepInRange(best))
            return juce::jlimit(ambitusLo(), ambitusHi(), f); // edge: stay
        return juce::jlimit(ambitusLo(), ambitusHi(), tuning.stepToFreq(best));
    }

double ScoreEditor::nudgePitch(double t, double f, int dSemi) const
{
        if (std::abs(dSemi) == 1) return nextAllowedPitch(f, dSemi > 0 ? 1 : -1, t);
        int m = 12; std::vector<int> R;
        const double raw = f * std::pow(2.0, dSemi / 12.0);
        if (! pitchMagnet(m, R, t, f))
            return juce::jlimit(ambitusLo(), ambitusHi(), raw);
        return juce::jlimit(ambitusLo(), ambitusHi(), upic::sieveQuantizeHz(raw, m, R, tuning));
    }

double ScoreEditor::pageTimeResolution() const
{
        const double dur = page != nullptr ? page->durationSec : 30.0;
        return juce::jmax (0.0, dur / 500.0);   // 500 steps over the page
    }

double ScoreEditor::minPointSpacingSec() const
{ return juce::jmin (0.015, pageTimeResolution()); }

double ScoreEditor::minLineLengthSec() const
{ return juce::jmin (0.05, pageTimeResolution()); }

void ScoreEditor::quantiseArcPoints(upic::Arc& a, const std::vector<bool>& magnetised)
{
        // D7: build the geometry targets once for the whole stroke, and note
        // which points the geometry snapped so the staircase does not double
        // them. Outside the radius the old quantizer runs unchanged.
        const bool geometryActive = snap && snapToGeometry && page != nullptr
                                    && ! angleLockedGesture;
        std::vector<upic::geom_snap::Target> targets;
        if (geometryActive) buildGeometryTargets (targets);
        std::vector<bool> geomSnapped (a.points.size(), false);
        for (size_t i = 0; i < a.points.size(); ++i)
        {
            auto& p = a.points[i];
            if (geometryActive)
            {
                double t = p.t, f = p.freq;
                if (geometrySnapWithTargets (targets, t, f, nullptr))
                {
                    p.t = t; p.freq = f;
                    geomSnapped[i] = true;
                    continue;
                }
            }
            quantizeXY (p.t, p.freq);
        }

        // re-sort: the grid can move a point's time
        std::vector<std::pair<double, size_t>> order;
        order.reserve (a.points.size());
        for (size_t i = 0; i < a.points.size(); ++i) order.emplace_back (a.points[i].t, i);
        std::stable_sort (order.begin(), order.end());
        std::vector<upic::ArcPoint> sorted;
        std::vector<bool> sortedMag;
        std::vector<bool> sortedGeom;
        sorted.reserve (a.points.size());
        for (auto& o : order)
        {
            sorted.push_back (a.points[o.second]);
            sortedMag.push_back (o.second < magnetised.size() ? magnetised[o.second] : false);
            sortedGeom.push_back (o.second < geomSnapped.size() ? geomSnapped[o.second] : false);
        }

        // merge the points that landed on the same time
        std::vector<upic::ArcPoint> merged;
        std::vector<bool> mergedMag;
        std::vector<bool> mergedGeom;
        const double minSpacing = minPointSpacingSec();
        double lastT = -1.0e9;
        for (size_t i = 0; i < sorted.size(); ++i)
        {
            if (sorted[i].t <= lastT + minSpacing) continue;
            merged.push_back (sorted[i]);
            mergedMag.push_back (sortedMag[i]);
            mergedGeom.push_back (sortedGeom[i]);
            lastT = sorted[i].t;
        }

        // the staircase: a hold and a jump at every magnetised step. Only a
        // HARD snap makes real stairs - with a soft stick the drawing keeps
        // its intermediate pitches, and freezing them into steps would just
        // be a jagged copy of the same curve. A point snapped to geometry is
        // a target of its own, never a stair step.
        const bool hard = stickiness > 0.999;
        std::vector<upic::ArcPoint> out;
        out.reserve (merged.size() * 2);
        for (size_t i = 0; i < merged.size(); ++i)
        {
            if (hard && i > 0 && mergedMag[i] && ! mergedGeom[i]
                && std::abs (merged[i].freq - merged[i - 1].freq) > 1e-9)
            {
                // the corner: the previous pitch holds until this moment
                out.push_back ({ merged[i].t, merged[i - 1].freq, merged[i - 1].i });
                // then the jump: the same time, the new pitch
                out.push_back (merged[i]);
            }
            else
            {
                out.push_back (merged[i]);
            }
        }
        a.points = std::move (out);
    }

bool ScoreEditor::pitchMagnetAt(double t, double f) const
{
        int m = 12; std::vector<int> R;
        return pitchMagnet (m, R, t, f);
    }

upic::Arc ScoreEditor::makeDefaultArc() const
{
        upic::Arc a;
        a.id = page != nullptr ? page->nextArcId : 0;
        a.waveformId = curWave; a.envelopeId = curEnv; a.intensity = curInten;
        // U10: the label was fixed before the stroke, so the stroke is born
        // with the named level - not with whatever the dial was near.
        if (curDyn != upic::dynamics::kContinuous)
            a.intensity = (float) upic::dynamics::level (curDyn);
        a.mode = curMode(); a.sampleId = curSampleId; a.refFreq = curRef;
        a.stepDivisions = curStep;   // v1.32: the discrete frequency space
        a.space = curSpace;           // v1.33: the frequency space
        if (a.mode == 3)
        {
            a.pmRatio = curPmRatio; a.pmIndex = curPmIndex;
            a.pmIndexEnv = curPmIndexEnv; a.pmFeedback = curPmFeedback;
            a.pmOps = curPmOps;
        }
        else if (a.mode == 5)
        {
            // U9g: the bank on show, not the struct's empty one - an arc with no
            // partials sounds nothing, and the stroke would look accepted.
            a.addCount = curAddCount; a.addRatioBase = curAddRatioBase;
            a.addRolloff = curAddRolloff; a.addOddOnly = curAddOddOnly;
            a.addNormalise = curAddNormalise;
        }
        return a;
}

void ScoreEditor::setPitchTracePreview (std::vector<upic::ArcPoint> points)
{
    if (points.empty() && pitchTracePreview.empty()) return;
    pitchTracePreview = std::move (points);
    repaint();
}

bool ScoreEditor::commitPitchTrace (std::vector<upic::ArcPoint> points)
{
    if (! page || points.size() < 2 || points.size() > (size_t) upic::limits::kMaxPointsPerArc) return false;

    int id = std::max (1, page->nextArcId);
    for (const auto& arc : page->arcs) id = std::max (id, arc.id + 1);
    if (page->arcs.size() >= (size_t) upic::limits::kMaxArcsPerPage || id > upic::limits::kMaxItemId)
    {
        notice ("The pitch contour would exceed the page's arc or ID limit");
        return false;
    }

    auto arc = makeDefaultArc();
    arc.id = id;
    arc.points = std::move (points);
    beginGesture ("Trace pitch from the sample");
    {
        const juce::ScopedLock lock (modelLock != nullptr ? *modelLock : dummyLock);
        page->arcs.push_back (std::move (arc));
        page->nextArcId = id + 1;
    }
    setSelectedArc (id);
    notify();
    if (onSelect) onSelect (id);
    commitGesture();
    return true;
}

void ScoreEditor::quantiseArcWithMagnets (upic::Arc& a)
{
        // magnets: zone > sieve > chromatic snap, softened by stickiness;
        // the time grid (global or zone) snaps t in the same call. The
        // pitch is stepped into a staircase where a magnet was active.
        std::vector<bool> magnetised;
        magnetised.reserve (a.points.size());
        for (auto& p : a.points) magnetised.push_back (pitchMagnetAt (p.t, p.freq));
        quantiseArcPoints (a, magnetised);
}

bool ScoreEditor::commitCurve (std::vector<upic::ArcPoint> points,
                               const juce::String& noun,
                               const juce::String& shortNotice,
                               bool simplify,
                               bool sineOverlay)
{
        if (! page) return false;
        if (points.size() < 2)
        {
            notice (shortNotice);
            return false;
        }
        // v1.33.4 (H13): the page's arc count is capped by the piece format.
        if (atArcLimit())
        {
            notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                    + " arcs (the limit) - delete one before drawing another");
            return false;
        }
        bool added = false;
        {
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        // sort by time, clamp to the page, drop duplicates in time
        std::stable_sort (points.begin(), points.end(),
                          [] (const upic::ArcPoint& a, const upic::ArcPoint& b) { return a.t < b.t; });
        upic::Arc a = makeDefaultArc();
        double lastT = -1;
        const double minSpacing = minPointSpacingSec();
        for (auto& q : points)
        {
            double t = juce::jlimit (0.0, page->durationSec, q.t);
            if (t <= lastT + minSpacing) continue;   // the min spacing scales with the page
            a.points.push_back ({ t, q.freq, q.i });
            lastT = t;
        }
        if (a.points.size() < 2)
        {
            notice (shortNotice);
            return false;
        }
        // simplify the raw freehand curve to a manageable control-point count
        //
        // F6: the tolerance follows the view. At a higher zoom the same
        // normalized error is fewer pixels on the screen, so the curve has
        // to keep more of its points (the stroke is what gets saved, so this
        // is not only a drawing detail). Fine mode skips the simplification
        // altogether - every sampled point is kept.
        if (simplify && ! fineDrawing)
        {
            const double zoom = juce::jmax (1.0, juce::jmax (timeZoom, freqZoom));
            upic::simplifyArcPoints (a.points,
                                     juce::jmax (kMinSimplifyEps, kSimplifyEps / zoom));
        }
        // v1.33.4 (H13): the piece format caps the points of an arc, so a
        // very detailed stroke is thinned out evenly (the shape survives)
        // instead of being cut off when the piece is loaded again.
        if ((int) a.points.size() > upic::limits::kMaxPointsPerArc)
        {
            std::vector<upic::ArcPoint> thinned;
            thinned.reserve ((size_t) upic::limits::kMaxPointsPerArc);
            const int n = (int) a.points.size();
            for (int i = 0; i < upic::limits::kMaxPointsPerArc; ++i)
                thinned.push_back (a.points[(size_t) ((int) ((double) i * (n - 1) / (upic::limits::kMaxPointsPerArc - 1)) + 0.5)]);
            a.points = std::move (thinned);
            notice ("The " + noun + " had more than " + juce::String (upic::limits::kMaxPointsPerArc)
                    + " points (the limit) - it was thinned out");
        }
        if (sineOverlay && a.points.size() > 3)
        {
            // fit a sine overlay: replace freq with sine between first/last freq
            double f0 = a.points.front().freq, f1 = a.points.back().freq;
            double l0 = std::log2(f0), l1 = std::log2(f1);
            double t0 = a.points.front().t, t1 = a.points.back().t;
            for (auto& p : a.points)
            {
                double u = (p.t - t0) / juce::jmax(1e-6, t1 - t0);
                double vib = std::sin(u * juce::MathConstants<double>::twoPi * 3.0) * 0.5;
                double l = l0 + (l1 - l0) * u + vib * 0.35;
                p.freq = std::pow(2.0, l);
            }
        }
        quantiseArcWithMagnets (a);
        if (a.points.size() >= 2)
        {
            if (! upic::symmetry::isActive (symmetrySettings))
            {
                ++page->nextArcId;
                page->arcs.push_back(a);
                selArcs = { a.id };
                touchArc (a.id);
                added = true;
            }
            else
            {
                // D4: derive every symmetry/harmonic copy from the quantised
                // curve before the page is touched. Each copy is sorted and
                // de-duplicated like the original; a copy that collapses to
                // fewer than two points is dropped. The whole set must fit
                // the page's arc cap or the gesture is refused with a notice.
                const auto axis = resolveSymmetryAxis();
                const double spacing = minPointSpacingSec();
                std::vector<std::vector<upic::ArcPoint>> copies;
                for (const auto& spec : upic::symmetry::copySpecs (symmetrySettings))
                {
                    auto pts = upic::symmetry::transformPoints (a.points, spec, axis,
                                                                page->durationSec, spacing);
                    if (pts.size() >= 2) copies.push_back (std::move (pts));
                }
                if ((int) page->arcs.size() + 1 + (int) copies.size()
                    > upic::limits::kMaxArcsPerPage)
                {
                    notice ("This page has no room for the symmetry copies (the limit is "
                            + juce::String (upic::limits::kMaxArcsPerPage)
                            + " arcs) - nothing was drawn");
                    return false;
                }
                ++page->nextArcId;
                page->arcs.push_back(a);
                for (auto& pts : copies)
                {
                    upic::Arc c = a;
                    c.id = page->nextArcId++;
                    c.points = std::move (pts);
                    page->arcs.push_back (std::move (c));
                }
                selArcs = { a.id };
                touchArc (a.id);
                added = true;
            }
        }
        }
        if (added) notify();
        return added;
    }

bool ScoreEditor::commitStroke()
{
        if (!page) return false;
        if (strokePts.size() < 2)
        {
            notice ("The stroke is too short to draw");
            return false;
        }
        std::vector<upic::ArcPoint> pts;
        pts.reserve (strokePts.size());
        for (auto& q : strokePts)
            pts.push_back ({ xToTime (q.pos.x), yToFreq (q.pos.y), q.press });
        return commitCurve (std::move (pts), "stroke", "The stroke is too short to draw",
                            true, tool == SineStroke);
    }

bool ScoreEditor::commitLine(juce::Point<float> p0, juce::Point<float> p1, float press)
{
        if (!page) return false;
        // v1.33.4 (H13): the page's arc count is capped by the piece format.
        if (atArcLimit())
        {
            notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                    + " arcs (the limit) - delete one before drawing another");
            return false;
        }
        double t0 = juce::jlimit(0.0, page->durationSec, xToTime(p0.x));
        double t1 = juce::jlimit(0.0, page->durationSec, xToTime(p1.x));
        if (std::abs(t1 - t0) < minLineLengthSec())
        {
            notice ("The line is too short to draw - drag a little farther");
            return false;
        }
        if (t1 < t0) { std::swap(t0, t1); std::swap(p0, p1); }
        // subdivide line into ~ every 0.25s for later editing
        int n = juce::jlimit(2, 64, (int)std::ceil((t1 - t0) / 0.25));
        std::vector<upic::ArcPoint> pts;
        pts.reserve ((size_t) n + 1);
        for (int i = 0; i <= n; ++i)
        {
            double u = (double)i / n;
            float y = p0.y + (p1.y - p0.y) * (float)u;
            double t = t0 + (t1 - t0) * u;
            double f = yToFreq(y);
            pts.push_back ({ t, f, press });
        }
        return commitCurve (std::move (pts), "line",
                            "The line is too short to draw - drag a little farther", false);
    }

bool ScoreEditor::commitPolyline (const std::vector<juce::Point<float>>& pts)
{
        if (!page) return false;
        if (pts.size() < 2)
        {
            notice ("The polyline needs at least two points");
            return false;
        }
        std::vector<upic::ArcPoint> points;
        points.reserve (pts.size());
        for (const auto& p : pts)
        {
            const auto c = clampToPlot (p);
            points.push_back ({ xToTime (c.x), yToFreq (c.y), 1.0f });
        }
        return commitCurve (std::move (points), "polyline",
                            "The polyline needs at least two points", false);
}

bool ScoreEditor::finishPolyline()
{
        if (! polylineInProgress()) return false;
        if (polylinePts.size() < 2)
        {
            notice ("The polyline needs at least two points");
            return false;
        }
        const auto pts = polylinePts;
        const bool added = commitPolyline (pts);
        angleLockedGesture = false;
        polylinePts.clear();
        polylineHover.reset();
        if (onArcEditingChanged != nullptr) onArcEditingChanged (false);
        if (added) commitGesture(); else cancelGesture();
        repaint();
        return added;
}

void ScoreEditor::cancelPolyline()
{
        if (! polylineInProgress()) return;
        polylinePts.clear();
        polylineHover.reset();
        angleLockedGesture = false;
        if (onArcEditingChanged != nullptr) onArcEditingChanged (false);
        cancelGesture();
        repaint();
}

bool ScoreEditor::removeLastPolylineVertex()
{
        if (! polylineInProgress()) return false;
        polylinePts.pop_back();
        if (polylinePts.empty())
        {
            cancelPolyline();
            return true;
        }
        repaint();
        return true;
}

//==============================================================================
// D2: the Shape tool's geometry.
//
// The tool places screen points; the samplers in Source/DrawShapes.h turn the
// drag geometry into the page's time and pitch. The preview is the sampled
// curve drawn back in screen coordinates, so the user sees exactly the curve
// that the commit will produce (before the magnets).

bool ScoreEditor::shapeInProgress() const
{
        return shapeAnchor.has_value() || ! shapePts.empty();
}

bool ScoreEditor::shapeIsThreePoint() const
{
        return upic::draw_shapes::isThreePoint (shapeSettings.kind);
}

bool ScoreEditor::shapeIsGenerator() const
{
        return upic::draw_shapes::isGenerator (shapeSettings.kind);
}

juce::String ScoreEditor::shapeGestureLabel() const
{
        return shapeIsGenerator() ? "Draw a curve" : "Draw a shape";
}

juce::String ScoreEditor::shapeShortNotice() const
{
        return shapeIsGenerator()
                 ? "The curve is too small to draw - drag a little farther"
                 : "The shape is too small to draw - drag a little farther";
}

upic::draw_shapes::SampleOptions ScoreEditor::shapeSampleOptions() const
{
        upic::draw_shapes::SampleOptions o;
        if (page != nullptr)
        {
            o.durationSec = page->durationSec;
            o.pitchLo = page->pitchLo;
            o.pitchHi = page->pitchHi;
        }
        o.timeZoom = timeZoom;
        o.timeOffset = timeOffset;
        o.freqZoom = freqZoom;
        o.freqOffset = freqOffset;
        o.minSpacingSec = minPointSpacingSec();
        o.maxPoints = upic::limits::kMaxPointsPerArc;

        const auto r = plotArea();
        o.plotWidthPx = juce::jmax (1.0f, r.getWidth());
        o.plotHeightPx = juce::jmax (1.0f, r.getHeight());
        return o;
}

upic::draw_shapes::Point ScoreEditor::shapeNorm (juce::Point<float> p) const
{
        const auto r = plotArea();
        return { upic::draw_shapes::clamp01 ((p.x - r.getX()) / juce::jmax (1.0f, r.getWidth())),
                 upic::draw_shapes::clamp01 ((p.y - r.getY()) / juce::jmax (1.0f, r.getHeight())) };
}

juce::Point<float> ScoreEditor::shapeScreen (upic::draw_shapes::Point p) const
{
        const auto r = plotArea();
        return { r.getX() + (float) p.x * r.getWidth(),
                 r.getY() + (float) p.y * r.getHeight() };
}

std::vector<upic::ArcPoint> ScoreEditor::sampleShapeGesture (
        juce::Point<float> a, std::optional<juce::Point<float>> b,
        std::optional<juce::Point<float>> c) const
{
        upic::draw_shapes::Geometry g;
        g.a = shapeNorm (a);
        if (b) g.b = shapeNorm (*b);
        if (c) { g.c = shapeNorm (*c); g.hasC = true; }
        return upic::draw_shapes::sampleArcs (shapeSettings.kind, g, shapeSettings,
                                              shapeSampleOptions());
}

bool ScoreEditor::symmetryGesturePoints (std::vector<upic::ArcPoint>& out) const
{
        out.clear();
        if (! strokePts.empty())
        {
            out.reserve (strokePts.size());
            for (const auto& q : strokePts)
                out.push_back ({ xToTime (q.pos.x), yToFreq (q.pos.y), q.press });
            return true;
        }
        if (lineAnchor.has_value())
        {
            out.push_back ({ xToTime (lineAnchor->x), yToFreq (lineAnchor->y), 1.0f });
            out.push_back ({ xToTime (lastMouse.x), yToFreq (lastMouse.y), 1.0f });
            return true;
        }
        if (! polylinePts.empty())
        {
            out.reserve (polylinePts.size() + 1);
            for (const auto& p : polylinePts)
                out.push_back ({ xToTime (p.x), yToFreq (p.y), 1.0f });
            if (polylineHover.has_value())
                out.push_back ({ xToTime (polylineHover->x), yToFreq (polylineHover->y), 1.0f });
            return true;
        }
        if (shapePreviewPts.size() >= 2)
        {
            out.reserve (shapePreviewPts.size());
            for (const auto& p : shapePreviewPts)
                out.push_back ({ xToTime (p.x), yToFreq (p.y), 1.0f });
            return true;
        }
        return false;
    }

// D5: the stamp arc - the first selected arc, else the last arc touched. Both
// have to still exist and be on the current layer.
int ScoreEditor::pickStampArcId() const
{
        if (page == nullptr) return -1;
        for (int id : selArcs)
            for (const auto& a : page->arcs)
                if (a.id == id && arcInLayer (a)) return id;
        if (lastTouchedArcId >= 0)
            for (const auto& a : page->arcs)
                if (a.id == lastTouchedArcId && arcInLayer (a) && ! a.points.empty())
                    return lastTouchedArcId;
        return -1;
    }

std::vector<upic::ArcPoint> ScoreEditor::stampCopyPointsFor (const upic::Arc& source,
                                                            double pointerTime,
                                                            double pointerFreq) const
{
        if (page == nullptr) return {};
        auto pts = upic::stamp::copyPoints (source.points, pointerTime, pointerFreq,
                                            page->durationSec);
        // The page's own ambitus is the pitch range the canvas draws in.
        const double lo = std::max (upic::kMinFreq, std::min (page->pitchLo, page->pitchHi));
        const double hi = std::min (upic::kMaxFreq, std::max (page->pitchLo, page->pitchHi));
        for (auto& p : pts) p.freq = std::clamp (p.freq, lo, hi);
        return pts;
    }

bool ScoreEditor::appendStampCopy (const upic::Arc& source,
                                   std::vector<upic::ArcPoint> points,
                                   int& newId)
{
        newId = -1;
        if (page == nullptr || points.empty()) return false;
        const juce::ScopedLock modelSl (modelLock != nullptr ? *modelLock : dummyLock);
        if ((int) page->arcs.size() >= upic::limits::kMaxArcsPerPage) return false;
        upic::Arc c = source;             // the stamp's material fields travel whole
        c.id = page->nextArcId++;
        c.points = std::move (points);
        newId = c.id;
        page->arcs.push_back (std::move (c));
        return true;
    }

upic::measure::Readout ScoreEditor::measureReadout() const
{
        auto r = upic::measure::compute (xToTime (measureA.x), yToFreq (measureA.y),
                                         xToTime (measureB.x), yToFreq (measureB.y));
        auto addKind = [&r] (upic::geom_snap::Kind k)
        {
            if (k == upic::geom_snap::Kind::none) return;
            if (! r.snappedTarget.empty()) r.snappedTarget += " + ";
            r.snappedTarget += upic::geom_snap::kindName (k);
        };
        addKind (measureSnapA);
        addKind (measureSnapB);
        return r;
    }

juce::String ScoreEditor::measureReadoutText() const
{
        if (! measureShown) return {};
        return juce::String (upic::measure::formatReadout (measureReadout()));
    }

void ScoreEditor::clearMeasure()
{
        if (! measureShown && ! measureDragging) return;
        measureShown = false;
        measureDragging = false;
        measureA = {};
        measureB = {};
        measureSnapA = upic::geom_snap::Kind::none;
        measureSnapB = upic::geom_snap::Kind::none;
        clearGeometrySnapMarker();
        repaint();
    }

void ScoreEditor::buildStampPreview()
{
        stampPreviewPts.clear();
        if (! stampPreviewShown || ! stampPreviewPos.has_value() || page == nullptr) return;
        const int id = pickStampArcId();
        if (id < 0) return;
        const upic::Arc* src = nullptr;
        for (const auto& a : page->arcs)
            if (a.id == id) { src = &a; break; }
        if (src == nullptr || src->points.empty()) return;
        const auto pos = *stampPreviewPos;
        const double pointerFreq = upic::stamp::normalise (stampSettings).followPitch
                                      ? yToFreq (pos.y) : stampPreviewBasePitch;
        const auto pts = stampCopyPointsFor (*src, xToTime (pos.x), pointerFreq);
        if (pts.size() < 2) return;
        stampPreviewPts.reserve (pts.size());
        for (const auto& p : pts)
            stampPreviewPts.push_back ({ timeToX (p.t), freqToY (p.freq) });
    }

void ScoreEditor::buildSymmetryPreview()
{
        symmetryGhostPts.clear();
        symmetryShowTimeAxis = false;
        symmetryShowPitchAxis = false;
        if (page == nullptr || ! upic::symmetry::isActive (symmetrySettings)) return;

        const auto axis = resolveSymmetryAxis();
        if (upic::symmetry::hasTimeMirror (symmetrySettings.mode))
        {
            symmetryShowTimeAxis = true;
            symmetryTimeAxisX = timeToX (axis.timeSec);
        }
        if (upic::symmetry::hasPitchMirror (symmetrySettings.mode))
        {
            symmetryShowPitchAxis = true;
            symmetryPitchAxisY = freqToY (std::pow (2.0, axis.log2Freq));
        }

        std::vector<upic::ArcPoint> base;
        if (! symmetryGesturePoints (base) || base.size() < 2) return;

        const double spacing = minPointSpacingSec();
        for (const auto& spec : upic::symmetry::copySpecs (symmetrySettings))
        {
            const auto pts = upic::symmetry::transformPoints (base, spec, axis,
                                                              page->durationSec, spacing);
            if (pts.size() < 2) continue;
            std::vector<juce::Point<float>> screen;
            screen.reserve (pts.size());
            for (const auto& p : pts)
                screen.push_back ({ timeToX (p.t), freqToY (p.freq) });
            symmetryGhostPts.push_back (std::move (screen));
        }
    }

void ScoreEditor::updateShapePreview()
{
        shapePreviewPts.clear();
        if (page == nullptr) return;

        auto appendScreen = [this] (const std::vector<upic::ArcPoint>& points)
        {
            if (points.size() < 2) return false;
            shapePreviewPts.reserve (points.size());
            for (const auto& p : points)
                shapePreviewPts.push_back ({ timeToX (p.t), freqToY (p.freq) });
            return true;
        };

        if (shapeAnchor.has_value())
        {
            if (shapeHover.has_value())
                appendScreen (sampleShapeGesture (*shapeAnchor, *shapeHover, std::nullopt));
            return;
        }

        if (! shapeIsThreePoint()) return;

        // With two points placed, the hover point is the third: show the
        // analytic curve. With one point, show the rubber segment.
        if (shapePts.size() >= 2 && shapeHover.has_value())
            if (appendScreen (sampleShapeGesture (shapePts[0], shapePts[1], *shapeHover)))
                return;

        shapePreviewPts = shapePts;
        if (shapeHover.has_value() && ! shapePts.empty())
            shapePreviewPts.push_back (*shapeHover);
}

bool ScoreEditor::finishShape()
{
        if (! page) return false;
        if (shapePts.size() < 3)
        {
            notice ("The shape needs three points");
            return false;
        }

        const auto pts = shapePts;
        const bool added = commitCurve (sampleShapeGesture (pts[0], pts[1], pts[2]),
                                        shapeIsGenerator() ? "curve" : "shape",
                                        shapeShortNotice(), false);

        shapePts.clear();
        shapeAnchor.reset();
        shapeHover.reset();
        shapePreviewPts.clear();
        if (onArcEditingChanged != nullptr) onArcEditingChanged (false);

        if (added) commitGesture(); else cancelGesture();
        repaint();
        return added;
}

bool ScoreEditor::commitShapeDrag (juce::Point<float> a, juce::Point<float> b)
{
        if (! page) return false;
        return commitCurve (sampleShapeGesture (a, b, std::nullopt),
                            shapeIsGenerator() ? "curve" : "shape",
                            shapeShortNotice(), false);
}

void ScoreEditor::cancelShape()
{
        if (! shapeInProgress()) return;
        shapePts.clear();
        shapeAnchor.reset();
        shapeHover.reset();
        shapePreviewPts.clear();
        if (onArcEditingChanged != nullptr) onArcEditingChanged (false);
        cancelGesture();
        repaint();
}

bool ScoreEditor::removeLastShapePoint()
{
        if (! shapeInProgress() || ! shapeIsThreePoint()) return false;
        shapePts.pop_back();
        if (shapePts.empty())
        {
            cancelShape();
            return true;
        }
        shapeHover.reset();
        updateShapePreview();
        repaint();
        return true;
}

void ScoreEditor::notify()
{ repaint(); if (onChange) onChange(); }

void ScoreEditor::notice(const juce::String& m)
{ if (onNotice) onNotice (m); }

bool ScoreEditor::atArcLimit() const
{
        return page != nullptr && (int) page->arcs.size() >= upic::limits::kMaxArcsPerPage;
    }

bool ScoreEditor::atZoneLimit() const
{
        return page != nullptr && (int) page->zones.size() >= upic::limits::kMaxSieveZones;
    }
