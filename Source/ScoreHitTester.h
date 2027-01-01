#pragma once

//==============================================================================
// R5.3 (the review's R045): the score canvas's hit tester.
//
// What is under the cursor? The score canvas answers that question three
// times over: which arcs are near the point (the nearest one wins, the rest
// are the shift-click's cycle), which zone is under the point (the topmost
// one, and its border is grabbable), and which of the zone's edges or
// corners is under the point.
//
// The review asks for the hit testing to be a thing of its own (R045,
// "Extract ScoreHitTester") and says what it is for:
//
//   "`ScoreHitTester` should identify arcs, points or handles under a given
//    coordinate." (section 24)
//
// This is that hit tester. It answers from what it is handed: the mapper
// (where the plot is and how the page's time and pitch map onto the screen),
// the page (the arcs and the zones), the layer (only this layer's arcs are
// under the cursor) and whether a touch pointer has been seen (a finger gets
// a wider grab band). It reads them and writes nothing.
//
// The bodies are the editor's, body for body; the suite
// (Source/SelfTestScoreHitTest.cpp) pins them.
//
// It is a header of its own so that the editor, the render and the tools can
// all ask the same question and get the same answer. The editor's gesture
// stays in the editor: the hit tester answers, the editor acts.

#include <JuceHeader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "ScoreCoordinateMapper.h"
#include "UpicModel.h"
#include "FreqSpace.h"

namespace upic
{
    namespace score_hit_test
    {
        struct PointRef
        {
            int arcId;
            int index;

            bool operator< (const PointRef& other) const
            {
                return arcId < other.arcId || (arcId == other.arcId && index < other.index);
            }
        };

        struct SelectionHandle
        {
            int x, y;

            juce::Point<float> centre (juce::Rectangle<float> box) const
            {
                return { box.getCentreX() + (float) x * box.getWidth() * 0.5f,
                         box.getCentreY() - (float) y * box.getHeight() * 0.5f };
            }
        };

        inline constexpr std::array<SelectionHandle, 8> selectionHandles
            {{ {-1, -1}, {-1, 1}, {1, -1}, {1, 1}, {-1, 0}, {1, 0}, {0, -1}, {0, 1} }};

        inline juce::Rectangle<float> selectionBox (const ArcBounds& bounds, const ArcFrame& frame,
                                                     const score_coordinates::ScoreCoordinateMapper& mapper)
        {
            if (! bounds.valid) return {};
            const juce::Rectangle<float> points (
                { mapper.timeToX (frame.denormX (bounds.x0)), mapper.freqToY (frame.denormY (bounds.y1)) },
                { mapper.timeToX (frame.denormX (bounds.x1)), mapper.freqToY (frame.denormY (bounds.y0)) });
            return points.withSizeKeepingCentre (std::max (20.0f, points.getWidth()),
                                                 std::max (20.0f, points.getHeight()));
        }

        //================ the hit tester =====================================
        struct ScoreHitTester
        {
            // The mapping the questions are asked in.
            score_coordinates::ScoreCoordinateMapper mapper;

            // The page the arcs and the zones are on.
            const Page* page = nullptr;

            // Only this layer's arcs are under the cursor (0 osc / 1 sample /
            // 2 live).
            int layer = 0;

            // A touch pointer has been seen: the grab band is wider (fat
            // fingers, no hover).
            bool touchSeen = false;

            std::optional<SelectionHandle> pickSelectionHandle (juce::Point<float> pos,
                                                                  juce::Rectangle<float> box) const
            {
                if (box.isEmpty()) return {};
                const float radius = touchSeen ? 10.0f : 7.0f;
                std::optional<SelectionHandle> hit;
                float bestDistance = radius;
                for (const auto handle : selectionHandles)
                {
                    const float distance = handle.centre (box).getDistanceFrom (pos);
                    if (distance >= bestDistance) continue;
                    bestDistance = distance;
                    hit = handle;
                }
                return hit;
            }

