#include <JuceHeader.h>

#include "../UiMetrics.h"
#include "../UpicButtonIcons.h"
#include "../UpicCaptionTooltips.h"
#include "../UpicLookAndFeel.h"
#include "SelfTest.h"

//==============================================================================
// P7: the branch's new surfaces on the shared token set.
//
// The stabilization branch brought two surfaces with the application: the
// Guerrero workbench and the composition laboratory. They were built with
// their own metrics, so they looked like a different program. P7 puts them
// on the same table:
//
//   - the rows, the gaps, the paddings and the action widths are named in
//     Source/UiMetrics.h, and the two surfaces read the names from there;
//   - the caption-tooltip rule (P3) belongs to no surface: it lives in
//     Source/UpicCaptionTooltips.h and the shell, the workbench and the
//     laboratory all run it.
//
// The checks here are the engine-free half: the table itself, and the rule
// on its own. The workbench's own half lives with the workbench, in
// Source/SelfTests/SelfTestGuerrero.cpp, because it needs the engine.
//
// The laboratory's own half lives in the laboratory: it is a separate
// front-end, and its checks run with it.
//==============================================================================

void upic::runSurfaceMetricChecks (upic::SelfTest& t)
{
    namespace met = upic::ui_metrics;
    namespace srf = upic::ui_metrics::surfaces;

    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the six gaps ------------------------------------------------------
    // The two surfaces had their own 2/4/6/8/10 under six private names.
    // They are the six shared gaps now, and they are ordered: a wider gap
    // means more room between the same two things.
    {
        const int gaps[] = { met::hairlineGap, met::inlineGap, met::rowGap,
                             met::sectionGap, met::wideGap, met::groupGap };
        bool ordered = true, apart = true;
        for (size_t i = 0; i < 6; ++i)
        {
            if (gaps[i] <= 0) ordered = false;
            if (i > 0 && gaps[i] <= gaps[i - 1]) ordered = false;
            for (size_t j = i + 1; j < 6; ++j)
                if (gaps[i] == gaps[j]) apart = false;
        }
        check (ordered && apart,
               "P7 the six gaps are named, ordered and apart from each other",
               juce::String (met::hairlineGap) + "/" + juce::String (met::inlineGap)
               + "/" + juce::String (met::rowGap) + "/" + juce::String (met::sectionGap)
               + "/" + juce::String (met::wideGap) + "/" + juce::String (met::groupGap));
    }

    // --- the workbench's metrics -------------------------------------------
    {
        check (srf::workbenchPanelMargin > 0
               && srf::workbenchPanelPadX > 0
               && srf::workbenchPanelPadY > 0
               && srf::workbenchContentPad > 0
               && srf::workbenchHeaderRow > 0
               && srf::workbenchTabRow > 0
               && srf::workbenchStatusBlock > srf::workbenchStatusLine
               && srf::workbenchActionRow > 0
               && srf::workbenchEditorRow > 0
               && srf::workbenchCompactRow > 0
               && srf::workbenchSummaryRow > 0
               && srf::workbenchLabelRow > 0,
               "P7 the workbench's rows and paddings are named roles");

        // The action buttons live in a band: never below the floor, never
        // above the cap. The two rows' own caps are inside it.
        check (srf::workbenchActionWidthMin > 0
               && srf::workbenchActionWidthMax > srf::workbenchActionWidthMin
               && srf::workbenchDocumentActionWidth >= srf::workbenchActionWidthMin
               && srf::workbenchDocumentActionWidth <= srf::workbenchActionWidthMax
               && srf::workbenchProjectionActionWidth >= srf::workbenchActionWidthMin
               && srf::workbenchProjectionActionWidth <= srf::workbenchActionWidthMax,
               "P7 the workbench's action buttons live in the named band",
               juce::String (srf::workbenchActionWidthMin) + ".."
               + juce::String (srf::workbenchActionWidthMax));
    }

    // --- the laboratory's metrics ------------------------------------------
    {
        check (srf::labShellMargin > 0
               && srf::labSidePanelWidth > 0
               && srf::labTitleRow > 0
               && srf::labCommandRow > 0
               && srf::labPlayheadRow > 0
               && srf::labLayerRow > 0
               && srf::labSourceRow > 0
               && srf::labActionRow > 0,
               "P7 the laboratory's rows and paddings are named roles");

        // The action row's five buttons live in the named band.
        const int widths[] = { srf::labTakeSampleWidth, srf::labDumpWidth,
                               srf::labUndoPouredWidth, srf::labPreviewWidth,
                               srf::labRemoveSegmentWidth };
        bool inside = true;
        for (const auto w : widths)
            if (w < srf::labActionWidthMin || w > srf::labActionWidthMax)
                inside = false;
        check (inside && srf::labActionWidthMax > srf::labActionWidthMin,
               "P7 the laboratory's action buttons live in the named band",
               juce::String (srf::labActionWidthMin) + ".."
               + juce::String (srf::labActionWidthMax));
    }

    // --- the caption-tooltip rule (P3, shared by every surface) ------------
    // The rule is the same one the shell runs: a caption that does not fit
    // is ellipsized, and the tooltip carries the whole caption. The rule is
    // reversible - a control that fits again gets the app's own tooltip
    // back - and a toggle with a role states its state.
    {
        // The look and feel is declared first, so it outlives the tree that
        // wears it: a component's destructor asks the look and feel for its
        // colours.
        upic::UpicLookAndFeel laf;
        juce::Component root;
        root.setLookAndFeel (&laf);
        root.setSize (900, 100);

        juce::TextButton button ("A caption that will not fit");
        button.setTooltip ("the app's own wording");
        root.addAndMakeVisible (button);
        button.setBounds (0, 0, 40, 24);

        upic::CaptionTooltipRule rule;
        rule.apply (root, &laf);

        check (button.getTooltip().contains (button.getButtonText())
               && button.getTooltip().contains ("the app's own wording"),
               "P7 a caption that does not fit is carried by the tooltip",
               button.getTooltip());

        // The caption fits now: the rule gives the app's own wording back.
        button.setBounds (0, 0, 600, 24);
        rule.apply (root, &laf);
        check (button.getTooltip() == "the app's own wording",
               "P7 the caption rule is reversible: a caption that fits gets "
               "the app's own tooltip back",
               button.getTooltip());

        // A toggle with a role states its state, and the tooltip follows it.
        juce::ToggleButton toggle ("Snap");
        root.addAndMakeVisible (toggle);
        toggle.setBounds (0, 30, 200, 24);
        toggle.setToggleState (true, juce::dontSendNotification);
        upic::buttonIcons::declareToggleRole (toggle,
            met::control_roles::parameterSwitch,
            "the arc's own sieve filters it", "the arc plays unfiltered");
        rule.apply (root, &laf);

        check (toggle.getTooltip().contains ("on:")
               && toggle.getTooltip().contains ("sieve"),
               "P7 a toggle with a role says what its state does",
               toggle.getTooltip());

        toggle.setToggleState (false, juce::sendNotification);
        check (toggle.getTooltip().contains ("off:")
               && toggle.getTooltip().contains ("unfiltered"),
               "P7 the toggle's tooltip follows the state",
               toggle.getTooltip());

        // The rule runs it again and the state is still what it says.
        rule.apply (root, &laf);
        check (toggle.getTooltip().contains ("off:")
               && toggle.getTooltip().contains ("unfiltered"),
               "P7 the rule rebuilds the toggle's tooltip from its state",
               toggle.getTooltip());
    }
}
