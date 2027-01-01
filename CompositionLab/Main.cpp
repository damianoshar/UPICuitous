#include <JuceHeader.h>

#include "CompositionLabComponent.h"
#include "CompositionLabDocument.h"
#include "GuerreroDocument.h"
#include "GuerreroProjection.h"
#include "GuerreroSchedule.h"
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
#include "guerrero/core/EventHash.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/OfflineRender.h"
#include "guerrero/core/Segmentation.h"
#include "guerrero/core/RhythmicRealization.h"
#include "guerrero/geometry/Station3D.h"
#include "guerrero/geometry/PointCloudIO.h"
#include "guerrero/reduction/Reduction.h"
#include "guerrero/generator/Generator.h"
#include "guerrero/generator/ElementSpectra.h"
#include "guerrero/upic/CompositionMusicXml.h"
#include "guerrero/upic/MidiExport.h"
#include "guerrero/upic/MidiImport.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <set>
#include <utility>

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
        if (check >= 0)
        {
            if (! requireCheckFixture (args, check))
                return;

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
        if (scoreCheck >= 0)
        {
            if (! requireCheckFixture (args, scoreCheck))
                return;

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
        if (segmentationCheck >= 0)
        {
            if (! requireCheckFixture (args, segmentationCheck))
                return;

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
        if (secondLayerCheck >= 0)
        {
            if (! requireCheckFixture (args, secondLayerCheck))
                return;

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
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::GeneratorParams;
            const auto brownian = [&] (const GeneratorParams& params, std::uint64_t seed = 41)
            {
                return registry.run ("brownian-3d", params, seed);
            };
            const auto moving = brownian ({});
            const auto otherSeed = brownian ({}, 42);
            GeneratorParams brownianParams {
                {"brownianAnchors", GeneratorParam::makeText ("0,0,0; 0,1,1; 1,2,0")},
                {"brownianSigma", GeneratorParam::makeNumber (0.25)},
                {"brownianRetention", GeneratorParam::makeNumber (1)},
                {"iterations", GeneratorParam::makeInteger (1)}
            };
            const auto fixed = brownian (brownianParams);
            bool brownianOk = moving.success && otherSeed.success
                && moving.provenance.outputHash != otherSeed.provenance.outputHash
                && moving.material.objectPoints.front().x != 0 && fixed.success
                && fixed.material.objectPoints.size() == 5
                && fixed.material.objectPoints[0].x == 0 && fixed.material.objectPoints[2].y == 1
                && fixed.material.objectPoints[4].x == 1 && fixed.material.objectPoints[4].z == 0;
            auto contractionParams = brownianParams;
            contractionParams["brownianAnchors"] = GeneratorParam::makeText ("0,0,0; 1,0,0; 2,0,0");
            contractionParams["iterations"] = GeneratorParam::makeInteger (2);
            const auto uncontracted = brownian (contractionParams);
            contractionParams["brownianRetention"] = GeneratorParam::makeNumber (0);
            contractionParams["brownianEndpointContraction"] = GeneratorParam::makeBoolean (true);
            const auto contracted = brownian (contractionParams);
            const auto& originalPath = uncontracted.material.objectPoints;
            const auto& taperedPath = contracted.material.objectPoints;
            bool contractionOk = uncontracted.success && contracted.success
                && originalPath.size() == 9 && taperedPath.size() == originalPath.size()
                && uncontracted.provenance.outputHash != contracted.provenance.outputHash;
            for (size_t i = 0; contractionOk && i < originalPath.size(); ++i)
            {
                const auto& original = originalPath[i];
                const auto& tapered = taperedPath[i];
                const double midpointOrAnchor = i % 2 == 0 ? 1.0 : 0.75;
                const double baseline = static_cast<double> (i) / 4.0;
                contractionOk = std::abs (tapered.x - (baseline + midpointOrAnchor * (original.x - baseline))) < 1e-12
                    && std::abs (tapered.y - midpointOrAnchor * original.y) < 1e-12
                    && std::abs (tapered.z - midpointOrAnchor * original.z) < 1e-12;
            }
            if (! contractionOk)
                std::cout << "FAIL Brownian endpoint contraction and midpoint preservation\n";
            brownianOk = brownianOk && contractionOk;
            auto arcParams = brownianParams;
            arcParams["brownianArcHeight"] = GeneratorParam::makeNumber (-2);
            arcParams["brownianArcAxis"] = GeneratorParam::makeText ("z");
            const auto broadArc = brownian (arcParams);
            arcParams["brownianArcScope"] = GeneratorParam::makeText ("segments");
            const auto localArcs = brownian (arcParams);
            const auto& broad = broadArc.material.objectPoints;
            const auto& local = localArcs.material.objectPoints;
            const auto& original = fixed.material.objectPoints;
            const bool arcsOk = broadArc.success && localArcs.success && broad.size() == 5 && local.size() == 5
                && original.size() == 5 && broad.front().z == original.front().z && broad.back().z == original.back().z
                && broad[2].z == original[2].z - 2 && local[2].z == original[2].z
                && broad[1].z == original[1].z - 1.5 && local[1].z == original[1].z - 2
                && broad[1].x == original[1].x && local[1].y == original[1].y;
            if (! arcsOk)
                std::cout << "FAIL Brownian voice and model-segment arcs\n";
            brownianOk = brownianOk && arcsOk;
            auto independentParams = brownianParams;
            independentParams["brownianIndependentSegments"] = GeneratorParam::makeBoolean (true);
            independentParams["brownianRetention"] = GeneratorParam::makeNumber (0);
            const auto independent = brownian (independentParams);
            const auto independentReplay = brownian (independentParams);
            independentParams["brownianEndpointContraction"] = GeneratorParam::makeBoolean (true);
            const auto fixedCopies = brownian (independentParams);
            const auto& separate = independent.material.objectPoints;
            const auto& joinedAnchors = fixedCopies.material.objectPoints;
            const bool segmentsOk = independent.success && fixedCopies.success && separate.size() == 6
                && joinedAnchors.size() == 6 && independentReplay.success
                && independentReplay.provenance.outputHash == independent.provenance.outputHash
                && separate[2].x != separate[3].x
                && joinedAnchors[2].y == 1 && joinedAnchors[3].y == 1
                && joinedAnchors[2].z == 1 && joinedAnchors[3].z == 1;
            if (! segmentsOk)
                std::cout << "FAIL Brownian independent segment endpoints or replay\n";
            brownianOk = brownianOk && segmentsOk;
            brownianParams["brownianSigma"] = GeneratorParam::makeNumber (0);
            brownianParams["brownianReading"] = GeneratorParam::makeText ("y");
            const auto ordered = brownian (brownianParams);
            brownianOk = brownianOk && ordered.success && ordered.material.events.size() == 5
                && ordered.material.events.front().pitch->value == 48
                && ordered.material.events.back().pitch->value == 84;
            auto pulseParams = brownianParams;
            pulseParams["brownianAnchors"] = GeneratorParam::makeText ("1,0,0,0; 1,1,1,0; 1,2,2,0; 2,0,0,0; 2,1,1,0");
            pulseParams["brownianNoteStep"] = GeneratorParam::makeNumber (1);
            pulseParams["durationBeats"] = GeneratorParam::makeNumber (0.25);
            const auto pulse = brownian (pulseParams);
            using guerrero::RationalBeatTime;
            const auto& pulseEvents = pulse.material.events;
            const bool pulseOk = pulse.success && pulseEvents.size() == 8
                && pulseEvents[5].voiceId == 2 && pulseEvents[5].startTime == RationalBeatTime (2, 1)
                && pulseEvents.back().voiceId == 1 && pulseEvents.back().startTime == RationalBeatTime (4, 1)
                && std::all_of (pulseEvents.begin(), pulseEvents.end(), [] (const auto& event)
                               { return event.duration == RationalBeatTime (1, 1); });
            if (! pulseOk)
                std::cout << "FAIL Brownian fixed 1D pulse across unequal paths\n";
            brownianOk = brownianOk && pulseOk;
            for (const auto* axis : {"x", "z"})
            {
                brownianParams["brownianReading"] = GeneratorParam::makeText (axis);
                const auto axisReading = brownian (brownianParams);
                const auto& events = axisReading.material.events;
                const auto readX = std::string_view (axis) == "x";
                const std::vector<int> expected = readX ? std::vector<int> {48, 48, 48, 66, 84}
                                                       : std::vector<int> {48, 66, 84, 66, 48};
                brownianOk = brownianOk && axisReading.success && events.size() == expected.size();
                for (size_t i = 0; i < events.size() && i < expected.size(); ++i)
                    brownianOk = brownianOk && events[i].pitch && events[i].pitch->value == expected[i]
                        && events[i].startTime == guerrero::RationalBeatTime (4 * i, 5)
                        && events[i].duration == guerrero::RationalBeatTime (4, 5)
                        && events[i].dynamics == 0.8;
            }
            brownianParams["brownianReading"] = GeneratorParam::makeText ("xy");
            brownianParams["brownianSlots"] = GeneratorParam::makeInteger (2);
            const auto quantized = brownian (brownianParams);
            brownianOk = brownianOk && quantized.success && quantized.material.events.size() == 2
                && quantized.material.events[0].chord.size() == 2
                && quantized.material.events[1].chord.size() == 1
                && quantized.material.events[1].startTime == guerrero::RationalBeatTime (2, 1);
            auto spatialParams = brownianParams;
            spatialParams["brownianReading"] = GeneratorParam::makeText ("xyz");
            spatialParams["brownianAnchors"] = GeneratorParam::makeText (
                "0,0,0; 0,0,1; 0,1,1; 0,1.5,0; 1,2,0");
            spatialParams["iterations"] = GeneratorParam::makeInteger (0);
            const auto spatial = brownian (spatialParams);
            const auto& xyz = spatial.material.events;
            const bool spatialOk = spatial.success && xyz.size() == 3
                && xyz[0].pitch->value == 75 && xyz[0].chord.empty()
                && std::abs (xyz[0].dynamics - 0.8 / 127.0) < 1e-12
                && xyz[1].pitch->value == 48 && xyz[1].startTime == xyz[0].startTime
                && xyz[1].chord == std::vector<guerrero::QuarterTonePitch> {{66}}
                && xyz[1].dynamics == 0.8
                && xyz[2].pitch->value == 84 && xyz[2].startTime == guerrero::RationalBeatTime (2, 1);
            if (! spatialOk)
                std::cout << "FAIL Brownian XYZ dynamics and chord grouping: "
                          << spatial.error << " (" << xyz.size() << " events)\n";
            brownianOk = brownianOk && spatialOk;
            auto remappedParams = spatialParams;
            remappedParams["brownianAxisOrder"] = GeneratorParam::makeText ("zxy");
            remappedParams["brownianAnchors"] = GeneratorParam::makeText ("0,0,1; 1,3,0; 2,1.5,1");
            const auto remapped = brownian (remappedParams);
            const auto& remappedEvents = remapped.material.events;
            bool axesOk = remapped.success && remappedEvents.size() == 3
                && remappedEvents[0].startTime == guerrero::RationalBeatTime (0, 1)
                && remappedEvents[0].pitch->value == 66 && remappedEvents[0].dynamics == 0.8
                && remappedEvents[1].startTime == guerrero::RationalBeatTime (2, 1)
                && remappedEvents[1].pitch->value == 48
                && std::abs (remappedEvents[1].dynamics - 0.8 / 127.0) < 1e-12
                && remappedEvents[2].startTime == remappedEvents[1].startTime
                && remappedEvents[2].pitch->value == 84
                && std::abs (remappedEvents[2].dynamics - 0.8 * 64.0 / 127.0) < 1e-12;
            remappedParams["brownianReading"] = GeneratorParam::makeText ("xy");
            const auto remapped2D = brownian (remappedParams);
            const auto& planarEvents = remapped2D.material.events;
            axesOk = axesOk && remapped2D.success && planarEvents.size() == 2
                && planarEvents[0].pitch->value == 66 && planarEvents[0].dynamics == 0.8
                && planarEvents[1].pitch->value == 48 && planarEvents[1].chord.size() == 1
                && planarEvents[1].chord[0].value == 84 && planarEvents[1].dynamics == 0.8;
            remappedParams["brownianAxisOrder"] = GeneratorParam::makeText ("zxz");
            axesOk = axesOk && ! brownian (remappedParams).success;
            if (! axesOk)
                std::cout << "FAIL Brownian score axis reassignment\n";
            brownianOk = brownianOk && axesOk;
            brownianParams["brownianAnchors"] = GeneratorParam::makeText ("0,0,0; 1,,2,0");
            const auto invalid = brownian (brownianParams);
            brownianOk = brownianOk && ! invalid.success && invalid.material.empty();
            brownianParams["brownianAnchors"] = GeneratorParam::makeText (
                "7,0,0,0; 11,0,2,0; 7,1,1,1; 11,1,3,1");
            const auto multiScore = brownian (brownianParams);
            brownianOk = brownianOk && multiScore.success && multiScore.material.events.size() == 4
                && multiScore.material.events[0].voiceId == 7 && multiScore.material.events[0].pitch->value == 48
                && multiScore.material.events[1].voiceId == 11 && multiScore.material.events[1].pitch->value == 72
                && multiScore.material.events[3].chord.size() == 1
                && multiScore.material.events[3].chord.front().value == 84;
            auto colouredParams = brownianParams;
            colouredParams["material"] = GeneratorParam::makeInteger (17);
            colouredParams["brownianVoiceMaterials"] = GeneratorParam::makeText ("7,0");
            const auto coloured = brownian (colouredParams);
            brownianOk = brownianOk && coloured.success && coloured.material.events.size() == 4
                && std::all_of (coloured.material.events.begin(), coloured.material.events.end(), [] (const auto& event)
                               { return event.materialId == (event.voiceId == 7 ? 0u : 17u); });
            colouredParams["brownianVoiceMaterials"] = GeneratorParam::makeText ("7,0; 7,1");
            brownianOk = brownianOk && ! brownian (colouredParams).success;
            brownianParams["brownianReading"] = GeneratorParam::makeText ("object");
            brownianParams["brownianSigma"] = GeneratorParam::makeNumber (0.25);
            const auto multiObject = brownian (brownianParams);
            brownianParams["brownianAnchors"] = GeneratorParam::makeText ("11,0,2,0; 11,1,3,1");
            const auto isolatedPath = brownian (brownianParams);
            brownianOk = brownianOk && multiObject.success && isolatedPath.success
                && multiObject.material.objectVoices == std::vector<guerrero::VoiceId> {7, 7, 7, 11, 11, 11}
                && multiObject.material.objectPoints.size() == 6 && isolatedPath.material.objectPoints.size() == 3;
            if (brownianOk)
                brownianOk = std::equal (isolatedPath.material.objectPoints.begin(),
                                         isolatedPath.material.objectPoints.end(),
                                         multiObject.material.objectPoints.begin() + 3,
                                         [] (const auto& a, const auto& b)
                                         { return a.x == b.x && a.y == b.y && a.z == b.z; });
            if (! brownianOk)
                std::cout << "FAIL Brownian model points or score readings\n";

            upic::GuerreroDocument brownianDocument;
            guerrero::Composition emptyBrownianScore;
            emptyBrownianScore.name = "Brownian check";
            brownianDocument.setComposition (emptyBrownianScore);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&brownianDocument);
            auto& panel = lab->generatorPanelForTest();
            lab->selectGenerator ("brownian-3d");
            juce::TemporaryFile brownianRecipe (".json");
            juce::TemporaryFile brownianObject (".obj");
            std::vector<guerrero::geometry::Point3> objectPoints;
            std::string objectError;
            const auto originalHash = panel.previewHashForTest();
            const bool objectOk = originalHash != 0
                && panel.openObjectForTest() && lab->stationPanelForTest().basePointCountForTest() == 33
                && panel.saveObjectForTest (brownianObject.getFile())
                && guerrero::geometry::parseObjPoints (brownianObject.getFile().loadFileAsString().toStdString(),
                                                       objectPoints, objectError)
                && objectPoints.size() == 33;
            const bool settingsOk = panel.saveGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.setParameterNumber ("brownianSigma", 0.35)
                && panel.previewHashForTest() != originalHash
                && panel.loadGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.previewHashForTest() == originalHash;
            lab->stationPanelForTest().flushPreviewForTest();
            if (! objectOk || lab->stationPanelForTest().previewEventCount() != 33 || ! settingsOk)
            {
                std::cout << "FAIL Brownian object, Station or settings: "
                          << objectOk << '/' << lab->stationPanelForTest().previewEventCount()
                          << '/' << settingsOk << ' ' << objectError << '\n';
                brownianOk = false;
            }
            const bool multiVoice = panel.setParameterList (
                "brownianAnchors", {"7,0,0,0", "11,0,2,0", "7,1,1,1", "11,1,3,1"})
                && panel.setParameterList ("brownianVoiceMaterials", {"7,12", "11,34"});
            const auto multiHash = panel.previewHashForTest();
            const bool transferred = multiVoice && panel.openObjectForTest();
            auto& station = lab->stationPanelForTest();
            station.flushPreviewForTest();
            const auto* projected = station.previewEvents();
            const bool voiceTransfer = transferred && projected != nullptr && projected->size() == 66
                && std::count_if (projected->begin(), projected->end(),
                                  [] (const auto& event) { return event.voiceId == 7 && event.materialId == 12; }) == 33
                && std::count_if (projected->begin(), projected->end(),
                                  [] (const auto& event) { return event.voiceId == 11 && event.materialId == 34; }) == 33;
            const bool multiplePathsSaved = panel.saveGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.setParameterList ("brownianAnchors", {"0,0,0", "1,1,1"})
                && panel.setParameterList ("brownianVoiceMaterials", {})
                && panel.loadGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.previewHashForTest() == multiHash;
            if (! voiceTransfer || ! multiplePathsSaved)
            {
                std::cout << "FAIL Brownian voice transfer or multiple-path settings\n";
                brownianOk = false;
            }
            const auto spatialReading = panel.setParameterChoice ("brownianAxisOrder", "zxy")
                && panel.setParameterBoolean ("brownianEndpointContraction", true)
                && panel.setParameterChoice ("brownianReading", "xyz")
                && panel.saveGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.setParameterChoice ("brownianAxisOrder", "xyz")
                && panel.setParameterBoolean ("brownianEndpointContraction", false)
                && panel.loadGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.getParameterChoiceTextForTest ("brownianAxisOrder") == "Z / X / Y";
            const auto sentHash = panel.previewHashForTest();
            const auto* spatialPreview = panel.previewEvents();
            const auto previewCount = spatialPreview != nullptr ? spatialPreview->size() : 0;
            const bool previewMaterials = previewCount > 0
                && std::all_of (spatialPreview->begin(), spatialPreview->end(), [] (const auto& event)
                               { return (event.voiceId == 7 && event.materialId == 12)
                                     || (event.voiceId == 11 && event.materialId == 34); });
            panel.sendToDocumentForTest();
            const auto savedBrownian = guerrero::saveComposition (brownianDocument.composition());
            auto loadedBrownian = savedBrownian.success ? guerrero::loadComposition (savedBrownian.text)
                                                       : guerrero::CompositionLoadResult {};
            const auto& passages = loadedBrownian.composition.generatorPassages;
            const bool savedReading = passages.size() == 1 && passages.front().recipe.params.count ("brownianAxisOrder") == 1
                && passages.front().recipe.params.at ("brownianAxisOrder").text == "zxy"
                && passages.front().recipe.params.count ("brownianEndpointContraction") == 1
                && passages.front().recipe.params.at ("brownianEndpointContraction").boolean;
            GeneratorLabPanel replay;
            replay.setComposition (&loadedBrownian.composition);
            if (! spatialReading || ! previewMaterials || ! loadedBrownian.success
                || loadedBrownian.composition.events.size() != previewCount
                || ! savedReading || ! replay.replayPassageForTest (0) || replay.previewHashForTest() != sentHash)
            {
                std::cout << "FAIL Brownian score and replay: " << panel.statusTextForTest() << ' '
                          << savedBrownian.error << loadedBrownian.error << replay.statusTextForTest() << '\n';
                brownianOk = false;
            }
            guerrero::Composition sourceNotes;
            guerrero::MusicalEvent source;
            source.id = 1;
            source.voiceId = 205;
            source.startTime = {5, 1};
            source.duration = {1, 4};
            source.pitch = guerrero::QuarterTonePitch {61};
            source.materialId = 29;
            source.chord = {{65}};
            source.dynamics = 0.25;
            sourceNotes.events.push_back (source);
            source.id = 2;
            source.startTime = {21, 4};
            source.pitch = guerrero::QuarterTonePitch {67};
            source.chord.clear();
            source.dynamics = 0.75;
            sourceNotes.secondLayer.push_back (source);
            brownianDocument.setComposition (sourceNotes);
            const auto priorScore = brownianDocument.identity();
            auto* fromScore = findLabButton (panel, "From score");
            bool captureOk = fromScore != nullptr
                && panel.setParameterChoice ("brownianReading", "object")
                && panel.setParameterNumber ("brownianSigma", 0)
                && panel.setParameterNumber ("iterations", 0)
                && lab->selectEventInScoreForTest (true, 0)
                && lab->selectEventInScoreForTest (false, 0, true);
            if (captureOk)
            {
                fromScore->onClick();
                const auto anchors = panel.getParameterListForTest ("brownianAnchors");
                const auto* shape = panel.preview();
                captureOk = anchors == juce::StringArray {"205,0,61,0.25", "205,0,65,0.25", "205,0.25,67,0.75"}
                    && panel.getParameterListForTest ("brownianVoiceMaterials") == juce::StringArray {"205,29"}
                    && shape != nullptr && shape->objectPoints.size() == 3
                    && shape->objectVoices == std::vector<guerrero::VoiceId> {205, 205, 205}
                    && shape->objectMaterials == std::vector<guerrero::MaterialId> {29, 29, 29}
                    && brownianDocument.identity() == priorScore && lab->selectEventInScoreForTest (true, 0);
                fromScore->onClick();
                captureOk = captureOk && panel.statusTextForTest().contains ("at least two points")
                    && panel.getParameterListForTest ("brownianAnchors") == anchors
                    && panel.getParameterListForTest ("brownianVoiceMaterials") == juce::StringArray {"205,29"};
            }
            if (! captureOk)
                std::cout << "FAIL Brownian score selection capture: " << panel.statusTextForTest() << '\n';
            brownianOk = brownianOk && captureOk;
            std::string mixedModel, mixedMaterials = "205,29";
            source.materialId = 30;
            brownianOk = brownianOk && guerrero::generator::captureBrownianScorePaths (
                {sourceNotes.events.front(), source}, mixedModel, &mixedMaterials).empty()
                && ! mixedModel.empty() && mixedMaterials.empty();
            using namespace guerrero::geometry;
            std::vector<Point3> modelPath;
            for (int i = 0; i < 18; ++i)
                modelPath.push_back ({(17 - i) / 8.0, i / 4.0, 0.125});
            bool modelFilesOk = panel.setParameterNumber ("voice", 7);
            for (const auto* suffix : {".obj", ".ply", ".xyz"})
            {
                juce::TemporaryFile input (suffix);
                const auto file = input.getFile();
                const auto text = file.hasFileExtension ("obj") ? writeObjPoints (modelPath)
                                : file.hasFileExtension ("ply") ? writePlyPoints (modelPath)
                                                                : writeOpenMusicPoints (modelPath);
                modelFilesOk = modelFilesOk && file.replaceWithText (juce::String (text))
                    && panel.loadBrownianModelForTest (file);
                const auto* shape = panel.preview();
                modelFilesOk = modelFilesOk && shape != nullptr && shape->objectPoints.size() == modelPath.size()
                    && std::equal (modelPath.begin(), modelPath.end(), shape->objectPoints.begin(), [] (auto a, auto b)
                                   { return a.x == b.x && a.y == b.y && a.z == b.z; })
                    && shape->objectVoices == std::vector<guerrero::VoiceId> (modelPath.size(), 7);
            }
            juce::TemporaryFile invalidModel (".xyz");
            const auto imported = panel.getParameterListForTest ("brownianAnchors");
            modelFilesOk = modelFilesOk && invalidModel.getFile().replaceWithText ("((0 0 0) (10001 1 1))")
                && ! panel.loadBrownianModelForTest (invalidModel.getFile())
                && panel.getParameterListForTest ("brownianAnchors") == imported
                && panel.saveGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.setParameterList ("brownianAnchors", {"0,0,0", "1,1,1"})
                && panel.loadGeneratorSettingsForTest (brownianRecipe.getFile())
                && panel.getParameterListForTest ("brownianAnchors") == imported;
            if (! modelFilesOk)
                std::cout << "FAIL Brownian 3D model file workflow: " << panel.statusTextForTest() << '\n';
            brownianOk = brownianOk && modelFilesOk;
            auto* drawPath = findLabButton (panel, "Draw path...");
            bool drawingOk = drawPath != nullptr;
            for (const bool append : {true, false})
            {
                if (! drawingOk || ! panel.setParameterNumber ("voice", append ? 7 : 9))
                {
                    drawingOk = false;
                    break;
                }
                drawPath->onClick();
                auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                if (dialog == nullptr || dialog->getName() != "Draw Brownian path")
                {
                    drawingOk = false;
                    break;
                }
                auto& editor = *dialog->getContentComponent();
                auto* commit = findLabButton (editor, append ? "Append points" : "Replace model");
                auto* undoPoint = findLabButton (editor, "Undo point");
                const auto click = [&editor] (juce::Point<float> pos)
                {
                    const auto time = juce::Time::getCurrentTime();
                    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                    editor.mouseDown ({mouse, pos, juce::ModifierKeys::leftButtonModifier,
                                       1, 0, 0, 0, 0, &editor, &editor, time, pos, time, 1, false});
                };
                drawingOk = commit != nullptr && undoPoint != nullptr && ! commit->isEnabled();
                if (drawingOk)
                {
                    click ({100, 110});
                    click ({200, 150});
                    drawingOk = commit->isEnabled() && undoPoint->isEnabled();
                    undoPoint->onClick();
                    drawingOk = drawingOk && ! commit->isEnabled();
                    click ({280, 210});
                    commit->onClick();
                    const auto* pathPreview = panel.preview();
                    const auto expected = append ? modelPath.size() + 2 : 2;
                    drawingOk = drawingOk && pathPreview != nullptr && pathPreview->objectPoints.size() == expected
                        && pathPreview->objectVoices == std::vector<guerrero::VoiceId> (expected, append ? 7 : 9)
                        && pathPreview->objectPoints[expected - 2].x < pathPreview->objectPoints.back().x
                        && pathPreview->objectPoints[expected - 2].y > pathPreview->objectPoints.back().y
                        && brownianDocument.identity() == priorScore;
                }
                if (juce::ModalComponentManager::getInstance()->getModalComponent (0) == dialog)
                {
                    drawingOk = false;
                    dialog->exitModalState (0);
                }
            }
            if (! drawingOk)
                std::cout << "FAIL drawing Brownian model points\n";
            brownianOk = brownianOk && drawingOk;
            if (! brownianOk)
                ++failures;
            std::cout << (brownianOk ? "3D Brownian: score and file model input, independent paths, readings, replay and Station transfer"
                                    : "FAIL 3D Brownian generator or Lab workflow") << '\n';
            if (failures > 0)
                setApplicationReturnValue (1);
            quit();
            return;
        }

        const int modulationCheck = args.indexOf ("--modulation-check");
        if (modulationCheck >= 0)
        {
            if (! requireCheckFixture (args, modulationCheck))
                return;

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
                        if (! checkRealisedModulations() || ! checkTintedModulation())
                            setApplicationReturnValue (1);
                    }
                    }
                }
            }
            quit();
            return;
        }

        if (args.contains ("--composition-tree-check"))
        {
            using namespace guerrero;
            const auto fixture = makeRealisedScoreFixture();
            if (! fixture)
            {
                setApplicationReturnValue (1);
                quit();
                return;
            }
            const auto& source = *fixture;
            constexpr EventId editedSequence = firstRealisedSequence;
            const auto initial = saveComposition (source);
            if (! initial.success)
            {
                std::cout << "FAIL rhythmic fixture: " << initial.error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&document);
            auto& modulation = lab->modulationPanelForTest();
            const auto priorUndoCount = document.undoCount();
            bool ok = modulation.setOperationForTest ((int) ModulationKind::TransposePitch)
                && modulation.setAmountForTest (2, false)
                && modulation.setVoicesForTest ({"1"}) && modulation.hasPreview();
            modulation.applyForTest();
            auto& generator = lab->generatorPanelForTest();
            generator.selectGenerator ("chord-stack");
            ok = ok && generator.setParameterNumber ("startBeat", 6);
            generator.sendToDocumentForTest();
            const auto saved = saveComposition (document.composition());
            const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            ok = ok && document.undoCount() == priorUndoCount + 2 && restored.success
                && restored.composition.generatorPassages.size() == 1
                && restored.composition.modulations.size() == 1;
            if (ok)
            {
                const auto& affected = restored.composition.modulations.front().affectedEvents;
                ok = affected == std::vector<EventId> {editedSequence, editedSequence + 1,
                                                       editedSequence + 2, editedSequence + 3};
                document.setComposition (restored.composition);
                lab->setDocument (&document);
                const auto identity = document.identity();
                auto& view = lab->scoreViewForTest();
                auto& tree = lab->compositionTreeForTest();
                tree.setIsolationForTest (true);
                ok = ok && tree.selectPathForTest ({"Curves and threads", "Thread 4"})
                    && view.selectedEventCount() == 4
                    && tree.selectPathForTest ({"Rhythmic sequences", "Sequence " + juce::String (std::to_string (editedSequence))})
                    && view.selectedEventCount() == 4
                    && tree.selectPathForTest ({"Operations", "Modulation 1, transpose-pitch"})
                    && view.selectedEventCount() == 4
                    && view.selectedEvents().front().id == editedSequence
                    && view.verticalStaffNotesAt ({0, 1}).size() == 1;

                const auto& passage = restored.composition.generatorPassages.front();
                const auto title = "chord-stack, event " + juce::String (std::to_string (passage.firstEventId));
                ok = ok && tree.selectPathForTest ({"Generated passages", title})
                    && view.selectedEventCount() == (int) passage.eventCount
                    && view.verticalStaffNotesAt ({0, 1}).empty();
                tree.setIsolationForTest (false);
                ok = ok && ! view.verticalStaffNotesAt ({0, 1}).empty() && document.identity() == identity;
            }
            std::cout << (ok ? "Composition tree: threads, rhythmic sequences, operation notes and saved passages"
                             : "FAIL composition tree selection, isolation or reload") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        const int reversePitchCheck = args.indexOf ("--reverse-pitch-check");
        if (reversePitchCheck >= 0)
        {
            if (! requireCheckFixture (args, reversePitchCheck))
                return;

            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[reversePitchCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
                quit();
                return;
            }

            upic::GuerreroDocument document;
            document.setComposition (composition);
            auto labStorage = std::make_unique<CompositionLabComponent>();
            auto& lab = *labStorage;
            lab.setStandalonePlayback (false);
            lab.setDocument (&document);
            auto& panel = lab.modulationPanelForTest();
            const auto priorUndoCount = document.undoCount();
            bool ok = panel.setOperationForTest ((int) guerrero::ModulationKind::ReversePitch)
                      && panel.hasPreview();
            panel.applyForTest();
            const auto saved = guerrero::saveComposition (document.composition());
            const auto loaded = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            ok = ok && document.undoCount() == priorUndoCount + 1
                 && loaded.success && ! loaded.composition.modulations.empty()
                 && loaded.composition.modulations.back().operation == "reverse-pitch";
            panel.pressUndoForTest();
            const auto undone = guerrero::saveComposition (document.composition());
            const auto original = guerrero::saveComposition (composition);
            ok = ok && document.undoCount() == priorUndoCount
                 && undone.success && original.success && undone.text == original.text;
            std::cout << (ok ? "pitch reversal: preview, apply, reload and undo"
                             : "FAIL pitch reversal preview, apply, reload or undo")
                      << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        const int reductionCheck = args.indexOf ("--reduction-check");
        if (reductionCheck >= 0)
        {
            if (! requireCheckFixture (args, reductionCheck))
                return;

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

        if (args.contains ("--emigration-check"))
        {
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Emigration check";
            for (const auto time : {1, 1, 2, 1})
            {
                guerrero::MusicalEvent event;
                event.id = source.events.size() + 1;
                event.voiceId = event.id == 4 ? 2 : 1;
                event.materialId = event.id == 2 ? 8 : 7;
                event.startTime = RationalBeatTime (time, 1);
                event.duration = RationalBeatTime (1, 2);
                event.pitch = guerrero::QuarterTonePitch {80};
                source.events.push_back (event);
            }

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto labStorage = std::make_unique<CompositionLabComponent>();
            auto& lab = *labStorage;
            lab.setStandalonePlayback (false);
            lab.setDocument (&document);
            auto& panel = lab.reductionPanelForTest();
            const auto priorUndoCount = document.undoCount();
            bool ok = panel.setOperationForTest (4, false)
                      && panel.setNumberForTest ("destinationVoice", 9, false)
                      && panel.setNumberForTest ("destinationStart", 8, false);
            panel.applyForTest();
            ok = ok && document.undoCount() == priorUndoCount
                 && panel.statusTextForTest().contains ("needs a source region");
            ok = ok && panel.setNumberForTest ("fromBeat", 0, false)
                 && panel.setNumberForTest ("toBeat", 2, false)
                 && panel.setVoicesForTest ({"1"}, false)
                 && panel.setMaterialsForTest ({"7", "99"}, false)
                 && panel.setToggleForTest ("removeSource", true, false);
            panel.flushPreviewForTest();
            ok = ok && panel.hasPreview();
            panel.applyForTest();

            const auto saved = guerrero::saveComposition (document.composition());
            const auto reload = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            ok = ok && document.undoCount() == priorUndoCount + 1
                 && lab.voicePanelForTest().rowForVoiceForTest (9) >= 0
                 && reload.success && reload.composition.reductions.size() == 1
                 && reload.composition.events.size() == source.events.size();
            if (ok)
            {
                const auto& record = reload.composition.reductions.front();
                ok = record.destinationVoice == guerrero::VoiceId {9}
                     && record.migratedMaterials == std::vector<guerrero::MaterialId> {7}
                     && record.selectionStart == RationalBeatTime (0, 1)
                     && record.selectionEnd == RationalBeatTime (2, 1);
                for (const auto& event : reload.composition.events)
                {
                    if (event.id == 0 || event.id > source.events.size())
                    {
                        ok = false;
                        break;
                    }
                    const auto& before = source.events[event.id - 1];
                    ok = ok && event.materialId == before.materialId
                         && event.duration == before.duration
                         && event.voiceId == (event.id == 1 ? 9 : before.voiceId)
                         && event.startTime == (event.id == 1 ? RationalBeatTime (9, 1)
                                                             : before.startTime);
                }
            }
            panel.pressUndoForTest();
            const auto undone = guerrero::saveComposition (document.composition());
            const auto original = guerrero::saveComposition (source);
            ok = ok && document.undoCount() == priorUndoCount
                 && undone.success && original.success && undone.text == original.text;
            std::cout << (ok ? "emigration: source zone, material filter, destination voice, reload and undo"
                             : "FAIL emigration from source zone to destination voice")
                      << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--elements-check"))
        {
            using guerrero::RationalBeatTime;
            using guerrero::generator::GeneratorParam;
            const guerrero::generator::SpectraToPitchGenerator spectra;
            int presetCount = 0;
            int measuredCount = 0;
            int expandedCount = 0, expandedLines = 0, wideCount = 0, wideLines = 0, completeLines = 0;
            bool catalogOk = checkSpectrumDynamics() && checkSpectrumTranspose() && checkCompleteSpectrum();
            for (const auto& element : guerrero::generator::elementSpectra)
            {
                const guerrero::generator::GeneratorParams params {
                    {"element", GeneratorParam::makeText (element.symbol)}};
                const auto result = spectra.generate (params, 0);
                const bool hasPreset = *element.wavelengthsNm != '\0';
                presetCount += hasPreset ? 1 : 0;
                std::string error;
                const auto source = spectra.resolveLines (params, error);
                auto fullParams = params;
                fullParams["expandedSpectrum"] = GeneratorParam::makeBoolean (true);
                fullParams["eliminateRepeated"] = GeneratorParam::makeBoolean (false);
                std::string fullError;
                const auto fullLines = spectra.resolveLines (fullParams, fullError);
                const auto fullReading = spectra.generate (fullParams, 0);
                fullParams["wideSpectrum"] = GeneratorParam::makeBoolean (true);
                const auto broad = spectra.resolveLines (fullParams, fullError);
                const auto broadReading = spectra.generate (fullParams, 0);
                fullParams["completeSpectrum"] = GeneratorParam::makeBoolean (true);
                const auto complete = spectra.resolveLines (fullParams, fullError);
                const auto allReading = spectra.generate (fullParams, 0);
                completeLines += (int) complete.size();
                catalogOk = catalogOk && complete.empty() == broad.empty() && complete.size() <= 256
                    && allReading.success == ! complete.empty() && allReading.material.events.size() == complete.size()
                    && complete.size() >= broad.size()
                    && std::equal (broad.begin(), broad.end(), complete.begin(),
                                   [] (const auto& a, const auto& b) { return a.wavelengthNm == b.wavelengthNm
                                       && a.relativeIntensity == b.relativeIntensity && a.sourcePeak == b.sourcePeak; });
                wideCount += ! broad.empty();
                wideLines += (int) broad.size();
                catalogOk = catalogOk && broad.size() <= 64 && broadReading.success == ! broad.empty()
                    && broadReading.material.events.size() == broad.size();
                expandedCount += ! fullLines.empty();
                expandedLines += (int) fullLines.size();
                catalogOk = catalogOk && fullLines.size() <= 64
                    && fullReading.success == ! fullLines.empty()
                    && fullReading.material.events.size() == fullLines.size()
                    && std::is_sorted (fullLines.begin(), fullLines.end(),
                        [] (const auto& a, const auto& b) { return a.relativeIntensity > b.relativeIntensity; });
                measuredCount += (int) std::count_if (source.begin(), source.end(),
                    [] (const auto& line) { return line.relativeIntensity > 0; });
                catalogOk = catalogOk && result.success == hasPreset
                            && (hasPreset ? (! result.material.events.empty() && ! source.empty() && error.empty())
                                          : (source.empty() && ! error.empty()));
            }
            std::string lineError;
            const auto hydrogenSource = spectra.resolveLines ({}, lineError);
            const auto customSource = spectra.resolveLines ({
                {"wavelengths", GeneratorParam::makeText ("656.3;400")}}, lineError);
            catalogOk = catalogOk && expandedCount == 99 && expandedLines == 4514
                        && wideCount == 99 && wideLines == 4565 && completeLines == 6936
                        && measuredCount == 749 && hydrogenSource.size() == 4
                        && hydrogenSource.front().relativeIntensity == 180
                        && customSource.size() == 2 && customSource.front().relativeIntensity == 0
                        && std::abs (customSource.back().frequencyHz() / 1.0e12 - 749.481145) < 0.0001
                        && lineError.empty();
            auto panel = std::make_unique<GeneratorLabPanel>();
            guerrero::Composition score;
            panel->setComposition (&score);
            panel->selectGenerator ("spectra-to-pitch");
            const auto hydrogen = panel->previewHashForTest();
            bool expandedOk = panel->setParameterBoolean ("expandedSpectrum", true)
                && panel->setParameterBoolean ("eliminateRepeated", false)
                && panel->previewEvents() && panel->previewEvents()->size() == 19
                && panel->setParameterBoolean ("wideSpectrum", true)
                && panel->previewEvents() && panel->previewEvents()->size() == 30
                && panel->setParameterBoolean ("wideSpectrum", false)
                && panel->setParameterBoolean ("completeSpectrum", true)
                && panel->previewEvents() && panel->previewEvents()->size() == 30;
            if (auto* open = findLabButton (*panel, "Spectrum..."))
                open->onClick();
            auto* fullChart = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
            if (fullChart != nullptr)
            {
                auto& chart = *fullChart->getContentComponent();
                juce::Slider* minimum = nullptr;
                juce::ComboBox *lines = nullptr, *second = nullptr, *axis = nullptr, *colour = nullptr;
                juce::Component* spectralTable = nullptr;
                for (auto* child : chart.getChildren())
                {
                    if (child->getTitle() == "Spectral line values") spectralTable = child;
                    if (child->getTitle() == "Chart minimum intensity") minimum = dynamic_cast<juce::Slider*> (child);
                    if (child->getTitle() == "First interval line") lines = dynamic_cast<juce::ComboBox*> (child);
                    if (child->getTitle() == "Second interval line") second = dynamic_cast<juce::ComboBox*> (child);
                    if (child->getTitle() == "Spectrum view") axis = dynamic_cast<juce::ComboBox*> (child);
                    if (child->getTitle() == "Spectrum colour") colour = dynamic_cast<juce::ComboBox*> (child);
                }
                expandedOk = expandedOk && minimum && minimum->isEnabled() && lines && lines->getNumItems() == 30;
                bool overlapOk = false;
                if (expandedOk && axis && colour && second && spectralTable)
                {
                    colour->setSelectedId (2, juce::sendNotificationSync);
                    const auto originalSize = chart.getLocalBounds();
                    const auto originalHash = panel->previewHashForTest();
                    for (int mode : {5, 6})
                    {
                        axis->setSelectedId (mode, juce::sendNotificationSync);
                        // Vertical plots begin 6 px inside the table and finish 10 px above its bottom.
                        const int top = spectralTable->getY() + 6;
                        chart.setSize (originalSize.getWidth(), chart.getHeight() + 279 + 16 - spectralTable->getHeight());
                        const auto linear = chart.createComponentSnapshot (chart.getLocalBounds());
                        const auto rows = mode == 6 ? std::array<int, 5> {80, 48, 30, 26, 17}
                                                    : std::array<int, 5> {264, 159, 99, 87, 56};
                        for (const int offset : rows)
                        {
                            const int y = top + 278 - offset;
                            if (linear.getPixelAt (90, y) != juce::Colours::white
                                || linear.getPixelAt (155, y) != juce::Colours::white)
                            {
                                std::cout << "FAIL linear spectrum " << mode << " at " << offset
                                          << " table height " << spectralTable->getHeight() << " ink "
                                          << linear.getPixelAt (90, y).toDisplayString (false) << '\n';
                                expandedOk = false;
                            }
                        }
                        expandedOk = expandedOk && panel->previewHashForTest() == originalHash && lines->getNumItems() == 30;
                    }
                    chart.setSize (originalSize.getWidth(), originalSize.getHeight());
                    axis->setSelectedId (3, juce::sendNotificationSync);
                    const auto snapshot = chart.createComponentSnapshot (chart.getLocalBounds());
                    for (int y = axis->getBottom() + 28; y < chart.getHeight() - 210; ++y)
                    {
                        if (snapshot.getPixelAt (90, y) != juce::Colour (0xfff90000)
                            || snapshot.getPixelAt (155, y) != juce::Colour (0xff008dff))
                            continue;
                        for (const float x : {90.0f, 155.0f})
                        {
                            const juce::Point<float> point {x, (float) y};
                            const auto now = juce::Time::getCurrentTime();
                            chart.mouseDown ({juce::Desktop::getInstance().getMainMouseSource(), point,
                                juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &chart, &chart, now, point, now, 1, false});
                        }
                        overlapOk = lines->getText().startsWith ("121.566824") && second->getText().startsWith ("121.567364");
                        break;
                    }
                    axis->setSelectedId (4, juce::sendNotificationSync);
                    const auto intensity = chart.createComponentSnapshot (chart.getLocalBounds());
                    int peakY = -1, halfY = -1;
                    for (int y = axis->getBottom() + 28; y < chart.getHeight() - 210; ++y)
                    {
                        if (intensity.getPixelAt (90, y) == juce::Colour (0xfff90000)) peakY = y;
                        if (intensity.getPixelAt (90, y) == juce::Colour (0xff008dff)) halfY = y;
                    }
                    if (! overlapOk || peakY < 0 || halfY <= peakY + 40)
                        std::cout << "Hydrogen lines " << lines->getText() << " / " << second->getText()
                                  << " peak and half rows " << peakY << " " << halfY << '\n';
                    overlapOk = overlapOk && peakY >= 0 && halfY > peakY + 40 && lines->getNumItems() == 30;
                    minimum->setValue (75, juce::sendNotificationSync);
                    overlapOk = overlapOk && lines->getNumItems() == 1 && second->getSelectedId() == 0
                        && chart.createComponentSnapshot (chart.getLocalBounds()).getPixelAt (90, peakY) == juce::Colour (0xfff90000);
                    minimum->setValue (0, juce::sendNotificationSync);
                }
                if (! overlapOk)
                    std::cout << "FAIL hydrogen overlapping wavelengths or intensity view\n";
                expandedOk = expandedOk && overlapOk;
                if (auto* change = findLabButton (chart, "Element: Hydrogen"))
                    change->onClick();
                if (auto* neonPicker = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
                    neonPicker && neonPicker != fullChart)
                {
                    if (auto* ne = findLabButton (*neonPicker->getContentComponent(), "Ne"))
                        ne->onClick();
                    else
                        neonPicker->exitModalState (0);
                }
                expandedOk = expandedOk && lines->getNumItems() == 243;
                if (auto* change = findLabButton (chart, "Element: Neon"))
                    change->onClick();
                auto* picker = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
                if (picker && picker != fullChart)
                {
                    auto* fr = findLabButton (*picker->getContentComponent(), "Fr");
                    if (fr && fr->isEnabled())
                        fr->onClick();
                    else
                        picker->exitModalState (0);
                }
                expandedOk = expandedOk && lines->getNumItems() == 4 && ! minimum->isEnabled()
                    && lines->getItemText (0) == "422.5655 nm"
                    && findLabButton (chart, "Element: Francium") != nullptr;
                fullChart->exitModalState (0);
            }
            else
                expandedOk = false;
            expandedOk = panel->setParameterBoolean ("completeSpectrum", false)
                && panel->previewEvents() && panel->previewEvents()->size() == 19 && expandedOk;
            panel->setParameterBoolean ("eliminateRepeated", true);
            panel->setParameterBoolean ("expandedSpectrum", false);
            if (! expandedOk || panel->previewHashForTest() != hydrogen)
            {
                std::cout << "FAIL expanded NIST chart, element switching or compact replay\n";
                catalogOk = false;
            }
            guerrero::Composition heard;
            guerrero::OfflineRenderTimbre heardTimbre = guerrero::OfflineRenderTimbre::Sine;
            std::vector<float> auditionSamples;
            bool renderedAudition = false;
            int stops = 0;
            bool heardRepeat = false;
            panel->onAuditionRequested = [&] (const guerrero::Composition& audition,
                                               guerrero::OfflineRenderTimbre timbre, bool repeat)
            {
                heard = audition;
                heardTimbre = timbre;
                heardRepeat = repeat;
                guerrero::OfflineRenderOptions options;
                options.timbre = timbre;
                auto rendered = guerrero::renderComposition (audition, options);
                renderedAudition = rendered.success && std::any_of (rendered.samples.begin(), rendered.samples.end(),
                    [] (float sample) { return std::abs (sample) > 1e-5f; });
                auditionSamples = std::move (rendered.samples);
                return renderedAudition ? juce::String() : juce::String ("Could not render audition.");
            };
            panel->onAuditionStopped = [&] { ++stops; };
            bool chartOk = false;
            for (auto* child : panel->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Spectrum...")
                    button->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                juce::TextEditor* table = nullptr;
                juce::Slider* filter = nullptr;
                juce::Slider* auditionFilter = nullptr;
                juce::TextButton* listen = nullptr;
                juce::TextButton* stop = nullptr;
                juce::TextButton* unfiltered = nullptr;
                juce::ToggleButton* softest = nullptr;
                juce::ToggleButton* loudest = nullptr;
                juce::ComboBox* timbre = nullptr;
                juce::ComboBox* firstLine = nullptr;
                juce::ComboBox* secondLine = nullptr;
                juce::ComboBox* selectedAuditionLine = nullptr;
                juce::ComboBox* auditionLimit = nullptr;
                juce::ComboBox* spectrumView = nullptr;
                juce::ComboBox* spectrumColour = nullptr;
                juce::Label* interval = nullptr;
                compositionlab::ui::LabNumberField* contractor = nullptr;
                for (auto* child : dialog->getContentComponent()->getChildren())
                {
                    if (auto* editor = dynamic_cast<juce::TextEditor*> (child))
                        table = editor;
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "Pitch contractor")
                        contractor = field;
                    if (auto* slider = dynamic_cast<juce::Slider*> (child))
                    {
                        if (slider->getTitle() == "Chart minimum intensity") filter = slider;
                        if (slider->getTitle() == "Audition minimum intensity") auditionFilter = slider;
                    }
                    if (auto* button = dynamic_cast<juce::TextButton*> (child))
                    {
                        if (button->getButtonText() == "Listen to") listen = button;
                        if (button->getButtonText() == "Stop") stop = button;
                        if (button->getButtonText() == "Unfiltered") unfiltered = button;
                    }
                    if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child))
                    {
                        if (toggle->getButtonText() == "ppp") softest = toggle;
                        if (toggle->getButtonText() == "fff") loudest = toggle;
                    }
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                    {
                        if (box->getTitle() == "Audition sound") timbre = box;
                        if (box->getTitle() == "First interval line") firstLine = box;
                        if (box->getTitle() == "Second interval line") secondLine = box;
                        if (box->getTitle() == "Audition line") selectedAuditionLine = box;
                        if (box->getTitle() == "Audition line limit") auditionLimit = box;
                        if (box->getTitle() == "Spectrum view") spectrumView = box;
                        if (box->getTitle() == "Spectrum colour") spectrumColour = box;
                    }
                    if (auto* label = dynamic_cast<juce::Label*> (child);
                        label != nullptr && label->getTitle() == "Spectral interval")
                        interval = label;
                }
                if (table != nullptr && filter != nullptr && auditionFilter != nullptr
                    && auditionLimit != nullptr && selectedAuditionLine != nullptr
                    && listen != nullptr && stop != nullptr
                    && unfiltered != nullptr && softest != nullptr && loudest != nullptr && timbre != nullptr
                    && firstLine != nullptr && secondLine != nullptr && interval != nullptr && contractor != nullptr
                    && spectrumView != nullptr && spectrumColour != nullptr)
                {
                    const auto full = table->getText();
                    auto& display = *dialog->getContentComponent();
                    const auto chartArea = juce::Rectangle<int> (32, spectrumView->getBottom() + 10,
                                                                 display.getWidth() - 64, 98);
                    const auto wavelength = display.createComponentSnapshot (chartArea);
                    spectrumView->setSelectedId (2, juce::sendNotificationSync);
                    const auto mapped = display.createComponentSnapshot (chartArea);
                    spectrumColour->setSelectedId (2, juce::sendNotificationSync);
                    const auto bandsImage = display.createComponentSnapshot (chartArea);
                    const auto different = [] (const juce::Image& a, const juce::Image& b)
                    {
                        for (int y = 0; y < a.getHeight(); ++y)
                            for (int x = 0; x < a.getWidth(); ++x)
                                if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                                    return true;
                        return false;
                    };
                    const bool viewsOk = different (wavelength, mapped) && different (mapped, bandsImage)
                        && table->getText() == full && panel->previewHashForTest() == hydrogen;
                    const auto swatches = display.createComponentSnapshot (display.getLocalBounds());
                    const std::array<juce::uint32, 7> expectedBands {
                        0xffffffff, 0xffdee43c, 0xff00ff00, 0xff008dff, 0xff0400ff, 0xffe828e7, 0xfff90000};
                    bool swatchesOk = true;
                    for (int i = 0; i < (int) expectedBands.size(); ++i)
                        swatchesOk &= swatches.getPixelAt (softest->getX() + i * softest->getWidth() + 25,
                                                          softest->getBottom() - 2) == juce::Colour (expectedBands[(size_t) i]);
                    spectrumView->setSelectedId (3, juce::sendNotificationSync);
                    const auto stacked = display.createComponentSnapshot (display.getLocalBounds());
                    int redY = -1, whiteY = -1;
                    for (int y = table->getY(); y < table->getBottom(); ++y)
                    {
                        const auto ink = stacked.getPixelAt (85, y);
                        if (ink != stacked.getPixelAt (155, y))
                            continue;
                        if (ink == juce::Colour (expectedBands.front())) whiteY = y;
                        if (ink == juce::Colour (expectedBands.back())) redY = y;
                    }
                    if (redY >= 0 && whiteY > redY)
                        for (const int y : {whiteY, redY})
                        {
                            const juce::Point<float> point {120.0f, (float) y};
                            const auto now = juce::Time::getCurrentTime();
                            display.mouseDown ({juce::Desktop::getInstance().getMainMouseSource(), point,
                                juce::ModifierKeys::leftButtonModifier, 1, 0, 0, 0, 0, &display, &display, now, point, now, 1, false});
                        }
                    const bool verticalOk = firstLine->getSelectedId() == 1 && secondLine->getSelectedId() == 4
                        && table->getText() == full && panel->previewHashForTest() == hydrogen;
                    if (! verticalOk || ! swatchesOk)
                        std::cout << "FAIL vertical spectrum or band colours " << whiteY << " " << redY << '\n';
                    firstLine->setSelectedId (0, juce::sendNotificationSync);
                    secondLine->setSelectedId (0, juce::sendNotificationSync);
                    spectrumView->setSelectedId (1, juce::sendNotificationSync);
                    const auto clickWavelength = [&] (double wavelengthNm)
                    {
                        const auto x = chartArea.getX() + (float) (chartArea.getWidth() * std::log (wavelengthNm / 100.0) / std::log (20.0));
                        const juce::Point<float> point {x, (float) chartArea.getCentreY()};
                        const auto now = juce::Time::getCurrentTime();
                        const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                        display.mouseDown ({mouse, point, juce::ModifierKeys::leftButtonModifier,
                            1, 0, 0, 0, 0, &display, &display, now, point, now, 1, false});
                    };
                    clickWavelength (410.2);
                    clickWavelength (656.3);
                    const bool pickedInterval = firstLine->getSelectedId() == 1 && secondLine->getSelectedId() == 4;
                    const auto measured = interval->getText();
                    spectrumView->setSelectedId (2, juce::sendNotificationSync);
                    filter->setValue (100, juce::sendNotificationSync);
                    const auto strongest = table->getText();
                    chartOk = viewsOk && verticalOk && swatchesOk && pickedInterval
                              && filter->isEnabled() && auditionFilter->isEnabled()
                              && full.contains ("410.2000000") && ! strongest.contains ("410.2000000")
                              && measured.contains ("1.59995:1") && measured.contains ("813.63 cents")
                              && secondLine->getSelectedId() == 4 && firstLine->getSelectedId() == 0
                              && interval->getText().contains ("Select two lines")
                              && strongest.contains ("656.3000000") && panel->previewHashForTest() == hydrogen;
                    listen->onClick();
                    const auto expected = spectra.generate ({
                        {"wavelengths", GeneratorParam::makeText ("656.3")}}, 0);
                    chartOk = chartOk && renderedAudition && score.events.empty()
                              && heard.events.size() == 1 && expected.success
                              && heard.events.front().pitch == expected.material.events.front().pitch
                              && heard.events.front().startTime == RationalBeatTime (0, 1)
                              && heard.events.front().duration == RationalBeatTime (4, 1)
                              && panel->previewHashForTest() == hydrogen && stop->isEnabled();
                    softest->setToggleState (true, juce::sendNotificationSync);
                    chartOk = chartOk && stops == 1 && ! listen->isEnabled()
                              && table->getText().contains ("No lines match");
                    unfiltered->onClick();
                    chartOk = chartOk && ! unfiltered->isEnabled() && filter->getValue() == 0
                              && ! softest->getToggleState() && table->getText() == full;
                    softest->setToggleState (true, juce::sendNotificationSync);
                    chartOk = chartOk && table->getText().contains ("410.2000000")
                              && ! table->getText().contains ("656.3000000");
                    loudest->setToggleState (true, juce::sendNotificationSync);
                    if (listen->isEnabled())
                        listen->onClick();
                    chartOk = chartOk && heard.events.size() == 2 && renderedAudition
                              && table->getText().contains ("656.3000000")
                              && ! table->getText().contains ("434.0000000")
                              && score.events.empty() && panel->previewHashForTest() == hydrogen;
                    const auto sineSamples = auditionSamples;
                    stop->onClick();
                    chartOk = chartOk && stops == 2;
                    timbre->setSelectedId (2, juce::sendNotificationSync);
                    listen->onClick();
                    const auto pianoSamples = auditionSamples;
                    chartOk = chartOk && heardTimbre == guerrero::OfflineRenderTimbre::Piano
                              && renderedAudition && pianoSamples.size() == sineSamples.size()
                              && pianoSamples != sineSamples;
                    timbre->setSelectedId (3, juce::sendNotificationSync);
                    chartOk = chartOk && stops == 3 && ! stop->isEnabled();
                    listen->onClick();
                    chartOk = chartOk && heardTimbre == guerrero::OfflineRenderTimbre::Bands
                              && renderedAudition && auditionSamples.size() == sineSamples.size()
                              && auditionSamples != sineSamples && auditionSamples != pianoSamples;
                    stop->onClick();
                    unfiltered->onClick();
                    auditionFilter->setValue (100, juce::sendNotificationSync);
                    listen->onClick();
                    const bool independentFilter = heard.events.size() == 1 && table->getText() == full
                        && filter->getValue() == 0 && panel->previewHashForTest() == hydrogen;
                    if (! independentFilter)
                        std::cout << "FAIL Elements audition filter changed the chart or auditioned "
                                  << heard.events.size() << " events\n";
                    chartOk = chartOk && independentFilter;
                    auditionFilter->setValue (0, juce::sendNotificationSync);
                    chartOk = chartOk && ! stop->isEnabled() && table->getText() == full;
                    auditionLimit->setSelectedItemIndex (2, juce::sendNotificationSync);
                    listen->onClick();
                    bool limitOk = auditionLimit->getWidth() > 0 && heard.events.size() == 2
                        && selectedAuditionLine->getNumItems() == 2
                        && selectedAuditionLine->getItemText (0) == "486.1 nm"
                        && selectedAuditionLine->getItemText (1) == "656.3 nm"
                        && table->getText() == full && score.events.empty();
                    auditionLimit->setSelectedItemIndex (1, juce::sendNotificationSync);
                    limitOk = limitOk && ! stop->isEnabled() && selectedAuditionLine->getNumItems() == 1
                        && selectedAuditionLine->getText() == "656.3 nm";
                    auditionLimit->setSelectedItemIndex (0, juce::sendNotificationSync);
                    if (! limitOk)
                        std::cout << "FAIL Elements strongest-line audition count, order or isolation\n";
                    chartOk = chartOk && limitOk;
                    contractor->setValue (0, true);
                    listen->onClick();
                    chartOk = chartOk && table->getText().contains ("Pitch (q.t.)")
                        && table->getText() != full && heard.events.size() == 1
                        && heard.events.front().pitch->value == 66 && score.events.empty()
                        && panel->previewHashForTest() == hydrogen;

                    auto& chart = *dialog->getContentComponent();
                    auto* repeat = findLabButton (chart, "Repeat");
                    if (repeat != nullptr)
                    {
                        chartOk = chartOk && ! heardRepeat && ! repeat->getToggleState();
                        repeat->setToggleState (true, juce::sendNotificationSync);
                        listen->onClick();
                        chartOk = chartOk && heardRepeat && stop->isEnabled();
                        repeat->setToggleState (false, juce::sendNotificationSync);
                        chartOk = chartOk && ! stop->isEnabled();
                    }
                    else
                        chartOk = false;
                    auto* listenToLine = findLabButton (chart, "Listen to line");
                    auto* previous = findLabButton (chart, "Previous line");
                    auto* next = findLabButton (chart, "Next line");
                    bool stepOk = selectedAuditionLine != nullptr && listenToLine != nullptr
                        && previous != nullptr && next != nullptr;
                    if (stepOk)
                    {
                        stepOk = selectedAuditionLine->getNumItems() == 1
                            && selectedAuditionLine->getText() == "410.2 nm"
                            && ! previous->isEnabled() && ! next->isEnabled();
                        // With all pitches contracted to one, ranking first retains
                        // the shorter of the two strongest lines, not the first of all four.
                        auditionLimit->setSelectedItemIndex (2, juce::sendNotificationSync);
                        stepOk = stepOk && selectedAuditionLine->getNumItems() == 1
                            && selectedAuditionLine->getText() == "486.1 nm";
                        auditionLimit->setSelectedItemIndex (0, juce::sendNotificationSync);
                        auto* unique = findLabButton (chart, "Unique pitches in audition");
                        if (unique != nullptr)
                        {
                            unique->setToggleState (false, juce::sendNotificationSync);
                            stepOk = stepOk && selectedAuditionLine->getNumItems() == 4 && next->isEnabled();
                            unique->setToggleState (true, juce::sendNotificationSync);
                            stepOk = stepOk && selectedAuditionLine->getNumItems() == 1 && ! next->isEnabled();
                        }
                        else
                            stepOk = false;
                        contractor->setValue (1, true);
                        selectedAuditionLine->setSelectedItemIndex (0, juce::sendNotificationSync);
                        listenToLine->onClick();
                        const auto firstNote = spectra.generate ({
                            {"wavelengths", GeneratorParam::makeText ("410.2")}}, 0);
                        stepOk = stepOk && ! previous->isEnabled() && next->isEnabled() && firstNote.success
                            && heard.events.size() == 1 && heard.events.front().pitch == firstNote.material.events.front().pitch;
                        next->onClick();
                        const auto secondNote = spectra.generate ({
                            {"wavelengths", GeneratorParam::makeText ("434")}}, 0);
                        stepOk = stepOk && selectedAuditionLine->getSelectedItemIndex() == 1 && secondNote.success
                            && heard.events.size() == 1 && heard.events.front().pitch == secondNote.material.events.front().pitch;
                        auditionFilter->setValue (100, juce::sendNotificationSync);
                        stepOk = stepOk && ! stop->isEnabled() && selectedAuditionLine->getNumItems() == 1
                            && selectedAuditionLine->getText() == "656.3 nm"
                            && ! previous->isEnabled() && ! next->isEnabled() && table->getText() == full;
                        listenToLine->onClick();
                        stepOk = stepOk && heard.events.size() == 1
                            && heard.events.front().pitch == expected.material.events.front().pitch
                            && score.events.empty() && panel->previewHashForTest() == hydrogen;
                    }
                    if (! stepOk)
                        std::cout << "FAIL Elements stepped line audition\n";
                    chartOk = chartOk && stepOk;

                    auditionLimit->setSelectedItemIndex (1, juce::sendNotificationSync);
                    auto* changeElement = findLabButton (chart, "Element: Hydrogen");
                    if (changeElement != nullptr)
                        changeElement->onClick();
                    auto* spectraPicker = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
                    bool switchOk = changeElement != nullptr && spectraPicker != nullptr && spectraPicker != dialog;
                    if (switchOk)
                    {
                        auto& picker = *spectraPicker->getContentComponent();
                        auto* copper = findLabButton (picker, "Cu");
                        auto* missing = findLabButton (picker, "Og");
                        switchOk = copper != nullptr && copper->isEnabled()
                            && missing != nullptr && ! missing->isEnabled();
                        if (switchOk)
                            copper->onClick();
                        else
                            spectraPicker->exitModalState (0);
                    }
                    switchOk = switchOk && auditionLimit->getSelectedItemIndex() == 0
                        && findLabButton (chart, "Element: Copper") != nullptr
                        && filter->isEnabled() && auditionFilter->isEnabled()
                        && table->getText().contains ("324.7540000") && ! table->getText().contains ("656.3000000")
                        && selectedAuditionLine != nullptr && selectedAuditionLine->getText() == "324.754 nm"
                        && auditionFilter->getValue() == 100 && ! stop->isEnabled()
                        && panel->previewHashForTest() == hydrogen && score.events.empty();
                    if (! switchOk)
                        std::cout << "FAIL switching the Spectrum chart's element preset, current line: "
                                  << (selectedAuditionLine != nullptr ? selectedAuditionLine->getText() : "missing") << '\n';
                    chartOk = chartOk && switchOk;
                }
                dialog->exitModalState (0);
            }
            bool pickerOk = false;
            if (auto* openPicker = findLabButton (*panel, "Periodic table..."))
                openPicker->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& picker = *dialog->getContentComponent();
                auto* hydrogenTile = findLabButton (picker, "H");
                auto* copperTile = findLabButton (picker, "Cu");
                auto* ironTile = findLabButton (picker, "Fe");
                auto* missingTile = findLabButton (picker, "Og");
                if (hydrogenTile != nullptr && copperTile != nullptr && ironTile != nullptr && missingTile != nullptr)
                {
                    const auto showsStrongLine = [] (juce::Button& tile)
                    {
                        const auto image = tile.createComponentSnapshot (tile.getLocalBounds());
                        const auto offset = std::log (656.3 / 100.0) / std::log (20.0);
                        const auto x = (int) (3 + offset * (image.getWidth() - 7));
                        for (int column : {x, x + 1})
                        {
                            const auto pixel = image.getPixelAt (column, 24);
                            if (pixel.getRed() > 100 && pixel.getRed() > pixel.getGreen())
                                return true;
                        }
                        return false;
                    };
                    const auto familyAccent = [] (juce::Button& tile)
                    {
                        return tile.createComponentSnapshot (tile.getLocalBounds()).getPixelAt (1, 9);
                    };
                    bool copperLabelMatches = false;
                    for (auto* child : picker.getChildren())
                        if (auto* label = dynamic_cast<juce::Label*> (child))
                            if (label->getText() == "Transition metal")
                                copperLabelMatches = label->isVisible()
                                    && picker.getLocalBounds().contains (label->getBounds())
                                    && label->findColour (juce::Label::textColourId) == familyAccent (*copperTile);
                    pickerOk = showsStrongLine (*hydrogenTile) && ! showsStrongLine (*missingTile)
                        && copperLabelMatches
                        && hydrogenTile->getTooltip().contains ("1 Hydrogen   1.0080   Gas")
                        && copperTile->getTooltip().contains ("29 Copper   63.55   Solid")
                        && missingTile->getTooltip().contains ("118 Oganesson   295.216   Predicted gas")
                        && hydrogenTile->getTitle() == "1 Hydrogen, Other nonmetal"
                        && copperTile->getTitle() == "29 Copper, Transition metal"
                        && missingTile->getTitle() == "118 Oganesson, Noble gas"
                        && familyAccent (*copperTile) == familyAccent (*ironTile)
                        && familyAccent (*copperTile) != familyAccent (*hydrogenTile)
                        && panel->previewHashForTest() == hydrogen;
                    auto* mercuryTile = findLabButton (picker, "Hg");
                    const auto factsArea = juce::Rectangle<int> (picker.getWidth() / 6, 36, picker.getWidth() / 3, 70);
                    const auto originalFacts = picker.createComponentSnapshot (factsArea);
                    if (mercuryTile != nullptr)
                        static_cast<juce::Component*> (mercuryTile)->focusGained (juce::Component::focusChangedByTabKey);
                    const auto changedFacts = picker.createComponentSnapshot (factsArea);
                    bool updated = false;
                    for (int y = 0; y < originalFacts.getHeight(); ++y)
                        for (int x = 0; x < originalFacts.getWidth(); ++x)
                            updated |= originalFacts.getPixelAt (x, y) != changedFacts.getPixelAt (x, y);
                    pickerOk = pickerOk && updated && mercuryTile && mercuryTile->getTooltip().contains ("200.59   Liquid")
                        && panel->previewHashForTest() == hydrogen;
                    static_cast<juce::Component*> (hydrogenTile)->focusGained (juce::Component::focusChangedByTabKey);
                    auto* compare = findLabButton (picker, "Compare spectra");
                    if (compare != nullptr)
                    {
                        compare->setToggleState (true, juce::sendNotificationSync);
                        for (const int width : {400, 710})
                        {
                            picker.setSize (width, 468);
                            const auto image = hydrogenTile->createComponentSnapshot (hydrogenTile->getLocalBounds());
                            const auto offset = std::log (656.3 / 100.0) / std::log (20.0);
                            const int y = image.getHeight() - 28 - juce::roundToInt (offset * (image.getHeight() - 29));
                            const auto red = juce::Colour (0xfff90000);
                            const auto stack = picker.createComponentSnapshot (picker.getLocalBounds());
                            const int previewY = picker.getHeight() - 61 - juce::roundToInt (offset * (picker.getHeight() - 121));
                            pickerOk = pickerOk && image.getPixelAt (2, y) == red
                                && image.getPixelAt (image.getWidth() - 3, y) == red
                                && stack.getPixelAt (width - 32, previewY) == red
                                && picker.getLocalBounds().contains (missingTile->getBounds())
                                && (copperTile->getY() == hydrogenTile->getY()) == (width == 710)
                                && panel->previewHashForTest() == hydrogen;
                        }
                        compare->setToggleState (false, juce::sendNotificationSync);
                        pickerOk = pickerOk && showsStrongLine (*hydrogenTile);
                        compare->setToggleState (true, juce::sendNotificationSync);
                    }
                    else
                        pickerOk = false;
                    copperTile->onClick();
                }
                else
                    dialog->exitModalState (0);
            }
            if (! pickerOk)
                std::cout << "FAIL Elements periodic spectrum comparison\n";
            bool ok = catalogOk && presetCount == 98 && chartOk && pickerOk
                      && panel->previewEvents() != nullptr
                      && panel->previewHashForTest() != hydrogen;
            if (! catalogOk || ! chartOk)
                std::cout << "FAIL Elements catalog or spectrum chart controls\n";
            const auto* horizontal = panel->previewEvents();
            const auto lines = horizontal == nullptr ? 0u : horizontal->size();
            ok = ok && lines >= 2 && horizontal->front().startTime < horizontal->back().startTime
                 && panel->setParameterChoice ("readingMode", "chord-voice");
            const auto* chord = panel->previewEvents();
            ok = ok && chord != nullptr && chord->size() == 1
                 && chord->front().startTime == RationalBeatTime (0, 1)
                 && chord->front().duration == RationalBeatTime (4, 1)
                 && chord->front().chord.size() == lines - 1
                 && panel->setParameterChoice ("readingMode", "chord-voices")
                 && panel->setParameterNumber ("voice", 3);
            const auto* voices = panel->previewEvents();
            ok = ok && voices != nullptr && voices->size() == lines
                 && voices->front().voiceId == 3 && voices->back().voiceId == lines + 2
                 && std::all_of (voices->begin(), voices->end(), [] (const auto& event)
                                { return event.startTime == RationalBeatTime (0, 1)
                                      && event.duration == RationalBeatTime (4, 1); });
            ok = ok && panel->setParameterNumber ("voice", 128)
                 && panel->statusTextForTest().contains ("exceed voice 128")
                 && panel->setParameterNumber ("voice", 1)
                 && panel->pickElementForTest (118)
                 && panel->statusTextForTest().contains ("has no preset")
                 && panel->setParameterText ("wavelengths", "600:80, 600:100, 500:80, 600:10")
                 && panel->setParameterChoice ("readingMode", "chord-voice")
                 && panel->setParameterBoolean ("eliminateRepeated", false);
            const auto* duplicates = panel->previewEvents();
            ok = ok && duplicates != nullptr && duplicates->size() == 3;
            int matches = 0;
            panel->onDocumentChanged = [&matches] (const juce::String&) { ++matches; };
            for (auto* child : panel->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Spectrum...")
                    button->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                juce::ComboBox* chartLimit = nullptr;
                juce::ComboBox* interval = nullptr;
                juce::ToggleButton* uniqueSend = nullptr;
                juce::ToggleButton* uniqueAudition = nullptr;
                juce::TextButton* listen = nullptr;
                juce::TextButton* send = nullptr;
                for (auto* child : dialog->getContentComponent()->getChildren())
                {
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                    {
                        if (box->getTitle() == "Chart line limit") chartLimit = box;
                        if (box->getTitle() == "First interval line") interval = box;
                    }
                    if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child))
                    {
                        if (toggle->getButtonText() == "Unique pitches on send") uniqueSend = toggle;
                        if (toggle->getButtonText() == "Unique pitches in audition") uniqueAudition = toggle;
                    }
                    if (auto* button = dynamic_cast<juce::TextButton*> (child))
                    {
                        if (button->getButtonText() == "Listen to") listen = button;
                        if (button->getName() == "spectrum-send-chord-voice") send = button;
                    }
                }
                if (uniqueSend && uniqueAudition && listen && send && chartLimit && interval)
                {
                    chartLimit->setSelectedItemIndex (2, juce::sendNotificationSync);
                    ok = ok && chartLimit->isEnabled() && interval->getNumItems() == 2
                        && interval->getItemId (0) == 1 && interval->getItemId (1) == 3;
                    chartLimit->setSelectedItemIndex (3, juce::sendNotificationSync);
                    ok = ok && interval->getNumItems() == 3 && interval->getItemId (2) == 3;
                    ok = ok && ! uniqueSend->getToggleState() && ! uniqueAudition->getToggleState();
                    uniqueAudition->setToggleState (true, juce::sendNotificationSync);
                    listen->onClick();
                    const bool independentRepeats = heard.events.size() == 1 && heard.events.front().chord.size() == 1
                        && ! uniqueSend->getToggleState() && score.events.empty();
                    if (! independentRepeats)
                        std::cout << "FAIL Elements audition did not isolate its duplicate setting\n";
                    ok = ok && independentRepeats;
                    send->onClick();
                }
                else
                {
                    ok = false;
                    std::cout << "FAIL Elements duplicate controls missing from " << dialog->getName()
                              << " (send toggle " << (uniqueSend != nullptr) << ", audition toggle "
                              << (uniqueAudition != nullptr) << ", Listen " << (listen != nullptr)
                              << ", Send " << (send != nullptr) << ")\n";
                }
                dialog->exitModalState (0);
            }
            else
            {
                ok = false;
                std::cout << "FAIL Elements custom spectrum dialog did not open: " << panel->statusTextForTest() << '\n';
            }
            const auto saved = guerrero::saveComposition (score);
            const auto loaded = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            if (matches != 1 || ! loaded.success || loaded.composition.events.size() != 2)
                std::cout << "FAIL Elements duplicate transfer: " << matches << " edits, "
                          << loaded.composition.events.size() << " events\n";
            ok = ok && matches == 1 && loaded.success && loaded.composition.events.size() == 2
                 && 2 + loaded.composition.events[0].chord.size()
                      + loaded.composition.events[1].chord.size() == 3;
            std::cout << (ok ? "Elements: spectral intervals, intensity bands, periodic selections, three readings and reload"
                             : "FAIL Elements picker or spectrum readings") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--elements-transfer-check"))
        {
            using guerrero::RationalBeatTime;
            upic::GuerreroDocument document;
            guerrero::Composition source;
            source.name = "Elements transfer check";
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            auto& panel = lab->generatorPanelForTest();
            panel.selectGenerator ("spectra-to-pitch");
            const auto priorUndoCount = document.undoCount();
            bool ok = panel.setParameterNumber ("startBeat", 6)
                      && panel.setParameterNumber ("durationBeats", 2)
                      && panel.setParameterNumber ("voice", 4)
                      && panel.setParameterNumber ("material", 19);
            for (auto* child : panel.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Spectrum...")
                    button->onClick();
            auto* dialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            ok = ok && dialog != nullptr;
            if (dialog != nullptr)
            {
                juce::Slider* threshold = nullptr;
                juce::Slider* auditionThreshold = nullptr;
                juce::ToggleButton* strongest = nullptr;
                compositionlab::ui::LabNumberField* pitchLow = nullptr;
                compositionlab::ui::LabNumberField* pitchHigh = nullptr;
                compositionlab::ui::LabNumberField* contractor = nullptr;
                for (auto* child : dialog->getContentComponent()->getChildren())
                {
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                    {
                        if (field->getCaption() == "Low pitch") pitchLow = field;
                        if (field->getCaption() == "High pitch") pitchHigh = field;
                        if (field->getCaption() == "Pitch contractor") contractor = field;
                    }
                    if (auto* slider = dynamic_cast<juce::Slider*> (child))
                    {
                        if (slider->getTitle() == "Chart minimum intensity") threshold = slider;
                        if (slider->getTitle() == "Audition minimum intensity") auditionThreshold = slider;
                    }
                    if (auto* limit = dynamic_cast<juce::ComboBox*> (child);
                        limit != nullptr && limit->getTitle() == "Audition line limit")
                    {
                        limit->setSelectedItemIndex (1, juce::sendNotificationSync);
                        ok = ok && limit->getSelectedItemIndex() == 1;
                    }
                    if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child);
                        toggle != nullptr)
                    {
                        if (toggle->getButtonText() == "ppp")
                            toggle->setToggleState (true, juce::sendNotificationSync);
                        if (toggle->getButtonText() == "fff")
                            strongest = toggle;
                    }
                }
                const auto send = [dialog] (const juce::String& reading)
                {
                    for (auto* child : dialog->getContentComponent()->getChildren())
                        if (auto* button = dynamic_cast<juce::TextButton*> (child);
                            button != nullptr && button->getButtonText() == reading && button->isEnabled())
                        {
                            button->onClick();
                            return true;
                        }
                    return false;
                };
                const auto& events = document.composition().events;
                ok = ok && threshold != nullptr && auditionThreshold != nullptr && strongest != nullptr;
                if (threshold != nullptr && auditionThreshold != nullptr && strongest != nullptr)
                {
                    threshold->setValue (100, juce::sendNotificationSync);
                    ok = ok && ! send ("Horizontal reading") && events.empty()
                         && document.undoCount() == priorUndoCount;
                    threshold->setValue (0, juce::sendNotificationSync);
                    auditionThreshold->setValue (100, juce::sendNotificationSync);
                    strongest->setToggleState (true, juce::sendNotificationSync);
                }
                ok = ok && send ("Chord – Voice") && events.size() == 1
                     && events[0].startTime == RationalBeatTime (6, 1)
                     && events[0].duration == RationalBeatTime (2, 1)
                     && events[0].voiceId == 4 && events[0].chord.size() == 1
                     && send ("Chord – Voices") && events.size() == 3
                     && events[1].voiceId == 4 && events[2].voiceId == 5
                     && events[1].startTime == events[2].startTime
                     && send ("Horizontal reading") && events.size() == 5
                     && events[3].voiceId == 4 && events[4].voiceId == 4
                     && events[3].startTime < events[4].startTime
                     && std::all_of (events.begin(), events.end(), [] (const auto& event)
                                     { return event.materialId == 19; })
                     && document.undoCount() == priorUndoCount + 3;
                ok = ok && pitchLow != nullptr && pitchHigh != nullptr && contractor != nullptr;
                if (pitchLow != nullptr && pitchHigh != nullptr && contractor != nullptr)
                {
                    pitchLow->setValue (90, true);
                    ok = ok && ! send ("Horizontal reading") && events.size() == 5;
                    pitchHigh->setValue (100, true);
                    contractor->setValue (0, true);
                    ok = ok && send ("Horizontal reading") && events.size() == 6
                        && events.back().pitch->value == 95 && document.undoCount() == priorUndoCount + 4;
                    const auto& passages = document.composition().generatorPassages;
                    ok = ok && passages.size() == 4;
                    if (passages.size() == 4)
                    {
                        const auto& params = passages.back().recipe.params;
                        ok = ok && params.at ("lowPitch").integer == 90 && params.at ("highPitch").integer == 100
                            && params.at ("spectrumContractor").number == 0;
                    }
                }
                dialog->exitModalState (0);
                lab->undoDocument();
                ok = ok && document.composition().events.size() == 5;
                lab->redoDocument();
                ok = ok && document.composition().events.size() == 6;
            }
            const auto priorCopy = document.identity();
            const auto priorCopyUndo = document.undoCount();
            const auto slot = lab->scoreViewForTest().positionForSlot (8, 41);
            if (auto* open = findLabButton (panel, "Spectrum..."))
                open->onClick();
            auto* copyDialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            bool copyOk = copyDialog != nullptr && slot.has_value();
            if (copyDialog != nullptr)
            {
                auto& chart = *copyDialog->getContentComponent();
                auto* copy = findLabButton (chart, "Copy for paste");
                auto* horizontal = findLabButton (chart, "Horizontal reading");
                for (auto* child : chart.getChildren())
                    if (auto* slider = dynamic_cast<juce::Slider*> (child);
                        slider != nullptr && slider->getTitle() == "Chart minimum intensity")
                        slider->setValue (100, juce::sendNotificationSync);
                copyOk = copyOk && copy != nullptr && copy->isVisible()
                    && horizontal != nullptr && horizontal->isEnabled();
                if (copyOk)
                {
                    copy->setToggleState (true, juce::sendNotificationSync);
                    horizontal->onClick();
                    copyOk = juce::ModalComponentManager::getInstance()->getModalComponent (0) != copyDialog
                        && document.identity() == priorCopy && document.undoCount() == priorCopyUndo
                        && lab->pasteScoreAtSlotForTest (8, 41);
                    const auto& pasted = document.composition().events;
                    copyOk = copyOk && pasted.size() == 7 && pasted.back().voiceId == 8
                        && pasted.back().startTime == slot->start && pasted.back().materialId == 19
                        && pasted.back().duration == RationalBeatTime (2, 1)
                        && document.composition().generatorPassages.size() == 4;
                    lab->undoDocument();
                    copyOk = copyOk && document.identity() == priorCopy;
                }
                if (juce::ModalComponentManager::getInstance()->getModalComponent (0) == copyDialog)
                    copyDialog->exitModalState (0);
            }
            if (! copyOk)
                std::cout << "FAIL Elements spectrum clipboard and slot handoff\n";
            ok = ok && copyOk;
            auto selected = document.composition().events.front();
            selected.pitch = guerrero::QuarterTonePitch {61};
            selected.chord = {{64}, {70}};
            selected.flavour = 12;
            panel.getSelectedScoreEvents = [selected] { return std::vector<guerrero::MusicalEvent> {selected}; };
            if (auto* open = findLabButton (panel, "Spectrum..."))
                open->onClick();
            auto* mappingDialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            bool mappedOk = false;
            if (mappingDialog != nullptr)
            {
                auto& chart = *mappingDialog->getContentComponent();
                for (auto* child : chart.getChildren())
                {
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                    {
                        if (field->getCaption() == "High pitch") field->setValue (72);
                        if (field->getCaption() == "Low pitch") field->setValue (72);
                    }
                }
                if (auto* map = findLabButton (chart, "Map score selection"); map != nullptr && map->isVisible())
                {
                    map->onClick();
                    mappedOk = document.identity() == priorCopy && document.undoCount() == priorCopyUndo
                        && lab->pasteScoreAtSlotForTest (8, 41);
                    if (mappedOk)
                    {
                        const auto& pasted = document.composition().events.back();
                        mappedOk = pasted.pitch == guerrero::QuarterTonePitch {72} && pasted.chord.empty()
                            && pasted.duration == selected.duration && pasted.flavour == 12
                            && pasted.materialId == selected.materialId && pasted.voiceId == 8;
                        lab->undoDocument();
                        mappedOk = mappedOk && document.identity() == priorCopy;
                    }
                }
                if (juce::ModalComponentManager::getInstance()->getModalComponent (0) == mappingDialog)
                    mappingDialog->exitModalState (0);
            }
            if (! mappedOk)
                std::cout << "FAIL Elements score selection mapping and paste\n";
            ok = ok && mappedOk;
            std::cout << (ok ? "Elements transfer: filtered readings, chart pitch mapping, destination and undo"
                             : "FAIL Elements filtered transfer") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--ifs-object-check"))
        {
            using guerrero::generator::ChaosGameGenerator;
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::GeneratorParams;
            ChaosGameGenerator engine;
            GeneratorParams params {{"mode", GeneratorParam::makeText ("ifs")},
                                    {"iterations", GeneratorParam::makeInteger (128)}};
            const auto flat = engine.generate (params, 17);
            const auto replay = engine.generate (flat.provenance.params, 17);
            const auto differentSeed = engine.generate (params, 18);
            bool ok = flat.success && replay.success && differentSeed.success
                      && flat.material.events.empty() && flat.material.objectPoints.size() == 128
                      && flat.provenance.outputHash == replay.provenance.outputHash
                      && flat.provenance.outputHash != differentSeed.provenance.outputHash
                      && std::all_of (flat.material.objectPoints.begin(), flat.material.objectPoints.end(),
                                      [] (const auto& p) { return p.z == 0.0; });
            params["ifsMaps"] = GeneratorParam::makeText ("1,0,0,1,0,0; 0.5,0,0,0.5,0.5,0");
            const auto invalid = engine.generate (params, 17);
            ok = ok && ! invalid.success && invalid.material.empty()
                 && invalid.error.find ("contractive") != std::string::npos;
            params["ifsMaps"] = GeneratorParam::makeText ("0,0,0,0,,0,1; 0,0,0,0,1,0");
            ok = ok && ! engine.generate (params, 17).success;
            params["ifsMaps"] = GeneratorParam::makeText ("0,0,0,0,0,0,100; 0,0,0,0,1,0,0.25");
            const auto weighted = engine.generate (params, 17);
            ok = ok && weighted.success && weighted.provenance.outputHash != flat.provenance.outputHash
                 && std::count_if (weighted.material.objectPoints.begin(), weighted.material.objectPoints.end(),
                                   [] (const auto& point) { return point.x == 0.0; }) > 120;
            params["ifsMaps"] = GeneratorParam::makeText ("0,0,0,0,0,0; 0,0,0,0,1,0");
            const auto uncoloured = engine.generate (params, 17);
            params["ifsColourCopies"] = GeneratorParam::makeBoolean (true);
            params["material"] = GeneratorParam::makeInteger (254);
            const auto coloured = engine.generate (params, 17);
            const auto ifsColourReplay = engine.generate (coloured.provenance.params, 17);
            bool colourOk = coloured.success && uncoloured.success && uncoloured.material.objectMaterials.empty()
                && coloured.material.objectPoints.size() == 128 && coloured.material.objectMaterials.size() == 128
                && ifsColourReplay.success && ifsColourReplay.provenance.outputHash == coloured.provenance.outputHash
                && coloured.provenance.outputHash != uncoloured.provenance.outputHash;
            for (std::size_t i = 0; colourOk && i < coloured.material.objectPoints.size(); ++i)
                colourOk = coloured.material.objectPoints[i].x == uncoloured.material.objectPoints[i].x
                    && coloured.material.objectMaterials[i] == 254u + static_cast<unsigned> (coloured.material.objectPoints[i].x);
            params["material"] = GeneratorParam::makeInteger (255);
            const auto invalidColour = engine.generate (params, 17);
            ok = ok && colourOk && ! invalidColour.success && invalidColour.material.empty();

            auto lab = std::make_unique<CompositionLabComponent>();
            auto& panel = lab->generatorPanelForTest();
            auto& station = lab->stationPanelForTest();
            lab->selectGenerator ("chaos-game");
            auto* openFile = findLabButton (panel, "Open 3D file...");
            bool importRequested = false;
            auto importFile = std::exchange (panel.onObjectFileRequested, [&] { importRequested = true; });
            if (openFile != nullptr && openFile->isVisible() && openFile->isEnabled())
                openFile->onClick();
            panel.onObjectFileRequested = std::move (importFile);
            ok = ok && importRequested;
            ok = ok && panel.setParameterChoice ("mode", "ifs")
                 && panel.setParameterNumber ("iterations", 128)
                 && panel.setParameterChoice ("ifsProjection", "sphere")
                 && panel.setParameterNumber ("ifsRadius", 2)
                 && panel.setParameterNumber ("material", 10)
                 && panel.setParameterBoolean ("ifsColourCopies", true);
            const auto* sphere = panel.preview();
            ok = ok && sphere != nullptr && sphere->objectPoints.size() == 128 && sphere->objectMaterials.size() == 128
                 && std::all_of (sphere->objectPoints.begin(), sphere->objectPoints.end(), [] (const auto& p)
                                { return std::abs (std::hypot (p.x, p.y, p.z) - 2.0) < 1e-10; })
                 && panel.chaosObjectViewForTest().colourModeForTest() == Station3DView::ColourMode::Material
                 && panel.openObjectForTest() && station.basePointCountForTest() == 128;
            station.flushPreviewForTest();
            ok = ok && station.previewEventCount() == 128;
            const auto sphereMaterials = sphere != nullptr ? sphere->objectMaterials : std::vector<guerrero::MaterialId> {};
            const auto mapPointCount = static_cast<int> (std::count (sphereMaterials.begin(), sphereMaterials.end(), 10u));
            ok = ok && mapPointCount > 0 && mapPointCount < 128
                 && station.setFilterListsForTest ({}, {"10"}) && station.previewEventCount() == mapPointCount;
            const auto sphereHash = panel.previewHashForTest();
            ok = ok && panel.setParameterChoice ("ifsProjection", "pseudosphere")
                 && panel.previewHashForTest() != sphereHash;
            const auto* pseudo = panel.preview();
            ok = ok && pseudo != nullptr && pseudo->objectPoints.size() == 128
                 && pseudo->objectMaterials == sphereMaterials
                 && std::all_of (pseudo->objectPoints.begin(), pseudo->objectPoints.end(), [] (const auto& p)
                                {
                                    const auto ring = std::hypot (p.x, p.y);
                                    const auto u = std::acosh (std::max (1.0, 2.0 / ring));
                                    return std::abs (p.z - 2.0 * (u - std::tanh (u))) < 1e-10;
                                });
            for (const auto* suffix : {".obj", ".ply"})
            {
                juce::TemporaryFile temp (suffix);
                ok = ok && panel.saveObjectForTest (temp.getFile())
                     && station.importObjectForTest (temp.getFile())
                     && station.basePointCountForTest() == 128;
            }
            bool polygonOk = panel.setParameterChoice ("mode", "point-cloud")
                && panel.setParameterChoice ("chaosCloudZ", "vertex")
                && panel.setParameterBoolean ("chaosIterationX", true);
            const auto* baseCloud = panel.preview();
            const auto basePoints = baseCloud != nullptr ? baseCloud->objectPoints
                                                         : std::vector<guerrero::geometry::Point3> {};
            polygonOk = polygonOk && basePoints.size() == 128
                && basePoints.front().x == -1.0 && basePoints.back().x == 1.0
                && std::all_of (basePoints.begin(), basePoints.end(), [] (const auto& p)
                                { return p.z == -1.0 || p.z == 0.0 || p.z == 1.0; })
                && panel.setParameterNumber ("chaosCloudScale", 2)
                && panel.setParameterNumber ("chaosDivX", 2)
                && panel.setParameterNumber ("chaosDivY", 4)
                && panel.setParameterNumber ("chaosDivZ", 8)
                && panel.setParameterNumber ("chaosDelta", 3);
            const auto* globalCloud = panel.preview();
            polygonOk = polygonOk && globalCloud && globalCloud->objectPoints.size() == 128
                && std::equal (basePoints.begin(), basePoints.end(), globalCloud->objectPoints.begin(),
                    [] (const auto& a, const auto& b)
                    { return b.x == a.x + 3 && b.y == a.y / 2 + 3 && b.z == a.z / 4 + 3; })
                && panel.setParameterNumber ("chaosDeltaX", 1)
                && panel.setParameterNumber ("chaosDeltaY", -2)
                && panel.setParameterNumber ("chaosDeltaZ", 4)
                && panel.setParameterChoice ("chaosDeltaMode", "axes");
            const auto* axisCloud = panel.preview();
            polygonOk = polygonOk && axisCloud && axisCloud->objectPoints.size() == 128
                && std::equal (basePoints.begin(), basePoints.end(), axisCloud->objectPoints.begin(),
                    [] (const auto& a, const auto& b)
                    { return b.x == a.x + 1 && b.y == a.y / 2 - 2 && b.z == a.z / 4 + 4; })
                && panel.openObjectForTest() && station.basePointCountForTest() == 128;
            polygonOk = polygonOk && axisCloud && axisCloud->objectVoices.empty()
                && axisCloud->objectMaterials.empty()
                && panel.setParameterNumber ("voice", 6)
                && panel.setParameterBoolean ("chaosCloudVertexVoices", true)
                && panel.setParameterNumber ("material", 14)
                && panel.setParameterBoolean ("chaosCloudVertexColours", true);
            const auto* routedCloud = panel.preview();
            auto& objectView = panel.chaosObjectViewForTest();
            const auto viewHash = panel.previewHashForTest();
            const auto modelBeforeView = station.basePointCountForTest();
            bool objectPreview = objectView.isVisible() && ! objectView.getBounds().isEmpty()
                && objectView.colourModeForTest() == Station3DView::ColourMode::Material;
            objectView.pointerDown (0, {60, 60});
            objectView.pointerMove (0, {100, 70});
            objectView.pointerUp (0, {100, 70});
            objectPreview = objectPreview && objectView.getAxisView() == Station3DView::AxisView::Arbitrary
                && objectView.getViewYawDegrees() == 20 && objectView.getViewPitchDegrees() == 5
                && panel.previewHashForTest() == viewHash && station.basePointCountForTest() == modelBeforeView;
            size_t middleVertexPoints = 0;
            if (polygonOk && routedCloud != nullptr && routedCloud->objectPoints.size() == 128
                && routedCloud->objectVoices.size() == 128 && routedCloud->objectMaterials.size() == 128)
            {
                for (size_t i = 0; i < routedCloud->objectPoints.size(); ++i)
                {
                    const auto voice = routedCloud->objectVoices[i];
                    const auto expectedVoice = static_cast<guerrero::VoiceId> (
                        7 + std::lround ((routedCloud->objectPoints[i].z - 4.0) * 4.0));
                    polygonOk = polygonOk && voice == expectedVoice && routedCloud->objectMaterials[i] == 8u + voice;
                    if (voice == 7)
                        ++middleVertexPoints;
                }
            }
            else
                polygonOk = false;
            polygonOk = polygonOk && middleVertexPoints > 0 && panel.openObjectForTest()
                && station.setFilterListsForTest ({"7"}, {"15"});
            const auto* projectedVertex = station.previewEvents();
            polygonOk = polygonOk && projectedVertex != nullptr && projectedVertex->size() == middleVertexPoints
                && std::all_of (projectedVertex->begin(), projectedVertex->end(),
                                [] (const auto& event) { return event.voiceId == 7 && event.materialId == 15; });
            GeneratorParams polygonRecipe {
                {"mode", GeneratorParam::makeText ("point-cloud")},
                {"iterations", GeneratorParam::makeInteger (20000)},
                {"chaosCloudZ", GeneratorParam::makeText ("iteration")},
                {"durationBeats", GeneratorParam::makeNumber (0.001)}
            };
            const auto denseCloud = engine.generate (polygonRecipe, 17);
            const auto denseReplay = engine.generate (denseCloud.provenance.params, 17);
            polygonRecipe["chaosDivX"] = GeneratorParam::makeNumber (0);
            const auto invalidPolygon = engine.generate (polygonRecipe, 17);
            polygonRecipe.erase ("chaosDivX");
            polygonRecipe["chaosCloudVertexVoices"] = GeneratorParam::makeBoolean (true);
            polygonRecipe["voice"] = GeneratorParam::makeInteger (127);
            const auto invalidVoice = engine.generate (polygonRecipe, 17);
            polygonRecipe["voice"] = GeneratorParam::makeInteger (126);
            const auto lastVoices = engine.generate (polygonRecipe, 17);
            polygonRecipe["chaosCloudVertexColours"] = GeneratorParam::makeBoolean (true);
            polygonRecipe["material"] = GeneratorParam::makeInteger (254);
            const auto invalidMaterial = engine.generate (polygonRecipe, 17);
            polygonRecipe["material"] = GeneratorParam::makeInteger (253);
            const auto lastMaterials = engine.generate (polygonRecipe, 17);
            const auto colourReplay = engine.generate (lastMaterials.provenance.params, 17);
            polygonOk = polygonOk && denseCloud.success && denseCloud.material.events.empty()
                && denseCloud.material.objectPoints.size() == 20000
                && denseCloud.material.objectPoints.front().z == -1.0
                && denseCloud.material.objectPoints.back().z == 1.0
                && denseReplay.success && denseReplay.provenance.outputHash == denseCloud.provenance.outputHash
                && ! invalidPolygon.success && invalidPolygon.material.empty()
                && ! invalidVoice.success && invalidVoice.material.empty()
                && invalidVoice.error.find ("vertex voices") != std::string::npos
                && lastVoices.success && lastVoices.material.objectVoices.size() == 20000
                && *std::max_element (lastVoices.material.objectVoices.begin(), lastVoices.material.objectVoices.end()) == 128
                && ! invalidMaterial.success && invalidMaterial.material.empty()
                && invalidMaterial.error.find ("vertex materials") != std::string::npos
                && lastMaterials.success && lastMaterials.material.objectMaterials.size() == 20000
                && *std::max_element (lastMaterials.material.objectMaterials.begin(), lastMaterials.material.objectMaterials.end()) == 255
                && colourReplay.success && colourReplay.provenance.outputHash == lastMaterials.provenance.outputHash;

            const bool polygonScoreOk = checkPolygonScore (*lab);
            const bool scoreOk = checkIfsScore (*lab);
            polygonOk = polygonOk && objectPreview && ! objectView.isVisible();
            if (! objectPreview)
                std::cout << "FAIL inline Chaos object preview or independent camera\n";
            std::cout << (ok ? "IFS: affine maps, seeded replay, sphere and pseudosphere, station and OBJ/PLY"
                             : "FAIL IFS object generation or station transfer") << '\n'
                      << (polygonOk ? "Chaos polygon: iteration X, vertex Z, scale, deltas and vertex voice/material routing in Station"
                                    : "FAIL Chaos polygon point cloud") << '\n'
                      << (scoreOk ? "IFS score: capture, affine copies, chords, grace, limits, reload and paste"
                                  : "FAIL IFS score model, settings or paste") << '\n';
            ok = ok && polygonOk && polygonScoreOk && scoreOk;
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--contour-modes-check"))
        {
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::GeneratorParams;
            const auto registry = guerrero::generator::GeneratorRegistry::builtins();
            bool ok = checkBezierSequence();
            for (const auto* id : {"bezier-contour", "spline-contour", "image-contours"})
            {
                const auto original = registry.run (id, {}, 17);
                GeneratorParams params {{"contourMode", GeneratorParam::makeText ("turbulence")}};
                const auto turbulent = registry.run (id, params, 17);
                const auto replay = registry.run (id, turbulent.provenance.params, 17);
                const auto another = registry.run (id, params, 18);
                ok = ok && original.success && turbulent.success && replay.success && another.success
                     && turbulent.material.events.size() == original.material.events.size()
                     && turbulent.provenance.outputHash != original.provenance.outputHash
                     && turbulent.provenance.outputHash == replay.provenance.outputHash
                     && turbulent.provenance.outputHash != another.provenance.outputHash;
                params["turbulenceOctaves"] = GeneratorParam::makeInteger (1);
                const auto coarse = registry.run (id, params, 17);
                ok = ok && coarse.success && coarse.provenance.outputHash != turbulent.provenance.outputHash;
                params["turbulenceAmount"] = GeneratorParam::makeNumber (0);
                const auto flat = registry.run (id, params, 17);
                ok = ok && flat.success && flat.provenance.outputHash == original.provenance.outputHash;
                params["contourMode"] = GeneratorParam::makeText ("filaments");
                params["filamentCount"] = GeneratorParam::makeInteger (4);
                const auto filaments = registry.run (id, params, 17);
                ok = ok && filaments.success
                     && filaments.material.events.size() == original.material.events.size() * 4;
                params["filamentWidth"] = GeneratorParam::makeNumber (0);
                const auto unison = registry.run (id, params, 17);
                ok = ok && unison.success && unison.provenance.outputHash != filaments.provenance.outputHash;
                params["voice"] = GeneratorParam::makeInteger (126);
                ok = ok && ! registry.run (id, params, 17).success;
            }

            auto panel = std::make_unique<GeneratorLabPanel>();
            guerrero::Composition score;
            panel->setComposition (&score);
            panel->selectGenerator ("bezier-contour");
            ok = ok && panel->setParameterChoice ("contourMode", "filaments")
                 && panel->setParameterNumber ("filamentCount", 3)
                 && panel->setParameterNumber ("filamentWidth", 24);
            const auto* preview = panel->previewEvents();
            ok = ok && preview != nullptr && preview->size() == 96;
            if (ok)
            {
                const auto& left = (*preview)[48];
                const auto& centre = (*preview)[49];
                const auto& right = (*preview)[50];
                ok = left.voiceId == 1 && centre.voiceId == 2 && right.voiceId == 3
                     && left.startTime == centre.startTime && centre.startTime == right.startTime
                     && left.pitch->value < centre.pitch->value && centre.pitch->value < right.pitch->value
                     && (*preview)[0].pitch == (*preview)[2].pitch
                     && (*preview)[93].pitch == (*preview)[95].pitch;
            }
            panel->sendToDocumentForTest();
            const auto saved = guerrero::saveComposition (score);
            const auto reloaded = saved.success ? guerrero::loadComposition (saved.text)
                                                : guerrero::CompositionLoadResult{};
            ok = ok && reloaded.success && reloaded.composition.events.size() == 96;
            juce::TemporaryFile image (".pgm");
            const auto pgm = image.getFile();
            const bool written = pgm.replaceWithText ("P2\n8 4\n255\n"
                "0 0 0 0 0 0 0 0\n0 0 0 0 0 0 0 0\n"
                "255 255 255 255 255 255 255 255\n255 255 255 255 255 255 255 255\n");
            upic::GuerreroDocument contourDocument;
            contourDocument.setComposition (guerrero::Composition {});
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&contourDocument);
            lab->selectGenerator ("image-contours");
            auto& imagePanel = lab->generatorPanelForTest();
            auto& station = lab->stationPanelForTest();
            bool cloudOk = written && imagePanel.setParameterText ("path", pgm.getFullPathName())
                && imagePanel.setParameterNumber ("levels", 2);
            const auto scoreHash = imagePanel.previewHashForTest();
            const auto* originalNotes = imagePanel.previewEvents();
            cloudOk = cloudOk && originalNotes != nullptr && originalNotes->size() == 16;
            if (cloudOk)
            {
                const auto beforeTranspose = *originalNotes;
                cloudOk = imagePanel.setParameterNumber ("imageContourTranspose", 7);
                const auto* transposed = imagePanel.previewEvents();
                cloudOk = cloudOk && transposed != nullptr && transposed->size() == beforeTranspose.size()
                    && std::equal (beforeTranspose.begin(), beforeTranspose.end(), transposed->begin(),
                        [] (const auto& a, const auto& b)
                        {
                            return b.pitch->value == a.pitch->value + 7
                                && a.startTime == b.startTime && a.duration == b.duration;
                        });
            }
            cloudOk = cloudOk && imagePanel.setParameterChoice ("imageContourOutput", "point-cloud");
            const auto* cloud = imagePanel.preview();
            cloudOk = cloudOk && cloud != nullptr;
            if (cloudOk)
            {
                const auto& points = cloud->objectPoints;
                cloudOk = cloud->events.empty() && points.size() == 16
                    && std::count_if (points.begin(), points.end(), [] (const auto& p)
                        { return p.x >= 0.0 && p.x <= 1.0 && p.z == 0.25 && std::abs (p.y - 7.0 / 12.0) < 1e-10; }) == 8
                    && std::count_if (points.begin(), points.end(), [] (const auto& p)
                        { return p.x >= 0.0 && p.x <= 1.0 && p.z == 0.75 && std::abs (p.y - 5.0 / 12.0) < 1e-10; }) == 8;
            }
            cloudOk = cloudOk && imagePanel.openObjectForTest() && station.basePointCountForTest() == 16;
            for (const auto* suffix : {".obj", ".ply"})
            {
                juce::TemporaryFile file (suffix);
                cloudOk = cloudOk && imagePanel.saveObjectForTest (file.getFile())
                    && station.importObjectForTest (file.getFile()) && station.basePointCountForTest() == 16;
            }
            cloudOk = cloudOk && imagePanel.setParameterNumber ("imageContourTranspose", 0)
                && imagePanel.setParameterChoice ("imageContourOutput", "score")
                && imagePanel.previewHashForTest() == scoreHash;
            for (auto* child : imagePanel.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Inspect contours..." && button->isVisible())
                    button->onClick();
            auto* inspector = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            bool inspectorOk = false;
            if (inspector != nullptr)
            {
                for (auto* child : inspector->getContentComponent()->getChildren())
                    if (auto* view = dynamic_cast<juce::ComboBox*> (child);
                        view != nullptr && view->getName() == "Image contour view")
                    {
                        inspectorOk = view->getNumItems() == 6;
                        for (int id = 1; id <= 6; ++id)
                            inspectorOk = inspectorOk && view->isItemEnabled (id);
                    }
                auto& editor = *inspector->getContentComponent();
                auto* addExclusion = findLabButton (editor, "Add exclusion line");
                bool drawOk = addExclusion != nullptr && addExclusion->isVisible() && ! addExclusion->isEnabled();
                if (drawOk)
                {
                    const auto now = juce::Time::getCurrentTime();
                    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                    const auto modifiers = juce::ModifierKeys::leftButtonModifier;
                    const auto start = juce::Point<float> {296.0f, 369.0f};
                    const auto end = juce::Point<float> {296.0f, 72.0f};
                    editor.mouseDown ({mouse, start, modifiers, 1, 0, 0, 0, 0, &editor, &editor, now, start, now, 1, false});
                    editor.mouseDrag ({mouse, end, modifiers, 1, 0, 0, 0, 0, &editor, &editor, now, start, now, 1, true});
                    editor.mouseUp ({mouse, end, {}, 0, 0, 0, 0, 0, &editor, &editor, now, start, now, 1, true});
                    drawOk = addExclusion->isEnabled();
                    if (drawOk)
                        addExclusion->onClick();
                    const auto* cropped = imagePanel.previewEvents();
                    drawOk = drawOk && imagePanel.getParameterListForTest ("imageContourExclusionLines").size() == 1
                        && cropped != nullptr && cropped->size() == 8;
                }
                if (inspector->isCurrentlyModal())
                    inspector->exitModalState (0);
                inspectorOk = imagePanel.setParameterList ("imageContourExclusionLines", {}) && inspectorOk && drawOk;
            }
            cloudOk = cloudOk && inspectorOk && imagePanel.previewHashForTest() == scoreHash;

            const auto priorMatrixIdentity = contourDocument.identity();
            const auto priorMatrixUndo = contourDocument.undoCount();
            const auto priorFilaments = imagePanel.getParameterNumberForTest ("filamentCount");
            bool scanOk = imagePanel.setParameterChoice ("imageContourReading", "top-down");
            const auto* topDownPreview = imagePanel.previewEvents();
            const auto topDown = topDownPreview != nullptr ? *topDownPreview : std::vector<guerrero::MusicalEvent> {};
            scanOk = scanOk && imagePanel.setParameterChoice ("imageContourReading", "bottom-up");
            const auto* bottomUp = imagePanel.previewEvents();
            scanOk = scanOk && topDown.size() == 16 && bottomUp != nullptr && bottomUp->size() == 16;
            if (scanOk)
                for (size_t i = 0; i < topDown.size(); ++i)
                    scanOk = scanOk && topDown[i].startTime == guerrero::RationalBeatTime ((int) i, 4)
                        && topDown[i].duration == guerrero::RationalBeatTime (1, 4)
                        && (*bottomUp)[i].startTime == topDown[i].startTime
                        && (*bottomUp)[i].duration == topDown[i].duration
                        && (*bottomUp)[i].pitch == topDown[i ^ 1].pitch
                        && topDown[i].pitch != topDown[i ^ 1].pitch;
            if (! scanOk)
                std::cout << "FAIL image contour scan direction or compacted timing\n";
            bool matrixOk = scanOk && imagePanel.setParameterChoice ("contourMode", "filaments")
                && imagePanel.setParameterNumber ("filamentCount", 2);
            const auto matrixHash = imagePanel.previewHashForTest();
            const auto* projectedMatrix = imagePanel.previewEvents();
            auto matrixNotes = projectedMatrix != nullptr ? *projectedMatrix : std::vector<guerrero::MusicalEvent> {};
            std::stable_sort (matrixNotes.begin(), matrixNotes.end(), [] (const auto& a, const auto& b)
            {
                return std::tie (a.startTime, a.voiceId, a.id) < std::tie (b.startTime, b.voiceId, b.id);
            });
            auto* pourMatrix = findLabButton (imagePanel, "Pour into matrix...");
            if (pourMatrix != nullptr)
                pourMatrix->onClick();
            auto* matrixDialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            matrixOk = matrixOk && matrixDialog != nullptr && matrixNotes.size() == 32;
            if (matrixDialog != nullptr)
            {
                juce::TextButton* copyMatrix = nullptr;
                bool selectedMatrix = false;
                for (auto* child : matrixDialog->getContentComponent()->getChildren())
                    if (auto* view = dynamic_cast<juce::ComboBox*> (child))
                        selectedMatrix = view->getText() == "Score matrix";
                    else if (auto* button = dynamic_cast<juce::TextButton*> (child);
                             button != nullptr && button->getButtonText() == "Copy for paste")
                        copyMatrix = button;
                matrixOk = matrixOk && selectedMatrix && copyMatrix != nullptr
                    && copyMatrix->isVisible() && copyMatrix->isEnabled();
                if (copyMatrix != nullptr)
                    copyMatrix->onClick();
                else
                    matrixDialog->exitModalState (0);
            }
            const auto matrixSlot = lab->scoreViewForTest().positionForSlot (8, 25);
            matrixOk = matrixOk && contourDocument.identity() == priorMatrixIdentity
                && contourDocument.undoCount() == priorMatrixUndo && matrixSlot.has_value()
                && lab->pasteScoreAtSlotForTest (8, 25) && contourDocument.undoCount() == priorMatrixUndo + 1
                && contourDocument.composition().events.size() == matrixNotes.size();
            if (matrixOk)
                matrixOk = std::equal (matrixNotes.begin(), matrixNotes.end(), contourDocument.composition().events.begin(),
                    [&] (const auto& source, const auto& pasted)
                    {
                        return pasted.startTime == matrixSlot->start + (source.startTime - matrixNotes.front().startTime)
                            && pasted.voiceId == source.voiceId + 7 && pasted.duration == source.duration
                            && pasted.pitch == source.pitch && pasted.materialId == source.materialId;
                    });
            if (contourDocument.undoCount() > priorMatrixUndo)
            {
                lab->undoDocument();
                matrixOk = contourDocument.identity() == priorMatrixIdentity && matrixOk;
            }
            if (pourMatrix != nullptr)
                pourMatrix->onClick();
            auto* sendDialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            auto* sendMatrix = sendDialog != nullptr
                ? findLabButton (*sendDialog->getContentComponent(), "Send to score") : nullptr;
            compositionlab::ui::LabNumberField* matrixTranspose = nullptr;
            if (sendDialog != nullptr)
                for (auto* child : sendDialog->getContentComponent()->getChildren())
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "Transpose")
                        matrixTranspose = field;
            bool sendOk = sendMatrix != nullptr && sendMatrix->isVisible() && sendMatrix->isEnabled()
                && matrixTranspose != nullptr && matrixTranspose->isVisible() && matrixTranspose->isEnabled()
                && contourDocument.identity() == priorMatrixIdentity;
            if (sendOk)
            {
                auto* territories = findLabButton (*sendDialog->getContentComponent(), "Territories...");
                if (territories != nullptr)
                    territories->onClick();
                auto* territoryDialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                bool territorySelectionOk = false;
                if (territoryDialog != nullptr && territoryDialog != sendDialog)
                {
                    auto& picker = *territoryDialog->getContentComponent();
                    auto* secondTerritory = findLabButton (picker, "2");
                    auto* activate = findLabButton (picker, "Apply");
                    if (secondTerritory != nullptr && activate != nullptr)
                    {
                        secondTerritory->setToggleState (false, juce::sendNotificationSync);
                        activate->onClick();
                        territorySelectionOk = ! territoryDialog->isCurrentlyModal() && sendDialog->isCurrentlyModal()
                            && contourDocument.identity() == priorMatrixIdentity
                            && imagePanel.getParameterListForTest ("imageContourActiveTerritories").isEmpty();
                    }
                    if (territoryDialog->isCurrentlyModal())
                        territoryDialog->exitModalState (0);
                }
                auto* pitchRanges = findLabButton (*sendDialog->getContentComponent(), "Pitch ranges...");
                if (pitchRanges != nullptr)
                    pitchRanges->onClick();
                auto* ranges = dynamic_cast<juce::AlertWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                bool rangesOk = false;
                if (ranges != nullptr && ranges->getName() == "Matrix pitch ranges")
                {
                    ranges->getTextEditor ("lowPitch")->setText ("84");
                    ranges->getTextEditor ("highPitch")->setText ("60");
                    ranges->getButton ("Apply")->onClick();
                    rangesOk = ranges->isCurrentlyModal() && contourDocument.identity() == priorMatrixIdentity;
                    ranges->getTextEditor ("lowPitch")->setText ("60");
                    ranges->getComboBoxComponent ("imageContourQuarterTones")->setSelectedId (2, juce::dontSendNotification);
                    ranges->getButton ("Apply")->onClick();
                    rangesOk = rangesOk && ! ranges->isCurrentlyModal();
                    if (ranges->isCurrentlyModal())
                        ranges->exitModalState (0);
                }
                matrixTranspose->setValue (3, true);
                auto& matrix = *sendDialog->getContentComponent();
                auto* copyContour = findLabButton (matrix, "Copy contour...");
                auto* undoTerritory = findLabButton (matrix, "Undo territory edit");
                const auto copyToActiveTerritory = [&]
                {
                    if (copyContour == nullptr || ! copyContour->isEnabled())
                        return false;
                    copyContour->onClick();
                    auto* copy = dynamic_cast<juce::AlertWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0));
                    if (copy == nullptr)
                        return false;
                    copy->getComboBoxComponent ("source")->setSelectedId (2, juce::dontSendNotification);
                    copy->getComboBoxComponent ("destination")->setSelectedId (1, juce::dontSendNotification);
                    copy->getButton ("Copy")->onClick();
                    if (! copy->isCurrentlyModal())
                        return true;
                    copy->exitModalState (0);
                    return false;
                };
                bool editsOk = undoTerritory != nullptr && ! undoTerritory->isEnabled()
                    && copyToActiveTerritory() && undoTerritory->isEnabled();
                if (editsOk)
                {
                    undoTerritory->onClick();
                    editsOk = ! undoTerritory->isEnabled() && copyToActiveTerritory()
                        && imagePanel.getParameterListForTest ("imageContourCopies").isEmpty();
                }
                sendMatrix->onClick();
                const auto& passages = contourDocument.composition().generatorPassages;
                auto sentNotes = contourDocument.composition().events;
                std::stable_sort (sentNotes.begin(), sentNotes.end(), [] (const auto& a, const auto& b)
                {
                    return std::tie (a.startTime, a.voiceId, a.id) < std::tie (b.startTime, b.voiceId, b.id);
                });
                const bool committed = contourDocument.undoCount() == priorMatrixUndo + 1
                    && sentNotes.size() == 16
                    && std::all_of (sentNotes.begin(), sentNotes.end(), [] (const auto& note)
                    {
                        return note.pitch && note.pitch->value == 63
                            && note.duration == guerrero::RationalBeatTime (1, 2)
                            && (note.voiceId == 1 || note.voiceId == 2);
                    });
                const bool portable = passages.size() == 1 && passages.front().recipe.params.count ("path") == 0
                    && passages.front().recipe.params.count ("contourGrid") == 1
                    && passages.front().recipe.params.at ("imageContourTranspose").integer == 3
                    && passages.front().recipe.params.at ("imageContourActiveTerritories").text == "1"
                    && passages.front().recipe.params.at ("imageContourCopies").text == "1,2"
                    && passages.front().recipe.params.at ("lowPitch").integer == 60
                    && passages.front().recipe.params.at ("highPitch").integer == 60
                    && ! passages.front().recipe.params.at ("imageContourQuarterTones").boolean;
                const bool replayed = portable && passages.front().recipe.outputHash != matrixHash
                    && imagePanel.replayPassageForTest (0)
                    && imagePanel.previewHashForTest() == passages.front().recipe.outputHash;
                sendOk = territorySelectionOk && rangesOk && editsOk && committed && portable && replayed;
                if (! sendOk)
                    std::cout << "Image matrix direct send: commit " << committed
                              << ", portable recipe " << portable << ", replay " << replayed
                              << " (" << imagePanel.statusTextForTest() << ")\n";
            }
            else
                std::cout << "Image matrix direct send: dialog " << (sendDialog != nullptr)
                          << ", button " << (sendMatrix != nullptr)
                          << ", score identity " << (contourDocument.identity() == priorMatrixIdentity) << '\n';
            if (sendDialog != nullptr && sendDialog->isCurrentlyModal())
                sendDialog->exitModalState (0);
            if (contourDocument.undoCount() > priorMatrixUndo)
            {
                lab->undoDocument();
                sendOk = sendOk && contourDocument.identity() == priorMatrixIdentity;
            }
            if (! sendOk)
                std::cout << "FAIL image matrix direct send, portable recipe or undo\n";
            bool matrixCloudOk = false;
            if (pourMatrix != nullptr)
            {
                pourMatrix->onClick();
                if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0)))
                {
                    auto& inspectorView = *dialog->getContentComponent();
                    auto* openTerritories = findLabButton (inspectorView, "Territories...");
                    auto* openStation = findLabButton (inspectorView, "3D Station");
                    juce::ComboBox* mode = nullptr;
                    for (auto* child : inspectorView.getChildren())
                        if (auto* choice = dynamic_cast<juce::ComboBox*> (child))
                            mode = choice;
                    if (openTerritories != nullptr && openStation != nullptr && mode != nullptr)
                    {
                        openTerritories->onClick();
                        if (auto* picker = dynamic_cast<juce::DialogWindow*> (
                                juce::ModalComponentManager::getInstance()->getModalComponent (0)); picker != nullptr && picker != dialog)
                        {
                            auto* second = findLabButton (*picker->getContentComponent(), "2");
                            auto* apply = findLabButton (*picker->getContentComponent(), "Apply");
                            if (second != nullptr && apply != nullptr)
                            {
                                second->setToggleState (false, juce::sendNotificationSync);
                                apply->onClick();
                                if (! picker->isCurrentlyModal())
                                {
                                    mode->setSelectedId (1, juce::sendNotificationSync);
                                    if (openStation->isVisible())
                                    {
                                        openStation->onClick();
                                        matrixCloudOk = station.basePointCountForTest() == 8
                                            && contourDocument.identity() == priorMatrixIdentity;
                                    }
                                }
                            }
                            if (picker->isCurrentlyModal())
                                picker->exitModalState (0);
                        }
                    }
                    if (dialog->isCurrentlyModal())
                        dialog->exitModalState (0);
                }
            }
            if (! matrixCloudOk)
                std::cout << "FAIL transferring filtered image matrix geometry to the 3D Station\n";
            matrixOk = imagePanel.setParameterChoice ("contourMode", "original")
                && imagePanel.setParameterChoice ("imageContourReading", "position")
                && imagePanel.setParameterNumber ("filamentCount", priorFilaments) && matrixOk && sendOk && matrixCloudOk;
            std::cout << (matrixOk ? "Image matrix: preview, paste at a score slot, voice offsets and undo"
                                   : "FAIL image matrix paste handoff") << '\n';
            ok = ok && matrixOk;

            const auto priorLow = imagePanel.getParameterNumberForTest ("lowPitch");
            const auto priorHigh = imagePanel.getParameterNumberForTest ("highPitch");
            bool joinOk = imagePanel.setParameterChoice ("imageContourReading", "top-down")
                && imagePanel.setParameterNumber ("lowPitch", 60)
                && imagePanel.setParameterNumber ("highPitch", 60)
                && imagePanel.setParameterBoolean ("imageContourJoinRepeats", true);
            const auto* bothTerritories = imagePanel.previewEvents();
            joinOk = joinOk && bothTerritories != nullptr && bothTerritories->size() == 16
                && imagePanel.setParameterNumber ("imageContourTerritory", 1)
                && imagePanel.setParameterChoice ("contourMode", "filaments")
                && imagePanel.setParameterNumber ("filamentCount", 2);
            const auto* joined = imagePanel.previewEvents();
            joinOk = joinOk && joined != nullptr && joined->size() == 2
                && joined->front().voiceId == 1 && joined->back().voiceId == 2
                && std::all_of (joined->begin(), joined->end(), [] (const auto& event)
                {
                    return event.pitch == guerrero::QuarterTonePitch {60}
                        && event.startTime == guerrero::RationalBeatTime (0, 1)
                        && event.duration == guerrero::RationalBeatTime (4, 1);
                });
            joinOk = imagePanel.setParameterBoolean ("imageContourJoinRepeats", false)
                && imagePanel.setParameterChoice ("imageContourReading", "position")
                && imagePanel.setParameterChoice ("contourMode", "original")
                && imagePanel.setParameterNumber ("filamentCount", priorFilaments)
                && imagePanel.setParameterNumber ("imageContourTerritory", 0)
                && imagePanel.setParameterNumber ("lowPitch", priorLow)
                && imagePanel.setParameterNumber ("highPitch", priorHigh)
                && imagePanel.previewHashForTest() == scoreHash && joinOk;
            std::cout << (joinOk ? "Image scan joins: contiguous pitches, separate voices and distinct source territories"
                                 : "FAIL image scan joins or source territory boundaries") << '\n';
            ok = ok && joinOk;

            bool clipOk = imagePanel.setParameterChoice ("imageContourReading", "top-down")
                && imagePanel.setParameterList ("imageContourExclusionLines", {"0.5,0,0.5,1"});
            const auto* clippedNotes = imagePanel.previewEvents();
            clipOk = clipOk && clippedNotes != nullptr && clippedNotes->size() == 8
                && clippedNotes->front().startTime == guerrero::RationalBeatTime (0, 1)
                && clippedNotes->back().startTime + clippedNotes->back().duration == guerrero::RationalBeatTime (4, 1)
                && imagePanel.setParameterChoice ("imageContourOutput", "point-cloud");
            const auto* leftCloud = imagePanel.preview();
            clipOk = clipOk && leftCloud != nullptr && leftCloud->objectPoints.size() == 8
                && std::all_of (leftCloud->objectPoints.begin(), leftCloud->objectPoints.end(),
                                [] (const auto& point) { return point.x < 0.5; })
                && imagePanel.setParameterList ("imageContourExclusionLines", {"0.5,1,0.5,0"});
            const auto* rightCloud = imagePanel.preview();
            clipOk = clipOk && rightCloud != nullptr && rightCloud->objectPoints.size() == 8
                && std::all_of (rightCloud->objectPoints.begin(), rightCloud->objectPoints.end(),
                                [] (const auto& point) { return point.x > 0.5; })
                && imagePanel.setParameterList ("imageContourExclusionLines", {"0.5,0,0.5,1", "0.5,1,0.5,0"})
                && imagePanel.statusTextForTest().contains ("no selected contour points")
                && ! imagePanel.openObjectForTest()
                && imagePanel.setParameterList ("imageContourExclusionLines", {"0.5,0,0.5,0"})
                && imagePanel.statusTextForTest().contains ("two distinct endpoints")
                && ! imagePanel.openObjectForTest();
            if (! clipOk)
                std::cout << "Image crop status: " << imagePanel.statusTextForTest() << '\n';
            clipOk = imagePanel.setParameterList ("imageContourExclusionLines", {})
                && imagePanel.setParameterChoice ("imageContourOutput", "score")
                && imagePanel.setParameterChoice ("imageContourReading", "position")
                && imagePanel.previewHashForTest() == scoreHash && clipOk;
            std::cout << (clipOk ? "Image exclusion lines: compact score scan, reversed 3D subset, empty intersection and validation"
                                 : "FAIL image exclusion lines") << '\n';
            ok = ok && clipOk;

            bool territoryOk = imagePanel.setParameterList ("imageContourPalette", {"1,12", "2,17"});
            const auto* paletteNotes = imagePanel.previewEvents();
            territoryOk = territoryOk && paletteNotes && paletteNotes->size() == 16
                && std::count_if (paletteNotes->begin(), paletteNotes->end(), [] (const auto& event) { return event.materialId == 12; }) == 8
                && std::count_if (paletteNotes->begin(), paletteNotes->end(), [] (const auto& event) { return event.materialId == 17; }) == 8;
            const auto fullNotes = paletteNotes != nullptr ? *paletteNotes : std::vector<guerrero::MusicalEvent> {};
            territoryOk = territoryOk && imagePanel.copyTerritoryColourForTest (1, 2)
                && imagePanel.getParameterListForTest ("imageContourPalette") == juce::StringArray {"1,12", "2,12"};
            const auto* recoloured = imagePanel.previewEvents();
            territoryOk = territoryOk && recoloured && recoloured->size() == fullNotes.size()
                && std::equal (fullNotes.begin(), fullNotes.end(), recoloured->begin(), [] (const auto& a, const auto& b)
                    { return b.materialId == 12 && a.startTime == b.startTime && a.duration == b.duration && a.pitch == b.pitch; })
                && ! imagePanel.copyTerritoryColourForTest (1, 3)
                && imagePanel.getParameterListForTest ("imageContourPalette") == juce::StringArray {"1,12", "2,12"}
                && imagePanel.setParameterList ("imageContourPalette", {"1,12", "2,17"});
            territoryOk = territoryOk && imagePanel.setParameterNumber ("imageContourTerritory", 2);
            const auto* filtered = imagePanel.previewEvents();
            territoryOk = territoryOk && filtered && filtered->size() == 8
                && std::all_of (filtered->begin(), filtered->end(), [&] (const auto& note)
                {
                    return note.materialId == 17 && std::any_of (fullNotes.begin(), fullNotes.end(), [&] (const auto& original)
                    {
                        return original.materialId == note.materialId && original.startTime == note.startTime
                            && original.duration == note.duration && original.pitch == note.pitch;
                    });
                });
            territoryOk = territoryOk && imagePanel.setParameterChoice ("imageContourOutput", "point-cloud");
            const auto* territoryCloud = imagePanel.preview();
            territoryOk = territoryOk && territoryCloud && territoryCloud->objectPoints.size() == 8
                && std::all_of (territoryCloud->objectPoints.begin(), territoryCloud->objectPoints.end(),
                                [] (const auto& point) { return point.z == 0.75; });
            territoryOk = territoryOk && imagePanel.copyTerritoryContourForTest (1, 2)
                && imagePanel.getParameterListForTest ("imageContourCopies") == juce::StringArray {"2,1"};
            const auto* copiedContour = imagePanel.preview();
            territoryOk = territoryOk && copiedContour && copiedContour->objectPoints.size() == 8
                && copiedContour->objectMaterials == std::vector<guerrero::MaterialId> (8, 17)
                && std::all_of (copiedContour->objectPoints.begin(), copiedContour->objectPoints.end(),
                    [] (const auto& point) { return point.z == 0.75 && std::abs (point.y - 7.0 / 12.0) < 1e-10; })
                && imagePanel.openObjectForTest() && station.basePointCountForTest() == 8;
            station.flushPreviewForTest();
            const auto* colouredProjection = station.previewEvents();
            territoryOk = territoryOk && colouredProjection != nullptr && colouredProjection->size() == 8
                && std::all_of (colouredProjection->begin(), colouredProjection->end(),
                                [] (const auto& event) { return event.materialId == 17; })
                && imagePanel.setParameterChoice ("imageContourOutput", "score");
            const auto* copiedNotes = imagePanel.previewEvents();
            territoryOk = territoryOk && copiedNotes && copiedNotes->size() == 8
                && std::all_of (copiedNotes->begin(), copiedNotes->end(), [] (const auto& event) { return event.materialId == 17; });

            const auto mappedPitches = [&] (int original, int copy, size_t count = 16)
            {
                const auto* notes = imagePanel.previewEvents();
                return notes != nullptr && notes->size() == count
                    && std::count_if (notes->begin(), notes->end(), [original] (const auto& note)
                                     { return note.materialId == 12 && note.pitch->value == original; }) == (int) count / 2
                    && std::count_if (notes->begin(), notes->end(), [copy] (const auto& note)
                                     { return note.materialId == 17 && note.pitch->value == copy; }) == (int) count / 2;
            };
            const bool separateRanges = imagePanel.setParameterNumber ("imageContourTerritory", 0)
                && imagePanel.setParameterNumber ("lowPitch", 54)
                && imagePanel.setParameterNumber ("highPitch", 56)
                && imagePanel.setParameterBoolean ("imageContourSeparateCopyRange", true)
                && imagePanel.setParameterNumber ("imageContourCopyLow", 82)
                && imagePanel.setParameterNumber ("imageContourCopyHigh", 84)
                && mappedPitches (55, 83)
                && imagePanel.setParameterBoolean ("imageContourCopyQuarterTones", false)
                && mappedPitches (55, 84)
                && imagePanel.setParameterBoolean ("imageContourQuarterTones", false)
                && mappedPitches (56, 84)
                && imagePanel.setParameterBoolean ("imageContourQuarterTones", true);
            const auto separateScoreHash = imagePanel.previewHashForTest();
            const bool invalidRange = imagePanel.setParameterNumber ("imageContourCopyLow", 85)
                && imagePanel.statusTextForTest().contains ("copy pitch range must be ordered")
                && imagePanel.previewHashForTest() == separateScoreHash
                && imagePanel.setParameterNumber ("imageContourCopyLow", 82);
            const bool treatedRanges = imagePanel.setParameterChoice ("contourMode", "filaments")
                && imagePanel.setParameterNumber ("filamentWidth", 0)
                && mappedPitches (55, 84, 48)
                && imagePanel.setParameterChoice ("contourMode", "original")
                && imagePanel.previewHashForTest() == separateScoreHash;
            if (! separateRanges || ! invalidRange || ! treatedRanges)
                std::cout << "FAIL original/copy pitch ranges, semitone switches or treatment\n";
            territoryOk = territoryOk && separateRanges && invalidRange && treatedRanges
                && imagePanel.setParameterNumber ("imageContourTerritory", 2)
                && imagePanel.setParameterChoice ("imageContourOutput", "point-cloud");
            const auto copiedHash = imagePanel.previewHashForTest();
            territoryOk = territoryOk && imagePanel.setParameterList ("imageContourPalette", {"1,12", "1,17"})
                && imagePanel.statusTextForTest().contains ("unique territory")
                && imagePanel.previewHashForTest() == copiedHash
                && imagePanel.setParameterList ("imageContourPalette", {"1,12", "2,17"})
                && imagePanel.setParameterNumber ("imageContourTerritory", 3)
                && imagePanel.statusTextForTest().contains ("configured contour levels")
                && imagePanel.setParameterNumber ("imageContourTerritory", 2)
                && imagePanel.previewHashForTest() == copiedHash;

            GeneratorLabPanel territoryGrid;
            territoryGrid.selectGenerator ("image-contours");
            bool gridOk = territoryGrid.setParameterText ("path", pgm.getFullPathName())
                && territoryGrid.setParameterNumber ("levels", 128)
                && territoryGrid.setParameterList ("imageContourPalette", {"1,12", "2,19", "128,17"})
                && territoryGrid.copyTerritoryColourForTest (1, 128)
                && territoryGrid.copyTerritoryContourForTest (1, 128);
            juce::TextButton* clearTerritoryEdits = nullptr;
            juce::TextButton* undoTerritoryEdit = nullptr;
            for (auto* child : territoryGrid.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child))
                {
                    if (button->getButtonText() == "Clear territory edits") clearTerritoryEdits = button;
                    if (button->getButtonText() == "Undo territory edit") undoTerritoryEdit = button;
                }
            const auto priorPalette = territoryGrid.getParameterListForTest ("imageContourPalette");
            const auto priorCopies = territoryGrid.getParameterListForTest ("imageContourCopies");
            const auto priorEditHash = territoryGrid.previewHashForTest();
            bool editsOk = clearTerritoryEdits != nullptr && undoTerritoryEdit != nullptr;
            if (editsOk)
            {
                editsOk = clearTerritoryEdits->isEnabled() && undoTerritoryEdit->isEnabled();
                clearTerritoryEdits->onClick();
                editsOk = editsOk && territoryGrid.getParameterListForTest ("imageContourPalette").isEmpty()
                    && territoryGrid.getParameterListForTest ("imageContourCopies").isEmpty()
                    && territoryGrid.previewHashForTest() != priorEditHash
                    && ! clearTerritoryEdits->isEnabled() && undoTerritoryEdit->isEnabled();
                undoTerritoryEdit->onClick();
                editsOk = editsOk && territoryGrid.getParameterListForTest ("imageContourPalette") == priorPalette
                    && territoryGrid.getParameterListForTest ("imageContourCopies") == priorCopies
                    && territoryGrid.previewHashForTest() == priorEditHash;
                undoTerritoryEdit->onClick();
                editsOk = editsOk && territoryGrid.getParameterListForTest ("imageContourPalette") == priorPalette
                    && territoryGrid.getParameterListForTest ("imageContourCopies").isEmpty()
                    && territoryGrid.copyTerritoryContourForTest (1, 128)
                    && territoryGrid.previewHashForTest() == priorEditHash;
            }
            if (! editsOk)
                std::cout << "FAIL territory clear and undo\n";
            gridOk = gridOk && editsOk;
            for (auto* child : territoryGrid.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Territories...")
                    button->onClick();
            auto* gridDialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            gridOk = gridOk && gridDialog != nullptr;
            if (gridDialog != nullptr)
            {
                juce::TextButton* apply = nullptr;
                int count = 0;
                bool originalShown = false, copyShown = false;
                auto& picker = *gridDialog->getContentComponent();
                const auto snapshot = picker.createComponentSnapshot (picker.getLocalBounds());
                for (auto* child : gridDialog->getContentComponent()->getChildren())
                    if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child))
                    {
                        ++count;
                        const auto number = toggle->getButtonText().getIntValue();
                        const auto tile = toggle->getBounds();
                        const auto swatch = snapshot.getPixelAt (tile.getCentreX(), tile.getBottom() - 2);
                        if (number == 2)
                            originalShown = toggle->getTooltip().contains ("Material 19")
                                && toggle->getTooltip().contains ("Original contour")
                                && swatch == compositionlab::materialColour (19);
                        if (number == 128)
                            copyShown = toggle->getTooltip().contains ("Material 12")
                                && toggle->getTooltip().contains ("Contour from 1")
                                && swatch == compositionlab::materialColour (12);
                        toggle->setToggleState (number == 2 || number == 128, juce::dontSendNotification);
                    }
                    else if (auto* button = dynamic_cast<juce::TextButton*> (child);
                             button != nullptr && button->getButtonText() == "Apply")
                        apply = button;
                gridOk = gridOk && count == 128 && apply != nullptr && originalShown && copyShown;
                if (apply != nullptr)
                    apply->onClick();
                else
                    gridDialog->exitModalState (0);
            }
            const auto* gridNotes = territoryGrid.previewEvents();
            gridOk = gridOk && gridNotes != nullptr && gridNotes->size() == 16
                && territoryGrid.getParameterListForTest ("imageContourActiveTerritories") == juce::StringArray {"2", "128"}
                && std::count_if (gridNotes->begin(), gridNotes->end(),
                                  [] (const auto& event) { return event.materialId == 12; }) == 8
                && std::count_if (gridNotes->begin(), gridNotes->end(),
                                  [] (const auto& event) { return event.materialId == 19; }) == 8
                && territoryGrid.setParameterChoice ("imageContourOutput", "point-cloud");
            const auto* gridCloud = territoryGrid.preview();
            gridOk = gridOk && gridCloud != nullptr && gridCloud->objectPoints.size() == 16
                && std::count_if (gridCloud->objectPoints.begin(), gridCloud->objectPoints.end(), [] (const auto& point)
                { return point.z == 127.5 / 128 && std::abs (point.y - (1.0 - (1.0 + 0.5 / 128) / 3)) < 1e-10; }) == 8;
            const auto gridHash = territoryGrid.previewHashForTest();
            gridOk = gridOk && territoryGrid.setParameterList ("imageContourActiveTerritories", {"129"})
                && territoryGrid.statusTextForTest().contains ("configured contour levels")
                && territoryGrid.previewHashForTest() == gridHash
                && territoryGrid.setParameterList ("imageContourActiveTerritories", {"2", "128"});
            juce::TemporaryFile gridSettings (".json");
            gridOk = gridOk && territoryGrid.saveGeneratorSettingsForTest (gridSettings.getFile())
                && territoryGrid.setParameterList ("imageContourActiveTerritories", {"2"})
                && territoryGrid.previewHashForTest() != gridHash
                && territoryGrid.loadGeneratorSettingsForTest (gridSettings.getFile())
                && territoryGrid.previewHashForTest() == gridHash
                && undoTerritoryEdit != nullptr && ! undoTerritoryEdit->isEnabled();

            std::string checkerboard = "32 32";
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 32; ++x)
                    checkerboard += (x + y) % 2 == 0 ? " 0" : " 1";
            using guerrero::generator::GeneratorParam;
            guerrero::generator::GeneratorParams denseTerritories {
                {"levels", GeneratorParam::makeInteger (128)},
                {"contourGrid", GeneratorParam::makeText (std::move (checkerboard))},
                {"imageContourOutput", GeneratorParam::makeText ("point-cloud")}
            };
            const guerrero::generator::ImageContoursGenerator imageContours;
            const auto denseCloud = imageContours.generate (denseTerritories, 0);
            denseTerritories["imageContourOutput"] = GeneratorParam::makeText ("score");
            const auto denseScore = imageContours.generate (denseTerritories, 0);
            denseTerritories["imageContourActiveTerritories"] = GeneratorParam::makeText ("128");
            const auto isolated = imageContours.generate (denseTerritories, 0);
            gridOk = gridOk && ! denseCloud.success && denseCloud.material.empty()
                && denseCloud.error.find ("point limit") != std::string::npos
                && ! denseScore.success && denseScore.material.empty()
                && denseScore.error.find ("event limit") != std::string::npos
                && isolated.success && ! isolated.material.events.empty();
            if (! gridOk)
                std::cout << "FAIL 128-territory selection, copy, settings or output limits\n";
            territoryOk = territoryOk && gridOk;

            juce::TemporaryFile territorySettings (".json");
            const auto territoryFile = territorySettings.getFile();
            territoryOk = territoryOk && imagePanel.saveGeneratorSettingsForTest (territoryFile);
            const auto contents = juce::JSON::parse (territoryFile.loadFileAsString());
            territoryOk = territoryOk && contents["imagePgm"].isString()
                && contents["parameters"]["path"].toString().isEmpty();
            GeneratorLabPanel restored;
            restored.selectGenerator ("image-contours");
            territoryOk = territoryOk && pgm.deleteFile() && restored.loadGeneratorSettingsForTest (territoryFile)
                && restored.previewHashForTest() == copiedHash
                && restored.getParameterListForTest ("imageContourCopies") == juce::StringArray {"2,1"}
                && restored.getParameterListForTest ("imageContourPalette") == juce::StringArray {"1,12", "2,17"}
                && restored.getParameterNumberForTest ("imageContourCopyLow") == 82
                && restored.getParameterNumberForTest ("imageContourCopyHigh") == 84;
            const auto embedded = contents["imagePgm"];
            restored.setComposition (&contourDocument.composition());
            bool passageOk = restored.setParameterChoice ("imageContourOutput", "score");
            const auto sentHash = restored.previewHashForTest();
            const auto undoCount = contourDocument.undoCount();
            restored.onDocumentChanged = [&contourDocument] (const juce::String& label)
            {
                std::string error;
                contourDocument.commitEdited (label.toStdString(), error);
            };
            restored.sendToDocumentForTest();
            const auto sent = guerrero::saveComposition (contourDocument.composition());
            auto loaded = sent.success ? guerrero::loadComposition (sent.text) : guerrero::CompositionLoadResult {};
            passageOk = passageOk && loaded.success && loaded.composition.events.size() == 8
                && loaded.composition.generatorPassages.size() == 1
                && std::all_of (loaded.composition.events.begin(), loaded.composition.events.end(),
                                [] (const auto& note) { return note.pitch->value == 84; })
                && contourDocument.undoCount() == undoCount + 1;
            if (passageOk)
            {
                const auto& passage = loaded.composition.generatorPassages.front();
                GeneratorLabPanel replay;
                replay.setComposition (&loaded.composition);
                passageOk = passage.recipe.params.count ("contourGrid") == 1
                    && passage.recipe.params.count ("path") == 0
                    && replay.replayPassageForTest (0) && replay.previewHashForTest() == sentHash
                    && replay.previewEvents() != nullptr
                    && guerrero::hashEventList (*replay.previewEvents()) == passage.eventHash;
                replay.sendToDocumentForTest();
                passageOk = passageOk && loaded.composition.events.size() == 8
                    && contourDocument.undo() && contourDocument.composition().generatorPassages.empty();
            }
            territoryOk = territoryOk && restored.setParameterChoice ("imageContourOutput", "point-cloud");
            if (auto* object = contents.getDynamicObject())
                object->setProperty ("imagePgm", "invalid!");
            territoryOk = territoryOk && territoryFile.replaceWithText (juce::JSON::toString (contents))
                && ! restored.loadGeneratorSettingsForTest (territoryFile)
                && restored.previewHashForTest() == copiedHash;
            if (auto* parameters = contents["parameters"].getDynamicObject())
                parameters->setProperty ("imageContourTerritory", 3);
            if (auto* object = contents.getDynamicObject())
                object->setProperty ("imagePgm", embedded);
            territoryOk = territoryOk && territoryFile.replaceWithText (juce::JSON::toString (contents))
                && ! restored.loadGeneratorSettingsForTest (territoryFile)
                && restored.previewHashForTest() == copiedHash
                && restored.saveGeneratorSettingsForTest (territoryFile)
                && juce::JSON::parse (territoryFile.loadFileAsString())["imagePgm"] == embedded;
            std::cout << (territoryOk ? "Image territories: colour and contour copy, pitch ranges, filters and portable recipes"
                                     : "FAIL image contour territory workflow") << '\n';
            std::cout << (passageOk ? "Image contours: saved passage replays without the source image"
                                    : "FAIL image contour passage replay") << '\n';
            ok = ok && territoryOk && passageOk;

            std::cout << (cloudOk ? "Image contours: luminance planes, Station transfer, OBJ/PLY and score transposition"
                                  : "FAIL image contour 3D workflow") << '\n';
            ok = ok && cloudOk;

            std::cout << (ok ? "Contour modes: repeatable Turbulence, Filaments, voice limit and score reload"
                             : "FAIL Turbulence or Filaments contour workflow") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-growth-check"))
        {
            auto panel = std::make_unique<GeneratorLabPanel>();
            panel->selectGenerator ("l-system");
            bool ok = panel->setParameterList ("rules", {"F=FFF"})
                      && panel->setParameterNumber ("iterations", 1)
                      && panel->setParameterChoice ("growthAxes", "zyx")
                      && panel->setParameterText ("localRulesW", "(45)F");
            panel->reserveRulesForTest();
            const auto baseline = panel->previewHashForTest();
            ok = ok && panel->growRulesForTest()
                 && panel->getParameterListForTest ("rules") == juce::StringArray {"F=F[+PRF]F[-QSF]F[+PRF]"}
                 && panel->previewEvents() != nullptr && panel->previewEvents()->size() == 6
                 && panel->previewHashForTest() != baseline;
            panel->restoreRulesForTest();
            ok = ok && panel->previewHashForTest() == baseline
                 && panel->getParameterListForTest ("rules") == juce::StringArray {"F=FFF"}
                 && panel->setParameterBoolean ("growthAvoidFirst", true)
                 && panel->setParameterBoolean ("growthLastBranch", false)
                 && panel->setParameterBoolean ("growthAlternateSides", false)
                 && panel->setParameterNumber ("growthIterations", 2)
                 && panel->growRulesForTest()
                 && panel->getParameterListForTest ("rules")
                        == juce::StringArray {"F=FF[+PRF][+PRF[+PRF]]F"}
                 && panel->previewEvents() != nullptr && panel->previewEvents()->size() == 6;
            panel->restoreRulesForTest();
            ok = ok && panel->setParameterBoolean ("growthAvoidFirst", false)
                 && panel->setParameterBoolean ("growthLastBranch", true)
                 && panel->setParameterBoolean ("growthAlternateSides", true)
                 && panel->setParameterNumber ("growthIterations", 1)
                 && panel->setParameterChoice ("growthAlternateAxes", "y")
                 && panel->setParameterChoice ("growthReverseAxes", "zx")
                 && panel->growRulesForTest()
                 && panel->getParameterListForTest ("rules") == juce::StringArray {"F=F[-PSF]F[-QSF]F[-PSF]"};

            using guerrero::generator::GeneratorParam;
            using guerrero::generator::LSystemGenerator;
            guerrero::generator::GeneratorParams recipe {
                {"rules", GeneratorParam::makeText ("")},
                {"axiom", GeneratorParam::makeText ("W")},
                {"localRulesW", GeneratorParam::makeText ("?45?F")},
                {"iterations", GeneratorParam::makeInteger (1)}
            };
            const auto error = LSystemGenerator::growRules (recipe);
            ok = ok && error.empty() && recipe.at ("localRulesW").text == "?45?F[+F]"
                 && recipe.at ("rules").text.empty();
            recipe["growthAlternateAxes"] = GeneratorParam::makeText ("zz");
            const auto invalidAxes = LSystemGenerator::growRules (recipe);
            ok = ok && ! invalidAxes.empty() && recipe.at ("localRulesW").text == "?45?F[+F]";
            recipe.erase ("growthAlternateAxes");
            recipe["localRulesW"] = GeneratorParam::makeText ("F{");
            const auto invalid = LSystemGenerator::growRules (recipe);
            ok = ok && ! invalid.empty() && recipe.at ("localRulesW").text == "F{";
            recipe = {{"rules", GeneratorParam::makeText ("F=FF")},
                      {"iterations", GeneratorParam::makeInteger (6)},
                      {"growthIterations", GeneratorParam::makeInteger (6)}};
            const auto overflow = LSystemGenerator::growRules (recipe);
            ok = ok && overflow.find ("expands beyond the limit") != std::string::npos
                 && recipe.at ("rules").text == "F=FF";

            recipe = {{"rules", GeneratorParam::makeText ("")},
                      {"axiom", GeneratorParam::makeText ("F+W")},
                      {"localRulesW", GeneratorParam::makeText ("F+X")},
                      {"localRulesX", GeneratorParam::makeText ("F+F")},
                      {"angleDegrees", GeneratorParam::makeNumber (30)},
                      {"iterationAngleDegrees", GeneratorParam::makeNumber (-10)},
                      {"iterations", GeneratorParam::makeInteger (2)}};
            guerrero::generator::LSystemDrawing drawing;
            const LSystemGenerator engine;
            const auto headingMatches = [&] (size_t index, double degrees)
            {
                const auto& segment = drawing.segments[index];
                const auto heading = std::atan2 (segment.to.y - segment.from.y, segment.to.x - segment.from.x);
                return std::abs (heading * 180.0 / juce::MathConstants<double>::pi - degrees) < 1e-8;
            };
            bool anglesOk = engine.draw (recipe, 0, drawing).empty() && drawing.segments.size() == 4
                && headingMatches (0, 90) && headingMatches (1, 120)
                && headingMatches (2, 140) && headingMatches (3, 150);
            recipe["localRulesX"] = GeneratorParam::makeText ("[(60)+F]-F");
            anglesOk = anglesOk && engine.draw (recipe, 0, drawing).empty() && drawing.segments.size() == 4
                && headingMatches (2, -160) && headingMatches (3, 130);
            recipe["lsystemPlusRight"] = GeneratorParam::makeBoolean (true);
            anglesOk = anglesOk && engine.draw (recipe, 0, drawing).empty() && drawing.segments.size() == 4
                && headingMatches (0, 90) && headingMatches (1, 60)
                && headingMatches (2, -20) && headingMatches (3, 50);
            recipe.erase ("lsystemPlusRight");
            recipe["localRulesX"] = GeneratorParam::makeText ("A");
            recipe["graftA"] = GeneratorParam::makeText ("+F");
            recipe["graftRestartAngles"] = GeneratorParam::makeBoolean (true);
            anglesOk = anglesOk && engine.draw (recipe, 0, drawing).empty() && drawing.segments.size() == 3
                && headingMatches (2, 100);
            recipe["lsystemPlusRight"] = GeneratorParam::makeBoolean (true);
            anglesOk = anglesOk && engine.draw (recipe, 0, drawing).empty() && drawing.segments.size() == 3
                && headingMatches (2, 80);
            recipe["iterationAngleDegrees"] = GeneratorParam::makeNumber (181);
            anglesOk = anglesOk && ! engine.draw (recipe, 0, drawing).empty();

            juce::TemporaryFile angleSettings (".json");
            anglesOk = anglesOk && panel->setParameterNumber ("iterationAngleDegrees", -10);
            const auto angleHash = panel->previewHashForTest();
            anglesOk = anglesOk && panel->saveGeneratorSettingsForTest (angleSettings.getFile())
                && panel->setParameterNumber ("iterationAngleDegrees", 10)
                && panel->previewHashForTest() != angleHash
                && panel->loadGeneratorSettingsForTest (angleSettings.getFile())
                && panel->getParameterNumberForTest ("iterationAngleDegrees") == -10
                && panel->previewHashForTest() == angleHash;
            if (! anglesOk)
                std::cout << "FAIL L-system angle growth per rewrite generation\n";
            ok = ok && anglesOk;
            std::cout << (ok ? "L-system growth: per-axis branches, rule recovery and angle growth per generation"
                             : "FAIL L-system tree growth or rule recovery") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-models-check"))
        {
            GeneratorLabPanel panel;
            panel.setSize (390, 650);
            panel.selectGenerator ("l-system");
            auto* previous = findLabButton (panel, "<");
            auto* next = findLabButton (panel, ">");
            const bool emptyNavigation = previous != nullptr && next != nullptr
                && ! previous->isEnabled() && ! next->isEnabled()
                && ! previous->getBounds().isEmpty() && ! next->getBounds().isEmpty();
            const juce::TemporaryFile destination (".txt");
            const auto file = destination.getFile();
            const auto defaultHash = panel.previewHashForTest();
            const juce::TemporaryFile threePassSettings (".json");
            const bool radial = panel.loadGrammarPresetForTest (3, true)
                && panel.getParameterNumberForTest ("lsystemObjects") == 5
                && panel.getParameterNumberForTest ("lsystemAdvanceZ") == 72
                && panel.writeExpandedGrammarForTest (file) && file.loadFileAsString().length() == 2925
                && panel.previewEvents() && panel.previewEvents()->size() == 5120;
            const auto radialHash = panel.previewHashForTest();
            bool radialSummary = false;
            if (auto* work = findLabButton (panel, "Work L-system..."))
                work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent()))
            {
                for (auto* child : dialog->getContentComponent()->getChildren())
                    if (auto* label = dynamic_cast<juce::Label*> (child);
                        label && label->getTitle() == "L-system work summary")
                        radialSummary = label->getText().contains ("5125 points / 5 objects")
                            && label->getText().contains ("5120 segments");
                Station3DView* radialView = nullptr;
                juce::ComboBox* colours = nullptr;
                for (auto* child : dialog->getContentComponent()->getChildren())
                {
                    if (auto* view = dynamic_cast<Station3DView*> (child)) radialView = view;
                    if (child->getTitle() == "L-system drawing colours") colours = dynamic_cast<juce::ComboBox*> (child);
                }
                radialSummary = radialSummary && radialView && radialView->segmentColour && colours
                    && colours->getText() == "Branch depth";
                const size_t sample[] {0, 1, 3, 11, 27, 91, 219, 731};
                for (int depth = 0; radialSummary && depth < 8; ++depth)
                    for (size_t offset = 0; offset < 5120; offset += 1024)
                        radialSummary = radialSummary && radialView->segmentColour (offset + sample[depth])
                            == compositionlab::materialColour (depth + 1);
                if (radialSummary)
                {
                    const auto centre = radialView->getLocalBounds().toFloat().getCentre();
                    const auto guidesAt = [radialView] (juce::Point<float> expected)
                    {
                        const auto origin = radialView->projectPointForTest ({});
                        const auto image = radialView->createComponentSnapshot (radialView->getLocalBounds());
                        return origin.getDistanceFrom (expected) < 0.01f
                            && image.getPixelAt (juce::roundToInt (origin.x), 10) == juce::Colour (0xff706d46)
                            && image.getPixelAt (10, juce::roundToInt (origin.y)) == juce::Colour (0xff456039);
                    };
                    for (auto plane : {Station3DView::AxisView::XZ, Station3DView::AxisView::YZ, Station3DView::AxisView::XY})
                    {
                        radialView->setAxisView (plane);
                        radialSummary = radialSummary && guidesAt (centre);
                    }
                    radialView->setZoom (0.75);
                    radialView->setPan ({7, -5});
                    radialSummary = radialSummary && guidesAt (centre + juce::Point<float> {7, -5});
                }
                radialSummary = radialSummary && panel.previewHashForTest() == radialHash;
                dialog->exitModalState (0);
            }
            if (! radialSummary)
                std::cout << "FAIL five-object tree work view count, depth colours or origin guides\n";
            const juce::TemporaryFile radialFile (".json");
            bool presetsOk = radial && radialSummary && panel.saveGeneratorSettingsForTest (radialFile.getFile())
                && panel.loadGrammarPresetForTest (1) && panel.getParameterNumberForTest ("lsystemObjects") == 1
                && panel.loadGeneratorSettingsForTest (radialFile.getFile()) && panel.previewHashForTest() == radialHash
                && panel.setParameterText ("localRulesW", "F")
                && panel.setParameterNumber ("stepNoise", 0.25)
                && panel.setParameterNumber ("globalRotateX", 35)
                && panel.loadGrammarPresetForTest (1)
                && panel.getParameterNumberForTest ("growthIterations") == 0
                && panel.getParameterBooleanForTest ("growthAvoidFirst")
                && panel.getParameterBooleanForTest ("growthLastBranch")
                && panel.growRulesForTest()
                && panel.getParameterBooleanForTest ("lsystemPlusRight")
                && panel.getParameterNumberForTest ("stepNoise") == 0
                && panel.getParameterNumberForTest ("globalRotateX") == 0
                && panel.getParameterNumberForTest ("stepLength") == 10
                && panel.getParameterNumberForTest ("iterations") == 1
                && panel.getParameterNumberForTest ("angleDegrees") == 45
                && std::abs (panel.getParameterNumberForTest ("branchContractor") - 0.618) < 1e-8
                && panel.writeExpandedGrammarForTest (file)
                && file.loadFileAsString() == "F[+F[--F]-F]+[F[+F[--F]-F]-F[+F[--F]-F]]"
                && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 12
                && panel.loadGrammarPresetForTest (3)
                && panel.writeExpandedGrammarForTest (file)
                && panel.previewEvents() && panel.previewEvents()->size() == 192;
            // All six display lines transcribed from 181359, excluding visual wraps.
            const auto expanded = file.loadFileAsString();
            const auto threePassHash = panel.previewHashForTest();
            presetsOk = presetsOk && expanded.length() == 700
                && (juce::uint64) expanded.hashCode64() == 0xe785b3821a6915e6ULL
                && panel.getParameterBooleanForTest ("lsystemPlusRight")
                && panel.saveGeneratorSettingsForTest (threePassSettings.getFile())
                && panel.setParameterBoolean ("lsystemPlusRight", false)
                && panel.previewHashForTest() != threePassHash
                && panel.setParameterNumber ("stepLength", 0.005)
                && panel.getParameterNumberForTest ("stepLength") == 0.005
                && panel.setParameterNumber ("growthIterations", 2)
                && panel.loadGeneratorSettingsForTest (threePassSettings.getFile())
                && panel.getParameterNumberForTest ("growthIterations") == 0
                && panel.getParameterBooleanForTest ("lsystemPlusRight")
                && panel.getParameterNumberForTest ("stepLength") == 10
                && panel.previewHashForTest() == threePassHash
                && panel.loadGrammarPresetForTest (0)
                && panel.setParameterBoolean ("lsystemPlusRight", false)
                && panel.setParameterNumber ("stepLength", 0.1)
                && panel.getParameterNumberForTest ("iterations") == 3
                && panel.setParameterNumber ("angleDegrees", 25)
                && panel.setParameterNumber ("branchContractor", 1)
                && panel.previewHashForTest() == defaultHash;
            if (! presetsOk)
                std::cout << "FAIL Campos Example 1 or reset to Lab grammar defaults\n";
            bool ok = panel.setParameterText ("axiom", "W")
                      && panel.setParameterList ("rules", {"F=FF"})
                      && panel.setParameterText ("localRulesW", "?45?+F")
                      && panel.setParameterNumber ("iterations", 2)
                      && panel.setParameterList ("lsystemSymbolInstruments", {"F,8,4"})
                      && panel.setParameterList ("lsystemSectionVoices", {"F,2,duet,4,6"})
                      && panel.addGrammarModelForTest()
                      && panel.writeExpandedGrammarForTest (file)
                      && file.loadFileAsString() == "?45?+FF"
                      && panel.setParameterText ("localRulesW", "F{")
                      && ! panel.addGrammarModelForTest()
                      && ! panel.writeExpandedGrammarForTest (file)
                      && file.loadFileAsString() == "?45?+FF";
            ok = ok && panel.setParameterText ("axiom", "F")
                 && panel.setParameterText ("localRulesW", "")
                 && panel.setParameterNumber ("iterations", 1)
                 && panel.setParameterList ("lsystemSymbolInstruments", {"F,1"})
                 && panel.setParameterList ("lsystemSectionVoices", {})
                 && panel.addGrammarModelForTest()
                 && panel.setParameterNumber ("durationBeats", 9)
                 && panel.loadGrammarModelForTest (0)
                 && panel.getParameterListForTest ("lsystemSymbolInstruments") == juce::StringArray {"F,8,4"}
                 && panel.getParameterListForTest ("lsystemSectionVoices") == juce::StringArray {"F,2,duet,4,6"}
                 && panel.getParameterNumberForTest ("durationBeats") == 9
                 && panel.getParameterNumberForTest ("iterations") == 2;
            const bool navigationOk = ok && emptyNavigation && ! previous->isEnabled() && next->isEnabled();
            if (navigationOk)
                next->onClick();
            const bool reachedLast = navigationOk && previous->isEnabled() && ! next->isEnabled()
                && panel.getParameterNumberForTest ("iterations") == 1;
            if (reachedLast)
                previous->onClick();
            ok = reachedLast && ! previous->isEnabled() && next->isEnabled()
                 && panel.getParameterNumberForTest ("iterations") == 2
                 && panel.removeGrammarModelForTest (0)
                 && panel.writeExpandedGrammarForTest (file)
                 && file.loadFileAsString() == "?45?+FF"
                 && previous->isEnabled() && next->isEnabled()
                 && panel.loadGrammarModelForTest (0)
                 && ! previous->isEnabled() && ! next->isEnabled()
                 && ! panel.loadGrammarModelForTest (1)
                 && panel.writeExpandedGrammarForTest (file)
                 && file.loadFileAsString() == "FF";
            ok = ok && presetsOk;
            std::cout << (ok ? "L-system models: Campos Example 1, grammar reset, session model navigation and text export"
                             : "FAIL L-system models or expanded text export") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-rules-check"))
        {
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::GeneratorParams;
            using guerrero::generator::LSystemGenerator;
            LSystemGenerator engine;
            auto panel = std::make_unique<GeneratorLabPanel>();
            panel->setSize (420, 680);
            panel->selectGenerator ("l-system");
            const auto prior = panel->previewHashForTest();
            const auto editGrammar = [&] (bool commit)
            {
                auto* open = findLabButton (*panel, "Build L-system...");
                if (! open || open->getBounds().isEmpty())
                    return false;
                open->onClick();
                auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
                if (! dialog)
                    return false;
                auto& editor = *dialog->getContentComponent();
                const auto field = [&] (juce::String title) -> juce::TextEditor*
                {
                    for (auto* child : editor.getChildren())
                        if (child->getTitle() == title)
                            return dynamic_cast<juce::TextEditor*> (child);
                    return nullptr;
                };
                auto* production = field ("Rules");
                auto* axiom = field ("Axiom");
                auto* w = field ("W");
                auto* output = field ("Expanded axiom");
                auto* work = findLabButton (editor, "Work");
                auto* apply = findLabButton (editor, "Apply");
                auto* cancel = findLabButton (editor, "Cancel");
                auto* passes = editor.findChildWithID ("iterations");
                auto* count = dynamic_cast<juce::ComboBox*> (passes);
                if (! production || ! axiom || ! w || ! output || ! work || ! apply || ! cancel || ! count)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                auto* example = findLabButton (editor, "Campos Example 1");
                auto* defaults = findLabButton (editor, "Default grammar");
                auto* alphabet = findLabButton (editor, "Alphabet");
                auto* validate = findLabButton (editor, "Validate axiom");
                auto* guide = field ("L-system alphabet");
                if (! example || ! defaults || ! alphabet || ! validate || ! guide)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                w->setText ("FF", false);
                axiom->setText ("FW", false);
                defaults->onClick();
                bool valid = w->getText().isEmpty() && axiom->getText() == "F" && count->getSelectedId() == 4;
                example->onClick();
                validate->onClick();
                valid = valid && production->getText() == "F[+F[--F]-F]" && axiom->getText() == "F+[F-F]"
                    && count->getSelectedId() == 2 && output->getText().length() == 40;
                alphabet->onClick();
                valid = valid && guide->isVisible() && guide->isReadOnly() && ! output->isVisible()
                    && guide->getText().contains ("From Campos");
                count->setSelectedId (4, juce::sendNotificationSync);
                work->onClick();
                valid = valid && output->isVisible() && ! guide->isVisible() && output->isReadOnly() && output->getText().length() == 700
                    && (juce::uint64) output->getText().hashCode64() == 0xe785b3821a6915e6ULL
                    && panel->previewHashForTest() == prior;
                auto* add = findLabButton (editor, "Add model");
                auto* remove = findLabButton (editor, "Remove model");
                auto* nextModel = findLabButton (editor, ">");
                auto* previousModel = findLabButton (editor, "<");
                auto* saveText = findLabButton (editor, "Save resulting text");
                if (! add || ! remove || ! previousModel || ! nextModel || ! saveText)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                const juce::TemporaryFile draftFile (".txt");
                valid = valid && ! remove->isEnabled() && ! previousModel->isEnabled() && ! nextModel->isEnabled()
                    && ! saveText->getBounds().isEmpty()
                    && GeneratorLabPanel::saveDraftForTest (editor, draftFile.getFile())
                    && draftFile.getFile().getSize() == 700
                    && draftFile.getFile().loadFileAsString() == output->getText();
                add->onClick();
                count->setSelectedId (2, juce::sendNotificationSync);
                add->onClick();
                valid = valid && previousModel->isEnabled() && ! nextModel->isEnabled();
                previousModel->onClick();
                valid = valid && count->getSelectedId() == 4 && output->getText().length() == 700;
                nextModel->onClick();
                valid = valid && count->getSelectedId() == 2 && output->getText().length() == 40;
                remove->onClick();
                valid = valid && ! remove->isEnabled() && output->getText().length() == 40;
                previousModel->onClick();
                w->setText ("F{", false);
                add->onClick();
                valid = valid && ! previousModel->isEnabled() && ! nextModel->isEnabled()
                    && ! GeneratorLabPanel::saveDraftForTest (editor, draftFile.getFile())
                    && (juce::uint64) draftFile.getFile().loadFileAsString().hashCode64() == 0xe785b3821a6915e6ULL;
                apply->onClick();
                if (juce::Component::getCurrentlyModalComponent() != dialog)
                    return false;
                valid = valid && output->getText().isEmpty() && panel->previewHashForTest() == prior;
                w->setText ("+F", false);
                axiom->setText ("FW", false);
                count->setSelectedId (2, juce::sendNotificationSync);
                work->onClick();
                valid = valid && output->getText() == "F[+F[--F]-F]+F";
                auto* grow = findLabButton (editor, "Grow");
                auto* reserve = findLabButton (editor, "Reserve rules");
                auto* restore = findLabButton (editor, "Return to reserved");
                auto* skip = findLabButton (editor, "Avoid first branch");
                auto* z = dynamic_cast<juce::ToggleButton*> (editor.findChildWithID ("growthAxesZ"));
                auto* y = dynamic_cast<juce::ToggleButton*> (editor.findChildWithID ("growthAxesY"));
                auto* reverseY = dynamic_cast<juce::ToggleButton*> (editor.findChildWithID ("growthReverseAxesY"));
                if (! grow || ! reserve || ! restore || ! skip || ! z || ! y || ! reverseY)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                auto* growth = dynamic_cast<juce::ComboBox*> (editor.findChildWithID ("growthIterations"));
                auto* alternateY = dynamic_cast<juce::ToggleButton*> (editor.findChildWithID ("growthAlternateAxesY"));
                if (! growth || ! alternateY)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                valid = valid && growth->getSelectedItemIndex() == 0 && skip->getToggleState()
                    && z->getToggleState() && ! y->getToggleState() && ! alternateY->getToggleState();
                grow->onClick();
                valid = valid && ! restore->isEnabled() && w->getText() == "+F"
                    && output->getText() == "F[+F[--F]-F]+F";
                growth->setSelectedItemIndex (1, juce::sendNotificationSync);
                skip->setToggleState (false, juce::sendNotificationSync);
                alternateY->setToggleState (true, juce::sendNotificationSync);
                z->setToggleState (false, juce::sendNotificationSync);
                valid = valid && ! grow->isEnabled() && ! apply->isEnabled();
                z->setToggleState (true, juce::sendNotificationSync);
                y->setToggleState (true, juce::sendNotificationSync);
                reverseY->setToggleState (true, juce::sendNotificationSync);
                production->setText ("FFF", false);
                grow->onClick();
                valid = valid && restore->isEnabled() && w->getText() == "+F[+QF]"
                    && production->getText() == "F[+QF]F[-PF]F[+QF]";
                axiom->setText ("WF", false);
                restore->onClick();
                valid = valid && output->getText() == "+FFFF" && axiom->getText() == "WF"
                    && production->getText() == "FFF" && w->getText() == "+F";
                production->setText ("FF", false);
                reserve->onClick();
                skip->setToggleState (true, juce::sendNotificationSync);
                grow->onClick();
                valid = valid && output->getText() == "+FFF[+QF]" && panel->previewHashForTest() == prior;
                production->setText ("F{", false);
                grow->onClick();
                valid = valid && production->getText() == "F{" && restore->isEnabled();
                restore->onClick();
                valid = valid && output->getText() == "+FFF";
                grow->onClick();
                (commit ? apply : cancel)->onClick();
                return valid;
            };
            const bool buildOk = editGrammar (false) && panel->previewHashForTest() == prior
                && editGrammar (true) && panel->previewHashForTest() != prior
                && panel->getParameterListForTest ("rules") == juce::StringArray {"F=FF[+QF]"}
                && panel->getParameterBooleanForTest ("growthAvoidFirst")
                && panel->previewEvents() && panel->previewEvents()->size() == 4;
            panel->restoreRulesForTest();
            const bool recoveryOk = panel->getParameterListForTest ("rules") == juce::StringArray {"F=FF"}
                && panel->previewEvents() && panel->previewEvents()->size() == 3
                && panel->growRulesForTest()
                && panel->getParameterListForTest ("rules") == juce::StringArray {"F=FF[+QF]"};
            if (! buildOk)
                std::cout << "FAIL Build L-system grammar preview, validation, cancel or apply\n";
            bool ok = buildOk && recoveryOk && panel->loadGrammarModelForTest (0)
                      && ! panel->loadGrammarModelForTest (1) && panel->previewEvents()
                      && panel->previewEvents()->size() == 192
                      && panel->setParameterNumber ("iterations", 3)
                      && panel->setParameterList ("rules", {})
                      && panel->setParameterText ("axiom", "FWX>Y<Z")
                      && panel->setParameterText ("localRulesW", "(45)+F")
                      && panel->setParameterText ("localRulesX", "?60?PF")
                      && panel->setParameterText ("localRulesY", "{-75}RF")
                      && panel->setParameterText ("localRulesZ", "[-FF]")
                      && panel->validateGrammarForTest (true) == "Rules are valid."
                      && panel->validateGrammarForTest (false) == "Expanded axiom is valid.";
            const auto expanded = engine.generate (GeneratorParams {
                {"rules", GeneratorParam::makeText ("")},
                {"axiom", GeneratorParam::makeText ("F(45)+F\xc2\xbf" "60?PF>{-75}RF<[-FF]")}
            }, 12345);
            ok = ok && expanded.success && expanded.material.events.size() == 6
                 && panel->previewHashForTest() == expanded.provenance.outputHash;
            ok = ok && panel->setParameterNumber ("branchContractor", 0.618)
                 && std::abs (panel->getParameterNumberForTest ("branchContractor") - 0.618) < 1e-10
                 && panel->previewHashForTest() != expanded.provenance.outputHash;

            const auto branched = engine.generate (GeneratorParams {
                {"rules", GeneratorParam::makeText ("")}, {"axiom", GeneratorParam::makeText ("F[(90)+FF]+F")}
            }, 12345);
            const auto restored = engine.generate (GeneratorParams {
                {"rules", GeneratorParam::makeText ("")}, {"axiom", GeneratorParam::makeText ("F[(90)+FF](25)+F")}
            }, 12345);
            ok = ok && branched.success && restored.success
                 && branched.provenance.outputHash == restored.provenance.outputHash;
            struct AngleCase { const char* axiom; const char* inlineAxiom; const char* parameter; };
            const AngleCase angles[] {
                {"F+FF", "(75)F+FF", "angleDegrees"},
                {"FPFF", "?75?FPFF", "phiDegrees"},
                {"FRFF", "{75}FRFF", "xAngleDegrees"}
            };
            for (const auto& test : angles)
            {
                GeneratorParams parameters {{"rules", GeneratorParam::makeText ("")},
                                            {"axiom", GeneratorParam::makeText (test.axiom)}};
                const auto baseline = engine.generate (parameters, 12345);
                parameters[test.parameter] = GeneratorParam::makeNumber (75);
                const auto fixed = engine.generate (parameters, 12345);
                parameters.erase (test.parameter);
                parameters["axiom"] = GeneratorParam::makeText (test.inlineAxiom);
                const auto assigned = engine.generate (parameters, 12345);
                ok = ok && baseline.success && fixed.success && assigned.success
                     && assigned.provenance.outputHash != baseline.provenance.outputHash
                     && assigned.provenance.outputHash == fixed.provenance.outputHash;
            }
            ok = ok && panel->setParameterText ("localRulesW", "(+oops)+F")
                 && panel->validateGrammarForTest (true).contains ("local rule W: angle needs a number")
                 && panel->setParameterText ("localRulesW", "(45)+F")
                 && panel->setParameterList ("rules", {"W=F"})
                 && panel->validateGrammarForTest (true).contains ("already defined")
                 && panel->setParameterList ("rules", {})
                 && panel->setParameterText ("axiom", "F<")
                 && panel->validateGrammarForTest (false).contains ("restore without a save")
                 && panel->setParameterText ("axiom", "F{12")
                 && panel->validateGrammarForTest (false).contains ("unclosed angle");

            if (auto* guide = findLabButton (*panel, "Grammar guide"))
                guide->onClick();
            juce::DocumentWindow* guideWindow = nullptr;
            for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                if (auto* window = dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (i));
                    window != nullptr && window->getName() == "L-system grammar guide")
                    guideWindow = window;
            const auto* guideText = guideWindow != nullptr
                ? dynamic_cast<juce::TextEditor*> (guideWindow->getContentComponent()) : nullptr;
            constexpr auto example = "F[+F]-F";
            bool guideOk = guideWindow != nullptr && guideWindow->isVisible()
                && guideText != nullptr && guideText->isReadOnly() && guideText->getText().contains (example)
                && panel->validateGrammarForTest (false).contains ("unclosed angle")
                && panel->setParameterNumber ("iterations", 0) && panel->setParameterText ("axiom", example)
                && panel->previewEvents() != nullptr && panel->previewEvents()->size() == 3
                && guideWindow->isVisible();
            if (guideWindow != nullptr)
            {
                panel->selectGenerator ("fractal-scape");
                guideOk = guideOk && ! guideWindow->isVisible();
            }
            if (! guideOk)
                std::cout << "FAIL L-system grammar guide or its example\n";
            ok = ok && guideOk;
            std::cout << (ok ? "L-system: W–Z expansion, three angle axes, branch contraction, validation and grammar guide"
                             : "FAIL L-system local rules or angle controls") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-rotation-check"))
        {
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::LSystemGenerator;
            const LSystemGenerator engine;
            guerrero::generator::GeneratorParams recipe {
                {"rules", GeneratorParam::makeText ("")},
                {"axiom", GeneratorParam::makeText ("FFF")},
                {"lowPitch", GeneratorParam::makeInteger (48)},
                {"highPitch", GeneratorParam::makeInteger (84)}
            };
            const auto baseline = engine.generate (recipe, 12345);
            recipe["globalRotateZ"] = GeneratorParam::makeNumber (360);
            const auto turn = engine.generate (recipe, 12345);
            recipe["globalRotateZ"] = GeneratorParam::makeNumber (90);
            const auto horizontal = engine.generate (recipe, 12345);
            const auto& events = horizontal.material.events;
            bool ok = baseline.success && turn.success
                      && turn.provenance.outputHash == baseline.provenance.outputHash
                      && horizontal.success && events.size() == 3
                      && events[0].id == 3 && events[1].id == 2 && events[2].id == 1
                      && events[0].startTime < events[1].startTime && events[1].startTime < events[2].startTime
                      && std::all_of (events.begin(), events.end(), [] (const auto& event)
                                      { return event.pitch.has_value() && event.pitch->value == 66; });
            recipe["globalRotateZ"] = GeneratorParam::makeNumber (0);
            recipe["globalRotateX"] = GeneratorParam::makeNumber (90);
            const auto collapsed = engine.generate (recipe, 12345);
            ok = ok && ! collapsed.success && collapsed.error.find ("no extent") != std::string::npos;

            GeneratorLabPanel panel;
            panel.selectGenerator ("l-system");
            ok = ok && panel.setParameterList ("rules", {})
                 && panel.setParameterText ("axiom", "F[+F]?42?PF(65)-F")
                 && panel.setParameterNumber ("globalRotateX", 35)
                 && panel.setParameterNumber ("globalRotateY", -25)
                 && panel.setParameterNumber ("globalRotateZ", 50)
                 && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 4;
            const auto zyx = panel.previewHashForTest();
            ok = ok && panel.setParameterChoice ("globalRotationOrder", "xyz")
                 && panel.previewHashForTest() != zyx
                 && panel.setParameterChoice ("globalRotationOrder", "zyx")
                 && panel.previewHashForTest() == zyx;
            recipe["globalRotateX"] = GeneratorParam::makeNumber (0);
            recipe["lsystemObjects"] = GeneratorParam::makeInteger (2);
            recipe["lsystemAdvanceX"] = GeneratorParam::makeNumber (90);
            recipe["lsystemAdvanceY"] = GeneratorParam::makeNumber (90);
            recipe["globalRotationOrder"] = GeneratorParam::makeText ("xyz");
            guerrero::generator::LSystemDrawing copies;
            ok = ok && engine.draw (recipe, 12345, copies).empty() && copies.segments.size() == 6
                && std::abs (copies.segments[0].to.y - 0.1) < 1e-10
                && std::abs (copies.segments[3].to.x - 0.1) < 1e-10;
            recipe["globalRotationOrder"] = GeneratorParam::makeText ("xxy");
            ok = ok && ! engine.generate (recipe, 12345).success;
            std::cout << (ok ? "L-system rotation: whole-shape rotation, axis order and degenerate projection"
                             : "FAIL L-system global rotation") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-branch-check"))
        {
            GeneratorLabPanel panel;
            panel.selectGenerator ("l-system");
            const auto checked = [&panel] (bool pass, const char* stage)
            {
                if (! pass)
                    std::cout << "Branch check " << stage << ": " << panel.statusTextForTest() << '\n';
                return pass;
            };
            bool ok = checked (panel.setParameterList ("rules", {})
                      && panel.setParameterList ("graftA", {"[F]F"})
                      && panel.setParameterText ("axiom", "F[+F[+FF]F][-A]F")
                      && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 8
                      && panel.statusTextForTest().contains ("Branches 0–4"), "full score");
            const auto fullScore = panel.previewEvents() != nullptr ? *panel.previewEvents()
                                                                  : std::vector<guerrero::MusicalEvent> {};
            const auto hash = panel.previewHashForTest();
            ok = checked (panel.setParameterNumber ("lsystemBranch", 2)
                 && panel.statusTextForTest().contains ("Showing branch 2")
                 && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 2, "nested branch") && ok;
            if (panel.previewEvents() != nullptr)
                for (const auto& event : *panel.previewEvents())
                {
                    ok = checked ((event.id == 3 || event.id == 4)
                         && std::any_of (fullScore.begin(), fullScore.end(), [&event] (const auto& original)
                            {
                                return original.id == event.id && original.startTime == event.startTime
                                       && original.duration == event.duration && original.pitch == event.pitch;
                            }), "event identity and placement") && ok;
                }
            ok = checked (panel.setParameterBoolean ("lsystemBranchEnabled", false)
                 && ! panel.statusTextForTest().contains ("Showing branch")
                 && panel.getParameterNumberForTest ("lsystemBranch") == 2
                 && panel.previewHashForTest() == hash
                 && panel.setParameterBoolean ("lsystemBranchEnabled", true)
                 && panel.previewEvents() && panel.previewEvents()->size() == 2, "branch switch") && ok;
            ok = checked (panel.setParameterNumber ("lsystemBranch", 4)
                 && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 1
                 && panel.previewEvents()->front().id == 6, "graft branch") && ok;
            ok = checked (panel.setParameterNumber ("lsystemBranch", 5)
                 && panel.statusTextForTest().contains ("outside 0..4"), "invalid branch") && ok;
            ok = checked (panel.setParameterNumber ("lsystemBranch", -1)
                 && panel.previewHashForTest() == hash, "clear filter") && ok;
            ok = checked (panel.setParameterChoice ("lsystemOutput", "point-cloud")
                 && panel.setParameterNumber ("lsystemBranch", 2)
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 3, "3D output") && ok;
            juce::TemporaryFile branchRecipe (".json");
            ok = checked (panel.saveGeneratorSettingsForTest (branchRecipe.getFile())
                 && panel.seeGraftForTest (0)
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 2
                 && panel.statusTextForTest().contains ("Graft A")
                 && ! panel.statusTextForTest().contains ("Showing branch"), "graft preview") && ok;
            GeneratorLabPanel restored;
            restored.selectGenerator ("l-system");
            ok = checked (restored.loadGeneratorSettingsForTest (branchRecipe.getFile())
                 && restored.statusTextForTest().contains ("Showing branch 2")
                 && restored.preview() != nullptr && restored.preview()->objectPoints.size() == 3,
                 "recipe reload") && ok;
            ok = checked (restored.setParameterBoolean ("lsystemBranchEnabled", false)
                 && restored.setParameterBoolean ("lsystemMaterialFilterEnabled", false)
                 && restored.setParameterBoolean ("lsystemFillEnabled", false)
                 && restored.setParameterList ("lsystemMaterialFilter", {"255"})
                 && restored.setParameterNumber ("lsystemFillPoints", 5)
                 && restored.setParameterNumber ("lsystemFillGap", 1)
                 && restored.saveGeneratorSettingsForTest (branchRecipe.getFile())
                 && panel.loadGeneratorSettingsForTest (branchRecipe.getFile())
                 && ! panel.getParameterBooleanForTest ("lsystemBranchEnabled")
                 && ! panel.getParameterBooleanForTest ("lsystemMaterialFilterEnabled")
                 && ! panel.getParameterBooleanForTest ("lsystemFillEnabled")
                 && panel.getParameterListForTest ("lsystemMaterialFilter") == juce::StringArray {"255"}
                 && panel.getParameterNumberForTest ("lsystemFillPoints") == 5
                 && panel.getParameterNumberForTest ("lsystemFillGap") == 1
                 && panel.getParameterNumberForTest ("lsystemBranch") == 2
                 && panel.preview() && panel.preview()->objectPoints.size() > 3
                 && panel.setParameterBoolean ("lsystemBranchEnabled", true)
                 && panel.preview() && panel.preview()->objectPoints.size() == 3, "disabled filters reload") && ok;
            std::cout << (ok ? "L-system branches: trunk, nested branches, grafts and isolated transfer"
                             : "FAIL L-system branch numbering or isolation") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-object-check"))
        {
            using guerrero::geometry::Point3;
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::LSystemGenerator;
            GeneratorLabPanel panel;
            panel.selectGenerator ("l-system");
            bool ok = panel.setParameterList ("rules", {})
                      && panel.setParameterText ("axiom", "FfF")
                      && panel.setParameterNumber ("globalRotateX", 90)
                      && panel.setParameterChoice ("lsystemOutput", "point-cloud");
            const auto* geometry = panel.preview();
            ok = ok && geometry != nullptr && geometry->events.empty() && geometry->objectPoints.size() == 4
                 && panel.setParameterNumber ("lsystemFillPoints", 2);
            geometry = panel.preview();
            ok = ok && geometry != nullptr && geometry->objectPoints.size() == 8
                 && panel.setParameterBoolean ("lsystemFillEnabled", false)
                 && panel.preview() && panel.preview()->objectPoints.size() == 4
                 && panel.getParameterNumberForTest ("lsystemFillPoints") == 2
                 && panel.setParameterBoolean ("lsystemFillEnabled", true)
                 && panel.preview() && panel.preview()->objectPoints.size() == 8
                 && panel.setParameterNumber ("lsystemFillGap", 0.2);
            geometry = panel.preview();
            ok = ok && geometry != nullptr && geometry->objectPoints.size() == 4
                 && panel.setParameterNumber ("lsystemFillGap", 0.05);

            guerrero::generator::LSystemDrawing drawing;
            const auto drawingError = LSystemGenerator().draw ({
                {"rules", GeneratorParam::makeText ("")},
                {"axiom", GeneratorParam::makeText ("FfF")},
                {"globalRotateX", GeneratorParam::makeNumber (90)},
                {"lsystemDynamicsZ", GeneratorParam::makeBoolean (true)},
                {"lsystemFillPoints", GeneratorParam::makeInteger (2)}
            }, 0, drawing);
            bool drawingOk = drawingError.empty() && drawing.segments.size() == 2
                && std::abs (drawing.segments[0].to.z - 0.1) < 1e-10
                && std::abs (drawing.segments[1].from.z - 0.2) < 1e-10
                && std::abs (drawing.segments[0].dynamics - 1.0 / 6) < 1e-10
                && std::abs (drawing.segments[1].dynamics - 5.0 / 6) < 1e-10
                && panel.setParameterBoolean ("lsystemDynamicsZ", true);
            drawingOk = panel.setParameterList ("graftA", {"F"})
                && panel.setParameterList ("graftC", {"score:0,1,0,0.5,4"})
                && panel.setParameterText ("axiom", "Ff[A]") && drawingOk;
            const auto previewHash = panel.previewHashForTest();
            for (auto* child : panel.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Work L-system...")
                    button->onClick();
            auto* dialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            drawingOk = drawingOk && dialog != nullptr;
            if (dialog != nullptr)
            {
                Station3DView* shape = nullptr;
                juce::ComboBox* choice = nullptr;
                juce::ComboBox* plane = nullptr;
                juce::TextEditor* text = nullptr;
                juce::Label* coordinates = nullptr;
                juce::Label* scaleReadout = nullptr;
                juce::ComboBox* drawingColour = nullptr;
                juce::Label* loudest = nullptr;
                juce::ComboBox* drawingSource = nullptr;
                juce::Label* generationLabel = nullptr;
                juce::ListBox* branchPalette = nullptr;
                compositionlab::ui::LabNumberField* branch = nullptr;
                juce::TextButton* allBranches = nullptr;
                for (auto* child : dialog->getContentComponent()->getChildren())
                {
                    if (auto* stationView = dynamic_cast<Station3DView*> (child)) shape = stationView;
                    if (child->getTitle() == "L-system rewrite generation")
                        generationLabel = dynamic_cast<juce::Label*> (child);
                    if (child->getTitle() == "L-system drawing scale")
                        scaleReadout = dynamic_cast<juce::Label*> (child);
                    if (child->getTitle() == "Drawing dynamics 127")
                        loudest = dynamic_cast<juce::Label*> (child);
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                    {
                        if (box->getTitle() == "L-system work view") choice = box;
                        if (box->getTitle() == "L-system drawing plane") plane = box;
                        if (box->getTitle() == "L-system drawing colours") drawingColour = box;
                        if (box->getTitle() == "L-system drawing source") drawingSource = box;
                    }
                    if (auto* editor = dynamic_cast<juce::TextEditor*> (child)) text = editor;
                    if (auto* list = dynamic_cast<juce::ListBox*> (child);
                        list != nullptr && list->getName() == "L-system branch palette")
                        branchPalette = list;
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "Branch")
                        branch = field;
                    if (auto* button = dynamic_cast<juce::TextButton*> (child);
                        button != nullptr && button->getButtonText() == "All branches")
                        allBranches = button;
                    if (auto* label = dynamic_cast<juce::Label*> (child);
                        label != nullptr && label->getTitle() == "L-system segment coordinates")
                        coordinates = label;
                }
                drawingOk = drawingOk && shape != nullptr && plane != nullptr && choice != nullptr
                    && text != nullptr && coordinates != nullptr && drawingColour != nullptr
                    && branch != nullptr && allBranches != nullptr && branchPalette != nullptr;
                if (drawingOk)
                {
                    plane->setSelectedId (2, juce::sendNotificationSync);
                    auto& workView = *dialog->getContentComponent();
                    auto* right = findLabButton (workView, "Right");
                    auto* up = findLabButton (workView, "Up");
                    auto* zoom = findLabButton (workView, "Zoom in");
                    auto* reset = findLabButton (workView, "Reset view");
                    bool navigationOk = right != nullptr && up != nullptr && zoom != nullptr && reset != nullptr
                        && right->isVisible() && zoom->isVisible() && scaleReadout && scaleReadout->isVisible()
                        && scaleReadout->getText() == "Scale 1.00" && scaleReadout->getWidth() > 0;
                    if (navigationOk)
                    {
                        right->onClick();
                        up->onClick();
                        zoom->onClick();
                        navigationOk = shape->getPan() == juce::Point<float> (32, -32)
                            && shape->getZoom() == 1.25 && scaleReadout->getText() == "Scale 1.25"
                            && panel.previewHashForTest() == previewHash;
                        reset->onClick();
                        navigationOk = navigationOk && shape->getPan() == juce::Point<float>()
                            && shape->getZoom() == 1.0;
                    }
                    const auto rendered = shape->createComponentSnapshot (shape->getLocalBounds());
                    const auto inkAt = [&] (double z)
                    {
                        const auto pixel = shape->projectPointForTest ({0.0, 0.0, z}).roundToInt();
                        return rendered.getPixelAt (pixel.x, pixel.y);
                    };
                    drawingOk = navigationOk && shape->isVisible() && ! text->isVisible()
                        && shape->getAxisView() == Station3DView::AxisView::XZ
                        && inkAt (0.05) == inkAt (0.25) && inkAt (0.05) != inkAt (0.15);
                    drawingColour->setSelectedId (2, juce::sendNotificationSync);
                    const auto coloured = shape->createComponentSnapshot (shape->getLocalBounds());
                    const auto levelAt = [&] (double z)
                    {
                        const auto pixel = shape->projectPointForTest ({0.0, 0.0, z}).roundToInt();
                        return coloured.getPixelAt (pixel.x, pixel.y);
                    };
                    drawingOk = drawingOk && loudest != nullptr && loudest->isVisible()
                        && loudest->getY() == shape->getBottom() && loudest->getWidth() > 0
                        && loudest->findColour (juce::Label::backgroundColourId) == compositionlab::dynamicsColour (1.0)
                        && levelAt (0.05) != levelAt (0.25)
                        && levelAt (0.15) == inkAt (0.15);
                    drawingColour->setSelectedId (3, juce::sendNotificationSync);
                    drawingOk = drawingOk && ! loudest->isVisible()
                        && shape->segmentColour (0) == compositionlab::instrumentColour (1)
                        && shape->segmentColour (1) == compositionlab::instrumentColour (2)
                        && panel.previewHashForTest() == previewHash;
                    const auto inspectPixel = [&] (juce::Point<float> pixel)
                    {
                        const auto now = juce::Time::getCurrentTime();
                        shape->mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                            pixel, {}, 0, 0, 0, 0, 0, shape, shape, now, pixel, now, 0, false));
                        return coordinates->getText();
                    };
                    const auto hover = [&] (double z)
                    {
                        return inspectPixel (shape->projectPointForTest ({0.0, 0.0, z}));
                    };
                    const auto cursorAt = [&] (double z)
                    {
                        return hover (z) == "Cursor   X 0.0000   Z " + juce::String (z, 4);
                    };
                    const auto first = hover (0.05);
                    drawingOk = drawingOk && first.contains ("Z 0.0500")
                        && first.contains ("Branch 0") && first.contains ("Material 0")
                        && first.contains ("Level 0.167")
                        && cursorAt (0.15);
                    drawingColour->setSelectedId (6, juce::sendNotificationSync);
                    drawingOk = drawingOk && shape->showsZBands()
                        && shape->segmentColour (0) == juce::Colour (0xffd6b8ff)
                        && shape->segmentColour (0) == shape->segmentColour (1)
                        && hover (0.25).contains ("Band 3 ");
                    drawingColour->setSelectedId (7, juce::sendNotificationSync);
                    drawingOk = drawingOk && shape->segmentColour (1) == juce::Colour (0xffde89d5)
                        && hover (0.21).contains ("Band 29 ") && hover (0.29).contains ("Band 29 ")
                        && hover (0.05).contains ("Level 0.167") && panel.previewHashForTest() == previewHash;
                    drawingColour->setSelectedId (4, juce::sendNotificationSync);
                    drawingOk = drawingOk && ! shape->showsZBands()
                        && shape->segmentColour (0) == compositionlab::materialColour (0)
                        && shape->segmentColour (1) == compositionlab::materialColour (1)
                        && hover (0.05).contains ("Grammar") && hover (0.25).contains ("Graft A")
                        && panel.previewHashForTest() == previewHash;
                    drawingColour->setSelectedId (5, juce::sendNotificationSync);
                    drawingOk = drawingOk
                        && shape->segmentColour (0) == compositionlab::instrumentColour (1)
                        && shape->segmentColour (1) == compositionlab::instrumentColour (1)
                        && hover (0.05).contains ("Voice 1");
                    auto* horizontal = findLabButton (*dialog->getContentComponent(), "Horizontal only in drawing");
                    drawingOk = drawingOk && horizontal != nullptr;
                    if (horizontal != nullptr)
                    {
                        horizontal->setToggleState (true, juce::sendNotificationSync);
                        drawingOk = drawingOk && cursorAt (0.05) && cursorAt (0.25)
                            && panel.previewHashForTest() == previewHash;
                        horizontal->setToggleState (false, juce::sendNotificationSync);
                        drawingOk = drawingOk && hover (0.05).contains ("Branch 0");
                    }
                    const auto branchPoint = shape->projectPointForTest ({0.0, 0.0, 0.25});
                    choice->setSelectedId (5, juce::sendNotificationSync);
                    auto* paletteModel = branchPalette->getListBoxModel();
                    drawingOk = drawingOk && branchPalette->isVisible() && ! shape->isVisible()
                        && paletteModel != nullptr && paletteModel->getNumRows() == 2
                        && paletteModel->getNameForRow (0) == "Branch 0"
                        && paletteModel->getNameForRow (1) == "Branch 1";
                    if (paletteModel != nullptr)
                        paletteModel->returnKeyPressed (1);
                    drawingOk = drawingOk && allBranches->isEnabled()
                        && ! branchPalette->isVisible() && shape->isVisible()
                        && drawingColour->getSelectedId() == 3 && panel.previewHashForTest() == previewHash
                        && shape->projectPointForTest ({0.0, 0.0, 0.25}) == branchPoint
                        && cursorAt (0.05) && hover (0.25).contains ("Branch 1");
                    allBranches->onClick();
                    drawingOk = drawingOk && ! allBranches->isEnabled()
                        && hover (0.05).contains ("Branch 0");
                    shape->setZoom (1.5);
                    shape->setPan ({10.0f, 4.0f});
                    drawingOk = drawingOk && hover (0.2).contains ("Z 0.2000")
                        && scaleReadout->getText() == "Scale 1.50"
                        && inspectPixel (shape->projectPointForTest ({-0.04, 0, 0.15})) == "Cursor   X -0.0400   Z 0.1500";
                    plane->setSelectedId (3, juce::sendNotificationSync);
                    drawingOk = drawingOk && scaleReadout->getText() == "Scale 1.00"
                        && inspectPixel (shape->projectPointForTest ({0, 0.02, 0.15})) == "Cursor   Y 0.0200   Z 0.1500";
                    plane->setSelectedId (1, juce::sendNotificationSync);
                    const auto blank = shape->getLocalBounds().getCentre().toFloat() + juce::Point<float> (90, 0);
                    drawingOk = drawingOk && inspectPixel (blank).startsWith ("Cursor   X ")
                        && coordinates->getText().contains ("   Y ");
                    plane->setSelectedId (4, juce::sendNotificationSync);
                    drawingOk = drawingOk && inspectPixel (blank).isEmpty();
                    plane->setSelectedId (2, juce::sendNotificationSync);
                    choice->setSelectedId (2, juce::sendNotificationSync);
                    drawingOk = drawingOk && text->isVisible() && text->isReadOnly()
                        && text->getText() == "Ff[A]" && ! shape->isVisible() && ! branch->isVisible();
                    drawingOk = drawingOk && drawingSource != nullptr && drawingSource->getSelectedId() == 1
                        && drawingSource->isItemEnabled (2) && ! drawingSource->isItemEnabled (3);
                    if (drawingSource != nullptr)
                    {
                        branch->setValue (1, true);
                        drawingSource->setSelectedId (2, juce::sendNotificationSync);
                        drawingOk = drawingOk && text->getText() == "A" && branch->getValue() == -1;
                        choice->setSelectedId (1, juce::sendNotificationSync);
                        drawingColour->setSelectedId (4, juce::sendNotificationSync);
                        drawingOk = drawingOk && shape->isVisible() && hover (0.05).contains ("Graft A")
                            && hover (0.25).isEmpty();
                        drawingSource->setSelectedId (4, juce::sendNotificationSync);
                        drawingOk = drawingOk && generationLabel != nullptr
                            && generationLabel->getText() == "Score / 1 tone / 1 voice";
                        drawingSource->setSelectedId (1, juce::sendNotificationSync);
                        drawingOk = drawingOk && ! generationLabel->getText().startsWith ("Score /")
                            && branch->getValue() == 1 && hover (0.25).contains ("Graft A")
                            && cursorAt (0.05) && panel.previewHashForTest() == previewHash;
                    }
                }
                dialog->exitModalState (0);
            }
            if (! drawingOk || panel.previewHashForTest() != previewHash)
                std::cout << "FAIL L-system work view, coordinates, silent gap or expanded text\n";
            ok = ok && drawingOk && panel.previewHashForTest() == previewHash;

            GeneratorLabPanel stepPanel;
            stepPanel.selectGenerator ("l-system");
            bool stepsOk = stepPanel.setParameterText ("axiom", "W")
                && stepPanel.setParameterList ("rules", {"F=FF"})
                && stepPanel.setParameterText ("localRulesW", "F[+F]")
                && stepPanel.setParameterNumber ("angleDegrees", 90)
                && stepPanel.setParameterNumber ("iterations", 2)
                && stepPanel.setParameterList ("lsystemSymbolMaterials", {"W,23", "F,7"})
                && stepPanel.setParameterList ("lsystemSymbolInstruments", {"W,12", "F,8,4"})
                && stepPanel.setParameterList ("lsystemSymbolDurations", {"W,3", "F,2"})
                && stepPanel.setParameterList ("lsystemSectionMaterials", {"F,3,2,5,11"})
                && stepPanel.setParameterList ("lsystemSectionVoices", {"F,3,duet,1,3,4,6"});
            const auto fullPreview = stepPanel.previewHashForTest();
            if (auto* work = findLabButton (stepPanel, "Work L-system..."))
                work->onClick();
            if (auto* stepDialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& view = *stepDialog->getContentComponent();
                auto* previous = findLabButton (view, "Previous iteration");
                auto* next = findLabButton (view, "Next iteration");
                juce::TextEditor* expanded = nullptr;
                Station3DView* shape = nullptr;
                juce::ComboBox* mode = nullptr;
                for (auto* child : view.getChildren())
                {
                    if (auto* editor = dynamic_cast<juce::TextEditor*> (child)) expanded = editor;
                    if (auto* drawing = dynamic_cast<Station3DView*> (child)) shape = drawing;
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child);
                        box != nullptr && box->getTitle() == "L-system work view")
                        mode = box;
                }
                stepsOk = stepsOk && previous != nullptr && next != nullptr && expanded != nullptr && shape != nullptr
                    && previous->isEnabled() && ! next->isEnabled() && expanded->getText() == "FF[+FF]";
                if (stepsOk)
                {
                    previous->onClick();
                    stepsOk = expanded->getText() == "F[+F]" && shape->isVisible();
                    auto* horizontal = findLabButton (view, "Horizontal only in drawing");
                    stepsOk = stepsOk && horizontal != nullptr;
                    if (horizontal != nullptr)
                    {
                        horizontal->setToggleState (true, juce::sendNotificationSync);
                        stepsOk = stepsOk && ! shape->segmentVisible (0) && shape->segmentVisible (1);
                        horizontal->setToggleState (false, juce::sendNotificationSync);
                    }
                    previous->onClick();
                    stepsOk = stepsOk && expanded->getText() == "W" && expanded->isVisible()
                        && ! shape->isVisible() && ! previous->isEnabled() && next->isEnabled();
                    next->onClick();
                    stepsOk = stepsOk && expanded->getText() == "F[+F]" && shape->isVisible();
                    next->onClick();
                    stepsOk = stepsOk && expanded->getText() == "FF[+FF]" && ! next->isEnabled();
                    stepsOk = stepsOk && mode != nullptr;
                    if (mode != nullptr)
                    {
                        mode->setSelectedId (3, juce::sendNotificationSync);
                        stepsOk = stepsOk && expanded->isVisible() && expanded->getText() == "7, 7, 7, 7";
                        previous->onClick();
                        stepsOk = stepsOk && expanded->getText() == "7, 7";
                        previous->onClick();
                        stepsOk = stepsOk && expanded->getText() == "23" && ! shape->isVisible();
                        mode->setSelectedId (4, juce::sendNotificationSync);
                        bool instrumentsOk = expanded->isVisible() && expanded->getText() == "12";
                        next->onClick();
                        instrumentsOk = instrumentsOk && expanded->getText() == "8 + 4\n8 + 4";
                        next->onClick();
                        instrumentsOk = instrumentsOk && expanded->getText() == "8 + 4\n8 + 4\n8 + 4\n8 + 4";
                        if (! instrumentsOk)
                            std::cout << "FAIL L-system instrument sequence: " << expanded->getText() << '\n';
                        mode->setSelectedId (6, juce::sendNotificationSync);
                        stepsOk = stepsOk && instrumentsOk
                            && expanded->getText().contains ("3\tF\t2\t2\t1\t2,5,11\t4,6")
                            && expanded->getText().contains ("4\tF\t2\t3\t1\t7\t8,4");
                        auto* split = findLabButton (view, "Subdivide");
                        auto* undoSplit = findLabButton (view, "Undo split");
                        stepsOk = stepsOk && split && undoSplit && split->isVisible() && ! undoSplit->isEnabled();
                        if (split && undoSplit)
                        {
                            split->onClick();
                            stepsOk = stepsOk && expanded->getText().contains ("4\tF\t2\t3/4\t1/4\t7\t8,4")
                                && expanded->getText().contains ("7\tF\t2\t3\t1\t7\t8,4") && undoSplit->isEnabled();
                            mode->setSelectedId (7, juce::sendNotificationSync);
                            juce::Viewport* viewport = nullptr;
                            juce::Label* summary = nullptr;
                            for (auto* child : view.getChildren())
                            {
                                if (child->getTitle() == "Section voices")
                                    viewport = dynamic_cast<juce::Viewport*> (child);
                                if (child->getTitle() == "L-system work summary")
                                    summary = dynamic_cast<juce::Label*> (child);
                            }
                            auto* chart = viewport ? viewport->getViewedComponent() : nullptr;
                            bool chartOk = chart && summary && viewport->isVisible() && ! expanded->isVisible()
                                && chart->getWidth() > 64 && chart->getHeight() >= 96 && split->isVisible();
                            if (chartOk)
                            {
                                const auto image = chart->createComponentSnapshot (chart->getLocalBounds());
                                // The first four quarter-beats occupy one quarter of the chart.
                                const juce::Point<float> point {64 + (chart->getWidth() - 64) * 0.625f, 60};
                                const int x = (int) point.x;
                                const juce::Colour sounding (0xffff789b);
                                chartOk = image.getPixelAt (x, 36) == sounding && image.getPixelAt (x, 60) == sounding
                                    && image.getPixelAt (x, 84) != sounding;
                                const auto now = juce::Time::getCurrentTime();
                                chart->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                                    point, {}, 0, 0, 0, 0, 0, chart, chart, now, point, now, 1, false));
                                chartOk = chartOk && summary->getText().startsWith ("Section 6 ")
                                    && summary->getText().contains ("Start 2   Duration 1   Voices 4, 6");
                                split->onClick();
                                chartOk = chartOk && summary->getText().contains ("Start 2   Duration 1/4");
                                undoSplit->onClick();
                                for (int i = 0; i < 5; ++i)
                                    chart->keyPressed (juce::KeyPress (juce::KeyPress::leftKey));
                                chartOk = chartOk && summary->getText().startsWith ("Section 1 ");
                            }
                            if (! chartOk)
                                std::cout << "FAIL L-system voice chart\n";
                            stepsOk = stepsOk && chartOk;
                            mode->setSelectedId (6, juce::sendNotificationSync);
                            split->onClick();
                            stepsOk = stepsOk && expanded->getText().contains ("1\tF\t2\t0\t1/16");
                            undoSplit->onClick();
                            stepsOk = stepsOk && expanded->getText().contains ("1\tF\t2\t0\t1/4");
                        }
                        previous->onClick();
                        stepsOk = stepsOk && expanded->getText().contains ("2\tF\t2\t2\t2\t7\t8,4");
                        previous->onClick();
                        stepsOk = stepsOk && expanded->getText().contains ("1\tW\t3\t0\t4\t23\t12");
                        next->onClick();
                        next->onClick();
                    }
                }
                stepDialog->exitModalState (0);
            }
            else
                stepsOk = false;
            stepsOk = stepsOk && stepPanel.getParameterNumberForTest ("iterations") == 2
                && stepPanel.previewHashForTest() == fullPreview;
            juce::TemporaryFile instrumentRecipe (".json");
            GeneratorLabPanel instrumentRestored;
            instrumentRestored.selectGenerator ("l-system");
            const bool instrumentRecipeOk = stepPanel.setParameterBoolean ("lsystemAbsoluteDurations", true)
                && stepPanel.setParameterList ("lsystemSymbolDurations", {"W,3", "F,0.125"})
                && stepPanel.saveGeneratorSettingsForTest (instrumentRecipe.getFile())
                && instrumentRestored.loadGeneratorSettingsForTest (instrumentRecipe.getFile())
                && instrumentRestored.getParameterListForTest ("lsystemSymbolInstruments")
                    == juce::StringArray {"W,12", "F,8,4"}
                && instrumentRestored.getParameterListForTest ("lsystemSymbolDurations")
                    == juce::StringArray {"W,3", "F,0.125"}
                && instrumentRestored.getParameterListForTest ("lsystemSectionVoices") == juce::StringArray {"F,3,duet,1,3,4,6"}
                && instrumentRestored.getParameterListForTest ("lsystemSectionMaterials") == juce::StringArray {"F,3,2,5,11"}
                && instrumentRestored.getParameterBooleanForTest ("lsystemAbsoluteDurations")
                && instrumentRestored.getParameterListForTest ("lsystemSectionSplits") == juce::StringArray {"2,1"};
            if (! instrumentRecipeOk)
                std::cout << "FAIL L-system instrument recipe: " << instrumentRestored.statusTextForTest() << '\n';
            stepsOk = stepsOk && instrumentRecipeOk;
            if (! stepsOk)
                std::cout << "FAIL L-system work view rewrite steps\n";
            ok = ok && stepsOk;

            ok = panel.setParameterBoolean ("lsystemDynamicsZ", false)
                && panel.setParameterText ("axiom", "FfF") && ok;

            Station3DPanel station;
            int transferred = 0;
            panel.onObjectOpened = [&transferred] (const auto& material, const juce::String& name)
            {
                if (name == "L-system")
                    transferred = (int) material.objectPoints.size();
            };
            ok = ok && panel.openObjectForTest() && transferred == 8;
            for (const auto* suffix : {".obj", ".ply"})
            {
                juce::TemporaryFile destination (suffix);
                const auto file = destination.getFile();
                ok = ok && panel.saveObjectForTest (file) && station.importObjectForTest (file)
                     && station.basePointCountForTest() == 8;
                std::vector<Point3> points;
                std::string error;
                const auto text = file.loadFileAsString().toStdString();
                const auto read = file.hasFileExtension ("ply") ? guerrero::geometry::parsePlyPoints
                                                                : guerrero::geometry::parseObjPoints;
                ok = ok && read (text, points, error) && points.size() == 8
                     && std::abs (points.front().z) < 1e-10
                     && std::abs (points.back().z - 0.3) < 1e-10
                     && std::none_of (points.begin(), points.end(), [] (const auto& p)
                                     { return p.z > 0.100001 && p.z < 0.199999; });
            }
            const auto oversized = LSystemGenerator().generate ({
                {"rules", GeneratorParam::makeText ("F=FFF")},
                {"iterations", GeneratorParam::makeInteger (6)},
                {"lsystemOutput", GeneratorParam::makeText ("point-cloud")},
                {"lsystemFillPoints", GeneratorParam::makeInteger (64)}
            }, 0);
            ok = ok && ! oversized.success && oversized.material.empty()
                 && oversized.error.find ("20,000-point limit") != std::string::npos;
            guerrero::generator::GeneratorParams orientation {
                {"rules", GeneratorParam::makeText ("")}, {"axiom", GeneratorParam::makeText ("F(90)+AF")},
                {"graftA", GeneratorParam::makeText ("F")}, {"lsystemOutput", GeneratorParam::makeText ("point-cloud")}
            };
            const auto inherited = LSystemGenerator().generate (orientation, 0);
            orientation["graftRestartAngles"] = GeneratorParam::makeBoolean (true);
            const auto restarted = LSystemGenerator().generate (orientation, 0);
            const auto& restartedPoints = restarted.material.objectPoints;
            orientation["axiom"] = GeneratorParam::makeText ("F(90)+aF");
            const auto silentGraft = LSystemGenerator().generate (orientation, 0);
            const auto& silentPoints = silentGraft.material.objectPoints;
            ok = ok && inherited.success && inherited.material.objectPoints.size() == 4
                 && std::abs (inherited.material.objectPoints.back().x + 0.2) < 1e-10
                 && restarted.success && restartedPoints.size() == 4
                 && std::abs (restartedPoints[2].x) < 1e-10 && std::abs (restartedPoints[2].y - 0.2) < 1e-10
                 && std::abs (restartedPoints.back().x + 0.1) < 1e-10 && std::abs (restartedPoints.back().y - 0.2) < 1e-10
                 && silentGraft.success && silentPoints.size() == 4
                 && silentPoints.back().x == restartedPoints.back().x && silentPoints.back().y == restartedPoints.back().y;
            ok = ok && panel.setParameterNumber ("lsystemSystemScale", 2)
                 && panel.setParameterNumber ("lsystemFillGap", 0.15)
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 8
                 && std::abs (panel.preview()->objectPoints.back().z - 0.6) < 1e-10
                 && panel.setParameterNumber ("lsystemFitXExtent", 3)
                 && panel.statusTextForTest().contains ("no X extent")
                 && panel.setParameterNumber ("globalRotateX", 0)
                 && panel.setParameterText ("axiom", "F(90)+F")
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 7;
            if (const auto* fitted = panel.preview(); ok && fitted != nullptr)
            {
                const auto bounds = guerrero::geometry::Bounds3::of (fitted->objectPoints);
                ok = std::abs (bounds.max.x - bounds.min.x - 3.0) < 1e-10
                    && std::abs (bounds.max.y - bounds.min.y - 0.2) < 1e-10;
            }
            ok = ok && panel.setParameterNumber ("lsystemSystemScale", 1)
                 && panel.setParameterNumber ("lsystemFitXExtent", 0)
                 && panel.setParameterChoice ("lsystemOutput", "score")
                 && panel.setParameterNumber ("globalRotateX", 0)
                 && panel.setParameterNumber ("lsystemFillGap", 0);
            ok = ok && panel.setParameterText ("axiom", "?30?PFF")
                 && panel.setParameterNumber ("lsystemMinY", 0.015)
                 && panel.setParameterNumber ("lsystemMaxY", 0.055)
                 && panel.setParameterNumber ("lsystemMinZ", 0.02)
                 && panel.setParameterNumber ("lsystemMaxZ", 0.09)
                 && panel.setParameterBoolean ("lsystemApplyLimits", true)
                 && panel.previewEvents() && panel.previewEvents()->size() == 1
                 && panel.setParameterChoice ("lsystemOutput", "point-cloud")
                 && panel.setParameterNumber ("lsystemFillPoints", 1);
            const auto* clipped = panel.preview();
            ok = ok && clipped && clipped->objectPoints.size() == 3
                 && std::abs (clipped->objectPoints.front().z - 0.02) < 1e-10
                 && std::abs (clipped->objectPoints.back().y - 0.055) < 1e-10
                 && panel.setParameterNumber ("lsystemMinY", 0.09)
                 && panel.statusTextForTest().contains ("ordered Y and Z limits")
                 && panel.setParameterNumber ("lsystemMaxY", 0.15)
                 && panel.setParameterNumber ("lsystemMaxZ", 0.03)
                 && panel.statusTextForTest().contains ("no L-system segments remain")
                 && panel.setParameterBoolean ("lsystemApplyLimits", false)
                 && panel.preview() && panel.preview()->objectPoints.size() == 5;
            guerrero::generator::GeneratorParams recipe {{"rules", GeneratorParam::makeText ("")},
                      {"axiom", GeneratorParam::makeText ("F(90)+F")}};
            const auto corner = LSystemGenerator().generate (recipe, 42);
            recipe["lsystemHorizontalOnly"] = GeneratorParam::makeBoolean (true);
            const auto horizontal = LSystemGenerator().generate (recipe, 42);
            bool horizontalOk = corner.success && horizontal.success && horizontal.material.events.size() == 1;
            if (horizontalOk)
            {
                const auto& retained = horizontal.material.events.front();
                horizontalOk = retained.id == 2 && std::any_of (corner.material.events.begin(), corner.material.events.end(),
                    [&] (const auto& event) { return event.id == retained.id && event.startTime == retained.startTime
                        && event.duration == retained.duration && event.pitch == retained.pitch; });
            }
            recipe["lsystemOutput"] = GeneratorParam::makeText ("point-cloud");
            const auto cloud = LSystemGenerator().generate (recipe, 42);
            horizontalOk = horizontalOk && cloud.success && cloud.material.objectPoints.size() == 2
                && std::abs (cloud.material.objectPoints.front().y - cloud.material.objectPoints.back().y) < 1e-10;
            recipe["axiom"] = GeneratorParam::makeText ("F");
            const auto vertical = LSystemGenerator().generate (recipe, 42);
            recipe["globalRotateZ"] = GeneratorParam::makeNumber (90);
            const auto rotated = LSystemGenerator().generate (recipe, 42);
            horizontalOk = horizontalOk && ! vertical.success && vertical.error.find ("no horizontal") != std::string::npos
                && rotated.success && rotated.material.objectPoints.size() == 2;
            ok = ok && horizontalOk;
            GeneratorLabPanel projection;
            projection.selectGenerator ("l-system");
            bool projectionOk = projection.setParameterList ("rules", {})
                      && projection.setParameterText ("axiom", "F(20)+F?60?PFQF")
                      && projection.previewEvents() != nullptr && projection.previewEvents()->size() == 4;
            const auto baseline = projection.previewEvents() != nullptr ? *projection.previewEvents()
                                                                  : std::vector<guerrero::MusicalEvent> {};
            const auto spread = [] (const auto& events)
            {
                return (events.back().startTime - events.front().startTime).toDouble();
            };
            projectionOk = projectionOk && projection.setParameterBoolean ("lsystemFitX", true)
                 && projection.previewEvents() != nullptr && spread (*projection.previewEvents()) > spread (baseline)
                 && projection.setParameterNumber ("lsystemRelocateY", 7)
                 && projection.setParameterNumber ("lsystemLowDynamics", 0.2)
                 && projection.setParameterNumber ("lsystemHighDynamics", 0.8)
                 && projection.setParameterBoolean ("lsystemDynamicsZ", true);
            projectionOk = projectionOk && projection.previewEvents() != nullptr;
            if (const auto* events = projection.previewEvents(); projectionOk && events != nullptr)
                for (const auto& event : *events)
                {
                    constexpr double expectedLevels[] {0.2, 0.2, 0.5, 0.8};
                    const auto source = std::find_if (baseline.begin(), baseline.end(), [&] (const auto& original)
                                                     { return original.id == event.id; });
                    projectionOk = projectionOk && event.id >= 1 && event.id <= 4 && source != baseline.end()
                         && event.pitch->value == source->pitch->value + 7
                         && event.duration == source->duration
                         && std::abs (event.dynamics - expectedLevels[event.id - 1]) < 1e-10;
                }
            projectionOk = projectionOk && projection.setParameterNumber ("lsystemLowDynamics", 0.9)
                 && projection.statusTextForTest().contains ("ordered Z dynamics")
                 && projection.setParameterNumber ("lsystemLowDynamics", 0.2)
                 && projection.setParameterText ("axiom", "FFF")
                 && projection.setParameterNumber ("lsystemRelocateY", -127)
                 && projection.previewEvents() != nullptr && projection.previewEvents()->size() == 3
                 && std::all_of (projection.previewEvents()->begin(), projection.previewEvents()->end(), [] (const auto& event)
                    {
                        return event.pitch->value == 0 && std::abs (event.dynamics - 0.5) < 1e-10;
                    });
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::LSystemGenerator;
            guerrero::generator::GeneratorParams voiceRecipe {
                {"axiom", GeneratorParam::makeText ("F")}, {"rules", GeneratorParam::makeText ("")},
                {"manualSeedPoints", GeneratorParam::makeText ("0,72;0,80;4,84")},
                {"voice", GeneratorParam::makeInteger (127)}
            };
            const auto baselineVoices = LSystemGenerator().generate (voiceRecipe, 42);
            voiceRecipe["lsystemTwoVoices"] = GeneratorParam::makeBoolean (true);
            const auto allocated = LSystemGenerator().generate (voiceRecipe, 42);
            guerrero::generator::LSystemDrawing voiceDrawing;
            bool voicesOk = baselineVoices.success && allocated.success && allocated.material.events.size() == 3
                && LSystemGenerator().draw (voiceRecipe, 42, voiceDrawing).empty()
                && voiceDrawing.voiceError.empty() && voiceDrawing.segments.size() == 1
                && voiceDrawing.segments.front().firstVoice == 127 && voiceDrawing.segments.front().secondVoice == 128
                && allocated.material.events[0].voiceId == 127 && allocated.material.events[1].voiceId == 128
                && allocated.material.events[2].voiceId == 127
                && std::equal (baselineVoices.material.events.begin(), baselineVoices.material.events.end(),
                               allocated.material.events.begin(), [] (const auto& before, const auto& after)
                               { return before.pitch == after.pitch && before.startTime == after.startTime
                                     && before.duration == after.duration && before.dynamics == after.dynamics; });
            voiceRecipe["voice"] = GeneratorParam::makeInteger (128);
            const auto voiceOverflow = LSystemGenerator().generate (voiceRecipe, 42);
            voicesOk = voicesOk && LSystemGenerator().draw (voiceRecipe, 42, voiceDrawing).empty()
                && ! voiceDrawing.segments.empty() && voiceDrawing.segments.front().firstVoice == 0
                && voiceDrawing.voiceError.find ("lower starting voice") != std::string::npos;
            voiceRecipe["manualSeedPoints"] = GeneratorParam::makeText ("0,72;0,80;0,84");
            const auto overlap = LSystemGenerator().generate (voiceRecipe, 42);
            voicesOk = voicesOk && ! voiceOverflow.success && voiceOverflow.material.empty()
                && voiceOverflow.error.find ("lower starting voice") != std::string::npos
                && ! overlap.success && overlap.material.empty()
                && overlap.error.find ("more than two") != std::string::npos;
            if (! voicesOk)
                std::cout << "FAIL L-system two-voice projection\n";
            ok = ok && voicesOk;
            if (! projectionOk)
                std::cout << "FAIL L-system time fit, pitch relocation or Z dynamics\n";
            ok = ok && projectionOk;
            std::cout << (ok ? "L-system geometry: rotation, sizing, clipping, horizontal filtering and 3D exchange"
                             : "FAIL L-system 3D transfer or point export") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-colour-check"))
        {
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::GeneratorParams;
            using guerrero::generator::LSystemGenerator;
            const LSystemGenerator engine;
            GeneratorParams recipe {
                {"rules", GeneratorParam::makeText ("F=AF")},
                {"axiom", GeneratorParam::makeText ("FBc")},
                {"iterations", GeneratorParam::makeInteger (1)},
                {"graftA", GeneratorParam::makeText ("F")},
                {"graftB", GeneratorParam::makeText ("F")},
                {"graftC", GeneratorParam::makeText ("F")},
                {"graftMaterialA", GeneratorParam::makeInteger (45)},
                {"material", GeneratorParam::makeInteger (10)},
                {"iterationColour", GeneratorParam::makeBoolean (true)}
            };
            const auto baseline = engine.generate (recipe, 12345);
            const auto& original = baseline.material.events;
            bool ok = baseline.success && original.size() == 3 && original[0].materialId == 45
                      && original[1].materialId == 11 && original[2].materialId == 10;
            auto symbolRecipe = recipe;
            symbolRecipe["lsystemSymbolMaterials"] = GeneratorParam::makeText ("F,7; A,3; B,0");
            const auto reportingOnly = engine.generate (symbolRecipe, 12345);
            symbolRecipe["lsystemApplySymbolMaterials"] = GeneratorParam::makeBoolean (true);
            const auto coloured = engine.generate (symbolRecipe, 12345);
            const auto& colouredEvents = coloured.material.events;
            guerrero::generator::LSystemDrawing symbolDrawing;
            bool symbolsOk = reportingOnly.success && reportingOnly.provenance.outputHash == baseline.provenance.outputHash
                && coloured.success && colouredEvents.size() == 3
                && colouredEvents[0].materialId == 45 && colouredEvents[1].materialId == 7
                && colouredEvents[2].materialId == 0
                && engine.draw (symbolRecipe, 12345, symbolDrawing).empty() && symbolDrawing.segments.size() == 3
                && symbolDrawing.segments[0].material == 45 && symbolDrawing.segments[1].material == 7
                && symbolDrawing.segments[2].material == 0;
            symbolRecipe["lsystemOutput"] = GeneratorParam::makeText ("point-cloud");
            symbolRecipe["lsystemMaterialFilter"] = GeneratorParam::makeText ("7");
            const auto colouredCloud = engine.generate (symbolRecipe, 12345);
            symbolsOk = symbolsOk && colouredCloud.success
                && colouredCloud.material.objectMaterials == std::vector<guerrero::MaterialId> {7, 7};
            symbolRecipe["lsystemSymbolMaterials"] = GeneratorParam::makeText ("F,7; F,3");
            symbolsOk = symbolsOk && ! engine.generate (symbolRecipe, 12345).success;
            if (! symbolsOk)
                std::cout << "FAIL L-system material assignments across score, drawing and point cloud\n";
            ok = ok && symbolsOk;
            auto routedRecipe = recipe;
            routedRecipe["lsystemSymbolInstruments"] = GeneratorParam::makeText ("F,4,8,12; B,9");
            routedRecipe["lsystemApplySymbolVoices"] = GeneratorParam::makeBoolean (true);
            const auto routed = engine.generate (routedRecipe, 12345);
            const auto& routedEvents = routed.material.events;
            using guerrero::VoiceId;
            bool routesOk = routed.success && routedEvents.size() == 7
                && routedEvents[0].voiceId == 4 && routedEvents[1].voiceId == 8 && routedEvents[2].voiceId == 12
                && routedEvents[6].voiceId == 9
                && routedEvents[0].startTime == routedEvents[2].startTime
                && routedEvents[0].pitch == routedEvents[2].pitch
                && engine.draw (routedRecipe, 12345, symbolDrawing).empty()
                && symbolDrawing.segments.size() == 3
                && symbolDrawing.segments[0].assignedVoices == std::vector<VoiceId> {4, 8, 12}
                && symbolDrawing.segments[2].assignedVoices == std::vector<VoiceId> {9};
            routedRecipe["lsystemTwoVoices"] = GeneratorParam::makeBoolean (true);
            const auto competingRoutes = engine.generate (routedRecipe, 12345);
            routesOk = routesOk && ! competingRoutes.success && competingRoutes.material.empty()
                && competingRoutes.error.find ("two-voice allocator") != std::string::npos;
            if (! routesOk)
                std::cout << "FAIL L-system instrument assignments across score and drawing\n";
            ok = ok && routesOk;
            recipe["lsystemMaterialFilter"] = GeneratorParam::makeText ("10, 45, 10");
            const auto filtered = engine.generate (recipe, 12345);
            const auto& kept = filtered.material.events;
            ok = ok && filtered.success && kept.size() == 2 && kept[0].materialId == 45 && kept[1].materialId == 10
                 && kept[0].startTime == original[0].startTime && kept[0].pitch == original[0].pitch
                 && kept[1].startTime == original[2].startTime && kept[1].pitch == original[2].pitch
                 && kept[1].duration == original[2].duration;
            recipe["lsystemOutput"] = GeneratorParam::makeText ("point-cloud");
            recipe["lsystemMaterialFilter"] = GeneratorParam::makeText ("45");
            const auto object = engine.generate (recipe, 12345);
            ok = ok && object.success && object.material.objectPoints.size() == 2
                 && object.material.objectMaterials == std::vector<guerrero::MaterialId> {45, 45}
                 && std::abs (object.material.objectPoints.back().y - 0.1) < 1e-10;
            recipe["lsystemMaterialFilter"] = GeneratorParam::makeText ("255");
            const auto empty = engine.generate (recipe, 12345);
            recipe["lsystemMaterialFilter"] = GeneratorParam::makeText ("256");
            const auto invalid = engine.generate (recipe, 12345);
            ok = ok && ! empty.success && empty.material.empty()
                 && empty.error.find ("no L-system segments match") != std::string::npos
                 && ! invalid.success && invalid.error.find ("material IDs") != std::string::npos;

            auto lab = std::make_unique<CompositionLabComponent>();
            auto& panel = lab->generatorPanelForTest();
            panel.selectGenerator ("l-system");
            ok = ok && panel.setParameterList ("rules", {})
                 && panel.setParameterText ("axiom", "AD")
                 && panel.setParameterList ("graftA", {"F"})
                 && panel.setParameterList ("graftD", {"F"})
                 && panel.setParameterNumber ("graftMaterialA", 45)
                 && panel.setParameterNumber ("graftMaterialD", 67)
                 && panel.setParameterList ("lsystemMaterialFilter", {"67"})
                 && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 1
                 && panel.previewEvents()->front().materialId == 67
                 && panel.setParameterBoolean ("lsystemMaterialFilterEnabled", false)
                 && panel.previewEvents() && panel.previewEvents()->size() == 2
                 && panel.getParameterListForTest ("lsystemMaterialFilter") == juce::StringArray {"67"}
                 && panel.setParameterBoolean ("lsystemMaterialFilterEnabled", true)
                 && panel.previewEvents() && panel.previewEvents()->size() == 1
                 && panel.previewEvents()->front().materialId == 67;

            const juce::TemporaryFile depthSettings (".json");
            const bool depthOk = panel.setParameterList ("lsystemMaterialFilter", {})
                && panel.setParameterText ("axiom", "A[D]")
                && panel.setParameterBoolean ("lsystemDepthMaterials", true)
                && panel.previewEvents() && panel.previewEvents()->size() == 2
                && panel.previewEvents()->front().materialId == 1 && panel.previewEvents()->back().materialId == 2
                && panel.setParameterList ("lsystemMaterialFilter", {"2"})
                && panel.saveGeneratorSettingsForTest (depthSettings.getFile())
                && panel.setParameterBoolean ("lsystemDepthMaterials", false)
                && panel.loadGeneratorSettingsForTest (depthSettings.getFile())
                && panel.getParameterBooleanForTest ("lsystemDepthMaterials")
                && panel.previewEvents() && panel.previewEvents()->size() == 1
                && panel.previewEvents()->front().materialId == 2
                && panel.setParameterList ("lsystemMaterialFilter", {})
                && panel.setParameterBoolean ("lsystemDepthMaterials", false)
                && panel.previewEvents() && panel.previewEvents()->size() == 2
                && panel.previewEvents()->front().materialId == 45 && panel.previewEvents()->back().materialId == 67
                && panel.setParameterText ("axiom", "AD")
                && panel.setParameterList ("lsystemMaterialFilter", {"67"});
            if (! depthOk)
                std::cout << "FAIL depth material override, filtering, reload or graft restoration\n";
            ok = ok && depthOk;

            const auto openPalette = [&]() -> juce::DialogWindow*
            {
                if (auto* button = findLabButton (panel, "Material palette..."))
                    button->onClick();
                return dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
            };
            const auto chooseMaterial = [&] (bool apply)
            {
                auto* dialog = openPalette();
                if (dialog == nullptr)
                    return false;
                auto& palette = *dialog->getContentComponent();
                auto* first = findLabButton (palette, "45");
                auto* second = findLabButton (palette, "67");
                auto* applyButton = findLabButton (palette, "Apply");
                const bool valid = first != nullptr && second != nullptr && applyButton != nullptr
                    && ! first->getToggleState() && second->getToggleState();
                if (valid)
                {
                    second->setToggleState (false, juce::dontSendNotification);
                    first->setToggleState (true, juce::dontSendNotification);
                }
                if (valid && apply)
                    applyButton->onClick();
                else
                    dialog->exitModalState (0);
                return valid;
            };
            bool paletteOk = chooseMaterial (false)
                && panel.getParameterListForTest ("lsystemMaterialFilter") == juce::StringArray {"67"}
                && chooseMaterial (true)
                && panel.getParameterListForTest ("lsystemMaterialFilter") == juce::StringArray {"45"}
                && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 1
                && panel.previewEvents()->front().materialId == 45;
            if (auto* dialog = openPalette())
            {
                auto& palette = *dialog->getContentComponent();
                auto* clear = findLabButton (palette, "Clear selection");
                auto* applyButton = findLabButton (palette, "Apply");
                if (clear != nullptr && applyButton != nullptr)
                {
                    clear->onClick();
                    applyButton->onClick();
                }
                else
                {
                    dialog->exitModalState (0);
                    paletteOk = false;
                }
            }
            else
                paletteOk = false;
            paletteOk = paletteOk && panel.getParameterListForTest ("lsystemMaterialFilter").isEmpty();
            if (! paletteOk)
                std::cout << "FAIL L-system material palette selection, cancellation or clear\n";

            ok = ok && paletteOk
                && panel.setParameterChoice ("lsystemOutput", "point-cloud")
                && panel.setParameterNumber ("lsystemFillPoints", 1);
            const auto* colored = panel.preview();
            ok = ok && colored != nullptr
                && colored->objectMaterials == std::vector<guerrero::MaterialId> {45, 45, 45, 67, 67, 67}
                && colored->objectPoints.size() == 6
                && colored->objectPoints[2].x == colored->objectPoints[3].x
                && colored->objectPoints[2].y == colored->objectPoints[3].y
                && colored->objectPoints[2].z == colored->objectPoints[3].z
                && panel.openObjectForTest();
            auto& station = lab->stationPanelForTest();
            station.flushPreviewForTest();
            const auto* full = station.previewEvents();
            ok = ok && full != nullptr && full->size() == 6
                && station.setFilterListsForTest ({}, {"67"});
            const auto* isolated = station.previewEvents();
            ok = ok && isolated != nullptr && isolated->size() == 3
                && std::all_of (isolated->begin(), isolated->end(),
                                [] (const auto& event) { return event.materialId == 67; });
            bool routedCloud = panel.setParameterList ("lsystemSymbolInstruments", {"A,4,8", "D,9"})
                && panel.setParameterBoolean ("lsystemApplySymbolVoices", true);
            const auto* cloud = panel.preview();
            routedCloud = routedCloud && cloud != nullptr && cloud->objectPoints.size() == 9
                && cloud->objectVoices == std::vector<VoiceId> {4, 4, 4, 8, 8, 8, 9, 9, 9}
                && cloud->objectPoints[0].y == cloud->objectPoints[3].y
                && panel.openObjectForTest() && station.basePointCountForTest() == 9
                && station.setFilterListsForTest ({"8"}, {});
            const auto* isolatedVoice = station.previewEvents();
            routedCloud = routedCloud && isolatedVoice != nullptr && isolatedVoice->size() == 3
                && std::all_of (isolatedVoice->begin(), isolatedVoice->end(),
                                [] (const auto& event) { return event.voiceId == 8 && event.materialId == 45; });
            if (! routedCloud)
                std::cout << "FAIL L-system Station routing or voice filter\n";
            ok = ok && routedCloud;
            std::cout << (ok ? "L-system colours: graft overrides, iteration inheritance, Station transfer and filtering"
                             : "FAIL L-system graft colours or transfer filter") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--lsystem-score-graft-check"))
        {
            using guerrero::QuarterTonePitch;
            using guerrero::RationalBeatTime;
            using guerrero::generator::GeneratorParam;
            using guerrero::generator::LSystemGenerator;
            guerrero::Composition source;
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.materialId = 9;
            event.startTime = {1, 1};
            event.duration = {1, 2};
            event.pitch = QuarterTonePitch {60};
            event.chord = {QuarterTonePitch {67}};
            event.dynamics = 0.25;
            event.notationFlags = guerrero::MusicalEvent::kFlagPreferFlats;
            event.setWrittenDynamic (guerrero::WrittenDynamic::Sfz);
            event.writtenArticulations = static_cast<uint8_t> (guerrero::WrittenArticulation::Tenuto);
            event.writtenTechnique = 1;
            event.flavour = 23;
            event.notationFlags |= guerrero::MusicalEvent::kFlagSealed;
            event.articulation = 0x80000002u;
            event.flags = 0xffffffffu;
            source.events.push_back (event);
            event.id = 2;
            event.notationFlags &= ~guerrero::MusicalEvent::kFlagSealed;
            event.startTime = {3, 2};
            event.pitch.reset();
            event.chord.clear();
            source.events.push_back (event);
            event.id = 1; // IDs can overlap across score layers.
            event.voiceId = 9;
            event.startTime = {2, 1};
            event.duration = {1, 1};
            event.pitch = QuarterTonePitch {64};
            event.materialId = 17;
            event.dynamics = 73.0 / 127;
            event.notationFlags = guerrero::MusicalEvent::kFlagHideDynamicMark;
            event.setWrittenDynamic (guerrero::WrittenDynamic::Mf);
            event.writtenArticulations = static_cast<uint8_t> (guerrero::WrittenArticulation::Fermata);
            event.writtenTechnique = 32; // Pedal release, beyond the original 30 techniques.
            event.flavour = 211;
            event.articulation = 0;
            event.flags = 16;
            source.secondLayer.push_back (event);
            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            auto& panel = lab->generatorPanelForTest();
            panel.selectGenerator ("l-system");
            const auto priorUndoCount = document.undoCount();
            compositionlab::ui::LabListField* graftList = nullptr;
            juce::Button* captureB = nullptr;
            juce::Button* inspectA = nullptr;
            juce::Button* inspectB = nullptr;
            const auto findGraftActions = [&] (auto&& find, juce::Component& parent) -> void
            {
                for (auto* child : parent.getChildren())
                {
                    if (child->getTitle() == "Graft B")
                        graftList = dynamic_cast<compositionlab::ui::LabListField*> (child);
                    if (auto* button = dynamic_cast<juce::Button*> (child))
                    {
                        if (button->getTitle() == "Graft B from score") captureB = button;
                        if (button->getTitle() == "See Graft A") inspectA = button;
                        if (button->getTitle() == "See Graft B") inspectB = button;
                    }
                    find (find, *child);
                }
            };
            findGraftActions (findGraftActions, panel);
            bool ok = panel.setParameterList ("rules", {})
                      && panel.setParameterText ("axiom", "B")
                      && lab->selectEventInScoreForTest (false, 0)
                      && lab->selectEventInScoreForTest (false, 1, true)
                      && lab->selectEventInScoreForTest (true, 0, true)
                      && captureB != nullptr && inspectA != nullptr && ! inspectA->isEnabled()
                      && inspectB != nullptr && ! inspectB->isEnabled();
            if (ok)
            {
                lab->scoreViewForTest().setShowSecondLayer (false);
                captureB->onClick();
                lab->scoreViewForTest().setShowSecondLayer (true);
                bool summaryFound = false;
                for (auto* child : panel.getChildren())
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                        if (label->isVisible() && label->getText() == "Graft B · 3 tones · 2 voices · 1 rest")
                            summaryFound = true;
                ok = summaryFound && inspectB->isEnabled() && ! inspectA->isEnabled();
            }
            const auto captured = panel.getParameterListForTest ("graftB");
            const auto* notes = panel.previewEvents();
            ok = ok && captured.size() == 1 && captured[0].startsWith ("score:")
                 && graftList && graftList->itemLabel (0) == "Score / 3 tones / 2 voices"
                 && ! graftList->addItem ("F") && graftList->getItems() == captured
                 && panel.getParameterListForTest ("graftA").isEmpty()
                 && notes != nullptr && notes->size() == 2
                 && (*notes)[0].startTime == RationalBeatTime (0, 1)
                 && (*notes)[0].duration == RationalBeatTime (1, 1)
                 && (*notes)[0].materialId == 9 && (*notes)[0].dynamics == 0.25
                 && (*notes)[0].chord.size() == 1 && (*notes)[0].chord.front() != (*notes)[0].pitch
                 && (*notes)[0].prefersFlats()
                 && (*notes)[0].writtenDynamic() == guerrero::WrittenDynamic::Sfz
                 && (*notes)[0].flavour == 23 && (*notes)[0].writtenTechnique == 1 && (*notes)[0].isSealed()
                 && (*notes)[0].articulation == source.events[0].articulation
                 && (*notes)[0].flags == source.events[0].flags
                 && (*notes)[0].hasWrittenArticulation (guerrero::WrittenArticulation::Tenuto)
                 && (*notes)[1].startTime == RationalBeatTime (2, 1)
                 && (*notes)[1].duration == RationalBeatTime (2, 1)
                 && (*notes)[1].materialId == 17 && (*notes)[1].dynamics == 73.0 / 127
                 && (*notes)[1].writtenDynamic() == guerrero::WrittenDynamic::Mf
                 && ! (*notes)[1].hasDynamicMark()
                 && (*notes)[1].flavour == 211 && (*notes)[1].writtenTechnique == 32
                 && (*notes)[1].articulation == 0 && (*notes)[1].flags == 16
                 && (*notes)[1].hasWrittenArticulation (guerrero::WrittenArticulation::Fermata)
                 && document.undoCount() == priorUndoCount;
            const auto frozen = panel.previewHashForTest();
            auto* copyGraftPassage = findLabButton (panel, "Copy for paste");
            const auto graftPasteSlot = lab->scoreViewForTest().positionForSlot (8, 41);
            const auto graftPasteIdentity = document.identity();
            bool pasteOk = ok && copyGraftPassage != nullptr && copyGraftPassage->isVisible()
                && graftPasteSlot.has_value();
            if (pasteOk)
            {
                copyGraftPassage->onClick();
                pasteOk = document.identity() == graftPasteIdentity && document.undoCount() == priorUndoCount
                    && panel.previewHashForTest() == frozen && lab->pasteScoreAtSlotForTest (8, 41);
                if (pasteOk)
                {
                    const auto& pasted = document.composition().events;
                    pasteOk = pasted.size() == 4 && pasted[2].startTime == graftPasteSlot->start
                        && pasted[2].voiceId == 8 && pasted[2].materialId == 9 && pasted[2].dynamics == 0.25
                        && pasted[2].chord.size() == 1
                        && pasted[2].notationFlags == source.events[0].notationFlags
                        && pasted[2].writtenArticulations == source.events[0].writtenArticulations
                        && pasted[2].articulation == source.events[0].articulation
                        && pasted[2].flags == source.events[0].flags
                        && pasted[2].flavour == source.events[0].flavour && pasted[2].writtenTechnique == 1
                        && pasted[3].startTime == graftPasteSlot->start + RationalBeatTime (2, 1)
                        && pasted[3].materialId == 17 && pasted[3].dynamics == 73.0 / 127
                        && pasted[3].notationFlags == source.secondLayer[0].notationFlags
                        && pasted[3].writtenArticulations == source.secondLayer[0].writtenArticulations
                        && pasted[3].articulation == source.secondLayer[0].articulation
                        && pasted[3].flags == source.secondLayer[0].flags
                        && pasted[3].flavour == source.secondLayer[0].flavour && pasted[3].writtenTechnique == 32
                        && document.undoCount() == priorUndoCount + 1;
                    lab->undoDocument();
                    pasteOk = pasteOk && document.identity() == graftPasteIdentity;
                }
                panel.setParameterText ("axiom", "B");
            }
            if (! pasteOk)
                std::cout << "FAIL L-system score preview copy or slot paste\n";
            ok = ok && pasteOk;
            juce::TemporaryFile graftRecipe (".json");
            GeneratorLabPanel recipeReader;
            recipeReader.selectGenerator ("l-system");
            ok = ok && panel.saveGeneratorSettingsForTest (graftRecipe.getFile())
                 && recipeReader.loadGeneratorSettingsForTest (graftRecipe.getFile())
                 && recipeReader.getParameterListForTest ("graftB") == captured
                 && recipeReader.previewHashForTest() == frozen;
            bool voicesOk = recipeReader.setParameterNumber ("voice", 127)
                && recipeReader.setParameterBoolean ("lsystemKeepGraftVoices", true);
            const auto* voiced = recipeReader.previewEvents();
            voicesOk = voicesOk && voiced != nullptr && voiced->size() == 2
                && voiced->front().voiceId == 127 && voiced->front().chord.size() == 1
                && voiced->back().voiceId == 128;
            voicesOk = voicesOk && recipeReader.setParameterChoice ("lsystemOutput", "point-cloud");
            const auto* voicedCloud = recipeReader.preview();
            voicesOk = voicesOk && voicedCloud != nullptr
                && voicedCloud->objectVoices == std::vector<guerrero::VoiceId> {127, 127, 127, 127, 128, 128};
            if (voicesOk)
            {
                auto& station = lab->stationPanelForTest();
                station.loadGeometryPoints (voicedCloud->objectPoints, "Voiced graft", voicedCloud->objectVoices,
                                            voicedCloud->objectMaterials);
                voicesOk = station.setFilterListsForTest ({"128"}, {});
                const auto* stationPreview = station.previewEvents();
                voicesOk = voicesOk && stationPreview != nullptr && stationPreview->size() == 2
                    && std::all_of (stationPreview->begin(), stationPreview->end(),
                                    [] (const auto& note) { return note.voiceId == 128; });
            }
            voicesOk = recipeReader.setParameterNumber ("voice", 128)
                && recipeReader.statusTextForTest().contains ("exceed voice 128") && voicesOk;
            voicesOk = recipeReader.setParameterBoolean ("lsystemKeepGraftVoices", false)
                && recipeReader.setParameterNumber ("voice", 1)
                && recipeReader.setParameterChoice ("lsystemOutput", "score")
                && recipeReader.previewHashForTest() == frozen && voicesOk;
            if (! voicesOk)
                std::cout << "FAIL captured graft voices, Station filter or voice limit\n";
            ok = ok && voicesOk;
            const auto hasStroke = [&] (int beats)
            {
                const auto* preview = recipeReader.previewEvents();
                return preview && preview->size() == 3 && std::count_if (preview->begin(), preview->end(),
                    [beats] (const auto& note) { return note.materialId != 9 && note.materialId != 17
                        && note.duration == RationalBeatTime (beats, 1); }) == 1;
            };
            auto previousSettings = juce::JSON::parse (graftRecipe.getFile().loadFileAsString());
            juce::TemporaryFile olderGraft (".json");
            bool mixedOk = recipeReader.getParameterBooleanForTest ("lsystemGraftOneStep")
                && recipeReader.setParameterText ("axiom", "BF") && hasStroke (2)
                && recipeReader.setParameterBoolean ("lsystemGraftOneStep", false) && hasStroke (1);
            if (auto* values = previousSettings["parameters"].getDynamicObject())
            {
                values->removeProperty ("lsystemGraftOneStep");
                values->setProperty ("axiom", "BF");
                mixedOk = mixedOk && olderGraft.getFile().replaceWithText (juce::JSON::toString (previousSettings))
                    && recipeReader.loadGeneratorSettingsForTest (olderGraft.getFile())
                    && ! recipeReader.getParameterBooleanForTest ("lsystemGraftOneStep") && hasStroke (1);
            }
            else
                mixedOk = false;
            if (! mixedOk)
                std::cout << "FAIL mixed graft step length or old settings fallback\n";
            ok = recipeReader.loadGeneratorSettingsForTest (graftRecipe.getFile()) && mixedOk && ok;
            auto invalidRecipe = juce::JSON::parse (graftRecipe.getFile().loadFileAsString());
            if (auto* values = invalidRecipe["parameters"].getDynamicObject())
                values->setProperty ("graftB", 3);
            else
                ok = false;
            ok = ok && graftRecipe.getFile().replaceWithText (juce::JSON::toString (invalidRecipe))
                 && ! recipeReader.loadGeneratorSettingsForTest (graftRecipe.getFile())
                 && recipeReader.getParameterListForTest ("graftB") == captured
                 && recipeReader.previewHashForTest() == frozen;
            // Reject malformed score data even in an unused slot before replacing any settings.
            if (auto* values = invalidRecipe["parameters"].getDynamicObject())
            {
                values->setProperty ("graftB", "F");
                values->setProperty ("graftC", "score:0,1,0,1,7;bad");
                ok = ok && graftRecipe.getFile().replaceWithText (juce::JSON::toString (invalidRecipe))
                    && ! recipeReader.loadGeneratorSettingsForTest (graftRecipe.getFile())
                    && recipeReader.getParameterListForTest ("graftB") == captured
                    && recipeReader.getParameterListForTest ("graftC").isEmpty()
                    && recipeReader.previewHashForTest() == frozen;
            }
            lab->scoreViewForTest().clearSelection();
            auto* fromCampos = findLabButton (panel, "From Campos...");
            const auto priorModal = juce::ModalComponentManager::getInstance()->getModalComponent (0);
            if (fromCampos != nullptr)
                fromCampos->onClick();
            ok = ok && fromCampos != nullptr
                 && juce::ModalComponentManager::getInstance()->getModalComponent (0) == priorModal
                 && ! panel.captureGraftForTest (1) && panel.getParameterListForTest ("graftB") == captured
                 && panel.previewHashForTest() == frozen
                 && panel.setParameterText ("axiom", "bF") && panel.previewEvents() != nullptr
                 && panel.previewEvents()->size() == 1;
            const auto priorIdentity = document.identity();
            const auto grammarHash = panel.previewHashForTest();
            ok = ok && ! panel.seeGraftForTest (0) && panel.previewHashForTest() == grammarHash
                 && inspectB != nullptr && inspectB->isEnabled();
            if (ok)
            {
                inspectB->onClick();
                ok = panel.previewHashForTest() == frozen && panel.getParameterListForTest ("graftB") == captured;
            }
            panel.sendToDocumentForTest();
            ok = ok && document.identity() == priorIdentity && document.undoCount() == priorUndoCount;
            panel.flushPreviewForTest();
            ok = ok && panel.previewHashForTest() == grammarHash
                 && panel.setParameterChoice ("lsystemOutput", "point-cloud")
                 && panel.seeGraftForTest (1)
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 6
                 && panel.setParameterText ("axiom", "B")
                 && panel.preview() != nullptr && panel.preview()->objectPoints.size() == 6
                 && panel.preview()->objectMaterials == std::vector<guerrero::MaterialId> {9, 9, 9, 9, 17, 17};

            const auto raisedCloud = panel.preview() != nullptr ? panel.preview()->objectPoints
                                                               : std::vector<guerrero::geometry::Point3> {};
            ok = ok && panel.setParameterBoolean ("graftDynamicsAtZero", true);
            const auto* flattened = panel.preview();
            ok = ok && flattened != nullptr && raisedCloud.size() == 6
                 && flattened->objectPoints.size() == raisedCloud.size()
                 && std::equal (raisedCloud.begin(), raisedCloud.end(), flattened->objectPoints.begin(),
                     [] (const auto& a, const auto& b)
                     { return a.x == b.x && a.y == b.y && a.z > 0.0 && b.z == 0.0; });
            const auto flatPoints = flattened != nullptr ? flattened->objectPoints
                                                         : std::vector<guerrero::geometry::Point3> {};
            const auto flatHash = panel.previewHashForTest();
            ok = ok && panel.setParameterNumber ("thetaNoise", 25)
                 && panel.setParameterNumber ("phiNoise", 15)
                 && panel.previewHashForTest() == flatHash
                 && panel.setParameterBoolean ("scoreGraftNoise", true)
                 && panel.previewHashForTest() != flatHash;
            const auto noisyHash = panel.previewHashForTest();
            if (const auto* noisy = panel.preview(); ok && noisy && noisy->objectPoints.size() == flatPoints.size())
            {
                const auto distance = [] (const auto& a, const auto& b)
                { return std::hypot (a.x - b.x, a.y - b.y, a.z - b.z); };
                for (size_t i = 0; i < flatPoints.size(); ++i)
                    for (size_t j = i + 1; j < flatPoints.size(); ++j)
                        ok = ok && std::abs (distance (flatPoints[i], flatPoints[j])
                               - distance (noisy->objectPoints[i], noisy->objectPoints[j])) < 1e-10;
            }
            else
            {
                ok = false;
            }
            ok = ok && panel.seeGraftForTest (1) && panel.previewHashForTest() == noisyHash
                 && panel.setParameterBoolean ("scoreGraftNoise", false)
                 && panel.previewHashForTest() == flatHash;
            ok = ok && panel.setParameterNumber ("graftScaleA", 0.5)
                 && panel.previewHashForTest() == flatHash
                 && panel.setParameterNumber ("graftScaleB", 1.5);
            const auto* scaled = panel.preview();
            ok = ok && scaled != nullptr && scaled->objectPoints.size() == flatPoints.size()
                 && std::equal (flatPoints.begin(), flatPoints.end(), scaled->objectPoints.begin(),
                     [] (const auto& a, const auto& b)
                     { return std::abs (b.x - 1.5 * a.x) < 1e-10 && std::abs (b.y - 1.5 * a.y) < 1e-10 && b.z == a.z; })
                 && panel.setParameterNumber ("graftScaleB", 1);
            ok = ok && panel.setParameterNumber ("graftScaleB", 1.25)
                 && panel.setParameterNumber ("graftScale", 0.05)
                 && panel.getParameterBooleanForTest ("lsystemGraftScaleEnabled")
                 && panel.previewHashForTest() != flatHash;
            const auto smallGraft = panel.previewHashForTest();
            ok = ok && panel.setParameterBoolean ("lsystemGraftScaleEnabled", false)
                 && panel.seeGraftForTest (1) && panel.previewHashForTest() == flatHash
                 && panel.saveGeneratorSettingsForTest (graftRecipe.getFile())
                 && recipeReader.loadGeneratorSettingsForTest (graftRecipe.getFile())
                 && recipeReader.getParameterNumberForTest ("graftScaleB") == 1.25
                 && recipeReader.getParameterNumberForTest ("graftScale") == 0.05
                 && ! recipeReader.getParameterBooleanForTest ("lsystemGraftScaleEnabled")
                 && recipeReader.previewHashForTest() == flatHash
                 && recipeReader.setParameterBoolean ("lsystemGraftScaleEnabled", true)
                 && recipeReader.previewHashForTest() == smallGraft
                 && panel.setParameterBoolean ("lsystemGraftScaleEnabled", true)
                 && panel.previewHashForTest() == smallGraft
                 && panel.setParameterNumber ("graftScale", 1)
                 && panel.setParameterNumber ("graftScaleB", 1)
                 && panel.setParameterChoice ("lsystemOutput", "score")
                 && panel.previewHashForTest() == frozen;

            const auto replay = LSystemGenerator().generate ({
                {"rules", GeneratorParam::makeText ("")},
                {"axiom", GeneratorParam::makeText ("B")},
                {"graftB", GeneratorParam::makeText (captured.joinIntoString ("").toStdString())}
            }, 12345);
            ok = ok && replay.success && replay.provenance.outputHash == frozen;
            guerrero::generator::LSystemDrawing scoreGraftDrawing;
            ok = ok && LSystemGenerator().draw (replay.provenance.params, 12345, scoreGraftDrawing).empty()
                 && ! scoreGraftDrawing.segments.empty()
                 && std::all_of (scoreGraftDrawing.segments.begin(), scoreGraftDrawing.segments.end(),
                                 [] (const auto& segment) { return segment.graftSlot == 1; });

            auto grace = source.events.front();
            grace.startTime = {3, 2};
            grace.duration = {0};
            grace.notationFlags |= guerrero::MusicalEvent::kFlagGraceNote;
            grace.chord.clear();
            std::string graceGraft;
            const auto captureGrace = LSystemGenerator::captureScoreGraft ({source.events.front(), grace}, graceGraft);
            guerrero::generator::GeneratorParams graceRecipe {
                {"rules", GeneratorParam::makeText ("")}, {"axiom", GeneratorParam::makeText ("B")},
                {"graftB", GeneratorParam::makeText (graceGraft)}};
            const auto gracePassage = LSystemGenerator().generate (graceRecipe, 12345);
            const bool capturedGrace = captureGrace.empty() && gracePassage.success
                && gracePassage.material.events.size() == 2
                && gracePassage.material.events.front().duration == RationalBeatTime (4)
                && gracePassage.material.events.back().startTime == RationalBeatTime (4)
                && gracePassage.material.events.back().duration == RationalBeatTime (0)
                && gracePassage.material.events.back().isGraceNote()
                && gracePassage.material.events.back().flavour == grace.flavour;
            const auto captureSingleGrace = LSystemGenerator::captureScoreGraft ({grace}, graceGraft);
            graceRecipe["graftB"] = GeneratorParam::makeText (graceGraft);
            const auto singleGrace = LSystemGenerator().generate (graceRecipe, 12345);
            const bool singleGraceOk = captureSingleGrace.empty() && singleGrace.success
                && singleGrace.material.events.size() == 1 && singleGrace.material.events.front().isGraceNote()
                && singleGrace.material.events.front().startTime == RationalBeatTime (0);
            if (! capturedGrace || ! singleGraceOk)
                std::cout << "FAIL score graft grace-note timing\n";
            ok = ok && capturedGrace && singleGraceOk;
            {
                upic::GuerreroDocument graceDocument;
                graceDocument.setComposition (guerrero::Composition {});
                auto graceLab = std::make_unique<CompositionLabComponent>();
                graceLab->setDocument (&graceDocument);
                graceLab->selectGenerator ("l-system");
                auto& gracePanel = graceLab->generatorPanelForTest();
                const auto beforeGrace = graceDocument.identity();
                const auto beforeGraceUndo = graceDocument.undoCount();
                bool sentGrace = singleGraceOk && gracePanel.setParameterList ("rules", {})
                    && gracePanel.setParameterList ("graftB", {juce::String (graceGraft)})
                    && gracePanel.setParameterText ("axiom", "B");
                if (sentGrace)
                    gracePanel.sendToDocumentForTest();
                const auto savedGrace = guerrero::saveComposition (graceDocument.composition());
                const auto restoredGrace = savedGrace.success ? guerrero::loadComposition (savedGrace.text)
                                                              : guerrero::CompositionLoadResult {};
                sentGrace = sentGrace && graceDocument.undoCount() == beforeGraceUndo + 1
                    && restoredGrace.success && restoredGrace.composition.events.size() == 1
                    && restoredGrace.composition.events.front().isGraceNote()
                    && restoredGrace.composition.generatorPassages.size() == 1
                    && restoredGrace.composition.generatorPassages.front().startBeat
                        == restoredGrace.composition.generatorPassages.front().endBeat;
                if (sentGrace)
                {
                    const auto registry = guerrero::generator::GeneratorRegistry::builtins();
                    const auto graceReplay = guerrero::generator::replayPassage (registry, restoredGrace.composition.generatorPassages.front());
                    sentGrace = graceReplay.success && graceReplay.material.events.size() == 1
                        && graceReplay.material.events.front().isGraceNote()
                        && graceReplay.material.events.front().duration == RationalBeatTime (0)
                        && graceDocument.undo() && graceDocument.identity() == beforeGrace;
                }
                if (! sentGrace)
                    std::cout << "FAIL grace-only graft send, save, replay or undo\n";
                ok = ok && sentGrace;
            }

            auto triad = source.events.front();
            triad.chord.push_back ({72});
            std::string triadText;
            bool chordVoicesOk = LSystemGenerator::captureScoreGraft ({triad}, triadText).empty();
            guerrero::generator::GeneratorParams triadRecipe {
                {"rules", GeneratorParam::makeText ("")}, {"axiom", GeneratorParam::makeText ("B")},
                {"lsystemTwoVoices", GeneratorParam::makeBoolean (true)},
                {"graftB", GeneratorParam::makeText (triadText)}};
            const auto limited = LSystemGenerator().generate (triadRecipe, 12345);
            chordVoicesOk = chordVoicesOk && limited.success && limited.material.events.size() == 1
                && limited.material.events.front().voiceId == 1 && limited.material.events.front().chord.size() == 2;
            auto rotatedRecipe = triadRecipe;
            rotatedRecipe["globalRotateX"] = GeneratorParam::makeNumber (180);
            const auto rotated = LSystemGenerator().generate (rotatedRecipe, 12345);
            guerrero::Composition rotatedScore;
            rotatedScore.events = rotated.material.events;
            const auto savedTriad = guerrero::saveComposition (rotatedScore);
            const auto loadedTriad = guerrero::loadComposition (savedTriad.text);
            const auto& notesAfterLoad = loadedTriad.composition.events;
            const bool rotationOk = rotated.success && savedTriad.success
                && loadedTriad.success && notesAfterLoad.size() == 1 && notesAfterLoad[0].pitch
                && notesAfterLoad[0].chord.size() == 2
                && notesAfterLoad[0].pitch->value < notesAfterLoad[0].chord[0].value
                && notesAfterLoad[0].chord[0].value < notesAfterLoad[0].chord[1].value
                && notesAfterLoad[0].dynamics == triad.dynamics;
            if (! rotationOk)
                std::cout << "FAIL rotated score graft chord ordering or reload\n";
            ok = ok && rotationOk;

            auto shortRecipe = triadRecipe;
            shortRecipe["durationBeats"] = GeneratorParam::makeNumber (0.001);
            const auto oneTickChord = LSystemGenerator().generate (shortRecipe, 12345);
            shortRecipe["axiom"] = GeneratorParam::makeText ("FFB");
            const auto tooManySteps = LSystemGenerator().generate (shortRecipe, 12345);
            const bool shortGraftOk = oneTickChord.success && oneTickChord.material.events.size() == 1
                && oneTickChord.material.events.front().chord.size() == 2
                && oneTickChord.material.events.front().duration == RationalBeatTime (1, 960)
                && ! tooManySteps.success && tooManySteps.error.find ("too short") != std::string::npos;
            if (! shortGraftOk)
                std::cout << "FAIL single-tick chord graft or ordinary step duration limit\n";
            chordVoicesOk = chordVoicesOk && shortGraftOk;
            triadRecipe["manualSeedPoints"] = GeneratorParam::makeText ("2,90");
            const auto seededChord = LSystemGenerator().generate (triadRecipe, 12345);
            chordVoicesOk = chordVoicesOk && seededChord.success && seededChord.material.events.size() == 1
                && seededChord.material.events.front().startTime == RationalBeatTime (2, 1)
                && seededChord.material.events.front().chord.size() == 2
                && seededChord.material.events.front().chord.back().value
                    == limited.material.events.front().chord.back().value + 24;
            triadRecipe.erase ("manualSeedPoints");
            triadRecipe["lsystemTwoVoices"] = GeneratorParam::makeBoolean (false);
            triadRecipe["graftB"] = GeneratorParam::makeText ("score:0,1,0,0.25,9;0,1,0.5,0.25,9;0,1,1,0.25,9");
            const auto legacyGraft = LSystemGenerator().generate (triadRecipe, 12345);
            chordVoicesOk = chordVoicesOk && legacyGraft.success && legacyGraft.material.events.size() == 3
                && std::all_of (legacyGraft.material.events.begin(), legacyGraft.material.events.end(),
                                [] (const auto& note) { return note.chord.empty(); });
            auto invalidFlagsRecipe = triadRecipe;
            invalidFlagsRecipe["graftB"] = GeneratorParam::makeText ("score:0,1,0,0.25,9,0,0,0,0,0,4294967296");
            const auto invalidFlags = LSystemGenerator().generate (invalidFlagsRecipe, 12345);
            chordVoicesOk = chordVoicesOk && ! invalidFlags.success && invalidFlags.material.empty();
            auto middle = source.events.front();
            middle.duration = {1, 1};
            middle.chord.clear();
            auto rest = source.events[1];
            rest.startTime = {0, 1};
            rest.duration = {1, 1};
            auto tail = rest;
            tail.startTime = {2, 1};
            tail.duration = {2, 1};
            std::string spacedGraft;
            const bool capturedSilence = LSystemGenerator::captureScoreGraft ({rest, middle, tail}, spacedGraft).empty();
            triadRecipe["graftB"] = GeneratorParam::makeText (spacedGraft);
            const auto spaced = LSystemGenerator().generate (triadRecipe, 12345);
            triadRecipe["lsystemOutput"] = GeneratorParam::makeText ("point-cloud");
            const auto spacedCloud = LSystemGenerator().generate (triadRecipe, 12345);
            const bool silenceOk = capturedSilence && spaced.success && spaced.material.events.size() == 1
                && spaced.material.events[0].startTime == RationalBeatTime (1, 1)
                && spaced.material.events[0].duration == RationalBeatTime (1, 1)
                && spacedCloud.success && spacedCloud.material.objectPoints.size() == 2;
            if (! silenceOk)
                std::cout << "FAIL leading and trailing graft silence\n";
            ok = ok && silenceOk;
            if (! chordVoicesOk)
                std::cout << "FAIL captured chord allocation or legacy graft replay\n";
            ok = ok && chordVoicesOk;

            const auto beforeSeeds = document.identity();
            const auto undoBeforeSeeds = document.undoCount();
            bool seedsOk = panel.setParameterText ("axiom", "F")
                && panel.setParameterBoolean ("seedFromDocument", true)
                && lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (true, 0, true)
                && lab->selectEventInScoreForTest (false, 1, true);
            auto* captureSeeds = findLabButton (panel, "Capture score seeds");
            seedsOk = seedsOk && captureSeeds != nullptr;
            if (seedsOk)
            {
                captureSeeds->onClick();
                const auto* seeded = panel.previewEvents();
                seedsOk = panel.getParameterListForTest ("manualSeedPoints")
                              == juce::StringArray {"1,60", "1,67", "2,64"}
                    && seeded != nullptr && seeded->size() == 3
                    && seeded->back().startTime == RationalBeatTime (2, 1);
                const auto seededHash = panel.previewHashForTest();
                seedsOk = seedsOk && lab->selectEventInScoreForTest (false, 1);
                captureSeeds->onClick();
                seedsOk = seedsOk && panel.previewHashForTest() == seededHash
                    && document.identity() == beforeSeeds && document.undoCount() == undoBeforeSeeds;
                juce::TemporaryFile seedSettings (".json");
                seedsOk = seedsOk && panel.saveGeneratorSettingsForTest (seedSettings.getFile())
                    && recipeReader.loadGeneratorSettingsForTest (seedSettings.getFile())
                    && recipeReader.previewHashForTest() == seededHash;
            }
            auto fractional = source.events.front();
            fractional.startTime = {7, 3};
            std::string seedText;
            seedsOk = seedsOk && LSystemGenerator::captureManualSeeds ({fractional, fractional}, seedText).empty()
                && seedText == "7/3,60;7/3,67";
            if (! seedsOk)
                std::cout << "FAIL L-system score selection seed capture\n";
            ok = ok && seedsOk;
            ok = ok && lab->selectEventInScoreForTest (true, 0)
                && panel.captureGraftForTest (1)
                && panel.getParameterListForTest ("graftB") != captured
                && panel.getParameterListForTest ("graftA").isEmpty()
                && panel.getParameterListForTest ("graftC").isEmpty()
                && panel.getParameterListForTest ("graftD").isEmpty()
                && document.identity() == beforeSeeds;
            std::cout << (ok ? "From Campos: graft and seed capture, isolated previews, graft placement, recipes and replay"
                             : "FAIL From Campos score-graft capture or replay") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--inverse-julia-check"))
        {
            using guerrero::RationalBeatTime;
            using guerrero::generator::GeneratorParam;
            guerrero::generator::FractalScapeGenerator generator;
            guerrero::generator::GeneratorParams recipe {
                {"mode", GeneratorParam::makeText ("inverse-julia")},
                {"centreX", GeneratorParam::makeNumber (0)},
                {"juliaReal", GeneratorParam::makeNumber (0)},
                {"juliaImag", GeneratorParam::makeNumber (0)},
                {"inversePoints", GeneratorParam::makeInteger (512)}
            };
            const auto first = generator.generate (recipe, 5);
            const auto replay = generator.generate (first.provenance.params, 5);
            const auto otherSeed = generator.generate (recipe, 6);
            bool ok = first.success && first.material.events.size() == 512
                      && replay.success && otherSeed.success
                      && replay.provenance.outputHash == first.provenance.outputHash
                      && otherSeed.provenance.outputHash != first.provenance.outputHash;
            const auto travel = 4.0 - 166.0 / 960.0;
            for (const auto& event : first.material.events)
            {
                const auto x = (event.startTime.toDouble() / travel - 0.5) * 3.0;
                const auto y = (static_cast<double> (event.pitch->value - 48) / 36.0 - 0.5) * 3.0;
                ok = ok && std::abs (std::hypot (x, y) - 1.0) < 0.05;
            }
            recipe["inversePoints"] = GeneratorParam::makeInteger (100001);
            ok = ok && ! generator.generate (recipe, 5).success;

            auto panel = std::make_unique<GeneratorLabPanel>();
            guerrero::Composition score;
            panel->setComposition (&score);
            panel->selectGenerator ("fractal-scape");
            bool inverseFromMatrix = panel->setParameterChoice ("mode", "julia")
                && panel->setParameterNumber ("centreX", 0.1)
                && panel->setParameterNumber ("juliaReal", -0.123)
                && panel->setParameterNumber ("juliaImag", 0.25);
            const auto juliaHash = panel->previewHashForTest();
            auto work = panel->makeFractalMatrixForTest();
            const auto editInverse = [&work] (const char* command, int count)
            {
                auto* open = work != nullptr ? findLabButton (*work, command) : nullptr;
                if (open == nullptr || ! open->isVisible())
                    return false;
                open->onClick();
                auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                if (dialog == nullptr)
                    return false;
                auto& editor = *dialog->getContentComponent();
                auto* apply = findLabButton (editor, "Apply");
                for (auto* child : editor.getChildren())
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "Inverse points" && apply != nullptr)
                    {
                        field->setValue (count);
                        apply->onClick();
                        if (! dialog->isCurrentlyModal())
                            return true;
                        break;
                    }
                dialog->exitModalState (0);
                return false;
            };
            inverseFromMatrix = inverseFromMatrix && editInverse ("Julia inverse...", 128)
                && panel->getParameterChoiceTextForTest ("mode") == "Inverse Julia"
                && panel->getParameterNumberForTest ("juliaReal") == -0.123
                && panel->getParameterNumberForTest ("juliaImag") == 0.25
                && panel->getParameterNumberForTest ("centreX") == 0
                && panel->getParameterNumberForTest ("inversePoints") == 128;
            const auto inverseHash = panel->previewHashForTest();
            inverseFromMatrix = inverseFromMatrix && editInverse ("Inverse points...", 512)
                && panel->getParameterNumberForTest ("inversePoints") == 512
                && panel->previewHashForTest() != inverseHash;
            auto* back = work != nullptr ? findLabButton (*work, "Back") : nullptr;
            if (back != nullptr && back->isEnabled())
                back->onClick();
            inverseFromMatrix = inverseFromMatrix && panel->getParameterChoiceTextForTest ("mode") == "Julia"
                && panel->previewHashForTest() == juliaHash;
            if (! inverseFromMatrix)
                std::cout << "FAIL opening or editing Inverse Julia from the Julia work matrix\n";
            ok = ok && inverseFromMatrix && panel->setParameterBoolean ("inverseMatrix", false);
            const auto previewCount = [&panel]()
            {
                const auto* events = panel->previewEvents();
                return events != nullptr ? events->size() : size_t {0};
            };
            ok = ok && panel->setParameterChoice ("mode", "inverse-julia")
                 && panel->setParameterNumber ("centreX", 0)
                 && panel->setParameterNumber ("juliaReal", 0)
                 && panel->setParameterNumber ("juliaImag", 0)
                 && panel->setParameterNumber ("inversePoints", 125) && previewCount() == 125
                 && panel->setParameterNumber ("inversePoints", 512) && previewCount() == 512
                 && panel->setParameterNumber ("areaRight", 0.5)
                 && panel->setParameterChoice ("fractalArea", "preserve");
            const auto kept = previewCount();
            ok = ok && panel->setParameterChoice ("fractalArea", "exclude")
                 && kept > 0 && previewCount() > 0 && kept + previewCount() == 512
                 && panel->setParameterChoice ("fractalArea", "all")
                 && panel->setParameterBoolean ("inverseMatrix", true);
            const auto matrixCount = previewCount();
            ok = ok && matrixCount > 0 && matrixCount < 512
                 && panel->setParameterChoice ("filamentMode", "unit")
                 && previewCount() > 0 && previewCount() <= matrixCount
                 && panel->addToMosaicForTest (11) && panel->seeMosaicForTest();
            const auto sentCount = previewCount();
            panel->sendToDocumentForTest();
            const auto saved = guerrero::saveComposition (score);
            const auto reloaded = saved.success ? guerrero::loadComposition (saved.text)
                                                : guerrero::CompositionLoadResult{};
            ok = ok && reloaded.success && reloaded.composition.events.size() == sentCount
                 && std::all_of (score.events.begin(), score.events.end(), [] (const auto& event)
                                { return event.materialId == 11
                                      && event.startTime + event.duration <= RationalBeatTime (4, 1); });
            std::cout << (ok ? "Inverse Julia: unit circle, seeded samples, area, work matrix, mosaic and reload"
                             : "FAIL Inverse Julia sampling or score transfer") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--fractal-score-model-check"))
        {
            using namespace guerrero;
            using namespace guerrero::generator;
            std::vector<MusicalEvent> selection (2);
            selection[0].startTime = {1};
            selection[0].pitch = QuarterTonePitch {60};
            selection[0].chord = {{84}};
            selection[0].materialId = 170;
            selection[1].startTime = {3};
            selection[1].pitch = QuarterTonePitch {72};
            selection[1].materialId = 42;
            auto panelStorage = std::make_unique<GeneratorLabPanel>();
            auto& panel = *panelStorage;
            panel.selectGenerator ("fractal-scape");
            panel.getSelectedScoreEvents = [&selection] { return selection; };
            const auto imported = findLabButton (panel, "From score");
            const bool zoomed = panel.setParameterNumber ("span", 0.25)
                && panel.setParameterNumber ("centreX", 0.5)
                && panel.setParameterNumber ("matrixClass", 4);
            if (imported != nullptr)
                imported->onClick();
            bool ok = zoomed && imported != nullptr && panel.getParameterChoiceTextForTest ("mode") == "Score model"
                && panel.getParameterNumberForTest ("span") == 3.0
                && panel.getParameterNumberForTest ("centreX") == -0.5
                && panel.getParameterNumberForTest ("matrixClass") == -1
                && panel.getParameterListForTest ("fractalScoreModel") == juce::StringArray {"0,0,170", "0,1,170", "1,0.5,42"}
                && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 3
                && panel.setParameterBoolean ("fractalModelColourByOrigin", true);
            if (ok && panel.setParameterNumber ("span", 4.0))
                imported->onClick();
            ok = ok && panel.getParameterNumberForTest ("span") == 4.0
                && panel.setParameterChoice ("mode", "mandelbrot")
                && panel.setParameterNumber ("centreX", 0.25);
            auto sourceMatrix = panel.makeFractalMatrixForTest();
            auto* importInMatrix = sourceMatrix != nullptr ? findLabButton (*sourceMatrix, "From score") : nullptr;
            auto* backToMatrix = sourceMatrix != nullptr ? findLabButton (*sourceMatrix, "Back") : nullptr;
            const auto mandelbrotHash = panel.previewHashForTest();
            bool matrixImportOk = importInMatrix != nullptr && importInMatrix->isEnabled() && backToMatrix != nullptr;
            if (matrixImportOk)
            {
                const auto originalModel = panel.getParameterListForTest ("fractalScoreModel");
                panel.getSelectedScoreEvents = [] { return std::vector<MusicalEvent> {}; };
                importInMatrix->onClick();
                matrixImportOk = panel.previewHashForTest() == mandelbrotHash
                    && panel.getParameterListForTest ("fractalScoreModel") == originalModel
                    && ! backToMatrix->isEnabled();
                panel.getSelectedScoreEvents = [&selection] { return selection; };
                importInMatrix->onClick();
                matrixImportOk = matrixImportOk && panel.getParameterChoiceTextForTest ("mode") == "Score model"
                    && panel.getParameterNumberForTest ("centreX") == -0.5
                    && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 3 && backToMatrix->isEnabled();
                const auto firstImportHash = panel.previewHashForTest();
                panel.getSelectedScoreEvents = [&selection]
                {
                    auto unison = selection.back();
                    unison.voiceId = 2;
                    auto other = unison;
                    other.voiceId = 3;
                    other.materialId = 17;
                    return std::vector<MusicalEvent> {selection.back(), unison, other};
                };
                importInMatrix->onClick();
                const juce::StringArray weighted {"0.5,0.5,17", "0.5,0.5,42,2"};
                const juce::TemporaryFile modelFile (".json");
                auto reload = std::make_unique<GeneratorLabPanel>();
                reload->selectGenerator ("fractal-scape");
                matrixImportOk = matrixImportOk && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 1
                    && panel.previewEvents()->front().materialId == 42
                    && panel.getParameterListForTest ("fractalScoreModel") == weighted
                    && panel.saveGeneratorSettingsForTest (modelFile.getFile())
                    && reload->loadGeneratorSettingsForTest (modelFile.getFile())
                    && reload->getParameterListForTest ("fractalScoreModel") == weighted
                    && reload->setParameterNumber ("matrixClass", 3)
                    && reload->previewEvents() && reload->previewEvents()->size() == 1
                    && reload->previewEvents()->front().materialId == 42;
                bool stationOk = false;
                reload->onObjectOpened = [&stationOk] (const GeneratedMaterial& cloud, const juce::String&)
                {
                    stationOk = cloud.objectPoints.size() == 1 && cloud.objectPoints.front().z == 3.0
                        && cloud.objectMaterials == std::vector<MaterialId> {42};
                };
                if (auto matrix = reload->makeFractalMatrixForTest())
                    if (auto* open = findLabButton (*matrix, "3D Station"); open && open->isEnabled())
                        open->onClick();
                if (! stationOk)
                    std::cout << "FAIL score unison count or origin in Station transfer\n";
                matrixImportOk = matrixImportOk && stationOk;
                backToMatrix->onClick();
                panel.getSelectedScoreEvents = [&selection] { return selection; };
                matrixImportOk = matrixImportOk && panel.previewHashForTest() == firstImportHash
                    && panel.getParameterListForTest ("fractalScoreModel") == originalModel
                    && backToMatrix->isEnabled();
                if (! matrixImportOk)
                {
                    std::cout << "FAIL restoring the previous Fractal Scape score selection\n";
                    setApplicationReturnValue (1);
                    quit();
                    return;
                }
                backToMatrix->onClick();
                matrixImportOk = matrixImportOk && panel.previewHashForTest() == mandelbrotHash
                    && panel.getParameterNumberForTest ("centreX") == 0.25
                    && panel.getParameterChoiceTextForTest ("mode") == "Mandelbrot";
                importInMatrix->onClick();
                matrixImportOk = matrixImportOk && panel.getParameterChoiceTextForTest ("mode") == "Score model";
            }
            if (! matrixImportOk)
                std::cout << "FAIL score import directly into the Work matrix\n";
            ok = ok && matrixImportOk;
            const auto updateModel = [&sourceMatrix] (double x, double y, int steps, int breaks, bool origin, int axes, double factor = 1.0)
            {
                auto* settings = sourceMatrix != nullptr ? findLabButton (*sourceMatrix, "Model settings...") : nullptr;
                if (settings == nullptr || ! settings->isVisible())
                    return false;
                settings->onClick();
                auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                if (dialog == nullptr)
                    return false;
                auto& editor = *dialog->getContentComponent();
                auto* apply = findLabButton (editor, "Apply");
                auto* colour = findLabButton (editor, "Colour by origin");
                auto* fill = findLabButton (editor, "Fill short gaps");
                if (fill && fill->onClick)
                {
                    fill->setToggleState (factor == 5, juce::dontSendNotification);
                    fill->onClick();
                }
                int fields = 0;
                int shifts = 0;
                for (auto* child : editor.getChildren())
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                    {
                        const auto caption = field->getCaption();
                        if (caption == "Shift model X" || caption == "Shift model Y" || caption == "Condensation")
                        {
                            for (auto* control : editor.getChildren())
                                if (auto* slider = dynamic_cast<juce::Slider*> (control);
                                    slider != nullptr && slider->getTitle() == caption)
                                {
                                    const auto probe = caption == "Condensation" ? 2.0 : -1.0;
                                    field->setValue (probe, true);
                                    if (slider->getValue() != probe)
                                        continue;
                                    const auto value = caption == "Condensation" ? factor : caption == "Shift model X" ? x : y;
                                    slider->setValue (value, juce::sendNotificationSync);
                                    if (std::abs (field->getValue() - value) < 1e-8)
                                        ++shifts;
                                }
                        }
                        else if (caption == "Max empty columns")
                        {
                            if (field->isEnabled() != (factor == 5))
                                continue;
                            field->setValue (factor == 5 ? 7 : 5);
                        }
                        else if (caption == "Mandelbrot steps") field->setValue (steps);
                        else if (caption == "Breaks per duration") field->setValue (breaks);
                        else continue;
                        ++fields;
                    }
                auto* axisChoice = [&editor]() -> juce::ComboBox*
                {
                    for (auto* child : editor.getChildren())
                        if (child->getTitle() == "Interaction axes")
                            return dynamic_cast<juce::ComboBox*> (child);
                    return nullptr;
                }();
                if (apply && colour && fill && fields == 6 && shifts == 3 && axisChoice && axisChoice->getNumItems() == 3)
                {
                    axisChoice->setSelectedId (axes, juce::sendNotificationSync);
                    colour->setToggleState (origin, juce::dontSendNotification);
                    apply->onClick();
                    if (! dialog->isCurrentlyModal())
                        return true;
                }
                dialog->exitModalState (0);
                return false;
            };
            const auto originalModelHash = panel.previewHashForTest();
            bool modelControlsOk = matrixImportOk && updateModel (0, 0, 0, 0, true, 1, 5)
                && panel.getParameterNumberForTest ("fractalModelCondensation") == 5
                && panel.getParameterBooleanForTest ("fractalFill")
                && panel.getParameterNumberForTest ("fractalFillLimit") == 7
                && panel.previewEvents() && panel.previewHashForTest() != originalModelHash
                && updateModel (0.1, 0.2, 0, 1, false, 2)
                && ! panel.getParameterBooleanForTest ("fractalFill")
                && panel.getParameterChoiceTextForTest ("fractalModelAxes") == "Take X only";
            const auto* changed = panel.previewEvents();
            modelControlsOk = modelControlsOk && changed != nullptr && changed->size() == 2
                && changed->front().materialId == 0 && panel.previewHashForTest() != originalModelHash
                && updateModel (6, 0, 1, 0, true, 3)
                && panel.getParameterChoiceTextForTest ("fractalModelAxes") == "Take Y only"
                && panel.getParameterNumberForTest ("fractalModelSteps") == 1
                && panel.previewEvents() == nullptr
                && updateModel (0, 0, 0, 0, true, 2) && panel.previewHashForTest() == originalModelHash;
            if (! modelControlsOk)
                std::cout << "FAIL Work matrix model settings, empty view or restore\n";
            ok = ok && modelControlsOk;
            sourceMatrix.reset();
            juce::TemporaryFile recipe (".json");
            auto restored = std::make_unique<GeneratorLabPanel>();
            restored->selectGenerator ("fractal-scape");
            ok = ok && panel.setParameterNumber ("fractalModelCondensation", 5)
                && panel.saveGeneratorSettingsForTest (recipe.getFile())
                && restored->loadGeneratorSettingsForTest (recipe.getFile())
                && restored->getParameterNumberForTest ("fractalModelCondensation") == 5
                && restored->previewHashForTest() == panel.previewHashForTest()
                && restored->setParameterNumber ("fractalModelCondensation", 1)
                && panel.setParameterNumber ("fractalModelCondensation", 1)
                && restored->getParameterChoiceTextForTest ("fractalModelAxes") == "Take X only"
                && restored->previewHashForTest() == panel.previewHashForTest();
            std::vector<MaterialId> copied;
            panel.onCopyForPaste = [&copied] (auto events, const juce::String&)
            {
                for (const auto& event : events)
                    copied.push_back (event.materialId);
                std::sort (copied.begin(), copied.end());
            };
            if (auto* work = findLabButton (panel, "Work matrix..."))
                work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                if (auto* copy = findLabButton (*dialog->getContentComponent(), "Copy for paste"))
                    copy->onClick();
                if (dialog->isCurrentlyModal())
                    dialog->exitModalState (0);
            }
            ok = ok && copied == std::vector<MaterialId> {42, 170, 170};
            panel.onCopyForPaste = {};
            std::vector<MaterialId> stationMaterials;
            restored->onObjectOpened = [&stationMaterials] (const GeneratedMaterial& cloud, const juce::String&)
            {
                stationMaterials = cloud.objectMaterials;
                std::sort (stationMaterials.begin(), stationMaterials.end());
            };
            if (auto* work = findLabButton (*restored, "Work matrix..."))
                work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                if (auto* station = findLabButton (*dialog->getContentComponent(), "3D Station"))
                    station->onClick();
                if (dialog->isCurrentlyModal())
                    dialog->exitModalState (0);
            }
            restored->onObjectOpened = {};
            ok = ok && stationMaterials == copied;

            FractalScapeGenerator generator;
            GeneratorParams params {{"mode", GeneratorParam::makeText ("score-model")},
                                    {"fractalScoreModel", GeneratorParam::makeText ("0.5,0.5")},
                                    {"gridX", GeneratorParam::makeInteger (9)},
                                    {"gridY", GeneratorParam::makeInteger (9)}};
            const auto fixed = generator.generate (params, 1);
            params["fractalModelSteps"] = GeneratorParam::makeInteger (1);
            const auto moved = generator.generate (params, 1);
            params["fractalModelShiftX"] = GeneratorParam::makeNumber (6.0);
            const auto outside = generator.generate (params, 1);
            params["fractalModelSteps"] = GeneratorParam::makeInteger (0);
            params["fractalModelShiftX"] = GeneratorParam::makeNumber (0);
            params["fractalModelColourByOrigin"] = GeneratorParam::makeBoolean (true);
            params["fractalScoreModel"] = GeneratorParam::makeText ("0.5,0.5,170;0.51,0.5,17;0.52,0.5,170;0.53,0.5,17");
            const auto collision = generator.generate (params, 1);
            ok = ok && fixed.success && fixed.fractalMatrix.cells[4 * 9 + 4].transferred
                && moved.success && moved.fractalMatrix.cells[4 * 9 + 5].transferred
                && ! moved.fractalMatrix.cells[4 * 9 + 4].transferred
                && ! outside.success && outside.material.events.empty()
                && collision.success && collision.fractalMatrix.cells[4 * 9 + 4].sourceClass == 4
                && collision.fractalMatrix.cells[4 * 9 + 4].originMaterial == 17
                && collision.material.events.front().materialId == 17;
            params["fractalScoreModel"] = GeneratorParam::makeText ("0.25,0.5,17;0.75,0.5,17");
            params["matrixReading"] = GeneratorParam::makeText ("top-down");
            params["durationBeats"] = GeneratorParam::makeNumber (9);
            const auto withGap = generator.generate (params, 1);
            params["matrixSkipEmptyColumns"] = GeneratorParam::makeBoolean (true);
            const auto compact = generator.generate (params, 1);
            const auto compactReplay = generator.generate (compact.provenance.params, 1);
            const bool compactOk = withGap.success && withGap.material.events.size() == 2
                && withGap.material.events.front().startTime == RationalBeatTime (2)
                && withGap.material.events.back().startTime == RationalBeatTime (6)
                && compact.success && compact.material.events.size() == 1
                && compact.material.events.front().startTime == RationalBeatTime (0)
                && compact.material.events.front().duration == RationalBeatTime (9)
                && compact.material.events.front().materialId == 17
                && compact.fractalMatrix.cells[4 * 9 + 2].transferred
                && compact.fractalMatrix.cells[4 * 9 + 6].transferred
                && compactReplay.success && compactReplay.provenance.outputHash == compact.provenance.outputHash;
            params["matrixReading"] = GeneratorParam::makeText ("rows");
            const auto literal = generator.generate (params, 1);
            if (! compactOk || ! literal.success || literal.provenance.outputHash != withGap.provenance.outputHash)
                std::cout << "FAIL compact matrix columns, join or preserved row positions\n";
            ok = ok && compactOk && literal.success && literal.provenance.outputHash == withGap.provenance.outputHash;
            Composition transferredMatrix;
            restored->setComposition (&transferredMatrix);
            bool workReadingOk = restored->setParameterChoice ("mode", "score-model")
                && restored->setParameterList ("fractalScoreModel", {"0.25,0.5,17", "0.75,0.5,17"})
                && restored->setParameterNumber ("gridX", 9) && restored->setParameterNumber ("gridY", 9)
                && restored->setParameterNumber ("durationBeats", 9);
            stationMaterials.clear();
            restored->onObjectOpened = [&stationMaterials] (const GeneratedMaterial& cloud, const juce::String&)
            {
                stationMaterials = cloud.objectMaterials;
            };
            auto workReading = restored->makeFractalMatrixForTest();
            juce::ComboBox* modeChoice = nullptr;
            compositionlab::ui::LabNumberField* contract = nullptr;
            compositionlab::ui::LabNumberField* shift = nullptr;
            compositionlab::ui::LabNumberField* depth = nullptr;
            if (workReading != nullptr)
                for (auto* child : workReading->getChildren())
                {
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getTitle() == "Matrix reading")
                        modeChoice = box;
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                    {
                        if (field->getCaption() == "Contract Y") contract = field;
                        if (field->getCaption() == "Shift Y") shift = field;
                        if (field->getCaption() == "Microinterval depth") depth = field;
                    }
                }
            auto* skip = workReading != nullptr ? findLabButton (*workReading, "Skip empty columns") : nullptr;
            auto* send = workReading != nullptr ? findLabButton (*workReading, "Send to score") : nullptr;
            workReadingOk = workReadingOk && modeChoice != nullptr && skip != nullptr && send != nullptr
                && contract != nullptr && shift != nullptr && depth != nullptr
                && ! skip->isEnabled();
            if (workReadingOk)
            {
                modeChoice->setSelectedId (2, juce::sendNotificationSync);
                workReadingOk = skip->isEnabled() && restored->previewEvents() != nullptr
                    && restored->previewEvents()->size() == 2;
                skip->setToggleState (true, juce::sendNotificationSync);
                auto* transfer = findLabButton (*workReading, "Transfer...");
                if (transfer != nullptr)
                    transfer->onClick();
                auto* routing = dynamic_cast<juce::AlertWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                bool routingOk = false;
                if (routing != nullptr && routing->getName() == "Matrix transfer settings")
                {
                    if (auto* destinations = routing->getTextEditor ("destinations"))
                    {
                        const auto unchanged = restored->previewHashForTest();
                        destinations->setText ("205,205");
                        routing->getButton ("Apply")->onClick();
                        routingOk = routing->isCurrentlyModal() && restored->previewHashForTest() == unchanged;
                        destinations->setText ("205,9");
                        routing->getTextEditor ("polyphony")->setText ("2,1");
                        routing->getComboBoxComponent ("pitch")->setSelectedId (2, juce::dontSendNotification);
                        routing->getComboBoxComponent ("edges")->setSelectedId (4, juce::dontSendNotification);
                        routing->getButton ("Apply")->onClick();
                        routingOk = routingOk && ! routing->isCurrentlyModal();
                    }
                    if (routing->isCurrentlyModal())
                        routing->exitModalState (0);
                }
                workReadingOk = workReadingOk && routingOk;
                contract->setValue (0.25, true);
                depth->setValue (0, true);
                const auto* before = restored->previewEvents();
                const auto pitch = before != nullptr && before->size() == 1 ? before->front().pitch : std::nullopt;
                shift->setValue (2, true);
                send->onClick();
                workReadingOk = workReadingOk && pitch.has_value() && transferredMatrix.events.size() == 1
                    && transferredMatrix.events.front().voiceId == 205
                    && transferredMatrix.events.front().pitch.has_value()
                    && transferredMatrix.events.front().pitch->value == pitch->value + 2
                    && transferredMatrix.events.front().duration == RationalBeatTime (9)
                    && transferredMatrix.generatorPassages.size() == 1;
                if (workReadingOk)
                {
                    const auto& transferParams = transferredMatrix.generatorPassages.front().recipe.params;
                    workReadingOk = transferParams.at ("matrixSkipEmptyColumns").boolean
                        && transferParams.at ("matrixPitchSource").text == "palette"
                        && transferParams.at ("matrixEdges").text == "both"
                        && transferParams.at ("matrixDestinationVoices").text == "205,9"
                        && transferParams.at ("matrixVoicePolyphony").text == "2,1"
                        && transferParams.at ("fractalContractY").number == 0.25
                        && transferParams.at ("fractalShiftY").integer == 2
                        && transferParams.at ("fractalMicrointervalDepth").number == 0;
                    modeChoice->setSelectedId (5, juce::sendNotificationSync);
                    transfer->onClick();
                    auto* edgeDialog = dynamic_cast<juce::AlertWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0));
                    workReadingOk = workReadingOk && edgeDialog && edgeDialog->getTextEditor ("edgeMaterials");
                    if (edgeDialog && edgeDialog->getTextEditor ("edgeMaterials"))
                    {
                        edgeDialog->getTextEditor ("edgeMaterials")->setText ("21,72");
                        edgeDialog->getTextEditor ("lowerShift")->setText ("-2");
                        edgeDialog->getComboBoxComponent ("direction")->setSelectedId (2, juce::dontSendNotification);
                        edgeDialog->getComboBoxComponent ("edges")->setSelectedId (3, juce::dontSendNotification);
                        edgeDialog->getButton ("Apply")->onClick();
                        const auto* lower = restored->previewEvents();
                        workReadingOk = workReadingOk && ! edgeDialog->isCurrentlyModal() && lower && lower->size() == 1
                            && lower->front().voiceId == 9 && lower->front().materialId == 72
                            && restored->getParameterNumberForTest ("matrixLowerShift") == -2
                            && restored->getParameterBooleanForTest ("matrixRetrograde");
                    }
                    if (edgeDialog && edgeDialog->isCurrentlyModal())
                        edgeDialog->exitModalState (0);
                    if (auto* station = findLabButton (*workReading, "3D Station"))
                        station->onClick();
                    workReadingOk = workReadingOk && stationMaterials == std::vector<MaterialId> {72, 72};
                    modeChoice->setSelectedId (6, juce::sendNotificationSync);
                    const auto* sequence = restored->previewEvents();
                    workReadingOk = workReadingOk && ! skip->isEnabled() && sequence && sequence->size() == 2
                        && sequence->front().duration == RationalBeatTime (9, 2)
                        && sequence->back().startTime == RationalBeatTime (9, 2);
                }
            }
            restored->onObjectOpened = {};
            if (! workReadingOk)
                std::cout << "FAIL work matrix reading, pitch mapping or direct send\n";
            ok = ok && workReadingOk;
            std::cout << (ok ? "Fractal score model: chord capture, origin colours, orbit movement, settings reload and matrix pitch transfer"
                             : "FAIL Fractal score model import, interaction or transfer") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        const int fractalMatrixCheck = args.indexOf ("--fractal-matrix-check");
        if (fractalMatrixCheck >= 0)
        {
            using guerrero::generator::FractalScapeGenerator;
            using guerrero::generator::GeneratorParam;
            const auto baseline = FractalScapeGenerator().generate ({}, 0);
            const auto& matrix = baseline.fractalMatrix;
            const auto visible = std::count_if (matrix.cells.begin(), matrix.cells.end(),
                                                [] (const auto& cell) { return cell.transferred; });
            bool ok = baseline.success && matrix.columns == 24 && matrix.rows == 16
                      && matrix.cells.size() == 384 && (size_t) visible == baseline.material.events.size();
            const int fixture = fractalMatrixCheck + 1;
            if (fixture < args.size() && ! args[fixture].startsWith ("--"))
            {
                auto panel = std::make_unique<GeneratorLabPanel>();
                panel->selectGenerator ("fractal-scape");
                const bool loaded = panel->loadGeneratorSettingsForTest (juce::File (args[fixture]));
                auto work = loaded ? panel->makeFractalMatrixForTest() : nullptr;
                auto* source = work ? findLabButton (*work, "See source") : nullptr;
                const auto* notes = panel->previewEvents();
                const auto count = notes ? notes->size() : 0;
                int orange = 0, tan = 0, blue = 0, darkOrange = 0;
                if (source && source->isEnabled())
                {
                    work->setSize (834, 733);
                    source->onClick();
                    const auto shot = work->createComponentSnapshot (work->getLocalBounds());
                    for (int y = 62; y < 463; ++y)
                        for (int x = 12; x < 413; ++x)
                        {
                            const auto pixel = shot.getPixelAt (x + 409, y);
                            orange += shot.getPixelAt (x, y) == juce::Colour (0xffcf781c);
                            tan += pixel == juce::Colour (0xffc8a176);
                            blue += pixel == juce::Colour (0xff001574);
                            darkOrange += pixel == juce::Colour (0xff001574)
                                       && shot.getPixelAt (x, y) == juce::Colour (0xffb9761c);
                        }
                }
                std::cout << "Julia 180407 notes " << count << " work " << orange
                          << " source " << tan << " upper " << blue << " tinted " << darkOrange << " "
                          << panel->statusTextForTest() << '\n';
                ok = ok && count == 90891 && orange == 90891 && tan == 90891 && blue == 4201 && darkOrange == blue;
            }
            guerrero::generator::FractalWorkMatrix window;
            window.centreX = -0.75;
            window.span = window.verticalSpan = 3.0;
            window.centreY = 0.0;
            const auto wide = FractalCursor::at ({474, 147}, {10, 20, 501, 501}, window);
            window.centreX = -1.254;
            window.centreY = 0.3528;
            window.span = window.verticalSpan = 0.12;
            const auto close = FractalCursor::at ({522, 288}, {0, 0, 1001, 501}, window);
            ok = ok && wide.index == juce::Point<int> (214, 123)
                 && wide.coordinate.getDistanceFrom ({0.534, 0.738}) < 1e-10
                 && close.index == juce::Point<int> (11, -38)
                 && close.coordinate.getDistanceFrom ({-1.25136, 0.34368}) < 1e-10;
            {
                GeneratorLabPanel cursorPanel;
                cursorPanel.selectGenerator ("fractal-scape");
                const bool configured = cursorPanel.setParameterNumber ("centreX", -0.75)
                    && cursorPanel.setParameterNumber ("maxIterations", 10)
                    && cursorPanel.setParameterBoolean ("camposSampling", true)
                    && cursorPanel.setParameterBoolean ("camposColour", true);
                const auto initial = cursorPanel.previewHashForTest();
                auto work = cursorPanel.makeFractalMatrixForTest();
                bool matched = false;
                if (configured && work)
                {
                    // A 501 by 501 cursor surface over the default 24 by 16 score grid.
                    work->setSize (525, 815);
                    const juce::Point<float> point {476, 171};
                    const auto now = juce::Time::getCurrentTime();
                    work->mouseMove ({juce::Desktop::getInstance().getMainMouseSource(), point, {},
                        0, 0, 0, 0, 0, work.get(), work.get(), now, point, now, 0, false});
                    for (auto* child : work->getChildren())
                        if (auto* label = dynamic_cast<juce::Label*> (child); label && label->isVisible())
                            matched |= label->getText().contains ("X 214   Y 123")
                                && label->getText().contains ("Iteration 2")
                                && label->getText().contains ("(0.40518, 0.25259, 0.45877)");
                }
                bool background = false;
                if (matched)
                {
                    const juce::Point<float> centre {262, 294};
                    const auto now = juce::Time::getCurrentTime();
                    work->mouseMove ({juce::Desktop::getInstance().getMainMouseSource(), centre, {},
                        0, 0, 0, 0, 0, work.get(), work.get(), now, centre, now, 0, false});
                    for (auto* child : work->getChildren())
                        if (auto* label = dynamic_cast<juce::Label*> (child); label && label->isVisible())
                            background |= label->getText().contains ("Iteration 10   Background")
                                && label->getText().contains ("Source RGB #001574");
                }
                if (! matched || ! background || initial != cursorPanel.previewHashForTest())
                {
                    std::cout << "FAIL Fractal Scape live cursor RGB or preview stability\n";
                    ok = false;
                }
            }
            const auto empty = FractalScapeGenerator().generate (
                {{"matrixClass", GeneratorParam::makeInteger (512)}}, 0);
            ok = ok && ! empty.success && empty.material.events.empty()
                 && empty.fractalMatrix.cells.size() == matrix.cells.size();
            guerrero::generator::GeneratorParams paletteRecipe {
                {"matrixMaterials", GeneratorParam::makeBoolean (true)},
                {"paletteFirst", GeneratorParam::makeInteger (20)},
                {"paletteLast", GeneratorParam::makeInteger (31)},
                {"material", GeneratorParam::makeInteger (200)}
            };
            const auto mapped = FractalScapeGenerator().generate (paletteRecipe, 0);
            std::vector<int> transferredIds;
            for (const auto& cell : mapped.fractalMatrix.cells)
                if (cell.transferred)
                    transferredIds.push_back (cell.paletteIndex);
            ok = ok && mapped.success && transferredIds.size() == (size_t) visible
                 && mapped.material.events.size() == transferredIds.size()
                 && std::all_of (mapped.material.events.begin(), mapped.material.events.end(),
                      [&transferredIds] (const auto& event)
                      {
                          return 20 <= event.materialId && event.materialId <= 31
                              && (int) event.materialId == transferredIds.at ((size_t) event.id - 1);
                      });
            paletteRecipe["matrixPalette"] = GeneratorParam::makeInteger (20);
            const auto oneColour = FractalScapeGenerator().generate (paletteRecipe, 0);
            ok = ok && oneColour.success
                 && oneColour.material.events.size() == (size_t) std::count (transferredIds.begin(), transferredIds.end(), 20)
                 && oneColour.material.events.size() < mapped.material.events.size()
                 && std::all_of (oneColour.material.events.begin(), oneColour.material.events.end(),
                                 [] (const auto& event) { return event.materialId == 20; });
            const auto nextColour = std::find_if (transferredIds.begin(), transferredIds.end(),
                                                [] (int palette) { return palette != 20; });
            if (nextColour != transferredIds.end())
            {
                const int otherId = *nextColour;
                paletteRecipe["matrixPaletteIds"] = GeneratorParam::makeText (std::to_string (otherId));
                const auto group = FractalScapeGenerator().generate (paletteRecipe, 0);
                ok = ok && group.success
                    && group.material.events.size() == (size_t) std::count (transferredIds.begin(), transferredIds.end(), otherId);

                auto mergeRecipe = paletteRecipe;
                mergeRecipe["matrixPaletteIds"] = GeneratorParam::makeText ("44");
                const auto mergeRule = "20,44;" + std::to_string (otherId) + ",44";
                mergeRecipe["matrixPaletteMerge"] = GeneratorParam::makeText (mergeRule);
                const auto fused = FractalScapeGenerator().generate (mergeRecipe, 0);
                bool fusionOk = fused.success && fused.fractalMatrix.cells.size() == mapped.fractalMatrix.cells.size();
                if (fusionOk)
                    for (size_t i = 0; i < fused.fractalMatrix.cells.size(); ++i)
                    {
                        const auto& original = mapped.fractalMatrix.cells[i];
                        const auto& cell = fused.fractalMatrix.cells[i];
                        const bool member = original.paletteIndex == 20 || original.paletteIndex == otherId;
                        fusionOk = fusionOk && cell.sourceClass == original.sourceClass
                            && cell.sourceRgb == original.sourceRgb && cell.transferred == member
                            && cell.paletteIndex == (member ? 44 : original.paletteIndex);
                    }
                fusionOk = fusionOk && std::all_of (fused.material.events.begin(), fused.material.events.end(),
                    [] (const auto& event) { return event.materialId == 44; });
                mergeRecipe["matrixPaletteMerge"] = GeneratorParam::makeText ("20,44;20,45");
                fusionOk = fusionOk && ! FractalScapeGenerator().generate (mergeRecipe, 0).success;

                GeneratorLabPanel mergePanel;
                mergePanel.selectGenerator ("fractal-scape");
                juce::TemporaryFile mergedSettings (".json");
                fusionOk = fusionOk && mergePanel.setParameterNumber ("paletteFirst", 20)
                    && mergePanel.setParameterNumber ("paletteLast", 20)
                    && mergePanel.setParameterBoolean ("matrixMaterials", true)
                    && mergePanel.setParameterList ("matrixPaletteMerge", {"20,44"});
                const auto mergedHash = mergePanel.previewHashForTest();
                fusionOk = fusionOk && mergePanel.saveGeneratorSettingsForTest (mergedSettings.getFile())
                    && mergePanel.setParameterList ("matrixPaletteMerge", {})
                    && mergePanel.previewHashForTest() != mergedHash
                    && mergePanel.loadGeneratorSettingsForTest (mergedSettings.getFile())
                    && mergePanel.previewHashForTest() == mergedHash;
                bool mergeNavigation = mergePanel.setParameterBoolean ("matrixMaterials", false);
                auto mergeView = mergePanel.makeFractalMatrixForTest();
                auto* filter = mergeView != nullptr ? findLabButton (*mergeView, "Colour filter...") : nullptr;
                bool colourFilterOk = false;
                if (filter != nullptr && filter->isEnabled())
                {
                    filter->onClick();
                    auto* filterDialog = dynamic_cast<juce::DialogWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0));
                    if (filterDialog != nullptr)
                    {
                        auto& editor = *filterDialog->getContentComponent();
                        auto* apply = findLabButton (editor, "Apply");
                        juce::TextEditor* ids = nullptr;
                        compositionlab::ui::LabNumberField *sourceClass = nullptr, *firstId = nullptr, *lastId = nullptr;
                        auto* transfer = findLabButton (editor, "Transfer matrix colours as score materials");
                        for (auto* child : editor.getChildren())
                        {
                            if (auto* field = dynamic_cast<juce::TextEditor*> (child); field != nullptr && field->getName() == "Palette IDs")
                                ids = field;
                            if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                            {
                                if (field->getName() == "First palette ID") firstId = field;
                                if (field->getName() == "Last palette ID") lastId = field;
                                if (field->getName() == "Source class") sourceClass = field;
                            }
                        }
                        if (apply && ids && ids->isEnabled() && sourceClass && firstId && lastId && transfer)
                        {
                            const auto unfiltered = mergePanel.previewHashForTest();
                            sourceClass->setValue (3);
                            ids->setText ("44, 128");
                            apply->onClick();
                            colourFilterOk = filterDialog->isCurrentlyModal() && mergePanel.previewHashForTest() == unfiltered
                                && mergePanel.getParameterNumberForTest ("matrixClass") == -1;
                            transfer->setToggleState (true, juce::sendNotificationSync);
                            firstId->setValue (31);
                            lastId->setValue (30);
                            ids->setText ("44, 044");
                            apply->onClick();
                            colourFilterOk = colourFilterOk && filterDialog->isCurrentlyModal()
                                && ! mergePanel.getParameterBooleanForTest ("matrixMaterials")
                                && mergePanel.previewHashForTest() == unfiltered;
                            firstId->setValue (20);
                            lastId->setValue (21);
                            apply->onClick();
                            colourFilterOk = colourFilterOk && ! filterDialog->isCurrentlyModal()
                                && mergePanel.getParameterNumberForTest ("matrixClass") == 3
                                && mergePanel.getParameterListForTest ("matrixPaletteIds") == juce::StringArray {"44"};
                            const auto* filtered = mergePanel.previewEvents();
                            colourFilterOk = colourFilterOk && filtered != nullptr && ! filtered->empty()
                                && mergePanel.getParameterBooleanForTest ("matrixMaterials")
                                && mergePanel.getParameterNumberForTest ("paletteFirst") == 20
                                && mergePanel.getParameterNumberForTest ("paletteLast") == 21
                                && std::all_of (filtered->begin(), filtered->end(), [] (const auto& event)
                                    { return event.materialId == 44; })
                                && mergePanel.previewHashForTest() != unfiltered;
                        }
                        if (filterDialog->isCurrentlyModal())
                            filterDialog->exitModalState (0);
                    }
                }
                if (! colourFilterOk)
                    std::cout << "FAIL Work matrix numeric colour filter\n";
                mergeNavigation = mergeNavigation && colourFilterOk
                    && mergePanel.setParameterBoolean ("matrixMaterials", false)
                    && mergePanel.getParameterNumberForTest ("paletteLast") == 21;
                mergeView = mergePanel.makeFractalMatrixForTest();
                auto* panRight = mergeView != nullptr ? findLabButton (*mergeView, "Right") : nullptr;
                if (panRight != nullptr && panRight->isEnabled())
                {
                    panRight->onClick();
                    mergeNavigation = mergeNavigation
                        && mergePanel.getParameterListForTest ("matrixPaletteIds") == juce::StringArray {"44"};
                }
                else
                    mergeNavigation = false;
                mergeView = mergePanel.makeFractalMatrixForTest();
                if (mergeView != nullptr)
                {
                    const juce::Point<float> centreCell {(float) mergeView->getWidth() / 2.0f, 50.0f};
                    const auto time = juce::Time::getCurrentTime();
                    auto* view = mergeView.get();
                    view->mouseDown ({juce::Desktop::getInstance().getMainMouseSource(), centreCell,
                        juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                        view, view, time, centreCell, time, 1, false});
                    auto* julia = findLabButton (*view, "Julia at point");
                    if (julia != nullptr && julia->isEnabled())
                        julia->onClick();
                    mergeNavigation = mergeNavigation && mergePanel.getParameterChoiceTextForTest ("mode") == "Julia"
                        && mergePanel.getParameterListForTest ("matrixPaletteIds").isEmpty();
                    auto* sourceView = findLabButton (*view, "Work on Mandelbrot");
                    if (sourceView != nullptr && sourceView->isEnabled())
                        sourceView->onClick();
                    mergeNavigation = mergeNavigation
                        && mergePanel.getParameterChoiceTextForTest ("mode") == "Mandelbrot"
                        && mergePanel.getParameterListForTest ("matrixPaletteIds") == juce::StringArray {"44"};
                }
                else
                    mergeNavigation = false;
                if (! mergeNavigation)
                    std::cout << "FAIL merge-only palette filter after pan, reopen or matrix switch\n";
                fusionOk = fusionOk && mergeNavigation;
                if (! fusionOk)
                    std::cout << "FAIL Fractal Scape palette merge, filtering or settings\n";
                ok = ok && fusionOk;
            }
            else
                ok = false;
            paletteRecipe["matrixPaletteIds"] = GeneratorParam::makeText ("128");
            ok = ok && ! FractalScapeGenerator().generate (paletteRecipe, 0).success;
            paletteRecipe.erase ("matrixPaletteIds");
            paletteRecipe["paletteLast"] = GeneratorParam::makeInteger (19);
            ok = ok && ! FractalScapeGenerator().generate (paletteRecipe, 0).success;

            GeneratorLabPanel panel;
            panel.selectGenerator ("fractal-scape");
            for (auto* child : panel.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "Work matrix...")
                    button->onClick();
            auto* dialog = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            ok = ok && dialog != nullptr;
            if (dialog != nullptr)
            {
                auto* view = dialog->getContentComponent();
                const auto press = [view] (const juce::String& name)
                {
                    for (auto* child : view->getChildren())
                        if (auto* button = dynamic_cast<juce::TextButton*> (child);
                            button != nullptr && button->getButtonText() == name && button->isEnabled())
                        {
                            button->onClick();
                            return true;
                        }
                    return false;
                };
                const auto pickAt = [view] (juce::Point<float> point)
                {
                    const auto time = juce::Time::getCurrentTime();
                    view->mouseDown ({juce::Desktop::getInstance().getMainMouseSource(), point,
                        juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                        view, view, time, point, time, 1, false});
                };
                const auto pick = [&] { pickAt ({(float) view->getWidth() / 2.0f, 50.0f}); };
                const auto setField = [] (juce::Component& editor, const juce::String& name,
                                          const juce::String& value)
                {
                    for (auto* child : editor.getChildren())
                        if (auto* field = dynamic_cast<juce::TextEditor*> (child);
                            field != nullptr && field->getName() == name)
                        {
                            field->setText (value, false);
                            return true;
                        }
                    return false;
                };
                bool boundsOk = false;
                if (press ("Bounds..."))
                {
                    auto* boundsDialog = dynamic_cast<juce::DialogWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0));
                    if (boundsDialog != nullptr && boundsDialog != dialog)
                    {
                        auto& editor = *boundsDialog->getContentComponent();
                        const std::array<std::pair<juce::String, juce::String>, 4> inputs {{
                            {"Minimum real", "-1.314"}, {"Maximum real", "-1.194"},
                            {"Minimum imaginary", "0.2928"}, {"Maximum imaginary", "0.4328"}}};
                        auto* apply = dynamic_cast<juce::TextButton*> (findLabButton (editor, "Apply"));
                        if (apply != nullptr && setField (editor, "Minimum real", "bad"))
                        {
                            apply->onClick();
                            boundsOk = boundsDialog->isCurrentlyModal()
                                && panel.previewHashForTest() == baseline.provenance.outputHash;
                            for (const auto& [name, value] : inputs)
                                boundsOk = setField (editor, name, value) && boundsOk;
                            apply->onClick();
                            const auto near = [&panel] (const auto* key, double wanted)
                            {
                                return std::abs (panel.getParameterNumberForTest (key) - wanted) < 1e-12;
                            };
                            boundsOk = boundsOk && near ("centreX", -1.254)
                                && near ("centreY", 0.3628) && near ("span", 0.12)
                                && near ("fractalVerticalSpan", 0.14);
                            auto* bounds = findLabButton (*view, "Bounds...");
                            boundsOk = boundsOk && bounds && bounds->getTooltip() == "M. autoscale 0.04000000 / 0.04666667";
                        }
                        if (boundsDialog->isCurrentlyModal())
                            boundsDialog->exitModalState (0);
                    }
                }
                boundsOk = boundsOk && press ("Back")
                    && panel.previewHashForTest() == baseline.provenance.outputHash;
                if (! boundsOk)
                    std::cout << "FAIL Fractal Scape direct matrix bounds and history\n";
                ok = ok && boundsOk;
                pick();
                const auto source = matrix.cells[(size_t) (matrix.columns / 2)].sourceRgb;
                const auto channel = [source] (int shift)
                {
                    return juce::String (((source >> shift) & 255u) / 255.0, 5);
                };
                const auto triple = "(" + channel (16) + ", " + channel (8) + ", " + channel (0) + ")";
                bool rgbReadout = false;
                for (auto* child : view->getChildren())
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                        rgbReadout |= label->getText().contains ("Source RGB #") && label->getText().contains (triple);
                if (! rgbReadout)
                    std::cout << "FAIL Fractal Scape normalized RGB readout\n";
                ok = ok && rgbReadout;
                ok = ok && press ("Keep this class");
                const auto selectedClass = (int) panel.getParameterNumberForTest ("matrixClass");
                const auto selectedCount = std::count_if (matrix.cells.begin(), matrix.cells.end(),
                    [selectedClass] (const auto& cell) { return cell.sourceClass == selectedClass; });
                ok = ok && selectedClass >= 0 && panel.previewEvents() != nullptr
                     && panel.previewEvents()->size() == (size_t) selectedCount
                     && press ("Clear class filter") && panel.previewHashForTest() == baseline.provenance.outputHash
                     && press ("Zoom in") && panel.getParameterNumberForTest ("span") == 1.5
                     && press ("Back") && panel.previewHashForTest() == baseline.provenance.outputHash;
                pick();
                const auto expectedJuliaX = matrix.centreX
                    + ((matrix.columns / 2) / (double) (matrix.columns - 1) - 0.5) * matrix.span;
                bool linkedOk = press ("Julia at point")
                     && panel.getParameterChoiceTextForTest ("mode") == "Julia"
                     && std::abs (panel.getParameterNumberForTest ("juliaReal") - expectedJuliaX) < 1e-12
                     && panel.getParameterNumberForTest ("juliaImag") == 1.5
                     && press ("Right") && panel.getParameterNumberForTest ("centreX") == 0.75;
                const auto originalJulia = panel.previewHashForTest();
                juce::ComboBox* filamentMode = nullptr;
                for (auto* child : view->getChildren())
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getTitle() == "Filaments")
                        filamentMode = box;
                bool companionOk = linkedOk && filamentMode != nullptr;
                if (companionOk)
                {
                    // The inactive Mandelbrot grid is on the left when Julia is active.
                    const juce::Rectangle<int> companionArea (14, 62, view->getWidth() / 2 - 22, 126);
                    const auto before = view->createComponentSnapshot (companionArea);
                    filamentMode->setSelectedId (2, juce::sendNotificationSync);
                    const auto filaments = view->createComponentSnapshot (companionArea);
                    filamentMode->setSelectedId (1, juce::sendNotificationSync);
                    const auto restored = view->createComponentSnapshot (companionArea);
                    bool changed = false;
                    for (int y = 0; y < before.getHeight(); ++y)
                        for (int x = 0; x < before.getWidth(); ++x)
                        {
                            const auto pixel = before.getPixelAt (x, y);
                            changed |= filaments.getPixelAt (x, y) != pixel;
                            companionOk &= restored.getPixelAt (x, y) == pixel;
                        }
                    companionOk = companionOk && changed && panel.previewHashForTest() == originalJulia;
                }
                if (! companionOk)
                    std::cout << "FAIL inactive Mandelbrot grid update after shared filament edit\n";
                ok = ok && companionOk;
                bool parameterOk = false;
                if (linkedOk && press ("Bounds..."))
                {
                    auto* boundsDialog = dynamic_cast<juce::DialogWindow*> (
                        juce::ModalComponentManager::getInstance()->getModalComponent (0));
                    if (boundsDialog != nullptr && boundsDialog != dialog)
                    {
                        auto& editor = *boundsDialog->getContentComponent();
                        auto* apply = dynamic_cast<juce::TextButton*> (findLabButton (editor, "Apply"));
                        if (apply != nullptr && setField (editor, "Julia real", "-0.606")
                            && setField (editor, "Julia imaginary", "0.648"))
                        {
                            const auto renderMatrix = [view]
                            {
                                return view->createComponentSnapshot ({280, 65, 220, 200});
                            };
                            const auto before = renderMatrix();
                            apply->onClick();
                            const auto after = renderMatrix();
                            bool changedMatrix = false;
                            for (int y = 0; y < before.getHeight() && ! changedMatrix; ++y)
                                for (int x = 0; x < before.getWidth() && ! changedMatrix; ++x)
                                    changedMatrix = before.getPixelAt (x, y) != after.getPixelAt (x, y);
                            const auto real = panel.getParameterNumberForTest ("juliaReal");
                            const auto imag = panel.getParameterNumberForTest ("juliaImag");
                            const auto centre = panel.getParameterNumberForTest ("centreX");
                            const auto height = panel.getParameterNumberForTest ("fractalVerticalSpan");
                            const bool restored = press ("Back") && panel.previewHashForTest() == originalJulia
                                && std::abs (panel.getParameterNumberForTest ("juliaReal") - expectedJuliaX) < 1e-12
                                && panel.getParameterNumberForTest ("juliaImag") == 1.5;
                            parameterOk = real == -0.606 && imag == 0.648 && centre == 0.75
                                && height == 0.0 && changedMatrix && restored;
                            if (! parameterOk)
                                std::cout << "Julia parameter result: " << real << ", " << imag
                                          << ", centre " << centre << ", height " << height
                                          << ", changed " << changedMatrix << ", restored " << restored << '\n';
                        }
                        if (boundsDialog->isCurrentlyModal())
                            boundsDialog->exitModalState (0);
                    }
                }
                if (! parameterOk)
                    std::cout << "FAIL editable Julia parameter and viewport preservation\n";
                ok = ok && parameterOk;
                pickAt ({174.0f, 193.0f});
                linkedOk = linkedOk && panel.getParameterChoiceTextForTest ("mode") == "Julia"
                    && panel.getParameterNumberForTest ("centreX") == 0.75
                    && panel.getParameterNumberForTest ("juliaImag") != 1.5
                    && panel.previewHashForTest() != originalJulia
                    && press ("Back") && panel.previewHashForTest() == originalJulia
                    && press ("Back") && panel.getParameterNumberForTest ("centreX") == 0.0
                    && press ("Back") && panel.previewHashForTest() == baseline.provenance.outputHash;
                if (! linkedOk)
                    std::cout << "FAIL linked Mandelbrot and Julia matrices\n";
                ok = ok && linkedOk;
                const auto drag = [view] (juce::Point<float> start, juce::Point<float> end)
                {
                    const auto time = juce::Time::getCurrentTime();
                    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                    view->mouseDown ({mouse, start, juce::ModifierKeys::leftButtonModifier,
                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, time, start, time, 1, false});
                    view->mouseDrag ({mouse, end, juce::ModifierKeys::leftButtonModifier,
                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, time, start, time, 1, true});
                };
                const auto eventCount = [&panel]
                {
                    const auto* events = panel.previewEvents();
                    return events != nullptr ? events->size() : size_t {0};
                };
                // Include columns 0..11 and all rows, with a reverse drag
                // ending outside the drawable matrix.
                drag ({257.0f, 50.0f}, {-10.0f, 410.0f});
                ok = ok && press ("Preserve area");
                const auto preserved = eventCount();
                size_t expected = 0;
                for (int row = 0; row < matrix.rows; ++row)
                    for (int col = 0; col < 12; ++col)
                        if (matrix.cells[(size_t) (row * matrix.columns + col)].transferred)
                            ++expected;
                ok = ok && preserved == expected && preserved > 0
                     && press ("Exclude area") && preserved + eventCount() == (size_t) visible
                     && press ("Clear area") && panel.previewHashForTest() == baseline.provenance.outputHash;
                drag ({20.0f, 50.0f}, {517.0f, 410.0f});
                ok = ok && press ("Exclude area") && eventCount() == 0
                     && press ("Clear area") && panel.previewHashForTest() == baseline.provenance.outputHash;

                bool switchOk = press ("Work on Julia")
                    && panel.getParameterChoiceTextForTest ("mode") == "Julia" && press ("Right");
                drag ({280.0f, 85.0f}, {400.0f, 225.0f});
                switchOk = switchOk && press ("Preserve area") && eventCount() > 0;
                const auto juliaReading = panel.previewHashForTest();
                const auto real = panel.getParameterNumberForTest ("juliaReal");
                const auto imag = panel.getParameterNumberForTest ("juliaImag");
                bool centred = press ("Up") && press ("Zoom out") && press ("Julia centered")
                    && panel.getParameterNumberForTest ("centreX") == 0.0
                    && panel.getParameterNumberForTest ("centreY") == 0.0
                    && panel.getParameterNumberForTest ("span") == 6.0
                    && panel.getParameterNumberForTest ("juliaReal") == real
                    && panel.getParameterNumberForTest ("juliaImag") == imag
                    && panel.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                    && ! press ("Julia centered");
                auto* boundsButton = findLabButton (*view, "Bounds...");
                centred = centred && boundsButton && boundsButton->getTooltip().contains ("J. autoscale 2.00000000")
                    && boundsButton->getTooltip().contains ("M. autoscale 1.00000000")
                    && press ("Back") && panel.getParameterNumberForTest ("centreX") == 0.75
                    && panel.getParameterNumberForTest ("centreY") != 0.0
                    && press ("Back") && press ("Back") && panel.previewHashForTest() == juliaReading;
                if (! centred)
                    std::cout << "FAIL Julia centring, paired autoscale or undo\n";
                switchOk = switchOk && centred && press ("Work on Mandelbrot") && press ("Left")
                    && press ("Work on Julia") && press ("J. back")
                    && panel.getParameterChoiceTextForTest ("mode") == "Julia"
                    && panel.getParameterNumberForTest ("centreX") == 0.0
                    && panel.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                    && press ("Back") && panel.previewHashForTest() == juliaReading
                    && press ("Work on Mandelbrot") && panel.getParameterNumberForTest ("centreX") == -1.25
                    && press ("M. back")
                    && panel.getParameterChoiceTextForTest ("mode") == "Mandelbrot"
                    && panel.previewHashForTest() == baseline.provenance.outputHash && press ("Left");
                pickAt ({110.0f, 80.0f});
                switchOk = switchOk && press ("Keep this class");
                const auto mandelbrotClass = panel.getParameterNumberForTest ("matrixClass");
                const auto mandelbrotReading = panel.previewHashForTest();
                pickAt ({390.0f, 150.0f});
                switchOk = switchOk && panel.getParameterChoiceTextForTest ("mode") == "Julia"
                    && panel.previewHashForTest() == juliaReading
                    && panel.getParameterNumberForTest ("centreX") == 0.75
                    && panel.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                    && panel.getParameterNumberForTest ("matrixClass") == -1
                    && press ("Back") && panel.previewHashForTest() == mandelbrotReading
                    && panel.getParameterChoiceTextForTest ("mode") == "Mandelbrot"
                    && panel.getParameterNumberForTest ("centreX") == -1.25
                    && mandelbrotClass >= 0 && panel.getParameterNumberForTest ("matrixClass") == mandelbrotClass;
                if (! switchOk)
                    std::cout << "FAIL Fractal Scape independent linked viewports and filters\n";
                ok = ok && switchOk;
                dialog->exitModalState (0);

                juce::TemporaryFile pairedSettings (".json");
                juce::TemporaryFile badSettings (".json");
                juce::TemporaryFile singleSettings (".json");
                GeneratorLabPanel restored;
                restored.selectGenerator ("fractal-scape");
                bool settingsOk = panel.saveGeneratorSettingsForTest (pairedSettings.getFile())
                    && restored.loadGeneratorSettingsForTest (pairedSettings.getFile())
                    && restored.previewHashForTest() == mandelbrotReading;
                auto restoredView = restored.makeFractalMatrixForTest();
                auto* workJulia = restoredView != nullptr ? findLabButton (*restoredView, "Work on Julia") : nullptr;
                settingsOk = settingsOk && workJulia != nullptr && workJulia->isVisible();
                if (settingsOk)
                {
                    workJulia->onClick();
                    settingsOk = restored.getParameterChoiceTextForTest ("mode") == "Julia"
                        && restored.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                        && restored.previewHashForTest() == juliaReading;
                }
                restoredView.reset();
                const bool directModeOk = settingsOk
                    && restored.setParameterChoice ("mode", "mandelbrot")
                    && restored.getParameterNumberForTest ("centreX") == -1.25
                    && restored.getParameterNumberForTest ("matrixClass") == mandelbrotClass
                    && restored.previewHashForTest() == mandelbrotReading
                    && restored.setParameterChoice ("mode", "julia")
                    && restored.getParameterNumberForTest ("centreX") == 0.75
                    && restored.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                    && restored.previewHashForTest() == juliaReading;
                if (! directModeOk)
                    std::cout << "FAIL linked Fractal Scape viewports from generator Mode control\n";
                juce::TemporaryFile bulbSettings (".json");
                bool detachedModeOk = directModeOk
                    && restored.setParameterChoice ("mode", "mandelbulb")
                    && restored.setParameterNumber ("centreX", 0.125)
                    && restored.setParameterChoice ("mode", "inverse-julia")
                    && restored.setParameterChoice ("fractalArea", "all")
                    && restored.setParameterChoice ("mode", "julia")
                    && restored.previewHashForTest() == juliaReading
                    && restored.setParameterChoice ("mode", "mandelbulb")
                    && restored.setParameterNumber ("centreX", -0.5)
                    && restored.saveGeneratorSettingsForTest (bulbSettings.getFile())
                    && restored.setParameterChoice ("mode", "mandelbrot")
                    && restored.previewHashForTest() == mandelbrotReading
                    && restored.loadGeneratorSettingsForTest (bulbSettings.getFile())
                    && restored.getParameterChoiceTextForTest ("mode") == "Mandelbulb"
                    && restored.getParameterNumberForTest ("centreX") == -0.5
                    && restored.setParameterChoice ("mode", "mandelbrot")
                    && restored.previewHashForTest() == mandelbrotReading
                    && restored.setParameterChoice ("mode", "julia")
                    && restored.previewHashForTest() == juliaReading;
                const auto detachedSettings = juce::JSON::parse (bulbSettings.getFile().loadFileAsString());
                detachedModeOk = detachedModeOk && detachedSettings.hasProperty ("suspendedMatrices")
                    && ! detachedSettings.hasProperty ("linkedMatrix");
                if (! detachedModeOk)
                    std::cout << "FAIL linked matrices through Mandelbulb and Inverse Julia\n";
                auto reopened = panel.makeFractalMatrixForTest();
                const auto* reopenSwitch = reopened != nullptr ? findLabButton (*reopened, "Work on Julia") : nullptr;
                settingsOk = settingsOk && reopenSwitch != nullptr && reopenSwitch->isVisible();
                auto saved = juce::JSON::parse (pairedSettings.getFile().loadFileAsString());
                if (auto* linked = saved["linkedMatrix"].getDynamicObject(); linked != nullptr)
                {
                    linked->setProperty ("mode", "mandelbrot");
                    settingsOk = settingsOk && badSettings.getFile().replaceWithText (juce::JSON::toString (saved))
                        && ! restored.loadGeneratorSettingsForTest (badSettings.getFile())
                        && restored.previewHashForTest() == juliaReading;
                    saved.getDynamicObject()->removeProperty ("linkedMatrix");
                    settingsOk = settingsOk && singleSettings.getFile().replaceWithText (juce::JSON::toString (saved))
                        && restored.loadGeneratorSettingsForTest (singleSettings.getFile())
                        && restored.previewHashForTest() == mandelbrotReading;
                    auto singleView = restored.makeFractalMatrixForTest();
                    auto* singleSwitch = singleView != nullptr ? findLabButton (*singleView, "Work on Julia") : nullptr;
                    settingsOk = settingsOk && (singleSwitch == nullptr || ! singleSwitch->isVisible());
                }
                else
                    settingsOk = false;
                if (! settingsOk)
                    std::cout << "FAIL Fractal Scape linked matrix settings or reopen\n";
                ok = ok && settingsOk && directModeOk && detachedModeOk;
            }
            auto firstLinkStorage = std::make_unique<GeneratorLabPanel>();
            auto& firstLinkPanel = *firstLinkStorage;
            firstLinkPanel.selectGenerator ("fractal-scape");
            const juce::StringArray sourceLines {"0.15,0,0.85,1"};
            bool firstLinkOk = firstLinkPanel.setParameterChoice ("fractalArea", "preserve")
                && firstLinkPanel.setParameterNumber ("areaRight", 0.5)
                && firstLinkPanel.setParameterList ("fractalExclusionLines", sourceLines);
            auto firstLinkView = firstLinkPanel.makeFractalMatrixForTest();
            if (firstLinkView != nullptr)
            {
                const auto sourceReading = firstLinkPanel.previewHashForTest();
                const auto now = juce::Time::getCurrentTime();
                const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                const juce::Point<float> point {265.0f, 50.0f};
                auto* view = firstLinkView.get();
                view->mouseDown ({mouse, point, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, point, now, 1, false});
                auto* linkJulia = findLabButton (*view, "Julia at point");
                auto* back = findLabButton (*view, "Back");
                firstLinkOk = firstLinkOk && linkJulia != nullptr && linkJulia->isEnabled() && back != nullptr;
                if (firstLinkOk)
                {
                    linkJulia->onClick();
                    firstLinkOk = firstLinkPanel.getParameterChoiceTextForTest ("mode") == "Julia"
                        && firstLinkPanel.getParameterChoiceTextForTest ("fractalArea") == "Whole matrix"
                        && firstLinkPanel.getParameterNumberForTest ("areaRight") == 1.0
                        && firstLinkPanel.getParameterListForTest ("fractalExclusionLines").isEmpty()
                        && back->isEnabled();
                    back->onClick();
                    firstLinkOk = firstLinkOk && firstLinkPanel.getParameterChoiceTextForTest ("fractalArea") == "Preserve area"
                        && firstLinkPanel.getParameterListForTest ("fractalExclusionLines") == sourceLines
                        && firstLinkPanel.previewHashForTest() == sourceReading;
                }
            }
            else
                firstLinkOk = false;
            if (! firstLinkOk)
                std::cout << "FAIL first Julia matrix inherited Mandelbrot area filters\n";
            ok = ok && firstLinkOk;
            guerrero::Composition transferredScore;
            auto settingsStorage = std::make_unique<GeneratorLabPanel>();
            auto& settingsPanel = *settingsStorage;
            settingsPanel.setComposition (&transferredScore);
            settingsPanel.selectGenerator ("fractal-scape");
            bool readingOk = settingsPanel.setParameterChoice ("matrixReading", "top-down")
                && settingsPanel.setParameterNumber ("matrixScanVoices", 1)
                && settingsPanel.setParameterBoolean ("matrixJoinRepeats", false)
                && settingsPanel.setParameterNumber ("durationBeats", 24.1);
            const auto upper = settingsPanel.previewEvents() == nullptr
                ? std::vector<guerrero::MusicalEvent> {} : *settingsPanel.previewEvents();
            readingOk = readingOk && settingsPanel.setParameterChoice ("matrixReading", "bottom-up")
                && settingsPanel.previewEvents() != nullptr && upper.size() == 24
                && settingsPanel.previewEvents()->size() == upper.size();
            if (readingOk)
            {
                const auto& lower = *settingsPanel.previewEvents();
                readingOk = std::equal (upper.begin(), upper.end(), lower.begin(), [] (const auto& a, const auto& b)
                    {
                        return a.startTime == b.startTime && a.duration == b.duration
                            && a.voiceId == b.voiceId && a.pitch->value >= b.pitch->value;
                    })
                    && std::mismatch (upper.begin(), upper.end(), lower.begin(),
                                      [] (const auto& a, const auto& b) { return a.pitch == b.pitch; }).first != upper.end()
                    && lower.back().startTime + lower.back().duration == guerrero::RationalBeatTime (241, 10);
            }
            readingOk = readingOk && settingsPanel.setParameterBoolean ("matrixMaterials", true)
                && settingsPanel.setParameterNumber ("paletteFirst", 1)
                && settingsPanel.setParameterNumber ("paletteLast", 1)
                && settingsPanel.setParameterNumber ("lowPitch", 60)
                && settingsPanel.setParameterNumber ("highPitch", 60)
                && settingsPanel.setParameterBoolean ("matrixJoinRepeats", true)
                && settingsPanel.previewEvents() != nullptr && settingsPanel.previewEvents()->size() == 1
                && settingsPanel.previewEvents()->front().duration == guerrero::RationalBeatTime (241, 10);
            if (! readingOk)
                std::cout << "FAIL Fractal Scape directional reading or joined duration\n";
            ok = ok && readingOk;
            bool polyphonyOk = settingsPanel.setParameterChoice ("matrixReading", "top-down")
                && settingsPanel.setParameterNumber ("lowPitch", 0)
                && settingsPanel.setParameterNumber ("highPitch", 127)
                && settingsPanel.setParameterBoolean ("matrixJoinRepeats", false)
                && settingsPanel.setParameterText ("matrixVoicePolyphony", "3");
            const auto* packedPreview = settingsPanel.previewEvents();
            polyphonyOk = polyphonyOk && packedPreview != nullptr && packedPreview->size() == 72
                && (*packedPreview)[0].startTime == (*packedPreview)[1].startTime
                && (*packedPreview)[1].startTime == (*packedPreview)[2].startTime
                && (*packedPreview)[0].voiceId == (*packedPreview)[2].voiceId
                && (*packedPreview)[0].pitch != (*packedPreview)[1].pitch;
            const auto packedHash = settingsPanel.previewHashForTest();
            juce::TemporaryFile polyphonyRecipe (".json");
            polyphonyOk = polyphonyOk && settingsPanel.saveGeneratorSettingsForTest (polyphonyRecipe.getFile())
                && settingsPanel.setParameterText ("matrixVoicePolyphony", "")
                && settingsPanel.previewHashForTest() != packedHash
                && settingsPanel.loadGeneratorSettingsForTest (polyphonyRecipe.getFile())
                && settingsPanel.previewHashForTest() == packedHash;
            if (! polyphonyOk)
                std::cout << "FAIL Fractal Scape polyphonic matrix reading or settings reload\n";
            ok = ok && polyphonyOk;
            settingsPanel.setParameterText ("matrixVoicePolyphony", "");
            settingsPanel.setParameterBoolean ("matrixJoinRepeats", true);
            bool rowPitchOk = settingsPanel.setParameterChoice ("matrixReading", "rows")
                && settingsPanel.setParameterNumber ("matrixScanVoices", 2)
                && settingsPanel.setParameterList ("matrixDestinationVoices", {"205", "9"})
                && settingsPanel.setParameterNumber ("lowPitch", 0)
                && settingsPanel.setParameterNumber ("highPitch", 127)
                && settingsPanel.setParameterNumber ("material", 17)
                && settingsPanel.setParameterBoolean ("matrixMaterials", false)
                && settingsPanel.setParameterChoice ("matrixPitchSource", "height");
            const auto* heightEvents = settingsPanel.previewEvents();
            rowPitchOk = rowPitchOk && heightEvents != nullptr
                && std::all_of (heightEvents->begin(), heightEvents->end(), [] (const auto& event)
                    {
                        return event.pitch && ((event.voiceId == 205 && event.pitch->value == 127)
                                               || (event.voiceId == 9 && event.pitch->value == 119));
                    });
            rowPitchOk = rowPitchOk && settingsPanel.setParameterChoice ("matrixPitchSource", "palette")
                && settingsPanel.previewEvents() != nullptr
                && std::all_of (settingsPanel.previewEvents()->begin(), settingsPanel.previewEvents()->end(),
                    [] (const auto& event) { return event.pitch && event.pitch->value == 1 && event.materialId == 17; })
                && settingsPanel.makeFractalMatrixForTest() != nullptr;
            const auto rowPitchHash = settingsPanel.previewHashForTest();
            juce::TemporaryFile rowPitchRecipe (".json");
            rowPitchOk = rowPitchOk && settingsPanel.saveGeneratorSettingsForTest (rowPitchRecipe.getFile())
                && settingsPanel.setParameterChoice ("matrixReading", "points")
                && settingsPanel.setParameterChoice ("matrixPitchSource", "height")
                && settingsPanel.previewHashForTest() != rowPitchHash
                && settingsPanel.loadGeneratorSettingsForTest (rowPitchRecipe.getFile())
                && settingsPanel.getParameterListForTest ("matrixDestinationVoices") == juce::StringArray {"205", "9"}
                && settingsPanel.previewHashForTest() == rowPitchHash;
            if (rowPitchOk)
            {
                settingsPanel.sendToDocumentForTest();
                std::set<guerrero::VoiceId> destinationVoices;
                for (const auto& event : transferredScore.events)
                    destinationVoices.insert (event.voiceId);
                rowPitchOk = transferredScore.validate() && transferredScore.generatorPassages.size() == 1
                    && destinationVoices == std::set<guerrero::VoiceId> {9, 205};
            }
            if (! rowPitchOk)
                std::cout << "FAIL Fractal Scape row or palette pitch reading\n";
            ok = ok && rowPitchOk;
            GeneratorLabPanel rgbPanel;
            rgbPanel.selectGenerator ("fractal-scape");
            auto* camposRgb = findLabButton (rgbPanel, "Campos RGB");
            if (camposRgb != nullptr)
                camposRgb->onClick();
            const auto swatches = rgbPanel.getParameterListForTest ("matrixRgbPalette");
            juce::TemporaryFile camposSettings (".json");
            bool presetOk = swatches.size() == 127 && swatches[0] == "1,254,0,0"
                && swatches[126] == "127,233,204,131"
                && rgbPanel.setParameterBoolean ("matrixMaterials", true)
                && rgbPanel.previewEvents() != nullptr && ! rgbPanel.previewEvents()->empty();
            std::set<int> used;
            if (presetOk)
                for (const auto& event : *rgbPanel.previewEvents())
                    used.insert ((int) event.materialId);
            const auto presetHash = rgbPanel.previewHashForTest();
            presetOk = presetOk && used.size() > 6 && *used.begin() >= 1 && *used.rbegin() <= 127
                && rgbPanel.saveGeneratorSettingsForTest (camposSettings.getFile())
                && rgbPanel.setParameterList ("matrixRgbPalette", {})
                && rgbPanel.previewHashForTest() != presetHash
                && rgbPanel.loadGeneratorSettingsForTest (camposSettings.getFile())
                && rgbPanel.getParameterListForTest ("matrixRgbPalette") == swatches
                && rgbPanel.previewHashForTest() == presetHash;
            if (! presetOk)
                std::cout << "FAIL Campos RGB palette loading, material transfer or recipe\n";
            ok = ok && presetOk;
            bool rgbOk = rgbPanel.setParameterList ("matrixRgbPalette", {"11,0,0,0", "99,255,255,255"})
                && rgbPanel.setParameterBoolean ("matrixMaterials", true)
                && rgbPanel.setParameterNumber ("matrixPalette", 99)
                && rgbPanel.previewEvents() != nullptr && ! rgbPanel.previewEvents()->empty()
                && std::all_of (rgbPanel.previewEvents()->begin(), rgbPanel.previewEvents()->end(),
                                [] (const auto& note) { return note.materialId == 99; })
                && rgbPanel.makeFractalMatrixForTest() != nullptr;
            auto swatchView = rgbPanel.makeFractalMatrixForTest();
            auto* openFilter = swatchView ? findLabButton (*swatchView, "Colour filter...") : nullptr;
            int disabledBounds = 0;
            if (openFilter)
            {
                openFilter->onClick();
                if (auto* editor = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent()))
                {
                    for (auto* child : editor->getContentComponent()->getChildren())
                        if ((child->getName() == "First palette ID" || child->getName() == "Last palette ID")
                            && ! child->isEnabled())
                            ++disabledBounds;
                    editor->exitModalState (0);
                }
            }
            rgbOk = rgbOk && disabledBounds == 2;
            juce::TemporaryFile rgbRecipe (".json");
            const auto rgbHash = rgbPanel.previewHashForTest();
            rgbOk = rgbOk && rgbPanel.saveGeneratorSettingsForTest (rgbRecipe.getFile())
                && rgbPanel.setParameterList ("matrixRgbPalette", {})
                && rgbPanel.loadGeneratorSettingsForTest (rgbRecipe.getFile())
                && rgbPanel.previewHashForTest() == rgbHash;
            if (! rgbOk)
                std::cout << "FAIL Fractal Scape RGB swatch control or recipe\n";
            ok = ok && rgbOk;
            settingsPanel.selectGenerator ("l-system");
            settingsPanel.selectGenerator ("fractal-scape");
            bool navigationOk = settingsPanel.setParameterNumber ("fractalVerticalSpan", 1.5);
            auto workMatrix = settingsPanel.makeFractalMatrixForTest();
            const auto click = [&] (const juce::String& name)
            {
                if (workMatrix != nullptr)
                    for (auto* child : workMatrix->getChildren())
                        if (auto* button = dynamic_cast<juce::TextButton*> (child);
                            button != nullptr && button->getButtonText() == name && button->isEnabled())
                        {
                            button->onClick();
                            return true;
                        }
                return false;
            };
            const auto param = [&] (const std::string& key) { return settingsPanel.getParameterNumberForTest (key); };
            navigationOk = navigationOk && click ("Up") && param ("centreY") == 0.375
                && click ("Right") && param ("centreX") == 0.25
                && click ("Zoom out") && param ("span") == 6.0 && param ("fractalVerticalSpan") == 3.0
                && click ("Back") && param ("span") == 3.0 && param ("fractalVerticalSpan") == 1.5
                && click ("Default view") && param ("centreX") == -0.5
                && param ("centreY") == 0.0 && param ("fractalVerticalSpan") == 0.0
                && click ("Back") && param ("centreY") == 0.375 && param ("fractalVerticalSpan") == 1.5;
            if (! navigationOk)
                std::cout << "FAIL Fractal Scape rectangular navigation\n";
            bool linesOk = workMatrix != nullptr && click ("Default view")
                && settingsPanel.previewEvents() != nullptr;
            if (linesOk)
            {
                const auto beforeLine = settingsPanel.previewHashForTest();
                const auto count = settingsPanel.previewEvents()->size();
                const auto now = juce::Time::getCurrentTime();
                const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                const juce::Point<float> start {20.0f, 290.0f}, end {510.0f, 35.0f};
                auto* view = workMatrix.get();
                view->mouseDown ({mouse, start, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, start, now, 1, false});
                view->mouseDrag ({mouse, end, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, start, now, 1, true});
                linesOk = click ("Add exclusion line")
                    && settingsPanel.getParameterListForTest ("fractalExclusionLines").size() == 1
                    && settingsPanel.previewEvents() != nullptr && ! settingsPanel.previewEvents()->empty()
                    && settingsPanel.previewEvents()->size() < count
                    && click ("Clear lines") && settingsPanel.getParameterListForTest ("fractalExclusionLines").isEmpty()
                    && settingsPanel.previewHashForTest() == beforeLine && click ("Back");
            }
            if (! linesOk)
                std::cout << "FAIL Fractal Scape exclusion-line gestures\n";
            workMatrix.reset();
            ok = ok && navigationOk && linesOk;
            bool paletteOk = settingsPanel.setParameterNumber ("fractalVerticalSpan", 0)
                && settingsPanel.setParameterNumber ("centreX", -0.5)
                && settingsPanel.setParameterNumber ("centreY", 0)
                && settingsPanel.setParameterBoolean ("matrixMaterials", true)
                && settingsPanel.setParameterNumber ("paletteFirst", 20)
                && settingsPanel.setParameterNumber ("paletteLast", 31);
            workMatrix = settingsPanel.makeFractalMatrixForTest();
            if (paletteOk && workMatrix != nullptr && nextColour != transferredIds.end())
            {
                juce::Point<int> pickedPixel;
                const auto pick = [&] (int palette)
                {
                    const auto& cells = mapped.fractalMatrix.cells;
                    const auto found = std::find_if (cells.begin(), cells.end(),
                        [palette] (const auto& cell) { return cell.paletteIndex == palette; });
                    if (found == cells.end())
                        return false;
                    const auto index = static_cast<int> (found - cells.begin());
                    const auto x = index % matrix.columns;
                    const auto y = index / matrix.columns;
                    const juce::Point<float> point {12.0f + (x + 0.5f) * 506.0f / matrix.columns,
                        324.0f - (y + 0.5f) * 280.0f / matrix.rows};
                    pickedPixel = point.toInt();
                    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                    const auto now = juce::Time::getCurrentTime();
                    auto* view = workMatrix.get();
                    view->mouseDown ({mouse, point, juce::ModifierKeys::leftButtonModifier,
                        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, view, view, now, point, now, 1, false});
                    return true;
                };
                const auto beforePalette = settingsPanel.previewHashForTest();
                const int other = *nextColour;
                const auto render = [&] { return workMatrix->createComponentSnapshot (workMatrix->getLocalBounds()); };
                const bool pickedOther = pick (other);
                const auto otherPixel = pickedPixel;
                const bool pickedSolo = pick (20);
                const auto initialColour = render().getPixelAt (otherPixel.x, otherPixel.y);
                const auto soloOk = pickedOther && pickedSolo && initialColour != juce::Colour (0xff171b24)
                    && click ("Solo colour") && render().getPixelAt (otherPixel.x, otherPixel.y) == juce::Colour (0xff171b24)
                    && settingsPanel.previewHashForTest() == beforePalette
                    && click ("Show all colours") && render().getPixelAt (otherPixel.x, otherPixel.y) == initialColour;
                if (! soloOk)
                    std::cout << "FAIL Fractal Scape display-only colour isolation\n";
                bool sourceOk = click ("See source");
                const auto& lowerLeft = mapped.fractalMatrix.cells.front();
                const auto pairedImage = render();
                sourceOk = sourceOk && lowerLeft.transferred
                    && pairedImage.getPixelAt (17, 316) == compositionlab::materialColour (lowerLeft.paletteIndex)
                    && pairedImage.getPixelAt (274, 316) == juce::Colour (lowerLeft.sourceRgb);
                const auto mouseSource = juce::Desktop::getInstance().getMainMouseSource();
                const auto stamp = juce::Time::getCurrentTime();
                const juce::Point<float> sourcePixel {274.0f, 316.0f};
                auto* pairedView = workMatrix.get();
                pairedView->mouseDown ({mouseSource, sourcePixel, juce::ModifierKeys::leftButtonModifier,
                    1.0f, 0.0f, 0.0f, 0.0f, 0.0f, pairedView, pairedView, stamp, sourcePixel, stamp, 1, false});
                const auto marked = render();
                sourceOk = sourceOk && marked.getPixelAt (12, 316) == juce::Colours::white
                    && marked.getPixelAt (269, 316) == juce::Colours::white
                    && click ("Hide source") && settingsPanel.previewHashForTest() == beforePalette
                    && pick (20);
                if (! sourceOk)
                    std::cout << "FAIL Fractal Scape source and work colour comparison or paired selection\n";
                paletteOk = soloOk && sourceOk && click ("Keep palette ID")
                    && pick (other) && click ("Add palette ID")
                    && settingsPanel.getParameterListForTest ("matrixPaletteIds") == juce::StringArray {"20", juce::String (other)}
                    && settingsPanel.previewEvents() != nullptr
                    && settingsPanel.previewEvents()->size() == (size_t) std::count_if (
                        transferredIds.begin(), transferredIds.end(), [other] (int id) { return id == 20 || id == other; })
                    && click ("Remove palette ID")
                    && settingsPanel.getParameterListForTest ("matrixPaletteIds") == juce::StringArray {"20"}
                    && click ("Clear class filter") && settingsPanel.previewHashForTest() == beforePalette;
            }
            else
                paletteOk = false;
            if (! paletteOk)
                std::cout << "FAIL Fractal Scape palette group controls\n";
            workMatrix.reset();
            ok = ok && paletteOk;

            upic::GuerreroDocument pasteDocument;
            pasteDocument.setComposition (guerrero::Composition {});
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&pasteDocument);
            auto& pastePanel = lab->generatorPanelForTest();
            pastePanel.selectGenerator ("fractal-scape");
            bool pasteOk = pastePanel.setParameterNumber ("material", 19);
            if (auto* openMatrix = findLabButton (pastePanel, "Work matrix..."))
                openMatrix->onClick();
            auto* pasteMatrix = dynamic_cast<juce::DialogWindow*> (
                juce::ModalComponentManager::getInstance()->getModalComponent (0));
            auto* copyReading = pasteMatrix != nullptr
                ? findLabButton (*pasteMatrix->getContentComponent(), "Copy for paste") : nullptr;
            const auto destination = lab->scoreViewForTest().positionForSlot (8, 41);
            const auto pasteIdentity = pasteDocument.identity();
            const auto undoCount = pasteDocument.undoCount();
            pasteOk = pasteOk && pasteMatrix != nullptr && pasteMatrix->getName() == "Fractal Scape Work Matrix"
                && copyReading != nullptr && copyReading->isEnabled()
                && destination.has_value() && pastePanel.setParameterNumber ("material", 27);
            if (pasteOk)
            {
                copyReading->onClick();
                pasteOk = juce::ModalComponentManager::getInstance()->getModalComponent (0) != pasteMatrix
                    && pasteDocument.identity() == pasteIdentity && pasteDocument.undoCount() == undoCount
                    && lab->pasteScoreAtSlotForTest (8, 41);
                const auto& events = pasteDocument.composition().events;
                pasteOk = pasteOk && ! events.empty() && events.size() == baseline.material.events.size()
                    && events.front().startTime == destination->start && pasteDocument.undoCount() == undoCount + 1
                    && std::all_of (events.begin(), events.end(), [] (const auto& event)
                        { return event.voiceId == 8 && event.materialId == 19; });
                lab->undoDocument();
                pasteOk = pasteOk && pasteDocument.identity() == pasteIdentity;
            }
            if (pasteMatrix != nullptr && juce::ModalComponentManager::getInstance()->getModalComponent (0) == pasteMatrix)
                pasteMatrix->exitModalState (0);
            bool directOk = pastePanel.setParameterNumber ("material", 19);
            auto directMatrix = pastePanel.makeFractalMatrixForTest();
            auto* pan = directMatrix != nullptr ? findLabButton (*directMatrix, "Right") : nullptr;
            auto* send = directMatrix != nullptr ? findLabButton (*directMatrix, "Send to score") : nullptr;
            directOk = directOk && pan != nullptr && pan->isEnabled() && send != nullptr
                && send->isEnabled() && ! send->getBounds().isEmpty();
            if (directOk)
            {
                pan->onClick();
                const auto matrixHash = pastePanel.previewHashForTest();
                const auto* displayed = pastePanel.previewEvents();
                const auto expectedCount = displayed != nullptr ? displayed->size() : 0;
                directOk = pastePanel.setParameterNumber ("material", 27)
                    && pastePanel.previewHashForTest() != matrixHash && expectedCount > 0;
                send->onClick();
                const auto& score = pasteDocument.composition();
                directOk = directOk && score.events.size() == expectedCount
                    && std::all_of (score.events.begin(), score.events.end(), [] (const auto& event)
                        { return event.voiceId == 1 && event.materialId == 19; })
                    && score.generatorPassages.size() == 1 && pasteDocument.undoCount() == undoCount + 1
                    && pastePanel.replayPassageForTest (0) && pastePanel.previewHashForTest() == matrixHash;
                lab->undoDocument();
                directOk = directOk && pasteDocument.identity() == pasteIdentity;
            }
            if (! directOk)
                std::cout << "FAIL Fractal Scape direct matrix transfer, recipe replay or undo\n";
            ok = ok && directOk;
            pasteOk = pasteOk && pastePanel.setParameterNumber ("matrixClass", 512);
            auto emptyMatrix = pastePanel.makeFractalMatrixForTest();
            auto* copyEmpty = emptyMatrix != nullptr ? findLabButton (*emptyMatrix, "Copy for paste") : nullptr;
            auto* sendEmpty = emptyMatrix != nullptr ? findLabButton (*emptyMatrix, "Send to score") : nullptr;
            pasteOk = pasteOk && copyEmpty != nullptr && ! copyEmpty->isEnabled()
                && sendEmpty != nullptr && ! sendEmpty->isEnabled();
            auto* openEmpty = emptyMatrix != nullptr ? findLabButton (*emptyMatrix, "3D Station") : nullptr;
            auto* saveEmpty = emptyMatrix != nullptr ? findLabButton (*emptyMatrix, "Save 3D file...") : nullptr;
            pasteOk = pasteOk && openEmpty != nullptr && ! openEmpty->isEnabled()
                && saveEmpty != nullptr && ! saveEmpty->isEnabled();

            auto densePanel = std::make_unique<GeneratorLabPanel>();
            densePanel->selectGenerator ("fractal-scape");
            bool denseOk = densePanel->setParameterNumber ("gridX", 501, false)
                && densePanel->setParameterNumber ("gridY", 501, false);
            auto denseView = densePanel->makeFractalMatrixForTest();
            if (denseView)
            {
                denseView->setSize (720, 680);
                const auto snapshot = denseView->createComponentSnapshot (denseView->getLocalBounds());
                auto* save = findLabButton (*denseView, "Save 3D file...");
                denseOk = denseOk && snapshot.isValid() && save && ! save->isEnabled();
            }
            else
                denseOk = false;
            denseOk = denseOk && densePanel->setParameterChoice ("matrixEdges", "both", false);
            denseView = densePanel->makeFractalMatrixForTest();
            auto* filtered = denseView ? findLabButton (*denseView, "Save 3D file...") : nullptr;
            if (! denseOk || ! filtered || ! filtered->isEnabled())
            {
                std::cout << "FAIL dense work matrix inspection and filtered transfer\n";
                ok = false;
            }

            auto cloudStorage = std::make_unique<GeneratorLabPanel>();
            auto& cloudPanel = *cloudStorage;
            cloudPanel.selectGenerator ("fractal-scape");
            guerrero::generator::GeneratedMaterial cloud;
            cloudPanel.onObjectOpened = [&] (const auto& object, const juce::String& name)
            {
                if (name == "Fractal Scape work matrix")
                    cloud = object;
            };
            const bool cloudConfigured = cloudPanel.setParameterBoolean ("matrixMaterials", true)
                && cloudPanel.setParameterNumber ("paletteFirst", 20)
                && cloudPanel.setParameterNumber ("paletteLast", 31)
                && cloudPanel.setParameterNumber ("matrixPalette", 20);
            auto cloudView = cloudPanel.makeFractalMatrixForTest();
            auto* openCloud = cloudView != nullptr ? findLabButton (*cloudView, "3D Station") : nullptr;
            auto* saveCloud = cloudView != nullptr ? findLabButton (*cloudView, "Save 3D file...") : nullptr;
            bool cloudOk = cloudConfigured && openCloud != nullptr && openCloud->isEnabled()
                && saveCloud != nullptr && saveCloud->isEnabled();
            if (cloudOk)
            {
                openCloud->onClick();
                const auto& expected = oneColour.fractalMatrix;
                cloudOk = cloud.objectPoints.size() == oneColour.material.events.size()
                    && cloud.objectMaterials == std::vector<guerrero::MaterialId> (cloud.objectPoints.size(), 20);
                size_t point = 0;
                for (int row = 0; cloudOk && row < expected.rows; ++row)
                    for (int col = 0; cloudOk && col < expected.columns; ++col)
                    {
                        const auto& cell = expected.cells[(size_t) (row * expected.columns + col)];
                        if (! cell.transferred)
                            continue;
                        const auto& p = cloud.objectPoints.at (point++);
                        cloudOk = p.z == cell.sourceClass
                            && std::abs (p.x - (expected.centreX + ((double) col / (expected.columns - 1) - 0.5) * expected.span)) < 1e-10
                            && std::abs (p.y - (expected.centreY + ((double) row / (expected.rows - 1) - 0.5) * expected.verticalSpan)) < 1e-10;
                    }

                const auto findOrder = [] (juce::Component& matrixView) -> juce::ComboBox*
                {
                    for (auto* child : matrixView.getChildren())
                        if (auto* order = dynamic_cast<juce::ComboBox*> (child);
                            order != nullptr && order->getName() == "3D scan order")
                            return order;
                    return nullptr;
                };
                const auto originalCloud = cloud;
                auto* order = findOrder (*cloudView);
                cloudOk = cloudOk && order != nullptr && order->getSelectedId() == 1;
                if (order != nullptr)
                {
                    order->setSelectedId (4, juce::sendNotificationSync);
                    juce::TemporaryFile scanSettings (".json");
                    cloudOk = cloudOk && cloudPanel.saveGeneratorSettingsForTest (scanSettings.getFile());
                    order->setSelectedId (2, juce::sendNotificationSync);
                    cloudOk = cloudOk && cloudPanel.loadGeneratorSettingsForTest (scanSettings.getFile());
                    auto reopened = cloudPanel.makeFractalMatrixForTest();
                    auto* reopenedOrder = reopened != nullptr ? findOrder (*reopened) : nullptr;
                    auto* reopenStation = reopened != nullptr ? findLabButton (*reopened, "3D Station") : nullptr;
                    cloudOk = cloudOk && reopenedOrder != nullptr && reopenedOrder->getSelectedId() == 4
                        && reopenStation != nullptr && reopenStation->isEnabled();
                    if (cloudOk)
                    {
                        reopenStation->onClick();
                        cloudOk = cloud.objectPoints.size() == originalCloud.objectPoints.size()
                            && cloud.objectMaterials == originalCloud.objectMaterials
                            && std::equal (cloud.objectPoints.begin(), cloud.objectPoints.end(),
                                originalCloud.objectPoints.rbegin(), [] (const auto& a, const auto& b)
                                {
                                    return a.x == b.x && a.y == b.y && a.z == b.z;
                                });
                    }
                    auto settings = juce::JSON::parse (scanSettings.getFile().loadFileAsString());
                    if (auto* object = settings.getDynamicObject())
                    {
                        object->setProperty ("cloudScanOrder", 5);
                        cloudOk = cloudOk && scanSettings.getFile().replaceWithText (juce::JSON::toString (settings))
                            && ! cloudPanel.loadGeneratorSettingsForTest (scanSettings.getFile());
                        auto unchanged = cloudPanel.makeFractalMatrixForTest();
                        const auto* unchangedOrder = unchanged != nullptr ? findOrder (*unchanged) : nullptr;
                        cloudOk = cloudOk && unchangedOrder != nullptr && unchangedOrder->getSelectedId() == 4;
                        object->removeProperty ("cloudScanOrder");
                        cloudOk = cloudOk && scanSettings.getFile().replaceWithText (juce::JSON::toString (settings))
                            && cloudPanel.loadGeneratorSettingsForTest (scanSettings.getFile());
                        auto legacy = cloudPanel.makeFractalMatrixForTest();
                        const auto* defaultOrder = legacy != nullptr ? findOrder (*legacy) : nullptr;
                        cloudOk = cloudOk && defaultOrder != nullptr && defaultOrder->getSelectedId() == 1;
                    }
                    else
                        cloudOk = false;
                }
            }
            if (! cloudOk)
                std::cout << "FAIL Fractal Scape filtered work matrix point cloud\n";
            ok = ok && cloudOk;
            if (! pasteOk)
                std::cout << "FAIL Fractal Scape work matrix copy or slot paste\n";
            ok = ok && pasteOk;

            settingsPanel.selectGenerator ("l-system");
            settingsPanel.selectGenerator ("fractal-scape");
            const auto countQuarterTones = [&] ()
            {
                const auto* events = settingsPanel.previewEvents();
                return events == nullptr ? 0 : (int) std::count_if (events->begin(), events->end(),
                    [] (const auto& event) { return event.pitch && event.pitch->value % 2 != 0; });
            };
            bool pitchMappingOk = settingsPanel.setParameterNumber ("gridY", 18);
            const auto fullDepth = countQuarterTones();
            pitchMappingOk = pitchMappingOk && fullDepth > 0
                && settingsPanel.setParameterNumber ("fractalMicrointervalDepth", 0.5)
                && countQuarterTones() > 0 && countQuarterTones() < fullDepth
                && settingsPanel.setParameterNumber ("fractalMicrointervalDepth", 0)
                && settingsPanel.previewEvents() != nullptr && countQuarterTones() == 0;
            if (! pitchMappingOk)
                std::cout << "FAIL Fractal Scape microinterval depth\n";
            ok = ok && pitchMappingOk;
            settingsPanel.setParameterNumber ("fractalVerticalSpan", 1.5);
            juce::TemporaryFile fractalRecipe (".json");
            const auto settingsFile = fractalRecipe.getFile();
            bool settingsOk = settingsPanel.setParameterChoice ("mode", "inverse-julia")
                && settingsPanel.setParameterBoolean ("fractalFill", true)
                && settingsPanel.setParameterNumber ("fractalFillLimit", 3)
                && settingsPanel.setParameterNumber ("fractalDurationBreaks", 2)
                && settingsPanel.setParameterNumber ("fractalContractY", 0.25)
                && settingsPanel.setParameterNumber ("fractalShiftY", 12);
            const auto expected = settingsPanel.previewHashForTest();
            settingsOk = settingsOk && expected != 0 && settingsPanel.saveGeneratorSettingsForTest (settingsFile)
                && settingsPanel.setParameterChoice ("mode", "mandelbrot")
                && settingsPanel.setParameterNumber ("fractalContractY", 1)
                && settingsPanel.setParameterNumber ("fractalShiftY", 0)
                && settingsPanel.loadGeneratorSettingsForTest (settingsFile)
                && settingsPanel.getParameterBooleanForTest ("fractalFill")
                && settingsPanel.getParameterNumberForTest ("fractalFillLimit") == 3
                && settingsPanel.getParameterNumberForTest ("fractalDurationBreaks") == 2
                 && settingsPanel.getParameterNumberForTest ("fractalVerticalSpan") == 1.5
                 && settingsPanel.getParameterNumberForTest ("fractalContractY") == 0.25
                 && settingsPanel.getParameterNumberForTest ("fractalShiftY") == 12
                && settingsPanel.previewHashForTest() == expected;
            auto oldRecipe = juce::JSON::parse (settingsFile.loadFileAsString());
            if (auto* values = oldRecipe["parameters"].getDynamicObject())
            {
                values->removeProperty ("fractalDurationBreaks");
                values->removeProperty ("fractalFill");
                values->removeProperty ("fractalFillLimit");
            }
            else
                settingsOk = false;
            settingsOk = settingsOk && settingsFile.replaceWithText (juce::JSON::toString (oldRecipe))
                && settingsPanel.loadGeneratorSettingsForTest (settingsFile)
                && ! settingsPanel.getParameterBooleanForTest ("fractalFill")
                && settingsPanel.getParameterNumberForTest ("fractalFillLimit") == 5
                && settingsPanel.getParameterNumberForTest ("fractalDurationBreaks") == 0
                && settingsPanel.previewHashForTest() != expected;
            if (! settingsOk)
                std::cout << "FAIL Fractal Scape settings round-trip or legacy defaults\n";
            ok = ok && settingsOk;
            settingsPanel.selectGenerator ("l-system");
            settingsPanel.selectGenerator ("fractal-scape");
            using guerrero::generator::GeneratorParams;
            GeneratorParams params {{"mandelbrotFilterEnabled", GeneratorParam::makeBoolean (true)},
                                    {"mandelbrotFilterMin", GeneratorParam::makeInteger (2)},
                                    {"mandelbrotFilterMax", GeneratorParam::makeInteger (2)},
                                    {"juliaFilterEnabled", GeneratorParam::makeBoolean (true)},
                                    {"juliaFilterMin", GeneratorParam::makeInteger (1)},
                                    {"juliaFilterMax", GeneratorParam::makeInteger (3)}};
            const FractalScapeGenerator engine;
            const auto mandelbrot = engine.generate (params, 0);
            params["mode"] = GeneratorParam::makeText ("julia");
            const auto julia = engine.generate (params, 0);
            const auto matches = [] (const auto& result, int first, int last)
            {
                size_t transferred = 0, omitted = 0;
                bool ok = result.success;
                for (const auto& cell : result.fractalMatrix.cells)
                {
                    if (cell.sourceClass < 0)
                        continue;
                    const bool eligible = cell.sourceClass >= first && cell.sourceClass <= last;
                    ok = ok && eligible == cell.transferred;
                    eligible ? ++transferred : ++omitted;
                }
                return ok && transferred > 0 && omitted > 0 && transferred == result.material.events.size();
            };
            auto inverseParams = params;
            inverseParams["mode"] = GeneratorParam::makeText ("inverse-julia");
            const auto inverseWithRanges = engine.generate (inverseParams, 0);
            const auto inverse = engine.generate ({{"mode", GeneratorParam::makeText ("inverse-julia")}}, 0);
            params["mandelbrotFilterMin"] = GeneratorParam::makeInteger (511);
            const auto inactive = engine.generate (params, 0);
            params["mode"] = GeneratorParam::makeText ("mandelbrot");
            const auto invalid = engine.generate (params, 0);
            bool rangesOk = matches (mandelbrot, 2, 2) && matches (julia, 1, 3)
                      && inactive.success && inactive.provenance.outputHash == julia.provenance.outputHash
                      && inverse.success && inverseWithRanges.success
                      && inverseWithRanges.provenance.outputHash == inverse.provenance.outputHash
                      && ! invalid.success && invalid.error.find ("iteration range") != std::string::npos;
            const auto editWorkRange = [&] (int start, int end, bool checkReversed, int maxIterations = 64,
                                            double radius = 4.0, bool useCampos = false, bool groupRange = false)
            {
                auto matrixView = settingsPanel.makeFractalMatrixForTest();
                if (matrixView == nullptr)
                    return false;
                const auto rangeLabel = "Iterations " + juce::String (start) + juce::String::charToString (0x2013) + juce::String (end);
                auto* editRange = findLabButton (*matrixView, "Iteration filter");
                if (editRange == nullptr)
                    for (auto* child : matrixView->getChildren())
                        if (auto* button = dynamic_cast<juce::Button*> (child);
                            button && button->getButtonText().startsWith ("Iterations "))
                        {
                            editRange = button;
                            break;
                        }
                if (editRange == nullptr || ! editRange->isEnabled())
                    return false;
                editRange->onClick();
                auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0));
                if (dialog == nullptr)
                    return false;
                auto& picker = *dialog->getContentComponent();
                auto* enable = findLabButton (picker, "Filter by iteration");
                auto* campos = findLabButton (picker, "Campos sampling (squared radius)");
                auto* modeOne = findLabButton (picker, "Campos colour mode 1");
                auto* group = findLabButton (picker, "One colour for range");
                auto* apply = findLabButton (picker, "Apply");
                compositionlab::ui::LabNumberField* first = nullptr;
                compositionlab::ui::LabNumberField* last = nullptr;
                compositionlab::ui::LabNumberField* iterationLimit = nullptr;
                compositionlab::ui::LabNumberField* escapeRadius = nullptr;
                for (auto* child : picker.getChildren())
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child))
                    {
                        if (field->getCaption() == "First iteration") first = field;
                        if (field->getCaption() == "Last iteration") last = field;
                        if (field->getCaption() == "Maximum iterations") iterationLimit = field;
                        if (field->getCaption() == "Escape value") escapeRadius = field;
                    }
                if (enable == nullptr || apply == nullptr || first == nullptr || last == nullptr
                    || iterationLimit == nullptr || escapeRadius == nullptr || campos == nullptr || modeOne == nullptr || group == nullptr)
                {
                    dialog->exitModalState (0);
                    return false;
                }
                enable->setToggleState (true, juce::sendNotificationSync);
                campos->setToggleState (useCampos, juce::sendNotificationSync);
                modeOne->setToggleState (useCampos, juce::sendNotificationSync);
                group->setToggleState (groupRange, juce::sendNotificationSync);
                iterationLimit->setValue (maxIterations);
                escapeRadius->setValue (radius);
                bool rejected = true;
                if (checkReversed)
                {
                    const auto prior = settingsPanel.previewHashForTest();
                    first->setValue (end + 1);
                    last->setValue (start);
                    apply->onClick();
                    rejected = settingsPanel.previewHashForTest() == prior && dialog->isCurrentlyModal();
                    if (! rejected)
                        return false;
                }
                first->setValue (start);
                last->setValue (end);
                apply->onClick();
                return rejected && ! dialog->isCurrentlyModal() && editRange->getButtonText() == rangeLabel;
            };
            const auto bypassWorkRange = [&] (const char* mode, const auto& original)
            {
                auto matrixView = settingsPanel.makeFractalMatrixForTest();
                if (matrixView == nullptr)
                    return false;
                auto* toggle = findLabButton (*matrixView, "Disable filter");
                if (toggle == nullptr || ! toggle->isEnabled() || toggle->getBounds().isEmpty())
                    return false;
                const auto unfiltered = engine.generate ({{"mode", GeneratorParam::makeText (mode)}}, 0);
                toggle->onClick();
                const bool disabled = toggle->getButtonText() == "Enable filter" && unfiltered.success
                    && unfiltered.provenance.outputHash != original.provenance.outputHash
                    && settingsPanel.previewHashForTest() == unfiltered.provenance.outputHash;
                toggle->onClick();
                return disabled && toggle->getButtonText() == "Disable filter"
                    && settingsPanel.previewHashForTest() == original.provenance.outputHash;
            };
            rangesOk = rangesOk && editWorkRange (2, 2, true)
                 && settingsPanel.previewHashForTest() == mandelbrot.provenance.outputHash
                 && bypassWorkRange ("mandelbrot", mandelbrot)
                 && settingsPanel.setParameterChoice ("mode", "julia")
                 && editWorkRange (1, 3, false)
                 && settingsPanel.previewHashForTest() == julia.provenance.outputHash
                 && bypassWorkRange ("julia", julia)
                 && settingsPanel.setParameterChoice ("mode", "mandelbrot")
                 && settingsPanel.previewHashForTest() == mandelbrot.provenance.outputHash;
            juce::TemporaryFile rangeRecipe (".json");
            rangesOk = rangesOk && settingsPanel.saveGeneratorSettingsForTest (rangeRecipe.getFile())
                && settingsPanel.setParameterBoolean ("juliaFilterEnabled", false)
                && settingsPanel.loadGeneratorSettingsForTest (rangeRecipe.getFile())
                && settingsPanel.setParameterChoice ("mode", "julia")
                && settingsPanel.previewHashForTest() == julia.provenance.outputHash;
            if (! rangesOk)
                std::cout << "FAIL independent Mandelbrot and Julia iteration ranges\n";
            ok = ok && rangesOk;
            auto samplingParams = params;
            samplingParams["mandelbrotFilterMin"] = GeneratorParam::makeInteger (2);
            samplingParams["maxIterations"] = GeneratorParam::makeInteger (28);
            samplingParams["escapeRadius"] = GeneratorParam::makeNumber (2.5);
            samplingParams["mode"] = GeneratorParam::makeText ("julia");
            const auto sampledJulia = engine.generate (samplingParams, 0);
            samplingParams["mode"] = GeneratorParam::makeText ("mandelbrot");
            const auto sampledMandelbrot = engine.generate (samplingParams, 0);
            const bool samplingOk = editWorkRange (1, 3, true, 28, 2.5)
                && sampledJulia.success && sampledMandelbrot.success
                && sampledJulia.provenance.outputHash != julia.provenance.outputHash
                && settingsPanel.previewHashForTest() == sampledJulia.provenance.outputHash
                && settingsPanel.setParameterChoice ("mode", "mandelbrot")
                && settingsPanel.getParameterNumberForTest ("maxIterations") == 28
                && settingsPanel.getParameterNumberForTest ("escapeRadius") == 2.5
                && settingsPanel.previewHashForTest() == sampledMandelbrot.provenance.outputHash;
            if (! samplingOk)
                std::cout << "FAIL shared Work matrix sampling and independent iteration filters\n";
            ok = ok && samplingOk;
            samplingParams["camposSampling"] = GeneratorParam::makeBoolean (true);
            samplingParams["camposColour"] = GeneratorParam::makeBoolean (true);
            const auto reference = engine.generate (samplingParams, 0);
            if (! reference.success || ! editWorkRange (2, 2, false, 28, 2.5, true)
                || reference.provenance.outputHash == sampledMandelbrot.provenance.outputHash
                || settingsPanel.previewHashForTest() != reference.provenance.outputHash
                || ! settingsPanel.saveGeneratorSettingsForTest (rangeRecipe.getFile())
                || ! settingsPanel.setParameterBoolean ("camposSampling", false)
                || ! settingsPanel.setParameterBoolean ("camposColour", false)
                || settingsPanel.previewHashForTest() != sampledMandelbrot.provenance.outputHash
                || ! settingsPanel.loadGeneratorSettingsForTest (rangeRecipe.getFile())
                || ! settingsPanel.getParameterBooleanForTest ("camposColour")
                || settingsPanel.previewHashForTest() != reference.provenance.outputHash)
            {
                std::cout << "FAIL Campos sampling editor or settings replay\n";
                ok = false;
            }
            samplingParams["mandelbrotFilterMax"] = GeneratorParam::makeInteger (6);
            samplingParams["mandelbrotFilterGroup"] = GeneratorParam::makeBoolean (true);
            samplingParams["matrixMaterials"] = GeneratorParam::makeBoolean (true);
            const auto groupedReading = engine.generate (samplingParams, 0);
            if (! groupedReading.success || ! settingsPanel.setParameterBoolean ("matrixMaterials", true)
                || ! editWorkRange (2, 6, false, 28, 2.5, true, true)
                || settingsPanel.previewHashForTest() != groupedReading.provenance.outputHash
                || settingsPanel.getParameterBooleanForTest ("juliaFilterGroup")
                || ! settingsPanel.saveGeneratorSettingsForTest (rangeRecipe.getFile())
                || ! settingsPanel.setParameterBoolean ("mandelbrotFilterGroup", false)
                || settingsPanel.previewHashForTest() == groupedReading.provenance.outputHash
                || ! settingsPanel.loadGeneratorSettingsForTest (rangeRecipe.getFile())
                || settingsPanel.previewHashForTest() != groupedReading.provenance.outputHash)
            {
                std::cout << "FAIL one-colour range editor, isolation or replay\n";
                ok = false;
            }
            std::cout << (ok ? "Fractal matrix: class and palette transfer, navigation, area filters and settings round-trip"
                             : "FAIL Fractal work-matrix inspection or navigation") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--fractal-mosaic-check"))
        {
            using guerrero::RationalBeatTime;
            auto panel = std::make_unique<GeneratorLabPanel>();
            guerrero::Composition score;
            panel->setComposition (&score);
            panel->selectGenerator ("fractal-scape");
            const auto* complete = panel->previewEvents();
            const auto fullCount = complete == nullptr ? 0u : complete->size();
            auto filamentMatrix = panel->makeFractalMatrixForTest();
            juce::ComboBox* filamentMode = nullptr;
            compositionlab::ui::LabNumberField* unitColours = nullptr;
            if (filamentMatrix != nullptr)
                for (auto* child : filamentMatrix->getChildren())
                {
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && box->getTitle() == "Filaments")
                        filamentMode = box;
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "Unit colours")
                        unitColours = field;
                }
            if (filamentMode == nullptr || unitColours == nullptr)
            {
                std::cout << "FAIL missing Work matrix filament controls\n";
                setApplicationReturnValue (1);
                quit();
                return;
            }
            bool ok = filamentMode->getSelectedId() == 1 && ! unitColours->isEnabled();
            filamentMode->setSelectedId (2, juce::sendNotificationSync);
            const auto* rgb = panel->previewEvents();
            const auto rgbCount = rgb == nullptr ? 0u : rgb->size();
            ok = ok && rgbCount > 0 && rgbCount < fullCount && ! unitColours->isEnabled();
            filamentMode->setSelectedId (3, juce::sendNotificationSync);
            ok = ok && unitColours->isEnabled();
            unitColours->setValue (2, true);
            const auto* unit = panel->previewEvents();
            const auto unitCount = unit == nullptr ? 0u : unit->size();
            const auto unitHash = panel->previewHashForTest();
            unitColours->setValue (16, true);
            ok = ok && unitCount > 0 && unitCount < rgbCount && panel->previewHashForTest() != unitHash;
            unitColours->setValue (2, true);
            ok = ok && panel->previewHashForTest() == unitHash;
            filamentMatrix.reset();
            const auto count = [&panel]()
            {
                const auto* events = panel->previewEvents();
                return events != nullptr ? events->size() : size_t {0};
            };
            ok = ok && panel->setParameterNumber ("areaRight", 0.5)
                 && panel->setParameterChoice ("fractalArea", "preserve");
            const auto preserved = count();
            ok = ok && panel->setParameterChoice ("fractalArea", "exclude")
                 && preserved > 0 && count() > 0 && count() + preserved == unitCount
                 && panel->setParameterChoice ("fractalArea", "preserve");
            auto mandelbrotMatrix = panel->makeFractalMatrixForTest();
            auto* addTile = mandelbrotMatrix != nullptr ? findLabButton (*mandelbrotMatrix, "Add to mosaic") : nullptr;
            auto* emptyMosaic = mandelbrotMatrix != nullptr ? findLabButton (*mandelbrotMatrix, "See mosaic") : nullptr;
            ok = ok && addTile != nullptr && addTile->isEnabled()
                && emptyMosaic != nullptr && ! emptyMosaic->isEnabled();
            if (ok)
            {
                addTile->onClick();
                ok = emptyMosaic->isEnabled();
            }
            mandelbrotMatrix.reset();
            ok = ok && panel->setParameterChoice ("fractalArea", "all")
                 && panel->setParameterChoice ("mode", "julia")
                 && panel->setParameterChoice ("filamentMode", "off")
                 && panel->setParameterNumber ("startBeat", 8);
            const auto* julia = panel->previewEvents();
            const auto juliaCount = julia == nullptr ? 0u : julia->size();
            auto juliaMatrix = panel->makeFractalMatrixForTest();
            auto* addColour = juliaMatrix != nullptr ? findLabButton (*juliaMatrix, "Add with colour") : nullptr;
            auto* see = juliaMatrix != nullptr ? findLabButton (*juliaMatrix, "See mosaic") : nullptr;
            auto* clear = juliaMatrix != nullptr ? findLabButton (*juliaMatrix, "Delete mosaic") : nullptr;
            compositionlab::ui::LabNumberField* material = nullptr;
            if (juliaMatrix != nullptr)
                for (auto* child : juliaMatrix->getChildren())
                    if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                        field != nullptr && field->getCaption() == "ID")
                        material = field;
            ok = ok && juliaCount > 0 && addColour != nullptr && addColour->isEnabled()
                && material != nullptr && see != nullptr && see->isEnabled() && clear != nullptr && clear->isEnabled();
            if (ok)
            {
                material->setValue (27);
                addColour->onClick();
                see->onClick();
                ok = score.events.empty();
            }
            const auto* mosaic = panel->previewEvents();
            ok = ok && mosaic != nullptr && mosaic->size() == preserved + juliaCount
                 && std::all_of (mosaic->begin(), mosaic->begin() + preserved, [] (const auto& event)
                                { return event.materialId == 0 && event.startTime < RationalBeatTime (8, 1); })
                 && std::all_of (mosaic->begin() + preserved, mosaic->end(), [] (const auto& event)
                                { return event.materialId == 27 && event.startTime >= RationalBeatTime (8, 1); });
            panel->sendToDocumentForTest();
            const auto saved = guerrero::saveComposition (score);
            const auto reloaded = saved.success ? guerrero::loadComposition (saved.text)
                                                : guerrero::CompositionLoadResult{};
            ok = ok && reloaded.success && reloaded.composition.events.size() == preserved + juliaCount
                && reloaded.composition.generatorPassages.size() == 2
                && reloaded.composition.generatorPassages[0].recipe.params.at ("mode").text == "mandelbrot"
                && reloaded.composition.generatorPassages[0].recipe.params.at ("fractalArea").text == "preserve"
                && reloaded.composition.generatorPassages[0].recipe.params.at ("filamentMode").text == "unit"
                && reloaded.composition.generatorPassages[0].recipe.params.at ("filamentColours").integer == 2
                && reloaded.composition.generatorPassages[1].recipe.params.at ("mode").text == "julia"
                && reloaded.composition.generatorPassages[1].materialOverride == guerrero::MaterialId {27};
            if (clear != nullptr)
                clear->onClick();
            ok = ok && ! see->isEnabled() && ! clear->isEnabled()
                && ! panel->seeMosaicForTest() && score.events.size() == preserved + juliaCount;
            std::cout << (ok ? "Fractal Scape: filament modes, palette, area, Work matrix mosaic, transfer and reload"
                             : "FAIL Fractal Scape filament or mosaic workflow") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--mandelbulb-check"))
        {
            auto generator = std::make_unique<GeneratorLabPanel>();
            auto station = std::make_unique<Station3DPanel>();
            generator->setSize (290, 420);
            generator->selectGenerator ("fractal-scape");
            const auto mandelbrotHash = generator->previewHashForTest();
            bool ok = generator->setParameterChoice ("mode", "julia")
                      && generator->previewHashForTest() != mandelbrotHash
                      && generator->setParameterChoice ("mode", "mandelbulb")
                      && generator->setParameterNumber ("bulbSamples", 17);
            const auto* preview = generator->preview();
            ok = ok && preview != nullptr && ! preview->objectPoints.empty()
                 && preview->events.empty();
            const auto originalHash = generator->previewHashForTest();
            ok = ok && generator->setParameterNumber ("bulbPower", 4)
                 && generator->previewHashForTest() != originalHash;
            const auto powerHash = generator->previewHashForTest();
            ok = ok && generator->setParameterNumber ("objectScale", 2)
                 && generator->previewHashForTest() != powerHash;
            const auto scaleHash = generator->previewHashForTest();
            generator->flushPreviewForTest();
            ok = ok && generator->previewHashForTest() == scaleHash;
            ok = ok && generator->setParameterNumber ("bulbMinX", -0.25)
                 && generator->setParameterNumber ("bulbMaxX", 0.125)
                 && generator->setParameterNumber ("bulbMinY", -0.125)
                 && generator->setParameterNumber ("bulbMaxY", 0.25)
                 && generator->setParameterNumber ("bulbMinZ", 0)
                 && generator->setParameterNumber ("bulbMaxZ", 0.125)
                 && generator->setParameterBoolean ("bulbCustomBounds", true)
                 && generator->previewHashForTest() != scaleHash;
            const auto boundedHash = generator->previewHashForTest();
            ok = ok && generator->setParameterNumber ("bulbEscape", 4)
                 && generator->setParameterBoolean ("bulbCustomEscape", true)
                 && generator->setParameterNumber ("escapeRadius", 16)
                 && generator->previewHashForTest() == boundedHash
                 && generator->setParameterNumber ("bulbMinX", 0.25)
                 && generator->statusTextForTest().contains ("minimum must be below")
                 && generator->setParameterNumber ("bulbMinX", -0.25)
                 && generator->previewHashForTest() == boundedHash;
            preview = generator->preview();
            ok = ok && preview != nullptr && ! preview->objectPoints.empty()
                 && std::all_of (preview->objectPoints.begin(), preview->objectPoints.end(), [] (const auto& p)
                 {
                     return -0.5 <= p.x && p.x <= 0.25 && -0.25 <= p.y && p.y <= 0.5
                         && 0.0 <= p.z && p.z <= 0.25;
                 });
            constexpr double firstZ = 0.0625, secondZ = 0.078125;
            std::vector<guerrero::geometry::Point3> expectedPlanes;
            if (preview != nullptr)
                for (const auto& point : preview->objectPoints)
                    if (point.z == firstZ || point.z == secondZ)
                        expectedPlanes.push_back ({point.x, point.y, firstZ + (point.z - firstZ) * 2});
            ok = ok && ! expectedPlanes.empty()
                 && generator->setParameterNumber ("bulbStartPlane", 16)
                 && generator->setParameterNumber ("bulbPlaneCount", 2)
                 && generator->statusTextForTest().contains ("plane range within the 3D grid")
                 && generator->setParameterNumber ("bulbStartPlane", 4)
                 && generator->setParameterNumber ("bulbPlaneSpacing", 2);
            preview = generator->preview();
            const auto pointCount = preview == nullptr ? 0 : (int) preview->objectPoints.size();
            ok = ok && preview != nullptr && (size_t) pointCount == expectedPlanes.size()
                 && std::equal (expectedPlanes.begin(), expectedPlanes.end(), preview->objectPoints.begin(),
                    [] (const auto& expected, const auto& actual)
                    {
                        return expected.x == actual.x && expected.y == actual.y && expected.z == actual.z;
                    });
            for (const auto* suffix : {".obj", ".ply"})
            {
                juce::TemporaryFile temp (suffix);
                const auto file = temp.getFile();
                ok = ok && generator->saveObjectForTest (file)
                     && station->importObjectForTest (file)
                     && station->basePointCountForTest() == pointCount;
            }
            auto* up = findLabButton (*generator, "Plane +");
            auto* down = findLabButton (*generator, "Plane -");
            bool planesOk = up && down && up->isVisible() && down->isVisible()
                && generator->getLocalBounds().contains (up->getBounds()) && up->getWidth() >= 60
                && down->getRight() < up->getX();
            if (planesOk)
            {
                const auto before = generator->previewHashForTest();
                up->onClick();
                generator->flushPreviewForTest();
                const auto* advanced = generator->preview();
                planesOk = advanced && ! advanced->objectPoints.empty()
                    && generator->getParameterNumberForTest ("bulbStartPlane") == 5
                    && generator->getParameterNumberForTest ("bulbPlaneCount") == 2
                    && generator->getParameterNumberForTest ("bulbPlaneSpacing") == 2
                    && std::all_of (advanced->objectPoints.begin(), advanced->objectPoints.end(),
                        [] (const auto& p) { return p.z == 0.078125 || p.z == 0.109375; });
                down->onClick();
                generator->flushPreviewForTest();
                planesOk = planesOk && generator->previewHashForTest() == before
                    && generator->setParameterNumber ("bulbStartPlane", 15) && ! up->isEnabled()
                    && generator->setParameterNumber ("bulbPlaneCount", 0) && up->isEnabled();
                up->onClick();
                generator->flushPreviewForTest();
                planesOk = planesOk && ! up->isEnabled() && down->isEnabled()
                    && generator->getParameterNumberForTest ("bulbStartPlane") == 16;
            }
            if (! planesOk)
                std::cout << "FAIL Mandelbulb plane stepping or bounds\n";
            ok = ok && planesOk;
            juce::TextButton* reset3D = nullptr;
            for (auto* child : generator->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child);
                    button != nullptr && button->getButtonText() == "3D defaults")
                    reset3D = button;
            bool resetOk = reset3D != nullptr && reset3D->isVisible() && reset3D->getWidth() >= 70
                && generator->getLocalBounds().contains (reset3D->getBounds())
                && generator->setParameterNumber ("centreX", 0.75)
                && generator->setParameterNumber ("span", 0.1)
                && generator->setParameterNumber ("matrixClass", 3);
            if (resetOk)
            {
                reset3D->onClick();
                generator->flushPreviewForTest();
                const auto* restored = generator->preview();
                resetOk = restored != nullptr && ! restored->objectPoints.empty()
                    && std::any_of (restored->objectPoints.begin(), restored->objectPoints.end(),
                                    [] (const auto& point) { return point.x < -0.5; })
                    && down && up && ! down->isEnabled() && up->isEnabled()
                    && generator->getParameterNumberForTest ("bulbSamples") == 24
                    && generator->getParameterNumberForTest ("bulbPower") == 8
                    && generator->getParameterNumberForTest ("bulbEscape") == 16
                    && generator->getParameterNumberForTest ("bulbStartPlane") == 0
                    && generator->getParameterNumberForTest ("bulbPlaneCount") == 0
                    && generator->getParameterNumberForTest ("bulbPlaneSpacing") == 1
                    && generator->getParameterNumberForTest ("objectScale") == 1
                    && generator->getParameterNumberForTest ("centreX") == 0.75
                    && std::abs (generator->getParameterNumberForTest ("span") - 0.1) < 1e-12
                    && generator->getParameterNumberForTest ("matrixClass") == 3
                    && generator->setParameterChoice ("mode", "julia")
                    && ! reset3D->isVisible() && ! up->isVisible() && ! down->isVisible();
            }
            if (! resetOk)
                std::cout << "FAIL scoped Mandelbulb defaults\n";
            ok = ok && resetOk;
            std::cout << (ok ? "Mandelbulb: bounds, escape, planes, scoped defaults and OBJ/PLY station import"
                             : "FAIL Mandelbulb controls or station import") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        const int stationCheck = args.indexOf ("--station-check");
        if (stationCheck >= 0)
        {
            if (! requireCheckFixture (args, stationCheck))
                return;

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

            juce::TemporaryFile openMusicFile (".txt");
            juce::TemporaryFile invalidRows (".xyz");
            auto stationPanel = std::make_unique<Station3DPanel>();
            bool openMusicOk = openMusicFile.getFile().replaceWithText ("((1.25d0 50 0.125) (2 60 0.75))\n")
                && stationPanel->importObjectForTest (openMusicFile.getFile())
                && stationPanel->displayedPointCountForTest() == 2
                && invalidRows.getFile().replaceWithText ("((7 8 9) (invalid row))\n")
                && ! stationPanel->importObjectForTest (invalidRows.getFile())
                && stationPanel->displayedPointCountForTest() == 2
                && stationPanel->exportObjectForTest (openMusicFile.getFile());
            std::vector<guerrero::geometry::Point3> exportedRows;
            openMusicOk = openMusicOk && guerrero::geometry::parseOpenMusicPoints (
                openMusicFile.getFile().loadFileAsString().toStdString(), exportedRows, stationError)
                && exportedRows.size() == 2 && exportedRows[0].x == 1.25
                && exportedRows[0].z == 0.125 && exportedRows[1].y == 60.0;
            if (! openMusicOk)
                std::cout << "FAIL OpenMusic Station import, export or refusal: " << stationError << '\n';

            const juce::TemporaryFile collFile (".txt");
            const auto writeColl = [&] (bool extended)
            {
                return stationPanel->exportCollForTest (collFile.getFile(), extended)
                    && stationPanel->statusTextForTest().contains (collFile.getFile().getFileName())
                    && collFile.getFile().loadFileAsString().trim() == (extended
                        ? "0, 1 50 0.5 4 0 1 3 id3 3;" : "0, 1 50 0.5 4 0 1 3 id3;");
            };
            const bool collOk = collFile.getFile().replaceWithText ("0, 1 50 0.5 4 0 1 3 id3 3;\n")
                && stationPanel->importCollForTest (collFile.getFile())
                && collFile.getFile().replaceWithText ("0, 1 50 0.5 4 0 1 3 id3 0;\n")
                && ! stationPanel->importCollForTest (collFile.getFile())
                && writeColl (true) && writeColl (false);
            if (! collOk)
                std::cout << "FAIL Max coll source polyphony or legacy export\n";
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
                      && extrasOk && openMusicOk && collOk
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

            upic::GuerreroDocument destination;
            destination.setComposition (composition);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&destination);
            auto& panel = lab->stationPanelForTest();
            panel.importCurrentSelection();
            const auto priorIdentity = destination.identity();
            const auto priorUndo = destination.undoCount();
            bool handoff = panel.copyForPasteForTest() && destination.identity() == priorIdentity
                && destination.undoCount() == priorUndo;
            const auto* preview = panel.previewEvents();
            handoff = handoff && preview != nullptr && ! preview->empty();
            if (handoff)
            {
                auto expected = *preview;
                std::stable_sort (expected.begin(), expected.end(), [] (const auto& a, const auto& b)
                {
                    return std::tie (a.startTime, a.voiceId, a.id) < std::tie (b.startTime, b.voiceId, b.id);
                });
                const auto slot = lab->scoreViewForTest().positionForSlot (8, 25);
                handoff = panel.setNumberForTest ("beatMin", 10.0, false)
                    && panel.setNumberForTest ("beatMax", 4.0, false)
                    && ! panel.copyForPasteForTest() && destination.identity() == priorIdentity
                    && slot && lab->pasteScoreAtSlotForTest (8, 25)
                    && destination.undoCount() == priorUndo + 1
                    && destination.composition().events.size() == composition.events.size() + expected.size();
                if (handoff)
                {
                    const auto firstVoice = std::min_element (expected.begin(), expected.end(),
                        [] (const auto& a, const auto& b) { return a.voiceId < b.voiceId; })->voiceId;
                    const auto lastOriginal = std::max_element (composition.events.begin(), composition.events.end(),
                        [] (const auto& a, const auto& b) { return a.id < b.id; })->id;
                    std::vector<guerrero::MusicalEvent> pastedEvents;
                    for (const auto& event : destination.composition().events)
                        if (event.id > lastOriginal)
                            pastedEvents.push_back (event);
                    handoff = std::equal (expected.begin(), expected.end(), pastedEvents.begin(), pastedEvents.end(),
                        [&] (const auto& source, const auto& pasted)
                        {
                            return pasted.startTime == slot->start + (source.startTime - expected.front().startTime)
                                && pasted.voiceId == 8 + source.voiceId - firstVoice
                                && pasted.pitch == source.pitch && pasted.duration == source.duration
                                && pasted.materialId == source.materialId && pasted.dynamics == source.dynamics;
                        })
                        && destination.undo() && destination.identity() == priorIdentity;
                }
            }
            if (! handoff)
                std::cout << "Station: " << panel.statusTextForTest() << "; score: "
                          << lab->statusTextForTest() << '\n';
            std::cout << (handoff ? "Station copy for paste: projection, refusal, destination slot and undo"
                                   : "FAIL station score clipboard handoff") << '\n';
            ok = ok && filterOk && zoneOk && noMatchRefused && badZoneRefused
                 && polyWarningOk && polyCleanOk && handoff;
            ok = checkSavedStationWorkspace (composition) && ok;
            ok = checkLabEditIdentity() && ok;
            ok = checkStationChordProjection() && ok;
            ok = checkStationPerspectiveTransfer() && ok;
            ok = checkStationOneTickTransfer() && ok;
            ok = checkStationPitchSequence() && ok;
            ok = checkStationPreservedTiming() && ok;
            ok = checkStationSplitVoices() && ok;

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
        if (exportCheck >= 0)
        {
            if (! requireCheckFixture (args, exportCheck))
                return;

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

            upic::GuerreroDocument history;
            history.setComposition (composition);
            std::string historyError;
            bool editsOk = true;
            const double t8 = now();
            for (int edit = 0; edit < 60 && editsOk; ++edit)
            {
                editsOk = history.editComposition ([edit] (auto& state, auto&)
                    {
                        state.name = "long-session-edit-" + std::to_string (edit);
                        state.events[0].dynamics = 0.3 + 0.001 * (double) (edit + 1);
                        return true;
                    }, historyError, "edit " + std::to_string (edit));
            }
            const auto finalIdentity = history.identity();
            const auto retainedEdits = history.undoCount();
            int undoSteps = 0;
            while (history.undo())
                ++undoSteps;
            int redoSteps = 0;
            while (history.redo())
                ++redoSteps;
            const bool historyOk = editsOk && retainedEdits == 40 && undoSteps == 40
                && redoSteps == 40 && history.identity() == finalIdentity
                && history.composition().events.size() == (size_t) eventCount;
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
                      << retainedEdits << "), peak working set "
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
                          << rendered.error << bent.error << diff.error << historyError
                          << '\n';
                setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        if (args.contains ("--density-map-check"))
        {
            using namespace guerrero;
            Composition score;
            score.firstMeasureNumber = 12;
            score.meters = {{0, 3, 4}, {1, 5, 8}};
            MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.pitch = QuarterTonePitch {80};
            event.duration = {1, 4};
            score.events.push_back (event);
            event.id = 2;
            event.voiceId = 2;
            event.startTime = {5, 2};
            event.pitch.reset();
            score.events.push_back (event);
            event.id = 3;
            event.voiceId = 1;
            event.startTime = {3, 1};
            event.pitch = QuarterTonePitch {84};
            score.events.push_back (event);
            event.id = 4;
            event.startTime = {13, 4};
            event.duration = {0, 1};
            event.notationFlags = MusicalEvent::kFlagGraceNote;
            score.events.push_back (event);
            event.id = 5;
            event.voiceId = 2;
            event.startTime = {11, 2};
            event.duration = {1, 2};
            event.notationFlags = 0;
            score.events.push_back (event);
            event.id = 6;
            event.startTime = {0, 1};
            score.secondLayer.push_back (event);

            const auto priorSave = saveComposition (score);
            const auto legacy = priorSave.success ? loadComposition (priorSave.text) : CompositionLoadResult {};
            upic::GuerreroDocument document;
            document.setComposition (score);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&document);
            const auto priorIdentity = document.identity();
            const auto priorUndo = document.undoCount();
            bool ok = legacy.success && legacy.composition.densityTargets.empty()
                && lab->setDensityTargetsForTest ("12:1, 13:2\n15:0")
                && document.undoCount() == priorUndo + 1 && document.identity() != priorIdentity;
            if (! ok)
                std::cout << "FAIL density fixture or first edit: " << priorSave.error << legacy.error
                          << lab->statusTextForTest() << '\n';
            const auto targetIdentity = document.identity();
            auto& view = lab->scoreViewForTest();
            const auto counts = view.densityCounts();
            const bool counted = counts.size() >= 4 && counts[0] == 2 && counts[1] == 2 && counts[2] == 1 && counts[3] == 0
                && lab->densityComparisonForTest().contains ("Bar 12    Actual 2    Target 1    Difference +1")
                && lab->densityComparisonForTest().contains ("Bar 15    Actual 0    Target 0    Difference 0");
            if (! counted)
                std::cout << "FAIL density counts: " << lab->densityComparisonForTest() << '\n';
            view.setSize (620, 300);
            view.setShowDensity (false);
            const auto hidden = view.createComponentSnapshot (view.getLocalBounds());
            view.setShowDensity (true);
            const auto shown = view.createComponentSnapshot (view.getLocalBounds());
            bool painted = false;
            for (int y = 0; y < shown.getHeight() && ! painted; ++y)
                for (int x = 0; x < shown.getWidth() && ! painted; ++x)
                    painted = shown.getPixelAt (x, y) == juce::Colours::orange
                        && hidden.getPixelAt (x, y) != juce::Colours::orange;
            if (! painted)
                std::cout << "FAIL the density overlay did not paint a target\n";

            view.setSystemVoices (std::vector<VoiceId> {1});
            const bool filtered = lab->densityComparisonForTest().contains ("Bar 12    Actual 1    Target 1    Difference 0")
                && ! lab->setDensityTargetsForTest ("12:1 12:2") && ! lab->setDensityTargetsForTest ("11:4")
                && ! lab->setDensityTargetsForTest ("12:-1") && ! lab->setDensityTargetsForTest ("10012:0")
                && document.identity() == targetIdentity && document.undoCount() == priorUndo + 1;
            if (! filtered)
                std::cout << "FAIL density System or refusal: " << lab->densityComparisonForTest() << '\n';

            const auto saved = saveComposition (document.composition());
            const auto loaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            const std::map<std::uint32_t, std::uint32_t> expected {{0, 1}, {1, 2}, {3, 0}};
            const bool restored = loaded.success && loaded.composition.densityTargets == expected
                && document.undo() && document.identity() == priorIdentity
                && document.redo() && document.identity() == targetIdentity;
            if (! restored)
                std::cout << "FAIL density reload or history: " << saved.error << loaded.error << '\n';
            lab->refreshFromDocument();
            const bool renumbered = lab->setFirstMeasureForTest ("32") && document.composition().densityTargets == expected
                && lab->densityComparisonForTest().contains ("Bar 35    Actual 0    Target 0")
                && lab->setDensityTargetsForTest ("") && document.composition().densityTargets.empty();
            if (! renumbered)
                std::cout << "FAIL density renumber or clear: " << lab->densityComparisonForTest() << '\n';
            ok = ok && counted && painted && filtered && restored && renumbered;
            std::cout << (ok ? "Density map: meter boundaries, System counts, targets, clear, reload and undo/redo"
                             : "FAIL density map targets or comparison") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--score-matrix-check"))
        {
            guerrero::Composition score;
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.startTime = {1, 3};
            note.duration = {1, 2};
            note.pitch = guerrero::QuarterTonePitch {80};
            note.chord = {{90}};
            note.dynamics = 0.25;
            score.events.push_back (note);
            note.id = 2;
            note.pitch.reset();
            note.chord.clear();
            note.duration = {1, 3};
            score.events.push_back (note);
            note.id = 3;
            note.voiceId = 2;
            note.pitch = guerrero::QuarterTonePitch {100};
            note.duration = {1, 2};
            note.dynamics = 0.5;
            score.secondLayer.push_back (note);
            note.id = 4;
            note.voiceId = 1;
            note.pitch = guerrero::QuarterTonePitch {91};
            note.duration = {0, 1};
            note.notationFlags = guerrero::MusicalEvent::kFlagGraceNote
                               | guerrero::MusicalEvent::kFlagHideDynamicMark;
            note.dynamics = 0.75;
            score.events.push_back (note);

            ScoreView view;
            view.setComposition (&score);
            view.setShowSecondLayer (true);
            view.setShowGraceNotes (true);
            const auto matrix = view.scoreMatrix();
            bool ok = matrix.size() == 1 && matrix.begin()->first == guerrero::RationalBeatTime (1, 3)
                && matrix.begin()->second.count ({1, false}) == 1 && matrix.begin()->second.count ({2, true}) == 1;
            if (ok)
            {
                const auto& cell = matrix.begin()->second.at ({1, false});
                ok = cell.pitches == std::vector<int> {80, 90, 91}
                    && cell.durations == std::vector<guerrero::RationalBeatTime> {{0, 1}, {1, 3}, {1, 2}}
                    && cell.rests == 1 && cell.count == 2 && cell.unmarked == 1
                    && cell.low == 0.25 && cell.high == 0.75;
            }
            const auto peak = view.polyphonySummary();
            ok = ok && peak.contains ("Score peak: 2 events / 3 pitches")
                && peak.contains ("Voice 1: 1 events / 2 pitches")
                && peak.contains ("Voice 2: 1 events / 1 pitches");
            view.setShowSecondLayer (false);
            view.setShowGraceNotes (false);
            view.selectTreeEvents ({{false, 1}}, true);
            const auto filtered = view.scoreMatrix();
            ok = ok && filtered.size() == 1 && filtered.begin()->second.size() == 1
                && filtered.begin()->second.begin()->second.pitches == std::vector<int> {80, 90}
                && filtered.begin()->second.begin()->second.rests == 0
                && view.polyphonySummary().contains ("Score peak: 1 events / 2 pitches");
            view.setVoiceFilter (2);
            ok = ok && view.scoreMatrix().empty() && view.polyphonySummary().isEmpty();

            ok = checkScoreFilters (score) && ok;
            ok = checkScoreDurationEditing() && ok;
            ok = checkScoreScrolling() && ok;
            std::cout << (ok ? "Score matrices and polyphony: exact times, chords, rests, dynamics, filters and timing edits"
                             : "FAIL score matrices, polyphony or timing edits") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--pitch-information-check"))
        {
            guerrero::Composition score;
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.duration = {1, 1};
            note.pitch = guerrero::QuarterTonePitch {80};
            note.chord = {{90}};
            score.events.push_back (note);
            note.id = 2;
            note.voiceId = 2;
            note.startTime = {1, 1};
            note.pitch = guerrero::QuarterTonePitch {88};
            note.chord = {{100}};
            score.secondLayer.push_back (note);

            ScoreView view;
            view.setSize (640, 380);
            view.setComposition (&score);
            bool ok = view.selectedPitchInformation().isEmpty();
            view.selectEventForTest (true, 0);
            view.selectEventForTest (false, 0, true);
            const auto report = view.selectedPitchInformation();
            ok = ok && report.contains ("Voice 1   Layer 1") && report.contains ("Voice 2   Layer 2")
                && report.contains ("A4   90 q.t.   440.00 Hz")
                && report.contains ("100 q.t.") && report.contains ("88 q.t.")
                && report.indexOf ("80 q.t.") < report.indexOf ("100 q.t.");
            const auto firstNote = view.eventBounds (0);
            const auto secondNote = view.eventBounds (0, true);
            const auto chordY = firstNote.getCentreY() + (secondNote.getCentreY() - firstNote.getCentreY()) * 10.0f / 8.0f;
            const juce::Point<float> chordTone {firstNote.getCentreX(), chordY};
            const auto pitchScreen = view.createComponentSnapshot (view.getLocalBounds());
            ok = ok && view.verticalStaffNotesAt ({0, 1}).size() == 2
                && view.verticalStaffNotesAt ({1, 1}).size() == 2;
            view.setCompletePitchInformation (false);
            const auto primaryOnly = view.createComponentSnapshot (view.getLocalBounds());
            const bool hiddenTones = view.selectedPitchInformation() == report
                && pitchScreen.getPixelAt ((int) chordTone.x, (int) chordTone.y)
                    != primaryOnly.getPixelAt ((int) chordTone.x, (int) chordTone.y)
                && view.verticalStaffNotesAt ({0, 1}) == std::vector<std::pair<int, bool>> {{80, false}}
                && view.verticalStaffNotesAt ({1, 1}) == std::vector<std::pair<int, bool>> {{88, false}};
            if (! hiddenTones)
                std::cout << "FAIL first-pitch display or complete selection report\n";
            ok = ok && hiddenTones;
            view.pointerDown (0, chordTone);
            view.pointerUp (0, chordTone);
            ok = ok && ! view.hasSelection();
            view.setCompletePitchInformation (true);
            view.pointerDown (0, chordTone);
            view.pointerUp (0, chordTone);
            ok = ok && view.selectedPitchInformation().contains ("90 q.t.");

            view.setPlotPointerForTest (chordTone);
            ok = ok && view.pointerPitchText().isEmpty();
            view.setShowPointerPitch (true);
            ok = ok && view.pointerPitchText() == "A4   90 q.t.   440.00 Hz   N: 70";
            view.setShowStaff (true);
            ok = ok && view.pointerPitchText().isEmpty();
            view.setShowStaff (false);
            view.setShowPitch (false);
            ok = ok && view.pointerPitchText().isEmpty();
            view.setShowPitch (true);
            view.setPlotPointerForTest ({300.0f, 375.0f});
            ok = ok && view.pointerPitchText().isEmpty();
            score.rhythmGrids = {{1, {{0, {4, 4, 4, 4}}}}, {2, {{0, {8, 8, 8, 8}}}}};
            score.events[0].pitch = guerrero::QuarterTonePitch {94};
            score.events[0].chord = {{106}, {126}};
            score.events[0].notationFlags = guerrero::MusicalEvent::kFlagPreferFlats;
            score.secondLayer[0].id = score.events[0].id;
            score.events[0].startTime = {1, 1};
            view.setComposition (&score);
            view.selectEventForTest (false, 0);
            const auto names = view.selectedPitchInformation();
            bool coordinates = view.eventReadoutForTest().contains ("B4 F5 Eb6  N: 72")
                && names.contains ("F5   106 q.t.") && names.contains ("N: 78")
                && names.contains ("Eb6   126 q.t.") && names.contains ("N: 88");
            view.selectEventForTest (true, 0, true);
            coordinates = coordinates && view.selectionRangeText() == "Y voices 1-2  X slots 5-9";
            score.secondLayer[0].startTime = {2, 1};
            view.setComposition (&score, true);
            coordinates = coordinates && view.selectionRangeText() == "Y voices 1-2  X slots 5-17";
            view.selectEventForTest (true, 0, true);
            coordinates = coordinates && view.selectionRangeText().isEmpty();
            if (! coordinates)
                std::cout << "FAIL Campos N or selection coordinates " << names << '\n';
            ok = ok && coordinates;
            std::cout << (ok ? "Pitch information: display toggle, pointer, chord selection and both score layers"
                             : "FAIL pointer or selected pitch information") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--screen-colour-check"))
        {
            guerrero::Composition score;
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.duration = {1, 1};
            note.pitch = guerrero::QuarterTonePitch {80};
            score.events.push_back (note);
            upic::GuerreroDocument document;
            document.setComposition (score);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&document);
            auto& view = lab->scoreViewForTest();
            view.setSize (640, 380);
            const auto render = [&] { return view.createComponentSnapshot (view.getLocalBounds()); };
            const auto original = render();
            const auto identity = document.identity();
            const auto undoCount = document.undoCount();
            const auto before = guerrero::saveComposition (document.composition());
            const auto gridPixel = [] (const juce::Image& image) { return image.getPixelAt (190, 39); };
            bool ok = lab->setScreenColourForTest (" #3452a0 ")
                && view.getPlotTint() && view.getPlotTint()->toDisplayString (false) == "3452A0";
            const auto tinted = render();
            ok = ok && gridPixel (tinted) != gridPixel (original)
                && tinted.getPixelAt (0, 0) == original.getPixelAt (0, 0)
                && ! lab->setScreenColourForTest ("#3452")
                && gridPixel (render()) == gridPixel (tinted)
                && lab->setScreenColourForTest ("") && ! view.getPlotTint()
                && gridPixel (render()) == gridPixel (original);
            const auto after = guerrero::saveComposition (document.composition());
            ok = ok && before.success && after.success && before.text == after.text
                && document.identity() == identity && document.undoCount() == undoCount;
            std::cout << (ok ? "Screen colour: grid tint, reset, invalid input and document isolation"
                             : "FAIL score screen colour") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--repeated-notes-check"))
        {
            using namespace guerrero;
            Composition score;
            score.tempoMap = {{{0, 1}, 120.0}};
            MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.pitch = QuarterTonePitch {80};
            note.duration = {1, 1};
            note.dynamics = 0.6;
            score.events.push_back (note);
            note.id = 2;
            note.startTime = {2, 1};
            score.events.push_back (note);
            note.id = 3;
            note.voiceId = 2;
            note.startTime = {4, 1};
            score.events.push_back (note);
            note.id = 20;
            score.secondLayer.push_back (note);

            upic::GuerreroDocument document;
            document.setComposition (score);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setSize (1280, 900);
            lab->setDocument (&document);
            const auto priorIdentity = document.identity();
            const auto priorUndo = document.undoCount();
            const auto* button = findLabButton (*lab, "Repeat notes...");
            bool ok = button != nullptr && ! button->getBounds().isEmpty()
                && ! lab->repeatSelectedNotesForTest (3)
                && lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (false, 2, true)
                && ! lab->repeatSelectedNotesForTest (3) && document.identity() == priorIdentity
                && lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (false, 1, true)
                && lab->repeatSelectedNotesForTest (3) && document.undoCount() == priorUndo + 1;
            const auto saved = saveComposition (document.composition());
            const auto loaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            const auto& output = loaded.composition;
            const auto schedule = upic::buildGuerreroSchedule (output, {48000.0});
            const auto projected = upic::projectCompositionEvents (output, 8.0);
            ok = ok && loaded.success && output.events.size() == 7 && output.secondLayer.size() == 1
                && output.secondLayer.front().id == 20 && output.events[0].id == 1 && output.events[3].id == 2
                && schedule.success && schedule.commands.size() == 16 && projected.success
                && projected.projectedNotes == 8 && projected.arcs.size() == 8
                && projected.arcs.back().documentBinding.sourceIsSecondLayer
                && projected.arcs.back().documentBinding.sourceEventId == 20;
            if (ok)
                for (int i = 0; i < 6; ++i)
                {
                    const auto& event = output.events[(size_t) i];
                    const RationalBeatTime beat (i < 3 ? i : i + 3, 3);
                    const auto samples = (std::uint64_t) (beat.toDouble() * 24000.0 + 0.5);
                    const auto& attack = schedule.commands[(size_t) (i * 2)];
                    const auto& release = schedule.commands[(size_t) (i * 2 + 1)];
                    const auto& arc = projected.arcs[(size_t) i];
                    ok = ok && event.startTime == beat && event.duration == RationalBeatTime (1, 3)
                        && event.pitch == QuarterTonePitch {80} && event.dynamics == 0.6
                        && attack.kind == upic::GuerreroCommandKind::NoteOn && attack.sample == samples
                        && release.kind == upic::GuerreroCommandKind::NoteOff && release.sample == samples + 8000
                        && arc.documentBinding.sourceEventId == event.id && arc.points.size() == 2
                        && std::abs (arc.points.front().t - beat.toDouble() * 0.5) < 1e-9
                        && std::abs (arc.points.back().t - (beat.toDouble() + 1.0 / 3.0) * 0.5) < 1e-9;
                }
            ok = ok && document.nextUndoLabel() == "Repeat notes (Material C)"
                && document.undo() && document.identity() == priorIdentity;
            bool patternOk = lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (false, 1, true)
                && ! lab->repeatSelectedNotesForTest ("1,0,2")
                && ! lab->repeatSelectedNotesForTest ("1,,2")
                && ! lab->repeatSelectedNotesForTest ("1,")
                && ! lab->repeatSelectedNotesForTest ("3,-2")
                && document.identity() == priorIdentity && document.undoCount() == priorUndo
                && lab->repeatSelectedNotesForTest ("3, 1, 2");
            const auto patternFile = saveComposition (document.composition());
            const auto patterned = loadComposition (patternFile.text);
            const auto& split = patterned.composition.events;
            patternOk = patternOk && patternFile.success && patterned.success && split.size() == 7
                && split[0].duration == RationalBeatTime (1, 2) && split[1].duration == RationalBeatTime (1, 6)
                && split[2].duration == RationalBeatTime (1, 3) && split[3].id == 2
                && split[4].startTime == RationalBeatTime (5, 2) && split[5].startTime == RationalBeatTime (8, 3)
                && split[5].startTime + split[5].duration == RationalBeatTime (3, 1)
                && split[6].id == 3 && patterned.composition.secondLayer.size() == 1
                && document.undoCount() == priorUndo + 1 && document.undo() && document.identity() == priorIdentity;
            if (! patternOk)
                std::cout << "FAIL weighted note split, invalid pattern refusal, persistence or undo\n";
            ok = ok && patternOk;
            std::cout << (ok ? "Material C: equal and weighted attacks, reload, schedule, UPIC arcs and undo"
                             : "FAIL Material C repeated notes")
                      << ' ' << saved.error << loaded.error << schedule.error << projected.error << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--chord-projection-check"))
        {
            using namespace guerrero;
            using upic::GuerreroCommandKind;
            Composition score;
            score.tempoMap = {{{0, 1}, 120.0}};
            MusicalEvent chord;
            chord.id = 7;
            chord.voiceId = 1;
            chord.pitch = QuarterTonePitch {80};
            chord.chord = {{88}, {94}};
            chord.duration = {1, 1};
            chord.dynamics = 0.6;
            chord.articulation = 1;
            chord.flags = 1;
            EnvelopeCurve generatingCurve;
            generatingCurve.id = 42;
            generatingCurve.knots = {{0.0, std::log2 (440.0), 0.2, 0},
                                     {1.0, std::log2 (440.0), 0.8, 0}};
            score.envelopes.push_back (generatingCurve);
            chord.sourceCurveId = generatingCurve.id;
            score.events.push_back (chord);
            auto layerNote = chord;
            layerNote.pitch = QuarterTonePitch {100};
            layerNote.chord.clear();
            layerNote.duration = {2, 1};
            layerNote.articulation = 0;
            layerNote.flags = 0;
            layerNote.sourceCurveId = kInvalidId;
            score.secondLayer.push_back (layerNote);

            const auto schedule = upic::buildGuerreroSchedule (score, {48000.0});
            const auto projected = upic::projectCompositionEvents (score, 8.0);
            bool ok = schedule.success && schedule.commands.size() == 8
                && projected.success && projected.arcs.size() == 4 && projected.projectedNotes == 4
                && projected.lossItems.size() == 3;
            const QuarterTonePitch pitches[] = {{80}, {88}, {94}, {100}};
            for (std::size_t tone = 0; ok && tone < 4; ++tone)
            {
                const auto& attack = schedule.commands[tone];
                const auto& release = schedule.commands[tone + 4];
                const auto& arc = projected.arcs[tone];
                const bool secondLayer = tone == 3;
                const double frequency = pitches[tone].toHz (440.0);
                ok = attack.kind == GuerreroCommandKind::NoteOn && attack.sample == 0
                    && attack.eventId == 7 && attack.secondLayer == secondLayer
                    && attack.frequencyHz == frequency
                    && release.kind == GuerreroCommandKind::NoteOff
                    && release.sample == (secondLayer ? 48000 : 24000)
                    && release.secondLayer == secondLayer && release.frequencyHz == frequency
                    && arc.documentBinding.sourceEventId == 7
                    && arc.documentBinding.sourceIsSecondLayer == secondLayer
                    && arc.points.size() == 2 && arc.points.front().freq == frequency
                    && arc.points.back().freq == frequency
                    && arc.points.back().t == (secondLayer ? 1.0 : 0.5);
            }

            const auto partial = upic::projectCompositionEvents (score, 8.0, std::nullopt, 2);
            const auto fullPage = upic::projectCompositionEvents (score, 8.0, std::nullopt, 0);
            upic::GuerreroScheduleOptions options;
            options.maxCommands = 5;
            const auto refused = upic::buildGuerreroSchedule (score, options);
            ok = ok && projected.lossItems[0].eventId == chord.id
                && ! projected.lossItems[0].secondLayer && projected.lossItems[0].kind == "articulation"
                && projected.lossItems[1].kind == "flags"
                && projected.lossItems[2].kind == "contour"
                && projected.lossItems[2].eventId == chord.id
                && partial.success && partial.capacitySkipped == 3 && partial.skipped == 3
                && partial.arcs.size() == 1 && partial.arcs.front().documentBinding.sourceIsSecondLayer
                && partial.lossItems.size() == 1 && partial.lossItems[0].kind == "capacity"
                && partial.lossItems[0].eventId == chord.id && ! partial.lossItems[0].secondLayer
                && ! fullPage.success && fullPage.arcs.empty() && fullPage.capacitySkipped == 4
                && fullPage.error.find ("4 tone(s)") != std::string::npos
                && ! refused.success && refused.commands.empty()
                && refused.error.find ("event 7") != std::string::npos;
            std::cout << (ok ? "Chord projection: per-tone playback and arcs, source layers and capacity losses"
                             : "FAIL chord projection or playback schedule")
                      << ' ' << schedule.error << ' ' << projected.error << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--rhythm-grid-check"))
        {
            using namespace guerrero;
            Composition pointerScore;
            pointerScore.firstMeasureNumber = 12;
            pointerScore.meters = {{0, 4, 4}, {1, 3, 8}};
            pointerScore.rhythmGrids = {{1, {{0, {6, 5, 6, 5}}, {1, {4, 7, 32}}}},
                                       {2, {{0, {4, 4, 4, 4}}, {1, {4, 4, 4}}}}};
            auto pointerView = std::make_unique<ScoreView>();
            auto& mesh = *pointerView;
            mesh.setSize (1116, 380);
            mesh.setComposition (&pointerScore); // Two planned bars span 5.5 beats.
            mesh.setPlotPointerForTest ({48.0f, 85.0f});
            bool pointerOk = mesh.pointerTupletTextForTest().isEmpty();
            mesh.setShowTupletMesh (true);
            pointerOk = pointerOk && mesh.pointerTupletTextForTest()
                == "Voice 1  Measure 12  Beat 1  Tuplet 6  Position 2";
            mesh.setPlotPointerForTest ({932.0f, 85.0f});
            pointerOk = pointerOk && mesh.pointerTupletTextForTest()
                == "Voice 1  Measure 13  Beat 2  Tuplet 7  Position 2";
            mesh.setVoiceFilter (2);
            pointerOk = pointerOk && mesh.pointerTupletTextForTest()
                == "Voice 2  Measure 13  Beat 2  Tuplet 4  Position 1";
            mesh.setShowTupletMesh (false);
            mesh.setShowTuplets (true);
            pointerOk = pointerOk && mesh.pointerTupletTextForTest()
                == "Voice 2  Measure 13  Beat 2  Tuplet 4  Position 1";
            mesh.setPlotPointerForTest ({932.0f, 375.0f});
            pointerOk = pointerOk && mesh.pointerTupletTextForTest().isEmpty();
            if (! pointerOk)
                std::cout << "FAIL pointer tuplet readout or active voice grid\n";

            auto fixture = makeRealisedScoreFixture();
            if (! fixture)
            {
                setApplicationReturnValue (1);
                quit();
                return;
            }
            fixture->firstMeasureNumber = 12;
            fixture->meters = {{0, 4, 4}, {1, 3, 8}, {2, 4, 4}};
            DurationSequence duration;
            duration.durations = {{1}, {1}, {1}, {1}};
            fixture->events.erase (std::remove_if (fixture->events.begin(), fixture->events.end(),
                [] (const auto& event) { return event.voiceId == 1; }), fixture->events.end());
            const auto realised = realizeThreadToEvents (*fixture, fixture->threads.front().id, {1, {{0, {5, 4, 4, 4}}}},
                duration, {firstRealisedSequence, {220.0, 60}, {0, 127, InstrumentRangePolicy::Reject}});
            fixture->events.insert (fixture->events.begin(), realised.events.begin(), realised.events.end());

            upic::GuerreroDocument document;
            document.setComposition (*fixture);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setSize (1280, 900);
            lab->setDocument (&document);
            auto& view = lab->scoreViewForTest();
            const auto identity = document.identity();
            const auto undo = document.undoCount();
            const auto eventHash = hashEventList (document.composition().events);
            const auto* button = findLabButton (*lab, "Rhythm grid...");
            bool ok = pointerOk && realised.success && fixture->validate() && button != nullptr && ! button->getBounds().isEmpty()
                && view.subdivisionsForMeasure (1, 0) == std::vector<std::uint32_t> {5, 4, 4, 4}
                && ! lab->setRhythmGridForTest (1, 13, "4 5")
                && ! lab->setRhythmGridForTest (1, 13, "4 3 6")
                && ! lab->setRhythmGridForTest (1, 13, "4 33 6")
                && ! lab->setRhythmGridForTest (1, 11, "4 5 6")
                && document.identity() == identity && document.undoCount() == undo
                && lab->setRhythmGridForTest (1, 13, "4, 7, 32")
                && document.undoCount() == undo + 1
                && lab->setRhythmGridForTest (1, 13, "4 7 32") && document.undoCount() == undo + 1;
            const auto address = view.positionForSlot (1, 22);
            ok = ok && address && address->measure == 1 && address->beat == 1
                && address->start == RationalBeatTime (9, 2) && address->duration == RationalBeatTime (1, 14)
                && view.subdivisionsForMeasure (1, 0) == std::vector<std::uint32_t> {5, 4, 4, 4}
                && view.subdivisionsForMeasure (2, 1) == std::vector<std::uint32_t> {4, 4, 4}
                && hashEventList (document.composition().events) == eventHash
                && document.composition().events.front().rhythmicProvenance.has_value();
            const auto editedIdentity = document.identity();
            const auto saved = saveComposition (document.composition());
            const auto loaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            ok = ok && loaded.success && document.undo() && document.identity() == identity
                && document.redo() && document.identity() == editedIdentity;
            if (loaded.success)
            {
                document.setComposition (loaded.composition);
                lab->refreshFromDocument();
                ok = ok && document.identity() == editedIdentity
                    && view.subdivisionsForMeasure (1, 1) == std::vector<std::uint32_t> {4, 7, 32};
            }
            const auto beforeFill = document.identity();
            const auto beforeFillUndo = document.undoCount();
            ok = ok && ! lab->fillRhythmGridForTest ("1, 2", 12, 14)
                && ! lab->fillRhythmGridForTest ("1, 1", 14, 14)
                && ! lab->fillRhythmGridForTest ("1, 2", 15, 14)
                && document.identity() == beforeFill && document.undoCount() == beforeFillUndo
                && lab->fillRhythmGridForTest ("1, 2, 3, 4", 14, 37)
                && document.undoCount() == beforeFillUndo + 1
                && lab->fillRhythmGridForTest ("1, 2, 3, 4", 14, 37)
                && document.undoCount() == beforeFillUndo + 1
                && view.subdivisionsForMeasure (1, 1) == std::vector<std::uint32_t> {4, 7, 32}
                && view.subdivisionsForMeasure (5, 2) == std::vector<std::uint32_t> {4, 4, 4, 4}
                && hashEventList (document.composition().events) == eventHash;

            std::set<std::vector<std::uint32_t>> orders;
            for (std::uint32_t measure = 2; measure < 26; ++measure)
            {
                std::array<std::set<std::uint32_t>, 4> beatCounts;
                for (VoiceId voice = 1; voice <= 4; ++voice)
                {
                    auto row = view.subdivisionsForMeasure (voice, measure);
                    if (row.size() != beatCounts.size())
                    {
                        ok = false;
                        continue;
                    }
                    if (voice == 1)
                        orders.insert (row);
                    for (size_t beat = 0; beat < row.size(); ++beat)
                        beatCounts[beat].insert (row[beat]);
                    std::sort (row.begin(), row.end());
                    ok = ok && row == std::vector<std::uint32_t> {4, 5, 6, 7};
                }
                ok = ok && std::all_of (beatCounts.begin(), beatCounts.end(),
                    [] (const auto& counts) { return counts.size() == 4; });
            }
            const auto filledIdentity = document.identity();
            const auto filled = saveComposition (document.composition());
            const auto reopened = filled.success ? loadComposition (filled.text) : CompositionLoadResult {};
            ok = ok && orders.size() == 24 && reopened.success
                && document.undo() && document.identity() == beforeFill
                && document.redo() && document.identity() == filledIdentity;
            if (reopened.success)
            {
                document.setComposition (reopened.composition);
                lab->refreshFromDocument();
                ok = ok && document.identity() == filledIdentity;
            }
            const auto sourceA = view.subdivisionsForMeasure (1, 2);
            const auto sourceB = view.subdivisionsForMeasure (2, 3);
            const auto beforeCopy = document.undoCount();
            ok = ok && ! lab->pasteGridForTest ("1", 14)
                && lab->copyGridForTest ("1,2", 14, 15)
                && ! lab->copyGridForTest ("1,1", 14, 15)
                && ! lab->pasteGridForTest ("1", 14)
                && ! lab->pasteGridForTest ("2,1", 12)
                && ! lab->pasteGridForTest ("2,1", 10011)
                && document.identity() == filledIdentity && document.undoCount() == beforeCopy
                && lab->pasteGridForTest ("2,1", 15)
                && view.subdivisionsForMeasure (2, 3) == sourceA
                && view.subdivisionsForMeasure (1, 4) == sourceB
                && hashEventList (document.composition().events) == eventHash
                && lab->pasteGridForTest ("2,1", 15) && document.undoCount() == beforeCopy + 1
                && document.undo() && document.identity() == filledIdentity;
            lab->refreshFromDocument();
            ok = ok && lab->copyGridForTest ("1", 12, 13) && lab->pasteGridForTest ("5", 12)
                && view.subdivisionsForMeasure (5, 1) == std::vector<std::uint32_t> {4, 7, 32}
                && document.undo() && document.identity() == filledIdentity;
            lab->refreshFromDocument();
            auto meshFixture = document.composition();
            MusicalEvent meshNote = realised.events.front();
            meshNote.id = 900001;
            meshNote.startTime = RationalBeatTime (178, 43);
            meshNote.duration = RationalBeatTime (21, 86);
            meshNote.rhythmicProvenance.reset();
            meshFixture.secondLayer.push_back (meshNote);
            document.setComposition (meshFixture);
            lab->refreshFromDocument();
            const auto beforeMesh = document.identity();
            const auto meshUndo = document.undoCount();
            const auto secondIndex = static_cast<int> (meshFixture.secondLayer.size() - 1);
            const auto selectedForMesh = lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (true, secondIndex, true);
            const juce::TemporaryFile meshTiming (".csv");
            const auto timingMatches = [&] (RationalBeatTime onset)
            {
                if (! view.saveEventTimingCsv (meshTiming.getFile()))
                    return false;
                const auto rows = juce::StringArray::fromLines (meshTiming.getFile().loadFileAsString());
                for (const auto& row : rows)
                    if (row.startsWith ("2,900001,"))
                    {
                        const auto fields = juce::StringArray::fromTokens (row, ",", {});
                        return fields.size() == 11 && fields[4].getLargeIntValue() == onset.numerator
                            && fields[5].getLargeIntValue() == onset.denominator
                            && fields[8].getLargeIntValue() == std::llround (guerrero::secondsAtBeat (
                                document.composition(), onset.toDouble()) * 1.0e6);
                    }
                return false;
            };
            const auto previewShown = selectedForMesh && lab->toggleTupletMeshPreviewForTest()
                && timingMatches ({9, 2})
                && view.scoreMatrix().count (RationalBeatTime (9, 2)) == 1
                && view.selectedEvents().size() == 2 && document.identity() == beforeMesh
                && document.undoCount() == meshUndo;
            bool auditionedMesh = false, auditionPlaying = false;
            lab->setStandalonePlayback (false);
            lab->onAuditionRequested = [&] (const Composition& audition, OfflineRenderTimbre, bool)
            {
                auditionedMesh = audition.events.front().duration == RationalBeatTime (17, 100)
                    && audition.secondLayer.back().startTime == RationalBeatTime (9, 2);
                auditionPlaying = true;
                return juce::String();
            };
            lab->onPlaybackState = [&]
            {
                CompositionLabComponent::PlaybackStatus playback;
                playback.playing = auditionPlaying;
                return playback;
            };
            lab->onStopRequested = [&] { auditionPlaying = false; };
            lab->togglePlayback();
            const auto previewHidden = lab->toggleTupletMeshPreviewForTest() && ! auditionPlaying
                && timingMatches (meshNote.startTime)
                && view.scoreMatrix().count (meshNote.startTime) == 1
                && document.identity() == beforeMesh && document.undoCount() == meshUndo;
            const auto previewClosedOnSelection = lab->toggleTupletMeshPreviewForTest()
                && lab->selectEventInScoreForTest (false, 0)
                && view.scoreMatrix().count (meshNote.startTime) == 1
                && lab->selectEventInScoreForTest (true, secondIndex, true);
            const auto workingMesh = lab->toggleWorkingTupletMeshForTest()
                && view.scoreMatrix().count (RationalBeatTime (9, 2)) == 1
                && lab->selectEventInScoreForTest (false, 0)
                && view.scoreMatrix().count (RationalBeatTime (9, 2)) == 1
                && ! lab->applySelectedTupletMeshForTest();
            lab->refreshFromDocument();
            const auto auditionedSelection = auditionedMesh;
            auditionedMesh = false;
            lab->togglePlayback();
            const auto workingMeshRestored = workingMesh && auditionedMesh && timingMatches ({9, 2})
                && view.scoreMatrix().count (RationalBeatTime (9, 2)) == 1
                && lab->toggleWorkingTupletMeshForTest() && ! auditionPlaying
                && view.scoreMatrix().count (meshNote.startTime) == 1
                && document.identity() == beforeMesh && document.undoCount() == meshUndo
                && lab->selectEventInScoreForTest (true, secondIndex, true);
            const auto meshApplied = lab->toggleTupletMeshPreviewForTest() && lab->applySelectedTupletMeshForTest()
                && document.undoCount() == meshUndo + 1
                && document.composition().events.front().duration == RationalBeatTime (17, 100)
                && ! document.composition().events[1].rhythmicProvenance
                && document.composition().events[1].startTime == meshFixture.events[1].startTime
                && document.composition().secondLayer.back().startTime == RationalBeatTime (9, 2)
                && document.composition().secondLayer.back().duration == RationalBeatTime (1, 2)
                && document.undo() && document.identity() == beforeMesh;
            lab->onAuditionRequested = {};
            lab->onStopRequested = {};
            lab->onPlaybackState = {};
            lab->refreshFromDocument();
            const auto mappedStart = RationalBeatTime (9, 2);
            const auto uniformStart = RationalBeatTime (178, 43);
            const bool editedUnderMesh = lab->toggleWorkingTupletMeshForTest()
                && lab->selectEventInScoreForTest (false, 0)
                && lab->copyScoreSelectionForTest()
                && lab->insertAtSlotForTest (1, 22, 1, 90)
                && lab->pasteScoreAtSlotForTest (1, 22, 92);
            const auto mappedMatrix = view.scoreMatrix();
            const auto row = mappedMatrix.find (mappedStart);
            bool editsRoundTrip = editedUnderMesh && row != mappedMatrix.end();
            if (editsRoundTrip)
            {
                const auto cell = row->second.find ({1, false});
                editsRoundTrip = cell != row->second.end()
                    && cell->second.pitches == std::vector<int> {90, 92}
                    && std::find (cell->second.durations.begin(), cell->second.durations.end(),
                                  RationalBeatTime (17, 100)) != cell->second.durations.end();
            }
            editsRoundTrip = editsRoundTrip && std::count_if (document.composition().events.begin(),
                document.composition().events.end(), [&] (const auto& event)
                {
                    return event.voiceId == 1 && event.startTime == uniformStart;
                }) == 2 && lab->toggleWorkingTupletMeshForTest()
                && document.undo() && document.undo() && document.identity() == beforeMesh;
            lab->refreshFromDocument();
            auto& station = lab->stationPanelForTest();
            bool stationMesh = lab->toggleWorkingTupletMeshForTest()
                && lab->insertAtSlotForTest (1, 22, 1, 90)
                && station.setSelectionListsForTest ({"1"}, {})
                && station.setSelectionRangeForTest (4.49, 4.51)
                && station.setToggleForTest ("compress", false)
                && station.importSelectionForTest();
            station.flushPreviewForTest();
            const auto* stationPreview = station.previewEvents();
            stationMesh = stationMesh && stationPreview != nullptr && stationPreview->size() == 1
                && stationPreview->front().startTime == mappedStart;
            if (stationMesh)
            {
                const auto projectedDuration = stationPreview->front().duration;
                const auto beforeSend = document.undoCount();
                station.sendToDocumentForTest();
                const auto matrix = view.scoreMatrix();
                const auto found = matrix.find (mappedStart);
                stationMesh = document.undoCount() == beforeSend + 1
                    && document.composition().events.back().startTime == uniformStart
                    && found != matrix.end();
                if (stationMesh)
                {
                    const auto voice = found->second.find ({1, false});
                    stationMesh = voice != found->second.end()
                        && std::find (voice->second.durations.begin(), voice->second.durations.end(), projectedDuration)
                            != voice->second.durations.end();
                }
            }
            stationMesh = stationMesh && lab->toggleWorkingTupletMeshForTest()
                && document.undo() && document.undo() && document.identity() == beforeMesh;
            if (! stationMesh)
                std::cout << "FAIL working tuplet mesh Station import, direct send or undo: "
                          << station.statusTextForTest() << '\n';
            lab->refreshFromDocument();
            lab->selectGenerator ("l-system");
            auto& generator = lab->generatorPanelForTest();
            bool generatedMesh = lab->toggleWorkingTupletMeshForTest()
                && generator.setParameterList ("rules", {})
                && generator.setParameterText ("axiom", "F")
                && generator.setParameterNumber ("startBeat", 4.5)
                && generator.setParameterNumber ("durationBeats", 0.5);
            const auto* meshGeneratorPreview = generator.previewEvents();
            generatedMesh = generatedMesh && meshGeneratorPreview != nullptr && meshGeneratorPreview->size() == 1
                && meshGeneratorPreview->front().startTime == mappedStart
                && meshGeneratorPreview->front().duration == RationalBeatTime (1, 2);
            if (generatedMesh)
            {
                generator.sendToDocumentForTest();
                const auto& score = document.composition();
                const auto savedMesh = saveComposition (score);
                const auto restoredMesh = savedMesh.success ? loadComposition (savedMesh.text) : CompositionLoadResult {};
                const auto registry = guerrero::generator::GeneratorRegistry::builtins();
                generatedMesh = score.generatorPassages.size() == 1 && restoredMesh.success
                    && restoredMesh.composition.generatorPassages.size() == 1
                    && score.events.back().startTime == uniformStart
                    && score.generatorPassages.front().timingPlacements.size() == 1;
                if (generatedMesh)
                {
                    upic::GuerreroDocument restoredDocument;
                    restoredDocument.setComposition (restoredMesh.composition);
                    const auto restoredIdentity = restoredDocument.identity();
                    auto changedPlacement = restoredMesh.composition;
                    changedPlacement.generatorPassages.front().timingPlacements.front().duration = RationalBeatTime (1);
                    restoredDocument.setComposition (std::move (changedPlacement));
                    const auto replay = guerrero::generator::replayPassage (registry, restoredMesh.composition.generatorPassages.front());
                    generatedMesh = restoredIdentity == document.identity() && restoredDocument.identity() != restoredIdentity
                        && replay.success && replay.material.events.size() == 1
                        && replay.material.events.front().startTime == score.events.back().startTime
                        && replay.material.events.front().duration == score.events.back().duration
                        && generator.replayPassageForTest (0);
                    const auto* mappedReplay = generator.previewEvents();
                    generatedMesh = generatedMesh && mappedReplay != nullptr && mappedReplay->size() == 1
                        && mappedReplay->front().startTime == mappedStart
                        && mappedReplay->front().duration == RationalBeatTime (1, 2);
                }
            }
            generatedMesh = generatedMesh && lab->toggleWorkingTupletMeshForTest()
                && generator.previewEvents() != nullptr && generator.previewEvents()->size() == 1
                && generator.previewEvents()->front().startTime == uniformStart
                && lab->toggleWorkingTupletMeshForTest()
                && generator.previewEvents() != nullptr && generator.previewEvents()->size() == 1
                && generator.previewEvents()->front().startTime == mappedStart
                && generator.previewEvents()->front().duration == RationalBeatTime (1, 2)
                && lab->toggleWorkingTupletMeshForTest() && document.undo() && document.identity() == beforeMesh;
            if (! generatedMesh)
                std::cout << "FAIL working tuplet mesh generator send, saved recipe or replay: "
                          << generator.statusTextForTest() << '\n';
            if (! meshApplied)
                std::cout << "FAIL apply tuplet mesh: two layers, exact durations, or undo\n";
            if (! previewShown || ! auditionedSelection || ! previewHidden || ! previewClosedOnSelection)
                std::cout << "FAIL temporary tuplet mesh preview or playback\n";
            if (! workingMeshRestored)
                std::cout << "FAIL working tuplet mesh across selection, refresh or playback\n";
            if (! editsRoundTrip)
                std::cout << "FAIL working tuplet mesh copy, paste, insert or undo timing\n";
            ok = ok && meshApplied && previewShown && auditionedSelection && previewHidden
                && previewClosedOnSelection && workingMeshRestored && editsRoundTrip && stationMesh && generatedMesh;
            std::cout << (ok ? "Rhythm grid: manual editing, mesh application, 24 permutations, voice isolation, changing meter, validation, reload and history"
                             : "FAIL rhythm grid edit") << ' ' << realised.error << saved.error << loaded.error << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--section-navigation-check"))
        {
            using namespace guerrero;
            auto fixture = makeRealisedScoreFixture();
            if (fixture)
            {
                fixture->masses = {{5, {fixture->threads.front().id}, {0, 1}, {2, 1}}};
                fixture->sections = {{91, "Coda", {30, 1}, {2, 1}, {5}},
                                     {12, "Opening", {0, 1}, {6, 1}, {5}},
                                     {77, "Interlude", {19, 2}, {7, 2}, {5}}};
            }
            const auto saved = fixture ? saveComposition (*fixture) : CompositionSaveResult {};
            const auto loaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            upic::GuerreroDocument document;
            document.setComposition (loaded.composition);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setSize (1280, 900);
            lab->setDocument (&document);
            auto& view = lab->scoreViewForTest();
            view.zoomPitch (0.5);
            const auto identity = document.identity();
            const auto undo = document.undoCount();
            const auto contains = [&view] (double first, double last)
            {
                constexpr double tolerance = 1.0e-9;
                const double left = view.timeOffset() * 32.0;
                const double right = left + 32.0 / view.timeZoom();
                return left <= first + tolerance && right + tolerance >= last;
            };
            const auto* button = findLabButton (*lab, "Go to section...");
            bool ok = loaded.success && button != nullptr && ! button->getBounds().isEmpty()
                && lab->jumpToSectionForTest (77) && contains (9.5, 13.0) && view.timeOffset() > 0.0
                && lab->statusTextForTest().contains ("Interlude") && view.pitchZoom() == 2.0
                && lab->jumpToSectionForTest (12) && contains (0.0, 6.0) && view.timeOffset() == 0.0
                && lab->jumpToSectionForTest (91) && contains (30.0, 32.0) && view.timeZoom() > 1.0;
            const auto offset = view.timeOffset();
            ok = ok && ! lab->jumpToSectionForTest (999) && view.timeOffset() == offset
                && document.identity() == identity && document.undoCount() == undo && ! view.editPosition();
            auto& panel = lab->generatorPanelForTest();
            panel.selectGenerator ("l-system");
            bool planOk = panel.setParameterText ("axiom", "E[+G]E")
                && panel.setParameterNumber ("iterations", 0)
                && panel.setParameterNumber ("startBeat", 2)
                && panel.setParameterNumber ("durationBeats", 5)
                && panel.setParameterList ("lsystemSymbolDurations", {"E,1", "G,1"})
                && panel.setParameterList ("lsystemSectionSplits", {"0,2"});
            const auto priorSender = panel.makeSectionSender();
            auto* work = findLabButton (panel, "Work L-system...");
            planOk = planOk && work != nullptr;
            if (planOk)
                work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& content = *dialog->getContentComponent();
                auto* send = findLabButton (content, "Add sections");
                juce::ComboBox* mode = nullptr;
                juce::ComboBox* mass = nullptr;
                for (auto* child : content.getChildren())
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                    {
                        if (box->getTitle() == "L-system work view") mode = box;
                        if (box->getTitle() == "Section sound mass") mass = box;
                    }
                planOk = planOk && mode && mass && send && mass->getNumItems() == 1;
                if (planOk)
                {
                    mode->setSelectedId (6, juce::sendNotificationSync);
                    planOk &= send->isVisible() && ! send->isEnabled();
                    mass->setSelectedId (1, juce::sendNotificationSync);
                    planOk &= send->isEnabled();
                    send->onClick();
                }
                else
                    dialog->exitModalState (0);
            }
            else
                planOk = false;
            planOk = planOk && priorSender && priorSender (5, {}).contains ("score changed");
            const auto planned = saveComposition (document.composition());
            const auto reopened = loadComposition (planned.text);
            planOk = planOk && planned.success && reopened.success && reopened.composition.sections.size() == 8
                && reopened.composition.sections[3].massIds == std::vector<MassId> {5}
                && reopened.composition.sections[4].startTime == RationalBeatTime (11, 3)
                && reopened.composition.sections[5].duration == RationalBeatTime (5, 9)
                && reopened.composition.sections[7].duration == RationalBeatTime (5, 3)
                && document.undoCount() == undo + 1 && lab->jumpToSectionForTest (reopened.composition.sections[4].id);
            lab->undoDocument();
            planOk = planOk && document.identity() == identity;
            if (! planOk)
                std::cout << "FAIL L-system section transfer, timing, navigation or undo " << planned.error << '\n';
            ok &= planOk;
            std::cout << (ok ? "Section navigation: saved sections, fractional beats, view bounds and history"
                             : "FAIL section navigation") << ' ' << saved.error << loaded.error << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--first-measure-check"))
        {
            guerrero::Composition score;
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.startTime = {1, 1};
            note.duration = {4, 1};
            note.pitch = guerrero::QuarterTonePitch {80};
            score.events.push_back (note);
            upic::GuerreroDocument document;
            document.setComposition (score);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&document);
            auto& view = lab->scoreViewForTest();
            view.setSize (600, 300);
            view.setShowDynamics (false);
            const auto beforeImage = view.createComponentSnapshot (view.getLocalBounds());
            const auto beforeSlot = view.positionForSlot (1, 1);
            const auto priorIdentity = document.identity();
            const auto priorUndo = document.undoCount();
            bool ok = lab->setFirstMeasureForTest ("32") && document.identity() != priorIdentity
                && ! lab->setFirstMeasureForTest ("0") && ! lab->setFirstMeasureForTest ("12.5")
                && lab->setFirstMeasureForTest ("32") && document.undoCount() == priorUndo + 1;
            const auto afterImage = view.createComponentSnapshot (view.getLocalBounds());
            bool painted = false;
            for (int y = 8; y < 28; ++y)
                for (int x = 8; x < 74; ++x)
                    painted = painted || beforeImage.getPixelAt (x, y) != afterImage.getPixelAt (x, y);
            const auto slot = view.positionForSlot (1, 1);
            const auto saved = guerrero::saveComposition (document.composition());
            const auto loaded = guerrero::loadComposition (saved.text);
            const auto xml = guerrero::exportCompositionMusicXml (document.composition());
            const auto legacy = guerrero::loadComposition (guerrero::saveComposition (score).text);
            ok = ok && painted && beforeSlot && slot && beforeSlot->start == slot->start
                && beforeSlot->duration == slot->duration && lab->jumpToSlotForTest (1, 1)
                && lab->statusTextForTest().contains ("measure 32")
                && saved.success && loaded.success && loaded.composition.firstMeasureNumber == 32
                && legacy.success && legacy.composition.firstMeasureNumber == 1
                && xml.success && xml.text.find ("<measure number=\"32\">") != std::string::npos
                && xml.text.find ("<measure number=\"33\">") != std::string::npos
                && document.undo() && document.identity() == priorIdentity
                && document.redo() && document.composition().firstMeasureNumber == 32;

            auto meterScore = score;
            meterScore.events.front().duration = {7, 1};
            auto meterView = std::make_unique<ScoreView>();
            meterView->setSize (600, 300);
            meterView->setShowDynamics (false);
            meterView->setComposition (&meterScore);
            // Bar two begins at beat four in both renders.
            const juce::Rectangle<int> secondBarLabel (302, 8, 70, 18);
            const auto regularMeter = meterView->createComponentSnapshot (secondBarLabel);
            meterScore.meters = {{1, 5, 8}};
            meterView->setComposition (&meterScore);
            const auto changedMeter = meterView->createComponentSnapshot (secondBarLabel);
            bool meterPainted = false;
            for (int y = 0; y < secondBarLabel.getHeight() && ! meterPainted; ++y)
                for (int x = 0; x < secondBarLabel.getWidth() && ! meterPainted; ++x)
                    meterPainted = regularMeter.getPixelAt (x, y) != changedMeter.getPixelAt (x, y);
            if (! meterPainted)
                std::cout << "FAIL second bar meter paint\n";
            meterView->setMeasureBarBelowScore (true);
            const auto barX = meterView->eventBounds (0).getX();
            const juce::Rectangle<int> belowSecondBar (302, 226, 70, 28);
            const auto lowerChanged = meterView->createComponentSnapshot (belowSecondBar);
            meterScore.meters.clear();
            meterView->setComposition (&meterScore, true);
            const auto lowerRegular = meterView->createComponentSnapshot (belowSecondBar);
            meterView->setShowMeasures (false);
            const auto lowerHidden = meterView->createComponentSnapshot (belowSecondBar);
            bool lowerMeterPainted = false, lowerRulerHidden = false;
            for (int y = 0; y < belowSecondBar.getHeight(); ++y)
                for (int x = 0; x < belowSecondBar.getWidth(); ++x)
                {
                    lowerMeterPainted |= lowerChanged.getPixelAt (x, y) != lowerRegular.getPixelAt (x, y);
                    lowerRulerHidden |= lowerRegular.getPixelAt (x, y) != lowerHidden.getPixelAt (x, y);
                }
            meterView->setShowMeasures (true);
            const bool stableTimeAxis = meterView->eventBounds (0).getX() == barX;
            if (! lowerMeterPainted || ! lowerRulerHidden || ! stableTimeAxis)
                std::cout << "FAIL lower measure ruler, time signature or horizontal alignment\n";
            ok = ok && lowerMeterPainted && lowerRulerHidden && stableTimeAxis;
            ok = ok && meterPainted;
            const auto priorTempoIdentity = document.identity();
            const auto priorTempoUndo = document.undoCount();
            const auto& tempos = document.composition().tempoMap;
            bool tempoOk = checkEventTimingCsv() && lab->setTempoMapForTest ("7/2, 96.125\n0, 120\n2, 110")
                && tempos.size() == 3 && tempos[0].beatPosition == guerrero::RationalBeatTime (0, 1)
                && tempos[1].beatPosition == guerrero::RationalBeatTime (2, 1)
                && tempos[2].beatPosition == guerrero::RationalBeatTime (7, 2) && tempos[2].bpm == 96.125
                && document.undoCount() == priorTempoUndo + 1;
            const auto tempoIdentity = document.identity();
            tempoOk = tempoOk && ! lab->setTempoMapForTest ("0, 120\n7/0, 80")
                && ! lab->setTempoMapForTest ("0, 0") && ! lab->setTempoMapForTest ("0, 80xyz")
                && document.identity() == tempoIdentity
                && lab->setTempoMapForTest ("0, 120\n2, 110\n7/2, 96.125")
                && document.undoCount() == priorTempoUndo + 1;
            const auto tempoFile = guerrero::saveComposition (document.composition());
            const auto reopenedTempo = guerrero::loadComposition (tempoFile.text);
            const auto tempoXml = guerrero::exportCompositionMusicXml (document.composition());
            tempoOk = tempoOk && reopenedTempo.success && reopenedTempo.composition.tempoMap.size() == 3
                && reopenedTempo.composition.tempoMap.back().beatPosition == guerrero::RationalBeatTime (7, 2)
                && tempoXml.success && tempoXml.text.find ("<per-minute>96.125</per-minute>") != std::string::npos
                && document.undo() && document.identity() == priorTempoIdentity
                && document.redo() && document.identity() == tempoIdentity
                && lab->setTempoMapForTest ({}) && tempos.empty()
                && document.undo() && document.identity() == tempoIdentity;
            const juce::TemporaryFile tempoCsv (".csv");
            const auto csv = tempoCsv.getFile();
            tempoOk = tempoOk && lab->saveTempoFileForTest (csv)
                && csv.loadFileAsString().replace ("\r\n", "\n") == "beat,bpm\n0, 120\n2, 110\n7/2, 96.125";
            upic::GuerreroDocument tempoDestination;
            tempoDestination.setComposition (score);
            lab->setDocument (&tempoDestination);
            const auto emptyTempoIdentity = tempoDestination.identity();
            const auto emptyTempoUndo = tempoDestination.undoCount();
            tempoOk = tempoOk && lab->loadTempoFileForTest (csv) && tempoDestination.undoCount() == emptyTempoUndo + 1
                && tempoDestination.composition().tempoMap.size() == 3
                && tempoDestination.composition().tempoMap.back().beatPosition == guerrero::RationalBeatTime (7, 2)
                && tempoDestination.composition().tempoMap.back().bpm == 96.125;
            const auto loadedTempoIdentity = tempoDestination.identity();
            tempoOk = tempoOk && csv.replaceWithText ("beat,bpm\n0,120\n2/0,80")
                && ! lab->loadTempoFileForTest (csv) && csv.replaceWithText ("0,120")
                && ! lab->loadTempoFileForTest (csv) && tempoDestination.identity() == loadedTempoIdentity
                && tempoDestination.undo() && tempoDestination.identity() == emptyTempoIdentity;
            std::cout << (ok ? "First measure: score ruler, slot, MusicXML, persistence and history"
                             : "FAIL first measure numbering") << '\n';
            std::cout << (tempoOk ? "Tempo map: exact beats, CSV sharing, validation, MusicXML and history"
                                  : "FAIL tempo map editing") << '\n';
            setApplicationReturnValue (ok && tempoOk ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--staff-guide-check"))
        {
            using guerrero::RationalBeatTime;
            using guerrero::QuarterTonePitch;
            guerrero::Composition score;
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.pitch = QuarterTonePitch {56};
            note.chord = {QuarterTonePitch {73}};
            note.duration = RationalBeatTime (2, 1);
            note.articulation = 2;
            note.notationFlags = guerrero::MusicalEvent::kFlagPreferFlats;
            score.events.push_back (note);
            note.id = 2;
            note.voiceId = 2;
            note.pitch = QuarterTonePitch {64};
            note.chord.clear();
            note.startTime = RationalBeatTime (1, 3);
            note.articulation = 0;
            note.flags = 1;
            note.notationFlags = 0;
            score.events.push_back (note);
            note.id = 3;
            note.pitch = QuarterTonePitch {82};
            note.duration = RationalBeatTime (0, 1);
            note.articulation = 2;
            note.flags = 0;
            note.notationFlags = guerrero::MusicalEvent::kFlagGraceNote;
            score.events.push_back (note);
            note.id = 4;
            note.pitch = QuarterTonePitch {92};
            note.duration = RationalBeatTime (1, 1);
            note.notationFlags = 0;
            score.secondLayer.push_back (note);

            ScoreView view;
            view.setSize (640, 380);
            view.setComposition (&score);
            using Pitches = std::vector<std::pair<int, bool>>;
            const auto time = RationalBeatTime (1, 3);
            bool ok = view.verticalStaffNotesAt (time) ==
                      Pitches {{56, true}, {64, false}, {73, true}, {82, false}, {92, false}};
            const auto render = [&] { return view.createComponentSnapshot (view.getLocalBounds()); };
            const auto differs = [&] (const juce::Image& a, const juce::Image& b,
                                    juce::Rectangle<float> event)
            {
                const auto area = event.toNearestInt().expanded (0, 7).getIntersection (a.getBounds());
                for (int y = area.getY(); y < area.getBottom(); ++y)
                    for (int x = area.getX(); x < area.getRight(); ++x)
                        if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                            return true;
                return false;
            };
            const auto bothMarks = render();
            view.setShowArticulations (false);
            const auto techniquesOnly = render();
            view.setShowArticulations (true);
            view.setShowTechniques (false);
            const auto articulationsOnly = render();
            view.setShowTechniques (true);
            const bool marksOk = differs (bothMarks, techniquesOnly, view.eventBounds (0))
                && differs (bothMarks, techniquesOnly, view.eventBounds (2))
                && differs (bothMarks, techniquesOnly, view.eventBounds (0, true))
                && ! differs (bothMarks, techniquesOnly, view.eventBounds (1))
                && differs (bothMarks, articulationsOnly, view.eventBounds (1))
                && ! differs (bothMarks, articulationsOnly, view.eventBounds (0));
            if (! marksOk)
                std::cout << "FAIL independent articulation and technique marks\n";
            ok = ok && marksOk;
            const auto hover = [&] (juce::Point<float> point)
            {
                const auto now = juce::Time::getCurrentTime();
                view.mouseMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(),
                    point, {}, 0, 0, 0, 0, 0, &view, &view, now, point, now, 0, false));
                return view.eventReadoutForTest();
            };
            const auto root = view.eventBounds (0).getCentre();
            const auto other = view.eventBounds (1).getCentre();
            view.setShowPointerPitch (true);
            const auto chord = hover ({root.x, root.y + (other.y - root.y) * (17.0f / 8.0f)});
            const auto flatPitch = view.pointerPitchText();
            bool pointerOk = flatPitch.startsWith ("Db-4   73 q.t.") && flatPitch.endsWith (" Hz   N: 61.5");
            view.setShowStaff (true);
            const auto staffRoot = view.eventBounds (0).getCentre();
            // E3 to written D4 spans six diatonic steps at five pixels each.
            hover (staffRoot.translated (0, -30));
            pointerOk = pointerOk && view.pointerPitchText() == flatPitch;
            view.setCompletePitchInformation (false);
            pointerOk = pointerOk && view.pointerPitchText().isEmpty();
            view.setCompletePitchInformation (true);
            pointerOk = pointerOk && view.pointerPitchText() == flatPitch;
            hover (view.eventBounds (0, true).getCentre());
            pointerOk = pointerOk && view.pointerPitchText().contains ("92 q.t.");
            view.setShowSecondLayer (false);
            pointerOk = pointerOk && view.pointerPitchText().isEmpty();
            view.setShowSecondLayer (true);
            hover (view.eventBounds (2).getCentre());
            pointerOk = pointerOk && view.pointerPitchText().contains ("82 q.t.");
            view.setShowGraceNotes (false);
            pointerOk = pointerOk && view.pointerPitchText().isEmpty();
            view.setShowGraceNotes (true);
            view.setShowStaff (false);
            view.setShowPointerPitch (false);
            if (! pointerOk)
                std::cout << "FAIL pointer spelling, staff chord, second layer or grace note " << flatPitch << '\n';
            ok = ok && pointerOk;
            view.setCompletePitchInformation (false);
            const auto firstPitch = hover (root);
            view.setCompletePitchInformation (true);
            const auto fullChord = view.eventReadoutForTest();
            const auto second = hover (view.eventBounds (0, true).getCentre());
            const bool inspectorOk = chord.contains ("Voice 1") && chord.contains ("Slot 1")
                && chord.contains ("E3 Db-4") && fullChord.contains ("E3 Db-4")
                && firstPitch.contains ("E3 (56)") && ! firstPitch.contains ("Db-4")
                && chord.contains ("Chord (2)") && chord.contains ("Material 0")
                && second.contains ("Voice 2") && second.contains ("Layer 2");
            if (! inspectorOk)
                std::cout << "FAIL score event inspector: " << chord << " | " << second << '\n';
            ok = ok && inspectorOk;
            const auto graceHead = view.eventBounds (2).getCentre();
            hover (graceHead);
            const bool exactGraceBeat = view.verticalStaffBeat() == time
                && view.verticalStaffNotesAt (view.verticalStaffBeat())
                    == Pitches {{56, true}, {64, false}, {73, true}, {82, false}, {92, false}};
            view.setShowGraceNotes (false);
            const bool hiddenGraceDoesNotSnap = view.verticalStaffBeat() != time;
            view.setShowGraceNotes (true);
            if (! exactGraceBeat || ! hiddenGraceDoesNotSnap)
                std::cout << "FAIL vertical staff grace-note onset hit testing\n";
            ok = ok && exactGraceBeat && hiddenGraceDoesNotSnap;
            view.setShowDurationOverview (true);
            const auto lanes = view.durationOverviewBoundsForTest();
            const juce::Point<float> overlap {view.eventBounds (1).getX() + 1.0f,
                                               lanes.getY() + lanes.getHeight() * 0.75f};
            bool overviewHit = hover (overlap).contains ("Layer 2");
            view.setShowSecondLayer (false);
            overviewHit = overviewHit && view.eventReadoutForTest().contains ("Grace");
            view.setShowGraceNotes (false);
            overviewHit = overviewHit && view.eventReadoutForTest().contains ("(64)")
                && hover (overlap).contains ("(64)");
            view.setShowGraceNotes (true);
            overviewHit = overviewHit && view.eventReadoutForTest().contains ("Grace");
            view.setShowSecondLayer (true);
            overviewHit = overviewHit && view.eventReadoutForTest().contains ("Layer 2");
            view.setShowDurationOverview (false);
            if (! overviewHit)
                std::cout << "FAIL duration overview hit after layer or grace visibility change\n";
            ok = ok && overviewHit;
            view.setShowStaff (true);
            view.setShowGraceNotes (false);
            const auto staffOnset = [&] (int index, bool secondLayer, float offset)
            {
                hover (view.eventBounds (index, secondLayer).getCentre().translated (offset, 0.0f));
                return view.verticalStaffBeat();
            };
            const bool exactStaffBeat = staffOnset (1, false, -3.0f) == time
                && staffOnset (0, true, 3.0f) == time
                && view.verticalStaffNotesAt (view.verticalStaffBeat())
                    == Pitches {{56, true}, {64, false}, {73, true}, {92, false}};
            view.setShowStaff (false);
            view.setShowGraceNotes (true);
            if (! exactStaffBeat)
                std::cout << "FAIL vertical staff fractional notehead onset\n";
            ok = ok && exactStaffBeat;
            ok = ok && view.verticalStaffNotesAt (RationalBeatTime (2, 1)) == Pitches {{64, false}};
            view.setShowSecondLayer (false);
            view.setShowGraceNotes (false);
            ok = ok && view.verticalStaffNotesAt (time) == Pitches {{56, true}, {64, false}, {73, true}};
            view.setSystemVoices (std::vector<guerrero::VoiceId> {1});
            ok = ok && view.verticalStaffNotesAt (time) == Pitches {{56, true}, {73, true}};
            view.setSystemVoices (std::nullopt);
            view.setVoiceFilter (2);
            ok = ok && view.verticalStaffNotesAt (time) == Pitches {{64, false}};
            view.setVoiceFilter (-1);

            const auto roll = view.eventBounds (1);
            const auto off = view.createComponentSnapshot (view.getLocalBounds());
            view.setShowVerticalStaff (true);
            const auto side = view.createComponentSnapshot (view.getLocalBounds());
            const auto withGuide = view.eventBounds (1);
            ok = ok && off.getPixelAt (622, 60) != side.getPixelAt (622, 60)
                 && roll.getY() == withGuide.getY() && withGuide.getWidth() < roll.getWidth();
            view.setShowStaff (true);
            ok = ok && view.eventBounds (1).getY() != withGuide.getY()
                 && view.createComponentSnapshot (view.getLocalBounds()).getPixelAt (622, 60)
                      == side.getPixelAt (622, 60);
            const auto treble = view.eventBounds (1);
            view.setBassClef (true);
            const auto bass = view.eventBounds (1);
            view.setBassClef (false);
            ok = ok && bass.getY() < treble.getY() && bass.getX() == treble.getX()
                && view.eventBounds (1) == treble;
            const auto voices = view.verticalStaffVoicesAt (time);
            ok = ok && voices.size() == 2 && voices.count (1) == 1 && voices.count (2) == 1
                && voices.at (1).count ({73, true}) == 1 && voices.at (2).count ({64, false}) == 1;

            guerrero::Composition registerScore;
            guerrero::MusicalEvent chordAcrossRegisters;
            chordAcrossRegisters.id = 1;
            chordAcrossRegisters.voiceId = 1;
            chordAcrossRegisters.pitch = QuarterTonePitch {4}; // D1, on the 15mb bass staff.
            chordAcrossRegisters.chord = {{52}, {72}, {94}, {120}, {142}}; // D3, C4, B4, C6, B6.
            chordAcrossRegisters.duration = RationalBeatTime (1, 1);
            chordAcrossRegisters.materialId = 3;
            registerScore.events.push_back (chordAcrossRegisters);
            auto silentRegisterScore = registerScore;
            silentRegisterScore.events.front().startTime = RationalBeatTime (1, 1);
            ScoreView registerView;
            registerView.setShowVerticalStaff (true);
            const auto checkRegisters = [&] (int height, int minimumSpan)
            {
                registerView.setSize (640, height);
                registerView.setColourMode (compositionlab::ScoreColourMode::Material);
                registerView.setComposition (&silentRegisterScore);
                const auto registerBounds = registerView.getLocalBounds();
                const auto blankRegisters = registerView.createComponentSnapshot (registerBounds);
                registerView.setComposition (&registerScore);
                const auto soundedRegisters = registerView.createComponentSnapshot (registerBounds);
                registerView.setColourMode (compositionlab::ScoreColourMode::Flavour);
                const auto flavourRegisters = registerView.createComponentSnapshot (registerBounds);
                std::vector<int> staffLines;
                for (int y = 32; y < height - 46; ++y)
                    if (blankRegisters.getPixelAt (615, y) == juce::Colours::white)
                        staffLines.push_back (y);
                bool registersOk = staffLines.size() == 20 && staffLines.back() - staffLines.front() >= minimumSpan;
                if (registersOk)
                {
                    const auto gap = staffLines[5] - staffLines[0];
                    for (int i = 5; i < 20; ++i)
                        registersOk &= std::abs (staffLines[i] - staffLines[i - 5] - gap) <= 1;
                    if (height == 471)
                    {
                        registersOk &= gap == 93;
                        for (int base : {0, 5, 10, 15})
                        {
                            bool yellowClef = false;
                            for (int x = 508; x < 533; ++x)
                                for (int y = staffLines[base]; y <= staffLines[base + 4]; ++y)
                                    yellowClef |= blankRegisters.getPixelAt (x, y) == juce::Colours::yellow;
                            if (! yellowClef)
                                std::cout << "FAIL missing yellow clef " << base << '\n';
                            registersOk &= yellowClef;
                        }
                        // C6 below the upper treble staff and C4 above the ordinary bass staff.
                        for (int y : {staffLines[4] + 10, staffLines[10] - 10})
                        {
                            const bool ledgerOk = blankRegisters.getPixelAt (567, y) == juce::Colours::black
                                && soundedRegisters.getPixelAt (567, y) == juce::Colours::white
                                && soundedRegisters.getPixelAt (574, y) == compositionlab::materialColour (3);
                            if (! ledgerOk)
                                std::cout << "FAIL ledger at " << y << " blank "
                                          << blankRegisters.getPixelAt (567, y).toString() << " line "
                                          << soundedRegisters.getPixelAt (567, y).toString() << " note "
                                          << soundedRegisters.getPixelAt (574, y).toString() << '\n';
                            registersOk &= ledgerOk;
                        }
                        for (int i = 1; i < 20; ++i)
                            if (i % 5 != 0)
                                registersOk &= staffLines[i] - staffLines[i - 1] == 10;
                    }
                }
                if (registersOk)
                    for (int line = 2; line < 20; line += 5)
                    {
                        const auto y = staffLines[(size_t) line];
                        registersOk = registersOk && soundedRegisters.getPixelAt (574, y)
                            == compositionlab::materialColour (3)
                            && flavourRegisters.getPixelAt (574, y) == juce::Colours::white
                            && soundedRegisters.getPixelAt (574, y) != blankRegisters.getPixelAt (574, y);
                    }
                if (! registersOk)
                    std::cout << "FAIL register guide height " << height << '\n';
                return registersOk;
            };
            const bool registersOk = checkRegisters (234, 105) && checkRegisters (392, 235) && checkRegisters (471, 319);
            if (! registersOk)
                std::cout << "FAIL four vertical staff registers, chord pitch placement or score colouring\n";
            ok = ok && registersOk;

            // All four spellings of C4 occupy the same staff line. Include
            // both layers and distinct colours so overwritten heads are visible.
            guerrero::Composition cluster;
            for (int i = 0; i < 4; ++i)
            {
                auto tone = chordAcrossRegisters;
                tone.id = i + 1;
                tone.pitch = QuarterTonePitch {72 + i};
                tone.chord.clear();
                tone.materialId = 3 + i;
                (i < 2 ? cluster.events : cluster.secondLayer).push_back (tone);
            }
            auto duplicate = cluster.events.front();
            duplicate.id = 5;
            duplicate.materialId = 8;
            duplicate.notationFlags = guerrero::MusicalEvent::kFlagPreferFlats;
            cluster.secondLayer.push_back (duplicate);
            registerView.setComposition (&cluster);
            registerView.setShowSecondLayer (true);
            registerView.setColourMode (compositionlab::ScoreColourMode::Material);
            const auto registerColours = [&] (int width, int height)
            {
                registerView.setSize (width, height);
                const auto shot = registerView.createComponentSnapshot (registerView.getLocalBounds());
                std::set<int> visible;
                for (int y = 52; y < height - 46; ++y)
                    for (int x = width - (width == 640 ? 106 : 69); x < width - 14; ++x)
                        for (int id = 3; id <= 6; ++id)
                            if (shot.getPixelAt (x, y) == compositionlab::materialColour (id)
                                && shot.getPixelAt (x + 5, y) == compositionlab::materialColour (id))
                                visible.insert (id);
                return visible;
            };
            const auto clusterVoices = registerView.verticalStaffVoicesAt ({0, 1});
            ok = ok && clusterVoices.count (1) && clusterVoices.at (1).size() == 4
                && clusterVoices.at (1).count ({72, false})
                && clusterVoices.at (1).at ({72, false}) == compositionlab::materialColour (3);
            const auto fullCluster = registerColours (640, 471);
            auto compactCluster = registerColours (300, 234);
            const auto firstPart = compactCluster;
            for (int i = 0; i < 2; ++i)
            {
                const auto now = juce::Time::getCurrentTime();
                const juce::Point<float> pt {266, 123};
                juce::MouseWheelDetails wheel {};
                wheel.deltaY = -1;
                registerView.mouseWheelMove ({juce::Desktop::getInstance().getMainMouseSource(),
                    pt, {}, 0, 0, 0, 0, 0, &registerView, &registerView, now, pt, now, 0, false}, wheel);
                const auto part = registerColours (300, 234);
                compactCluster.insert (part.begin(), part.end());
            }
            if (fullCluster != std::set<int> {3, 4, 5, 6} || firstPart.size() >= 4 || compactCluster != fullCluster)
            {
                std::cout << "FAIL quarter-tone staff heads at full width or across compact rows "
                          << fullCluster.size() << "/" << compactCluster.size() << '\n';
                ok = false;
            }

            hover ({120.0f, 60.0f});
            const auto beat = view.verticalStaffBeat();
            hover ({620.0f, 20.0f});
            view.pointerDown (0, {620.0f, 20.0f}, {});
            hover ({320.0f, 60.0f});
            ok = ok && beat > RationalBeatTime {} && view.verticalStaffBeat() == beat;
            hover ({620.0f, 20.0f});
            view.pointerDown (0, {620.0f, 20.0f}, {});
            hover ({320.0f, 60.0f});
            ok = ok && view.verticalStaffBeat() > beat;

            view.setShowVerticalStaff (false);
            const auto fullScoreBounds = view.eventBounds (0);
            view.showVerticalStaffWindow();
            juce::DocumentWindow* staffWindow = nullptr;
            for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                if (auto* candidate = dynamic_cast<juce::DocumentWindow*> (juce::TopLevelWindow::getTopLevelWindow (i));
                    candidate != nullptr && candidate->getName() == "Vertical staff guide")
                    staffWindow = candidate;
            bool floatingOk = staffWindow != nullptr && staffWindow->isVisible()
                && view.eventBounds (0) == fullScoreBounds;
            if (floatingOk)
            {
                auto* guide = staffWindow->getContentComponent();
                const auto snapshot = [&] { return guide->createComponentSnapshot (guide->getLocalBounds()); };
                hover (view.eventBounds (0).getCentre());
                const auto firstVoice = snapshot();
                hover (view.eventBounds (1).getCentre());
                const auto nextVoice = snapshot();
                // Windows may enforce a native minimum width above 110.
                const int headX = guide->getWidth() / 2;
                bool compactOk = guide->getWidth() >= 110 && guide->getWidth() < 148 && guide->getHeight() == 578;
                for (int top : {134, 227, 320, 413})
                    for (int line = 0; line < 5; ++line)
                    {
                        const int y = top + line * 10;
                        compactOk = compactOk && nextVoice.getPixelAt (22, y) == juce::Colours::white
                            && nextVoice.getPixelAt (guide->getWidth() - 7, y) == juce::Colours::white
                            && nextVoice.getPixelAt (guide->getWidth() - 6, y) != juce::Colours::white;
                    }
                compactOk = compactOk && firstVoice.getPixelAt (headX, 335) != juce::Colours::black
                    && nextVoice.getPixelAt (headX, 335) == juce::Colours::black
                    && nextVoice.getPixelAt (headX, 325) != juce::Colours::black
                    && nextVoice.getPixelAt (headX + 8, 325) == juce::Colours::black;
                if (! compactOk)
                    std::cout << "FAIL compact floating guide size " << guide->getWidth() << "x" << guide->getHeight()
                              << " or voice tracking " << firstVoice.getPixelAt (headX, 335).getARGB() << "/"
                              << nextVoice.getPixelAt (headX, 335).getARGB() << "/" << nextVoice.getPixelAt (headX, 325).getARGB() << '\n';
                floatingOk = floatingOk && compactOk;
                hover (view.eventBounds (1).getCentre());
                const auto floatingBeat = view.verticalStaffBeat();
                const auto now = juce::Time::getCurrentTime();
                const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                const juce::Point<float> outside {-1.0f, 60.0f};
                view.mouseExit ({mouse, outside, {}, 0, 0, 0, 0, 0, &view, &view, now, outside, now, 0, false});
                floatingOk = floatingOk && view.verticalStaffBeat() == floatingBeat;
                const juce::Point<float> pin {(float) guide->getWidth() - 12.0f, 12.0f};
                guide->mouseDown ({mouse, pin, juce::ModifierKeys::leftButtonModifier,
                    1, 0, 0, 0, 0, guide, guide, now, pin, now, 1, false});
                const auto pinned = snapshot();
                hover (view.eventBounds (0).getCentre());
                floatingOk = floatingOk && view.verticalStaffBeat() == floatingBeat
                    && ! differs (pinned, snapshot(), guide->getLocalBounds().toFloat());
                guide->mouseDown ({mouse, pin, juce::ModifierKeys::leftButtonModifier,
                    1, 0, 0, 0, 0, guide, guide, now, pin, now, 1, false});
                hover ({480.0f, 60.0f});
                floatingOk = floatingOk && view.verticalStaffBeat() > floatingBeat;
                const auto closingBeat = view.verticalStaffBeat();
                guide->mouseDown ({mouse, pin, juce::ModifierKeys::leftButtonModifier,
                    1, 0, 0, 0, 0, guide, guide, now, pin, now, 1, false});
                view.setShowVerticalStaff (true);
                staffWindow->closeButtonPressed();
                hover ({120.0f, 60.0f});
                floatingOk = floatingOk && ! staffWindow->isVisible() && view.verticalStaffBeat() == closingBeat;
                view.showVerticalStaffWindow();
                floatingOk = floatingOk && staffWindow->isVisible();
                view.setShowVerticalStaff (false);
                staffWindow->closeButtonPressed();
                view.showVerticalStaffWindow();
                hover (view.eventBounds (1).getCentre());
                floatingOk = floatingOk && view.verticalStaffBeat() == floatingBeat;

                // Four written C4 variants cannot share one narrow row. Use a
                // later single note as the pitch coordinate for the last tone.
                guerrero::Composition splitScore;
                auto splitChord = chordAcrossRegisters;
                splitChord.pitch = QuarterTonePitch {72};
                splitChord.chord = {{73}, {74}, {75}};
                auto marker = splitChord;
                marker.pitch = QuarterTonePitch {75};
                marker.chord.clear();
                marker.id = 2;
                marker.startTime = {1, 1};
                splitScore.events.push_back (marker);
                view.setShowStaff (false);
                view.setShowPitch (true);
                view.setShowSecondLayer (true);
                view.setColourMode (compositionlab::ScoreColourMode::Material);
                const auto countHeads = [] (const juce::Image& shot)
                {
                    // Check a solid rectangle inside each C4 head so the
                    // horizontal stroke of a sharp cannot count as a note.
                    int count = 0, run = 0;
                    for (int x = 25; x < shot.getWidth(); ++x)
                    {
                        const auto ink = compositionlab::materialColour (3);
                        run = shot.getPixelAt (x, 309) == ink && shot.getPixelAt (x, 310) == ink
                            && shot.getPixelAt (x, 311) == ink ? run + 1 : 0;
                        if (run == 5)
                            ++count;
                    }
                    return count;
                };
                for (bool secondary : {false, true})
                {
                    splitScore.events.resize (1);
                    (secondary ? splitScore.secondLayer : splitScore.events).push_back (splitChord);
                    view.setComposition (&splitScore);
                    const auto anchor = view.eventBounds (secondary ? 0 : 1, secondary).getCentre();
                    const auto lastTone = anchor.withY (view.eventBounds (0).getCentreY());
                    hover (anchor);
                    const auto firstPartImage = snapshot();
                    hover (lastTone);
                    const auto lastPartImage = snapshot();
                    hover (anchor);
                    const auto staffArea = guide->getLocalBounds().toFloat().withTrimmedTop (120);
                    const bool followsTone = countHeads (firstPartImage) == 3 && countHeads (lastPartImage) == 1
                        && lastPartImage.getPixelAt (headX, 310) == compositionlab::materialColour (3)
                        && ! differs (firstPartImage, snapshot(), staffArea);
                    if (! followsTone)
                        std::cout << "FAIL compact staff chord continuation on layer " << (secondary ? 2 : 1)
                                  << " heads " << countHeads (firstPartImage) << "/" << countHeads (lastPartImage) << '\n';
                    floatingOk = floatingOk && followsTone;
                }
                // Isolated heads in frames 162543, 162603, 162617 and 162637.
                guerrero::Composition isolated;
                auto single = chordAcrossRegisters;
                single.chord.clear();
                single.notationFlags = guerrero::MusicalEvent::kFlagPreferFlats;
                for (const auto [pitch, y] : {std::pair {130, 169}, {102, 232}, {106, 227}, {128, 174}})
                {
                    single.pitch = QuarterTonePitch {pitch};
                    isolated.events = {single};
                    view.setComposition (&isolated);
                    hover (view.eventBounds (0).getCentre());
                    const auto shot = snapshot();
                    const auto ink = compositionlab::materialColour (3);
                    if (shot.getPixelAt (headX, y) != ink || shot.getPixelAt (headX + 8, y) == ink
                        || (pitch == 102 && shot.getPixelAt (headX - 10, y - 5) != ink))
                    {
                        std::cout << "FAIL isolated staff head at quarter-tone " << pitch << '\n';
                        floatingOk = false;
                    }
                }
                view.setComposition (&score);
                staffWindow->closeButtonPressed();
            }
            if (! floatingOk)
                std::cout << "FAIL floating vertical staff follows and pins the score beat\n";
            ok = ok && floatingOk;
            std::cout << (ok ? "staff guides and inspector: four registers, bass clef, docked and floating snapshots, pinning and filtering"
                             : "FAIL staff guide display or snapshot") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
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

            bool ok = kScoreColourModeCount == 8
                && scoreColourModeName (ScoreColourMode::Material) == "Material"
                && scoreColourModeName (ScoreColourMode::Pitch) == "Pitch"
                && scoreColourModeName (ScoreColourMode::Voice) == "Voice"
                && scoreColourModeName (ScoreColourMode::Dynamics) == "Dynamics (poly)"
                && scoreColourModeName (ScoreColourMode::DynamicsMono) == "Dynamics (mono)"
                && scoreColourModeName (ScoreColourMode::Duration) == "Duration"
                && scoreColourModeName (ScoreColourMode::Flavour) == "Flavour";
            {
                guerrero::Composition score;
                guerrero::MusicalEvent note;
                note.id = 1;
                note.voiceId = 1;
                note.materialId = 4;
                note.pitch = guerrero::QuarterTonePitch {77};
                note.startTime = {1, 2};
                note.duration = {1, 2};
                score.events.push_back (note);
                note.voiceId = 2;
                note.pitch = guerrero::QuarterTonePitch {72};
                note.startTime = {0, 1};
                note.duration = {1, 1};
                score.secondLayer.push_back (note);
                upic::GuerreroDocument doc;
                doc.setComposition (score);
                const auto initial = doc.identity();
                auto lab = std::make_unique<CompositionLabComponent>();
                lab->setStandalonePlayback (false);
                lab->setDocument (&doc);
                auto& view = lab->scoreViewForTest();
                view.setColourMode (ScoreColourMode::Material);
                bool guidesOk = lab->selectEventInScoreForTest (true, 0) && lab->sealForTest (true)
                    && doc.composition().secondLayer.front().isSealed() && ! doc.composition().events.front().isSealed()
                    && view.showsSealed() && view.eventColourForTest (doc.composition().secondLayer.front()) == juce::Colours::white;
                view.setShowSealed (false);
                const auto sealedState = doc.identity();
                guidesOk = guidesOk && view.eventColourForTest (doc.composition().secondLayer.front()) == materialColour (4)
                    && lab->selectEventInScoreForTest (false, 0) && ! lab->fitHarmonyForTest ("24")
                    && doc.identity() == sealedState && lab->fitHarmonyForTest ("0")
                    && doc.composition().events.front().pitch->value == 72
                    && doc.composition().secondLayer.front().pitch->value == 72;
                lab->undoDocument();
                guidesOk = guidesOk && doc.identity() == sealedState && lab->selectEventInScoreForTest (true, 0)
                    && lab->sealForTest (false) && doc.identity() == initial;
                if (! guidesOk)
                    std::cout << "FAIL sealed note display, cross-layer fit or undo\n";
                ok &= guidesOk;

                // A sealed note of another material conflicts unless the
                // fit is restricted. Leave its selected attack unchanged.
                score.secondLayer.front().notationFlags |= guerrero::MusicalEvent::kFlagSealed;
                auto otherGuide = score.secondLayer.front();
                otherGuide.id = 2;
                otherGuide.voiceId = 3;
                otherGuide.materialId = 7;
                otherGuide.pitch = guerrero::QuarterTonePitch {73};
                score.secondLayer.push_back (otherGuide);
                auto otherAttack = score.events.front();
                otherAttack.id = 2;
                otherAttack.voiceId = 4;
                otherAttack.materialId = 7;
                otherAttack.pitch = guerrero::QuarterTonePitch {82};
                score.events.push_back (otherAttack);
                doc.setComposition (score);
                lab->setDocument (&doc);
                const auto beforeFit = doc.identity();
                const auto pickAttacks = [&] { return lab->selectEventInScoreForTest (false, 0)
                                                   && lab->selectEventInScoreForTest (false, 1, true); };
                const auto scale = "0 4 8 12 16 20";
                bool scaleOk = pickAttacks()
                    && ! lab->fitScaleForTest (scale, "4", "3", "4")
                    && ! lab->fitScaleForTest (scale, "2", "2", "")
                    && ! lab->fitScaleForTest (scale, "2", "2", "-1")
                    && doc.identity() == beforeFit
                    && lab->fitScaleForTest (scale, "2", "2", "4")
                    && doc.composition().events[0].pitch->value == 76
                    && doc.composition().events[1].pitch->value == 82
                    && doc.composition().secondLayer[0].pitch->value == 72
                    && doc.composition().secondLayer[1].pitch->value == 73;
                const auto fromScale = doc.identity();
                lab->undoDocument();
                scaleOk = scaleOk && doc.identity() == beforeFit && pickAttacks()
                    && lab->fitHarmonyForTest ("0 4", "4") && doc.identity() == fromScale;
                if (! scaleOk)
                    std::cout << "FAIL harmonic scale fit, material scope or undo\n";
                ok &= scaleOk;

                score.secondLayer.resize (1);
                score.secondLayer.front().duration = {3, 1};
                score.events[0].startTime = {0, 1};
                score.events[0].duration = {3, 2};
                score.events[1].startTime = {1, 1};
                score.events[1].pitch = guerrero::QuarterTonePitch {75};
                doc.setComposition (score);
                lab->setDocument (&doc);
                const auto beforeVertical = doc.identity();
                bool verticalOk = pickAttacks() && ! lab->fitHarmonyForTest ("0 4", "", true, "4294967296")
                    && doc.identity() == beforeVertical && lab->fitHarmonyForTest ("0 4", "", true, "0")
                    && doc.composition().events[0].pitch->value == 76 && doc.composition().events[1].pitch->value == 76;
                lab->undoDocument();
                verticalOk = verticalOk && doc.identity() == beforeVertical && pickAttacks()
                    && lab->fitHarmonyForTest ("0 4", "", false) && doc.composition().events[1].pitch->value == 72;
                if (! verticalOk)
                    std::cout << "FAIL sustained selection harmony, legacy attacks or invalid seed undo\n";
                ok &= verticalOk;
                lab->undoDocument();
                const bool refitOk = doc.identity() == beforeVertical && pickAttacks()
                    && lab->fitHarmonyForTest ("0 4", "", true, "", "", true)
                    && doc.composition().events[0].pitch->value == 76 && doc.composition().events[1].pitch->value == 72
                    && doc.composition().secondLayer.front().pitch->value == 72;
                lab->undoDocument();
                if (! refitOk || doc.identity() != beforeVertical)
                {
                    std::cout << "FAIL harmonic repeat avoidance, guide protection or undo\n";
                    ok = false;
                }
                bool registerOk = doc.identity() == beforeVertical && pickAttacks();
                for (auto ranges : {"1 90 60", "1 60 96 | 1 72 112", "3 60 96", "1 96 96 | 4 73 73"})
                    registerOk = registerOk && ! lab->fitHarmonyForTest ("0", "", true, "", ranges)
                        && doc.identity() == beforeVertical;
                registerOk = registerOk && lab->fitHarmonyForTest ("0", "", true, "", "1 96 108 | 4 42 54")
                    && doc.composition().events[0].pitch->value == 96
                    && doc.composition().events[1].pitch->value == 48
                    && doc.composition().secondLayer.front().pitch->value == 72;
                lab->undoDocument();
                if (! registerOk || doc.identity() != beforeVertical)
                {
                    std::cout << "FAIL harmonic register limits, sealed voice or range rollback\n";
                    ok = false;
                }
                score.events[0].pitch.reset();
                score.events[1].pitch.reset();
                auto pending = score.events[0];
                pending.id = 2;
                pending.voiceId = 5;
                score.secondLayer.push_back (pending);
                doc.setComposition (score);
                lab->setDocument (&doc);
                const auto beforePitching = doc.identity();
                const bool pitched = pickAttacks() && lab->selectEventInScoreForTest (true, 1, true)
                    && ! lab->fitHarmonyForTest ("0", "4")
                    && ! lab->fitHarmonyForTest ("0", "4", true, "", "1 97 108", false, true)
                    && doc.identity() == beforePitching
                    && lab->fitHarmonyForTest ("0", "4", true, "7", "1 96 108 | 5 42 54", false, true)
                    && doc.composition().events[0].pitch == guerrero::QuarterTonePitch {96}
                    && doc.composition().events[1].isRest()
                    && doc.composition().secondLayer[1].pitch == guerrero::QuarterTonePitch {48}
                    && doc.composition().secondLayer[0].isSealed()
                    && doc.composition().secondLayer[1].duration == pending.duration;
                lab->undoDocument();
                if (! pitched || doc.identity() != beforePitching)
                {
                    std::cout << "FAIL assigning pitches to selected durations, material, ranges or undo\n";
                    ok = false;
                }
            }
            const auto taste = [&fallback] (int material, std::uint8_t flavour)
            {
                return scoreEventColour (ScoreColourMode::Flavour, material, 60, 1, 0.5,
                                         1.0, true, fallback, 0, flavour);
            };
            ok = ok && taste (1, 0) == juce::Colours::white
                && taste (1, 3) == taste (2, 3) && taste (1, 3) != taste (1, 4)
                && taste (1, 3) != taste (1, 0);

            ok = ok && colour (ScoreColourMode::Material, 0)
                           != colour (ScoreColourMode::Material, 1)
                && colour (ScoreColourMode::Material, 0, 60, 1, 0.5, 1.0, false)
                       == fallback;

            std::set<juce::uint32> swatchColours;
            for (int id = 1; id <= 127; ++id)
                swatchColours.insert (colour (ScoreColourMode::Material, id).getARGB());
            ok = ok && swatchColours.size() == 126
                && colour (ScoreColourMode::Material, 1).getARGB() == 0xfffe0000u
                && colour (ScoreColourMode::Material, 7).getARGB() == 0xffe0a4e8u
                && colour (ScoreColourMode::Material, 127).getARGB() == 0xffe9cc83u
                && colour (ScoreColourMode::Material, 76) == colour (ScoreColourMode::Material, 106);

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
            for (int mode = 0; mode < (int) ScoreColourMode::DynamicsMono; ++mode)
                colours.insert (colour ((ScoreColourMode) mode).getARGB());
            ok = ok && colours.size() == (size_t) ScoreColourMode::DynamicsMono;

            guerrero::Composition score;
            const auto note = [] (guerrero::EventId id, guerrero::VoiceId voice,
                                  int onset, int duration, double level)
            {
                guerrero::MusicalEvent event;
                event.id = id;
                event.voiceId = voice;
                event.startTime = {onset, 1};
                event.duration = {duration, 1};
                event.pitch = guerrero::QuarterTonePitch {60};
                event.dynamics = level;
                return event;
            };
            guerrero::Composition flavours;
            flavours.events = {note (1, 1, 1, 1, 0.1), note (2, 1, 2, 1, 0.1)};
            flavours.events.back().flavour = 23;
            ScoreView flavourView;
            flavourView.setSize (640, 300);
            flavourView.setComposition (&flavours);
            flavourView.setColourMode (ScoreColourMode::Flavour);
            flavourView.setShowDynamics (true);
            for (const bool staff : {false, true})
            {
                flavourView.setShowStaff (staff);
                const auto image = flavourView.createComponentSnapshot (flavourView.getLocalBounds());
                for (int i = 0; i < 2; ++i)
                {
                    const auto centre = flavourView.eventBounds (i).getCentre().roundToInt();
                    const auto expected = i == 0 ? juce::Colours::white : instrumentColour (23);
                    if (image.getPixelAt (centre.x, centre.y) != expected)
                    {
                        std::cout << "FAIL flavour shading with dynamics, staff=" << staff << " event=" << i << '\n';
                        ok = false;
                    }
                }
            }
            flavourView.selectEventForTest (false, 0);
            ok = ok && flavourView.eventReadoutForTest().contains ("Flavour unassigned");
            flavourView.selectEventForTest (false, 1);
            ok = ok && flavourView.eventReadoutForTest().contains ("Flavour 23");

            flavours.events.front().pitch = guerrero::QuarterTonePitch {84};
            flavours.secondLayer = {note (3, 1, 3, 1, 0.6)};
            flavours.secondLayer.front().chord = {{84}};
            flavours.secondLayer.front().flavour = 23;
            flavours.secondLayer.front().materialId = 3;
            flavourView.clearSelection();
            flavourView.setComposition (&flavours);
            const auto samePixels = [] (const juce::Image& a, const juce::Image& b)
            {
                for (int y = 0; y < a.getHeight(); ++y)
                    for (int x = 0; x < a.getWidth(); ++x)
                        if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                            return false;
                return true;
            };
            for (const bool staff : {false, true})
            {
                flavourView.setShowStaff (staff);
                const auto root = flavourView.eventBounds (0, true);
                const auto tone = root.withCentre ({root.getCentreX(), flavourView.eventBounds (0).getCentreY()})
                                      .expanded (1.0f).getSmallestIntegerContainer();
                const auto snapshot = [&] (ScoreColourMode mode)
                {
                    flavourView.setColourMode (mode);
                    return flavourView.createComponentSnapshot (tone);
                };
                const auto material = snapshot (ScoreColourMode::Material);
                for (const auto mode : {ScoreColourMode::Pitch, ScoreColourMode::Voice, ScoreColourMode::Duration,
                                        ScoreColourMode::Flavour})
                {
                    const auto normal = snapshot (mode);
                    flavourView.selectEventForTest (true, 0);
                    const auto selected = snapshot (mode);
                    flavourView.clearSelection();
                    if (samePixels (normal, material) || ! samePixels (normal, selected))
                    {
                        std::cout << "FAIL second-layer chord colour " << scoreColourModeName (mode)
                                  << " staff=" << staff << '\n';
                        ok = false;
                    }
                }
            }

            score.events = {note (1, 1, 1, 1, 0.1), note (2, 2, 0, 2, 0.9),
                            note (3, 1, 2, 1, 0.1), note (4, 1, 1, 1, 0.1),
                            note (5, 2, 1, 0, 1.0), note (6, 2, 1, 1, 1.0)};
            score.events[4].notationFlags = guerrero::MusicalEvent::kFlagGraceNote;
            score.events[5].pitch.reset();
            ScoreView view;
            view.setComposition (&score);
            view.setColourMode (ScoreColourMode::Dynamics);
            ok = ok && view.eventColourForTest (score.events[0]) == quiet
                 && view.eventColourForTest (score.events[1]) == loud;
            view.setColourMode (ScoreColourMode::DynamicsMono);
            ok = ok && view.eventColourForTest (score.events[0]) == loud
                 && view.eventColourForTest (score.events[3]) == loud
                 && view.eventColourForTest (score.events[2]) == quiet;
            view.setVoiceFilter (1);
            ok = ok && view.eventColourForTest (score.events[0]) == quiet;
            view.setVoiceFilter (-1);
            view.setSystemVoices (std::vector<guerrero::VoiceId> {1});
            ok = ok && view.eventColourForTest (score.events[0]) == quiet;
            view.setSystemVoices (std::nullopt);
            score.events[1].dynamics = 0.4;
            view.setComposition (&score);
            ok = ok && view.eventColourForTest (score.events[0])
                            == colour (ScoreColourMode::DynamicsMono, 1, 60, 1, 0.4);

            score.secondLayer = {note (101, 2, 2, 1, 0.9), note (102, 2, 1, 1, 0.1)};
            score.secondLayer.back().pitch = guerrero::QuarterTonePitch {79};
            view.setComposition (&score);
            view.setSize (640, 300);
            view.setShowDynamics (false);
            const auto inkArea = view.eventBounds (1, true).expanded (2.0f).getSmallestIntegerContainer();
            const auto monoLayer = view.createComponentSnapshot (inkArea);
            const bool sharedPeak = view.eventColourForTest (score.events[2]) == loud;
            const juce::Rectangle<int> readoutArea (0, 266, 640, 34);
            const auto monoReadout = view.createComponentSnapshot (readoutArea);
            view.setColourMode (ScoreColourMode::Dynamics);
            const auto polyLayer = view.createComponentSnapshot (inkArea);
            const auto polyReadout = view.createComponentSnapshot (readoutArea);
            view.setColourMode (ScoreColourMode::Material);
            const auto materialReadout = view.createComponentSnapshot (readoutArea);
            const auto softEnd = polyReadout.getPixelAt (525, 8);
            const auto loudEnd = polyReadout.getPixelAt (625, 8);
            if (std::abs (softEnd.getBrightness() - dynamicsColour (0.0).getBrightness()) > 0.03f
                || std::abs (loudEnd.getBrightness() - dynamicsColour (1.0).getBrightness()) > 0.03f
                || monoReadout.getPixelAt (525, 8) != softEnd
                || monoReadout.getPixelAt (625, 8) != loudEnd
                || materialReadout.getPixelAt (525, 8) == softEnd)
            {
                std::cout << "FAIL score dynamics colour legend\n";
                ok = false;
            }
            view.setColourMode (ScoreColourMode::Dynamics);
            bool layerRecoloured = false;
            for (int y = 0; y < inkArea.getHeight() && ! layerRecoloured; ++y)
                for (int x = 0; x < inkArea.getWidth() && ! layerRecoloured; ++x)
                    layerRecoloured = monoLayer.getPixelAt (x, y) != polyLayer.getPixelAt (x, y);
            const bool polyIndependent = view.eventColourForTest (score.events[2]) == quiet;
            view.setColourMode (ScoreColourMode::DynamicsMono);
            view.setShowSecondLayer (false);
            const bool hiddenPeakRemoved = view.eventColourForTest (score.events[2]) == quiet;
            view.setShowSecondLayer (true);
            const bool restoredPeak = view.eventColourForTest (score.events[2]) == loud;
            if (! (sharedPeak && layerRecoloured && polyIndependent && hiddenPeakRemoved && restoredPeak))
            {
                std::cout << "FAIL second-layer dynamics paint or visible mono peak\n";
                ok = false;
            }
            score.secondLayer.clear();

            score.events.push_back (note (7, 3, 3, 1, 0.5));
            upic::GuerreroDocument document;
            document.setComposition (score);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setDocument (&document);
            const auto before = document.identity();
            const bool assigned = lab->setVoiceInstrumentsForTest ("1:12, 2:12, 3:900");
            auto& coloured = lab->scoreViewForTest();
            const auto& events = document.composition().events;
            const bool grouped = coloured.eventColourForTest (events.front()) == instrumentColour (12)
                && coloured.eventColourForTest (events[1]) == instrumentColour (12)
                && coloured.eventColourForTest (events.back()) == instrumentColour (900)
                && instrumentColour (12) != instrumentColour (900);
            const auto identity = document.identity();
            const bool refused = ! lab->setVoiceInstrumentsForTest ("1:12, 1:15")
                && document.identity() == identity;
            juce::String text, error;
            upic::GuerreroDocument reopened;
            const bool reloaded = document.saveToText (text, error)
                && reopened.loadFromText (text, error)
                && reopened.identity() == identity
                && reopened.composition().voiceInstruments == document.composition().voiceInstruments;
            coloured.setSize (640, 380);
            const bool selected = lab->selectEventInScoreForTest (false, 0);
            const auto pitchBounds = coloured.eventBounds (0);
            const auto undoCount = document.undoCount();
            const auto ctrl = juce::ModifierKeys::ctrlModifier;
            lab->setScoreColourMode ((int) ScoreColourMode::Material + 1);
            const auto pitchMaterial = coloured.eventColourForTest (events.front());
            const bool durationShortcut = coloured.keyPressed (juce::KeyPress ('R', ctrl, 0));
            const auto durationBounds = coloured.eventBounds (0);
            const auto redrawColour = coloured.eventColourForTest (events.front());
            const bool pitchShortcut = coloured.keyPressed (juce::KeyPress ('A', ctrl, 0));
            const bool materialRestored = coloured.eventColourForTest (events.front()) == pitchMaterial;
            lab->setScoreColourMode ((int) ScoreColourMode::Instrument + 1);
            const bool instrumentPreserved = coloured.keyPressed (juce::KeyPress ('R', ctrl, 0))
                && coloured.eventColourForTest (events.front()) == instrumentColour (12)
                && coloured.keyPressed (juce::KeyPress ('A', ctrl, 0))
                && coloured.eventColourForTest (events.front()) == instrumentColour (12);
            const bool redrawOk = selected && durationShortcut && pitchShortcut && materialRestored && instrumentPreserved
                && durationBounds.getX() == pitchBounds.getX()
                && durationBounds.getWidth() == pitchBounds.getWidth()
                && durationBounds.getHeight() > pitchBounds.getHeight()
                && redrawColour == pitchMaterial && redrawColour != instrumentColour (12)
                && coloured.eventBounds (0) == pitchBounds
                && coloured.selectedEvents().size() == 1
                && coloured.selectedEvents().front().id == events.front().id
                && document.identity() == identity && document.undoCount() == undoCount;
            if (! redrawOk)
                std::cout << "FAIL score redraw shortcuts, geometry or selection\n";
            ok = ok && redrawOk;
            coloured.setShowDurationOverview (true);
            const auto overview = coloured.durationOverviewBoundsForTest();
            const auto lastPitchBar = coloured.eventBounds ((int) events.size() - 1);
            const juce::Point<float> inLastLane {lastPitchBar.getCentreX(), overview.getY() + overview.getHeight() * 5.0f / 6.0f};
            const auto overviewInk = coloured.createComponentSnapshot (overview.toNearestInt());
            const auto inkAtLastLane = (inLastLane - overview.getPosition()).roundToInt();
            bool overviewOk = ! overview.isEmpty()
                && overviewInk.getPixelAt (inkAtLastLane.x, inkAtLastLane.y) == instrumentColour (900)
                && coloured.eventBounds (0).getX() == pitchBounds.getX()
                && coloured.eventBounds (0).getWidth() == pitchBounds.getWidth();
            coloured.pointerDown (0, inLastLane);
            coloured.pointerUp (0, inLastLane);
            overviewOk = overviewOk && coloured.selectedEvent() == events.back().id;
            coloured.setVoiceFilter (1);
            coloured.pointerDown (0, inLastLane);
            coloured.pointerUp (0, inLastLane);
            overviewOk = overviewOk && ! coloured.hasSelection();
            coloured.setVoiceFilter (-1);
            coloured.keyPressed (juce::KeyPress ('R', ctrl, 0));
            overviewOk = overviewOk && coloured.durationOverviewBoundsForTest().isEmpty();
            coloured.keyPressed (juce::KeyPress ('A', ctrl, 0));
            overviewOk = overviewOk && coloured.durationOverviewBoundsForTest() == overview
                && document.identity() == identity && document.undoCount() == undoCount;
            coloured.setShowDurationOverview (false);
            if (! overviewOk)
                std::cout << "FAIL duration overview paint, time alignment or event selection\n";
            ok = ok && overviewOk;

            const auto customColour = juce::Colour (0xff3452a0u);
            const bool customApplied = lab->setInstrumentColoursForTest ("12:#3452A0, 900:000000")
                && document.identity() != identity && document.undoCount() == undoCount + 1
                && coloured.eventColourForTest (events.front()) == customColour
                && coloured.eventColourForTest (events[1]) == customColour
                && coloured.eventColourForTest (events.back()) == juce::Colours::black;
            const auto paletteIdentity = document.identity();
            const bool badPaletteRefused = ! lab->setInstrumentColoursForTest ("12:#123456, 12:#abcdef")
                && ! lab->setInstrumentColoursForTest ("12:#abcd") && document.identity() == paletteIdentity;
            const bool paletteReloaded = document.saveToText (text, error) && reopened.loadFromText (text, error)
                && reopened.identity() == paletteIdentity
                && reopened.composition().instrumentColours == document.composition().instrumentColours;
            const bool paletteCleared = lab->setInstrumentColoursForTest ("")
                && document.composition().instrumentColours.empty() && document.identity() == identity
                && coloured.eventColourForTest (events.front()) == instrumentColour (12)
                && document.undo() && document.identity() == paletteIdentity
                && document.undo() && document.identity() == identity;
            const bool paletteOk = customApplied && badPaletteRefused && paletteReloaded && paletteCleared;
            if (! paletteOk)
                std::cout << "FAIL custom instrument colours: applied=" << customApplied << " refused=" << badPaletteRefused
                          << " reloaded=" << paletteReloaded << " cleared=" << paletteCleared << '\n';
            ok = ok && paletteOk;
            const bool undone = document.undo() && document.identity() == before
                && document.composition().voiceInstruments.empty();
            const bool instrumentOk = assigned && grouped && refused && reloaded && undone;
            if (! instrumentOk)
                std::cout << "FAIL instrument groups: " << error << " assigned=" << assigned
                          << " grouped=" << grouped << " refused=" << refused
                          << " reloaded=" << reloaded << " undone=" << undone << '\n';
            ok = ok && instrumentOk;

            std::cout << (ok ? "score colours: palettes, dynamics, filters, custom instrument colours and redraw shortcuts"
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
        if (midiImportCheck >= 0)
        {
            if (! requireCheckFixture (args, midiImportCheck))
                return;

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

            upic::GuerreroDocument history;
            history.setComposition (composition);
            bool historyOk = true;
            std::string historyError;
            const double t14 = now();
            for (int i = 0; i < 20 && historyOk; ++i)
                historyOk = history.editComposition ([i] (auto& state, auto&)
                    {
                        state.name = "profile " + std::to_string (i);
                        return true;
                    }, historyError, "Profile edit");
            const double t15 = now();

#if JUCE_WINDOWS
            const auto peakAfter = processPeakWorkingSet();
#else
            const auto peakAfter = (juce::int64) 0;
#endif
            const bool ok = generated.success && rendered.success && midi.success
                && xml.success && saved.success && loaded.success && modulated
                && condensed.success && reduced.success && historyOk && history.undoCount() == 20;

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
                          << condensed.error << reduced.error << historyError << '\n';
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

            source.setBuffer (samples, 2, 44100.0, true);
            source.setNextReadPosition (3);
            source.getNextAudioBlock (info);
            ok = ok && source.isLooping() && ! source.isFinished()
                && source.getNextReadPosition() == 1
                && block.getSample (0, 0) == 7.0f && block.getSample (1, 0) == 8.0f
                && block.getSample (0, 1) == 1.0f && block.getSample (1, 1) == 2.0f;
            {
                guerrero::Composition colours;
                for (int i = 0; i < 3; ++i)
                {
                    guerrero::MusicalEvent note;
                    note.id = i + 1;
                    note.voiceId = 1;
                    note.materialId = i;
                    note.startTime = {i, 1};
                    note.duration = {1, 1};
                    note.pitch = guerrero::QuarterTonePitch {80};
                    note.chord.push_back (guerrero::QuarterTonePitch {94});
                    note.dynamics = 0.6;
                    (i == 2 ? colours.secondLayer : colours.events).push_back (note);
                }
                upic::GuerreroDocument doc;
                doc.setComposition (colours);
                auto lab = std::make_unique<CompositionLabComponent>();
                lab->setStandalonePlayback (false);
                lab->setDocument (&doc);
                bool playing = false;
                int heard = 0;
                lab->onPlaybackState = [&] { return CompositionLabComponent::PlaybackStatus {playing}; };
                lab->onStopRequested = [&] { playing = false; };
                lab->onPlayRequested = [&] { heard = 7; playing = ! playing; };
                lab->onAuditionRequested = [&] (const guerrero::Composition& clip, auto, bool)
                {
                    guerrero::OfflineRenderOptions options;
                    options.tailSeconds = 0.0; // Each third must span exactly one beat.
                    const auto audio = guerrero::renderComposition (clip, options);
                    ok &= audio.success && ! audio.samples.empty();
                    for (int i = 0; i < 3; ++i)
                    {
                        const auto begin = audio.samples.begin() + audio.samples.size() * i / 3;
                        const auto end = audio.samples.begin() + audio.samples.size() * (i + 1) / 3;
                        if (std::any_of (begin, end, [] (float s) { return std::abs (s) > 1e-5f; }))
                            heard |= 1 << i;
                    }
                    playing = true;
                    return juce::String();
                };
                for (int mask = 1; mask <= 7; ++mask)
                {
                    std::set<guerrero::MaterialId> muted;
                    for (int i = 0; i < 3; ++i)
                        if ((mask & (1 << i)) == 0)
                            muted.insert (i);
                    heard = 0;
                    ok &= lab->setMutedMaterials (muted);
                    ok &= ! lab->setMutedMaterials ({0, 1, 2});
                    lab->togglePlayback();
                    if (! playing || heard != mask)
                        std::cout << "FAIL material playback expected " << mask << " heard " << heard << '\n';
                    ok &= playing && heard == mask;
                    lab->togglePlayback();
                    ok &= ! playing;
                }
                ok &= doc.composition().events[0].dynamics == 0.6
                   && doc.composition().secondLayer[0].dynamics == 0.6;
            }
            guerrero::Composition score;
            score.tempoMap = {{{4, 1}, 60.0}, {{0, 1}, 120.0}, {{4, 1}, 90.0}};
            guerrero::MusicalEvent event;
            event.id = 1;
            event.startTime = {5, 1};
            event.duration = {3, 1};
            event.pitch = guerrero::QuarterTonePitch {72};
            score.events.push_back (event);
            ScoreView scoreView;
            scoreView.setSize (640, 380);
            scoreView.setComposition (&score);
            scoreView.setShowDurationOverview (true);
            scoreView.setPlayheadSeconds (guerrero::secondsAtBeat (score, 5.0));
            const auto initialX = scoreView.playheadXForTest();
            scoreView.zoomTime (0.75);
            scoreView.panTime (0.1);
            const auto movedX = scoreView.playheadXForTest();
            const auto overview = scoreView.durationOverviewBoundsForTest().toNearestInt();
            const auto snapshot = scoreView.createComponentSnapshot (scoreView.getLocalBounds());
            const auto playheadColour = juce::Colour (0xffffa040);
            const bool aligned = std::abs (initialX - movedX) > 1.0f
                && std::abs (movedX - scoreView.eventBounds (0).getX()) < 0.01f
                && (int) movedX >= overview.getX() && (int) movedX < overview.getRight()
                && snapshot.getPixelAt ((int) movedX, overview.getY() + 2) == playheadColour
                && snapshot.getPixelAt ((int) movedX, overview.getBottom() + 16) == playheadColour;
            if (! aligned)
                std::cout << "FAIL score playhead alignment after tempo changes, zoom and pan "
                          << initialX << ' ' << movedX << ' ' << scoreView.eventBounds (0).getX()
                          << " overview " << overview.toString()
                          << '\n';
            ok = ok && aligned;
            scoreView.setPlotPointerForTest ({movedX, (float) overview.getCentreY()});
            bool pointerTime = scoreView.pointerTimeText().isEmpty();
            scoreView.setShowPointerTime (true);
            pointerTime = pointerTime && scoreView.pointerTimeText() == "m2  4/4  0:02.667  90 BPM";
            scoreView.setMeasureBarBelowScore (true);
            scoreView.setPlotPointerForTest ({movedX, 320.0f});
            pointerTime = pointerTime && scoreView.pointerTimeText() == "m2  4/4  0:02.667  90 BPM";
            scoreView.setPlayheadSeconds (2.0);
            const auto markerX = scoreView.playheadXForTest();
            scoreView.setPlotPointerForTest ({markerX - 1.0f, 320.0f});
            pointerTime = pointerTime && scoreView.pointerTimeText().endsWith ("  120 BPM");
            scoreView.setPlotPointerForTest ({markerX, 320.0f});
            pointerTime = pointerTime && scoreView.pointerTimeText() == "m2  4/4  0:02.000  90 BPM";
            score.tempoMap.back().bpm = 96.125;
            scoreView.setComposition (&score);
            scoreView.setPlayheadSeconds (2.0);
            scoreView.setPlotPointerForTest ({scoreView.playheadXForTest(), 160.0f});
            pointerTime = pointerTime && scoreView.pointerTimeText() == "m2  4/4  0:02.000  96.125 BPM";
            scoreView.setPlotPointerForTest ({movedX, 379.0f});
            pointerTime = pointerTime && scoreView.pointerTimeText().isEmpty();
            if (! pointerTime)
                std::cout << "FAIL tempo-aware pointer time in duration overview and measure bar\n";
            ok = ok && pointerTime;
            std::cout << (ok ? "playback: seek, cursor, silence at the end, reset and repeat"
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

            upic::GuerreroDocument history;
            std::string label, error;
            bool ok = ! history.canUndo() && ! history.canRedo() && ! history.undo (label);
            history.setComposition (guerrero::Composition {});
            const auto initialIdentity = history.identity();
            const auto addEvent = [&] (guerrero::EventId id, const std::string& editLabel)
            {
                return history.editComposition ([&] (auto& current, auto&)
                    {
                        current.events.push_back (makeEvent (id));
                        return true;
                    }, error, editLabel);
            };
            ok = ok && addEvent (1, "generate") && history.canUndo() && ! history.canRedo()
                && history.undoCount() == 1
                && history.nextUndoLabel() == "generate";

            ok = ok && history.undo (label)
                && history.identity() == initialIdentity && history.composition().events.empty() && label == "generate"
                && history.canRedo() && history.redoCount() == 1
                && history.nextRedoLabel() == "generate";

            ok = ok && history.redo (label)
                && history.composition().events.size() == 1 && label == "generate"
                && history.undoCount() == 1 && ! history.canRedo();

            ok = ok && history.undo (label) && history.composition().events.empty()
                && addEvent (2, "second") && ! history.canRedo() && history.undoCount() == 1;

            for (int i = 0; i < 41 && ok; ++i)
                ok = addEvent ((guerrero::EventId) (3 + i), "step " + std::to_string (i));
            ok = ok && history.undoCount() == 40 && history.nextUndoLabel() == "step 40";
            int steps = 0;
            while (history.undo (label))
                ++steps;
            ok = ok && steps == 40 && history.composition().events.size() == 2
                && history.nextRedoLabel() == "step 1";

            history.clear();
            ok = ok && ! history.hasDocument() && ! history.canUndo() && ! history.canRedo();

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
        check (panel.setParameterList ("cantorInitiator", {"0,1", "1,0"})
                   && panel.setParameterList ("cantorGenerator", {"0,0", "0.5,0.25", "1,1"})
                   && panel.setParameterNumber ("iterations", 2)
                   && panel.setParameterChoice ("cantorMode", "curves"),
               "cantor accepts initiating and generator curves");
        const auto* substituted = panel.previewEvents();
        check (substituted != nullptr && substituted->size() == 4
                   && (*substituted)[1].startTime == guerrero::RationalBeatTime (1, 1)
                   && (*substituted)[1].duration == guerrero::RationalBeatTime (1, 1)
                   && (*substituted)[0].pitch == guerrero::QuarterTonePitch::fromHz (440.0)
                   && (*substituted)[1].pitch == guerrero::QuarterTonePitch::fromHz (220.0 * std::pow (2.0, 0.9375))
                   && (*substituted)[3].pitch == guerrero::QuarterTonePitch::fromHz (220.0 * std::pow (2.0, 0.5625)),
               "cantor fits the generator recursively into descending segments");
        const auto cantorPitchHash = panel.previewHashForTest();
        bool cantorWorkOk = false;
        if (auto* work = findLabButton (panel, "Work curve..."))
        {
            work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& view = *dialog->getContentComponent();
                auto* previous = findLabButton (view, "Previous");
                auto* next = findLabButton (view, "Next");
                juce::Label* stage = nullptr;
                juce::Label* segments = nullptr;
                for (auto* child : view.getChildren())
                {
                    if (auto* label = dynamic_cast<juce::Label*> (child))
                    {
                        if (label->getName() == "Cantor iteration") stage = label;
                        if (label->getName() == "Cantor curve status") segments = label;
                    }
                }
                if (previous != nullptr && next != nullptr && stage != nullptr && segments != nullptr)
                {
                    cantorWorkOk = stage->getText() == "Iteration 2" && segments->getText() == "4 segments";
                    previous->onClick();
                    cantorWorkOk = cantorWorkOk && stage->getText() == "Iteration 1"
                        && segments->getText() == "2 segments";
                    previous->onClick();
                    cantorWorkOk = cantorWorkOk && stage->getText() == "Initiating curve"
                        && segments->getText() == "1 segment" && ! previous->isEnabled();
                    next->onClick();
                    cantorWorkOk = cantorWorkOk && segments->getText() == "2 segments";
                }
                dialog->exitModalState (0);
            }
        }
        check (cantorWorkOk && panel.previewHashForTest() == cantorPitchHash,
               "cantor work view steps through curves independently of score preview");
        bool initiatingReading = false;
        if (auto* work = findLabButton (panel, "Work curve..."))
        {
            work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& view = *dialog->getContentComponent();
                auto* previous = findLabButton (view, "Previous");
                auto* use = findLabButton (view, "Use this iteration");
                if (previous != nullptr && use != nullptr)
                {
                    previous->onClick();
                    previous->onClick();
                    use->onClick();
                    const auto* notes = panel.previewEvents();
                    initiatingReading = ! dialog->isCurrentlyModal()
                        && panel.getParameterNumberForTest ("iterations") == 0
                        && notes != nullptr && notes->size() == 1
                        && notes->front().duration == guerrero::RationalBeatTime (4, 1)
                        && notes->front().pitch == guerrero::QuarterTonePitch::fromHz (440.0);
                }
                if (dialog->isCurrentlyModal())
                    dialog->exitModalState (0);
            }
        }
        check (initiatingReading && panel.setParameterNumber ("iterations", 2)
                    && panel.previewHashForTest() == cantorPitchHash,
               "cantor uses the initiating stage as the score reading and restores the original generation");
        check (panel.setParameterNumber ("cantorDynamicsIterations", 1)
                   && panel.setParameterList ("cantorDynamicsInitiator", {"0,0.25", "1,1"})
                   && panel.setParameterList ("cantorDynamicsGenerator", {"0,0", "0.5,0.25", "1,1"})
                   && panel.setParameterBoolean ("cantorDynamicsLayer", true),
               "cantor accepts an independent dynamics curve");
        const auto* layered = panel.previewEvents();
        check (layered != nullptr && layered->size() == 4
                   && (*layered)[1].startTime == guerrero::RationalBeatTime (1, 1)
                   && (*layered)[1].pitch == guerrero::QuarterTonePitch::fromHz (220.0 * std::pow (2.0, 0.9375))
                   && std::abs ((*layered)[0].dynamics - 0.2) < 1e-9
                   && std::abs ((*layered)[1].dynamics - 0.275) < 1e-9
                   && std::abs ((*layered)[3].dynamics - 0.575) < 1e-9,
               "cantor interpolates the dynamics curve at the pitch curve's onsets");
        const auto layeredHash = panel.previewHashForTest();
        bool cantorOverlayOk = false;
        if (auto* work = findLabButton (panel, "Work curve..."))
        {
            work->onClick();
            if (auto* dialog = dynamic_cast<juce::DialogWindow*> (
                    juce::ModalComponentManager::getInstance()->getModalComponent (0)))
            {
                auto& view = *dialog->getContentComponent();
                auto* overlay = findLabButton (view, "Overlay dynamics curve");
                auto* previous = findLabButton (view, "Previous");
                if (overlay != nullptr && previous != nullptr && overlay->isEnabled())
                {
                    const juce::Rectangle<int> plot (16, 50, 508, 250);
                    const auto containsOverlay = [&]
                    {
                        const auto image = view.createComponentSnapshot (plot);
                        for (int y = 0; y < image.getHeight(); ++y)
                            for (int x = 0; x < image.getWidth(); ++x)
                            {
                                const auto pixel = image.getPixelAt (x, y);
                                if (pixel.getRed() > 175 && pixel.getGreen() > 112 && pixel.getBlue() < 130)
                                    return true;
                            }
                        return false;
                    };
                    cantorOverlayOk = ! containsOverlay();
                    overlay->setToggleState (true, juce::sendNotificationSync);
                    cantorOverlayOk = cantorOverlayOk && containsOverlay();
                    previous->onClick();
                    cantorOverlayOk = cantorOverlayOk && containsOverlay();
                    overlay->setToggleState (false, juce::sendNotificationSync);
                    cantorOverlayOk = cantorOverlayOk && ! containsOverlay();
                }
                dialog->exitModalState (0);
            }
        }
        check (cantorOverlayOk && panel.previewHashForTest() == layeredHash,
               "cantor work view compares pitch and dynamics without changing the score preview");
        check (panel.setParameterText ("cantorRotations", "0; 180")
                   && panel.setParameterText ("cantorDynamicsRotations", "180"),
               "cantor accepts independent rotation sequences");
        const auto* rotated = panel.previewEvents();
        check (rotated != nullptr && rotated->size() == 4
                   && (*rotated)[1].startTime == guerrero::RationalBeatTime (1, 1)
                   && (*rotated)[1].pitch == guerrero::QuarterTonePitch::fromHz (220.0 * std::pow (2.0, 0.8125))
                   && std::abs ((*rotated)[1].dynamics - 0.425) < 1e-9,
               "cantor rotates each layer in the specified generation");
        {
            const auto savedHash = panel.previewHashForTest();
            juce::TemporaryFile settings (".json");
            auto restored = std::make_unique<GeneratorLabPanel>();
            restored->selectGenerator ("cantor-set");
            const auto* settingsButton = findLabButton (panel, juce::String (L"Settings\u2026"));
            bool cantorSettingsOk = settingsButton != nullptr && settingsButton->isVisible()
                && panel.saveGeneratorSettingsForTest (settings.getFile())
                && restored->loadGeneratorSettingsForTest (settings.getFile())
                && restored->previewHashForTest() == savedHash
                && restored->getParameterListForTest ("cantorDynamicsInitiator")
                    == juce::StringArray {"0,0.25", "1,1"};
            const auto saved = settings.getFile().loadFileAsString();
            auto invalid = juce::JSON::parse (saved);
            if (auto* values = invalid["parameters"].getDynamicObject())
                values->setProperty ("cantorDynamicsGenerator", "0,0;1,0");
            else
                cantorSettingsOk = false;
            cantorSettingsOk = cantorSettingsOk && settings.getFile().replaceWithText (juce::JSON::toString (invalid))
                && ! restored->loadGeneratorSettingsForTest (settings.getFile())
                && restored->statusTextForTest().contains ("Dynamics curve")
                && restored->previewHashForTest() == savedHash;
            check (cantorSettingsOk, "cantor restores both saved curve layers and rejects a malformed dynamics curve");
        }
        check (panel.setParameterText ("cantorRotations", "90")
                   && panel.statusTextForTest().contains ("0 or 180 degrees")
                   && panel.setParameterText ("cantorRotations", "0"),
               "cantor rejects unsupported rotations and accepts a corrected sequence");
        check (panel.setParameterText ("cantorDynamicsRotations", "0")
                   && panel.setParameterChoice ("cantorDynamicsFit", "diagonal"),
               "cantor accepts local diagonal fit for the dynamics layer");
        const auto* diagonalDynamics = panel.previewEvents();
        check (diagonalDynamics != nullptr && diagonalDynamics->size() == 4
                   && std::abs ((*diagonalDynamics)[1].dynamics - 0.8 / 3.0) < 1e-9,
               "cantor samples levels from the locally rotated dynamics curve");
        check (panel.setParameterList ("cantorDynamicsGenerator", {"0,0", "1,0"})
                   && panel.statusTextForTest().contains ("Dynamics curve: Use increasing x,y pairs")
                   && panel.setParameterBoolean ("cantorDynamicsLayer", false)
                   && panel.previewHashForTest() == cantorPitchHash,
               "cantor reports invalid dynamics rows and restores constant dynamics when disabled");
        check (panel.setParameterList ("cantorGenerator", {"0,0", "0.5,0.25", "1,0"})
                   && panel.statusTextForTest().contains ("Use increasing x,y pairs in 0..1 for the generator curve"),
               "cantor rejects a generator curve with the wrong endpoint");
        check (panel.setParameterList ("cantorInitiator", {"0,1", "0.125,0", "1,1"})
                   && panel.setParameterList ("cantorGenerator", {"0,0", "0.25,0.75", "1,1"})
                   && panel.setParameterNumber ("iterations", 1)
                   && panel.setParameterChoice ("cantorFit", "diagonal"),
               "cantor accepts local diagonal fit for the pitch layer");
        const auto* folded = panel.previewEvents();
        check (folded != nullptr && folded->size() == 4
                   && (*folded)[0].duration == guerrero::RationalBeatTime (5, 4)
                   && (*folded)[1].startTime == guerrero::RationalBeatTime (1, 2)
                   && (*folded)[1].duration == guerrero::RationalBeatTime (3, 4)
                   && (*folded)[1].pitch == guerrero::QuarterTonePitch::fromHz (220.0)
                   && (*folded)[2].startTime == (*folded)[1].startTime,
               "cantor preserves overlapping score spans from a backward diagonal segment");
        check (panel.setParameterList ("cantorInitiator", {"0,0.25", "0.5,1", "1,0.5"})
                   && panel.setParameterChoice ("cantorGeneratorSource", "initiator")
                   && panel.setParameterChoice ("cantorFit", "positive")
                   && panel.setParameterList ("cantorDynamicsInitiator", {"0,0.2", "0.5,0.5", "1,0.75"})
                   && panel.setParameterChoice ("cantorDynamicsGeneratorSource", "initiator")
                   && panel.setParameterChoice ("cantorDynamicsFit", "rectangle")
                   && panel.setParameterBoolean ("cantorDynamicsLayer", true)
                   && panel.setParameterNumber ("cantorTerminalDuration", 0.5)
                   && panel.setParameterBoolean ("cantorAppendTerminal", true),
               "cantor can reuse both initiating curves and append a final note");
        const auto* selfSubstituted = panel.previewEvents();
        check (selfSubstituted != nullptr && selfSubstituted->size() == 5
                   && (*selfSubstituted)[2].pitch == guerrero::QuarterTonePitch::fromHz (220.0 * std::sqrt (2.0))
                   && selfSubstituted->back().startTime == guerrero::RationalBeatTime (4, 1)
                   && selfSubstituted->back().duration == guerrero::RationalBeatTime (1, 2)
                   && selfSubstituted->back().pitch == (*selfSubstituted)[2].pitch
                   && std::abs (selfSubstituted->back().dynamics - 0.6) < 1e-9,
               "cantor appends the endpoint pitch and final dynamics after the generated span");
        check (panel.setParameterList ("cantorInitiator", {"0,0", "1,1"})
                   && panel.setParameterList ("cantorGenerator", {"0,0", "0.25,0.5", "0.75,0.5", "1,1"})
                   && panel.setParameterChoice ("cantorGeneratorSource", "separate")
                   && panel.setParameterChoice ("cantorFit", "rectangle")
                   && panel.setParameterBoolean ("cantorAppendTerminal", false)
                   && panel.setParameterBoolean ("cantorDynamicsLayer", false)
                   && panel.setParameterNumber ("cantorGlobalRotation", -90)
                   && panel.setParameterNumber ("cantorAttackDuration", 0.5)
                   && panel.setParameterChoice ("cantorScoreReading", "impacts"),
               "cantor exposes global rotation and the X onset reading");
        const auto* rotatedImpacts = panel.previewEvents();
        check (rotatedImpacts != nullptr && rotatedImpacts->size() == 2
                   && rotatedImpacts->back().chord.size() == 1
                   && rotatedImpacts->back().startTime == guerrero::RationalBeatTime (2, 1)
                   && rotatedImpacts->back().duration == guerrero::RationalBeatTime (1, 2),
               "cantor previews rotated pitches as a chord at a shared onset");
        check (panel.setParameterNumber ("cantorGlobalRotation", 0)
                   && panel.setParameterChoice ("cantorScoreReading", "durations"),
               "cantor exposes X durations and Y pitches");
        const auto* durationReading = panel.previewEvents();
        check (durationReading != nullptr && durationReading->size() == 3
                   && (*durationReading)[1].startTime == guerrero::RationalBeatTime (1, 960)
                   && durationReading->back().startTime + durationReading->back().duration
                       == guerrero::RationalBeatTime (4, 1),
               "cantor previews X durations while preserving the total span");

        auto cantorCapture = std::make_unique<GeneratorLabPanel>();
        cantorCapture->selectGenerator ("cantor-set");
        std::vector<guerrero::MusicalEvent> curveNotes (3);
        curveNotes[0].startTime = {5, 2};
        curveNotes[1].startTime = {3, 1};
        curveNotes[2].startTime = {9, 2};
        curveNotes[0].pitch = guerrero::QuarterTonePitch {80};
        curveNotes[1].pitch = guerrero::QuarterTonePitch {72};
        curveNotes[2].pitch = guerrero::QuarterTonePitch {76};
        curveNotes[0].dynamics = 0.25;
        curveNotes[1].dynamics = 0.75;
        curveNotes[2].dynamics = 0.5;
        cantorCapture->getSelectedScoreEvents = [&curveNotes] { return curveNotes; };
        if (auto* capture = findLabButton (*cantorCapture, "From score"))
        {
            capture->onClick();
            const juce::StringArray expected {"0,1", "0.25,0", "1,0.5"};
            check (cantorCapture->getParameterListForTest ("cantorInitiator") == expected
                       && cantorCapture->getParameterChoiceTextForTest ("cantorMode") == "Curve substitution",
                   "cantor captures a score selection as normalized initiating points");
            curveNotes[0].chord.push_back (guerrero::QuarterTonePitch {84});
            capture->onClick();
            check (cantorCapture->getParameterListForTest ("cantorInitiator") == expected
                       && cantorCapture->statusTextForTest().contains ("Select a single pitch"),
                   "cantor refuses ambiguous pitch input without replacing the curve");
        }
        else
            check (false, "cantor exposes score selection capture");
        std::string dynamicsRows;
        using Cantor = guerrero::generator::CantorSetGenerator;
        check (Cantor::captureCurve (curveNotes, Cantor::Layer::Dynamics, Cantor::Input::Generator, dynamicsRows).empty()
                   && dynamicsRows == "0,0;0.25,0.25;0.375,0.75;0.75,0.5;1,1",
               "cantor captures existing dynamics and fits generator anchors around the score samples");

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
        check (panel.validateGrammarForTest (true) == "Rules are valid."
                   && panel.validateGrammarForTest (false) == "Expanded axiom is valid.",
               "l-system reports successful rules and axiom validation");
        check (panel.setParameterList ("rules", {"F=F", "F=FF"})
                   && panel.validateGrammarForTest (true).contains ("rule 2")
                   && panel.setParameterList ("rules", {})
                   && panel.setParameterText ("axiom", "F]")
                   && panel.validateGrammarForTest (false).contains ("expanded symbol 2"),
               "l-system reports which rule or axiom symbol failed");
        check (panel.setParameterText ("axiom", "F")
                   && panel.setParameterBoolean ("seedFromDocument", true)
                   && panel.statusTextForTest().contains ("needs pitched events"),
               "l-system refuses score seeding without pitched events");
        check (panel.setParameterBoolean ("seedFromDocument", false)
                   && panel.setParameterList ("manualSeedPoints", {"3, 83", "7/3,80", "14/6,80"})
                   && panel.setParameterNumber ("startBeat", 1),
               "l-system accepts manual integer and fractional seed beats");
        const auto* manual = panel.previewEvents();
        check (manual != nullptr && manual->size() == 2
                   && (*manual)[0].startTime == guerrero::RationalBeatTime (10, 3)
                   && (*manual)[0].pitch == guerrero::QuarterTonePitch {80}
                   && (*manual)[1].startTime == guerrero::RationalBeatTime (4, 1)
                   && (*manual)[1].pitch == guerrero::QuarterTonePitch {83},
               "manual seed points deduplicate and apply the start offset");
        juce::TemporaryFile manualSettings (".json");
        const auto manualHash = panel.previewHashForTest();
        check (panel.saveGeneratorSettingsForTest (manualSettings.getFile())
                   && panel.setParameterList ("manualSeedPoints", {"1/0,72"})
                   && panel.statusTextForTest().contains ("manual seed point")
                   && panel.loadGeneratorSettingsForTest (manualSettings.getFile())
                   && panel.previewHashForTest() == manualHash,
               "manual seeds validate and replay from a saved recipe");
        const auto older = juce::JSON::parse (manualSettings.getFile().loadFileAsString());
        if (auto* values = older["parameters"].getDynamicObject())
            values->removeProperty ("manualSeedPoints");
        check (manualSettings.getFile().replaceWithText (juce::JSON::toString (older))
                   && panel.loadGeneratorSettingsForTest (manualSettings.getFile())
                   && panel.getParameterListForTest ("manualSeedPoints").isEmpty(),
               "older L-system recipes supply defaults for missing newer controls");
        check (panel.setParameterList ("manualSeedPoints", {"1/0,72"})
                   && panel.setParameterNumber ("startBeat", 0)
                   && panel.setParameterBoolean ("seedFromDocument", true),
               "score seeding can override a manual seed list");
        guerrero::Composition seedScore;
        guerrero::MusicalEvent seedNote;
        seedNote.id = 1;
        seedNote.voiceId = 1;
        seedNote.startTime = guerrero::RationalBeatTime (7, 3);
        seedNote.duration = guerrero::RationalBeatTime (1, 1);
        seedNote.pitch = guerrero::QuarterTonePitch {80};
        seedNote.chord = {guerrero::QuarterTonePitch {87}};
        seedScore.events.push_back (seedNote);
        panel.setComposition (&seedScore);
        panel.flushPreviewForTest();
        const auto* seeded = panel.previewEvents();
        check (seeded != nullptr && seeded->size() == 2
                   && (*seeded)[0].startTime == seedNote.startTime
                   && (*seeded)[0].pitch == seedNote.pitch
                   && (*seeded)[1].pitch == seedNote.chord.front(),
               "l-system score toggle seeds the preview from the loaded document");
        panel.setParameterList ("manualSeedPoints", {});
        panel.setComposition (nullptr);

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
        if (args.contains ("--grace-check"))
        {
            guerrero::Composition source;
            source.name = "Grace note check";
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.startTime = guerrero::RationalBeatTime (1, 1);
            event.duration = guerrero::RationalBeatTime (1, 1);
            event.pitch = guerrero::QuarterTonePitch {80};
            source.events.push_back (event);
            event.id = 2;
            event.pitch = guerrero::QuarterTonePitch {82};
            source.events.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            lab->setSize (1280, 800);
            const auto priorUndoCount = document.undoCount();
            bool ok = lab->selectEventInScoreForTest (false, 0);
            lab->makeSelectedGraceNotesForTest();
            const auto& ornament = document.composition().events.front();
            ok = ok && ornament.isGraceNote()
                 && ornament.duration == guerrero::RationalBeatTime (0, 1)
                 && document.undoCount() == priorUndoCount + 1;

            auto& score = lab->scoreViewForTest();
            const auto bounds = score.eventBounds (0).toNearestInt();
            const auto principal = score.eventBounds (1);
            const auto shown = score.createComponentSnapshot (score.getLocalBounds());
            score.setShowGraceNotes (false);
            const auto hidden = score.createComponentSnapshot (score.getLocalBounds());
            ok = ok && ! bounds.isEmpty() && score.eventBounds (0).isEmpty()
                 && score.eventBounds (1) == principal;
            bool foundInk = false;
            for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
                for (int x = bounds.getX(); x < bounds.getRight(); ++x)
                    foundInk |= shown.getPixelAt (x, y) != hidden.getPixelAt (x, y);

            lab->undoDocument();
            ok = ok && foundInk && document.undoCount() == priorUndoCount
                 && ! document.composition().events.front().isGraceNote()
                 && document.composition().events.front().duration == source.events.front().duration;
            std::cout << (ok ? "grace notes: create, draw, hide and undo"
                             : "FAIL grace note creation, rendering or undo") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--eraser-check"))
        {
            using Mode = CompositionLabComponent::EraseMode;
            using guerrero::PhraseKind;
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Eraser check";
            source.meters = {{0, 3, 4}, {1, 5, 8}};
            source.phrases = {{1, PhraseKind::Architectural, "Form", 0, 3},
                              {2, PhraseKind::Articulation, "Phrase", 0, 3}};
            for (int i = 0; i < 4; ++i)
            {
                guerrero::MusicalEvent event;
                event.id = i + 1;
                event.voiceId = i == 3 ? 2 : 1;
                event.materialId = i == 0 ? 8 : 7;
                event.startTime = RationalBeatTime (i == 0 ? 0 : 3, 1);
                event.duration = RationalBeatTime (i == 2 ? 0 : 1, 1);
                event.pitch = guerrero::QuarterTonePitch {80 + i};
                event.dynamics = i == 1 ? 0.5 : 0.9;
                event.articulation = 3;
                event.flags = 0x40000002u;
                if (i == 2)
                    event.notationFlags = guerrero::MusicalEvent::kFlagGraceNote;
                source.events.push_back (event);
            }
            auto orphan = source.events[2];
            orphan.startTime = RationalBeatTime (8, 1);
            source.secondLayer.push_back (orphan);
            guerrero::Segmentation segment;
            segment.id = 1;
            segment.name = "Pour";
            segment.sourceDuration = RationalBeatTime (4, 1);
            segment.destinationStart = RationalBeatTime (8, 1);
            segment.pouredEventIds = {orphan.id};
            source.segmentations.push_back (segment);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            const auto priorUndoCount = document.undoCount();
            auto& scoreView = lab->scoreViewForTest();
            scoreView.setSize (680, 300);
            scoreView.setShowTempi (false);
            scoreView.setShowDynamics (true);
            const auto renderMarks = [&]
            {
                return scoreView.createComponentSnapshot ({8, 8, 664, 18}, true, 1.0f,
                                                          juce::SoftwareImageType {});
            };
            const auto beforeMarks = renderMarks();
            bool ok = lab->selectEventInScoreForTest (false, 1)
                      && lab->eraseSelectedForTest (Mode::Dynamics);
            const auto afterMarks = renderMarks();
            scoreView.setShowDynamics (false);
            const auto hiddenMarks = renderMarks();
            scoreView.setShowDynamics (true);
            bool rulerChanged = false;
            bool rulerVisible = false;
            for (int y = 0; y < 15; ++y)
                for (int x = 0; x < beforeMarks.getWidth(); ++x)
                {
                    const auto drawn = beforeMarks.getPixelAt (x, y).getRed() > 125;
                    const auto after = afterMarks.getPixelAt (x, y).getRed() > 125;
                    rulerChanged |= drawn && ! after;
                    rulerVisible |= after && hiddenMarks.getPixelAt (x, y).getRed() <= 125;
                }
            if (! rulerChanged || ! rulerVisible)
                std::cout << "FAIL score dynamics ruler visibility or erasure\n";
            ok = ok && rulerChanged && rulerVisible;
            const auto saved = guerrero::saveComposition (document.composition());
            const auto reloaded = saved.success ? guerrero::loadComposition (saved.text)
                                                : guerrero::CompositionLoadResult{};
            const auto originalXml = guerrero::exportCompositionMusicXml (source);
            const auto editedXml = guerrero::exportCompositionMusicXml (document.composition());
            const auto beforeMidi = guerrero::exportCompositionMidi (source);
            const auto afterMidi = guerrero::exportCompositionMidi (document.composition());
            ok = ok && reloaded.success && ! reloaded.composition.events[1].hasDynamicMark()
                 && reloaded.composition.events[0].hasDynamicMark()
                 && reloaded.composition.events[1].dynamics == source.events[1].dynamics
                 && originalXml.success && editedXml.success
                 && originalXml.text.find ("<mp/>") != std::string::npos
                 && editedXml.text.find ("<mp/>") == std::string::npos
                 && beforeMidi.success && afterMidi.success && beforeMidi.bytes == afterMidi.bytes;

            ok = ok && lab->eraseSelectedForTest (Mode::Articulations)
                 && document.composition().events[1].articulation == 0
                 && document.composition().events[0].articulation == source.events[0].articulation
                 && document.composition().events[1].flags == source.events[1].flags;
            ok = ok && lab->eraseSelectedForTest (Mode::ArchitecturalPhrases);
            const auto& phrases = document.composition().phrases;
            ok = ok && phrases.size() == 3
                 && phrases[0].kind == PhraseKind::Architectural && phrases[0].endMeasure == 1
                 && phrases[1].kind == PhraseKind::Architectural && phrases[1].startMeasure == 2
                 && phrases[2].kind == PhraseKind::Articulation && phrases[2].endMeasure == 3;
            ok = ok && lab->eraseSelectedForTest (Mode::WholePhrases) && phrases.size() == 2;

            ok = ok && lab->selectEventInScoreForTest (false, 2, true)
                 && lab->selectEventInScoreForTest (true, 0, true)
                 && lab->eraseSelectedForTest (Mode::GraceNotes)
                 && document.composition().events.size() == 3
                 && document.composition().secondLayer.empty()
                 && document.composition().segmentations.front().pouredEventIds.empty();

            ok = ok && lab->selectEventInScoreForTest (false, 0)
                 && lab->selectEventInScoreForTest (false, 1, true)
                 && lab->selectEventInScoreForTest (false, 2, true);
            const auto filterUndoCount = document.undoCount();
            ok = ok && ! lab->eraseSelectedForTest (Mode::FilteredEvents, "2", "7x")
                 && document.undoCount() == filterUndoCount
                 && lab->eraseSelectedForTest (Mode::FilteredEvents, "2", "7")
                 && document.composition().events.size() == 2
                 && document.composition().events[0].id == 1
                 && document.composition().events[1].id == 2;

            const bool sixSteps = document.undoCount() == priorUndoCount + 6;
            for (int i = 0; i < 6 && document.undoCount() > priorUndoCount; ++i)
                lab->undoDocument();
            const auto original = guerrero::saveComposition (source);
            const auto restored = guerrero::saveComposition (document.composition());
            ok = ok && sixSteps && original.success && restored.success && original.text == restored.text;
            ok = checkDynamicsEditing() && ok;
            std::cout << (ok ? "eraser: independent attributes, phrase spans, filters, reload and undo"
                             : "FAIL scoped eraser check") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--slot-edit-check"))
        {
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Slot edit check";
            source.meters = {{0, 3, 4}, {1, 5, 8}};
            source.rhythmGrids = {{2, {{0, {4, 5, 4}}, {1, {6, 4, 8, 4, 4}}}}};
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.pitch = guerrero::QuarterTonePitch {80};
            event.duration = RationalBeatTime (1, 1);
            source.events.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            lab->setSize (1280, 800);
            auto& score = lab->scoreViewForTest();
            const auto priorUndoCount = document.undoCount();
            const auto original = guerrero::saveComposition (source);
            const auto otherVoice = score.positionForSlot (1, 19);
            const auto endSlot = score.positionForSlot (2, 20);
            const auto addressed = score.positionAtBeat (2, RationalBeatTime (41, 12));
            bool ok = otherVoice && otherVoice->start == RationalBeatTime (15, 4)
                      && endSlot && endSlot->start == RationalBeatTime (7, 2)
                      && addressed && addressed->slot == 19
                      && addressed->start == RationalBeatTime (41, 12)
                      && addressed->measure == 1 && addressed->beat == 0
                      && addressed->subdivision == 5 && addressed->subdivisions == 6;

            score.zoomTime (0.25);
            ok = ok && lab->jumpToSlotForTest (2, 19)
                 && document.undoCount() == priorUndoCount
                 && score.editPosition() && score.editPosition()->start == RationalBeatTime (41, 12);
            const auto afterJump = guerrero::saveComposition (document.composition());
            const auto image = score.createComponentSnapshot (score.getLocalBounds());
            bool drewCursor = false;
            const auto cursorColour = juce::Colour (0xff80baff);
            for (int x = 0; x < image.getWidth(); ++x)
                drewCursor |= image.getPixelAt (x, image.getHeight() / 2) == cursorColour;
            ok = ok && drewCursor && original.success && afterJump.success
                 && original.text == afterJump.text
                 && ! lab->jumpToSlotForTest (2, std::numeric_limits<std::uint32_t>::max());

            ok = ok && lab->insertAtSlotForTest (2, 19, 2, 84)
                 && document.undoCount() == priorUndoCount + 1
                 && document.composition().events.size() == 2;
            const auto saved = guerrero::saveComposition (document.composition());
            const auto reload = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            ok = ok && reload.success && reload.composition.events.size() == 2;
            if (ok)
            {
                const auto& inserted = reload.composition.events.back();
                ok = inserted.voiceId == 2 && inserted.pitch == guerrero::QuarterTonePitch {84}
                     && inserted.startTime == RationalBeatTime (41, 12)
                     && inserted.duration == RationalBeatTime (5, 24)
                     && ! lab->insertAtSlotForTest (2, 20, 1, 87)
                     && document.undoCount() == priorUndoCount + 1;
            }
            lab->undoDocument();
            const auto restored = guerrero::saveComposition (document.composition());
            ok = ok && restored.success && restored.text == original.text
                 && document.undoCount() == priorUndoCount;
            std::cout << (ok ? "slot editing: exact mixed meter, cursor, insert, overlap refusal, reload and undo"
                             : "FAIL slot navigation or named-position insertion") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--paste-score-check"))
        {
            using guerrero::QuarterTonePitch;
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Paste score check";
            guerrero::MusicalEvent event;
            event.id = 11;
            event.voiceId = 3;
            event.materialId = 9;
            event.pitch = QuarterTonePitch {60};
            event.chord = {QuarterTonePitch {65}, QuarterTonePitch {68}};
            event.startTime = RationalBeatTime (1, 1);
            event.duration = RationalBeatTime (1, 2);
            source.events.push_back (event);
            event.id = 12;
            event.voiceId = 5;
            event.startTime = RationalBeatTime (3, 2);
            event.pitch.reset();
            event.chord.clear();
            source.events.push_back (event);
            event.id = 13;
            event.startTime = RationalBeatTime (2, 1);
            event.pitch = QuarterTonePitch {64};
            source.events.push_back (event);
            event.id = 11;
            event.voiceId = 3;
            event.startTime = RationalBeatTime (7, 4);
            event.duration = RationalBeatTime (0, 1);
            event.pitch = QuarterTonePitch {57};
            event.notationFlags = guerrero::MusicalEvent::kFlagGraceNote;
            source.secondLayer.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            const auto priorUndoCount = document.undoCount();
            const auto original = guerrero::saveComposition (source);
            juce::TemporaryFile handoff (".json");
            const auto& file = handoff.getFile();
            const auto beforeLoad = document.identity();
            bool handoffOk = original.success && file.replaceWithText (juce::String (original.text))
                && lab->loadScoreClipboardForTest (file)
                && file.replaceWithText ("{invalid!")
                && ! lab->loadScoreClipboardForTest (file)
                && document.identity() == beforeLoad && document.undoCount() == priorUndoCount
                && lab->pasteScoreAtSlotForTest (8, 25);
            if (handoffOk)
            {
                const auto& notes = document.composition().events;
                handoffOk = notes.size() == 7 && notes[3].startTime == RationalBeatTime (6, 1)
                    && notes[3].voiceId == 8 && notes[3].chord.size() == 2
                    && notes[4].isRest() && notes[4].voiceId == 10
                    && notes[5].isGraceNote() && notes[5].startTime == RationalBeatTime (27, 4)
                    && document.composition().secondLayer.size() == 1
                    && document.undoCount() == priorUndoCount + 1;
                lab->undoDocument();
                handoffOk = handoffOk && document.identity() == beforeLoad;
            }
            std::cout << (handoffOk ? "Load for paste: mixed layers, failed load preservation and slot paste"
                                    : "FAIL load score clipboard") << '\n';
            bool replaceOk = true;
            {
                auto score = source;
                score.events[2].materialId = 4;
                auto target = score.events[2];
                target.id = 14;
                target.materialId = 0;
                target.voiceId = 7;
                target.startTime = {10, 3};
                target.duration = {5, 2};
                score.events.push_back (target);
                upic::GuerreroDocument testDoc;
                testDoc.setComposition (score);
                auto editor = std::make_unique<CompositionLabComponent>();
                editor->setStandalonePlayback (false);
                editor->setDocument (&testDoc);
                const auto before = testDoc.identity();
                const auto history = testDoc.undoCount();
                replaceOk = editor->selectEventInScoreForTest (false, 0)
                    && editor->selectEventInScoreForTest (false, 1, true)
                    && editor->selectEventInScoreForTest (false, 2, true)
                    && editor->copyScoreSelectionForTest()
                    && ! editor->replaceNoteWithCopyForTest (false)
                    && editor->selectEventInScoreForTest (true, 0)
                    && ! editor->replaceNoteWithCopyForTest (false)
                    && editor->selectEventInScoreForTest (false, 1)
                    && ! editor->replaceNoteWithCopyForTest (true)
                    && testDoc.identity() == before;
                for (bool recolour : {false, true})
                {
                    replaceOk = replaceOk && editor->selectEventInScoreForTest (false, 3)
                        && editor->replaceNoteWithCopyForTest (recolour);
                    const auto& result = testDoc.composition().events;
                    replaceOk = replaceOk && result.size() == 6 && result[3].id > 14
                        && result[3].voiceId == 7 && result[3].chord.size() == 2
                        && result[3].startTime == target.startTime && result[3].duration == RationalBeatTime (5, 6)
                        && result[3].materialId == (recolour ? 0u : 9u)
                        && result[4].isRest() && result[4].startTime == RationalBeatTime (25, 6)
                        && result[5].voiceId == 9 && result[5].materialId == (recolour ? 0u : 4u)
                        && result[5].startTime + result[5].duration == target.startTime + target.duration
                        && testDoc.composition().secondLayer.size() == 1
                        && testDoc.undoCount() == history + 1
                        && guerrero::saveComposition (testDoc.composition()).success;
                    editor->undoDocument();
                    replaceOk = replaceOk && testDoc.identity() == before;
                }
            }
            if (! replaceOk)
                std::cout << "FAIL replace note with copy, exact fit, material choice or undo\n";
            bool ok = replaceOk && lab->selectEventInScoreForTest (false, 0)
                      && lab->selectEventInScoreForTest (false, 1, true)
                      && lab->selectEventInScoreForTest (false, 2, true)
                      && lab->selectEventInScoreForTest (true, 0, true)
                      && lab->copyScoreSelectionForTest()
                      && document.undoCount() == priorUndoCount
                      && ! lab->pasteScoreAtSlotForTest (8, 25, 0)
                      && document.undoCount() == priorUndoCount
                      && document.composition().events.size() == 3 && handoffOk;

            auto* clearCopy = findLabButton (*lab, "Clear copy");
            auto* saveCopy = findLabButton (*lab, "Save copy...");
            bool saveCopyOk = ok && clearCopy != nullptr && clearCopy->isEnabled()
                && saveCopy != nullptr && saveCopy->isEnabled()
                && lab->saveScoreClipboardForTest (file);
            if (saveCopyOk)
            {
                const auto portable = guerrero::loadComposition (file.loadFileAsString().toStdString());
                saveCopyOk = portable.success && portable.composition.events.size() == 4
                    && portable.composition.secondLayer.empty()
                    && portable.composition.events[0].chord.size() == 2
                    && portable.composition.events[1].isRest()
                    && portable.composition.events[2].isGraceNote()
                    && portable.composition.events[0].id != portable.composition.events[2].id;
                clearCopy->onClick();
                saveCopyOk = saveCopyOk && ! clearCopy->isEnabled() && ! saveCopy->isEnabled()
                    && ! lab->pasteScoreAtSlotForTest (8, 25) && ! lab->saveScoreClipboardForTest (file)
                    && lab->loadScoreClipboardForTest (file) && clearCopy->isEnabled() && saveCopy->isEnabled()
                    && document.identity() == beforeLoad && document.undoCount() == priorUndoCount;
            }
            if (! saveCopyOk)
                std::cout << "FAIL score copy save, release or reopen\n";
            ok = ok && saveCopyOk && lab->pasteScoreAtSlotForTest (8, 25, 72)
                 && document.undoCount() == priorUndoCount + 1
                 && lab->pasteScoreAtSlotForTest (8, 41)
                 && document.undoCount() == priorUndoCount + 2;
            const auto saved = guerrero::saveComposition (document.composition());
            const auto reload = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            ok = ok && reload.success && reload.composition.events.size() == 11
                 && reload.composition.secondLayer.size() == 1;
            if (ok)
            {
                const auto& events = reload.composition.events;
                ok = events[3].id != 11 && events[3].voiceId == 8
                     && events[3].pitch == QuarterTonePitch {72}
                     && events[3].chord == std::vector<QuarterTonePitch> {{77}, {80}}
                     && events[3].materialId == 9
                     && events[3].startTime == RationalBeatTime (6, 1)
                     && events[3].duration == RationalBeatTime (1, 2)
                     && events[4].voiceId == 10 && events[4].isRest()
                     && events[4].startTime == RationalBeatTime (13, 2)
                     && events[5].voiceId == 8 && events[5].isGraceNote()
                     && events[5].pitch == QuarterTonePitch {69}
                     && events[5].startTime == RationalBeatTime (27, 4)
                     && events[6].voiceId == 10 && events[6].pitch == QuarterTonePitch {76}
                     && events[6].startTime == RationalBeatTime (7, 1)
                     && events[7].pitch == QuarterTonePitch {60}
                     && events[7].startTime == RationalBeatTime (10, 1);
            }
            lab->undoDocument();
            lab->undoDocument();
            const auto beforeTransform = document.identity();
            bool transformOk = ! lab->pasteScoreAtSlotForTest (8, 25, 72, {1, 0}, true, true)
                && document.identity() == beforeTransform && document.undoCount() == priorUndoCount
                && lab->pasteScoreAtSlotForTest (8, 25, 72, {3, 2}, true, true);
            if (transformOk)
            {
                const auto& events = document.composition().events;
                transformOk = events.size() == 7 && document.undoCount() == priorUndoCount + 1
                    && events[3].startTime == RationalBeatTime (6, 1)
                    && events[3].duration == RationalBeatTime (3, 4)
                    && events[3].pitch == QuarterTonePitch {68} && events[3].voiceId == 10
                    && events[4].isRest() && events[4].startTime == RationalBeatTime (27, 4)
                    && events[5].isGraceNote() && events[5].pitch == QuarterTonePitch {75}
                    && events[5].startTime == RationalBeatTime (57, 8)
                    && events[6].startTime == RationalBeatTime (15, 2)
                    && events[6].pitch == QuarterTonePitch {64}
                    && events[6].chord == std::vector<QuarterTonePitch> {{67}, {72}};
                lab->undoDocument();
                transformOk = transformOk && document.identity() == beforeTransform;
            }
            if (! transformOk)
                std::cout << "FAIL modified paste scaling, retrograde, inversion or undo\n";
            ok = ok && transformOk;
            const auto restored = guerrero::saveComposition (document.composition());
            ok = ok && original.success && restored.success && original.text == restored.text
                 && document.undoCount() == priorUndoCount;
            lab->refreshFromDocument();
            auto& basins = lab->reductionPanelForTest();
            const auto beforeBasins = document.revision();
            bool basinsOk = basins.setOperationForTest (3)
                && lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (false, 2, true)
                && lab->selectEventInScoreForTest (true, 0, true)
                && lab->copyScoreSelectionForTest() && basins.importScoreCopyForTest()
                && basins.previewAffectedCount() == 1
                && basins.setNumberForTest ("factor", 0.5)
                && basins.previewAffectedCount() == 2
                && basins.setNumberForTest ("factor", 1.0)
                && basins.previewAffectedCount() == 3;
            bool guideOk = lab->selectEventInScoreForTest (false, 1)
                && lab->copyScoreSelectionForTest() && basins.importGuideForTest()
                && basins.previewEvents() != nullptr && basins.previewEvents()->size() == 1
                && basins.previewEvents()->front().id == source.events[1].id
                && basins.previewAffectedCount() == 3;
            juce::TemporaryFile guideObj (".obj");
            juce::TemporaryFile guidePly (".ply");
            const auto obj = guideObj.getFile();
            const auto ply = guidePly.getFile();
            const std::vector<guerrero::geometry::Point3> guidePoints {{-1, 2, 0}, {3, 5, 1}};
            guideOk = guideOk && obj.replaceWithText (guerrero::geometry::writeObjPoints (guidePoints))
                && basins.loadGuideFileForTest (obj)
                && basins.previewEvents() != nullptr && basins.previewEvents()->size() == 2;
            if (guideOk)
            {
                const auto projected = *basins.previewEvents();
                guideOk = projected.front().startTime == RationalBeatTime {}
                    && projected.back().startTime == RationalBeatTime (15359, 960)
                    && projected.front().pitch == QuarterTonePitch {0}
                    && projected.back().pitch == QuarterTonePitch {127}
                    && ply.replaceWithText (guerrero::geometry::writePlyPoints (guidePoints))
                    && basins.loadGuideFileForTest (ply) && basins.previewEvents()->size() == 2
                    && obj.replaceWithText ("v broken") && ! basins.loadGuideFileForTest (obj)
                    && basins.previewEvents()->size() == 2 && basins.previewAffectedCount() == 3;
            }
            basins.showGuideForTest (false);
            guideOk = guideOk && basins.previewEvents() != nullptr && basins.previewEvents()->size() == 3;
            basinsOk = basinsOk && basins.setNumberForTest ("attractionBeats", 2.0, false)
                && basins.setNumberForTest ("attractionSemitones", 2.0)
                && basins.previewAffectedCount() == 1;
            guideOk = guideOk && basins.pourIntoGuideForTest()
                && basins.previewEvents() != nullptr && basins.previewEvents()->size() == 1
                && basins.previewEvents()->front().id == source.events[0].id
                && document.revision() == beforeBasins && document.undoCount() == priorUndoCount;
            std::cout << (guideOk ? "Basins: score, OBJ and PLY guide imports, failed import preservation and guide replacement"
                                   : "FAIL Basins guide workflow") << '\n';
            ok = ok && guideOk;
            basins.applyForTest();
            basinsOk = basinsOk && document.revision() == beforeBasins
                && document.undoCount() == priorUndoCount && basins.copyBasinsForPasteForTest()
                && document.revision() == beforeBasins && lab->pasteScoreAtSlotForTest (8, 41)
                && document.undoCount() == priorUndoCount + 1
                && document.composition().events.size() == 4;
            if (basinsOk)
            {
                const auto& pasted = document.composition().events.back();
                basinsOk = pasted.startTime == RationalBeatTime (10, 1) && pasted.voiceId == 8
                    && pasted.pitch == source.events[0].pitch && pasted.chord == source.events[0].chord
                    && document.undo() && guerrero::saveComposition (document.composition()).text == original.text;
            }
            std::cout << (basinsOk ? "Basins: import mixed-layer score copy, condense, paste at a slot and undo"
                                   : "FAIL Basins score clipboard handoff") << '\n';
            ok = ok && basinsOk;
            lab->refreshFromDocument();
            const auto before3D = document.revision();
            juce::TemporaryFile condensedObj (".obj");
            juce::TemporaryFile condensedPly (".ply");
            std::vector<guerrero::geometry::Point3> savedPoints;
            std::string geometryError;
            const bool geometryOk = basins.setNumberForTest ("factor", 0.1)
                && basins.loadBasinsSourceForTest (ply) && basins.previewAffectedCount() == 1
                && ! basins.loadBasinsSourceForTest (obj) && basins.previewAffectedCount() == 1
                && basins.saveBasinsFileForTest (condensedObj.getFile())
                && guerrero::geometry::parseObjPoints (condensedObj.getFile().loadFileAsString().toStdString(),
                                                       savedPoints, geometryError)
                && savedPoints.size() == 1 && savedPoints.front().x == -1 && savedPoints.front().y == 2
                && basins.setNumberForTest ("factor", 1.0) && basins.previewAffectedCount() == 2
                && basins.saveBasinsFileForTest (condensedPly.getFile())
                && guerrero::geometry::parsePlyPoints (condensedPly.getFile().loadFileAsString().toStdString(),
                                                       savedPoints, geometryError)
                && savedPoints.size() == 2 && savedPoints.back().x == 3 && savedPoints.back().z == 1
                && document.revision() == before3D && document.undoCount() == priorUndoCount;
            std::cout << (geometryOk ? "Basins: 3D source condensation and original-coordinate OBJ/PLY export"
                                      : "FAIL Basins 3D source or export") << '\n';
            ok = ok && geometryOk;
            std::cout << (ok ? "score paste: copy, destination, transposition, chords, rests, grace, reload and undo"
                             : "FAIL score copy or paste") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--encapsulation-check"))
        {
            using guerrero::EncapsulationSource;
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Encapsulation check";
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.duration = RationalBeatTime (1, 1);
            event.pitch = guerrero::QuarterTonePitch {80};
            source.events.push_back (event);
            event.id = 2;
            event.startTime = RationalBeatTime (2, 1);
            source.events.push_back (event);
            event.id = 3;
            event.startTime = RationalBeatTime (4, 1);
            source.events.push_back (event);
            event.id = 4;
            event.startTime = RationalBeatTime (1, 1);
            event.pitch = guerrero::QuarterTonePitch {95};
            source.secondLayer.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            lab->setSize (1280, 800);
            const auto original = lab->compositionData();
            const auto baseline = document.revision();

            lab->encapsulateForTest (1, 2, 16, 1, 17, false, true);
            bool ok = document.revision() == baseline && lab->compositionData() == original
                      && lab->statusTextForTest().contains ("needs 32 source slots. Limit 16.");
            lab->encapsulateForTest (1, 2, 32, 1, 17, false, true);
            const auto& composition = document.composition();
            ok = ok && composition.segmentations.size() == 1
                 && composition.secondLayer.size() == 4;
            if (ok)
            {
                const auto& segment = composition.segmentations.front();
                ok = segment.encapsulationSource == EncapsulationSource::FirstLayer
                     && segment.slotCount == 32
                     && segment.destinationStart == RationalBeatTime (4, 1)
                     && segment.destinationDuration == RationalBeatTime (1, 4)
                     && segment.pouredEventIds.size() == 3
                     && composition.secondLayer[2].startTime == RationalBeatTime (65, 16)
                     && composition.secondLayer[2].duration == RationalBeatTime (1, 32);
                const auto xml = guerrero::exportCompositionMusicXml (composition);
                const auto score = juce::XmlDocument::parse (juce::String (xml.text));
                const auto* layer = score ? score->getChildByAttribute ("id", "P1L2") : nullptr;
                int notes = 0, compressed = 0;
                if (layer)
                    for (auto* measure : layer->getChildWithTagNameIterator ("measure"))
                        for (auto* note : measure->getChildWithTagNameIterator ("note"))
                        {
                            ++notes;
                            const auto* duration = note->getChildByName ("duration");
                            if (duration && duration->getAllSubText() == "1")
                                ++compressed;
                        }
                const auto midi = guerrero::exportCompositionMidi (composition);
                const auto playback = guerrero::importMidi (midi.bytes.data(), midi.bytes.size());
                ok = ok && midi.success && midi.notes == 7 && playback.success && playback.notes == 7
                     && std::count_if (playback.composition.events.begin(), playback.composition.events.end(),
                        [] (const auto& note) { return note.duration == RationalBeatTime (1, 32); }) == 3;
                ok = ok && xml.success && notes == 4 && compressed == 3
                     && xml.lossItems.size() == 1 && xml.lossItems.front().kind == "second-layer-segments";
            }
            lab->undoPouredForTest();
            ok = ok && lab->compositionData() == original;

            const auto beforeStage = document.revision();
            lab->encapsulateForTest (1, 1, 16, 1, 1, true, false);
            ok = ok && document.revision() == beforeStage
                 && lab->statusTextForTest().contains ("Prepared 1 events in 16 source slots");
            lab->dumpSampleForTest();
            ok = ok && composition.segmentations.size() == 1 && composition.secondLayer.size() == 2;
            if (ok)
            {
                const auto data = lab->compositionData().toStdString();
                const auto loaded = guerrero::loadComposition (data);
                const auto& segment = composition.segmentations.front();
                const auto embedded = guerrero::embedSegmentation (composition, segment);
                const auto expanded = guerrero::expandSegmentation (segment, embedded.events);
                ok = segment.encapsulationSource == EncapsulationSource::SecondLayer
                     && segment.slotCount == 16 && segment.pouredEventIds.size() == 1
                     && composition.secondLayer.back().pitch == source.secondLayer.front().pitch
                     && composition.secondLayer.back().startTime == RationalBeatTime (1, 16)
                     && composition.secondLayer.back().duration == RationalBeatTime (1, 16)
                     && embedded.success && embedded.events.size() == 1
                     && expanded.success && expanded.events.size() == 1
                     && expanded.events[0].startTime == source.secondLayer.front().startTime
                     && loaded.success && guerrero::saveComposition (loaded.composition).text == data;
            }
            ok = lab->removeSelectedSegmentForTest() && ok && lab->compositionData() == original;
            std::cout << (ok ? "encapsulation: exact slot limit, 32-slot extension, both layers, reload and removal"
                             : "FAIL encapsulation or second-layer ownership") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--systems-check"))
        {
            guerrero::Composition source;
            source.name = "Systems check";
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.duration = guerrero::RationalBeatTime (1, 1);
            event.pitch = guerrero::QuarterTonePitch {60};
            source.events.push_back (event);
            event.id = 2;
            event.voiceId = 2;
            event.startTime = guerrero::RationalBeatTime (2, 1);
            event.pitch = guerrero::QuarterTonePitch {90};
            source.events.push_back (event);
            event.id = 3;
            source.secondLayer.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            lab->setSize (1280, 800);
            auto& score = lab->scoreViewForTest();
            const auto original = lab->compositionData();
            bool ok = ! original.isEmpty() && ! original.contains ("\"scoreSystems\"")
                      && lab->saveScoreSystem ({ 0, "First system", { 1 } });
            const auto first = score.eventBounds (0);
            ok = ok && ! first.isEmpty() && score.eventBounds (1).isEmpty()
                 && score.eventBounds (0, true).isEmpty()
                 && lab->saveScoreSystem ({ 0, "Second system", { 2 } })
                 && score.eventBounds (0).isEmpty() && ! score.eventBounds (1).isEmpty()
                 && ! score.eventBounds (0, true).isEmpty();
            ok = ok && lab->saveScoreSystem ({ 2, "Empty system", {} })
                 && score.eventBounds (0).isEmpty() && score.eventBounds (1).isEmpty();
            lab->undoDocument();
            ok = ok && ! score.eventBounds (1).isEmpty();
            const auto revision = document.revision();
            lab->selectScoreSystem (1);
            ok = ok && score.eventBounds (0) == first && score.eventBounds (1).isEmpty();
            lab->selectScoreSystem (0);
            ok = ok && ! score.eventBounds (0).isEmpty() && ! score.eventBounds (1).isEmpty()
                 && document.revision() == revision;

            const auto data = lab->compositionData().toStdString();
            auto loaded = guerrero::loadComposition (data);
            if (loaded.success && loaded.composition.scoreSystems.size() == 2)
            {
                const auto& systems = loaded.composition.scoreSystems;
                const auto roundTrip = guerrero::saveComposition (loaded.composition);
                ok = ok && systems[0].id == 1 && systems[0].name == "First system"
                     && systems[0].voices == std::vector<guerrero::VoiceId> { 1 }
                     && systems[1].id == 2 && systems[1].name == "Second system"
                     && systems[1].voices == std::vector<guerrero::VoiceId> { 2 }
                     && roundTrip.success && roundTrip.text == data;
                loaded.composition.scoreSystems.clear();
                ok = ok && guerrero::saveComposition (loaded.composition).text == original.toStdString()
                     && ! lab->saveScoreSystem ({ 0, "Invalid system", { 0 } })
                     && lab->compositionData().toStdString() == data;
            }
            else
            {
                ok = false;
            }
            std::cout << (ok ? "score systems: isolation, visibility, undo and JSON round trip"
                             : "FAIL score systems or composition data") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--enharmony-check"))
        {
            using guerrero::QuarterTonePitch;
            using guerrero::RationalBeatTime;
            guerrero::Composition source;
            source.name = "Enharmony check";
            guerrero::MusicalEvent event;
            event.id = 1;
            event.voiceId = 1;
            event.startTime = RationalBeatTime (1, 1);
            event.duration = RationalBeatTime (1, 1);
            event.pitch = QuarterTonePitch {75};
            event.chord = {QuarterTonePitch {95}};
            source.events.push_back (event);
            event.id = 2;
            event.startTime = RationalBeatTime (2, 1);
            source.events.push_back (event);

            upic::GuerreroDocument document;
            document.setComposition (source);
            auto lab = std::make_unique<CompositionLabComponent>();
            lab->setStandalonePlayback (false);
            lab->setDocument (&document);
            lab->setSize (1280, 800);
            auto& score = lab->scoreViewForTest();
            score.setShowStaff (true);
            const auto before = score.eventBounds (0);
            const auto other = score.eventBounds (1);
            const auto undoCount = document.undoCount();
            bool ok = lab->selectEventInScoreForTest (false, 0)
                      && lab->setSelectedSpellingForTest (true)
                      && document.undoCount() == undoCount + 1
                      && score.eventBounds (0).getY() < before.getY()
                      && score.eventBounds (1) == other;
            const auto saved = guerrero::saveComposition (document.composition());
            const auto loaded = saved.success ? guerrero::loadComposition (saved.text)
                                              : guerrero::CompositionLoadResult{};
            const auto editedXml = guerrero::exportCompositionMusicXml (document.composition());
            const auto originalMidi = guerrero::exportCompositionMidi (source);
            const auto editedMidi = guerrero::exportCompositionMidi (document.composition());
            const auto dQuarterFlat = editedXml.text.find ("<step>D</step><alter>-0.5</alter><octave>4");
            const auto cQuarterFlat = editedXml.text.find ("<step>C</step><alter>-0.5</alter><octave>5");
            ok = ok && loaded.success && loaded.composition.events[0].prefersFlats()
                 && ! loaded.composition.events[1].prefersFlats()
                 && editedXml.success && dQuarterFlat != std::string::npos
                 && cQuarterFlat != std::string::npos
                 && editedXml.text.find ("<step>C</step><alter>1.5</alter><octave>4") != std::string::npos
                 && originalMidi.success && editedMidi.success && originalMidi.bytes == editedMidi.bytes;
            ok = ok && lab->setSelectedSpellingForTest (false)
                 && score.eventBounds (0) == before && document.undoCount() == undoCount + 2;
            lab->undoDocument();
            ok = ok && document.composition().events[0].prefersFlats();
            lab->undoDocument();
            const auto beforeEdit = guerrero::saveComposition (source);
            const auto afterUndo = guerrero::saveComposition (document.composition());
            ok = ok && document.undoCount() == undoCount
                 && beforeEdit.success && afterUndo.success && beforeEdit.text == afterUndo.text;
            std::cout << (ok ? "enharmony: staff, chords, quarter tones, octave boundary, MusicXML, MIDI and undo"
                             : "FAIL enharmonic spelling") << '\n';
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--score-layer-check"))
        {
            setApplicationReturnValue (checkScoreLayers() ? 0 : 1);
            quit();
            return;
        }

        if (args.contains ("--visual-contract-check"))
        {
            setApplicationReturnValue (checkVisualContracts() ? 0 : 1);
            quit();
            return;
        }

        const int layoutCheck = args.indexOf ("--layout-check");
        if (layoutCheck >= 0)
        {
            upic::GuerreroDocument doc;
            auto labStorage = std::make_unique<CompositionLabComponent>();
            auto& lab = *labStorage;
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

            guerrero::Composition rulerComposition;
            guerrero::MusicalEvent rulerEvent;
            rulerEvent.duration = guerrero::RationalBeatTime (8, 1);
            rulerComposition.events.push_back (rulerEvent);
            rulerComposition.tempoMap = {{guerrero::RationalBeatTime (0, 1), 105.0},
                                         {guerrero::RationalBeatTime (2, 1), 120.0},
                                         {guerrero::RationalBeatTime (5, 1), 91.5}};
            rulerComposition.rhythmGrids = {{1, {{0, {5, 4, 4, 4}}}}};
            rulerComposition.phrases = {{1, guerrero::PhraseKind::Architectural, "", 0, 1},
                                        {2, guerrero::PhraseKind::Articulation, "", 0, 1}};
            auto rulerStorage = std::make_unique<ScoreView>();
            auto& ruler = *rulerStorage;
            ruler.setSize (416, 200);
            ruler.setComposition (&rulerComposition);
            ruler.setShowDynamics (false);
            ruler.setShowTempi (true);
            const auto withTempi = ruler.createComponentSnapshot (ruler.getLocalBounds());
            ruler.setShowTempi (false);
            const auto withoutTempi = ruler.createComponentSnapshot (ruler.getLocalBounds());
            for (const auto& tempo : rulerComposition.tempoMap)
            {
                // Eight beats across the 400-pixel plot, starting at x = 8.
                const int x = 8 + (int) (50.0 * tempo.beatPosition.toDouble());
                const auto mark = juce::Colour (0xffd0d4de);
                check (withTempi.getPixelAt (x, 25) == mark
                           && withoutTempi.getPixelAt (x, 25) != mark,
                       "the tempo ruler does not follow the tempo-map beat and toggle");
            }

            ruler.setShowTuplets (true);
            const auto countsOnly = ruler.createComponentSnapshot (ruler.getLocalBounds());
            ruler.setShowTuplets (false);
            ruler.setShowTupletMesh (true);
            const auto meshOnly = ruler.createComponentSnapshot (ruler.getLocalBounds());
            bool countLabelDrawn = false;
            bool meshDrawsCountLabel = false;
            for (int y = 30; y < 41; ++y)
                for (int x = 10; x < 34; ++x)
                {
                    const auto baseline = withoutTempi.getPixelAt (x, y);
                    countLabelDrawn |= countsOnly.getPixelAt (x, y) != baseline;
                    meshDrawsCountLabel |= meshOnly.getPixelAt (x, y) != baseline;
                }
            check (countLabelDrawn && ! meshDrawsCountLabel
                       && countsOnly.getPixelAt (18, 146) == withoutTempi.getPixelAt (18, 146)
                       && meshOnly.getPixelAt (18, 146) != withoutTempi.getPixelAt (18, 146),
                   "the tuplet counts and mesh are not independently controlled");

            ruler.setShowTupletMesh (false);
            ruler.setShowArchitecturalPhrases (false);
            const auto articulationOnly = ruler.createComponentSnapshot (ruler.getLocalBounds());
            ruler.setShowArchitecturalPhrases (true);
            ruler.setShowArticulationPhrases (false);
            const auto architecturalOnly = ruler.createComponentSnapshot (ruler.getLocalBounds());
            check (articulationOnly.getPixelAt (50, 134) != withoutTempi.getPixelAt (50, 134)
                       && articulationOnly.getPixelAt (50, 142) == withoutTempi.getPixelAt (50, 142)
                       && architecturalOnly.getPixelAt (50, 134) == withoutTempi.getPixelAt (50, 134)
                       && architecturalOnly.getPixelAt (50, 142) != withoutTempi.getPixelAt (50, 142),
                   "the two phrase layers are not independently controlled");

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
            for (int tab = 0; tab < 7; ++tab)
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
                               "seven vertically scrollable tab pages"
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
        explicit MainWindow (juce::String name, bool showWindow = true)
            : DocumentWindow (name, juce::Colours::black, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            auto* lab = new CompositionLabComponent();
            // The standalone shim owns the canonical document; the in-app
            // workspace points the lab at the host's shared document instead.
            lab->setDocument (&document);
            setContentOwned (lab, true);
            centreWithSize (1440, 860);
            setVisible (showWindow);
        }

        ~MainWindow() override
        {
            if (isKioskMode())
                juce::Desktop::getInstance().setKioskModeComponent (nullptr);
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
    static bool checkScoreLayers()
    {
        using namespace guerrero;
        auto fixture = makeRealisedScoreFixture();
        if (! fixture)
            return false;
        auto& score = *fixture;
        score.masses = {{5, {3}, {1, 1}, {3, 1}}};
        score.sections = {{6, "Opening", {0, 1}, {8, 1}, {5}}};
        score.phrases = {{1, PhraseKind::Architectural, "", 0, 1}, {2, PhraseKind::Articulation, "", 1, 2}};
        score.tempoMap = {{{0, 1}, 120.0}, {{4, 1}, 94.0}};
        score.densityTargets = {{0, 6}, {1, 2}};
        score.rhythmGrids = {{1, {{0, {5, 6, 4, 4}}}}};
        Segmentation segment;
        segment.id = 1;
        segment.sourceStart = {0, 1};
        segment.sourceDuration = {1, 1};
        segment.destinationStart = {4, 1};
        segment.destinationDuration = {1, 1};
        score.segmentations.push_back (segment);
        auto& marked = score.events.front();
        marked.pitch = QuarterTonePitch {72};
        marked.articulation = 1;
        marked.flags = 1;
        marked.dynamics = 0.3;
        auto extra = marked;
        extra.id = 100;
        extra.startTime = {3, 1};
        extra.pitch = QuarterTonePitch {86};
        extra.rhythmicProvenance.reset();
        score.secondLayer.push_back (extra);
        extra.id = 101;
        extra.startTime = {2, 1};
        extra.duration = {0, 1};
        extra.notationFlags = MusicalEvent::kFlagGraceNote;
        score.events.push_back (extra);

        upic::GuerreroDocument document;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&document);
        auto& view = lab->scoreViewForTest();
        view.setSize (680, 300);
        view.setPlotPointerForTest ({300.0f, 85.0f});
        const auto identity = document.identity();
        using Setter = void (ScoreView::*) (bool);
        const std::pair<const char*, Setter> cases[] = {
            {"Pitch", &ScoreView::setShowPitch}, {"Dynamics", &ScoreView::setShowDynamics},
            {"Materials", &ScoreView::setShowMaterials}, {"Measures", &ScoreView::setShowMeasures},
            {"Tempi", &ScoreView::setShowTempi}, {"Masses", &ScoreView::setShowMasses},
            {"Sections", &ScoreView::setShowSections}, {"Density", &ScoreView::setShowDensity},
            {"Architectural phrases", &ScoreView::setShowArchitecturalPhrases},
            {"Articulation phrases", &ScoreView::setShowArticulationPhrases},
            {"Note names", &ScoreView::setShowNoteNames}, {"Techniques", &ScoreView::setShowTechniques},
            {"Articulations", &ScoreView::setShowArticulations}, {"Grace notes", &ScoreView::setShowGraceNotes},
            {"Tuplets", &ScoreView::setShowTuplets}, {"Tuplet mesh", &ScoreView::setShowTupletMesh},
            {"Voice staff", &ScoreView::setShowStaff}, {"Pointer pitch", &ScoreView::setShowPointerPitch},
            {"Bass clef", &ScoreView::setBassClef}, {"Vertical staff", &ScoreView::setShowVerticalStaff},
            {"Segments", &ScoreView::setShowSegments}, {"2nd layer", &ScoreView::setShowSecondLayer},
        };
        auto inventory = lab->scoreLayerNamesForTest();
        bool ok = inventory.size() == (int) std::size (cases);
        const juce::SoftwareImageType renderer;
        const auto render = [&] { return view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f, renderer); };
        const auto matches = [] (const juce::Image& a, const juce::Image& b)
        {
            for (int y = 0; y < a.getHeight(); ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                        return false;
            return true;
        };
        auto* staff = dynamic_cast<juce::ToggleButton*> (findLabButton (*lab, "Voice staff"));
        for (const auto& [name, setter] : cases)
        {
            auto* button = dynamic_cast<juce::ToggleButton*> (findLabButton (*lab, name));
            if (button == nullptr || button->getBounds().isEmpty() || ! inventory.contains (name) || staff == nullptr)
            {
                std::cout << "FAIL missing score layer " << name << '\n';
                ok = false;
                continue;
            }
            inventory.removeString (name);
            const bool bass = button->getButtonText() == "Bass clef";
            if (bass)
                staff->setToggleState (true, juce::sendNotificationSync);
            const auto prior = button->getToggleState();
            const auto before = render();
            button->setToggleState (! prior, juce::sendNotificationSync);
            const auto after = render();
            button->setToggleState (prior, juce::sendNotificationSync);
            const auto restored = render();
            (view.*setter) (! prior);
            const auto expected = render();
            (view.*setter) (prior);
            if (matches (before, after) || ! matches (before, restored) || ! matches (after, expected))
            {
                std::cout << "FAIL score layer paint " << name << '\n';
                ok = false;
            }
            if (bass)
                staff->setToggleState (false, juce::sendNotificationSync);
        }
        auto* measures = dynamic_cast<juce::ToggleButton*> (findLabButton (*lab, "Measures"));
        bool shortcutOk = measures != nullptr && measures->getToggleState();
        if (shortcutOk)
        {
            const auto prior = render();
            const juce::KeyPress shortcut ('M', juce::ModifierKeys::commandModifier, 0);
            const juce::KeyPress shifted ('M', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
            shortcutOk = ! view.keyPressed (shifted) && measures->getToggleState()
                && view.keyPressed (shortcut) && ! measures->getToggleState() && ! matches (prior, render())
                && view.keyPressed (shortcut) && measures->getToggleState() && matches (prior, render());
        }
        if (! shortcutOk)
            std::cout << "FAIL measure-bar shortcut or toggle synchronization\n";
        ok = ok && shortcutOk && inventory.isEmpty() && document.identity() == identity;

        view.setComposition (&score);
        view.setShowStaff (true);
        view.setShowSecondLayer (true);
        const auto plainLayer = render();
        auto& overlay = score.secondLayer.front();
        overlay.chord.push_back (*score.events.front().pitch);
        const bool layerChordVisible = ! matches (plainLayer, render());
        const juce::Point<float> chordHead (view.eventBounds (0, true).getCentreX(),
                                           view.eventBounds (0).getCentreY());
        view.pointerDown (0, chordHead);
        view.pointerUp (0, chordHead);
        const auto& selected = view.selectedEvents();
        const bool chordSelectable = selected.size() == 1 && selected.front().secondLayer
            && selected.front().id == overlay.id;
        overlay.pitch = QuarterTonePitch {72};
        const auto naturalOverlay = render();
        const auto naturalBounds = view.eventBounds (0, true);
        overlay.pitch = QuarterTonePitch {73};
        const bool overlayAccidental = naturalBounds == view.eventBounds (0, true)
            && ! matches (naturalOverlay, render());

        auto previewNote = overlay;
        previewNote.startTime = {5, 1};
        auto previewRest = previewNote;
        previewRest.startTime = {6, 1};
        previewRest.pitch.reset();
        previewRest.chord.clear();
        std::vector<MusicalEvent> preview {previewNote};
        view.setPreviewEvents (&preview);
        const auto previewWithChord = render();
        preview.front().chord.clear();
        const auto previewWithoutChord = render();
        preview.front().pitch = QuarterTonePitch {72};
        const auto naturalPreview = render();
        const bool previewAccidental = ! matches (previewWithoutChord, naturalPreview);
        preview.push_back (previewRest);
        const bool previewRestVisible = ! matches (naturalPreview, render());
        view.setPreviewEvents (nullptr);
        const bool staffOverlaysOk = layerChordVisible && chordSelectable && previewRestVisible
            && overlayAccidental && previewAccidental
            && ! matches (previewWithChord, previewWithoutChord);
        if (! staffOverlaysOk)
            std::cout << "FAIL voice staff chord selection, accidentals or preview chord/rest paint\n";
        ok = ok && staffOverlaysOk;

        view.setShowStaff (false);
        view.setShowPitch (true);
        view.clearSelection();
        view.setComposition (&score);
        overlay.duration = {1, 1};
        view.setShowNoteNames (true);
        const auto sharpNames = render();
        overlay.notationFlags ^= MusicalEvent::kFlagPreferFlats;
        const bool changedSpelling = ! matches (sharpNames, render());
        view.setShowNoteNames (false);
        const auto hiddenNames = render();
        overlay.notationFlags ^= MusicalEvent::kFlagPreferFlats;
        if (! changedSpelling || ! matches (hiddenNames, render()))
        {
            std::cout << "FAIL pitch-view labels reflect written spelling only when enabled: "
                      << changedSpelling << '/' << matches (hiddenNames, render()) << '\n';
            ok = false;
        }
        if (ok)
            std::cout << "Score layers: all " << std::size (cases)
                      << " switches, voice staff chord selection and preview chord/rest paint\n";
        return ok;
    }

    static juce::Button* findLabButton (juce::Component& parent, const juce::String& text)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == text)
                return button;
            if (auto* button = findLabButton (*child, text))
                return button;
        }
        return nullptr;
    }

    static bool checkDynamicsEditing()
    {
        guerrero::Composition score;
        const auto note = [] (guerrero::EventId id, int beat, int pitch, double level)
        {
            guerrero::MusicalEvent event;
            event.id = id;
            event.voiceId = 1;
            event.startTime = {beat, 1};
            event.duration = {1, 2};
            event.pitch = guerrero::QuarterTonePitch {pitch};
            event.dynamics = level;
            return event;
        };
        score.events = {note (1, 0, 60, 0.25), note (2, 1, 65, 0.26),
                        note (3, 2, 60, 0.35), note (4, 2, 68, 0.80),
                        note (5, 3, 63, 0.36), note (6, 4, 60, 0.38)};
        score.secondLayer = {note (2, 1, 72, 0.26), note (3, 3, 75, 0.5)};
        score.secondLayer[1].notationFlags = guerrero::MusicalEvent::kFlagHideDynamicMark;
        upic::GuerreroDocument document;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&document);
        const auto identity = document.identity();
        const auto priorUndo = document.undoCount();
        const auto midiBefore = guerrero::exportCompositionMidi (score);
        auto* button = findLabButton (*lab, "Set dynamics...");
        bool ok = button != nullptr && ! button->isEnabled();
        {
            auto mouseScore = score;
            mouseScore.events[0].materialId = 12;
            mouseScore.events[5].duration = {1, 4};
            mouseScore.secondLayer[0].materialId = 12;
            upic::GuerreroDocument mouseDoc;
            mouseDoc.setComposition (mouseScore);
            auto editor = std::make_unique<CompositionLabComponent>();
            editor->setSize (1280, 900);
            editor->setDocument (&mouseDoc);
            auto& canvas = editor->scoreViewForTest();
            const auto click = [&] (int index, bool second, juce::ModifierKeys modifiers = {})
            {
                const auto centre = canvas.eventBounds (index, second).getCentre();
                canvas.pointerDown (0, centre, modifiers);
                canvas.pointerUp (0, centre);
            };
            const auto before = mouseDoc.undoCount();
            click (0, false);
            editor->armExpressionForTest ("ff", 12);
            click (0, false, juce::ModifierKeys::shiftModifier);
            click (0, false, juce::ModifierKeys::rightButtonModifier);
            click (1, false);
            const auto point = canvas.eventBounds (0).getCentre();
            canvas.pointerDown (0, point);
            canvas.pointerMove (0, point.translated (15, 0));
            canvas.pointerUp (0, point);
            canvas.resetView();
            bool held = false;
            canvas.onLongPressEvent = [&] (bool second, guerrero::EventId id) { held = ! second && id == 1; };
            canvas.pointerDown (0, point);
            canvas.fireLongPressForTest();
            canvas.pointerUp (0, point);
            canvas.onLongPressEvent = nullptr;
            bool mouseOk = held && mouseDoc.undoCount() == before;
            click (0, false);
            click (0, false);
            click (0, true);
            mouseOk = mouseOk && mouseDoc.undoCount() == before + 2
                && mouseDoc.composition().events[0].dynamics == 0.87
                && mouseDoc.composition().events[1].dynamics == 0.26
                && mouseDoc.composition().secondLayer[0].dynamics == 0.87
                && canvas.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey))
                && mouseDoc.undo();
            click (0, true);
            mouseOk = mouseOk && mouseDoc.composition().secondLayer[0].dynamics == 0.26
                && mouseDoc.composition().events[0].dynamics == 0.87;
            editor->armExpressionForTest ("mf@73", 12);
            click (0, true);
            mouseOk = mouseOk && mouseDoc.composition().secondLayer[0].dynamics == 73.0 / 127
                && mouseDoc.composition().secondLayer[0].writtenDynamic() == guerrero::WrittenDynamic::Mf;
            editor->armExpressionForTest ("ff@109");
            click (0, false);
            mouseOk = mouseOk && mouseDoc.composition().events[0].dynamics == 109.0 / 127
                && mouseDoc.composition().events[0].writtenDynamic() == guerrero::WrittenDynamic::Ff;
            editor->undoDocument();
            editor->undoDocument();
            editor->armExpressionForTest ("Accent");
            click (0, false);
            mouseOk = mouseOk && mouseDoc.composition().events[0].hasWrittenArticulation (guerrero::WrittenArticulation::Accent);
            click (0, false);
            mouseOk = mouseOk && ! mouseDoc.composition().events[0].hasWrittenArticulation (guerrero::WrittenArticulation::Accent);
            editor->armExpressionForTest ("Arco");
            click (1, false);
            editor->armExpressionForTest ("sfz");
            click (1, false);
            mouseOk = mouseOk && mouseDoc.composition().events[1].writtenTechnique == 1
                && mouseDoc.composition().events[1].writtenDynamic() == guerrero::WrittenDynamic::Sfz
                && mouseDoc.composition().events[1].dynamics == 0.26;
            auto* palette = editor->openExpressionPaletteForTest();
            const auto press = [palette] (const juce::String& name)
            {
                auto* mark = palette ? findLabButton (*palette, name) : nullptr;
                if (! mark || ! mark->isEnabled() || ! mark->onClick)
                    return false;
                mark->onClick();
                return true;
            };
            auto* mouse = palette ? findLabButton (*palette, "By mouse") : nullptr;
            auto* viewport = palette ? dynamic_cast<juce::Viewport*> (palette->getContentComponent()) : nullptr;
            juce::ComboBox* materials = nullptr;
            if (viewport && viewport->getViewedComponent())
                for (auto* child : viewport->getViewedComponent()->getChildren())
                    if (child->getTitle() == "Palette material")
                        materials = dynamic_cast<juce::ComboBox*> (child);
            bool paletteOk = materials && mouse && palette->isVisible() && materials->getNumItems() == 3;
            if (paletteOk)
            {
                click (0, false);
                const auto prior = mouseDoc.undoCount();
                paletteOk = press ("ffff") && mouseDoc.composition().events[0].dynamics == 1.0
                    && mouseDoc.undoCount() == prior + 1 && palette->isVisible();
                click (1, false);
                paletteOk = paletteOk && press ("Pedal down") && mouseDoc.composition().events[1].writtenTechnique == 31
                    && press ("Trill") && mouseDoc.composition().events[1].hasWrittenArticulation (guerrero::WrittenArticulation::Trill);
                const auto field = [viewport] (const juce::String& name) -> juce::TextEditor*
                {
                    for (auto* child : viewport->getViewedComponent()->getChildren())
                        if (child->getTitle() == name)
                            return dynamic_cast<juce::TextEditor*> (child);
                    return nullptr;
                };
                auto* shortest = field ("Min beats");
                auto* longest = field ("Max beats");
                auto* every = field ("Every N");
                paletteOk = paletteOk && shortest && longest && every;
                if (paletteOk)
                {
                    for (int i = 0; i < 6; ++i)
                        paletteOk = editor->selectEventInScoreForTest (false, i, i != 0) && paletteOk;
                    paletteOk = editor->selectEventInScoreForTest (true, 0, true) && paletteOk;
                    const auto original = mouseDoc.identity();
                    const auto history = mouseDoc.undoCount();
                    shortest->setText ("1/2", false);
                    longest->setText ("1/4", false);
                    every->setText ("2", false);
                    paletteOk = paletteOk && press ("f") && mouseDoc.identity() == original;
                    longest->setText ("1/2", false);
                    every->setText ("2x", false);
                    paletteOk = paletteOk && press ("Pizz.") && mouseDoc.identity() == original;
                    every->setText ("2", false);
                    paletteOk = paletteOk && press ("f") && press ("Pizz.") && press ("Tenuto")
                        && mouseDoc.undoCount() == history + 3;
                    const auto targeted = [] (const auto& event)
                    {
                        return event.dynamics == 0.77 && event.writtenTechnique == 6
                            && event.hasWrittenArticulation (guerrero::WrittenArticulation::Tenuto);
                    };
                    const auto& changed = mouseDoc.composition();
                    paletteOk = paletteOk && targeted (changed.events[0]) && targeted (changed.events[2])
                        && targeted (changed.events[3]) && targeted (changed.secondLayer[0])
                        && changed.events[1].writtenTechnique == 31 && changed.events[4].dynamics == 0.36
                        && changed.events[5].dynamics == 0.38 && changed.secondLayer[1].writtenTechnique == 0
                        && mouseDoc.undo() && mouseDoc.undo() && mouseDoc.undo() && mouseDoc.identity() == original;
                }
                mouse->setToggleState (true, juce::sendNotificationSync);
                paletteOk = paletteOk && ! every->isEnabled();
                materials->setSelectedItemIndex (2, juce::sendNotificationSync);
                paletteOk = paletteOk && press ("pp");
                click (1, false);
                click (0, true);
                paletteOk = paletteOk && mouseDoc.composition().events[1].dynamics == 0.26
                    && mouseDoc.composition().secondLayer[0].dynamics == 0.25;
                editor->setSize (440, 340);
                paletteOk = paletteOk && editor->getLocalBounds().contains (palette->getBounds())
                    && viewport->getViewedComponent()->getWidth() > viewport->getWidth();
                palette->closeButtonPressed();
                paletteOk = paletteOk && ! canvas.onNoteTap && ! palette->isVisible();
                juce::Component::SafePointer<juce::DocumentWindow> reopened (editor->openExpressionPaletteForTest());
                editor->setDocument (&mouseDoc);
                paletteOk = paletteOk && reopened == nullptr;
            }
            if (! paletteOk)
                std::cout << "FAIL floating dynamics and articulation palette\n";
            mouseOk = mouseOk && paletteOk;
            editor->armExpressionForTest ("pppp");
            editor->setDocument (&document);
            click (0, false);
            mouseOk = mouseOk && document.identity() == identity && document.undoCount() == priorUndo;
            std::cout << "By mouse dynamics gestures, layer, filter and undo " << (mouseOk ? "PASS" : "FAIL") << std::endl;
            ok = ok && mouseOk;
        }
        for (int i = 0; i < (int) score.events.size(); ++i)
            ok = lab->selectEventInScoreForTest (false, i, i != 0) && ok;
        ok = ok && lab->selectEventInScoreForTest (true, 0, true)
            && button->isEnabled() && lab->editSelectedDynamicsForTest (std::nullopt);
        const auto midiAfter = guerrero::exportCompositionMidi (document.composition());
        const auto& events = document.composition().events;
        ok = ok && events[0].hasDynamicMark() && ! events[1].hasDynamicMark()
            && events[2].hasDynamicMark() && events[3].hasDynamicMark()
            && events[4].hasDynamicMark() && ! events[5].hasDynamicMark()
            && document.composition().secondLayer[0].hasDynamicMark()
            && document.undoCount() == priorUndo + 1
            && midiBefore.success && midiAfter.success && midiBefore.bytes == midiAfter.bytes;
        lab->undoDocument();
        ok = ok && document.identity() == identity
            && lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 1, true)
            && lab->editSelectedDynamicsForTest (0.05)
            && document.composition().events[0].dynamics == 0.05
            && document.composition().events[1].dynamics == 0.26
            && document.composition().secondLayer[1].dynamics == 0.05
            && document.composition().secondLayer[1].hasDynamicMark()
            && document.undoCount() == priorUndo + 1;
        lab->undoDocument();
        ok = ok && document.identity() == identity;
        using guerrero::WrittenDynamic;
        bool marksOk = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (false, 1, true)
            && lab->selectEventInScoreForTest (true, 1, true)
            && lab->editSelectedDynamicsForTest (std::nullopt, WrittenDynamic::Sfz)
            && lab->editSelectedDynamicsForTest (std::nullopt);
        const auto accentedMidi = guerrero::exportCompositionMidi (document.composition());
        marksOk = marksOk && document.composition().events[0].hasDynamicMark()
            && document.composition().events[1].hasDynamicMark()
            && document.composition().events[0].writtenDynamic() == WrittenDynamic::Sfz
            && document.composition().secondLayer[1].writtenDynamic() == WrittenDynamic::Sfz
            && accentedMidi.success && accentedMidi.bytes == midiBefore.bytes
            && lab->selectEventInScoreForTest (false, 2)
            && lab->editSelectedDynamicsForTest (1.0, WrittenDynamic::Ffff)
            && lab->selectEventInScoreForTest (false, 4)
            && lab->editSelectedDynamicsForTest (std::nullopt, WrittenDynamic::Sffff);
        const auto written = guerrero::saveComposition (document.composition());
        const auto restored = written.success ? guerrero::loadComposition (written.text) : guerrero::CompositionLoadResult {};
        const auto xml = guerrero::exportCompositionMusicXml (document.composition());
        const auto firstSfz = xml.text.find ("<sfz/>");
        marksOk = marksOk && restored.success && restored.composition.events[2].writtenDynamic() == WrittenDynamic::Ffff
            && restored.composition.events[4].writtenDynamic() == WrittenDynamic::Sffff
            && restored.composition.secondLayer[1].writtenDynamic() == WrittenDynamic::Sfz
            && xml.success && firstSfz != std::string::npos && xml.text.find ("<sfz/>", firstSfz + 6) != std::string::npos
            && xml.text.find ("<ffff/>") != std::string::npos
            && xml.text.find ("<other-dynamics>sffff</other-dynamics>") != std::string::npos;
        marksOk = marksOk && lab->editSelectedDynamicsForTest (0.36)
            && document.composition().events[4].writtenDynamic() == WrittenDynamic::Automatic;
        lab->undoDocument();
        marksOk = marksOk && document.composition().events[4].writtenDynamic() == WrittenDynamic::Sffff;
        if (! marksOk)
            std::cout << "FAIL written dynamics round-trip, playback preservation or MusicXML\n";
        ok = ok && marksOk;

        // Measure the opening of each rendered wedge independently of the label font.
        auto hairpinScore = score;
        hairpinScore.events = {note (1, 0, 60, 0.25), note (2, 2, 64, 0.75), note (3, 4, 60, 0.25)};
        hairpinScore.secondLayer.clear();
        auto wedgeView = std::make_unique<ScoreView>();
        wedgeView->setSize (960, 400);
        const auto openings = [&]
        {
            wedgeView->setComposition (&hairpinScore);
            wedgeView->setDynamicHairpins (false);
            const auto before = wedgeView->createComponentSnapshot (wedgeView->getLocalBounds());
            wedgeView->setDynamicHairpins (true);
            const auto after = wedgeView->createComponentSnapshot (wedgeView->getLocalBounds());
            std::vector<int> spans;
            for (int x = 0; x < before.getWidth(); ++x)
            {
                int top = before.getHeight(), bottom = -1;
                for (int y = 0; y < before.getHeight(); ++y)
                    if (before.getPixelAt (x, y) != after.getPixelAt (x, y))
                    {
                        top = std::min (y, top);
                        bottom = y;
                    }
                if (bottom >= top)
                    spans.push_back (bottom - top);
            }
            return spans;
        };
        const auto wedges = openings();
        bool hairpinsOk = wedges.size() > 20 && wedges.front() < wedges[wedges.size() / 2]
            && wedges.back() < wedges[wedges.size() / 2];
        hairpinScore.events[1].voiceId = 2;
        hairpinsOk = hairpinsOk && openings().empty();
        hairpinScore.events[1].voiceId = 1;
        hairpinScore.secondLayer.push_back (hairpinScore.events[1]);
        hairpinScore.events.erase (hairpinScore.events.begin() + 1);
        hairpinsOk = hairpinsOk && openings().empty();
        hairpinScore.secondLayer.clear();
        hairpinsOk = hairpinsOk && openings().empty();
        if (! hairpinsOk)
            std::cout << "FAIL dynamic hairpin direction, voice, layer or equal levels\n";
        ok = ok && hairpinsOk;

        guerrero::Composition labelScore;
        labelScore.events = {note (1, 0, 76, 0.30), note (2, 1, 68, 0.5)};
        labelScore.secondLayer = {note (3, 1, 84, 0.8)};
        labelScore.secondLayer[0].setWrittenDynamic (WrittenDynamic::Sfz);
        auto view = std::make_unique<ScoreView>();
        view->setSize (640, 380);
        view->setComposition (&labelScore);
        const auto rulerPosition = view->eventBounds (0).getY();
        view->setDynamicsBesideNotes (true);
        const auto primary = view->eventBounds (0);
        const auto overlay = view->eventBounds (0, true);
        const auto renderLabels = [&view] { return view->createComponentSnapshot (view->getLocalBounds()); };
        const auto labelled = renderLabels();
        const auto differsBelow = [] (const juce::Image& a, const juce::Image& b, juce::Rectangle<float> box)
        {
            const auto y = (int) std::ceil (box.getBottom()) + 6;
            const auto x = (int) box.getX() + 2;
            for (int dy = 0; dy < 13; ++dy)
                for (int dx = 0; dx < 30; ++dx)
                    if (a.getPixelAt (x + dx, y + dy) != b.getPixelAt (x + dx, y + dy))
                        return true;
            return false;
        };
        labelScore.events[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
        const auto omittedPrimary = renderLabels();
        view->setShowSecondLayer (false);
        const auto omittedOverlay = renderLabels();
        view->setShowSecondLayer (true);
        view->setShowDynamics (false);
        const auto disabled = renderLabels();
        const bool placementOk = rulerPosition > primary.getY()
            && differsBelow (labelled, omittedPrimary, primary)
            && ! differsBelow (labelled, omittedPrimary, overlay)
            && differsBelow (omittedPrimary, omittedOverlay, overlay)
            && differsBelow (omittedPrimary, disabled, overlay);
        if (! placementOk)
            std::cout << "FAIL note dynamics placement or visibility\n";
        ok = ok && placementOk;
        // A written change must affect only its own voice's label strip.
        auto laneScore = labelScore;
        laneScore.events[0].notationFlags = 0;
        laneScore.secondLayer[0].voiceId = 2;
        ScoreView lanes;
        lanes.setSize (640, 380);
        lanes.setComposition (&laneScore);
        lanes.setDynamicsBesideNotes (true);
        lanes.setShowDurationOverview (true);
        const auto snapshot = [&] { return lanes.createComponentSnapshot (lanes.getLocalBounds()); };
        const auto stripChanged = [] (const juce::Image& a, const juce::Image& b, int bottom)
        {
            for (int y = bottom - 14; y < bottom - 1; ++y)
                for (int x = 0; x < a.getWidth(); ++x)
                    if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                        return true;
            return false;
        };
        const auto checkLanes = [&] (int middle, int bottom)
        {
            const auto both = snapshot();
            laneScore.events[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
            const auto primaryHidden = snapshot();
            laneScore.secondLayer[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
            const auto bothHidden = snapshot();
            laneScore.events[0].notationFlags = 0;
            laneScore.secondLayer[0].notationFlags = 0;
            laneScore.secondLayer[0].setWrittenDynamic (WrittenDynamic::Sfz);
            return stripChanged (both, primaryHidden, middle)
                && ! stripChanged (both, primaryHidden, bottom)
                && ! stripChanged (primaryHidden, bothHidden, middle)
                && stripChanged (primaryHidden, bothHidden, bottom);
        };
        const auto overview = lanes.durationOverviewBoundsForTest();
        bool lanesOk = checkLanes ((int) overview.getCentreY(), (int) overview.getBottom());
        lanes.setShowPitch (false);
        const auto firstBar = lanes.eventBounds (0);
        const auto secondBar = lanes.eventBounds (0, true);
        const auto laneHeight = secondBar.getY() - firstBar.getY();
        const auto laneEnd = firstBar.getCentreY() + (laneHeight + 16.0f) * 0.5f;
        lanesOk = lanesOk && checkLanes ((int) laneEnd, (int) (laneEnd + laneHeight));
        // The Campos line style keeps the hit boxes and shows both ends
        // even when a dynamic is erased or two adjacent notes share a colour.
        lanes.setDurationLines (true);
        const auto lines = snapshot();
        const int centre = (int) firstBar.getCentreY();
        const int mid = (int) firstBar.getCentreX();
        const int release = (int) firstBar.getRight();
        const auto ink = lines.getPixelAt (mid, centre);
        const int overlayRow = (int) secondBar.getCentreY();
        const int overlayX = (int) secondBar.getCentreX();
        const auto doubleLine = lines.getPixelAt (overlayX, overlayRow - 1);
        bool linesOk = lanes.showsDurationLines() && lanes.eventBounds (0) == firstBar
            && lanes.eventBounds (0, true) == secondBar
            && ink != lines.getPixelAt (mid, centre + 2)
            && ink == lines.getPixelAt ((int) firstBar.getX(), centre - 2)
            && ink == lines.getPixelAt (release, centre + 2)
            && ink != lines.getPixelAt (release + 2, centre)
            && doubleLine == lines.getPixelAt (overlayX, overlayRow + 1)
            && doubleLine != lines.getPixelAt (overlayX, overlayRow);
        laneScore.events[1].startTime = {1, 2};
        laneScore.events[1].dynamics = laneScore.events[0].dynamics;
        const auto adjacent = snapshot();
        linesOk = linesOk && adjacent.getPixelAt (release, centre - 2) == ink
            && adjacent.getPixelAt (release + 3, centre) == ink
            && adjacent.getPixelAt (release + 3, centre - 2) != ink;
        laneScore.events[1].duration = {7, 2};
        const auto ending = snapshot();
        const int edge = (int) lanes.eventBounds (1).getRight() - 1;
        linesOk = linesOk && edge < ending.getWidth() && ending.getPixelAt (edge, centre + 2) == ink;
        laneScore.events[1].duration = {4, 1};
        linesOk = linesOk && snapshot().getPixelAt (edge, centre + 2) != ink;
        laneScore.events[1] = labelScore.events[1];
        laneScore.events[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
        const auto noLabel = snapshot();
        bool labelChanged = false;
        for (int dy = 4; dy < 17; ++dy)
            for (int dx = 1; dx < 36; ++dx)
            {
                const int x = (int) firstBar.getX() + dx;
                labelChanged |= lines.getPixelAt (x, centre + dy) != noLabel.getPixelAt (x, centre + dy);
            }
        laneScore.events[0].notationFlags = 0;
        lanes.setShowPitch (true);
        lanes.setShowDynamics (false);
        const auto linearOverview = snapshot();
        const auto pitchBox = lanes.eventBounds (0);
        const int overviewY = (int) (overview.getY() + overview.getHeight() * 0.25f);
        const auto overviewInk = linearOverview.getPixelAt (mid, overviewY);
        lanes.setDurationLines (false);
        const auto bars = snapshot();
        linesOk = linesOk && labelChanged && overviewInk == linearOverview.getPixelAt (release, overviewY + 2)
            && overviewInk != linearOverview.getPixelAt (mid, overviewY + 2)
            && bars.getPixelAt (mid, overviewY + 2) != linearOverview.getPixelAt (mid, overviewY + 2)
            && bars.getPixelAt (mid, (int) pitchBox.getCentreY()) == linearOverview.getPixelAt (mid, (int) pitchBox.getCentreY());
        // A pitch stroke occupies one row for each chord member, without
        // narrowing the boxes used to select and resize the events.
        laneScore.events[0].chord = {*laneScore.events[1].pitch};
        const std::vector<guerrero::MusicalEvent> draft {note (4, 2, 76, 0.6)};
        lanes.setPreviewEvents (&draft);
        const auto primaryBox = lanes.eventBounds (0);
        const auto otherBox = lanes.eventBounds (0, true);
        const auto lowBox = lanes.eventBounds (1);
        lanes.setPitchLines (true);
        const auto thin = snapshot();
        const auto singleRow = [&] (float x, float y)
        {
            const auto pixel = thin.getPixelAt ((int) x, (int) y);
            return pixel == thin.getPixelAt ((int) x + 1, (int) y)
                && pixel != thin.getPixelAt ((int) x, (int) y - 1)
                && pixel != thin.getPixelAt ((int) x, (int) y + 1);
        };
        const auto draftX = 2 * lowBox.getCentreX() - primaryBox.getCentreX();
        const bool thinOk = lanes.showsPitchLines() && lanes.eventBounds (0) == primaryBox
            && lanes.eventBounds (0, true) == otherBox
            && singleRow (primaryBox.getCentreX(), primaryBox.getCentreY())
            && singleRow (primaryBox.getCentreX(), lowBox.getCentreY())
            && singleRow (otherBox.getCentreX(), otherBox.getCentreY())
            && singleRow (draftX, primaryBox.getCentreY())
            && thin.getPixelAt ((int) draftX, (int) primaryBox.getCentreY()) == juce::Colour (0xffff78c8);
        if (! thinOk)
            std::cout << "FAIL thin pitch lines for chords, second layer and preview\n";
        linesOk = linesOk && thinOk;
        lanes.setPitchLines (false);
        lanes.setPreviewEvents (nullptr);
        laneScore.events[0].chord.clear();
        lanes.setShowDynamics (true);
        if (! linesOk)
            std::cout << "FAIL duration lines, stroke " << ink.toString() << ", tick "
                      << lines.getPixelAt (release, centre + 2).toString() << ", label " << labelChanged
                      << ", overview " << overviewInk.toString() << ", overlay " << doubleLine.toString() << "\n";
        lanesOk = lanesOk && linesOk;
        // Eight compact lanes leave room for the attack tick only. Changing
        // the mark's text must not spill ink into any neighbouring lane.
        lanes.setShowPitch (true);
        for (int voice = 3; voice <= 8; ++voice)
        {
            auto extra = note ((guerrero::EventId) voice + 1, 0, 76, 0.5);
            extra.voiceId = (guerrero::VoiceId) voice;
            laneScore.events.push_back (extra);
        }
        lanes.setComposition (&laneScore);
        const auto compact = lanes.durationOverviewBoundsForTest().toNearestInt();
        const auto compactSnapshot = [&] { return lanes.createComponentSnapshot (compact); };
        const auto compactMarked = compactSnapshot();
        laneScore.secondLayer[0].setWrittenDynamic (WrittenDynamic::Sffff);
        const auto compactRenamed = compactSnapshot();
        laneScore.secondLayer[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
        const auto compactErased = compactSnapshot();
        bool foundTick = false;
        for (int y = 0; y < compact.getHeight(); ++y)
            for (int x = 0; x < compact.getWidth(); ++x)
            {
                const auto pixel = compactMarked.getPixelAt (x, y);
                lanesOk = lanesOk && pixel == compactRenamed.getPixelAt (x, y);
                if (pixel != compactErased.getPixelAt (x, y))
                {
                    foundTick = true;
                    lanesOk = lanesOk && y >= compact.getHeight() / 8 && y < (compact.getHeight() + 3) / 4;
                }
            }
        lanesOk = lanesOk && foundTick;
        // The narrow line style leaves room for small labels in the same eight lanes.
        lanes.setDurationLines (true);
        const auto bareLines = compactSnapshot();
        laneScore.secondLayer[0].setWrittenDynamic (WrittenDynamic::Sfz);
        laneScore.secondLayer[0].notationFlags &= ~guerrero::MusicalEvent::kFlagHideDynamicMark;
        const auto withText = compactSnapshot();
        bool compactText = false;
        for (int y = 0; y < compact.getHeight(); ++y)
            for (int x = 0; x < compact.getWidth(); ++x)
                if (bareLines.getPixelAt (x, y) != withText.getPixelAt (x, y))
                {
                    compactText = true;
                    lanesOk = lanesOk && y >= compact.getHeight() / 8 && y < (compact.getHeight() + 3) / 4;
                }
        lanesOk = lanesOk && compactText;
        if (! lanesOk)
            std::cout << "FAIL voice dynamics in duration view or overview\n";
        ok = ok && lanesOk;

        using Articulation = guerrero::WrittenArticulation;
        score.events[0].articulation = 42;
        document.setComposition (score);
        const auto unarticulatedMidi = guerrero::exportCompositionMidi (score);
        bool articulationOk = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->toggleSelectedArticulationForTest (Articulation::Accent)
            && lab->toggleSelectedArticulationForTest (Articulation::Staccato)
            && lab->toggleSelectedArticulationForTest (Articulation::Trill)
            && lab->toggleSelectedArticulationForTest (Articulation::Tremolo)
            && lab->toggleSelectedArticulationForTest (Articulation::Fermata)
            && lab->setSelectedTechnique (6)
            && ! lab->setSelectedTechnique (6)
            && ! lab->setSelectedTechnique (255);
        const auto marksFile = guerrero::saveComposition (document.composition());
        const auto marksReload = marksFile.success ? guerrero::loadComposition (marksFile.text)
                                                  : guerrero::CompositionLoadResult {};
        const auto marksXml = guerrero::exportCompositionMusicXml (document.composition());
        const auto articulatedMidi = guerrero::exportCompositionMidi (document.composition());
        articulationOk = articulationOk && marksReload.success
            && marksReload.composition.events[0].hasWrittenArticulation (Articulation::Accent)
            && marksReload.composition.events[0].hasWrittenArticulation (Articulation::Staccato)
            && marksReload.composition.events[0].hasWrittenArticulation (Articulation::Trill)
            && marksReload.composition.events[0].hasWrittenArticulation (Articulation::Tremolo)
            && marksReload.composition.secondLayer[0].hasWrittenArticulation (Articulation::Fermata)
            && marksReload.composition.secondLayer[0].hasWrittenArticulation (Articulation::Staccato)
            && marksReload.composition.events[0].writtenTechnique == 6
            && marksReload.composition.secondLayer[0].writtenTechnique == 6
            && marksXml.text.find ("<technical><other-technical>Pizz.</other-technical></technical>") != std::string::npos
            && marksReload.composition.events[0].articulation == 42
            && marksXml.success && marksXml.text.find ("<articulations><accent/><staccato/></articulations>") != std::string::npos
            && marksXml.text.find ("<ornaments><trill-mark/><tremolo type=\"single\">3</tremolo></ornaments>") != std::string::npos
            && marksXml.text.find ("<fermata type=\"upright\">normal</fermata>") != std::string::npos
            && unarticulatedMidi.success && articulatedMidi.success && articulatedMidi.bytes == unarticulatedMidi.bytes;
        view->setComposition (&document.composition());
        const auto noteWithArticulation = view->eventBounds (0);
        view->setShowArticulations (true);
        const auto markedArticulation = renderLabels();
        view->setShowArticulations (false);
        view->setShowTechniques (true);
        const auto techniqueOnly = renderLabels();
        view->setShowTechniques (false);
        articulationOk = articulationOk && differsBelow (markedArticulation, techniqueOnly, noteWithArticulation)
            && differsBelow (techniqueOnly, renderLabels(), noteWithArticulation)
            && lab->toggleSelectedArticulationForTest (Articulation::Accent)
            && ! document.composition().events[0].hasWrittenArticulation (Articulation::Accent)
            && lab->eraseSelectedForTest (CompositionLabComponent::EraseMode::Articulations)
            && document.composition().events[0].writtenArticulations == 0
            && document.composition().secondLayer[0].writtenArticulations == 0
            && document.composition().events[0].writtenTechnique == 6
            && lab->eraseSelectedForTest (CompositionLabComponent::EraseMode::Techniques)
            && document.composition().events[0].writtenTechnique == 0
            && document.composition().secondLayer[0].writtenTechnique == 0;
        lab->undoDocument();
        articulationOk = articulationOk && document.composition().events[0].writtenTechnique == 6;
        lab->undoDocument();
        articulationOk = articulationOk && document.composition().events[0].hasWrittenArticulation (Articulation::Staccato);
        if (! articulationOk)
            std::cout << "FAIL written articulation selection, rendering, interchange or undo\n";
        ok = ok && articulationOk;
        const auto beforePedal = document.identity();
        const auto pedalMidi = guerrero::exportCompositionMidi (document.composition());
        bool pedalOk = lab->selectEventInScoreForTest (true, 0) && lab->setSelectedTechnique (31)
            && lab->selectEventInScoreForTest (true, 1) && lab->setSelectedTechnique (32);
        const auto pedalXml = guerrero::exportCompositionMusicXml (document.composition());
        const auto afterPedalMidi = guerrero::exportCompositionMidi (document.composition());
        const auto down = pedalXml.text.find ("<pedal type=\"start\"");
        const auto releasePedal = pedalXml.text.find ("<pedal type=\"stop\"");
        pedalOk = pedalOk && pedalXml.success && down < releasePedal && releasePedal != std::string::npos
            && pedalMidi.success && afterPedalMidi.success && pedalMidi.bytes == afterPedalMidi.bytes;
        lab->undoDocument();
        lab->undoDocument();
        if (! pedalOk || document.identity() != beforePedal)
        {
            std::cout << "FAIL second-layer pedal directions, MIDI or undo\n";
            ok = false;
        }
        score.events[0].materialId = 23;
        score.events[1].materialId = 7;
        score.secondLayer[0].materialId = 23;
        document.setComposition (score);
        const auto uneditedMaterialScore = document.identity();
        bool scopeOk = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (false, 1, true)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->editSelectedDynamicsForTest (std::nullopt, WrittenDynamic::Automatic, 23)
            && document.identity() == uneditedMaterialScore
            && lab->editSelectedDynamicsForTest (0.87, WrittenDynamic::Automatic, 23)
            && document.composition().events[0].dynamics == 0.87
            && document.composition().events[1].dynamics == 0.26
            && document.composition().secondLayer[0].dynamics == 0.87
            && lab->setSelectedTechnique (1, 23)
            && document.composition().events[0].writtenTechnique == 1
            && document.composition().events[1].writtenTechnique == 0
            && document.composition().secondLayer[0].writtenTechnique == 1
            && lab->toggleSelectedArticulationForTest (Articulation::Tenuto, 23)
            && document.composition().events[0].hasWrittenArticulation (Articulation::Tenuto)
            && ! document.composition().events[1].hasWrittenArticulation (Articulation::Tenuto)
            && document.composition().secondLayer[0].hasWrittenArticulation (Articulation::Tenuto);
        lab->undoDocument();
        lab->undoDocument();
        lab->undoDocument();
        scopeOk = scopeOk && document.identity() == uneditedMaterialScore;
        if (! scopeOk)
            std::cout << "FAIL material-scoped dynamics and articulation edits\n";
        ok = ok && scopeOk;

        // A chord and a sustained note share a material across layers.
        // Leave the selected other material and a silent note unchanged.
        score.events[0].chord = {{84}};
        score.events[0].dynamics = 100.0 / 127.0;
        score.events[0].setWrittenDynamic (WrittenDynamic::Sfz);
        score.events[2].materialId = 23;
        score.events[2].dynamics = 0;
        score.secondLayer[0].dynamics = 20.0 / 127.0;
        score.secondLayer[0].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
        document.setComposition (score);
        lab->refreshFromDocument();
        const auto shapeIdentity = document.identity();
        const auto shapeUndo = document.undoCount();
        const auto selectShape = [&]
        {
            return lab->selectEventInScoreForTest (false, 0)
                && lab->selectEventInScoreForTest (false, 1, true)
                && lab->selectEventInScoreForTest (false, 2, true)
                && lab->selectEventInScoreForTest (true, 0, true);
        };
        bool shapeOk = selectShape() && ! lab->shapeDynamicsForTest (false, "0", "50", 23)
            && ! lab->shapeDynamicsForTest (false, "64", "401", 23)
            && ! lab->shapeDynamicsForTest (true, "1", "128", 23)
            && document.identity() == shapeIdentity && document.undoCount() == shapeUndo
            && lab->shapeDynamicsForTest (false, "70", "50", 23)
            && document.composition().events[0].dynamics == 90.0 / 127.0
            && document.composition().events[0].writtenDynamic() == WrittenDynamic::Sfz
            && document.composition().events[1].dynamics == 0.26
            && document.composition().events[2].dynamics == 0
            && document.composition().secondLayer[0].dynamics == 50.0 / 127.0
            && ! document.composition().secondLayer[0].hasDynamicMark()
            && document.undoCount() == shapeUndo + 1;
        lab->undoDocument();
        shapeOk = shapeOk && document.identity() == shapeIdentity && selectShape()
            && lab->shapeDynamicsForTest (false, "120", "200", 23)
            && document.composition().events[0].dynamics == 1.0
            && document.composition().secondLayer[0].dynamics == 113.0 / 127.0;
        lab->undoDocument();
        shapeOk = shapeOk && document.identity() == shapeIdentity && selectShape()
            && lab->shapeDynamicsForTest (true, "12", "102", 23)
            && document.composition().events[0].dynamics == 102.0 / 127.0
            && document.composition().secondLayer[0].dynamics == 12.0 / 127.0
            && lab->selectEventInScoreForTest (false, 0)
            && lab->scoreViewForTest().eventReadoutForTest().contains ("102/127");
        const auto midiShape = guerrero::exportCompositionMidi (document.composition());
        const auto midiCopy = guerrero::importMidi (midiShape.bytes.data(), midiShape.bytes.size());
        shapeOk = shapeOk && midiShape.success && midiCopy.success
            && std::any_of (midiCopy.composition.events.begin(), midiCopy.composition.events.end(),
                            [] (const auto& event) { return event.dynamics == 102.0 / 127.0; })
            && std::any_of (midiCopy.composition.events.begin(), midiCopy.composition.events.end(),
                            [] (const auto& event) { return event.dynamics == 12.0 / 127.0; });
        const auto shaped = guerrero::saveComposition (document.composition());
        const auto reloaded = guerrero::loadComposition (shaped.text);
        shapeOk = shapeOk && shaped.success && reloaded.success
            && reloaded.composition.events.front().dynamics == 102.0 / 127.0;
        lab->undoDocument();
        shapeOk = shapeOk && document.identity() == shapeIdentity;
        if (! shapeOk)
            std::cout << "FAIL material dynamics balance, contour, readout or undo\n";
        ok = ok && shapeOk;

        guerrero::Composition curves;
        curves.events = {note (1, 0, 60, 0.5), note (2, 0, 62, 0.5), note (3, 2, 70, 0.5),
                         note (4, 3, 84, 0.5), note (5, 3, 68, 0.5), note (6, 5, 60, 0.5),
                         note (7, 2, 61, 0.5), note (8, 1, 95, 0.5), note (9, 1, 88, 0.5)};
        curves.events[1].startTime = {1, 2};
        curves.events[1].setWrittenDynamic (WrittenDynamic::Sfz);
        curves.events[2].chord = {{84}};
        curves.events[4].startTime = {7, 2};
        curves.events[7].voiceId = 2;
        curves.events[8].materialId = 3;
        curves.secondLayer = {note (1, 0, 110, 0.5), note (2, 1, 108, 0.5), note (3, 4, 102, 0.5)};
        curves.secondLayer[1].notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
        document.setComposition (curves);
        lab->refreshFromDocument();
        const auto curveIdentity = document.identity();
        const auto selectCurves = [&]
        {
            for (int i = 0; i < (int) curves.events.size(); ++i)
                if (! lab->selectEventInScoreForTest (false, i, i != 0))
                    return false;
            for (int i = 0; i < (int) curves.secondLayer.size(); ++i)
                if (! lab->selectEventInScoreForTest (true, i, true))
                    return false;
            return true;
        };
        const auto patternUndo = document.undoCount();
        bool explicitOk = selectCurves() && ! lab->applyDynamicsPatternForTest ("ff@128")
            && ! lab->applyDynamicsPatternForTest ("fff@-1") && ! lab->applyDynamicsPatternForTest ("ff@")
            && lab->applyDynamicsPatternForTest ("ff@93, ff@105, fff@116");
        const auto explicitFile = guerrero::saveComposition (document.composition());
        const auto explicitScore = guerrero::loadComposition (explicitFile.text);
        const auto explicitXml = guerrero::exportCompositionMusicXml (document.composition());
        explicitOk = explicitOk && explicitFile.success && explicitScore.success
            && explicitScore.composition.secondLayer[0].writtenDynamic() == WrittenDynamic::Ff
            && explicitScore.composition.secondLayer[0].dynamics == 93.0 / 127
            && explicitScore.composition.secondLayer[1].writtenDynamic() == WrittenDynamic::Ff
            && explicitScore.composition.secondLayer[1].dynamics == 105.0 / 127
            && explicitScore.composition.secondLayer[2].writtenDynamic() == WrittenDynamic::Fff
            && explicitScore.composition.secondLayer[2].dynamics == 116.0 / 127
            && explicitXml.success && explicitXml.text.find ("<ff/>") != std::string::npos
            && explicitXml.text.find ("<fff/>") != std::string::npos
            && lab->selectEventInScoreForTest (true, 0)
            && lab->selectEventInScoreForTest (true, 1, true)
            && lab->selectEventInScoreForTest (true, 2, true)
            && lab->buildDynamicsPatternForTest() && lab->dynamicsPatternForTest() == "ff@93, ff@105, fff@116";
        lab->undoDocument();
        if (! explicitOk || document.identity() != curveIdentity)
        {
            std::cout << "FAIL explicit Campos dynamics, pattern capture, reload, MusicXML or undo\n";
            ok = false;
        }
        bool patternOk = selectCurves();
        for (auto invalid : {"", "p,,f", "mf, f+", "sfz+ff", "p, unknown", "ff,", "trill+trill"})
            patternOk &= ! lab->applyDynamicsPatternForTest (invalid);
        patternOk = patternOk && document.identity() == curveIdentity && document.undoCount() == patternUndo
            && lab->applyDynamicsPatternForTest ("mf+Accent, ., sfz+tenuto, ffff", 0);
        const auto& patterned = document.composition();
        patternOk = patternOk && patterned.events[0].dynamics == 0.65
            && patterned.events[0].hasWrittenArticulation (Articulation::Accent)
            && patterned.events[1].writtenDynamic() == WrittenDynamic::Sfz && patterned.events[1].dynamics == 0.5
            && patterned.events[2].writtenDynamic() == WrittenDynamic::Sfz
            && patterned.events[2].hasWrittenArticulation (Articulation::Tenuto)
            && patterned.events[2].dynamics == 0.5 && patterned.events[2].chord == curves.events[2].chord
            && patterned.events[6].writtenDynamic() == WrittenDynamic::Sfz
            && patterned.events[6].hasWrittenArticulation (Articulation::Tenuto)
            && patterned.events[3].writtenDynamic() == WrittenDynamic::Ffff && patterned.events[3].dynamics == 1
            && patterned.events[4].dynamics == 0.65 && patterned.events[5].dynamics == 0.5
            && patterned.events[7].dynamics == 0.65 && patterned.events[8].dynamics == 0.5
            && patterned.secondLayer[0].dynamics == 0.65 && ! patterned.secondLayer[1].hasDynamicMark()
            && patterned.secondLayer[2].writtenDynamic() == WrittenDynamic::Sfz
            && document.undoCount() == patternUndo + 1;
        patternOk = patternOk && selectCurves()
            && lab->applyDynamicsPatternForTest ("mf+accent, ., sfz+tenuto, ffff", 0)
            && document.undoCount() == patternUndo + 1;
        const auto patternIdentity = document.identity();
        patternOk = patternOk && lab->selectEventInScoreForTest (true, 2)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->selectEventInScoreForTest (true, 1, true)
            && lab->buildDynamicsPatternForTest()
            && lab->dynamicsPatternForTest() == "mf+accent, ., sfz+tenuto"
            && lab->selectEventInScoreForTest (false, 0, true)
            && ! lab->buildDynamicsPatternForTest()
            && lab->dynamicsPatternForTest() == "mf+accent, ., sfz+tenuto"
            && document.identity() == patternIdentity && document.undoCount() == patternUndo + 1;
        lab->undoDocument();
        patternOk = patternOk && document.identity() == curveIdentity && selectCurves()
            && lab->applyDynamicsPatternForTest (lab->dynamicsPatternForTest(), 0)
            && document.composition().events[0].hasWrittenArticulation (Articulation::Accent)
            && document.composition().events[2].hasWrittenArticulation (Articulation::Tenuto)
            && document.composition().events[3].dynamics == 0.65
            && lab->selectEventInScoreForTest (false, 2)
            && lab->selectEventInScoreForTest (false, 6, true)
            && lab->selectEventInScoreForTest (false, 8, true)
            && lab->buildDynamicsPatternForTest (0)
            && lab->dynamicsPatternForTest() == "sfz+tenuto";
        lab->undoDocument();
        if (! patternOk || document.identity() != curveIdentity)
        {
            std::cout << "FAIL expression pattern validation, attack grouping, filters or undo\n";
            ok = false;
        }
        bool curvesOk = selectCurves() && lab->shapeDynamicsForTest (true, "20", "120", 0, true);
        const auto& shapedScore = document.composition();
        const int expectedLevels[] {20, 45, 120, 120, 95, 20, 120, 70};
        for (size_t i = 0; i < std::size (expectedLevels); ++i)
            curvesOk &= shapedScore.events[i].dynamics == expectedLevels[i] / 127.0;
        curvesOk = curvesOk && shapedScore.events[1].writtenDynamic() == WrittenDynamic::Sfz
            && shapedScore.events[8].dynamics == 0.5 && ! shapedScore.secondLayer[1].hasDynamicMark()
            && shapedScore.secondLayer[1].dynamics == 95.0 / 127.0;
        lab->undoDocument();
        curvesOk = curvesOk && document.identity() == curveIdentity && selectCurves()
            && lab->shapeDynamicsForTest (true, "120", "20", 0, true)
            && shapedScore.events[1].dynamics == 95.0 / 127.0 && shapedScore.secondLayer[1].dynamics == 45.0 / 127.0;
        lab->undoDocument();

        curves.events[0].duration = {1, 4};
        curves.events[1].duration = {1, 8};
        curves.events[6].duration = {2, 3};
        document.setComposition (curves);
        lab->refreshFromDocument();
        const auto rangeIdentity = document.identity();
        const auto rangeUndo = document.undoCount();
        const auto priorPattern = lab->dynamicsPatternForTest();
        bool rangeOk = selectCurves()
            && ! lab->applyDynamicsPatternForTest ("ff", 0, "1/0", "1")
            && ! lab->applyDynamicsPatternForTest ("ff", 0, "1", "1/2")
            && ! lab->applyDynamicsPatternForTest ("ff", 0, "-1", "")
            && ! lab->applyDynamicsPatternForTest ("ff", 0, "0", "0", "2.5")
            && ! lab->applyDynamicsPatternForTest ("ff", 0, "1", "0", "1")
            && lab->dynamicsPatternForTest() == priorPattern
            && document.identity() == rangeIdentity && document.undoCount() == rangeUndo
            && lab->applyDynamicsPatternForTest ("pp, f+accent", 0, "1/4", "2/4", "2");
        const auto& ranged = document.composition();
        rangeOk = rangeOk && ranged.events[0].dynamics == 0.25
            && ranged.events[1].writtenDynamic() == WrittenDynamic::Sfz
            && ranged.events[2].dynamics == 0.5 && ranged.events[6].dynamics == 0.5
            && ranged.events[3].dynamics == 0.77 && ranged.events[3].hasWrittenArticulation (Articulation::Accent)
            && ranged.events[4].dynamics == 0.5 && ranged.events[5].dynamics == 0.25
            && ranged.events[7].dynamics == 0.25 && ranged.events[8].dynamics == 0.5
            && ranged.secondLayer[0].dynamics == 0.25 && ! ranged.secondLayer[1].hasDynamicMark()
            && ranged.secondLayer[2].dynamics == 0.77 && document.undoCount() == rangeUndo + 1;
        lab->undoDocument();
        rangeOk = rangeOk && document.identity() == rangeIdentity && selectCurves()
            && lab->applyDynamicsPatternForTest ("pp", 0, "", "1/2", "0")
            && ranged.events[2].dynamics == 0.25 && ranged.events[6].dynamics == 0.5;
        lab->undoDocument();
        if (! rangeOk || document.identity() != rangeIdentity)
        {
            std::cout << "FAIL duration range, attack interval, material filter or pattern undo\n";
            ok = false;
        }

        curves.events = {note (1, 0, 60, 0.5), note (2, 0, 63, 0.5), note (3, 1, 72, 0.5)};
        curves.events[1].startTime = {1, 5};
        for (auto& point : curves.events)
            point.duration = {1, 5};
        curves.secondLayer.clear();
        curves.rhythmGrids = {{1, {{0, {4, 8, 4, 4}}}}};
        document.setComposition (curves);
        lab->refreshFromDocument();
        const auto meshIdentity = document.identity();
        // The middle and final onsets map to 1/4 and 9/8. The middle
        // level is 20 + 100 * (2/9), rounded to the nearest step.
        const bool meshRamp = lab->toggleWorkingTupletMeshForTest() && selectCurves()
            && lab->scoreViewForTest().scoreMatrix().count ({1, 4}) == 1
            && lab->scoreViewForTest().scoreMatrix().count ({9, 8}) == 1
            && lab->shapeDynamicsForTest (true, "20", "120", {}, true)
            && document.composition().events[1].dynamics == 42.0 / 127.0
            && document.composition().events[1].startTime == guerrero::RationalBeatTime (1, 5)
            && lab->toggleWorkingTupletMeshForTest();
        lab->undoDocument();
        if (! curvesOk || ! meshRamp || document.identity() != meshIdentity)
        {
            std::cout << "FAIL smoothed contour levels, layer separation or mesh timing " << curvesOk << "/" << meshRamp << '\n';
            ok = false;
        }
        const bool meshPattern = lab->toggleWorkingTupletMeshForTest() && selectCurves()
            && lab->applyDynamicsPatternForTest ("pp, f+staccato")
            && document.composition().events[0].dynamics == 0.25
            && document.composition().events[1].dynamics == 0.77
            && document.composition().events[1].hasWrittenArticulation (Articulation::Staccato)
            && document.composition().events[1].startTime == guerrero::RationalBeatTime (1, 5)
            && document.composition().events[2].dynamics == 0.25
            && lab->toggleWorkingTupletMeshForTest();
        lab->undoDocument();
        if (! meshPattern || document.identity() != meshIdentity)
        {
            std::cout << "FAIL expression pattern under tuplet mesh\n";
            ok = false;
        }
        std::cout << (ok ? "Dynamics: palette, expression patterns, repeated marks by voice and layer, unchanged MIDI after cleanup, and undo"
                         : "FAIL selection dynamics palette or repeated markings") << '\n';
        return ok;
    }

    static bool checkScoreDurationEditing()
    {
        using namespace guerrero;
        const auto makeNote = [] (EventId id, VoiceId voice, RationalBeatTime time, RationalBeatTime duration)
        {
            MusicalEvent note;
            note.id = id;
            note.voiceId = voice;
            note.startTime = time;
            note.duration = duration;
            note.pitch = QuarterTonePitch {80};
            return note;
        };
        auto chord = makeNote (1, 1, {1, 5}, {3, 5});
        chord.chord = {{90}};
        chord.dynamics = 0.3;
        auto grace = makeNote (5, 1, {4, 5}, {0, 1});
        grace.notationFlags = MusicalEvent::kFlagGraceNote;
        auto rest = makeNote (6, 1, {1, 1}, {1, 10});
        rest.pitch.reset();

        Composition score;
        score.rhythmGrids = {{1, {{0, {4, 8, 4, 4}}}}};
        score.events = {chord, makeNote (2, 1, {6, 5}, {1, 5}), makeNote (3, 2, {1, 2}, {1, 5}),
                        makeNote (4, 1, {1, 5}, {1, 5}), grace, rest};
        score.secondLayer = {makeNote (1, 1, {1, 5}, {1, 10}), makeNote (2, 1, {9, 10}, {1, 10})};
        upic::GuerreroDocument document;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        const auto original = document.identity();
        const auto originalUndo = document.undoCount();
        const auto& edited = document.composition();
        const bool extended = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->editSelectedDurationsForTest (true)
            && edited.events[0].startTime == chord.startTime && edited.events[0].duration == RationalBeatTime (1)
            && edited.events[0].chord == chord.chord && edited.events[0].dynamics == chord.dynamics
            && edited.secondLayer[0].duration == RationalBeatTime (7, 10)
            && edited.events[3].duration == RationalBeatTime (1, 5)
            && document.undoCount() == originalUndo + 1;
        const auto extendedFile = saveComposition (edited);
        const auto reopened = extendedFile.success ? loadComposition (extendedFile.text) : CompositionLoadResult {};
        const bool undo = document.undo() && document.identity() == original;
        lab->refreshFromDocument();
        const bool shortest = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->editSelectedDurationsForTest (false)
            && edited.events[0].duration == RationalBeatTime (1, 4)
            && edited.secondLayer[0].duration == RationalBeatTime (1, 10);
        const bool originalRestored = document.undo() && document.identity() == original;
        lab->refreshFromDocument();
        const auto relativeDuration = [&] (bool extend, RationalBeatTime expected)
        {
            return lab->selectEventInScoreForTest (false, 0)
                && lab->editSelectedDurationsForTest (extend, true) && edited.events[0].duration == expected;
        };
        const bool relative = relativeDuration (true, {17, 20}) && relativeDuration (true, {1, 1})
            && relativeDuration (false, {3, 4}) && document.undo() && document.undo() && document.undo()
            && document.identity() == original;
        lab->refreshFromDocument();
        const bool working = lab->toggleWorkingTupletMeshForTest()
            && lab->selectEventInScoreForTest (false, 0)
            && lab->editSelectedDurationsForTest (false)
            && edited.events[0].startTime == chord.startTime
            && edited.events[0].duration == RationalBeatTime (1, 5)
            && lab->scoreViewForTest().scoreMatrix().at ({1, 4}).at ({1, false}).durations
                == std::vector<RationalBeatTime> {{1, 4}};
        const auto beforeNoop = document.undoCount();
        const bool lastUnaffected = lab->selectEventInScoreForTest (false, 1)
            && ! lab->editSelectedDurationsForTest (true) && document.undoCount() == beforeNoop;

        auto realised = makeRealisedScoreFixture();
        if (! realised)
            return false;
        auto& events = realised->events;
        events.erase (std::remove_if (events.begin(), events.end(),
            [] (const auto& event) { return event.voiceId == 1; }), events.end());
        DurationSequence durations;
        durations.durations = {{2}, {2}};
        const auto longNotes = realizeThreadToEvents (*realised, realised->threads.front().id, {1, {{0, {4, 4, 4, 4}}}},
            durations, {firstRealisedSequence, {220.0, 60}, {0, 127, InstrumentRangePolicy::Reject}});
        if (! longNotes.success)
        {
            std::cout << "FAIL duration edit fixture: " << longNotes.error << '\n';
            return false;
        }
        events.insert (events.begin(), longNotes.events.begin(), longNotes.events.end());
        lab->toggleWorkingTupletMeshForTest();
        document.setComposition (*realised);
        lab->refreshFromDocument();
        const auto priorRealisation = document.identity();
        const bool detached = lab->selectEventInScoreForTest (false, 0)
            && lab->editSelectedDurationsForTest (false)
            && edited.events[0].duration == RationalBeatTime (1, 4)
            && std::all_of (edited.events.begin(), edited.events.end(), [] (const auto& event)
                { return event.rhythmicProvenance.has_value() == (event.voiceId == 2); })
            && document.undo() && document.identity() == priorRealisation;

        document.setComposition (score);
        lab->refreshFromDocument();
        auto& canvas = lab->scoreViewForTest();
        const auto drag = [&] (float dx, RationalBeatTime expected)
        {
            const auto before = document.undoCount();
            canvas.setSize (960, 400);
            const auto start = canvas.eventBounds (1).getCentre();
            const auto end = start.translated (dx, 0.0f);
            canvas.pointerDown (0, start, juce::ModifierKeys::altModifier);
            canvas.pointerMove (0, end);
            const bool deferred = document.undoCount() == before;
            canvas.pointerUp (0, end);
            const bool changed = expected != score.events[1].duration;
            const bool matches = deferred && canvas.activePointerCount() == 0
                && edited.events[1].duration == expected && edited.events[1].startTime == score.events[1].startTime
                && document.undoCount() == before + (changed ? 1 : 0);
            if (! matches)
                std::cout << "Duration drag dx=" << dx << " at " << start.x << "," << start.y
                          << " expected " << expected.toDouble() << " got " << edited.events[1].duration.toDouble()
                          << " undo " << before << " -> " << document.undoCount()
                          << " selection " << canvas.eventReadoutForTest() << '\n';
            if (changed && matches)
                document.undo();
            lab->refreshFromDocument();
            return matches;
        };
        const bool dragged = drag (3, {1, 5}) && drag (48, {23, 40}) && drag (-48, {1, 8});
        if (! dragged)
            std::cout << "FAIL Alt-drag duration editing\n";
        const bool ok = dragged && extended && reopened.success && undo && shortest && originalRestored
            && relative && working && lastUnaffected && detached;
        if (! ok)
            std::cout << "FAIL duration edit: extension=" << extended << " reload=" << reopened.success
                      << " undo=" << undo << " one slot=" << shortest << " restore=" << originalRestored
                      << " relative=" << relative << " working mesh=" << working << " last note=" << lastUnaffected
                      << " detached sequence=" << detached << '\n';
        return ok;
    }

    static bool checkScoreScrolling()
    {
        using namespace guerrero;
        const auto noteAt = [] (EventId id, VoiceId voice, RationalBeatTime start, RationalBeatTime duration)
        {
            MusicalEvent note;
            note.id = id;
            note.voiceId = voice;
            note.startTime = start;
            note.duration = duration;
            note.pitch = QuarterTonePitch {80};
            return note;
        };
        Composition score;
        score.events = {noteAt (1, 1, {0, 1}, {1, 2}), noteAt (2, 1, {1, 1}, {1, 4}),
                        noteAt (3, 1, {2, 1}, {1, 4}), noteAt (4, 1, {3, 1}, {1, 4})};
        score.secondLayer = {noteAt (2, 2, {1, 4}, {1, 4}), noteAt (3, 2, {3, 2}, {1, 2}),
                             noteAt (4, 2, {3, 1}, {1, 4})};
        upic::GuerreroDocument document;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        const auto& edited = document.composition();
        const auto checkShift = [&] (RationalBeatTime shift)
        {
            return edited.events[1].startTime == score.events[1].startTime + shift
                && edited.events[2].startTime == score.events[2].startTime + shift
                && edited.secondLayer[1].startTime == score.secondLayer[1].startTime + shift
                && edited.events[0].startTime == score.events[0].startTime
                && edited.events[3].startTime == score.events[3].startTime
                && edited.secondLayer[1].duration == score.secondLayer[1].duration;
        };
        const auto beforeUndo = document.undoCount();
        const bool selected = lab->selectEventInScoreForTest (false, 1)
            && lab->selectEventInScoreForTest (false, 2, true) && lab->selectEventInScoreForTest (true, 1, true);
        const bool nudge = selected && lab->scrollSelectedNotesForTest (true, false) && checkShift ({1, 4});
        const bool right = nudge && lab->scrollSelectedNotesForTest (true, true) && checkShift ({3, 4});
        const auto saved = saveComposition (edited);
        const auto reloaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool persisted = reloaded.success
            && reloaded.composition.events[2].startTime == RationalBeatTime (11, 4)
            && reloaded.composition.secondLayer[1].startTime == RationalBeatTime (9, 4);
        const bool left = right && lab->scrollSelectedNotesForTest (false, true) && checkShift ({-1, 2});
        const bool undo = left && ! lab->scrollSelectedNotesForTest (false, false)
            && document.undoCount() == beforeUndo + 3 && document.undo() && checkShift ({3, 4});
        lab->refreshFromDocument();
        const bool lastNote = lab->selectEventInScoreForTest (false, 3) && ! lab->scrollSelectedNotesForTest (true, true)
            && lab->scrollSelectedNotesForTest (true, false) && edited.events[3].startTime == RationalBeatTime (13, 4);

        Composition mesh;
        mesh.rhythmGrids = {{1, {{0, {4, 8, 4, 4}}}}};
        auto grace = noteAt (2, 1, {2, 5}, {0, 1});
        grace.notationFlags = MusicalEvent::kFlagGraceNote;
        mesh.events = {noteAt (1, 1, {1, 5}, {1, 5}), grace};
        document.setComposition (mesh);
        lab->refreshFromDocument();
        const bool meshScroll = lab->toggleWorkingTupletMeshForTest() && lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (false, 1, true) && lab->scrollSelectedNotesForTest (true, false)
            && edited.events[0].startTime == RationalBeatTime (2, 5) && edited.events[0].duration == RationalBeatTime (1, 5)
            && edited.events[1].startTime == RationalBeatTime (3, 5) && edited.events[1].isGraceNote()
            && edited.events[1].duration == RationalBeatTime (0);
        const bool ok = nudge && right && persisted && left && undo && lastNote && meshScroll;
        if (! ok)
            std::cout << "FAIL score scrolling: nudge=" << nudge << " right=" << right << " left=" << left
                      << " reload=" << persisted << " undo=" << undo << " last note=" << lastNote
                      << " mesh=" << meshScroll << '\n';
        return ok;
    }

    static bool checkScoreFilters (guerrero::Composition score)
    {
        score.events[0].materialId = 7;
        score.events[1].materialId = 9;
        score.events[2].materialId = 11;
        score.secondLayer[0].materialId = 7;
        score.secondLayer[0].duration = {2, 3};
        score.secondLayer[0].writtenArticulations = (uint8_t) guerrero::WrittenArticulation::Staccato
                                                 | (uint8_t) guerrero::WrittenArticulation::Accent;
        auto unassigned = score.events[0];
        unassigned.id = 5;
        unassigned.voiceId = 3;
        score.events.push_back (unassigned);
        score.voiceInstruments = {{1, 12}, {2, 12}};
        upic::GuerreroDocument document;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&document);
        auto& filteredView = lab->scoreViewForTest();
        filteredView.setSize (640, 300);
        const auto priorIdentity = document.identity();
        const auto priorUndo = document.undoCount();
        const auto opensReport = [&filteredView] (int key, int modifiers, const juce::String& name)
        {
            const auto handled = filteredView.keyPressed (juce::KeyPress (key, modifiers, 0));
            auto* dialog = juce::ModalComponentManager::getInstance()->getModalComponent (0);
            const auto opened = handled && dialog != nullptr && dialog->getName() == name;
            if (dialog != nullptr)
                dialog->exitModalState (0);
            return opened;
        };
        const auto matrixModifiers = juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier;
        const bool reviewShortcuts = opensReport ('R', matrixModifiers, "Total matrix")
            && opensReport ('E', matrixModifiers, "Dynamics matrix")
            && opensReport ('I', juce::ModifierKeys::ctrlModifier, "Score instruments")
            && document.identity() == priorIdentity && document.undoCount() == priorUndo;
        if (! reviewShortcuts)
            std::cout << "FAIL score review and instrument shortcuts\n";
        bool filterOk = lab->setScoreFiltersForTest ("1,4-6", "7,10-12");
        auto intersection = filteredView.scoreMatrix();
        filterOk = filterOk && intersection.size() == 1 && intersection.begin()->second.size() == 1
            && intersection.begin()->second.at ({1, false}).pitches == std::vector<int> {80, 90, 91}
            && intersection.begin()->second.at ({1, false}).rests == 0;
        const auto hiddenNote = filteredView.eventBounds (0, true).getCentre();
        filteredView.pointerDown (0, hiddenNote);
        filteredView.pointerUp (0, hiddenNote);
        filterOk = filterOk && ! filteredView.hasSelection()
            && ! lab->setScoreFiltersForTest ("6-4", "9")
            && filteredView.scoreMatrix().begin()->second.size() == 1
            && lab->setScoreFiltersForTest ("1-2", "7");
        intersection = filteredView.scoreMatrix();
        filterOk = filterOk && intersection.size() == 1 && intersection.begin()->second.size() == 2;
        filteredView.pointerDown (0, hiddenNote);
        filteredView.pointerUp (0, hiddenNote);
        filterOk = filterOk && filteredView.hasSelection()
            && lab->setScoreFiltersForTest ({}, "7", "10-12") && ! filteredView.hasSelection();
        intersection = filteredView.scoreMatrix();
        filterOk = filterOk && intersection.size() == 1 && intersection.begin()->second.size() == 2
            && intersection.begin()->second.count ({1, false}) == 1
            && intersection.begin()->second.count ({2, true}) == 1
            && ! lab->setScoreFiltersForTest ({}, {}, "4294967296")
            && filteredView.scoreMatrix().begin()->second.size() == 2;
        filteredView.setSystemVoices (std::vector<guerrero::VoiceId> {1, 3});
        intersection = filteredView.scoreMatrix();
        filterOk = filterOk && intersection.size() == 1 && intersection.begin()->second.size() == 1
            && intersection.begin()->second.count ({1, false}) == 1;
        filteredView.setSystemVoices (std::nullopt);
        filterOk = filterOk && lab->setScoreFiltersForTest ({}, {}, "0");
        intersection = filteredView.scoreMatrix();
        filterOk = filterOk && intersection.size() == 1 && intersection.begin()->second.size() == 1
            && intersection.begin()->second.count ({3, false}) == 1
            && lab->setScoreFiltersForTest ({}, {})
            && document.identity() == priorIdentity && document.undoCount() == priorUndo;
        if (! filterOk)
            std::cout << "FAIL score voice/material/instrument filters, hit testing or document state\n";

        lab->chooseVoiceFilterForTest ("Monophonic");
        auto byPolyphony = filteredView.scoreMatrix();
        bool peakFilterOk = byPolyphony.size() == 1 && byPolyphony.begin()->second.size() == 1
            && byPolyphony.begin()->second.count ({2, true}) == 1;
        lab->chooseVoiceFilterForTest ("Polyphonic");
        byPolyphony = filteredView.scoreMatrix();
        peakFilterOk = peakFilterOk && byPolyphony.size() == 1 && byPolyphony.begin()->second.size() == 2
            && byPolyphony.begin()->second.count ({1, false}) == 1
            && byPolyphony.begin()->second.count ({3, false}) == 1;
        lab->chooseVoiceFilterForTest ("2 pitches");
        lab->refreshFromDocument();
        byPolyphony = filteredView.scoreMatrix();
        peakFilterOk = peakFilterOk && byPolyphony.size() == 1 && byPolyphony.begin()->second.size() == 2
            && lab->setScoreFiltersForTest ("1-2", "7", "12");
        byPolyphony = filteredView.scoreMatrix();
        peakFilterOk = peakFilterOk && byPolyphony.size() == 1 && byPolyphony.begin()->second.size() == 1
            && byPolyphony.begin()->second.count ({1, false}) == 1;
        lab->chooseVoiceFilterForTest ("3 pitches");
        peakFilterOk = peakFilterOk && filteredView.scoreMatrix().empty();
        lab->chooseVoiceFilterForTest ("Monophonic");
        filteredView.setShowSecondLayer (false);
        peakFilterOk = peakFilterOk && filteredView.scoreMatrix().empty();
        filteredView.setShowSecondLayer (true);
        lab->chooseVoiceFilterForTest ("All voices");
        peakFilterOk = peakFilterOk && lab->setScoreFiltersForTest ({}, {})
            && document.identity() == priorIdentity && document.undoCount() == priorUndo;
        if (! peakFilterOk)
            std::cout << "FAIL voice peak filter, layer visibility, refresh or document state\n";
        filterOk = filterOk && peakFilterOk;

        const auto chooseVoices = [&] (const auto& choose)
        {
            lab->showScoreVoicePickerForTest();
            auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
            if (dialog == nullptr || dialog->getName() != "Choose voices")
                return false;
            auto& content = *dialog->getContentComponent();
            auto* apply = findLabButton (content, "Apply");
            const auto before = filteredView.scoreVoiceFilter();
            if (apply == nullptr || ! choose (content) || filteredView.scoreVoiceFilter() != before)
            {
                dialog->exitModalState (0);
                return false;
            }
            apply->onClick();
            return true;
        };
        bool pickerOk = chooseVoices ([] (auto& content)
        {
            auto* voice = findLabButton (content, "2");
            if (voice == nullptr || ! voice->getToggleState())
                return false;
            voice->setToggleState (false, juce::dontSendNotification);
            return true;
        });
        auto byVoices = filteredView.scoreMatrix();
        pickerOk = pickerOk && byVoices.size() == 1 && byVoices.begin()->second.size() == 2
            && byVoices.begin()->second.count ({1, false}) == 1
            && byVoices.begin()->second.count ({3, false}) == 1;
        pickerOk = chooseVoices ([] (auto& content)
        {
            for (auto* child : content.getChildren())
                if (auto* field = dynamic_cast<juce::TextEditor*> (child))
                    field->setText (child->getName() == "First voice" ? "2" : "3");
            if (auto* range = findLabButton (content, "Select range"))
            {
                range->onClick();
                return true;
            }
            return false;
        }) && pickerOk;
        byVoices = filteredView.scoreMatrix();
        pickerOk = pickerOk && byVoices.size() == 1 && byVoices.begin()->second.size() == 2
            && byVoices.begin()->second.count ({2, true}) == 1
            && byVoices.begin()->second.count ({3, false}) == 1;
        for (const auto* action : {"Deselect all", "Select all"})
        {
            pickerOk = chooseVoices ([action] (auto& content)
            {
                if (auto* button = findLabButton (content, action))
                {
                    button->onClick();
                    return true;
                }
                return false;
            }) && pickerOk;
            pickerOk = pickerOk && filteredView.scoreMatrix().empty() == (juce::String (action) == "Deselect all");
        }
        pickerOk = chooseVoices ([] (auto& content)
        {
            auto* exact = findLabButton (content, "2 pitches");
            auto* first = findLabButton (content, "1");
            auto* second = findLabButton (content, "2");
            auto* third = findLabButton (content, "3");
            if (exact == nullptr || first == nullptr || second == nullptr || third == nullptr)
                return false;
            exact->onClick();
            if (! first->getToggleState() || second->getToggleState() || ! third->getToggleState())
                return false;
            third->setToggleState (false, juce::dontSendNotification);
            return true;
        }) && pickerOk;
        byVoices = filteredView.scoreMatrix();
        pickerOk = pickerOk && byVoices.size() == 1 && byVoices.begin()->second.size() == 1
            && byVoices.begin()->second.count ({1, false}) == 1;
        const auto byAttribute = [&] (int field, const juce::String& target, bool middleOnly)
        {
            return chooseVoices ([&] (auto& content)
            {
                juce::ComboBox* attribute = nullptr;
                juce::ComboBox* value = nullptr;
                for (auto* child : content.getChildren())
                    if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                    {
                        if (box->getName() == "Voice attribute") attribute = box;
                        if (box->getName() == "Attribute value") value = box;
                    }
                auto* match = findLabButton (content, "Select matches");
                if (! attribute || ! value || ! match || match->getBounds().isEmpty())
                    return false;
                attribute->setSelectedId (field, juce::sendNotificationSync);
                value->setText (target, juce::sendNotificationSync);
                if (value->getSelectedId() == 0)
                    return false;
                match->onClick();
                for (int id = 1; id <= 3; ++id)
                {
                    auto* toggle = findLabButton (content, juce::String (id));
                    if (! toggle || toggle->getToggleState() != ((id == 2) == middleOnly))
                        return false;
                }
                return true;
            });
        };
        pickerOk = byAttribute (1, "90 q.t.", false) && byAttribute (2, "mp", true)
            && byAttribute (3, "Staccato", true) && byAttribute (3, "Accent", true)
            && byAttribute (4, "2/3 beats", true) && pickerOk;
        filteredView.setShowSecondLayer (false);
        const auto attributes = filteredView.voiceAttributes();
        pickerOk = pickerOk && ! attributes.pitches.count (100) && ! attributes.pitches.count (91)
            && ! attributes.dynamics.count ("mp") && ! attributes.articulations.count ("Staccato")
            && ! attributes.durations.count ({2, 3}) && ! attributes.durations.count ({1, 3});
        filteredView.setShowSecondLayer (true);
        const auto chooseMono = [] (auto& content)
        {
            if (auto* mono = findLabButton (content, "Monophonic"))
            {
                mono->onClick();
                return true;
            }
            return false;
        };
        pickerOk = chooseVoices (chooseMono) && pickerOk;
        byVoices = filteredView.scoreMatrix();
        pickerOk = pickerOk && byVoices.size() == 1 && byVoices.begin()->second.size() == 1
            && byVoices.begin()->second.count ({2, true}) == 1;
        filteredView.setShowSecondLayer (false);
        pickerOk = chooseVoices (chooseMono) && pickerOk && filteredView.scoreMatrix().empty();
        filteredView.setShowSecondLayer (true);
        pickerOk = lab->setScoreFiltersForTest ({}, {}) && pickerOk;
        pickerOk = pickerOk && document.identity() == priorIdentity && document.undoCount() == priorUndo;
        if (! pickerOk)
            std::cout << "FAIL score voice picker, range, all/none or polyphony selection\n";
        filterOk = filterOk && pickerOk;

        auto* materialButton = findLabButton (*lab, "Set material...");
        auto expected = document.composition();
        expected.events[0].materialId = 42;
        expected.secondLayer[0].materialId = 42;
        const auto expectedFile = guerrero::saveComposition (expected);
        const bool initiallyDisabled = materialButton != nullptr && ! materialButton->getBounds().isEmpty()
            && ! materialButton->isEnabled();
        const bool ready = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true) && materialButton != nullptr
            && materialButton->isEnabled();
        const bool invalidRefused = ! lab->setSelectedMaterialForTest ("256")
            && ! lab->setSelectedMaterialForTest ("3.5") && document.identity() == priorIdentity;
        const bool assigned = lab->setSelectedMaterialForTest ("42");
        const auto actualFile = guerrero::saveComposition (document.composition());
        const bool saved = expectedFile.success && actualFile.success && actualFile.text == expectedFile.text;
        const bool oneEdit = document.undoCount() == priorUndo + 1
            && lab->setSelectedMaterialForTest ("42") && document.undoCount() == priorUndo + 1;
        lab->undoDocument();
        const bool undone = document.identity() == priorIdentity;
        const bool assignmentOk = initiallyDisabled && ready && invalidRefused && assigned
            && saved && oneEdit && undone;
        if (! assignmentOk)
            std::cout << "FAIL material assignment: control " << initiallyDisabled << '/' << ready
                      << ", validation " << invalidRefused << ", edit " << assigned << '/' << saved
                      << ", history " << oneEdit << '/' << undone << '\n';
        auto* flavourButton = findLabButton (*lab, "Set flavour...");
        const bool flavourReady = flavourButton != nullptr && ! flavourButton->getBounds().isEmpty()
            && lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true) && flavourButton->isEnabled();
        const bool flavourAssigned = ! lab->setSelectedFlavourForTest ("256")
            && document.identity() == priorIdentity && lab->setSelectedFlavourForTest ("23")
            && document.undoCount() == priorUndo + 1;
        const auto flavourFile = guerrero::saveComposition (document.composition());
        const auto restoredFlavour = flavourFile.success ? guerrero::loadComposition (flavourFile.text)
                                                         : guerrero::CompositionLoadResult {};
        const bool flavourSaved = restoredFlavour.success
            && restoredFlavour.composition.events[0].flavour == 23
            && restoredFlavour.composition.events[1].flavour == 0
            && restoredFlavour.composition.secondLayer[0].flavour == 23
            && restoredFlavour.composition.events[0].materialId == score.events[0].materialId
            && restoredFlavour.composition.secondLayer[0].materialId == score.secondLayer[0].materialId;
        lab->undoDocument();
        const bool flavourUndone = document.identity() == priorIdentity;
        lab->redoDocument();
        const bool flavourCleared = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true)
            && lab->setSelectedFlavourForTest ("0")
            && document.identity() == priorIdentity;
        const bool flavourOk = flavourReady && flavourAssigned && flavourSaved && flavourUndone && flavourCleared;
        if (! flavourOk)
            std::cout << "FAIL score flavour assignment, native round trip or undo\n";
        const auto transposeBefore = document.identity();
        const auto transposeUndo = document.undoCount();
        const auto selectedForTranspose = lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true);
        const bool openedTransposition = selectedForTranspose
            && filteredView.keyPressed (juce::KeyPress ('T', juce::ModifierKeys::ctrlModifier, 0));
        auto* transposeDialog = dynamic_cast<juce::AlertWindow*> (
            juce::ModalComponentManager::getInstance()->getModalComponent (0));
        const bool shortcutOk = openedTransposition && transposeDialog != nullptr
            && transposeDialog->getTextEditor ("interval") != nullptr;
        if (transposeDialog != nullptr)
            transposeDialog->exitModalState (0);
        const bool transposeOk = shortcutOk && ! lab->transposeSelectionForTest (127)
            && document.identity() == transposeBefore && document.undoCount() == transposeUndo
            && lab->transposeSelectionForTest (2) && document.undoCount() == transposeUndo + 1
            && document.composition().events[0].pitch->value == score.events[0].pitch->value + 2
            && document.composition().events[0].chord.front().value == score.events[0].chord.front().value + 2
            && document.composition().events[1].pitch == score.events[1].pitch
            && document.composition().secondLayer[0].pitch->value == score.secondLayer[0].pitch->value + 2
            && document.undo() && document.identity() == transposeBefore;
        if (! transposeOk)
            std::cout << "FAIL score transposition shortcut, bounds, layer selection or undo\n";
        return reviewShortcuts && filterOk && assignmentOk && flavourOk && transposeOk;
    }

    static bool checkVisualContracts()
    {
        using namespace guerrero;
        const auto scoreStorage = std::make_unique<Composition>();
        auto& score = *scoreStorage;
        MusicalEvent note;
        note.id = 1;
        note.voiceId = 1;
        note.pitch = QuarterTonePitch {61};
        note.duration = {1, 2};
        score.events.push_back (note);
        note.id = 2;
        note.voiceId = 2;
        note.startTime = {1, 1};
        note.pitch = QuarterTonePitch {76};
        score.events.push_back (note);
        note.id = 3;
        note.startTime = {2, 1};
        note.pitch = QuarterTonePitch {89};
        score.secondLayer.push_back (note);
        Segmentation segment;
        segment.id = 1;
        segment.sourceStart = {0, 1};
        segment.sourceDuration = {1, 1};
        segment.destinationStart = {2, 1};
        segment.destinationDuration = {1, 1};
        score.segmentations.push_back (segment);

        const auto documentStorage = std::make_unique<upic::GuerreroDocument>();
        auto& document = *documentStorage;
        document.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&document);
        bool ok = true;
        const auto check = [&ok] (bool condition, const juce::String& message)
        {
            if (! condition)
            {
                std::cout << "FAIL " << message << '\n';
                ok = false;
            }
        };

        using Mod = ModulationKind;
        const juce::KeyPress fullScreenKey (juce::KeyPress::F11Key);
        check (! lab->keyPressed (fullScreenKey), "an embedded Lab leaves full screen to its host");
        {
            MainWindow window ("CompositionLab full screen check", false);
            auto& standalone = window.getLabComponent();
            auto& desktop = juce::Desktop::getInstance();
            const auto originalBounds = window.getBounds();
            const auto* display = desktop.getDisplays().getDisplayForRect (window.getScreenBounds());
            check (display != nullptr && standalone.keyPressed (fullScreenKey)
                       && desktop.getKioskModeComponent() == &window
                       && window.getBounds() == display->logicalBounds.getSmallestIntegerContainer(),
                   "standalone F11 fills the current display");
            check (standalone.keyPressed (fullScreenKey)
                       && desktop.getKioskModeComponent() == nullptr && window.getBounds() == originalBounds,
                   "standalone F11 exits full screen and restores window bounds");
            standalone.keyPressed (fullScreenKey);
        }
        check (juce::Desktop::getInstance().getKioskModeComponent() == nullptr,
               "closing the standalone during full screen releases the display");

        const std::pair<Mod, juce::StringArray> modulationFields[] = {
            {Mod::TransposePitch, {"Amount"}}, {Mod::InvertPitch, {"Invert centre"}},
            {Mod::RetrogradeTime, {}}, {Mod::ScaleDurations, {"Amount"}}, {Mod::OffsetTime, {"Amount"}},
            {Mod::DynamicTranspose, {"Amount"}}, {Mod::DynamicScale, {"Amount"}},
            {Mod::ReassignMaterial, {"Material"}}, {Mod::Fractalize, {"Amount"}},
            {Mod::CycleMaterial, {"Amount", "Material palette"}},
            {Mod::RandomWeightedPitch, {"Amount", "Seed", "Weight"}},
            {Mod::SplineResample, {"Resample steps", "Spline", "Tension"}}, {Mod::ReversePitch, {}},
            {Mod::InvertPitchAlongAxis, {"Axis end pitch", "Axis start pitch"}},
        };
        auto& modulate = lab->modulationPanelForTest();
        for (const auto& [kind, fields] : modulationFields)
            check (modulate.setOperationForTest ((int) kind) && modulate.enabledOperationFieldsForTest() == fields,
                   "Modulate controls for " + juce::String (modulationKindName (kind)));

        const juce::StringArray reductionFields[] = {
            {"Keep source voices", "Max polyphony", "Target voices"},
            {"Destination duration", "Destination start"},
            {"Attraction beats", "Attraction force", "Attraction semitones", "Basins factor"},
            {"Destination start", "Destination voice", "Remap voices 1..N", "Remove the source"},
        };
        auto& reduce = lab->reductionPanelForTest();
        for (int id = 1; id <= 4; ++id)
            check (reduce.setOperationForTest (id, false) && reduce.enabledOperationFieldsForTest() == reductionFields[id - 1],
                   "Reduce controls for operation " + juce::String (id));
        check (reduce.setNumberForTest ("destinationVoice", 3, false)
                   && reduce.enabledOperationFieldsForTest() == juce::StringArray {"Destination start", "Destination voice", "Remove the source"},
               "choosing a destination voice disables sequential voice remapping");

        auto& view = lab->scoreViewForTest();
        const auto ellipsis = juce::String::charToString (0x2026);
        check (findLabButton (*lab, "Score view" + ellipsis) != nullptr
                   && findLabButton (*lab, "Instruments" + ellipsis) != nullptr,
               "score view controls do not decode their UTF-8 labels");

        auto* segments = dynamic_cast<juce::ToggleButton*> (findLabButton (*lab, "Segments"));
        check (segments != nullptr && segments->getToggleState(), "the Segments switch starts enabled");
        if (segments != nullptr)
        {
            const auto render = [&view] { return view.createComponentSnapshot (view.getLocalBounds()); };
            const auto shown = render();
            segments->setToggleState (false, juce::sendNotificationSync);
            const auto hidden = render();
            segments->setToggleState (true, juce::sendNotificationSync);
            const auto restored = render();
            bool changed = false;
            bool matches = true;
            for (int y = 0; y < std::min (40, shown.getHeight()); ++y)
                for (int x = 0; x < shown.getWidth(); ++x)
                {
                    changed = changed || shown.getPixelAt (x, y) != hidden.getPixelAt (x, y);
                    matches = matches && shown.getPixelAt (x, y) == restored.getPixelAt (x, y);
                }
            check (changed && matches, "the Segments switch hides and restores the painted bands");
        }
        auto* layer = dynamic_cast<juce::ToggleButton*> (findLabButton (*lab, "2nd layer"));
        check (layer != nullptr, "the score toolbar shows the second-layer switch");
        if (layer != nullptr)
        {
            const auto selectAt = [&view] (juce::Point<float> centre)
            {
                view.clearSelection();
                view.pointerDown (0, centre);
                view.pointerUp (0, centre);
                return view.selectedEvent();
            };
            layer->setToggleState (true, juce::sendNotificationSync);
            const auto second = view.eventBounds (0, true).getCentre();
            check (selectAt (second) == 3, "the second-layer switch makes the overlay selectable");
            layer->setToggleState (false, juce::sendNotificationSync);
            check (selectAt (second) != 3, "hiding the second layer removes its hit target");
            check (lab->selectVoiceRowForTest (1) && lab->selectedVoiceForTest() == 2
                       && selectAt (view.eventBounds (0).getCentre()) != 1
                       && selectAt (view.eventBounds (1).getCentre()) == 2,
                   "clicking the second voice filters score hit testing to that voice");
            auto* all = findLabButton (lab->voicePanelForTest(), "Show all voices");
            if (all != nullptr && all->onClick)
                all->onClick();
            check (all != nullptr && lab->selectedVoiceForTest() == -1
                       && selectAt (view.eventBounds (0).getCentre()) == 1,
                   "Show all voices restores selection from the first voice");
        }

        auto startStorage = std::make_unique<StartScreen>();
        auto& start = *startStorage;
        start.setSize (840, 480);
        std::optional<compositionlab::StarterOptions> created;
        start.onCreate = [&created] (const auto& value) { created = value; };
        auto* create = findLabButton (start, "Create");
        check (create != nullptr && ! create->getBounds().isEmpty() && create->onClick != nullptr,
               "the StartScreen lays out a working Create button");
        if (create != nullptr && create->onClick)
        {
            start.setNameForTest ("  Visual study  ");
            start.chooseTemplateForTest (4);
            start.setDenominatorForTest (3);
            create->onClick();
            check (! created && start.errorForTest().isNotEmpty(), "the StartScreen reports an invalid meter");
            start.chooseTemplateForTest (3);
            create->onClick();
            check (created && created->name == "Visual study" && created->numerator == 3 && created->denominator == 4
                       && created->bpm == 60.0 && ! created->twoVoiceStudy && start.errorForTest().isEmpty(),
                   "the StartScreen applies a template and submits the validated inputs");
        }
        bool cancelled = false;
        start.onCancel = [&cancelled] { cancelled = true; };
        const juce::KeyPress escape (juce::KeyPress::escapeKey);
        check (! start.keyPressed (escape) && ! cancelled, "the StartScreen cannot close on an empty workspace");
        start.setCanCancel (true);
        check (start.keyPressed (escape) && cancelled, "Escape closes the StartScreen over an existing document");

        auto& exportPanel = lab->exportPanelForTest();
        exportPanel.setSize (850, 700);
        const auto expected = compositionlab::buildExportLossDiff (score);
        check (expected.valid && expected.rows.size() >= 2 && exportPanel.lossTableViewportShownForTest()
                   && exportPanel.lossTableRowCountForTest() == (int) expected.rows.size(),
               "the export viewport loads both layers' loss rows");
        const char* headers[] = {"Event", "MIDI", "MIDI q.t.", "MusicXML", "Handoff"};
        for (int column = 0; column < (int) std::size (headers); ++column)
        {
            check (exportPanel.lossTableHeaderForTest (column) == headers[column], "the export column is labelled correctly");
            for (size_t row = 0; row < expected.rows.size(); ++row)
                check (exportPanel.lossTableCellForTest ((int) row, column) == expected.rows[row].cells[(size_t) column],
                       "the export cell agrees with the engine loss list");
        }
        if (auto* table = exportPanel.lossTableComponentForTest())
        {
            using namespace compositionlab::ui;
            const juce::SoftwareImageType renderer;
            const auto image = table->createComponentSnapshot (table->getLocalBounds(), true, 1.0f, renderer);
            juce::Image reference (juce::Image::ARGB, image.getWidth(), image.getHeight(), true, renderer);
            for (size_t row = 0; row < expected.rows.size(); ++row)
                for (int col = 0; col < (int) std::size (headers); ++col)
            {
                const auto bounds = exportPanel.lossTableCellBoundsForTest ((int) row, col);
                const auto& text = expected.rows[row].cells[(size_t) col];
                const auto colour = col == 0 ? labTextColour()
                    : (col == 4 || text == "ok" ? labDimTextColour() : labErrorColour());
                {
                    juce::Graphics graphics (reference);
                    graphics.setFont (labFont (11.5f));
                    graphics.setColour (row % 2 == 0 ? labPanelColour() : labFieldColour());
                    graphics.fillRect (bounds.getSmallestIntegerContainer());
                    graphics.setColour (colour);
                    graphics.drawText (text, bounds, juce::Justification::centredLeft, true);
                }
                const auto pixels = bounds.getSmallestIntegerContainer().reduced (1).getIntersection (image.getBounds());
                int differences = 0;
                for (int y = pixels.getY(); y < pixels.getBottom(); ++y)
                    for (int x = pixels.getX(); x < pixels.getRight(); ++x)
                        differences += image.getPixelAt (x, y) != reference.getPixelAt (x, y);
                check (! pixels.isEmpty() && differences == 0,
                       "export row " + juce::String ((int) row + 1) + " painted under " + headers[col]
                           + " (" + juce::String (differences) + " differing pixels)");
            }
        }
        else
            check (false, "the export viewport has no loss table");

        auto& station = lab->stationPanelForTest();
        station.setSize (450, Station3DPanel::minimumContentHeight);
        station.importCurrentSelection();
        auto& viewport = station.viewForTest();
        const auto identity = document.identity();
        viewport.pointerDown (0, {60.0f, 60.0f});
        viewport.pointerMove (0, {100.0f, 70.0f});
        viewport.pointerUp (0, {100.0f, 70.0f});
        check (station.getNumberForTest ("rotX") == 5.0 && station.getNumberForTest ("rotY") == 20.0
                   && viewport.activePointerCountForTest() == 0 && document.identity() == identity,
               "dragging the Station viewport rotates the preview without editing the score");
        viewport.pointerDown (0, {100.0f, 60.0f});
        viewport.pointerDown (1, {200.0f, 60.0f});
        viewport.pointerMove (1, {300.0f, 60.0f});
        viewport.pointerUp (0, {100.0f, 60.0f});
        viewport.pointerUp (1, {300.0f, 60.0f});
        check (std::abs (viewport.zoomForTest() - 2.0) < 0.05 && viewport.activePointerCountForTest() == 0
                   && document.identity() == identity,
               "pinching the Station viewport zooms without editing the score");

        const auto stepAxis = [&station] (const juce::String& caption, const juce::String& key, double step)
        {
            for (auto* child : station.getChildren())
                if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                    field != nullptr && field->getCaption() == caption)
                {
                    auto* plus = findLabButton (*field, "+");
                    auto* minus = findLabButton (*field, "-");
                    const auto before = station.getNumberForTest (key);
                    if (plus == nullptr || minus == nullptr)
                        return false;
                    plus->onClick();
                    const auto increased = station.getNumberForTest (key);
                    minus->onClick();
                    return increased == before + step && station.getNumberForTest (key) == before;
                }
            return false;
        };
        check (station.setNumberForTest ("rotationStep", 12.5, false)
                   && stepAxis ("Rot X", "rotX", 12.5) && stepAxis ("Rot Y", "rotY", 12.5)
                   && stepAxis ("Rot Z", "rotZ", 12.5) && document.identity() == identity,
               "the Station rotation buttons use the configured increment on each axis");
        check (stepAxis ("Move X", "moveX", 1.0) && station.setNumberForTest ("moveStep", 2.75, false)
                   && stepAxis ("Move X", "moveX", 2.75) && stepAxis ("Move Y", "moveY", 2.75)
                   && stepAxis ("Move Z", "moveZ", 2.75) && document.identity() == identity,
               "the Station movement buttons use the default and configured distances without editing the score");

        auto* rotateAxis = findLabButton (station, "Rotate about axis...");
        const bool hasAxisButton = rotateAxis != nullptr && ! rotateAxis->getBounds().isEmpty();
        if (hasAxisButton)
            rotateAxis->onClick();
        auto* axisDialog = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
        check (hasAxisButton && axisDialog != nullptr && axisDialog->getName() == "Rotate about axis"
                   && axisDialog->getTextEditor ("direction") != nullptr
                   && axisDialog->getTextEditorContents ("angleStep") == "0"
                   && axisDialog->getTextEditorContents ("shiftStep") == "0 0 0"
                   && findLabButton (*axisDialog, "Show guide") != nullptr,
               "Station arbitrary rotation opens its axis and guide controls");
        if (axisDialog != nullptr)
            axisDialog->exitModalState (0);

        using guerrero::geometry::Point3;
        station.loadGeometryPoints ({{0, 3, 4}, {1, 3, 4}, {0, 5, 4}, {0, 3, 7}},
                                    "Axis rotation fixture", {1, 2, 1, 2}, {7, 8, 9, 10});
        const Point3 pivot {2, 3, 4};
        const double unit = 1.0 / std::sqrt (3.0);
        const Point3 axis {unit, unit, unit};
        check (station.setNumberForTest ("moveX", 2.0, false)
                   && station.setOptionalNumberForTest ("zoneMinX", 2.9, false)
                   && station.setOptionalNumberForTest ("zoneMaxX", 3.1, false)
                   && station.displayedPointCountForTest() == 1
                   && ! station.rotateAboutAxisForTest (pivot, axis, 120.0)
                   && station.displayedPointCountForTest() == 1 && station.getNumberForTest ("moveX") == 2.0,
               "a rotation that removes the filtered preview leaves the Station model and transform intact");
        check (station.setOptionalNumberForTest ("zoneMinX", std::nullopt, false)
                   && station.setOptionalNumberForTest ("zoneMaxX", std::nullopt, false)
                   && station.rotateAboutAxisForTest (pivot, axis, 120.0)
                   && station.getNumberForTest ("moveX") == 0.0 && document.identity() == identity,
               "an axis rotation composes with the current transform without editing the document");
        station.resetViewForTest();
        const auto withGuide = viewport.createComponentSnapshot (viewport.getLocalBounds());
        viewport.setRotationGuide (std::nullopt);
        const auto withoutGuide = viewport.createComponentSnapshot (viewport.getLocalBounds());
        bool guideVisible = false;
        for (int y = 0; y < withGuide.getHeight() && ! guideVisible; ++y)
            for (int x = 0; x < withGuide.getWidth(); ++x)
                if (withGuide.getPixelAt (x, y) != withoutGuide.getPixelAt (x, y))
                {
                    guideVisible = true;
                    break;
                }
        check (guideVisible, "the rotation guide can be shown and hidden independently of geometry");
        check (station.keepWorkspaceForTest(), "rotated Station geometry can be kept with the score");
        const auto axisSave = guerrero::saveComposition (document.composition());
        const auto axisLoad = axisSave.success ? guerrero::loadComposition (axisSave.text)
                                               : guerrero::CompositionLoadResult {};
        const auto axisWorkspace = axisLoad.success ? axisLoad.composition.stationWorkspace : nullptr;
        const Point3 expectedRotation[] {{2, 3, 4}, {2, 4, 4}, {2, 3, 6}, {5, 3, 4}};
        bool exactRotation = axisWorkspace != nullptr && axisWorkspace->source.points.size() == std::size (expectedRotation);
        if (exactRotation)
            for (size_t i = 0; i < std::size (expectedRotation); ++i)
            {
                const auto& point = axisWorkspace->source.points[i];
                exactRotation = exactRotation && std::abs (point.position.x - expectedRotation[i].x) < 1.0e-9
                    && std::abs (point.position.y - expectedRotation[i].y) < 1.0e-9
                    && std::abs (point.position.z - expectedRotation[i].z) < 1.0e-9
                    && point.voiceId == 1u + i % 2 && point.materialId == 7u + i;
            }
        check (exactRotation, "120 degree rotation about the diagonal preserves expected coordinates and point tags on reload");

        station.loadGeometryPoints ({{1, 0, 0}, {1, 0, 1}, {1, 0, 2}},
                                    "Progressive axis fixture", {1, 2, 1}, {7, 8, 9});
        juce::TemporaryFile originalPath (".xyz"), restoredPath (".xyz");
        auto* undoRotation = findLabButton (station, "Undo model edit");
        const auto beforeSweep = document.identity();
        bool restored = station.exportObjectForTest (originalPath.getFile())
            && station.rotateAboutAxisForTest ({}, {0, 0, 1}, 90, -45, {0, -1, 0.5})
            && undoRotation != nullptr && undoRotation->isEnabled();
        if (restored)
            undoRotation->onClick();
        check (restored && station.exportObjectForTest (restoredPath.getFile())
                   && originalPath.getFile().loadFileAsString() == restoredPath.getFile().loadFileAsString()
                   && document.identity() == beforeSweep,
               "one model undo restores the entire per-point rotation and translation");
        const bool swept = station.rotateAboutAxisForTest ({}, {0, 0, 1}, 0, 2, {1.2, 0, 0})
            && document.identity() == beforeSweep && station.keepWorkspaceForTest();
        const auto sweepSave = guerrero::saveComposition (document.composition());
        const auto sweepLoad = guerrero::loadComposition (sweepSave.text);
        const auto sweepWorkspace = sweepLoad.composition.stationWorkspace;
        bool sweepOk = swept && sweepSave.success && sweepLoad.success && sweepWorkspace
            && sweepWorkspace->source.points.size() == 3;
        for (size_t i = 0; sweepOk && i < 3; ++i)
        {
            const auto& point = sweepWorkspace->source.points[i];
            const auto angle = juce::degreesToRadians (2.0 * (double) i);
            sweepOk = std::abs (point.position.x - (std::cos (angle) + 1.2 * (double) i)) < 1.0e-9
                && std::abs (point.position.y - std::sin (angle)) < 1.0e-9
                && point.position.z == (double) i && point.voiceId == 1u + i % 2 && point.materialId == 7u + i;
        }
        check (sweepOk, "two degrees and 1.2 X units per point survive workspace reload with voice and material tags");

        auto* invertDynamics = findLabButton (station, "Invert dynamics");
        check (invertDynamics != nullptr && ! invertDynamics->getBounds().isEmpty(),
               "Station lays out the dynamics inversion control");
        if (invertDynamics != nullptr)
        {
            station.loadGeometryPoints ({{1, 60, 0.2}, {2, 65, 0.6}, {3, 70, 0.9}},
                                        "Dynamics inversion fixture", {1, 2, 1}, {7, 8, 9});
            station.setToggleForTest ("compress", false);
            const auto originalScore = document.identity();
            const auto* preview = station.previewEvents();
            const auto original = preview != nullptr ? *preview : std::vector<guerrero::MusicalEvent> {};
            invertDynamics->onClick();
            station.flushPreviewForTest();
            preview = station.previewEvents();
            const double expectedDynamics[] {0.9, 0.5, 0.2};
            bool inverted = preview != nullptr && preview->size() == 3 && original.size() == 3;
            if (inverted)
                for (size_t i = 0; i < original.size(); ++i)
                {
                    const auto& event = (*preview)[i];
                    inverted = inverted && std::abs (event.dynamics - expectedDynamics[i]) < 1.0e-9
                        && event.startTime == original[i].startTime && event.duration == original[i].duration
                        && event.pitch == original[i].pitch && event.voiceId == original[i].voiceId
                        && event.materialId == original[i].materialId;
                }
            check (inverted && document.identity() == originalScore,
                   "dynamics inversion reflects projected levels and preserves timing, pitch and point tags");
            invertDynamics->onClick();
            station.flushPreviewForTest();
            preview = station.previewEvents();
            check (preview != nullptr && preview->size() == original.size()
                       && std::equal (preview->begin(), preview->end(), original.begin(), [] (const auto& a, const auto& b)
                           { return std::abs (a.dynamics - b.dynamics) < 1.0e-9; }),
                   "a second inversion restores the original dynamics");
        }

        station.loadGeometryPoints ({{1, 60, 0.5}, {2, 65, 0.8}}, "Axis scale fixture", {1, 2}, {7, 8});
        auto* scaleAxes = findLabButton (station, "Scale X/Y/Z...");
        const bool scaleAvailable = scaleAxes != nullptr && ! scaleAxes->getBounds().isEmpty();
        if (scaleAvailable)
            scaleAxes->onClick();
        auto* scaleDialog = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
        check (scaleAvailable && scaleDialog != nullptr && scaleDialog->getName() == "Scale X/Y/Z"
                   && scaleDialog->getTextEditor ("factors") != nullptr,
               "Station exposes independent axis scaling");
        if (scaleDialog != nullptr)
            scaleDialog->exitModalState (0);
        const auto beforeScaling = document.identity();
        check (station.setNumberForTest ("moveX", 1.0, false)
                   && ! station.scaleAxesForTest ({2, 0, 0.5})
                   && station.getNumberForTest ("moveX") == 1.0
                   && station.scaleAxesForTest ({2, 0.5, 0.5})
                   && station.getNumberForTest ("moveX") == 0.0
                   && beforeScaling == document.identity(),
               "axis scaling rejects invalid factors and applies after the current transform");
        check (station.keepWorkspaceForTest(), "axis-scaled geometry can be kept with the score");
        const auto scaled = document.composition().stationWorkspace;
        const bool scaledGeometry = scaled && scaled->source.points.size() == 2
            && scaled->source.points[0].position.x == 4 && scaled->source.points[0].position.y == 30
            && scaled->source.points[0].position.z == 0.25
            && scaled->source.points[1].position.x == 6 && scaled->source.points[1].position.y == 32.5
            && scaled->source.points[1].position.z == 0.4 && scaled->source.points[1].materialId == 8
            && scaled->source.points[1].voiceId == 2;
        check (scaledGeometry, "independent axis scaling preserves the expected coordinates and point tags");

        auto* retrieve = findLabButton (station, "Retrieve primal");
        const auto beforeRetrieve = document.identity();
        const bool filtered = station.setOptionalNumberForTest ("zoneMinX", 5.0, false)
            && station.displayedPointCountForTest() == 1;
        check (filtered, "the zone filter narrows the scaled model");
        check (retrieve != nullptr && ! retrieve->getBounds().isEmpty() && retrieve->isEnabled(),
               "the Station lays out and enables retrieval after import");
        if (retrieve != nullptr && retrieve->isEnabled())
            retrieve->onClick();
        check (station.displayedPointCountForTest() == 2 && document.identity() == beforeRetrieve,
               "retrieving the primal model clears filters without editing the score");
        check (station.keepWorkspaceForTest(), "the recovered Station model can be kept with the score");
        const auto primal = document.composition().stationWorkspace;
        check (primal && primal->source.points.size() == 2 && ! primal->filter.zone.minX
                   && primal->source.points[0].position.x == 1 && primal->source.points[0].position.y == 60
                   && primal->source.points[0].position.z == 0.5
                   && primal->source.points[1].position.x == 2 && primal->source.points[1].position.y == 65
                   && primal->source.points[1].position.z == 0.8
                   && primal->source.points[1].voiceId == 2 && primal->source.points[1].materialId == 8,
               "the retrieved snapshot restores the last imported coordinates and point tags");

        auto* pointColour = findLabButton (station, "Point colour...");
        const bool colourControl = pointColour != nullptr && ! pointColour->getBounds().isEmpty()
            && pointColour->isEnabled();
        if (colourControl)
            pointColour->onClick();
        auto* colourDialog = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
        check (colourControl && colourDialog != nullptr && colourDialog->getName() == "Point colour"
                   && findLabButton (*colourDialog, "Remove colour") != nullptr,
               "Station exposes material reassignment and removal");
        if (colourDialog != nullptr)
            colourDialog->exitModalState (0);

        const auto beforeColour = document.identity();
        check (station.setNumberForTest ("moveX", 1, false)
                   && station.setOptionalNumberForTest ("colour", 7, false)
                   && station.setOptionalNumberForTest ("zoneMinX", 1.5, false)
                   && station.displayedPointCountForTest() == 1
                   && ! station.changePointColourForTest (256)
                   && station.changePointColourForTest (42)
                   && station.displayedPointCountForTest() == 2 && document.identity() == beforeColour
                   && station.keepWorkspaceForTest(),
               "Station recolours filtered points and retains the transform");
        const auto recoloured = document.composition().stationWorkspace;
        check (recoloured && recoloured->source.points.size() == 2
                   && recoloured->source.points[0].materialId == 42 && recoloured->source.points[1].materialId == 8
                   && recoloured->source.points[0].position.x == 1 && recoloured->translation.x == 1
                   && ! recoloured->filter.colour && recoloured->filter.zone.minX == 1.5,
               "recolouring saves only matched materials and clears the previous colour filter");
        check (station.setOptionalNumberForTest ("colour", 8, false)
                   && station.changePointColourForTest (0) && station.keepWorkspaceForTest()
                   && document.composition().stationWorkspace
                   && document.composition().stationWorkspace->source.points[0].materialId == 42
                   && document.composition().stationWorkspace->source.points[1].materialId == 0,
               "removing colour assigns material zero to the matching point");

        auto* removePoints = findLabButton (station, "Remove filtered points");
        const bool removeControl = removePoints != nullptr && removePoints->isEnabled()
            && ! removePoints->getBounds().isEmpty();
        const auto beforeRemoval = document.identity();
        if (removeControl)
            removePoints->onClick();
        check (removeControl && station.basePointCountForTest() == 2 && document.identity() == beforeRemoval
                   && station.statusTextForTest().contains ("matches every point"),
               "Station refuses removal of the entire working model");
        const bool markedForRemoval = removeControl
            && station.setOptionalNumberForTest ("zoneMinX", 2.5, false)
            && station.displayedPointCountForTest() == 1;
        if (markedForRemoval)
            removePoints->onClick();
        check (markedForRemoval && station.basePointCountForTest() == 1
                   && station.displayedPointCountForTest() == 1 && document.identity() == beforeRemoval
                   && station.keepWorkspaceForTest(),
               "Station removes only the points matching the transformed zone");
        const auto pruned = document.composition().stationWorkspace;
        check (pruned && pruned->source.points.size() == 1 && pruned->source.points.front().position.x == 1
                   && pruned->source.points.front().materialId == 42 && pruned->translation.x == 1
                   && ! pruned->filter.zone.minX,
               "removal preserves the surviving point and its transform and clears the filter");
        auto* undoModel = findLabButton (station, "Undo model edit");
        const auto beforeModelUndo = document.identity();
        const bool canUndoModel = undoModel != nullptr && undoModel->isEnabled()
            && ! undoModel->getBounds().isEmpty();
        if (canUndoModel)
            undoModel->onClick();
        check (canUndoModel, "Station enables model undo after point removal");
        check (canUndoModel && ! undoModel->isEnabled() && station.basePointCountForTest() == 2
                   && station.displayedPointCountForTest() == 1
                   && station.getNumberForTest ("moveX") == 1 && document.identity() == beforeModelUndo,
               "Station model undo restores geometry and filter (base "
                   + juce::String (station.basePointCountForTest()) + ", shown "
                   + juce::String (station.displayedPointCountForTest()) + ", move X "
                   + juce::String (station.getNumberForTest ("moveX")) + ")");
        if (retrieve != nullptr && retrieve->isEnabled())
            retrieve->onClick();
        check (station.basePointCountForTest() == 2 && station.displayedPointCountForTest() == 2,
               "retrieving the primal geometry recovers deleted points");

        station.loadGeometryPoints ({{1, 60, -127}, {2, 65, 120}}, "Signed depth", {1, 2}, {7, 8});
        station.resetViewForTest();
        const auto beforeBands = document.identity();
        bool signedOk = station.setViewChoiceForTest ("colour", "Signed Z")
            && viewport.zBandLevel (-150) == -127 && viewport.zBandLevel (160) == 120
            && viewport.zBandLevel (-8) == -10 && viewport.zBandLevel (0) == 3;
        const auto signedImage = viewport.createComponentSnapshot (viewport.getLocalBounds());
        const auto lowPoint = viewport.projectPointForTest ({1, 60, -127});
        const auto highPoint = viewport.projectPointForTest ({2, 65, 120});
        viewport.inspectPointAt (lowPoint);
        signedOk = signedOk && station.pointReadoutForTest().contains ("Band -127")
            && signedImage.getPixelAt ((int) lowPoint.x, (int) lowPoint.y) == juce::Colour (0xff14139c)
            && signedImage.getPixelAt ((int) highPoint.x, (int) highPoint.y) == juce::Colour (0xfff00043)
            && station.setViewChoiceForTest ("colour", "Z x 127")
            && viewport.zBandLevel (0.8) == 107 && viewport.zBandLevel (-1) == -127
            && station.setViewChoiceForTest ("colour", "Material") && ! viewport.showsZBands()
            && document.identity() == beforeBands;
        check (signedOk, "signed Z colours, clipped end bands and normalized scale preserve the score");

        auto& tagGrid = station.tagLegendForTest();
        const auto gridColour = [&] (int index)
        {
            const auto image = tagGrid.createComponentSnapshot (tagGrid.getLocalBounds());
            return image.getPixelAt ((index % 16) * tagGrid.getWidth() / 16 + 1, index / 16 * 19 + 1);
        };
        bool legendOk = station.tagLegendVisibleForTest() && tagGrid.getHeight() == 8 * 19
            && gridColour (6) == compositionlab::materialColour (7)
            && gridColour (7) == compositionlab::materialColour (8)
            && gridColour (0) == juce::Colour (0xff272b33)
            && station.setViewChoiceForTest ("colour", "Voice")
            && gridColour (0) == Station3DView::tagColour (Station3DView::ColourMode::Voice, 1)
            && gridColour (6) == juce::Colour (0xff272b33)
            && station.setViewChoiceForTest ("colour", "Signed Z") && ! station.tagLegendVisibleForTest()
            && station.setViewChoiceForTest ("colour", "Material");
        station.loadGeometryPoints ({{1, 60, 0.5}, {2, 65, 0.8}}, "Material legend", {1, 2}, {0, 211});
        legendOk = legendOk && tagGrid.getHeight() == 9 * 19
            && gridColour (128) == compositionlab::materialColour (0)
            && gridColour (129) == compositionlab::materialColour (211)
            && document.identity() == beforeBands;
        check (legendOk, "Station voice and material legends follow colour mode and include IDs outside 1..128");
        station.loadGeometryPoints ({{1, 60, 0.5}, {2, 65, 0.8}}, "Inspection fixture", {1, 2}, {7, 8});
        station.resetViewForTest();
        const bool inspectionView = station.setNumberForTest ("moveX", 1, false)
            && station.setViewChoiceForTest ("axis", "XZ");
        viewport.setZoom (0.75);
        viewport.setPan ({4, -4});
        viewport.inspectPointAt (viewport.projectPointForTest ({3, 65, 0.8}));
        const auto inspected = station.pointReadoutForTest();
        check (inspectionView && inspected.contains ("X 3.000") && inspected.contains ("Y 65.000")
                   && inspected.contains ("Z 0.800") && inspected.contains ("Voice 2")
                   && inspected.contains ("Material 8"),
               "Station point inspection reports transformed coordinates and tags after projection, zoom and pan");
        const auto emptySpace = viewport.projectPointForTest ({2.5, 62, 0.65});
        viewport.inspectPointAt (emptySpace);
        check (station.pointReadoutForTest() == "Cursor   X 2.500   Z 0.650",
               "Station cursor reads the current plane between points with pan and zoom");
        const guerrero::geometry::Point3 farPoint {2, 60, 0.5};
        const auto orthographic = viewport.projectPointForTest (farPoint);
        const auto beforePerspective = document.identity();
        const auto* perspectiveView = findLabButton (station, "Perspective view");
        check (perspectiveView != nullptr && ! perspectiveView->getBounds().isEmpty()
                   && station.setToggleForTest ("perspectiveView", true, false),
               "the Station presents a perspective view toggle");
        viewport.inspectPointAt (emptySpace);
        check (station.pointReadoutForTest().isEmpty(), "empty space in perspective has no unique coordinates");
        const auto perspective = viewport.projectPointForTest (farPoint);
        viewport.inspectPointAt (perspective);
        check (perspective.getDistanceFrom (orthographic) > 8.0f
                   && station.pointReadoutForTest().contains ("X 2.000")
                   && station.pointReadoutForTest().contains ("Y 60.000")
                   && station.pointReadoutForTest().contains ("Voice 1")
                   && station.setNumberForTest ("perspective", 1.0, false)
                   && viewport.projectPointForTest (farPoint).getDistanceFrom (orthographic)
                       > perspective.getDistanceFrom (orthographic)
                   && station.setToggleForTest ("perspectiveView", false, false)
                   && viewport.projectPointForTest (farPoint) == orthographic
                   && document.identity() == beforePerspective,
               "Station perspective follows the view depth, preserves point picking and restores the flat view");
        check (station.setOptionalNumberForTest ("zoneMaxX", 2.5, false)
                   && station.pointReadoutForTest().isEmpty() && station.displayedPointCountForTest() == 1,
               "Station point inspection clears when its point is filtered out");
        check (gridColour (6) == compositionlab::materialColour (7) && gridColour (7) == juce::Colour (0xff272b33),
               "Station legend reflects the surviving material after filtering");
        viewport.inspectPointAt (viewport.projectPointForTest ({2, 60, 0.5}));
        check (station.pointReadoutForTest().contains ("Voice 1"), "Station point inspection follows the filtered points");
        viewport.inspectPointAt ({-12, -12});
        check (station.pointReadoutForTest().isEmpty(), "Station clears the point readout away from the plot");

        auto* information = findLabButton (station, "Information...");
        const auto beforeInformation = document.identity();
        const bool canInspect = information != nullptr && information->isEnabled()
            && ! information->getBounds().isEmpty();
        if (canInspect)
            information->onClick();
        auto* informationWindow = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        auto* reportText = informationWindow != nullptr
            ? dynamic_cast<juce::TextEditor*> (informationWindow->getContentComponent()) : nullptr;
        const auto report = reportText != nullptr ? reportText->getText() : juce::String();
        check (canInspect && reportText != nullptr && reportText->isReadOnly()
                   && report.contains ("Points: 1 of 2") && report.contains ("Voices: 1\nMaterials: 1")
                   && report.contains ("X: 2.000 to 2.000  (span 0.000)")
                   && report.contains ("Events: 1\nDropped points: 0\nPeak simultaneous pitches: 1")
                   && document.identity() == beforeInformation,
               "Station information describes the filtered model and projected score without editing the document");
        if (informationWindow != nullptr)
            informationWindow->exitModalState (0);

        auto* draw = findLabButton (station, "Draw model...");
        const auto beforeDrawing = document.identity();
        const bool canDraw = draw != nullptr && ! draw->getBounds().isEmpty();
        if (canDraw)
            draw->onClick();
        auto* drawing = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        bool drawingWorks = canDraw && drawing != nullptr && drawing->getName() == "Draw Station model";
        if (drawingWorks)
        {
            auto& editor = *drawing->getContentComponent();
            auto* apply = findLabButton (editor, "Replace model");
            auto* undoPoint = findLabButton (editor, "Undo point");
            const auto click = [&editor] (juce::Point<float> pos)
            {
                const auto time = juce::Time::getCurrentTime();
                const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
                editor.mouseDown ({mouse, pos, juce::ModifierKeys::leftButtonModifier,
                                   1, 0, 0, 0, 0, &editor, &editor, time, pos, time, 1, false});
            };
            drawingWorks = apply != nullptr && undoPoint != nullptr && ! apply->isEnabled();
            if (drawingWorks)
            {
                click ({125, 110});
                drawingWorks = apply->isEnabled() && undoPoint->isEnabled();
                undoPoint->onClick();
                drawingWorks = drawingWorks && ! apply->isEnabled() && document.identity() == beforeDrawing;
                click ({150, 125});
                click ({300, 210});
                apply->onClick();
                drawingWorks = drawingWorks && station.basePointCountForTest() == 2
                    && document.identity() == beforeDrawing && station.keepWorkspaceForTest();
                const auto authored = document.composition().stationWorkspace;
                drawingWorks = drawingWorks && authored && authored->source.points.size() == 2
                    && authored->source.points[0].position.x < authored->source.points[1].position.x
                    && authored->source.points[0].position.y > authored->source.points[1].position.y
                    && authored->source.points[0].position.z == 0.5;
            }
            if (juce::Component::getCurrentlyModalComponent() == drawing)
                drawing->exitModalState (0);
        }
        check (drawingWorks, "Station drawing captures and replaces a geometric model without editing score events");

        if (ok)
            std::cout << "Visual contracts: score layers, voice clicks, StartScreen, export table, operation fields and Station gestures\n";
        return ok;
    }

    static bool checkStationChordProjection()
    {
        using namespace guerrero;
        using namespace guerrero::station;
        StationModel model {{
            {{1.0001, 60, 0.4}, 1, 7, {1, 4}, 1},
            {{1.0003, 64, 0.4}, 1, 7, {1, 4}, 2},
            {{1.0004, 60, 0.4}, 1, 7, {1, 4}, 3},
            {{1.0000, 65, 0.4}, 2, 7, {1, 4}, 4},
            {{1.0000, 66, 0.4}, 1, 8, {1, 4}, 5},
            {{1.0000, 67, 0.5}, 1, 7, {1, 4}, 6},
            {{1.0000, 69, 0.4}, 1, 7, {1, 2}, 7}
        }};
        ProjectionOptions options;
        options.compressOutOfRange = false;
        const auto plain = projectBack (model, options);
        options.joinCoincidentPitches = true;
        const auto joined = projectBack (model, options);
        const bool compatible = plain.success && joined.success && plain.events.size() == 7
            && joined.events.size() == 6 && joined.events.front().startTime == RationalBeatTime (1)
            && joined.events.front().pitch == QuarterTonePitch {60}
            && joined.events.front().chord == std::vector<QuarterTonePitch> {{64}}
            && joined.events[1].id == 3 && joined.events[1].pitch == QuarterTonePitch {60}
            && std::all_of (joined.events.begin() + 1, joined.events.end(),
                            [] (const auto& event) { return event.chord.empty(); })
            && joined.outputHash != plain.outputHash;

        StationModel wideChord;
        for (std::uint32_t i = 0; i < limits::kMaxChordPitches + 2; ++i)
            wideChord.points.push_back ({{1, 60.0 + i, 0.4}, 1, 7, {1, 4}, i + 1});
        const auto split = projectBack (wideChord, options);
        const bool overflow = split.success && split.events.size() == 2
            && split.events[0].chord.size() == limits::kMaxChordPitches
            && split.events[1].pitch == QuarterTonePitch {60 + int (limits::kMaxChordPitches) + 1};

        StationModel opened;
        std::optional<ProjectionOptions> reopened;
        std::string error;
        const auto stationText = saveStationModel (model, &options);
        const bool stationFile = loadStationModel (stationText, opened, error, &reopened)
            && reopened && reopened->joinCoincidentPitches
            && projectBack (opened, *reopened).outputHash == joined.outputHash;
        Composition imported;
        std::size_t added = 0;
        const bool fileImport = importStationScore (stationText, "joined.station3d", imported, added, error)
            && added == 6 && imported.events.front().chord == std::vector<QuarterTonePitch> {{64}}
            && imported.stationImports.front().eventSources.front().second == 1;
        options.joinCoincidentPitches = false;
        const bool legacy = loadStationModel (saveStationModel (model, &options), opened, error, &reopened)
            && reopened && ! reopened->joinCoincidentPitches && reopened->onsetGridTicks == 1
            && projectBack (opened, *reopened).outputHash == plain.outputHash;

        StationModel offGrid {{
            {{1.13, 60, 0.4}, 1, 7, {1, 20}, 1},
            {{1.29, 64, 0.4}, 1, 7, {1, 20}, 2},
            {{1.60, 67, 0.4}, 1, 7, {1, 20}, 3}
        }};
        options.minBeat = 1.12;
        options.maxBeat = 1.62;
        options.onsetGridTicks = 240;
        options.joinCoincidentPitches = true;
        const auto snapped = projectBack (offGrid, options);
        const bool snappedToGrid = snapped.success && snapped.events.size() == 2
            && snapped.events[0].startTime == RationalBeatTime (5, 4)
            && snapped.events[0].duration == RationalBeatTime (1, 20)
            && snapped.events[0].chord == std::vector<QuarterTonePitch> {{64}}
            && snapped.events[1].startTime == RationalBeatTime (3, 2);
        const bool reloadedGrid = loadStationModel (saveStationModel (offGrid, &options), opened, error, &reopened)
            && reopened && reopened->onsetGridTicks == 240
            && projectBack (opened, *reopened).outputHash == snapped.outputHash;
        options.maxBeat = 1.20;
        const auto emptyGrid = projectBack (offGrid, options);
        const bool refusesEmptyGrid = ! emptyGrid.success && emptyGrid.error.find ("no onset grid line") != std::string::npos;

        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints ({{1.01, 60, 0.4}, {1.08, 64, 0.4}}, "Joined projection fixture");
        const bool staged = station.setToggleForTest ("compress", false)
            && station.setToggleForTest ("joinCoincidentPitches", true)
            && station.setNumberForTest ("onsetGridTicks", 240)
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (2, 5);
        const auto& score = document.composition();
        const bool pasted = staged && score.events.size() == 1
            && score.events[0].voiceId == 2 && score.events[0].startTime == RationalBeatTime (1)
            && score.events[0].pitch == QuarterTonePitch {60} && score.events[0].chord == std::vector<QuarterTonePitch> {{64}};
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (score);
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace != nullptr
            && restored.composition.stationWorkspace->projection.joinCoincidentPitches
            && restored.composition.stationWorkspace->projection.onsetGridTicks == 240;
        MusicalEvent chord;
        chord.id = 1;
        chord.voiceId = 1;
        chord.materialId = 7;
        chord.startTime = {1, 1};
        chord.duration = {1, 4};
        chord.pitch = QuarterTonePitch {60};
        chord.chord = {{64}, {67}};
        chord.dynamics = 0.4;
        auto overlay = chord;
        overlay.voiceId = 2;
        overlay.startTime = {2, 1};
        overlay.pitch = QuarterTonePitch {70};
        overlay.chord = {{74}};
        auto unrelated = chord;
        unrelated.id = 2;
        unrelated.startTime = {3, 1};
        Composition passage;
        passage.events = {chord, unrelated};
        passage.secondLayer = {overlay};
        document.setComposition (passage);
        lab->refreshFromDocument();
        const auto beforeSelection = document.identity();
        auto* fromSelection = findLabButton (station, "From score selection");
        const bool selected = fromSelection != nullptr && lab->selectEventInScoreForTest (false, 0)
            && lab->selectEventInScoreForTest (true, 0, true);
        if (selected)
            fromSelection->onClick();
        const bool captured = selected && station.basePointCountForTest() == 5 && document.identity() == beforeSelection
            && station.setToggleForTest ("compress", false)
            && station.setToggleForTest ("joinCoincidentPitches", true)
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (4, 17)
            && score.events.size() == 4 && score.secondLayer.size() == 1
            && score.events[2].voiceId == 4 && score.events[2].startTime == RationalBeatTime (4)
            && score.events[2].chord == chord.chord && score.events[2].duration == chord.duration
            && score.events[3].voiceId == 5 && score.events[3].startTime == RationalBeatTime (5)
            && score.events[3].chord == overlay.chord && score.events[3].dynamics == overlay.dynamics;
        // The sequential reading removes every overlap, but the second
        // instrument must still start after the first instrument's three slots.
        const bool sequence = captured && station.setViewChoiceForTest ("pitchReading", "Pitch from Y")
            && station.setToggleForTest ("splitVoices", true);
        const auto* lines = station.previewEvents();
        const bool reserved = sequence && lines && lines->size() == 5
            && (*lines)[0].voiceId == 1 && (*lines)[2].voiceId == 1 && (*lines)[3].voiceId == 4
            && station.statusTextForTest().contains ("5 voices allocated")
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (7, 25)
            && score.events.size() == 9 && score.events[4].voiceId == 7 && score.events[7].voiceId == 10
            && station.keepWorkspaceForTest();
        const auto splitFile = saveComposition (score);
        const auto reloaded = splitFile.success ? loadComposition (splitFile.text) : CompositionLoadResult {};
        const auto& savedStation = reloaded.composition.stationWorkspace;
        const bool preserved = reserved && reloaded.success && savedStation
            && projectBack (savedStation->source, savedStation->projection).allocatedVoices == 5;
        const bool ok = preserved && compatible && overflow && stationFile && fileImport && legacy && pasted && workspace
            && snappedToGrid && reloadedGrid && refusesEmptyGrid && captured;
        if (ok)
            std::cout << "Station chords: tick collisions, distinct attributes, overflow, paste and settings reload\n";
        if (! ok)
            std::cout << "FAIL Station chord projection: grouping=" << compatible << " capacity=" << overflow
                      << " file=" << stationFile << " import=" << fileImport << " legacy=" << legacy << " paste=" << pasted
                      << " workspace=" << workspace << " grid=" << snappedToGrid
                      << " grid reload=" << reloadedGrid << " empty grid=" << refusesEmptyGrid
                      << " selection capture=" << captured << " source widths=" << reserved << " reload=" << preserved << '\n';
        return ok;
    }

    static bool checkStationPerspectiveTransfer()
    {
        using namespace guerrero;
        using namespace guerrero::station;
        const std::vector<geometry::Point3> points {{1, 60, 0.2}, {3, 72, 0.8}};
        const auto model = modelFromPoints (points);
        const auto matches = [] (const auto& events, RationalBeatTime firstOnset)
        {
            return events.size() == 2 && events[0].startTime == firstOnset
                && events[1].startTime == firstOnset + RationalBeatTime (3, 2)
                && events[0].pitch == QuarterTonePitch {60} && events[1].pitch == QuarterTonePitch {69};
        };
        ProjectionOptions options;
        options.compressOutOfRange = false;
        const auto plain = projectBack (model, options);
        options.perspective = 1.0;
        const auto adjusted = projectBack (model, options);
        const auto file = saveStationModel (model, &options);
        StationModel reopenedModel;
        std::optional<ProjectionOptions> reopenedOptions;
        std::string error;
        const bool roundTrip = plain.success && adjusted.success && matches (adjusted.events, {1, 1})
            && plain.outputHash != adjusted.outputHash
            && loadStationModel (file, reopenedModel, error, &reopenedOptions)
            && reopenedOptions && reopenedOptions->perspective == 1.0
            && reopenedModel.points.size() == 2 && reopenedModel.points[1].position.x == 3.0
            && projectBack (reopenedModel, *reopenedOptions).outputHash == adjusted.outputHash;

        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints (points, "Perspective transfer fixture");
        const auto identity = document.identity();
        const bool configured = station.setToggleForTest ("compress", false)
            && station.setNumberForTest ("perspective", 1.0)
            && station.setToggleForTest ("perspectiveTransfer", true);
        const auto* preview = station.previewEvents();
        const bool previewed = configured && preview != nullptr
            && matches (*preview, {1, 1}) && document.identity() == identity;
        const bool pasted = previewed && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (2, 9)
            && matches (document.composition().events, {2, 1});
        station.sendToDocumentForTest();
        const auto& score = document.composition();
        const bool sent = score.events.size() == 4 && score.events.back().startTime == RationalBeatTime (5, 2)
            && score.events.back().pitch == QuarterTonePitch {69};
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (score);
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace != nullptr
            && restored.composition.stationWorkspace->projection.perspective == 1.0
            && restored.composition.stationWorkspace->source.points[1].position.x == 3.0;
        const bool ok = roundTrip && previewed && pasted && sent && workspace;
        std::cout << (ok ? "Station perspective transfer: preview, paste, send, file and workspace reload"
                         : "FAIL Station perspective transfer") << '\n';
        return ok;
    }

    static bool checkStationOneTickTransfer()
    {
        using namespace guerrero;
        using namespace guerrero::station;
        const std::vector<geometry::Point3> points {{1.13, 60, 0.2}, {3.10, 72, 0.8}};
        const auto model = modelFromPoints (points);
        const RationalBeatTime oneTick (1, 960);
        const auto matches = [&oneTick] (const auto& events, RationalBeatTime firstOnset)
        {
            return events.size() == 2 && events[0].startTime == firstOnset
                && events[1].startTime == firstOnset + RationalBeatTime (7, 4)
                && events[0].duration == oneTick && events[1].duration == oneTick;
        };
        ProjectionOptions options;
        options.compressOutOfRange = false;
        options.onsetGridTicks = 240;
        const auto original = projectBack (model, options);
        options.oneTickDurations = true;
        const auto reduced = projectBack (model, options);
        StationModel reopenedModel;
        std::optional<ProjectionOptions> reopenedOptions;
        std::string error;
        const auto file = saveStationModel (model, &options);
        const bool roundTrip = original.success && original.events.front().duration != oneTick
            && reduced.success && matches (reduced.events, {5, 4})
            && loadStationModel (file, reopenedModel, error, &reopenedOptions)
            && reopenedOptions && reopenedOptions->oneTickDurations && reopenedOptions->onsetGridTicks == 240
            && reopenedModel.points.size() == 2 && reopenedModel.points.front().duration != oneTick
            && projectBack (reopenedModel, *reopenedOptions).outputHash == reduced.outputHash;

        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints (points, "One-tick transfer fixture");
        const bool configured = station.setToggleForTest ("compress", false)
            && station.setNumberForTest ("onsetGridTicks", 240)
            && station.setToggleForTest ("oneTickDurations", true);
        const auto* preview = station.previewEvents();
        const bool pasted = configured && preview != nullptr && matches (*preview, {5, 4})
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (2, 9)
            && matches (document.composition().events, {2, 1});
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (document.composition());
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace != nullptr
            && restored.composition.stationWorkspace->projection.oneTickDurations;
        const bool ok = roundTrip && pasted && workspace;
        std::cout << (ok ? "Station one-tick transfer: onset gaps, preview, paste, file and workspace reload"
                         : "FAIL Station one-tick transfer") << '\n';
        return ok;
    }

    static bool checkStationPitchSequence()
    {
        using namespace guerrero;
        using namespace guerrero::station;
        const std::vector<geometry::Point3> points {{10, 60, 1}, {2, 67, 3}, {6, 62, 2}};
        const auto model = modelFromPoints (points);
        const auto matches = [] (const auto& events, std::array<int, 3> pitches, RationalBeatTime firstOnset)
        {
            if (events.size() != pitches.size())
                return false;
            for (size_t i = 0; i < events.size(); ++i)
                if (events[i].startTime != firstOnset + RationalBeatTime (static_cast<int>(i), 4)
                    || events[i].pitch != QuarterTonePitch {pitches[i]}
                    || events[i].duration != RationalBeatTime (1, 960) || events[i].dynamics != 0.75)
                    return false;
            return true;
        };
        ProjectionOptions options;
        options.minPitch = 40;
        options.maxPitch = 80;
        options.onsetGridTicks = 240;
        options.pitchReading = PitchReading::X;
        const auto x = projectBack (model, options);
        options.pitchReading = PitchReading::Y;
        const auto y = projectBack (model, options);
        options.pitchReading = PitchReading::Z;
        const auto z = projectBack (model, options);
        const auto file = saveStationModel (model, &options);
        StationModel reopenedModel;
        std::optional<ProjectionOptions> reopenedOptions;
        std::string error;
        const bool axes = x.success && y.success && z.success && matches (x.events, {80, 40, 60}, {0, 1})
            && matches (y.events, {40, 80, 51}, {0, 1}) && matches (z.events, {40, 80, 60}, {0, 1})
            && loadStationModel (file, reopenedModel, error, &reopenedOptions)
            && reopenedOptions && reopenedOptions->pitchReading == PitchReading::Z
            && projectBack (reopenedModel, *reopenedOptions).outputHash == z.outputHash;
        options.maxBeat = 0.5;
        const auto shortRegion = projectBack (model, options);
        const bool clipped = shortRegion.success && shortRegion.events.size() == 2
            && shortRegion.droppedPointIndices == std::vector<size_t> {2};

        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints (points, "One-axis transfer fixture");
        const bool configured = station.setNumberForTest ("pitchMin", 40)
            && station.setNumberForTest ("pitchMax", 80) && station.setNumberForTest ("onsetGridTicks", 240)
            && station.setViewChoiceForTest ("pitchReading", "Pitch from Z");
        station.flushPreviewForTest();
        const auto* preview = station.previewEvents();
        const bool pasted = configured && preview != nullptr && matches (*preview, {40, 80, 60}, {0, 1})
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (2, 9)
            && matches (document.composition().events, {40, 80, 60}, {2, 1});
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (document.composition());
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace != nullptr
            && restored.composition.stationWorkspace->projection.pitchReading == PitchReading::Z;
        const bool ok = axes && clipped && pasted && workspace;
        std::cout << (ok ? "Station pitch sequence: X/Y/Z, point order, region limits, paste, file and workspace reload"
                         : "FAIL Station pitch sequence") << '\n';
        return ok;
    }

    static bool checkStationSplitVoices()
    {
        using namespace guerrero;
        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints ({{0, 40, 0.5}, {0, 50, 0.5}, {0, 60, 0.5}, {0.25, 70, 0.5}},
                                    "Split voices", {4, 4, 12, 4}, {8, 8, 9, 8});
        const auto identity = document.identity();
        const bool configured = station.setToggleForTest ("compress", false)
            && station.setToggleForTest ("joinCoincidentPitches", true)
            && station.previewEvents() && station.previewEvents()->size() == 3
            && station.setToggleForTest ("splitVoices", true);
        const auto matches = [] (const auto& events, VoiceId first)
        {
            for (int i = 0; i < 4; ++i)
            {
                const auto found = std::find_if (events.begin(), events.end(), [=] (const auto& event)
                {
                    return event.voiceId == first + (i % 3) && event.pitch == QuarterTonePitch {40 + 10 * i}
                        && event.chord.empty() && event.materialId == (i == 2 ? 9u : 8u);
                });
                if (found == events.end())
                    return false;
            }
            return true;
        };
        const auto* preview = station.previewEvents();
        const bool previewed = configured && preview && preview->size() == 4 && matches (*preview, 1)
            && document.identity() == identity;
        const bool pasted = previewed && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (6, 9)
            && document.composition().events.size() == 4 && matches (document.composition().events, 6);
        station.sendToDocumentForTest();
        const bool sent = document.composition().events.size() == 8 && matches (document.composition().events, 1);
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (document.composition());
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace
            && restored.composition.stationWorkspace->projection.splitVoices
            && restored.composition.stationWorkspace->source.points[2].voiceId == 12;
        const bool ok = previewed && pasted && sent && workspace;
        if (! ok)
            std::cout << "FAIL Station split voices " << configured << previewed << pasted << sent << workspace << std::endl;
        return ok;
    }

    static bool checkStationPreservedTiming()
    {
        using namespace guerrero;
        using namespace guerrero::station;
        const std::vector<geometry::Point3> points {{-1, 30, -2}, {1, 50, 0}, {3, 70, 2}, {7, 90, 4}};
        const auto model = modelFromPoints (points);
        const auto matches = [&model] (const auto& events, RationalBeatTime firstOnset)
        {
            return events.size() == 2 && events[0].startTime == firstOnset
                && events[1].startTime == firstOnset + RationalBeatTime (2, 1)
                && events[0].pitch == QuarterTonePitch {60} && events[1].pitch == QuarterTonePitch {80}
                && events[0].dynamics == 1.0 / 3.0 && events[1].dynamics == 2.0 / 3.0
                && events[0].duration == model.points[1].duration && events[1].duration == model.points[2].duration;
        };
        ProjectionOptions options;
        options.maxBeat = 6;
        options.minPitch = 40;
        options.maxPitch = 100;
        options.scaleDurations = true;
        const auto fullyFitted = projectBack (model, options);
        options.preserveTime = true;
        const auto preserved = projectBack (model, options);
        StationModel reopenedModel;
        std::optional<ProjectionOptions> reopenedOptions;
        std::string error;
        const bool roundTrip = fullyFitted.success && fullyFitted.events.size() == 4 && preserved.success
            && matches (preserved.events, {1, 1}) && preserved.droppedPointIndices == std::vector<size_t> {0, 3}
            && loadStationModel (saveStationModel (model, &options), reopenedModel, error, &reopenedOptions)
            && reopenedOptions && reopenedOptions->preserveTime
            && projectBack (reopenedModel, *reopenedOptions).outputHash == preserved.outputHash;

        upic::GuerreroDocument document;
        document.setComposition (Composition {});
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& station = lab->stationPanelForTest();
        station.loadGeometryPoints (points, "Preserved timing fixture");
        const bool configured = station.setNumberForTest ("beatMax", 6)
            && station.setNumberForTest ("pitchMin", 40) && station.setNumberForTest ("pitchMax", 100)
            && station.setToggleForTest ("preserveTime", true);
        const auto* preview = station.previewEvents();
        const bool pasted = configured && preview != nullptr && matches (*preview, {1, 1})
            && station.copyForPasteForTest() && lab->pasteScoreAtSlotForTest (2, 9)
            && matches (document.composition().events, {2, 1});
        const bool kept = station.keepWorkspaceForTest();
        const auto saved = saveComposition (document.composition());
        const auto restored = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
        const bool workspace = kept && restored.success && restored.composition.stationWorkspace != nullptr
            && restored.composition.stationWorkspace->projection.preserveTime;
        const bool ok = roundTrip && pasted && workspace;
        std::cout << (ok ? "Station preserved timing: independent pitch and dynamics fit, out-of-range points, paste and reload"
                         : "FAIL Station preserved timing") << '\n';
        return ok;
    }

    static bool checkLabEditIdentity()
    {
        using namespace guerrero;
        Composition original;
        MusicalEvent note;
        note.id = 1;
        note.voiceId = 1;
        note.pitch = QuarterTonePitch {60};
        note.duration = {1, 2};
        original.events.push_back (note);
        note.id = 2;
        original.secondLayer.push_back (note);
        auto workspace = std::make_shared<station::Workspace>();
        workspace->source = station::modelFromPoints ({{0, 60, 0.5}});
        original.stationWorkspace = workspace;
        upic::GuerreroDocument baseline;
        baseline.setComposition (original);
        const auto initial = baseline.identity();
        std::set<std::uint64_t> seen {initial};
        const auto check = [&] (const char* name, auto change)
        {
            auto doc = baseline;
            auto next = std::make_shared<station::Workspace> (*workspace);
            change (doc.composition(), *next);
            doc.composition().stationWorkspace = next;
            std::string error;
            juce::String text, message;
            upic::GuerreroDocument loaded;
            const bool valid = doc.commitEdited (name, error) && seen.insert (doc.identity()).second
                && doc.legacyAttachmentIdentity() == initial && doc.saveToText (text, message)
                && loaded.loadFromText (text, message) && loaded.identity() == doc.identity()
                && doc.undo() && doc.identity() == initial && doc.redo() && doc.identity() == loaded.identity();
            if (! valid)
                std::cout << "FAIL Lab edit identity " << name << " " << error << " " << message << '\n';
            return valid;
        };
        bool ok = baseline.legacyAttachmentIdentity() == initial;
        for (bool second : {false, true})
        {
            const auto mark = [&] (const char* name, auto apply)
            {
                return check (name, [&] (auto& score, auto&)
                {
                    apply ((second ? score.secondLayer : score.events).front());
                });
            };
            ok = mark ("sealed", [] (auto& e) { e.notationFlags |= MusicalEvent::kFlagSealed; }) && ok;
            ok = mark ("flat", [] (auto& e) { e.notationFlags |= MusicalEvent::kFlagPreferFlats; }) && ok;
            ok = mark ("sfz", [] (auto& e) { e.setWrittenDynamic (WrittenDynamic::Sfz); }) && ok;
            ok = mark ("articulation", [] (auto& e) { e.writtenArticulations = 1; }) && ok;
            ok = mark ("technique", [] (auto& e) { e.writtenTechnique = 1; }) && ok;
            ok = mark ("flavour", [] (auto& e) { e.flavour = 1; }) && ok;
        }
        ok = check ("source width", [] (auto&, auto& w) { w.source.points.front().sourcePolyphony = 2; }) && ok;
        ok = check ("join", [] (auto&, auto& w) { w.projection.joinCoincidentPitches = true; }) && ok;
        ok = check ("grid", [] (auto&, auto& w) { w.projection.onsetGridTicks = 240; }) && ok;
        ok = check ("perspective", [] (auto&, auto& w) { w.projection.perspective = 0.5; }) && ok;
        ok = check ("one tick", [] (auto&, auto& w) { w.projection.oneTickDurations = true; }) && ok;
        ok = check ("pitch", [] (auto&, auto& w) { w.projection.pitchReading = station::PitchReading::Z; }) && ok;
        ok = check ("timing", [] (auto&, auto& w) { w.projection.preserveTime = true; }) && ok;
        ok = check ("split", [] (auto&, auto& w) { w.projection.splitVoices = true; }) && ok;
        return ok;
    }

    static bool checkSavedStationWorkspace (guerrero::Composition source)
    {
        using namespace guerrero;
        source.stationWorkspace.reset();
        const auto firstNote = std::find_if (source.events.begin(), source.events.end(),
            [] (const auto& event) { return ! event.isGraceNote() && event.pitch.has_value(); });
        if (firstNote == source.events.end())
            return false;

        upic::GuerreroDocument document;
        document.setComposition (source);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&document);
        auto& panel = lab->stationPanelForTest();
        const auto initialIdentity = document.identity();
        const auto initialUndoCount = document.undoCount();
        const auto originalVoice = juce::String (firstNote->voiceId);
        if (! panel.importSelectionForTest()
            || ! panel.setNumberForTest ("rotX", 7.5, false)
            || ! panel.setNumberForTest ("scale", 1.25, false)
            || ! panel.setNumberForTest ("moveX", 3, false)
            || ! panel.setNumberForTest ("beatMin", 2, false)
            || ! panel.setNumberForTest ("beatMax", 8, false)
            || ! panel.setToggleForTest ("scaleDurations", true, false)
            || ! panel.setFilterListsForTest ({originalVoice}, {}, true)
            || panel.previewEvents() == nullptr)
        {
            std::cout << "FAIL saved Station fixture: " << panel.statusTextForTest() << '\n';
            return false;
        }
        const auto basePoints = panel.basePointCountForTest();
        const auto visiblePoints = panel.displayedPointCountForTest();
        const auto projectedHash = hashEventList (*panel.previewEvents());
        const auto originalEventHash = hashEventList (source.events);
        const auto sourceId = firstNote->id;
        lab->refreshFromDocument();
        if (document.identity() != initialIdentity || ! panel.keepWorkspaceForTest()
            || document.undoCount() != initialUndoCount + 1 || ! document.composition().stationWorkspace
            || document.composition().stationWorkspace->source.points.front().sourceId != sourceId
            || hashEventList (document.composition().events) != originalEventHash)
        {
            std::cout << "FAIL keeping Station model: " << panel.statusTextForTest() << '\n';
            return false;
        }

        const auto savedIdentity = document.identity();
        const auto checkView = [&]
        {
            panel.previewBackForTest();
            return panel.basePointCountForTest() == basePoints && panel.displayedPointCountForTest() == visiblePoints
                && panel.getNumberForTest ("rotX") == 7.5 && panel.getNumberForTest ("scale") == 1.25
                && panel.getNumberForTest ("moveX") == 3 && panel.getNumberForTest ("beatMin") == 2
                && panel.getNumberForTest ("beatMax") == 8 && panel.previewEvents() != nullptr
                && hashEventList (*panel.previewEvents()) == projectedHash;
        };
        const juce::TemporaryFile file (".json");
        juce::String error;
        bool ok = document.saveToURL (juce::URL (file.getFile()), error)
            && panel.keepWorkspaceForTest() && document.undoCount() == initialUndoCount + 1
            && panel.setNumberForTest ("beatMax", 1, false) && ! panel.keepWorkspaceForTest()
            && document.identity() == savedIdentity && document.undoCount() == initialUndoCount + 1;

        lab->undoDocument();
        ok = ok && document.identity() == initialIdentity && panel.basePointCountForTest() == 0;
        lab->redoDocument();
        ok = ok && document.identity() == savedIdentity && checkView();

        document.setComposition (source);
        lab->refreshFromDocument (true);
        ok = ok && panel.basePointCountForTest() == 0;
        if (ok && document.loadFromURL (juce::URL (file.getFile()), error))
        {
            lab->refreshFromDocument (true);
            ok = document.identity() == savedIdentity && checkView();
        }
        else
            ok = false;

        if (ok)
        {
            panel.removeWorkspaceForTest();
            ok = ! document.composition().stationWorkspace && panel.basePointCountForTest() == 0;
            lab->undoDocument();
            ok = ok && document.identity() == savedIdentity && checkView();
        }

        std::cout << (ok ? "Station workspace: source IDs, transform, filter, projection, reload, removal and undo/redo"
                         : "FAIL Station workspace save, reload or undo/redo") << ' ' << error << '\n';
        return ok;
    }

    static constexpr guerrero::EventId firstRealisedSequence = 9007199254740993ULL;
    static constexpr guerrero::EventId secondRealisedSequence = firstRealisedSequence + 20;

    static std::optional<guerrero::Composition> makeRealisedScoreFixture()
    {
        using namespace guerrero;
        Composition source;
        EnvelopeCurve lower;
        lower.id = 1;
        lower.knots = {{0.0, std::log2 (110.0), 0.6, 0}, {2.0, std::log2 (110.0), 0.6, 0}};
        source.envelopes.push_back (lower);
        SeedCurve seed;
        seed.id = 2;
        seed.lowerEnvelopeId = lower.id;
        seed.parentId = lower.id;
        seed.knots = {{0.0, std::log2 (220.0), 0.6, 0}, {2.0, std::log2 (440.0), 0.6, 0}};
        source.seeds.push_back (seed);
        guerrero::Thread thread;
        thread.id = 3;
        thread.sourceSeedId = seed.id;
        thread.parentId = seed.id;
        thread.voiceId = 1;
        thread.materialId = 1;
        thread.knots = seed.knots;
        source.threads.push_back (thread);
        thread.id = 4;
        thread.voiceId = 2;
        source.threads.push_back (thread);

        DurationSequence durations;
        durations.durations = {{1}, {1}, {1}, {1}};
        const auto realise = [&] (ThreadId id, VoiceId voice, EventId firstId)
        {
            return realizeThreadToEvents (source, id, {voice, {{0, {4, 4, 4, 4}}}},
                                          durations, {firstId, {220.0, 60},
                                                      {0, 127, InstrumentRangePolicy::Reject}});
        };
        const auto line = realise (3, 1, firstRealisedSequence);
        const auto other = realise (4, 2, secondRealisedSequence);
        if (! line.success || ! other.success)
        {
            std::cout << "FAIL rhythmic fixture: " << line.error << other.error << '\n';
            return std::nullopt;
        }
        source.events = line.events;
        source.events.insert (source.events.end(), other.events.begin(), other.events.end());
        return source;
    }


    static bool checkTintedModulation()
    {
        using namespace guerrero;
        Composition original;
        for (int i = 0; i < 3; ++i)
        {
            MusicalEvent event;
            event.id = (EventId) (i + 1);
            event.voiceId = 1;
            event.materialId = i == 2 ? 9 : 4;
            event.startTime = {0, 1};
            event.duration = {1, 1};
            event.pitch = QuarterTonePitch {60 + 4 * i};
            original.events.push_back (event);
        }
        original.secondLayer.push_back (original.events.front());
        upic::GuerreroDocument document;
        document.setComposition (original);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&document);
        auto& panel = lab->modulationPanelForTest();
        auto& view = lab->scoreViewForTest();
        auto* tint = findLabButton (panel, "Tint selection");
        auto* clear = findLabButton (panel, "Clear tint");
        if (! tint || ! clear || ! panel.setOperationForTest ((int) ModulationKind::TransposePitch)
            || ! panel.setAmountForTest (2))
            return false;
        const auto initial = document.identity();
        const auto before = document.undoCount();
        const auto ink = [&] (int i) { return view.eventColourForTest (document.composition().events[(size_t) i]); };
        const auto firstColour = ink (0), lastColour = ink (2);
        bool ok = lab->selectEventInScoreForTest (false, 0) && lab->selectEventInScoreForTest (true, 0, true);
        tint->onClick();
        ok = ok && ! clear->isEnabled() && ink (0) == firstColour
            && lab->selectEventInScoreForTest (false, 2) && lab->selectEventInScoreForTest (false, 0, true);
        tint->onClick();
        ok = ok && clear->isEnabled() && ink (0) != firstColour && ink (0) == ink (2)
            && ink (1) == firstColour && panel.previewAffectedCount() == 2 && document.identity() == initial;
        clear->onClick();
        ok = ok && ! panel.hasPreview() && ink (0) == firstColour && ink (2) == lastColour;
        tint->onClick();
        ok = ok && panel.setMaterialsForTest ({"4"}) && panel.previewAffectedCount() == 1
            && lab->selectEventInScoreForTest (false, 1) && document.identity() == initial;
        panel.applyForTest();
        const auto saved = saveComposition (document.composition());
        const auto restored = loadComposition (saved.text);
        const auto& score = restored.composition;
        ok = ok && saved.success && restored.success && score.modulations.size() == 1
            && score.events.size() == 3 && score.events[0].pitch->value == 62
            && score.events[1].pitch == original.events[1].pitch && score.events[2].pitch == original.events[2].pitch
            && score.secondLayer.front().pitch == original.secondLayer.front().pitch
            && score.events[0].materialId == 4 && score.events[2].materialId == 9
            && score.modulations.front().replayInput
            && score.modulations.front().replayInput->eventIds == std::vector<EventId> {1, 3}
            && replayModulation (original.events, score.modulations.front()).success
            && ! clear->isEnabled() && ink (0) == firstColour && ink (2) == lastColour
            && document.undoCount() == before + 1 && document.undo() && document.identity() == initial;
        if (! ok)
            std::cout << "FAIL temporary tint, selection intersection, replay or undo: "
                      << panel.statusTextForTest() << " " << saved.error << restored.error << '\n';
        return ok;
    }

    static bool checkRealisedModulations()
    {
        using namespace guerrero;
        const auto fixture = makeRealisedScoreFixture();
        if (! fixture)
            return false;

        juce::TemporaryFile originalFile (".json");
        juce::TemporaryFile modifiedFile (".json");
        const auto initialScore = saveComposition (*fixture);
        if (! initialScore.success || ! originalFile.getFile().replaceWithText (initialScore.text))
        {
            std::cout << "FAIL could not write the original replay fixture\n";
            return false;
        }

        using Kind = ModulationKind;
        struct Case
        {
            Kind kind;
            double amount;
            bool detachesSequence;
        };
        const Case cases[] = {
            {Kind::TransposePitch, 2, false}, {Kind::InvertPitch, 1, false},
            {Kind::RetrogradeTime, 1, true}, {Kind::ScaleDurations, 2, true},
            {Kind::OffsetTime, 1, true}, {Kind::DynamicTranspose, 0.1, false},
            {Kind::DynamicScale, 0.5, false}, {Kind::ReassignMaterial, 1, true},
            {Kind::Fractalize, 1, true}, {Kind::CycleMaterial, 1, true},
            {Kind::RandomWeightedPitch, 12, false}, {Kind::SplineResample, 1, true},
            {Kind::ReversePitch, 1, false},
            {Kind::InvertPitchAlongAxis, 1, false},
        };

        upic::GuerreroDocument document;
        auto lab = std::make_unique<CompositionLabComponent>();
        for (const auto& test : cases)
        {
            document.setComposition (*fixture);
            lab->setDocument (&document);
            const auto initialIdentity = document.identity();
            const auto initialUndoCount = document.undoCount();
            auto& panel = lab->modulationPanelForTest();
            const bool configured = panel.setOperationForTest ((int) test.kind)
                && panel.setAmountForTest (test.amount, false) && panel.setCentreForTest (68, false)
                && panel.setEndCentreForTest (76, false)
                && panel.setMaterialForTest (8, false) && panel.setPaletteForTest ({"1", "8"}, false)
                && panel.setSeedForTest (623, false) && panel.setResampleStepsForTest (4, false)
                && panel.setVoicesForTest ({"1"}, false) && panel.setBeatRangeForTest (0, 0.5);
            const auto* preview = panel.previewEvents();
            if (! configured || preview == nullptr || document.identity() != initialIdentity)
            {
                std::cout << "FAIL " << modulationKindName (test.kind) << " preview: "
                          << panel.statusTextForTest() << '\n';
                return false;
            }
            const auto previewHash = hashEventList (*preview);
            panel.applyForTest();

            const auto saved = saveComposition (document.composition());
            const auto reloaded = saved.success ? loadComposition (saved.text) : CompositionLoadResult {};
            const auto& composition = reloaded.composition;
            const auto& records = composition.modulations;
            const auto expectedSequences = test.detachesSequence
                ? std::vector<EventId> {firstRealisedSequence} : std::vector<EventId> {};
            const auto stillRealised = [&composition] (VoiceId voice, EventId sequence)
            {
                return std::count_if (composition.events.begin(), composition.events.end(),
                    [=] (const auto& event) {
                        return event.voiceId == voice && event.rhythmicProvenance
                            && event.rhythmicProvenance->sequenceId == sequence;
                    });
            };
            const auto unselected = std::find_if (composition.events.begin(), composition.events.end(),
                [] (const auto& event) { return event.id == firstRealisedSequence + 2; });
            const bool ok = document.undoCount() == initialUndoCount + 1 && reloaded.success
                && records.size() == 1 && records.front().operation == modulationKindName (test.kind)
                && records.front().replayInput && records.front().replayInput->selectedEvents == 2
                && records.front().changedEvents == (test.detachesSequence ? 4u : 2u)
                && records.front().detachedRhythmicSequences == expectedSequences
                && records.front().outputHash == previewHash && hashEventList (composition.events) == previewHash
                && stillRealised (2, secondRealisedSequence) == 4
                && stillRealised (1, firstRealisedSequence) == (test.detachesSequence ? 0 : 4)
                && unselected != composition.events.end() && unselected->startTime == RationalBeatTime (1, 2)
                && unselected->duration == RationalBeatTime (1, 4)
                && document.undo() && document.identity() == initialIdentity;
            if (! ok)
            {
                std::cout << "FAIL " << modulationKindName (test.kind) << " Apply, reload or undo: "
                          << panel.statusTextForTest() << saved.error << reloaded.error << '\n';
                return false;
            }

            document.setComposition (composition);
            lab->setDocument (&document);
            const auto replayIdentity = document.identity();
            const auto replayUndoCount = document.undoCount();
            const auto recordId = records.front().id;
            bool replayOk = modifiedFile.getFile().replaceWithText (saved.text)
                && ! panel.replayForTest (recordId, modifiedFile.getFile())
                && panel.replayForTest (recordId, originalFile.getFile())
                && panel.previewEvents() != nullptr && hashEventList (*panel.previewEvents()) == previewHash
                && panel.statusTextForTest().contains ("The current score matches.");
            panel.applyForTest();
            replayOk = replayOk && document.identity() == replayIdentity && document.undoCount() == replayUndoCount;

            auto edited = composition;
            edited.events.front().dynamics = 0.125;
            document.setComposition (edited);
            lab->setDocument (&document);
            replayOk = replayOk && panel.replayForTest (recordId, originalFile.getFile())
                && panel.previewEvents() != nullptr
                && changedEventIds (edited.events, *panel.previewEvents()).size() == 1
                && panel.statusTextForTest().contains ("differs at 1 event ID.");
            if (! replayOk)
            {
                std::cout << "FAIL " << modulationKindName (test.kind) << " replay or score comparison: "
                          << panel.statusTextForTest() << '\n';
                return false;
            }
            std::cout << modulationKindName (test.kind) << ": Apply, reload, undo and replay; "
                      << (test.detachesSequence ? "detached edited sequence" : "retained both sequences") << '\n';
        }
        return true;
    }

    static bool checkIfsMapDrag (GeneratorLabPanel& panel, bool replace)
    {
        auto* draw = findLabButton (panel, "Draw map...");
        if (draw == nullptr)
            return false;
        draw->onClick();
        auto* dialog = dynamic_cast<juce::DialogWindow*> (
            juce::ModalComponentManager::getInstance()->getModalComponent (0));
        if (dialog == nullptr || dialog->getName() != "Draw IFS map")
        {
            std::cout << "FAIL Draw IFS map dialog: " << panel.statusTextForTest() << '\n';
            return false;
        }
        const auto safeDialog = juce::Component::SafePointer<juce::DialogWindow> (dialog);
        auto& editor = *dialog->getContentComponent();
        auto* apply = findLabButton (editor, "Apply map");
        if (apply == nullptr || apply->isEnabled())
        {
            dialog->exitModalState (0);
            return false;
        }
        if (replace)
            for (auto* child : editor.getChildren())
                if (auto* choice = dynamic_cast<juce::ComboBox*> (child))
                    choice->setSelectedId (2, juce::dontSendNotification);

        const auto time = juce::Time::getCurrentTime();
        const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
        const auto plot = editor.getLocalBounds().toFloat().withTrimmedLeft (48.0f).withTrimmedRight (12.0f)
                                .withTrimmedTop (44.0f).withTrimmedBottom (64.0f);
        const juce::Point<float> topRight {plot.getX() + 0.75f * plot.getWidth(),
                                           plot.getBottom() - 76.0f / 127.0f * plot.getHeight()};
        const juce::Point<float> bottomLeft {plot.getX() + 0.25f * plot.getWidth(),
                                             plot.getBottom() - 56.0f / 127.0f * plot.getHeight()};
        editor.mouseDown ({mouse, topRight, juce::ModifierKeys::leftButtonModifier,
            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, time, topRight, time, 1, false});
        editor.mouseUp ({mouse, bottomLeft, juce::ModifierKeys(),
            0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, time, topRight, time, 1, true});
        if (apply->isEnabled())
            apply->onClick();
        if (safeDialog != nullptr && safeDialog->isCurrentlyModal())
        {
            for (auto* child : editor.getChildren())
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    std::cout << "IFS map dialog: " << label->getText() << '\n';
            safeDialog->exitModalState (0);
        }

        const auto* projected = panel.previewEvents();
        const auto rows = panel.getParameterListForTest ("ifsMaps");
        const bool ok = rows.size() == (replace ? 2 : 3) && projected != nullptr
            && projected->size() == (replace ? 5u : 7u)
            && std::any_of (projected->begin(), projected->end(), [replace] (const auto& event)
                {
                    return event.voiceId == (replace ? 1u : 5u) && event.startTime == guerrero::RationalBeatTime (1, 1)
                        && event.duration == guerrero::RationalBeatTime (1, 1)
                        && event.pitch == guerrero::QuarterTonePitch {56}
                        && event.chord == std::vector<guerrero::QuarterTonePitch> {{66}};
                });
        if (! ok)
            std::cout << "FAIL IFS drawn map coordinates (" << (replace ? "replace" : "append")
                      << "): " << rows.joinIntoString ("; ") << '\n';
        return ok;
    }

    static bool checkEventTimingCsv()
    {
        guerrero::Composition score;
        auto add = [&score] (int voice, guerrero::RationalBeatTime start, guerrero::RationalBeatTime length)
        {
            guerrero::MusicalEvent event;
            event.id = score.events.size() + 1;
            event.voiceId = voice;
            event.pitch = guerrero::QuarterTonePitch {60 + (int) event.id};
            event.startTime = start;
            event.duration = length;
            score.events.push_back (event);
        };
        add (2, {1}, {1});
        add (1, {1}, {2});
        add (2, {5, 2}, {1, 2});
        add (1, {10, 3}, {1, 3});
        upic::GuerreroDocument doc;
        doc.setComposition (score);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (&doc);
        const juce::TemporaryFile output (".csv");
        auto& view = lab->scoreViewForTest();
        const auto check = [&] (const juce::String& tempi, const juce::String& rows)
        {
            if (! lab->setTempoMapForTest (tempi))
                return false;
            const auto before = doc.identity();
            const auto undoCount = doc.undoCount();
            const juce::String header = "layer,event_id,voice,kind,onset_n,onset_d,duration_n,duration_d,onset_us,release_us,duration_us\n";
            return view.saveEventTimingCsv (output.getFile()) && doc.identity() == before && doc.undoCount() == undoCount
                && output.getFile().loadFileAsString().replace ("\r\n", "\n") == header + rows;
        };
        bool ok = check ("0,120\n2,60",
            "1,2,1,note,1,1,2,1,500000,2000000,1500000\n"
            "1,1,2,note,1,1,1,1,500000,1000000,500000\n"
            "1,3,2,note,5,2,1,2,1500000,2000000,500000\n"
            "1,4,1,note,10,3,1,3,2333333,2666667,333334\n")
            && check ("0,60\n2,30",
            "1,2,1,note,1,1,2,1,1000000,4000000,3000000\n"
            "1,1,2,note,1,1,1,1,1000000,2000000,1000000\n"
            "1,3,2,note,5,2,1,2,3000000,4000000,1000000\n"
            "1,4,1,note,10,3,1,3,4666667,5333333,666666\n");
        score.events.resize (1);
        score.events.front().chord = {{72}};
        score.secondLayer = score.events;
        score.secondLayer.front().chord.clear();
        score.secondLayer.front().pitch.reset();
        view.setComposition (&score);
        ok = ok && view.saveEventTimingCsv (output.getFile())
            && output.getFile().loadFileAsString().contains ("1,1,2,chord,1,1,1,1,500000,1000000,500000\n2,1,2,rest,");
        if (! ok)
            std::cout << "FAIL score event timing CSV across tempo changes or layers\n";
        return ok;
    }

    static bool checkCompleteSpectrum()
    {
        guerrero::Composition score, audition;
        auto panel = std::make_unique<GeneratorLabPanel>();
        panel->setComposition (&score);
        panel->selectGenerator ("spectra-to-pitch");
        panel->onAuditionRequested = [&] (const guerrero::Composition& clip, auto, bool)
        {
            audition = clip;
            return juce::String();
        };
        auto* open = findLabButton (*panel, "Spectrum...");
        if (! open || ! panel->setParameterBoolean ("completeSpectrum", true)
            || ! panel->setParameterBoolean ("eliminateRepeated", false)
            || ! panel->setParameterBoolean ("spectrumDynamics", true)
            || ! panel->pickElementForTest (10) || ! panel->previewEvents()
            || panel->previewEvents()->size() != 243)
            return false;
        open->onClick();
        auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        if (! dialog)
            return false;
        auto& chart = *dialog->getContentComponent();
        auto* listen = findLabButton (chart, "Listen to");
        auto* send = findLabButton (chart, "Horizontal reading");
        if (listen && listen->isEnabled()) listen->onClick();
        if (send && send->isEnabled()) send->onClick();
        dialog->exitModalState (0);
        const auto saved = guerrero::saveComposition (score);
        auto loaded = guerrero::loadComposition (saved.text);
        panel->setComposition (&loaded.composition);
        const auto matches = [&audition] (const auto& events)
        {
            return events.size() == 243 && audition.events.size() == 243
                && std::equal (events.begin(), events.end(), audition.events.begin(), [] (const auto& a, const auto& b)
                {
                    return a.pitch && b.pitch && a.pitch->value == b.pitch->value && a.dynamics == b.dynamics
                        && a.startTime == b.startTime && a.duration == b.duration;
                });
        };
        const bool ok = matches (score.events) && saved.success && loaded.success && matches (loaded.composition.events)
            && panel->replayPassageForTest (0) && panel->previewEvents() && matches (*panel->previewEvents());
        if (! ok)
            std::cout << "FAIL complete neon audition, send or replay " << audition.events.size()
                      << "/" << score.events.size() << " " << panel->statusTextForTest() << '\n';
        return ok;
    }

    static bool checkSpectrumTranspose()
    {
        guerrero::Composition score, audition;
        auto panel = std::make_unique<GeneratorLabPanel>();
        panel->setComposition (&score);
        panel->selectGenerator ("spectra-to-pitch");
        panel->onAuditionRequested = [&] (const guerrero::Composition& clip, auto, bool)
        {
            audition = clip;
            return juce::String();
        };
        auto* open = findLabButton (*panel, "Spectrum...");
        if (! open || ! panel->setParameterBoolean ("wideSpectrum", true)
            || ! panel->setParameterBoolean ("eliminateRepeated", false)
            || ! panel->setParameterBoolean ("spectrumDynamics", true)
            || ! panel->previewEvents() || panel->previewEvents()->size() != 30)
            return false;
        const auto initial = *panel->previewEvents();
        open->onClick();
        auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        if (! dialog)
            return false;
        auto& chart = *dialog->getContentComponent();
        auto* apply = findLabButton (chart, "Use interval");
        auto* listen = findLabButton (chart, "Listen to");
        auto* send = findLabButton (chart, "Horizontal reading");
        juce::ComboBox* first = nullptr;
        juce::ComboBox* second = nullptr;
        compositionlab::ui::LabNumberField* shift = nullptr;
        for (auto* child : chart.getChildren())
        {
            if (child->getTitle() == "First interval line") first = dynamic_cast<juce::ComboBox*> (child);
            if (child->getTitle() == "Second interval line") second = dynamic_cast<juce::ComboBox*> (child);
            if (auto* field = dynamic_cast<compositionlab::ui::LabNumberField*> (child);
                field && field->getCaption() == "Transpose")
                shift = field;
        }
        bool ok = first && second && apply && ! apply->isEnabled() && listen && send && shift;
        if (ok)
        {
            shift->setValue (44, true);
            ok = ! send->isEnabled() && ! listen->isEnabled();
            shift->setValue (0, true);
            first->setSelectedId (1, juce::sendNotificationSync);
            second->setSelectedId (30, juce::sendNotificationSync);
            ok = ok && ! apply->isEnabled();
            second->setSelectedId (7, juce::sendNotificationSync);
            ok = ok && apply->isEnabled();
            apply->onClick();
            ok = ok && shift->getValue() == -9 && listen->isEnabled() && send->isEnabled();
            listen->onClick();
            send->onClick();
        }
        dialog->exitModalState (0);
        const auto matches = [&initial] (const auto& events)
        {
            if (events.size() != initial.size())
                return false;
            for (size_t i = 0; i < events.size(); ++i)
                if (! events[i].pitch || events[i].pitch->value != initial[i].pitch->value - 9
                    || events[i].dynamics != initial[i].dynamics || events[i].startTime != initial[i].startTime)
                    return false;
            return true;
        };
        const auto saved = guerrero::saveComposition (score);
        auto loaded = guerrero::loadComposition (saved.text);
        panel->setComposition (&loaded.composition);
        ok = ok && matches (audition.events) && matches (score.events) && saved.success && loaded.success
            && matches (loaded.composition.events) && panel->replayPassageForTest (0)
            && panel->previewEvents() && matches (*panel->previewEvents());
        if (! ok)
            std::cout << "FAIL wide spectral interval transposition, audition, score transfer or replay\n";
        return ok;
    }

    static bool checkSpectrumDynamics()
    {
        guerrero::Composition score;
        auto panel = std::make_unique<GeneratorLabPanel>();
        panel->setComposition (&score);
        panel->selectGenerator ("spectra-to-pitch");
        double heard = -1;
        panel->onAuditionRequested = [&] (const guerrero::Composition& clip, auto, bool)
        {
            if (clip.events.size() == 1)
                heard = clip.events.front().dynamics;
            return juce::String();
        };
        auto* open = findLabButton (*panel, "Spectrum...");
        if (! open || ! panel->setParameterBoolean ("spectrumDynamics", true))
            return false;
        open->onClick();
        auto* dialog = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        if (! dialog)
            return false;
        auto& chart = *dialog->getContentComponent();
        auto* soft = findLabButton (chart, "ppp");
        auto* listen = findLabButton (chart, "Listen to line");
        auto* send = findLabButton (chart, "Horizontal reading");
        if (soft && listen && send)
        {
            soft->setToggleState (true, juce::sendNotificationSync);
            listen->onClick();
            send->onClick();
        }
        dialog->exitModalState (0);
        const auto saved = guerrero::saveComposition (score);
        auto loaded = guerrero::loadComposition (saved.text);
        panel->setComposition (&loaded.composition);
        const bool ok = heard == 0.15 && saved.success && loaded.success
            && loaded.composition.events.size() == 1 && loaded.composition.events.front().dynamics == heard
            && panel->replayPassageForTest (0) && panel->previewEvents()
            && panel->previewEvents()->size() == 1 && panel->previewEvents()->front().dynamics == heard;
        if (! ok)
            std::cout << "FAIL filtered spectral dynamics in audition, transfer or replay " << heard
                      << " " << panel->statusTextForTest() << '\n';
        return ok;
    }

    static bool checkBezierSequence()
    {
        auto source = std::make_unique<upic::GuerreroDocument>();
        guerrero::Composition score;
        guerrero::MusicalEvent note;
        note.id = 1;
        note.voiceId = 1;
        note.pitch = guerrero::QuarterTonePitch {42};
        note.chord = {{64}};
        note.duration = {1, 1};
        score.events.push_back (note);
        note.id = 2;
        note.startTime = {1, 1};
        note.chord.clear();
        note.pitch = guerrero::QuarterTonePitch {89};
        score.secondLayer.push_back (note);
        source->setComposition (score);
        const auto before = source->identity();
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setDocument (source.get());
        lab->selectGenerator ("bezier-contour");
        auto& panel = lab->generatorPanelForTest();
        auto* capture = findLabButton (panel, "From score");
        auto* copy = findLabButton (panel, "Copy for paste");
        bool ok = capture && copy && panel.setParameterNumber ("steps", 2)
            && lab->selectEventInScoreForTest (true, 0)
            && lab->selectEventInScoreForTest (false, 0, true);
        if (ok)
            capture->onClick();
        const auto* notes = panel.previewEvents();
        ok = ok && notes && notes->size() == 5 && source->identity() == before
            && notes->front().pitch == guerrero::QuarterTonePitch {42}
            && notes->at (2).pitch == guerrero::QuarterTonePitch {64}
            && notes->back().pitch == guerrero::QuarterTonePitch {89};
        const auto hash = panel.previewHashForTest();
        juce::TemporaryFile settings (".json");
        ok = ok && panel.saveGeneratorSettingsForTest (settings.getFile());
        if (ok)
        {
            copy->onClick();
            ok = lab->pasteScoreAtSlotForTest (5, 33) && source->composition().events.size() == 6;
            lab->undoDocument();
            ok = ok && source->identity() == before
                && panel.loadGeneratorSettingsForTest (settings.getFile()) && panel.previewHashForTest() == hash;
        }
        if (ok)
        {
            panel.sendToDocumentForTest();
            const auto saved = guerrero::saveComposition (source->composition());
            auto loaded = guerrero::loadComposition (saved.text);
            auto replay = std::make_unique<GeneratorLabPanel>();
            replay->setComposition (&loaded.composition);
            ok = saved.success && loaded.success && loaded.composition.events.size() == 6
                && replay->replayPassageForTest (0) && replay->previewHashForTest() == hash;
        }
        if (! ok)
            std::cout << "FAIL Bezier capture, interpolation, paste or recipe replay " << panel.statusTextForTest() << '\n';
        return ok;
    }

    static bool checkPolygonScore (CompositionLabComponent& lab)
    {
        auto document = std::make_unique<upic::GuerreroDocument>();
        document->setComposition (guerrero::Composition {});
        lab.setDocument (document.get());
        lab.selectGenerator ("chaos-game");
        auto& panel = lab.generatorPanelForTest();
        const auto before = document->identity();
        const bool prepared = panel.setParameterChoice ("mode", "polygon-score")
            && panel.setParameterNumber ("iterations", 128)
            && panel.setParameterNumber ("startBeat", 2)
            && panel.setParameterNumber ("durationBeats", 4)
            && panel.setParameterNumber ("voice", 6)
            && panel.setParameterNumber ("material", 14)
            && panel.setParameterNumber ("chaosCloudScale", 1)
            && panel.setParameterNumber ("chaosDivX", 1)
            && panel.setParameterChoice ("chaosDeltaMode", "global")
            && panel.setParameterNumber ("chaosDelta", 0)
            && panel.setParameterBoolean ("chaosIterationX", true)
            && panel.setParameterBoolean ("chaosCloudVertexVoices", true)
            && panel.setParameterBoolean ("chaosCloudVertexColours", true);
        const auto hash = panel.previewHashForTest();
        if (prepared)
            panel.sendToDocumentForTest();
        const auto saved = guerrero::saveComposition (document->composition());
        auto loaded = guerrero::loadComposition (saved.text);
        auto replay = std::make_unique<GeneratorLabPanel>();
        replay->setComposition (&loaded.composition);
        const auto& events = loaded.composition.events;
        bool ok = prepared && saved.success && loaded.success && events.size() == 128
            && loaded.composition.generatorPassages.size() == 1
            && replay->replayPassageForTest (0) && replay->previewHashForTest() == hash;
        for (int i = 0; ok && i < 128; ++i)
        {
            const auto& event = events[(size_t) i];
            ok = event.startTime == guerrero::RationalBeatTime (64 + i, 32)
                && event.voiceId >= 6 && event.voiceId <= 8 && event.materialId == event.voiceId + 8;
        }
        lab.undoDocument();
        ok = ok && document->identity() == before && document->composition().events.empty();
        if (! ok)
            std::cout << "FAIL Polygon score send, routing, replay or undo " << panel.statusTextForTest() << '\n';
        lab.setDocument (nullptr);
        return ok;
    }

    static bool checkIfsScore (CompositionLabComponent& lab)
    {
        auto& panel = lab.generatorPanelForTest();
        auto source = std::make_unique<upic::GuerreroDocument>();
        auto fixture = std::make_unique<guerrero::Composition>();
        guerrero::MusicalEvent chord;
        chord.id = 1;
        chord.voiceId = 3;
        chord.materialId = 7;
        chord.startTime = {3, 1};
        chord.duration = {1, 1};
        chord.pitch = guerrero::QuarterTonePitch {60};
        chord.chord = {{64}};
        chord.dynamics = 0.4;
        chord.flavour = 23;
        auto grace = chord;
        grace.id = 2;
        grace.voiceId = 4;
        grace.startTime = {5, 1};
        grace.duration = {0, 1};
        grace.pitch = guerrero::QuarterTonePitch {68};
        grace.chord.clear();
        grace.notationFlags = guerrero::MusicalEvent::kFlagGraceNote;
        fixture->events = {chord};
        fixture->secondLayer = {grace};
        source->setComposition (*fixture);
        lab.setDocument (source.get());
        lab.selectGenerator ("chaos-game");
        auto* capture = findLabButton (panel, "From score");
        auto* copy = findLabButton (panel, "Copy for paste");
        bool scoreOk = capture != nullptr && copy != nullptr
            && lab.selectEventInScoreForTest (false, 0)
            && lab.selectEventInScoreForTest (true, 0, true)
            && panel.setParameterList ("ifsMaps", {"0.5,0,0,1,0,0", "1.5,0.125,0,1,-7.5,2"})
            && panel.setParameterBoolean ("ifsSeparateVoices", true)
            && panel.setParameterBoolean ("ifsColourCopies", true)
            && panel.setParameterNumber ("material", 10);
        if (scoreOk)
            capture->onClick();
        const auto* projected = panel.previewEvents();
        using guerrero::RationalBeatTime;
        using guerrero::QuarterTonePitch;
        scoreOk = scoreOk && projected != nullptr && projected->size() == 5
            && (*projected)[0].chord == chord.chord && (*projected)[0].voiceId == 1
            && (*projected)[0].duration == RationalBeatTime (1, 2)
            && (*projected)[0].materialId == 10 && (*projected)[0].flavour == chord.flavour
            && (*projected)[0].dynamics == chord.dynamics
            && (*projected)[1].voiceId == 3 && (*projected)[1].materialId == 11
            && (*projected)[1].pitch == QuarterTonePitch {62} && (*projected)[1].chord.empty()
            && (*projected)[2].pitch == QuarterTonePitch {66} && (*projected)[2].chord.empty()
            && (*projected)[2].startTime == RationalBeatTime (1, 2)
            && (*projected)[2].duration == RationalBeatTime (3, 2)
            && projected->back().voiceId == 4 && projected->back().isGraceNote();
        const auto selectionHash = panel.previewHashForTest();
        juce::TemporaryFile ifsRecipe (".json");
        scoreOk = scoreOk && panel.saveGeneratorSettingsForTest (ifsRecipe.getFile())
            && panel.setParameterList ("ifsMaps", {"1,0,1,0,1,5,0,0.01,0,0,0,0"});
        const auto* spatial = panel.previewEvents();
        bool spatialOk = scoreOk && spatial && spatial->size() == 3
            && spatial->front().startTime == RationalBeatTime (2, 5)
            && spatial->front().pitch == QuarterTonePitch {62} && spatial->front().chord.empty()
            && std::abs (spatial->front().dynamics - 0.60) < 1e-10
            && spatial->at (1).pitch == QuarterTonePitch {66}
            && std::abs (spatial->at (1).dynamics - 0.64) < 1e-10
            && spatial->back().isGraceNote() && spatial->back().pitch == QuarterTonePitch {70};
        const auto spatialHash = panel.previewHashForTest();
        juce::TemporaryFile spatialRecipe (".json");
        spatialOk = spatialOk && panel.saveGeneratorSettingsForTest (spatialRecipe.getFile())
            && panel.setParameterNumber ("ifsScoreDepth", 2)
            && panel.previewEvents() && panel.previewEvents()->size() == 3
            && panel.previewEvents()->front().startTime == RationalBeatTime (1, 1)
            && panel.previewEvents()->front().pitch == QuarterTonePitch {65}
            && panel.loadGeneratorSettingsForTest (spatialRecipe.getFile())
            && panel.previewHashForTest() == spatialHash;
        if (! spatialOk)
            std::cout << "FAIL 3D IFS score timing, pitch, dynamics or replay " << panel.statusTextForTest() << '\n';
        scoreOk = spatialOk && panel.loadGeneratorSettingsForTest (ifsRecipe.getFile())
            && panel.setParameterNumber ("ifsScoreDepth", 2)
            && panel.previewEvents() != nullptr && panel.previewEvents()->size() == 11
            && panel.setParameterNumber ("ifsScoreDepth", 8)
            && panel.statusTextForTest().contains ("available destination voices")
            && panel.loadGeneratorSettingsForTest (ifsRecipe.getFile())
            && panel.previewHashForTest() == selectionHash;
        const bool dragOk = scoreOk && checkIfsMapDrag (panel, false)
            && panel.loadGeneratorSettingsForTest (ifsRecipe.getFile())
            && checkIfsMapDrag (panel, true)
            && panel.loadGeneratorSettingsForTest (ifsRecipe.getFile())
            && panel.previewHashForTest() == selectionHash;
        if (! dragOk)
            std::cout << "FAIL IFS graphical map append, replace or reload\n";
        scoreOk = scoreOk && dragOk;
        if (scoreOk)
        {
            copy->onClick();
            scoreOk = lab.pasteScoreAtSlotForTest (5, 33) && source->composition().events.size() == 6
                && std::any_of (source->composition().events.begin(), source->composition().events.end(),
                                [] (const auto& event) { return event.voiceId == 5 && event.startTime == RationalBeatTime (8, 1); });
        }
        lab.setDocument (nullptr);
        return scoreOk;
    }

    bool requireCheckFixture (const juce::StringArray& args, int flagIndex)
    {
        if (flagIndex + 1 < args.size() && args[flagIndex + 1].isNotEmpty()
            && ! args[flagIndex + 1].startsWith ("--"))
            return true;

        std::cerr << "Usage: CompositionLab " << args[flagIndex] << " <fixture.json>\n";
        setApplicationReturnValue (2);
        quit();
        return false;
    }

    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (CompositionLabApplication)
