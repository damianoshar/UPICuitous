#pragma once
#include <JuceHeader.h>
#include "GuerreroImport.h"
#include "GuerreroDocument.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>
#include <vector>
#include "UpicModel.h"
#include "UpicEngine.h"
#include "DocumentSession.h"
#include "ModelSnapshot.h"
#include "GuerreroEventRenderer.h"
#include "GuerreroWorkbench.h"
#include "GeneratorSidebar.h"
#include "ScoreEditor.h"
#include "ScoreViewBar.h"
#include "Knob.h"
#include "ArcListPanel.h"
#include "MidiHub.h"
#include "DeviceSettings.h"   // UPIC-278: the app's device choices
#include "ThemeRegistry.h"    // P11: the app's theme choice
#include "WaveformEditor.h"
#include "EnvelopeEditor.h"
#include "LibraryManager.h"
#include "OverlayPanels.h"
#include "HintsDrawer.h"     // P5: the hints panel's second place (the drawer)
#include "ToolOptionsPopup.h" // D2: the drawing tools' compact options card
#include "WaveformToolsPopup.h" // D16: the waveform editor's tools card
#include "EnvelopeToolsPopup.h" // D17: the envelope editor's tools card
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
#include "ScoreOscSender.h"
#include "NetworkSync.h"
#include "JobRunner.h"
#include "UpicButtonIcons.h"
#include "UpicLookAndFeel.h"       // R5.22: the app's look and feel, at an edge of its own
#include "UpicCaptionTooltips.h"   // P7: the caption-tooltip rule, shared by every surface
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

// Phase 3: the composition laboratory workspace inside the host shell. Defined
// to 1 by the root CMakeLists.txt for the desktop Guerrero build only; the
// Projucer app, the plugin and Android keep the shell without the lab files.
#ifndef UPIC_LAB_WORKSPACE
 #define UPIC_LAB_WORKSPACE 0
#endif

class LabWorkspace;

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "guerrero/core/OfflineRender.h"

// Phase 4: one lab audition buffer handed from the message thread to the
// host audio callback through the same lock-free handover the model and the
// Guerrero schedule use. An empty buffer is the stop publication.
struct LabPlaybackSnapshot : SnapshotBase
{
    std::shared_ptr<const std::vector<float>> samples; // interleaved
    int channels = 2;
    double sampleRate = 44100.0;
    std::uint64_t generation = 0;
    bool repeat = false;
};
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
// M40/W6: the workbench sidebar's splitter. A narrow strip on the sidebar's
// left edge: drag it to resize, double-click it to return to the default width.
//==============================================================================
class WorkbenchSidebarSplitter : public juce::Component
{
public:
    WorkbenchSidebarSplitter()
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    }

    std::function<void()> onDragStart;
    std::function<void (int)> onDragDelta;
    std::function<void()> onReset;

    void mouseDown (const juce::MouseEvent&) override
    {
        if (onDragStart != nullptr)
            onDragStart();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (onDragDelta != nullptr)
            onDragDelta (e.getDistanceFromDragStartX());
    }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (onReset != nullptr)
            onReset();
    }

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WorkbenchSidebarSplitter)
};

