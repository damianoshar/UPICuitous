#pragma once
#include <JuceHeader.h>
#include "AudioRuntime.h"
#include "MidiHub.h"
#include "UpicEngine.h"
#include "TransportStateMachine.h"
#include "SnapshotPublisher.h"
#include "PreviewRouter.h"
#include "ScoreOscSender.h"
#if GUERRERO_INTEGRATION
 #include "GuerreroEventRenderer.h"
#endif

// The device and plugin both render through this object. It owns every
// callback buffer and voice. The interface contains no component or editor.
class ApplicationAudio
{
public:
    explicit ApplicationAudio (bool isPlugin = false) : pluginMode_ (isPlugin) {}
    const bool pluginMode_;
    int latency (const upic::Page&) const;
    void prepare (std::uint64_t generation, int blockSize, double rate);
    void prepareAudioBuffers (int);
    void preparePublishedVocoderMemory();
    void prepareVocoders (const std::vector<upic::Page>&, int currentPage, int sampleMode, int liveMode);
    static void compilePages (ModelSnapshot&);
    std::atomic<bool> hostTransportKnown { false };    // the host gave us a playhead
    std::atomic<bool> hostTransportPlaying { false };
    std::atomic<double> hostTransportPosSec { 0.0 };
    MidiHub midi;
    using MixExtra = void (*) (void*, float*, float*, int, double);
    void render (const juce::AudioSourceChannelInfo&, void* context = nullptr, MixExtra = nullptr);
    using TransportState = upic::TransportState;
    TransportState transport() const { return transportMachine.state(); }
    bool transportActive() const { return transportMachine.active(); }
    double audioSampleRate() const { return (double) audioSampleRateHz.load (std::memory_order_relaxed); }
    static constexpr int kMaxAudioBlock = 8192;
    // v1.15: the score render for one block (into its own buffer, so the
    // caller can fade it when the block cannot be rendered).
    // v1.18 (wave 15): the render comes from the lock-free snapshot, so the
    // audio thread never takes dataLock any more.
    void renderScoreBlock(const ModelSnapshot& snap, float* const* scoreChannels,
                          int channelCount, int numSamples, double sampleRate);

    // v1.30 (5.3 refactor): the parts of the audio block that were inlined
    // in getNextAudioBlock() are their own methods. They all run on the
    // audio thread, so they only touch the members.
    struct AudioBlock
    {
        float* outL = nullptr;      // the device / host buffer
        float* outR = nullptr;
        float* scoreL = nullptr;    // the rendered score
        float* scoreR = nullptr;
        float* freezeL = nullptr;   // the frozen (held) score
        float* freezeR = nullptr;
        float* extractL = nullptr;  // WP7: the extraction preview's own output
        float* extractR = nullptr;
        int numSamples = 0;
        bool playingAtStart = false;
        // v1.33.4 (L14): the sample rate, read once per block (it crosses
        // the thread boundary: the device writes it, the audio thread
        // reads it).
        double sr = 44100.0;
    };

    void mixMonitorInput (float* left, float* right, int numSamples);
    void applyScoreFade (float* const* scoreChannels, int channelCount, int numSamples,
                         int fadeSamples, bool rendered, bool modelChanged,
                         bool transportStarting);
    void mixMasterGain (const juce::AudioSourceChannelInfo& output,
                        float* const* scoreChannels, int channelCount);
    // F1: one gain envelope for both transport edges (start and stop). It is
    // applied to the score, not the monitor input: stopping the transport
    // must not fade a live microphone.
    void applyTransportGain (float* const* scoreChannels, int channelCount, int numSamples,
                             double sampleRate, bool scoreAudible);
    void renderScrubPreview (const ModelSnapshot& snap, AudioBlock& block,
                             double previewGain, std::uint64_t routeGeneration);
    void renderScrubFreeze (const ModelSnapshot& snap, AudioBlock& block,
                            double freezeGain, std::uint64_t routeGeneration);

    void renderSampleExtractPreview (const ModelSnapshot& snap, AudioBlock& b, double previewGain);

    bool tapLiveInput(const juce::AudioSourceChannelInfo& info); // true -> apply monitor mix

