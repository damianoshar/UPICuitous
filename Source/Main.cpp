#include "SelfTests/HostTestAccess.h"
#include "ExactValue.h"
#include <JuceHeader.h>
#include "MainComponent.h"
#include "AndroidBars.h"
#include "RecoveryRepository.h"
#include "SelfTests/SelfTest.h"

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#include "GuerreroProvenanceIO.h"
#endif

#if GUERRERO_INTEGRATION
#include "guerrero/core/CompositionIO.h"
#include "guerrero/geometry/Station3D.h"
#endif

#include <iostream>
#include <atomic>
#include <cmath>

#ifndef UPIC_ALLOW_TEST_HOOKS
 #define UPIC_ALLOW_TEST_HOOKS 1
#endif

//==============================================================================
// The documentation screenshots. The app renders its own window offscreen -
// no window is shown, nothing is captured from the screen and no focus is
// taken - so a README image is a build artefact of the piece it shows:
//
//   UPICuitous.exe --screenshot <piece.upic.json> <out.png> [tab] [scale] [hints] [playhead]
//
// `tab` names the material tab to open (Osc, Sample, Live, PM or Bank), `scale` is
// the pixel density of the image (1.25 = the 125% display the README images
// use, so a 1280x800 window is written as 1600x1000), `hints` is "on" or
// "off" for the hints sidebar, and `playhead` is the time the playhead is
// moved to (in seconds). Returns 0 when the image was written.
static int writeScreenshot (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--screenshot");
    if (i < 0 || i + 2 >= args.size())
        return 1;

    const juce::File piece (args[i + 1].unquoted());
    const juce::File out (args[i + 2].unquoted());
    const juce::String tab = (i + 3 < args.size()) ? args[i + 3] : "Osc";
    const float scale = (i + 4 < args.size())
                            ? juce::jlimit (1.0f, 3.0f, (float) args[i + 4].getDoubleValue())
                            : 1.25f;
    const bool hints = (i + 5 < args.size()) && args[i + 5].equalsIgnoreCase ("on");
    const double playhead = (i + 6 < args.size()) ? args[i + 6].getDoubleValue() : -1.0;

    if (! piece.existsAsFile())
        return 2;

    // The loaded piece is "changed", so the app must not leave a recovery
    // snapshot behind - a screenshot must not offer itself at the next start.
    MainComponent::setRecoveryAllowed (false);

    auto mc = std::make_unique<MainComponent> ();
    mc->setSize (1280, 800);
    if (! HostTestAccess::loadFromURL (*mc, juce::URL (piece)))
        return 3;

    // click the material tab (the tabs are named for their text)
    std::function<juce::Component* (juce::Component&, const juce::String&)> findIn;
    findIn = [&findIn] (juce::Component& c, const juce::String& n) -> juce::Component*
    {
        if (c.getName() == n)
            return &c;
        for (int k = 0; k < c.getNumChildComponents(); ++k)
            if (auto* r = findIn (*c.getChildComponent (k), n))
                return r;
        return nullptr;
    };
    if (auto* tabBtn = dynamic_cast<juce::Button*> (findIn (*mc, tab)))
    {
        tabBtn->setToggleState (true, juce::dontSendNotification);
        if (tabBtn->onClick)
            tabBtn->onClick();
    }

    if (auto* hintsBtn = dynamic_cast<juce::Button*> (findIn (*mc, "Hints")))
    {
        if (hintsBtn->getToggleState() != hints)
        {
            hintsBtn->setToggleState (hints, juce::dontSendNotification);
            if (hintsBtn->onClick)
                hintsBtn->onClick();
        }
    }

    mc->resized();   // the tab and the hints changed the cards

    if (playhead >= 0.0)
    {
        const double t = juce::jlimit (0.0, HostTestAccess::page (*mc).durationSec, playhead);
        HostTestAccess::seekPlayhead (*mc, t);
        // the sample material's time bar follows the scrub position
        HostTestAccess::sampleExtractScrub (*mc, t);
    }

    // The clock and the status line are published by the app's timer; there
    // is no message loop here, so tick it once - otherwise the image would
    // show two empty cards - and re-flow for the status card's new text.
    mc->timerCallback();
    mc->resized();

    const auto image = mc->createComponentSnapshot (mc->getLocalBounds(), true, scale);
    out.deleteFile();
    if (auto stream = out.createOutputStream())
    {
        juce::PNGImageFormat png;
        if (png.writeImageToStream (image, *stream))
        {
            stream->flush();
            return 0;
        }
    }
    return 4;
}

