#pragma once

//==============================================================================
// R6.3 (the review's R025): the preview routes.
//
// The preview sources need one owner instead of overlapping flags. Three
// sources exist today - the score's scrub audition, the frozen scrub and the
// sample-extraction A/B preview - and they arbitrate through one atomic
// token. Its low two bits name the route and its upper bits carry that
// route's generation:
//
//     generation (62 bits)                     route (2 bits)
//     [ ...................................... ][ 00 none ]
//                                               [ 01 scrub ]
//                                               [ 10 freeze ]
//                                               [ 11 extraction ]
//
// The token was in the shell, next to the ordinary preview record and the
// lifecycle epoch, and the table was spread over five functions in
// MainComponentAudio.cpp and MainComponentSampleExtract.cpp:
//
//     claimScrubPreviewRoute      - the scrub column
//     claimScrubFreezeRoute       - the freeze column
//     updateScrubFreezeStop       - the freeze tail
//     cancelScrubFreezeRoute      - the freeze cancel
//     restartSampleExtractPreview - the extraction column
//     begin/endPreviewRoutesForHostLifecycle - the device boundary
//
// This header is that token, that record and that table. The shell keeps
// *when* a source claims - the gestures, the transport check, the extraction
// panel - and the material itself. The router owns the arbitration.
//
// The table (one block renders from one route):
//
//   current owner | request            | what happens
//   --------------+--------------------+-----------------------------------
//   none          | scrub              | the scrub owns the route
//   scrub         | scrub              | a new scrub generation replaces it
//   freeze        | scrub              | the scrub interrupts the freeze
//                 |                    | and clears its tail
//   none/scrub    | freeze             | the freeze owns the route; the
//                 |                    | scrub side stays live only for the
//                 |                    | crossfade window
//   freeze        | freeze tail        | a new generation of the same freeze:
//                 |                    | the transport and the window stay
//   freeze        | freeze cancel      | the route ends
//   ordinary      | ordinary cancel    | only the ordinary record ends; the
//                 |                    | extraction route is never stolen
//   ordinary      | extraction claim   | the ordinary record is cleared and
//                 |                    | the extraction generation owns it
//   extraction    | ordinary claim     | the shell cancels the extraction
//                 |                    | preview (it owns the panel and the
//                 |                    | snapshot), then the claim proceeds
//   any           | transport start    | every route ends (the shell)
//   any           | page change        | the route stays; the preview is
//                 |                    | retargeted to the page shown
//   any           | device prepare/    | every route ends; claims captured
//                 | release            | inside the boundary are refused
//   any           | shutdown           | the callback gate closes and the
//                 |                    | reader's snapshots are retired
//
// Every route publication carries a generation. A claim captures the
// lifecycle epoch, then publishes only if that epoch is still current: the
// epoch is even between boundaries and odd during one, so a publisher that
// captured either side of a boundary is rejected rather than merely delayed.
// The ordinary record travels through the same lock-free handover as the
// model, so the audio thread can never combine fields from two publications.
//
// The route lock is internal: the claim functions take it, and the
// extraction claim's shell-side preparation runs inside it, so the panel
// state and the ordinary record cannot be arbitrated separately.
//==============================================================================

#include <JuceHeader.h>

#include "ModelSnapshot.h"

#include <atomic>
#include <cstdint>
#include <cstring>

//==============================================================================
// The route token's vocabulary. It stays where the shell has always spelled
// it: the token is the audio thread's contract, and its two fields are part
// of the app's existing state, not a new type.
//==============================================================================
enum class AudioPreviewRoute : std::uint8_t
{
    none = 0,
    scrub,
    freeze,
    sampleExtract
};

constexpr std::uint64_t makeAudioPreviewRouteToken (AudioPreviewRoute route,
                                                    std::uint64_t generation) noexcept
{
    constexpr std::uint64_t generationMask = (std::uint64_t { 1 } << 62) - 1;
    return ((generation & generationMask) << 2)
         | static_cast<std::uint64_t> (route);
}

constexpr AudioPreviewRoute audioPreviewRouteFromToken (std::uint64_t token) noexcept
{
    return static_cast<AudioPreviewRoute> (token & std::uint64_t { 3 });
}

constexpr std::uint64_t audioPreviewGenerationFromToken (std::uint64_t token) noexcept
{
    return token >> 2;
}