            // -- the arcs ------------------------------------------------------
            // Where a stored point is seen. A page with a pitch grain paints the
            // arc as the staircase that grain steps it into: ScoreRenderer's
            // geomAt for the line and stepFreq for the point dots, both of them
            // this same temperament step. So the stepped position is where the
            // line the user can grab actually is. The point keeps its own index:
            // an edit changes the drawn value and the canvas re-steps whatever
            // that becomes. With no grain this is the mapping every answer here
            // used before. The renderer's half of the same rule is paintedArc, so
            // the arc's stroke, its dots, its end tag, the Cut tool's highlight of
            // the arc it holds and the ring it puts on an endpoint all wear this
            // step, an onion-skin ghost wears the step of the page it is drawn from,
            // and the selection box closes on the ladder because the select tool
            // folds its corners from this same step before asking for the rectangle.
            // Nothing the canvas paints is left on the stored points; the step is the
            // caller's, since selectionBox below takes whatever bounds it is handed
            // and knows no grain of its own.
            juce::Point<float> painted (const ArcPoint& pt) const
            {
                const int grain = page != nullptr ? page->pitchGrain : 0;
                return { mapper.timeToX (pt.t),
                         mapper.freqToY (grain > 0 ? applyTemperament (pt.freq, grain, kDefaultRefFreq)
                                                   : pt.freq) };
            }

            // All arcs whose line - drawn, or stepped by the page's grain where
            // there is one - passes within maxD pixels of pos, nearest first.
            // Touch pointers get a wider grab band.
            std::vector<int> arcsNear (juce::Point<float> pos, float maxD = -1.0f) const
            {
                if (maxD <= 0.0f) maxD = touchSeen ? 20.0f : 12.0f;
                std::vector<std::pair<float, int>> hits;
                if (! page) return {};
                for (const auto& a : page->arcs)
                {
                    if (a.mode != layer) continue;
                    float bestD = maxD;
                    for (const auto& pt : a.points)
                    {
                        const auto screen = painted (pt);
                        bestD = juce::jmin(bestD, (float) std::hypot(screen.x - pos.x,
                                                                     screen.y - pos.y));
                    }
                    for (size_t i = 1; i < a.points.size(); ++i)
                    {
                        juce::Point<float> p0 = painted (a.points[i-1]);
                        juce::Point<float> p1 = painted (a.points[i]);
                        juce::Line<float> seg(p0, p1);
                        juce::Point<float> nearest;
                        const float d = seg.getDistanceFromPoint(pos, nearest);
                        if (d < bestD && pos.x >= juce::jmin(p0.x, p1.x) - 4
                                      && pos.x <= juce::jmax(p0.x, p1.x) + 4)
                            bestD = d;
                    }
                    if (bestD < maxD) hits.push_back({ bestD, a.id });
                }
                std::sort(hits.begin(), hits.end(), [](auto& x, auto& y){ return x.first < y.first; });
                std::vector<int> out;
                for (const auto& h : hits) out.push_back(h.second);
                return out;
            }

            // The nearest arc under pos (-1 if none).
            int pickArc (juce::Point<float> pos) const
            {
                auto v = arcsNear(pos);
                return v.empty() ? -1 : v.front();
            }

            // D3: the nearest arc under pos and the time at the pointer. The
            // time is the mapper's time axis, the same mapping the arcs were
            // hit tested in, so the cut lands where the pointer points.
            struct ArcTimeHit
            {
                int arcId = -1;
                double time = 0.0;
            };

            ArcTimeHit pickArcTime (juce::Point<float> pos) const
            {
                ArcTimeHit h;
                h.arcId = pickArc (pos);
                h.time = mapper.xToTime (pos.x);
                return h;
            }

            // D3: the nearest arc endpoint under pos. 0 = the arc's start,
            // 1 = its end. Touch pointers get the wider grab band.
            struct ArcEndpointHit
            {
                int arcId = -1;
                int endpoint = -1;
                float distance = 0.0f;
            };

