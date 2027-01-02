//==============================================================================
// WP7 (Wave F, 2026-11-21): the user library and the sample extraction.
//
// R8.4: the checks are split by behaviour into the headers below. This file
// stays the one translation unit the Android source list names.
#include "HostTestAccess.h"
#include "../ExactValue.h"
#include "SelfTestWP7Shared.h"
#include "SelfTestWP7Library.h"
#include "SelfTestWP7Analysis.h"
#include "SelfTestWP7Panel.h"
#include "SelfTestWP7Commands.h"
#include "SelfTestWP7Independence.h"
#include "SelfTestWP7Realtime.h"
#include "SelfTestAccess.h"

#if JUCE_WINDOWS || JUCE_MODAL_LOOPS_PERMITTED
namespace
{
    void checkPitchTrace (upic::SelfTest& t)
    {
        constexpr double rate = 48000.0;
        auto shell = std::make_unique<MainComponent> (true);
        auto& mc = *shell;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, rate);
        auto tone = sineBuffer (440.0, 48000, rate);
        t.check (SelfTestAccess::setSampleSlot (mc, 0, tone, rate), "D15 installs a sample in the shell");
        // Deliver the shell setup callbacks before measuring the trace transaction.
        drainMessageManagerQueueUntil ([] { return true; });
        const auto arcCount = HostTestAccess::page (mc).arcs.size();
        const int undoDepth = mc.undoDepth();
        const auto unchanged = [&]
        {
            return HostTestAccess::page (mc).arcs.size() == arcCount && mc.undoDepth() == undoDepth;
        };
        const auto waitReport = [&]
        {
            return drainMessageManagerQueueUntil ([&] { return ! SelfTestAccess::pitchTracePending (mc); });
        };

        // Open the File command exactly as a user would, then apply its
        // settings and leave the worker's preview without applying the arc.
        mc.showPitchTraceDialog();
        auto* settings = SelfTestAccess::pitchTraceDialog (mc);
        t.check (settings != nullptr && upic::exactlyEqual (settings->getTextEditorContents ("end").getDoubleValue(), 1.0),
                 "D15 dialog defaults to the current sample trim");
        if (settings == nullptr) return;
        settings->getTextEditor ("start")->setText ("0.10");
        settings->getTextEditor ("end")->setText ("0.80");
        settings->exitModalState (1);
        const auto previewReady = [&]
        {
            const auto* dialog = SelfTestAccess::pitchTraceDialog (mc);
            return dialog != nullptr && dialog->getName() == "Pitch contour preview";
        };
        const bool previewed = drainMessageManagerQueueUntil (previewReady);
        const auto* shown = SelfTestAccess::pitchTraceDialog (mc);
        t.check (previewed && unchanged(), "D15 the worker shows a ghost without a score edit",
                 "dialog " + (shown != nullptr ? shown->getName() : juce::String ("none"))
                 + ", pending " + juce::String ((int) SelfTestAccess::pitchTracePending (mc))
                 + ", unchanged " + juce::String ((int) unchanged())
                 + ", notice " + SelfTestAccess::transientNotice (mc));
        if (! previewed) return;
        const auto revision = SelfTestAccess::document (mc).revision();
        SelfTestAccess::pitchTraceDialog (mc)->exitModalState (0);
        const bool dismissed = drainMessageManagerQueueUntil ([&] { return SelfTestAccess::pitchTraceDialog (mc) == nullptr; });
        t.check (dismissed && unchanged() && SelfTestAccess::document (mc).revision() == revision,
                 "D15 cancelling the ghost keeps the document and undo history");

