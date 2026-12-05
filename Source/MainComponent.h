#pragma once
#include <JuceHeader.h>
#include "GuerreroImport.h"
#include "GuerreroDocument.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include "UpicModel.h"
#include "UpicEngine.h"
#include "DocumentSession.h"
#include "ModelSnapshot.h"
#include "GuerreroEventRenderer.h"
#include "GuerreroWorkbench.h"
#include "ScoreEditor.h"
#include "ScoreViewBar.h"
#include "Knob.h"
#include "ArcListPanel.h"
#include "MidiHub.h"
#include "DeviceSettings.h"   // UPIC-278: the app's device choices
#include "WaveformEditor.h"
#include "EnvelopeEditor.h"
#include "LibraryManager.h"
#include "OverlayPanels.h"
#include "FreqTableEditor.h"
#include "AmpTableEditor.h"
#include "GroupPanel.h"
#include "SequencePanel.h"
#include "PerformanceView.h"  // WP8
#include "PageWorkspace.h"    // WP9
#include "ChannelPanel.h"
#include "SampleExtractPanel.h"  // WP7
#include "UserLibrary.h"          // WP7
#include "OscScrubReceiver.h"
#include "JobRunner.h"
#include "UpicButtonIcons.h"
#include "UpicLookAndFeel.h"       // R5.22: the app's look and feel, at an edge of its own
#include "MaterialInspector.h"   // R5.6: the material inspector's description
#include "SievePanel.h"          // R5.7: the sieve panel's description
#include "FrequencyInspector.h"  // R5.7: the frequency inspector's description
#include "SequenceTransport.h"   // R5.8: the sequence card and the transport's words
#include "ChannelControls.h"      // R5.9: the channel card's description
#include "ModulationControls.h"   // R5.9: the modulation card's description
#include "MidiSettings.h"         // R5.10: the MIDI settings' description
#include "SampleMaterial.h"       // R5.10: the sample material panel's description
#include "LiveInput.h"            // R5.10: the live input panel's description
#include "PhaseModulation.h"      // R5.10: the phase modulation panel's description
#include "TransportStateMachine.h" // R6.1: the transport's state machine
#include "SnapshotPublisher.h"     // R6.2: the snapshot publication
#include "PreviewRouter.h"         // R6.3: the preview routes
#include "AudioRuntime.h"          // R6.4: the audio runtime's lifecycle
#include "StandaloneAudioHost.h"    // R7.2: the stand-alone audio device's adapter

// The Guerrero engine is optional. CMake defines GUERRERO_INTEGRATION to 1
// when it finds the companion source tree and to 0 when it does not; the
// Visual Studio project defines neither, so the default is 0 here. Without
// this the compiler would take the undefined name for 0 anyway, but it
// would warn about it on every use.
#ifndef UPIC_ALLOW_TEST_HOOKS
 #define UPIC_ALLOW_TEST_HOOKS 1
#endif

#ifndef GUERRERO_INTEGRATION
 #define GUERRERO_INTEGRATION 0
#endif

