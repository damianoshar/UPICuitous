#include <JuceHeader.h>

#include "CompositionLabComponent.h"
#include "CompositionLabDocument.h"
#include "DocumentHistory.h"
#include "GuerreroDocument.h"
#include "ImageDecode.h"

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#undef near
#undef far
namespace {

juce::int64 processPeakWorkingSet()
{
    using GetProcessMemoryInfoFn = BOOL (WINAPI*) (HANDLE,
                                                   PROCESS_MEMORY_COUNTERS*,
                                                   DWORD);
    auto* fn = (GetProcessMemoryInfoFn) GetProcAddress (
        GetModuleHandleA ("kernel32.dll"), "K32GetProcessMemoryInfo");
    if (fn == nullptr)
        return 0;
    PROCESS_MEMORY_COUNTERS counters{};
    return fn (GetCurrentProcess(), &counters, sizeof (counters))
               ? (juce::int64) counters.PeakWorkingSetSize
               : 0;
}

} // anonymous namespace
#endif
#include "PlaybackEngine.h"
#include "StarterComposition.h"
#include "VoiceStats.h"
#include "RecentDocuments.h"
#include "ScoreColours.h"
#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/OfflineRender.h"
#include "guerrero/core/Segmentation.h"
#include "guerrero/geometry/Station3D.h"
#include "guerrero/geometry/PointCloudIO.h"
#include "guerrero/reduction/Reduction.h"
#include "guerrero/generator/Generator.h"
#include "guerrero/upic/CompositionMusicXml.h"
#include "guerrero/upic/MidiExport.h"
#include "guerrero/upic/MidiImport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>