        mc.startPitchTrace (0, 0.1, 0.8, 60.0, 1200.0, 1.0, -50.0);
        const bool secondPreview = drainMessageManagerQueueUntil (previewReady);
        t.check (secondPreview && unchanged(), "D15 a retried trace previews without an edit");
        if (! secondPreview) return;
        SelfTestAccess::pitchTraceDialog (mc)->exitModalState (1);
        const bool applied = drainMessageManagerQueueUntil ([&] { return mc.undoDepth() > undoDepth; });
        t.check (applied && mc.undoDepth() == undoDepth + 1 && mc.undoLabel() == "Trace pitch from the sample"
                 && HostTestAccess::page (mc).arcs.size() == arcCount + 1,
                 "D15 Apply commits one ordinary arc in one named undo step");
        if (! applied || HostTestAccess::page (mc).arcs.size() != arcCount + 1) return;
        const auto& arc = HostTestAccess::page (mc).arcs.back();
        t.check (arc.points.size() > 2 && std::abs (arc.points.front().freq - 440.0) < 0.5
                 && arc.points.back().t > HostTestAccess::page (mc).durationSec * 0.9,
                 "D15 the applied arc maps the selected span over the page at the measured pitch");

        // Exercise the first sounding block of the published ordinary arc.
        SelfTestAccess::startPlayback (mc);
        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        bool heard = false;
        upic::allocCount = 0;
        upic::allocCounting = true;
        for (int i = 0; i < 250 && ! heard; ++i)
        {
            out.clear();
            mc.getNextAudioBlock (info);
            heard = out.getMagnitude (0, out.getNumSamples()) > 0.001f;
        }
        upic::allocCounting = false;
        t.check (heard && upic::allocCount == 0, "D15 the published pitch arc sounds without callback allocation",
                 juce::String (upic::allocCount) + " allocation(s)");
        mc.undo();
        t.check (HostTestAccess::page (mc).arcs.size() == arcCount && mc.undoDepth() == undoDepth,
                 "D15 one undo removes the traced arc");

        juce::AudioBuffer<float> silence (1, 48000);
        silence.clear();
        const bool installedSilence = SelfTestAccess::setSampleSlot (mc, 0, silence, rate);
        mc.startPitchTrace (0, 0.0, 1.0, 60.0, 1200.0, 1.0, -50.0);
        t.check (installedSilence && waitReport() && SelfTestAccess::pitchTraceDialog (mc) == nullptr
                 && SelfTestAccess::transientNotice (mc).contains ("No confident pitch")
                 && HostTestAccess::page (mc).arcs.size() == arcCount && mc.undoDepth() == undoDepth,
                 "D15 silence reports no pitch and leaves the page untouched");

        auto longTone = sineBuffer (220.0, 576000, rate);
        const bool installedTone = SelfTestAccess::setSampleSlot (mc, 0, longTone, rate);
        mc.startPitchTrace (0, 0.0, 12.0, 40.0, 1200.0, 1.0, -50.0);
        mc.cancelJob();
        t.check (installedTone && waitReport() && SelfTestAccess::pitchTraceDialog (mc) == nullptr
                 && SelfTestAccess::transientNotice (mc).contains ("Pitch trace cancelled")
                 && HostTestAccess::page (mc).arcs.size() == arcCount && mc.undoDepth() == undoDepth,
                 "D15 cancelling the background job discards the result and leaves no undo step");
    }
}
#endif

void upic::runWP7Checks (upic::SelfTest& t)
{
    try
    {
        upic::runWP7LibraryChecks (t);
        upic::runWP7AnalysisChecks (t);
        upic::runWP7PanelChecks (t);
        upic::runWP7CommandsChecks (t);
        upic::runWP7IndependenceChecks (t);
        upic::runWP7RealtimeChecks (t);
       #if JUCE_WINDOWS || JUCE_MODAL_LOOPS_PERMITTED
        checkPitchTrace (t);
       #endif
    }
    catch (const std::exception& e)
    {
        t.check (false, "wp7: no exception", e.what());
    }
    catch (...)
    {
        t.check (false, "wp7: no exception", "unknown exception");
    }

    SelfTestAccess::clearLibraryRoot ();

    wp7Parent().deleteRecursively();
}