namespace upic
{
    /** The preview routes: the token, the ordinary record and the table. */
    class PreviewRouter
    {
    public:
        //----------------------------------------------------------------------
        // The ordinary preview's request record.
        //----------------------------------------------------------------------
        struct OrdinaryPreviewState
        {
            std::uint64_t generation = 0;
            std::uint64_t scrubTransport = 0;
            std::uint64_t freezeTransport = 0;
            std::uint64_t freezePhase = 0;
            bool scrubActive = false;
            double scrubPlayhead = 0.0;
            int scrubRemaining = 0;
            double scrubRate = 1.0;
            bool freezeActive = false;
            double freezePlayhead = 0.0;
            double freezeStopAtMs = 0.0;
            double transitionStartMs = 0.0;
            double transitionEndMs = 0.0;
            std::uint64_t coherenceTag = 0;
        };

        struct OrdinaryPreviewSnapshot : SnapshotBase
        {
            explicit OrdinaryPreviewSnapshot (const OrdinaryPreviewState& s) : state (s) {}
            OrdinaryPreviewState state;
        };

        //----------------------------------------------------------------------
        // The route token: one owner, one generation. The audio thread reads
        // it once per block; the message thread publishes it after the record.
        //----------------------------------------------------------------------
        AudioPreviewRoute route() const noexcept
        {
            return audioPreviewRouteFromToken (
                routeToken_.load (std::memory_order_acquire));
        }

        std::uint64_t routeGeneration() const noexcept
        {
            return audioPreviewGenerationFromToken (
                routeToken_.load (std::memory_order_acquire));
        }

        std::uint64_t routeToken() const noexcept
        {
            return routeToken_.load (std::memory_order_acquire);
        }

        /** Publishes the token. `generation` is the generation of the state
            the caller has just published (the ordinary record's, or the
            extraction snapshot's). */
        void setRoute (AudioPreviewRoute route, std::uint64_t generation)
        {
            juce::ScopedLock lock (routeLock_);
            setRouteLocked (route, generation);
        }

        /** Releases the token only while the named route still owns it. */
        void releaseRouteIf (AudioPreviewRoute route)
        {
            juce::ScopedLock lock (routeLock_);
            const auto none = makeAudioPreviewRouteToken (AudioPreviewRoute::none, 0);
            auto token = routeToken_.load (std::memory_order_acquire);
            while (audioPreviewRouteFromToken (token) == route)
            {
                if (routeToken_.compare_exchange_weak (
                        token, none, std::memory_order_acq_rel,
                        std::memory_order_acquire))
                    break;
            }
        }

        /** Releases one exact token: a stale owner cannot release a newer
            route that replaced it. */
        void releaseRouteTokenIf (std::uint64_t expectedToken)
        {
            juce::ScopedLock lock (routeLock_);
            const auto none = makeAudioPreviewRouteToken (AudioPreviewRoute::none, 0);
            auto token = routeToken_.load (std::memory_order_acquire);
            while (token == expectedToken)
            {
                if (routeToken_.compare_exchange_weak (
                        token, none, std::memory_order_acq_rel,
                        std::memory_order_acquire))
                    break;
            }
        }

        //----------------------------------------------------------------------
        // The host lifecycle boundary. The shell holds its own lifecycle lock
        // across begin..end; the epoch is odd while the boundary is active.
        //----------------------------------------------------------------------
        std::uint64_t captureEpoch() const noexcept
        {
            return lifecycleEpoch_.load (std::memory_order_acquire);
        }

        bool claimIsCurrent (std::uint64_t epoch) const noexcept
        {
            return ! lifecycleCancelling_.load (std::memory_order_acquire)
                && (epoch & 1u) == 0
                && epoch == lifecycleEpoch_.load (std::memory_order_acquire);
        }

        /** Opens the boundary: odd epoch, no route, no ordinary record. The
            caller captures the extraction generation after this returns;
            claims are refused until endLifecycle(). */
        void beginLifecycle()
        {
            lifecycleCancelling_.store (true, std::memory_order_release);
            juce::ScopedLock lock (routeLock_);
            lifecycleEpoch_.fetch_add (1, std::memory_order_acq_rel);
            clearOrdinaryRoutesLocked();
            routeToken_.store (makeAudioPreviewRouteToken (
                AudioPreviewRoute::none, 0), std::memory_order_release);
        }

