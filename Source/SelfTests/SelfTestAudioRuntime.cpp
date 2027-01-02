#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#include "../ExactValue.h"
#include <JuceHeader.h>

#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>

#include "../AllocCounter.h"
#include "../AudioRuntime.h"
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

#if JUCE_WINDOWS
namespace juce
{
    extern HWND juce_messageWindowHandle;
}
#endif

//==============================================================================
// R6.4: the audio runtime's lifecycle.
//
// The review's R024 gives the real-time audio one owner. R6.1's record named
// the two facts still in the shell: the preparation state (the host's request
// and the message thread's publication) and the callback gate (the lifetime
// of a deferred message-thread callback). Before they move, this suite writes
// the facts down at the level the owner will own them:
//
//   - a fresh shell has no preparation, and its callback is silent;
//   - a message-thread preparation publishes one generation, and the callback
//     renders;
//   - a release moves the request, not the publication, and the callback is
//     silent at once - even while the deferred cancellation is still queued;
//   - an off-thread preparation is a request: the callback stays silent until
//     the message thread applies the newest request, and a stale apply is
//     refused;
//   - the gate is open while the component is alive and closed at shutdown,
//     never by a device release;
//   - the scratch buffers take the largest host block, and a block beyond
//     them is refused with silence rather than an out-of-bounds write.
//
// WP7 pins the preview material and the extraction lifecycle; the transport
// suites pin the machine. This suite pins the runtime's own admission rule,
// which is the part R6.4 moves.

namespace
{
#if JUCE_WINDOWS
    // The app pumps the hidden message-manager window directly so a
    // preparation queued from a host thread reaches the message thread while
    // the selftest remains on the message thread.
    bool pumpMessageManagerQueueOnce()
    {
        if (juce::juce_messageWindowHandle == nullptr)
            return false;

        MSG message;
        bool pumped = false;
        while (::PeekMessage (&message, juce::juce_messageWindowHandle,
                              0, 0, PM_REMOVE))
        {
            ::TranslateMessage (&message);
            ::DispatchMessage (&message);
            pumped = true;
        }
        return pumped;
    }
#endif

    template <typename Predicate>
    bool drainMessageManagerQueueUntil (Predicate&& predicate, double timeoutMs = 2000.0)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        for (;;)
        {
        #if JUCE_WINDOWS
            if (pumpMessageManagerQueueOnce())
            {
                if (predicate())
                    return true;
                continue;
            }
        #elif JUCE_MODAL_LOOPS_PERMITTED
            // Unix has no hidden message window. One short dispatch turn
            // delivers the same queued callback; the app itself never opens a
            // modal loop.
            //
            // The turn is a moment, not zero: macOS hands the queued message
            // over from the main run loop's source, and a dispatch loop with
            // no time left returns before it has run the loop at all.
            if (auto* const messages =
                    juce::MessageManager::getInstanceWithoutCreating();
                messages != nullptr && messages->isThisTheMessageThread())
            {
                messages->runDispatchLoopUntil (5);
                if (predicate())
                    return true;
                continue;
            }
        #endif
            if (predicate())
                return true;
            if (juce::Time::getMillisecondCounterHiRes() >= deadline)
                return false;
            juce::Thread::sleep (1);
        }
    }

    const juce::String onePagePiece =
        "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
        "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":0,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";

    void fillSentinel (juce::AudioBuffer<float>& buffer, float value = 1.0f)
    {
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample (c, i, value);
    }

    bool isSilent (const juce::AudioBuffer<float>& buffer)
    {
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                if (! upic::exactlyEqual (buffer.getSample (c, i), 0.0f))
                    return false;
        return true;
    }

    double energyOf (const juce::AudioBuffer<float>& buffer)
    {
        double energy = 0.0;
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                energy += std::abs ((double) buffer.getSample (c, i));
        return energy;
    }
}

