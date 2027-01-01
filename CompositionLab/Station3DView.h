#pragma once

// The 3D station viewport: an orthographic or perspective view of the points in the
// chosen axis view (XY time/pitch, XZ time/dynamics, YZ pitch/dynamics or an
// arbitrary yaw/pitch), with zoom/pan, colour modes and voice, material and dynamic tracers.
// Dragging rotates the model; Shift-drag or middle/right-drag pans; two touch
// pointers pinch-zoom and pan. The panel applies rotations and refreshes the
// model.

#include <JuceHeader.h>

#include "guerrero/geometry/Station3D.h"

#include <functional>
#include <map>
#include <optional>
#include <utility>

class Station3DView : public juce::Component
{
public:
    enum class AxisView { XY = 0, XZ, YZ, Arbitrary };
    enum class ColourMode { Voice = 0, Material, Dynamics, SignedZ, UnitZ };
    enum class TracerMode { None = 0, Voice, Material, Dynamics };

    Station3DView() = default;

    void setModel (const guerrero::station::StationModel* newModel);
    // Consecutive pairs of points are the endpoints of independent lines.
    void setSegmentModel (const guerrero::station::StationModel* newModel);
    struct SegmentHit
    {
        size_t index;
        guerrero::geometry::Point3 position;
    };
    std::optional<SegmentHit> segmentAt (juce::Point<float> screen,
                                         std::optional<juce::Point<double>>* planePosition = nullptr) const;
    void inspectPointAt (juce::Point<float> screen);
    void setCentreSegmentOrigin (bool on) { centreSegmentOrigin = on; repaint(); }
    void setShowAxes (bool on) { showAxes = on; repaint(); }
    void setShowGrid (bool on) { showGrid = on; repaint(); }
    using RotationAxis = std::pair<guerrero::geometry::Point3, guerrero::geometry::Point3>;
    void setRotationGuide (std::optional<RotationAxis> axis) { rotationGuide = std::move (axis); repaint(); }

    void setAxisView (AxisView view);
    AxisView getAxisView() const noexcept { return axisView; }
    void setViewAngles (double yawDegrees, double pitchDegrees);
    void setPerspective (double amount);
    double getViewYawDegrees() const noexcept { return viewYaw; }
    double getViewPitchDegrees() const noexcept { return viewPitch; }
    static juce::Colour tagColour (ColourMode mode, std::uint32_t id);
    void setColourMode (ColourMode mode);
    bool showsZBands() const noexcept { return colourMode == ColourMode::SignedZ || colourMode == ColourMode::UnitZ; }
    int zBandLevel (double z) const;
    juce::Colour zBandColour (double z) const;
    ColourMode getColourMode() const noexcept { return colourMode; }
    void setTracerMode (TracerMode mode);
    TracerMode getTracerMode() const noexcept { return tracerMode; }

    void setZoom (double newZoom);
    double getZoom() const noexcept { return viewZoom; }
    void setPan (juce::Point<float> newPan);
    juce::Point<float> getPan() const noexcept { return viewPan; }
    void resetView();

    std::function<void (double deltaYawDegrees, double deltaPitchDegrees)> onRotate;
    std::function<void (std::optional<SegmentHit>)> onSegmentHover;
    std::function<void (juce::Point<double>)> onPlaneHover;
    std::function<void (double)> onZoomChanged;
    std::function<void (const guerrero::station::StationPoint*)> onPointHover;
    std::function<juce::Colour (size_t)> segmentColour;
    std::function<bool (size_t)> segmentVisible;

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e,
                         const juce::MouseWheelDetails& wheel) override;

    // Touch/mouse gesture entry points shared by the mouse handlers and the
    // synthetic gesture checks.
    void pointerDown (int pointerIndex, juce::Point<float> pos,
                      juce::ModifierKeys mods = juce::ModifierKeys(),
                      bool pan = false);
    void pointerMove (int pointerIndex, juce::Point<float> pos);
    void pointerUp (int pointerIndex, juce::Point<float> pos);

    int activePointerCountForTest() const noexcept
    {
        return (int) activePointers.size();
    }
    juce::Point<float> projectPointForTest (
        const guerrero::geometry::Point3& point) const;
    int tracerPathCountForTest() const;
    AxisView axisViewForTest() const noexcept { return axisView; }
    ColourMode colourModeForTest() const noexcept { return colourMode; }
    TracerMode tracerModeForTest() const noexcept { return tracerMode; }
    double zoomForTest() const noexcept { return viewZoom; }
    juce::Point<float> panForTest() const noexcept { return viewPan; }

private:
    struct ProjectionFrame
    {
        juce::Rectangle<float> plot;
        double minH = 0.0, maxH = 1.0;
        double minV = 0.0, maxV = 1.0;
        double minDepth = 0.0, maxDepth = 0.0;
    };

    juce::Rectangle<float> drawingArea() const;
    juce::Rectangle<float> plotArea() const;
    guerrero::geometry::Point3 viewCoordinates (const guerrero::geometry::Point3& point) const;
    juce::Point<float> projectedPoint (const ProjectionFrame& frame,
                                       const guerrero::geometry::Point3& point) const;
    ProjectionFrame projectionFrame() const;
    std::optional<juce::Point<double>> planePositionAt (const ProjectionFrame&, juce::Point<float>) const;
    void beginPinch();
    void updatePinch();
    void clearPointHover();

    const guerrero::station::StationModel* model = nullptr;
    bool drawSegments = false;
    bool centreSegmentOrigin = false;
    bool showAxes = true;
    bool showGrid = true;
    std::optional<RotationAxis> rotationGuide;

    AxisView axisView = AxisView::XY;
    double viewYaw = 0.0;
    double viewPitch = 0.0;
    double perspective = 0.0;
    ColourMode colourMode = ColourMode::Voice;
    TracerMode tracerMode = TracerMode::None;

    double viewZoom = 1.0;
    juce::Point<float> viewPan { 0.0f, 0.0f };

    std::map<int, juce::Point<float>> activePointers;
    bool singlePan = false;
    juce::Point<float> lastSingle;
    juce::Point<float> pinchStartCentroid;
    float pinchStartDistance = 1.0f;
    double pinchStartZoom = 1.0;
    juce::Point<float> pinchStartPan;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Station3DView)
};
