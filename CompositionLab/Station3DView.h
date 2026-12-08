#pragma once

// The 3D station viewport: an orthographic XY view of the station points with
// the Z axis shown by point size/alpha. Dragging rotates the model; the panel
// applies the transformation and refreshes the model.

#include <JuceHeader.h>

#include "guerrero/geometry/Station3D.h"

#include <functional>

class Station3DView : public juce::Component
{
public:
    Station3DView() = default;

    void setModel (const guerrero::station::StationModel* newModel);
    void setShowAxes (bool on) { showAxes = on; repaint(); }
    void setShowGrid (bool on) { showGrid = on; repaint(); }

    std::function<void (double deltaYawDegrees, double deltaPitchDegrees)> onRotate;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

private:
    const guerrero::station::StationModel* model = nullptr;
    bool showAxes = true;
    bool showGrid = true;
    juce::Point<int> lastDrag;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Station3DView)
};