        void endLifecycle()
        {
            juce::ScopedLock lock (routeLock_);
            lifecycleEpoch_.fetch_add (1, std::memory_order_acq_rel);
            lifecycleCancelling_.store (false, std::memory_order_release);
        }

        //----------------------------------------------------------------------
        // The ordinary preview's claims. `cancelExtraction` is the shell's
        // ending of the extraction family (the panel and the snapshot are the
        // shell's); it runs inside the route lock, exactly where the two
        // families have always been arbitrated. The transport question is the
        // shell's too: it refuses the claim before the epoch is captured.
        //----------------------------------------------------------------------
        template <typename CancelExtraction>
        bool claimScrub (std::uint64_t epoch, double timeSec, double rate,
                         int remaining, CancelExtraction&& cancelExtraction)
        {
            juce::ScopedLock lock (routeLock_);
            if (! claimIsCurrent (epoch))
                return false;

            // A scrub cancels the extraction preview instead of mixing two
            // materials.
            cancelExtraction();

            OrdinaryPreviewState state = ordinaryState_;
            ++state.generation;
            ++state.scrubTransport;
            ++state.freezeTransport;
            state.scrubActive = true;
            state.scrubPlayhead = timeSec;
            state.scrubRemaining = remaining;
            state.scrubRate = rate;
            state.freezeActive = false;
            state.freezePlayhead = 0.0;
            state.freezeStopAtMs = 0.0;
            state.transitionStartMs = 0.0;
            state.transitionEndMs = 0.0;
            publishOrdinaryStateLocked (state);

            // The token is published last. Its generation identifies exactly
            // the request above, and an acquire load makes every field
            // visible.
            setRouteLocked (AudioPreviewRoute::scrub, state.generation);
            return true;
        }

        template <typename CancelExtraction>
        bool claimFreeze (std::uint64_t epoch, double timeSec, double crossMs,
                          int remaining, CancelExtraction&& cancelExtraction)
        {
            juce::ScopedLock lock (routeLock_);
            if (! claimIsCurrent (epoch))
                return false;

            // The freeze route replaces the extraction route; the two never
            // sound together.
            cancelExtraction();

            OrdinaryPreviewState state = ordinaryState_;
            ++state.generation;
            ++state.scrubTransport;
            ++state.freezeTransport;
            ++state.freezePhase;
            state.scrubActive = true;
            state.scrubPlayhead = timeSec;
            state.scrubRemaining = remaining;
            state.scrubRate = 1.0;
            state.freezeActive = true;
            state.freezePlayhead = timeSec;
            state.freezeStopAtMs = 0.0;
            const auto nowMs = juce::Time::getMillisecondCounterHiRes();
            state.transitionStartMs = nowMs;
            state.transitionEndMs = nowMs + crossMs;
            publishOrdinaryStateLocked (state);

            // The phase handoff and the playhead reset are consumed by the
            // audio thread when it sees this generation. Publish the request
            // before the route token, never after it.
            setRouteLocked (AudioPreviewRoute::freeze, state.generation);
            return true;
        }

        /** A freeze tail: a new record generation of the same freeze. The
            audio thread keeps its held voice and only adopts the deadline. */
        void updateFreezeStop (double stopAtMs)
        {
            juce::ScopedLock lock (routeLock_);
            const auto token = routeToken_.load (std::memory_order_acquire);
            if (audioPreviewRouteFromToken (token) != AudioPreviewRoute::freeze)
                return;

            if (ordinaryState_.generation != audioPreviewGenerationFromToken (token)
                || ! ordinaryState_.freezeActive)
                return;

            OrdinaryPreviewState state = ordinaryState_;
            ++state.generation;
            state.freezeStopAtMs = stopAtMs;
            publishOrdinaryStateLocked (state);
            setRouteLocked (AudioPreviewRoute::freeze, state.generation);
        }

        /** Ends the freeze only while the freeze still owns the route. */
        void cancelFreeze()
        {
            juce::ScopedLock lock (routeLock_);
            const auto token = routeToken_.load (std::memory_order_acquire);
            if (audioPreviewRouteFromToken (token) != AudioPreviewRoute::freeze)
                return;

            OrdinaryPreviewState state = ordinaryState_;
            ++state.generation;
            ++state.scrubTransport;
            ++state.freezeTransport;
            state.scrubActive = false;
            state.scrubRemaining = 0;
            state.freezeActive = false;
            state.freezeStopAtMs = 0.0;
            state.transitionStartMs = 0.0;
            state.transitionEndMs = 0.0;
            publishOrdinaryStateLocked (state);

            // Release this exact freeze token. A stale cancel cannot steal a
            // scrub or extraction route that was claimed after this freeze
            // began.
            releaseRouteTokenIfLocked (token);
        }