    void handoffCapture();  // audio thread -> message thread handoff

    //==============================================================================
    // M6: the audio thread's messages to the message thread.
    //
    // The old path queued a std::function through MessageManager::callAsync,
    // which allocates a message on EVERY call: a malloc on the audio thread
    // at every transport edge, page change and capture hand-off.
    //
    // This is a fixed ring of preallocated records. The audio thread writes
    // one into the next free slot (no allocation, no lock) and the message
    // thread takes the records out in its timer tick. One producer (the
    // audio thread), one consumer (the message thread).
    enum class AudioMessageKind : std::uint8_t
    {
        none,
        stopPlayback,       // the transport reached the end of its fade
        pageChanged,        // the score moved to another page
        finalizeCapture     // a take ended and has to be written to its slot
    };
    struct AudioMessage
    {
        AudioMessageKind kind = AudioMessageKind::none;
        int generation = 0;  // pageChanged: the page epoch; stopPlayback: the
                             // transport run that raised the stop
        int page = 0;
    };
    static constexpr int kAudioMessageSlots = 32;
    AudioMessage audioMessages[kAudioMessageSlots] {};
    std::atomic<int> audioMessageWrite { 0 };
    std::atomic<int> audioMessageRead { 0 };

    // The audio thread's side: the record goes into the next free slot.
    // No allocation, no lock - only the slot and the index move.
    void postAudioMessage (AudioMessageKind kind,
                           int generation = 0,
                           int page = 0) noexcept
    {
        const int write = audioMessageWrite.load (std::memory_order_relaxed);
        const int next = (write + 1) % kAudioMessageSlots;
        if (next == audioMessageRead.load (std::memory_order_acquire))
            return;   // the ring is full - it never is (the message thread drains it)

        AudioMessage& slot = audioMessages[write];
        slot.kind = kind;
        slot.generation = generation;
        slot.page = page;
        audioMessageWrite.store (next, std::memory_order_release);
    }

    // M6: the marker for the real-time audio thread. The debug build
    // asserts that the allocating hand-off is never used there, and the
    // selftest uses it to prove that the audio path allocates nothing.
    static inline thread_local bool inAudioCallback = false;
    struct AudioCallbackScope
    {
        AudioCallbackScope() noexcept { inAudioCallback = true; }
        ~AudioCallbackScope() noexcept { inAudioCallback = false; }
        JUCE_DECLARE_NON_COPYABLE (AudioCallbackScope)
    };

    std::atomic<bool> seqPlayActive { false };
    std::atomic<int> seqActiveId { -1 };
    std::atomic<double> seqClock { 0.0 };

    UpicEngine engine;
    UpicEngine scrubEngine;   // v1.28: dedicated engine for scrub previews
    // WP7: the sample extraction preview has its own engine and transport
    // state. It can never share the score's scrub voice or playhead.
    UpicEngine sampleExtractEngine;
    // The host may prepare on a setup thread while an audio block is still
    // finishing. This gate serialises engine/scratch preparation with the
    // block; the audio side uses a non-blocking try-lock and stays silent
    // while preparation owns the gate.
    juce::CriticalSection audioEnginePreparationLock;
    // A host preparation is published as a generation. The host thread only
    // records the request; the message thread applies it to the engine and
    // publishes the matching generation. The audio callback renders only
    // while the requested and published generations are equal.
    //
    // R6.4: the generations and the deferred-work gate have one owner now
    // (`Source/AudioRuntime.h`). The shell keeps the engine preparation and
    // the host-thread deferral.
    upic::AudioRuntime audioRuntime;
    // The message thread publishes how many vocoder voices the current model
    // needs. Host-thread preparation never inspects pages/currentPage.
    std::atomic<int> publishedSampleVocoderVoices { 0 };
    std::atomic<int> publishedLiveVocoderVoices { 0 };

    // v1.33.4 (L14): the sample rate crosses the thread boundary - the
    // device's prepareToPlay writes it, the audio thread reads it. A plain
    // double was a data race: a torn read is possible, and it is undefined
    // behaviour. It is kept as an atomic count of frames per second: an int
    // is lock-free on every platform, a double is not on a 32-bit one.
    std::atomic<int> audioSampleRateHz { 44100 };

