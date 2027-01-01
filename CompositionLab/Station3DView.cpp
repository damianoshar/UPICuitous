#include "Station3DView.h"
#include "ScoreColours.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace {

// Two rows of ten signed Z swatches sampled from Campos frame 162603.
constexpr juce::uint32 zColours[] {
    0xff14139cu, 0xff2222a5u, 0xff3233adu, 0xff4443b2u, 0xff5556b9u,
    0xff6b69c2u, 0xff7f7ccau, 0xff9191d1u, 0xffa5a4d7u, 0xffbabadfu,
    0xffd6b8ffu, 0xffdaa1edu, 0xffde89d5u, 0xffe171bfu, 0xffe45aa9u,
    0xffe54196u, 0xffe72980u, 0xffe7006bu, 0xffec0159u, 0xfff00043u
};
constexpr int zLabel (int index) { return -127 + 13 * index; }

int zBandIndex (double z, Station3DView::ColourMode mode)
{
    const double value = mode == Station3DView::ColourMode::UnitZ ? z * 127.0 : z;
    const auto bounded = juce::jlimit (-127.0, 120.0, std::isnan (value) ? 0.0 : value);
    return (int) std::round ((bounded + 127.0) / 13.0);
}

juce::Colour voiceColour (int voice)
{
    static const juce::Colour palette[6] = {
        juce::Colour (0xff8fd0a0), juce::Colour (0xff7fb0d0),
        juce::Colour (0xffd0b080), juce::Colour (0xffd080b0),
        juce::Colour (0xffb0d080), juce::Colour (0xffc090d0)
    };
    return palette[((voice % 6) + 6) % 6];
}

juce::Colour dynamicsColour (float depth)
{
    const float t = juce::jlimit (0.0f, 1.0f, depth);
    return juce::Colour (0xff7fb0d0).interpolatedWith (
        juce::Colour (0xffff9a6a), t);
}

int tracerGroup (Station3DView::TracerMode mode, const guerrero::station::StationPoint& point)
{
    return mode == Station3DView::TracerMode::Material ? (int) point.materialId : (int) point.voiceId;
}

} // anonymous namespace

void Station3DView::setModel (
    const guerrero::station::StationModel* newModel)
{
    model = newModel;
    drawSegments = false;
    clearPointHover();
    repaint();
}

void Station3DView::setSegmentModel (const guerrero::station::StationModel* newModel)
{
    model = newModel;
    drawSegments = true;
    clearPointHover();
    repaint();
}

std::optional<Station3DView::SegmentHit> Station3DView::segmentAt (
    juce::Point<float> screen, std::optional<juce::Point<double>>* planePosition) const
{
    if (planePosition)
        planePosition->reset();
    if (! drawSegments || model == nullptr || model->points.empty() || ! drawingArea().contains (screen))
        return std::nullopt;
    const auto frame = projectionFrame();
    float bestDistanceSquared = 8.0f * 8.0f;
    std::optional<SegmentHit> hit;
    for (size_t i = 1; i < model->points.size(); i += 2)
    {
        if (segmentVisible && ! segmentVisible (i / 2))
            continue;
        const auto& from = model->points[i - 1].position;
        const auto& to = model->points[i].position;
        const auto a = projectedPoint (frame, from);
        const auto delta = projectedPoint (frame, to) - a;
        const auto offset = screen - a;
        const auto lengthSquared = delta.x * delta.x + delta.y * delta.y;
        const auto t = lengthSquared > 0.0f
            ? std::clamp ((offset.x * delta.x + offset.y * delta.y) / lengthSquared, 0.0f, 1.0f) : 0.0f;
        const auto distance = offset - delta * t;
        const auto distanceSquared = distance.x * distance.x + distance.y * distance.y;
        if (distanceSquared < bestDistanceSquared)
        {
            bestDistanceSquared = distanceSquared;
            hit = SegmentHit {i / 2, {from.x + t * (to.x - from.x),
                                     from.y + t * (to.y - from.y),
                                     from.z + t * (to.z - from.z)}};
        }
    }
    if (! hit && planePosition)
        *planePosition = planePositionAt (frame, screen);
    return hit;
}

