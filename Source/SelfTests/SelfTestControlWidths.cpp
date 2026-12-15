#include <JuceHeader.h>
#include "../MainComponent.h"
#include "../UiMetrics.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

#include <cmath>
#include <functional>
#include <memory>
#include <vector>

//==============================================================================
// P3: the measured widths on the 4 dp grid.
//
// The layout measures a control with the look and feel's role formula (the
// role's minimum plus the caption and the room the control's own furniture
// needs), and the paint draws the caption in the room the formula promised.
// This suite is the other half of that promise:
//
//   - every visible control is at least its role's floor (the width below
//     which the control is too narrow for the role it plays);
//   - a caption that does not fit is ellipsized, and then its tooltip
//     carries the whole caption - a caption is never clipped and never
//     wrapped onto a second line;
//   - every measured width is a whole step of the 4 dp grid.
//
// The suite drives the four viewports the plan names and walks the real
// component tree - the same tree the user sees.
//==============================================================================

namespace
{
    struct Viewport { int w, h; const char* label; };
    const Viewport kViewports[] = {
        {  460,  360, "minimum" },
        {  640,  480, "small" },
        { 1280,  800, "default" },
        { 1600, 1000, "wide" }
    };

    /** The caption a control shows, and the role it belongs to. */
    struct Caption
    {
        juce::String text;
        bool isToggle = false;
        bool isCombo = false;
        bool valid = false;
    };

    Caption captionOf (juce::Component& c)
    {
        Caption out;
        if (auto* t = dynamic_cast<juce::ToggleButton*> (&c))
        {
            out.text = t->getButtonText();
            out.isToggle = true;
            out.valid = true;
        }
        else if (auto* b = dynamic_cast<juce::TextButton*> (&c))
        {
            out.text = b->getButtonText();
            out.valid = true;
        }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (&c))
        {
            out.text = cb->getText();
            out.isCombo = true;
            out.valid = true;
        }
        return out;
    }

    juce::String tooltipOf (juce::Component& c)
    {
        if (auto* t = dynamic_cast<juce::TooltipClient*> (&c)) return t->getTooltip();
        return {};
    }

    /** A control is on the screen when it and all its parents (up to the
        shell) are visible. (A hidden card's controls keep their last bounds
        - they cannot be measured.) */
    bool onScreen (juce::Component& c, juce::Component& root)
    {
        for (auto* p = &c; p != nullptr && p != &root; p = p->getParentComponent())
            if (! p->isVisible()) return false;
        return true;
    }

    /** The name a failure carries: the control's own name when it has
        one, so a failure can be found in the tree. */
    juce::String labelOf (juce::Component& c, const juce::String& caption)
    {
        const auto name = c.getName();
        return name.isNotEmpty() ? name + " (" + caption + ")" : caption;
    }
}

