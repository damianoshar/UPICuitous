#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>

#include <cmath>
#include <memory>

#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

//==============================================================================
// R6.3: the preview routes.
//
// The review's R025 gives the preview mechanisms one owner: a route
// arbitration table instead of overlapping flags. Before the routes move,
// this suite writes the table down at the level the owner will own it:
//
//   - the token: one atomic carries the route in its low two bits and that
//     route's generation above them; a route without its generation is not
//     the route;
//   - the ordinary sources: a scrub replaces a freeze and a freeze replaces
//     a scrub, and a stale tail or cancel belongs to the generation that
//     published it, never to the route that replaced it;
//   - the extraction source: it is its own route with its own generation,
//     and it never sounds beside an ordinary route;
//   - the edges: transport start ends every route, a page change retargets
//     the preview without releasing it, and a device/host boundary ends it
//     all; shutdown closes the callback gate;
//   - after a boundary ends, a new claim is accepted again - a gate that
//     stayed shut would be as wrong as one that never shut.
//
// R0's transport suite pins the Play/Stop matrix and the simple one-route
// checks; WP7 pins the extraction material and the rendering. This suite
// pins the arbitration itself, which is the part R6.3 moves.

namespace
{
    const juce::String onePagePiece =
        "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
        "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";

    const juce::String twoPagePiece =
        "{\"master\":1,\"pages\":["
        "{\"duration\":4,\"nextArcId\":2,\"arcs\":[{\"id\":1,\"mode\":0,"
        "\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":220}]}]},"
        "{\"duration\":4,\"nextArcId\":2,\"arcs\":[{\"id\":2,\"mode\":0,"
        "\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":880},{\"t\":4,\"f\":880}]}]}]}";

    juce::AudioBuffer<float> sineBuffer (double hz, int frames, double rate)
    {
        juce::AudioBuffer<float> b (1, frames);
        for (int i = 0; i < frames; ++i)
            b.setSample (0, i, 0.8f * (float) std::sin (
                2.0 * juce::MathConstants<double>::pi * hz * (double) i / rate));
        return b;
    }

    // The page box is the UI's page-change path; a page change made by hand
    // (SelfTestAccess::setCurrentPage) would not bump the page epoch or publish.
    juce::ComboBox* pageBoxOf (MainComponent& mc)
    {
        for (int i = 0; i < mc.getNumChildComponents(); ++i)
            if (auto* box = dynamic_cast<juce::ComboBox*> (mc.getChildComponent (i));
                box != nullptr && box->getName() == "pageBox")
                return box;
        return nullptr;
    }

    void settleStop (MainComponent& mc, const juce::AudioSourceChannelInfo& info,
                     juce::AudioBuffer<float>& out)
    {
        SelfTestAccess::stopPlayback (mc);
        for (int i = 0; i < 100 && SelfTestAccess::isPlaying (mc); ++i)
        {
            out.clear();
            mc.getNextAudioBlock (info);
        }
    }
}

