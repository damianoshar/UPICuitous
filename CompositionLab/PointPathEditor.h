#pragma once

#include "LabControls.h"
#include "guerrero/geometry/PointCloudIO.h"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace compositionlab {

class PointPathEditor final : public juce::Component
{
public:
    using Points = std::vector<guerrero::geometry::Point3>;

    struct Bounds
    {
        double minX, maxX, minY, maxY;
    };

    PointPathEditor (const juce::String& name, const juce::String& instructions,
                     std::optional<Bounds> fixedBounds, std::function<juce::String (const Points&, bool)> apply)
        : bounds (fixedBounds)
    {
        setName (name);
        span.setValue (1.0);
        summary.setText (instructions, juce::dontSendNotification);
        if (bounds)
            z.setValue (0.5);
        undo.onClick = [this]
        {
            if (! points.empty())
                points.pop_back();
            updateButtons();
        };
        const auto commit = [this, apply = std::move (apply)] (bool appendToModel)
        {
            if (points.size() < minimumPoints())
                return;
            const auto error = apply (points, appendToModel);
            if (error.isNotEmpty())
                summary.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (0);
        };
        replace.onClick = [commit] { commit (false); };
        append.onClick = [commit] { commit (true); };
        span.onValueChanged = [this] { repaint(); };
        for (auto* control : std::initializer_list<juce::Component*> {&span, &z, &summary, &undo, &replace, &append})
            addAndMakeVisible (*control);
        span.setVisible (! bounds);
        append.setVisible (! bounds);
        updateButtons();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        summary.setBounds (area.removeFromTop (26));
        auto inputs = area.removeFromTop (28);
        if (span.isVisible())
            span.setBounds (inputs.removeFromLeft (212));
        z.setBounds (inputs.removeFromLeft (190));
        auto actions = area.removeFromBottom (28);
        undo.setBounds (actions.removeFromLeft (116).reduced (2, 0));
        if (append.isVisible())
            append.setBounds (actions.removeFromRight (128).reduced (2, 0));
        replace.setBounds (actions.removeFromRight (128).reduced (2, 0));
        plot = area.reduced (16, 10).withTrimmedBottom (18).toFloat();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (compositionlab::ui::labPanelColour());
        g.setColour (juce::Colour (0xff0b0d11));
        g.fillRect (plot);
        g.setColour (compositionlab::ui::labOutlineColour());
        for (int i = 0; i <= 4; ++i)
        {
            const auto x = plot.getX() + i * plot.getWidth() / 4;
            const auto y = plot.getY() + i * plot.getHeight() / 4;
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        }
        g.setColour (juce::Colour (0xffcbd3e1));
        g.drawText ("Y", plot.toNearestInt().translated (-14, 0).withWidth (12).withHeight (18),
                    juce::Justification::centred);
        g.drawText ("X", plot.toNearestInt().withY ((int) plot.getBottom()).withHeight (18),
                    juce::Justification::centredRight);
        g.setColour (juce::Colour (0xffa4cdee));
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (plot.expanded (4).toNearestInt());
        juce::Point<float> previous;
        bool havePrevious = false;
        const auto region = plotBounds();
        for (const auto& point : points)
        {
            const auto x = plot.getX() + float ((point.x - region.minX) / (region.maxX - region.minX)) * plot.getWidth();
            const auto y = plot.getBottom() - float ((point.y - region.minY) / (region.maxY - region.minY)) * plot.getHeight();
            const juce::Point<float> current {x, y};
            if (havePrevious)
                g.drawLine ({previous, current}, 1.5f);
            g.fillEllipse (x - 3.5f, y - 3.5f, 7.0f, 7.0f);
            previous = current;
            havePrevious = true;
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! event.mods.isLeftButtonDown() || ! plot.contains (event.position)
            || points.size() >= guerrero::geometry::kMaxPointCloudVertices || (! bounds && ! span.commit()) || ! z.commit())
            return;
        const auto region = plotBounds();
        const auto x = region.minX + double (event.position.x - plot.getX()) / plot.getWidth() * (region.maxX - region.minX);
        const auto y = region.minY + double (plot.getBottom() - event.position.y) / plot.getHeight() * (region.maxY - region.minY);
        points.push_back ({x, y, z.getValue()});
        updateButtons();
    }

private:
    std::size_t minimumPoints() const { return bounds ? 1 : 2; }
    Bounds plotBounds() const
    {
        return bounds.value_or (Bounds {0, span.getValue(), 0, span.getValue()});
    }

    void updateButtons()
    {
        undo.setEnabled (! points.empty());
        replace.setEnabled (points.size() >= minimumPoints());
        append.setEnabled (points.size() >= minimumPoints());
        repaint();
    }

    compositionlab::ui::LabNumberField span {"XY span", 0.01, 10000.0, 0.1, 2, {}};
    compositionlab::ui::LabNumberField z {"Z", -10000.0, 10000.0, 0.1, 2, {}};
    juce::Label summary;
    juce::TextButton undo {"Undo point"}, replace {"Replace model"}, append {"Append points"};
    std::optional<Bounds> bounds;
    Points points;
    juce::Rectangle<float> plot;
};

} // namespace compositionlab