//==============================================================================
// WP7: the audio preview routes moved to their own owner in R6.3
// (`Source/PreviewRouter.h`): the token, the ordinary record and the table.
// The shell keeps *when* a source claims and the material itself.
//
// R7.2: the component is a juce::AudioSource and no longer inherits
// juce::AudioAppComponent. The device belongs to the stand-alone audio host
// (`Source/StandaloneAudioHost.h`), which is the device's callback; the
// plugin drives this same source itself, through its own session.
//==============================================================================
// Main UPIC window: transport + score page + wavetable/envelope editors.
// X=time, Y=pitch(log). Each arc = wavetable osc * envelope * intensity.
//==============================================================================
class MainComponent : public juce::Component,
                      public juce::AudioSource,
                      public juce::Timer,
                      private OscScrubReceiver::Listener
{
public:
    // pluginMode (v1.11): VST3 wrapper - the host drives prepareToPlay /
    // getNextAudioBlock instead of an audio device, and the Live-tab input tap
    // reads the host's input bus (see setPluginInputChannels).
    explicit MainComponent(bool pluginMode = false);
    ~MainComponent() override;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;
    void releaseResources() override;

    // v1.33.4 (M21): the largest block a host may send. The score and freeze
    // buffers are preallocated for it, so the audio callback never grows
    // them (a malloc on the audio thread).
    static constexpr int kMaxAudioBlock = 8192;

    // v1.33.4 (M21): size the audio buffers on the message thread.
    void prepareAudioBuffers (int samplesPerBlockExpected);

    // v1.15: the score render for one block (into its own buffer, so the
    // caller can fade it when the block cannot be rendered).
    // v1.18 (wave 15): the render comes from the lock-free snapshot, so the
    // audio thread never takes dataLock any more.
    void renderScoreBlock(const ModelSnapshot& snap, float* left, float* right, int numSamples,
                          double sampleRate);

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
    void applyScoreFade (float* scoreLeft, float* scoreRight, int numSamples,
                         int fadeSamples, bool rendered, bool modelChanged,
                         bool transportStarting);
    void mixMasterGain (float* left, float* right, const float* scoreLeft,
                        const float* scoreRight, int numSamples);
    // F1: one gain envelope for both transport edges (start and stop). It is
    // applied to the score, not the monitor input: stopping the transport
    // must not fade a live microphone.
    void applyTransportGain (float* scoreLeft, float* scoreRight, int numSamples,
                             double sampleRate, bool scoreAudible);
    void renderScrubPreview (const ModelSnapshot& snap, AudioBlock& block,
                             double previewGain, std::uint64_t routeGeneration);
    void renderScrubFreeze (const ModelSnapshot& snap, AudioBlock& block,
                            double freezeGain, std::uint64_t routeGeneration);

    // v1.15: call after a change that replaces the sound that is playing
    // (page change, loaded material, pitch-mode switch) - the audio thread
    // fades across it instead of cutting
    //
    // v1.33.4 (M22): it also bumps the model REVISION - the counter that
    // says "the model changed". The status timer used to deep-copy every
    // page, arc, waveform and envelope 30 times a second, even while
    // nothing changed; now it copies only when the revision moved.
    //
    // v1.33.4 (L15): it also marks the piece as "not saved". The app asks
    // before it closes when the piece differs from what was last written.
    // `affectsPiece` is false for the changes that are not part of the piece
    // (the loop toggle), so they do not make the app ask to save.
    //
    // R3.4: this is the shell's way of asking the command dispatcher. The
    // dispatcher decides what the change means: inside a command the epoch
    // moves now and the revision moves when the command ends; outside a
    // command the change is a change of its own.
    void markModelChanged (bool affectsPiece = true)
    {
        document.reportChange (affectsPiece);
    }

    // v1.33.4 (L15): the unsaved-changes flag. The standalone window asks
    // before it closes when the piece has unsaved changes (the review:
    // "application close directly calls quit() - an accidental closing needs
    // a recovery path").
    bool pieceHasUnsavedChanges() const { return document.isDirty(); }
    void markPieceSaved() { document.markSaved(); }

    // R3.1: the document's own counters, for the suite that pins the
    // document session's contract. The production code does not read them
    // through these - it reads the session itself.
    std::uint64_t modelRevisionForTest() const { return document.revision(); }
    std::uint64_t modelEpochForTest() const { return document.epoch(); }

    // --- v1.33.4 (H3): the host transport follow ---
    //
    // The review: "the DAW's transport does not drive the app, so the plugin
    // can drift from the host" and "offer a clear internal/host clock
    // choice".
    //
    // The plugin reads the host's playhead in its audio callback and pushes
    // the values here as plain numbers - the component acts on them on the
    // message thread (the audio thread must not touch the UI). The values
    // cross the thread boundary, so they are atomic (the same rule as the
    // sample rate and the scrub tail).
    //
    // The mode is off by default: the app keeps its own clock, and the user
    // chooses the host's clock in the File menu.
    std::atomic<bool> hostTransportKnown { false };    // the host gave us a playhead
    std::atomic<bool> hostTransportPlaying { false };
    std::atomic<double> hostTransportPosSec { 0.0 };
    std::atomic<bool> followHostTransport { false };

public:
    bool isFollowingHostTransport() const { return followHostTransport.load (std::memory_order_relaxed); }
    void setFollowHostTransport (bool on);
    // the plugin pushes the host's transport here (the audio thread): it only
    // stores plain numbers, it never touches the UI
    void setHostTransport (bool known, bool playing, double posSec);
    // the message thread acts on the host's transport (the status timer)
    void applyHostTransport();

public:
    // --- v1.33.4 (L15, part 2): the undo stack ---
    //
    // The review: "core editing directly mutates vectors ... drawing,
    // erasure, deletion and accidental closing need a recovery path.
    // Introduce edit transactions, coalesce pointer drags into one undo
    // action".
    //
    // The stack holds snapshots of the model (the piece). The sample audio
    // is shared, so a snapshot costs only the pages - the audio is never
    // copied again and again. An edit pushes one snapshot: the state from
    // before it. A pointer drag is one transaction, so a drag is one undo
    // step (the pointer moves do not push anything).
    //
    // R3.2: the history itself is the document session's - the session owns
    // the steps, their labels, the open transaction and the two bounds. The
    // component asks the session and keeps the shell's own work: the
    // selection, the transport and the messages.
    //
    // R3.4: the transaction is the command dispatcher's now. beginEdit and
    // endEdit are the shell's way of asking it: one command is one labelled
    // undo transaction, and the document's revision advances once when the
    // command ends.
    void beginEdit (const juce::String& label);
    void endEdit();
    // R5.5: the gesture's third exit. A gesture that was cancelled (the
    // layer switched under it, a pinch took the pointer over) closes its
    // command without keeping it: there is no undo step, and the document
    // ends where it started.
    void cancelEdit();
    // R3.5: one edit is one command. A one-shot opens and closes it here; a
    // gesture opens it at its drag start and closes it at its drag end, and
    // the value changes in between join it. A call made while a command is
    // already open (a caller grouping edits, or a gesture's own change)
    // just runs, so the edit belongs to the command that is already there.
    void runEdit (const juce::String& label, const std::function<void()>& fn);
    // R3.4: the command dispatcher's state, for the suite that pins the
    // command's contract. The production code never reads it through this.
    bool commandOpenForTest() const { return document.isCommandOpen(); }
    bool canUndo() const { return document.canUndo(); }
    bool canRedo() const { return document.canRedo(); }
    juce::String undoLabel() const;
    juce::String redoLabel() const;
    int undoDepth() const { return document.undoDepth(); }
    int redoDepth() const { return document.redoDepth(); }
    void undo();
    void redo();

    // R3.2: the history's bounds and the size of a step, for the suite that
    // pins the history's contract. The production code never changes them:
    // the stack keeps at most 50 steps and at most 64 MB of snapshots.
    void setUndoLimitsForTest (int steps, juce::int64 bytes)
    {
        document.setLimits ({ steps, bytes });
    }

    juce::int64 undoStepBytesForTest() const
    {
        return document.undoStepBytes();
    }

    // --- WP8: the geometric transforms of the drawn curve ---
    //
    // The UPIC's page was a surface: a drawing could be turned, mirrored,
    // aligned, stretched and repeated on it. The model's half of that lives
    // in Source/Arc.h (the frame and the helpers); these are the commands.
    //
    // The scope is remembered by the app, so the choice survives from one
    // command to the next: the selection, a group or the whole page.
    enum class TransformScope : int { selection = 0, group = 1, page = 2 };

    // The items of the transform menu. The op is the item's number relative
    // to the first id of the menu, so the File menu and the arc context menu
    // can share one set of items and one command.
    enum TransformOp : int
    {
        transformRotateLeft = 0,
        transformRotateRight,
        transformMirrorTime,
        transformMirrorPitch,
        transformAlignStarts,
        transformAlignEnds,
        transformAlignPitch,
        transformStretchTime,
        transformCompressTime,
        transformStretchPitch,
        transformCompressPitch,
        transformRepeatUp,
        transformRepeatSame,
        // the scope items follow the commands
        transformScopeSelection,
        transformScopePage,
        transformScopeGroupBase   // the groups follow this one
    };

    // Fills the transform menu. The scope sub-menu comes first, then the
    // commands. The caller shows the menu and hands the chosen item back to
    // transformArcs (with the first id subtracted).
    void fillTransformMenu (juce::PopupMenu& m, int firstId);
    // Runs one transform. It is one undo transaction, and it says what it
    // did (or why it refused) in the status line.
    bool transformArcs (int op);

    // --- WP9: the Convert As commands ---
    //
    // A curve is a shape, and what a shape means depends on what it
    // becomes. These commands take a shape that already exists - a drawn
    // arc, a wavetable, an envelope - and make a NEW asset out of it.
    //
    // Nothing is reinterpreted in place: the wavetable that was drawn is
    // still the wavetable, and the arc that was drawn is still the arc.
    // The old object stays authoritative.
    //
    // The items of the convert menu. The op is the item's number relative
    // to the first id of the menu, so the File menu and the arc context
    // menu share one set of items and one command.
    enum ConvertOp : int
    {
        convertSelectionAsWaveform = 0,
        convertSelectionAsEnvelope,
        convertSelectionAsTable,
        convertWaveAsEnvelope,
        convertEnvAsWaveform
    };

    // Fills the convert menu; the caller hands the chosen item back to
    // convertAs (with the first id subtracted).
    void fillConvertMenu (juce::PopupMenu& m, int firstId);
    // Runs one conversion. It is one undo transaction, and it says what it
    // made (or why it refused) in the status line.
    bool convertAs (int op);

    // --- F2/F3 (2026-11-17): the wavetable and envelope libraries ---
    //
    // Each command is one user action: the caller wraps it in beginEdit/
    // endEdit, so the undo stack gets one snapshot per command (a delete
    // rewrites every reference in the same snapshot). A refusal returns
    // false and flashes the reason - the bank is never silently truncated.
    bool libraryNewWave();
    bool libraryDuplicateWave();
    bool libraryRenameWave (const juce::String& newName);
    bool libraryDeleteWave (int replacementId); // -1 when nothing uses it
    bool libraryMakeWaveUnique();

    bool libraryNewEnvelope();
    bool libraryDuplicateEnvelope();
    bool libraryRenameEnvelope (const juce::String& newName);
    bool libraryDeleteEnvelope (int replacementId);
    bool libraryMakeEnvelopeUnique();

    // WP7: the user-level library. Publishing copies an asset out of the
    // piece (it changes no model state); importing copies it back in with a
    // NEW local id (the caller wraps it in one undo transaction); Reveal
    // opens the library's folder.
    bool libraryPublishWave();
    bool libraryImportWave();
    bool libraryRevealWave();

    bool libraryPublishEnvelope();
    bool libraryImportEnvelope();
    bool libraryRevealEnvelope();

    bool libraryPublishAmpTable();
    bool libraryImportAmpTable();
    bool libraryRevealAmpTable();

    bool libraryPublishFreqTable();
    bool libraryImportFreqTable();
    bool libraryRevealFreqTable();

    bool libraryPublishSequence();
    bool libraryImportSequence();
    bool libraryRevealSequence();

    // WP7: the sample extraction panel. The panel itself is built lazily on
    // the message thread; these commands are the paths its buttons use.
    void openSampleExtractPanel();
    void closeSampleExtractPanel();
    void previewSampleExtract();
    bool saveSampleCycleToWave();
    bool saveSampleEnvelope();
    // Cancels the extraction route. The optional snapshot publication makes
    // the cancellation visible to the audio thread immediately.
    void resetSampleExtractRoute();
    void cancelSampleExtractPreview();
    // Cancels only the named extraction generation. A deferred host
    // lifecycle request uses this so it cannot cancel a newer preview.
    void cancelSampleExtractPreviewGeneration (std::uint64_t generation);
    // Advances the message-thread generation and publishes its atomic
    // mirror for host-thread lifecycle requests.
    void advanceSampleExtractPreviewGeneration();
    // A material replacement, piece load or undo makes a captured extraction
    // source stale. The panel is closed instead of silently saving a result
    // derived from material that is no longer in the piece.
    void invalidateSampleExtractSource();

    // v1.33.4 (M22): how many model snapshots were published (the timer
    // publishes only when the model changed). The selftest watches it.
    //
    // R6.2: the count is the publisher's now - one owner, one counter.
    int modelSnapshotPublishCount() const { return snapshotPublisher.publishCount(); }
    // R6.2: the publisher's own view of the publication. The shell's count
    // must be the publisher's count, and the policy the shell asks must be
    // the publisher's policy.
    const upic::SnapshotPublisher& snapshotPublisherForTest() const { return snapshotPublisher; }

    // v1.16: the host can only compensate ONE latency for the whole plugin,
    // and the score paths have none while the live path has a lot - so the
    // latency is only reported when the page is made of delayed paths alone.
    // The plugin (and only the plugin) publishes it to the host.
    std::function<void(int)> onLatencyChanged;
    int liveLatencySamples() const;
    void publishLatency();      // hand the current latency to the host
    int publishedLatency = -1;   // the value last handed to the host
    double getAudioSampleRate() const { return audioSampleRate(); }
    // v1.33.4 (L14): the rate the audio thread used in the last block (the
    // selftest watches it) and the tail length the slider wrote.
    int lastBlockRate() const { return lastBlockRateHz.load (std::memory_order_relaxed); }
    int scrubTailMsValue() const { return scrubTailMs.load (std::memory_order_relaxed); }
    // v1.33.4 (M23): the rate the exports use. The prepared rate is the
    // device's rate in standalone and the HOST's rate in a plugin - the
    // device manager knows nothing in a plugin, so the export used to fall
    // back to 44.1 kHz and sound different from the session.
    double exportSampleRate() const { const double sr = audioSampleRate(); return sr > 0.0 ? sr : 44100.0; }
    std::atomic<int> timerTicks { 0 };  // diagnostics: how often the status timer ran

    // --- v1.33.4 (M28): the long jobs off the message thread ---
    //
    // The job and its worker thread live in JobRunner.h; this class starts
    // them and shows their progress in the status line.
    using Job = upic::Job;

    // starts a job on the worker thread (message thread). One at a time: a
    // second job would fight the first over the disk.
    void startJob (const juce::String& label,
                   std::function<void (Job&)> work,
                   std::function<void (Job&)> report,
                   bool announce = true);
    void cancelJob();                                  // asks the running job to stop
    bool jobRunning() const { return jobs.running(); }
    int jobProgress() const { return jobs.progress(); }
    juce::String jobLabel() const { return jobs.label(); }

    // --- v1.33.4 (L15, part 3): the crash recovery ---
    //
    // The review asked for "recovery snapshots without embedding unchanged
    // audio repeatedly". The snapshot is a small piece JSON (the pages) plus
    // the audio in sidecar files: a sidecar is only written when the audio
    // really changed, so the repeated snapshots carry the pages, not the
    // material.
    //
    // The snapshot is written while the piece has unsaved changes (on the
    // worker thread, like the other long jobs) and it is offered at the next
    // start - the app asks whether to recover it.
    //
    // R4.3: the storage of the snapshot is an edge of its own
    // (Source/RecoveryRepository.h) - where it lives, how it is written, how
    // it comes back and how it is thrown away. The shell keeps the service:
    // when the snapshot is written and how it is offered.
    // the message thread
    void offerRecovery();
    void maybeWriteRecoverySnapshot();
    // v1.33.4 (L15, part 3): the selftest must not write into the user's
    // own data folder, so it turns the snapshot off for its components.
    static void setRecoveryAllowed (bool allowed)
    {
        recoveryAllowed.store (allowed, std::memory_order_relaxed);
    }

    // The model a render or an export works on: captured on the message
    // thread (under the lock) and then never touched again.
    struct ExportModel
    {
        upic::Page page;
        std::vector<upic::Waveform> waves;
        std::vector<upic::Envelope> envs;
        std::vector<upic::Envelope> ampTables;  // WP2
        std::vector<upic::Channel> channels;    // WP6
            std::vector<upic::SampleSlot> slots;
        double sr = 44100.0;
        float masterGain = 0.8f;
        int samplePitchMode = 0, sampleGrainMs = 0, liveGrainMs = 0;
    };
    ExportModel captureExportModel() const;
    // The page render as a job (the file chooser calls it, and so does the
    // selftest). The destination can be a document-provider document too.
    void exportPageAsJob (const juce::URL& target);
    // The heavy work, on the calling thread (the worker thread in the app,
    // the selftest's thread in the test). The progress callback is called
    // with the percentage done and returns false to cancel the job.
    static bool exportPageToFile (const juce::File& target, const ExportModel& model,
                                  const std::function<bool (int percent)>& progress = {});
    static StemExport exportStemsToDir (const juce::File& dir, const ExportModel& model,
                                        const std::function<bool (int percent)>& progress = {});

    //--------------------------------------------------------------------------
    // The score exports (MIDI and MusicXML).
    //
    // Arcs are continuous pitch contours over score seconds; both file formats
    // hold discrete notes, so the exports are a projection - like the piece
    // itself - and every loss is reported, never silent. The export issue
    // matrix:
    //
    //   pitch            rounded to the nearest semitone (quantisedSteps)
    //   glide            read on a fixed grid; the contour becomes a run of
    //                    notes (stepSeconds), repeated pitches are merged
    //   out of 0..127    clamped and counted (clampedPitches)
    //   envelope         NOT exported (neither format has one)
    //   wavetable        NOT exported (MIDI: program 0; MusicXML: no instrument)
    //   PM / modulators  NOT exported (only the arc's own pitch line is)
    //   Live arcs        NOT exported: a performance source, not a score
    //   page time warp   NOT exported: the files are in score time
    //   intensity        the note velocity (MIDI) / a fixed velocity (MusicXML)
    //   polyphony        MIDI: one track per arc; MusicXML: one part per arc.
    //                    MusicXML notes that cross a bar line are split and
    //                    tied; the bar grid is 4/4.
    //--------------------------------------------------------------------------
    struct ExportNote
    {
        double start = 0.0;   // score seconds
        double end = 0.0;
        int pitch = 0;        // MIDI note number 0..127
        int velocity = 0;     // 1..127
    };

    struct ExportLine
    {
        int arcId = 0;
        int mode = 0;         // 0 = Osc, 1 = Sample, 3 = PM
        std::vector<ExportNote> notes;
    };

    struct ExportReport
    {
        int arcs = 0;              // arcs considered on the page
        int lines = 0;             // exported lines (one per arc)
        int notes = 0;             // note pairs written
        int skippedLive = 0;       // Live arcs (a performance source)
        int skippedEmpty = 0;      // arcs with no usable contour
        int clampedPitches = 0;    // steps outside MIDI 0..127, clamped
        int quantisedSteps = 0;    // steps rounded to the nearest semitone
        double stepSeconds = 0.0;  // the pitch grid the contour was read on
        bool warpIgnored = false;  // the page's time warp is not in the file
        juce::String summary() const;
    };

    // The projection both formats share: every playable arc becomes a line of
    // discrete notes on the pitch grid. Pure (no I/O, no model access).
    static bool projectPageToLines (const upic::Page& page,
                                    double stepSeconds,
                                    std::vector<ExportLine>& lines,
                                    ExportReport& report);

    // Standard MIDI file: a conductor track (tempo, 4/4) and one track per
    // exported line.
    static bool buildMidiFile (const upic::Page& page,
                               double stepSeconds,
                               juce::MidiFile& out,
                               ExportReport& report);

    // MusicXML 4.0 partwise score: one part per exported line, 4/4 measures,
    // notes split and tied at bar lines. `musicXmlText` adds the declaration
    // and the MusicXML doctype to the element tree.
    static bool buildMusicXmlFile (const upic::Page& page,
                                   double stepSeconds,
                                   juce::XmlElement& out,
                                   ExportReport& report);
    static juce::String musicXmlText (const juce::XmlElement& score);

    // The File-menu commands: choose a target and write it as a job.
    void exportMidiWithDialog();
    void exportMusicXmlWithDialog();

    // The export inspector: the projection's losses before anything is
    // written, plus what neither format can carry. The text is pure (the
    // self-test checks it); the panel opens with the two export commands.
    static juce::String exportInspectorText (const upic::Page& page,
                                             double stepSeconds,
                                             const std::vector<ExportLine>& lines,
                                             const ExportReport& report);
    void showExportInspector();

    // The sample decode, off the message thread: the file is decoded into
    // the import, and the message thread installs it in the slot.
    struct SampleImport
    {
        juce::String name;
        upic::LoadedSample sample;
    };
    static bool decodeSampleFile (const juce::File& f, SampleImport& out, juce::String& error);
    void installSample (int slotIndex, SampleImport&& import);   // message thread

    // v1.20 (wave 18): the live reverse - the frozen segment the shifter
    // reads (mirrored in time) and the state of the effect.
    const juce::AudioBuffer<float>& reversePlaybackBuffer() const { return revBuf[revPlayIdx]; }
    int reverseBufferFrames() const { return revBufFrames.load(std::memory_order_relaxed); }
    bool reverseIsOn() const { return revLiveOn.load(std::memory_order_relaxed); }

    // v1.23 (wave 20): the MIDI foundation, for the selftest.
    MidiHub& midiHub() { return midi; }

    // v1.29: the OSC scrub receiver (phone/MobMuPlat).
    bool oscIsListening() const { return osc.isListening(); }
    int oscPortForTest() const { return osc.getPort(); }
    int oscMulticastPortForTest() const { return osc.getMulticastPort(); }
    juce::String oscMulticastGroupForTest() const { return osc.getMulticastGroup(); }
    bool settingsVisibleForTest() const { return settingsOverlay.isVisible(); }
    bool oscEnabledForTest() const { return osc.isEnabled(); }
    // WP7: the host-preparation generation is current only after the
    // message thread has applied the requested rate and block size.
    // R6.4: the generations have one owner now (`Source/AudioRuntime.h`).
    bool audioPreparationIsCurrentForTest() const
    {
        return audioRuntime.audioIsPrepared();
    }
    std::uint64_t audioPreparationGenerationForTest() const
    { return audioRuntime.publishedGeneration(); }
    // R6.4: the host's request, before the message thread applies it. It is
    // what tells a pending preparation from one that was never asked for.
    std::uint64_t audioRequestedPreparationGenerationForTest() const
    { return audioRuntime.requestedGeneration(); }
    double pageDurationForTest() const { return curPage().durationSec; }
    // v1.33: the page's four spaces and an arc's space, so the selftest can
    // check that the controls really reach the model.
    int pageSpaceForTest (int i) const { return curPage().spaces[(size_t) juce::jlimit (0, 3, i)]; }
    // WP1: the drawn tables, through the same paths the Table... button and
    // the editor use.
    bool spaceDefEditableForTest (int i) const
    { return curPage().spaceDefs[(size_t) juce::jlimit (0, 3, i)].editable; }
    int spaceDefPointCountForTest (int i) const
    { return (int) curPage().spaceDefs[(size_t) juce::jlimit (0, 3, i)].points.size(); }
    bool freqTableOpenForTest() const { return freqTableEd.isVisible(); }
    int freqTablePageForTest() const { return freqTablePage; }
    int freqTableSpaceForTest() const { return freqTableSpace; }
    // WP7: the frequency table's destination is captured at open time. The
    // test moves the current page afterwards to prove that an import still
    // lands in the captured page/space.
    void setCurrentPageForTest (int page)
    {
        currentPage = juce::jlimit (0, juce::jmax (0, (int) pages.size() - 1), page);
    }
    bool pageSpaceDefEditableForTest (int page, int space) const
    {
        if (page < 0 || page >= (int) pages.size()) return false;
        return pages[(size_t) page].spaceDefs[(size_t) juce::jlimit (0, 3, space)].editable;
    }
    int pageSpaceDefPointCountForTest (int page, int space) const
    {
        if (page < 0 || page >= (int) pages.size()) return -1;
        return (int) pages[(size_t) page].spaceDefs[(size_t) juce::jlimit (0, 3, space)].points.size();
    }
    void openFreqTableForTest (int s) { showFreqTableEditor (s); }
    void commitFreqTableCurveForTest (const std::vector<upic::TablePoint>& pts)
    { freqTableEd.commitCurveForTest (pts); }
    void commitFreqTableFlagsForTest() { freqTableEd.commitFlagsForTest(); }
    // WP2: the amplitude table bank, through the paths the UI uses.
    int ampTableCountForTest() const { return (int) ampTables.size(); }
    int ampTableIdAtForTest (int i) const
    { return (i >= 0 && i < (int) ampTables.size()) ? ampTables[(size_t) i].id : -1; }
    float ampTableValueForTest (int i, float x) const
    { return (i >= 0 && i < (int) ampTables.size()) ? ampTables[(size_t) i].valueAt (x) : x; }
    int arcAmpTableIdForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.amplitudeTableId;
        return -2;
    }
    bool ampTableEditorOpenForTest() const { return ampTableEd.isVisible(); }
    void openAmpTableEditorForTest() { showAmpTableEditor(); }
    void ampTableDrawForTest (const std::vector<upic::EnvPoint>& pts)
    { ampTableEd.drawCurveForTest (pts); }
    void ampTableSelectForTest (int index) { ampTableEd.selectRowForTest (index); }
    void ampTableAssignForTest (int id) { applyAmpTableToSelection (id); }
    void ampTableNewForTest() { ampTableEd.newForTest(); }
    void ampTableDeleteForTest() { ampTableEd.deleteForTest(); }
    void ampTableDuplicateForTest() { ampTableEd.duplicateForTest(); }
    void ampTableRenameForTest (const juce::String& n) { ampTableEd.renameForTest (n); }
    // WP3: the groups, through the panel's commands.
    int groupCountForTest() const { return (int) curPage().groups.size(); }
    int channelCountForTest() const { return (int) channels.size(); }
    int channelIdAtForTest (int i) const { return (i >= 0 && i < (int) channels.size()) ? channels[(size_t) i].id : -1; }
    float channelGainAtForTest (int i) const { return (i >= 0 && i < (int) channels.size()) ? channels[(size_t) i].gain : -1.0f; }
    int channelEnvelopePointsAtForTest (int i) const { return (i >= 0 && i < (int) channels.size()) ? (int) channels[(size_t) i].envelope.size() : -1; }
    // --- WP6.4 test accessors ---
    bool channelMutedAtForTest (int i) const { return i >= 0 && i < (int) channels.size() && channels[(size_t) i].muted; }
    bool channelSoloAtForTest (int i) const { return i >= 0 && i < (int) channels.size() && channels[(size_t) i].solo; }
    bool channelPanelOpenForTest() const { return channelPanel != nullptr && channelPanel->isVisible(); }
    void openChannelPanelForTest() { showChannelPanel(); }
    void closeChannelPanelForTest() { closeChannelPanel(); }
    void channelNewForTest() { if (channelPanel != nullptr) channelPanel->newForTest(); }
    void channelDeleteForTest() { if (channelPanel != nullptr) channelPanel->deleteForTest(); }
    void channelSelectForTest (int i) { if (channelPanel != nullptr) channelPanel->selectForTest (i); }
    void channelMuteForTest (bool on) { if (channelPanel != nullptr) channelPanel->muteForTest (on); }
    void channelSoloForTest (bool on) { if (channelPanel != nullptr) channelPanel->soloForTest (on); }
    void channelGainForTest (float v) { if (channelPanel != nullptr) channelPanel->gainForTest (v); }
    void channelGainDragStartForTest() { if (channelPanel != nullptr) channelPanel->gainDragStartForTest(); }
    void channelGainDragEndForTest() { if (channelPanel != nullptr) channelPanel->gainDragEndForTest(); }
    void channelCurveForTest (const std::vector<upic::EnvPoint>& pts) { if (channelPanel != nullptr) channelPanel->curveForTest (pts); }
    void channelRenameForTest (const juce::String& n) { if (channelPanel != nullptr) channelPanel->renameForTest (n); }
    void channelAssignForTest (int id) { setChannelOnSelection (id); }
    // L3: the mixer list's scroll position (the first visible row).
    int channelListScrollForTest() const
    { return channelPanel != nullptr ? channelPanel->listScrollForTest() : 0; }
    int channelListVisibleRowsForTest() const
    { return channelPanel != nullptr ? channelPanel->visibleRowsForTest() : 0; }
    void channelListScrollForTest (int row)
    { if (channelPanel != nullptr) channelPanel->scrollListToForTest (row); }
    // --- end WP6.4 ---
    int arcChannelForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.channelId;
        return -2;
    }
    // The toolbar's combo boxes, so the selftest can check that they follow
    // the selected arc.
    int channelBoxSelectionForTest() const { return channelBox.getSelectedId(); }
    int ampTableBoxSelectionForTest() const { return ampTableBox.getSelectedId(); }
    int arcModBoxSelectionForTest() const { return arcModBox.getSelectedId(); }
    int arcModTargetSelectionForTest() const { return arcModTgtBox.getSelectedId(); }
    int groupIdAtForTest (int i) const
    { return (i >= 0 && i < (int) curPage().groups.size()) ? curPage().groups[(size_t) i].id : -1; }
    int groupMemberCountAtForTest (int i) const
    { return (i >= 0 && i < (int) curPage().groups.size()) ? (int) curPage().groups[(size_t) i].arcIds.size() : -1; }
    int arcGroupIdForTest (int arcId) const
    {
        for (auto& g : curPage().groups)
            for (int aid : g.arcIds) if (aid == arcId) return g.id;
        return -1;
    }
    bool groupPanelOpenForTest() const { return groupPanel.isVisible(); }
    void openGroupPanelForTest() { showGroupPanel(); }
    void groupNewForTest() { groupPanel.newForTest(); }
    void groupDeleteForTest() { groupPanel.deleteForTest(); }
    void groupAddSelForTest() { groupPanel.addSelForTest(); }
    void groupRemoveSelForTest() { groupPanel.removeSelForTest(); }
    void groupSelectMembersForTest() { groupPanel.selectMembersForTest(); }
    void groupMuteForTest (bool on) { groupPanel.setMuteForTest (on); }
    void groupSoloForTest (bool on) { groupPanel.setSoloForTest (on); }
    void groupGainForTest (float v) { groupPanel.setGainForTest (v); }
    void groupTransposeForTest (double v) { groupPanel.setTransposeForTest (v); }
    void groupOverrideForTest (int kind, int id) { groupPanel.setOverrideForTest (kind, id); }
    void groupRenameForTest (const juce::String& n) { groupPanel.renameForTest (n); }
    int selectedGroupIdForTest() const { return document.selection().group; }
    // R3.3: the rest of the selection - the amplitude table, the sample
    // slot, the mixer channel and the arc the canvas points at. The suite
    // that pins the selection model's contract reads them here.
    int selectedAmpTableIdForTest() const { return document.selection().ampTable; }
    int selectedSampleSlotForTest() const { return document.selection().sampleSlot; }
    int selectedChannelIdForTest() const { return document.selection().channel; }
    int selectedArcIdForTest() const { return document.selection().arc; }
    int selectedArcIdsCountForTest() const { return (int) document.selection().arcSelection.size(); }
    // WP4: the sequences.
    int seqCountForTest() const { return (int) sequences.size(); }
    int seqIdAtForTest (int i) const
    { return (i >= 0 && i < (int) sequences.size()) ? sequences[(size_t) i].id : -1; }
    int seqPointCountAtForTest (int i) const
    { return (i >= 0 && i < (int) sequences.size()) ? (int) sequences[(size_t) i].points.size() : -1; }
    juce::String seqNameAtForTest (int i) const
    { return (i >= 0 && i < (int) sequences.size()) ? sequences[(size_t) i].name : juce::String(); }
    bool seqLoopAtForTest (int i) const
    { return i >= 0 && i < (int) sequences.size() && sequences[(size_t) i].loop; }
    int selectedSeqIdForTest() const { return document.selection().sequence; }
    bool seqRecordingForTest() const { return seqRecording; }
    bool seqPlayActiveForTest() const { return seqPlayActive.load(); }
    bool seqPanelOpenForTest() const { return seqPanel.isVisible(); }
    void openSeqPanelForTest() { showSequencePanel(); }
    void seqRecordToggleForTest() { seqPanel.recordForTest(); }
    void seqPlayToggleForTest() { seqPanel.playForTest(); }
    void seqClearForTest() { seqPanel.clearForTest(); }
    void seqLoopToggleForTest() { seqPanel.loopForTest(); }
    void seqSelectPointForTest (int i) { seqPanel.selectPointForTest (i); }
    void seqTrimForTest() { seqPanel.trimForTest(); }
    void seqReplaceForTest() { seqPanel.replaceForTest(); }
    void seqDragPointForTest (int i, double t, int page, double pos)
    { seqPanel.dragPointForTest (i, t, page, pos); }
    void seqAppendForTest (double t, int page, double pos)
    { sequenceAppendRecorderPoint (t, page, pos); }
    double seqPointTAtForTest (int i, int j) const
    { return (i >= 0 && i < (int) sequences.size() && j >= 0 && j < (int) sequences[(size_t) i].points.size()) ? sequences[(size_t) i].points[(size_t) j].t : -1.0; }
    int seqPointPageAtForTest (int i, int j) const
    { return (i >= 0 && i < (int) sequences.size() && j >= 0 && j < (int) sequences[(size_t) i].points.size()) ? sequences[(size_t) i].points[(size_t) j].page : -1; }
    double seqPointPosAtForTest (int i, int j) const
    { return (i >= 0 && i < (int) sequences.size() && j >= 0 && j < (int) sequences[(size_t) i].points.size()) ? sequences[(size_t) i].points[(size_t) j].pos : -1.0; }
    bool groupMutedAtForTest (int i) const
    { return i >= 0 && i < (int) curPage().groups.size() && curPage().groups[(size_t) i].muted; }
    bool groupSoloAtForTest (int i) const
    { return i >= 0 && i < (int) curPage().groups.size() && curPage().groups[(size_t) i].solo; }
    float groupGainAtForTest (int i) const
    { return i >= 0 && i < (int) curPage().groups.size() ? curPage().groups[(size_t) i].gain : -1.0f; }
    double groupTransposeAtForTest (int i) const
    { return i >= 0 && i < (int) curPage().groups.size() ? curPage().groups[(size_t) i].transposeSemitones : 0.0; }
    // --- WP8: the performance view ---
    bool perfViewOpenForTest() const { return perfView.isVisible(); }
    void openPerfViewForTest() { showPerformanceView(); }
    void closePerfViewForTest() { closePerformanceView(); }
    void perfSetPageForTest (int page) { perfView.setPageForTest (page); }
    int perfSelectedPageForTest() const { return perfView.selectedPageForTest(); }
    void perfSetScrubForTest (bool on) { perfView.setScrubForTest (on); }
    void perfSetReverseForTest (bool on) { perfView.setReverseForTest (on); }
    void perfSetLoopForTest (bool on) { perfView.setLoopForTest (on); }
    void perfSetTempoForTest (double bpm) { perfView.setTempoForTest (bpm); }
    void perfSetGroupMuteForTest (int i, bool on) { perfView.setGroupMuteForTest (i, on); }
    void perfSetGroupSoloForTest (int i, bool on) { perfView.setGroupSoloForTest (i, on); }
    void perfSetGroupGainForTest (int i, float v) { perfView.setGroupGainForTest (i, v); }
    void perfSetGroupTransposeForTest (int i, double v) { perfView.setGroupTransposeForTest (i, v); }
    void perfRecordForTest() { perfView.recordForTest(); }
    void perfPlayForTest() { perfView.playForTest(); }
    void perfLoopForTest() { perfView.loopForTest(); }
    int perfTrajectoryPointsForTest() const { return perfView.trajectoryPointCount(); }
    void perfAddTrajectoryPointForTest (int page, double pos, double t)
    { perfView.addTrajectoryPoint (page, pos, t); }
    bool scrubAuditionForTest() const { return scrubAudition; }
    bool loopPageForTest() const { return loopPage; }
    double pageTempoForTest() const { return curPage().tempoBpm; }
    int currentPageForTest() const { return currentPage; }
    int arcModulatorForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.modulatorArcId;
        return -2;
    }
    int arcModTargetForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.modTarget;
        return -1;
    }
    double arcModDepthForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.modArcDepth;
        return -1.0;
    }
    void modApplyForTest (int modId, int target, double depth)
    { setModOnSelection (modId, target, depth); }
    int groupOverrideAtForTest (int i, int kind) const
    {
        if (i < 0 || i >= (int) curPage().groups.size()) return -2;
        const auto& g = curPage().groups[(size_t) i];
        return kind == 0 ? g.waveformId : (kind == 1 ? g.envelopeId
                                  : (kind == 2 ? g.amplitudeTableId : g.channelId));
    }
    int arcSpaceForTest (int arcId) const
    {
        for (auto& a : curPage().arcs) if (a.id == arcId) return a.space;
        return -1;
    }
    double pageWarpForTest() const { return curPage().warp; }
    // v1.33.4 (H13): the page's arc count and the last status message, so
    // the selftest can check that the editor refuses the arc that does not
    // fit and that the loader says what it had to drop.
    int arcCountForTest() const { return (int) curPage().arcs.size(); }
    int nextArcIdForTest() const { return curPage().nextArcId; }
    ScoreEditor& scoreEditorForTest() { return score; }
    bool waveFromSelectedSlotForTest() { return waveFromSelectedSlot(); }
    int zoneCountForTest() const { return (int) curPage().zones.size(); }
    int pageCountForTest() const { return (int) pages.size(); }
    // P0.1f: the pages' own identity (the id is not the index).
    int pageIdForTest (int index) const;
    int pageCountWithIdsForTest() const;
    juce::String flashMessageForTest() const { return flashMsg; }
    // --- F2/F3: the wavetable and envelope libraries ---
    int waveformCountForTest() const { return (int) waveforms.size(); }
    int envelopeCountForTest() const { return (int) envelopes.size(); }
    int selectedWaveformIdForTest() const { return document.selection().wave; }
    int selectedEnvelopeIdForTest() const { return document.selection().envelope; }
    int waveformIdForTest (int i) const
    {
        return i >= 0 && i < (int) waveforms.size() ? waveforms[(size_t) i].id : -1;
    }
    int envelopeIdForTest (int i) const
    {
        return i >= 0 && i < (int) envelopes.size() ? envelopes[(size_t) i].id : -1;
    }
    juce::String waveformNameForTest (int i) const
    {
        return i >= 0 && i < (int) waveforms.size() ? waveforms[(size_t) i].name : juce::String();
    }
    juce::String envelopeNameForTest (int i) const
    {
        return i >= 0 && i < (int) envelopes.size() ? envelopes[(size_t) i].name : juce::String();
    }
    float waveformSampleForTest (int id, int i) const
    {
        for (const auto& w : waveforms)
            if (w.id == id && i >= 0 && i < (int) w.samples.size())
                return w.samples[(size_t) i];
        return 0.0f;
    }
    int waveformUseCountForTest (int id) const { return waveUseCount (id); }
    int envelopeUseCountForTest (int id) const { return envelopeUseCount (id); }
    // F2/F3: the library manager's own state (the UI checks) and the arc
    // references (the delete tests).
    void selectWaveformForTest (int id)
    {
        document.selection().wave = id;
        waveEd.bind (&waveforms, &document.selection().wave, [this]{ markModelChanged(); });
        refreshBoxes();
        pushVoice();
    }
    void selectEnvelopeForTest (int id)
    {
        document.selection().envelope = id;
        envEd.bind (&envelopes, &document.selection().envelope, [this]{ markModelChanged(); });
        refreshBoxes();
        pushVoice();
    }
    int selectedLibraryWaveForTest() const { return waveLib.selectedAssetId(); }
    int selectedLibraryEnvelopeForTest() const { return envLib.selectedAssetId(); }
    int libraryWaveItemCountForTest() const { return waveLib.itemCountForTest(); }
    int libraryEnvelopeItemCountForTest() const { return envLib.itemCountForTest(); }
    int libraryWaveUsesForTest (int index) const { return waveLib.usesForTest (index); }
    int libraryEnvelopeUsesForTest (int index) const { return envLib.usesForTest (index); }
    bool waveLibraryRenameModeForTest() const { return waveLib.isRenameModeForTest(); }
    bool waveLibraryDeleteModeForTest() const { return waveLib.isDeleteModeForTest(); }
    bool envLibraryRenameModeForTest() const { return envLib.isRenameModeForTest(); }
    bool envLibraryDeleteModeForTest() const { return envLib.isDeleteModeForTest(); }
    // WP7: the user-library half of the two managers. The tests switch the
    // source, publish and import through the same paths the buttons use.
    void libraryWaveSourceForTest (bool user) { waveLib.setSourceForTest (user); }
    void libraryEnvelopeSourceForTest (bool user) { envLib.setSourceForTest (user); }
    int libraryWaveUserItemCountForTest() const { return waveLib.userItemCountForTest(); }
    int libraryEnvelopeUserItemCountForTest() const { return envLib.userItemCountForTest(); }
    juce::String libraryWaveUserFileForTest() const { return waveLib.selectedFileNameForTest(); }
    juce::String libraryEnvelopeUserFileForTest() const { return envLib.selectedFileNameForTest(); }
    void libraryWaveSelectUserForTest (int index)
    { waveLib.selectIndexForTest (index); }
    void libraryEnvelopeSelectUserForTest (int index)
    { envLib.selectIndexForTest (index); }
    bool libraryPublishWaveForTest() { return libraryPublishWave(); }
    bool libraryImportWaveForTest() { return libraryImportWave(); }
    bool libraryPublishEnvelopeForTest() { return libraryPublishEnvelope(); }
    bool libraryImportEnvelopeForTest() { return libraryImportEnvelope(); }
    // Transaction-exact variants: these use the same one beginEdit/endEdit
    // boundary as the manager's Import button.
    bool libraryImportWaveTransactionForTest()
    { beginEdit ("Import the wavetable"); const bool ok = libraryImportWave(); endEdit(); return ok; }
    bool libraryImportEnvelopeTransactionForTest()
    { beginEdit ("Import the envelope"); const bool ok = libraryImportEnvelope(); endEdit(); return ok; }
    bool libraryImportAmpTableTransactionForTest()
    { beginEdit ("Import the amplitude table"); const bool ok = libraryImportAmpTable(); endEdit(); return ok; }
    bool libraryImportFreqTableTransactionForTest()
    { beginEdit ("Import the frequency table"); const bool ok = libraryImportFreqTable(); endEdit(); return ok; }
    bool libraryImportSequenceTransactionForTest()
    { beginEdit ("Import the performance sequence"); const bool ok = libraryImportSequence(); endEdit(); return ok; }

    void libraryAmpTableSourceForTest (bool user)
    { ampTableEd.library.setSourceForTest (user); }
    void libraryFreqTableSourceForTest (bool user)
    { freqTableEd.library.setSourceForTest (user); }
    void librarySequenceSourceForTest (bool user)
    { seqPanel.library.setSourceForTest (user); }
    int libraryAmpTableUserItemCountForTest() const
    { return ampTableEd.library.userItemCountForTest(); }
    int libraryFreqTableUserItemCountForTest() const
    { return freqTableEd.library.userItemCountForTest(); }
    int librarySequenceUserItemCountForTest() const
    { return seqPanel.library.userItemCountForTest(); }
    int libraryAmpTableItemCountForTest() const
    { return ampTableEd.library.itemCountForTest(); }
    int libraryFreqTableItemCountForTest() const
    { return freqTableEd.library.itemCountForTest(); }
    int librarySequenceItemCountForTest() const
    { return seqPanel.library.itemCountForTest(); }
    juce::String libraryAmpTableUserFileForTest() const
    { return ampTableEd.library.selectedFileNameForTest(); }
    juce::String libraryFreqTableUserFileForTest() const
    { return freqTableEd.library.selectedFileNameForTest(); }
    juce::String librarySequenceUserFileForTest() const
    { return seqPanel.library.selectedFileNameForTest(); }
    void libraryAmpTableSelectUserForTest (int index)
    { ampTableEd.library.selectIndexForTest (index); }
    void libraryFreqTableSelectUserForTest (int index)
    { freqTableEd.library.selectIndexForTest (index); }
    void librarySequenceSelectUserForTest (int index)
    { seqPanel.library.selectIndexForTest (index); }
    bool libraryPublishAmpTableForTest() { return libraryPublishAmpTable(); }
    bool libraryPublishFreqTableForTest() { return libraryPublishFreqTable(); }
    bool libraryPublishSequenceForTest() { return libraryPublishSequence(); }
    bool libraryImportAmpTableForTest() { return libraryImportAmpTable(); }
    bool libraryImportFreqTableForTest() { return libraryImportFreqTable(); }
    bool libraryImportSequenceForTest() { return libraryImportSequence(); }
    void refreshUserLibraryForTest (upic::UserAssetKind kind)
    { refreshUserLibraryBoxes (kind); }
    juce::String lastUserLibraryFailureTextForTest() const
    { return lastUserLibraryFailureText; }

    // WP7: the sample extraction panel and a synthetic material for its
    // checks. The material is installed exactly like a decoded file.
    bool sampleExtractPanelOpenForTest() const
    { return sampleExtractPanel != nullptr && sampleExtractPanel->isVisible(); }
    // WP7: the overlay closes with Escape, like the other editors.
    bool sampleExtractEscapeForTest()
    {
        if (sampleExtractPanel == nullptr) return false;
        return sampleExtractPanel->keyPressed (
            juce::KeyPress (juce::KeyPress::escapeKey));
    }
    void openSampleExtractForTest() { openSampleExtractPanel(); }
    void closeSampleExtractForTest() { closeSampleExtractPanel(); }
    void sampleExtractDetectForTest()
    {
        if (sampleExtractPanel == nullptr) return;
        // Use the panel's command callback, not the analysis method alone:
        // the real Detect button also refreshes the published preview route.
        if (sampleExtractPanel->onDetect) sampleExtractPanel->onDetect();
        else sampleExtractPanel->analyse();
    }
    void sampleExtractAlignForTest()
    {
        if (sampleExtractPanel == nullptr) return;
        if (sampleExtractPanel->onAlign) sampleExtractPanel->onAlign();
        else sampleExtractPanel->alignCycle();
    }
    void sampleExtractPreviewForTest() { previewSampleExtract(); }
    void cancelSampleExtractPreviewGenerationForTest (std::uint64_t generation)
    { cancelSampleExtractPreviewGeneration (generation); }
    // WP7: the ordinary routes are cancelled on their own (a model
    // replacement, a transport start). The helper must never take the
    // extraction route with it.
    void cancelOrdinaryPreviewRoutesForTest() { previewRouter.cancelOrdinary(); }
    bool sampleExtractPreviewUsesCycleForTest() const
    { return sampleExtractPanel != nullptr && sampleExtractPanel->isPreviewExtracted(); }
    bool sampleExtractPreviewActiveForTest() const
    { return sampleExtractPreviewState.route != SampleExtractRoute::none; }
    SampleExtractRoute sampleExtractPreviewRouteForTest() const
    { return sampleExtractPreviewState.route; }
    uint64_t sampleExtractPreviewGenerationForTest() const
    { return sampleExtractPreviewState.generation; }
    int sampleExtractCycleLengthForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->cycleLengthForTest() : 0; }
    int sampleExtractCycleStartForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->cycleStartForTest() : 0; }
    int sampleExtractSourceSlotIdForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->sourceSlotIdForTest() : -1; }
    std::vector<upic::EnvPoint> sampleExtractEnvelopePointsForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->envelopePointsForTest()
                                           : std::vector<upic::EnvPoint>(); }
    int sampleExtractAnalysisChannelForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->analysisChannelForTest() : -1; }
    int sampleExtractSourceChannelCountForTest() const
    { return sampleExtractPanel != nullptr ? sampleExtractPanel->sourceChannelCountForTest() : 0; }
    void sampleExtractSelectChannelForTest (int channel)
    {
        if (sampleExtractPanel == nullptr) return;
        sampleExtractPanel->setSourceChannelForTest (channel);
        if (sampleExtractPanel->isPreviewOn())
            restartSampleExtractPreview();
    }
    bool sampleExtractPreviewRequestedExtractedForTest() const
    { return sampleExtractPanel != nullptr
          && sampleExtractPanel->previewRequestedExtractedForTest(); }
    int sampleExtractPreviewWaveSizeForTest() const
    { return sampleExtractPanel != nullptr
          ? (int) sampleExtractPanel->previewWaveformForTest().samples.size() : 0; }
    float sampleExtractPreviewWaveSampleForTest (int i) const
    {
        if (sampleExtractPanel == nullptr) return 0.0f;
        const auto& samples = sampleExtractPanel->previewWaveformForTest().samples;
        return i >= 0 && i < (int) samples.size() ? samples[(size_t) i] : 0.0f;
    }
    void sampleExtractSetEnvelopeModeForTest (upic::EnvelopeMode mode)
    { if (sampleExtractPanel) sampleExtractPanel->setEnvelopeModeForTest (mode); }
    bool setSampleSlotForTest (int slotIndex, const juce::AudioBuffer<float>& data, double sampleRate);
    bool sampleTrimForTest (int startFrame, int endFrame)
    { return waveEd.trimSampleForTest (startFrame, endFrame); }
    void sampleReverseForTest()
    {
        revBtn.setToggleState (! revBtn.getToggleState(), juce::dontSendNotification);
        revBtn.onClick();
    }
    void sampleMaterialModeForTest()
    {
        drawMatMode = 1;
        updateSampleView();
    }
    void sampleRefForTest (double hz)
    {
        drawMatMode = 1;
        refSlider.setValue (hz, juce::dontSendNotification);
        refSlider.onValueChange();
    }
    void sampleLevelForTest (double level)
    {
        levelSlider.setValue (level, juce::dontSendNotification);
        levelSlider.onValueChange();
    }
    bool sampleExtractPreviewMatchesWaveForTest (int waveId) const
    {
        if (sampleExtractPanel == nullptr) return false;
        const auto& preview = sampleExtractPanel->previewWaveformForTest();
        for (const auto& wave : waveforms)
        {
            if (wave.id != waveId || wave.samples.size() != preview.samples.size()) continue;
            return std::memcmp (wave.samples.data(), preview.samples.data(),
                                wave.samples.size() * sizeof (float)) == 0;
        }
        return false;
    }
    bool sampleExtractSnapshotMatchesPreviewForTest() const
    {
        if (sampleExtractPanel == nullptr
            || publishedSampleExtractPreview.state.route != SampleExtractRoute::extracted)
            return false;
        const auto& preview = sampleExtractPanel->previewWaveformForTest();
        // Read the isolated vector directly. The renderer's route accessor is
        // deliberately not part of this check: a renderer that accidentally
        // selected the piece's same-id wave must fail this test.
        const auto& routeWaves = publishedSampleExtractPreview.waves;
        if (routeWaves.size() != 1 || preview.samples.size() != routeWaves.front().samples.size())
            return false;
        return std::memcmp (preview.samples.data(), routeWaves.front().samples.data(),
                            preview.samples.size() * sizeof (float)) == 0;
    }
    bool sampleExtractSnapshotUsesSourceChannelForTest (int channel, int frame) const;
    bool sampleExtractRenderedMatchesIsolatedWaveForTest (
        const juce::AudioBuffer<float>& rendered, int blockSize) const;
    void sampleExtractScrubForTest (double timeSec)
    {
        if (score.onScrubPreview) score.onScrubPreview (timeSec);
    }
    void sampleExtractFreezeForTest (double timeSec)
    {
        if (score.onScrubFreezeStart) score.onScrubFreezeStart (timeSec);
    }
    void sampleExtractFreezeStopForTest()
    {
        if (score.onScrubFreezeStop) score.onScrubFreezeStop();
    }
    void sampleExtractFreezeCancelForTest()
    {
        if (score.onScrubFreezeCancel) score.onScrubFreezeCancel();
    }

    // WP7 route arbitration: force a route change immediately after the
    // audio callback has taken its snapshot. This reproduces the former
    // extraction/scrub race deterministically: the snapshot is still the old
    // one, while the route token and the ordinary-route flags are already
    // the new ones. -1 clears the override. The optional generation offset
    // lets the test force an old snapshot/new extraction-generation pair.
    void setAudioPreviewRouteOverrideForTest (int route, int generationOffset = 0)
    {
        const auto packed = route < 0
            ? ~std::uint64_t { 0 }
            : (static_cast<std::uint64_t> (static_cast<std::uint32_t> (route))
               | (static_cast<std::uint64_t> (
                      static_cast<std::uint32_t> (juce::jmax (0, generationOffset)))
                  << 32));
        audioPreviewRouteTestOverride.store (packed, std::memory_order_release);
    }
    // Selftest-only: make the next audio callback take the null-snapshot
    // path. This changes no handover pointer and is safe even if a host
    // callback is active; production code never retires a live snapshot
    // from the message thread.
    void setAudioPreviewSkipSnapshotForTest (bool skip)
    {
        audioPreviewSkipSnapshotForTest.store (skip, std::memory_order_relaxed);
    }
    AudioPreviewRoute audioPreviewRouteForTest() const
    {
        return previewRouter.route();
    }
    std::uint64_t audioPreviewRouteGenerationForTest() const
    {
        return previewRouter.routeGeneration();
    }
    std::uint64_t ordinaryPreviewGenerationForTest() const
    {
        return previewRouter.ordinaryGeneration();
    }
    // Selftest-only: pause the next ordinary route claim after it captures
    // its lifecycle epoch. The host boundary can then run before the claim
    // takes the route lock, making the stale-epoch rejection deterministic.
    void pauseNextAudioPreviewRouteClaimForTest()
    {
        audioPreviewRouteClaimPausedFlagForTest.store (false, std::memory_order_relaxed);
        audioPreviewRouteClaimResumeForTest.store (false, std::memory_order_relaxed);
        audioPreviewRouteClaimPauseRequestedForTest.store (true, std::memory_order_release);
    }
    bool audioPreviewRouteClaimPausedForTest() const
    {
        return audioPreviewRouteClaimPausedFlagForTest.load (std::memory_order_acquire);
    }
    void resumeAudioPreviewRouteClaimForTest()
    {
        audioPreviewRouteClaimResumeForTest.store (true, std::memory_order_release);
    }
    AudioPreviewRoute audioPreviewRouteSeenForTest() const
    {
        return audioPreviewRouteFromToken (audioPreviewRouteTokenSeenForTest.load (
            std::memory_order_acquire));
    }
    std::uint64_t audioPreviewRouteGenerationSeenForTest() const
    {
        return audioPreviewGenerationFromToken (audioPreviewRouteTokenSeenForTest.load (
            std::memory_order_acquire));
    }
    bool sampleExtractPublishedRouteIsNoneForTest() const
    {
        const auto state = publishedSampleExtractSnapshotState.load (
            std::memory_order_acquire);
        return static_cast<SampleExtractRoute> (state & 3u)
                 == SampleExtractRoute::none
            && (state & 4u) == 0;
    }
    bool scrubPreviewActiveForTest() const
    {
        return previewRouter.copyOrdinaryState().scrubActive;
    }
    bool scrubFreezeActiveForTest() const
    {
        return previewRouter.copyOrdinaryState().freezeActive;
    }
    int scrubPreviewRemainingForTest() const
    {
        return previewRouter.copyOrdinaryState().scrubRemaining;
    }
    double scrubFreezeStopAtForTest() const
    {
        return previewRouter.copyOrdinaryState().freezeStopAtMs;
    }
    double scrubFreezeTransitionStartForTest() const
    {
        return previewRouter.copyOrdinaryState().transitionStartMs;
    }
    double scrubFreezeTransitionEndForTest() const
    {
        return previewRouter.copyOrdinaryState().transitionEndMs;
    }
    std::uint64_t ordinaryPreviewCoherenceFailureCountForTest() const
    {
        return previewRouter.coherenceFailureCount();
    }
    // R6.3: the owner itself, so the shell's doors can be compared with the
    // router's state rather than with a second copy of it.
    const upic::PreviewRouter& previewRouterForTest() const { return previewRouter; }
    bool audioFreezeActiveForTest() const { return audioFreezeActive; }
    bool audioFreezeExpiredForTest() const { return audioFreezeExpired; }
    std::uint64_t audioFreezeGenerationForTest() const { return audioFreezeGeneration; }
    std::shared_ptr<std::atomic<bool>> audioPreviewCallbackGateClosedFlagForTest() const
    {
        // An aliasing shared_ptr: it keeps the gate alive and observes the
        // gate's own "closed" flag, so the production code carries one
        // allocation for the gate and no separate observer.
        const auto gate = audioRuntime.gate();
        if (gate == nullptr)
            return {};

        return std::shared_ptr<std::atomic<bool>> (gate, &gate->closed);
    }
    // R6.4: the owner itself, so the shell's doors can be compared with the
    // runtime's state rather than with a second copy of it.
    const upic::AudioRuntime& audioRuntimeForTest() const { return audioRuntime; }
    // R7.2: the device manager the app edits (the settings overlay) and the
    // device it opened. The stand-alone audio host owns both; the plugin
    // never opens a device.
    juce::AudioDeviceManager* deviceManagerForTest()
    {
        return standaloneAudioHost != nullptr ? &standaloneAudioHost->deviceManager() : nullptr;
    }
    juce::AudioIODevice* currentAudioDeviceForTest()
    {
        return standaloneAudioHost != nullptr ? standaloneAudioHost->currentDevice() : nullptr;
    }
    // R7.2: the host itself, so the suite can compare the adapter with the
    // app it drives.
    const upic::StandaloneAudioHost* standaloneAudioHostForTest() const noexcept
    {
        return standaloneAudioHost.get();
    }
    void sampleExtractFreezeStopAtForTest (double stopAtMs)
    { previewRouter.updateFreezeStop (stopAtMs); }
    int arcWaveformIdForTest (int arcId) const
    {
        for (const auto& a : curPage().arcs) if (a.id == arcId) return a.waveformId;
        return -1;
    }
    int arcEnvelopeIdForTest (int arcId) const
    {
        for (const auto& a : curPage().arcs) if (a.id == arcId) return a.envelopeId;
        return -1;
    }
    int arcPmIndexEnvForTest (int arcId) const
    {
        for (const auto& a : curPage().arcs) if (a.id == arcId) return a.pmIndexEnv;
        return -1;
    }
    int pageArcWaveformIdForTest (int page, int arcId) const
    {
        if (page < 0 || page >= (int) pages.size()) return -1;
        for (const auto& a : pages[(size_t) page].arcs) if (a.id == arcId) return a.waveformId;
        return -1;
    }
    int pageArcEnvelopeIdForTest (int page, int arcId) const
    {
        if (page < 0 || page >= (int) pages.size()) return -1;
        for (const auto& a : pages[(size_t) page].arcs) if (a.id == arcId) return a.envelopeId;
        return -1;
    }
    int pageArcPmIndexEnvForTest (int page, int arcId) const
    {
        if (page < 0 || page >= (int) pages.size()) return -1;
        for (const auto& a : pages[(size_t) page].arcs) if (a.id == arcId) return a.pmIndexEnv;
        return -1;
    }
    void selectArcsForTest (const std::vector<int>& ids) { score.setSelectedArcs (ids); }
    // The same selection, but the toolbar's combos are brought in line with
    // it - the selection callback the score editor fires when the user
    // clicks an arc. The plain selectArcsForTest deliberately does NOT do
    // that: the existing checks drive the model, not the toolbar.
    void selectArcsAndSyncForTest (const std::vector<int>& ids)
    {
        score.setSelectedArcs (ids);
        document.selection().arc = score.getSelectedArc();
        document.selection().arcSelection = score.getSelectedArcs();
        syncControlsToArc (document.selection().arc);
    }
    int selectedArcCountForTest() const { return (int) score.getSelectedArcs().size(); }

    // --- WP8: the test hooks for the geometric transforms ---
    void setTransformScopeForTest (int scope, int groupId)
    {
        transformScope = (TransformScope) scope;
        transformGroupId = groupId;
    }
    int transformScopeForTest() const { return (int) transformScope; }
    int transformGroupForTest() const { return transformGroupId; }
    bool transformArcsForTest (int op) { return transformArcs (op); }

    // --- WP9: the test hooks for the Convert As commands ---
    bool convertAsForTest (int op) { return convertAs (op); }
    // The number of the space whose table was drawn last (or -1).
    int convertedTableSpaceForTest() const { return convertedTableSpace; }
    // The points of an envelope, so a check can compare them.
    std::vector<upic::EnvPoint> envelopePointsForTest (int index) const
    {
        const juce::ScopedLock l (dataLock);
        if (index < 0 || index >= (int) envelopes.size()) return {};
        return envelopes[(size_t) index].points;
    }
    // The drawn table of a space (the x and the log2 Hz), so a check can
    // compare it.
    std::vector<upic::TablePoint> spaceTableForTest (int space) const
    {
        const juce::ScopedLock l (dataLock);
        const auto& def = curPage().spaceDefs[(size_t) juce::jlimit (0, 3, space)];
        return def.points;
    }
    // The points of an arc (the times and the pitches, in pairs), so a check
    // can compare them exactly.
    std::vector<double> arcPointsForTest (int arcId) const
    {
        std::vector<double> out;
        for (const auto& a : curPage().arcs)
        {
            if (a.id != arcId) continue;
            for (const auto& p : a.points) { out.push_back (p.t); out.push_back (p.freq); }
            break;
        }
        return out;
    }

    // --- WP9: the multi-page workspace ---
    // Opens or closes the workspace. The workspace needs two pages to show
    // (each canvas shows a different one), so a piece with one page cannot
    // have one - the command says so and changes nothing.
    // The pages (and the split) can be given: that is how a piece's own
    // layout comes back.
    bool setWorkspaceOpen (bool on, const std::vector<int>& pageList = {},
                           double split = 0.5);
    bool workspaceOpenForTest() const { return workspaceOpen; }
    int workspaceCanvasCountForTest() const { return workspace.canvasCount(); }
    int workspacePageForCanvasForTest (int i) const { return workspace.pageForCanvas (i); }
    double workspaceSplitForTest() const { return workspace.getSplit(); }
    void setWorkspaceSplitForTest (double f) { workspace.setSplit (f); }
    // R3.5: the split is a drag - the command opens at the drag's start and
    // closes at its end, and the moves in between join it. The door drives
    // the whole drag, the way the mouse does.
    void workspaceSplitDragForTest (double f)
    {
        if (workspaceSplitter.onSplitStart) workspaceSplitter.onSplitStart();
        if (workspaceSplitter.onSplit) workspaceSplitter.onSplit (f);
        if (workspaceSplitter.onSplitEnd) workspaceSplitter.onSplitEnd();
    }
    int workspaceActiveCanvasForTest() const { return workspace.activeCanvas(); }
    int workspaceActivePageForTest() const { return workspace.getActivePage(); }
    // A canvas of the workspace (0 is the app's own canvas).
    ScoreEditor* workspaceCanvasForTest (int i) const { return workspace.canvas (i); }
    // The number of the arcs on a page (the workspace's canvases edit their
    // own pages, so a check can look at one without the other).
    int pageArcCountForTest (int page) const
    {
        if (page < 0 || page >= (int) pages.size()) return -1;
        return (int) pages[(size_t) page].arcs.size();
    }

    // --- F5 (2026-11-17): the toolbar's disclosure sections --------------
    // Every group has a disclosure toggle captioned with the group's name
    // (the "Scrub settings" pattern of the visual refinement): the toggle
    // is always visible, and it expands or collapses that group's controls.
    // The state is session state (the levels never enter the piece), and
    // the permanent strip keeps Menu, Play/Stop, the tool and Restore
    // visible whatever the groups do.
    enum class GroupLevel : int { expanded = 0, collapsed = 1 };
    void setGroupLevel (const juce::String& group, GroupLevel level);
    GroupLevel groupLevelFor (const juce::String& group) const;
    void restoreAllGroups();
    // The caption of a group's disclosure toggle.
    static juce::String groupCaption (const juce::String& group);
    // The session settings' value-tree round trip. The app persists it; the
    // selftest calls the two functions directly (no file is touched).
    juce::var sessionSettingsToVar() const;
    void sessionSettingsFromVar (const juce::var& v);
    static void setSessionSettingsPersistent (bool on);
    // --- UPIC-278: the device choices -------------------------------------
    // The app remembers the audio device and the MIDI input, so a restart
    // does not cost the choice again. The selftest never enables the
    // persistence, so the checks never read the user's settings file and
    // never open a saved device.
    juce::var deviceChoiceToVar() const;
    upic::device_settings::Choice currentDeviceChoice() const;
    void applyDeviceChoice (const upic::device_settings::Choice& choice);
    void loadDeviceChoice();
    void saveDeviceChoice() const;
    static bool sessionSettingsArePersistent() { return sessionSettingsPersistent; }
    // The permanent strip's controls, for the layout checks.
    juce::Rectangle<int> permanentStripBoundsForTest() const { return permanentStripBounds; }
    int toolbarRowCountForTest() const { return toolbarRows; }
    // v1.33.4 (H7): the global pitch modes (they change the sound, so the
    // selftest checks that they survive a save and a load)
    int samplePitchModeForTest() const { return engine.getSamplePitchMode(); }
    int livePitchModeForTest() const { return engine.getLivePitchMode(); }
    double playheadForTest() const { return playheadSec; }
    double publishedPlayheadForTest() const
    {
        return playheadPublished.load (std::memory_order_relaxed);
    }
    // v1.33.4 (M24): the peak the input tap saw on a channel - the plugin
    // smoke test checks that the host's right input channel reaches the app
    // even when the host's output is mono.
    float inputTapPeakForTest (int channel) const;
    bool externalScrubActiveForTest() const { return externalScrubActive; }
    // --- F1: the transport state machine (2026-11-17) ---
    // Stopped -> Starting (Play) -> Playing; Playing -> Stopping (Stop) ->
    // Stopped. Play while Starting/Playing is a no-op; Stop while Stopped/
    // Stopping is a no-op; Play while Stopping cancels the fade with the
    // same gain envelope. The audio thread completes the two edges.
    //
    // R6.1: the states and the table now live in the machine
    // (`Source/TransportStateMachine.h`). The shell keeps the gain envelope,
    // the engine reset, the playhead and the button; the machine says what
    // a request does and holds the one atomic.
    using TransportState = upic::TransportState;
    bool isPlayingForTest() const { return transportActive(); }
    bool transportStoppingForTest() const { return transportMachine.stopping(); }
    // v1.33.4 (H3): the stop the app asked for is still running (the
    // fade-out) - the audio thread is the one that ends it.
    bool stopPendingForTest() const { return transportStopping(); }
    TransportState transportStateForTest() const { return transport(); }
    // R6.1: the machine's own state, read straight from the machine. The
    // shell's transport() must be this and nothing else.
    TransportState transportMachineStateForTest() const { return transportMachine.state(); }
    int engineResetCountForTest() const
    {
        return engineResetSerial.load (std::memory_order_relaxed);
    }
    int seekCountForTest() const
    {
        return seekSerial.load (std::memory_order_relaxed);
    }
    int activeVoiceCountForTest() const { return engine.activeVoiceCountForTest(); }
    void startPlaybackForTest() { startPlayback(); }
    void stopPlaybackForTest() { stopPlayback(); }
    void seekPlayheadForTest (double t) { seekPlayhead (t); }
    void clickPlayForTest() { playBtn.onClick(); }
    void clickStopForTest() { stopBtn.onClick(); }
    void injectOscMessageForTest (const juce::OSCMessage& m) { osc.handleMessageForTest (m); }
    void updateExternalScrubForTest (double nowMs) { updateExternalScrub (nowMs); }
    // M6: the audio thread's mailbox. The selftest has no message loop, so
    // the timer that drains the mailbox never ticks: the test drains it by
    // hand, exactly as the timer does.
    void drainAudioMessagesForTest() { drainAudioMessages(); }
    // How many records are waiting in the mailbox (the producer's count
    // minus the consumer's).
    int pendingAudioMessagesForTest() const
    {
        const int w = audioMessageWrite.load (std::memory_order_acquire);
        const int r = audioMessageRead.load (std::memory_order_acquire);
        return (w >= r) ? (w - r) : (w + kAudioMessageSlots - r);
    }
    // The number of records the mailbox has delivered to the message thread.
    int drainedAudioMessagesForTest() const { return audioMessagesDrained; }

    // v1.33.3: the toolbar cards, so the selftest can prove that every
    // toolbar control sits on a card (a wrapped group used to leave the
    // middle of its controls on the bare background).
    int toolbarCardCountForTest() const { return (int) toolbarGroups.size(); }
    juce::Rectangle<int> toolbarCardBoundsForTest (int i) const
    {
        return (i >= 0 && i < (int) toolbarGroups.size())
                 ? toolbarGroups[(size_t) i].area : juce::Rectangle<int>();
    }
    // v1.34.1: a card by its group name, so the layout checks do not depend
    // on where the packing put it.
    juce::Rectangle<int> toolbarCardBoundsForGroupForTest (const juce::String& name) const
    {
        for (auto& c : toolbarGroups)
            if (c.name == name) return c.area;
        return {};
    }
    // The card's place in the toolbar's card list, so the selftest can check
    // the ORDER the cards are in (-1 when the card is not there).
    int toolbarCardIndexForGroupForTest (const juce::String& name) const
    {
        for (int i = 0; i < (int) toolbarGroups.size(); ++i)
            if (toolbarGroups[(size_t) i].name == name) return i;
        return -1;
    }
    juce::Rectangle<int> toolbarBoundsForTest() const { return toolbarBounds; }

    // R5.6: the material inspector's binding - the roles the edge names and
    // the widgets the app gave them. The suite pins the two against each
    // other; the production code never reads the binding through this.
    int materialControlCountForTest() const
    {
        return (int) (sizeof (materialControls) / sizeof (materialControls[0]));
    }
    juce::Component* materialControlForTest (int role) const
    {
        if (role < 0 || role >= materialControlCountForTest()) return nullptr;
        return materialControls[(size_t) role].control;
    }
    juce::Component* materialControlLabelForTest (int role) const
    {
        if (role < 0 || role >= materialControlCountForTest()) return nullptr;
        return materialControls[(size_t) role].label;
    }

    // R5.7: the sieve panel's and the frequency inspector's bindings - the
    // roles the edges name and the widgets the app gave them. The suites pin
    // the two against each other; the production code never reads the
    // binding through this.
    int sieveControlCountForTest() const
    {
        return (int) (sizeof (sieveControls) / sizeof (sieveControls[0]));
    }
    juce::Component* sieveControlForTest (int role) const
    {
        if (role < 0 || role >= sieveControlCountForTest()) return nullptr;
        return sieveControls[(size_t) role].control;
    }
    juce::Component* sieveControlLabelForTest (int role) const
    {
        if (role < 0 || role >= sieveControlCountForTest()) return nullptr;
        return sieveControls[(size_t) role].label;
    }
    int frequencyControlCountForTest() const
    {
        return (int) (sizeof (frequencyControls) / sizeof (frequencyControls[0]));
    }
    juce::Component* frequencyControlForTest (int role) const
    {
        if (role < 0 || role >= frequencyControlCountForTest()) return nullptr;
        return frequencyControls[(size_t) role].control;
    }
    juce::Component* frequencyControlLabelForTest (int role) const
    {
        if (role < 0 || role >= frequencyControlCountForTest()) return nullptr;
        return frequencyControls[(size_t) role].label;
    }

    // R5.8: the sequence card's bindings - the roles the edge names and the
    // widgets the app gave them. The suite pins the two against each other.
    int sequenceControlCountForTest() const
    {
        return (int) (sizeof (sequenceControls) / sizeof (sequenceControls[0]));
    }
    juce::Component* sequenceControlForTest (int role) const
    {
        if (role < 0 || role >= sequenceControlCountForTest()) return nullptr;
        return sequenceControls[(size_t) role].control;
    }
    juce::Component* sequenceControlLabelForTest (int role) const
    {
        if (role < 0 || role >= sequenceControlCountForTest()) return nullptr;
        return sequenceControls[(size_t) role].label;
    }

    // R5.9: the channel card's and the modulation card's bindings - the roles
    // the edges name and the widgets the app gave them. The suites pin the
    // two against each other.
    int channelControlCountForTest() const
    {
        return (int) (sizeof (channelControls) / sizeof (channelControls[0]));
    }
    juce::Component* channelControlForTest (int role) const
    {
        if (role < 0 || role >= channelControlCountForTest()) return nullptr;
        return channelControls[(size_t) role].control;
    }
    juce::Component* channelControlLabelForTest (int role) const
    {
        if (role < 0 || role >= channelControlCountForTest()) return nullptr;
        return channelControls[(size_t) role].label;
    }
    int modulationControlCountForTest() const
    {
        return (int) (sizeof (modulationControls) / sizeof (modulationControls[0]));
    }
    juce::Component* modulationControlForTest (int role) const
    {
        if (role < 0 || role >= modulationControlCountForTest()) return nullptr;
        return modulationControls[(size_t) role].control;
    }
    juce::Component* modulationControlLabelForTest (int role) const
    {
        if (role < 0 || role >= modulationControlCountForTest()) return nullptr;
        return modulationControls[(size_t) role].label;
    }
    // R5.10: the sample material, the live input and the phase modulation
    // bindings. The suites pin the edge's roles against the app's widgets;
    // the production code never reads the binding through this.
    int sampleMaterialControlCountForTest() const
    {
        return (int) (sizeof (sampleMaterialControls) / sizeof (sampleMaterialControls[0]));
    }
    juce::Component* sampleMaterialControlForTest (int role) const
    {
        if (role < 0 || role >= sampleMaterialControlCountForTest()) return nullptr;
        return sampleMaterialControls[(size_t) role].control;
    }
    juce::Component* sampleMaterialControlLabelForTest (int role) const
    {
        if (role < 0 || role >= sampleMaterialControlCountForTest()) return nullptr;
        return sampleMaterialControls[(size_t) role].label;
    }
    int liveInputControlCountForTest() const
    {
        return (int) (sizeof (liveInputControls) / sizeof (liveInputControls[0]));
    }
    juce::Component* liveInputControlForTest (int role) const
    {
        if (role < 0 || role >= liveInputControlCountForTest()) return nullptr;
        return liveInputControls[(size_t) role].control;
    }
    juce::Component* liveInputControlLabelForTest (int role) const
    {
        if (role < 0 || role >= liveInputControlCountForTest()) return nullptr;
        return liveInputControls[(size_t) role].label;
    }
    int phaseModulationControlCountForTest() const
    {
        return (int) (sizeof (phaseModulationControls) / sizeof (phaseModulationControls[0]));
    }
    juce::Component* phaseModulationControlForTest (int role) const
    {
        if (role < 0 || role >= phaseModulationControlCountForTest()) return nullptr;
        return phaseModulationControls[(size_t) role].control;
    }
    juce::Component* phaseModulationControlLabelForTest (int role) const
    {
        if (role < 0 || role >= phaseModulationControlCountForTest()) return nullptr;
        return phaseModulationControls[(size_t) role].label;
    }

    // --- R1.2: the panels below the toolbar ------------------------------
    // The bottom half of the window, for the characterization suite that
    // runs before its geometry moves out of resized().
    juce::Rectangle<int> scoreBoundsForTest() const { return score.getBounds(); }
    bool scoreVisibleForTest() const { return score.isVisible(); }
    float layoutScaleForTest() const { return appLaf.uiScale; }
    juce::Rectangle<int> viewBarBoundsForTest() const { return viewBar.getBounds(); }
    bool viewBarVisibleForTest() const { return viewBar.isVisible(); }
    juce::Rectangle<int> waveEditorBoundsForTest() const { return waveEd.getBounds(); }
    bool waveEditorVisibleForTest() const { return waveEd.isVisible(); }
    juce::Rectangle<int> envelopeEditorBoundsForTest() const { return envEd.getBounds(); }
    bool envelopeEditorVisibleForTest() const { return envEd.isVisible(); }
    juce::Rectangle<int> waveLibraryBoundsForTest() const { return waveLib.getBounds(); }
    juce::Rectangle<int> envelopeLibraryBoundsForTest() const { return envLib.getBounds(); }
    juce::Rectangle<int> voiceLabelBoundsForTest() const { return voiceLab.getBounds(); }
    juce::Rectangle<int> voiceButtonBoundsForTest (int i) const
    {
        switch (i)
        {
            case 0: return assignBtn.getBounds();
            case 1: return delArcBtn.getBounds();
            case 2: return muteArcBtn.getBounds();
            case 3: return dupArcBtn.getBounds();
            case 4: return selectAllBtn.getBounds();
            default: return {};
        }
    }
    juce::Rectangle<int> arcListPanelBoundsForTest() const { return arcListPanel.getBounds(); }
    bool arcListPanelVisibleForTest() const { return arcListPanel.isVisible(); }
    // R3.5: the arc list's per-arc controls (the reverse and the mode).
    // The panel's own callbacks are the doors the rows use.
    void arcListReverseForTest (int page, int arcId, bool reversed)
    {
        if (arcListPanel.onReverseToggled)
            arcListPanel.onReverseToggled (page, arcId, reversed);
    }
    void arcListModeForTest (int page, int arcId, int mode)
    {
        if (arcListPanel.onModeChosen)
            arcListPanel.onModeChosen (page, arcId, mode);
    }
    juce::Rectangle<int> workspaceBoundsForTest() const { return workspace.getBounds(); }
    juce::Rectangle<int> workspaceSplitterBoundsForTest() const { return workspaceSplitter.getBounds(); }
    bool workspaceSplitterVisibleForTest() const { return workspaceSplitter.isVisible(); }
    void setEditorsVisibleForTest (bool wave, bool env)
    {
        showWaveEd = wave;
        showEnvEd = env;
        waveTog.setToggleState (wave, juce::dontSendNotification);
        envTog.setToggleState (env, juce::dontSendNotification);
        resized();
    }
    void setArcListVisibleForTest (bool on)
    {
        showArcList = on;
        arcListBtn.setToggleState (on, juce::dontSendNotification);
        arcListDirty = true;
        resized();
    }

    // --- R1.3: the overlay cards -----------------------------------------
    // The three in-app overlays (audio, MIDI + OSC settings, clear page)
    // for the characterization suite that runs before their geometry moves
    // out of layoutOverlays().
    void showAudioOverlayForTest();
    void showSettingsOverlayForTest();
    void showClearOverlayForTest();
    void closeOverlaysForTest();
    juce::Component* overlayForTest (const juce::String& which);
    juce::Rectangle<int> overlayCardRectForTest (const juce::String& which);

    // --- F4 (2026-11-17): the focus views --------------------------------
    // A focus view maximises one panel: the score, the wave editor or the
    // envelope editor. The permanent strip (Menu, Play/Stop, the tool and
    // Restore) stays, every other group and the other editors go, and
    // leaving the focus restores the layout exactly as it was - the panel
    // sizes, the scroll positions and the zoom levels are untouched.
    enum class FocusPanel : int { none = 0, score = 1, wave = 2, env = 3 };
    void setFocusedPanel (FocusPanel p);
    FocusPanel focusedPanelForTest() const { return focusedPanel; }
    bool focusActiveForTest() const { return focusedPanel != FocusPanel::none; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;
    void timerCallback() override;
    std::uint64_t scoreTimerRepaintRequestCountForTest() const
    { return scoreTimerRepaintRequestCount; }

    // The handoff relies on 64-bit atomics being lock-free; every JUCE 8 target
    // (Windows, macOS, arm64 Android) provides that. If a target ever does not,
    // fail the build rather than silently taking a lock on the audio thread.
    static_assert (std::atomic<uint64_t>::is_always_lock_free,
                   "the audio handoff requires lock-free 64-bit atomics");

private:
    // --- construction ---
    // v1.30 (5.3 refactor): the constructor used to be 1400 lines long. It
    // is now one call per group of controls, and each group lives in its
    // own method, in the order the groups appear in the window.
    void buildTransportControls();
    void buildViewToggles();
    void buildAudioOverlay();
    void buildSettingsOverlay();
    void buildClearOverlay();
    void buildLiveControls();
    void buildCombos();
    void buildToolbarControls();
    void buildMaterialControls();
    void buildSieveControls();
    void buildToolsControls();   // R5.7: the generator and the keyboard help
    void buildStepControls();
    void buildFrequencyControls();
    void buildArcListPanel();
    void buildMidiControls();
    void buildMaterialTabs();
    void buildPmControls();
    void buildSampleControls();
    void buildLiveInputControls();
    void buildScoreArea();
    void buildEditors();

    // Undo/redo restores the model, not the UI's bank selections. Keep a
    // selected asset selected when the restored piece still owns that id.
    void restoreHistorySelections (int waveId, int envelopeId, int ampTableId,
                                   int sequenceId, int sampleSlotIndex);

    // R3.2: the document session's restore door. The piece is replaced
    // through the normal loader, so the same checks and the same limits
    // apply to an undone piece as to a loaded one - and the selection and
    // the transport are read before the piece is replaced and put back with
    // it. It is the shell's half of the undo: the session owns the steps.
    bool restorePieceModel (const upic::PieceModel& model);

    // R6.3: the routes live in `Source/PreviewRouter.h` - the token, the
    // ordinary record and the arbitration table. The shell keeps the calls
    // into it and the material, not the state itself.
    //
    // The shell decides *when* an ordinary source claims (the gestures and
    // the transport question) and hands the epoch to the router. The router
    // rejects a stale epoch and applies the table under its own lock.
    bool claimScrubPreviewRoute (double timeSec, double rate);
    bool claimScrubFreezeRoute (double timeSec);
    void updateScrubFreezeStop (double stopAtMs);
    void cancelScrubFreezeRoute();
    // Ends an ordinary preview and releases its exact route token. Model
    // replacement and transport start use this so an old request cannot
    // render the replacement piece or resume after Stop.
    void cancelOrdinaryPreviewRoutes();

    // A host preparation/release is a hard boundary for every preview
    // route. The router's epoch is odd while the boundary is active and
    // even between boundaries, so a publisher that captured either side of
    // the boundary is rejected instead of arming a route during preparation.
    // The caller holds audioPreviewLifecycleLock across the whole boundary.
    std::uint64_t beginPreviewRoutesForHostLifecycle();
    void endPreviewRoutesForHostLifecycle();
    void cancelSampleExtractPreviewForHostLifecycle (std::uint64_t generation);
    // Ends every preview route at a host preparation/release boundary.
    void cancelPreviewRoutesForHostLifecycle();
    void closeAudioPreviewCallbackGate();

    // --- F6 (2026-11-17): the view commands and the numeric edit ---------
    // The numeric edit moves the selected point through the same path as a
    // drag, so the undo transaction and the model revision see it.
    void editSelectionTime (double tSec);
    void editSelectionFreq (double hz);
    void refreshPointFields();

    // v1.33.3: the wavetable's shape buttons wear the colour of the wave
    // they make - the same palette the arcs and the wave table use.
    void updateWaveButtonColours();

    // --- the layout ---
    // v1.30 (5.3 refactor): resized() was 460 lines. The flow layout (the
    // rows, the scale fitting, the placing) stays in resized(); the side
    // column, the tab strip and the overlay cards have their own methods.
    void layoutSideColumn (const juce::Rectangle<int>& bounds);
    void layoutOverlays (float scale);

    upic::UpicLookAndFeel appLaf;

    // --- data ---
    std::vector<upic::Waveform> waveforms;
    std::vector<upic::Envelope> envelopes;
    // WP2: the amplitude conversion tables (their own bank).
    std::vector<upic::AmplitudeTable> ampTables;

    // WP4: the performance sequences (piece-level, recorded and replayed by
    // the audio thread's own clock).
    std::vector<upic::PerformanceSequence> sequences;
    // WP6: the mixer channels (model only; engine/UI in later milestones).
    std::vector<upic::Channel> channels;
    int nextChannelId = 1;

    bool seqRecording = false;
    double seqRecordStartMs = 0.0;
    double seqRecordTimeOffset = 0.0;   // replace-tail recordings start at this t
    double seqReplaceFromT = -1.0;      // armed replace-tail point
    double seqOverwriteArmedMs = -1.0;  // two-step overwrite confirmation
    bool seqDecimated = false;          // the recorder thinned the points to fit
    bool seqEditOpen = false;           // the record session owns one undo step
    std::atomic<bool> seqPlayActive { false };
    std::atomic<int> seqActiveId { -1 };
    std::atomic<double> seqClock { 0.0 };

    std::vector<upic::SampleSlot> sampleSlots; // fixed 8 slots, ids 1..8
    std::vector<upic::Page> pages;
    int currentPage = 0;
    int drawMatMode = 0;                 // 0 = oscillator, 1 = sample pitch-shift
    double drawRef = upic::kDefaultRefFreq;
    float drawIntensity = 0.8f;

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
    juce::CriticalSection dataLock;   // message-thread model lock; the audio
                                      // thread never takes it (v1.18)
    double playheadSec = 0.0;         // message thread's view (ScoreEditor)
    // v1.33.4 (L14): the sample rate crosses the thread boundary - the
    // device's prepareToPlay writes it, the audio thread reads it. A plain
    // double was a data race: a torn read is possible, and it is undefined
    // behaviour. It is kept as an atomic count of frames per second: an int
    // is lock-free on every platform, a double is not on a 32-bit one.
    std::atomic<int> audioSampleRateHz { 44100 };
    double audioSampleRate() const { return (double) audioSampleRateHz.load (std::memory_order_relaxed); }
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
    // --- v1.33.4 (L15, part 2): the undo stack (the message thread only) ---
    // R3.2: the stack, the redo stack, the open transaction and the two
    // bounds are the document session's now (Source/DocumentSession.h). What
    // is left here is the shell's own work: the selection and the transport
    // that go with a restored piece.
    // --- v1.33.4 (L15, part 3): the crash recovery ---
    // when the last recovery snapshot was written, and the model epoch it
    // was written from (a snapshot is only worth writing when something
    // changed since the last one)
    juce::uint64 lastRecoveryMs = 0;
    juce::uint64 lastRecoveryEpoch = 0;
    inline static std::atomic<bool> recoveryAllowed { true };
    std::atomic<double> playRate { 1.0 };   // +1 forward, -1 backward
    std::atomic<double> prevPlayRate { 1.0 };
    std::atomic<int>    dirChangeSerial { 0 };
    double scrubVelocity = 0.0, scrubTarget = 0.0;
    double lastStopClickMs = -1.0e9;  // v1.27: double-click Stop = rewind
    // v1.33.3: a group wider than its line wraps inside itself, so its card
    // needs one rect per line segment - a single bounding box would leave the
    // middle segment on the bare background and paint over the line gaps.
    struct ToolbarCard
    {
        juce::Rectangle<int> area;
        int colour = 0;
        juce::String name;   // v1.34.1: the group (or "permanent"/"hints")
    };
    std::vector<ToolbarCard> toolbarGroups;
    juce::Rectangle<int> toolbarBounds; // the whole toolbar block (cards + sidebar)
    bool   scrubActive = false;
    bool   scrubAudition = true;            // v1.28: short audio preview while scrubbing
    std::atomic<bool> arcEditing { false }; // an arc is being dragged/drawn
    std::atomic<bool> muteWhileDragging { true };        // skip model publishes while editing
    std::atomic<int> dragSmoothMs { 20 };              // fade time on release
    // R6.3: the token, the ordinary record and the arbitration table have
    // one owner. The shell holds the lifecycle lock across a host boundary;
    // the router holds the epoch and the route lock.
    upic::PreviewRouter previewRouter;
    // Serialises overlapping host preparation/release boundaries. The router's
    // epoch is odd while a boundary is active and even between boundaries.
    juce::CriticalSection audioPreviewLifecycleLock;
    // R6.4: the deferred-work gate lives in `Source/AudioRuntime.h` now. A
    // lifecycle cancellation may have to cross from a host thread to the
    // message thread; the shared gate keeps a queued callback from touching
    // the component after an off-thread destructor has begun.

    // Queue work on the message thread without relying on Component's
    // SafePointer. SafePointer invalidation is not reliable when a plugin
    // host destroys the component on another thread: a queued callback could
    // retain a non-null pointer to freed storage. The shared gate is closed
    // before teardown; a callback either owns the gate while the component
    // is whole or observes the closed gate and does nothing.
    //
    // M6: this path ALLOCATES (callAsync allocates a message for every
    // call), so it must never be used from the audio thread. The audio
    // thread's own hand-off goes through the preallocated mailbox below.
    // The three remaining callers run on the message thread or on the
    // host's setup thread - never on the real-time audio thread - and the
    // assertion catches a violation in the debug build.
    template <typename Callback>
    void postToMessageThread (Callback&& callback)
    {
        jassert (! inAudioCallback);

        auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
        if (messages == nullptr)
            return;

        const auto gate = audioRuntime.gate();
        auto* const component = this;
        messages->callAsync ([gate, component,
                              callback = std::forward<Callback> (callback)]() mutable
        {
            std::lock_guard<std::mutex> lock (gate->mutex);
            if (gate->alive.load (std::memory_order_acquire))
                callback (*component);
        });
    }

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
    // How many records the message thread has taken out (the selftest's
    // proof that the hand-off really arrived).
    int audioMessagesDrained = 0;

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

    // The message thread's side: take the records out and act on them. This
    // runs in the timer tick, so it holds no lock and the component is whole.
    void drainAudioMessages()
    {
        for (;;)
        {
            const int read = audioMessageRead.load (std::memory_order_relaxed);
            if (read == audioMessageWrite.load (std::memory_order_acquire))
                return;

            // The producer only writes a slot the consumer has released, so
            // the record is complete here (the release/acquire pair on the
            // indices is the hand-off).
            const AudioMessage& slot = audioMessages[read];

            switch (slot.kind)
            {
                case AudioMessageKind::stopPlayback:
                    // The request belongs to the transport run that raised it. If the user
                    // has started a new run since, the message is stale: applying it
                    // would stop playback that only just began. `generation` carries
                    // the run id for this kind.
                    if (slot.generation
                        == transportRun.load (std::memory_order_relaxed))
                        stopPlayback (true);
                    break;

                case AudioMessageKind::pageChanged:
                    // the epoch guard drops a late notification if the user
                    // picked another page meanwhile
                    if (pageEpoch.load (std::memory_order_relaxed) == slot.generation)
                    {
                        currentPage = juce::jlimit (0, (int) pages.size() - 1, slot.page);
                        refreshBoxes();
                        refreshScoreBinding();
                    }
                    break;

                case AudioMessageKind::finalizeCapture:
                    finalizeCapture();
                    break;

                case AudioMessageKind::none:
                    break;
            }

            // The slot is released only after it has been acted on, so the
            // producer can never overwrite a record that is still in use.
            audioMessageRead.store ((read + 1) % kAudioMessageSlots,
                                    std::memory_order_release);
            ++audioMessagesDrained;
        }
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

    // WP7: the extraction A/B preview's private transport. The message
    // thread owns the route request and publishes it with the immutable
    // material; the audio thread owns the playhead and remaining count after
    // it has adopted a generation. The atomic route token arbitrates this
    // route against the ordinary scrub and freeze routes.
    SampleExtractPreviewState sampleExtractPreviewState;
    // The message thread owns the state above. This atomic mirror lets a
    // host-thread lifecycle request remember the exact extraction generation
    // it must cancel without reading message-thread-only data.
    std::atomic<std::uint64_t> sampleExtractPreviewGenerationPublished { 0 };

    // A message-thread-owned copy of the last published extraction preview.
    // The audio thread's live snapshot pointer is deliberately never read
    // from the message thread: the reader may retire and free that snapshot
    // concurrently. The selftest compares against this immutable copy.
    struct PublishedSampleExtractPreview
    {
        SampleExtractPreviewState state;
        std::shared_ptr<const upic::Page> page;
        std::vector<upic::SampleSlot> slots;
        std::vector<upic::Waveform> waves;
        std::vector<upic::Envelope> envelopes;
    };
    PublishedSampleExtractPreview publishedSampleExtractPreview;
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
    double lastScrubT = 0.0;
    double lastScrubMs = 0.0;
    int scrubCrossMs = 20;
    // v1.33.4 (L14): the tail length is written by the slider (the message
    // thread) and read by the audio thread (the freeze fade). A plain int
    // was a data race.
    std::atomic<int> scrubTailMs { 30 };
    int scrubGrainMs = 40;                 // freeze-hold grain size
    int sampleGrainMs = 40;                // granular playback grain size
    int liveGrainMs = 40;                  // v1.30: granular grain size for LIVE arcs
    bool loopPage = true;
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

    // --- v1.33.4 (M28): the worker thread ---
    // The job that is running and the thread itself (one job at a time).
    upic::JobRunner jobs;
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
    float scoreTail = 0.0f;   // the score's last sample (for the fade-out)
    float masterSmoothed = 0.8f;
    float inGainSmoothed = 0.8f;
    static constexpr int kScoreFadeSamples = 96; // ~2 ms at 48 kHz
    static constexpr int kDirCrossfadeSamples = 960; // ~20 ms at 48 kHz
    // scrub smoothing (first-guess; needs real-controller validation)
    static constexpr double kScrubSmoothOld = 0.7;
    static constexpr double kScrubSmoothNew = 0.3;
    static constexpr double kScrubTargetDecay = 0.6;
    static constexpr double kScrubHysteresis  = 0.05;
    static constexpr float kGainSmooth = 0.001f;  // ~17 ms time constant

    // R3.1: the document session - the one owner of the document's own
    // state: the revision (it moves when a command ends), the epoch (the
    // audio thread's "the model moved") and the unsaved flag (the piece
    // differs from what is on the disk). Since R3.2 it owns the history,
    // since R3.3 the selection (what is selected), and since R3.4 the
    // command dispatcher (how the document changes).
    upic::DocumentSession document;

    // The model can change under the audio thread (a page change, a loaded
    // sample, a pitch-mode switch). Those changes replace the sound that is
    // playing, which is a step - a click - so the message thread bumps the
    // session's epoch and the audio thread fades across the change.
    std::uint64_t seenModelEpoch = 0;   // audio thread

    // The model epoch. It moves whenever the model changes
    // (markModelChanged), and the status timer publishes a snapshot only
    // when it moved - the timer used to deep-copy the whole model 30 times
    // a second, even while nothing changed.
    //
    // R3.4: the epoch is the "the model moved" signal (it moves with every
    // change, so a drag follows the audio while it happens). The revision
    // is the document's own counter now: it moves once per command.
    //
    // R6.2: the epoch and the clock are the publisher's facts now - the
    // policy lives with the handover it guards.

    // --- v1.1 piece state ---
    bool seqPages = false;              // page sequencer: cycle all pages while looping
    bool recordPressure = false;        // pen pressure -> per-point intensity
    bool sieveOn = false;
    int sieveM = 12;
    std::vector<int> sieveR { 0 };
    // M4: the tuning the piece is drawn in (12-tone equal temperament by
    // default). The arcs hold frequencies, so the tuning does not change
    // what is played - it changes what the drawing snaps to, and it travels
    // with the piece so the piece is edited the way it was drawn.
    upic::Tuning tuning;
    juce::String flashMsg;              // transient status message (timer shows it)
    unsigned int flashUntilMs = 0;

    // --- v1.2 piece state (magnetic sieves, UPISketch-style) ---
    double stickiness = 1.0;            // 0..1 snap strength ("Stickiness" slider)
    double timeGrid = 0.0;              // time grid in divisions/sec (0 = off)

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

    int drawSampleId = 1;               // sample slot of the current draw voice (set by pushVoice)

    // --- v1.4 live input: monitor + capture takes into sample slots ---
    // No live-gate voice: takes become ordinary sample material (varispeed,
    // stems, save all work unchanged). Audio thread touches only atomics +
    // the preallocated buffers; slot install happens on the message thread.
    juce::ToggleButton monBtn{ "Mon" };
    juce::TextButton capBtn{ "Capture" };
    // v1.31 (U4): the UPIC's wave page could be digitised from a
    // recording. This turns the selected slot into a wavetable.
    juce::TextButton waveFromSlotBtn{ "Slot -> Wave" };
    // WP7: the cycle-aware extraction panel (the old Slot -> Wave above
    // still digitises the whole take).
    juce::TextButton sampleExtractBtn{ "Extract" };
    // F11 (2026-11-18): the toolbar's continuous amounts are knobs (a
    // rotary slider). The OSC port fields stay horizontal sliders - they
    // live in the settings overlay, not in the toolbar.
    upic::Knob inGainSlider;
    juce::Label inGainLab{ {}, "In" };
    bool inputEnabled = false;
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

    // --- UI: transport ---
    juce::TextButton playBtn{ "Play" }, stopBtn{ "Stop" };
    juce::TextButton saveBtn{ "Save" }, loadBtn{ "Load" }, exportBtn{ "Render WAV" };
    juce::TextButton stemsBtn{ "Stems" };
    juce::TextButton clearBtn{ "Clear" };
    juce::TextButton menuBtn{ "File" };
    juce::TextButton audioBtn{ "Audio" };
    juce::TextButton settingsBtn{ "Settings" };
    juce::ToggleButton loopBtn{ "Loop" }, seqBtn{ "Seq" }, revPlayBtn{ "Rev" }, pressBtn{ "Pressure" }, scrubBtn{ "Scrub" };
    // WP8: the performance view (the screen a performer works from).
    juce::TextButton perfBtn{ "Perf" };
    // scrub audition controls
    juce::Label scrubLenLab{ {}, "Scrub len" }, scrubCrossLab{ {}, "Crossfade" }, scrubTailLab{ {}, "Release tail" };
    juce::Label scrubGrainLab{ {}, "Hold grain" };
    upic::Knob scrubLenSlider, scrubCrossSlider, scrubTailSlider, scrubGrainSlider;
    juce::Label grainLab{ {}, "Grain" };
    upic::Knob grainSlider;

    // drag-edit smoothing controls
    juce::ToggleButton muteDragBtn{ "Mute drag" };
    juce::Label dragSmoothLab{ {}, "Smooth" };
    upic::Knob dragSmoothSlider;

    juce::ComboBox pageBox, toolBox, waveBox, envBox, waveEditBox, envEditBox, pmIndexEnvBox, pmPresetBox, pmOpsBox;
    juce::TextButton pmImportBtn{ "Import" }, pmExportBtn{ "Export" };
    juce::TextButton pageAddBtn{ "+" }, pageDupBtn{ "Dup" }, pageDelBtn{ "-" };
    upic::Knob durSlider, masterSlider, intenSlider, pmRatioSlider, pmIndexSlider, pmFeedbackSlider, tempoSlider;
    juce::Label durLab{ {}, "Dur" }, masterLab{ {}, "Master" }, intenLab{ {}, "Inten" };
    juce::Label timeLab, statusLab;
    // v1.34.5: the status card is measured to its text, so a materially
    // different status string re-flows the cards once (async, coalesced).
    bool statusLayoutPending = false;
    static constexpr int kStatusMinWidthDp = 220;

    juce::ToggleButton snapBtn{ "Snap" };
    // v1.8 one strip: each material is a tab AND its own canvas layer
    // (Osc = mode 0, Sample = mode 1, Live = mode 2, Hz grid)
    // v1.7 view toggles: bottom editors + instruction hints (right end of
    // the same strip)
    juce::TextButton waveTog{ "Wave" }, envTog{ "Env" }, hintsTog{ "Hints" };
    bool showWaveEd = true, showEnvEd = true, showHints = true;

    // F5: the fold state per group (session state) and the strip that keeps
    // the essential controls reachable at every level.
    std::map<juce::String, GroupLevel> groupLevels;
    std::map<juce::String, std::unique_ptr<juce::ToggleButton>> groupToggles;
    // The controls a fold level hid, so the next layout pass can restore
    // them before the tab visibility rules run again.
    std::vector<juce::Component*> foldHidden;
    juce::TextButton restoreGroupsBtn{ "Restore" };
    // F4: the focus view (the maximised panel) and the buttons that enter
    // and leave it. The focus is session state, never piece state.
    FocusPanel focusedPanel = FocusPanel::none;
    juce::TextButton scoreFocusBtn{ "Focus" }, waveFocusBtn{ "Focus" },
                      envFocusBtn{ "Focus" };
    // F6: the score's view bar (the zoom commands, the readout and the
    // numeric edit of the selected point).
    ScoreViewBar viewBar;
    void updateFocusButtons();
    juce::Rectangle<int> permanentStripBounds;
    int toolbarRows = 0;
    static bool sessionSettingsPersistent;
    juce::ToggleButton* ensureGroupToggle (const juce::String& group);
    void saveSessionSettings() const;
    void loadSessionSettings();
    // UPIC-278: the platform's own device state, waiting for the device to
    // open. The saved device must be the one that opens - not the default
    // one first and the saved one afterwards.
    std::unique_ptr<juce::XmlElement> pendingDeviceState;

    // v1.7 audio settings: an in-app overlay, since Android has no floating
    // dialog windows (a DialogWindow there has no title bar and no close
    // button, so the audio settings could never be dismissed).
    // v1.30 (5.3 refactor): the overlay type lives in OverlayPanels.h.
    AudioOverlay audioOverlay;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> audioSelector;
    juce::TextButton audioOkBtn{ "OK" };

    // v1.30: MIDI + OSC live in their own settings overlay. The audio overlay
    // keeps only the device selector (UPIC-56), and the phone controller's
    // endpoints are configurable here instead of being compile-time constants.
    AudioOverlay settingsOverlay;
    juce::TextButton settingsOkBtn{ "OK" }, oscApplyBtn{ "Apply" };
    juce::Label midiSectionLab{ {}, "MIDI" }, oscSectionLab{ {}, "OSC" };
    juce::Label oscStatusLab{ {}, "OSC starting..." };
    juce::Label oscPortLab{ {}, "UDP port" }, oscGroupLab{ {}, "Group" }, oscMcPortLab{ {}, "M-port" };
    juce::Slider oscPortSlider, oscMcPortSlider;
    juce::TextEditor oscGroupEdit;
    juce::ToggleButton oscMcBtn{ "Multicast" };
    juce::ToggleButton oscOnBtn{ "OSC on" };

    // v1.31 (U1): the polyagogy - the arc's own wave can also be a control
    // signal (an amplitude LFO or a frequency LFO). These live on the Osc
    // tab's material row and apply to the selected arcs.
    juce::ComboBox modUseBox;
    upic::Knob modRateSlider, modDepthSlider;
    juce::Label modUseLab{ {}, "Wave as" }, modRateLab{ {}, "Rate" },
              modDepthLab{ {}, "Depth" };

    // v1.32: the discrete frequency space - the UPIC's "discrete/non-
    // discrete" function. The arc's sounding pitch is moved through a
    // temperament of n equal divisions per octave, so a glissando is heard
    // as a staircase of discrete steps. The sieve snaps the DRAWN points;
    // this snaps the pitch that PLAYS.
    //
    // It lives on the voice row (visible in every tab) because it belongs
    // to the arc's pitch, not to one material, and it applies to the
    // selected arcs.
    juce::ToggleButton stepBtn{ "Stepped" };
    upic::Knob stepDivSlider;
    juce::Label stepDivLab{ {}, "Div/oct" };

    // v1.33: the frequency spaces (the UPIC's four frequency tables). The
    // PAGE owns the four spaces; an arc names the one it is played in, the
    // way it names its wave or its envelope.
    juce::ComboBox spaceBox;          // the arc's space
    juce::ComboBox spaceDefBox[4];    // the page's four spaces
    juce::Label spaceDefLab[4];
    juce::Label spaceLab{ {}, "Space" };
    // WP1: draw the table of the space selected above.
    juce::TextButton spaceTableBtn{ "Table..." };

    // WP2: the amplitude conversion tables (the bank the arc combo names).
    juce::ComboBox ampTableBox;
    juce::Label ampTableLab{ {}, "Amp" };
    juce::TextButton ampTableBtn{ "Tables..." };
    AmpTableEditor ampTableEd;

    // WP3: the arc groups (non-destructive, per page).
    juce::TextButton groupBtn{ "Groups..." };

    // WP5: the independent modulating arc.
    juce::Label arcModLab{ {}, "Mod" }, arcModTgtLab{ {}, "Tgt" }, arcModDepthLab{ {}, "Depth" };
    juce::ComboBox arcModBox, arcModTgtBox;
    juce::Slider arcModSlider;
    bool modLevelsEditing = false;

    // WP4: the performance sequences.
    juce::Label seqLab{ {}, "Seq" };

    // --- WP6.4: the mixer UI (the channel model is WP6.1) ---
    // NOTE: WP7 adds its library/extraction controls in its own marked
    // block below; keep edits inside these markers.
    juce::Label channelLab{ {}, "Ch" };
    juce::ComboBox channelBox;
    // R5.9: the button's text is the channel card's own (the edge says it).
    juce::TextButton channelBtn;
    std::unique_ptr<ChannelPanel> channelPanel;
    bool channelBoxReady = false;
    bool channelBoxRefreshing = false;
    // true while a channel-gain DRAG is open: the gesture owns one undo
    // transaction, so the slider's per-tick notifications do not each push
    // an undo step (and a whole model copy).
    bool channelGainEditing = false;
    // v1.36: true while refreshBoxes() repopulates the controls. A combo
    // change caused by that refresh must not edit the model or begin an
    // undo transaction - a stroke-end refresh would otherwise apply the
    // previous toolbar selection to the arc that was just drawn.
    bool refreshingControls = false;
    double lastScoreRepaintPlayhead = -1.0;   // v1.36: idle paint gate
    std::uint64_t scoreTimerRepaintRequestCount = 0; // idle-gate regression
    juce::String lastStatusText;              // v1.36: status repaint gate
    int timerHzNow = 30;                      // v1.36: idle rate
    uint64_t lastStatusLayoutMs = 0;          // v1.36: relayout cooldown
    juce::String lastTimeText;                // v1.36: clock label gate
    // --- end WP6.4 ---


    juce::ComboBox seqBox;

    juce::TextButton seqRecBtn{ "Rec" }, seqPlayBtn{ "Play" },
                     seqLoopBtn{ "Loop" }, seqEditBtn{ "View" };
    SequencePanel seqPanel;
    GroupPanel groupPanel;
    // WP8: the performance view - one screen for the things a performer
    // needs. It is a view over the app's transport, not a second one.
    PerformanceView perfView;
    bool groupLevelsEditing = false;

    // WP1: the in-app frequency-table editor (an overlay: Android has no
    // closable dialog windows).
    FreqTableEditor freqTableEd;
    int freqTablePage = -1;
    int freqTableSpace = -1;
    // The invalid user-library files, kept per asset kind so refreshing one
    // healthy library cannot hide a refusal reported by another. The global
    // text is the visible summary of the union.
    std::map<upic::UserAssetKind, juce::StringArray> userLibraryFailuresByKind;
    juce::String lastUserLibraryFailureText;

    // v1.33: the page's ambitus - the interval its vertical axis covers
    // ("the vertical axis could correspond to any interval", Mache).
    juce::ComboBox ambitusBox;
    juce::Label ambitusLab{ {}, "Ambitus" };

    // v1.33: the page's acceleration - a tempo sweep across the page.
    upic::Knob warpSlider;
    juce::Label warpLab{ {}, "Accel" };

    // v1.27: Clear is destructive, so it asks first. An in-app overlay keeps
    // this working on Android, where floating dialogs cannot be dismissed.
    // v1.30 (5.3 refactor): the overlay type lives in OverlayPanels.h.
    ClearOverlay clearOverlay;
    juce::TextButton clearConfirmBtn{ "Clear page" }, clearCancelBtn{ "Cancel" };
    // v1.9: live pitch algorithm for LIVE-tab arcs (session-only setting)
    juce::ComboBox livePitchBox;
    juce::Label livePitchLab{ {}, "Live pitch" };

    // v1.20 (wave 18): the live reverse - the microphone's last N seconds
    // played backwards. N (the buffer duration) is the user's choice.
    juce::Label liveRevLab{ {}, "Rev len" };
    juce::ComboBox liveRevLenBox;
    juce::TextButton liveRevBtn{ "Rev" };

    // v1.30: the LIVE tab's granular grain size (the same 5-500 ms range as
    // the SAMPLE tab's Granular control). It only affects the granular live
    // pitch mode; Tape and Phase vocoder ignore it.
    juce::Label liveGrainLab{ {}, "Grain" };
    upic::Knob liveGrainSlider;

    // --- UI: material (sample pitch-shift) row ---
    juce::ComboBox sampleBox;
    juce::TextButton loadSampleBtn{ "Load sample" };
    // v1.19 (wave 17): the selected slot plays backwards. Session-only (the
    // piece format is untouched), like the pitch modes and the grid.
    juce::TextButton revBtn{ "Rev" };
    upic::Knob refSlider;
    juce::Label slotLab{ {}, "Slot" }, refLab{ {}, "Ref" }, matHintLab;
    // v1.10: how SAMPLE-tab arcs transpose the slot (session-only, like the
    // live pitch mode): varispeed (the original behaviour) stays the default
    juce::ComboBox samplePitchBox;
    juce::Label samplePitchLab{ {}, "Pitch" };

    // M5: the slot's level and the material's own edits. The level is the
    // user's knob (it changes the sound, so it travels with the piece); the
    // three buttons edit the material itself - the normalise gain, the
    // fades and the trim (the trim is dragged in the material view).
    upic::Knob levelSlider;
    juce::Label levelLab{ {}, "Level" };
    juce::TextButton normMatBtn{ "Norm" }, fadeMatBtn{ "Fade" }, resetMatBtn{ "Reset" };

    // v1.8 the one tab strip (replaces the Material dropdown AND the old
    // Score / Live pitch tabs): each material is its own tab + canvas layer
    // - Osc (wavetable), Sample (slots + capture), Live (mic)
    juce::TextButton matOscTog{ "Osc" }, matSampleTog{ "Sample" }, matLiveTog{ "Live" }, matPmTog{ "PM" };

    // R5.6/R5.7: the panel descriptions' bindings. The edges (the material
    // inspector, the sieve panel and the frequency inspector) say which
    // control belongs where; the app binds the roles to its own widgets
    // here, and the layout asks the edges what to draw and what to hide.
    struct ControlBinding
    {
        juce::Component* label = nullptr;
        juce::Component* control = nullptr;
    };
    ControlBinding materialControls[(size_t) upic::material_inspector::Control::count];
    void bindMaterialControl (upic::material_inspector::Control role,
                              juce::Component* label, juce::Component* widget);
    ControlBinding sieveControls[(size_t) upic::sieve_panel::Control::count];
    void bindSieveControl (upic::sieve_panel::Control role,
                           juce::Component* label, juce::Component* widget);
    ControlBinding frequencyControls[(size_t) upic::frequency_inspector::Control::count];
    void bindFrequencyControl (upic::frequency_inspector::Control role,
                               juce::Component* label, juce::Component* widget);
    ControlBinding sequenceControls[(size_t) upic::sequence_transport::Control::count];
    void bindSequenceControl (upic::sequence_transport::Control role,
                              juce::Component* label, juce::Component* widget);
    ControlBinding channelControls[(size_t) upic::channel_controls::Control::count];
    void bindChannelControl (upic::channel_controls::Control role,
                             juce::Component* label, juce::Component* widget);
    ControlBinding modulationControls[(size_t) upic::modulation_controls::Control::count];
    void bindModulationControl (upic::modulation_controls::Control role,
                                juce::Component* label, juce::Component* widget);
    // R5.10: the sample material, the live input and the phase modulation
    // panels. The material card keeps its layout (R5.6); these bindings name
    // the roles the edges describe, and the suites pin them.
    ControlBinding sampleMaterialControls[(size_t) upic::sample_material::Control::count];
    void bindSampleMaterialControl (upic::sample_material::Control role,
                                    juce::Component* label, juce::Component* widget);
    ControlBinding liveInputControls[(size_t) upic::live_input::Control::count];
    void bindLiveInputControl (upic::live_input::Control role,
                               juce::Component* label, juce::Component* widget);
    ControlBinding phaseModulationControls[(size_t) upic::phase_modulation::Control::count];
    void bindPhaseModulationControl (upic::phase_modulation::Control role,
                                     juce::Component* label, juce::Component* widget);

    // v1.21 (wave 19): the arc list - the score's inventory on the right,
    // with the per-arc controls (the Rev box and the mode dropdown). It is a
    // view: the visibility is session state.
    juce::TextButton arcListBtn{ "Arcs" };
    ArcListPanel arcListPanel;
    bool showArcList = false;
    bool arcListDirty = true;   // the rows have to be rebuilt

    // v1.23 (wave 20): the MIDI input foundation - the device list, the
    // activity monitor and the learn (in the audio settings overlay).
    MidiHub midi;
    juce::ComboBox midiDevBox;
    juce::StringArray midiDeviceIds;   // the identifier of each combo box item (v1.33.4 / H9)
    // R5.10: the section's words come from the edge (Source/MidiSettings.h):
    // the captions, the activity line and the bindings' text are set when
    // the section is built, not written here.
    juce::Label midiDevLab;
    juce::Label midiActLab;
    juce::TextButton midiLearnGain{ "Learn" }, midiLearnInt{ "Learn" }, midiLearnScrub{ "Learn" }, midiLearnTransport{ "Learn" };
    juce::Label midiBindGainLab, midiBindIntLab, midiBindScrubLab, midiBindTransportLab;
    juce::Label midiGainLab, midiIntLab, midiScrubLab, midiTransportLab;

    // v1.29: the OSC scrub receiver. MobMuPlat (or any OSC sender) moves the
    // playhead with /upic/scrub <0..1> on UDP 9000.
    // v1.30 (5.3 refactor): the receiver and its endpoints live in
    // OscScrubReceiver; this class keeps the scrub gesture itself.
    // The receiver is constructed with *this as its listener (see the
    // constructor's initialiser list).
    OscScrubReceiver osc;
    bool externalScrubActive = false;
    bool externalScrubFrozen = false;
    double externalScrubLastT = 0.0;
    double lastExternalScrubMs = 0.0;
    bool oscAnnounced = false;

    // --- UI: sieve quantizer (same row as material) ---
    juce::ToggleButton sieveBtn{ "Sieve" };
    juce::TextEditor sieveMEdit, sieveREdit;

    // --- UI: v1.2 magnetic-sieve row (preset library, stickiness, time grid,
    //     procedural arc generators) + shortcut/wheel hint line ---
    juce::ComboBox sievePresetBox, gridBox, genBox;
    upic::Knob stickSlider;
    juce::Label pmRatioLab{ {}, "Ratio" }, pmIndexLab{ {}, "Index" }, pmIndexEnvLab{ {}, "IdxEnv" }, pmFeedbackLab{ {}, "Fdbk" }, pmPresetLab{ {}, "Preset" }, pmOpsLab{ {}, "Ops" }, tempoLab{ {}, "BPM" }, stickLab{ {}, "Stick (global)" }, gridLab{ {}, "T-grid (global)" }, sieveMLab{ {}, "m" }, sieveRLab{ {}, "R" };
    juce::Label kbdHintLab;

    // --- UI: editors ---
    ScoreEditor score;
    // WP9: the multi-page workspace. The canvases belong to the app (the
    // first one is the app's own canvas); the workspace arranges them and
    // marks the page the transport is playing.
    PageWorkspace workspace;
    std::vector<std::unique_ptr<ScoreEditor>> workspaceScores;
    bool workspaceOpen = false;
    // The pages the workspace shows (the page index of each canvas).
    std::vector<int> workspacePages;
    juce::TextButton workspaceBtn{ "Workspace" };
    // The divider between the first canvas and the rest (the split).
    WorkspaceSplitter workspaceSplitter;
    WaveformEditor waveEd;
    EnvelopeEditor envEd;
    // F2/F3: the two bank managers. They own the placement of the editor
    // selectors (waveEditBox/envEditBox) and the bank commands.
    LibraryManager waveLib { "wave" }, envLib { "env" };
    // WP7: the sample extraction panel is constructed only when it is first
    // opened. WP6's mixer panel overflowed the stack when it was built and
    // torn down in the selftest, so the lazy construction is deliberate.
    std::unique_ptr<SampleExtractPanel> sampleExtractPanel;
    juce::TextButton wSine{ "Sine" }, wSaw{ "Saw" }, wSqr{ "Sqr" }, wTri{ "Tri" }, wNoise{ "Noise" }, wSmooth{ "Smooth" }, wNorm{ "Norm" };
    juce::TextButton eFlat{ "Flat" }, ePerc{ "Perc" }, eSwell{ "Swell" }, eGate{ "Gate" }, eStr{ "Strings" };
    // WP9: the Convert As commands, as buttons beside the editors they
    // belong to - the wavetable can be saved as an envelope, and the
    // envelope as a wavetable. The old asset stays what it was.
    juce::TextButton waveAsEnvBtn{ "As env" }, envAsWaveBtn{ "As wave" };
    juce::TextButton assignBtn{ "Assign to sel." }, delArcBtn{ "Del sel." }, muteArcBtn{ "Mute sel." };
    // v1.34.4: the arc commands the canvas context menu had (Duplicate,
    // Select all) are buttons in the Voice section as well.
    juce::TextButton dupArcBtn{ "Duplicate" }, selectAllBtn{ "Select all" };
    juce::Label voiceLab, waveLab{ {}, "Wave" }, envLab{ {}, "Env" }, toolLab{ {}, "Tool" };

    upic::Page& curPage();
    const upic::Page& curPage() const;
    // P0.1f: the next free page id. A page's index is its place and a place
    // moves; the id is the page's own identity inside the piece. The caller
    // holds the model lock.
    int nextPageIdLocked() const;
    // Gives every page an id if it does not have one yet (an old piece that
    // was loaded, or a page that was built by hand). The caller holds the
    // model lock.
    void ensurePageIdsLocked();
    void refreshBoxes();
    void refreshScoreBinding();
    void updateStatus();
    void publishModelSnapshot();      // v1.18: message -> audio handover
    // WP7: the A/B preview's isolated page and material. It is built on the
    // message thread into the snapshot; the audio thread only reads it.
    void addSampleExtractPreview (ModelSnapshot& snap);
    // Starts (or restarts) the extraction preview's private transport.
    void restartSampleExtractPreview();
    // The dedicated audio-thread renderer for the extraction preview. It
    // reads only the isolated snapshot material, never the score's slots.
    void renderSampleExtractPreview (const ModelSnapshot& snap, AudioBlock& b, double previewGain);
    // v1.33.4 (M21): prepare the vocoder's working memory for the page, on
    // the message thread, before the audio thread can need it
    void prepareVocodersIfNeeded (int sampleMode, int liveMode);
    // Applies one requested host preparation on the message thread and
    // publishes its generation. It never reads the model from a host thread.
    void applyAudioPreparation (std::uint64_t generation,
                                int samplesPerBlockExpected,
                                double sampleRate);
    // Invalidates a pending preparation (a release, or a newer request).
    void invalidateAudioPreparation();
    // Reapplies the message thread's published vocoder requirements after a
    // preparation changed the sample rate. The caller owns the engine gate.
    void preparePublishedVocoderMemory();
    void seekPlayhead(double t);      // message: move the audio playhead
    void bumpPageEpoch();             // message: the audio adopts the page
    void requestEngineReset();        // message: drop voices on the next block
    double displayPlayhead() const;   // the playhead the UI shows
    // F1: the state and the three questions the rest of the code asks of it.
    // `active` includes Stopping: the audio thread is still rendering the
    // fade, and the playhead is still the audio thread's.
    //
    // R6.1: the state is the machine's, read straight from it.
    TransportState transport() const { return transportMachine.state(); }
    bool transportActive() const { return transportMachine.active(); }
    bool transportStopping() const { return transportMachine.stopping(); }
    void pushVoice();                 // UI -> ScoreEditor current voice
    bool prepareWaveEdit();           // v1.27: fork the wavetable for a selection
    // F3 (2026-11-17): fork the selected arcs' envelope when it is shared.
    // `forked` says whether a copy was made; false is returned only when the
    // bank is full and the edit has to be cancelled.
    bool forkEnvelopeForSelection (bool& forked);
    int waveUseCount (int id) const;
    int envelopeUseCount (int id) const;
    void refreshLibraryBoxes();       // the two manager rows (names + use counts)
    // WP7: the user library's rows. The disk is read only for the requested
    // kind when the source switch asks for it, not on every model refresh.
    void refreshUserLibraryBoxes (upic::UserAssetKind kind);
    void afterLibraryChange();        // refresh the UI and publish the model
    // The UI half of afterLibraryChange: the boxes, the editors and the
    // canvas follow the banks. A command that already published the model
    // inside its own transaction uses this one.
    void refreshLibraryUi();
    // WP9: the workspace's own work. The canvases are built when the
    // workspace opens, bound to their pages when the pages change, and
    // wired to the app's transport (there is only one).
    void buildWorkspaceCanvases();
    void bindWorkspacePages();
    void wireWorkspaceCanvas (ScoreEditor& ed);
    void updateWorkspaceMarker();
    // The scrub preview, shared by the app's canvas and the workspace's
    // canvases: there is one transport, so there is one preview.
    void handleScrubPreview (double t);
    void syncControlsToArc(int arcId); // load an arc into the toolbar
    void updateSampleView();
    void updateRevButton();       // v1.19: the Reverse button follows the slot
    // M5: the material's own controls. `editMaterial` does one of the
    // three edits (normalise, fade, reset); the buttons follow the slot
    // (they are off when the slot has no material).
    void updateMaterialButtons();
    void editMaterial (int what);
    // M5: the Sample tab's Ref is the SLOT's (the material's base pitch),
    // so the Ref slider, the grid and the new arcs all follow it.
    void syncRefToSlot();
    void updateRevBuffers();      // v1.20: (re)allocate the live reverse buffers
    void rebuildArcList();        // v1.21: rebuild the panel's rows from the model
    void handleMidi();            // v1.23: the MIDI messages (message thread)
    void handleMidiActivity (const MidiHub::Activity&); // v1.33.4 (M20): one message
    // v1.33.4 (H4): the MIDI jog's smoothing and the speed it drives. The
    // status timer calls it; the selftest calls it too (there is no message
    // loop there).
    void updateMidiScrub();
    // v1.33.4 (H4): the speed the transport runs at when no MIDI jog has it
    // (the Rev toggle's own speed).
    double basePlayRate() const { return revPlayBtn.getToggleState() ? -1.0 : 1.0; }

    // v1.29: the phone/MobMuPlat OSC scrub. The receiver parses the
    // messages and hands the scrub value over; the gesture itself (the
    // preview, the freeze, the timeout) belongs to the app.
    void oscScrubReceived (double normalised) override;
    void handleOscScrub (double normalised);
    void updateExternalScrub (double nowMs);

    void updateMidiLabels();      // v1.23: the learn buttons and the bindings
    void refreshMidiDevices();    // v1.23: rebuild the device list
    void setMaterial(int m);          // v1.8: tab + canvas layer (0 osc, 1 sample, 2 live)
    void syncMaterialTabs();          // tab toggles follow drawMatMode
    void loadSampleIntoSlot(int slotIndex);
    void pushSieve();                 // sieve UI -> state + ScoreEditor
    void applyStepToSelection();      // v1.32: the discrete frequency space
    void applySpaceToSelection();     // v1.33: the arc's frequency space
    void pushSpaceDefs();             // v1.33: the page's four spaces
    void refreshSpaceBox();           // v1.33: the arc's space combo
    void showFreqTableEditor (int space);   // WP1: the drawn conversion table
    void closeFreqTableEditor();
    bool freqTableDestinationIsValid() const;
    void invalidateFreqTableDestination();
    void showAmpTableEditor();              // WP2: the amplitude table bank
    void closeAmpTableEditor();
    void refreshAmpTableBox();
    void applyAmpTableToSelection (int id);
    int  ampTableUseCount (int id) const;
    int  ampTableIndexOfId (int id) const;
    void refreshAmpTableEditor();
    void showGroupPanel();                  // WP3: the arc-group panel
    void showSequencePanel();               // WP4: the performance sequences
    void closeSequencePanel();
    void refreshSequencePanel();
    // --- WP8: the performance view ---
    void showPerformanceView();
    void closePerformanceView();
    void refreshPerformanceView();
    void refreshPerformanceTransport();
    bool seqLoopIsOn() const;
    // The group's performance attributes. The group panel and the
    // performance view both edit the groups, so the commands live here.
    void editGroupMuteSolo (int index, bool muted, bool solo);
    void editGroupLevelsBegin();
    void editGroupLevels (int index, float gain, double transpose);
    void editGroupLevelsEnd();
    // --- WP6.4: the mixer ---
    void refreshChannelBox();
    void refreshChannelPanel();
    void showChannelPanel();
    void closeChannelPanel();
    void setChannelOnSelection (int channelId);
    int  channelIndexOfId (int id) const;
    // --- end WP6.4 ---

    int  sequenceIndexOfId (int id) const;
    void startSequenceRecording();
    void stopSequenceRecording();
    void toggleSequenceRecording();
    void startSequencePlayback();
    void stopSequencePlayback();
    void toggleSequencePlayback();
    void sequenceRecordTick();
    void toggleSequenceLoop();
    void sequenceAppendRecorderPoint (double t, int page, double pos);
    void closeGroupPanel();
    void refreshGroupPanel();
    void refreshModBox();                    // WP5
    void setModOnSelection (int modId, int target, double depth);
    // R5.9: the card's two dropdowns read the same way and write the same
    // command - one rule, so the two copies cannot drift apart.
    void applyModulationControls();
    bool modWouldCycle (int carrierId, int modId) const;
    int  groupIndexOfId (int id) const;
    void pushAmbitus();               // v1.33: the page's ambitus
    void pushWarp();                 // v1.33: the page's acceleration
    void runGenerator(int kind);      // procedural arc generation (nUPIC-style)

    // --- Guerrero integration -------------------------------------------
    // Guerrero import is declared in the public section below.
    void exportStems();               // one WAV per voice into a folder
    void flash(const juce::String& m); // transient status message (4s)
    void startPlayback(), stopPlayback(bool fromAudio = false);
    void renderWav();
    // v1.33.4 (L15): the save with a file chooser. `onDone` is called with
    // the result - true when the piece really was written. The window uses
    // it: it only closes when the save happened (a cancelled chooser must
    // not throw the work away).
    void saveFile (std::function<void (bool saved)> onDone = {}), loadFile();
    // R4.2: the load's file adapter - the shell's half. The adapter itself
    // is the edge's (Source/DocumentRepository.h): this is the wording the
    // user is told and the commit that puts the document in force.
    bool loadFromURL (const juce::URL& url, bool reportToUser = true);
    void ensureLiveInputFor(std::function<void(bool)> done);
    void requestLiveInput(std::function<void(bool)> done);
    bool enableDeviceInputs();
    bool tapLiveInput(const juce::AudioSourceChannelInfo& info); // true -> apply monitor mix
    void startCapture();
    void requestCaptureStop(int reason);
    void handoffCapture();  // audio thread -> message thread handoff
    void finalizeCapture(); // message thread: install take into selected slot
    juce::String takeName();

public:
    // --- Guerrero integration -------------------------------------------
    // Insert arcs produced by the Guerrero composition engine inside ONE undo
    // transaction, following the runGenerator() mutation contract.
    //
    // upic::GuerreroImportArc is the single import contract (GuerreroImport.h),
    // so this header depends on neither the Guerrero headers nor a second
    // conversion representation.
    //
    // Everything the host owns is decided here: ids come from Page::nextArcId,
    // material selection comes from the current draw voice, and the page arc cap
    // and per-arc point cap are enforced before mutation. Arcs that cannot be
    // inserted are skipped and counted; if nothing is inserted the piece is not
    // marked dirty and no undo entry is created.
    //
    // Returns the number of arcs actually inserted.
    // Each GuerreroImportArc carries its own optional provenance, so one
    // generator run can describe several arcs independently.
    int insertGuerreroArcs(const std::vector<upic::GuerreroImportArc>& arcs,
                           const juce::String& label,
                           std::vector<int>* insertedIds = nullptr);

    // The body of the insert, for a command that is already open: a command
    // that does more than one thing (the re-bake removes arcs and projects
    // again) is still ONE undo step, and the dispatcher does not nest
    // transactions. The caller owns the transaction and the publishing.
    int insertGuerreroArcsInCommand (const std::vector<upic::GuerreroImportArc>& arcs,
                                     std::vector<int>* insertedIds,
                                     int& skipped,
                                     juce::String& lastReason);

#if GUERRERO_INTEGRATION
    // Generate a Guerrero envelope and a confined seed curve, convert the seed
    // into an arc and insert it: the complete engine -> host pipeline behind
    // one call. Uses the default recipe; the dialog path is openGuerreroDialog.
    void runGuerreroGenerator();

    // Open the Guerrero parameter dialog. `arcId == 0` creates a new arc from
    // the default recipe; any other value loads that arc's stored recipe for
    // editing. Refuses arcs that cannot be regenerated (legacy, malformed,
    // unsupported version, or geometry edited by the user) and explains why.
    void openGuerreroDialog (int arcId);

    // P0: the canonical Guerrero composition document's file commands. The
    // document is the authoritative musical model, separate from the UPIC
    // projection in the piece; a failed load leaves the previous document
    // untouched. Projection into the piece is a later P0 step.
    void loadGuerreroDocumentWithDialog();
    void saveGuerreroDocumentWithDialog();

    // P0.2b: build and publish the audio schedule from the current canonical
    // composition. Called after a load and when Play starts. The audio thread
    // takes the immutable snapshot and renders it; this build runs on the
    // message thread.
    void publishGuerreroSchedule();

    // P0.2j: the host material the Guerrero events are played with: the
    // current draw voice. The PM part carries the host's own chain - the
    // operator count, the first stage's ratio and index, the deeper stages
    // of the selected PM arc when there is one, and the index envelope.
    upic::GuerreroHostMaterial currentGuerreroMaterial() const;

    // P0.1b: project the loaded composition's threads into the current page as
    // arcs, in one undo transaction. Events/masses/sections are not projected
    // (an arc cannot represent rests or note-offs losslessly).
    void projectGuerreroComposition();

    // P0.1c: project the realized formal sections (or masses when no sections
    // exist) into the current page, in one undo transaction.
    void projectGuerreroForm();

    // P0.1d: project discrete events as one short arc per note (approximate;
    // rests are omitted and counted).
    void projectGuerreroEvents();

    // P0.1e: document-level undo/redo over the canonical composition.
    void undoGuerreroDocument();
    void redoGuerreroDocument();

    // P0.1g: the stale state of a projection. An arc that was projected
    // from the canonical document remembers which document it came from, so
    // the host can tell a fresh projection from a stale one - and bake the
    // stale arcs again from the current document.
    void bindGuerreroProjection (std::vector<upic::GuerreroImportArc>& arcs,
                                 upic::GuerreroProjectionKind kind) const;
    int staleGuerreroArcCount();
    void rebakeGuerreroDocument();

    // P0.1g+: freeze a projection against document changes, rebind it to the
    // current document without re-projecting, and adopt arcs that were saved
    // before the binding existed (the migration path).
    static bool isStaleGuerreroBinding (const upic::GuerreroDocumentBinding& binding,
                                        std::uint64_t identity);
    int freezeGuerreroProjection (bool frozen);
    int rebindGuerreroProjection();
    int adoptUnboundGuerreroArcs();

    // P2/H9 M1: the workbench shell (the document header, the five tabs, the
    // inspector/status and the stale-projection count). It edits nothing yet.
    void showGuerreroWorkbench();
    void closeGuerreroWorkbench();

    // Remove and destroy the parameter dialog if one is open. Safe to call
    // when nothing is open.
    //
    // `generation` is the identity of the dialog requesting the close. A
    // deferred close passes the generation it was created with, so a stale
    // request cannot close a dialog that opened afterwards. Zero means "close
    // whatever is current".
    void closeGuerreroDialog (int generation = 0);

    // Apply a recipe to the model.
    //
    // `arcId == 0` inserts a new arc. Otherwise the arc keeps its host id and
    // all sound-material overrides; only its geometry and stored recipe are
    // replaced, in a single undoable transaction. On failure `error` explains
    // why and the model is untouched.
    bool applyGuerreroRecipe (int arcId, const upic::GuerreroRecipe& recipe,
                              juce::String& error);

    // Mark any Guerrero arc whose geometry no longer matches the fingerprint
    // recorded at generation time. Called from endEdit(), so every edit path
    // is covered by one place rather than by instrumenting each tool.
    void markEditedGuerreroGeometry();

    // The active parameter dialog, when one is open. Typed as juce::Component
    // so this header does not depend on the dialog's widget layout.
    std::unique_ptr<juce::Component> guerreroOverlay;

    // P0: the canonical Guerrero composition document (the engine's V7
    // document), separate from the UPIC projection in the piece. Loaded and
    // saved through the File menu; not yet projected into arcs/events.
    upic::GuerreroDocument guerreroDocument;

    // P2/H9 M1: the workbench shell over the canonical document.
    upic::GuerreroWorkbench guerreroWorkbench;

    // P0.2b: the audio-thread renderer and the immutable schedule handover.
    // `guerreroScheduleLive` is audio-thread owned; the publisher is message
    // thread owned.
    upic::GuerreroEventRenderer guerreroRenderer;
    SnapshotHandover<upic::GuerreroScheduleSnapshot> guerreroSchedulePublisher;
    upic::GuerreroScheduleSnapshot* guerreroScheduleLive = nullptr;
    std::uint64_t guerreroScheduleGeneration = 0;

    // P0.2e: per-voice host material overrides, copied into the schedule
    // snapshot on publication. Voices without an entry use the current draw
    // voice (`snapshot.material`).
    std::map<std::int64_t, upic::GuerreroHostMaterial> guerreroVoiceMaterials;

    // Page context captured when the dialog opened. Arc ids are page-local and
    // the transport can advance the active page during playback, so an Apply
    // must be bound to the page the dialog was opened on - otherwise the same
    // id on another page would receive the edit.
    int    guerreroTargetPage = -1;
    int    guerreroTargetEpoch = -1;
    int    guerreroTargetArcCount = -1;
    double guerreroTargetDuration = -1.0;
    bool guerreroTargetUnchanged() const;

    // Identity of the dialog currently open (0 when none has ever been shown).
    // Deferred closes compare against it so a late callback cannot destroy a
    // dialog that replaced the one which scheduled it.
    int guerreroOverlayGeneration = 0;

    // Test hooks for the dialog lifecycle.
#if UPIC_ALLOW_TEST_HOOKS
    int guerreroOverlayGenerationForTest() const { return guerreroOverlayGeneration; }
    upic::GuerreroWorkbench& guerreroWorkbenchForTest() { return guerreroWorkbench; }
    upic::GuerreroDocument& guerreroDocumentForTest() { return guerreroDocument; }
    int freezeGuerreroProjectionForTest (bool frozen) { return freezeGuerreroProjection (frozen); }
    int rebindGuerreroProjectionForTest() { return rebindGuerreroProjection(); }
    int adoptUnboundGuerreroArcsForTest() { return adoptUnboundGuerreroArcs(); }
    int clearGuerreroBindingsForTest();
#endif
#endif

    // Regenerate one Guerrero arc from its stored recipe, in place: the host id
    // and all sound-material overrides are preserved, only the geometry is
    // replaced. Refuses legacy records, malformed records, unsupported recipe
    // versions and arcs whose geometry the user has edited.
    //
    // Returns false with a flash message explaining which check refused it.
    bool regenerateGuerreroArc (int arcId);

    // --- test hooks for the Guerrero self-test -------------------------
#if UPIC_ALLOW_TEST_HOOKS
    void transformPageForTest (int op) { transformPage (op); }
    bool guerreroArcGeometryEditedForTest (int arcId) const;
    uint64_t guerreroArcHashForTest (int arcId) const;

    // Hash computed from the CURRENT points, unlike guerreroArcHashForTest() which
    // returns the stored provenance hash. Needed to prove whether an apply really
    // rewrote the geometry.
    uint64_t guerreroArcLiveHashForTest (int arcId) const;
    bool guerreroArcHasProvenanceForTest (int arcId) const;

    // Test hook: replace an arc's stored recipe WITHOUT touching its geometry or
    // fingerprint. Lets a test present a recipe whose regeneration would be
    // impossible on the current page, which is how the apply ordering is
    // verified (an unchanged recipe must return before any generation).
    bool setGuerreroRecipeForTest (int arcId, const upic::GuerreroRecipe& recipe);

#if GUERRERO_INTEGRATION
    // These hooks name engine types (the composition and the host material),
    // so they exist only when the engine is compiled in. The Guerrero hooks
    // below them use plain data and stay available either way.
    //
    // P0.2b test hook: install a composition and publish its audio schedule.
    void setGuerreroCompositionForTest (guerrero::Composition value);

    // P0.2e test hook: assign a host material to one Guerrero voice and
    // republish the schedule.
    void setGuerreroVoiceMaterialForTest (
        std::int64_t voiceId, const upic::GuerreroHostMaterial& material);

    // P0.2j test hook: the material the Guerrero events would be played with
    // right now - the current draw voice.
    upic::GuerreroHostMaterial guerreroMaterialForTest() const
    {
        return currentGuerreroMaterial();
    }
#endif

    // P0.1b test hook: project the installed composition; returns the number
    // of arcs inserted, or -1 when nothing could be projected.
    int projectGuerreroCompositionForTest();

    // P0.1c test hook: project the realized form.
    int projectGuerreroFormForTest();

    // P0.1d test hook: project discrete events as short arcs.
    int projectGuerreroEventsForTest();

    // Test hooks for page identity: add a copy of the current page (so arc ids
    // overlap) and switch to it without going through the transport. The page
    // switch itself is setCurrentPageForTest() above: it already exists for the
    // WP7 frequency-table test, so it is not declared a second time here.
    int  addPageCopyForTest();
#endif
    // v1.33.4 (L15): the save with a file chooser, for the window's
    // unsaved-changes prompt: the app closes only when the piece really was
    // written (a cancelled chooser leaves the window open).
    void savePieceWithDialog (std::function<void (bool saved)> onDone)
    {
        saveFile (std::move (onDone));
    }
    void injectMidiMessage (const juce::MidiMessage&); // v1.25: plugin host MIDI bus
    // v1.33.4 (H4): the MIDI scrub transport (UPIC-28). A CC bound to "Scrub"
    // is a signed jog (the value around the centre 64 sets the speed, up to
    // +/- 4x); a NOTE bound to "Scrub" is an absolute position: the note's
    // number picks a spot on the page and the playhead moves there (the
    // playhead is signed - the note can move it backwards). The jog puts the
    // transport's speed back when it ends, so the next playback is not stuck
    // at the jog's speed, and the host's transport yields while the jog runs
    // (the two must not fight over the playhead).
    //
    // The selftest drives the MIDI handling without a message loop (the
    // status timer never ticks there), so these two hooks are public.
    void pollMidiForTest() { handleMidi(); }
    void updateMidiScrubForTest() { updateMidiScrub(); }
    bool midiScrubRunning() const { return scrubActive; }
    double playRateForTest() const { return playRate.load (std::memory_order_relaxed); }
    // Piece (de)serialization — public so the selftest can round-trip them.
    juce::var pieceToVar() const;
    // v1.33.4 (M28): the piece as a self-contained model, captured under the
    // lock - the worker thread builds the JSON (and the base64 of the
    // samples) from the copy, so the message thread is not held up by it.
    upic::PieceModel capturePieceModel() const;
    // v1.33.4 (M25): the piece is parsed into a temporary model first and
    // replaces the current one only when it really is a piece. Returns false
    // when the var is not a piece - the current piece is then kept, so a
    // broken file cannot wipe the unsaved work.
    //
    // R4.1: the codec reads the document (Source/PieceCodec.h) and hands the
    // candidate over; the commit below puts it in force.
    bool loadFromVar(const juce::var& v);

    // R4.2: the load's door for the selftest - the file adapter's result is
    // read and put in force, without a chooser. The production code does
    // not call it.
    bool loadFromURLForTest (const juce::URL& url) { return loadFromURL (url, false); }

    // M4: the Scala tuning import. The file is read through the chooser
    // (a document provider on Android too), and the scale it holds becomes
    // the axis the drawing snaps to. `applyTuning` is public so the
    // selftest can drive it without a chooser.
    void importScalaTuning();
    void applyTuning (const upic::Tuning& t);
    const upic::Tuning& getTuning() const { return tuning; }

    // v1.33.4 (H6): the piece saver. It measures the piece first and refuses
    // (with a message) when it would be bigger than the loader accepts, so
    // the app never writes a piece it cannot reopen. `maxBytes` is the limit
    // to check against - the selftest passes a small one.
    bool savePieceToFile (const juce::File& f,
                          juce::int64 maxBytes = (juce::int64) upic::limits::kMaxPieceBytes);

    // v1.33.4 (M17): the same saver, but the destination can be a
    // document-provider document (Android) - a URL that is not a local file.
    bool savePieceToURL (const juce::URL& url,
                         juce::int64 maxBytes = (juce::int64) upic::limits::kMaxPieceBytes);

    // v1.33.4 (H12): the PM preset file operations, split out of the file
    // dialogs so the selftest can drive them without a chooser.
    // buildPmPresetText() returns the export text of the selected PM arc
    // (empty when no PM arc is selected); applyPmPresetFile() reads a preset
    // file and applies it to the selected PM arcs.
    juce::String buildPmPresetText();
    void applyPmPresetFile (const juce::File& f);

    // R4.1: the commit - the candidate the codec read is put in force.
    // The swap, the selection, the controls, the engine, the snapshot and
    // the messages are the shell's work; the document's format is the
    // codec's.
    void commitPieceModel (const upic::PieceModel& m, const upic::PieceDiagnostics& diag);

    // --- v1.11 VST3 plugin mode ---------------------------------------------
    bool isPluginMode() const noexcept { return pluginMode_; }
    // Host state: the same JSON text a saved .upic.json piece contains.
    juce::String pieceStateText();
    // Host input-bus channel count (0/1/2); the wrapper calls this from
    // prepareToPlay and from each processBlock.
    void setPluginInputChannelCount(int numChannels);
    // v1.33.4 (M24): how many channels the host wants written. A host layout
    // can have more input channels than output ones (stereo in, mono out),
    // and the extra input channels may be read-only memory - so only the
    // output channels are cleared and written.
    void setPluginOutputChannelCount(int numChannels)
    {
        if (! pluginMode_) return;
        outChannels.store (juce::jlimit (1, 2, numChannels), std::memory_order_relaxed);
    }

private:
    // R7.2: the stand-alone audio device. The host owns the manager and is
    // the device's callback; the app is the source it drives.
    void openStandaloneAudio (int numInputChannels, int numOutputChannels);
    juce::AudioIODevice* currentAudioDevice() const noexcept;
    void showAudioSettings();
    void closeAudioSettings();
    void showSettings();
    void closeSettings();
    void startOscReceiver();
    void stopOscReceiver();
    void applyOscSettings();
    void updateOscStatus();
    void rebindOscReceiver();
    void showClearWarning();
    void closeClearWarning();
    void clearCurrentPage();
    // v1.31 (U3): the UPIC's pitch transformations (transpose, invert).
    void transformPage (int op);
    // WP8: the scope the geometric transforms work on. The app remembers it,
    // so the choice survives from one command to the next.
    TransformScope transformScope = TransformScope::selection;
    int transformGroupId = -1;
    // WP9: the space whose frequency table the last conversion drew (-1 when
    // it was not a table).
    int convertedTableSpace = -1;
    // v1.31 (U4): the digitised wave page (the slot becomes a wavetable).
    bool waveFromSelectedSlot();

    // v1.11 VST3 plugin mode
    bool pluginMode_ = false;
    bool pluginFollowHost = false;

    // R7.2: the stand-alone audio device's adapter. It owns the device
    // manager and is the device's callback; the app is the source it drives.
    // It is declared last so it is destroyed first - after the destructor
    // body has closed it, and while every member it could still touch is
    // alive.
    std::unique_ptr<upic::StandaloneAudioHost> standaloneAudioHost;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