    // the rate the last audio block used (a diagnostic, v1.33.4 / L14)
    std::atomic<int> lastBlockRateHz { 0 };
    double audioPlayRate = 1.0;     // audio-thread view of the direction
    int    seenDirChangeSerial = 0;
    int    dirFadeOutRemaining = 0;
    int    dirFadeInRemaining  = 0;
    // --- F1: the transport state (published to the audio thread) ---
    // R6.1: the state and the table that moves it live in the machine
    // (`Source/TransportStateMachine.h`). The message thread owns the user's
    // transitions; the audio thread reads the state and completes the two
    // edges: Starting -> Playing when the fade-in reaches 1.0, Stopping ->
    // Stopped when the fade-out reaches 0. The compare-exchange in the audio
    // thread means a Play that cancels a stop is never overwritten by the
    // fade's completion.
    upic::TransportStateMachine transportMachine;

    std::atomic<double> playRate { 1.0 };   // +1 forward, -1 backward
    std::atomic<double> prevPlayRate { 1.0 };
    std::atomic<int>    dirChangeSerial { 0 };

    std::atomic<bool> arcEditing { false }; // an arc is being dragged/drawn
    std::atomic<bool> muteWhileDragging { true };        // mute the score while dragging
    std::atomic<int> dragSmoothMs { 20 };              // fade time on release

    // R6.3: the token, the ordinary record and the arbitration table have
    // one owner. The shell holds the lifecycle lock across a host boundary;
    // the router holds the epoch and the route lock.
    upic::PreviewRouter previewRouter;
    // Serialises overlapping host preparation/release boundaries. The router's
    // epoch is odd while a boundary is active and even between boundaries.
    juce::CriticalSection audioPreviewLifecycleLock;

    // The route and payload presence of the last published extraction
    // snapshot, packed into one atomic word for the selftest. Bit 2 says
    // that the snapshot carried isolated preview material.
    std::atomic<std::uint64_t> publishedSampleExtractSnapshotState { 0 };
    // Selftest-only route transition, applied after snapshot acquisition so
    // the old-snapshot/new-route race is deterministic. The route and its
    // generation offset are packed into one atomic word; all-bits-one means
    // no override.
    std::atomic<std::uint64_t> audioPreviewRouteTestOverride {
        ~std::uint64_t { 0 } };
    // Selftest-only: pause one ordinary route claim after it captures its
    // lifecycle epoch so a host boundary can be placed deterministically
    // between the capture and the route publication.
    std::atomic<bool> audioPreviewRouteClaimPauseRequestedForTest { false };
    std::atomic<bool> audioPreviewRouteClaimPausedFlagForTest { false };
    std::atomic<bool> audioPreviewRouteClaimResumeForTest { false };
    // Selftest-only: lets the callback exercise its null-snapshot path
    // without touching the audio reader's live snapshot pointer.
    std::atomic<bool> audioPreviewSkipSnapshotForTest { false };
    // The token that the most recent audio block actually used. It is
    // separate from the published token so a selftest can distinguish the
    // route transition from the route that was live before the block.
    std::atomic<std::uint64_t> audioPreviewRouteTokenSeenForTest { 0 };

    // The message thread owns the state above. This atomic mirror lets a
    // host-thread lifecycle request remember the exact extraction generation
    // it must cancel without reading message-thread-only data.
    std::atomic<std::uint64_t> sampleExtractPreviewGenerationPublished { 0 };

    uint64_t seenSampleExtractPreviewGeneration = 0;  // audio thread
    double sampleExtractPreviewPlayhead = 0.0;        // audio thread
    int sampleExtractPreviewRemaining = 0;            // audio thread

    // Audio-thread-only ordinary preview transport. The message thread
    // publishes a new transport generation; the audio thread adopts it at a
    // block boundary and updates only these private fields afterwards.
    std::uint64_t seenScrubPreviewTransport = 0;
    std::uint64_t seenFreezeTransport = 0;
    std::uint64_t seenFreezePhase = 0;
    std::uint64_t seenOrdinaryPreviewGeneration = 0;
    std::uint64_t audioFreezeGeneration = 0;
    double audioScrubPreviewPlayhead = 0.0;
    int audioScrubPreviewRemaining = 0;
    bool audioScrubPreviewActive = false;
    double audioScrubRate = 1.0;
    bool audioFreezeActive = false;
    bool audioFreezeExpired = false;
    double audioFreezeStopAtMs = 0.0;