void upic::runAudioRuntimeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    constexpr double sr = 44100.0;

    // --- the runtime itself: the edge the shell delegates to ---------------
    {
        upic::AudioRuntime runtime;

        check (! runtime.audioIsPrepared()
               && runtime.requestedGeneration() == 0
               && runtime.publishedGeneration() == 0,
               "R6.4 runtime: a fresh runtime has no preparation");

        const auto first = runtime.requestPreparation();
        check (first == 1
               && runtime.requestedGeneration() == 1
               && runtime.publishedGeneration() == 0
               && runtime.preparationIsCurrent (first)
               && ! runtime.audioIsPrepared(),
               "R6.4 runtime: a request is pending until it is published",
               juce::String (first));

        runtime.publishPreparation (first);
        check (runtime.audioIsPrepared()
               && runtime.publishedGeneration() == first,
               "R6.4 runtime: publishing the current request prepares the callback");

        runtime.publishPreparation (0);
        check (runtime.publishedGeneration() == first,
               "R6.4 runtime: zero is never a preparation");

        const auto second = runtime.requestPreparation();
        check (second == 2
               && ! runtime.audioIsPrepared()
               && ! runtime.preparationIsCurrent (first)
               && runtime.preparationIsCurrent (second),
               "R6.4 runtime: a newer request makes the old publication stale",
               juce::String (second));

        runtime.publishPreparation (first);
        check (runtime.publishedGeneration() == first
               && ! runtime.audioIsPrepared(),
               "R6.4 runtime: a stale publication is refused");

        runtime.publishPreparation (second);
        check (runtime.audioIsPrepared()
               && runtime.publishedGeneration() == second,
               "R6.4 runtime: the newest request publishes");

        runtime.publishPreparation (first);
        check (runtime.publishedGeneration() == second
               && runtime.audioIsPrepared(),
               "R6.4 runtime: an older publication cannot replace a newer one");

        runtime.invalidatePreparation();
        check (runtime.requestedGeneration() == 3
               && runtime.publishedGeneration() == second
               && ! runtime.audioIsPrepared(),
               "R6.4 runtime: invalidation moves the request, not the publication");

        const auto third = runtime.requestPreparation();
        check (third == 4
               && ! runtime.audioIsPrepared()
               && runtime.preparationIsCurrent (third),
               "R6.4 runtime: a preparation after a release is pending");

        runtime.publishPreparation (third);
        check (runtime.audioIsPrepared()
               && runtime.publishedGeneration() == third,
               "R6.4 runtime: it prepares again after a release");

        const auto gate = runtime.gate();
        check (gate != nullptr
               && runtime.gateIsAlive()
               && gate->alive.load (std::memory_order_acquire),
               "R6.4 runtime: the deferred-work gate starts open");

        runtime.closeGate();
        check (! runtime.gateIsAlive()
               && ! gate->alive.load (std::memory_order_acquire),
               "R6.4 runtime: closing the gate closes it for good");

        runtime.closeGate();
        check (runtime.gate() == gate
               && ! gate->alive.load (std::memory_order_acquire),
               "R6.4 runtime: closing the gate twice is idempotent");
    }

    {
        AudioRuntime runtime;
        std::array<float, 4800> left {}, right {};
        const auto block = [&] (bool allowed = true)
        {
            left.fill (0.0f);
            right.fill (0.0f);
            runtime.mixDrawingTone (left.data(), right.data(), (int) left.size(), 48000.0, 1.0f, allowed);
        };
        runtime.setDrawingTone (440.0, 1.0f);
        block();
        const auto silence = [&] { return std::all_of (left.begin(), left.end(), [] (float a) { return upic::exactlyEqual (a, 0.0f); }); };
        check (silence(), "D11 drawing audition is silent before preparation");
        runtime.publishPreparation (runtime.requestPreparation());
        block();
        check (silence(), "D11 preparation cannot start an idle drawing voice");

        const auto crossings = [&]
        {
            int rising = 0;
            for (size_t i = 480; i < left.size(); ++i)
                if (left[i - 1] <= 0.0f && left[i] > 0.0f) ++rising;
            return rising;
        };
        const auto peak = [&] { return *std::max_element (left.begin(), left.end()); };
        runtime.setDrawingTone (440.0, 0.5f);
        upic::allocCount = 0;
        upic::allocCounting = true;
        block();
        upic::allocCounting = false;
        check (upic::allocCount == 0 && left == right && crossings() >= 39 && crossings() <= 41
                   && std::abs (peak() - 0.04f) < 0.001f,
               "D11 first stereo block follows pitch and pressure without an allocation");
        runtime.setDrawingTone (880.0, 1.0f);
        block();
        check (crossings() >= 78 && crossings() <= 81 && std::abs (peak() - 0.08f) < 0.001f,
               "D11 the tone follows a new pointer pitch and intensity");
        block (false);
        check (silence(), "D11 an active scrub or extraction route takes priority over drawing audition");
        runtime.stopDrawingTone();
        block();
        check (silence(), "D11 stop drops the target");
        runtime.setDrawingTone (330.0, 1.0f);
        block();
        runtime.stopDrawingTone();
        block();
        check (peak() > 0.0f && upic::exactlyEqual (left[480], 0.0f),
               "D11 releasing a sounding tone fades it out within the block");
        runtime.setDrawingTone (440.0, 1.0f);
        runtime.invalidatePreparation();
        block();
        check (silence(), "D11 invalidating the host silences a sounding tone");
        runtime.publishPreparation (runtime.requestPreparation());
        block();
        check (silence(), "D11 a new preparation cannot revive the previous pointer target");
    }

    // --- a fresh shell: no preparation, no sound ---------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;

        check (! SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 0
               && SelfTestAccess::audioPreparationGeneration (mc) == 0,
               "R6.4 a fresh shell has no preparation",
               juce::String (SelfTestAccess::audioRequestedPreparationGeneration (mc)) + "/"
               + juce::String (SelfTestAccess::audioPreparationGeneration (mc)));

        auto gate = SelfTestAccess::audioPreviewCallbackGateAliveFlag (mc);
        check (gate != nullptr && gate->load (std::memory_order_acquire),
               "R6.4 a fresh shell's deferred-work gate is open");

        juce::AudioBuffer<float> out (2, 512);
        fillSentinel (out);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        upic::allocCount = 0;
        upic::allocCounting = true;
        mc.getNextAudioBlock (info);
        upic::allocCounting = false;
        check (isSilent (out),
               "R6.4 an unprepared callback is silent");
        check (upic::allocCount == 0,
               "R6.4 an unprepared callback does not allocate",
               juce::String (upic::allocCount) + " allocation(s)");
    }

    // --- the message thread's preparation: request, apply, publish --------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        check (mc.loadFromVar (juce::JSON::parse (onePagePiece)),
               "R6.4 the lifecycle fixture loads");

        mc.prepareToPlay (512, sr);
        check (SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 1
               && SelfTestAccess::audioPreparationGeneration (mc) == 1,
               "R6.4 a message-thread preparation publishes one generation",
               juce::String (SelfTestAccess::audioPreparationGeneration (mc)));
        check (upic::exactlyEqual (mc.getAudioSampleRate(), sr),
               "R6.4 the preparation publishes the device's rate",
               juce::String (mc.getAudioSampleRate()));

        SelfTestAccess::startPlayback (mc);
        juce::AudioBuffer<float> out (2, 512);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        double energy = 0.0;
        upic::allocCount = 0;
        upic::allocCounting = true;
        for (int block = 0; block < 3; ++block)
        {
            out.clear();
            mc.getNextAudioBlock (info);
            energy += energyOf (out);
        }
        upic::allocCounting = false;
        check (energy > 0.0,
               "R6.4 a prepared callback renders the score",
               juce::String (energy, 3));
        check (upic::allocCount == 0,
               "R6.4 a prepared callback does not allocate",
               juce::String (upic::allocCount) + " allocation(s)");
    }

    // --- a release: the request moves, the publication does not -----------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        check (mc.loadFromVar (juce::JSON::parse (onePagePiece)),
               "R6.4 the release fixture loads");
        mc.prepareToPlay (512, sr);
        mc.releaseResources();
        check (! SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 2
               && SelfTestAccess::audioPreparationGeneration (mc) == 1,
               "R6.4 a release invalidates the preparation without publishing",
               juce::String (SelfTestAccess::audioRequestedPreparationGeneration (mc)) + "/"
               + juce::String (SelfTestAccess::audioPreparationGeneration (mc)));

        juce::AudioBuffer<float> out (2, 512);
        fillSentinel (out);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        mc.getNextAudioBlock (info);
        check (isSilent (out),
               "R6.4 a released callback is silent");

        mc.prepareToPlay (512, sr);
        check (SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 3
               && SelfTestAccess::audioPreparationGeneration (mc) == 3,
               "R6.4 the next preparation publishes a newer generation",
               juce::String (SelfTestAccess::audioPreparationGeneration (mc)));
    }

    // --- an off-thread preparation is a request, not permission -----------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        std::thread host ([&mc]
        {
            mc.prepareToPlay (256, 48000.0);
            mc.prepareToPlay (1024, 96000.0);
        });
        host.join();

        check (! SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 2
               && SelfTestAccess::audioPreparationGeneration (mc) == 0,
               "R6.4 an off-thread preparation is a pending request",
               juce::String (SelfTestAccess::audioRequestedPreparationGeneration (mc)) + "/"
               + juce::String (SelfTestAccess::audioPreparationGeneration (mc)));

        juce::AudioBuffer<float> out (2, 512);
        fillSentinel (out);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        mc.getNextAudioBlock (info);
        check (isSilent (out),
               "R6.4 the callback is silent until the request is applied");

        const bool published = drainMessageManagerQueueUntil (
            [&mc] { return SelfTestAccess::audioPreparationIsCurrent (mc); });
        check (published,
               "R6.4 the message thread publishes the newest request");
        check (SelfTestAccess::audioRequestedPreparationGeneration (mc) == 2
               && SelfTestAccess::audioPreparationGeneration (mc) == 2,
               "R6.4 two off-thread requests publish once, the newest",
               juce::String (SelfTestAccess::audioPreparationGeneration (mc)));
        check (upic::exactlyEqual (mc.getAudioSampleRate(), 96000.0),
               "R6.4 the stale preparation did not apply its rate",
               juce::String (mc.getAudioSampleRate()));
    }

    // --- an off-thread release is immediate -------------------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.prepareToPlay (512, sr);
        std::thread host ([&mc] { mc.releaseResources(); });
        host.join();

        check (! SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRequestedPreparationGeneration (mc) == 2
               && SelfTestAccess::audioPreparationGeneration (mc) == 1,
               "R6.4 an off-thread release invalidates at once",
               juce::String (SelfTestAccess::audioRequestedPreparationGeneration (mc)) + "/"
               + juce::String (SelfTestAccess::audioPreparationGeneration (mc)));

        juce::AudioBuffer<float> out (2, 512);
        fillSentinel (out);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        mc.getNextAudioBlock (info);
        check (isSilent (out),
               "R6.4 the callback is silent after an off-thread release");
    }

    // --- the gate is a lifetime, not a device state -----------------------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto gate = SelfTestAccess::audioPreviewCallbackGateAliveFlag (*mcHolder);
        mcHolder->releaseResources();
        check (gate != nullptr && gate->load (std::memory_order_acquire),
               "R6.4 a device release leaves the deferred-work gate open");
        mcHolder.reset();
        check (gate != nullptr && ! gate->load (std::memory_order_acquire),
               "R6.4 shutdown closes the deferred-work gate");
    }

    // --- the buffers take the largest host block, not the last one --------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        check (mc.loadFromVar (juce::JSON::parse (onePagePiece)),
               "R6.4 the buffer fixture loads");
        mc.prepareToPlay (512, sr);
        SelfTestAccess::startPlayback (mc);

        juce::AudioBuffer<float> out (2, 4096);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        double energy = 0.0;
        for (int block = 0; block < 3; ++block)
        {
            out.clear();
            mc.getNextAudioBlock (info);
            energy += energyOf (out);
        }
        check (energy > 0.0,
               "R6.4 a block larger than the prepared size still renders",
               juce::String (energy, 3));

        juce::AudioBuffer<float> big (2, ApplicationAudio::kMaxAudioBlock + 1);
        fillSentinel (big);
        juce::AudioSourceChannelInfo bigInfo (&big, 0, big.getNumSamples());
        mc.getNextAudioBlock (bigInfo);
        check (isSilent (big),
               "R6.4 a block beyond the scratch buffers is refused with silence");
    }

    // --- the move: the shell's doors read the runtime, not a copy ---------
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;

        auto gate = SelfTestAccess::audioRuntime (mc).gate();
        auto observer = SelfTestAccess::audioPreviewCallbackGateAliveFlag (mc);
        check (gate != nullptr && observer != nullptr
               && gate->alive.load (std::memory_order_acquire)
                    == observer->load (std::memory_order_acquire),
               "R6.4 the shell's gate door reads the runtime's gate");

        check (! SelfTestAccess::audioRuntime (mc).audioIsPrepared()
               && SelfTestAccess::audioRuntime (mc).audioIsPrepared()
                    == SelfTestAccess::audioPreparationIsCurrent (mc)
               && SelfTestAccess::audioRuntime (mc).requestedGeneration()
                    == SelfTestAccess::audioRequestedPreparationGeneration (mc)
               && SelfTestAccess::audioRuntime (mc).publishedGeneration()
                    == SelfTestAccess::audioPreparationGeneration (mc),
               "R6.4 the shell's preparation doors read the runtime");

        mc.prepareToPlay (512, sr);
        check (SelfTestAccess::audioRuntime (mc).audioIsPrepared()
               && SelfTestAccess::audioRuntime (mc).requestedGeneration() == 1
               && SelfTestAccess::audioRuntime (mc).publishedGeneration() == 1
               && SelfTestAccess::audioRuntime (mc).requestedGeneration()
                    == SelfTestAccess::audioRequestedPreparationGeneration (mc)
               && SelfTestAccess::audioRuntime (mc).publishedGeneration()
                    == SelfTestAccess::audioPreparationGeneration (mc),
               "R6.4 a message-thread preparation moves the runtime");

        mc.releaseResources();
        check (! SelfTestAccess::audioRuntime (mc).audioIsPrepared()
               && SelfTestAccess::audioRuntime (mc).requestedGeneration() == 2
               && SelfTestAccess::audioRuntime (mc).publishedGeneration() == 1,
               "R6.4 a release moves the runtime");

        mc.prepareToPlay (512, sr);
        check (SelfTestAccess::audioRuntime (mc).audioIsPrepared()
               && SelfTestAccess::audioRuntime (mc).publishedGeneration() == 3,
               "R6.4 the next preparation moves the runtime again");
    }
}