        /** Ends the ordinary family and releases its token if it owns one.
            The extraction route is never stolen. */
        void cancelOrdinary()
        {
            juce::ScopedLock lock (routeLock_);
            const auto token = routeToken_.load (std::memory_order_acquire);
            const auto currentRoute = audioPreviewRouteFromToken (token);

            OrdinaryPreviewState state = ordinaryState_;
            ++state.generation;
            ++state.scrubTransport;
            ++state.freezeTransport;
            state.scrubActive = false;
            state.scrubPlayhead = 0.0;
            state.scrubRemaining = 0;
            state.scrubRate = 1.0;
            state.freezeActive = false;
            state.freezePlayhead = 0.0;
            state.freezeStopAtMs = 0.0;
            state.transitionStartMs = 0.0;
            state.transitionEndMs = 0.0;
            publishOrdinaryStateLocked (state);

            if (currentRoute == AudioPreviewRoute::scrub
                || currentRoute == AudioPreviewRoute::freeze)
                releaseRouteTokenIfLocked (token);
        }

        //----------------------------------------------------------------------
        // The extraction claim. The shell prepares the extraction state and
        // returns its new generation; the router clears the ordinary record
        // and takes the token before the shell publishes the snapshot.
        //----------------------------------------------------------------------
        template <typename PrepareExtraction>
        bool claimExtraction (std::uint64_t epoch, PrepareExtraction&& prepare)
        {
            juce::ScopedLock lock (routeLock_);
            if (! claimIsCurrent (epoch))
                return false;

            // The extraction route is exclusive with the ordinary routes. A
            // preview never mixes with another preview. Clear every piece of
            // ordinary route state before publishing the new owner.
            clearOrdinaryRoutesLocked();
            const auto generation = static_cast<std::uint64_t> (prepare());
            setRouteLocked (AudioPreviewRoute::sampleExtract, generation);
            return true;
        }

        //----------------------------------------------------------------------
        // The ordinary record's readers.
        //----------------------------------------------------------------------
        OrdinaryPreviewState copyOrdinaryState() const noexcept
        {
            return ordinaryState_;
        }

        std::uint64_t ordinaryGeneration() const noexcept
        {
            return ordinaryGeneration_.load (std::memory_order_acquire);
        }

        std::uint64_t scrubTransport() const noexcept
        {
            return scrubTransport_.load (std::memory_order_acquire);
        }

        /** The audio thread's take: never allocates, never frees. */
        const OrdinaryPreviewSnapshot* takeOrdinary()
        {
            return ordinarySnapshots_.take (liveOrdinarySnapshot_);
        }

        /** The audio thread saw a record whose fields did not hash to its
            tag. It is a diagnostic, not a recovery: the generation gate
            already refuses a record that is not the route's. */
        bool ordinarySnapshotIsCoherent (
            const OrdinaryPreviewSnapshot& snapshot) noexcept
        {
            if (snapshot.state.coherenceTag == coherenceTag (snapshot.state))
                return true;
            noteCoherenceFailure();
            return false;
        }

        /** Counts a record whose fields did not hash to its tag. It is a
            diagnostic, not a recovery: the generation gate already refuses
            a record that is not the route's. */
        void noteCoherenceFailure() noexcept
        {
            coherenceFailureCount_.fetch_add (1, std::memory_order_relaxed);
        }

        /** The shutdown: the reader hands its snapshot back, then the writer
            frees what the handover still owns. */
        void retireReader() { ordinarySnapshots_.retireReader (liveOrdinarySnapshot_); }
        void clear() { ordinarySnapshots_.clear(); }

        std::uint64_t coherenceFailureCount() const noexcept
        {
            return coherenceFailureCount_.load (std::memory_order_relaxed);
        }