// Headless handoff check: load a V8 composition, compute the host document
// identity and project it into the page, then report. This is the host's side
// of the CompositionLab handoff without opening a window.
//
// The check needs the Guerrero engine: a build without it has no canonical
// document to load, so the command says so and fails.
#if UPIC_ALLOW_TEST_HOOKS && GUERRERO_INTEGRATION
static int checkHandoffDocument (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--document-check");
    if (i < 0 || i + 1 >= args.size())
        return 1;

    const juce::File file (args[i + 1].unquoted());
    if (! file.existsAsFile())
    {
        std::cout << "FAIL the file does not exist: "
                  << file.getFullPathName() << '\n';
        return 1;
    }

    const auto loaded = guerrero::loadComposition (
        file.loadFileAsString().toStdString());
    if (! loaded.success)
    {
        std::cout << "FAIL " << loaded.error << '\n';
        return 1;
    }

    const auto& c = loaded.composition;
    upic::GuerreroDocument document;
    document.setComposition (c);

    std::cout << "document: " << (int) c.events.size() << " events, "
              << (int) c.secondLayer.size() << " second-layer, "
              << (int) c.meters.size() << " meters, "
              << (int) c.phrases.size() << " phrases, "
              << (int) c.segmentations.size() << " segments, "
              << (int) c.rhythmGrids.size() << " grids, "
              << (int) c.reductions.size() << " reductions, identity "
              << document.identity() << '\n';

    MainComponent component;
    component.setSize (1280, 800);
    HostTestAccess::setGuerreroComposition (component, c);
    const int projected = HostTestAccess::projectGuerreroComposition (component);
    const int stale = component.staleGuerreroArcCount();
    std::cout << "projection: " << projected << " arc(s) inserted, "
              << stale << " stale\n";
    return projected > 0 ? 0 : 1;
}
#else
static int checkHandoffDocument (const juce::String&)
{
    std::cout << "FAIL the Guerrero engine is not compiled into this build\n";
    return 1;
}
#endif // GUERRERO_INTEGRATION

// W5 headless host round-trip: load a V8 handoff, project it into the page,
// then write the host's own WAV, MIDI and MusicXML exports to the output
// folder. This is the host's side of the CompositionLab -> host export path.
#if UPIC_ALLOW_TEST_HOOKS && GUERRERO_INTEGRATION
static int checkHostExport (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--export-check");
    if (i < 0 || i + 2 >= args.size())
    {
        std::cout << "FAIL usage: --export-check <handoff.json> <out-dir>\n";
        return 1;
    }

    const juce::File file (args[i + 1].unquoted());
    const juce::File outDir (args[i + 2].unquoted());
    if (! file.existsAsFile())
    {
        std::cout << "FAIL the file does not exist: "
                  << file.getFullPathName() << '\n';
        return 1;
    }
    if (! outDir.exists() && ! outDir.createDirectory())
    {
        std::cout << "FAIL the output folder could not be created: "
                  << outDir.getFullPathName() << '\n';
        return 1;
    }

    const auto loaded = guerrero::loadComposition (
        file.loadFileAsString().toStdString());
    if (! loaded.success)
    {
        std::cout << "FAIL " << loaded.error << '\n';
        return 1;
    }

    MainComponent component (true);
    component.setSize (1280, 800);
    HostTestAccess::setGuerreroComposition (component, loaded.composition);
    const int projected = HostTestAccess::projectGuerreroComposition (component);
    const int stale = component.staleGuerreroArcCount();
    const auto model = component.captureExportModel();

    const auto wavFile = outDir.getChildFile ("host-export.wav");
    const bool wavOk = MainComponent::exportPageToFile (wavFile, model);

    juce::MidiFile midi;
    MainComponent::ExportReport midiReport;
    const bool midiBuilt =
        MainComponent::buildMidiFile (model.page, 0.125, midi, midiReport);
    juce::MemoryOutputStream midiBytes;
    const bool midiWritten = midiBuilt && midi.writeTo (midiBytes);
    const auto midiFile = outDir.getChildFile ("host-export.mid");
    const bool midiSaved = midiWritten
        && midiFile.replaceWithData (midiBytes.getData(),
                                     midiBytes.getDataSize());

    juce::XmlElement score ("score-partwise");
    MainComponent::ExportReport xmlReport;
    const bool xmlBuilt =
        MainComponent::buildMusicXmlFile (model.page, 0.125, score, xmlReport);
    const auto xmlText = xmlBuilt ? MainComponent::musicXmlText (score)
                                  : juce::String();
    const auto xmlFile = outDir.getChildFile ("host-export.musicxml");
    const bool xmlSaved = xmlBuilt && xmlFile.replaceWithText (xmlText);

    const auto wavSize = wavFile.getSize();
    const auto midiSize = midiFile.getSize();
    const auto xmlSize = xmlFile.getSize();
    const bool ok = projected > 0 && stale == 0 && wavOk && wavSize > 44
        && midiSaved && midiSize > 22 && xmlSaved && xmlSize > 64
        && xmlText.contains ("score-partwise");

    if (! ok)
    {
        std::cout << "FAIL the host export check: projected=" << projected
                  << " stale=" << stale << " wav=" << wavOk
                  << " midi=" << midiBuilt << "/" << midiSaved
                  << " xml=" << xmlBuilt << "/" << xmlSaved << '\n';
        return 1;
    }

    std::cout << "round-trip: " << projected << " arc(s) projected, "
              << stale << " stale; wav " << (juce::int64) wavSize
              << " bytes; midi " << (juce::int64) midiSize << " bytes ("
              << midiReport.summary().toStdString() << "); musicxml "
              << (juce::int64) xmlSize << " bytes ("
              << xmlReport.summary().toStdString() << "); files in "
              << outDir.getFullPathName() << '\n';
    return 0;
}
#else
static int checkHostExport (const juce::String&)
{
    std::cout << "FAIL the Guerrero engine is not compiled into this build\n";
    return 1;
}
#endif // GUERRERO_INTEGRATION

