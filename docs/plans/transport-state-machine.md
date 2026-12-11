# The transport's state machine

The architecture note for R6.1. It describes the boundary R6.1 introduced - the
transport's state machine - as it is after that phase, not as it is meant to be
at the end of the refactoring.

> **R6.1 gave the transport's state one owner.** The shell still asks for a
> Play and a Stop, still fades the score and still moves the playhead; what
> moved is the *table* - out of six places in the shell, into one machine that
> holds the one atomic and says what a request does.

## The boundary

```
Source/TransportStateMachine.h   the four states, the two requests and the
                                 five edges; one atomic
         ^
         |  the machine's state and its outcomes
         |
Source/MainComponent.h,          the shell: the gain envelope, the engine
Source/MainComponentAudio.cpp    reset, the playhead, the button, the score
Source/MainComponentPiece.cpp    and the mailbox
```

The review's R023 ("Extract TransportStateMachine") is the first of R6's four
steps: the machine, then the snapshot publisher, then the preview router, then
the audio runtime. The review's table puts the *audio session guards* under this
owner; those are the table below.

The machine is free of JUCE on purpose: a state machine is data, and the table
can be checked without a window. It is **not** one of the gate's JUCE-free
groups - the gate's five groups are the same five as before this phase, and
adding this header to the checker's list is R8's business. The suite pins the
header instead.

## The table

The two requests, from each of the four states:

| From      | Play                                  | Stop                            |
|-----------|---------------------------------------|---------------------------------|
| Stopped   | **Starting** - a fresh run            | **Stopped** - nothing happens   |
| Starting  | **Starting** - a no-op                | **Stopping** - the fade begins  |
| Playing   | **Playing** - a no-op                 | **Stopping** - the fade begins  |
| Stopping  | **Playing** - the fade is cancelled   | **Stopping** - a no-op          |

Two rules ride on the table:

- **A Play while the fade is running cancels the fade, not the run.** The gain
  envelope ramps back up from wherever the fade reached; the voices are not
  reset and the playhead is not moved. The old code cleared a flag and forced
  the next block to full gain - a step at the block boundary.
- **A restart is its own command.** Play while Starting or Playing does
  nothing at all. The old code reset the engine there, which cut every voice
  and re-anchored it mid-phrase - the reported "Start/Stop" bug.

The five edges that are not requests:

| Edge | From | To | Who |
|---|---|---|---|
| the start fade's completion | Starting | Playing | the audio thread |
| the stop fade's completion | Stopping | Stopped | the audio thread |
| a device (or host) restart | Starting / Stopping | Playing / Stopped | the message thread |
| the run ended (the page ran out) | any | Stopped | the audio thread |
| the piece was replaced | any | Stopped | the message thread |

The two fade edges are compare-exchanges. That is the race fix: a Play that
cancelled a stop has already stored Playing, and the fade's completion must
neither overwrite that nor reset the voices. The completion reports whether it
made the edge - the engine is reset and the stop is posted only when it did.

A device restart is **not** a transport edge: the state the user asked for
stays, but a fade in progress is over - its audio context is gone. Starting
settles to Playing and Stopping to Stopped; the steady states stay.

## The machine

```cpp
namespace upic
{
    enum class TransportState : int
    {
        stopped = 0, starting = 1, playing = 2, stopping = 3
    };

    enum class TransportOutcome
    {
        ignored,   // the table says no: nothing changed
        started,   // Stopped -> Starting: a fresh run
        resumed,   // Stopping -> Playing: the fade is cancelled
        fading,    // Starting/Playing -> Stopping: the fade begins
        idle       // Stop while Stopped: no transition
    };

    class TransportStateMachine
    {
    public:
        TransportState state() const noexcept;
        bool active() const noexcept;     // Playing, or a fade in progress
        bool stopping() const noexcept;   // the fade-out is under way

        template <typename Prepare>
        TransportOutcome play (Prepare&& prepare);   // the message thread

        TransportOutcome stop() noexcept;             // the message thread

        bool startCompleted() noexcept;               // the audio thread
        bool stopCompleted() noexcept;                // the audio thread

        TransportState prepare() noexcept;            // a device restart
        void runEnded() noexcept;                     // the page ran out
        void reset() noexcept;                        // the piece was replaced

    private:
        std::atomic<int> state_ { (int) TransportState::stopped };
    };
}
```