    private:
        static std::uint64_t coherenceTag (const OrdinaryPreviewState& state) noexcept
        {
            const auto mix = [] (std::uint64_t hash, std::uint64_t value) noexcept
            {
                hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
                return hash;
            };
            const auto doubleBits = [] (double value) noexcept
            {
                std::uint64_t bits = 0;
                std::memcpy (&bits, &value, sizeof (bits));
                return bits;
            };

            std::uint64_t hash = 0xcbf29ce484222325ull;
            hash = mix (hash, state.generation);
            hash = mix (hash, state.scrubTransport);
            hash = mix (hash, state.freezeTransport);
            hash = mix (hash, state.freezePhase);
            hash = mix (hash, state.scrubActive ? 1u : 0u);
            hash = mix (hash, state.freezeActive ? 1u : 0u);
            hash = mix (hash, doubleBits (state.scrubPlayhead));
            hash = mix (hash, doubleBits (state.scrubRate));
            hash = mix (hash, doubleBits (state.freezePlayhead));
            hash = mix (hash, doubleBits (state.freezeStopAtMs));
            hash = mix (hash, doubleBits (state.transitionStartMs));
            hash = mix (hash, doubleBits (state.transitionEndMs));
            hash = mix (hash, static_cast<std::uint64_t> (
                                  static_cast<std::uint32_t> (state.scrubRemaining)));
            return hash;
        }

        void publishOrdinaryStateLocked (const OrdinaryPreviewState& state)
        {
            // Build the complete record first, then hand that immutable
            // object to the audio thread. The allocation happens on the
            // writer's side only.
            OrdinaryPreviewState published = state;
            published.coherenceTag = coherenceTag (published);
            ordinaryState_ = published;

            ordinaryGeneration_.store (published.generation,
                                       std::memory_order_release);
            scrubTransport_.store (published.scrubTransport,
                                   std::memory_order_release);
            freezeTransport_.store (published.freezeTransport,
                                    std::memory_order_release);
            freezePhase_.store (published.freezePhase,
                                std::memory_order_release);

            ordinarySnapshots_.publish (
                new OrdinaryPreviewSnapshot (published));
        }

        void clearOrdinaryRoutesLocked()
        {
            OrdinaryPreviewState state = ordinaryState_;

            ++state.generation;
            ++state.scrubTransport;
            ++state.freezeTransport;
            state.scrubActive = false;
            state.scrubPlayhead = 0.0;
            state.scrubRemaining = 0;
            state.scrubRate = 1.0;
            state.freezeActive = false;
            state.freezePlayhead = 0.0;
            state.freezeStopAtMs = 0.0;
            state.transitionStartMs = 0.0;
            state.transitionEndMs = 0.0;
            publishOrdinaryStateLocked (state);
        }

        void setRouteLocked (AudioPreviewRoute route, std::uint64_t generation)
        {
            routeToken_.store (makeAudioPreviewRouteToken (route, generation),
                               std::memory_order_release);
        }

        void releaseRouteTokenIfLocked (std::uint64_t expectedToken)
        {
            const auto none = makeAudioPreviewRouteToken (AudioPreviewRoute::none, 0);
            auto token = routeToken_.load (std::memory_order_acquire);
            while (token == expectedToken)
            {
                if (routeToken_.compare_exchange_weak (
                        token, none, std::memory_order_acq_rel,
                        std::memory_order_acquire))
                    break;
            }
        }

        // The route token and the lifecycle gate.
        std::atomic<std::uint64_t> routeToken_ {
            makeAudioPreviewRouteToken (AudioPreviewRoute::none, 0) };
        std::atomic<std::uint64_t> lifecycleEpoch_ { 0 };
        std::atomic<bool> lifecycleCancelling_ { false };

        // The ordinary record. The shell's message thread writes the source
        // state; the audio thread only ever takes the published snapshots.
        OrdinaryPreviewState ordinaryState_;
        std::atomic<std::uint64_t> ordinaryGeneration_ { 0 };
        std::atomic<std::uint64_t> scrubTransport_ { 0 };
        std::atomic<std::uint64_t> freezeTransport_ { 0 };
        std::atomic<std::uint64_t> freezePhase_ { 0 };
        std::atomic<std::uint64_t> coherenceFailureCount_ { 0 };
        SnapshotHandover<OrdinaryPreviewSnapshot> ordinarySnapshots_;
        OrdinaryPreviewSnapshot* liveOrdinarySnapshot_ = nullptr; // audio thread

        juce::CriticalSection routeLock_;
    };
}
