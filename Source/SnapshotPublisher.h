#pragma once

//==============================================================================
// R6.2 (the review's R026): the snapshot publication.
//
// The model reaches the audio thread through a snapshot: the message thread
// builds an immutable ModelSnapshot and publishes it; the audio thread
// renders from the snapshot it last took and never locks. The publication
// lived in the shell:
//
//     MainComponent::publishModelSnapshot - the handover
//     MainComponent::timerCallback        - when a snapshot goes out
//     MainComponentAudio.cpp              - the reader's take
//     MainComponentLayout.cpp             - the reader's retirement
//
// This header is that publication: the handover, the policy and the count.
// The shell keeps the snapshot's *content* - the model, the compiled LUTs,
// the resolved groups and the extraction preview - and hands the finished
// snapshot over.
//
// The policy: the status timer publishes when the model's epoch moved (a
// drag is heard while it is drawn), and every 2 s as a safety net for a
// change path that forgets to mark itself.
//
// The handover: one writer (the message thread), one reader (the audio
// thread). The reader takes the newest snapshot and drops its reference to
// the one it replaces; the writer frees what the reader has retired. The
// reader never allocates and never frees.
//
// The header speaks the model's snapshot type, so it carries JUCE with it -
// it is a door, not a leaf.
//==============================================================================

#include "ModelSnapshot.h"

#include <atomic>
#include <cstdint>

namespace upic
{
    /** The snapshot publication: the handover, the policy and the count. */
    class SnapshotPublisher
    {
    public:
        /** The safety net: a publication every 2 s, even when the model's
            epoch did not move. */
        static constexpr std::uint64_t kSafetyNetMs = 2000;

        //-------------------------------------------------------------------------
        // The writer: the message thread.
        //-------------------------------------------------------------------------

        /** Publishes a snapshot and takes ownership of it.

            The epoch and the clock are the publication's own facts: the epoch
            says which model the snapshot was built from, and the clock starts
            the safety net's 2 s. */
        void publish (ModelSnapshot* snapshot, std::uint64_t epoch,
                      std::uint64_t nowMs)
        {
            // L2: the snapshot carries the epoch it was built from, so the
            // audio thread's "the model moved" answer is tied to the
            // handover that delivered it.
            snapshot->epoch = epoch;
            handover_.publish (snapshot);
            lastEpoch_ = epoch;
            lastPublishedMs_ = nowMs;
            publishCount_.fetch_add (1, std::memory_order_relaxed);
        }

        /** Whether the policy says the model should go out now.

            The epoch is the signal: it moves with every change, so a drag is
            published while it is drawn. The safety net is the backstop: a
            change path that forgets to mark itself would be silent forever,
            and it is heard at last within 2 s. */
        bool shouldPublish (std::uint64_t epoch, std::uint64_t nowMs) const
        {
            return epoch != lastEpoch_
                || (nowMs - lastPublishedMs_) >= kSafetyNetMs;
        }

        /** How many snapshots have been published. */
        int publishCount() const
        {
            return publishCount_.load (std::memory_order_relaxed);
        }

        /** The epoch of the last publication. */
        std::uint64_t lastEpoch() const { return lastEpoch_; }

        /** The clock of the last publication - the safety net's start. */
        std::uint64_t lastPublishedMs() const { return lastPublishedMs_; }

        //-------------------------------------------------------------------------
        // The reader: the audio thread.
        //-------------------------------------------------------------------------

        /** Takes the newest snapshot. Never allocates, never frees. */
        ModelSnapshot* take()
        {
            return handover_.take (liveSnapshot_);
        }

        /** Hands the live snapshot back (the shutdown). */
        void retireReader()
        {
            handover_.retireReader (liveSnapshot_);
        }

        /** Drops what the handover still owns (the shutdown). */
        void clear() { handover_.clear(); }

    private:
        SnapshotHandover<ModelSnapshot> handover_;
        ModelSnapshot* liveSnapshot_ = nullptr;   // audio thread only
        std::uint64_t lastEpoch_ = 0;             // message thread
        std::uint64_t lastPublishedMs_ = 0;       // message thread
        std::atomic<int> publishCount_ { 0 };
    };
}
