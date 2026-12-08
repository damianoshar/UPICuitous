#include "Station3DView.h"

#include <algorithm>
#include <cmath>

namespace {

juce::Colour voiceColour (int voice)
{
    static const juce::Colour palette[6] = {
        juce::Colour (0xff8fd0a0), juce::Colour (0xff7fb0d0),
        juce::Colour (0xffd0b080), juce::Colour (0xffd080b0),
        juce::Colour (0xffb0d080), juce::Colour (0xffc090d0)
    };
    return palette[((voice % 6) + 6) % 6];
}

} // anonymous namespace

void Station3DView::setModel (
    const guerrero::station::StationModel* newModel)
{
    model = newModel;
    repaint();
}

void Station3DView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat().reduced (6.0f);
    g.setColour (juce::Colour (0xff0b0d11));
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

    const auto ranges = guerrero::station::rangesOf (*model);
    const double spanX = std::max (1.0e-9, ranges.maxX - ranges.minX);
    const double spanY = std::max (1.0e-9, ranges.maxY - ranges.minY);
    const float pad = 18.0f;
    auto plot = area.reduced (pad);
    auto mapX = [&] (double x)
    {
        return plot.getX()
               + (float) ((x - ranges.minX) / spanX) * plot.getWidth();
    };
    auto mapY = [&] (double y)
    {
        return plot.getBottom()
               - (float) ((y - ranges.minY) / spanY) * plot.getHeight();
    };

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
        g.drawText ("time", (int) plot.getRight() - 32,
                    (int) plot.getBottom() - 14, 30, 12,
                    juce::Justification::centredRight, false);
        g.drawText ("pitch", (int) plot.getX() + 2, (int) plot.getY(),
                    40, 12, juce::Justification::centredLeft, false);
    }

    const double spanZ = std::max (1.0e-9, ranges.maxZ - ranges.minZ);
    for (const auto& point : model->points)
    {
        const float x = mapX (point.position.x);
        const float y = mapY (point.position.y);
        const float depth =
            (float) ((point.position.z - ranges.minZ) / spanZ);
        const float radius = 2.0f + 3.5f * depth;
        g.setColour (voiceColour ((int) point.voiceId)
                         .withAlpha (0.45f + 0.55f * depth));
        g.fillEllipse (x - radius, y - radius, radius * 2.0f, radius * 2.0f);
    }

    g.setColour (juce::Colour (0x88c8ccd6));
    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawText (juce::String ((int) model->points.size()) + " points, "
                    + juce::String (ranges.voices) + " voices",
                (int) area.getX() + 8, (int) area.getY() + 4, 200, 12,
                juce::Justification::centredLeft, false);
}

void Station3DView::mouseDown (const juce::MouseEvent& e)
{
    lastDrag = e.getPosition();
}

void Station3DView::mouseDrag (const juce::MouseEvent& e)
{
    if (! onRotate)
        return;
    const auto delta = e.getPosition() - lastDrag;
    lastDrag = e.getPosition();
    onRotate ((double) delta.x * 0.5, (double) delta.y * 0.5);
}