std::optional<juce::Point<double>> Station3DView::planePositionAt (
    const ProjectionFrame& frame, juce::Point<float> screen) const
{
    // Do not infer a depth or a coordinate on an axis without a usable span.
    if (axisView == AxisView::Arbitrary || perspective != 0.0 || frame.plot.isEmpty()
        || frame.maxH - frame.minH < 1.0e-9 || frame.maxV - frame.minV < 1.0e-9)
        return std::nullopt;
    const auto centre = frame.plot.getCentre();
    const auto base = centre + (screen - viewPan - centre) / (float) viewZoom;
    const double u = (base.x - frame.plot.getX()) / frame.plot.getWidth();
    const double v = (frame.plot.getBottom() - base.y) / frame.plot.getHeight();
    return juce::Point<double> (frame.minH + u * (frame.maxH - frame.minH),
                                frame.minV + v * (frame.maxV - frame.minV));
}

void Station3DView::setAxisView (AxisView view)
{
    axisView = view;
    clearPointHover();
    repaint();
}

void Station3DView::setViewAngles (double yawDegrees, double pitchDegrees)
{
    viewYaw = yawDegrees;
    viewPitch = juce::jlimit (-90.0, 90.0, pitchDegrees);
    clearPointHover();
    repaint();
}

juce::Colour Station3DView::tagColour (ColourMode mode, std::uint32_t id)
{
    return mode == ColourMode::Material ? compositionlab::materialColour ((int) id) : voiceColour ((int) id);
}

void Station3DView::setColourMode (ColourMode mode)
{
    colourMode = mode;
    clearPointHover();
    if (onSegmentHover)
        onSegmentHover (std::nullopt);
    repaint();
}

void Station3DView::setPerspective (double amount)
{
    perspective = juce::jlimit (0.0, 1.0, amount);
    clearPointHover();
    repaint();
}

void Station3DView::setTracerMode (TracerMode mode)
{
    tracerMode = mode;
    repaint();
}

void Station3DView::setZoom (double newZoom)
{
    viewZoom = juce::jlimit (0.25, 8.0, newZoom);
    if (onZoomChanged)
        onZoomChanged (viewZoom);
    clearPointHover();
    repaint();
}

void Station3DView::setPan (juce::Point<float> newPan)
{
    viewPan = newPan;
    clearPointHover();
    repaint();
}

void Station3DView::resetView()
{
    viewPan = { 0.0f, 0.0f };
    setZoom (1.0);
}

int Station3DView::zBandLevel (double z) const
{
    return zLabel (zBandIndex (z, colourMode));
}

juce::Colour Station3DView::zBandColour (double z) const
{
    return juce::Colour (zColours[zBandIndex (z, colourMode)]);
}

juce::Rectangle<float> Station3DView::drawingArea() const
{
    auto area = getLocalBounds().toFloat().reduced (6.0f);
    if (showsZBands() && area.getHeight() >= 96 && area.getWidth() >= 200)
        area.removeFromBottom (40.0f);
    return area;
}

juce::Rectangle<float> Station3DView::plotArea() const
{
    return drawingArea().reduced (18.0f);
}

guerrero::geometry::Point3 Station3DView::viewCoordinates (const guerrero::geometry::Point3& point) const
{
    switch (axisView)
    {
        case AxisView::XZ: return {point.x, point.z, -point.y};
        case AxisView::YZ: return {point.y, point.z, point.x};
        case AxisView::Arbitrary:
        {
            constexpr double kDegrees = 3.14159265358979323846 / 180.0;
            const double yaw = viewYaw * kDegrees;
            const double pitch = viewPitch * kDegrees;
            const double h = point.x * std::cos (yaw) - point.z * std::sin (yaw);
            const double z = point.x * std::sin (yaw) + point.z * std::cos (yaw);
            return {h, point.y * std::cos (pitch) - z * std::sin (pitch),
                       point.y * std::sin (pitch) + z * std::cos (pitch)};
        }
        case AxisView::XY: return point;
    }
    return point;
}