void upic::runPreviewRouterChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the token: one route, one generation ------------------------------
    {
        check (makeAudioPreviewRouteToken (AudioPreviewRoute::none, 0) == 0,
               "R6.3 token: the empty route is zero");

        const auto scrub = makeAudioPreviewRouteToken (AudioPreviewRoute::scrub, 7);
        const auto freeze = makeAudioPreviewRouteToken (AudioPreviewRoute::freeze, 7);
        const auto extract = makeAudioPreviewRouteToken (
            AudioPreviewRoute::sampleExtract, 7);
        check (audioPreviewRouteFromToken (scrub) == AudioPreviewRoute::scrub
               && audioPreviewGenerationFromToken (scrub) == 7,
               "R6.3 token: a scrub round-trips its generation",
               juce::String (audioPreviewGenerationFromToken (scrub)));
        check (audioPreviewRouteFromToken (freeze) == AudioPreviewRoute::freeze
               && audioPreviewGenerationFromToken (freeze) == 7,
               "R6.3 token: a freeze round-trips its generation");
        check (audioPreviewRouteFromToken (extract) == AudioPreviewRoute::sampleExtract
               && audioPreviewGenerationFromToken (extract) == 7,
               "R6.3 token: an extraction round-trips its generation");

        check (scrub != freeze && freeze != extract && scrub != extract,
               "R6.3 token: the route is part of the token");
        check (makeAudioPreviewRouteToken (AudioPreviewRoute::scrub, 7)
               != makeAudioPreviewRouteToken (AudioPreviewRoute::scrub, 8),
               "R6.3 token: the generation is part of the token");

        const std::uint64_t wide = (std::uint64_t { 1 } << 40) | 5;
        check (audioPreviewGenerationFromToken (
                   makeAudioPreviewRouteToken (AudioPreviewRoute::freeze, wide)) == wide,
               "R6.3 token: a generation wider than 32 bits survives",
               juce::String (audioPreviewGenerationFromToken (
                   makeAudioPreviewRouteToken (AudioPreviewRoute::freeze, wide))));

        const auto narrowed = audioPreviewGenerationFromToken (
            makeAudioPreviewRouteToken (AudioPreviewRoute::none, ~std::uint64_t { 0 }));
        check (narrowed == ((std::uint64_t { 1 } << 62) - 1),
               "R6.3 token: the generation field is 62 bits",
               juce::String (narrowed));
    }

    // --- the router itself: the edge the shell delegates to ----------------
    {
        upic::PreviewRouter router;
        int extractionCancels = 0;
        const auto cancelExtraction = [&extractionCancels] { ++extractionCancels; };

        check (router.route() == AudioPreviewRoute::none
               && router.routeGeneration() == 0
               && router.ordinaryGeneration() == 0
               && router.captureEpoch() == 0,
               "R6.3 router: a fresh router owns nothing",
               juce::String ((int) router.route()));

        check (router.claimScrub (0, 1.25, 0.5, 64, cancelExtraction),
               "R6.3 router: a scrub claim at a stable epoch is accepted");
        check (router.route() == AudioPreviewRoute::scrub
               && router.routeGeneration() == router.ordinaryGeneration()
               && router.copyOrdinaryState().scrubActive
               && upic::exactlyEqual (router.copyOrdinaryState().scrubPlayhead, 1.25)
               && upic::exactlyEqual (router.copyOrdinaryState().scrubRate, 0.5)
               && router.copyOrdinaryState().scrubRemaining == 64,
               "R6.3 router: the scrub record and the token agree",
               juce::String (router.routeGeneration()));

        const auto scrubToken = router.routeToken();
        check (router.claimFreeze (0, 2.0, 20.0, 32, cancelExtraction),
               "R6.3 router: a freeze claim at a stable epoch is accepted");
        check (router.route() == AudioPreviewRoute::freeze
               && router.routeGeneration() == router.ordinaryGeneration()
               && router.copyOrdinaryState().freezeActive
               && router.copyOrdinaryState().scrubActive
               && upic::exactlyEqual (router.copyOrdinaryState().freezeStopAtMs, 0.0)
               && router.copyOrdinaryState().transitionEndMs
                    > router.copyOrdinaryState().transitionStartMs,
               "R6.3 router: the freeze interrupts the scrub and keeps both sides");
        check (extractionCancels == 2,
               "R6.3 router: every ordinary claim cancels the extraction family",
               juce::String (extractionCancels));

        const auto freezeToken = router.routeToken();
        router.updateFreezeStop (1234.0);
        check (upic::exactlyEqual (router.copyOrdinaryState().freezeStopAtMs, 1234.0)
               && router.ordinaryGeneration()
                    > audioPreviewGenerationFromToken (freezeToken)
               && router.routeGeneration() == router.ordinaryGeneration(),
               "R6.3 router: a tail replaces the record and the token");

        // The exact-token release is the ownership rule: the stale scrub
        // token must not clear the freeze that replaced it.
        router.releaseRouteTokenIf (scrubToken);
        check (router.route() == AudioPreviewRoute::freeze,
               "R6.3 router: a stale token release is ignored");

        const auto tailToken = router.routeToken();
        router.releaseRouteTokenIf (tailToken);
        check (router.route() == AudioPreviewRoute::none
               && router.copyOrdinaryState().freezeActive,
               "R6.3 router: the exact token release clears only the token");

        router.cancelOrdinary();
        check (router.route() == AudioPreviewRoute::none
               && ! router.copyOrdinaryState().scrubActive
               && ! router.copyOrdinaryState().freezeActive
               && router.copyOrdinaryState().scrubRemaining == 0
               && upic::exactlyEqual (router.copyOrdinaryState().freezeStopAtMs, 0.0),
               "R6.3 router: the ordinary cancel clears the record");

        // The extraction claim clears the ordinary record and takes the
        // token with the generation the shell prepares.
        check (router.claimScrub (0, 0.5, 1.0, 8, cancelExtraction)
               && router.copyOrdinaryState().scrubActive,
               "R6.3 router: an ordinary claim is armed before the extraction");
        check (router.claimExtraction (0, [] { return std::uint64_t { 41 }; }),
               "R6.3 router: an extraction claim at a stable epoch is accepted");
        check (router.route() == AudioPreviewRoute::sampleExtract
               && router.routeGeneration() == 41
               && ! router.copyOrdinaryState().scrubActive
               && ! router.copyOrdinaryState().freezeActive,
               "R6.3 router: the extraction claim takes the token and clears the ordinary record");
        router.cancelOrdinary();
        check (router.route() == AudioPreviewRoute::sampleExtract,
               "R6.3 router: the ordinary cancel never steals the extraction route");

        // A host boundary: odd epoch, no route, and claims captured on either
        // side of it are refused.
        const auto stableEpoch = router.captureEpoch();
        router.beginLifecycle();
        check ((router.captureEpoch() & 1u) == 1u
               && router.route() == AudioPreviewRoute::none
               && ! router.copyOrdinaryState().scrubActive,
               "R6.3 router: the lifecycle boundary opens odd and empty");
        check (! router.claimScrub (stableEpoch, 0.0, 1.0, 8, cancelExtraction)
               && ! router.claimFreeze (stableEpoch, 0.0, 20.0, 8, cancelExtraction)
               && ! router.claimExtraction (stableEpoch,
                                            [] { return std::uint64_t { 42 }; }),
               "R6.3 router: a claim from before the boundary is refused");
        check (! router.claimScrub (router.captureEpoch(), 0.0, 1.0, 8,
                                    cancelExtraction),
               "R6.3 router: a claim inside the boundary is refused");
        router.endLifecycle();
        check ((router.captureEpoch() & 1u) == 0u
               && router.claimScrub (router.captureEpoch(), 0.25, 1.0, 16,
                                     cancelExtraction),
               "R6.3 router: a claim after the boundary is accepted again");
        check (router.route() == AudioPreviewRoute::scrub,
               "R6.3 router: the post-boundary claim owns the token");

        // The record reaches the audio thread through the handover, and the
        // coherence tag travels with it.
        const auto* const snapshot = router.takeOrdinary();
        check (snapshot != nullptr
               && router.ordinarySnapshotIsCoherent (*snapshot)
               && snapshot->state.generation == router.ordinaryGeneration(),
               "R6.3 router: the ordinary handover carries one coherent record");
        router.retireReader();
        router.clear();
    }

    constexpr double sr = 44100.0;
    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    check (mc.loadFromVar (juce::JSON::parse (onePagePiece)),
           "R6.3 the route fixture loads");
    mc.prepareToPlay (512, sr);

    juce::AudioBuffer<float> out (2, 512);
    juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());

    // --- a fresh shell has no owner ----------------------------------------
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == 0
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewRemaining (mc) == 0
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0),
           "R6.3 a fresh shell has no preview route",
           juce::String ((int) SelfTestAccess::audioPreviewRoute (mc)));

    // --- the ordinary sources: scrub and freeze replace each other ---------
    const auto generation0 = SelfTestAccess::ordinaryPreviewGeneration (mc);
    HostTestAccess::sampleExtractScrub (mc, 0.25);
    const auto scrubGeneration = SelfTestAccess::ordinaryPreviewGeneration (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == scrubGeneration
           && scrubGeneration > generation0
           && SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewRemaining (mc) > 0,
           "R6.3 a scrub owns the token and publishes its generation",
           juce::String (scrubGeneration));

    // The move commit's edge-vs-app check: the shell's doors read the one
    // owner, not a second copy of its state.
    check (SelfTestAccess::previewRouter (mc).route() == SelfTestAccess::audioPreviewRoute (mc)
           && SelfTestAccess::previewRouter (mc).routeGeneration()
                == SelfTestAccess::audioPreviewRouteGeneration (mc)
           && SelfTestAccess::previewRouter (mc).ordinaryGeneration()
                == SelfTestAccess::ordinaryPreviewGeneration (mc)
           && SelfTestAccess::previewRouter (mc).copyOrdinaryState().scrubActive
                == SelfTestAccess::scrubPreviewActive (mc),
           "R6.3 the shell's doors read the router, not a second copy");

    SelfTestAccess::sampleExtractFreeze (mc, 0.5);
    const auto freezeGeneration = SelfTestAccess::ordinaryPreviewGeneration (mc);
    const auto transitionStart = SelfTestAccess::scrubFreezeTransitionStart (mc);
    const auto transitionEnd = SelfTestAccess::scrubFreezeTransitionEnd (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == freezeGeneration
           && freezeGeneration > scrubGeneration
           && SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewActive (mc)
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0),
           "R6.3 a freeze interrupts the scrub and keeps both crossfade sides",
           juce::String (freezeGeneration));
    check (transitionEnd > transitionStart,
           "R6.3 a freeze publishes its crossfade window",
           juce::String (transitionStart, 3) + " -> " + juce::String (transitionEnd, 3));

    // A tail is a new record generation of the same freeze: the held voice
    // and the crossfade window do not restart.
    SelfTestAccess::sampleExtractFreezeStop (mc);
    const auto tailGeneration = SelfTestAccess::ordinaryPreviewGeneration (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == tailGeneration
           && tailGeneration > freezeGeneration
           && SelfTestAccess::scrubFreezeStopAt (mc) > 0.0
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionStart (mc), transitionStart)
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionEnd (mc), transitionEnd),
           "R6.3 a freeze tail is a new generation of the same freeze",
           juce::String (tailGeneration));

    // --- a scrub replaces the freeze and retires its tail -------------------
    HostTestAccess::sampleExtractScrub (mc, 0.75);
    const auto scrubAgainGeneration = SelfTestAccess::ordinaryPreviewGeneration (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
           && scrubAgainGeneration > tailGeneration
           && SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0),
           "R6.3 a scrub interrupts the freeze and clears its tail");

    // The stale freeze's tail must not reach the scrub that replaced it.
    SelfTestAccess::sampleExtractFreezeStopAt (mc, juce::Time::getMillisecondCounterHiRes() + 500.0);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
           && SelfTestAccess::ordinaryPreviewGeneration (mc) == scrubAgainGeneration
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0),
           "R6.3 a stale freeze-tail update is ignored");

    // The stale freeze's cancel must not release the scrub either.
    SelfTestAccess::sampleExtractFreezeCancel (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
           && SelfTestAccess::scrubPreviewActive (mc),
           "R6.3 a stale freeze cancel does not release the scrub");

    // The owning freeze's cancel ends the route and clears the record.
    SelfTestAccess::sampleExtractFreeze (mc, 0.1);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::freeze,
           "R6.3 the freeze owns the token before its cancel");
    SelfTestAccess::sampleExtractFreezeCancel (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewRemaining (mc) == 0
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeStopAt (mc), 0.0)
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionStart (mc), 0.0)
           && upic::exactlyEqual (SelfTestAccess::scrubFreezeTransitionEnd (mc), 0.0),
           "R6.3 cancelling the owning freeze ends the route");

    // The ordinary family's own cancel is not the extraction's business.
    HostTestAccess::sampleExtractScrub (mc, 0.2);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
           "R6.3 the scrub is armed before the ordinary cancel");
    SelfTestAccess::cancelOrdinaryPreviewRoutes (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
           "R6.3 the ordinary cancel ends only the ordinary record");

    // --- the extraction source is its own route ----------------------------
    const auto sine = sineBuffer (441.0, 88200, sr);
    check (SelfTestAccess::setSampleSlot (mc, 0, sine, sr),
           "R6.3 the extraction material is installed");
    SelfTestAccess::openSampleExtract (mc);
    SelfTestAccess::sampleExtractDetect (mc);
    SelfTestAccess::sampleExtractPreview (mc);
    const auto extractionGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == extractionGeneration
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::extracted
           && ! SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
           "R6.3 the extraction preview owns the token with its snapshot generation",
           juce::String (extractionGeneration));

    // A scrub cancels the extraction, not the other way round.
    HostTestAccess::sampleExtractScrub (mc, 0.3);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
           && SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
           "R6.3 a scrub cancels the extraction route and publishes none");

    // An extraction claim clears the ordinary record instead of mixing.
    SelfTestAccess::sampleExtractPreview (mc);
    const auto extractionAgain = SelfTestAccess::sampleExtractPreviewGeneration (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract
           && SelfTestAccess::audioPreviewRouteGeneration (mc) == extractionAgain
           && extractionAgain > extractionGeneration
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::extracted
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc),
           "R6.3 an extraction claim clears the ordinary record");

    // The A/B toggle is a new extraction generation on the same route.
    SelfTestAccess::sampleExtractPreview (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::original
           && ! SelfTestAccess::sampleExtractPreviewRequestedExtracted (mc)
           && SelfTestAccess::sampleExtractPreviewGeneration (mc) > extractionAgain
           && SelfTestAccess::audioPreviewRouteGeneration (mc)
                == SelfTestAccess::sampleExtractPreviewGeneration (mc),
           "R6.3 an A/B toggle publishes a new extraction generation");

    // --- transport start ends every route ----------------------------------
    SelfTestAccess::startPlayback (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
           && SelfTestAccess::sampleExtractPublishedRouteIsNone (mc)
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc),
           "R6.3 Play ends the extraction and the ordinary routes");
    settleStop (mc, info, out);

    // --- a page change retargets the preview, it does not release it --------
    {
        auto pageHolder = std::make_unique<MainComponent> (true);
        auto& pageMc = *pageHolder;
        pageMc.setSize (1280, 800);
        check (pageMc.loadFromVar (juce::JSON::parse (twoPagePiece)),
               "R6.3 the two-page fixture loads");
        pageMc.prepareToPlay (512, sr);
        check (SelfTestAccess::pageCount (pageMc) == 2,
               "R6.3 the two-page fixture has two pages");

        SelfTestAccess::sampleExtractFreeze (pageMc, 0.25);
        const auto pageGeneration = SelfTestAccess::ordinaryPreviewGeneration (pageMc);
        check (SelfTestAccess::audioPreviewRoute (pageMc) == AudioPreviewRoute::freeze,
               "R6.3 the freeze is armed before the page change");

        auto* const pageBox = pageBoxOf (pageMc);
        if (pageBox != nullptr)
        {
            pageBox->setSelectedId (2, juce::dontSendNotification);
            if (pageBox->onChange) pageBox->onChange();
        }
        check (pageBox != nullptr && SelfTestAccess::currentPage (pageMc) == 1,
               "R6.3 the page change went through the page box",
               pageBox != nullptr ? juce::String (SelfTestAccess::currentPage (pageMc)) : "no pageBox");
        check (SelfTestAccess::audioPreviewRoute (pageMc) == AudioPreviewRoute::freeze
               && SelfTestAccess::ordinaryPreviewGeneration (pageMc) == pageGeneration
               && SelfTestAccess::scrubFreezeActive (pageMc),
               "R6.3 a page change retargets the preview without releasing the route");

        out.clear();
        pageMc.getNextAudioBlock (info);
        check (SelfTestAccess::audioPreviewRouteSeen (pageMc) == AudioPreviewRoute::freeze,
               "R6.3 the audio thread still sees the freeze after the page change",
               juce::String ((int) SelfTestAccess::audioPreviewRouteSeen (pageMc)));
    }

    // --- the device/host boundary ends every route -------------------------
    HostTestAccess::sampleExtractScrub (mc, 0.2);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
           "R6.3 the scrub is armed before host preparation");
    mc.prepareToPlay (512, sr);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && ! SelfTestAccess::scrubPreviewActive (mc)
           && ! SelfTestAccess::scrubFreezeActive (mc)
           && SelfTestAccess::scrubPreviewRemaining (mc) == 0,
           "R6.3 host preparation ends the ordinary route");
    HostTestAccess::sampleExtractScrub (mc, 0.2);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::scrub,
           "R6.3 a claim after the boundary is accepted again");

    SelfTestAccess::sampleExtractPreview (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract,
           "R6.3 the extraction route is armed before the host release");
    mc.releaseResources();
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::none
           && SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
           && SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
           "R6.3 a host release ends the extraction route and publishes none");
    mc.prepareToPlay (512, sr);
    SelfTestAccess::sampleExtractPreview (mc);
    check (SelfTestAccess::audioPreviewRoute (mc) == AudioPreviewRoute::sampleExtract,
           "R6.3 the extraction claim is accepted again after the release");

    // --- shutdown ----------------------------------------------------------
    {
        auto doomedHolder = std::make_unique<MainComponent> (true);
        auto& doomed = *doomedHolder;
        check (doomed.loadFromVar (juce::JSON::parse (onePagePiece)),
               "R6.3 the shutdown fixture loads");
        doomed.prepareToPlay (512, sr);
        SelfTestAccess::sampleExtractFreeze (doomed, 0.25);
        auto gate = SelfTestAccess::audioPreviewCallbackGateAliveFlag (doomed);
        check (gate != nullptr && gate->load (std::memory_order_acquire)
               && SelfTestAccess::audioPreviewRoute (doomed) == AudioPreviewRoute::freeze,
               "R6.3 the shutdown fixture holds an armed route");
        doomedHolder.reset();
        check (gate != nullptr && ! gate->load (std::memory_order_acquire),
               "R6.3 shutdown closes the preview callback gate");
    }

    mcHolder.reset();
}
