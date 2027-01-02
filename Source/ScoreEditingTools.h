#pragma once

//==============================================================================
// R5.4 (the review's R046, section 24): the score canvas's editing tools.
//
// The tools are the canvas's controllers. Each one knows what a press, a
// drag and a release mean in its own drawing mode, so the canvas's mouse
// handlers do not have to: they hand the pointer to the active tool and the
// tool acts on the canvas.
//
// The bodies are the editor's, body for body; the suite
// (Source/SelfTestEditingTools.cpp) pins them.
//
// The tools are the canvas's own controllers, so they act on the editor's
// gesture state and call the editor's commands - which is why the editor
// declares them friends. The canvas keeps the state (the render borrows it)
// and the commands (the model); the tools keep the decisions.
//
// The canvas's own targets - the playhead's handle, the centre band's scrub
// target, the pinch - are not tools: they belong to the canvas, whatever
// tool is active. The right button is a tool's business (the arc's menu,
// except with the Zone tool, which has its own).

#include "ExactValue.h"
#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "ScoreEditingTool.h"
#include "ScoreEditor.h"

namespace upic
{
    namespace score_tools
    {
        //================ the 0/45/90 degree angle constraint ================
        // Shift snaps a segment from the anchor to the nearest 45-degree step
        // in screen space, keeping the pointer's distance from the anchor.
        inline juce::Point<float> constrainAngle45 (juce::Point<float> anchor, juce::Point<float> p)
        {
            const float dx = p.x - anchor.x;
            const float dy = p.y - anchor.y;
            const float len = std::sqrt (dx * dx + dy * dy);
            if (len < 1.0e-4f) return p;

            const float step = juce::MathConstants<float>::pi * 0.25f;
            const float angle = std::round (std::atan2 (dy, dx) / step) * step;
            return { anchor.x + std::cos (angle) * len,
                     anchor.y + std::sin (angle) * len };
        }

        //================ the freehand stroke (Draw and SineStroke) ==========
        // The stroke in progress: the pointer's path, sampled. The Draw and
        // the Sine tools share the gesture; they differ in the commit (the
        // sine's curve fit), which is the canvas's command.
        class FreehandTool : public EditingTool
        {
        public:
            explicit FreehandTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }

                editor.drawing = true;
                editor.strokePts.clear();
                editor.strokePts.push_back ({ in.position, in.pressure });
                // v1.33.4 (L15, part 2): the undo transaction
                // R5.5: the gesture's transaction - the canvas's own door.
                // D4: a mirror or harmonic brush names the step.
                editor.beginGesture (editor.gestureLabel ("Draw"));
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (true);
            }

            void update (const PointerInput& in) override
            {
                if (! editor.drawing) return;

                // resample: only push if moved 4px in time
                if (editor.strokePts.empty() || std::abs (in.position.x - editor.strokePts.back().pos.x) > 3.0f
                                             || std::abs (in.position.y - editor.strokePts.back().pos.y) > 3.0f)
                {
                    auto r = editor.plotArea();
                    juce::Point<float> cl { juce::jlimit (r.getX(), r.getRight(), in.position.x),
                                            juce::jlimit (r.getY(), r.getBottom(), in.position.y) };
                    editor.strokePts.push_back ({ cl, in.pressure });
                    editor.repaint();
                }
            }