    std::atomic<int> scrubPreviewLen { 0 }; // samples; prepared on the host thread

    // v1.33.4 (L14): the tail length is written by the slider (the message
    // thread) and read by the audio thread (the freeze fade). A plain int
    // was a data race.
    std::atomic<int> scrubTailMs { 30 };

    std::atomic<float> masterGain { 0.8f };

    // --- v1.18 (wave 15): the lock-free model handover ---
    // The message thread builds a ModelSnapshot (30 Hz timer, plus right
    // after a load / capture / sample change) and publishes it; the audio
    // thread renders from the snapshot it last took and never locks.
    //
    // R6.2: the publication has an owner now (`Source/SnapshotPublisher.h`):
    // the handover, the policy (the epoch signal and the 2 s safety net) and
    // the count. The shell builds the snapshot's content and hands it over.
    upic::SnapshotPublisher snapshotPublisher;

    std::atomic<int> pageEpoch { 0 };               // message -> audio

    // audio <-> message: the transport run, so a queued stop from an earlier
    // run cannot stop a run that began after it was posted.
    std::atomic<std::uint32_t> transportRun { 0 };

    int seenPageEpoch = -1;                         // audio
    int audioPage = 0;                              // audio thread's page
    double audioPlayhead = 0.0;                     // audio thread's playhead
    std::atomic<double> seekTo { 0.0 };             // message -> audio
    std::atomic<int> seekSerial { 0 };
    int seenSeekSerial = 0;                         // audio
    std::atomic<double> playheadPublished { 0.0 };  // audio -> UI display
    std::atomic<bool> playheadAtEnd { false };      // the piece ran to its end
    std::atomic<int> engineResetSerial { 0 };       // message -> audio (Play)
    int seenEngineResetSerial = 0;                  // audio

    // --- v1.20 (wave 18): the live reverse ---
    // Two buffers of the maximum duration: one is captured (the write head
    // moves BACKWARDS, so its content is mirrored in time - reading it
    // forward plays it backwards), the other is the frozen segment the
    // shifter reads. When the capture is full the two swap roles, so the
    // capture never stops and nothing is ever copied (no audio-thread
    // spike).
    //
    // Ownership: the message thread owns the settings (the duration, the on
    // / off switch) and only ever *asks*; the audio thread owns the buffers,
    // the heads and the indices. The buffers are allocated once (at the
    // maximum duration) - the message thread never reallocates them while
    // the audio thread may be reading.
    juce::AudioBuffer<float> revBuf[2];
    std::atomic<bool> revLiveOn { false };
    std::atomic<int> revBufFrames { 0 };   // the chosen duration in frames
    std::atomic<bool> revRestart { false }; // the audio thread resets its state
    double revBufSec = 1.0;                // the message thread's duration
    int revCapIdx = 0;                     // the buffer being captured (audio)
    int revPlayIdx = 1;                    // the buffer being played (audio)
    int revCapHead = 0;                    // the capture write position (audio)
    long long revCapCount = 0;             // the frames captured so far (audio)
    int revPlayHead = 0;                   // the playback read position (audio)

    // --- v1.15: click-free output ---
    // The score renders into its own buffer, so a block that cannot be
    // rendered (the UI thread holds the model lock, or the piece ended) can
    // be faded out instead of cut - a hard cut at a block boundary is a
    // click, and it does not care how big the host's buffer is.
    // The gains are smoothed per sample for the same reason: a step in a
    // gain (a slider move, host automation) is a click.
    juce::AudioBuffer<float> scoreBuf, freezeBuf;
    // WP7: the extraction preview never borrows the score or freeze scratch.
    juce::AudioBuffer<float> sampleExtractBuf;
    float scoreGain = 1.0f;   // the score's fade gain (audio thread)
    std::array<float, upic::limits::kMaxChannels> scoreTail {}; // last samples for the fade-out
    float masterSmoothed = 0.8f;
    float inGainSmoothed = 0.8f;
    static constexpr int kScoreFadeSamples = 96; // ~2 ms at 48 kHz
    static constexpr int kDirCrossfadeSamples = 960; // ~20 ms at 48 kHz