Station3DView::ProjectionFrame Station3DView::projectionFrame() const
{
    ProjectionFrame frame;
    frame.plot = plotArea();
    if (model == nullptr || model->points.empty())
        return frame;

    const auto first = viewCoordinates (model->points.front().position);
    frame.minH = frame.maxH = first.x;
    frame.minV = frame.maxV = first.y;
    frame.minDepth = frame.maxDepth = first.z;
    for (const auto& point : model->points)
    {
        const auto position = viewCoordinates (point.position);
        frame.minH = std::min (frame.minH, position.x);
        frame.maxH = std::max (frame.maxH, position.x);
        frame.minV = std::min (frame.minV, position.y);
        frame.maxV = std::max (frame.maxV, position.y);
        frame.minDepth = std::min (frame.minDepth, position.z);
        frame.maxDepth = std::max (frame.maxDepth, position.z);
    }
    if (drawSegments && frame.plot.getWidth() > 0.0f && frame.plot.getHeight() > 0.0f)
    {
        if (centreSegmentOrigin && axisView != AxisView::Arbitrary)
        {
            frame.maxH = std::max (std::abs (frame.minH), std::abs (frame.maxH));
            frame.maxV = std::max (std::abs (frame.minV), std::abs (frame.maxV));
            frame.minH = -frame.maxH;
            frame.minV = -frame.maxV;
        }
        const auto scale = std::max ({(frame.maxH - frame.minH) / frame.plot.getWidth(),
                                     (frame.maxV - frame.minV) / frame.plot.getHeight(), 1.0e-9});
        const auto middleH = (frame.minH + frame.maxH) * 0.5;
        const auto middleV = (frame.minV + frame.maxV) * 0.5;
        const auto halfH = scale * frame.plot.getWidth() * 0.5;
        const auto halfV = scale * frame.plot.getHeight() * 0.5;
        frame.minH = middleH - halfH;
        frame.maxH = middleH + halfH;
        frame.minV = middleV - halfV;
        frame.maxV = middleV + halfV;
    }
    return frame;
}

juce::Point<float> Station3DView::projectedPoint (
    const ProjectionFrame& frame,
    const guerrero::geometry::Point3& point) const
{
    const auto position = viewCoordinates (point);
    const double spanH = std::max (1.0e-9, frame.maxH - frame.minH);
    const double spanV = std::max (1.0e-9, frame.maxV - frame.minV);
    const float u = (float) ((position.x - frame.minH) / spanH);
    const float w = (float) ((position.y - frame.minV) / spanV);
    const juce::Point<float> base (
        frame.plot.getX() + u * frame.plot.getWidth(),
        frame.plot.getBottom() - w * frame.plot.getHeight());
    const auto centre = frame.plot.getCentre();
    const double depthSpan = frame.maxDepth - frame.minDepth;
    const double depth = perspective > 0.0 && depthSpan > 0.0
        ? juce::jlimit (0.0, 1.0, (position.z - frame.minDepth) / depthSpan) : 0.0;
    return centre + (base - centre) * (float) (viewZoom / (1.0 + perspective * depth)) + viewPan;
}

juce::Point<float> Station3DView::projectPointForTest (
    const guerrero::geometry::Point3& point) const
{
    if (model == nullptr || model->points.empty())
        return {};
    return projectedPoint (projectionFrame(), point);
}

int Station3DView::tracerPathCountForTest() const
{
    if (model == nullptr || tracerMode == TracerMode::None)
        return 0;
    std::map<int, int> counts;
    for (const auto& point : model->points)
        ++counts[tracerGroup (tracerMode, point)];
    int paths = 0;
    for (const auto& entry : counts)
        if (entry.second >= 2)
            ++paths;
    return paths;
}