            void end (const PointerInput& in) override
            {
                if (! editor.drawing) return;

                editor.drawing = false;
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);
                editor.strokePts.push_back ({ in.position, in.pressure });
                editor.commitStroke();
                editor.strokePts.clear();
                // v1.33.4 (L15, part 2): the transaction ends after the stroke
                // is committed, so the app can see that something really changed.
                // R5.5: the gesture ends in a command - one undo step.
                editor.commitGesture();
                editor.repaint();
            }

            void cancel() override
            {
                editor.drawing = false;
                editor.strokePts.clear();
                // R5.5: the gesture produced nothing - the transaction is
                // closed and dropped.
                editor.cancelGesture();
            }

        private:
            ScoreEditor& editor;
        };

        //================ the straight line =================================
        // The line in progress: the anchor and the pointer (the rubber band
        // between them).
        class LineTool : public EditingTool
        {
        public:
            explicit LineTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }

                editor.lineAnchor = in.position;
                editor.angleLockedGesture = false;
                // v1.33.4 (L15, part 2): the undo transaction
                // R5.5: the gesture's transaction - the canvas's own door.
                editor.beginGesture (editor.gestureLabel ("Draw a line"));
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (true);
                editor.lastMouse = in.position;
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (! editor.lineAnchor) return;
                // the rubber band: the anchor to the pointer (the canvas
                // keeps the pointer's position; the band is drawn from it).
                // Shift constrains the segment to 0/45/90 degrees.
                editor.lastMouse = in.mods.isShiftDown()
                    ? constrainAngle45 (*editor.lineAnchor, in.position)
                    : in.position;
                editor.repaint();
            }

            void end (const PointerInput& in) override
            {
                if (! editor.lineAnchor) return;

                const auto endpoint = in.mods.isShiftDown()
                    ? constrainAngle45 (*editor.lineAnchor, in.position)
                    : in.position;
                editor.lastMouse = endpoint;
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);
                // D7: Shift's angle lock takes precedence over geometry
                // snapping, so the committed segment stays exactly 0/45/90.
                editor.angleLockedGesture = in.mods.isShiftDown();
                const bool added = editor.commitLine (*editor.lineAnchor, endpoint, in.pressure);
                editor.angleLockedGesture = false;
                editor.lineAnchor.reset();
                // v1.33.4 (L15, part 2): the transaction ends after the line is
                // committed, so the app can see that something really changed.
                // R5.5: the gesture ends in a command - one undo step; a refused
                // line closes without one.
                if (added) editor.commitGesture(); else editor.cancelGesture();
                editor.repaint();
            }

            void cancel() override
            {
                editor.lineAnchor.reset();
                editor.angleLockedGesture = false;
                // R5.5: the gesture produced nothing - the transaction is
                // closed and dropped.
                editor.cancelGesture();
                editor.repaint();
            }

        private:
            ScoreEditor& editor;
        };

        //================ the polyline ======================================
        // A click places a vertex, the pointer between clicks is the rubber
        // band from the last vertex, and a double-click (or Enter) finishes.
        // The whole multi-click gesture is one transaction and one arc.
        // Right-click cancels a polyline in progress first; with none in
        // progress it opens the arc menu like the other drawing tools.
        class PolylineTool : public EditingTool
        {
        public:
            explicit PolylineTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                pressActive = false;

                if (in.mods.isRightButtonDown())
                {
                    if (editor.polylineInProgress()) editor.cancelPolyline();
                    else editor.beginArcMenu (in.position);
                    return;
                }

                auto p = editor.clampToPlot (in.position);

                if (! editor.polylineInProgress())
                {
                    editor.polylinePts.clear();
                    editor.angleLockedGesture = false;
                    editor.polylinePts.push_back (p);
                    editor.polylineHover = p;
                    editor.lastMouse = p;
                    editor.beginGesture (editor.gestureLabel ("Draw a polyline"));
                    if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (true);
                    pressActive = true;
                    editor.repaint();
                    return;
                }

                if (in.clickCount >= 2)
                {
                    // The first press of a double-click already placed the
                    // final vertex; a double-click at a new spot adds it.
                    if (in.mods.isShiftDown())
                    {
                        p = editor.clampToPlot (constrainAngle45 (editor.polylinePts.back(), p));
                        editor.angleLockedGesture = true;
                    }
                    if (p.getDistanceFrom (editor.polylinePts.back()) > 0.5f)
                        editor.polylinePts.push_back (p);
                    editor.polylineHover = p;
                    editor.lastMouse = p;
                    editor.finishPolyline();
                    return;
                }

                if (in.mods.isShiftDown())
                {
                    p = editor.clampToPlot (constrainAngle45 (editor.polylinePts.back(), p));
                    editor.angleLockedGesture = true;
                }
                editor.polylinePts.push_back (p);
                editor.polylineHover = p;
                editor.lastMouse = p;
                pressActive = true;
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (! editor.polylineInProgress() || in.mods.isRightButtonDown()) return;
                const auto p = constrainedHover (in);
                editor.polylineHover = p;
                editor.lastMouse = p;
                editor.repaint();
            }

            void end (const PointerInput& in) override
            {
                if (pressActive && editor.polylineInProgress())
                {
                    const auto p = constrainedHover (in);
                    editor.polylineHover = p;
                    editor.lastMouse = p;
                    editor.repaint();
                }
                pressActive = false;
            }

            void cancel() override
            {
                pressActive = false;
                editor.cancelPolyline();
            }

        private:
            ScoreEditor& editor;
            bool pressActive = false;

            juce::Point<float> constrainedHover (const PointerInput& in) const
            {
                auto p = editor.clampToPlot (in.position);
                if (in.mods.isShiftDown() && ! editor.polylinePts.empty())
                    p = editor.clampToPlot (constrainAngle45 (editor.polylinePts.back(), p));
                return p;
            }
        };

        //================ the shape and the curve ===========================
        // D2. The three-point shapes (the circular arc and the parabola) are
        // placed click by click and commit on the third click. The drag
        // shapes (the ellipse, the exponential glissando and the generators)
        // take the press as one corner and the release as the other. Both
        // forms open one transaction and commit through the canvas's shared
        // curve path. Right-click cancels a shape in progress first; with
        // none in progress it opens the arc menu like the other tools.
        class ShapeTool : public EditingTool
        {
        public:
            explicit ShapeTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown())
                {
                    if (editor.shapeInProgress()) editor.cancelShape();
                    else editor.beginArcMenu (in.position);
                    return;
                }

                const auto p = editor.clampToPlot (in.position);

                if (editor.shapeIsThreePoint())
                {
                    if (! editor.shapeInProgress())
                    {
                        editor.shapePts.clear();
                        editor.shapeAnchor.reset();
                        editor.shapePts.push_back (p);
                        editor.shapeHover = p;
                        editor.lastMouse = p;
                        editor.updateShapePreview();
                        editor.beginGesture (editor.gestureLabel (editor.shapeGestureLabel()));
                        if (editor.onArcEditingChanged != nullptr)
                            editor.onArcEditingChanged (true);
                        editor.repaint();
                        return;
                    }

                    if (p.getDistanceFrom (editor.shapePts.back()) > 0.5f)
                        editor.shapePts.push_back (p);
                    editor.shapeHover = p;
                    editor.lastMouse = p;
                    editor.updateShapePreview();

                    if ((int) editor.shapePts.size() >= 3)
                    {
                        editor.shapeHover.reset();
                        editor.finishShape();
                    }
                    else
                    {
                        editor.repaint();
                    }
                    return;
                }

                editor.shapePts.clear();
                editor.shapeAnchor = p;
                editor.shapeHover = p;
                editor.lastMouse = p;
                editor.updateShapePreview();
                editor.beginGesture (editor.gestureLabel (editor.shapeGestureLabel()));
                if (editor.onArcEditingChanged != nullptr)
                    editor.onArcEditingChanged (true);
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) return;

                const auto p = editor.clampToPlot (in.position);

                if (editor.shapeAnchor.has_value())
                {
                    editor.shapeHover = p;
                    editor.lastMouse = p;
                    editor.updateShapePreview();
                    editor.repaint();
                    return;
                }

                if (editor.shapeIsThreePoint() && editor.shapeInProgress())
                {
                    editor.shapeHover = p;
                    editor.lastMouse = p;
                    editor.updateShapePreview();
                    editor.repaint();
                }
            }

            void end (const PointerInput& in) override
            {
                if (! editor.shapeAnchor.has_value()) return;

                const auto a = *editor.shapeAnchor;
                const auto b = editor.clampToPlot (in.position);
                editor.lastMouse = b;
                editor.shapeHover = b;

                if (editor.onArcEditingChanged != nullptr)
                    editor.onArcEditingChanged (false);

                const bool added = editor.commitShapeDrag (a, b);

                editor.shapeAnchor.reset();
                editor.shapeHover.reset();
                editor.shapePreviewPts.clear();

                if (added) editor.commitGesture(); else editor.cancelGesture();
                editor.repaint();
            }

            void cancel() override
            {
                editor.cancelShape();
            }

        private:
            ScoreEditor& editor;
        };

        //================ the selection and the move =========================
        // A click takes the arc under the cursor (a ctrl-click toggles it, a
        // shift-click adds it), a click on empty space starts the marquee,
        // and a press on a selected arc starts the move.
        class SelectTool : public EditingTool
        {
        public:
            explicit SelectTool (ScoreEditor& ed) : editor (ed) {}

            void applyRenderState (score_render::State& state) const
            {
                if (boxDrag && ! preview.empty()) state.selectionPreview = &preview;
                state.selectionBox = selectionBox (state.selectionPreview);
            }

            bool boxHit (juce::Point<float> pos) const
            {
                const auto box = selectionBox (nullptr);
                return box.contains (pos) || editor.hitTester().pickSelectionHandle (pos, box).has_value();
            }

            bool cancelBoxDrag()
            {
                if (! boxDrag) return false;
                clearBoxDrag();
                return true;
            }

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }

                const bool ctrl  = in.mods.isCtrlDown() || in.mods.isCommandDown();
                const bool shift = in.mods.isShiftDown();
                const auto tester = editor.hitTester();
                const int hit = tester.pickArc (in.position);
                const auto box = selectionBox (nullptr);
                const auto handle = tester.pickSelectionHandle (in.position, box);
                // Direct arc drags keep their live audition. The handles
                // and the empty interior of the box use a visual preview.
                if (! ctrl && (handle || (! shift && hit < 0 && box.contains (in.position))))
                {
                    startBoxDrag (in.position, handle);
                    return;
                }

                if (hit >= 0)
                {
                    editor.touchArc (hit);
                    if (ctrl)
                    {
                        if (editor.isSel (hit))
                            editor.selArcs.erase (std::remove (editor.selArcs.begin(), editor.selArcs.end(), hit), editor.selArcs.end());
                        else editor.selArcs.push_back (hit);
                        if (editor.onSelect) editor.onSelect (editor.selArcs.empty() ? -1 : editor.selArcs.front());
                    }
                    else if (shift)
                    {
                        if (! editor.isSel (hit)) editor.selArcs.push_back (hit);
                        if (editor.onSelect) editor.onSelect (hit);
                    }
                    else
                    {
                        if (! editor.isSel (hit)) { editor.selArcs.clear(); editor.selArcs.push_back (hit); if (editor.onSelect) editor.onSelect (hit); }
                    }
                }
                else
                {
                    editor.marqueeAdditive = shift;
                    editor.marqueeStart = editor.marqueeCur = in.position;
                    editor.selectingMarquee = true;
                    if (! shift) { editor.selArcs.clear(); if (editor.onSelect) editor.onSelect (-1); }
                }

                // start a move only when pressing ON a selected arc
                const int hit2 = editor.hitTester().pickArc (in.position);
                if (hit2 >= 0 && editor.isSel (hit2))
                {
                    editor.movingArc = true;
                    editor.moveStartPos = in.position;
                    // v1.33.4 (L15, part 2): the whole drag is one undo step -
                    // the pointer moves do not push anything.
                    // R5.5: the gesture's transaction - the canvas's own door.
                    editor.beginGesture ("Move the arc");
                    const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                    editor.moveStartMap.clear();
                    for (auto& a : editor.page->arcs)
                        if (editor.isSel (a.id)) editor.moveStartMap[a.id] = a.points;
                    if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (true);
                }
            }

            void update (const PointerInput& in) override
            {
                if (boxDrag)
                {
                    updateBoxDrag (in);
                    return;
                }
                if (editor.selectingMarquee)
                {
                    editor.marqueeCur = in.position;
                    auto rect = editor.marqueeRect();
                    // arcs that have any point inside the marquee
                    std::vector<int> hits;
                    if (editor.page) for (auto& a : editor.page->arcs)
                    {
                        if (! editor.arcInLayer (a)) continue;
                        for (auto& pt : a.points)
                        {
                            juce::Point<float> pp (editor.timeToX (pt.t), editor.freqToY (pt.freq));
                            if (rect.contains (pp)) { hits.push_back (a.id); break; }
                        }
                    }
                    if (editor.marqueeAdditive)
                    {
                        for (int id : hits) if (std::find (editor.selArcs.begin(), editor.selArcs.end(), id) == editor.selArcs.end()) editor.selArcs.push_back (id);
                    }
                    else
                    {
                        editor.selArcs = hits;
                    }
                    if (! hits.empty()) editor.touchArc (hits.back());
                    if (editor.onSelect) editor.onSelect (editor.selArcs.empty() ? -1 : editor.selArcs.front());
                    editor.repaint();
                    return;
                }

                if (editor.movingArc)
                {
                    const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                    // F6: Alt = fine movement. It is the same path with a quarter
                    // of the sensitivity - not a second code path.
                    const float fine = in.mods.isAltDown() ? 0.25f : 1.0f;
                    const float dx = (in.position.x - editor.moveStartPos.x) * fine;
                    const float dy = (in.position.y - editor.moveStartPos.y) * fine;
                    double dt = editor.xToTime (editor.moveStartPos.x + dx) - editor.xToTime (editor.moveStartPos.x);
                    // freq ratio from end/start pixel positions (log view correct)
                    const double f0 = juce::jmax (1.0, editor.yToFreq (editor.moveStartPos.y));
                    const double f1 = juce::jmax (1.0, editor.yToFreq (editor.moveStartPos.y + dy));
                    const double ratio = f1 / f0;
                    for (auto& a : editor.page->arcs)
                    {
                        auto it = editor.moveStartMap.find (a.id);
                        if (it == editor.moveStartMap.end()) continue;
                        a.points = it->second;
                        for (auto& p : a.points)
                        {
                            p.t = juce::jlimit (0.0, editor.page->durationSec, p.t + dt);
                            p.freq = juce::jlimit (upic::kMinFreq, upic::kMaxFreq, p.freq * ratio);
                        }
                        std::stable_sort (a.points.begin(), a.points.end(), [] (auto& x, auto& y){ return x.t < y.t; });
                    }
                    // v1.33.4 (M22): the arc moved in the model - mark it, so the
                    // audio thread sees the moved arc while the drag is still going
                    // (the full onChange is too heavy for every mouse move)
                    if (editor.onModelEdited) editor.onModelEdited();
                    editor.repaint();
                    return;
                }
            }

            void end (const PointerInput& in) override
            {
                if (boxDrag)
                {
                    if (in.position != editor.moveStartPos || ! preview.empty()) updateBoxDrag (in);
                    auto changed = std::move (preview);
                    const bool scaling = boxHandle.has_value();
                    clearBoxDrag();
                    if (changed.empty()) return;
                    editor.beginGesture (scaling ? "Scale selected arcs" : "Move the arc");
                    {
                        const juce::ScopedLock lock (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                        for (auto& arc : editor.page->arcs)
                            if (auto found = changed.find (arc.id); found != changed.end())
                                arc.points = std::move (found->second);
                    }
                    editor.notify();
                    editor.commitGesture();
                    return;
                }
                if (editor.selectingMarquee)
                {
                    editor.selectingMarquee = false;
                    // tiny drag = click on empty: keep the (already cleared) selection
                    if ((editor.marqueeCur - editor.marqueeStart).getDistanceFromOrigin() < 4.0f && ! editor.marqueeAdditive)
                        editor.selArcs.clear();
                    if (editor.onSelect) editor.onSelect (editor.selArcs.empty() ? -1 : editor.selArcs.front());
                    editor.repaint();
                    return;
                }

                if (editor.movingArc)
                {
                    editor.movingArc = false;
                    // R5.5: did the move really move something? A click that
                    // only takes an arc did not - and a gesture that changed
                    // nothing is not an undo step.
                    const bool moved = movedSomething();
                    editor.moveStartMap.clear();
                    if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);
                    if (moved)
                    {
                        editor.notify();
                        // R5.5: the gesture ends in a command - one undo step.
                        editor.commitGesture();
                    }
                    else
                    {
                        // R5.5: the gesture produced nothing - the transaction
                        // is closed and dropped.
                        editor.cancelGesture();
                    }
                    editor.repaint();
                    return;
                }
            }

            void cancel() override
            {
                if (cancelBoxDrag()) return;
                editor.selectingMarquee = false;
                if (editor.movingArc && editor.onArcEditingChanged) editor.onArcEditingChanged (false);
                editor.movingArc = false;
                // R5.5: the gesture is cancelled - the arcs go back to where
                // they were, and the transaction is closed and dropped.
                restoreMovedArcs();
                editor.moveStartMap.clear();
                editor.cancelGesture();
            }

        private:
            ScoreEditor& editor;

            using PointLists = std::map<int, std::vector<ArcPoint>>;
            PointLists preview;
            ArcBounds boxBounds;
            std::optional<score_hit_test::SelectionHandle> boxHandle;
            bool boxDrag = false;

            juce::Rectangle<float> selectionBox (const PointLists* changed) const
            {
                if (! editor.page || editor.selArcs.empty()) return {};
                ArcBounds bounds;
                const auto frame = editor.page->frame();
                // U9d: the box closes on the ladder the page paints, not on the curve
                // the points describe. A staircase's extremes are the stepped endpoints
                // - its risers only run between two of them - so stepping each point
                // before it is folded gives the same rectangle the walk would, without
                // building the walk. What stays on the stored points is boxBounds, the
                // anchor the scale handles transform about: the drag maps the model's
                // own geometry, and anchoring it on the ladder would move a selection by
                // a fraction of a grain row that nobody asked for.
                const int grain = editor.page->pitchGrain;
                const auto stepped = [grain] (const ArcPoint& point)
                {
                    return grain > 0 ? ArcPoint { point.t,
                        upic::applyTemperament (point.freq, grain, upic::kDefaultRefFreq), point.i } : point;
                };
                for (const auto& arc : editor.page->arcs)
                {
                    if (! editor.arcInLayer (arc) || ! editor.isSel (arc.id)) continue;
                    const auto* points = &arc.points;
                    if (changed != nullptr)
                    {
                        const auto found = changed->find (arc.id);
                        if (found != changed->end()) points = &found->second;
                    }
                    for (const auto& point : *points) arc_layout::include (bounds, stepped (point), frame);
                }
                return score_hit_test::selectionBox (bounds, frame, editor.coordinateMapper());
            }

            void startBoxDrag (juce::Point<float> pos, std::optional<score_hit_test::SelectionHandle> handle)
            {
                editor.moveStartPos = pos;
                editor.moveStartMap.clear();
                boxBounds = {};
                const auto frame = editor.page->frame();
                const juce::ScopedLock lock (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                for (const auto& arc : editor.page->arcs)
                {
                    if (! editor.arcInLayer (arc) || ! editor.isSel (arc.id)) continue;
                    editor.moveStartMap.emplace (arc.id, arc.points);
                    for (const auto& point : arc.points) arc_layout::include (boxBounds, point, frame);
                }
                boxHandle = handle;
                boxDrag = true;
            }

            void updateBoxDrag (const PointerInput& in)
            {
                const auto mapper = editor.coordinateMapper();
                const auto frame = editor.page->frame();
                const auto delta = (in.position - editor.moveStartPos) * (in.mods.isAltDown() ? 0.25f : 1.0f);
                const double dx = (double) delta.x / std::max (1.0f, mapper.plot.getWidth()) / mapper.timeZoom;
                const double dy = -(double) delta.y / std::max (1.0f, mapper.plot.getHeight()) / mapper.freqZoom;
                const auto handle = boxHandle.value_or (score_hit_test::SelectionHandle { 0, 0 });
                const auto transform = arc_layout::selectionTransform (boxBounds, handle.x, handle.y, dx, dy,
                                                                       in.mods.isShiftDown(), ! boxHandle);
                preview.clear();
                for (const auto& [id, source] : editor.moveStartMap)
                {
                    auto points = source;
                    bool changed = false;
                    for (auto& point : points)
                    {
                        const auto updated = transform.apply (point, frame);
                        changed = changed || ! upic::exactlyEqual (updated.t, point.t) || ! upic::exactlyEqual (updated.freq, point.freq);
                        point = updated;
                    }
                    if (changed) preview.emplace (id, std::move (points));
                }
                editor.repaint();
            }

            void clearBoxDrag()
            {
                boxDrag = false;
                boxHandle.reset();
                preview.clear();
                editor.moveStartMap.clear();
                editor.repaint();
            }

            // Did the move really move something? The arcs are compared with
            // the state the move started from.
            bool movedSomething() const
            {
                if (editor.page == nullptr) return false;

                const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                for (auto& a : editor.page->arcs)
                {
                    auto it = editor.moveStartMap.find (a.id);
                    if (it == editor.moveStartMap.end()) continue;
                    if (a.points.size() != it->second.size()) return true;
                    for (size_t i = 0; i < a.points.size(); ++i)
                        if (! upic::exactlyEqual (a.points[i].t, it->second[i].t)
                            || ! upic::exactlyEqual (a.points[i].freq, it->second[i].freq)
                            || ! upic::exactlyEqual (a.points[i].i, it->second[i].i)) return true;
                }
                return false;
            }

            // The move is undone: the arcs go back to where they were.
            void restoreMovedArcs() const
            {
                if (editor.page == nullptr) return;

                const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                for (auto& a : editor.page->arcs)
                {
                    auto it = editor.moveStartMap.find (a.id);
                    if (it != editor.moveStartMap.end()) a.points = it->second;
                }
            }
        };

        //================ the erase ==========================================
        // The erase has no gesture of its own: a press takes the arc under
        // the cursor and deletes it.
        class EraseTool : public EditingTool
        {
        public:
            explicit EraseTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }

                int id = editor.hitTester().pickArc (in.position);
                if (id >= 0) { editor.selArcs = { id }; editor.deleteSelected(); }
            }

            void update (const PointerInput&) override {}
            void end (const PointerInput&) override {}
            void cancel() override {}

        private:
            ScoreEditor& editor;
        };

        //================ the zone ===========================================
        // A press on an existing zone takes it (and lets it be moved or
        // resized), a press on empty space starts a new one, and the right
        // button opens the zone's own menu.
        class ZoneTool : public EditingTool
        {
        public:
            explicit ZoneTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown())
                {
                    const int zid = editor.hitTester().pickZone (in.position);
                    editor.selectedZone = zid;
                    editor.repaint();
                    if (zid >= 0) editor.showZoneMenu (zid);
                    return;
                }

                const int zid = editor.hitTester().pickZone (in.position);
                if (zid >= 0) // an existing zone: select it, and let it be moved
                {
                    editor.selectedZone = zid;
                    editor.selArcs.clear();
                    editor.beginZoneDrag (in.position);
                    editor.repaint();
                    return;
                }

                editor.drawingZone = true;
                editor.zoneStart = in.position;
                editor.zoneCur = in.position;
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (editor.drawingZone)
                {
                    editor.zoneCur = in.position;
                    editor.repaint();
                    return;
                }

                // v1.33: dragging a zone - moving it, or resizing it by an edge or
                // a corner. The zone keeps its shape in pitch (the move is a ratio,
                // like an arc's move) and its sieve and time grid.
                if (editor.draggingZone)
                {
                    editor.dragZoneTo (in.position);
                    editor.repaint();
                    return;
                }
            }

            void end (const PointerInput&) override
            {
                if (editor.drawingZone)
                {
                    editor.drawingZone = false;
                    auto rect = editor.zoneScreenRect();
                    if (rect.getWidth() >= 8.0f && rect.getHeight() >= 8.0f)
                        editor.addZone (editor.xToTime (editor.zoneStart.x), editor.xToTime (editor.zoneCur.x),
                                        editor.yToFreq (editor.zoneStart.y), editor.yToFreq (editor.zoneCur.y));
                    editor.repaint();
                    return;
                }

                // the zone drag is over - the model changed, so publish it
                if (editor.draggingZone)
                {
                    editor.draggingZone = false;
                    editor.zoneHandle = 0;
                    // R5.5: did the zone really move? A click that only takes
                    // a zone did not - and a gesture that changed nothing is
                    // not an undo step.
                    if (movedSomething())
                    {
                        editor.notify();
                        // v1.33.4 (L15, part 2): the transaction ends here
                        // R5.5: the gesture ends in a command - one undo step.
                        editor.commitGesture();
                    }
                    else
                    {
                        // R5.5: the gesture produced nothing - the transaction
                        // is closed and dropped.
                        editor.cancelGesture();
                    }
                    editor.repaint();
                    return;
                }
            }

            void cancel() override
            {
                editor.drawingZone = false;
                // R5.5: the gesture is cancelled - the zone goes back to
                // where it was, and the transaction is closed and dropped.
                if (editor.draggingZone)
                {
                    editor.draggingZone = false;
                    editor.zoneHandle = 0;
                    restoreZone();
                }
                editor.cancelGesture();
            }

        private:
            ScoreEditor& editor;

            // Did the zone really move? It is compared with the state the
            // drag started from.
            bool movedSomething() const
            {
                if (editor.page == nullptr) return false;

                const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                if (auto* z = editor.findZone (editor.zoneDragId))
                    return ! upic::exactlyEqual (z->t0, editor.zoneDragT0) || ! upic::exactlyEqual (z->t1, editor.zoneDragT1)
                        || ! upic::exactlyEqual (z->f0, editor.zoneDragF0) || ! upic::exactlyEqual (z->f1, editor.zoneDragF1);
                return false;
            }

            // The drag is undone: the zone goes back to where it was.
            void restoreZone() const
            {
                if (editor.page == nullptr) return;

                const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                if (auto* z = editor.findZone (editor.zoneDragId))
                {
                    z->t0 = editor.zoneDragT0; z->t1 = editor.zoneDragT1;
                    z->f0 = editor.zoneDragF0; z->f1 = editor.zoneDragF1;
                }
            }
        };

        //================ the cut, trim and join ============================
        // D3. A click on an arc splits it at the pointer's time; a drag across
        // the arc trims or erases the covered span; a drag from one arc's
        // endpoint to another arc's endpoint joins them. The gesture is
        // previewed in the editor's state and becomes one labelled command on
        // release; a refused gesture leaves the page (and the transaction)
        // alone. Right-click opens the arc menu like the other tools.
        class CutTool : public EditingTool
        {
        public:
            explicit CutTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }

                editor.cutArcId = -1;
                editor.cutDragging = false;
                editor.cutHasJoinFrom = false;
                editor.cutHasJoinTo = false;
                joining = false;
                hitArcId = -1;
                dragging = false;

                const auto ep = editor.hitTester().pickArcEndpoint (in.position);
                if (ep.arcId >= 0 && editor.arcInLayer (ep.arcId))
                {
                    // An endpoint press may become a join (drop on another
                    // arc's endpoint), a trim (drag along the arc) or a split
                    // (a click - in practice refused as too close to the end).
                    joining = true;
                    joinArcId = ep.arcId;
                    pressTime = editor.xToTime (in.position.x);
                    pressPos = in.position;
                    editor.cutArcId = ep.arcId;
                    editor.cutTime0 = pressTime;
                    editor.cutTime1 = pressTime;
                    editor.cutHasJoinFrom = true;
                    editor.cutJoinFrom = endpointScreen (ep.arcId, ep.endpoint);
                    editor.repaint();
                    return;
                }

                const auto hit = editor.hitTester().pickArcTime (in.position);
                if (hit.arcId >= 0)
                {
                    hitArcId = hit.arcId;
                    pressTime = hit.time;
                    pressPos = in.position;
                    editor.cutArcId = hit.arcId;
                    editor.cutTime0 = hit.time;
                    editor.cutTime1 = hit.time;
                }
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (joining)
                {
                    const auto ep = editor.hitTester().pickArcEndpoint (in.position);
                    if (ep.arcId >= 0 && ep.arcId != joinArcId)
                    {
                        editor.cutHasJoinTo = true;
                        editor.cutJoinTo = endpointScreen (ep.arcId, ep.endpoint);
                        editor.cutDragging = false;
                    }
                    else
                    {
                        editor.cutHasJoinTo = false;
                        if ((in.position - pressPos).getDistanceFromOrigin() > 3.0f)
                        {
                            editor.cutArcId = joinArcId;
                            editor.cutDragging = true;
                            editor.cutTime0 = pressTime;
                            editor.cutTime1 = editor.xToTime (in.position.x);
                        }
                    }
                    editor.repaint();
                    return;
                }

                if (hitArcId >= 0 && editor.cutArcId == hitArcId)
                {
                    if ((in.position - pressPos).getDistanceFromOrigin() > 3.0f)
                        dragging = true;
                    if (dragging)
                    {
                        editor.cutDragging = true;
                        editor.cutTime1 = editor.xToTime (in.position.x);
                    }
                    editor.repaint();
                }
            }

            void end (const PointerInput& in) override
            {
                if (joining)
                {
                    const int from = joinArcId;
                    const bool moved = dragging
                        || (in.position - pressPos).getDistanceFromOrigin() > 3.0f;
                    joining = false;
                    editor.cutHasJoinFrom = false;
                    editor.cutHasJoinTo = false;
                    editor.cutArcId = -1;
                    editor.cutDragging = false;
                    const auto ep = editor.hitTester().pickArcEndpoint (in.position);
                    if (ep.arcId >= 0 && ep.arcId != from)
                    {
                        editor.joinArcs (from, ep.arcId);
                    }
                    else if (moved)
                    {
                        const double t0 = pressTime;
                        const double t1 = editor.xToTime (in.position.x);
                        editor.trimArc (from, juce::jmin (t0, t1), juce::jmax (t0, t1));
                    }
                    else
                    {
                        editor.splitArcAt (from, pressTime);
                    }
                    editor.repaint();
                    return;
                }

                if (hitArcId >= 0 && editor.cutArcId == hitArcId)
                {
                    const int id = hitArcId;
                    const bool wasDrag = dragging
                        || (in.position - pressPos).getDistanceFromOrigin() > 3.0f;
                    hitArcId = -1;
                    dragging = false;
                    editor.cutArcId = -1;
                    editor.cutDragging = false;
                    editor.cutHasJoinFrom = false;
                    editor.cutHasJoinTo = false;
                    if (! wasDrag)
                    {
                        editor.splitArcAt (id, pressTime);
                    }
                    else
                    {
                        const double t0 = pressTime;
                        const double t1 = editor.xToTime (in.position.x);
                        editor.trimArc (id, juce::jmin (t0, t1), juce::jmax (t0, t1));
                    }
                    editor.repaint();
                }
            }

            void cancel() override
            {
                joining = false;
                hitArcId = -1;
                dragging = false;
                editor.cutArcId = -1;
                editor.cutDragging = false;
                editor.cutHasJoinFrom = false;
                editor.cutHasJoinTo = false;
                editor.repaint();
            }

        private:
            ScoreEditor& editor;
            bool joining = false;
            int joinArcId = -1;
            int hitArcId = -1;
            double pressTime = 0.0;
            juce::Point<float> pressPos;
            bool dragging = false;

            juce::Point<float> endpointScreen (int id, int endpoint) const
            {
                if (editor.page != nullptr)
                    for (const auto& a : editor.page->arcs)
                        if (a.id == id && ! a.points.empty())
                        {
                            const auto& pt = endpoint == 0 ? a.points.front() : a.points.back();
                            // U9b: the stepped position, which is the one the press had
                            // to land on to find this endpoint at all. The ring the tool
                            // draws marks an endpoint the composer can grab, and under a
                            // coarse grain those are not the same place.
                            return editor.hitTester().painted (pt);
                        }
                return {};
            }
        };

        //================ the stamp and repeat brush =========================
        // D5. A press stamps one transposed copy at the pointer from the
        // source arc (the first selected arc, else the last arc touched).
        // Dragging resamples the pointer path with the freehand's 3 px rule and
        // adds a copy each time the spacing is reached; "follow pitch" makes
        // each copy track the pointer's pitch, otherwise every copy keeps the
        // press's transposition. The whole gesture is one "Stamp the arc"
        // transaction. An overflow stops at the limit with a notice and never
        // adds a partial copy.
        class StampTool : public EditingTool
        {
        public:
            explicit StampTool (ScoreEditor& ed) : editor (ed) {}
            bool gestureInProgress() const { return active; }

            void begin (const PointerInput& in) override
            {
                active = false;
                overflowed = false;
                limitNotified = false;
                stampId = -1;
                copiesAdded = 0;
                addedIds.clear();
                editor.stampPreviewShown = false;
                editor.stampPreviewPos.reset();
                editor.stampPreviewPts.clear();

                if (in.mods.isRightButtonDown()) { editor.beginArcMenu (in.position); return; }
                if (editor.page == nullptr) return;

                const auto p = editor.clampToPlot (in.position);
                stampId = editor.pickStampArcId();
                if (stampId < 0)
                {
                    editor.notice ("No stamp arc: select an arc or draw one first");
                    return;
                }

                const upic::Arc* found = editor.findArc (stampId);
                if (found == nullptr || ! editor.arcInLayer (*found))
                {
                    stampId = -1;
                    editor.notice ("No stamp arc: select an arc or draw one first");
                    return;
                }
                if (found->points.empty())
                {
                    stampId = -1;
                    editor.notice ("The stamp arc has no points");
                    return;
                }
                source = *found;

                settings = upic::stamp::normalise (editor.stampSettings);
                const int pageArcCount = (int) editor.page->arcs.size();
                if (! upic::stamp::hasRoomForCopy (settings, 0, pageArcCount))
                {
                    stampId = -1;
                    if (pageArcCount >= upic::limits::kMaxArcsPerPage)
                        editor.notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                                       + " arcs (the limit) - delete one before stamping");
                    else
                        editor.notice ("The stamp's maximum copy count is reached - nothing was stamped");
                    return;
                }

                nextArcIdBefore = editor.page->nextArcId;
                anchorPos = p;
                lastSample = p;
                basePointerPitch = editor.yToFreq (p.y);
                lastPlacedTime = editor.xToTime (p.x);

                editor.beginGesture ("Stamp the arc");
                active = true;
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (true);
                editor.stampPreviewShown = true;
                editor.stampPreviewPos = p;
                editor.stampPreviewBasePitch = basePointerPitch;

                if (! placeCopyAt (lastPlacedTime, basePointerPitch))
                {
                    // The preflight passed, so this is only reachable if the
                    // model vanished under the gesture: leave no open step.
                    rollback();
                    active = false;
                    editor.stampPreviewShown = false;
                    editor.stampPreviewPos.reset();
                    if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);
                    editor.cancelGesture();
                    return;
                }
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (! active) return;
                // D7: Shift constrains the stamp path to 0/45/90 degrees
                // from the press point, like the Line and Polyline tools.
                const auto p = constrainedPointer (in);
                editor.stampPreviewPos = p;
                samplePath (p);
                editor.repaint();
            }

            void end (const PointerInput& in) override
            {
                if (! active) return;
                const auto p = constrainedPointer (in);
                samplePath (p);

                editor.stampPreviewShown = false;
                editor.stampPreviewPos.reset();
                editor.stampPreviewPts.clear();
                active = false;
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);

                if (copiesAdded > 0)
                {
                    editor.notify();
                    editor.commitGesture();
                }
                else
                {
                    rollback();
                    editor.cancelGesture();
                }
                editor.repaint();
            }

            void cancel() override
            {
                editor.stampPreviewShown = false;
                editor.stampPreviewPos.reset();
                editor.stampPreviewPts.clear();
                if (! active) return;
                rollback();
                active = false;
                if (editor.onArcEditingChanged != nullptr) editor.onArcEditingChanged (false);
                editor.cancelGesture();
                editor.repaint();
            }

        private:
            ScoreEditor& editor;
            upic::Arc source;
            upic::stamp::StampSettings settings;
            int stampId = -1;
            int copiesAdded = 0;
            int nextArcIdBefore = 0;
            bool active = false;
            bool overflowed = false;
            bool limitNotified = false;
            std::vector<int> addedIds;
            juce::Point<float> anchorPos;
            juce::Point<float> lastSample;
            double basePointerPitch = 0.0;
            double lastPlacedTime = 0.0;

            juce::Point<float> constrainedPointer (const PointerInput& in) const
            {
                auto p = editor.clampToPlot (in.position);
                if (in.mods.isShiftDown())
                    p = editor.clampToPlot (constrainAngle45 (anchorPos, p));
                return p;
            }

            void samplePath (juce::Point<float> p)
            {
                // Same 3 px rule as the freehand stroke.
                if (std::abs (p.x - lastSample.x) <= 3.0f
                    && std::abs (p.y - lastSample.y) <= 3.0f)
                    return;
                lastSample = p;

                const double t = editor.xToTime (p.x);
                const double f = editor.yToFreq (p.y);
                const double spacing = upic::stamp::resolveSpacingSeconds (settings, editor.timeGrid);
                if (! overflowed && upic::stamp::spacingReached (lastPlacedTime, t, spacing))
                {
                    if (placeCopyAt (t, f))
                        lastPlacedTime = t;
                }
            }

            bool placeCopyAt (double pointerTime, double pointerPitch)
            {
                if (overflowed || editor.page == nullptr) return false;
                const int pageArcCount = (int) editor.page->arcs.size();
                if (! upic::stamp::hasRoomForCopy (settings, copiesAdded, pageArcCount))
                {
                    overflowed = true;
                    editor.stampPreviewShown = false;
                    if (! limitNotified)
                    {
                        limitNotified = true;
                        if (pageArcCount >= upic::limits::kMaxArcsPerPage)
                            editor.notice ("This page already holds " + juce::String (upic::limits::kMaxArcsPerPage)
                                           + " arcs (the limit) - stop stamping");
                        else
                            editor.notice ("The stamp reached its limit of " + juce::String (settings.maxCopies)
                                           + " copies");
                    }
                    return false;
                }

                const double pitch = settings.followPitch ? pointerPitch : basePointerPitch;
                auto pts = editor.stampCopyPointsFor (source, pointerTime, pitch);
                if (pts.empty()) return false;

                int newId = -1;
                if (! editor.appendStampCopy (source, std::move (pts), newId))
                    return false;
                ++copiesAdded;
                addedIds.push_back (newId);
                editor.notify();
                return true;
            }

            void rollback()
            {
                if (editor.page == nullptr) return;
                {
                    const juce::ScopedLock modelSl (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                    auto& v = editor.page->arcs;
                    v.erase (std::remove_if (v.begin(), v.end(), [this] (const upic::Arc& a)
                    {
                        return std::find (addedIds.begin(), addedIds.end(), a.id) != addedIds.end();
                    }), v.end());
                    editor.page->nextArcId = nextArcIdBefore;
                }
                addedIds.clear();
                copiesAdded = 0;
            }
        };

        //================ the measure tool ===================================
        // D6. A view-only measuring tape: press and drag between two points
        // and the renderer shows the line and its readout (time, frequency,
        // ratio, semitones and cents). It never opens a transaction, selects
        // nothing and adds no arc. Shift locks the drag to the nearer screen
        // axis (horizontal or vertical). Right-click or Esc clears the overlay.
        class MeasureTool : public EditingTool
        {
        public:
            explicit MeasureTool (ScoreEditor& ed) : editor (ed) {}

            void begin (const PointerInput& in) override
            {
                if (in.mods.isRightButtonDown())
                {
                    editor.clearMeasure();
                    return;
                }
                auto pa = editor.clampToPlot (in.position);
                upic::geom_snap::Kind ka = upic::geom_snap::Kind::none;
                if (editor.snap && editor.snapToGeometry)
                    pa = editor.snapMeasurePoint (pa, ka);
                editor.measureA = pa;
                editor.measureB = pa;
                editor.measureSnapA = ka;
                editor.measureSnapB = upic::geom_snap::Kind::none;
                editor.measureShown = true;
                editor.measureDragging = true;
                editor.updateMeasureSnapMarker();
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (! editor.measureDragging) return;
                upic::geom_snap::Kind kind = upic::geom_snap::Kind::none;
                editor.measureB = pointFor (in, kind);
                editor.measureSnapB = kind;
                editor.updateMeasureSnapMarker();
                editor.repaint();
            }

            void end (const PointerInput& in) override
            {
                if (! editor.measureDragging) return;
                upic::geom_snap::Kind kind = upic::geom_snap::Kind::none;
                editor.measureB = pointFor (in, kind);
                editor.measureSnapB = kind;
                editor.measureDragging = false;
                editor.measureShown = true;
                editor.updateMeasureSnapMarker();
                editor.repaint();
            }

            void cancel() override
            {
                editor.clearMeasure();
            }

        private:
            ScoreEditor& editor;

            juce::Point<float> pointFor (const PointerInput& in,
                                         upic::geom_snap::Kind& kind) const
            {
                auto p = editor.clampToPlot (in.position);
                const bool shift = in.mods.isShiftDown();
                bool lockHorizontal = false;
                if (shift)
                {
                    const float dx = p.x - editor.measureA.x;
                    const float dy = p.y - editor.measureA.y;
                    lockHorizontal = std::abs (dx) >= std::abs (dy);
                    if (lockHorizontal)
                        p.y = editor.measureA.y;       // horizontal
                    else
                        p.x = editor.measureA.x;       // vertical
                }
                kind = upic::geom_snap::Kind::none;
                if (editor.snap && editor.snapToGeometry)
                {
                    // D7: snap the endpoint to the geometry when a target is
                    // in range. Shift's axis lock stays exact.
                    const auto snapped = editor.snapMeasurePoint (p, kind);
                    if (kind != upic::geom_snap::Kind::none)
                    {
                        p = snapped;
                        if (shift)
                        {
                            if (lockHorizontal) p.y = editor.measureA.y;
                            else p.x = editor.measureA.x;
                        }
                    }
                }
                return p;
            }
        };

        class PointsTool : public EditingTool
        {
        public:
            explicit PointsTool (ScoreEditor& e) : editor (e) {}

            void begin (const PointerInput& in) override
            {
                cancel();
                const auto tester = editor.hitTester();
                const auto hit = tester.pickPoint (in.position);
                if (in.mods.isRightButtonDown())
                {
                    if (hit && selection.count (*hit) == 0) selection = { *hit };
                    showMenu (in.position, tester.pickPointSegment (in.position));
                    editor.repaint();
                    return;
                }

                origin = in.position;
                additive = in.mods.isShiftDown();
                toggle = in.mods.isCtrlDown() || in.mods.isCommandDown();
                if (in.clickCount >= 2 && ! hit)
                {
                    insert (tester.pickPointSegment (in.position), tester.mapper.xToTime (in.position.x));
                    return;
                }
                if (hit)
                {
                    if (toggle && selection.erase (*hit) != 0)
                    {
                        editor.repaint();
                        return;
                    }
                    if (! additive && ! toggle && selection.count (*hit) == 0) selection.clear();
                    selection.insert (*hit);
                    anchor = hit;
                    intensity = in.mods.isAltDown();
                }
                else
                {
                    marquee = true;
                    box = {};
                }
                editor.repaint();
            }

            void update (const PointerInput& in) override
            {
                if (! anchor && ! marquee) return;
                dragged = true;
                const auto pos = editor.clampToPlot (in.position);
                if (marquee)
                    box = juce::Rectangle<float> (origin, pos);
                else if (intensity)
                    preview = translated (0.0, 0.0, (origin.y - in.position.y) / 140.0f);
                else
                    preview = translated (editor.xToTime (pos.x) - editor.xToTime (origin.x),
                                          std::log2 (editor.yToFreq (pos.y) / editor.yToFreq (origin.y)), 0.0f);
                editor.repaint();
            }

            void end (const PointerInput& in) override
            {
                if (! anchor && ! marquee) return;
                if (dragged) update (in);
                if (marquee)
                {
                    if (! additive && ! toggle) selection.clear();
                    if (! box.isEmpty())
                        for (const auto& arc : editor.page->arcs)
                        {
                            if (arc.mode != editor.layer) continue;
                            for (int i = 0; i < (int) arc.points.size(); ++i)
                            {
                                const auto& pt = arc.points[(size_t) i];
                                if (! box.contains (editor.timeToX (pt.t), editor.freqToY (pt.freq))) continue;
                                const PointRef ref { arc.id, i };
                                if (! toggle || selection.erase (ref) == 0) selection.insert (ref);
                            }
                        }
                }
                else if (dragged)
                    applyChanges (preview, intensity ? "Edit intensity" : "Move points");
                else if (! additive && ! toggle && ! intensity)
                    selection = { *anchor };
                cancel();
            }

            void cancel() override
            {
                anchor.reset();
                preview.clear();
                box = {};
                marquee = dragged = intensity = false;
                editor.repaint();
            }

            void reset()
            {
                ++menuGeneration;
                selection.clear();
                cancel();
            }

            bool keyPressed (const juce::KeyPress& key)
            {
                const int code = key.getKeyCode();
                if (code == juce::KeyPress::escapeKey)
                {
                    if (anchor || marquee) cancel();
                    else reset();
                    return true;
                }
                if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
                {
                    cancel();
                    deletePoints();
                    return true;
                }

                const bool command = key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown();
                if (command && (code == 'A' || code == 'a' || code == 'D' || code == 'd'))
                {
                    cancel();
                    if (editor.page && (code == 'A' || code == 'a'))
                        for (const auto& arc : editor.page->arcs)
                            if (arc.mode == editor.layer)
                                for (int i = 0; i < (int) arc.points.size(); ++i)
                                    selection.insert ({ arc.id, i });
                    editor.repaint();
                    return true;
                }

                const int horizontal = (code == juce::KeyPress::rightKey) - (code == juce::KeyPress::leftKey);
                const int vertical = (code == juce::KeyPress::upKey) - (code == juce::KeyPress::downKey);
                if (horizontal == 0 && vertical == 0) return false;
                if (anchor || marquee) return true;
                const bool coarse = key.getModifiers().isShiftDown();
                const double timeStep = coarse ? (editor.timeGrid > 0.0 ? 1.0 / editor.timeGrid : 0.25) : 0.02;
                applyChanges (translated (horizontal * timeStep, vertical * (coarse ? 1.0 : 1.0 / 12.0), 0.0f),
                              "Move points");
                return true;
            }

            std::optional<float> auditionIntensity() const
            {
                if (! anchor || ! editor.page) return {};
                const auto* arc = editor.findArc (anchor->arcId);
                if (arc == nullptr || anchor->index >= (int) arc->points.size()) return {};
                const auto changed = preview.find (*anchor);
                return changed != preview.end() ? changed->second.i : arc->points[(size_t) anchor->index].i;
            }

            void applyRenderState (score_render::State& state) const
            {
                state.selectedPoints = &selection;
                if (! preview.empty()) state.pointPreview = &preview;
                if (marquee)
                {
                    state.selectingMarquee = true;
                    state.marqueeRect = box;
                }
                if (intensity && dragged && anchor)
                {
                    const auto* arc = editor.findArc (anchor->arcId);
                    if (arc == nullptr || anchor->index >= (int) arc->points.size()) return;
                    const auto it = preview.find (*anchor);
                    const auto& pt = it != preview.end() ? it->second : arc->points[(size_t) anchor->index];
                    state.pointIntensityLabel = "Intensity " + juce::String (pt.i, 2);
                    state.pointIntensityPosition = { editor.timeToX (pt.t), editor.freqToY (pt.freq) };
                }
            }

        private:
            using PointRef = score_hit_test::PointRef;
            using Changes = std::map<PointRef, ArcPoint>;

            ScoreEditor& editor;
            std::set<PointRef> selection;
            Changes preview;
            std::optional<PointRef> anchor;
            juce::Point<float> origin;
            juce::Rectangle<float> box;
            bool marquee = false, dragged = false, intensity = false;
            bool additive = false, toggle = false;
            unsigned menuGeneration = 0;

            template <typename Visit>
            void visitSelected (Visit visit) const
            {
                if (! editor.page || selection.empty()) return;
                for (const auto& arc : editor.page->arcs)
                {
                    if (arc.mode != editor.layer) continue;
                    for (auto it = selection.lower_bound ({ arc.id, 0 });
                         it != selection.end() && it->arcId == arc.id && it->index < (int) arc.points.size(); ++it)
                        visit (arc, *it, arc.points[(size_t) it->index]);
                }
            }

            Changes translated (double dt, double octaves, float di) const
            {
                if (! editor.page || (upic::exactlyEqual (dt, 0.0) && upic::exactlyEqual (octaves, 0.0) && upic::exactlyEqual (di, 0.0f))) return {};
                if (! upic::exactlyEqual (dt, 0.0))
                {
                    constexpr double spacing = 1.0e-6;
                    double lo = std::min (0.0, dt), hi = std::max (0.0, dt);
                    visitSelected ([&] (const Arc& arc, PointRef ref, const ArcPoint& point)
                    {
                        double minTime = 0.0, maxTime = editor.page->durationSec;
                        const size_t i = (size_t) ref.index;
                        // Preserve the internal spacing of a selected run.
                        // Existing coincident points may remain coincident.
                        if (i > 0 && selection.count ({ arc.id, ref.index - 1 }) == 0)
                        {
                            const double neighbour = arc.points[i - 1].t;
                            minTime = std::max (minTime, neighbour + std::min (spacing, point.t - neighbour));
                        }
                        if (i + 1 < arc.points.size() && selection.count ({ arc.id, ref.index + 1 }) == 0)
                        {
                            const double neighbour = arc.points[i + 1].t;
                            maxTime = std::min (maxTime, neighbour - std::min (spacing, neighbour - point.t));
                        }
                        lo = std::max (lo, minTime - point.t);
                        hi = std::min (hi, maxTime - point.t);
                    });
                    dt = lo <= hi ? juce::jlimit (lo, hi, dt) : 0.0;
                }

                const double pitchScale = std::exp2 (octaves);
                Changes changes;
                visitSelected ([&] (const Arc&, PointRef ref, const ArcPoint& point)
                {
                    auto updated = point;
                    updated.t += dt;
                    if (! upic::exactlyEqual (octaves, 0.0))
                        updated.freq = juce::jlimit (editor.page->pitchLo, editor.page->pitchHi, point.freq * pitchScale);
                    if (! upic::exactlyEqual (di, 0.0f)) updated.i = juce::jlimit (0.0f, 1.0f, point.i + di);
                    if (! upic::exactlyEqual (updated.t, point.t) || ! upic::exactlyEqual (updated.freq, point.freq) || ! upic::exactlyEqual (updated.i, point.i))
                        changes.emplace (ref, updated);
                });
                return changes;
            }

            template <typename Edit>
            void commit (const juce::String& label, Edit edit)
            {
                editor.beginGesture (label);
                {
                    const juce::ScopedLock lock (editor.modelLock != nullptr ? *editor.modelLock : editor.dummyLock);
                    edit();
                }
                editor.notify();
                editor.commitGesture();
            }

            void applyChanges (const Changes& changes, const juce::String& label)
            {
                if (! editor.page || changes.empty()) return;
                commit (label, [&]
                {
                    for (auto& arc : editor.page->arcs)
                    {
                        if (arc.mode != editor.layer) continue;
                        for (auto it = changes.lower_bound ({ arc.id, 0 });
                             it != changes.end() && it->first.arcId == arc.id && it->first.index < (int) arc.points.size(); ++it)
                            arc.points[(size_t) it->first.index] = it->second;
                    }
                });
            }

            static ArcPoint interpolate (const ArcPoint& left, const ArcPoint& right, double time)
            {
                const double fraction = (time - left.t) / (right.t - left.t);
                const double pitch = std::exp2 ((1.0 - fraction) * std::log2 (left.freq) + fraction * std::log2 (right.freq));
                return { time, pitch, (float) (left.i + fraction * (right.i - left.i)) };
            }

            void insert (std::optional<PointRef> segment, double time)
            {
                if (! segment) return;
                auto* arc = editor.findArc (segment->arcId);
                const int i = segment->index;
                if (! arc || arc->mode != editor.layer || i <= 0 || i >= (int) arc->points.size()) return;
                if ((int) arc->points.size() >= limits::kMaxPointsPerArc)
                {
                    editor.notice ("This arc already holds the maximum number of points");
                    return;
                }
                const auto& left = arc->points[(size_t) i - 1];
                const auto& right = arc->points[(size_t) i];
                if (time <= left.t || time >= right.t) return;
                const auto point = interpolate (left, right, time);
                commit ("Add a point", [&] { arc->points.insert (arc->points.begin() + i, point); });
                selection = { *segment };
                editor.repaint();
            }

            void deletePoints()
            {
                if (! editor.page || selection.empty()) return;
                std::map<int, std::vector<ArcPoint>> replacements;
                for (const auto& arc : editor.page->arcs)
                {
                    const auto first = selection.lower_bound ({ arc.id, 0 });
                    if (arc.mode != editor.layer || first == selection.end() || first->arcId != arc.id) continue;
                    std::vector<ArcPoint> kept;
                    for (int i = 0; i < (int) arc.points.size(); ++i)
                        if (selection.count ({ arc.id, i }) == 0) kept.push_back (arc.points[(size_t) i]);
                    // Keep the first point if the whole arc is selected.
                    // Arc IDs, routing, and modulator references survive.
                    if (kept.empty() && ! arc.points.empty()) kept.push_back (arc.points.front());
                    if (kept.size() != arc.points.size()) replacements.emplace (arc.id, std::move (kept));
                }
                if (replacements.empty()) return;
                commit ("Delete points", [&]
                {
                    for (auto& arc : editor.page->arcs)
                        if (auto it = replacements.find (arc.id); it != replacements.end())
                            arc.points = std::move (it->second);
                });
                selection.clear();
                editor.repaint();
            }

            Changes menuChanges (bool smooth) const
            {
                Changes changes;
                visitSelected ([&] (const Arc& arc, PointRef ref, const ArcPoint& point)
                {
                    auto updated = point;
                    if (smooth)
                    {
                        const size_t i = (size_t) ref.index;
                        if (i == 0 || i + 1 == arc.points.size() || arc.points[i - 1].t >= arc.points[i + 1].t) return;
                        updated.freq = interpolate (arc.points[i - 1], arc.points[i + 1], point.t).freq;
                    }
                    else
                        updated.i = 1.0f;
                    if (! upic::exactlyEqual (updated.freq, point.freq) || ! upic::exactlyEqual (updated.i, point.i)) changes.emplace (ref, updated);
                });
                return changes;
            }

            void showMenu (juce::Point<float> pos, std::optional<PointRef> segment)
            {
                ScoreEditor::BeautifyRanges ranges;
                for (const auto ref : selection)
                {
                    const auto [it, inserted] = ranges.try_emplace (ref.arcId, ref.index, ref.index);
                    if (! inserted) it->second.second = ref.index;
                }
                juce::PopupMenu menu;
                menu.addItem (1, "Add a point", segment.has_value());
                menu.addItem (2, "Delete points", ! selection.empty());
                menu.addItem (3, "Smooth pitch", ! menuChanges (true).empty());
                menu.addItem (4, "Reset intensity", ! menuChanges (false).empty());
                const auto hasRange = std::any_of (ranges.begin(), ranges.end(), [] (const auto& item)
                {
                    return item.second.first < item.second.second;
                });
                editor.addBeautifyMenu (menu, hasRange);
                const double time = editor.xToTime (pos.x);
                const auto generation = ++menuGeneration;
                menu.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<ScoreEditor> (&editor),
                                                                 generation, segment, time, capturedRanges = std::move (ranges)] (int item)
                {
                    if (safe == nullptr || safe->getTool() != ScoreEditor::Points) return;
                    auto& self = *safe->pointsTool;
                    if (self.menuGeneration != generation) return;
                    if (safe->applyBeautify (item, &capturedRanges)) return;
                    if (item == 1) self.insert (segment, time);
                    if (item == 2) self.deletePoints();
                    if (item == 3) self.applyChanges (self.menuChanges (true), "Smooth points");
                    if (item == 4) self.applyChanges (self.menuChanges (false), "Reset intensity");
                });
            }
        };
    }
}
