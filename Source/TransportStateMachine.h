#pragma once

//==============================================================================
// R6.1 (the review's R023): the transport state machine.
//
// The transport is the app's clock: Play starts it, Stop fades it out, the
// page's end stops it, and the piece being replaced stops it at once. Its
// state was one atomic integer in MainComponent, and the table that decides
// what a Play or a Stop does from each state was spread over the shell:
//
//     MainComponent::startPlayback     - the table's Play column
//     MainComponent::stopPlayback      - the table's Stop column
//     MainComponent::applyTransportGain - the two fade edges (audio thread)
//     MainComponent::prepareToPlay     - the device-restart edge
//     MainComponentAudio.cpp           - the page-end edge (five sites)
//     MainComponentPiece.cpp           - the piece-replaced edge
//
// This header is that table and nothing else: the four states, the two
// requests, the two fade edges and the three edges that are not fades. The
// shell keeps everything around it - the gain envelope (the ramp itself), the
// engine reset, the playhead, the button, the score and the mailbox - and
// asks the machine what happened.
//
// The machine is free of JUCE on purpose: a state machine is data, and the
// table can be checked without a window.
//
// Threading: the state is one atomic. The message thread owns the two
// requests and the three edges that are not fades; the audio thread owns the
// two fade edges. The fade edges are compare-exchanges, so a Play that
// cancels a fade is never overwritten by the fade's completion.
//==============================================================================

#include <atomic>

namespace upic
{
    /** The transport's four states. */
    enum class TransportState : int
    {
        stopped = 0,   // idle: nothing is rendered
        starting = 1,  // the run has begun, the fade-in is under way
        playing = 2,   // the run is at full gain
        stopping = 3   // the fade-out is under way
    };

    /** What a request did. */
    enum class TransportOutcome
    {
        ignored,   // the table says no: nothing changed
        started,   // Stopped -> Starting: a fresh run
        resumed,   // Stopping -> Playing: the fade is cancelled
        fading,    // Starting/Playing -> Stopping: the fade begins
        idle       // Stop while Stopped: no transition
    };

    /** The transport's state machine: the four states and the table. */
    class TransportStateMachine
    {
    public:
        //-------------------------------------------------------------------------
        // The state and the three questions the rest of the code asks of it.
        //-------------------------------------------------------------------------

        /** The state now. */
        TransportState state() const noexcept
        {
            return (TransportState) state_.load (std::memory_order_relaxed);
        }

        /** The audio thread is rendering: Playing, or a fade in progress. */
        bool active() const noexcept
        {
            return state() != TransportState::stopped;
        }

        /** A stop is pending: the fade-out is under way. */
        bool stopping() const noexcept
        {
            return state() == TransportState::stopping;
        }

        //-------------------------------------------------------------------------
        // The message thread's two requests.
        //-------------------------------------------------------------------------

        /** The Play request.

            The table: Play while Starting or Playing is a no-op; Play while
            Stopping cancels the fade (the same gain envelope ramps back up
            from wherever the fade reached); Play while Stopped is a fresh
            run.

            `prepare` runs before the state changes, and it is told what the
            request does. The shell's side effects have to be in place before
            the audio thread can see the new state: the preview routes are
            cancelled, the playhead is rewound and the voices are re-anchored
            before the transport starts, or the audio thread could render a
            block of the old run under the new state (at the end of a page,
            that would end the page again). */
        template <typename Prepare>
        TransportOutcome play (Prepare&& prepare)
        {
            switch (state())
            {
                case TransportState::starting:
                case TransportState::playing:
                    return TransportOutcome::ignored;

                case TransportState::stopping:
                    prepare (TransportOutcome::resumed);
                    state_.store ((int) TransportState::playing,
                                  std::memory_order_relaxed);
                    return TransportOutcome::resumed;

                case TransportState::stopped:
                    prepare (TransportOutcome::started);
                    state_.store ((int) TransportState::starting,
                                  std::memory_order_relaxed);
                    return TransportOutcome::started;
            }
            return TransportOutcome::ignored;
        }

        /** The Stop request.

            The table: Stop while Starting or Playing begins the fade-out;
            Stop while Stopped does nothing (only the stop the audio thread
            posts knows where the run landed); Stop while Stopping is a no-op
            (the fade is already running). */
        TransportOutcome stop() noexcept
        {
            switch (state())
            {
                case TransportState::starting:
                case TransportState::playing:
                    state_.store ((int) TransportState::stopping,
                                  std::memory_order_relaxed);
                    return TransportOutcome::fading;

                case TransportState::stopped:
                    return TransportOutcome::idle;

                case TransportState::stopping:
                    return TransportOutcome::ignored;
            }
            return TransportOutcome::ignored;
        }

        //-------------------------------------------------------------------------
        // The audio thread's two edges: the fades.
        //-------------------------------------------------------------------------

        /** The fade-in reached full gain: Starting -> Playing.

            The compare-exchange is the race fix: a Play that cancelled the
            stop has already stored Playing, and the fade's completion must
            neither overwrite that nor reset the voices. Returns true when
            this call made the edge. */
        bool startCompleted() noexcept
        {
            int expected = (int) TransportState::starting;
            return state_.compare_exchange_strong (expected,
                                                   (int) TransportState::playing,
                                                   std::memory_order_relaxed);
        }

        /** The fade-out reached silence: Stopping -> Stopped.

            Returns true when this call made the edge - the caller resets the
            voices and posts the stop only then. */
        bool stopCompleted() noexcept
        {
            int expected = (int) TransportState::stopping;
            return state_.compare_exchange_strong (expected,
                                                   (int) TransportState::stopped,
                                                   std::memory_order_relaxed);
        }

        //-------------------------------------------------------------------------
        // The three edges that are not fades.
        //-------------------------------------------------------------------------

        /** A device (or host) restart.

            A restart is not a transport edge: the state the user asked for
            stays, but a fade in progress is over - its audio context is
            gone. Starting settles to Playing and Stopping to Stopped; the
            steady states stay. Returns the settled state. */
        TransportState prepare() noexcept
        {
            auto s = state();
            if (s == TransportState::starting) s = TransportState::playing;
            else if (s == TransportState::stopping) s = TransportState::stopped;
            state_.store ((int) s, std::memory_order_relaxed);
            return s;
        }

        /** The run ended: the page ran out, or there is no page to run.

            The stop is immediate - the run is over, and there is nothing left
            to fade. */
        void runEnded() noexcept
        {
            state_.store ((int) TransportState::stopped, std::memory_order_relaxed);
        }

        /** The piece was replaced: the transport stops at once.

            The old run's voices belong to the old piece, so the stop cannot
            wait for a fade. */
        void reset() noexcept
        {
            state_.store ((int) TransportState::stopped, std::memory_order_relaxed);
        }

    private:
        std::atomic<int> state_ { (int) TransportState::stopped };
    };
}