void Station3DView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (drawSegments ? juce::Colours::black : juce::Colour (0xff0b0d11));
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (area, 3.0f, 1.0f);

    if (model == nullptr || model->points.empty())
    {
        g.setColour (juce::Colour (0xff8a8f9e));
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText ("Import a passage or load a station file.",
                    area.toNearestInt(), juce::Justification::centred, false);
        return;
    }

    const auto drawing = drawingArea();
    if (drawing.getBottom() < area.getBottom())
    {
        const auto width = std::min (42.0f, area.getWidth() / 10.0f);
        g.setFont (juce::FontOptions (11.0f));
        for (int i = 0; i < (int) std::size (zColours); ++i)
        {
            const auto colour = juce::Colour (zColours[i]);
            const juce::Rectangle<float> cell (area.getCentreX() + (i % 10 - 5) * width,
                                               drawing.getBottom() + 2 + (i / 10) * 18.0f, width, 18);
            g.setColour (colour);
            g.fillRect (cell.reduced (0.5f));
            g.setColour (colour.contrasting());
            g.drawText (juce::String (zLabel (i)), cell, juce::Justification::centred, false);
        }
        g.reduceClipRegion (drawing.toNearestInt());
    }
    const auto frame = projectionFrame();
    const auto plot = frame.plot;
    if (drawSegments)
    {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (drawing.toNearestInt());
        if (showAxes && axisView != AxisView::Arbitrary && perspective == 0.0)
        {
            // The work view guides follow world zero through pan and zoom.
            const auto origin = projectedPoint (frame, {});
            g.setColour (juce::Colour (0xff456039));
            if (origin.y >= drawing.getY() && origin.y < drawing.getBottom())
                g.drawHorizontalLine (juce::roundToInt (origin.y), drawing.getX(), drawing.getRight());
            g.setColour (juce::Colour (0xff706d46));
            if (origin.x >= drawing.getX() && origin.x < drawing.getRight())
                g.drawVerticalLine (juce::roundToInt (origin.x), drawing.getY(), drawing.getBottom());
        }
        for (size_t i = 1; i < model->points.size(); i += 2)
        {
            if (segmentVisible && ! segmentVisible (i / 2))
                continue;
            const auto& from = model->points[i - 1];
            const auto& to = model->points[i];
            g.setColour (segmentColour ? segmentColour (i / 2)
                                       : compositionlab::materialColour (static_cast<int> (from.materialId)));
            g.drawLine ({projectedPoint (frame, from.position), projectedPoint (frame, to.position)}, 1.5f);
        }
        return;
    }
    const auto ranges = guerrero::station::rangesOf (*model);

    if (showGrid)
    {
        g.setColour (juce::Colour (0x22ffffff));
        for (int i = 0; i <= 5; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (float) i / 5.0f;
            const float y = plot.getY() + plot.getHeight() * (float) i / 5.0f;
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        }
    }

    if (showAxes)
    {
        g.setColour (juce::Colour (0x88ff6060));
        g.drawLine (plot.getX(), plot.getBottom(), plot.getRight(),
                    plot.getBottom(), 1.0f);
        g.setColour (juce::Colour (0x8860ff60));
        g.drawLine (plot.getX(), plot.getBottom(), plot.getX(), plot.getY(),
                    1.0f);
        g.setColour (juce::Colour (0xff8a8f9e));
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        const char* horizontal = "time";
        const char* vertical = "pitch";
        if (axisView == AxisView::XZ)
        {
            horizontal = "time";
            vertical = "dynamics";
        }
        else if (axisView == AxisView::YZ)
        {
            horizontal = "pitch";
            vertical = "dynamics";
        }
        else if (axisView == AxisView::Arbitrary)
        {
            horizontal = "axis u";
            vertical = "axis v";
        }
        g.drawText (horizontal, (int) plot.getRight() - 54,
                    (int) plot.getBottom() - 14, 52, 12,
                    juce::Justification::centredRight, false);
        g.drawText (vertical, (int) plot.getX() + 2, (int) plot.getY(),
                    54, 12, juce::Justification::centredLeft, false);
    }

    if (rotationGuide)
    {
        const auto& [pivot, axis] = *rotationGuide;
        const double along = (ranges.minX * 0.5 + ranges.maxX * 0.5 - pivot.x) * axis.x
                           + (ranges.minY * 0.5 + ranges.maxY * 0.5 - pivot.y) * axis.y
                           + (ranges.minZ * 0.5 + ranges.maxZ * 0.5 - pivot.z) * axis.z;
        const double halfLength = std::max (1.0, std::hypot (ranges.maxX - ranges.minX,
                                                           ranges.maxY - ranges.minY, ranges.maxZ - ranges.minZ));
        const auto at = [&] (double distance)
        {
            return projectedPoint (frame, {pivot.x + axis.x * distance, pivot.y + axis.y * distance,
                                           pivot.z + axis.z * distance});
        };
        const auto start = at (along - halfLength);
        const auto end = at (along + halfLength);
        if (std::isfinite (start.x) && std::isfinite (start.y) && std::isfinite (end.x) && std::isfinite (end.y))
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (area.toNearestInt());
            g.setColour (juce::Colour (0xffe6bc62));
            if (start.getDistanceSquaredFrom (end) < 1.0f)
                g.drawEllipse (start.x - 4.0f, start.y - 4.0f, 8.0f, 8.0f, 1.5f);
            else
                g.drawLine ({start, end}, 1.5f);
        }
    }

    const double spanZ = std::max (1.0e-9, ranges.maxZ - ranges.minZ);
    const auto depthOf = [&] (const auto& point)
    {
        return (float) ((point.position.z - ranges.minZ) / spanZ);
    };
    if (tracerMode != TracerMode::None)
    {
        std::map<int, std::vector<int>> groups;
        for (int i = 0; i < (int) model->points.size(); ++i)
            groups[tracerGroup (tracerMode, model->points[(size_t) i])].push_back (i);
        for (auto& entry : groups)
        {
            if (entry.second.size() < 2)
                continue;
            std::stable_sort (entry.second.begin(), entry.second.end(),
                       [this] (int a, int b)
                       {
                           const auto& pa = model->points[(size_t) a];
                           const auto& pb = model->points[(size_t) b];
                           if (pa.position.x != pb.position.x)
                               return pa.position.x < pb.position.x;
                           return pa.sourceId < pb.sourceId;
                       });
            if (tracerMode == TracerMode::Dynamics)
            {
                // Use the same visible Z range as the point colours, even on a voice or material plot.
                for (size_t i = 1; i < entry.second.size(); ++i)
                {
                    const auto& a = model->points[(size_t) entry.second[i - 1]];
                    const auto& b = model->points[(size_t) entry.second[i]];
                    const auto start = projectedPoint (frame, a.position);
                    const auto end = projectedPoint (frame, b.position);
                    if (start == end)
                        continue;
                    g.setGradientFill (juce::ColourGradient (dynamicsColour (depthOf (a)).withAlpha (0.85f), start,
                                                             dynamicsColour (depthOf (b)).withAlpha (0.85f), end, false));
                    g.drawLine ({start, end}, 2.0f);
                }
                continue;
            }
            const auto colour = tracerMode == TracerMode::Voice
                                    ? voiceColour (entry.first)
                                    : compositionlab::materialColour (entry.first);
            juce::Path path;
            const auto first = projectedPoint (
                frame, model->points[(size_t) entry.second.front()].position);
            path.startNewSubPath (first);
            for (size_t i = 1; i < entry.second.size(); ++i)
                path.lineTo (projectedPoint (
                    frame,
                    model->points[(size_t) entry.second[i]].position));
            g.setColour (colour.withAlpha (0.55f));
            g.strokePath (path, juce::PathStrokeType (1.5f));
        }
    }

    for (const auto& point : model->points)
    {
        const auto screen = projectedPoint (frame, point.position);
        const float depth = depthOf (point);
        const float radius = 2.0f + 3.5f * depth;
        juce::Colour colour;
        if (showsZBands())
            colour = zBandColour (point.position.z);
        else if (colourMode == ColourMode::Dynamics)
            colour = dynamicsColour (depth);
        else
            colour = tagColour (colourMode, colourMode == ColourMode::Material ? point.materialId : point.voiceId);
        g.setColour (showsZBands() ? colour : colour.withAlpha (0.45f + 0.55f * depth));
        g.fillEllipse (screen.x - radius, screen.y - radius,
                       radius * 2.0f, radius * 2.0f);
    }

    g.setColour (juce::Colour (0x88c8ccd6));
    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText (juce::String ((int) model->points.size()) + " points, "
                    + juce::String (ranges.voices) + " voices",
                (int) area.getX() + 8, (int) area.getY() + 4, 200, 12,
                juce::Justification::centredLeft, false);
    g.drawText (juce::String (viewZoom, 2) + "x",
                (int) area.getRight() - 52, (int) area.getY() + 4, 44, 12,
                juce::Justification::centredRight, false);
}

