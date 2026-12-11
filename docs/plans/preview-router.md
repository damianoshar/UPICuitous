# The preview routes

The architecture note for R6.3. It describes the boundary R6.3 introduced - the
preview routes - as it is after that phase, not as it is meant to be at the end
of the refactoring.

> **R6.3 gave the preview routes one owner.** The shell still decides *when* a
> source claims - the gesture, the transport question, the extraction panel -
> and still owns the material; what moved is the *arbitration* - the token, the
> ordinary record, its handover and the table, out of five functions and three
> files, into one router.

## The boundary

```
Source/PreviewRouter.h          the token, the ordinary record and the table
         ^
         |  the routes: claimScrub(), claimFreeze(), updateFreezeStop(),
         |  cancelFreeze(), cancelOrdinary(), claimExtraction(),
         |  beginLifecycle(), endLifecycle()
         |
Source/MainComponent.h,         the shell: when a gesture claims, the
Source/MainComponentAudio.cpp,  transport question, the extraction panel and
Source/MainComponentSampleExtract.cpp  snapshot, the audio thread's consumption
```

The review's R025 ("Extract PreviewRouter") is the third of R6's four steps:
the machine, then the snapshot publisher, then the preview router, then the
audio runtime.

The router is a **door, not a leaf**. It speaks the model's snapshot vocabulary
and carries JUCE with it. It is *not* one of the gate's JUCE-free groups - the
gate's five groups are the same five as before this phase, and adding this
header to the checker's list is R8's business. The suite pins the header
instead.

## The token

One atomic arbitrates the three preview sources. Its low two bits name the
route and its upper bits carry that route's generation:

```
generation (62 bits)                     route (2 bits)
[ ...................................... ][ 00 none ]
                                          [ 01 scrub ]
                                          [ 10 freeze ]
                                          [ 11 extraction ]
```

The generation is not decoration. The ordinary routes carry the ordinary
record's generation; the extraction route carries the extraction snapshot's
generation. The audio thread reads the token once per block and refuses a
record or a snapshot whose generation is not the token's, so an old audio block
can never render a newer request, and a newer block can never render an older
one. The token is published **last**: the record or the snapshot is visible
before the token that names it.

The helpers (`makeAudioPreviewRouteToken`, `audioPreviewRouteFromToken`,
`audioPreviewGenerationFromToken`) stay at global scope. They were the app's
existing vocabulary before the move, and every caller is in the shell's own
files.

## The table

One block renders from one route:

| Current owner | Request | What happens |
|---|---|---|
| none | scrub | the scrub owns the route |
| scrub | scrub | a new scrub generation replaces it |
| freeze | scrub | the scrub interrupts the freeze and clears its tail |
| none/scrub | freeze | the freeze owns the route; the scrub side stays live only for the crossfade window |
| freeze | freeze tail | a new generation of the same freeze: the transport and the window stay |
| freeze | freeze cancel | the route ends |
| ordinary | ordinary cancel | only the ordinary record ends; the extraction route is never stolen |
| ordinary | extraction claim | the ordinary record is cleared and the extraction generation owns it |
| extraction | ordinary claim | the shell cancels the extraction preview (it owns the panel and the snapshot), then the claim proceeds |
| any | transport start | every route ends (the shell) |
| any | page change | the route stays; the preview is retargeted to the page shown |
| any | device prepare/release | every route ends; claims captured inside the boundary are refused |
| any | shutdown | the callback gate closes and the reader's snapshots are retired |

Two of the rows are the shell's, not the router's: the transport question (a
running transport refuses an ordinary claim before the epoch is captured) and
the extraction panel. The router calls the shell's cancellation callback
*inside* its lock, so the two families are arbitrated at one point, exactly
where they were before the move.

## The epoch

A claim captures the lifecycle epoch, then publishes only if that epoch is
still current. The epoch is even between host boundaries and odd during one:

- a publisher that captured the even epoch **before** a boundary sees a
  different value when it finally takes the lock;
- a publisher that captures the odd epoch **during** a boundary is refused
  outright;
- `beginLifecycle()` opens the boundary, clears the ordinary record and
  releases the token; `endLifecycle()` closes it. The shell captures the
  extraction generation between the two, so an in-flight extraction claim is
  owned by the deferred cancellation that follows.

A gate that stayed shut after a boundary would be as wrong as one that never
shut: the characterization checks that a claim after `endLifecycle()` is
accepted again.

## The ordinary record

The ordinary scrub/freeze request is one immutable record handed to the audio
thread through the same allocation-free handover as the model. A seqlock made
from independent atomics is not enough: the reader could legally combine fields
from two generations. The record carries a coherence tag - a hash of every
field - and the audio thread counts a tag that does not match. It is a
diagnostic, not a recovery: the generation gate already refuses a record that
is not the route's.

The record's transport advances only when the source does. A freeze tail
advances the generation but not the transport or the phase, so the audio thread
keeps its held voice and only adopts the new deadline.

## The router

