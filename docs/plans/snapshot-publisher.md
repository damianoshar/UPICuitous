# The snapshot publication

The architecture note for R6.2. It describes the boundary R6.2 introduced - the
snapshot publication - as it is after that phase, not as it is meant to be at
the end of the refactoring.

> **R6.2 gave the snapshot publication one owner.** The shell still builds the
> model, still decides what the snapshot contains and still hands it over; what
> moved is the *route* - out of five places in the shell, into one publisher
> that holds the handover, the policy and the count.

## The boundary

```
Source/SnapshotPublisher.h    the handover, the policy and the count
         ^
         |  the publication: publish(), shouldPublish(), take()
         |
Source/MainComponent.h,          the shell: the model's content (the pages,
Source/MainComponentAudio.cpp    the compiled LUTs, the resolved groups, the
Source/MainComponentLayout.cpp   extraction preview) and the snapshot's build
```

The review's R026 ("Extract SnapshotPublisher") is the second of R6's four
steps: the machine, then the snapshot publisher, then the preview router, then
the audio runtime.

The publisher is a **door, not a leaf**. It speaks the model's snapshot type,
so it carries JUCE with it. It is *not* one of the gate's JUCE-free groups -
the gate's five groups are the same five as before this phase, and adding this
header to the checker's list is R8's business. The suite pins the header
instead.

## The route

The model reaches the audio thread through a snapshot. The message thread
builds an immutable `ModelSnapshot` and publishes it; the audio thread renders
from the snapshot it last took and never locks.

The publisher owns three things:

| What | Before | After |
|---|---|---|
| the handover | `SnapshotHandover<ModelSnapshot> snapshots` in the shell | `SnapshotPublisher::handover_` |
| the reader's live pointer | `ModelSnapshot* liveSnapshot` in the shell | `SnapshotPublisher::liveSnapshot_` |
| the policy's epoch | `uint64_t lastPublishedEpoch` in the shell | `SnapshotPublisher::lastEpoch_` |
| the policy's clock | `uint64_t lastModelPublishMs` in the shell | `SnapshotPublisher::lastPublishedMs_` |
| the count | `std::atomic<int> snapshotPublishCount` in the shell | `SnapshotPublisher::publishCount_` |

Before the move the handover and the reader's pointer sat next to each other,
and the policy's two facts and the count sat ninety lines further down, at the
other end of the class. They are one fact now.

## The policy

The status timer asks the publisher whether the model is due, and the publisher
answers with one of two signals:

- **the epoch moved.** The epoch moves with every change to the model, so a
  drag is published while it is drawn - the sound follows the cursor.
- **the 2 s safety net.** A change path that forgets to mark itself would be
  silent forever; the safety net is heard at last within 2 s.

The safety net's clock starts at the publication, so it is "2 s since the last
publication", not "2 s since the last change".

## The publisher

```cpp
namespace upic
{
    class SnapshotPublisher
    {
    public:
        static constexpr std::uint64_t kSafetyNetMs = 2000;

        // the writer: the message thread
        void publish (ModelSnapshot* snapshot, std::uint64_t epoch,
                      std::uint64_t nowMs);
        bool shouldPublish (std::uint64_t epoch, std::uint64_t nowMs) const;
        int publishCount() const;
        std::uint64_t lastEpoch() const;
        std::uint64_t lastPublishedMs() const;

        // the reader: the audio thread
        ModelSnapshot* take();
        void retireReader();
        void clear();

    private:
        SnapshotHandover<ModelSnapshot> handover_;
        ModelSnapshot* liveSnapshot_ = nullptr;   // audio thread only
        std::uint64_t lastEpoch_ = 0;             // message thread
        std::uint64_t lastPublishedMs_ = 0;       // message thread
        std::atomic<int> publishCount_ { 0 };
    };
}
```