void Station3DView::inspectPointAt (juce::Point<float> screen)
{
    if (! onPointHover)
        return;
    const guerrero::station::StationPoint* closest = nullptr;
    if (! drawSegments && model != nullptr && drawingArea().contains (screen))
    {
        const auto frame = projectionFrame();
        float distanceSquared = 8.0f * 8.0f;
        for (const auto& point : model->points)
        {
            const auto distance = projectedPoint (frame, point.position).getDistanceSquaredFrom (screen);
            if (distance <= distanceSquared)
            {
                distanceSquared = distance;
                closest = &point;
            }
        }
        if (! closest && onPlaneHover)
            if (const auto position = planePositionAt (frame, screen))
                return onPlaneHover (*position);
    }
    onPointHover (closest);
}

void Station3DView::clearPointHover()
{
    if (onPointHover)
        onPointHover (nullptr);
}

void Station3DView::mouseMove (const juce::MouseEvent& e)
{
    inspectPointAt (e.position);
    if (drawSegments && (onSegmentHover || onPlaneHover))
    {
        std::optional<juce::Point<double>> position;
        const auto hit = segmentAt (e.position, &position);
        if (position && onPlaneHover)
            onPlaneHover (*position);
        else if (onSegmentHover)
            onSegmentHover (hit);
    }
}

void Station3DView::mouseExit (const juce::MouseEvent&)
{
    clearPointHover();
    if (onSegmentHover)
        onSegmentHover (std::nullopt);
}

