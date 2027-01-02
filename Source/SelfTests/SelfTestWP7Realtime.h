#pragma once

#include "HostTestAccess.h"
#include "SelfTestWP7Shared.h"
#include "SelfTestAccess.h"

//==============================================================================
// The WP7 realtime checks (R8.4).
//
// The extraction preview snapshot renders with no allocation on the audio thread.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7RealtimeChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 7. The realtime rule: the extraction preview snapshot renders with
        //    no allocation on the audio thread.
        //======================================================================
        {

            useLibraryRoot ("realtime");

            constexpr double sr = 44100.0;
            const auto sine = sineBuffer (441.0, 88200, sr);

            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
            mc.setSize (1280, 800);
            mc.prepareToPlay (512, sr);
            check (SelfTestAccess::setSampleSlot (mc, 0, sine, sr),
                   "wp7 realtime: the preview material is installed");
            SelfTestAccess::openSampleExtract (mc);
            SelfTestAccess::sampleExtractPreview (mc);
            check (SelfTestAccess::sampleExtractPreviewActive (mc),
                   "wp7 realtime: the extracted preview is armed");

            juce::AudioBuffer<float> out (2, 512);
            juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());

            // The first extracted block must be allocation-free too: the
            // engine's phase pool and the immutable payload are prepared on
            // the message thread before the route reaches the callback.
            upic::allocCount = 0;
            upic::allocCounting = true;
            out.clear();
            mc.getNextAudioBlock (info);
            upic::allocCounting = false;
            check (upic::allocCount == 0,
                   "wp7 realtime: the first extraction preview block does not allocate",
                   juce::String (upic::allocCount) + " allocation(s)");

            // Warm up the steady-state path, then count it as well.
            for (int i = 0; i < 2; ++i)
            {
                out.clear();
                mc.getNextAudioBlock (info);
            }

            check (SelfTestAccess::sampleExtractSnapshotMatchesPreview (mc),
                   "wp7 realtime: the snapshot carries the exact converted preview wave");

            upic::allocCount = 0;
            upic::allocCounting = true;
            for (int i = 0; i < 4; ++i)
            {
                out.clear();
                mc.getNextAudioBlock (info);
            }
            upic::allocCounting = false;

            check (upic::allocCount == 0,
                   "wp7 realtime: the extraction preview does not allocate",
                   juce::String (upic::allocCount) + " allocation(s) in 4 blocks");

            float peak = 0.0f;
            for (int c = 0; c < out.getNumChannels(); ++c)
                for (int i = 0; i < out.getNumSamples(); ++i)
                    peak = juce::jmax (peak, std::abs (out.getSample (c, i)));
            check (peak > 0.001f && peak <= 1.5f,
                   "wp7 realtime: the preview renders audio",
                   juce::String (peak, 3) + " peak (U19: this fixture loads no piece, so master is the"
                       + " member default 0.8 and the output stage's ceiling is 0.9 x 0.8 = 0.72; the 1.5"
                       + " bound is the slider's top, not a level this row can reach)");

            // The original side follows the same immutable route and must be
            // allocation-free too, including its first block after the A/B
            // switch publishes a new generation.
            SelfTestAccess::sampleExtractPreview (mc);
            upic::allocCount = 0;
            upic::allocCounting = true;
            out.clear();
            mc.getNextAudioBlock (info);
            upic::allocCounting = false;
            check (upic::allocCount == 0,
                   "wp7 realtime: the first original preview block does not allocate",
                   juce::String (upic::allocCount) + " allocation(s)");

            for (int i = 0; i < 2; ++i)
            {
                out.clear();
                mc.getNextAudioBlock (info);
            }
            upic::allocCount = 0;
            upic::allocCounting = true;
            for (int i = 0; i < 4; ++i)
            {
                out.clear();
                mc.getNextAudioBlock (info);
            }
            upic::allocCounting = false;
            check (upic::allocCount == 0,
                   "wp7 realtime: the original preview does not allocate",
                   juce::String (upic::allocCount) + " allocation(s) in 4 blocks");

            // An ordinary scrub is another preview route. It cancels the
            // extraction route instead of mixing the two materials.
            SelfTestAccess::sampleExtractPreview (mc);
            check (SelfTestAccess::sampleExtractPreviewRoute (mc)
                       == SampleExtractRoute::extracted,
                   "wp7 realtime: the extracted route is armed before the scrub");
            HostTestAccess::sampleExtractScrub (mc, 0.1);
            check (SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
                   && ! SelfTestAccess::sampleExtractPreviewActive (mc),
                   "wp7 realtime: a scrub cancels the exclusive extraction route");

            // A device/host restart must cancel the private extraction
            // transport before another preparation lifecycle can run.
            SelfTestAccess::openSampleExtract (mc);
            check (SelfTestAccess::sampleExtractPreviewActive (mc),
                   "wp7 realtime: the extraction route can be armed before a device restart");
            const uint64_t restartGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            mc.releaseResources();
            check (SelfTestAccess::sampleExtractPreviewRoute (mc) == SampleExtractRoute::none
                   && ! SelfTestAccess::sampleExtractPreviewActive (mc)
                   && SelfTestAccess::sampleExtractPreviewGeneration (mc) > restartGeneration,
                   "wp7 realtime: a device restart cancels and advances the extraction generation");

            SelfTestAccess::closeSampleExtract (mc);
        }
}
}