//==============================================================================
// Main UPIC window: transport + score page + wavetable/envelope editors.
// X=time, Y=pitch(log). Each arc = wavetable osc * envelope * intensity.
//==============================================================================
class MainComponent : public juce::Component,
                      public juce::AudioSource,
                      public juce::Timer,
                      private OscScrubReceiver::Listener
{
    // The suites read the shell's UI state through this friend; its
    // definition lives with the tests (Source/SelfTests/SelfTestAccess.h).
    friend struct SelfTestAccess;

public:
    // pluginMode (v1.11): VST3 wrapper - the host drives prepareToPlay /
    // getNextAudioBlock instead of an audio device, and the Live-tab input tap
    // reads the host's input bus (see setPluginInputChannels).
    explicit MainComponent(bool pluginMode = false);
    ~MainComponent() override;

    // Called by the standalone window after constructing its content.
    void startStandaloneOscInput();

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
    bool pieceHasUnsavedChanges() const
    {
#if GUERRERO_INTEGRATION
        if (savedPieceGuerreroIdentity && *savedPieceGuerreroIdentity != guerreroDocument.identity())
            return true;
#endif
        return document.isDirty();
    }
    void markPieceSaved() { document.markSaved(); }

    // The page is the shell's other white-box door. The suites that pin the
    // page's contents - the duration, the spaces, the groups, the arcs, the
    // zones - read the page itself instead of a mirror of each field. Index
    // -1 is the current page. The production code never calls this: it reads
    // `curPage()` (or `pages`) directly.
    const upic::Page& pageForTest (int index = -1) const
    {
        return index < 0 ? curPage() : pages[(size_t) index];
    }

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
    bool canUndo() const { return document.canUndo(); }
    bool canRedo() const { return document.canRedo(); }
    juce::String undoLabel() const;
    juce::String redoLabel() const;
    int undoDepth() const { return document.undoDepth(); }
    int redoDepth() const { return document.redoDepth(); }
    void undo();
    void redo();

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
    void showPitchTraceDialog();
    void startPitchTrace (size_t slotIndex, double start, double end,
                          double minHz, double maxHz, double smoothing, double silenceDb);
    void invalidatePitchTrace();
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

    // U12: the hard copy. The machine had a storage-tube imager on the 1976
    // order and printed page listings for the bank sheets (Médigue :130;
    // McCormack :132-135). JUCE 8 has no printing API at all, so the clone
    // prints by rendering: the page as drawn with its listing under it, on
    // one sheet the user sends to any printer.
    static juce::Image scoreSheetImage (const upic::Page& page,
                                        const juce::Image& pageDrawing);
    // U12b: more than one sheet. The imager copied the screen at its own size,
    // so a page wider than the sheet's band was two sheets of paper, not one
    // shrunken page - and a listing longer than the space under the last band
    // went on. One sheet of paper is painted, handed over, cleared and painted
    // again, so a run of twenty costs the same memory as one. The sheet is the
    // painter's: read or encode it inside the call, and return false to stop,
    // which is how scoreSheetImage takes the sheet it leads with.
    static void forEachScoreSheet (const upic::Page& page, const juce::Image& pageDrawing,
                                   const std::function<bool (const juce::Image&, int, int)>& onSheet);
    // How many sheets a page needs, without painting any of them. A sheet is
    // eight megabytes of pixels, so the count that answers "across how many
    // sheets" is kept in the same arithmetic the sheets are painted from.
    static int scoreSheetCount (const upic::Page& page, const juce::Image& pageDrawing);
    // More than one sheet cannot go through a save dialog, which names one
    // file: a run of sheets goes to a folder, the way the stems do - painted,
    // encoded and written one sheet at a time on the job thread.
    void saveSheetRun (const upic::Page& page, const juce::Image& pageDrawing,
                       const juce::String& stem, const juce::String& writtenLine);
    // U12c: a run is a run, whoever painted it. The folder, the job and the
    // copy into a picked document tree belong here; the sheets come from a
    // driver that hands each one over while the paper is still in hand.
    using SheetDriver = std::function<void (
                            const std::function<bool (const juce::Image&, int, int)>&)>;
    void saveSheetRun (int count, const juce::String& stem, const juce::String& writtenLine,
                       const SheetDriver& run);
    // U12: the banks too. The machine printed its waveform and envelope tables
    // as well as the page drawn on them, and a workshop reads a bank better on
    // paper than by clicking through eight slots.
    static juce::Image bankSheetImage (const std::vector<upic::Waveform>& waves,
                                       const std::vector<upic::Envelope>& envs);
    // U12c: banks beyond what one sheet holds continue on the next instead of
    // being counted in a sentence that says they were left out. Same streamed,
    // reused paper as the page's run: the first sheet leads, the rest follow.
    static void forEachBankSheet (const std::vector<upic::Waveform>& waves,
                                  const std::vector<upic::Envelope>& envs,
                                  const std::function<bool (const juce::Image&, int, int)>& onSheet);
    static int bankSheetCount (const std::vector<upic::Waveform>& waves,
                               const std::vector<upic::Envelope>& envs);
    // U12d: a booklet is paper, and paper travels as a PDF. JUCE 8 has no PDF
    // writer to go through, so the container is built here from the same streamed
    // sheets: a page tree, and one run-length encoded RGB image per sheet - which
    // keeps a sheet a drawing rather than a photograph. Returns the pages it
    // wrote, or -1 with the reason in `error`.
    static int bookToPdf (const SheetDriver& run, const juce::String& title,
                          juce::MemoryBlock& pdf, juce::String& error);
    // The one file a booklet is, picked first and painted on the job thread.
    void saveSheetPdf (const juce::String& title, const juce::String& suggestedName,
                       const juce::String& writtenLine, const SheetDriver& run);
    // Both sheets leave the app the same way: encoded here on the message
    // thread, written on the job thread, with the caller's own line in the
    // flash that finishes it.
    void saveSheetImage (const juce::Image& sheet, const juce::String& pickerTitle,
                         const juce::String& writtenLine);
    void showScoreListing();
    void printScoreWithDialog();
    void printBankSheet();
    void saveBookAsPdf();   // U12d: the page and the banks, one PDF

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
    void sampleExtractScrubForTest (double timeSec)
    {
        if (score.onScrubPreview) score.onScrubPreview (timeSec);
    }

    // --- WP9: the multi-page workspace ---
    // Opens or closes the workspace. The workspace needs two pages to show
    // (each canvas shows a different one), so a piece with one page cannot
    // have one - the command says so and changes nothing.
    // The pages (and the split) can be given: that is how a piece's own
    // layout comes back.
    bool setWorkspaceOpen (bool on, const std::vector<int>& pageList = {},
                           double split = 0.5);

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
    // Expand every group, clear Collapse and bring the envelope and waveform
    // editor panels back (Panels turns them off).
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
    // --- P11: the theme preference ----------------------------------------
    // The theme is remembered by its preference name ("modern" or
    // "historical") in the same store as the session and device settings,
    // under the key "theme". The selftest never enables the persistence, so
    // it always starts in the modern theme; the app loads its saved theme
    // before the controls are built.
    //
    // Switching the theme is view state only: the piece, the model, the undo
    // history and the audio never change. The widgets that read the active
    // theme repaint, and the layout re-measures its captions in the new
    // type.
    upic::theme_registry::ThemeId currentThemeChoice() const;
    void selectTheme (upic::theme_registry::ThemeId id);
    void loadThemeChoice();
    void saveThemeChoice() const;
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
    void seekPlayheadForTest (double t) { seekPlayhead (t); }
    // --- F4 (2026-11-17): the focus views --------------------------------
    // A focus view maximises one panel: the score, the wave editor or the
    // envelope editor. The permanent strip (Menu, Play/Stop, the tool and
    // Restore) stays, every other group and the other editors go, and
    // leaving the focus restores the layout exactly as it was - the panel
    // sizes, the scroll positions and the zoom levels are untouched.
    enum class FocusPanel : int { none = 0, score = 1, wave = 2, env = 3 };
    void setFocusedPanel (FocusPanel p);

    // --- the collapse controls -------------------------------------------
    // Four controls in the permanent strip - one per way of clearing the
    // screen and one that does all three. They are view state only: the
    // piece, the undo history and the audio never change.
    //
    //   Panels    close every floating tool surface (the settings overlays,
    //             the table editors, the mixer/group/sequence/performance
    //             cards, the workbench and the hints drawer) and the bottom
    //             envelope/waveform editor panels. Its face lights up while
    //             the panels are closed, and a press from that state brings
    //             the envelope and waveform panels back. The clear-page
    //             confirmation is left alone - it is a question, not a tool.
    //   Collapse  fold every toolbar card (File, Transport, Sequences, ...)
    //             to its header without touching the user's own fold
    //             levels, the editors or the open tool panels. A second
    //             press brings the cards back exactly as they were.
    //   Layers    hide the canvas's guide layers (the grid, the on-canvas
    //             hints and the sieve/zone guides) - the arcs stay.
    //   Close all the three at once.
    void closeToolPanels();
    // The Panels toggle's own state: any open floating tool surface, and
    // the envelope/waveform editor panels (the face), plus the hints for
    // the press decision.
    bool anyToolSurfaceOpen() const;
    bool anyPanelOpen() const;
    bool toolPanelsClosed() const;
    void syncPanelsToggle();
    void toggleToolPanels();
    // D2: the drawing tools' options card.
    void showToolOptions();
    void closeToolOptions();
    // D16: the waveform editor's tools card.
    void showWaveTools();
    void closeWaveTools();
    // D17: the envelope editor's tools card.
    void showEnvTools();
    void closeEnvTools();
    void setToolsCollapsed (bool on);
    void setCanvasLayersHidden (bool on);
    void closeAllTools();
    // The snap-UI overflow: one 3-dot per toolbar band, listing the cards of
    // that band that do not fit; choosing one pins it to the front of the
    // band. The waveform and envelope rows have their own 3-dots.
    void buildBandOverflowControls();
    juce::TextButton& ensureBandOverflowBtn (int band);
    void showBandOverflowMenu (int band);
    void showEditorOverflowMenu (juce::TextButton& owner,
                                 const std::vector<juce::Component*>& hidden);
    // The tab strip's own 3-dot (snap mode): the view toggles (Arcs,
    // Workspace, Wave, Env, Hints) and any material tab that do not fit are
    // listed there; choosing one invokes it (view state only).
    void showTabOverflowMenu();
    // The four collapse controls stay above every full-window tool surface:
    // an open panel must never cover the button that closes it. The modal
    // questions (the clear-page confirmation and the Guerrero dialog) stay
    // above the strip.
    void raiseCollapseControls();
    // The editors as the layout sees them: their own view toggles decide.
    bool waveEditorShown() const { return showWaveEd; }
    bool envelopeEditorShown() const { return showEnvEd; }
    // Push the canvas's view layers from the app's state: the grid, the
    // sieve/zone guides and the on-canvas hints follow the Layers switch;
    // the hints also follow the Hints toggle.
    void applyCanvasLayers();

    void paint(juce::Graphics& g) override;
    void resized() override;

    // M40: the Guerrero workbench docks as a right-hand sidebar. The shell
    // lays out in the remaining left area and the workbench is given the
    // right column; both return to the full window when it is closed.
    int workbenchSidebarWidth() const;
    // W6: a window too narrow to hold the shell minimum plus the sidebar
    // minimum uses the workbench as a full-window sheet instead.
    bool workbenchInSheetMode() const;
    // W7: the Performance generator sidebar uses the same dock/resize/hide
    // policy. Its preview arcs live in the score's ghost layer and are never
    // part of the page or the undo history until Apply.
    int generatorSidebarWidth() const;
    bool generatorInSheetMode() const;
#if GUERRERO_INTEGRATION
    void showGeneratorSidebar (int kind = -1);
    void closeGeneratorSidebar();
    void refreshGeneratorPreview();
    bool applyGeneratorSidebar();
    void clearGeneratorPreview (const juce::String& statusText = {});
#endif
    juce::Rectangle<int> shellContentBounds() const;
    // The two keyboard doors: Space is the transport's play/stop, and P1's
    // Escape leaves a focus view when no overlay or value editor owns it.
    // One override serves both, so the two rules never disagree about which
    // of them owns a key.
    bool keyPressed (const juce::KeyPress& key) override;
    void timerCallback() override;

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
    void buildCollapseControls();
    void buildAudioOverlay();
    void buildSettingsOverlay();
    void buildClearOverlay();
    void buildToolOptionsPopup();
    void buildWaveToolsPopup();
    void buildEnvToolsPopup();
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
    void buildAdditiveControls();   // U9g: the Bank tab's card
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
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Lab layout fix: the Performance 3-dot overflow buttons belong to the
    // shell's layout, not to the lab surface that covers it.
    void hideHostOverflowForLab();
#endif

    // P3: a caption that does not fit its control is ellipsized by the
    // look and feel, so the control's tooltip has to carry the whole
    // caption. The rule runs after the layout, when every control knows
    // its final width.
    //
    // P7: the rule belongs to no surface - the workbench and the
    // composition laboratory run the same one - so it lives in its own
    // header and keeps its own memory here.
    void ensureCaptionTooltips();

    upic::CaptionTooltipRule captionTooltipRule;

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
    int drawMatMode = 0;                 // the material the canvas is on (0 osc / 1 sample / 2 live / 3 PM / 5 bank)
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
    std::atomic<bool> muteWhileDragging { true };        // mute the score while dragging
    std::atomic<int> dragSmoothMs { 20 };              // fade time on release
    // L2: message-thread state for the open score gesture. An arc dragged in
    // place publishes while it moves (continuous, no fade/reset); the release
    // carries the same flag so the final snapshot is not mistaken for a
    // structural change. Other gestures keep the normal fade/reset.
    bool smoothGestureEdit = false;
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
                              invoke = std::forward<Callback> (callback)]() mutable
        {
            std::lock_guard<std::mutex> lock (gate->mutex);
            if (gate->alive.load (std::memory_order_acquire))
                invoke (*component);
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
                    if ((std::uint32_t) slot.generation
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
    std::uint64_t pitchTraceGeneration = 0;
    std::weak_ptr<upic::Job> pitchTraceJob;
    juce::Component::SafePointer<juce::AlertWindow> pitchTraceDialog;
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
    juce::ToggleButton monBtn{ "Monitor" };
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
    juce::Label inGainLab{ {}, "Input" };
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
    // M37: Undo/Redo, arc clipboard and the moved Settings/Clear buttons
    // live on the permanent main button row.
    juce::TextButton undoBtn{ "Undo" }, redoBtn{ "Redo" };
    juce::TextButton cutBtn{ "Cut" }, copyBtn{ "Copy" }, pasteBtn{ "Paste" };
    // M37: the drawing tools are direct buttons in their own toolbar card;
    // the old Tool dropdown is kept only as a hidden compatibility child.
    std::array<juce::TextButton, 12> drawToolBtns;
    std::vector<upic::Arc> arcClipboard;
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Phase 3: the Performance | Lab workspace switch in the permanent strip.
    juce::TextButton workspacePerfBtn{ "Performance" };
    juce::TextButton workspaceLabBtn{ "Lab" };
#endif
    juce::TextButton audioBtn{ "Audio" };
    juce::TextButton settingsBtn{ "Settings" };
    juce::ToggleButton loopBtn{ "Loop" }, seqBtn{ "Sequence" }, revPlayBtn{ "Reverse" }, pressBtn{ "Pressure" }, scrubBtn{ "Scrub" };
    // WP8: the performance view (the screen a performer works from).
    juce::TextButton perfBtn{ "Performance" };
    // scrub audition controls
    juce::Label scrubLenLab{ {}, "Scrub length" }, scrubCrossLab{ {}, "Crossfade" }, scrubTailLab{ {}, "Release tail" };
    juce::Label scrubGrainLab{ {}, "Hold grain" };
    upic::Knob scrubLenSlider, scrubCrossSlider, scrubTailSlider, scrubGrainSlider;
    juce::Label grainLab{ {}, "Grain" };
    upic::Knob grainSlider;

    // drag-edit smoothing controls
    juce::ToggleButton muteDragBtn{ "Mute drag" };
    juce::Label dragSmoothLab{ {}, "Smooth" };
    upic::Knob dragSmoothSlider;

    juce::ComboBox pageBox, toolBox, waveBox, envBox, waveEditBox, envEditBox, pmIndexEnvBox, pmPresetBox, pmOpsBox;
    juce::ComboBox dynBox;   // U10: the dynamic the next stroke is drawn under
    juce::TextButton pmImportBtn{ "Import" }, pmExportBtn{ "Export" };
    juce::TextButton pageAddBtn{ "+" }, pageDupBtn{ "Duplicate" }, pageDelBtn{ "-" };
    upic::Knob durSlider, masterSlider, intenSlider, pmRatioSlider, pmIndexSlider, pmFeedbackSlider, tempoSlider;
    // U9g: the additive bank's own controls. The three dials are the arc's
    // addCount / addRatioBase / addRolloff and the two buttons its switches;
    // they belong to the Bank tab's card and to no other material.
    upic::Knob addCountSlider, addBaseSlider, addRolloffSlider;
    juce::Label addCountLab{ {}, "Partials" }, addBaseLab{ {}, "Base" }, addRolloffLab{ {}, "Rolloff" };
    juce::TextButton addOddBtn{ "Odd only" }, addNormBtn{ "Normalise" };
    juce::Label durLab{ {}, "Duration" }, masterLab{ {}, "Master" }, intenLab{ {}, "Intensity" };
    juce::Label dynLab{ {}, "Dynamic" };   // U10: the dynamic the next stroke takes
    juce::Label timeLab, statusLab;
    // v1.34.5: the status card is measured to its text, so a materially
    // different status string re-flows the cards once (async, coalesced).
    bool statusLayoutPending = false;
    static constexpr int kStatusMinWidthDp = 220;

    juce::ToggleButton snapBtn{ "Snap" };
    // D7: geometry magnets. The quick toggle joins the Tools flow group
    // (the same session preference the tool options card lists).
    juce::ToggleButton snapToGeoBtn{ "Snap to geometry" };
    juce::ToggleButton intensityDisplayBtn { "Show intensity" };
    juce::ToggleButton liveAuditionBtn { "Live audition" };
    // U8: the band above the workspace's canvases, declined by choice - it is
    // the one readout that takes room off the canvas.
    juce::ToggleButton pieceBandBtn { "Show piece band" };
    // U8: the band's voice, which is a different ask from its room. The caption is short
    // because this card's cells are packed by measured width, not by count.
    juce::ToggleButton pieceVoiceBtn { "Speak page joins" };
    juce::Component::SafePointer<ScoreEditor> drawingToneCanvas;
    // v1.8 one strip: each material is a tab AND its own canvas layer
    // (Osc = mode 0, Sample = mode 1, Live = mode 2, Hz grid)
    // v1.7 view toggles: bottom editors + instruction hints (right end of
    // the same strip)
    juce::TextButton waveTog{ "Wave" }, envTog{ "Env" }, hintsTog{ "Hints" };
    bool showWaveEd = true, showEnvEd = true, showHints = true;

    // The fixed-size UI mode: every element keeps its default (maximised
    // window) size, and the bands that do not fit move their hidden cards
    // behind the band's 3-dot instead of resizing. Session state, never
    // piece state. A session saved before the setting existed loads with it
    // off, so the established layout stays the default.
    bool snapUi = false;

    // The collapse controls in the permanent strip. `toolsCollapsed` folds
    // every toolbar card to its header in the layout; `canvasLayersHidden`
    // hides the canvas guide layers. The bottom editors are the view
    // toggles' own state (`showWaveEd`/`showEnvEd`), which Panels turns off
    // and Restore brings back.
    juce::TextButton closePanelsBtn{ "Panels" };
    juce::TextButton collapseToolsBtn{ "Collapse" };
    juce::TextButton hideLayersBtn{ "Layers" };
    juce::TextButton closeAllToolsBtn{ "Close all" };
    bool toolsCollapsed = false;
    bool canvasLayersHidden = false;

    // Snap-UI overflow: one 3-dot per band, with the hidden card names its
    // menu lists and the card pinned to the front of the band.
    std::array<juce::String, 4> bandPins;
    std::array<std::vector<juce::String>, 4> bandHiddenCards;
    std::array<std::unique_ptr<juce::TextButton>, 4> bandOverflowBtns;
    juce::TextButton wavePresetOverflowBtn{ "More" }, envPresetOverflowBtn{ "More" };
    std::vector<juce::Component*> waveHiddenPresets, envHiddenPresets;
    // The tab strip's own 3-dot (snap mode) and the cells it lists.
    juce::TextButton tabOverflowBtn{ "More" };
    std::vector<juce::Component*> tabHiddenButtons;

    // F5: the fold state per group (session state) and the strip that keeps
    // the essential controls reachable at every level.
    std::map<juce::String, GroupLevel> groupLevels;
    // While toolsCollapsed is on, the cards the user opened one by one from
    // their headers. It leaves the user's own fold levels alone and is
    // cleared when Collapse is switched off or a session is loaded.
    std::set<juce::String> collapsedExpandedGroups;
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

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Phase 3: the unified workspace. Performance is the host shell; Lab is
    // the composition laboratory over the same shared GuerreroDocument. The
    // lab workspace is built on first entry and reused; the host components
    // and the audio host stay alive underneath.
    enum class Workspace { performance, lab };
    Workspace activeWorkspace = Workspace::performance;
    std::unique_ptr<LabWorkspace> labWorkspace;
    int labWorkspaceCreatedCount = 0;
    void refreshWorkspaceButtons();
    void closeHostOverlaysForLab();

    // Phase 4: the host audio adapter for the lab's audition. The host owns
    // the only audio device; the lab's Play/Stop calls toggleLabPlayback(),
    // which renders the shared composition offline and streams the buffer
    // through the host's audio callback.
    void startLabPlayback (const guerrero::Composition* audition = nullptr,
                           guerrero::OfflineRenderTimbre timbre = guerrero::OfflineRenderTimbre::Sine,
                           bool repeat = false);
    void stopLabPlayback();
    void toggleLabPlayback();
    void seekLabPlayback (double fraction);
    bool labPlaybackIsPlaying() const
    {
        return labPlaybackRequestedGeneration.load (std::memory_order_acquire) != 0
            && ! labPlaybackFinished.load (std::memory_order_acquire);
    }
    void mixLabPlayback (float* left, float* right, int numSamples, double sampleRate);
    SnapshotHandover<LabPlaybackSnapshot> labPlaybackPublisher;
    LabPlaybackSnapshot* labPlaybackLive = nullptr;       // audio-thread live
    std::uint64_t labPlaybackGeneration = 0;              // message thread
    std::uint64_t labPlaybackSeenGeneration = 0;          // audio thread
    double labPlaybackCursorFrames = 0.0;                 // audio thread
    bool labPlaybackPublished = false;                    // message thread
    // -1 means no seek request; the audio thread adopts a requested fraction
    // at the start of its next block and resets it.
    std::atomic<double> labPlaybackSeekFraction { -1.0 };
    std::atomic<std::uint64_t> labPlaybackRequestedGeneration { 0 };
    std::atomic<bool> labPlaybackFinished { false };
    std::atomic<double> labPlaybackPositionSeconds { 0.0 };
    std::atomic<double> labPlaybackLengthSeconds { 0.0 };
    juce::String labPlaybackError;                        // message thread
#endif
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
    juce::Label oscPortLab{ {}, "UDP port" }, oscGroupLab{ {}, "Group" }, oscMcPortLab{ {}, "Multicast port" };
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
    juce::Label stepDivLab{ {}, "Divisions/oct" };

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
    // The card is the Amplitude card, so the caption names what the box
    // chooses rather than repeating it.
    juce::Label ampTableLab{ {}, "Table" };
    juce::TextButton ampTableBtn{ "Tables..." };
    AmpTableEditor ampTableEd;

    // WP3: the arc groups (non-destructive, per page).
    juce::TextButton groupBtn{ "Groups..." };

    // WP5: the independent modulating arc.
    juce::Label arcModLab{ {}, "Modulator" }, arcModTgtLab{ {}, "Target" }, arcModDepthLab{ {}, "Depth" };
    juce::ComboBox arcModBox, arcModTgtBox;
    juce::Slider arcModSlider;
    bool modLevelsEditing = false;

    // WP4: the performance sequences.
    juce::Label seqLab{ {}, "Sequence" };

    // --- WP6.4: the mixer UI (the channel model is WP6.1) ---
    // NOTE: WP7 adds its library/extraction controls in its own marked
    // block below; keep edits inside these markers.
    juce::Label channelLab{ {}, "Channel" };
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
    juce::Label warpLab{ {}, "Tempo sweep" };
    // U9: the page's two grains - the UPIC's pg and ag, spelled out on the
    // card because the machine's abbreviations are not the clone's vocabulary.
    // The knob's value is a count of steps, and 0 (its lowest stop) means
    // continuous.
    upic::Knob pitchGrainKnob;
    juce::Label pitchGrainLab{ {}, "Pitch Grain" };
    upic::Knob ampGrainKnob;
    juce::Label ampGrainLab{ {}, "Amp Grain" };

    // v1.27: Clear is destructive, so it asks first. An in-app overlay keeps
    // this working on Android, where floating dialogs cannot be dismissed.
    // v1.30 (5.3 refactor): the overlay type lives in OverlayPanels.h.
    ClearOverlay clearOverlay;
    juce::TextButton clearConfirmBtn{ "Clear page" }, clearCancelBtn{ "Cancel" };

    // D2: the drawing tools' options card. The opener lives in the Tools
    // flow group, so the permanent strip keeps its shape.
    ToolOptionsPopup toolOptionsPopup;
    // D16: the waveform editor's shape tools, whole-wave commands and
    // additive partials. The opener is in the editor's title row.
    WaveformToolsPopup waveToolsPopup;
    // D17: the envelope editor's generators, mirrors and whole-curve
    // commands. The opener is in the editor's header row.
    EnvelopeToolsPopup envToolsPopup;
    upic::score_render::ReferenceLayer referenceLayer;
    juce::TextButton toolOptionsBtn{ "Options" };
    // v1.9: live pitch algorithm for LIVE-tab arcs (session-only setting)
    juce::ComboBox livePitchBox;
    juce::Label livePitchLab{ {}, "Live pitch" };

    // v1.20 (wave 18): the live reverse - the microphone's last N seconds
    // played backwards. N (the buffer duration) is the user's choice.
    juce::Label liveRevLab{ {}, "Reverse length" };
    juce::ComboBox liveRevLenBox;
    juce::TextButton liveRevBtn{ "Reverse" };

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
    juce::TextButton revBtn{ "Reverse" };
    upic::Knob refSlider;
    juce::Label slotLab{ {}, "Slot" }, refLab{ {}, "Reference" }, matHintLab;
    // P5: the hints panel's second place. The sidebar (the column beside
    // the cards) needs a large window; the drawer is the same two texts as
    // an overlay card over the canvas, so the Hints toggle always has
    // something to show.
    HintsDrawer hintsDrawer;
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
    juce::TextButton normMatBtn{ "Normalise" }, fadeMatBtn{ "Fade" }, resetMatBtn{ "Reset" };

    // v1.8 the one tab strip (replaces the Material dropdown AND the old
    // Score / Live pitch tabs): each material is its own tab + canvas layer
    // - Osc (wavetable), Sample (slots + capture), Live (mic), PM (carrier +
    //   modulator), Bank (partials riding the arc)
    juce::TextButton matOscTog{ "Osc" }, matSampleTog{ "Sample" }, matLiveTog{ "Live" }, matPmTog{ "PM" };
    // U9h: the fifth tab. Its caption comes from the edge in buildMaterialTabs,
    // so the initializer here is only the name the button carries before that.
    juce::TextButton matBankTog{ "Bank" };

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
    // P5: whether the canvas can hold the arc list's panel. The toggle
    // says so when the user asks for a panel that does not fit.
    bool arcListFits = true;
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
    upic::scoreOsc::Sender scoreOscSender;
    upic::NetworkSync networkSync;
    juce::OSCSender networkSender;
    std::atomic<double> networkRate { 1.0 };
    bool applyingNetworkAction = false;
    struct NetworkTimer final : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { if (tick) tick(); }
    } networkTimer;
    const upic::NetworkSync::Send networkSend = [this] (const juce::OSCMessage& packet)
    {
        if (! networkSender.send (packet)) networkSendFailed = true;
    };
    bool networkSendFailed = false;
    void setNetworkRole (upic::NetworkSync::Role);
    void networkTick();
    void networkTransportReceived (const juce::OSCMessage&) override;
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
    juce::Label pmRatioLab{ {}, "Ratio" }, pmIndexLab{ {}, "Index" }, pmIndexEnvLab{ {}, "Index env" }, pmFeedbackLab{ {}, "Feedback" }, pmPresetLab{ {}, "Preset" }, pmOpsLab{ {}, "Operators" }, tempoLab{ {}, "BPM" }, stickLab{ {}, "Stick (global)" }, gridLab{ {}, "Time grid (global)" }, sieveMLab{ {}, "Modulus" }, sieveRLab{ {}, "Remainders" };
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
    juce::TextButton assignBtn{ "Assign to selected" }, delArcBtn{ "Delete selected" }, muteArcBtn{ "Mute selected" };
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
    void publishModelSnapshot (bool continuous = false); // v1.18: message -> audio handover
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
    // U9g: the Bank card's own values, written onto an arc that is being born on
    // the bank layer. Every door that makes an arc takes the bank on show, the
    // same rule the PM block at each of those doors follows - an arc left at
    // Arc.h's addCount 0 is silent.
    void applyBankVoice (upic::Arc& a) const;
    void updateStrokeLabel();         // U10: the label the next stroke is drawn under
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
    void setMaterial(int m);          // v1.8: tab + canvas layer (0 osc, 1 sample, 2 live, 3 PM, 5 bank)
    void syncMaterialTabs();          // tab toggles follow drawMatMode
    void loadSampleIntoSlot(int slotIndex);
    void pushSieve();                 // sieve UI -> state + ScoreEditor
    void applyStepToSelection();      // v1.32: the discrete frequency space
    void applySpaceToSelection();     // v1.33: the arc's frequency space
    // M37: the drawing-tool buttons select the tool in every canvas, and
    // the arc clipboard cuts/copies/pastes the selected arcs on the current
    // page (shared across the Osc, Sample, Live and PM material editors).
    void setDrawingTool (int index);
    void updateToolButtons();
    void copySelectedArcs();
    void cutSelectedArcs();
    void pasteArcs();
    void updateUndoRedoButtons();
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
    void pushPageGrain();             // U9: the page's pitch and amplitude grains
    void runGenerator(int kind);      // procedural arc generation (nUPIC-style)

    // --- Guerrero integration -------------------------------------------
    // Guerrero import is declared in the public section below.
    void exportStems();               // one WAV per voice into a folder
    void flash(const juce::String& m); // transient status message (4s)
    // Phase 3: the one File menu. The strip's File button and the lab
    // workspace header's File button open the same menu under their own
    // target component.
    void showFileMenu (juce::Component* target);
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
    int insertGuerreroArcsInCommand (upic::Page& page,
                                     const std::vector<upic::GuerreroImportArc>& arcs,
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
    void importGuerreroStationWithDialog();
    bool importGuerreroStation (const juce::URL& url);
    void saveGuerreroDocumentWithDialog();

    // W6: the working document's autosave. Every successful commit, undo/redo
    // and load writes the canonical document to one guarded local file through
    // the atomic picked-file writer; failures are reported in the workbench's
    // status line and never touch a previous snapshot. A reopen restores it.
    juce::File guerreroAutosaveFile() const;
    bool guerreroAutosaveEnabled() const;
    void saveGuerreroDocumentAutosave();
    bool restoreGuerreroDocumentAutosave();
    juce::String guerreroAutosaveStatusText() const;
#if UPIC_LAB_WORKSPACE
    // Phase 5: the shared recent-document list. The shell loads from a known
    // file (the File menu's recent entries and the Open dialog) and records
    // every load and save in the one list the laboratory reads and writes.
    void loadGuerreroDocumentFromFile (const juce::File& file);
    void rememberRecentGuerreroDocument (const juce::File& file);
    void refreshRecentGuerreroDocuments();
    void clearRecentGuerreroDocuments();
#endif

    // P0.2b: build and publish the audio schedule from the current canonical
    // composition. Called after a load and when Play starts. The audio thread
    // takes the immutable snapshot and renders it; this build runs on the
    // message thread.
    bool publishGuerreroSchedule(); // true when a scheduled note uses Live input

    // P0.2j: the host material the Guerrero events are played with: the
    // current draw voice. The PM part carries the host's own chain - the
    // operator count, the first stage's ratio and index, the deeper stages
    // of the selected PM arc when there is one, and the index envelope.
    upic::GuerreroHostMaterial currentGuerreroMaterial() const;
    juce::String describeGuerreroVoiceMaterial (int voice) const;
    juce::String editGuerreroVoiceMaterial (int voice, bool capture, bool useGendyn = false);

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
                                 upic::GuerreroProjectionKind kind, const upic::Page& page) const;
    int staleGuerreroArcCount();
    void rebakeGuerreroDocument();

    // P0.1g+: freeze a projection against document changes, rebind it to the
    // current document without re-projecting, and adopt arcs that were saved
    // before the binding existed (the migration path).
    static bool isStaleGuerreroBinding (const upic::GuerreroDocumentBinding& binding,
                                        std::uint64_t identity, const upic::Page& page);
    int freezeGuerreroProjection (bool frozen);
    int rebindGuerreroProjection();
    int adoptUnboundGuerreroArcs();

    // True when at least one bound projection is frozen. The workbench's
    // freeze button is a toggle: it unfreezes when everything is held.
    bool hasFrozenGuerreroArcs();

    // P2/H9: the workbench overlay (the document header, the six tabs, the
    // inspector/status and the two action rows). It edits the canonical
    // Guerrero document, so every change is one validated, undoable revision.
    void showGuerreroWorkbench();
    void closeGuerreroWorkbench();
    // W6: Bring Lab to workbench and Open in Lab are the two directions of
    // one handoff. Both read the same shared document/history; the lab stays
    // alive behind the workbench, so no file round-trip happens.
    void bringLabToWorkbench();
    void openLabFromWorkbench();

    // Rebuild the workbench's status and its action row from the current
    // document and page. Called when it opens, after its edits, and when a
    // file command it started finishes.
    void refreshGuerreroWorkbench();

    // Phase 3: resync the lab workspace (when it exists) after a change made
    // outside the laboratory. A no-op when the lab workspace is not built.
    void refreshLabWorkspaceFromDocument (bool reopenStation = false);
    void refreshLabVoiceMaterial();

#if UPIC_LAB_WORKSPACE
    // Phase 3: the unified workspace. Performance is the host shell; Lab is
    // the composition laboratory over the same shared document, one history
    // and one audio owner.
    void showLabWorkspace();
    void showPerformanceWorkspace();
    bool isLabWorkspaceActive() const;
    int  labWorkspaceCreationCount() const { return labWorkspaceCreatedCount; }
#if UPIC_ALLOW_TEST_HOOKS
    // Test hooks for the workspace self-test and --lab-workspace-check.
    LabWorkspace* labWorkspaceForTest() { return labWorkspace.get(); }
    std::size_t selectedArcCountForTest() { return document.selection().arcSelection.size(); }
    bool isLabWorkspaceActiveForTest() const { return isLabWorkspaceActive(); }
    int  labWorkspaceCreatedCountForTest() const { return labWorkspaceCreatedCount; }
    bool labPlaybackActiveForTest() const { return labPlaybackIsPlaying(); }
    bool hostOverflowVisibleForTest() const
    {
        if (tabOverflowBtn.isVisible() || wavePresetOverflowBtn.isVisible()
            || envPresetOverflowBtn.isVisible())
            return true;
        for (const auto& b : bandOverflowBtns)
            if (b != nullptr && b->isVisible())
                return true;
        return false;
    }
    double labPlaybackPositionForTest() const
    {
        return labPlaybackPositionSeconds.load (std::memory_order_relaxed);
    }
    double labPlaybackLengthForTest() const
    {
        return labPlaybackLengthSeconds.load (std::memory_order_relaxed);
    }
    juce::String labPlaybackErrorForTest() const { return labPlaybackError; }
    void labSeekForTest (double fraction) { seekLabPlayback (fraction); }
#endif
#endif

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

    // The shared composition stays authoritative for UPIC projections.
    // The file-facing piece commands persist the score alongside the piece.
    upic::GuerreroDocument guerreroDocument;
    std::optional<std::uint64_t> savedPieceGuerreroIdentity;
    void restorePieceGuerrero (const juce::URL& url, const juce::var& piece);

    // W6: the autosave override (empty = the application-data file), the time
    // of the last successful snapshot, and the last write/restore failure.
    juce::File guerreroAutosaveFileOverride;
    juce::int64 guerreroAutosaveTimeMs = 0;
    juce::String guerreroAutosaveError;

    // P2/H9 M1: the workbench shell over the canonical document.
    upic::GuerreroWorkbench guerreroWorkbench;
    // M40/W6: the sidebar's splitter and its remembered width (0 = default),
    // plus whether the sidebar was open when the session was last saved.
    WorkbenchSidebarSplitter workbenchSplitter;
    int workbenchSidebarWidthSetting = 0;
    int workbenchDragStartWidth = 0;
    bool workbenchSidebarOpen = false;

    // W7: the Performance generator sidebar and its live-preview ghost.
    GeneratorSidebar generatorSidebar;
    WorkbenchSidebarSplitter generatorSplitter;
    int generatorSidebarWidthSetting = 0;
    int generatorDragStartWidth = 0;
    bool generatorSidebarOpen = false;
    std::vector<upic::Arc> generatorPreviewArcs;
    juce::String generatorPreviewError;
    int arcInsertModeOverride = -1;

    // P0.2b: the audio-thread renderer and the immutable schedule handover.
    // `guerreroScheduleLive` is audio-thread owned; the publisher is message
    // thread owned.
    upic::GuerreroEventRenderer guerreroRenderer;
    std::atomic<bool> gendynPlaybackReady { false };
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
    void setGuerreroAutosaveFileForTest (const juce::File& file)
    {
        guerreroAutosaveFileOverride = file;
    }
    juce::File guerreroAutosaveFileForTest() const { return guerreroAutosaveFile(); }
    bool restoreGuerreroDocumentAutosaveForTest()
    {
        return restoreGuerreroDocumentAutosave();
    }
    bool importGuerreroStationForTest (const juce::File& file) { return importGuerreroStation (juce::URL (file)); }
    void saveGuerreroDocumentAutosaveForTest() { saveGuerreroDocumentAutosave(); }
    juce::String guerreroAutosaveStatusForTest() const
    {
        return guerreroAutosaveStatusText();
    }
    bool guerreroAutosaveFailedForTest() const
    {
        return guerreroAutosaveError.isNotEmpty();
    }
    int freezeGuerreroProjectionForTest (bool frozen) { return freezeGuerreroProjection (frozen); }
    int rebindGuerreroProjectionForTest() { return rebindGuerreroProjection(); }
    int adoptUnboundGuerreroArcsForTest() { return adoptUnboundGuerreroArcs(); }
    int clearGuerreroBindingsForTest();
    bool workbenchSidebarOpenForTest() const { return workbenchSidebarOpen; }
    GeneratorSidebar& generatorSidebarForTest() { return generatorSidebar; }
    bool generatorSidebarOpenForTest() const { return generatorSidebarOpen; }
    int generatorSidebarWidthForTest() const { return generatorSidebarWidth(); }
    bool applyGeneratorSidebarForTest() { return applyGeneratorSidebar(); }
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
    // P0.1f: the page's own identity - the id, not the index.
    int pageIdForTest (int index) const;
    int pageCountWithIdsForTest() const;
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
    bool midiScrubRunning() const { return scrubActive; }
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
    juce::String buildPmPresetText (bool native = false);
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
        outChannels.store (juce::jlimit (1, upic::limits::kMaxChannels, numChannels),
                           std::memory_order_relaxed);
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
    void applyOscSettings();
    void updateOscStatus();
    void rebindOscReceiver();
    void showClearWarning();
    void closeClearWarning();
    void clearCurrentPage();
    // D7: geometry magnets and guide layers. Each guide command is one
    // edit transaction; a no-op remove makes neither an undo step nor a
    // snapshot publication.
    void setSnapToGeometryUi (bool on);
    void applyDrawingFeedback();
    void applyBandVisibility();
    void applyBandVoice();
    void wireDrawingFeedback (ScoreEditor&);
    void updateDrawingTone (ScoreEditor&, double hz, float intensity);
    void showReferenceLayers();
    void chooseReferenceImage();
    void repaintReferenceLayers();
    void addGuideAtPlayhead (bool vertical);
    void removeAllGuides();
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
    bool oscInputAvailable = false;
    bool pluginFollowHost = false;

    // R7.2: the stand-alone audio device's adapter. It owns the device
    // manager and is the device's callback; the app is the source it drives.
    // It is declared last so it is destroyed first - after the destructor
    // body has closed it, and while every member it could still touch is
    // alive.
    std::unique_ptr<upic::StandaloneAudioHost> standaloneAudioHost;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