void Station3DView::mouseDown (const juce::MouseEvent& e)
{
    pointerDown (e.source.getIndex(), e.getPosition().toFloat(), e.mods,
                 e.mods.isMiddleButtonDown() || e.mods.isRightButtonDown());
}

void Station3DView::mouseDrag (const juce::MouseEvent& e)
{
    clearPointHover();
    if (onSegmentHover)
        onSegmentHover (std::nullopt);
    pointerMove (e.source.getIndex(), e.getPosition().toFloat());
}

void Station3DView::mouseUp (const juce::MouseEvent& e)
{
    pointerUp (e.source.getIndex(), e.getPosition().toFloat());
    mouseMove (e);
}

void Station3DView::mouseDoubleClick (const juce::MouseEvent&)
{
    resetView();
}

void Station3DView::mouseWheelMove (const juce::MouseEvent& e,
                                    const juce::MouseWheelDetails& wheel)
{
    if (model == nullptr || model->points.empty())
        return;
    const double amount = (double) wheel.deltaY + (double) wheel.deltaX;
    if (std::abs (amount) < 1.0e-6)
        return;
    setZoom (viewZoom * (amount > 0.0 ? 1.15 : 1.0 / 1.15));
    mouseMove (e);
}

void Station3DView::pointerDown (int pointerIndex, juce::Point<float> pos,
                                 juce::ModifierKeys mods, bool pan)
{
    activePointers[pointerIndex] = pos;
    if (activePointers.size() == 1)
    {
        singlePan = pan || mods.isShiftDown() || (drawSegments && axisView != AxisView::Arbitrary);
        lastSingle = pos;
    }
    else if (activePointers.size() == 2)
    {
        beginPinch();
    }
}

void Station3DView::beginPinch()
{
    if (activePointers.size() < 2)
        return;
    auto it = activePointers.begin();
    const auto p1 = it->second;
    ++it;
    const auto p2 = it->second;
    pinchStartCentroid = (p1 + p2) * 0.5f;
    pinchStartDistance = juce::jmax (1.0f, p1.getDistanceFrom (p2));
    pinchStartZoom = viewZoom;
    pinchStartPan = viewPan;
}

void Station3DView::updatePinch()
{
    if (activePointers.size() < 2)
        return;
    auto it = activePointers.begin();
    const auto p1 = it->second;
    ++it;
    const auto p2 = it->second;
    const auto centroid = (p1 + p2) * 0.5f;
    const float distance = juce::jmax (1.0f, p1.getDistanceFrom (p2));
    const double ratio = (double) distance / (double) pinchStartDistance;
    viewZoom = juce::jlimit (0.25, 8.0, pinchStartZoom * ratio);
    if (onZoomChanged)
        onZoomChanged (viewZoom);
    const auto centre = plotArea().getCentre();
    const float cx = centroid.x - centre.x;
    const float cy = centroid.y - centre.y;
    const float sx = pinchStartCentroid.x - centre.x - pinchStartPan.x;
    const float sy = pinchStartCentroid.y - centre.y - pinchStartPan.y;
    const double scale = viewZoom / pinchStartZoom;
    viewPan = { (float) ((double) cx - (double) sx * scale),
                (float) ((double) cy - (double) sy * scale) };
    repaint();
}

void Station3DView::pointerMove (int pointerIndex, juce::Point<float> pos)
{
    auto it = activePointers.find (pointerIndex);
    if (it == activePointers.end())
        return;
    it->second = pos;
    if (model == nullptr)
        return;

    if (activePointers.size() == 1)
    {
        const auto delta = pos - lastSingle;
        lastSingle = pos;
        if (singlePan)
        {
            viewPan += delta;
            repaint();
        }
        else if (onRotate && (delta.x != 0.0f || delta.y != 0.0f))
        {
            onRotate ((double) delta.x * 0.5, (double) delta.y * 0.5);
        }
    }
    else if (activePointers.size() >= 2)
    {
        updatePinch();
    }
}

void Station3DView::pointerUp (int pointerIndex, juce::Point<float> pos)
{
    auto it = activePointers.find (pointerIndex);
    if (it == activePointers.end())
        return;
    it->second = pos;
    activePointers.erase (it);
    if (activePointers.size() == 1)
    {
        lastSingle = activePointers.begin()->second;
        singlePan = false;
    }
    else if (activePointers.empty())
    {
        singlePan = false;
    }
}
