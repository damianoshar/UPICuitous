#pragma once

//==============================================================================
// R6.4 (the review's R024, with R021 and R022): the audio runtime.
//
// The callback renders only while two facts hold: the host's preparation has
// been applied by the message thread, and the component is still alive for
// the deferred work a host release may have queued. Those facts lived in the
// shell as four members:
//
//     requestedAudioPreparationGeneration - the host's newest request
//     publishedAudioPreparationGeneration - the message thread applied it
//     audioPreparationRequestLock        - serialises request and invalidate
//     audioPreviewCallbackGate            - the deferred-work lifetime gate
//
// and the rule lived in three functions:
//
//     MainComponent::prepareToPlay          - request (and defer to the message thread)
//     MainComponent::applyAudioPreparation  - apply, then publish
//     MainComponent::invalidateAudioPreparation - a release
//     MainComponent::getNextAudioBlock      - silence unless requested == published
//     MainComponent::postToMessageThread    - the gate that crosses to the message thread
//
// This header is those generations and that gate. The shell keeps the
// preparation itself - the engines, the vocoder memory, the live rings, the
// transport's settle and the scratch buffers - the host-thread deferral
// through JUCE's message queue, the callback body (the snapshot, the route,
// the renderers and the mixer) and the model.
//
// The preparation is a generation, not a boolean. The host thread records a
// request and gets its number; the message thread applies that request and
// publishes the same number. A callback that reads a requested generation
// the message thread has not published stays silent. A stale apply - one
// that a newer request overtook while it was running - is refused, and the
// newer request is the one that publishes. Zero means "no preparation has
// ever been requested"; it is never current and never prepared.
//
// The gate is not the audio callback's state: it is the lifetime of a
// deferred message-thread callback. A host release may have to cross from
// the host's setup thread to the message thread; the shared gate lets an
// off-thread destructor close the door before any member is torn down. The
// audio thread never touches the gate.
//
// The drawing tone shares this lifecycle and has no JUCE or model dependency.
//==============================================================================

#include "ExactValue.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>

namespace upic
{
    /** The audio runtime's lifecycle: the preparation generations and the
        deferred-work gate. */
    class AudioRuntime
    {
    public:
        //----------------------------------------------------------------------
        // The preparation: the host thread requests, the message thread
        // applies and publishes, the audio thread reads.
        //----------------------------------------------------------------------

        /** Records a preparation request and returns its generation.

            The host's setup thread may call this while the message thread is
            applying an older request; the request lock keeps the generation
            monotonic under both paths. */
        std::uint64_t requestPreparation()
        {
            std::lock_guard<std::mutex> lock (requestLock_);
            return requestedGeneration_.fetch_add (1, std::memory_order_acq_rel) + 1;
        }

        /** Invalidates the current preparation (a device release).

            The request moves; the publication does not. The callback is
            silent from this call onward, even while the deferred part of the
            release is still queued on the message thread. */
        void invalidatePreparation()
        {
            std::lock_guard<std::mutex> lock (requestLock_);
            requestedGeneration_.fetch_add (1, std::memory_order_acq_rel);
        }

        /** Whether an apply still owns the newest request. */
        bool preparationIsCurrent (std::uint64_t generation) const noexcept
        {
            return generation != 0
                && generation == requestedGeneration_.load (std::memory_order_acquire);
        }

        /** Whether the callback may render. It may only while the newest
            request has been applied and published. */
        bool audioIsPrepared() const noexcept
        {
            const auto requested =
                requestedGeneration_.load (std::memory_order_acquire);
            return requested != 0
                && requested == publishedGeneration_.load (std::memory_order_acquire);
        }

        /** Publishes an applied preparation.

            Only the current request is published: a newer request that
            arrived while this one was being applied leaves the callback
            silent until that newer request publishes in turn. */
        void publishPreparation (std::uint64_t generation) noexcept
        {
            if (preparationIsCurrent (generation))
                publishedGeneration_.store (generation, std::memory_order_release);
        }

        /** The newest request, applied or not. */
        std::uint64_t requestedGeneration() const noexcept
        {
            return requestedGeneration_.load (std::memory_order_acquire);
        }

        /** The generation the message thread last published. */
        std::uint64_t publishedGeneration() const noexcept
        {
            return publishedGeneration_.load (std::memory_order_acquire);
        }