`publish()` takes the epoch and the clock as its own arguments: they are the
publication's facts, and the publisher is what keeps them together with the
handover they guard. The shell cannot publish a snapshot without saying which
model it was built from.

## The handover's contract

The publisher does not change the handover's rules - they are
`SnapshotHandover`'s, and they are the reason the audio thread never locks:

- one writer (the message thread), one reader (the audio thread);
- `publish()` hands the snapshot over with one atomic exchange and keeps
  ownership; a snapshot the reader never took is freed by the writer at once,
  so a stopped audio thread cannot leak snapshots;
- `take()` swaps the pending snapshot in and returns the live one; it never
  allocates and never frees - it only drops its reference to the snapshot it
  replaces;
- the writer frees a snapshot once the reader is done with it, so every
  deletion happens on the message thread;
- at the shutdown, the reader hands its snapshot back (`retireReader()`) and
  the writer drops what the handover still owns (`clear()`).

The suite pins this contract with a *witness*: a snapshot that counts its own
destructions. The reader's path neither allocates nor frees, and the writer
frees exactly what the reader retired.

## What stays with the shell

- **The snapshot's content.** The pages, the waveforms, the envelopes, the
  channels, the resolved mixer, the compiled LUTs, the resolved groups and the
  extraction preview are built by `MainComponent::publishModelSnapshot()` and
  handed over finished. The publisher owns the route, not the parcel.
- **The immutable snapshot itself.** `ModelSnapshot` and `SnapshotBase` stay in
  `Source/ModelSnapshot.h`: the snapshot is the *model's* view of the piece,
  and the handover is the *contract* the two threads share.
- **When a publication happens.** The load that publishes at once, the capture
  that publishes at once, the 30 Hz status timer and the drag are all the
  shell's decisions. The publisher answers "is the model due?"; it does not
  decide when to ask.
- **The ordinary preview.** The preview route's own handover
  (`ordinaryPreviewSnapshots`) and the extraction preview's generation are still
  the shell's - the routes are the preview router's business (R6.3).

## The suite

The publisher's own suite (`Source/SelfTests/SelfTestSnapshotPublisher.cpp`) grew by 20
checks at the characterization and 25 with the move, from 0 checks to 45.

The characterization wrote the publication's facts down at the level the owner
would own them:

- the handover - the reader takes the newest snapshot, keeps the last one when
  nothing new came, and the writer (never the reader) frees what the reader
  retired;
- the policy - the epoch signal and the 2 s safety net;
- the count - every publication is counted, and a load publishes at once rather
  than waiting for the timer;
- the real-time invariant - the reader's path never allocates and never frees.

The move added the checks that pin the owner against the app: the publisher's
own policy walked on its own (quiet, the epoch, the safety net's 2 s), the
publisher's own handover and shutdown, and the app walked through the same
policy (the shell's count is the publisher's count; the app's tick follows the
publisher's answer; a change publishes what the publisher says is due).

**The suite has teeth.** Two perturbations of the publisher - the policy losing
the epoch signal (only the 2 s safety net speaks), and the shell publishing
unconditionally instead of asking the publisher - make 6 and 4 of the 4,122
checks fail. It was run: the publisher was perturbed, the suite was rebuilt, and
six checks failed; then the shell was perturbed, the suite was rebuilt, and
four checks failed.

## What is not covered yet

- **The preview routes were still the shell's at this phase.** The ordinary
  preview's own handover, the extraction preview's generation and the route
  choice per block were three separate owners; R6.3 gave them
  `Source/PreviewRouter.h`.
- **The callback's orchestration is still the shell's.** The route choice, the
  transport request and the mailbox are R028's work. R6.4 gave the runtime's
  lifecycle - the preparation generations and the deferred-work gate - its own
  owner.
- **There is no publication id.** The epoch says which model the snapshot was
  built from, and the snapshot carries the revision and the page epoch, but the
  publisher does not number its publications: a reader cannot ask "is this the
  third publication?" - only "is this the newest?".