void upic::runControlWidthChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the role table itself ---------------------------------------------
    {
        namespace wr = upic::ui_metrics::width_roles;
        check (wr::grid == 4 && wr::textToggle == 56 && wr::groupHeader == 72
               && wr::textButton == 64 && wr::iconOnlyButton == 32
               && wr::combo == 72,
               "P3 the role table names the five roles and the 4 dp grid");

        // every role's width is a whole step of the grid, whatever the
        // caption is.
        bool onGrid = true;
        for (int caption = 0; caption < 400; caption += 7)
        {
            if (upic::ui_metrics::roleWidth (caption, 16, wr::textToggle,
                                             wr::toggleIndicatorGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 16, wr::groupHeader,
                                             wr::headerIndicatorGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 16, wr::textButton,
                                             wr::buttonIconGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 20, wr::combo,
                                             wr::comboArrowGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 0, wr::iconOnlyButton, 0)
                    % wr::grid != 0)
                onGrid = false;
        }
        check (onGrid, "P3 every measured width is a whole step of the 4 dp grid");

        // the role's minimum is the floor: a short caption still gets it.
        check (upic::ui_metrics::roleWidth (0, 0, wr::textToggle,
                                            wr::toggleIndicatorGap) == wr::textToggle
               && upic::ui_metrics::roleWidth (0, 0, wr::combo,
                                               wr::comboArrowGap) == wr::combo,
               "P3 the role's minimum is the floor");
    }

    // --- the exception list holds named roles only --------------------------
    {
        // P3: the per-label exceptions that only existed because of the
        // hand-tuned widths are gone. What is left names a drawing role.
        juce::TextButton shape { "Sine" };
        check (upic::buttonIcons::compactShapeButton (shape),
               "P3 the shape presets are a named role");

        juce::TextButton inlineCaption { "Osc" };
        check (upic::buttonIcons::inlineIcon (inlineCaption),
               "P3 the inline captions are a named role");

        juce::TextButton captionOnly;
        captionOnly.setName ("resetZoomBtn");
        check (upic::buttonIcons::noIcon (captionOnly),
               "P3 the caption-only control is a named role");

        // the shape presets keep their icon, the caption-only control does
        // not: the roles decide the icon, not the width.
        check (upic::buttonIcons::drawableFor (shape) != nullptr
               && ! upic::buttonIcons::drawableFor (captionOnly),
               "P3 the named roles decide the icon, not the width");

        // P3: a control that plays another role says so, and the look and
        // feel's measurement reads the name.
        juce::TextButton symbol { "+" };
        upic::buttonIcons::declareRole (symbol,
            upic::ui_metrics::control_roles::symbolButton);
        check (upic::buttonIcons::declaredRole (symbol)
                 == upic::ui_metrics::control_roles::symbolButton,
               "P3 a control can name its own role");

        juce::TextButton dense { "Publish" };
        upic::buttonIcons::declareRole (dense,
            upic::ui_metrics::control_roles::denseButton);
        check (upic::buttonIcons::declaredRole (dense)
                 == upic::ui_metrics::control_roles::denseButton,
               "P3 the dense row's controls name their role");
    }

    // --- the four viewports -------------------------------------------------
    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    auto& laf = SelfTestAccess::lookAndFeel (mc);

    for (const auto& vp : kViewports)
    {
        mc.setSize (vp.w, vp.h);
        const auto at = juce::String (vp.label);

        // --- the measurement, in design units -------------------------------
        struct Measured
        {
            juce::Component* control;
            juce::String caption;
            int design = 0;
        };
        std::vector<Measured> controls;

        {
            const float savedScale = laf.uiScale;
            laf.uiScale = 1.0f;

            std::function<void (juce::Component&)> walk =
                [&] (juce::Component& c)
            {
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    walk (*c.getChildComponent (i));

                if (! onScreen (c, mc)) return;
                if (c.getWidth() <= 0) return;

                const auto cap = captionOf (c);
                if (! cap.valid || cap.text.isEmpty()) return;

                const auto font = cap.isToggle ? laf.toggleFont() : laf.buttonFont();
                controls.push_back ({ &c, cap.text, laf.widthFor (&c, cap.text, font) });
            };

            walk (mc);
            laf.uiScale = savedScale;
        }

        // --- the widths the layout gave them --------------------------------
        const float scale = laf.uiScale;
        int tooNarrow = 0, clipped = 0, offGrid = 0, noTooltip = 0;
        juce::StringArray narrowList, clippedList, offGridList, noTooltipList;

        for (const auto& m : controls)
        {
            if (m.design % upic::ui_metrics::width_roles::grid != 0)
            {
                ++offGrid;
                if (offGridList.size() < 20)
                    offGridList.add (labelOf (*m.control, m.caption)
                                     + " -> " + juce::String (m.design) + " dp");
            }

            // A named drawing role (the shape presets) carries its caption
            // under its miniature shape: its width is its own role's, not
            // the text button's.
            const bool namedRole =
                dynamic_cast<juce::TextButton*> (m.control) != nullptr
                && upic::buttonIcons::compactShapeButton (
                    *dynamic_cast<juce::TextButton*> (m.control));

            const int floor = laf.roleMinimumFor (m.control);
            const int wantedFloor = (int) std::lround ((double) floor * (double) scale);

            // the card's own 1 px inset on each side is allowed.
            const int have = m.control->getWidth() + 2;

            if (have < wantedFloor)
            {
                ++tooNarrow;
                if (narrowList.size() < 20)
                    narrowList.add (labelOf (*m.control, m.caption)
                                    + " " + juce::String (m.control->getWidth())
                                    + " < " + juce::String (wantedFloor)
                                    + " [role "
                                    + upic::buttonIcons::declaredRole (*m.control)
                                    + "] at " + m.control->getBounds().toString()
                                    + " in "
                                    + (m.control->getParentComponent() != nullptr
                                           ? m.control->getParentComponent()->getBounds().toString()
                                           : juce::String ("-")));
                continue;
            }

            // The caption is whole, or the look and feel ellipsizes it. A
            // caption that does not fit its room and is NOT ellipsized
            // would be clipped by the paint, so that is the failure here.
            const int room = laf.captionRoomWidth (*m.control);
            const int textW = laf.captionTextWidth (*m.control);
            const bool ellipsized = laf.captionIsEllipsized (*m.control);

            if (room >= 0 && textW > room && ! ellipsized && ! namedRole)
            {
                ++clipped;
                if (clippedList.size() < 20)
                    clippedList.add (labelOf (*m.control, m.caption)
                                     + " " + juce::String (textW)
                                     + " > " + juce::String (room));
                continue;
            }

            // A caption that is ellipsized carries the whole caption in
            // the tooltip: the user has to be able to read it another way.
            if (ellipsized && ! tooltipOf (*m.control).contains (m.caption))
            {
                ++noTooltip;
                if (noTooltipList.size() < 20)
                    noTooltipList.add (labelOf (*m.control, m.caption)
                                       + " [" + tooltipOf (*m.control) + "]");
            }
        }

        check (! controls.empty(),
               "P3 the " + at + " viewport has controls to measure",
               juce::String ((int) controls.size()));

        check (tooNarrow == 0,
               "P3 every visible control is at least its role's width at the "
               + at + " viewport",
               narrowList.joinIntoString ("; "));

        check (clipped == 0,
               "P3 no caption is clipped at the " + at + " viewport",
               clippedList.joinIntoString ("; "));

        check (noTooltip == 0,
               "P3 every ellipsized control carries its caption in the tooltip "
               "at the " + at + " viewport",
               noTooltipList.joinIntoString ("; "));

        check (offGrid == 0,
               "P3 every measured width is on the 4 dp grid at the " + at
               + " viewport",
               offGridList.joinIntoString ("; "));
    }
}