`play()` takes a preparation callback, and that is the one subtlety of the
API. The shell's side effects have to be in place **before** the audio thread
can see the new state: the preview routes are cancelled, the playhead is
rewound and the voices are re-anchored before the transport starts, or the
audio thread could render a block of the old run under the new state - at the
end of a page, that would end the page again. The callback runs first and is
told what the request does, so the shell knows whether this is a fresh run
(rewind and re-anchor) or a cancelled fade (neither).

## What stays with the shell

- **The gain envelope.** The ramp itself - `transportGain`, the ramp's from,
  to, position and length, and the 30 ms fade (`kStopFadeSec`) - is still the
  shell's. The machine knows when a fade begins and when it ends; it does not
  know what a fade sounds like.
- **The engine reset.** The voice reset on a fresh start and the one after the
  stop fade completes are the shell's work; the machine only says which edge
  happened.
- **The playhead.** The rewind at the end of a page, the direction-aware seek
  and the sync that the audio thread's stop message carries back are the
  shell's.
- **The button, the score and the mailbox.** `playBtn`'s text, `score`'s
  playing flag and the preallocated mailbox that carries the audio thread's
  stop to the message thread are the shell's.
- **The preview routes.** Play cancels them, but they are the preview router's
  business (R6.3).

## The suite

The transport's own suite (`Source/SelfTests/SelfTestTransportMachine.cpp`) grew by 41
checks at the characterization and 27 with the move, from 0 checks to 68.

The characterization wrote the machine's facts down at the level the machine
will own them:

- the four states and the three questions the rest of the code asks of them -
  is the state this one, is the transport active, is a stop pending;
- the two fades' lengths - the 30 ms ramp completes on the third 512-sample
  block at 44.1 kHz and on the first at 8 kHz;
- the device-restart edge, the run-ended edge and the piece-replaced edge;
- the idle Stop, which is a no-op for the state *and* for the message playhead
  (only the stop the audio thread posts knows where the run landed).

The move added the checks that pin the machine against the app: the machine's
own table walked on its own (eight cells: every state, every request, the state
it must leave behind and the outcome it must report), the app walked through
the same table (the shell's state is the machine's state, cell by cell), and
the machine's five edges - including the race fix, where the cancelled fade's
late completion must not stop the transport.

**The suite has teeth.** Two perturbations of the machine - Play from Stopping
storing `Starting` instead of `Playing`, and a preparation settling `Starting`
to `Stopped` instead of `Playing` - make 11 of the 4,077 checks fail: R0's
table, the F1 fade check, the characterization's cancel and preparation
checks, the machine's table and edge checks, and the app's walk. It was run:
the machine was perturbed, the suite was rebuilt, and eleven checks failed.

## What is not covered yet

- **The gain envelope is still the shell's.** The machine knows the four
  states and the two fades' *edges*; the ramp, its length and the envelope's
  continuity are the shell's. Moving them is a later step of R6, if it is
  wanted at all: the envelope is an audio-thread concern, and the audio
  thread's work is the last of R6's four.
- **The sequence transport is a different transport.** The performance
  sequence has its own clock and its own words (`Source/SequenceTransport.h`),
  and the two have never shared a state.
- **There is no session id.** The review asks for the stale-event rejection to
  be explicit ("stopping one playback session must never accidentally stop a
  subsequent session"). The machine's compare-exchanges already reject the
  stale *fade* completion, but a session number is not there yet: the machine
  is one run at a time.
- **The audio thread's preparation is still the shell's.** The preparation
  state (the review's `AudioLifecycle`) and the callback gate (its
  `AudioCallbackGate`) are separate owners, and R6 has not reached them.