// Headless workspace check: the unified application's laboratory workspace
// shares one Guerrero document, one history and one audio owner with the
// Performance workspace and the workbench. It creates the lab once, switches
// between the workspaces, moves the shared history from both surfaces and
// plays the composition through the host's single audio callback.
//
// The check needs both the Guerrero engine and the lab workspace: the lab is
// a desktop CMake Guerrero build feature (UPIC_LAB_WORKSPACE).
#if UPIC_ALLOW_TEST_HOOKS && GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
static int checkLabWorkspace (const juce::String&)
{
    guerrero::Composition c;
    c.name = "workspace-check";
    c.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

    guerrero::EnvelopeCurve env;
    env.id = 1;
    env.name = "env";
    env.knots = { { 0.0, std::log2 (100.0), 1.0, 0 },
                  { 4.0, std::log2 (100.0), 1.0, 0 } };
    c.envelopes = { env };

    guerrero::SeedCurve seed;
    seed.id = 2;
    seed.name = "seed";
    seed.lowerEnvelopeId = 1;
    seed.knots = { { 0.0, std::log2 (200.0), 1.0, 0 },
                   { 4.0, std::log2 (200.0), 1.0, 0 } };
    c.seeds = { seed };

    guerrero::Thread thread;
    thread.id = 3;
    thread.name = "thread";
    thread.sourceSeedId = 2;
    thread.knots = { { 0.0, std::log2 (220.0), 1.0, 0 },
                     { 2.0, std::log2 (440.0), 1.0, 0 } };
    c.threads = { thread };

    // One pitched event so the shared offline renderer has material for the
    // lab's host-audio audition below.
    guerrero::MusicalEvent note;
    note.id = 20;
    note.voiceId = 1;
    note.startTime = guerrero::RationalBeatTime (0, 1);
    note.duration = guerrero::RationalBeatTime (1, 2);
    note.pitch = guerrero::QuarterTonePitch::fromHz (440.0);
    c.events = { note };

    // Plugin-mode host component: no device is opened; this check drives the
    // host audio callback itself, so it is deterministic and silent.
    MainComponent component (true);
    component.setSize (1280, 800);
    HostTestAccess::setGuerreroComposition (component, c);
    const int projected = HostTestAccess::projectGuerreroComposition (component);
    const int stale0 = component.staleGuerreroArcCount();
    std::cout << "workspace: project " << projected << " arc(s), "
              << stale0 << " stale\n";

    bool ok = projected > 0 && stale0 == 0;

    component.showLabWorkspace();
    LabWorkspace* labWs = HostTestAccess::labWorkspace (component);
    const bool labOk = labWs != nullptr
                       && HostTestAccess::isLabWorkspaceActive (component)
                       && HostTestAccess::labWorkspaceCreatedCount (component) == 1
                       && labWs->labComponent().hasComposition()
                       && ! labWs->labComponent().isStandalonePlayback();
    std::cout << "workspace: lab active="
              << (HostTestAccess::isLabWorkspaceActive (component) ? "yes" : "no")
              << " created=" << HostTestAccess::labWorkspaceCreatedCount (component)
              << " shared-document="
              << ((labWs != nullptr && labWs->labComponent().hasComposition())
                      ? "yes" : "no")
              << " own-audio-engine="
              << ((labWs != nullptr && labWs->labComponent().isStandalonePlayback())
                      ? "yes" : "no")
              << '\n';
    ok = ok && labOk;

    if (labWs != nullptr)
    {
        auto& doc = HostTestAccess::guerreroDocument (component);
        auto& lab = labWs->labComponent();
        const auto revision0 = doc.revision();
        const auto identity0 = doc.identity();

        compositionlab::StarterOptions options;
        options.name = "Workspace check";
        lab.createStarter (options);
        const bool edited = doc.revision() == revision0 + 1
                            && doc.composition().name == "Workspace check"
                            && doc.nextUndoLabel() == "New composition"
                            && component.staleGuerreroArcCount() == 1;

        lab.undoDocument();
        const bool undone = doc.revision() == revision0
                            && doc.identity() == identity0
                            && component.staleGuerreroArcCount() == 0;

        lab.redoDocument();
        const bool redone = doc.revision() == revision0 + 1
                            && component.staleGuerreroArcCount() == 1;

        component.undoGuerreroDocument();
        const bool hostUndo = doc.revision() == revision0
                              && doc.identity() == identity0
                              && component.staleGuerreroArcCount() == 0;

        std::cout << "history: lab-edit=" << (edited ? "stale" : "FAIL")
                  << " lab-undo=" << (undone ? "fresh" : "FAIL")
                  << " lab-redo=" << (redone ? "stale" : "FAIL")
                  << " host-undo=" << (hostUndo ? "fresh" : "FAIL")
                  << " revision=" << (juce::int64) doc.revision() << '\n';
        ok = ok && edited && undone && redone && hostUndo;

        component.showGuerreroWorkbench();
        const bool wbOpen = HostTestAccess::guerreroWorkbench (component).isVisible()
                            && component.getIndexOfChildComponent (
                                   &HostTestAccess::guerreroWorkbench (component))
                                   > component.getIndexOfChildComponent (labWs);
        component.closeGuerreroWorkbench();
        std::cout << "workbench: above-lab=" << (wbOpen ? "yes" : "no") << '\n';
        ok = ok && wbOpen;

        component.showPerformanceWorkspace();
        const bool hidden = ! HostTestAccess::isLabWorkspaceActive (component);
        component.showLabWorkspace();
        const bool reused = hidden
                            && HostTestAccess::labWorkspace (component) == labWs
                            && HostTestAccess::labWorkspaceCreatedCount (component) == 1;
        std::cout << "workspace: re-entry reused=" << (reused ? "yes" : "no")
                  << " created=" << HostTestAccess::labWorkspaceCreatedCount (component)
                  << '\n';
        ok = ok && reused;

        // Phase 4: the lab's audition is streamed by the host's single audio
        // callback; the lab only uses that adapter (no private PlaybackEngine).
        component.prepareToPlay (256, 44100.0);
        auto& labAudio = labWs->labComponent();
        labAudio.togglePlayback();
        const bool labStarted = HostTestAccess::labPlaybackActive (component)
                                && HostTestAccess::labPlaybackLength (component) > 0.0
                                && HostTestAccess::labPlaybackError (component).isEmpty();
        juce::AudioBuffer<float> audio (2, 256);
        juce::AudioSourceChannelInfo info (&audio, 0, 256);
        float magnitude = 0.0f;
        for (int block = 0; block < 8; ++block)
        {
            audio.clear();
            component.getNextAudioBlock (info);
            magnitude = juce::jmax (magnitude, audio.getMagnitude (0, 0, 256));
        }
        const bool labAudible = magnitude > 0.0f
                                && HostTestAccess::labPlaybackPosition (component) > 0.0;
        labAudio.togglePlayback();
        const bool labStopped = ! HostTestAccess::labPlaybackActive (component);
        const auto auditionRevision = doc.revision();
        guerrero::Composition audition;
        audition.events = { note };
        audition.events.front().duration = guerrero::RationalBeatTime (4, 1);
        const auto auditionError = labAudio.onAuditionRequested
            ? labAudio.onAuditionRequested (audition, guerrero::OfflineRenderTimbre::Bands, false)
            : juce::String ("Missing audition callback.");
        audio.clear();
        component.getNextAudioBlock (info);
        const bool auditionOk = auditionError.isEmpty() && HostTestAccess::labPlaybackActive (component)
            && std::abs (HostTestAccess::labPlaybackLength (component) - 2.5) < 0.001
            && audio.getMagnitude (0, 0, 256) > 0.0f && doc.revision() == auditionRevision;
        labAudio.stopPlayback();
        bool repeatOk = labAudio.onAuditionRequested && labAudio.onSeekRequested
            && labAudio.onAuditionRequested (audition, guerrero::OfflineRenderTimbre::Bands, true).isEmpty();
        if (repeatOk)
        {
            labAudio.onSeekRequested (0.999);
            audio.clear();
            component.getNextAudioBlock (info);
            const auto position = HostTestAccess::labPlaybackPosition (component);
            repeatOk = HostTestAccess::labPlaybackActive (component) && position > 0.0 && position < 0.01
                && audio.getMagnitude (0, 128, 128) > 0.0f && doc.revision() == auditionRevision;
        }
        labAudio.stopPlayback();
        repeatOk = repeatOk && ! HostTestAccess::labPlaybackActive (component);
        const bool noPrivateEngine = ! labAudio.isStandalonePlayback();
        std::cout << "audio: lab-playback=" << (labStarted ? "host" : "FAIL")
                  << " audible=" << (labAudible ? "yes" : "FAIL")
                  << " stopped=" << (labStopped ? "yes" : "FAIL")
                  << " audition=" << (auditionOk ? "host" : "FAIL")
                  << " repeat=" << (repeatOk ? "wrapped" : "FAIL")
                  << " private-engine=" << (noPrivateEngine ? "no" : "FAIL")
                  << '\n';
        ok = ok && labStarted && labAudible && labStopped && auditionOk && repeatOk && noPrivateEngine;

        const auto projectedNotes = HostTestAccess::projectGuerreroEvents (component);
        const auto treeSelected = lab.compositionTreeForTest().selectPathForTest (
            {"Curves and threads", "Notes without a source curve", "Note 20"});
        const bool linkedArc = projectedNotes == 1 && treeSelected && HostTestAccess::selectedArcCount (component) == 1;
        std::cout << "composition tree: projected note selection=" << (linkedArc ? "ok" : "FAIL") << '\n';
        ok = ok && linkedArc;

        guerrero::station::StationModel trajectory;
        std::string stationError;
        const auto stationExported = guerrero::station::exportPassage (c.events, {}, trajectory, stationError);
        guerrero::station::ProjectionOptions region;
        region.minBeat = 2.0;
        region.maxBeat = 6.0;
        region.compressOutOfRange = true;
        const auto expected = guerrero::station::projectBack (trajectory, region);
        juce::TemporaryFile stationFile (".station3d");
        const auto priorCount = doc.composition().events.size();
        const auto priorUndo = doc.undoCount();
        bool importOk = stationExported && expected.success
            && stationFile.getFile().replaceWithText (juce::String (guerrero::station::saveStationModel (trajectory, &region)))
            && HostTestAccess::importGuerreroStation (component, stationFile.getFile())
            && doc.composition().events.size() == priorCount + expected.events.size()
            && doc.composition().events.back().startTime == expected.events.back().startTime
            && doc.composition().events.back().duration == expected.events.back().duration
            && doc.undoCount() == priorUndo + 1;
        const auto savedImport = guerrero::saveComposition (doc.composition());
        const auto reopened = guerrero::loadComposition (savedImport.text);
        importOk = importOk && savedImport.success && reopened.success
            && reopened.composition.stationImports.size() == 1
            && reopened.composition.stationImports.front().eventSources
                == std::vector<std::pair<guerrero::EventId, guerrero::EventId>> {{doc.composition().events.back().id, note.id}}
            && lab.compositionTreeForTest().selectPathForTest (
                {"Station imports", stationFile.getFile().getFileName()})
            && lab.scoreViewForTest().selectedEventCount() == 1;
        region.compressOutOfRange = false;
        importOk = importOk
            && stationFile.getFile().replaceWithText (juce::String (guerrero::station::saveStationModel (trajectory, &region)))
            && ! HostTestAccess::importGuerreroStation (component, stationFile.getFile())
            && doc.undoCount() == priorUndo + 1;
        lab.undoDocument();
        importOk = importOk && doc.composition().stationImports.empty()
            && doc.composition().events.size() == priorCount;
        std::cout << "station file import: " << (importOk ? "projection, tree, reload, refusal and undo" : "FAIL") << '\n';
        ok = ok && importOk;

        // A pre-versioned attachment stores the old identity even when the
        // score includes written signs and Station settings.
        auto marked = c;
        marked.events.front().flavour = 12;
        auto stationState = std::make_shared<guerrero::station::Workspace>();
        stationState->source = trajectory;
        stationState->projection.splitVoices = true;
        marked.stationWorkspace = stationState;
        const auto savedMarked = guerrero::saveComposition (marked);
        upic::GuerreroDocument reference;
        reference.setComposition (marked);
        const auto oldId = reference.legacyAttachmentIdentity();
        const auto newId = reference.identity();
        auto piece = component.pieceToVar();
        auto attachment = juce::var (new juce::DynamicObject());
        auto* fields = attachment.getDynamicObject();
        fields->setProperty ("identity", upic::guerreroio::u64ToString (oldId));
        fields->setProperty ("score", juce::String (savedMarked.text));
        piece.getDynamicObject()->setProperty ("guerreroComposition", attachment);
        juce::TemporaryFile fixture (".upic.json");
        const auto openFixture = [&]
        {
            return fixture.getFile().replaceWithText (juce::JSON::toString (piece, false))
                && HostTestAccess::loadFromURL (component, juce::URL (fixture.getFile()));
        };
        const bool legacy = savedMarked.success && oldId != newId && openFixture()
            && doc.identity() == newId && ! component.pieceHasUnsavedChanges();
        fields->setProperty ("identityVersion", 2);
        const bool refused = openFixture() && ! doc.hasDocument();
        fields->setProperty ("identity", upic::guerreroio::u64ToString (newId));
        const bool current = openFixture() && doc.identity() == newId && ! component.pieceHasUnsavedChanges();
        const bool notationDirty = current && lab.selectEventInScoreForTest (false, 0)
            && lab.setSelectedFlavourForTest ("13") && component.pieceHasUnsavedChanges();
        if (notationDirty)
            lab.undoDocument();
        auto& stationPanel = lab.stationPanelForTest();
        const bool routingDirty = notationDirty && ! component.pieceHasUnsavedChanges()
            && stationPanel.setToggleForTest ("splitVoices", false) && stationPanel.keepWorkspaceForTest()
            && component.pieceHasUnsavedChanges();
        if (routingDirty)
            lab.undoDocument();
        const bool tracked = legacy && refused && routingDirty && doc.identity() == newId
            && ! component.pieceHasUnsavedChanges();
        std::cout << "Lab attachment identity: " << (tracked ? "OK" : "FAIL")
                  << " legacy=" << legacy << " mismatch=" << refused << " current=" << current
                  << " flavour=" << notationDirty << " routing=" << routingDirty << '\n';
        ok = ok && tracked;

        // Round-trip the host's own attachment before capturing a cross-layer
        // selection. Event IDs are scoped to a layer and may coincide.
        auto& first = marked.events.front();
        first.dynamics = 105.0 / 127;
        first.setWrittenDynamic (guerrero::WrittenDynamic::Ff);
        first.notationFlags |= guerrero::MusicalEvent::kFlagSealed;
        first.writtenArticulations = static_cast<uint8_t> (guerrero::WrittenArticulation::Tenuto);
        auto second = note;
        second.voiceId = 9;
        second.startTime = {1, 1};
        second.dynamics = 73.0 / 127;
        second.notationFlags = guerrero::MusicalEvent::kFlagHideDynamicMark;
        second.setWrittenDynamic (guerrero::WrittenDynamic::Mf);
        second.writtenTechnique = 32;
        second.flavour = 211;
        marked.secondLayer = {second};
        HostTestAccess::setGuerreroComposition (component, marked);
        const auto markedId = doc.identity();
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getChildFile ("lab-graft-" + juce::Uuid().toString());
        const auto project = folder.getChildFile ("graft.upic.json");
        const bool saved = folder.createDirectory().wasOk() && component.savePieceToFile (project);
        HostTestAccess::setGuerreroComposition (component, c);
        const bool restored = saved && HostTestAccess::loadFromURL (component, juce::URL (project))
            && doc.identity() == markedId
            && ! component.pieceHasUnsavedChanges();
        auto& panel = lab.generatorPanelForTest();
        panel.selectGenerator ("l-system");
        const auto beforeCapture = doc.revision();
        const bool captured = restored && panel.setParameterList ("rules", {})
            && panel.setParameterText ("axiom", "B")
            && lab.selectEventInScoreForTest (false, 0)
            && lab.selectEventInScoreForTest (true, 0, true)
            && panel.captureGraftForTest (1);
        const auto* preview = panel.previewEvents();
        const auto matchesMarks = [] (const auto& a, const auto& b)
        {
            return a.notationFlags == b.notationFlags && upic::exactlyEqual (a.dynamics, b.dynamics)
                && a.writtenArticulations == b.writtenArticulations
                && a.writtenTechnique == b.writtenTechnique && a.flavour == b.flavour;
        };
        const bool graft = captured && preview && preview->size() == 2
            && matchesMarks (preview->front(), first) && matchesMarks (preview->back(), second)
            && doc.revision() == beforeCapture && ! component.pieceHasUnsavedChanges();
        std::cout << "From Campos: reopen=" << restored << " capture=" << captured
                  << " two-layer graft=" << (graft ? "OK" : "FAIL") << '\n';
        ok = ok && graft;
        folder.deleteRecursively();
    }

    std::cout << (ok ? "OK the unified lab workspace shares one document, history and audio owner\n"
                     : "FAIL the unified lab workspace checks failed\n");
    return ok ? 0 : 1;
}
#else
static int checkLabWorkspace (const juce::String&)
{
    std::cout << "FAIL the unified lab workspace is not compiled into this build\n";
    return 1;
}
#endif // GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE

class UpicApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "UPICuitous"; }
    const juce::String getApplicationVersion() override { return "0.38.0"; } // keep in sync with Plugin/CMakeLists.txt
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override
    {
        if (commandLine.contains("--screenshot"))
        {
            // The documentation screenshot: the window is rendered offscreen
            // and written to the file. Nothing is shown, so the desktop is
            // never disturbed.
            if (writeScreenshot (commandLine) != 0)
                std::exit(1);
            quit();
            return;
        }
        if (commandLine.contains("--document-check"))
        {
            if (checkHandoffDocument (commandLine) != 0)
                std::exit (1);
            quit();
            return;
        }
        if (commandLine.contains("--lab-workspace-check"))
        {
            if (checkLabWorkspace (commandLine) != 0)
                std::exit (1);
            quit();
            return;
        }
        if (commandLine.contains("--export-check"))
        {
            if (checkHostExport (commandLine) != 0)
                std::exit (1);
            quit();
            return;
        }
        if (commandLine.contains ("--device-check"))
        {
            // The device pass: open the platform's default output, let it run
            // briefly and count the callbacks. No device in the environment is
            // reported, not treated as a failure.
            juce::AudioDeviceManager manager;
            const auto error = manager.initialiseWithDefaultDevices (0, 2);
            if (error.isNotEmpty())
            {
                std::cout << "device: unavailable (" << error << '\n';
                quit();
                return;
            }

            struct Counter : public juce::AudioIODeviceCallback
            {
                std::atomic<int> blocks { 0 };
                std::atomic<juce::int64> frames { 0 };

                void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
                void audioDeviceStopped() override {}
                void audioDeviceIOCallbackWithContext (
                    const float* const*, int, float* const* outputChannels,
                    int totalNumOutputChannels, int numSamples,
                    const juce::AudioIODeviceCallbackContext&) override
                {
                    for (int channel = 0; channel < totalNumOutputChannels;
                         ++channel)
                        if (outputChannels[channel] != nullptr)
                            std::memset (outputChannels[channel], 0,
                                         (size_t) numSamples * sizeof (float));
                    ++blocks;
                    frames += numSamples;
                }
            } counter;

            manager.addAudioCallback (&counter);
            juce::Thread::sleep (1500);
            manager.removeAudioCallback (&counter);
            auto* device = manager.getCurrentAudioDevice();
            std::cout << "device: " << (device != nullptr ? device->getTypeName()
                                                          : juce::String ("-"))
                      << " / "
                      << (device != nullptr ? device->getName()
                                            : juce::String ("-"))
                      << " rate "
                      << (device != nullptr ? device->getCurrentSampleRate() : 0.0)
                      << " block "
                      << (device != nullptr ? device->getCurrentBufferSizeSamples()
                                            : 0)
                      << " blocks " << counter.blocks.load() << " frames "
                      << (juce::int64) counter.frames.load() << '\n';
            manager.closeAudioDevice();
            quit();
            return;
        }

#if UPIC_ALLOW_TEST_HOOKS
        if (commandLine.contains("--selftest"))
        {
            // The headless checks live in SelfTest.cpp - they are much too
            // big for this file.
            if (upic::runSelfTest() > 0)
                std::exit(1);
            quit();
            return;
        }
#endif
        // F5: the app remembers the toolbar's fold levels and the view
        // toggles. The plugin leaves the file alone (a host session owns its
        // own window), and the selftest never enables it.
        MainComponent::setSessionSettingsPersistent (true);
        mainWindow.reset(new MainWindow(getApplicationName()));

        // v1.33.4 (L15, part 3): the crash recovery. The snapshot of the
        // last session is offered when the app did not close cleanly - the
        // offer waits for the window to be up (the message manager runs it
        // after the constructor).
        if (mainWindow != nullptr)
        {
            juce::Component::SafePointer<MainComponent> safeMc (
                dynamic_cast<MainComponent*> (mainWindow->getContentComponent()));
            juce::MessageManager::callAsync ([safeMc]
            {
                if (safeMc != nullptr)
                    safeMc->offerRecovery();
            });
        }
    }
    void shutdown() override { mainWindow = nullptr; }
    void systemRequestedQuit() override
    {
        // v1.33.4 (L15): the piece may have changes that are not saved. The
        // app asks before it closes - an accidental close must not throw the
        // work away (the review: "application close directly calls quit()").
        if (mainWindow != nullptr && ! mainWindow->askBeforeClosing())
            return;   // the window closes the app itself when the answer is known
        quit();
    }
    void anotherInstanceStarted(const juce::String&) override {}


    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow(juce::String name)
            : DocumentWindow(name, upic::uiBackground(),
                             DocumentWindow::allButtons)
        {
            // JUCE 8 works in logical pixels (dp) everywhere: the window
            // peers multiply component bounds/fonts by the display scale
            // themselves, so all layout sizes below are density-independent
            // and controls keep a constant physical size on tablets/HiDPI.
            auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();

            setUsingNativeTitleBar(true);
            auto content = std::make_unique<MainComponent>();
            content->startStandaloneOscInput();
            setContentOwned(content.release(), true);
            setResizable(true, true);
            setResizeLimits(460, 360, 100000, 100000); // dp — layout reflows below this

#if JUCE_ANDROID
            // Android (targetSdk 35 = enforced edge-to-edge): the content
            // frame spans the whole display, so start from the full display
            // area in logical px. The immersive switch + refit timer below
            // take it from there.
            if (display != nullptr)
                setSize (juce::roundToInt (display->userBounds.getWidth()),
                         juce::roundToInt (display->userBounds.getHeight()));
            else
                setSize(1024, 768);
#else
            // Default window: the 1280x800 dp design, clamped to the screen
            // (userBounds is in logical px too).
            int w = 1280, h = 800;
            if (display != nullptr)
            {
                const int availW = juce::roundToInt (display->userBounds.getWidth())  - 16;
                const int availH = juce::roundToInt (display->userBounds.getHeight()) - 48;
                w = juce::jmin(w, juce::jmax(460, availW));
                h = juce::jmin(h, juce::jmax(360, availH));
            }
            centreWithSize(w, h);
#endif
            setVisible(true);
#if JUCE_ANDROID
            // Kiosk mode is what makes JUCE's own fullscreen handling hide
            // the bars instead of showing them: on focus and display changes
            // the peer calls setFullScreen(true), and shouldNavBarsBeHidden()
            // is true only for the kiosk component. Without it, hiding the
            // bars changes the display insets, JUCE reacts with
            // setFullScreen(true), and its non-kiosk path calls
            // show(systemBars()) - the bars come straight back and the hide
            // request repeats forever (the Android 15 flicker).
            // setKioskComponent() enters fullscreen on Android, so the peer
            // is not sent a second, animation-restarting request.
            if (getPeer() != nullptr)
                juce::Desktop::getInstance().setKioskModeComponent(this);

            // Kiosk mode already hides the bars through the same
            // WindowInsetsController path; this keeps the startup state
            // explicit as a fallback for the first layout.
            hideSystemBars();

            // Rotation/fold: JUCE refreshes its Displays data from the
            // activity's layout listener, but never re-applies top-level
            // bounds, so follow the display ourselves. The target mirrors
            // the peer's own fullscreen rule: logicalBounds while the bars
            // are hidden, userBounds otherwise.
            refitter = std::make_unique<WindowRefitter>(*this);
#endif
        }
        void closeButtonPressed() override
        {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

        // v1.33.4 (L15): the unsaved-changes prompt.
        //
        // It returns true when the app may close right away, and false when
        // the answer is pending: the save is a job (M28), so it cannot be
        // waited for - the window closes the app itself when the piece
        // really was written.
        bool askBeforeClosing()
        {
            auto* comp = getContentComponent();
            auto* mc = dynamic_cast<MainComponent*> (comp);
            if (mc == nullptr || ! mc->pieceHasUnsavedChanges())
                return true;

            juce::Component::SafePointer<MainComponent> safeMc (mc);
            auto options = juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::WarningIcon)
                .withTitle ("Unsaved changes")
                .withMessage ("The piece has changes that are not saved. "
                              "Save them before closing?")
                .withButton ("Save")
                .withButton ("Discard")
                .withButton ("Cancel")
                .withAssociatedComponent (this);

            juce::AlertWindow::showAsync (options, [safeMc] (int buttonId)
            {
                if (safeMc == nullptr) return;
                if (buttonId == 1)   // Save
                {
                    safeMc->savePieceWithDialog ([safeMc] (bool saved)
                    {
                        // the app closes only when the piece was written and
                        // nothing changed since - a cancelled chooser, or an
                        // edit made while the save was running, leaves the
                        // window open (the work is not thrown away)
                        if (saved && safeMc != nullptr && ! safeMc->pieceHasUnsavedChanges())
                            JUCEApplication::getInstance()->quit();
                    });
                }
                else if (buttonId == 2)   // Discard
                {
                    // v1.33.4 (L15, part 3): the work is thrown away on
                    // purpose, so the recovery snapshot must not offer it
                    // again at the next start
                    upic::deleteRecoverySnapshot (upic::recoveryDirectory());
                    JUCEApplication::getInstance()->quit();
                }
                // 0 = Cancel: the app stays open
            });
            return false;
        }
    private:
#if JUCE_ANDROID
        // Keeps the window glued to the display across rotations, folds and
        // other display changes (5 Hz - JUCE refreshes the Displays data for
        // us, but never re-applies top-level bounds itself).
        class WindowRefitter final : private juce::Timer
        {
        public:
            explicit WindowRefitter (juce::DocumentWindow& w) : window (w) { startTimerHz (5); }

        private:
            void timerCallback() override
            {
                auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
                if (d == nullptr) return;

                const auto target = (window.getPeer() != nullptr && window.getPeer()->isFullScreen())
                                        ? d->logicalBounds.toNearestInt()
                                        : d->userBounds.toNearestInt();

                if (! target.isEmpty() && window.getBounds() != target)
                    window.setBounds (target);
                // The bars are not re-asserted here: kiosk mode makes JUCE
                // re-apply the hide itself on focus, display and resume
                // changes. Hiding from this tick restarted the system
                // animation every 200 ms - the original flicker.
            }

            juce::DocumentWindow& window;
        };

        std::unique_ptr<WindowRefitter> refitter;
#endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(UpicApplication)