// Phase 0: the composition laboratory shell. A separate JUCE app that links
// the same JUCE-free engine and the canonical composition document. The score,
// generator lab, 3D station and reductions arrive in later phases.
class CompositionLabApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "CompositionLab"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise (const juce::String& commandLine) override
    {
        juce::StringArray args;
        args.addTokens (commandLine, true);
        for (int i = 0; i < args.size(); ++i)
            args.set (i, args[i].unquoted());

        // Headless acceptance: load a document, print its counts, exit.
        const int check = args.indexOf ("--check");
        if (check >= 0 && check + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[check + 1]), composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << describeDocument (composition) << '\n';
            }
            quit();
            return;
        }

        const int scoreCheck = args.indexOf ("--score-check");
        if (scoreCheck >= 0 && scoreCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[scoreCheck + 1]), composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << describeScore (composition) << '\n';
            }
            quit();
            return;
        }

        const int segmentationCheck = args.indexOf ("--segmentation-check");
        if (segmentationCheck >= 0 && segmentationCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[segmentationCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else if (composition.segmentations.empty())
            {
                std::cout << "FAIL no segmentations in the document\n";
                setApplicationReturnValue (1);
            }
            else
            {
                int exact = 0;
                int total = 0;
                bool proportionalAllExact = true;
                for (const auto& segment : composition.segmentations)
                {
                    const auto embedded =
                        guerrero::embedSegmentation (composition, segment);
                    const auto expanded = embedded.success
                        ? guerrero::expandSegmentation (segment, embedded.events)
                        : guerrero::SegmentationResult{};
                    if (! embedded.success || ! expanded.success)
                    {
                        std::cout << "FAIL "
                                  << (embedded.success ? expanded.error : embedded.error)
                                  << '\n';
                        setApplicationReturnValue (1);
                        continue;
                    }
                    int segmentExact = 0;
                    int segmentTotal = 0;
                    for (const auto& mapped : expanded.events)
                    {
                        const auto it = std::find_if (
                            composition.events.begin(), composition.events.end(),
                            [&mapped] (const guerrero::MusicalEvent& original)
                            {
                                return original.id == mapped.id;
                            });
                        if (it == composition.events.end())
                            continue;
                        ++total;
                        ++segmentTotal;
                        if (it->startTime == mapped.startTime
                            && it->duration == mapped.duration)
                        {
                            ++exact;
                            ++segmentExact;
                        }
                    }
                    const bool proportional =
                        segment.relationship
                        != guerrero::SegmentationRelationship::EqualMesh;
                    if (proportional && segmentExact != segmentTotal)
                        proportionalAllExact = false;
                    std::cout << "segment " << segment.id << ": embedded "
                              << embedded.events.size() << ", slots "
                              << segment.slotCount << ", "
                              << (proportional ? "proportional" : "equal mesh")
                              << (embedded.exact ? ", exact" : ", quantised")
                              << ", return " << segmentExact << "/"
                              << segmentTotal << '\n';
                }
                std::cout << "exact " << exact << "/" << total << '\n';
                if (! proportionalAllExact)
                    setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        const int secondLayerCheck = args.indexOf ("--second-layer-check");
        if (secondLayerCheck >= 0 && secondLayerCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[secondLayerCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else if (composition.segmentations.empty())
            {
                std::cout << "FAIL no segmentations to pour\n";
                setApplicationReturnValue (1);
            }
            else
            {
                const auto& sample = composition.segmentations.front();
                const auto embedded =
                    guerrero::embedSegmentation (composition, sample);
                if (! embedded.success)
                {
                    std::cout << "FAIL " << embedded.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    guerrero::EventId nextId = 1;
                    for (const auto& event : composition.events)
                        nextId = std::max (nextId, event.id + 1);
                    for (const auto& event : composition.secondLayer)
                        nextId = std::max (nextId, event.id + 1);
                    std::vector<guerrero::EventId> pouredIds;
                    for (auto mapped : embedded.events)
                    {
                        mapped.id = nextId++;
                        composition.secondLayer.push_back (mapped);
                        pouredIds.push_back (mapped.id);
                    }
                    if (! composition.segmentations.empty())
                        composition.segmentations.front().pouredEventIds =
                            pouredIds;

                    const auto saved = guerrero::saveComposition (composition);
                    const auto reloaded = saved.success
                        ? guerrero::loadComposition (saved.text)
                        : guerrero::CompositionLoadResult{};
                    if (! saved.success || ! reloaded.success
                        || reloaded.composition.secondLayer.size()
                               != composition.secondLayer.size()
                        || reloaded.composition.segmentations.size()
                               != composition.segmentations.size()
                        || reloaded.composition.segmentations.front()
                                   .pouredEventIds
                               != pouredIds)
                    {
                        const auto owned = reloaded.success
                                                && ! reloaded.composition
                                                        .segmentations.empty()
                                            ? (int) reloaded.composition
                                                  .segmentations.front()
                                                  .pouredEventIds.size()
                                            : 0;
                        std::cout << "FAIL the pour did not round-trip: saved="
                                  << (int) saved.success << " loaded="
                                  << (int) reloaded.success << " layer "
                                  << (int) composition.secondLayer.size() << "->"
                                  << (int) reloaded.composition.secondLayer.size()
                                  << " segs "
                                  << (int) composition.segmentations.size() << "->"
                                  << (int) reloaded.composition.segmentations.size()
                                  << " owned " << owned
                                  << " expected " << (int) pouredIds.size()
                                  << " '" << saved.error << "' '"
                                  << reloaded.error << "'\n";
                        setApplicationReturnValue (1);
                    }
                    else
                    {
                        std::cout << "poured " << embedded.events.size()
                                  << " events from segment " << sample.id
                                  << " ("
                                  << (sample.relationship
                                              == guerrero::SegmentationRelationship::EqualMesh
                                          ? "equal mesh" : "proportional")
                                  << "), reloaded "
                                  << reloaded.composition.secondLayer.size()
                                  << ", owned "
                                  << reloaded.composition.segmentations
                                         .front().pouredEventIds.size()
                                  << '\n';
                    }
                }
            }
            quit();
            return;
        }

        const int generatorCheck = args.indexOf ("--generator-check");
        if (generatorCheck >= 0)
        {
            auto registry = guerrero::generator::GeneratorRegistry::builtins();
            int failures = 0;
            for (const auto& id : registry.ids())
            {
                const auto* generator = registry.find (id);
                if (generator == nullptr)
                {
                    std::cout << "FAIL missing " << id << '\n';
                    ++failures;
                    continue;
                }
                const auto descriptor = generator->describe();
                guerrero::generator::GeneratorParams params;
                for (const auto& spec : descriptor.params)
                {
                    using Kind = guerrero::generator::GeneratorParam::Kind;
                    if (spec.kind == Kind::Number)
                        params[spec.key] =
                            guerrero::generator::GeneratorParam::makeNumber (spec.defaultValue);
                    else if (spec.kind == Kind::Integer)
                        params[spec.key] =
                            guerrero::generator::GeneratorParam::makeInteger (
                                (std::int64_t) spec.defaultValue);
                    else if (spec.kind == Kind::Text)
                        params[spec.key] =
                            guerrero::generator::GeneratorParam::makeText (spec.defaultText);
                    else
                        params[spec.key] =
                            guerrero::generator::GeneratorParam::makeBoolean (
                                spec.defaultBoolean);
                }

                const auto first = registry.run (id, params, 12345);
                const auto second = registry.run (id, params, 12345);
                if (! first.success)
                {
                    std::cout << "FAIL " << id << ": " << first.error << '\n';
                    ++failures;
                    continue;
                }
                if (! second.success
                    || second.provenance.outputHash != first.provenance.outputHash)
                {
                    std::cout << "FAIL " << id << ": not deterministic\n";
                    ++failures;
                    continue;
                }

                bool bounds = true;
                for (const auto& event : first.material.events)
                {
                    if (! event.startTime.isValid()
                        || event.startTime < guerrero::RationalBeatTime (0, 1)
                        || ! event.duration.isValid()
                        || ! (guerrero::RationalBeatTime (0, 1) < event.duration)
                        || ! event.pitch.has_value()
                        || event.pitch->value < 0 || event.pitch->value > 127
                        || event.voiceId == 0)
                        bounds = false;
                }
                if (! bounds)
                {
                    std::cout << "FAIL " << id << ": an event is out of bounds\n";
                    ++failures;
                    continue;
                }

                guerrero::Composition document;
                document.version = guerrero::kCompositionFormatVersion;
                document.events = first.material.events;
                const auto saved = guerrero::saveComposition (document);
                const auto reloaded = saved.success
                    ? guerrero::loadComposition (saved.text)
                    : guerrero::CompositionLoadResult{};
                if (! document.validate() || ! saved.success
                    || ! reloaded.success
                    || reloaded.composition.events.size()
                           != first.material.events.size())
                {
                    std::cout << "FAIL " << id
                              << ": the generated document did not round-trip: "
                              << saved.error << reloaded.error << '\n';
                    ++failures;
                    continue;
                }

                std::cout << id << " v" << descriptor.version
                          << ": " << first.material.events.size()
                          << " events, hash " << first.provenance.outputHash
                          << ", document ok\n";
            }
            if (failures > 0)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int modulationCheck = args.indexOf ("--modulation-check");
        if (modulationCheck >= 0 && modulationCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[modulationCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            guerrero::EventSelection all;
            guerrero::ModulationSpec up;
            up.kind = guerrero::ModulationKind::TransposePitch;
            up.amount = 1;
            const auto raised =
                guerrero::modulateEvents (composition.events, all, up);
            const auto lowered = raised.success
                ? guerrero::modulateEvents (raised.events, all,
                                            guerrero::ModulationSpec{
                                                guerrero::ModulationKind::TransposePitch,
                                                -1, 1.0, 0, true})
                : guerrero::ModulationResult{};

            bool shifted = raised.success && lowered.success;
            if (shifted)
                for (size_t i = 0; i < composition.events.size(); ++i)
                {
                    const auto& before = composition.events[i];
                    const auto& after = raised.events[i];
                    if (before.pitch.has_value())
                    {
                        if (! after.pitch.has_value()
                            || after.pitch->value != before.pitch->value + 1)
                            shifted = false;
                    }
                    else if (after.pitch.has_value())
                        shifted = false;
                    if (before.chord.size() != after.chord.size())
                        shifted = false;
                    for (size_t j = 0; j < before.chord.size()
                                        && j < after.chord.size(); ++j)
                        if (after.chord[j].value != before.chord[j].value + 1)
                            shifted = false;
                    if (lowered.events[i].pitch != before.pitch
                        || lowered.events[i].chord != before.chord)
                        shifted = false;
                }
            if (! shifted)
            {
                std::cout << "FAIL the transposition did not shift and restore: "
                          << raised.error << lowered.error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                guerrero::ModulationSpec retro;
                retro.kind = guerrero::ModulationKind::RetrogradeTime;
                const auto once =
                    guerrero::modulateEvents (composition.events, all, retro);
                const auto twice = once.success
                    ? guerrero::modulateEvents (once.events, all, retro)
                    : guerrero::ModulationResult{};
                bool involutive = twice.success;
                if (involutive)
                    for (size_t i = 0; i < composition.events.size(); ++i)
                        if (twice.events[i].startTime
                                != composition.events[i].startTime
                            || twice.events[i].duration
                                != composition.events[i].duration)
                            involutive = false;
                if (! involutive)
                {
                    std::cout << "FAIL the retrograde is not an involution: "
                              << once.error << twice.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    guerrero::ModulationSpec fractal;
                    fractal.kind = guerrero::ModulationKind::Fractalize;
                    fractal.amount = 1;
                    const auto expanded =
                        guerrero::modulateEvents (composition.events, all,
                                                  fractal);
                    if (! expanded.success
                        || expanded.events.size()
                               < composition.events.size())
                    {
                        std::cout << "FAIL the fractal expansion failed: "
                                  << expanded.error << '\n';
                        setApplicationReturnValue (1);
                    }
                    else
                    {
                    guerrero::Composition document = composition;
                    document.events = raised.events;
                    const auto saved = guerrero::saveComposition (document);
                    const auto reloaded = saved.success
                        ? guerrero::loadComposition (saved.text)
                        : guerrero::CompositionLoadResult{};
                    if (! saved.success || ! reloaded.success)
                    {
                        std::cout << "FAIL the modulated document did not reload: "
                                  << saved.error << reloaded.error << '\n';
                        setApplicationReturnValue (1);
                    }
                    else
                    {
                        std::cout << "transposed "
                                  << (int) raised.provenance.changedEvents
                                  << " events and restored them; retrograde "
                                     "involution ok; fractal "
                                  << composition.events.size() << "->"
                                  << expanded.events.size() << "; hash "
                                  << raised.provenance.outputHash << '\n';
                    }
                    }
                }
            }
            quit();
            return;
        }

        const int reductionCheck = args.indexOf ("--reduction-check");
        if (reductionCheck >= 0 && reductionCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[reductionCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            guerrero::reduction::CondenseVoicesOptions condense;
            condense.targetVoices = 2;
            const auto condensed =
                guerrero::reduction::reduceVoices (composition.events, condense);
            guerrero::reduction::CondenseVoicesOptions preserved = condense;
            preserved.targetVoices = 4;
            preserved.preserveSourceVoices = true;
            const auto preservedResult =
                guerrero::reduction::reduceVoices (composition.events, preserved);

            guerrero::reduction::CompressRegionOptions region;
            region.sourceStart = guerrero::RationalBeatTime (0, 1);
            region.sourceEnd = guerrero::RationalBeatTime (2, 1);
            region.destinationStart = guerrero::RationalBeatTime (8, 1);
            region.destinationDuration = guerrero::RationalBeatTime (2, 1);
            const auto compressed =
                guerrero::reduction::compressToRegion (composition.events, region);

            guerrero::reduction::BasinsOptions coarse;
            coarse.factor = 0.5;
            guerrero::reduction::BasinsOptions fine;
            fine.factor = 0.1;
            const auto coarseResult =
                guerrero::reduction::reduceBasins (composition.events, coarse);
            const auto fineResult =
                guerrero::reduction::reduceBasins (composition.events, fine);
            guerrero::reduction::BasinsOptions attracted = fine;
            attracted.attractionBeats = 0.25;
            attracted.attractionSemitones = 2.0;
            attracted.attractionForce = 1.0;
            const auto attractedResult =
                guerrero::reduction::reduceBasins (composition.events, attracted);

            guerrero::reduction::MigrateOptions migrate;
            migrate.sourceStart = guerrero::RationalBeatTime (0, 1);
            migrate.sourceDuration = guerrero::RationalBeatTime (1, 1);
            migrate.destinationStart = guerrero::RationalBeatTime (20, 1);
            const auto migrated =
                guerrero::reduction::migrateEvents (composition.events, migrate);

            bool ok = condensed.success && compressed.success
                      && preservedResult.success
                      && preservedResult.events.size() == composition.events.size()
                      && coarseResult.success && fineResult.success
                      && attractedResult.success && migrated.success;
            if (ok)
            {
                if (condensed.events.size() != composition.events.size())
                    ok = false;
                std::vector<const guerrero::MusicalEvent*> ordered;
                for (const auto& event : condensed.events)
                    ordered.push_back (&event);
                std::sort (ordered.begin(), ordered.end(),
                           [] (const guerrero::MusicalEvent* a,
                               const guerrero::MusicalEvent* b)
                           {
                               if (a->startTime != b->startTime)
                                   return a->startTime < b->startTime;
                               return a->id < b->id;
                           });
                std::vector<guerrero::RationalBeatTime> ends (130);
                std::vector<bool> have (130, false);
                for (const auto* event : ordered)
                {
                    const auto voice = (size_t) event->voiceId;
                    if (voice < 1 || voice > 2)
                    {
                        ok = false;
                        break;
                    }
                    if (have[voice] && event->startTime < ends[voice])
                    {
                        ok = false;
                        break;
                    }
                    ends[voice] = (event->startTime + event->duration).canonical();
                    have[voice] = true;
                }
            }
            if (ok)
                for (size_t i = 0; i < compressed.events.size(); ++i)
                {
                    const auto& before = composition.events[i];
                    const bool selected =
                        before.startTime >= guerrero::RationalBeatTime (0, 1)
                        && before.startTime < guerrero::RationalBeatTime (2, 1);
                    if (! selected)
                        continue;
                    const auto& event = compressed.events[i];
                    if (event.startTime < guerrero::RationalBeatTime (8, 1)
                        || ! (event.startTime < guerrero::RationalBeatTime (10, 1))
                        || ! (guerrero::RationalBeatTime (0, 1) < event.duration))
                        ok = false;
                }
            if (ok && fineResult.events.size() < coarseResult.events.size())
                ok = false;
            if (ok && attractedResult.events.size() > fineResult.events.size())
                ok = false;
            if (ok && migrated.events.size() < composition.events.size())
                ok = false;

            if (! ok)
            {
                std::cout << "FAIL a reduction did not satisfy its bounds: "
                          << condensed.error << compressed.error
                          << coarseResult.error << fineResult.error
                          << attractedResult.error << migrated.error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                guerrero::Composition document = composition;
                guerrero::ReductionRecord record;
                record.id = 1;
                record.name = "headless condense";
                record.kind = guerrero::ReductionKind::VoiceCondensation;
                record.sourceEvents = condensed.provenance.sourceEvents;
                record.resultEvents = condensed.provenance.resultEvents;
                record.targetVoices = condense.targetVoices;
                record.factor = 1.0;
                record.voices = {};
                record.materials = {};
                record.outputHash = condensed.provenance.outputHash;
                document.reductions = {record};

                const auto saved = guerrero::saveComposition (document);
                const auto reloaded = saved.success
                    ? guerrero::loadComposition (saved.text)
                    : guerrero::CompositionLoadResult{};
                if (! saved.success || ! reloaded.success
                    || reloaded.composition.reductions.size() != 1
                    || reloaded.composition.reductions[0].outputHash
                           != record.outputHash)
                {
                    std::cout << "FAIL the reduction document did not reload: "
                              << saved.error << reloaded.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    std::cout << "condensed " << condensed.events.size()
                              << " events to " << condensed.provenance.usedVoices
                              << " voices (" << preservedResult.provenance.usedVoices
                              << " preserved); compressed "
                              << compressed.provenance.sourceEvents
                              << " events; basins "
                              << coarseResult.events.size() << "->"
                              << fineResult.events.size() << ", attraction "
                              << attractedResult.events.size()
                              << "; migrated "
                              << migrated.provenance.sourceEvents
                              << "; record ok\n";
                }
            }
            quit();
            return;
        }

        const int stationCheck = args.indexOf ("--station-check");
        if (stationCheck >= 0 && stationCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[stationCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            guerrero::station::StationSelection selection;
            guerrero::station::StationModel model;
            std::string stationError;
            const bool exported = guerrero::station::exportPassage (
                composition.events, selection, model, stationError);

            guerrero::geometry::Transform3D rotate;
            rotate.rotateZ = 3.14159265358979323846 / 2.0;
            guerrero::station::StationModel rotated = model;
            if (exported)
                guerrero::station::transformModel (rotated, rotate);

            guerrero::station::ProjectionOptions projection;
            projection.minBeat = 0.0;
            projection.maxBeat = 4.0;
            projection.minPitch = 0;
            projection.maxPitch = 127;
            projection.compressOutOfRange = true;
            const auto projected =
                exported ? guerrero::station::projectBack (rotated, projection)
                         : guerrero::station::ProjectionResult{};

            guerrero::station::StationModel loaded;
            const auto text = guerrero::station::saveStationModel (model);
            const bool reloaded = exported
                && guerrero::station::loadStationModel (text, loaded, stationError);

            guerrero::station::ObjectMappingOptions object;
            object.mapping.minRadius = 0.0;
            object.mapping.maxRadius = 2.0;
            object.mapping.minHz = 100.0;
            object.mapping.maxHz = 800.0;
            object.durationBeats = 0.25;
            const auto objectEvents = guerrero::station::projectObject (
                {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {2.0, 0.0, 0.0}}, object);

            const auto cloud = guerrero::station::pointsOfModel (model);
            std::vector<guerrero::geometry::Point3> cloudBack;
            const bool cloudOk = guerrero::geometry::parseObjPoints (
                guerrero::geometry::writeObjPoints (cloud), cloudBack,
                stationError)
                && cloudBack.size() == cloud.size();

            guerrero::station::StationModel extra = model;
            guerrero::geometry::Bounds3 frame;
            frame.empty = false;
            frame.min = { 0.0, 0.0, 0.0 };
            frame.max = { 4.0, 127.0, 1.0 };
            bool extrasOk = exported && ! extra.points.empty() && cloudOk;
            if (extrasOk)
            {
                guerrero::station::applyGoldenNumber (extra);
                guerrero::station::applyPlasticNumber (extra);
                guerrero::station::toroidalCompress (extra, frame);
                guerrero::station::applyPerspective (extra, 0.5);
                for (const auto& point : extra.points)
                {
                    const auto& position = point.position;
                    if (! std::isfinite (position.x) || position.x < 0.0
                        || position.x > 4.0 || ! std::isfinite (position.y)
                        || position.y < 0.0 || position.y > 127.0
                        || ! std::isfinite (position.z) || position.z < 0.0
                        || position.z > 1.0)
                        extrasOk = false;
                }
            }

            bool ok = exported && projected.success && reloaded
                      && objectEvents.success && ! model.points.empty()
                      && extrasOk
                      && projected.events.size() == model.points.size()
                      && loaded.points.size() == model.points.size()
                      && objectEvents.events.size() == 3;

            bool filterOk = exported && ! model.points.empty();
            bool zoneOk = filterOk;
            if (filterOk)
            {
                guerrero::station::StationFilter voiceFilter;
                voiceFilter.voices = { model.points.front().voiceId };
                guerrero::station::StationModel filtered;
                filterOk = guerrero::station::filterModel (model, voiceFilter,
                                                           filtered,
                                                           stationError)
                           && ! filtered.points.empty();
                if (filterOk)
                    for (const auto& point : filtered.points)
                        if (point.voiceId != model.points.front().voiceId)
                            filterOk = false;

                const auto ranges = guerrero::station::rangesOf (model);
                guerrero::station::StationFilter zoneFilter;
                zoneFilter.zone.minX = ranges.minX;
                zoneFilter.zone.maxX = ranges.maxX;
                zoneFilter.zone.minY = ranges.minY;
                zoneFilter.zone.maxY = ranges.maxY;
                zoneFilter.zone.minZ = ranges.minZ;
                zoneFilter.zone.maxZ = ranges.maxZ;
                guerrero::station::StationModel zoneFiltered;
                zoneOk = guerrero::station::filterModel (model, zoneFilter,
                                                         zoneFiltered,
                                                         stationError)
                         && zoneFiltered.points.size() == model.points.size();
            }
            guerrero::station::StationFilter noMatchFilter;
            noMatchFilter.voices = { 999 };
            guerrero::station::StationModel staleOut;
            staleOut.points = model.points;
            const bool noMatchRefused =
                ! guerrero::station::filterModel (model, noMatchFilter,
                                                  staleOut, stationError)
                && staleOut.points.empty();
            guerrero::station::StationFilter badZoneFilter;
            badZoneFilter.zone.minX = 2.0;
            badZoneFilter.zone.maxX = 1.0;
            guerrero::station::StationModel badZoneOut;
            const bool badZoneRefused =
                ! guerrero::station::filterModel (model, badZoneFilter,
                                                  badZoneOut, stationError)
                && badZoneOut.points.empty();

            std::vector<guerrero::MusicalEvent> overlapEvents (2);
            for (int i = 0; i < 2; ++i)
            {
                overlapEvents[(size_t) i].id = (guerrero::EventId) (i + 1);
                overlapEvents[(size_t) i].voiceId = 1;
                overlapEvents[(size_t) i].duration =
                    guerrero::RationalBeatTime (1, 1);
                overlapEvents[(size_t) i].pitch =
                    guerrero::QuarterTonePitch{60 + 2 * i};
                overlapEvents[(size_t) i].dynamics = 0.5;
            }
            overlapEvents[1].startTime = guerrero::RationalBeatTime (1, 2);
            const auto overlapReport =
                guerrero::station::polyphonyOf (overlapEvents);
            const bool polyWarningOk =
                overlapReport.valid && overlapReport.eventCount == 2
                && overlapReport.peakVoicePolyphony == 2
                && overlapReport.peakPolyphony == 2
                && overlapReport.overlappingVoiceCount == 1
                && overlapReport.needsAllocationWarning;
            overlapEvents[1].startTime = guerrero::RationalBeatTime (1, 1);
            const auto cleanReport =
                guerrero::station::polyphonyOf (overlapEvents);
            const bool polyCleanOk =
                cleanReport.valid && cleanReport.peakVoicePolyphony == 1
                && cleanReport.peakPolyphony == 1
                && ! cleanReport.needsAllocationWarning;

            ok = ok && filterOk && zoneOk && noMatchRefused && badZoneRefused
                 && polyWarningOk && polyCleanOk;

            if (ok)
                for (const auto& event : projected.events)
                    if (event.startTime < guerrero::RationalBeatTime (0, 1)
                        || ! (event.startTime < guerrero::RationalBeatTime (4, 1))
                        || ! event.pitch.has_value()
                        || event.pitch->value < 0 || event.pitch->value > 127
                        || event.dynamics < 0.0 || event.dynamics > 1.0)
                        ok = false;
            if (ok)
                for (size_t i = 1; i < objectEvents.events.size(); ++i)
                    if (! (objectEvents.events[i - 1].pitch->value
                           < objectEvents.events[i].pitch->value))
                        ok = false;

            if (! ok)
            {
                std::cout << "FAIL the station check failed: " << stationError
                          << projected.error << objectEvents.error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << "station: " << model.points.size()
                          << " points, projected " << projected.events.size()
                          << ", dropped " << projected.dropped
                          << ", extras ok, filters ok"
                          << ", allocation warning ok"
                          << "; object " << objectEvents.events.size()
                          << " events; file reloaded\n";
            }
            quit();
            return;
        }

        const int exportCheck = args.indexOf ("--export-check");
        if (exportCheck >= 0 && exportCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[exportCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            guerrero::OfflineRenderOptions options;
            options.sampleRate = 8000.0;
            options.tailSeconds = 0.1;
            const auto rendered =
                guerrero::renderComposition (composition, options);
            std::vector<std::uint8_t> wav;
            std::string wavError;
            bool ok = rendered.success
                && guerrero::writeWavPcm16 (rendered.samples, options.channels,
                                            options.sampleRate, wav, wavError)
                && wav.size()
                       == 44u + rendered.frames
                                    * (std::uint64_t) options.channels * 2u;

            const auto midi = guerrero::exportCompositionMidi (composition);
            guerrero::MidiExportOptions quarterOptions;
            quarterOptions.quarterTones = true;
            const auto bentMidi =
                guerrero::exportCompositionMidi (composition, quarterOptions);
            ok = ok && midi.success && midi.notes > 0 && ! midi.bytes.empty()
                 && bentMidi.success && bentMidi.quarterToneNotes > 0
                 && bentMidi.droppedNotes == 0;

            const auto xml = guerrero::exportCompositionMusicXml (composition);
            ok = ok && xml.success
                && xml.text.find ("score-partwise") != std::string::npos;

            const auto saved = guerrero::saveComposition (composition);
            const auto reloaded = saved.success
                ? guerrero::loadComposition (saved.text)
                : guerrero::CompositionLoadResult{};
            ok = ok && saved.success && reloaded.success
                && reloaded.composition.events.size()
                       == composition.events.size();

            // W5: the loss diff table must mirror the engine's structured
            // loss lists for every format, and the handoff column is lossless.
            const auto diff =
                compositionlab::buildExportLossDiff (composition);
            auto hasCell = [&diff] (guerrero::EventId eventId,
                                    bool secondLayer, int column,
                                    const std::string& detail)
            {
                for (const auto& row : diff.rows)
                    if (row.eventId == eventId
                        && row.secondLayer == secondLayer
                        && row.cells[(size_t) column].contains (
                               juce::String (detail)))
                        return true;
                return false;
            };
            bool diffOk = diff.valid && diff.handoffLossless
                && diff.midiLossItems == (int) midi.lossItems.size()
                && diff.midiQuarterToneLossItems
                       == (int) bentMidi.lossItems.size()
                && diff.musicXmlLossItems == (int) xml.lossItems.size()
                && diff.summary.contains ("format 0")
                && diff.summary.contains ("format 2")
                && diff.summary.contains ("not offered");
            for (const auto& item : midi.lossItems)
                diffOk = diffOk
                    && hasCell (item.eventId, item.secondLayer,
                                (int) compositionlab::ExportLossColumn::Midi,
                                item.detail);
            for (const auto& item : bentMidi.lossItems)
                diffOk = diffOk
                    && hasCell (item.eventId, item.secondLayer,
                                (int) compositionlab::ExportLossColumn::
                                    MidiQuarterTone,
                                item.detail);
            for (const auto& item : xml.lossItems)
                diffOk = diffOk
                    && hasCell (item.eventId, item.secondLayer,
                                (int) compositionlab::ExportLossColumn::MusicXml,
                                item.detail);
            for (const auto& row : diff.rows)
                diffOk = diffOk
                    && row.cells[(size_t) compositionlab::ExportLossColumn::
                                     Handoff]
                           == "lossless";
            ok = ok && diffOk;

            if (! ok)
            {
                std::cout << "FAIL the export check failed: " << rendered.error
                          << wavError << midi.error << xml.error
                          << saved.error << reloaded.error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << "render " << rendered.frames << " frames, wav "
                          << wav.size() << " bytes; midi " << midi.notes
                          << " notes (" << midi.losses.size() << " losses, "
                          << bentMidi.quarterToneNotes
                          << " quarter-tone); musicxml "
                          << xml.text.size() << " chars ("
                          << xml.losses.size() << " losses); handoff "
                          << reloaded.composition.events.size() << " events; "
                          << "loss diff ok (" << diff.rows.size()
                          << " rows: MIDI " << diff.midiLossItems
                          << ", q.t. " << diff.midiQuarterToneLossItems
                          << ", MusicXML " << diff.musicXmlLossItems
                          << "; handoff lossless)\n";
            }
            quit();
            return;
        }

        const int longSessionCheck = args.indexOf ("--long-session-check");
        if (longSessionCheck >= 0)
        {
            auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
#if JUCE_WINDOWS
            const auto peakBefore = processPeakWorkingSet();
#else
            const auto peakBefore = (juce::int64) 0;
#endif
            const double t0 = now();

            guerrero::Composition composition;
            composition.version = guerrero::kCompositionFormatVersion;
            composition.name = "long-session";
            composition.tempoMap.push_back (
                { guerrero::RationalBeatTime (0, 1), 120.0 });
            composition.meters.push_back ({ 0, 4, 4 });

            const int eventCount = 16000;
            composition.events.reserve ((size_t) eventCount);
            for (int i = 0; i < eventCount; ++i)
            {
                guerrero::MusicalEvent event;
                event.id = (guerrero::EventId) (i + 1);
                event.voiceId = (guerrero::VoiceId) (1 + (i % 4));
                event.materialId = (guerrero::MaterialId) (i % 3);
                event.startTime =
                    guerrero::RationalBeatTime ((int64_t) i * 3, 40);
                event.duration = guerrero::RationalBeatTime (3, 40);
                event.pitch =
                    guerrero::QuarterTonePitch{ 48 + (i % 36) };
                event.dynamics = 0.4 + 0.3 * (double) (i % 4) / 3.0;
                composition.events.push_back (event);
            }
            const double t1 = now();
            const bool built = composition.validate()
                && composition.events.size() == (size_t) eventCount;

            // 1200 quarter-note beats at 120 bpm = 10 minutes.
            guerrero::OfflineRenderOptions renderOptions;
            renderOptions.sampleRate = 8000.0;
            renderOptions.channels = 1;
            renderOptions.tailSeconds = 0.05;
            renderOptions.maxFrames = 8000ull * 605ull;
            const double t2 = now();
            const auto rendered =
                guerrero::renderComposition (composition, renderOptions);
            const double t3 = now();

            bool exportsOk = rendered.success;
            std::size_t midiBytes = 0, xmlChars = 0;
            int notes = 0;
            const int exportRounds = 3;
            const double t4 = now();
            for (int round = 0; round < exportRounds; ++round)
            {
                const auto midi = guerrero::exportCompositionMidi (composition);
                const auto xml = guerrero::exportCompositionMusicXml (composition);
                const auto saved = guerrero::saveComposition (composition);
                const auto loaded = saved.success
                    ? guerrero::loadComposition (saved.text)
                    : guerrero::CompositionLoadResult{};
                exportsOk = exportsOk && midi.success && ! midi.bytes.empty()
                    && xml.success && xml.text.size() > 1000
                    && saved.success && loaded.success
                    && loaded.composition.events.size()
                           == composition.events.size();
                midiBytes = midi.bytes.size();
                xmlChars = xml.text.size();
                notes = (int) midi.notes;
            }
            guerrero::MidiExportOptions quarterOptions;
            quarterOptions.quarterTones = true;
            const auto bent = guerrero::exportCompositionMidi (composition,
                                                               quarterOptions);
            exportsOk = exportsOk && bent.success
                && bent.quarterToneNotes > 0;
            const double t5 = now();

            const double t6 = now();
            const auto diff =
                compositionlab::buildExportLossDiff (composition);
            const double t7 = now();

            compositionlab::DocumentHistory history;
            history.setLimit (40);
            guerrero::Composition state = composition;
            const double t8 = now();
            for (int edit = 0; edit < 60; ++edit)
            {
                const auto before = state;
                state.name = "long-session-edit-" + std::to_string (edit);
                state.events[0].dynamics = 0.3 + 0.001 * (double) (edit + 1);
                history.record (before, "edit " + juce::String (edit));
            }
            const auto finalName = state.name;
            const auto finalDynamics = state.events[0].dynamics;
            const bool limitKept = history.undoCount() == 40;
            int undoSteps = 0;
            juce::String label;
            while (history.canUndo())
                if (history.undo (state, label))
                    ++undoSteps;
                else
                    break;
            int redoSteps = 0;
            while (history.canRedo())
                if (history.redo (state, label))
                    ++redoSteps;
                else
                    break;
            const bool historyOk = limitKept && undoSteps == 40
                && redoSteps == 40 && state.name == finalName
                && state.events[0].dynamics == finalDynamics
                && state.events.size() == (size_t) eventCount;
            const double t9 = now();

#if JUCE_WINDOWS
            const auto peakAfter = processPeakWorkingSet();
#else
            const auto peakAfter = (juce::int64) 0;
#endif
            const bool ok = built && exportsOk && diff.valid && historyOk;
            std::cout << "long session: " << eventCount
                      << " events over 1200 beats (600 s); build "
                      << juce::String (t1 - t0, 1) << " ms, render "
                      << juce::String (t3 - t2, 1) << " ms ("
                      << (int) rendered.frames << " frames, "
                      << renderOptions.channels << " ch "
                      << juce::String ((int) renderOptions.sampleRate) << " Hz), "
                      << "exports x" << exportRounds << " "
                      << juce::String (t5 - t4, 1) << " ms (midi "
                      << notes << " notes, " << midiBytes
                      << " bytes; musicxml " << xmlChars
                      << " chars; q.t. " << (int) bent.quarterToneNotes
                      << " notes), loss diff "
                      << juce::String (t7 - t6, 1) << " ms ("
                      << diff.rows.size() << " rows), history 60 edits / "
                      << undoSteps << " undo + " << redoSteps << " redo "
                      << juce::String (t9 - t8, 1) << " ms (limit "
                      << history.limit() << "), peak working set "
                      << juce::String ((double) peakAfter / (1024.0 * 1024.0), 0)
                      << " MB (start "
                      << juce::String ((double) peakBefore / (1024.0 * 1024.0), 0)
                      << " MB)\n";
            if (! ok)
            {
                std::cout << "FAIL the long-session check: build=" << built
                          << " exports=" << exportsOk
                          << " diff=" << diff.valid
                          << " history=" << historyOk << " "
                          << rendered.error << bent.error << diff.error
                          << '\n';
                setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        const int colourCheck = args.indexOf ("--colour-check");
        if (colourCheck >= 0)
        {
            using namespace compositionlab;
            const juce::Colour fallback (0xff888888);
            auto colour = [&fallback] (ScoreColourMode mode, int material = 1,
                                       int pitch = 60, int voice = 1,
                                       double dynamics = 0.5,
                                       double duration = 1.0,
                                       bool showMaterials = true)
            {
                return scoreEventColour (mode, material, pitch, voice, dynamics,
                                         duration, showMaterials, fallback);
            };

            bool ok = kScoreColourModeCount == 5
                && scoreColourModeName (ScoreColourMode::Material) == "Material"
                && scoreColourModeName (ScoreColourMode::Pitch) == "Pitch"
                && scoreColourModeName (ScoreColourMode::Voice) == "Voice"
                && scoreColourModeName (ScoreColourMode::Dynamics) == "Dynamics"
                && scoreColourModeName (ScoreColourMode::Duration) == "Duration";

            ok = ok && colour (ScoreColourMode::Material, 0)
                           != colour (ScoreColourMode::Material, 1)
                && colour (ScoreColourMode::Material, 0, 60, 1, 0.5, 1.0, false)
                       == fallback;

            const auto low = colour (ScoreColourMode::Pitch, 1, 60);
            const auto high = colour (ScoreColourMode::Pitch, 1, 84);
            const auto rest = colour (ScoreColourMode::Pitch, 1, -1);
            ok = ok && std::abs (low.getHue() - high.getHue()) < 1.0e-3f
                && high.getBrightness() > low.getBrightness()
                && rest != low && rest == colour (ScoreColourMode::Pitch, 9, -1, 9);

            ok = ok && colour (ScoreColourMode::Voice, 1, 60, 1)
                           == colour (ScoreColourMode::Voice, 4, 100, 1)
                && colour (ScoreColourMode::Voice, 1, 60, 1)
                       != colour (ScoreColourMode::Voice, 1, 60, 2);

            const auto quiet = colour (ScoreColourMode::Dynamics, 1, 60, 1, 0.1);
            const auto loud = colour (ScoreColourMode::Dynamics, 1, 60, 1, 0.9);
            ok = ok && loud.getBrightness() > quiet.getBrightness()
                && quiet != loud;

            const auto shortNote = colour (ScoreColourMode::Duration, 1, 60, 1,
                                           0.5, 0.25);
            const auto longNote = colour (ScoreColourMode::Duration, 1, 60, 1,
                                          0.5, 8.0);
            ok = ok && shortNote != longNote;

            std::set<juce::uint32> colours;
            for (int mode = 0; mode < kScoreColourModeCount; ++mode)
                colours.insert (colour ((ScoreColourMode) mode).getARGB());
            ok = ok && colours.size() == (size_t) kScoreColourModeCount;

            std::cout << (ok ? "score colours: material, pitch, voice, dynamics "
                               "and duration mappings"
                             : "FAIL the score colour mappings")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int voiceCheck = args.indexOf ("--voice-check");
        if (voiceCheck >= 0)
        {
            auto near = [] (double a, double b)
            { return std::abs (a - b) < 1.0e-6; };
            auto makeEvent = [] (guerrero::EventId id, guerrero::VoiceId voice,
                                 int startNum, int startDen, int durNum,
                                 int durDen, std::optional<int> pitch,
                                 double dynamics, guerrero::MaterialId material)
            {
                guerrero::MusicalEvent event;
                event.id = id;
                event.voiceId = voice;
                event.startTime = guerrero::RationalBeatTime (startNum, startDen);
                event.duration = guerrero::RationalBeatTime (durNum, durDen);
                if (pitch.has_value())
                    event.pitch = guerrero::QuarterTonePitch { *pitch };
                event.dynamics = dynamics;
                event.materialId = material;
                return event;
            };

            guerrero::Composition composition;
            composition.events.push_back (makeEvent (1, 1, 0, 1, 1, 1, 60, 0.4, 2));
            composition.events.push_back (makeEvent (2, 1, 1, 1, 2, 1, 64, 0.8, 2));
            composition.events.push_back (makeEvent (3, 1, 3, 1, 1, 1, std::nullopt, 0.9, 2));
            composition.events.push_back (makeEvent (4, 2, 1, 2, 2, 1, 72, 0.8, 0));
            composition.events.push_back (makeEvent (5, 2, 3, 2, 1, 1, 48, 0.6, 1));
            composition.events[1].chord = {
                guerrero::QuarterTonePitch { 67 },
                guerrero::QuarterTonePitch { 71 }
            };

            const auto stats = compositionlab::computeVoiceStats (composition);
            bool ok = stats.size() == 2
                && stats[0].voice == 1 && stats[1].voice == 2;

            if (ok)
            {
                const auto& one = stats[0];
                ok = one.events == 3 && one.rests == 1 && one.chords == 1
                    && one.chordPitches == 2 && one.hasPitch
                    && one.lowestPitch == 60 && one.highestPitch == 71
                    && near (one.meanDynamics, 0.7)
                    && near (one.spanBeats(), 4.0)
                    && near (one.density(), 0.75)
                    && one.peakOverlap == 1
                    && one.materials.size() == 1 && one.materials[0] == 2;

                const auto& two = stats[1];
                ok = ok && two.events == 2 && two.rests == 0 && two.chords == 0
                    && two.hasPitch && two.lowestPitch == 48
                    && two.highestPitch == 72 && near (two.meanDynamics, 0.7)
                    && near (two.startBeat, 0.5) && near (two.endBeat, 2.5)
                    && near (two.density(), 1.0) && two.peakOverlap == 2
                    && two.materials.size() == 2 && two.materials[0] == 0
                    && two.materials[1] == 1;

                ok = ok
                    && compositionlab::voiceRangeText (one).isNotEmpty()
                    && compositionlab::describeVoiceStats (stats)
                           .startsWith ("2 voices, 5 events");
            }

            std::cout << (ok ? "voice dashboard: counts, ranges, dynamics, span, "
                               "density, overlap and materials"
                             : "FAIL the voice dashboard stats")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int midiImportCheck = args.indexOf ("--midi-import-check");
        if (midiImportCheck >= 0 && midiImportCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            bool ok = loadDocumentFile (juce::File (args[midiImportCheck + 1]),
                                        composition, error);
            guerrero::MidiExportOptions midiOptions;
            midiOptions.quarterTones = true;
            const auto midi = ok
                ? guerrero::exportCompositionMidi (composition, midiOptions)
                : guerrero::MidiExportResult{};
            const auto imported = midi.success
                ? guerrero::importMidi (midi.bytes.data(), midi.bytes.size())
                : guerrero::MidiImportResult{};
            // The quarter-tone export gives each note its own channel, so the
            // importer cannot recover the source voice grouping; compare the
            // pitch content only.
            std::vector<int> expectedNotes;
            for (const auto& event : composition.events)
                if (event.pitch.has_value())
                {
                    expectedNotes.push_back ((int) event.pitch->value);
                    for (const auto& chordPitch : event.chord)
                        expectedNotes.push_back ((int) chordPitch.value);
                }
            std::vector<int> importedNotes;
            for (const auto& event : imported.composition.events)
                if (event.pitch.has_value())
                    importedNotes.push_back ((int) event.pitch->value);
            std::sort (expectedNotes.begin(), expectedNotes.end());
            std::sort (importedNotes.begin(), importedNotes.end());
            ok = ok && midi.success && imported.success
                 && imported.notes == midi.notes
                 && importedNotes == expectedNotes;
            const auto pitched = expectedNotes;
            if (! ok)
            {
                std::cout << "FAIL the MIDI import check failed: " << error
                          << midi.error << imported.error
                          << " midi=" << midi.notes
                          << " imported=" << imported.notes
                          << " success=" << midi.success << "/"
                          << imported.success
                          << " pitched=" << pitched.size()
                          << " events=" << imported.composition.events.size()
                          << '\n';
                for (const int pitch : expectedNotes)
                    std::cout << "  expected " << pitch << '\n';
                for (const int pitch : importedNotes)
                    std::cout << "  imported " << pitch << '\n';
                for (size_t i = 0; i < pitched.size()
                                     && i < importedNotes.size(); ++i)
                    std::cout << "  " << i << " " << pitched[i]
                              << " -> " << importedNotes[i] << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << "midi imported " << imported.notes << " notes, "
                          << imported.composition.tempoMap.size() << " tempos, "
                          << imported.composition.meters.size() << " meters\n";
            }
            quit();
            return;
        }

        const int imageCheck = args.indexOf ("--image-check");
        if (imageCheck >= 0)
        {
            auto dir = juce::File::getSpecialLocation (
                           juce::File::tempDirectory)
                           .getChildFile ("opencode");
            dir.createDirectory();
            const auto png = dir.getChildFile ("image-check.png");
            const auto jpg = dir.getChildFile ("image-check.jpg");
            const auto pgm = dir.getChildFile ("image-check.pgm");
            juce::Image image (juce::Image::RGB, 8, 4, true);
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 8; ++x)
                    image.setPixelAt (x, y, y < 2 ? juce::Colours::black
                                                  : juce::Colours::white);
            juce::MemoryOutputStream pngStream;
            juce::MemoryOutputStream jpgStream;
            const bool encoded = juce::PNGImageFormat().writeImageToStream (
                                     image, pngStream)
                                 && juce::JPEGImageFormat().writeImageToStream (
                                     image, jpgStream);
            const bool written = encoded
                && png.replaceWithData (pngStream.getData(),
                                        pngStream.getDataSize())
                && jpg.replaceWithData (jpgStream.getData(),
                                        jpgStream.getDataSize());

            bool ok = written;
            juce::String detail;
            for (const auto& file : { png, jpg })
            {
                juce::String error;
                if (! compositionlab::decodeImageToPgm (file, pgm, error, 8))
                {
                    ok = false;
                    detail << error << " ";
                    continue;
                }
                guerrero::generator::GeneratorParams params;
                params["path"] = guerrero::generator::GeneratorParam::makeText (
                    pgm.getFullPathName().toStdString());
                params["columns"] = guerrero::generator::GeneratorParam::makeInteger (8);
                params["threshold"] = guerrero::generator::GeneratorParam::makeInteger (128);
                const auto run = guerrero::generator::GeneratorRegistry::builtins()
                                     .run ("image-pgm", params, 1);
                ok = ok && run.success && ! run.material.events.empty();
                detail << file.getFileExtension() << " " << run.material.events.size()
                       << " ";
            }
            std::cout << (ok ? "image decode: PNG and JPEG to PGM and image-pgm "
                               "events "
                             : "FAIL the image decode: ")
                      << detail << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int deviceCheck = args.indexOf ("--device-check");
        if (deviceCheck >= 0)
        {
            PlaybackEngine engine;
            if (! engine.open())
            {
                std::cout << "device: unavailable (" << engine.lastError().toStdString()
                          << ")\n";
                quit();
                return;
            }
            guerrero::Composition composition;
            composition.version = guerrero::kCompositionFormatVersion;
            composition.name = "Device check";
            composition.tempoMap.push_back ({guerrero::RationalBeatTime (0, 1), 120.0});
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.duration = guerrero::RationalBeatTime (1, 1);
            note.pitch = guerrero::QuarterTonePitch{ 90 };
            note.dynamics = 0.8;
            composition.events.push_back (note);
            if (! engine.play (composition))
            {
                std::cout << "FAIL the device playback: "
                          << engine.lastError().toStdString() << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }
            juce::Thread::sleep (1000);
            const double position = engine.positionSeconds();
            const double length = engine.lengthSeconds();
            engine.stop();
            std::cout << "device: played " << juce::String (position, 2) << "s of "
                      << juce::String (length, 2) << "s\n";
            if (position <= 0.0)
            {
                std::cout << "FAIL no audio blocks arrived\n";
                setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        const int profilingCheck = args.indexOf ("--profiling-check");
        if (profilingCheck >= 0)
        {
            auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
#if JUCE_WINDOWS
            const auto peakBefore = processPeakWorkingSet();
#else
            const auto peakBefore = (juce::int64) 0;
#endif

            guerrero::generator::GeneratorParams params;
            params["count"] = guerrero::generator::GeneratorParam::makeInteger (4096);
            params["durationBeats"] = guerrero::generator::GeneratorParam::makeNumber (240.0);
            params["lowPitch"] = guerrero::generator::GeneratorParam::makeInteger (36);
            params["highPitch"] = guerrero::generator::GeneratorParam::makeInteger (96);
            params["minDurationBeats"] =
                guerrero::generator::GeneratorParam::makeNumber (0.05);
            params["maxDurationBeats"] =
                guerrero::generator::GeneratorParam::makeNumber (0.5);

            const double t0 = now();
            const auto generated = guerrero::generator::GeneratorRegistry::builtins()
                                       .run ("random-structures", params, 1);
            const double t1 = now();

            guerrero::Composition composition;
            composition.version = guerrero::kCompositionFormatVersion;
            composition.name = "Profiling";
            composition.tempoMap.push_back ({guerrero::RationalBeatTime (0, 1), 120.0});
            composition.events = generated.material.events;

            guerrero::OfflineRenderOptions renderOptions;
            renderOptions.sampleRate = 8000.0;
            renderOptions.channels = 2;
            renderOptions.maxFrames = 8000ull * 300ull;
            const double t2 = now();
            const auto rendered = guerrero::renderComposition (composition, renderOptions);
            const double t3 = now();

            guerrero::MidiExportOptions midiOptions;
            midiOptions.quarterTones = true;
            const double t4 = now();
            auto midi = guerrero::exportCompositionMidi (composition, midiOptions);
            const double t5 = now();

            const double t6 = now();
            auto xml = guerrero::exportCompositionMusicXml (composition);
            const double t7 = now();

            const double t8 = now();
            const auto saved = guerrero::saveComposition (composition);
            const auto loaded = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            const double t9 = now();

            guerrero::EventSelection selection;
            guerrero::ModulationSpec spec;
            spec.kind = guerrero::ModulationKind::TransposePitch;
            spec.amount = 1;
            const double t10 = now();
            bool modulated = true;
            for (int i = 0; i < 20; ++i)
            {
                const auto result = guerrero::modulateEvents (composition.events,
                                                             selection, spec);
                modulated = modulated && result.success;
            }
            const double t11 = now();

            guerrero::reduction::CondenseVoicesOptions condense;
            condense.targetVoices = 64;
            const double t12 = now();
            const auto condensed = guerrero::reduction::reduceVoices (
                composition.events, condense);
            guerrero::reduction::BasinsOptions basins;
            basins.factor = 0.1;
            const auto reduced = guerrero::reduction::reduceBasins (
                composition.events, basins);
            const double t13 = now();

            compositionlab::DocumentHistory history;
            const double t14 = now();
            for (int i = 0; i < 20; ++i)
            {
                const auto before = composition.events;
                history.record (composition, "profile " + juce::String (i));
                composition.events = before;
            }
            const double t15 = now();

#if JUCE_WINDOWS
            const auto peakAfter = processPeakWorkingSet();
#else
            const auto peakAfter = (juce::int64) 0;
#endif
            const bool ok = generated.success && rendered.success && midi.success
                && xml.success && saved.success && loaded.success && modulated
                && condensed.success && reduced.success;

            std::cout << "profiling: generator "
                      << juce::String (t1 - t0, 1) << " ms, render "
                      << juce::String (t3 - t2, 1) << " ms ("
                      << (int) rendered.frames << " frames), midi "
                      << juce::String (t5 - t4, 1) << " ms, musicxml "
                      << juce::String (t7 - t6, 1) << " ms, save/load "
                      << juce::String (t9 - t8, 1) << " ms, modulate x20 "
                      << juce::String (t11 - t10, 1) << " ms, reduce "
                      << juce::String (t13 - t12, 1) << " ms, history x20 "
                      << juce::String (t15 - t14, 1) << " ms, peak working set "
                      << juce::String ((double) peakAfter / (1024.0 * 1024.0), 0)
                      << " MB (start "
                      << juce::String ((double) peakBefore / (1024.0 * 1024.0), 0)
                      << " MB)\n";
            if (! ok)
            {
                std::cout << "FAIL the profiling pass: gen=" << generated.success
                          << " render=" << rendered.success
                          << " midi=" << midi.success << " xml=" << xml.success
                          << " save=" << saved.success
                          << " load=" << loaded.success
                          << " modulated=" << modulated
                          << " condensed=" << condensed.success
                          << " reduced=" << reduced.success << " "
                          << generated.error << rendered.error << midi.error
                          << xml.error << saved.error << loaded.error
                          << condensed.error << reduced.error << '\n';
                setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        const int playbackCheck = args.indexOf ("--playback-check");
        if (playbackCheck >= 0)
        {
            auto samples = std::make_shared<const std::vector<float>> (
                std::initializer_list<float>{ 1, 2, 3, 4, 5, 6, 7, 8 });
            PlaybackBufferSource source;
            source.setBuffer (samples, 2, 44100.0);

            juce::AudioBuffer<float> block (2, 2);
            juce::AudioSourceChannelInfo info (&block, 0, 2);
            source.getNextAudioBlock (info);
            bool ok = std::abs (block.getSample (0, 0) - 1.0f) < 1.0e-6f
                && std::abs (block.getSample (1, 0) - 2.0f) < 1.0e-6f
                && std::abs (block.getSample (0, 1) - 3.0f) < 1.0e-6f
                && std::abs (block.getSample (1, 1) - 4.0f) < 1.0e-6f
                && source.getNextReadPosition() == 2
                && ! source.isFinished();

            source.setNextReadPosition (1);
            source.getNextAudioBlock (info);
            ok = ok
                && std::abs (block.getSample (0, 0) - 3.0f) < 1.0e-6f
                && std::abs (block.getSample (1, 0) - 4.0f) < 1.0e-6f
                && std::abs (block.getSample (0, 1) - 5.0f) < 1.0e-6f
                && source.getNextReadPosition() == 3
                && ! source.isFinished();

            source.setNextReadPosition (2);
            source.getNextAudioBlock (info);
            ok = ok
                && std::abs (block.getSample (0, 0) - 5.0f) < 1.0e-6f
                && std::abs (block.getSample (1, 1) - 8.0f) < 1.0e-6f
                && source.getNextReadPosition() == 4
                && source.isFinished();

            source.getNextAudioBlock (info);
            ok = ok && block.getSample (0, 0) == 0.0f
                && block.getSample (1, 1) == 0.0f;

            source.reset();
            ok = ok && source.getNextReadPosition() == 0
                && ! source.isFinished();

            std::cout << (ok ? "playback: seek, cursor, silence at the end and reset"
                             : "FAIL the playback cursor")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int historyCheck = args.indexOf ("--history-check");
        if (historyCheck >= 0)
        {
            auto makeEvent = [] (guerrero::EventId id)
            {
                guerrero::MusicalEvent event;
                event.id = id;
                event.voiceId = 1;
                event.startTime = guerrero::RationalBeatTime ((int) id - 1, 1);
                event.duration = guerrero::RationalBeatTime (1, 1);
                event.pitch = guerrero::QuarterTonePitch::fromHz (261.63);
                return event;
            };

            compositionlab::DocumentHistory history;
            juce::String label;
            guerrero::Composition state;
            bool ok = ! history.canUndo() && ! history.canRedo()
                && ! history.undo (state, label);

            guerrero::Composition before = state;
            state.events.push_back (makeEvent (1));
            history.record (before, "generate");
            ok = ok && history.canUndo() && ! history.canRedo()
                && history.undoCount() == 1
                && history.nextUndoLabel() == "generate";

            guerrero::Composition current = state;
            ok = ok && history.undo (current, label)
                && current.events.empty() && label == "generate"
                && history.canRedo() && history.redoCount() == 1
                && history.nextRedoLabel() == "generate";

            ok = ok && history.redo (current, label)
                && current.events.size() == 1 && label == "generate"
                && history.undoCount() == 1 && ! history.canRedo();

            ok = ok && history.undo (current, label) && current.events.empty();
            before = current;
            current.events.push_back (makeEvent (2));
            history.record (before, "second");
            ok = ok && ! history.canRedo() && history.undoCount() == 1;

            history.setLimit (2);
            for (int i = 0; i < 3; ++i)
            {
                before = current;
                current.events.push_back (makeEvent ((guerrero::EventId) (3 + i)));
                history.record (before, "step " + juce::String (i));
            }
            ok = ok && history.undoCount() == 2;

            juce::String first, second;
            ok = ok && history.undo (current, first)
                && history.undo (current, second)
                && ! history.canUndo() && ! history.undo (current, label);
            ok = ok && current.events.size() == 2;

            history.clear();
            ok = ok && ! history.canUndo() && ! history.canRedo();

            std::cout << (ok ? "history: snapshot, undo, redo, redo-clear, limit and clear"
                             : "FAIL the undo/redo history check")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int recentCheck = args.indexOf ("--recent-check");
        if (recentCheck >= 0)
        {
            auto dir = juce::File::getSpecialLocation (
                           juce::File::tempDirectory)
                           .getChildFile ("opencode");
            dir.createDirectory();
            const auto a = dir.getChildFile ("recent-a.json");
            const auto b = dir.getChildFile ("recent-b.json");
            const auto listFile = dir.getChildFile ("recent-check.txt");
            a.replaceWithText ("{}");
            b.replaceWithText ("{}");
            listFile.deleteFile();

            bool ok = true;
            auto list = compositionlab::loadRecentDocuments (listFile);
            ok = ok && list.isEmpty();
            list = compositionlab::rememberRecentDocument (list, a);
            list = compositionlab::rememberRecentDocument (list, b);
            ok = ok && list.size() == 2
                && list[0] == b.getFullPathName()
                && list[1] == a.getFullPathName();
            list = compositionlab::rememberRecentDocument (list, a);
            ok = ok && list.size() == 2
                && list[0] == a.getFullPathName();
            compositionlab::saveRecentDocuments (listFile, list);
            auto loaded = compositionlab::loadRecentDocuments (listFile);
            ok = ok && loaded.size() == 2
                && loaded[0] == a.getFullPathName();
            b.deleteFile();
            auto missing = compositionlab::removeMissingRecentDocuments (loaded);
            ok = ok && missing.size() == 1
                && missing[0] == a.getFullPathName();
            compositionlab::saveRecentDocuments (listFile, juce::StringArray{});
            ok = ok && compositionlab::loadRecentDocuments (listFile).isEmpty();

            a.deleteFile();
            listFile.deleteFile();
            std::cout << (ok ? "recent list: remember, dedupe, load, remove missing, clear"
                             : "FAIL the recent list check")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int controlCheck = args.indexOf ("--control-check");
    if (controlCheck >= 0)
    {
        bool ok = true;
        auto check = [&ok] (bool condition, const char* what)
        {
            if (! condition)
            {
                ok = false;
                std::cout << "FAIL " << what << '\n';
            }
        };

        // Control kit: number field commit/step/validation/optional.
        compositionlab::ui::LabNumberField numberField {"Amount", 0.0, 10.0,
                                                        2.0, 0, "q.t."};
        numberField.setValue (4.0);
        check (numberField.getValue() == 4.0, "number field setValue");
        check (! numberField.commitText ("11")
                   && numberField.hasValidationError()
                   && numberField.getValue() == 4.0,
               "number field refuses out-of-range values");
        check (! numberField.commitText ("abc")
                   && numberField.hasValidationError()
                   && numberField.getValue() == 4.0,
               "number field refuses non-numeric values");
        check (numberField.commitText ("6") && numberField.getValue() == 6.0,
               "number field commits valid text");
        numberField.increment();
        check (numberField.getValue() == 8.0, "number field increment steps");
        numberField.decrement();
        check (numberField.getValue() == 6.0, "number field decrement steps");
        numberField.setValue (10.0);
        numberField.increment();
        check (numberField.getValue() == 10.0, "number field clamps at maximum");

        compositionlab::ui::LabNumberField optionalField {"From beat", 0.0,
                                                          10.0, 1.0, 0};
        optionalField.setOptional (true);
        check (optionalField.commitText (""), "optional number field accepts empty");
        check (! optionalField.hasValue(), "optional number field reports empty");
        optionalField.increment();
        check (optionalField.hasValue() && optionalField.getValue() == 1.0,
               "optional number field steps from empty");

        // Choice field: fixed measured width across selections.
        compositionlab::ui::LabChoiceField choiceField {"Operation"};
        choiceField.addOption ("Short", 1);
        choiceField.addOption ("A much longer operation name", 2);
        choiceField.setSelectedId (1);
        const int widthA = choiceField.getPreferredWidth();
        choiceField.setSelectedId (2);
        const int widthB = choiceField.getPreferredWidth();
        check (widthA == widthB && widthA > 80,
               "choice field keeps a fixed measured width");

        // List field: add, duplicate refusal, numeric extraction, remove.
        compositionlab::ui::LabListField listField {"Voices"};
        listField.setSize (200, 140);
        check (listField.addItem ("2"), "list field adds an item");
        check (! listField.addItem ("2"), "list field refuses a duplicate");
        check (listField.addItem ("3"), "list field adds a second item");
        std::vector<int> ints;
        check (listField.getIntItems (ints) && ints.size() == 2
                   && ints[0] == 2 && ints[1] == 3,
               "list field extracts integer items");
        check (listField.removeItemAt (0) && listField.getItems().size() == 1,
               "list field removes an item");
        listField.setItemsFromText ("all");
        check (listField.getItems().isEmpty(), "list field 'all' clears the list");

        // Generator: every numeric control has a positive step and changing a
        // value refreshes the preview without touching a document.
        GeneratorLabPanel panel;
        const auto problems = panel.sliderStepProblems();
        if (! problems.empty())
        {
            ok = false;
            std::cout << "FAIL zero or invalid control steps:" << std::flush;
            for (const auto& problem : problems)
                std::cout << ' ' << problem;
            std::cout << '\n' << std::flush;
        }
        panel.selectGenerator ("cantor-set");
        const auto* before = panel.previewEvents();
        const std::size_t beforeCount = before != nullptr ? before->size() : 0;
        check (before != nullptr && beforeCount > 0,
               "generator shows a live preview after selection");
        check (panel.setParameterNumber ("iterations", 1.0),
               "generator accepts a numeric parameter edit");
        const auto* after = panel.previewEvents();
        check (after != nullptr && after->size() != beforeCount,
               "generator parameter edit refreshes the preview");

        // Generator completion: note helper and descriptor-driven controls.
        check (compositionlab::ui::quarterToneNoteName (72) == "C4"
                   && compositionlab::ui::quarterToneNoteName (48) == "C3"
                   && compositionlab::ui::quarterToneNoteName (84) == "F#4"
                   && compositionlab::ui::quarterToneNoteName (73) == "C+4",
               "quarter-tone note name helper");

        panel.selectGenerator ("cantor-set");
        check (panel.parameterControlKindForTest ("voice") == "number"
                   && panel.parameterControlKindForTest ("material") == "number"
                   && panel.parameterControlKindForTest ("dynamics") == "number"
                   && panel.getParameterUnitForTest ("lowHz") == "Hz",
               "cantor exposes voice/material/dynamics controls");

        panel.selectGenerator ("chaos-game");
        check (panel.parameterControlKindForTest ("mode") == "choice"
                   && panel.parameterControlKindForTest ("vertices") == "choice",
               "chaos exposes choice controls");
        const auto chaosHash = panel.previewHashForTest();
        check (panel.setParameterChoice ("mode", "voices")
                   && panel.getParameterChoiceTextForTest ("mode") == "Voices"
                   && panel.previewHashForTest() != chaosHash,
               "chaos voices choice refreshes the preview");

        panel.selectGenerator ("l-system");
        check (panel.parameterControlKindForTest ("rules") == "list"
                   && panel.parameterControlKindForTest ("graftA") == "list"
                   && panel.parameterControlKindForTest ("iterationColour") == "boolean",
               "l-system exposes list and boolean controls");
        check (panel.getParameterUnitForTest ("lowPitch") == "q.t. (C3)"
                   && panel.setParameterNumber ("lowPitch", 72.0)
                   && panel.getParameterUnitForTest ("lowPitch") == "q.t. (C4)",
               "pitch unit follows the value");
        const auto lHash = panel.previewHashForTest();
        check (panel.setParameterText ("axiom", "FX")
                   && panel.setParameterList ("rules", juce::StringArray {"X=FX"})
                   && panel.setParameterNumber ("iterations", 3.0)
                   && panel.setParameterBoolean ("iterationColour", true),
               "l-system list/text/boolean edits apply");
        check (panel.previewEvents() != nullptr && panel.previewEvents()->size() == 4
                   && panel.previewHashForTest() != lHash,
               "l-system edits refresh the preview");

        panel.selectGenerator ("bezier-contour");
        const auto bezierHash = panel.previewHashForTest();
        check (panel.getMatrixPresetCountForTest() == 6
                   && panel.getMatrixPresetTextForTest() == "Identity",
               "bezier offers six matrix presets");
        check (panel.applyMatrixPresetForTest ("Shrink 0.5")
                   && panel.getParameterNumberForTest ("m00") == 0.5
                   && panel.getParameterNumberForTest ("m11") == 0.5
                   && panel.previewHashForTest() != bezierHash,
               "bezier matrix preset refreshes the preview");
        check (panel.applyMatrixPresetForTest ("Identity")
                   && panel.previewHashForTest() == bezierHash,
               "bezier identity restores the preview");

        if (ok)
            std::cout << "control kit, generator steps and live preview: ok"
                      << std::endl;
        else
            setApplicationReturnValue (1);
        quit();
        return;
    }

        // Synthetic touch gestures on the lab score: tap selection, drag pan,
        // pinch zoom, two-finger pan, double-tap reset and long-press arming.
        const int gestureCheck = args.indexOf ("--gesture-check");
        if (gestureCheck >= 0)
        {
            bool ok = true;
            auto check = [&ok] (bool condition, const char* what)
            {
                if (! condition)
                {
                    ok = false;
                    std::cout << "FAIL " << what << '\n';
                }
            };

            guerrero::Composition composition;
            guerrero::MusicalEvent event;
            event.id = 7;
            event.voiceId = 1;
            event.materialId = 0;
            event.startTime = guerrero::RationalBeatTime (0, 1);
            event.duration = guerrero::RationalBeatTime (1, 1);
            event.pitch = guerrero::QuarterTonePitch{72};
            composition.events.push_back (event);
            event.id = 8;
            event.startTime = guerrero::RationalBeatTime (2, 1);
            composition.events.push_back (event);

            ScoreView view;
            view.setSize (800, 500);
            view.setComposition (&composition);
            const auto eventRect = view.eventBounds (0);
            const auto eventCentre = eventRect.getCentre();
            const auto plot = juce::Rectangle<float> (8.0f, 8.0f, 784.0f, 454.0f);
            const auto empty = plot.getCentre() + juce::Point<float> (0.0f, 200.0f);

            // Tap an event: select. Tap empty: clear.
            view.pointerDown (0, eventCentre);
            view.pointerUp (0, eventCentre);
            check (view.hasSelection() && view.selectedEvent() == 7,
                   "tap selects an event");
            bool deleted = false;
            view.onDeleteEvent = [&deleted] (bool, guerrero::EventId id)
            { deleted = id == 7; };
            view.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
            check (deleted, "Delete key deletes the selected event");
            view.pointerDown (0, empty);
            view.pointerUp (0, empty);
            check (! view.hasSelection(), "tap on empty space clears selection");

            // One-finger drag pans the zoomed view.
            view.resetView();
            view.zoomTime (0.5);
            check (view.timeZoom() > 1.0, "zoom time in increases the time zoom");
            const float startZoom = (float) view.timeZoom();
            view.pointerDown (0, empty);
            view.pointerMove (0, empty + juce::Point<float> (-120.0f, 0.0f));
            view.pointerUp (0, empty + juce::Point<float> (-120.0f, 0.0f));
            check (view.timeOffset() > 0.0, "one-finger drag pans time");
            check (std::abs ((float) view.timeZoom() - startZoom) < 1e-4f,
                   "one-finger drag does not zoom");

            // Pinch zooms time around the midpoint.
            view.resetView();
            view.zoomTime (0.5);
            const float zoomBeforePinch = (float) view.timeZoom();
            const auto mid = plot.getCentre();
            view.pointerDown (0, mid + juce::Point<float> (-40.0f, 0.0f));
            view.pointerDown (1, mid + juce::Point<float> (40.0f, 0.0f));
            view.pointerMove (0, mid + juce::Point<float> (-80.0f, 0.0f));
            view.pointerMove (1, mid + juce::Point<float> (80.0f, 0.0f));
            check ((float) view.timeZoom() > zoomBeforePinch * 1.5f,
                   "pinch out zooms time in");
            view.pointerUp (0, mid + juce::Point<float> (-80.0f, 0.0f));
            view.pointerUp (1, mid + juce::Point<float> (80.0f, 0.0f));

            // Two-finger drag pans.
            view.resetView();
            view.zoomTime (0.5);
            const auto p1 = mid + juce::Point<float> (-60.0f, 0.0f);
            const auto p2 = mid + juce::Point<float> (60.0f, 0.0f);
            view.pointerDown (0, p1);
            view.pointerDown (1, p2);
            view.pointerMove (0, p1 + juce::Point<float> (-100.0f, 0.0f));
            view.pointerMove (1, p2 + juce::Point<float> (-100.0f, 0.0f));
            check (view.timeOffset() > 0.0, "two-finger drag pans time");
            view.pointerUp (0, p1 + juce::Point<float> (-100.0f, 0.0f));
            view.pointerUp (1, p2 + juce::Point<float> (-100.0f, 0.0f));

            // Double tap on empty resets the view.
            view.pointerDown (0, empty);
            view.pointerUp (0, empty);
            view.pointerDown (0, empty);
            view.pointerUp (0, empty);
            check (std::abs (view.timeZoom() - 1.0) < 1e-6
                       && view.timeOffset() == 0.0
                       && view.pitchZoom() == 1.0
                       && view.pitchOffset() == 0.0,
                   "double tap resets the view");

            // Long press arms on an event and cancels on drag.
            view.pointerDown (0, eventCentre);
            check (view.longPressPending(), "long press arms on an event");
            view.pointerMove (0, eventCentre + juce::Point<float> (0.0f, 30.0f));
            check (! view.longPressPending(), "drag cancels the long press");
            view.pointerUp (0, eventCentre + juce::Point<float> (0.0f, 30.0f));
            check (view.activePointerCount() == 0, "pointers are released");

            // Shift/Ctrl+tap toggles events into a multi-selection; Delete
            // removes the selected set through onDeleteSelection.
            const auto secondCentre = view.eventBounds (1).getCentre();
            view.pointerDown (
                0, secondCentre,
                juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
            view.pointerUp (0, secondCentre);
            check (view.selectedEventCount() == 2 && view.selectedEvent() == 8,
                   "shift tap adds an event to the selection");
            bool deletedSet = false;
            view.onDeleteSelection = [&deletedSet] { deletedSet = true; };
            view.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
            check (deletedSet, "Delete key deletes the selected set");
            view.pointerDown (
                0, secondCentre,
                juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
            view.pointerUp (0, secondCentre);
            check (view.selectedEventCount() == 1 && view.selectedEvent() == 7,
                   "shift tap toggles an event out of the selection");

            if (ok)
                std::cout << "gestures: tap, drag pan, pinch, two-finger pan, "
                             "double-tap reset, long press, multi-select"
                          << std::endl;
            else
                setApplicationReturnValue (1);
            quit();
            return;
        }

        // Lab layout: the Tabs/Grid switch, wrapped header rows, the score grid
        // kept at a narrow width and the vertical scrolling of the short
        // window and of every tab page.
        const int layoutCheck = args.indexOf ("--layout-check");
        if (layoutCheck >= 0)
        {
            upic::GuerreroDocument doc;
            CompositionLabComponent lab;
            lab.setStandalonePlayback (false);
            lab.setDocument (&doc);
            compositionlab::StarterOptions options;
            options.name = "Layout check";
            lab.createStarter (options);
            lab.setSize (1280, 800);

            bool ok = true;
            auto check = [&ok] (bool condition, const char* what)
            {
                if (! condition)
                {
                    ok = false;
                    std::cout << "FAIL " << what << '\n';
                }
            };

            // Wide: the grid and the tab panel share the body.
            check (lab.isScoreGridVisible() && lab.isTabsPanelVisible()
                       && lab.scoreGridBounds().getWidth()
                              >= upic::ui_metrics::surfaces::labMinSplitGridWidth
                       && lab.tabsPanelBounds().getWidth()
                              == upic::ui_metrics::surfaces::labSidePanelWidth,
                   "a wide window does not keep the grid and the tabs side by side");

            // The switch takes the tabs over the body and returns to the grid.
            lab.setTabsView (true);
            check (lab.isTabsView() && lab.isTabsPanelVisible()
                       && ! lab.isScoreGridVisible()
                       && lab.tabsPanelBounds().getWidth()
                              > upic::ui_metrics::surfaces::labSidePanelWidth,
                   "the Tabs/Grid switch does not widen the tabs screen");
            lab.setTabsView (false);
            check (lab.isScoreGridVisible() && lab.isTabsPanelVisible(),
                   "the Tabs/Grid switch does not return to the grid");

            // Narrow and short: the grid stays, the header wraps and the
            // outer viewport scrolls to the wrapped rows.
            lab.setSize (560, 420);
            check (lab.isScoreGridVisible() && ! lab.isTabsPanelVisible()
                       && lab.scoreGridBounds().getWidth() > 0
                       && lab.scoreGridBounds().getHeight()
                              >= upic::ui_metrics::surfaces::labMinBodyHeight
                       && lab.labCanScrollVertically(),
                   "a narrow window loses the grid or does not scroll");
            check (lab.tabsButtonBounds().getWidth() > 0
                       && lab.tabsButtonBounds().getHeight() > 0
                       && lab.contentBounds().getHeight()
                              >= lab.scoreGridBounds().getBottom(),
                   "the wrapped header squeezes a control away or overlaps the grid");

            // Every tab page scrolls vertically when the panel is short.
            lab.setTabsView (true);
            for (int tab = 0; tab < 6; ++tab)
            {
                lab.selectTab (tab);
                auto* viewport = lab.currentTabViewport();
                check (viewport != nullptr
                           && viewport->getViewedComponent() != nullptr
                           && viewport->canScrollVertically()
                           && viewport->getVerticalScrollBar().isVisible(),
                       "a tab page does not scroll vertically in a short panel");
                if (viewport != nullptr)
                {
                    viewport->setViewPosition (0, 1000000);
                    check (viewport->getViewPositionY() > 0,
                           "a tab page's viewport does not move");
                    viewport->setViewPosition (0, 0);
                }
            }

            std::cout << (ok ? "layout: Tabs/Grid switch, wrapped rows, grid at 560x420, "
                               "six vertically scrollable tab pages"
                             : "FAIL the layout check")
                      << std::endl;
            if (! ok)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int newDocument = args.indexOf ("--new-document");
        if (newDocument >= 0 && newDocument + 1 < args.size())
        {
            compositionlab::StarterOptions options;
            if (newDocument + 2 < args.size())
                options.name = args[newDocument + 2].toStdString();
            int templateIndex = 0;
            double bpm = 120.0;
            int numerator = 4;
            int denominator = 4;
            if (newDocument + 6 < args.size())
                templateIndex = args[newDocument + 6].getIntValue();
            if (templateIndex == 2)
            {
                bpm = 60.0;
                numerator = 3;
            }
            else if (templateIndex == 3)
            {
                bpm = 160.0;
                numerator = 5;
                denominator = 16;
            }
            if (newDocument + 3 < args.size())
                bpm = args[newDocument + 3].getDoubleValue();
            if (newDocument + 4 < args.size())
                numerator = args[newDocument + 4].getIntValue();
            if (newDocument + 5 < args.size())
                denominator = args[newDocument + 5].getIntValue();
            options.bpm = bpm;
            options.numerator = numerator;
            options.denominator = denominator;
            options.twoVoiceStudy = templateIndex == 1;

            std::string failure;
            if (! compositionlab::validateStarterOptions (options, failure))
            {
                std::cout << "FAIL " << failure << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                const auto composition =
                    compositionlab::makeStarterComposition (options);
                const auto saved = guerrero::saveComposition (composition);
                const auto file = juce::File (args[newDocument + 1]);
                if (! saved.success || ! composition.validate()
                    || ! file.replaceWithText (juce::String::fromUTF8 (
                           saved.text.data(), (int) saved.text.size())))
                {
                    std::cout << "FAIL could not write the new document: "
                              << saved.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    std::cout << "new document " << file.getFullPathName()
                              << ": " << (int) composition.events.size()
                              << " events, " << (int) composition.meters.size()
                              << " meters, " << juce::String (options.bpm, 1)
                              << " bpm\n";
                }
            }
            quit();
            return;
        }

        const int handoff = args.indexOf ("--handoff");
        if (handoff >= 0 && handoff + 1 < args.size())
        {
            const int document = args.indexOf ("--document");
            if (document < 0 || document + 1 >= args.size())
            {
                std::cout << "FAIL --handoff needs --document <file>\n";
                setApplicationReturnValue (1);
                quit();
                return;
            }

            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[document + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                const auto saved = guerrero::saveComposition (composition);
                const auto file = juce::File (args[handoff + 1]);
                if (! saved.success
                    || ! file.replaceWithText (juce::String::fromUTF8 (
                           saved.text.data(), (int) saved.text.size())))
                {
                    std::cout << "FAIL could not write the handoff: "
                              << saved.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    std::cout << "handoff " << file.getFullPathName() << ": "
                              << (int) composition.events.size() << " events, "
                              << (int) composition.meters.size() << " meters, "
                              << (int) composition.segmentations.size()
                              << " segments\n";
                }
            }
            quit();
            return;
        }

        const int screenshot = args.indexOf ("--screenshot");
        if (screenshot >= 0 && screenshot + 1 < args.size())
        {
        mainWindow = std::make_unique<MainWindow> (getApplicationName());
            mainWindow->setVisible (true);

            if (args.contains ("--new"))
                mainWindow->getLabComponent().showStartScreen();
            else
            {
                const int document = args.indexOf ("--document");
                if (document >= 0 && document + 1 < args.size())
                    mainWindow->getLabComponent().loadDocument (
                        juce::File (args[document + 1].unquoted()));
            }

            const int tab = args.indexOf ("--tab");
            int tabIndex = 0;
            if (tab >= 0 && tab + 1 < args.size())
                tabIndex = juce::jmax (0, args[tab + 1].getIntValue() - 1);
            mainWindow->getLabComponent().selectTab (tabIndex);
            const int colourMode = args.indexOf ("--colour-mode");
            if (colourMode >= 0 && colourMode + 1 < args.size())
                mainWindow->getLabComponent().setScoreColourMode (
                    args[colourMode + 1].getIntValue());
            const int generator = args.indexOf ("--generator");
            if (generator >= 0 && generator + 1 < args.size())
                mainWindow->getLabComponent().selectGenerator (
                    args[generator + 1]);
            if (args.contains ("--station-demo"))
                mainWindow->getLabComponent().importStationPassage();
            const int stationExtra = args.indexOf ("--station-extra");
            if (stationExtra >= 0 && stationExtra + 1 < args.size())
                mainWindow->getLabComponent().applyStationExtra (
                    args[stationExtra + 1]);
            mainWindow->resized();

            auto* content = mainWindow->getContentComponent();
            if (content == nullptr)
            {
                std::cout << "FAIL no content component\n";
                setApplicationReturnValue (1);
                quit();
                return;
            }

            const auto image = content->createComponentSnapshot (
                content->getLocalBounds(), true);
            juce::File file (args[screenshot + 1].unquoted());
            file.deleteFile();
            juce::FileOutputStream stream (file);
            if (! stream.openedOk()
                || ! juce::PNGImageFormat().writeImageToStream (image, stream))
            {
                std::cout << "FAIL could not write "
                          << file.getFullPathName() << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << "screenshot " << image.getWidth() << "x"
                          << image.getHeight() << " "
                          << file.getFullPathName() << '\n';
            }
            quit();
            return;
        }

        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        const int document = args.indexOf ("--document");
        if (document >= 0 && document + 1 < args.size())
            mainWindow->getLabComponent().loadDocument (juce::File (args[document + 1].unquoted()));
    }

    void shutdown() override { mainWindow.reset(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : DocumentWindow (name, juce::Colours::black, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            auto* lab = new CompositionLabComponent();
            // The standalone shim owns the canonical document; the in-app
            // workspace points the lab at the host's shared document instead.
            lab->setDocument (&document);
            setContentOwned (lab, true);
            centreWithSize (1440, 860);
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        CompositionLabComponent& getLabComponent()
        {
            return *static_cast<CompositionLabComponent*> (getContentComponent());
        }

    private:
        // Declared before use in the constructor body; the lab component holds
        // a non-owning pointer to it and is destroyed with the window.
        upic::GuerreroDocument document;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (CompositionLabApplication)
