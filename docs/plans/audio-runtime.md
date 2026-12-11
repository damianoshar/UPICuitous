# The audio runtime

The architecture note for R6.4. It describes the boundary R6.4 introduced - the
audio runtime's lifecycle - as it is after that phase, not as it is meant to be
at the end of the refactoring.

> **R6.4 gave the audio runtime's lifecycle one owner.** The shell still owns
> the engine preparation and the callback body; what moved is the *admission* -
> the preparation request/publication generations and the deferred-work gate -
> out of four members and five functions, into one runtime.

## The boundary

```
Source/AudioRuntime.h            the generations and the gate
         ^
         |  the lifecycle: requestPreparation(), invalidatePreparation(),
         |  publishPreparation(), audioIsPrepared(),
         |  gate() / gateIsAlive() / closeGate()
         |
Source/MainComponent.h,          the shell: the engine preparation and its
Source/MainComponentAudio.cpp,   lock, the host-thread deferral through JUCE's
Source/MainComponentLayout.cpp   message queue, the callback body, the preview
                                 lifecycle boundary
```

The review's R024 ("Extract AudioRuntime") is the fourth of R6's four steps:
the machine, then the snapshot publisher, then the preview router, then the
audio runtime. R021 ("Extract AudioLifecycle") and R022 ("Extract
AudioCallbackGate") are folded into this step rather than kept separate: they
are the two facts R6.1's record named as still living in the shell.

The runtime is a **leaf**. Unlike the publisher and the router, it speaks no
model vocabulary and carries no JUCE: only `<atomic>`, `<cstdint>`, `<memory>`
and `<mutex>`. It is not yet one of the gate's JUCE-free groups - the gate's
five groups are the same five as before this phase, and adding this header to
the checker's list is R8's business. The suite pins the header instead.

## The generations

A preparation is a number, not a boolean. There are two counters:

```
requestedGeneration_   the host's newest request
publishedGeneration_   the generation the message thread has applied
```

The host thread calls `requestPreparation()` and gets its generation. It may
also call `invalidatePreparation()` (a device release), which moves the
request without publishing. The message thread applies the request and calls
`publishPreparation (generation)`. The audio thread reads one function:

```cpp
bool audioIsPrepared() const noexcept
{
    const auto requested = requestedGeneration_.load (std::memory_order_acquire);
    return requested != 0
        && requested == publishedGeneration_.load (std::memory_order_acquire);
}
```

Zero means "no preparation has ever been requested". It is never current and
never prepared, so a fresh shell is silent.

| Event | requested | published | Callback |
|---|---|---|---|
| fresh component | 0 | 0 | silent |
| host prepare on the message thread | 1 | 1 | renders |
| device release | 2 | 1 | silent |
| the next prepare | 3 | 3 | renders |
| two off-thread prepares | 2 | 0 | silent until applied |
| an apply a newer request overtook | newest | unchanged | silent |

The table's last row is the contract that matters. A stale apply is refused
three times: at the preview lifecycle boundary, before the engine lock, and at
publication. The publication check is the last line of defence: a preparation
that was overtaken while it ran must not publish over the newer request.

## The callback's admission

The callback's admission order is unchanged by the move:

1. the callback scope (the render diagnostic);
2. a try-lock on the engine preparation lock - never a blocking lock on the
   audio thread;
3. `audioRuntime.audioIsPrepared()`.

If any step fails, the callback clears the output channels and returns. It
does not grow the scratch buffers and it does not take the request lock. A
prepared callback renders; an unprepared one is silent at the device's block
size and allocates nothing. A block beyond the prepared scratch is refused
with silence, not an out-of-bounds write.

## The gate

The gate is not the audio callback's state. It is the lifetime of a deferred
message-thread callback: a host release may have to cross from the host's setup
thread to the message thread, and an off-thread destructor may close the door
before any member is torn down.

```cpp
struct Gate
{
    std::mutex mutex;
    std::atomic<bool> alive { true };
    std::atomic<bool> closed { false };   // selftest observer
};
```

`postToMessageThread` captures the shared gate, locks it and checks `alive`
before touching the component. `closeGate()` takes the same lock and stores
`alive = false` and `closed = true`. The audio thread never touches the gate.

The `closed` flag is a selftest-only observer. It lives inside the gate, so the
production code carries one allocation, not two, and the test door is an
aliasing `shared_ptr` over the same object.

## The runtime

```cpp
namespace upic
{
    class AudioRuntime
    {
    public:
        // the preparation: request, invalidate, check, publish
        std::uint64_t requestPreparation();
        void invalidatePreparation();
        bool preparationIsCurrent (std::uint64_t generation) const noexcept;
        bool audioIsPrepared() const noexcept;
        void publishPreparation (std::uint64_t generation) noexcept;
        std::uint64_t requestedGeneration() const noexcept;
        std::uint64_t publishedGeneration() const noexcept;

        // the deferred-work gate
        struct Gate { std::mutex mutex; std::atomic<bool> alive, closed; };
        std::shared_ptr<Gate> gate() const;
        bool gateIsAlive() const noexcept;
        void closeGate();
    };
}
```

The request lock serialises `requestPreparation()` and
`invalidatePreparation()`, so a release that races a host prepare still leaves
the generations monotonic. The audio thread never takes it.

## What stays with the shell

- **The engine preparation.** The engine reset, the vocoder memory, the live
  rings and the scratch buffers are the shell's, under the engine preparation
  lock. The runtime owns *whether* the callback may render, not what it
  renders.
- **The host-thread deferral.** `prepareToPlay` may run on the host's setup
  thread; the apply is posted through JUCE's message queue. That is delivery,
  not state, so it stays where the message loop is.
- **The callback body.** The snapshot, the route, the transport, the
  renderers and the mailbox are still the shell's; their decomposition is
  R028.
- **The preview lifecycle boundary.** `beginLifecycle()` / `endLifecycle()`
  around the engine reset is still the shell's, captured after the runtime's
  request.

## The suite

The runtime's own suite (`Source/SelfTests/SelfTestAudioRuntime.cpp`) grew by 25 checks
at the characterization and 19 with the move, from 0 checks to 44.

The characterization wrote the facts down at the app level:

- a fresh shell has no preparation, its gate is open, and an unprepared
  callback is silent and allocates nothing;
- a message-thread preparation publishes one generation and the device's rate,
  and a prepared callback renders without allocating;
- a release moves the request, not the publication, the callback is silent at
  once, and the next preparation publishes a newer generation;
- an off-thread preparation is a pending request; two of them publish only the
  newest and its rate, so the stale apply does not install its rate; an
  off-thread release invalidates at once;
- a device release leaves the gate open and shutdown closes it;
- a block larger than the prepared size still renders, and a block beyond the
  scratch buffers is refused with silence.

The move added the owner's own walk - the request/publication/stale-publication
contract, invalidation, monotonic generations, and the gate's open/close/
idempotence - and the edge-vs-app checks that the shell's doors read the
runtime's state rather than a second copy of it, and that a preparation, a
release and the next preparation move the runtime.

**The suite has teeth.** Two perturbations of the runtime -
`audioIsPrepared()` ignoring the publication, and `publishPreparation()`
skipping the current check - make 9 and 3 of the 4,229 checks fail. It was
run: the publication was ignored, the suite was rebuilt, and nine checks
failed (owner-level and app-level); then the current check was skipped, the
suite was rebuilt, and three checks failed.

## What is not covered yet

- **The callback body is still the shell's.** The route choice, the
  transport request, the renderers and the mailbox are R028's work.
- **The engine preparation is still the shell's.** Its lock, the engine reset,
  the vocoder memory and the ring buffers are tied to the DSP, not to the
  runtime.
- **The extraction engine is still the shell's.** Its preparation, cycle and
  rendering are tied to the snapshot.
- **The header is not in the gate's JUCE-free list yet.** It could be; adding
  it is R8's business.

The boundary, the generations and the gate are recorded in §6.56 of
[`refactoring-plan.md`](refactoring-plan.md).

Gate: app selftest 4,229/4,229, the runtime's own suite 44/44, golden render
`0x6d7571bdd80e3cd9` unchanged, legacy fixture `8BF28ABA7975` unchanged, plugin
0.38.0, smoke 22/22, pluginval strictness 5 SUCCESS, boundaries 5 rules /
0 violations (88 source files).