```cpp
namespace upic
{
    class PreviewRouter
    {
    public:
        // the token: one route, one generation
        AudioPreviewRoute route() const;
        std::uint64_t routeGeneration() const;
        std::uint64_t routeToken() const;
        void releaseRouteIf (AudioPreviewRoute route);
        void releaseRouteTokenIf (std::uint64_t expectedToken);

        // the host boundary
        std::uint64_t captureEpoch() const;
        bool claimIsCurrent (std::uint64_t epoch) const;
        void beginLifecycle();
        void endLifecycle();

        // the ordinary claims (the shell supplies the epoch, the material's
        // dimensions and the extraction cancellation)
        template <typename CancelExtraction>
        bool claimScrub (std::uint64_t epoch, double timeSec, double rate,
                         int remaining, CancelExtraction&& cancelExtraction);
        template <typename CancelExtraction>
        bool claimFreeze (std::uint64_t epoch, double timeSec, double crossMs,
                          int remaining, CancelExtraction&& cancelExtraction);
        void updateFreezeStop (double stopAtMs);
        void cancelFreeze();
        void cancelOrdinary();

        // the extraction claim (the shell prepares the state and returns the
        // generation the token must carry)
        template <typename PrepareExtraction>
        bool claimExtraction (std::uint64_t epoch, PrepareExtraction&& prepare);

        // the ordinary record's readers and the audio thread's take
        OrdinaryPreviewState copyOrdinaryState() const;
        std::uint64_t ordinaryGeneration() const;
        std::uint64_t scrubTransport() const;
        const OrdinaryPreviewSnapshot* takeOrdinary();
        void retireReader();
        void clear();
    };
}
```

The claim functions take the route lock themselves. The shell's extraction
preparation runs inside `claimExtraction`'s lock, so the panel state, the
ordinary record and the token cannot be arbitrated separately.

## What stays with the shell

- **When a source claims.** The scrub gesture, the freeze gesture, the tail
  update and the cancel are the score editor's decisions. The router answers
  what a claim does to the route; it does not decide that a claim should
  happen.
- **The transport question.** `claimScrubPreviewRoute` and
  `claimScrubFreezeRoute` refuse a running transport before the epoch is
  captured. A preview that survived Play would resume after Stop with stale
  transport state.
- **The extraction panel and the extraction state.** The material, the A/B
  toggle, the cycle, the duration and the snapshot are the shell's.
  `claimSampleExtractPreview` calls `claimExtraction` with a lambda that
  prepares them; a refused claim returns without publishing.
- **The audio thread's consumption.** The callback reads the token once per
  block, takes the ordinary record, gates it on the token generation and owns
  its private playhead. The callback's consumption stays the shell's (R028);
  R6.4 gives the runtime's lifecycle its own owner.
- **The shutdown gate.** `MainComponentLayout.cpp` closes the callback gate
  and calls `previewRouter.retireReader()` / `clear()` after the audio device is
  gone.

## The suite

The router's own suite (`Source/SelfTests/SelfTestPreviewRouter.cpp`) grew by 42 checks
at the characterization and 21 with the move, from 0 checks to 63.

The characterization wrote the routes' facts down at the level the owner would
own them:

- the token - the route and the generation both round-trip, the generation
  field is 62 bits, the route is part of the token;
- the ordinary sources - a scrub owns the token and publishes its generation, a
  freeze interrupts the scrub and keeps both crossfade sides, a tail is a new
  generation of the same freeze, a scrub replaces the freeze and retires its
  tail, a stale tail or cancel belongs to the generation that published it;
- the extraction source - it owns the token with its snapshot generation, a
  scrub cancels it, an extraction claim clears the ordinary record, an A/B
  toggle is a new extraction generation;
- the edges - Play ends every route, a page change retargets the preview
  without releasing the route, host preparation and release end every route,
  a claim after the boundary is accepted again, shutdown closes the callback
  gate.

The move added the checks that pin the owner against the app: the router's own
token, record, ownership release, extraction cancellation and lifecycle walked
on its own, plus the edge-vs-app check that the shell's doors read the router's
state rather than a second copy of it.

**The suite has teeth.** Two perturbations of the router - the claim ignoring
the lifecycle epoch, and the ordinary cancel stealing the extraction route -
make 1 and 2 of the 4,185 checks fail. It was run: the claim was perturbed, the
suite was rebuilt, and one check failed; then the cancel was perturbed, the
suite was rebuilt, and two checks failed.

## What is not covered yet

- **The callback's own orchestration is still the shell's.** The route choice,
  the transport request, the renderers and the mailbox are R028's work. R6.4
  took the runtime's lifecycle - the preparation generations and the
  deferred-work gate - not the callback body.
- **The extraction engine is still the shell's.** Its preparation, cycle and
  rendering are tied to the snapshot, not to the router; R6.4 owns the
  runtime's lifecycle, not the engine.
- **The page epoch is not the route's.** A page change retargets the preview;
  the router does not learn which page is shown, only that the route survives.