        //----------------------------------------------------------------------
        // Pack pitch and pressure together so the audio thread never reads
        // a mixture of two pointer updates. A device restart invalidates
        // existing targets without needing a message-thread callback.
        void setDrawingTone (double hz, float intensity) noexcept
        {
            const auto generation = requestedGeneration();
            if (generation == 0 || generation != publishedGeneration()
                || ! std::isfinite (hz) || ! std::isfinite (intensity) || hz <= 0.0)
                return;
            const auto pitch = (std::uint64_t) std::lround (std::clamp (hz, 1.0, 40000.0) * 100.0);
            const auto amplitude = (std::uint64_t) std::lround (std::clamp (intensity, 0.0f, 1.0f) * 1023.0f);
            drawingTarget_.store ((generation << 32) | (pitch << 10) | amplitude, std::memory_order_release);
        }

        void stopDrawingTone() noexcept { drawingTarget_.store (0, std::memory_order_release); }

        // Called with the engine preparation gate held, like the other
        // audio-owned state. Rendering uses only fixed-size scalar state.
        void resetDrawingTone() noexcept { drawingPhase_ = drawingGain_ = 0.0; drawingHz_ = 440.0; }

        void mixDrawingTone (float* left, float* right, int samples, double rate,
                             float master, bool allowed) noexcept
        {
            const auto target = drawingTarget_.load (std::memory_order_acquire);
            if (! allowed || ! audioIsPrepared() || rate <= 0.0)
            {
                resetDrawingTone();
                return;
            }
            const auto generation = (std::uint32_t) publishedGeneration();
            const auto current = generation == (std::uint32_t) (target >> 32) ? (std::uint32_t) target : 0u;
            const double level = 0.08 * (double) (current & 1023u) / 1023.0;
            if (current != 0) drawingHz_ = std::min ((double) (current >> 10) * 0.01, rate * 0.45);
            if (upic::exactlyEqual (level, 0.0) && upic::exactlyEqual (drawingGain_, 0.0)) return;

            constexpr double twoPi = 6.283185307179586;
            const double step = twoPi * drawingHz_ / rate;
            const double ramp = 0.08 / std::max (1.0, rate * 0.004);
            for (int i = 0; i < samples; ++i)
            {
                drawingGain_ += std::clamp (level - drawingGain_, -ramp, ramp);
                const auto tone = (float) (std::sin (drawingPhase_) * drawingGain_ * master);
                left[i] += tone;
                if (right != nullptr) right[i] += tone;
                drawingPhase_ += step;
                if (drawingPhase_ >= twoPi) drawingPhase_ -= twoPi;
            }
        }

        // The deferred-work gate: the component's lifetime, not the device's.
        //----------------------------------------------------------------------

        struct Gate
        {
            std::mutex mutex;
            // The lifetime flag: a queued callback checks it, and closeGate()
            // clears it for good, so nothing queued afterwards runs.
            std::atomic<bool> alive { true };
        };

        /** The shared gate a queued callback captures. */
        std::shared_ptr<Gate> gate() const { return gate_; }

        /** Whether a queued callback may still touch the component. */
        bool gateIsAlive() const noexcept
        {
            const auto gate = gate_;
            return gate != nullptr
                && gate->alive.load (std::memory_order_acquire);
        }

        /** Closes the gate for good (the destructor's first step).

            The lock is the same one a running callback holds while it runs:
            closing waits for it, and every callback queued afterwards sees a
            closed gate and does nothing. */
        void closeGate()
        {
            const auto gate = gate_;
            if (gate == nullptr)
                return;

            std::lock_guard<std::mutex> lock (gate->mutex);
            gate->alive.store (false, std::memory_order_release);
        }

    private:
        std::atomic<std::uint64_t> drawingTarget_ { 0 };
        double drawingPhase_ = 0.0, drawingGain_ = 0.0, drawingHz_ = 440.0;
        std::mutex requestLock_;
        std::atomic<std::uint64_t> requestedGeneration_ { 0 };
        std::atomic<std::uint64_t> publishedGeneration_ { 0 };
        std::shared_ptr<Gate> gate_ = std::make_shared<Gate>();
    };
}