    static constexpr float kGainSmooth = 0.001f;  // ~17 ms time constant

    // The model can change under the audio thread (a page change, a loaded
    // sample, a pitch-mode switch). Those changes replace the sound that is
    // playing, which is a step - a click - so the message thread bumps the
    // session's epoch and the audio thread fades across the change.
    std::uint64_t seenModelEpoch = 0;   // audio thread

    // --- F1: one click-free gain envelope for the transport's two edges ---
    // 30 ms, the length the stop fade has always had. The page-end fade uses
    // the same constant. The envelope state is audio-thread only: the
    // message thread publishes the state, the audio thread counts the ramp.
    static constexpr double kStopFadeSec = 0.03;
    float transportGain = 0.0f;       // the gain the last sample used
    float transportRampFrom = 0.0f;   // the edge the current ramp started at
    float transportRampTo = 0.0f;
    int transportRampPos = 0;
    int transportRampTotal = 0;       // 0 = no ramp pending
    int transportSeenState = (int) TransportState::stopped;

    std::atomic<float> inputGain{ 0.8f };
    std::atomic<bool> monitoring{ false };
    std::atomic<bool> capturing{ false };
    std::atomic<bool> capStopRequested{ false };
    std::atomic<bool> capReady{ false };
    std::atomic<bool> capDiscard{ false };
    std::atomic<bool> capAbortPending{ false };
    std::atomic<int> capStopReason{ 0 }; // 1 user, 2 full, 3 input lost, 4 device changed
    std::atomic<int> capPos{ 0 };
    std::atomic<int> numLiveInputs{ 0 };
    // v1.33.4 (M24): how many channels are written out. The standalone app
    // always writes two; a plugin host can ask for fewer (mono out). A host
    // layout can also have more INPUT channels than output ones (stereo in,
    // mono out), and the extra input channels may be read-only memory - so
    // only the output channels are cleared and written.
    std::atomic<int> outChannels{ 2 };
    int capMax = 0, capFinalCount = 0, capFinalReason = 0;
    double capRate = 44100.0;
    juce::AudioBuffer<float> capBuf;    // audio thread writes, message thread reads after handoff
    // M6: the per-block input copy (read pre-clear). It is sized on the
    // message thread (prepareAudioBuffers) for the largest block a host may
    // send - the tap used to grow it inside the audio callback, which is a
    // malloc on the audio thread.
    juce::AudioBuffer<float> inScratch;
    // How many samples of inScratch the last tap wrote (the selftest reads
    // the peak of the LAST block, not of the whole prepared buffer).
    std::atomic<int> inScratchUsed { 0 };
    static constexpr double kMaxCaptureSec = 30.0;

    // --- v1.5 live pitch-follow: input ring read by mode-2 (live input) arcs ---
    // tapLiveInput writes one block per callback; the engine reads behind the
    // write head (granular shifter lag) in the same callback. Audio-thread
    // state only; the ring vectors are (re)allocated in prepareToPlay.
    std::vector<float> liveRingA, liveRingB;
    int liveRingSize = 0;
    long long liveWritePos = 0;  // absolute frames written
    bool liveTapActive = false;  // input channels present this callback
    static constexpr double kLiveRingSec = 2.0;

    upic::scoreOsc::Sender scoreOscSender;

    std::atomic<double> networkRate { 1.0 };

#if GUERRERO_INTEGRATION
    // P0.2b: the audio-thread renderer and the immutable schedule handover.
    // `guerreroScheduleLive` is audio-thread owned; the publisher is message
    // thread owned.
    upic::GuerreroEventRenderer guerreroRenderer;
    std::atomic<bool> gendynPlaybackReady { false };
    SnapshotHandover<upic::GuerreroScheduleSnapshot> guerreroSchedulePublisher;
    upic::GuerreroScheduleSnapshot* guerreroScheduleLive = nullptr;

#endif
};