            ArcEndpointHit pickArcEndpoint (juce::Point<float> pos, float maxD = -1.0f) const
            {
                if (maxD <= 0.0f) maxD = touchSeen ? 20.0f : 12.0f;
                ArcEndpointHit best;
                if (! page) return best;
                float bestD = maxD;
                for (const auto& a : page->arcs)
                {
                    if (a.mode != layer || a.points.empty()) continue;
                    for (int e = 0; e < 2; ++e)
                    {
                        if (e == 1 && a.points.size() == 1) continue;
                        const auto& pt = e == 0 ? a.points.front() : a.points.back();
                        const juce::Point<float> p = painted (pt);
                        const float d = p.getDistanceFrom (pos);
                        if (d < bestD)
                        {
                            bestD = d;
                            best.arcId = a.id;
                            best.endpoint = e;
                            best.distance = d;
                        }
                    }
                }
                return best;
            }

            std::optional<PointRef> pickPoint (juce::Point<float> pos) const
            {
                if (! page) return {};
                float bestDistance = touchSeen ? 16.0f : 7.0f;
                std::optional<PointRef> best;
                // At the same screen position, prefer the arc drawn on top.
                for (auto arc = page->arcs.rbegin(); arc != page->arcs.rend(); ++arc)
                {
                    if (arc->mode != layer) continue;
                    for (int i = 0; i < (int) arc->points.size(); ++i)
                    {
                        const auto& pt = arc->points[(size_t) i];
                        const juce::Point<float> screen = painted (pt);
                        const float distance = screen.getDistanceFrom (pos);
                        if (! mapper.plot.expanded (0.5f).contains (screen) || distance >= bestDistance) continue;
                        bestDistance = distance;
                        best = PointRef { arc->id, i };
                    }
                }
                return best;
            }

            // The nearest segment which brackets the pointer's time. A knot
            // or a vertical segment cannot be split at the same time.
            std::optional<PointRef> pickPointSegment (juce::Point<float> pos) const
            {
                if (! page) return {};
                const double time = mapper.xToTime (pos.x);
                float bestDistance = touchSeen ? 20.0f : 12.0f;
                std::optional<PointRef> best;
                for (auto arc = page->arcs.rbegin(); arc != page->arcs.rend(); ++arc)
                {
                    if (arc->mode != layer) continue;
                    for (int i = 1; i < (int) arc->points.size(); ++i)
                    {
                        const auto& left = arc->points[(size_t) i - 1];
                        const auto& right = arc->points[(size_t) i];
                        if (time <= left.t || time >= right.t) continue;
                        const juce::Line<float> line (painted (left), painted (right));
                        juce::Point<float> nearest;
                        const float distance = line.getDistanceFromPoint (pos, nearest);
                        if (distance >= bestDistance) continue;
                        bestDistance = distance;
                        best = PointRef { arc->id, i };
                    }
                }
                return best;
            }

            // -- the zones -----------------------------------------------------
            // The zone under pos (-1 if none). The topmost (last drawn) first.
            // A few pixels of slack let the border itself be grabbed for a
            // move/resize (the exact edge can round to just outside the
            // time/frequency rectangle).
            int pickZone (juce::Point<float> pos) const
            {
                if (! page) return -1;
                const double t = mapper.xToTime(pos.x), f = mapper.yToFreq(pos.y);
                for (auto it = page->zones.rbegin(); it != page->zones.rend(); ++it)
                    if (it->contains(t, f) || mapper.zoneRect(*it).expanded (4.0f).contains (pos))
                        return it->id;
                return -1;
            }

            // Which edge or corner of the zone is under pos?
            // 0 = none (move the whole zone), 1 = left, 2 = right, 3 = top,
            // 4 = bottom, 5..8 = the corners (top-left, top-right,
            // bottom-left, bottom-right).
            int zoneHandleAt (const SieveZone& z, juce::Point<float> pos) const
            {
                const auto r = mapper.zoneRect (z);
                const float h = 7.0f;
                const bool onL = std::abs (pos.x - r.getX())      <= h;
                const bool onR = std::abs (pos.x - r.getRight())  <= h;
                const bool onT = std::abs (pos.y - r.getY())      <= h;
                const bool onB = std::abs (pos.y - r.getBottom()) <= h;
                if (onL && onT) return 5;
                if (onR && onT) return 6;
                if (onL && onB) return 7;
                if (onR && onB) return 8;
                if (onL) return 1;
                if (onR) return 2;
                if (onT) return 3;
                if (onB) return 4;
                return 0;
            }
        };
    }
}
