#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

#include <cmath>
#include <memory>

#if GUERRERO_INTEGRATION
#include "../GuerreroUpicAdapter.h"
#include "../GuerreroDialog.h"
#include "../GuerreroDocument.h"
#include "../GuerreroProvenanceIO.h"
#include "../GuerreroSchedule.h"
#include "../GuerreroEventRenderer.h"
#include "../GuerreroProjection.h"
#include "guerrero/core/Curves.h"
#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/GenerationProvenance.h"
#include "guerrero/upic/GuerreroUpicPlan.h"
#include "guerrero/upic/CompositionMusicXml.h"
#include "guerrero/upic/MidiExport.h"
#if UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#include "RecentDocuments.h"
#include "../ApplicationPaths.h"
#endif
#endif

//==============================================================================
// Guerrero engine -> UPICuitous arc, end to end inside the host.
//
// This is the check that matters for the integration: it does not merely call
// the conversion in isolation, it inserts the result into a real MainComponent,
// inspects the serialized piece, and exercises undo, redo and reload - in
// memory and through a real file on disk.
void upic::runGuerreroChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    // --- 1. the engine produces a plan -----------------------------------
    guerrero::Composition comp;
    comp.name = "selftest";
    comp.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

    guerrero::BrownianSettings lower;
    lower.roughness = 0.35;
    lower.depth = 7;
    lower.frequencyRange[0] = 110.0;
    lower.frequencyRange[1] = 880.0;
    lower.timeRange[0] = 0.0;
    lower.timeRange[1] = 8.0;

    guerrero::BrownianSettings upper = lower;
    upper.frequencyRange[0] = 880.0;
    upper.frequencyRange[1] = 1760.0;

    guerrero::Curve lowerEnv = guerrero::generateBrownianEnvelope (lower, 42u);
    guerrero::Curve upperEnv = guerrero::generateBrownianEnvelope (upper, 43u);

    guerrero::BrownianSettings seedSettings;
    seedSettings.roughness = 0.55;
    seedSettings.depth = 7;

    guerrero::SeedCurve seed = guerrero::generateConfinementSeed (
        lowerEnv, &upperEnv, seedSettings, 44u);

    comp.envelopes.push_back (lowerEnv);
    comp.envelopes.push_back (upperEnv);
    comp.seeds.push_back (seed);

    t.check (comp.validate(), "Guerrero: the generated piece validates");

    guerrero::upicadapter::ConversionOptions opts;
    opts.maxPoints = (uint32_t) upic::limits::kMaxPointsPerArc;
    opts.pointsPolicy = guerrero::upicadapter::PointsPolicy::Downsample;
    opts.frequencyPolicy = guerrero::upicadapter::RangePolicy::Clamp;
    opts.fallbackBpm = 120.0;

    const auto planned = guerrero::upicadapter::planArcFromCurve (seed, comp, opts);
    t.check (planned.success, "Guerrero: seed converts to an arc plan",
             planned.success ? juce::String ((int) planned.arc.points.size()) + " points"
                             : juce::String (planned.message));

    if (! planned.success)
        return;

    // Four beats at 120 bpm is 2 s; the seed spans 8 beats, so 4 s.
    t.check (std::abs (planned.arc.points.front().t - 0.0) < 1e-9
             && std::abs (planned.arc.points.back().t - 4.0) < 1e-6,
             "Guerrero: beats convert to score seconds (8 beats at 120 bpm = 4 s)",
             juce::String (planned.arc.points.back().t, 3) + " s");

    bool freqOk = true;
    for (const auto& p : planned.arc.points)
        if (p.freq < upic::kMinFreq || p.freq > upic::kMaxFreq) freqOk = false;
    t.check (freqOk, "Guerrero: every planned frequency is inside the host range");

    // --- 2. convert, attach provenance, insert ---------------------------
    upic::GuerreroImportArc importArc = upic::guerrero_bridge::toImportArc (planned.arc);

    // The complete recipe, exactly as runGuerreroGenerator() builds it.
    upic::GuerreroProvenance prov;
    prov.version         = 1;
    prov.compositionSeed = comp.seed;
    prov.sourceSeedId    = seed.id;
    prov.sourceCurveId   = seed.id;
    prov.randomSeed      = 44u;

    prov.recipe.generatorVersion = 1;
    prov.recipe.generator        = 0;
    prov.recipe.lower.roughness  = lower.roughness;
    prov.recipe.lower.depth      = (int) lower.depth;
    prov.recipe.lower.freqLo     = lower.frequencyRange[0];
    prov.recipe.lower.freqHi     = lower.frequencyRange[1];
    prov.recipe.lower.timeStart  = lower.timeRange[0];
    prov.recipe.lower.timeEnd    = lower.timeRange[1];
    prov.recipe.upper.roughness  = upper.roughness;
    prov.recipe.upper.depth      = (int) upper.depth;
    prov.recipe.upper.freqLo     = upper.frequencyRange[0];
    prov.recipe.upper.freqHi     = upper.frequencyRange[1];
    prov.recipe.upper.timeStart  = upper.timeRange[0];
    prov.recipe.upper.timeEnd    = upper.timeRange[1];
    prov.recipe.seed.roughness   = seedSettings.roughness;
    prov.recipe.seed.depth       = (int) seedSettings.depth;
    prov.recipe.lowerSeed        = 42u;
    prov.recipe.upperSeed        = 43u;
    prov.recipe.seedSeed         = 44u;
    prov.recipe.bpm              = 120.0;
    prov.recipe.frequencyPolicy  = upic::GuerreroOutOfRange::Compress;
    prov.recipe.pointsPolicy     = upic::GuerreroPointPolicy::Downsample;
    prov.recipe.maxPoints        = (int) opts.maxPoints;
    prov.lossy                   = planned.lossy;
    prov.omittedPoints           = planned.omittedPoints;
    prov.revision                = 1;
    prov.recipeValid             = true;
    prov.geometryEdited          = false;

    importArc.hasProvenance = true;
    importArc.provenance    = prov;

    // The shell is far too large for the stack (a suite holds dozens),
    // so every Guerrero fixture is heap-owned and driven through a
    // reference; the call sites below stay unchanged.
    auto mcOwner = std::make_unique<MainComponent>();
    auto& mc = *mcOwner;
    mc.setSize (1280, 800);

    const int before = SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc));
    std::vector<int> ids;
    const int added = mc.insertGuerreroArcs ({ importArc }, "Guerrero selftest", &ids);

    t.check (added == 1 && SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc)) == before + 1,
             "Guerrero: insertion adds exactly one arc",
             juce::String (added) + " added, " + juce::String (SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc))) + " arcs");
    t.check (ids.size() == 1, "Guerrero: insertion reports the host-assigned id",
             ids.empty() ? juce::String ("none") : juce::String (ids.front()));

    const int insertedId = ids.empty() ? -1 : ids.front();

    // --- helper: find the inserted arc's provenance in a serialized piece --
    auto readProvenance = [insertedId](const juce::var& piece,
                                       int& pointCountOut,
                                       double& lastTOut,
                                       upic::GuerreroProvenance& provOut,
                                       bool& hasMetaOut)
    {
        hasMetaOut = false;
        if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    for (int i = 0; i < arcs->size(); ++i)
                    {
                        const auto arc = arcs->getReference (i);
                        if ((int) arc.getProperty ("id", -1) != insertedId) continue;

                        if (auto* pts = arc.getProperty ("points", juce::var()).getArray())
                        {
                            pointCountOut = pts->size();
                            if (pointCountOut > 0)
                                lastTOut = (double) pts->getReference (pointCountOut - 1)
                                               .getProperty ("t", 0.0);
                        }
                        const auto meta = arc.getProperty ("guerrero", juce::var());
                        if (meta.isObject())
                        {
                            hasMetaOut = true;
                            provOut = upic::guerreroio::fromVar (meta);
                        }
                        break;
                    }
    };

    // --- 3. the points survive serialization ------------------------------
    {
        const auto piece = mc.pieceToVar();
        int arcCount = -1;
        int pointCount = -1;
        double lastT = -1.0;
        bool hasMeta = false;
        upic::GuerreroProvenance readBack;

        readProvenance (piece, pointCount, lastT, readBack, hasMeta);

        if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    arcCount = arcs->size();

        t.check (arcCount == before + 1,
                 "Guerrero: the serialized piece holds the inserted arc",
                 juce::String (arcCount) + " arcs");
        t.check (pointCount == (int) planned.arc.points.size(),
                 "Guerrero: all converted points are serialized",
                 juce::String (pointCount) + " of "
                   + juce::String ((int) planned.arc.points.size()));
        t.check (std::abs (lastT - planned.arc.points.back().t) < 1e-6,
                 "Guerrero: the final point's time survives serialization",
                 juce::String (lastT, 3) + " s");

        t.check (hasMeta, "Guerrero: the inserted arc carries provenance");

        // Compare EVERY field, including high-bit ids. The demo seed id has the
        // high bit set (10186951107398961394), so a signed round-trip would
        // show up here.
        const bool idsMatch = readBack.sourceSeedId == seed.id
                              && readBack.sourceCurveId == seed.id
                              && readBack.compositionSeed == comp.seed
                              && readBack.randomSeed == prov.randomSeed;
        t.check (idsMatch, "Guerrero: provenance records all 64-bit ids exactly",
                 upic::guerreroio::u64ToString (readBack.sourceSeedId)
                   + " / expected "
                   + upic::guerreroio::u64ToString (seed.id));

        const auto& r = readBack.recipe;
        const bool recipeMatches =
               r.generatorVersion == prov.recipe.generatorVersion
            && r.generator == prov.recipe.generator
            && std::abs (r.lower.roughness - prov.recipe.lower.roughness) < 1e-12
            && r.lower.depth == prov.recipe.lower.depth
            && std::abs (r.lower.freqLo - prov.recipe.lower.freqLo) < 1e-9
            && std::abs (r.lower.freqHi - prov.recipe.lower.freqHi) < 1e-9
            && std::abs (r.lower.timeEnd - prov.recipe.lower.timeEnd) < 1e-9
            && std::abs (r.upper.roughness - prov.recipe.upper.roughness) < 1e-12
            && r.upper.depth == prov.recipe.upper.depth
            && std::abs (r.upper.freqLo - prov.recipe.upper.freqLo) < 1e-9
            && std::abs (r.upper.freqHi - prov.recipe.upper.freqHi) < 1e-9
            && std::abs (r.seed.roughness - prov.recipe.seed.roughness) < 1e-12
            && r.seed.depth == prov.recipe.seed.depth
            && r.lowerSeed == prov.recipe.lowerSeed
            && r.upperSeed == prov.recipe.upperSeed
            && r.seedSeed == prov.recipe.seedSeed
            && std::abs (r.bpm - prov.recipe.bpm) < 1e-9
            && r.frequencyPolicy == prov.recipe.frequencyPolicy
            && r.pointsPolicy == prov.recipe.pointsPolicy
            && r.maxPoints == prov.recipe.maxPoints;
        t.check (recipeMatches, "Guerrero: the whole generation recipe round-trips");

        t.check (readBack.revision == 1 && ! readBack.geometryEdited,
                 "Guerrero: a freshly generated arc has unedited geometry");

        // A hand-drawn arc must NOT gain a provenance object.
        bool handDrawnClean = true;
        if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    for (int i = 0; i < arcs->size(); ++i)
                    {
                        const auto arc = arcs->getReference (i);
                        if ((int) arc.getProperty ("id", -1) == insertedId) continue;
                        if (arc.hasProperty ("guerrero")) handDrawnClean = false;
                    }
        t.check (handDrawnClean, "Guerrero: hand-drawn arcs gain no provenance field");
    }

    // --- 4. undo / redo ---------------------------------------------------
    mc.undo();
    t.check (SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc)) == before,
             "Guerrero: undo removes the inserted arc",
             juce::String (SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc))) + " arcs");

    mc.redo();
    t.check (SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc)) == before + 1,
             "Guerrero: redo restores the inserted arc",
             juce::String (SelfTestAccess::pageArcCount (mc, SelfTestAccess::currentPage (mc))) + " arcs");

    // --- 4b. editing the geometry marks it; undo restores it -------------
    // This is the regeneration-safety contract: a generated arc the user has
    // touched must be distinguishable from one still as generated.
    //
    // A dedicated component is used so the transform cannot depend on whatever
    // selection the earlier undo/redo sequence happened to leave behind: the
    // insertion selects the new arc, so the transform targets exactly it.
    {
        auto mceOwner = std::make_unique<MainComponent>();
        auto& mce = *mceOwner;
        mce.setSize (1280, 800);

        std::vector<int> eids;
        mce.insertGuerreroArcs ({ importArc }, "edit test", &eids);
        const int eid = eids.empty() ? -1 : eids.front();

        t.check (! HostTestAccess::guerreroArcGeometryEdited (mce, eid),
                 "Guerrero: the generated geometry is unedited after insertion");

        // 105 = invert pitch. The transform codes are 101-108, not 0-3, and an
        // unknown code returns without touching anything.
        HostTestAccess::transformPage (mce, 105);

        t.check (HostTestAccess::guerreroArcGeometryEdited (mce, eid),
                 "Guerrero: editing the geometry marks it edited");

        mce.undo();
        t.check (! HostTestAccess::guerreroArcGeometryEdited (mce, eid),
                 "Guerrero: undoing the edit restores the unedited state");

        mce.redo();
        t.check (HostTestAccess::guerreroArcGeometryEdited (mce, eid),
                 "Guerrero: redoing the edit marks it edited again");
    }
    // --- 5. save and reload (in memory) ----------------------------------
    {
        const auto saved = mc.pieceToVar();



        auto reloadedOwner = std::make_unique<MainComponent>();
        auto& reloaded = *reloadedOwner;
        reloaded.setSize (1280, 800);
        reloaded.loadFromVar (saved);

        t.check (SelfTestAccess::pageArcCount (reloaded, SelfTestAccess::currentPage (reloaded)) == before + 1,
                 "Guerrero: the arc survives save and reload",
                 juce::String (SelfTestAccess::pageArcCount (reloaded, SelfTestAccess::currentPage (reloaded))) + " arcs");

        int pc = -1; double lt = -1.0; bool hm = false;
        upic::GuerreroProvenance rb;
        readProvenance (reloaded.pieceToVar(), pc, lt, rb, hm);
        t.check (hm && rb.sourceSeedId == seed.id,
                 "Guerrero: provenance survives save and reload");
    }

    // --- 6. a physical file round-trip ------------------------------------
    // A unique name: parallel test runs must not collide on a fixed path.
    {
        const auto savedVar = mc.pieceToVar();
        const auto jsonText = juce::JSON::toString (savedVar, false);

        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("upic_guerrero_roundtrip_"
                                       + juce::String (juce::Random::getSystemRandom().nextInt (1000000))
                                       + ".json");
        const bool wrote = file.replaceWithText (jsonText);
        t.check (wrote && file.existsAsFile() && file.getSize() > 0,
                 "Guerrero: the piece is written to a real file",
                 juce::String (file.getSize()) + " bytes");

        if (wrote)
        {
            const auto text = file.loadFileAsString();
            juce::var parsed;
            const auto parseResult = juce::JSON::parse (text, parsed);
            t.check (parseResult.wasOk(), "Guerrero: the written piece parses back",
                     parseResult.getErrorMessage());



            auto fromDiskOwner = std::make_unique<MainComponent>();
            auto& fromDisk = *fromDiskOwner;
            fromDisk.setSize (1280, 800);
            fromDisk.loadFromVar (parsed);
            t.check (SelfTestAccess::pageArcCount (fromDisk, SelfTestAccess::currentPage (fromDisk)) == before + 1,
                     "Guerrero: the arc loads from a real file",
                     juce::String (SelfTestAccess::pageArcCount (fromDisk, SelfTestAccess::currentPage (fromDisk))) + " arcs");

            // The disk round-trip must preserve the provenance too, including
            // the high-bit ids and the whole recipe.
            int pc = -1; double lt = -1.0; bool hm = false;
            upic::GuerreroProvenance rb;
            readProvenance (fromDisk.pieceToVar(), pc, lt, rb, hm);

            const bool diskMatch =
                   hm
                && rb.sourceSeedId == seed.id
                && rb.sourceCurveId == seed.id
                && rb.compositionSeed == comp.seed
                && rb.randomSeed == prov.randomSeed
                && rb.recipe.lowerSeed == prov.recipe.lowerSeed
                && rb.recipe.upperSeed == prov.recipe.upperSeed
                && rb.recipe.seedSeed == prov.recipe.seedSeed
                && rb.recipe.generatorVersion == prov.recipe.generatorVersion
                && rb.recipe.maxPoints == prov.recipe.maxPoints
                && std::abs (rb.recipe.seed.roughness - prov.recipe.seed.roughness) < 1e-12
                && rb.revision == prov.revision
                // The arc was edited in section 4b, so the on-disk copy must
                // agree with the CURRENT state, not with the unedited record.
                && rb.geometryEdited == HostTestAccess::guerreroArcGeometryEdited (mc, insertedId);

            t.check (diskMatch, "Guerrero: provenance survives a real file round-trip",
                     hm ? upic::guerreroio::u64ToString (rb.sourceSeedId)
                        : juce::String ("no metadata"));
        }

        file.deleteFile();
    }
    // --- 7. record integrity ---------------------------------------------
    {
        uint64_t v = 0;

        t.check (! upic::guerreroio::tryParseU64 ("123abc45", v),
                 "Guerrero: a malformed id string is rejected, not silently truncated");
        t.check (! upic::guerreroio::tryParseU64 ("-1", v),
                 "Guerrero: a negative id is rejected");
        t.check (! upic::guerreroio::tryParseU64 ("18446744073709551616", v),
                 "Guerrero: an overflowing id is rejected before it can wrap");
        t.check (! upic::guerreroio::tryParseU64 ("", v),
                 "Guerrero: an empty id is rejected");
        const bool maxOk = upic::guerreroio::tryParseU64 ("18446744073709551615", v)
                           && v == std::numeric_limits<uint64_t>::max();
        t.check (maxOk, "Guerrero: the largest 64-bit id parses exactly",
                 juce::String (maxOk ? "18446744073709551615" : "FAILED"));

        // A pre-recipe record: no recipe object at all. It must load as legacy,
        // NOT as a recipe filled in from defaults.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("sourceSeedId", upic::guerreroio::u64ToString (12345));
            const auto legacy = upic::guerreroio::fromVar (juce::var (o));

            t.check (! legacy.recipeValid && ! legacy.malformed
                     && legacy.sourceSeedId == 12345,
                     "Guerrero: a pre-recipe record loads as legacy, not as a fabricated recipe");
        }

        // A present but unusable field must be flagged, not defaulted to zero.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("sourceSeedId", "not-an-id");
            const auto bad = upic::guerreroio::fromVar (juce::var (o));

            t.check (bad.malformed,
                     "Guerrero: a present but invalid id marks the record malformed");
        }
    }

    // --- 8. two arcs in one batch keep independent provenance ------------
    {
        auto mc2Owner = std::make_unique<MainComponent>();
        auto& mc2 = *mc2Owner;
        mc2.setSize (1280, 800);

        upic::GuerreroImportArc a1 = importArc;
        upic::GuerreroImportArc a2 = importArc;
        a2.provenance.sourceSeedId = seed.id + 1u;
        a2.provenance.recipe.seedSeed = 99u;

        std::vector<int> ids2;
        const int added2 = mc2.insertGuerreroArcs ({ a1, a2 }, "two arcs", &ids2);

        bool distinct = false;
        if (added2 == 2 && ids2.size() == 2)
        {
            const auto piece = mc2.pieceToVar();
            uint64_t seedA = 0, seedB = 0;
            if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            const auto arc = arcs->getReference (i);
                            const int id = (int) arc.getProperty ("id", -1);
                            const auto meta = upic::guerreroio::fromVar (
                                                arc.getProperty ("guerrero", juce::var()));
                            if (id == ids2[0]) seedA = meta.sourceSeedId;
                            if (id == ids2[1]) seedB = meta.sourceSeedId;
                        }
            distinct = (seedA != seedB);
        }

        t.check (distinct,
                 "Guerrero: two arcs in one batch carry independent provenance");
    }
    // --- 9. regeneration from the saved recipe ---------------------------
    // This is what makes the recipe meaningful: it must rebuild the same arc,
    // not merely describe it.
    {
        guerrero::upicadapter::PlannedArc regenerated;
        const bool ok = upic::guerrero_bridge::regenerateFromRecipe (prov.recipe, regenerated);

        t.check (ok, "Guerrero: the saved recipe regenerates an arc");

        if (ok)
        {
            bool same = regenerated.points.size() == planned.arc.points.size();

            if (same)
                for (size_t i = 0; i < planned.arc.points.size(); ++i)
                {
                    const auto& a = regenerated.points[i];
                    const auto& b = planned.arc.points[i];
                    if (std::abs (a.t - b.t) > 1e-12
                        || std::abs (a.freq - b.freq) > 1e-9
                        || std::abs ((double) a.i - (double) b.i) > 1e-9)
                    {
                        same = false;
                        break;
                    }
                }

            t.check (same, "Guerrero: regeneration reproduces every point of the original arc",
                     juce::String ((int) regenerated.points.size()) + " points");
        }

        // An unknown recipe version must be refused rather than guessed.
        guerrero::upicadapter::PlannedArc ignored;
        upic::GuerreroRecipe unknown;
        unknown.generatorVersion = 99;
        t.check (! upic::guerrero_bridge::regenerateFromRecipe (unknown, ignored),
                 "Guerrero: an unknown recipe version is refused, not guessed");
    }
    // --- 10. the host Regenerate command --------------------------------
    {
        auto mcrOwner = std::make_unique<MainComponent>();
        auto& mcr = *mcrOwner;
        mcr.setSize (1280, 800);

        std::vector<int> rid;
        mcr.insertGuerreroArcs ({ importArc }, "regen", &rid);
        const int id0 = rid.empty() ? -1 : rid.front();

        t.check (mcr.regenerateGuerreroArc (id0),
                 "Guerrero: an unedited arc regenerates in place");

        // Save to a real file, reload into a fresh component, and regenerate
        // from the recipe that came back off disk. That is the path a user
        // actually takes: close the piece, open it, regenerate.
        {
            const auto jsonText = juce::JSON::toString (mcr.pieceToVar(), false);
            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("upic_guerrero_regen_"
                                           + juce::String (juce::Random::getSystemRandom().nextInt (1000000))
                                           + ".json");
            const bool wrote = file.replaceWithText (jsonText);

            if (wrote)
            {
                juce::var parsed;
                juce::JSON::parse (file.loadFileAsString(), parsed);



                auto fromDiskOwner = std::make_unique<MainComponent>();
                auto& fromDisk = *fromDiskOwner;
                fromDisk.setSize (1280, 800);
                fromDisk.loadFromVar (parsed);

                // Find the Guerrero arc id in the loaded piece.
                int loadedId = -1;
                if (auto* pages = parsed.getProperty ("pages", juce::var()).getArray())
                    if (! pages->isEmpty())
                        if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                            for (int i = 0; i < arcs->size(); ++i)
                            {
                                const auto a = arcs->getReference (i);
                                if (a.hasProperty ("guerrero"))
                                { loadedId = (int) a.getProperty ("id", -1); break; }
                            }

                t.check (loadedId > 0,
                         "Guerrero: the reloaded piece still identifies its Guerrero arc");

                if (loadedId > 0)
                    t.check (fromDisk.regenerateGuerreroArc (loadedId),
                             "Guerrero: an arc reloaded from disk regenerates from its stored recipe");
            }

            file.deleteFile();
        }

        // An edited arc must refuse: regenerating over an edit destroys work.
        HostTestAccess::transformPage (mcr, 105);
        t.check (! mcr.regenerateGuerreroArc (id0),
                 "Guerrero: an edited arc refuses regeneration");

        // And the refusal must be undone cleanly: undo the edit, then the arc
        // is unedited again and regenerates.
        mcr.undo();
        t.check (mcr.regenerateGuerreroArc (id0),
                 "Guerrero: undoing the edit makes the arc regenerable again");

        // A hand-drawn arc has no provenance and must refuse.
        t.check (! mcr.regenerateGuerreroArc (1),
                 "Guerrero: a hand-drawn arc refuses regeneration");
    }
    // --- 11. recipe strictness and legacy numeric safety -----------------
    {
        // A recipe missing a parameter regeneration needs must be REJECTED,
        // not filled in with a default.
        {
            auto recipe = upic::guerreroio::recipeToVar (prov.recipe);
            if (auto* o = recipe.getDynamicObject())
                o->removeProperty ("bpm");

            auto* wrapper = new juce::DynamicObject();
            wrapper->setProperty ("version", 1);
            wrapper->setProperty ("recipe", recipe);

            const auto damaged = upic::guerreroio::fromVar (juce::var (wrapper));
            t.check (! damaged.recipeValid && damaged.malformed,
                     "Guerrero: a recipe missing bpm is rejected as damaged, not defaulted");
        }

        // An out-of-range parameter is rejected rather than clamped.
        {
            auto recipe = upic::guerreroio::recipeToVar (prov.recipe);
            if (auto* o = recipe.getDynamicObject())
                o->setProperty ("maxPoints", 1);   // below the minimum of 2

            auto* wrapper = new juce::DynamicObject();
            wrapper->setProperty ("version", 1);
            wrapper->setProperty ("recipe", recipe);

            const auto bad = upic::guerreroio::fromVar (juce::var (wrapper));
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an out-of-range maxPoints is rejected, not clamped");
        }

        // A genuine pre-recipe record is legacy, NOT malformed.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("sourceSeedId", upic::guerreroio::u64ToString (7));
            const auto legacy = upic::guerreroio::fromVar (juce::var (o));
            t.check (! legacy.recipeValid && ! legacy.malformed,
                     "Guerrero: an absent recipe is legacy, not damage");
        }

        // Legacy numeric ids above 2^53 cannot be trusted: a double may already
        // hold a rounded version of a different seed.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            // 2^53 + 4 is above the safe-integer range, so a double cannot
            // represent a specific seed there: reject rather than migrate a
            // rounded value.
            o->setProperty ("sourceSeedId", 9007199254740996.0);
            const auto rounded = upic::guerreroio::fromVar (juce::var (o));
            t.check (rounded.malformed,
                     "Guerrero: a legacy double id above 2^53 is rejected");
        }

        // ...but a small exact numeric id still migrates.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("sourceSeedId", 12345.0);
            const auto small = upic::guerreroio::fromVar (juce::var (o));
            t.check (! small.malformed && small.sourceSeedId == 12345,
                     "Guerrero: a small exact legacy numeric id still migrates");
        }
    }

    // --- 12. hand-edited geometry is caught at load ------------------------
    // A file whose points were changed but whose provenance was left alone must
    // not be treated as unedited: regeneration would otherwise overwrite it.
    {
        const auto saved = mc.pieceToVar();

        // Find the Guerrero arc and nudge one point's frequency.
        juce::var tampered = juce::JSON::parse (juce::JSON::toString (saved, false));
        int tamperedId = -1;
        if (auto* pages = tampered.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    for (int i = 0; i < arcs->size(); ++i)
                    {
                        auto arc = arcs->getReference (i);
                        if (! arc.hasProperty ("guerrero")) continue;
                        tamperedId = (int) arc.getProperty ("id", -1);

                        // Remove the last point: an unambiguous geometry change
                        // that also alters the point count, so the check cannot
                        // be defeated by rounding.
                        if (auto* pts = arc.getProperty ("points", juce::var()).getArray())
                            if (pts->size() > 2)
                                pts->removeLast();
                        break;
                    }

        t.check (tamperedId > 0, "Guerrero: the tamper test found the Guerrero arc");

        // Confirm the tamper reached the JSON: the stored point count and the
        // array length must now disagree.
        int storedCount = -1;
        int actualCount = -1;
        if (auto* pages = tampered.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    for (int i = 0; i < arcs->size(); ++i)
                    {
                        const auto a = arcs->getReference (i);
                        if ((int) a.getProperty ("id", -1) != tamperedId) continue;
                        if (auto* g = a.getProperty ("guerrero", juce::var()).getDynamicObject())
                            storedCount = (int) g->getProperty ("pointCount");
                        if (auto* pts = a.getProperty ("points", juce::var()).getArray())
                            actualCount = pts->size();
                        break;
                    }

        t.check (storedCount > 0 && actualCount == storedCount - 1,
                 "Guerrero: the tamper removed exactly one point",
                 juce::String (actualCount) + " of " + juce::String (storedCount));



        auto fromTamperedOwner = std::make_unique<MainComponent>();
        auto& fromTampered = *fromTamperedOwner;
        fromTampered.setSize (1280, 800);
        fromTampered.loadFromVar (tampered);

        t.check (HostTestAccess::guerreroArcGeometryEdited (fromTampered, tamperedId),
                 "Guerrero: geometry changed outside an edit is flagged at load");

        t.check (! fromTampered.regenerateGuerreroArc (tamperedId),
                 "Guerrero: hand-edited geometry cannot be regenerated over");
    }

    // --- 13. the converted arc actually produces audio --------------------
    // Everything above proves the data reaches the model. This proves the
    // model makes sound: the Guerrero arc is rendered offline through the
    // normal UPIC synthesis path and the output is inspected.
    {
        const int sr = 48000;
        const double seconds = 2.0;

        upic::Page pg;
        pg.durationSec = 4.0;

        upic::Arc a;
        a.id = 1;
        a.waveformId = 1;
        a.envelopeId = 1;
        a.intensity = 1.0f;
        a.mode = 0;   // oscillator
        a.points.reserve (importArc.points.size());
        for (const auto& p : importArc.points)
        {
            upic::ArcPoint pt;
            pt.t = p.t; pt.freq = p.freq; pt.i = p.i;
            a.points.push_back (pt);
        }
        pg.arcs.push_back (std::move (a));

        juce::AudioBuffer<float> out (2, (int) (seconds * sr));
        out.clear();

        std::vector<upic::SampleSlot> noSlots;
        UpicEngine e;
        e.prepare ((double) sr, 8192);
        e.renderPageOffline (pg, upic::defaultWaveforms(), upic::defaultEnvelopes(),
                             noSlots, out, (double) sr, 0.8f);

        float peak = 0.0f;
        for (int i = 0; i < out.getNumSamples(); ++i)
            peak = juce::jmax (peak, std::abs (out.getSample (0, i)));

        t.check (peak > 1.0e-4f,
                 "Guerrero: the converted arc produces audio",
                 "peak=" + juce::String (peak, 5));

        // A truly silent page must stay silent, so the check above means
        // something rather than the renderer always emitting something.
        upic::Page empty;
        empty.durationSec = 4.0;
        juce::AudioBuffer<float> silent (2, (int) (seconds * sr));
        silent.clear();
        UpicEngine e2;
        e2.prepare ((double) sr, 8192);
        e2.renderPageOffline (empty, upic::defaultWaveforms(), upic::defaultEnvelopes(),
                              noSlots, silent, (double) sr, 0.8f);

        float silentPeak = 0.0f;
        for (int i = 0; i < silent.getNumSamples(); ++i)
            silentPeak = juce::jmax (silentPeak, std::abs (silent.getSample (0, i)));

        t.check (silentPeak < 1.0e-6f,
                 "Guerrero: an empty page stays silent (the audio check is meaningful)",
                 "peak=" + juce::String (silentPeak, 8));
    }
    // --- 14. bypasses and numeric coercion are refused --------------------
    {
        // A record whose fingerprint was DELETED must not become regenerable:
        // "no fingerprint" means unverifiable, not "skip the check".
        {
            auto pv = upic::guerreroio::toVar (prov);
            if (auto* o = pv.getDynamicObject()) o->removeProperty ("geometryHash");
            const auto stripped = upic::guerreroio::fromVar (pv);
            t.check (! stripped.hasFingerprint,
                     "Guerrero: a record with the fingerprint removed is not verifiable");
        }
        {
            auto pv = upic::guerreroio::toVar (prov);
            if (auto* o = pv.getDynamicObject()) o->removeProperty ("pointCount");
            const auto stripped = upic::guerreroio::fromVar (pv);
            t.check (! stripped.hasFingerprint,
                     "Guerrero: a record with the point count removed is not verifiable");
        }

        // "recipe": null is DAMAGE, not a legacy record. Note that this must be
        // var::null, not a void var: setting a void property is the same as
        // removing it, which is a genuine legacy record.
        {
            // Parse real JSON so the property is a genuine null, exactly as a
            // hand-edited file would produce. A void property would instead be
            // indistinguishable from an absent one (a legacy record).
            juce::var wrapper;
            juce::JSON::parse ("{\"version\":1,\"recipe\":null}", wrapper);
            const auto nul = upic::guerreroio::fromVar (wrapper);
            t.check (! nul.recipeValid && nul.malformed,
                     "Guerrero: a null recipe is damaged, not legacy");
        }

        // A damaged recipe must still be damaged after being saved and reloaded.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject()) ro->removeProperty ("bpm");
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);

            const auto damaged = upic::guerreroio::fromVar (pv);
            const auto afterSave = upic::guerreroio::fromVar (upic::guerreroio::toVar (damaged));
            t.check (damaged.malformed && afterSave.malformed,
                     "Guerrero: a damaged record stays damaged across save and reload");
        }

        // Fractional parameters are rejected rather than truncated.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("maxPoints", 1000.8);
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);

            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: a fractional maxPoints is rejected, not truncated");
        }
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            auto lowerBound = recipe.getProperty ("lower", juce::var());
            if (auto* lo = lowerBound.getDynamicObject()) lo->setProperty ("depth", 4.5);
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("lower", lowerBound);
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);

            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: a fractional envelope depth is rejected");
        }

        // 64-bit integers that would wrap into a plausible 32-bit value must be
        // rejected. Each of these has been chosen so the low 32 bits look valid.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject())
                ro->setProperty ("maxPoints", (juce::int64) 4294968296);   // wraps to 1000
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an int64 maxPoints that wraps to 1000 is rejected");
        }
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            auto lowerBound = recipe.getProperty ("lower", juce::var());
            if (auto* lo = lowerBound.getDynamicObject())
                lo->setProperty ("depth", (juce::int64) 4294967300);      // wraps to 4
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("lower", lowerBound);
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an int64 envelope depth that wraps to 4 is rejected");
        }
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject())
                ro->setProperty ("generatorVersion", (juce::int64) 4294967297);  // wraps to 1
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an int64 generatorVersion that wraps to 1 is rejected");
        }

        // A numeric field given as a STRING is rejected rather than reinterpreted.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("bpm", "120");
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: a string bpm is rejected, not coerced");
        }

        // A zero-width range is legal ONLY with the explicit expansion flag.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            auto lowerBound = recipe.getProperty ("lower", juce::var());
            if (auto* lo = lowerBound.getDynamicObject())
            {
                lo->setProperty ("freqLo", 440.0);
                lo->setProperty ("freqHi", 440.0);
                lo->setProperty ("expandDegenerate", false);
            }
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("lower", lowerBound);
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);

            const auto rejected = upic::guerreroio::fromVar (pv);
            t.check (! rejected.recipeValid,
                     "Guerrero: a zero-width range without expansion is rejected");

            if (auto* lo = lowerBound.getDynamicObject())
                lo->setProperty ("expandDegenerate", true);
            if (auto* ro = recipe.getDynamicObject()) ro->setProperty ("lower", lowerBound);
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto accepted = upic::guerreroio::fromVar (pv);
            t.check (accepted.recipeValid,
                     "Guerrero: a zero-width range with expansion is accepted");
        }

        // --- M1: the executable recipe contract is the final authority ------
        // A recipe that parses but cannot be run by the current generator is
        // damage, not a valid record.
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject())
                ro->setProperty ("generatorVersion", 2);   // future schema
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an unsupported generatorVersion is rejected");
        }
        {
            auto pv = upic::guerreroio::toVar (prov);
            auto recipe = pv.getProperty ("recipe", juce::var());
            if (auto* ro = recipe.getDynamicObject())
                ro->setProperty ("generator", 1);          // unknown generator
            if (auto* o = pv.getDynamicObject()) o->setProperty ("recipe", recipe);
            const auto bad = upic::guerreroio::fromVar (pv);
            t.check (! bad.recipeValid && bad.malformed,
                     "Guerrero: an unsupported generator id is rejected");
        }

        // 2^53 is excluded: 2^53+1 rounds DOWN to it, so it may stand for a
        // different seed.
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("version", 1);
            o->setProperty ("sourceSeedId", 9007199254740992.0);   // exactly 2^53
            const auto atLimit = upic::guerreroio::fromVar (juce::var (o));
            t.check (atLimit.malformed,
                     "Guerrero: a legacy double at exactly 2^53 is rejected as ambiguous");
        }
    }

    // --- 15. regenerate -> undo -> redo restores geometry and revision ----
    {
        auto mc3Owner = std::make_unique<MainComponent>();
        auto& mc3 = *mc3Owner;
        mc3.setSize (1280, 800);

        std::vector<int> ids3;
        mc3.insertGuerreroArcs ({ importArc }, "regen undo", &ids3);
        const int id3 = ids3.empty() ? -1 : ids3.front();

        auto revisionOf = [id3](const juce::var& piece)
        {
            if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            const auto a = arcs->getReference (i);
                            if ((int) a.getProperty ("id", -1) != id3) continue;
                            const auto g = a.getProperty ("guerrero", juce::var());
                            return g.isObject() ? (int) g.getProperty ("revision", 0) : -1;
                        }
            return -1;
        };

        const int revBefore = revisionOf (mc3.pieceToVar());

        t.check (mc3.regenerateGuerreroArc (id3), "Guerrero: regenerate succeeds for the undo test");
        const int revAfter = revisionOf (mc3.pieceToVar());
        t.check (revAfter == revBefore + 1,
                 "Guerrero: regeneration bumps the revision",
                 juce::String (revBefore) + " -> " + juce::String (revAfter));

        mc3.undo();
        t.check (revisionOf (mc3.pieceToVar()) == revBefore,
                 "Guerrero: undoing regeneration restores the previous revision");

        mc3.redo();
        t.check (revisionOf (mc3.pieceToVar()) == revAfter,
                 "Guerrero: redoing regeneration restores the new revision");
    }
    // --- 15b. the dialog's apply path: new arc, edit, undo, refusal --------
    // applyGuerreroRecipe() is what the parameter dialog calls. The unit under
    // test is the transaction, not the widgets: a recipe must create an arc,
    // an edited recipe must replace geometry and recipe in ONE undo step, and
    // an arc with user-edited geometry must be refused.
    {
        auto mcROwner = std::make_unique<MainComponent>();
        auto& mcR = *mcROwner;
        mcR.setSize (1280, 800);

        auto makeRecipe = [] (uint64_t rootSeed, int maxPoints)
        {
            upic::GuerreroRecipe r;
            r.lower.roughness = 0.35;
            r.lower.depth     = 7;
            r.lower.freqLo    = 110.0;
            r.lower.freqHi    = 880.0;
            r.lower.timeStart = 0.0;
            r.lower.timeEnd   = 16.0;
            r.upper = r.lower;
            r.upper.freqLo = 880.0;
            r.upper.freqHi = 1760.0;
            r.seed.roughness = 0.55;
            r.seed.depth     = 7;
            r.lowerSeed = rootSeed;
            r.upperSeed = rootSeed + 1u;
            r.seedSeed  = rootSeed + 2u;
            r.bpm = 120.0;
            r.frequencyPolicy = upic::GuerreroOutOfRange::Compress;
            r.pointsPolicy    = upic::GuerreroPointPolicy::Downsample;
            r.maxPoints = maxPoints;
            return r;
        };

        auto firstGuerreroArc = [] (const juce::var& piece, upic::GuerreroProvenance& out) -> int
        {
            if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            const auto a = arcs->getReference (i);
                            const auto g = a.getProperty ("guerrero", juce::var());
                            if (! g.isObject()) continue;
                            out = upic::guerreroio::fromVar (g);
                            return (int) a.getProperty ("id", -1);
                        }
            return -1;
        };

        const upic::GuerreroRecipe recA = makeRecipe (424242u, 1000);
        juce::String err;

        t.check (mcR.applyGuerreroRecipe (0, recA, err),
                 "Guerrero: an accepted recipe creates an arc", err);

        upic::GuerreroProvenance provA;
        const int rid = firstGuerreroArc (mcR.pieceToVar(), provA);
        t.check (rid > 0, "Guerrero: the new arc is present");

        t.check (provA.recipeValid && ! provA.malformed,
                 "Guerrero: the new arc carries a usable recipe");
        t.check (provA.recipe.lowerSeed == recA.lowerSeed
                     && provA.recipe.maxPoints == recA.maxPoints
                     && std::abs (provA.recipe.seed.roughness - recA.seed.roughness) < 1e-12,
                 "Guerrero: the stored recipe matches what was applied");
        t.check (provA.hasFingerprint,
                 "Guerrero: the new arc has a geometry fingerprint");

        const uint64_t hashA = provA.geometryHash;
        const int revA = provA.revision;

        // --- apply a CHANGED recipe to the same arc ------------------------
        upic::GuerreroRecipe recB = recA;
        recB.lowerSeed += 1000u;
        recB.upperSeed  = recB.lowerSeed + 1u;
        recB.seedSeed   = recB.lowerSeed + 2u;

        err.clear();
        t.check (mcR.applyGuerreroRecipe (rid, recB, err),
                 "Guerrero: a changed recipe is applied to an existing arc", err);

        upic::GuerreroProvenance provB;
        firstGuerreroArc (mcR.pieceToVar(), provB);
        t.check (provB.recipe.lowerSeed == recB.lowerSeed,
                 "Guerrero: the arc's stored recipe was replaced");
        t.check (provB.geometryHash != hashA,
                 "Guerrero: the applied recipe produced different geometry");
        t.check (provB.revision == revA + 1,
                 "Guerrero: applying a recipe bumps the revision");

        // --- one undo restores BOTH geometry and recipe --------------------
        mcR.undo();
        upic::GuerreroProvenance provUndo;
        firstGuerreroArc (mcR.pieceToVar(), provUndo);
        t.check (provUndo.recipe.lowerSeed == recA.lowerSeed,
                 "Guerrero: undo restores the previous recipe");
        t.check (provUndo.geometryHash == hashA,
                 "Guerrero: undo restores the previous geometry");

        mcR.redo();
        upic::GuerreroProvenance provRedo;
        firstGuerreroArc (mcR.pieceToVar(), provRedo);
        t.check (provRedo.recipe.lowerSeed == recB.lowerSeed,
                 "Guerrero: redo restores the applied recipe");

        // --- a user-edited arc refuses a recipe change ---------------------
        // Transform the page so endEdit() marks the geometry as edited, then
        // confirm the recipe path refuses rather than overwriting that work.
        HostTestAccess::transformPage (mcR, 105);   // invert pitch
        t.check (HostTestAccess::guerreroArcGeometryEdited (mcR, rid),
                 "Guerrero: the transform marked the arc as edited");

        err.clear();
        t.check (! mcR.applyGuerreroRecipe (rid, recA, err),
                 "Guerrero: applying a recipe over edited geometry is refused");
        t.check (err.containsIgnoreCase ("edited"),
                 "Guerrero: the refusal explains that the geometry was edited", err);

        // The same guard must apply to the plain regenerate path, so the two
        // commands cannot disagree about when an arc is protected.
        t.check (! mcR.regenerateGuerreroArc (rid),
                 "Guerrero: regenerate also refuses edited geometry");
    }
    // --- 15c. the dialog's own validation contract -------------------------
    // The dialog is the only place a user can type an impossible recipe, so its
    // collect() is tested directly: it must accept a good recipe unchanged and
    // refuse the values the engine would reject later with a vague message.
    {
        auto good = []
        {
            upic::GuerreroRecipe r;
            r.lower.roughness = 0.35;
            r.lower.depth     = 7;
            r.lower.freqLo    = 110.0;
            r.lower.freqHi    = 880.0;
            r.lower.timeStart = 0.0;
            r.lower.timeEnd   = 16.0;
            r.upper = r.lower;
            r.upper.freqLo = 880.0;
            r.upper.freqHi = 1760.0;
            r.seed.roughness = 0.55;
            r.seed.depth     = 7;
            r.lowerSeed = 424242u;
            r.upperSeed = 424243u;
            r.seedSeed  = 424244u;
            r.bpm = 120.0;
            r.maxPoints = 1000;
            return r;
        };

        // A valid recipe survives the round trip through the widgets.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (dlg.collect (out, err),
                     "Guerrero dialog: a valid recipe is accepted", err);
            t.check (out.maxPoints == 1000 && out.lowerSeed == 424242u
                         && std::abs (out.lower.freqHi - 880.0) < 1e-9
                         && std::abs (out.seed.roughness - 0.55) < 1e-9,
                     "Guerrero dialog: the collected recipe matches the input");
        }

        // Roughness above the recipe maximum.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.recipe.lower.roughness = 9.0;
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (! dlg.collect (out, err),
                     "Guerrero dialog: roughness above 8 is refused");
            t.check (err.containsIgnoreCase ("roughness"),
                     "Guerrero dialog: the roughness refusal names the field", err);
        }

        // Reversed frequency range.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.recipe.upper.freqLo = 2000.0;
            dlg.recipe.upper.freqHi = 1000.0;
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (! dlg.collect (out, err),
                     "Guerrero dialog: a reversed frequency range is refused");
            t.check (err.containsIgnoreCase ("greater"),
                     "Guerrero dialog: the range refusal explains the ordering", err);
        }

        // A frequency outside the storable domain.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.recipe.lower.freqHi = 200000.0;
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (! dlg.collect (out, err),
                     "Guerrero dialog: a frequency above 100 kHz is refused");
        }

        // Too few points.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.recipe.maxPoints = 1;
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (! dlg.collect (out, err),
                     "Guerrero dialog: maxPoints of 1 is refused");
        }

        // A zero-width envelope range: the dialog offers no expansion opt-in,
        // so it must refuse rather than silently widen behind the user.
        {
            GuerreroParamOverlay dlg;
            dlg.recipe = good();
            dlg.recipe.lower.freqHi = dlg.recipe.lower.freqLo;
            dlg.loadFromRecipe();

            upic::GuerreroRecipe out;
            juce::String err;
            t.check (! dlg.collect (out, err),
                     "Guerrero dialog: a zero-width range is refused, not widened");
        }
    }

    // --- 15d. dialog round-trip fidelity ----------------------------------
    // Opening a saved recipe and pressing Apply must not change anything. The
    // dialog only parses a field whose text the user actually edited, so these
    // cases pin that contract: unrelated seeds, seeds above INT64_MAX, an
    // out-of-range seed, and numbers that a fixed decimal format would truncate.
    {
        auto recipeWith = [] (uint64_t lowerBound, uint64_t upperBound, uint64_t seedValue,
                              double bpm, double rough)
        {
            upic::GuerreroRecipe r;
            r.lower.roughness = rough;
            r.lower.depth     = 7;
            r.lower.freqLo    = 110.0;
            r.lower.freqHi    = 880.0;
            r.lower.timeStart = 0.0;
            r.lower.timeEnd   = 16.0;
            r.upper = r.lower;
            r.upper.freqLo = 880.0;
            r.upper.freqHi = 1760.0;
            r.seed.roughness = 0.55;
            r.seed.depth     = 7;
            r.lowerSeed = lowerBound;
            r.upperSeed = upperBound;
            r.seedSeed  = seedValue;
            r.bpm = bpm;
            r.maxPoints = 1000;
            return r;
        };

        const upic::GuerreroRecipe saved =
            recipeWith (123u, 999u, 777u, 127.123456, 0.123456789);

        GuerreroParamOverlay dlg;
        dlg.recipe = saved;
        dlg.loadFromRecipe();

        upic::GuerreroRecipe out;
        juce::String err;
        t.check (dlg.collect (out, err),
                 "Guerrero dialog: a non-round recipe is accepted unchanged", err);
        t.check (out.lowerSeed == 123u && out.upperSeed == 999u && out.seedSeed == 777u,
                 "Guerrero dialog: unrelated stored seeds are preserved, not re-derived");
        t.check (std::abs (out.bpm - 127.123456) < 1e-12,
                 "Guerrero dialog: a high-precision tempo is preserved exactly");
        t.check (std::abs (out.lower.roughness - 0.123456789) < 1e-15,
                 "Guerrero dialog: a high-precision roughness is preserved exactly");

        // The renderer itself must show the full unsigned value: a seed above
        // INT64_MAX would display as negative if it went through int64.
        const upic::GuerreroRecipe big = recipeWith (9223372036854775808ULL, 1u, 2u,
                                                     120.0, 0.35);
        GuerreroParamOverlay bigDlg;
        bigDlg.recipe = big;
        bigDlg.loadFromRecipe();
        t.check (bigDlg.textForTest ("Lower envelope seed") == "9223372036854775808",
                 "Guerrero dialog: a seed above INT64_MAX is rendered in full");

        upic::GuerreroRecipe bigOut;
        t.check (bigDlg.collect (bigOut, err),
                 "Guerrero dialog: a seed above INT64_MAX round-trips", err);
        t.check (bigOut.lowerSeed == 9223372036854775808ULL,
                 "Guerrero dialog: the large seed survives exactly");

        // Above UINT64_MAX must be refused, never wrapped to something else.
        GuerreroParamOverlay overDlg;
        overDlg.recipe = saved;
        overDlg.loadFromRecipe();
        overDlg.setTextForTest ("Seed curve seed", "18446744073709551616");
        upic::GuerreroRecipe overOut;
        t.check (! overDlg.collect (overOut, err),
                 "Guerrero dialog: a seed above UINT64_MAX is rejected");
        t.check (overOut.seedSeed == saved.seedSeed,
                 "Guerrero dialog: a rejected seed leaves the stored value intact");

        // Full-consumption parsing: "120.5.6" is not a number, even though it
        // contains a valid prefix.
        GuerreroParamOverlay junkDlg;
        junkDlg.recipe = saved;
        junkDlg.loadFromRecipe();
        junkDlg.setTextForTest ("Tempo (BPM)", "120.5.6");
        upic::GuerreroRecipe junkOut;
        t.check (! junkDlg.collect (junkOut, err),
                 "Guerrero dialog: a malformed number is rejected, not read as a prefix");

        // A saved recipe using degenerate-range expansion stays editable.
        upic::GuerreroRecipe deg = recipeWith (123u, 999u, 777u, 120.0, 0.35);
        deg.lower.freqHi = deg.lower.freqLo;
        deg.lower.allowDegenerateRangeExpansion = true;

        GuerreroParamOverlay degDlg;
        degDlg.recipe = deg;
        degDlg.loadFromRecipe();
        upic::GuerreroRecipe degOut;
        err.clear();
        t.check (degDlg.collect (degOut, err),
                 "Guerrero dialog: a saved zero-width recipe with expansion stays valid", err);
        t.check (degOut.lower.allowDegenerateRangeExpansion
                     && upic::exactlyEqual (degOut.lower.freqHi, degOut.lower.freqLo),
                 "Guerrero dialog: the expansion flag survives the round trip");
    }

    // --- 15e. provenance identity follows the recipe ----------------------
    {
        auto mcPOwner = std::make_unique<MainComponent>();
        auto& mcP = *mcPOwner;
        mcP.setSize (1280, 800);

        auto recipeFor = [] (uint64_t root)
        {
            upic::GuerreroRecipe r;
            r.lower.roughness = 0.35;
            r.lower.depth     = 7;
            r.lower.freqLo    = 110.0;
            r.lower.freqHi    = 880.0;
            r.lower.timeStart = 0.0;
            r.lower.timeEnd   = 16.0;
            r.upper = r.lower;
            r.upper.freqLo = 880.0;
            r.upper.freqHi = 1760.0;
            r.seed.roughness = 0.55;
            r.seed.depth     = 7;
            r.lowerSeed = root;
            r.upperSeed = root + 1u;
            r.seedSeed  = root + 2u;
            r.bpm = 120.0;
            r.maxPoints = 1000;
            return r;
        };

        auto provAt = [] (const juce::var& piece, int& idOut, upic::GuerreroProvenance& out) -> bool
        {
            if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            const auto a = arcs->getReference (i);
                            const auto g = a.getProperty ("guerrero", juce::var());
                            if (! g.isObject()) continue;
                            out = upic::guerreroio::fromVar (g);
                            idOut = (int) a.getProperty ("id", -1);
                            return true;
                        }
            return false;
        };

        const upic::GuerreroRecipe r1 = recipeFor (1000u);
        juce::String err;
        t.check (mcP.applyGuerreroRecipe (0, r1, err),
                 "Guerrero: a recipe with distinct seeds creates an arc", err);

        upic::GuerreroProvenance p1;
        int pid = -1;
        t.check (provAt (mcP.pieceToVar(), pid, p1), "Guerrero: the arc is found");
        t.check (p1.compositionSeed == r1.lowerSeed && p1.randomSeed == r1.seedSeed,
                 "Guerrero: the new arc records the recipe's seed identities");

        // Change the seeds and apply; the identity fields must follow, not stay
        // at the values from the original generation.
        const upic::GuerreroRecipe r2 = recipeFor (5000u);
        err.clear();
        t.check (mcP.applyGuerreroRecipe (pid, r2, err),
                 "Guerrero: a changed recipe is applied", err);

        upic::GuerreroProvenance p2;
        provAt (mcP.pieceToVar(), pid, p2);
        t.check (p2.compositionSeed == r2.lowerSeed,
                 "Guerrero: compositionSeed follows the applied recipe");
        t.check (p2.randomSeed == r2.seedSeed,
                 "Guerrero: randomSeed follows the applied recipe");

        // Undo and redo must move the identities too.
        mcP.undo();
        upic::GuerreroProvenance pUndo;
        provAt (mcP.pieceToVar(), pid, pUndo);
        t.check (pUndo.compositionSeed == r1.lowerSeed && pUndo.randomSeed == r1.seedSeed,
                 "Guerrero: undo restores the previous seed identities");

        mcP.redo();
        upic::GuerreroProvenance pRedo;
        provAt (mcP.pieceToVar(), pid, pRedo);
        t.check (pRedo.compositionSeed == r2.lowerSeed && pRedo.randomSeed == r2.seedSeed,
                 "Guerrero: redo restores the applied seed identities");
    }

    // --- 15f. the overlay follows the window ------------------------------
    // The dialog is laid out once when it opens, so a resize while it is open
    // must move it again - otherwise a narrow or landscape window clips the
    // card at the old bounds.
    {
        auto mcWOwner = std::make_unique<MainComponent>();
        auto& mcW = *mcWOwner;
        mcW.setSize (1280, 800);

        mcW.openGuerreroDialog (0);
        t.check (mcW.guerreroOverlay != nullptr,
                 "Guerrero: the parameter dialog opens");

        if (mcW.guerreroOverlay != nullptr)
        {
            mcW.setSize (760, 420);
            t.check (mcW.guerreroOverlay->getBounds() == mcW.getLocalBounds(),
                     "Guerrero: the dialog follows a window resize");
        }

        mcW.closeGuerreroDialog();
        t.check (mcW.guerreroOverlay == nullptr,
                 "Guerrero: the dialog closes and is destroyed");
    }
    // --- 16. persistence precision: an untouched arc stays unedited ------
    // At 127 BPM the score times are not exact decimals, so a fingerprint over
    // raw bits changes after a JSON round-trip and the arc would look edited.
    {
        guerrero::Composition c127;
        c127.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 127.0 });

        guerrero::BrownianSettings lo127;
        lo127.roughness = 0.35;
        lo127.depth = 7;
        lo127.frequencyRange[0] = 110.0;
        lo127.frequencyRange[1] = 880.0;
        lo127.timeRange[0] = 0.0;
        lo127.timeRange[1] = 8.0;

        guerrero::BrownianSettings up127 = lo127;
        up127.frequencyRange[0] = 880.0;
        up127.frequencyRange[1] = 1760.0;

        auto loEnv = guerrero::generateBrownianEnvelope (lo127, 101u);
        auto upEnv = guerrero::generateBrownianEnvelope (up127, 102u);

        guerrero::BrownianSettings sd127;
        sd127.roughness = 0.55;
        sd127.depth = 7;
        auto sd = guerrero::generateConfinementSeed (loEnv, &upEnv, sd127, 103u);

        c127.envelopes.push_back (loEnv);
        c127.envelopes.push_back (upEnv);
        c127.seeds.push_back (sd);

        guerrero::upicadapter::ConversionOptions o127;
        o127.maxPoints = 1000;
        o127.pointsPolicy = guerrero::upicadapter::PointsPolicy::Downsample;
        o127.frequencyPolicy = guerrero::upicadapter::RangePolicy::Clamp;
        o127.fallbackBpm = 127.0;

        auto pl127 = guerrero::upicadapter::planArcFromCurve (sd, c127, o127);
        t.check (pl127.success, "Guerrero: 127 BPM material converts");

        if (pl127.success)
        {
            upic::GuerreroImportArc ia127 = upic::guerrero_bridge::toImportArc (pl127.arc);

            upic::GuerreroProvenance p127;
            p127.recipeValid = true;
            p127.recipe.generatorVersion = 1;
            p127.recipe.lower.roughness = lo127.roughness;
            p127.recipe.lower.depth = (int) lo127.depth;
            p127.recipe.lower.freqLo = lo127.frequencyRange[0];
            p127.recipe.lower.freqHi = lo127.frequencyRange[1];
            p127.recipe.lower.timeStart = lo127.timeRange[0];
            p127.recipe.lower.timeEnd = lo127.timeRange[1];
            p127.recipe.upper.roughness = up127.roughness;
            p127.recipe.upper.depth = (int) up127.depth;
            p127.recipe.upper.freqLo = up127.frequencyRange[0];
            p127.recipe.upper.freqHi = up127.frequencyRange[1];
            p127.recipe.upper.timeStart = up127.timeRange[0];
            p127.recipe.upper.timeEnd = up127.timeRange[1];
            p127.recipe.seed.roughness = sd127.roughness;
            p127.recipe.seed.depth = (int) sd127.depth;
            p127.recipe.lowerSeed = 101u;
            p127.recipe.upperSeed = 102u;
            p127.recipe.seedSeed = 103u;
            p127.recipe.bpm = 127.0;
            p127.recipe.frequencyPolicy = upic::GuerreroOutOfRange::Compress;
            p127.recipe.pointsPolicy = upic::GuerreroPointPolicy::Downsample;
            p127.recipe.maxPoints = 1000;

            ia127.hasProvenance = true;
            ia127.provenance = p127;



            auto m127Owner = std::make_unique<MainComponent>();
            auto& m127 = *m127Owner;
            m127.setSize (1280, 800);
            std::vector<int> i127;
            m127.insertGuerreroArcs ({ ia127 }, "127 bpm", &i127);
            t.check (! i127.empty() && i127.front() > 0, "Guerrero: the 127 BPM arc has a host ID");

            // Round-trip through a real file, exactly as a user would.
            const auto text = juce::JSON::toString (m127.pieceToVar(), false);
            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("upic_g127_"
                                           + juce::String (juce::Random::getSystemRandom().nextInt (1000000))
                                           + ".json");
            file.replaceWithText (text);

            juce::var parsed;
            juce::JSON::parse (file.loadFileAsString(), parsed);
            auto r127Owner = std::make_unique<MainComponent>();
            auto& r127 = *r127Owner;
            r127.setSize (1280, 800);
            r127.loadFromVar (parsed);
            file.deleteFile();

            int rid = -1;
            if (auto* pages = parsed.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                            if (arcs->getReference (i).hasProperty ("guerrero"))
                            { rid = (int) arcs->getReference (i).getProperty ("id", -1); break; }

            t.check (rid > 0, "Guerrero: the 127 BPM arc is found after reload");
            t.check (! HostTestAccess::guerreroArcGeometryEdited (r127, rid),
                     "Guerrero: an untouched arc is NOT flagged edited after a 127 BPM round-trip");
            t.check (r127.regenerateGuerreroArc (rid),
                     "Guerrero: a 127 BPM arc reloaded from disk still regenerates");
        }
    }

    // --- 17. schema version and revision overflow ------------------------
    {
        // An unknown outer schema version is not interpreted.
        {
            juce::var wrapper;
            juce::JSON::parse ("{\"version\":99}", wrapper);
            const auto v99 = upic::guerreroio::fromVar (wrapper);
            t.check (v99.malformed && ! v99.recipeValid,
                     "Guerrero: an unsupported provenance schema version is rejected");
        }

        // A revision at INT_MAX cannot be incremented: regeneration refuses.
        {
            auto mrOwner = std::make_unique<MainComponent>();
            auto& mr = *mrOwner;
            mr.setSize (1280, 800);
            std::vector<int> ir;
            mr.insertGuerreroArcs ({ importArc }, "rev", &ir);
            const int rid = ir.empty() ? -1 : ir.front();

            auto piece = mr.pieceToVar();
            if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            auto arc = arcs->getReference (i);
                            if ((int) arc.getProperty ("id", -1) != rid) continue;
                            if (auto* g = arc.getProperty ("guerrero", juce::var()).getDynamicObject())
                                g->setProperty ("revision", std::numeric_limits<int>::max());
                            break;
                        }



            auto mrvOwner = std::make_unique<MainComponent>();
            auto& mrv = *mrvOwner;
            mrv.setSize (1280, 800);
            mrv.loadFromVar (piece);
            t.check (! mrv.regenerateGuerreroArc (rid),
                     "Guerrero: an exhausted revision counter refuses regeneration");
        }
    }
    // --- 18. fingerprint migration from the pre-quantisation algorithm ----
    // Older records carry an exact-bits hash and no algorithm field. They must
    // be verified with THAT algorithm, not assumed edited.
    {
        auto mmOwner = std::make_unique<MainComponent>();
        auto& mm = *mmOwner;
        mm.setSize (1280, 800);
        std::vector<int> im;
        mm.insertGuerreroArcs ({ importArc }, "migrate", &im);
        const int mid = im.empty() ? -1 : im.front();

        // Rewrite the arc's provenance as an OLD record: exact-bits hash,
        // algorithm field removed.
        auto piece = mm.pieceToVar();
        bool rewrote = false;
        if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
            if (! pages->isEmpty())
                if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                    for (int i = 0; i < arcs->size(); ++i)
                    {
                        auto arc = arcs->getReference (i);
                        if ((int) arc.getProperty ("id", -1) != mid) continue;

                        std::vector<upic::ArcPoint> pts;
                        if (auto* parr = arc.getProperty ("points", juce::var()).getArray())
                            for (int k = 0; k < parr->size(); ++k)
                            {
                                const auto pv = parr->getReference (k);
                                upic::ArcPoint p;
                                p.t = (double) pv.getProperty ("t", 0.0);
                                p.freq = (double) pv.getProperty ("f", 440.0);
                                p.i = (float) (double) pv.getProperty ("i", 1.0);
                                pts.push_back (p);
                            }

                        if (auto* g = arc.getProperty ("guerrero", juce::var()).getDynamicObject())
                        {
                            g->setProperty ("geometryHash",
                                            upic::guerreroio::u64ToString (
                                                upic::Arc::geometryFingerprintLegacy (pts)));
                            g->removeProperty ("geometryHashAlgorithm");
                            rewrote = true;
                        }
                        break;
                    }

        t.check (rewrote, "Guerrero: an old-style record was constructed for the migration test");

        if (rewrote)
        {
            auto migOwner = std::make_unique<MainComponent>();
            auto& mig = *migOwner;
            mig.setSize (1280, 800);
            mig.loadFromVar (piece);

            t.check (! HostTestAccess::guerreroArcGeometryEdited (mig, mid),
                     "Guerrero: an old exact-bits fingerprint is verified, not assumed edited");

            // After verification the record is upgraded, so a later save uses
            // the quantised algorithm.
            const auto after = mig.pieceToVar();
            int algo = 0;
            if (auto* pages = after.getProperty ("pages", juce::var()).getArray())
                if (! pages->isEmpty())
                    if (auto* arcs = pages->getReference (0).getProperty ("arcs", juce::var()).getArray())
                        for (int i = 0; i < arcs->size(); ++i)
                        {
                            const auto a = arcs->getReference (i);
                            if ((int) a.getProperty ("id", -1) != mid) continue;
                            const auto g = a.getProperty ("guerrero", juce::var());
                            algo = g.isObject() ? (int) g.getProperty ("geometryHashAlgorithm", 0) : 0;
                            break;
                        }

            t.check (algo == upic::Arc::kFingerprintQuantised,
                     "Guerrero: a verified old fingerprint is migrated to the quantised algorithm",
                     juce::String (algo));

            t.check (mig.regenerateGuerreroArc (mid),
                     "Guerrero: a migrated old arc can be regenerated");
        }
    }

    // --- 19. invalid loader fields are not repaired -----------------------
    {
        // "version" as a string is damage, not an absent version.
        {
            juce::var w;
            juce::JSON::parse ("{\"version\":\"99\"}", w);
            const auto bad = upic::guerreroio::fromVar (w);
            t.check (bad.malformed, "Guerrero: a string version is rejected, not defaulted to 1");
        }
        // A revision that would overflow is rejected at load.
        {
            juce::var w;
            juce::JSON::parse ("{\"version\":1,\"revision\":4294967297}", w);
            const auto bad = upic::guerreroio::fromVar (w);
            t.check (bad.malformed, "Guerrero: an oversized revision is rejected at load");
        }
        // An absent version is still a legitimate legacy record.
        {
            juce::var w;
            juce::JSON::parse ("{\"sourceSeedId\":\"7\"}", w);
            const auto legacy = upic::guerreroio::fromVar (w);
            t.check (! legacy.malformed && legacy.version == 1,
                     "Guerrero: an absent version is accepted as legacy version 1");
        }
    }
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// The Guerrero parameter dialog: recipe round trip and its transactions.
//
// Deliberately a SEPARATE function from runGuerreroChecks(). That function is
// already near the stack limit after constructing a dozen MainComponents, and
// adding one more inside it overflowed the stack (0xC00000FD). Keeping these
// checks at the same level as the caller gives them their own frame.
//
// The provenance lookup below keeps every juce::var in a named local. That is
// for clarity of ownership rather than a proven lifetime defect: JUCE's variant
// arrays are reference counted, and the crash that prompted this function was
// established to be stack exhaustion (it disappeared when the checks moved out
// of runGuerreroChecks()) - not a use-after-free. No sanitizer run has
// confirmed a lifetime fault here.
#if GUERRERO_INTEGRATION
namespace {

bool findGuerreroProvenance (const juce::var& piece, int& idOut,
                             upic::GuerreroProvenance& out)
{
    const juce::var pagesVar = piece.getProperty ("pages", juce::var());
    auto* pages = pagesVar.getArray();
    if (pages == nullptr || pages->isEmpty()) return false;

    const juce::var arcsVar = pages->getReference (0).getProperty ("arcs", juce::var());
    auto* arcs = arcsVar.getArray();
    if (arcs == nullptr) return false;

    for (int i = 0; i < arcs->size(); ++i)
    {
        const juce::var a = arcs->getReference (i);
        const juce::var g = a.getProperty ("guerrero", juce::var());
        if (! g.isObject()) continue;
        out = upic::guerreroio::fromVar (g);
        idOut = (int) a.getProperty ("id", -1);
        return true;
    }
    return false;
}

} // anonymous namespace
#endif

void upic::runGuerreroDialogChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    auto baseRecipe = []
    {
        upic::GuerreroRecipe r;
        r.lower.roughness = 0.35;
        r.lower.depth     = 7;
        r.lower.freqLo    = 110.0;
        r.lower.freqHi    = 880.0;
        r.lower.timeStart = 0.0;
        r.lower.timeEnd   = 16.0;
        r.upper = r.lower;
        r.upper.freqLo = 880.0;
        r.upper.freqHi = 1760.0;
        r.seed.roughness = 0.55;
        r.seed.depth     = 7;
        r.lowerSeed = 1000u;
        r.upperSeed = 1001u;
        r.seedSeed  = 1002u;
        r.bpm = 120.0;
        r.maxPoints = 1000;
        return r;
    };

    // --- a saved recipe outside the dialog's preferred defaults ------------
    // 0.5 BPM and depth 20 are valid in the persisted format, so opening and
    // pressing Apply must not reject them. maxPoints is capped at the host arc
    // limit (1,000), so a saved value above it is not editable here.
    {
        upic::GuerreroRecipe slow = baseRecipe();
        slow.bpm = 0.5;
        slow.maxPoints = 1000;
        slow.lower.depth = 20;
        slow.upper.depth = 20;
        slow.seed.depth = 20;

        GuerreroParamOverlay dlg;
        dlg.recipe = slow;
        dlg.loadFromRecipe();

        upic::GuerreroRecipe out;
        juce::String err;
        t.check (dlg.collect (out, err),
                 "Guerrero dialog: a saved 0.5 BPM / 1000 point recipe stays editable", err);
        t.check (upic::exactlyEqual (out.bpm, 0.5) && out.maxPoints == 1000 && out.lower.depth == 20,
                 "Guerrero dialog: those saved values survive the round trip");
    }

    // --- underflow is rejected, not turned into zero ----------------------
    {
        GuerreroParamOverlay dlg;
        dlg.recipe = baseRecipe();
        dlg.loadFromRecipe();
        dlg.setTextForTest ("Lower roughness (0-8)", "1e-999");

        upic::GuerreroRecipe out;
        juce::String err;
        t.check (! dlg.collect (out, err),
                 "Guerrero dialog: an underflowing number is rejected");
        t.check (upic::exactlyEqual (out.lower.roughness, 0.35),
                 "Guerrero dialog: the rejected underflow leaves the value intact");
    }

    // --- an identical recipe is a no-op, not a new revision ---------------
    {
        upic::GuerreroRecipe r = baseRecipe();
        r.lowerSeed = 2000u;
        r.upperSeed = 2001u;
        r.seedSeed  = 2002u;



        auto mcNOwner = std::make_unique<MainComponent>();
        auto& mcN = *mcNOwner;
        mcN.setSize (1280, 800);

        juce::String err;
        t.check (mcN.applyGuerreroRecipe (0, r, err),
                 "Guerrero: the base recipe creates an arc", err);

        int id = -1;
        upic::GuerreroProvenance p1;
        {
            const juce::var piece = mcN.pieceToVar();
            t.check (findGuerreroProvenance (piece, id, p1),
                     "Guerrero: the created arc carries provenance");
        }

        err.clear();
        t.check (mcN.applyGuerreroRecipe (id, r, err),
                 "Guerrero: applying an identical recipe reports success", err);

        upic::GuerreroProvenance p2;
        {
            const juce::var piece = mcN.pieceToVar();
            findGuerreroProvenance (piece, id, p2);
        }

        t.check (p2.revision == p1.revision,
                 "Guerrero: an identical recipe does not bump the revision",
                 juce::String (p1.revision) + " -> " + juce::String (p2.revision));
        t.check (p2.geometryHash == p1.geometryHash,
                 "Guerrero: an identical recipe leaves the geometry untouched");
    }

    // --- a stale deferred close must not destroy a newer dialog -----------
    {
        auto mcTOwner = std::make_unique<MainComponent>();
        auto& mcT = *mcTOwner;
        mcT.setSize (1280, 800);

        mcT.openGuerreroDialog (0);
        const int firstGeneration = HostTestAccess::guerreroOverlayGeneration (mcT);
        t.check (firstGeneration > 0, "Guerrero: the first dialog has an identity");

        mcT.openGuerreroDialog (0);
        const int secondGeneration = HostTestAccess::guerreroOverlayGeneration (mcT);
        t.check (secondGeneration != firstGeneration,
                 "Guerrero: a second dialog gets a different identity");

        mcT.closeGuerreroDialog (firstGeneration);   // the stale request
        t.check (mcT.guerreroOverlay != nullptr,
                 "Guerrero: a stale close leaves the newer dialog open");

        mcT.closeGuerreroDialog (secondGeneration);
        t.check (mcT.guerreroOverlay == nullptr,
                 "Guerrero: the matching close removes the dialog");
    }

    // --- an EDITED value travels from the editor into the model -----------
    {
        upic::GuerreroRecipe r = baseRecipe();
        r.lowerSeed = 3000u;
        r.upperSeed = 3001u;
        r.seedSeed  = 3002u;

        GuerreroParamOverlay dlg;
        dlg.recipe = r;
        dlg.loadFromRecipe();
        dlg.setTextForTest ("Lower roughness (0-8)", "0.42");
        dlg.setTextForTest ("Upper envelope seed", "12345");

        upic::GuerreroRecipe edited;
        juce::String err;
        t.check (dlg.collect (edited, err),
                 "Guerrero dialog: edited values are accepted", err);
        t.check (upic::exactlyEqual (edited.lower.roughness, 0.42),
                 "Guerrero dialog: the edited roughness reaches the recipe");
        t.check (edited.upperSeed == 12345u,
                 "Guerrero dialog: the edited seed reaches the recipe");
        t.check (edited.lowerSeed == 3000u && edited.seedSeed == 3002u,
                 "Guerrero dialog: the other seeds are untouched by the edit");



        auto mcEOwner = std::make_unique<MainComponent>();
        auto& mcE = *mcEOwner;
        mcE.setSize (1280, 800);
        t.check (mcE.applyGuerreroRecipe (0, edited, err),
                 "Guerrero: the edited recipe applies to the model", err);

        upic::GuerreroProvenance pE;
        int idE = -1;
        {
            const juce::var piece = mcE.pieceToVar();
            findGuerreroProvenance (piece, idE, pE);
        }

        t.check (std::abs (pE.recipe.lower.roughness - 0.42) < 1e-12,
                 "Guerrero: the model stores the edited roughness");
        t.check (pE.recipe.upperSeed == 12345u,
                 "Guerrero: the model stores the edited seed");
        t.check (pE.hasFingerprint && pE.pointCount > 1,
                 "Guerrero: the edited arc has geometry and a fingerprint");
    }

    // --- a point limit above the host arc cap is rejected ------------------
    {
        GuerreroParamOverlay dlg;
        dlg.recipe = baseRecipe();
        dlg.loadFromRecipe();
        dlg.setTextForTest ("Max points per arc", "100000");

        upic::GuerreroRecipe out;
        juce::String err;
        t.check (! dlg.collect (out, err),
                 "Guerrero dialog: a 100000 point limit is rejected", err);
        // The dialog rejects rather than silently clamping to the host cap.
        t.check (out.maxPoints == 100000,
                 "Guerrero dialog: the rejected limit is reported, not clamped");
    }

    // --- a non-default saved recipe applies end to end ---------------------
    // 0.5 BPM at 0.2 beats is 24 s, inside the 30 s page, so this exercises
    // generation, the transaction and undo rather than only collect().
    {
        auto mcSOwner = std::make_unique<MainComponent>();
        auto& mcS = *mcSOwner;
        mcS.setSize (1280, 800);

        const upic::GuerreroRecipe ordinary = baseRecipe();
        juce::String err;
        t.check (mcS.applyGuerreroRecipe (0, ordinary, err),
                 "Guerrero: an ordinary recipe creates the arc", err);

        int id = -1;
        upic::GuerreroProvenance before;
        {
            const juce::var piece = mcS.pieceToVar();
            findGuerreroProvenance (piece, id, before);
        }
        const uint64_t hashBefore = before.geometryHash;
        const int revBefore = before.revision;

        upic::GuerreroRecipe slow = ordinary;
        slow.bpm = 0.5;
        slow.maxPoints = 2000;
        slow.lower.depth = 20;
        slow.upper.depth = 20;
        slow.seed.depth = 20;
        slow.lower.timeStart = 0.0;
        slow.lower.timeEnd   = 0.2;
        slow.upper.timeStart = 0.0;
        slow.upper.timeEnd   = 0.2;
        // 10000 seed knots against 2000 points needs the downsample policy;
        // with Reject the planner correctly refuses rather than truncating.
        slow.pointsPolicy = upic::GuerreroPointPolicy::Downsample;
        slow.lowerSeed = 5000u;
        slow.upperSeed = 5001u;
        slow.seedSeed  = 5002u;

        err.clear();
        t.check (mcS.applyGuerreroRecipe (id, slow, err),
                 "Guerrero: a 0.5 BPM / depth 20 recipe applies to an arc", err);

        upic::GuerreroProvenance after;
        {
            const juce::var piece = mcS.pieceToVar();
            findGuerreroProvenance (piece, id, after);
        }
        t.check (upic::exactlyEqual (after.recipe.bpm, 0.5) && after.recipe.maxPoints == 2000
                     && after.recipe.lower.depth == 20,
                 "Guerrero: the non-default recipe is stored");
        t.check (after.geometryHash != hashBefore,
                 "Guerrero: the non-default recipe produced new geometry");
        t.check (after.revision == revBefore + 1,
                 "Guerrero: the non-default apply bumped the revision");

        mcS.undo();
        upic::GuerreroProvenance undone;
        {
            const juce::var piece = mcS.pieceToVar();
            findGuerreroProvenance (piece, id, undone);
        }
        t.check (upic::exactlyEqual (undone.recipe.bpm, ordinary.bpm) && undone.geometryHash == hashBefore,
                 "Guerrero: undo restores the ordinary recipe and geometry");

        mcS.redo();
        upic::GuerreroProvenance redone;
        {
            const juce::var piece = mcS.pieceToVar();
            findGuerreroProvenance (piece, id, redone);
        }
        t.check (upic::exactlyEqual (redone.recipe.bpm, 0.5),
                 "Guerrero: redo restores the non-default recipe");
    }

    // --- an unchanged apply must return BEFORE any generation -------------
    // The stored recipe is replaced (geometry and fingerprint untouched) by one
    // whose 16 beats at 0.5 BPM span 1920 s and cannot fit the 30 s page.
    // Applying that recipe unchanged has to succeed, because equality is
    // decided before generation; changing it must fail, which proves that
    // generation runs only for a real change.
    {
        auto mcOOwner = std::make_unique<MainComponent>();
        auto& mcO = *mcOOwner;
        mcO.setSize (1280, 800);

        const upic::GuerreroRecipe ordinary = baseRecipe();
        juce::String err;
        t.check (mcO.applyGuerreroRecipe (0, ordinary, err),
                 "Guerrero: the ordering test arc is created", err);

        int id = -1;
        upic::GuerreroProvenance p;
        {
            const juce::var piece = mcO.pieceToVar();
            findGuerreroProvenance (piece, id, p);
        }
        const int revBefore = p.revision;

        upic::GuerreroRecipe tooLong = ordinary;
        tooLong.bpm = 0.5;
        tooLong.lower.timeEnd = 16.0;
        tooLong.upper.timeEnd = 16.0;
        tooLong.pointsPolicy = upic::GuerreroPointPolicy::Downsample;

        t.check (HostTestAccess::setGuerreroRecipe (mcO, id, tooLong),
                 "Guerrero: the stored recipe was overridden for the ordering test");

        err.clear();
        t.check (mcO.applyGuerreroRecipe (id, tooLong, err),
                 "Guerrero: an unchanged recipe returns before generation", err);

        upic::GuerreroProvenance p2;
        {
            const juce::var piece = mcO.pieceToVar();
            findGuerreroProvenance (piece, id, p2);
        }
        t.check (p2.revision == revBefore,
                 "Guerrero: the unchanged apply did not bump the revision");

        // The same recipe with one seed changed is a REAL change, so generation
        // runs and the page-fit check refuses it.
        upic::GuerreroRecipe changed = tooLong;
        changed.lowerSeed += 77u;
        changed.upperSeed += 77u;
        changed.seedSeed  += 77u;

        err.clear();
        t.check (! mcO.applyGuerreroRecipe (id, changed, err),
                 "Guerrero: a changed recipe that cannot fit the page is refused");
        t.check (err.containsIgnoreCase ("page"),
                 "Guerrero: the refusal says it does not fit the page", err);
    }

    // --- an Apply must not follow a page change ---------------------------
    // Arc ids are page-local, and playback can advance the active page while the
    // dialog is open. A copy of the page carries the SAME ids, so without the
    // page identity guard an edit would land on the wrong page's arc.
    {
        auto mcGOwner = std::make_unique<MainComponent>();
        auto& mcG = *mcGOwner;
        mcG.setSize (1280, 800);

        const upic::GuerreroRecipe r = baseRecipe();
        juce::String err;
        t.check (mcG.applyGuerreroRecipe (0, r, err),
                 "Guerrero: the page-identity arc is created", err);

        int id = -1;
        upic::GuerreroProvenance p;
        {
            const juce::var piece = mcG.pieceToVar();
            findGuerreroProvenance (piece, id, p);
        }
        const uint64_t hashOnFirstPage = p.geometryHash;

        mcG.openGuerreroDialog (id);
        HostTestAccess::addPageCopy (mcG);   // same arc ids, different page

        auto* overlay = dynamic_cast<GuerreroParamOverlay*> (mcG.guerreroOverlay.get());
        t.check (overlay != nullptr,
                 "Guerrero: the dialog is open for the page-identity test");

        if (overlay != nullptr && overlay->onApply != nullptr)
        {
            upic::GuerreroRecipe changed = r;
            changed.lowerSeed = 9999u;

            juce::String applyError;
            const bool accepted = overlay->onApply (changed, applyError);

            t.check (! accepted,
                     "Guerrero: Apply is refused after the active page changed");
            t.check (applyError.containsIgnoreCase ("page"),
                     "Guerrero: the refusal names the page", applyError);
        }

        t.check (HostTestAccess::guerreroArcHash (mcG, id) == hashOnFirstPage,
                 "Guerrero: the other page's arc was not modified");

        mcG.closeGuerreroDialog();
    }

    // --- a piece replacement at the same index must also be refused --------
    // The page index, arc count and duration can all match a different piece,
    // so the edit context also records the page epoch, which loadFromVar()
    // bumps when it swaps the pages.
    {
        auto mcROwner = std::make_unique<MainComponent>();
        auto& mcR = *mcROwner;
        mcR.setSize (1280, 800);

        const upic::GuerreroRecipe r = baseRecipe();
        juce::String err;
        t.check (mcR.applyGuerreroRecipe (0, r, err),
                 "Guerrero: the replacement test arc is created", err);

        int id = -1;
        upic::GuerreroProvenance p;
        {
            const juce::var piece = mcR.pieceToVar();
            findGuerreroProvenance (piece, id, p);
        }

        mcR.openGuerreroDialog (id);

        // A SELF-CONSISTENT replacement: a second component generates its own
        // arc, so its geometry, fingerprint, pointCount and provenance all
        // agree. It matches the page shape (index 0, one arc, same duration,
        // same page-local arc id) and differs only in the material, so the
        // epoch is the only thing that can distinguish the contexts.
        juce::var other;
        {
            auto pieceSourceOwner = std::make_unique<MainComponent>();
            auto& pieceSource = *pieceSourceOwner;
            pieceSource.setSize (1280, 800);

            upic::GuerreroRecipe otherRecipe = baseRecipe();
            otherRecipe.lowerSeed = 4242u;
            otherRecipe.upperSeed = 4243u;
            otherRecipe.seedSeed  = 4244u;

            juce::String srcErr;
            t.check (pieceSource.applyGuerreroRecipe (0, otherRecipe, srcErr),
                     "Guerrero: the replacement piece is generated", srcErr);

            other = pieceSource.pieceToVar();
        }

        int otherId = -1;
        upic::GuerreroProvenance otherProv;
        t.check (findGuerreroProvenance (other, otherId, otherProv),
                 "Guerrero: the replacement piece carries Guerrero provenance");
        t.check (otherId == id,
                 "Guerrero: the replacement uses the same page-local arc id",
                 juce::String (otherId) + " vs " + juce::String (id));

        // Fixture assumptions, asserted rather than assumed. The regression only
        // means something if the replacement matches the page shape, so future
        // changes to default page construction cannot silently weaken it.
        auto pageShape = [] (const juce::var& piece, int& arcCount, double& duration) -> bool
        {
            const juce::var pagesVar = piece.getProperty ("pages", juce::var());
            auto* pages = pagesVar.getArray();
            if (pages == nullptr || pages->isEmpty()) return false;

            const juce::var pageVar = pages->getReference (0);
            duration = (double) pageVar.getProperty ("duration", 0.0);

            const juce::var arcsVar = pageVar.getProperty ("arcs", juce::var());
            auto* arcs = arcsVar.getArray();
            arcCount = (arcs != nullptr) ? arcs->size() : 0;
            return true;
        };

        int    originalArcs = -1, replacementArcs = -1;
        double originalDur = -1.0, replacementDur = -1.0;
        {
            const juce::var originalPiece = mcR.pieceToVar();
            t.check (pageShape (originalPiece, originalArcs, originalDur)
                         && pageShape (other, replacementArcs, replacementDur),
                     "Guerrero: both pieces expose their first page");
        }
        t.check (originalArcs == replacementArcs && upic::exactlyEqual (originalDur, replacementDur),
                 "Guerrero: the replacement matches the page arc count and duration",
                 juce::String (originalArcs) + "/" + juce::String (originalDur, 3)
                     + " vs " + juce::String (replacementArcs) + "/" + juce::String (replacementDur, 3));

        const uint64_t liveHashBefore = HostTestAccess::guerreroArcLiveHash (mcR, id);

        t.check (mcR.loadFromVar (other),
                 "Guerrero: the replacement piece loads");

        const uint64_t liveHashAfterLoad = HostTestAccess::guerreroArcLiveHash (mcR, id);
        t.check (liveHashAfterLoad != liveHashBefore,
                 "Guerrero: the loaded piece really has different geometry");
        t.check (liveHashAfterLoad == otherProv.geometryHash,
                 "Guerrero: the loaded geometry matches the replacement fingerprint");

        // Isolation evidence: the pre-existing fingerprint guard must NOT be
        // what refuses the apply, or this test would prove nothing about the
        // epoch.
        t.check (! HostTestAccess::guerreroArcGeometryEdited (mcR, id),
                 "Guerrero: the replacement arc is not flagged edited");

        auto* overlay = dynamic_cast<GuerreroParamOverlay*> (mcR.guerreroOverlay.get());
        t.check (overlay != nullptr,
                 "Guerrero: the dialog survives the piece replacement");

        if (overlay != nullptr && overlay->onApply != nullptr)
        {
            upic::GuerreroRecipe changed = r;
            changed.lowerSeed = 777u;

            juce::String applyError;
            const bool accepted = overlay->onApply (changed, applyError);

            t.check (! accepted,
                     "Guerrero: Apply is refused after the piece was replaced");
            t.check (applyError.containsIgnoreCase ("page"),
                     "Guerrero: the replacement refusal names the page", applyError);
        }

        t.check (HostTestAccess::guerreroArcLiveHash (mcR, id) == liveHashAfterLoad,
                 "Guerrero: the replacement piece's points were not modified");
    }
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// P0: the canonical composition document's host bridge.
//
// The engine codec is covered by its own suite; this proves the host wrapper
// saves and loads it, refuses malformed text atomically, and survives a real
// file round trip through the same picked-file layer the shell uses.
void upic::runGuerreroDocumentChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    upic::GuerreroDocument doc;

    guerrero::Composition c;
    c.name = "document bridge";
    c.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

    guerrero::EnvelopeCurve env;
    env.id = 1;
    env.name = "env";
    env.knots = { { 0.0, std::log2 (100.0), 1.0, 0 } };
    c.envelopes = { env };

    guerrero::SeedCurve seed;
    seed.id = 2;
    seed.name = "seed";
    seed.lowerEnvelopeId = 1;
    seed.knots = { { 0.0, std::log2 (200.0), 1.0, 0 } };
    c.seeds = { seed };

    guerrero::Thread thread;
    thread.id = 3;
    thread.name = "thread";
    thread.sourceSeedId = 2;
    thread.knots = { { 0.0, std::log2 (220.0), 1.0, 0 } };
    c.threads = { thread };

    guerrero::MusicalEvent event;
    event.id = 4;
    event.voiceId = 7;
    event.startTime = guerrero::RationalBeatTime (0, 1);
    event.duration = guerrero::RationalBeatTime (1, 4);
    event.pitch = guerrero::QuarterTonePitch { 0 };
    c.events = { event };

    guerrero::SoundMass mass;
    mass.id = 5;
    mass.threadIds = { 3 };
    mass.startTime = guerrero::RationalBeatTime (0, 1);
    mass.duration = guerrero::RationalBeatTime (4, 1);
    c.masses = { mass };

    guerrero::FormalSection section;
    section.id = 6;
    section.name = "I";
    section.startTime = guerrero::RationalBeatTime (0, 1);
    section.duration = guerrero::RationalBeatTime (4, 1);
    section.massIds = { 5 };
    section.proportions = { 1.0 };
    c.sections = { section };

    doc.setComposition (c);

    juce::String text, error;
    t.check (doc.saveToText (text, error),
             "Guerrero document: the composition saves", error);
    t.check (text.contains ("\"version\""),
             "Guerrero document: the saved text is the engine JSON");

    upic::GuerreroDocument loaded;
    t.check (loaded.loadFromText (text, error),
             "Guerrero document: the saved text loads", error);
    t.check (loaded.composition().events.size() == 1
                 && loaded.composition().masses.size() == 1
                 && loaded.composition().sections.size() == 1,
             "Guerrero document: the round trip keeps the composition");

    t.check (loaded.composition().envelopes.front().id == 1
                 && loaded.composition().seeds.front().id == 2
                 && loaded.composition().threads.front().id == 3,
             "Guerrero document: stable curve ids survive the round trip");
    t.check (loaded.composition().events.front().id == 4
                 && loaded.composition().masses.front().id == 5
                 && loaded.composition().sections.front().id == 6,
             "Guerrero document: stable event/mass/section ids survive");
    t.check (loaded.composition().threads.front().revision
                 == c.threads.front().revision,
             "Guerrero document: object revisions survive the round trip");

    upic::GuerreroDocument historyDoc;
    guerrero::Composition first;
    first.name = "first";
    first.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

    historyDoc.setComposition (first);
    const auto firstRevision = historyDoc.revision();

    guerrero::Composition second = first;
    second.name = "second";
    historyDoc.setComposition (second);

    t.check (historyDoc.revision() > firstRevision
                 && historyDoc.canUndo() && ! historyDoc.canRedo(),
             "Guerrero document: a commit advances the revision and the history");
    t.check (historyDoc.undo() && historyDoc.composition().name == "first"
                 && historyDoc.canRedo(),
             "Guerrero document: undo restores the previous composition");
    t.check (historyDoc.redo() && historyDoc.composition().name == "second",
             "Guerrero document: redo restores the later composition");

    // P2: labels and the validated in-place commit path. The composition
    // laboratory's panels mutate the shared document and then commit it.
    {
        upic::GuerreroDocument labDoc;
        guerrero::Composition base;
        base.name = "lab base";
        base.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

        labDoc.setComposition (base, "New composition");
        t.check (labDoc.hasDocument()
                     && ! labDoc.canUndo() && ! labDoc.canRedo()
                     && labDoc.undoCount() == 0
                     && labDoc.nextUndoLabel().empty(),
                 "Guerrero document: creating a document is not an undo step");

        const auto baseIdentity = labDoc.identity();
        const auto baseRevision = labDoc.revision();

        // A panel mutates composition() in place and commits it with a label.
        labDoc.composition().name = "lab edited";
        std::string editError;
        t.check (labDoc.commitEdited ("Generate X", editError)
                     && labDoc.composition().name == "lab edited"
                     && labDoc.revision() == baseRevision + 1
                     && labDoc.identity() != baseIdentity
                     && labDoc.undoCount() == 1
                     && labDoc.nextUndoLabel() == "Generate X",
                 "Guerrero document: a labelled in-place edit is one revision",
                 juce::String (editError));

        // An invalid in-place edit is refused and the committed state returns.
        guerrero::MusicalEvent duplicate;
        duplicate.id = 1;
        duplicate.voiceId = 1;
        duplicate.startTime = guerrero::RationalBeatTime (0, 1);
        duplicate.duration = guerrero::RationalBeatTime (1, 4);
        duplicate.pitch = guerrero::QuarterTonePitch { 0 };
        labDoc.composition().events.push_back (duplicate);
        labDoc.composition().events.push_back (duplicate);
        const auto editedRevision = labDoc.revision();
        const auto editedIdentity = labDoc.identity();
        editError.clear();
        t.check (! labDoc.commitEdited ("Broken edit", editError)
                     && ! editError.empty()
                     && labDoc.composition().name == "lab edited"
                     && labDoc.composition().events.empty()
                     && labDoc.revision() == editedRevision
                     && labDoc.identity() == editedIdentity
                     && labDoc.undoCount() == 1
                     && labDoc.nextUndoLabel() == "Generate X",
                 "Guerrero document: an invalid in-place edit rolls back",
                 juce::String (editError));

        std::string undoneLabel;
        t.check (labDoc.undo (undoneLabel)
                     && undoneLabel == "Generate X"
                     && labDoc.composition().name == "lab base"
                     && labDoc.identity() == baseIdentity
                     && labDoc.revision() == baseRevision
                     && labDoc.canRedo()
                     && labDoc.nextRedoLabel() == "Generate X",
                 "Guerrero document: undo reports the label and restores identity");

        std::string redoneLabel;
        t.check (labDoc.redo (redoneLabel)
                     && redoneLabel == "Generate X"
                     && labDoc.identity() != baseIdentity
                     && labDoc.composition().name == "lab edited",
                 "Guerrero document: redo reports the label");
    }

    // P2: the shared history is bounded at 40 undo steps.
    {
        upic::GuerreroDocument capped;
        guerrero::Composition state;
        state.name = "cap";
        capped.setComposition (state, "New composition");

        for (int i = 0; i < 45; ++i)
        {
            state.name = "cap " + juce::String (i).toStdString();
            capped.setComposition (state, "Step " + juce::String (i).toStdString());
        }

        t.check (capped.undoCount() == 40 && capped.composition().name == "cap 44",
                 "Guerrero document: the history is bounded at 40 undo steps",
                 juce::String ((int) capped.undoCount()));

        int undos = 0;
        std::string lastUndone;
        while (capped.undo (lastUndone))
            ++undos;
        t.check (undos == 40 && lastUndone == "Step 5"
                     && capped.composition().name == "cap 4",
                 "Guerrero document: the oldest retained state is the bottom",
                 juce::String (undos) + " " + juce::String (lastUndone));
    }

    const auto before = loaded.composition().events.size();
    t.check (! loaded.loadFromText ("{ not a composition", error),
             "Guerrero document: malformed text is refused");
    t.check (loaded.composition().events.size() == before,
             "Guerrero document: a failed load keeps the previous document");

    auto tmp = juce::File::createTempFile (".guerrero.json");
    t.check (loaded.saveToURL (juce::URL (tmp), error),
             "Guerrero document: the composition writes to a file", error);
    upic::GuerreroDocument fromFile;
    t.check (fromFile.loadFromURL (juce::URL (tmp), error),
             "Guerrero document: the composition reads from a file", error);
    t.check (fromFile.composition().sections.size() == 1,
             "Guerrero document: the file round trip keeps the sections");
    tmp.deleteFile();
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// P0: the event scheduler's timing core.
//
// The composition's rational beats are integrated across its tempo map and
// converted to sample offsets; rests produce no command; a release and an
// attack on the same sample are ordered release-first; the command cap fails
// atomically; and the audio-thread cursor seeks and stops without allocating.
void upic::runGuerreroScheduleChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    auto note = [] (decltype (guerrero::MusicalEvent::id) id, decltype (guerrero::MusicalEvent::voiceId) voice,
                    std::int64_t startNum, std::int64_t startDen,
                    std::int64_t durNum, std::int64_t durDen,
                    bool rest, double hz)
    {
        guerrero::MusicalEvent event;
        event.id = id;
        event.voiceId = voice;
        event.startTime = guerrero::RationalBeatTime (startNum, startDen);
        event.duration = guerrero::RationalBeatTime (durNum, durDen);
        if (! rest)
            event.pitch = guerrero::QuarterTonePitch::fromHz (hz);
        return event;
    };

    guerrero::Composition c;
    c.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
    c.tempoMap.push_back ({ guerrero::RationalBeatTime (2, 1), 60.0 });
    c.events = {
        note (1, 1, 0, 1, 1, 2, false, 440.0),
        note (2, 2, 1, 1, 1, 4, true, 0.0),
        note (3, 3, 3, 1, 1, 1, false, 220.0)
    };

    upic::GuerreroScheduleOptions options;
    options.sampleRate = 1000.0;

    const auto schedule = upic::buildGuerreroSchedule (c, options);
    t.check (schedule.success, "Guerrero schedule: the composition schedules",
             schedule.error);
    t.check (schedule.rests == 1, "Guerrero schedule: a rest is counted");
    t.check (schedule.commands.size() == 4,
             "Guerrero schedule: rests produce no commands");

    if (schedule.commands.size() == 4)
    {
        t.check (schedule.commands[0].kind == upic::GuerreroCommandKind::NoteOn
                     && schedule.commands[0].sample == 0,
                 "Guerrero schedule: the first note starts at zero");
        t.check (schedule.commands[1].kind == upic::GuerreroCommandKind::NoteOff
                     && schedule.commands[1].sample == 250,
                 "Guerrero schedule: a half beat at 120 BPM is 250 samples");
        t.check (schedule.commands[2].kind == upic::GuerreroCommandKind::NoteOn
                     && schedule.commands[2].sample == 2000,
                 "Guerrero schedule: the tempo change is integrated");
        t.check (schedule.commands[3].kind == upic::GuerreroCommandKind::NoteOff
                     && schedule.commands[3].sample == 3000,
                 "Guerrero schedule: the note ends at the integrated time");
        t.check (schedule.commands[0].frequencyHz > 430.0
                     && schedule.commands[0].frequencyHz < 450.0,
                 "Guerrero schedule: the quarter-tone pitch is converted");
    }

    // A release and an attack at the same sample: the release goes first.
    guerrero::Composition crossing;
    crossing.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
    crossing.events = {
        note (10, 1, 0, 1, 1, 1, false, 440.0),
        note (11, 2, 1, 1, 1, 2, false, 440.0)
    };
    const auto ordered = upic::buildGuerreroSchedule (crossing, options);
    t.check (ordered.success && ordered.commands.size() == 4,
             "Guerrero schedule: the crossing notes schedule", ordered.error);
    if (ordered.commands.size() == 4)
    {
        t.check (ordered.commands[1].kind == upic::GuerreroCommandKind::NoteOff
                     && ordered.commands[1].sample == 500,
                 "Guerrero schedule: the first note releases at 500");
        t.check (ordered.commands[2].kind == upic::GuerreroCommandKind::NoteOn
                     && ordered.commands[2].sample == 500,
                 "Guerrero schedule: the release precedes the attack at a boundary");
    }

    // The command cap fails atomically.
    auto bounded = options;
    bounded.maxCommands = 3;
    const auto over = upic::buildGuerreroSchedule (c, bounded);
    t.check (! over.success && over.commands.empty(),
             "Guerrero schedule: the command cap fails atomically", over.error);

    // A missing tempo map is refused unless a fallback BPM is supplied.
    guerrero::Composition noTempo;
    noTempo.events = { note (20, 1, 0, 1, 1, 2, false, 440.0) };
    const auto missing = upic::buildGuerreroSchedule (noTempo, options);
    t.check (! missing.success,
             "Guerrero schedule: a missing tempo map is refused", missing.error);

    auto withFallback = options;
    withFallback.fallbackBpm = 120.0;
    const auto fallback = upic::buildGuerreroSchedule (noTempo, withFallback);
    t.check (fallback.success && fallback.commands.size() == 2
                 && fallback.commands[0].sample == 0
                 && fallback.commands[1].sample == 250,
             "Guerrero schedule: the fallback tempo is used", fallback.error);

    auto badRate = options;
    badRate.sampleRate = 0.0;
    t.check (! upic::buildGuerreroSchedule (c, badRate).success,
             "Guerrero schedule: a zero sample rate is refused");

    // The cursor seeks, advances and stops without allocating.
    if (schedule.success)
    {
        upic::GuerreroScheduleCursor cursor (schedule.commands);
        t.check (! cursor.atEnd() && cursor.peek() != nullptr
                     && cursor.peek()->kind == upic::GuerreroCommandKind::NoteOn,
                 "Guerrero schedule: the cursor starts at the first command");
        cursor.advance();
        t.check (cursor.peek() != nullptr
                     && cursor.peek()->kind == upic::GuerreroCommandKind::NoteOff,
                 "Guerrero schedule: the cursor advances");
        cursor.reset (250);
        t.check (cursor.peek() != nullptr && cursor.peek()->sample == 250,
                 "Guerrero schedule: the cursor seeks to a sample");
        cursor.stop();
        t.check (cursor.atEnd(),
                 "Guerrero schedule: stop drops the remaining commands");
    }

    // P0.2b: the audio renderer plays the command stream. The first note runs
    // from sample 0 to sample 250 at 1 kHz; its release ends by sample 300.
    {
        upic::GuerreroScheduleSnapshot snap;
        snap.generation = 1;
        snap.commands = schedule.commands;

        upic::GuerreroEventRenderer renderer;
        renderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 400);
        audio.clear();

        const bool produced = renderer.render (&snap, nullptr, true, 400,
                                               audio.getWritePointer (0),
                                               audio.getWritePointer (1));
        t.check (produced,
                 "Guerrero renderer: a scheduled note produces audio");
        t.check (audio.getMagnitude (0, 0, 200) > 0.0f,
                 "Guerrero renderer: sound before the note-off");
        t.check (audio.getMagnitude (0, 300, 100) < 0.01f,
                 "Guerrero renderer: silence after the release");
    }

    // P0.2c: when the snapshot provides the host material, the renderer uses
    // its waveform and envelope instead of the fallback sine.
    {
        ModelSnapshot bank;
        upic::Waveform wave;
        wave.id = 7;
        wave.samples = { 1.0f, -1.0f, 1.0f, -1.0f };
        bank.waveforms.push_back (wave);

        upic::Envelope envelope;
        envelope.id = 9;
        envelope.points = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
        bank.envelopes.push_back (envelope);

        upic::GuerreroScheduleSnapshot materialSnap;
        materialSnap.generation = 2;
        materialSnap.material.waveformId = 7;
        materialSnap.material.envelopeId = 9;
        materialSnap.material.mode = 0;
        materialSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer materialRenderer;
        materialRenderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 200);
        audio.clear();
        const bool produced = materialRenderer.render (
            &materialSnap, &bank, true, 200,
            audio.getWritePointer (0), audio.getWritePointer (1));

        t.check (produced && audio.getMagnitude (0, 0, 200) > 0.0f,
                 "Guerrero renderer: the host waveform and envelope are used");
    }

    // P0.2e: a per-voice override selects a different host waveform. Voice 1
    // uses the default (+1 table), voice 2 the override (-1 table); at 120 BPM
    // the notes start at samples 0 and 500.
    {
        guerrero::Composition voices;
        voices.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
        voices.events = {
            note (30, 1, 0, 1, 1, 4, false, 440.0),
            note (31, 2, 1, 1, 1, 4, false, 440.0)
        };

        const auto voiceSchedule = upic::buildGuerreroSchedule (voices, options);

        upic::GuerreroScheduleSnapshot voiceSnap;
        voiceSnap.generation = 4;
        voiceSnap.commands = voiceSchedule.commands;
        voiceSnap.material.waveformId = 7;
        voiceSnap.material.envelopeId = 9;
        voiceSnap.material.mode = 0;

        upic::GuerreroVoiceMaterial override;
        override.voiceId = 2;
        override.material.waveformId = 8;
        override.material.envelopeId = 9;
        override.material.mode = 0;
        voiceSnap.voiceMaterials.push_back (override);

        ModelSnapshot bank;
        upic::Waveform positive;
        positive.id = 7;
        positive.samples.assign (4, 1.0f);
        upic::Waveform negative;
        negative.id = 8;
        negative.samples.assign (4, -1.0f);
        bank.waveforms = { positive, negative };

        upic::Envelope envelope;
        envelope.id = 9;
        envelope.points = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
        bank.envelopes = { envelope };

        upic::GuerreroEventRenderer voiceRenderer;
        voiceRenderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 800);
        audio.clear();
        voiceRenderer.render (&voiceSnap, &bank, true, 800,
                              audio.getWritePointer (0),
                              audio.getWritePointer (1));

        t.check (voiceSchedule.success,
                 "Guerrero renderer: the per-voice composition schedules",
                 voiceSchedule.error);
        t.check (audio.getSample (0, 50) > 0.01f,
                 "Guerrero renderer: voice 1 uses the default material");
        t.check (audio.getSample (0, 550) < -0.01f,
                 "Guerrero renderer: voice 2 uses its assigned material");
    }

    // P0.2g: Sample mode reads the host slot at varispeed. The slot's impulse
    // at frame 2 reaches the output with the note's built-in attack.
    {
        upic::SampleSlot slot;
        slot.id = 5;
        slot.sampleRate = 1000.0;
        slot.refFreq = 440.0;
        auto buffer = std::make_shared<juce::AudioBuffer<float>> (1, 100);
        buffer->clear();
        buffer->setSample (0, 2, 1.0f);
        slot.data = buffer;
        slot.loopStart = 0;
        slot.loopEnd = 100;

        ModelSnapshot bank;
        bank.slots.push_back (slot);

        upic::GuerreroScheduleSnapshot sampleSnap;
        sampleSnap.generation = 5;
        sampleSnap.material.mode = 1;
        sampleSnap.material.sampleId = 5;
        sampleSnap.material.refFreq = 440.0;
        sampleSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer sampleRenderer;
        sampleRenderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 100);
        audio.clear();
        sampleRenderer.render (&sampleSnap, &bank, true, 100,
                               audio.getWritePointer (0),
                               audio.getWritePointer (1));

        t.check (audio.getMagnitude (0, 0, 100) > 0.0f,
                 "Guerrero renderer: sample material plays the host slot");
    }

    // P0.2h: PM material uses the host carrier waveform with 2-op modulation.
    {
        ModelSnapshot bank;
        upic::Waveform carrier;
        carrier.id = 7;
        carrier.makeSine();
        bank.waveforms.push_back (carrier);

        upic::Envelope envelope;
        envelope.id = 9;
        envelope.points = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
        bank.envelopes.push_back (envelope);

        upic::GuerreroScheduleSnapshot pmSnap;
        pmSnap.generation = 6;
        pmSnap.material.mode = 3;
        pmSnap.material.waveformId = 7;
        pmSnap.material.envelopeId = 9;
        pmSnap.material.pmRatio = 2.0;
        pmSnap.material.pmIndex = 1.5;
        pmSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer pmRenderer;
        pmRenderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 100);
        audio.clear();
        pmRenderer.render (&pmSnap, &bank, true, 100,
                           audio.getWritePointer (0),
                           audio.getWritePointer (1));

        t.check (audio.getMagnitude (0, 0, 100) > 0.0f,
                 "Guerrero renderer: PM material uses the host carrier");
    }

    // A Live note can start while the audio input is disconnected.
    {
        upic::GuerreroScheduleSnapshot liveSnap;
        liveSnap.generation = 7;
        liveSnap.material.mode = 2;
        liveSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer liveRenderer;
        liveRenderer.prepare (1000.0);

        juce::AudioBuffer<float> audio (2, 100);
        audio.clear();
        const bool produced = liveRenderer.render (
            &liveSnap, nullptr, true, 100,
            audio.getWritePointer (0), audio.getWritePointer (1));

        t.check (! produced && upic::exactlyEqual (audio.getMagnitude (0, 0, 100), 0.0f),
                 "Scheduled Live: a note starting without input is silent");
    }

    // Exercise the versioned entry points with an independent test oscillator.
    {
        using namespace upic::gendynbridge;
        struct TestOscillator { float frequency = 0.0f; std::uint32_t cursor = 0; };
        CAbi abi;
        abi.version = [] { return 1u; };
        abi.create = [] (double)
        {
            return reinterpret_cast<gendyn_oscillator*> (new TestOscillator());
        };
        abi.destroy = [] (gendyn_oscillator* handle) { delete reinterpret_cast<TestOscillator*> (handle); };
        abi.configure = [] (gendyn_oscillator* handle, int, float, float, float hz)
        {
            reinterpret_cast<TestOscillator*> (handle)->frequency = hz;
            return upic::exactlyEqual (hz, 450.0f) ? 1 : 0;
        };
        abi.reset = [] (gendyn_oscillator* handle, std::uint32_t seed)
        {
            reinterpret_cast<TestOscillator*> (handle)->cursor = seed;
            return 1;
        };
        abi.render = [] (gendyn_oscillator* handle, float* buffer, std::size_t count)
        {
            auto& oscillator = *reinterpret_cast<TestOscillator*> (handle);
            for (std::size_t i = 0; i < count; ++i)
                buffer[i] = (float) (oscillator.cursor++ % 128u) / 128.0f;
            return count == 64 ? 1 : 0;
        };
        auto incompatible = abi;
        incompatible.version = [] { return 2u; };
        auto incomplete = abi;
        incomplete.render = nullptr;
        t.check (! CAbiBackend::open (incompatible) && ! CAbiBackend::open (incomplete),
                 "GENDYN C ABI: incompatible versions and missing symbols are refused");
        auto backend = CAbiBackend::open (abi);
        auto oscillator = backend != nullptr ? backend->create (1000.0) : nullptr;
        bool continuous = oscillator != nullptr;
        if (oscillator != nullptr)
        {
            oscillator->setFrequency (20000.0);
            oscillator->reset (7);
            for (unsigned i = 0; i < 160; ++i)
                continuous = (upic::exactlyEqual (oscillator->nextSample(), (float) ((i + 7) % 128) / 128.0f)) && continuous;
            oscillator->reset (7);
            continuous = continuous && upic::exactlyEqual (oscillator->nextSample(), 7.0f / 128.0f);
        }
        t.check (continuous, "GENDYN C ABI: retune bounds, seeded reset and block continuity");
    }

#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
    if (schedule.success)
    {
        upic::GuerreroScheduleSnapshot snapshot;
        snapshot.generation = 1;
        snapshot.material.mode = 4;
        snapshot.commands = schedule.commands;
        upic::GuerreroEventRenderer renderer;
        renderer.prepare (1000.0);
        renderer.setGendynBackend (upic::openDevelopmentGendynBackend());
        std::array<float, 128> first {}, second {};
        renderer.render (&snapshot, nullptr, true, (int) first.size(), first.data(), nullptr);
        renderer.seek (0.0);
        renderer.render (&snapshot, nullptr, true, (int) second.size(), second.data(), nullptr);
        const auto range = std::minmax_element (first.begin(), first.end());
        t.check (renderer.hasGendynVoices() && *range.second - *range.first > 0.001f && first == second,
                 "GENDYN C ABI: the private library renders nonconstant, repeatable scheduled audio");
    }
#endif

    // G1: the GENDYN backend seam. The fake records each note's frequency and
    // seed and renders a constant, so the contract is testable without GENDYN.
    if (schedule.success)
    {
        auto fake = std::make_unique<upic::gendynbridge::FakeGendynBackend>();
        auto* recorder = fake.get();

        upic::GuerreroScheduleSnapshot gendynSnap;
        gendynSnap.generation = 21;
        gendynSnap.material.mode = 4;
        gendynSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer gendynRenderer;
        gendynRenderer.prepare (1000.0);
        t.check (recorder->created == 0,
                 "Gendyn renderer: no oscillators before the backend is set");
        gendynRenderer.setGendynBackend (std::move (fake));
        t.check (recorder->created == 64,
                 "Gendyn renderer: one oscillator per voice is created",
                 juce::String (recorder->created));

        juce::AudioBuffer<float> audio (2, 100);
        audio.clear();
        const bool produced = gendynRenderer.render (
            &gendynSnap, nullptr, true, 100,
            audio.getWritePointer (0), audio.getWritePointer (1));

        t.check (produced && audio.getMagnitude (0, 0, 100) > 0.0f,
                 "Gendyn renderer: the backend renders the note");
        t.check (! recorder->calls.empty() && recorder->calls.front().frequency > 430.0,
                 "Gendyn renderer: the note's frequency reaches the backend",
                 juce::String (recorder->calls.empty() ? 0.0 : recorder->calls.front().frequency));

        // The same schedule records the same seed on a second renderer.
        auto fake2 = std::make_unique<upic::gendynbridge::FakeGendynBackend>();
        auto* recorder2 = fake2.get();
        upic::GuerreroEventRenderer gendynRenderer2;
        gendynRenderer2.prepare (1000.0);
        gendynRenderer2.setGendynBackend (std::move (fake2));

        juce::AudioBuffer<float> audio2 (2, 100);
        audio2.clear();
        gendynRenderer2.render (&gendynSnap, nullptr, true, 100,
                                audio2.getWritePointer (0), audio2.getWritePointer (1));

        const auto seed1 = recorder->calls.empty() ? 1u : recorder->calls.front().seed;
        const auto seed2 = recorder2->calls.empty() ? 2u : recorder2->calls.front().seed;
        t.check (! recorder2->calls.empty() && ! recorder->calls.empty() && seed2 == seed1,
                 "Gendyn renderer: the seed is deterministic",
                 juce::String ((juce::int64) seed2));

        // Without a backend, mode 4 falls back to the preview sine.
        upic::GuerreroScheduleSnapshot noBackend;   // snapshots are not copyable
        noBackend.generation = 22;
        noBackend.material = gendynSnap.material;
        noBackend.commands = gendynSnap.commands;
        upic::GuerreroEventRenderer plain;
        plain.prepare (1000.0);

        juce::AudioBuffer<float> audio3 (2, 100);
        audio3.clear();
        const bool produced3 = plain.render (&noBackend, nullptr, true, 100,
                                             audio3.getWritePointer (0), audio3.getWritePointer (1));
        t.check (produced3 && audio3.getMagnitude (0, 0, 100) > 0.0f,
                 "Gendyn renderer: without a backend mode 4 falls back to the sine");

        // Stop silences the path.
        juce::AudioBuffer<float> stopped (2, 100);
        stopped.clear();
        const bool played = gendynRenderer.render (&gendynSnap, nullptr, false, 100,
                                                   stopped.getWritePointer (0),
                                                   stopped.getWritePointer (1));
        t.check (! played && stopped.getMagnitude (0, 0, 100) < 0.001f,
                 "Gendyn renderer: stop silences the backend path");
    }

    {
        constexpr int sampleCount = 256;
        constexpr double rate = 8000.0;
        std::vector<float> forward (4096, 0.5f), reverse (4096, -0.5f);
        upic::GuerreroScheduleSnapshot live;
        live.generation = 1;
        live.material.mode = 2;
        live.material.refFreq = 220.0;
        live.commands = {{0, 4096, upic::GuerreroCommandKind::NoteOn, 1, 1, 220.0, 1.0f}};

        auto renderer = std::make_unique<upic::GuerreroEventRenderer>();
        renderer->prepare (rate);
        std::array<float, sampleCount> output {};
        const auto mode = upic::LiveShifter::Mode::tape;
        const upic::LiveInputView input {forward.data(), forward.data(), (int) forward.size(), 4096, false};
        const bool produced = renderer->render (&live, nullptr, true, sampleCount,
                                                output.data(), nullptr, input, mode);
        const auto forwardSample = output.back();
        output.fill (0.0f);
        const upic::LiveInputView reversed {reverse.data(), reverse.data(), (int) reverse.size(), 4096, true};
        const bool reversedProduced = renderer->render (&live, nullptr, true, sampleCount,
                                                        output.data(), nullptr, reversed, mode);
        t.check (produced && reversedProduced && std::abs (forwardSample - 0.1f) < 1e-6f
                     && std::abs (output.back() + 0.1f) < 1e-6f,
                 "Scheduled Live: the note follows the selected forward and reversed input");
        output.fill (0.0f);
        const bool missingProduced = renderer->render (&live, nullptr, true, sampleCount,
                                                       output.data(), nullptr);
        t.check (! missingProduced && std::all_of (output.begin(), output.end(), [] (float x) { return upic::exactlyEqual (x, 0.0f); }),
                 "Scheduled Live: disconnected input is silent");
    }

    // P0.2j: the event PM voice plays the host's own chain - 2 OR 4
    // operators, the host's depth convention (radians of phase deviation)
    // and the host's index envelope - not a 2-op approximation. The checks
    // below pin the three properties that make it the host's chain:
    //   - the deeper stages change the sound (4-op is not 2-op);
    //   - with no index depth the voice is the bare carrier (the chain
    //     reduces to the carrier, as the host engine's does);
    //   - a silent index envelope silences the index, and the feedback
    //     changes the tone.
    if (schedule.success)
    {
        ModelSnapshot bank;
        upic::Waveform carrier;
        carrier.id = 7;
        carrier.makeSine();
        bank.waveforms.push_back (carrier);

        upic::Envelope envelope;
        envelope.id = 9;
        envelope.points = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
        bank.envelopes.push_back (envelope);

        // A silent index envelope: every depth is scaled to nothing.
        upic::Envelope flatZero;
        flatZero.id = 10;
        flatZero.points = { { 0.0f, 0.0f }, { 1.0f, 0.0f } };
        bank.envelopes.push_back (flatZero);

        auto render = [&schedule] (const upic::GuerreroHostMaterial& material,
                                   const ModelSnapshot& voiceBank,
                                   juce::AudioBuffer<float>& out)
        {
            upic::GuerreroScheduleSnapshot snap;
            snap.generation = 12;   // every call gets a fresh renderer
            snap.material = material;
            snap.commands = schedule.commands;

            upic::GuerreroEventRenderer renderer;
            renderer.prepare (1000.0);
            out.clear();
            renderer.render (&snap, &voiceBank, true, 100,
                             out.getWritePointer (0), out.getWritePointer (1));
        };

        auto maxDifference = [] (const juce::AudioBuffer<float>& a,
                                 const juce::AudioBuffer<float>& b)
        {
            double max = 0.0;
            for (int i = 0; i < 100; ++i)
                max = std::max (max, (double) std::abs (a.getSample (0, i)
                                                        - b.getSample (0, i)));
            return max;
        };

        upic::GuerreroHostMaterial pm;
        pm.mode = 3;
        pm.waveformId = 7;
        pm.envelopeId = 9;
        pm.pmRatio = 2.0;
        pm.pmIndex = 1.5;
        pm.pmFeedback = 0.0;
        pm.pmOps = 2;

        juce::AudioBuffer<float> twoOp (2, 100), fourOp (2, 100);
        render (pm, bank, twoOp);

        upic::GuerreroHostMaterial pm4 = pm;
        pm4.pmOps = 4;
        render (pm4, bank, fourOp);

        t.check (twoOp.getMagnitude (0, 0, 100) > 0.0f
                     && fourOp.getMagnitude (0, 0, 100) > 0.0f,
                 "Guerrero renderer: the 2-op and 4-op PM chains both sound");
        t.check (maxDifference (twoOp, fourOp) > 1.0e-4,
                 "Guerrero renderer: the 4-op chain is not the 2-op approximation");

        // A detuned chain driven through the real arc and event entry points
        // should agree after accounting for the two mixers' gain stages.
        constexpr int paritySamples = 256;
        constexpr double parityRate = 8000.0;
        upic::Page page;
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 3;
        arc.waveformId = 7;
        arc.envelopeId = 9;
        arc.intensity = 1.0f;
        arc.pmOps = 4;
        arc.pmRatio = 1.414;
        arc.pmR2 = 2.37;
        arc.pmR3 = 3.13;
        arc.pmFeedback = 0.13;
        arc.points = {{0.0, 256.0, 1.0f}, {0.5, 256.0, 1.0f}};
        page.arcs.push_back (arc);

        upic::GuerreroScheduleSnapshot detunedSchedule;
        detunedSchedule.generation = 1;
        detunedSchedule.material = pm4;
        detunedSchedule.material.pmRatio = arc.pmRatio;
        detunedSchedule.material.pmR2 = arc.pmR2;
        detunedSchedule.material.pmR3 = arc.pmR3;
        detunedSchedule.material.pmFeedback = arc.pmFeedback;
        detunedSchedule.commands.push_back ({0, 4000, upic::GuerreroCommandKind::NoteOn, 1, 1, 256.0, 1.0f});
        std::array<float, paritySamples> drawn {}, scheduled {};
        auto arcEngine = std::make_unique<UpicEngine>();
        arcEngine->prepare (parityRate, paritySamples);
        arcEngine->render (page, 0.0, bank.waveforms, bank.envelopes, bank.slots,
                           drawn.data(), nullptr, paritySamples, 1.0f);
        upic::GuerreroEventRenderer eventEngine;
        eventEngine.prepare (parityRate);
        eventEngine.render (&detunedSchedule, &bank, true, paritySamples, scheduled.data(), nullptr);
        float parityError = 0.0f, signal = 0.0f;
        for (int n = 100; n < paritySamples; ++n)
        {
            const float eventCarrier = scheduled[(size_t) n] / 0.2f;
            const float expectedArc = (float) std::tanh (eventCarrier * 0.6) * 0.9f;
            parityError = std::max (parityError, std::abs (expectedArc - drawn[(size_t) n]));
            signal = std::max (signal, std::abs (expectedArc));
        }
        t.check (parityError < 1.0e-5f && signal > 0.1f,
                 "PM path parity: drawn arcs and scheduled notes agree for a detuned chain",
                 juce::String (parityError, 8));

        // No index depth: the chain reduces to the bare carrier. The Osc
        // branch is the reference - same carrier, same note, same envelope.
        juce::AudioBuffer<float> bare (2, 100), silentChain (2, 100);
        upic::GuerreroHostMaterial osc = pm;
        osc.mode = 0;
        render (osc, bank, bare);

        upic::GuerreroHostMaterial zeroDepth = pm4;
        zeroDepth.pmIndex = 0.0;
        zeroDepth.pmI2 = 0.0;
        zeroDepth.pmI3 = 0.0;
        render (zeroDepth, bank, silentChain);

        t.check (maxDifference (bare, silentChain) < 1.0e-3,
                 "Guerrero renderer: no index depth is the bare carrier");

        // The index envelope scales the depths: a silent one leaves the
        // carrier unmodulated, the amplitude envelope (the default) does not.
        juce::AudioBuffer<float> indexMuted (2, 100);
        upic::GuerreroHostMaterial muted = pm;
        muted.pmIndexEnvId = 10;
        render (muted, bank, indexMuted);

        t.check (maxDifference (bare, indexMuted) < 1.0e-3,
                 "Guerrero renderer: a silent index envelope leaves the carrier unmodulated");
        t.check (maxDifference (twoOp, indexMuted) > 1.0e-4,
                 "Guerrero renderer: the index envelope shapes the index");

        // The feedback changes the tone (it is the top operator's feedback).
        juce::AudioBuffer<float> feedback (2, 100);
        upic::GuerreroHostMaterial fb = pm;
        fb.pmFeedback = 1.0;
        render (fb, bank, feedback);

        t.check (maxDifference (twoOp, feedback) > 1.0e-4,
                 "Guerrero renderer: the PM feedback changes the tone");
    }

    // P0.2j: the material the host publishes carries the host's own PM chain:
    // the selected PM arc's operator count and deeper stages. The toolbar's
    // ratio and index are the first stage.
    {
        auto mcOwner = std::make_unique<MainComponent>();
        auto& mc = *mcOwner;
        mc.setSize (1280, 800);

        const auto piece = juce::JSON::parse (
            "{\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":3,\"pmRatio\":2.5,\"pmIndex\":1.5,\"pmOps\":4,"
            "\"pmR2\":2.5,\"pmR3\":3.5,\"pmI2\":0.5,\"pmI3\":0.75,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]}]}]}");
        t.check (mc.loadFromVar (piece),
                 "Guerrero material: the 4-op PM piece loads");

        // A PM arc is only selectable on the PM layer - the score filters the
        // selection by the material layer, as the R5.10 checks do it.
        std::function<juce::Component* (juce::Component&, const juce::String&)> findByName =
            [&findByName] (juce::Component& child, const juce::String& n) -> juce::Component*
        {
            if (child.getName() == n) return &child;
            for (int i = 0; i < child.getNumChildComponents(); ++i)
                if (auto* r = findByName (*child.getChildComponent (i), n)) return r;
            return nullptr;
        };

        if (auto* sc = dynamic_cast<ScoreEditor*> (findByName (mc, "score")))
            sc->setLayer (3);

        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        const auto material = HostTestAccess::guerreroMaterial (mc);

        t.check (material.mode == 3 && material.pmOps == 4,
                 "Guerrero material: the selected 4-op arc is the draw voice",
                 juce::String (material.mode) + " / " + juce::String (material.pmOps));
        t.check (std::abs (material.pmR2 - 2.5) < 1.0e-9
                     && std::abs (material.pmR3 - 3.5) < 1.0e-9
                     && std::abs (material.pmI2 - 0.5) < 1.0e-9
                     && std::abs (material.pmI3 - 0.75) < 1.0e-9,
                 "Guerrero material: the deeper stages come from the selected arc");
    }

    // U9g: the bank layer names the host a material the piece can hold.
    //
    // The canvas has five materials, the host's own domain has four: a stored
    // guerreroVoiceMaterials row outside 0..3 is not clamped on the way back in, it
    // is dropped outright (Source/PieceCodec.h:507), so a voice captured while the
    // Bank layer was current used to lose its row at the next load - the piece
    // remembered the notes and forgot what they were played with. The door is
    // material_inspector::hostMaterialModeFor; this is the row that says the bank
    // goes to the host as the oscillator the bank is mixed into, while the canvas
    // stays where the arc is.
    {
        auto mcOwner = std::make_unique<MainComponent>();
        auto& mc = *mcOwner;
        mc.setSize (1280, 800);

        t.check (mc.loadFromVar (juce::JSON::parse (
                     "{\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
                     "{\"id\":1,\"mode\":5,\"addCount\":8,\"addRatioBase\":1.0,"
                     "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]}]}]}")),
                 "U9g the piece the host material is read from loads");

        // Selecting the arc pulls the host onto its layer (MainComponentModel.cpp:1920),
        // which is the route that has no tab to click yet: the card reading the arc's
        // own eight partials back is the witness that the layer really is the bank one.
        SelfTestAccess::selectArcsAndSync (mc, { 1 });
        auto* bankDial = dynamic_cast<juce::Slider*> (
            SelfTestAccess::materialControl (mc, (int) upic::material_inspector::Control::BankCount));
        const auto host = HostTestAccess::guerreroMaterial (mc);
        t.check (host.mode == 0 && SelfTestAccess::arcOnPage (mc, 1).mode == 5
                     && bankDial != nullptr && std::abs (bankDial->getValue() - 8.0) < 1.0e-9,
                 "Guerrero material: the bank layer names the host a stored material",
                 juce::String (host.mode) + " / "
                     + juce::String (SelfTestAccess::arcOnPage (mc, 1).mode) + " / "
                     + (bankDial != nullptr ? juce::String ((int) bankDial->getValue())
                                            : juce::String ("no dial")));
    }

    // P0.2d: seeking re-positions the composition timeline. The first note runs
    // at samples 0-250; a seek back to zero retriggers it, while a seek to
    // 0.5 s (sample 500) lands after the note and before the next one.
    if (schedule.success)
    {
        upic::GuerreroScheduleSnapshot seekSnap;
        seekSnap.generation = 3;
        seekSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer seekRenderer;
        seekRenderer.prepare (1000.0);

        juce::AudioBuffer<float> first (2, 100);
        first.clear();
        seekRenderer.render (&seekSnap, nullptr, true, 100,
                             first.getWritePointer (0), first.getWritePointer (1));

        seekRenderer.seek (0.0);
        juce::AudioBuffer<float> again (2, 100);
        again.clear();
        const bool replayed = seekRenderer.render (
            &seekSnap, nullptr, true, 100,
            again.getWritePointer (0), again.getWritePointer (1));
        t.check (replayed && again.getMagnitude (0, 0, 100) > 0.0f,
                 "Guerrero schedule: seeking to zero restarts the note");

        seekRenderer.seek (0.5);
        juce::AudioBuffer<float> later (2, 100);
        later.clear();
        const bool silent = seekRenderer.render (
            &seekSnap, nullptr, true, 100,
            later.getWritePointer (0), later.getWritePointer (1));
        t.check (! silent && later.getMagnitude (0, 0, 100) < 0.001f,
                 "Guerrero schedule: seeking past the note is silent");
    }

    // P3: a fresh Play resumes at the transport position, not the
    // composition's beat zero. The first note runs at samples 0-250; play past
    // it, stop, then Play again without a seek: the note must not replay.
    if (schedule.success)
    {
        upic::GuerreroScheduleSnapshot resumeSnap;
        resumeSnap.generation = 4;
        resumeSnap.commands = schedule.commands;

        upic::GuerreroEventRenderer resumeRenderer;
        resumeRenderer.prepare (1000.0);

        juce::AudioBuffer<float> run (2, 600);
        run.clear();
        resumeRenderer.render (&resumeSnap, nullptr, true, 600,
                               run.getWritePointer (0), run.getWritePointer (1));

        juce::AudioBuffer<float> stopped (2, 100);
        stopped.clear();
        resumeRenderer.render (&resumeSnap, nullptr, false, 100,
                               stopped.getWritePointer (0), stopped.getWritePointer (1));

        juce::AudioBuffer<float> resumed (2, 100);
        resumed.clear();
        const bool resumedSound = resumeRenderer.render (
            &resumeSnap, nullptr, true, 100,
            resumed.getWritePointer (0), resumed.getWritePointer (1));
        t.check (! resumedSound && resumed.getMagnitude (0, 0, 100) < 0.001f,
                 "Guerrero schedule: a fresh Play resumes at the transport position",
                 juce::String (resumed.getMagnitude (0, 0, 100)));
    }

    // P0.2f: the transport wrap predicate that re-starts the composition.
    t.check (upic::guerreroTransportWrapped (0, 0, 5.0, 0.0, 1.0),
             "Guerrero schedule: a forward playhead reset is a wrap");
    t.check (! upic::guerreroTransportWrapped (0, 0, 5.0, 5.1, 1.0),
             "Guerrero schedule: an ordinary advance is not a wrap");
    t.check (upic::guerreroTransportWrapped (0, 1, 5.0, 0.0, 1.0),
             "Guerrero schedule: a page change is a wrap");
    t.check (! upic::guerreroTransportWrapped (0, 0, 5.0, 4.9, -1.0),
             "Guerrero schedule: reverse motion is not a wrap");

    // P0.2b: the host audio block consumes the published schedule.
    {
        auto mcOwner = std::make_unique<MainComponent>();
        auto& mc = *mcOwner;
        mc.prepareToPlay (256, 1000.0);
        HostTestAccess::setGuerreroComposition (mc, crossing);
        SelfTestAccess::clickPlay (mc);

        juce::AudioBuffer<float> audio (2, 256);
        audio.clear();
        juce::AudioSourceChannelInfo info (&audio, 0, 256);
        mc.getNextAudioBlock (info);

        t.check (audio.getMagnitude (0, 0, 256) > 0.0f,
                 "Guerrero renderer: the host audio block plays the schedule");

        // P3: Space is the play/stop shortcut.
        t.check (mc.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))
                     && SelfTestAccess::stopPending (mc),
                 "Transport: Space stops the play");
        t.check (mc.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey))
                     && SelfTestAccess::isPlaying (mc) && ! SelfTestAccess::stopPending (mc),
                 "Transport: Space resumes the play");
    }
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// P0.1b: project composition threads into host arcs.
//
// The projection converts beat time through the tempo map and log2 pitch to
// Hz, then uses the host's existing one-transaction import path. A thread that
// reaches outside the page is refused rather than clipped; undo removes the
// projected arcs.
void upic::runGuerreroProjectionChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    guerrero::Composition c;
    c.name = "projection";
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

    const auto projected = upic::projectCompositionThreads (c, 8.0);
    t.check (projected.success && projected.arcs.size() == 1,
             "Guerrero projection: one thread becomes one arc", projected.error);

    if (projected.arcs.size() == 1)
    {
        const auto& arc = projected.arcs.front();
        t.check (arc.points.size() == 2,
                 "Guerrero projection: the arc keeps the thread's points");
        t.check (std::abs (arc.points.front().t) < 1.0e-9
                     && std::abs (arc.points.back().t - 1.0) < 1.0e-9,
                 "Guerrero projection: beats become seconds through the tempo map");
        t.check (std::abs (arc.points.front().freq - 220.0) < 0.5
                     && std::abs (arc.points.back().freq - 440.0) < 0.5,
                 "Guerrero projection: log2 pitch becomes Hz");
    }

    const auto tooShort = upic::projectCompositionThreads (c, 0.5);
    t.check (! tooShort.success && tooShort.skipped == 1,
             "Guerrero projection: a thread outside the page is refused");

    // P0.1c: the realized form projects through the sound mass and formal
    // section. The thread spans 0-2 beats; the mass/section window is 0-4 beats.
    guerrero::SoundMass mass;
    mass.id = 10;
    mass.threadIds = { 3 };
    mass.startTime = guerrero::RationalBeatTime (0, 1);
    mass.duration = guerrero::RationalBeatTime (4, 1);
    c.masses = { mass };

    guerrero::FormalSection section;
    section.id = 11;
    section.startTime = guerrero::RationalBeatTime (0, 1);
    section.duration = guerrero::RationalBeatTime (4, 1);
    section.massIds = { 10 };
    c.sections = { section };

    const auto form = upic::projectCompositionForm (c, 8.0);
    t.check (form.success && form.arcs.size() == 1,
             "Guerrero projection: a formal section projects its realized parts",
             form.error);

    if (form.arcs.size() == 1)
        t.check (form.arcs.front().points.size() >= 2,
                 "Guerrero projection: the realized part keeps its geometry");

    // P0.1d: discrete events become short constant-pitch arcs; rests are
    // omitted and counted.
    guerrero::MusicalEvent noteEvent;
    noteEvent.id = 20;
    noteEvent.voiceId = 1;
    noteEvent.startTime = guerrero::RationalBeatTime (0, 1);
    noteEvent.duration = guerrero::RationalBeatTime (1, 2);
    noteEvent.pitch = guerrero::QuarterTonePitch::fromHz (440.0);

    guerrero::MusicalEvent restEvent;
    restEvent.id = 21;
    restEvent.voiceId = 1;
    restEvent.startTime = guerrero::RationalBeatTime (1, 1);
    restEvent.duration = guerrero::RationalBeatTime (1, 2);
    c.events = { noteEvent, restEvent };

    const auto events = upic::projectCompositionEvents (c, 8.0);
    t.check (events.success && events.arcs.size() == 1
                 && events.projectedNotes == 1 && events.rests == 1,
             "Guerrero projection: a note becomes an arc and a rest is counted",
             events.error);

    if (events.arcs.size() == 1)
    {
        const auto& arc = events.arcs.front();
        t.check (arc.points.size() == 2
                     && std::abs (arc.points.back().t - 0.25) < 1.0e-9,
                 "Guerrero projection: the note arc spans its rational duration");
    }



    auto mcOwner = std::make_unique<MainComponent>();
    auto& mc = *mcOwner;
    mc.setSize (1280, 800);
    HostTestAccess::setGuerreroComposition (mc, c);

    // The composition has two events, one of them a rest; the score overlay
    // shows the one sounded event.
    t.check (SelfTestAccess::scoreEditor (mc).guerreroEventMarkerCountForTest() == 1,
             "Guerrero projection: the score shows the composition's event layer",
             juce::String (SelfTestAccess::scoreEditor (mc).guerreroEventMarkerCountForTest()));

    auto arcCount = [&mc]() -> int
    {
        const juce::var piece = mc.pieceToVar();
        if (auto* root = piece.getDynamicObject())
            if (auto* pages = root->getProperty ("pages").getArray())
                if (pages->size() > 0)
                    if (auto* page = pages->getReference (0).getDynamicObject())
                        if (auto* arcs = page->getProperty ("arcs").getArray())
                            return arcs->size();
        return 0;
    };

    const int before = arcCount();
    const int added = HostTestAccess::projectGuerreroComposition (mc);
    t.check (added == 1,
             "Guerrero projection: the host inserts the thread arc");
    t.check (arcCount() == before + 1,
             "Guerrero projection: the page gains one arc");

    mc.undo();
    t.check (arcCount() == before,
             "Guerrero projection: undo removes the projected arc");

    const int formBase = arcCount();
    const int formAdded = HostTestAccess::projectGuerreroForm (mc);
    t.check (formAdded == 1,
             "Guerrero projection: the host inserts the realized form");
    t.check (arcCount() == formBase + 1,
             "Guerrero projection: the form adds one arc");

    mc.undo();
    t.check (arcCount() == formBase,
             "Guerrero projection: undo removes the projected form");

    const int eventBase = arcCount();
    const int eventAdded = HostTestAccess::projectGuerreroEvents (mc);
    t.check (eventAdded == 1,
             "Guerrero projection: the host inserts the note arc");
    t.check (arcCount() == eventBase + 1,
             "Guerrero projection: the event adds one arc");

    mc.undo();
    t.check (arcCount() == eventBase,
             "Guerrero projection: undo removes the projected event");

    // --- P0.1g: the stale state of a projection ----------------------------
    // The identity of a document is its CONTENT, so the same content has the
    // same identity and an undo brings the identity back. That is what makes
    // a projection fresh again after an undo.
    {
        upic::GuerreroDocument identityDoc;
        guerrero::Composition first;
        first.name = "first";
        first.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

        identityDoc.setComposition (first);
        const auto firstIdentity = identityDoc.identity();
        t.check (firstIdentity != 0,
                 "Guerrero document: a document has an identity");

        guerrero::Composition same = first;
        identityDoc.setComposition (same);
        t.check (identityDoc.identity() == firstIdentity,
                 "Guerrero document: the same content has the same identity");

        guerrero::Composition other = first;
        other.name = "other";
        identityDoc.setComposition (other);
        t.check (identityDoc.identity() != firstIdentity,
                 "Guerrero document: a different content has a different identity");

        identityDoc.undo();
        t.check (identityDoc.identity() == firstIdentity,
                 "Guerrero document: an undo brings the identity back");
    }

    // --- P0.1g: the V8 layer fields participate in the identity ------------
    // Chords, meters, phrases, segments, the second layer, rhythm grids and
    // reduction records are content; changing any of them must change the
    // identity, otherwise a stale projection could be reused.
    {
        guerrero::Composition base;
        base.name = "layers";
        guerrero::MusicalEvent event;
        event.id = 1;
        event.voiceId = 1;
        event.startTime = guerrero::RationalBeatTime (0, 1);
        event.duration = guerrero::RationalBeatTime (1, 1);
        event.pitch = guerrero::QuarterTonePitch{60};
        event.dynamics = 0.8;
        base.events = {event};

        upic::GuerreroDocument doc;
        doc.setComposition (base);
        const auto baseIdentity = doc.identity();

        auto differs = [&] (const guerrero::Composition& variant, const char* what)
        {
            doc.setComposition (variant);
            t.check (doc.identity() != baseIdentity, what);
        };

        auto chord = base;
        chord.events[0].chord = {guerrero::QuarterTonePitch{64}};
        differs (chord, "Guerrero identity: a chord changes the identity");

        auto meters = base;
        meters.meters = {{0, 3, 4}};
        differs (meters, "Guerrero identity: a meter changes the identity");

        auto phrases = base;
        phrases.phrases = {{1, guerrero::PhraseKind::Architectural, "A", 0, 1}};
        differs (phrases, "Guerrero identity: a phrase changes the identity");

        auto segments = base;
        guerrero::Segmentation segment;
        segment.id = 1;
        segment.name = "s";
        segment.sourceStart = guerrero::RationalBeatTime (0, 1);
        segment.sourceDuration = guerrero::RationalBeatTime (1, 1);
        segment.destinationStart = guerrero::RationalBeatTime (0, 1);
        segment.destinationDuration = guerrero::RationalBeatTime (1, 1);
        segment.slotCount = 16;
        segments.segmentations = {segment};
        differs (segments, "Guerrero identity: a segment changes the identity");

        auto secondLayer = base;
        secondLayer.secondLayer = {event};
        differs (secondLayer, "Guerrero identity: the second layer changes the identity");

        auto grids = base;
        guerrero::RhythmGrid grid;
        grid.voiceId = 1;
        grid.measures = {{0, {4, 4, 4, 4}}};
        grids.rhythmGrids = {grid};
        differs (grids, "Guerrero identity: a rhythm grid changes the identity");

        auto reductions = base;
        guerrero::ReductionRecord record;
        record.id = 1;
        record.name = "r";
        record.kind = guerrero::ReductionKind::Basins;
        record.sourceEvents = 1;
        record.resultEvents = 1;
        record.targetVoices = 1;
        record.factor = 0.5;
        record.outputHash = 1;
        reductions.reductions = {record};
        differs (reductions, "Guerrero identity: a reduction changes the identity");
        auto selectedReductions = reductions;
        selectedReductions.reductions[0].selectionStart =
            guerrero::RationalBeatTime (1, 1);
        selectedReductions.reductions[0].selectionEnd =
            guerrero::RationalBeatTime (3, 1);
        doc.setComposition (reductions);
        const auto plainReductionIdentity = doc.identity();
        doc.setComposition (selectedReductions);
        t.check (doc.identity() != plainReductionIdentity,
                 "Guerrero identity: a reduction selection range changes the identity");
        const auto reductionSummary =
            upic::GuerreroWorkbench::layersSummary (selectedReductions);
        t.check (reductionSummary.contains ("selection 1.00..3.00"),
                 "Guerrero layers: the summary shows the reduction selection range");

        auto modulations = base;
        guerrero::ModulationRecord modulation;
        modulation.id = 1;
        modulation.name = "m";
        modulation.operation = "transpose-pitch";
        modulation.sourceEvents = 1;
        modulation.changedEvents = 1;
        modulation.resultEvents = 1;
        modulation.amount = 2;
        modulation.outputHash = 1;
        modulations.modulations = {modulation};
        differs (modulations, "Guerrero identity: a modulation changes the identity");
        doc.setComposition (modulations);
        const auto plainModulationIdentity = doc.identity();
        auto richModulation = modulations;
        richModulation.modulations[0].palette = {0, 3, 5};
        doc.setComposition (richModulation);
        t.check (doc.identity() != plainModulationIdentity,
                 "Guerrero identity: a modulation palette changes the identity");
        richModulation.modulations[0].seed = 42;
        doc.setComposition (richModulation);
        t.check (doc.identity() != plainModulationIdentity,
                 "Guerrero identity: a modulation seed changes the identity");
        richModulation.modulations[0].resampleSteps = 8;
        richModulation.modulations[0].splineKind = "catmull-rom";
        richModulation.modulations[0].tension = 0.25;
        doc.setComposition (richModulation);
        t.check (doc.identity() != plainModulationIdentity,
                 "Guerrero identity: modulation spline fields change the identity");
        const auto richModulationSummary =
            upic::GuerreroWorkbench::layersSummary (richModulation);
        t.check (richModulationSummary.contains (" palette 0 3 5")
                     && richModulationSummary.contains (" seed 42")
                     && richModulationSummary.contains (" steps 8")
                     && richModulationSummary.contains (" catmull-rom")
                     && richModulationSummary.contains (" tension 0.25"),
                 "Guerrero layers: the summary shows the modulation palette, seed and spline fields");

        const auto meterSummary = upic::GuerreroWorkbench::layersSummary (meters);
        t.check (meterSummary.contains ("Meters") && meterSummary.contains ("3/4"),
                 "Guerrero layers: the summary shows the meters");
        const auto segmentSummary = upic::GuerreroWorkbench::layersSummary (segments);
        t.check (segmentSummary.contains ("Segments")
                     && segmentSummary.contains ("16 slots"),
                 "Guerrero layers: the summary shows the segments");
        const auto chordSummary = upic::GuerreroWorkbench::layersSummary (chord);
        t.check (chordSummary.contains ("event 1: 60 + 64"),
                 "Guerrero layers: the summary shows the chords");
        const auto modulationSummary =
            upic::GuerreroWorkbench::layersSummary (modulations);
        t.check (modulationSummary.contains ("Modulations")
                     && modulationSummary.contains ("transpose-pitch"),
                 "Guerrero layers: the summary shows the modulations");
    }

    // --- the Layers tab is editable ----------------------------------------
    {
        upic::GuerreroDocument doc;
        guerrero::Composition seedValue;
        seedValue.name = "layer edits";
        doc.setComposition (seedValue);

        upic::GuerreroWorkbench wb;
        wb.setDocument (&doc);
        juce::String error;

        t.check (wb.applyMeters ("1 3 4", error)
                     && doc.composition().meters.size() == 1
                     && doc.composition().meters[0].measure == 0
                     && doc.composition().meters[0].numerator == 3,
                 "Guerrero layers: the meters editor applies", error);

        t.check (wb.applyPhrases ("1 articulation 1 2 A", error)
                     && doc.composition().phrases.size() == 1
                     && doc.composition().phrases[0].kind
                            == guerrero::PhraseKind::Articulation
                     && doc.composition().phrases[0].startMeasure == 0
                     && doc.composition().phrases[0].endMeasure == 2
                     && doc.composition().phrases[0].name == "A",
                 "Guerrero layers: the phrases editor applies", error);

        t.check (wb.applyGrids ("1 1 4 4 4", error)
                     && doc.composition().rhythmGrids.size() == 1
                     && doc.composition().rhythmGrids[0].voiceId == 1
                     && doc.composition().rhythmGrids[0].measures.size() == 1
                     && doc.composition().rhythmGrids[0].measures[0]
                            .subdivisions.size() == 3,
                 "Guerrero layers: the grids editor applies", error);

        t.check (wb.applySegments ("1 fold proportional 16 0 2 4 2 1", error)
                     && doc.composition().segmentations.size() == 1
                     && doc.composition().segmentations[0].slotCount == 16
                     && doc.composition().segmentations[0].destinationStart
                            == guerrero::RationalBeatTime (4, 1)
                     && doc.composition().segmentations[0].sourceVoices.size() == 1,
                 "Guerrero layers: the segments editor applies", error);

        t.check (wb.addEvent ("0 1 60 0.8 0 0 64 67", error)
                     && doc.composition().events.size() == 1
                     && doc.composition().events[0].chord.size() == 2
                     && doc.composition().events[0].chord[0].value == 64
                     && doc.composition().events[0].chord[1].value == 67,
                 "Guerrero layers: the event editor accepts a chord", error);

        auto withLayers = doc.composition();
        withLayers.secondLayer = {withLayers.events[0]};
        guerrero::ReductionRecord record;
        record.id = 1;
        record.name = "r";
        record.kind = guerrero::ReductionKind::Basins;
        record.sourceEvents = 1;
        record.resultEvents = 1;
        withLayers.reductions = {record};
        doc.setComposition (withLayers);
        {
            // An unchanged segment definition keeps its poured-event ownership;
            // a redefined one starts without it; clearing the layer clears it.
            auto owned = withLayers;
            owned.segmentations[0].pouredEventIds = {owned.secondLayer[0].id};
            doc.setComposition (owned);
            t.check (wb.applySegments ("1 fold proportional 16 0 2 4 2 1", error)
                         && doc.composition().segmentations.size() == 1
                         && doc.composition().segmentations[0].pouredEventIds.size()
                                == 1,
                     "Guerrero layers: an unchanged segment keeps its poured ownership",
                     error);
            t.check (wb.applySegments ("1 fold proportional 8 0 2 4 2 1", error)
                         && doc.composition().segmentations.size() == 1
                         && doc.composition().segmentations[0].pouredEventIds.empty(),
                     "Guerrero layers: a redefined segment drops its poured ownership",
                     error);
            auto encapsulated = owned;
            auto& folded = encapsulated.segmentations.front();
            folded.name = "fold over";
            folded.encapsulationSource = guerrero::EncapsulationSource::SecondLayer;
            folded.destinationDuration = guerrero::RationalBeatTime (1, 7);
            doc.setComposition (encapsulated);
            t.check (wb.applySegments ("1 fold_over proportional 16 0.000000 2.000000 4.000000 0.142857 1",
                                       error)
                         && doc.composition().segmentations.front().encapsulationSource
                             == guerrero::EncapsulationSource::SecondLayer
                         && doc.composition().segmentations.front().destinationDuration
                             == guerrero::RationalBeatTime (1, 7)
                         && doc.composition().segmentations.front().pouredEventIds
                             == folded.pouredEventIds
                         && doc.composition().segmentations.front().name == folded.name,
                     "Guerrero layers: applying the segment table preserves exact encapsulations", error);
            t.check (! wb.applySegments ("", error)
                         && doc.composition().segmentations.size() == 1,
                     "Guerrero layers: encapsulation removal stays in the Lab", error);
            doc.setComposition (owned);
        }
        t.check (wb.clearSecondLayer (error)
                     && doc.composition().secondLayer.empty()
                     && doc.composition().segmentations[0].pouredEventIds.empty(),
                 "Guerrero layers: the second layer clears", error);
        t.check (wb.clearReductions (error)
                     && doc.composition().reductions.empty(),
                 "Guerrero layers: the reductions clear", error);
    }

    // The arcs remember the document they were projected from, the binding
    // survives a save, and a changed document makes the projection stale.
    {
        // The binding of the first BOUND arc of the first page, read back
        // from the saved piece. The page may hold other arcs (the ones the
        // host starts with), so the bound one is looked for.
        auto bindingOfFirstArc = [] (const juce::var& piece,
                                     upic::GuerreroDocumentBinding& out) -> bool
        {
            if (auto* root = piece.getDynamicObject())
                if (auto* pages = root->getProperty ("pages").getArray())
                    if (pages->size() > 0)
                    {
                        const auto page = pages->getReference (0);
                        const auto arcs = page.getProperty ("arcs", juce::var());
                        if (auto* arr = arcs.getArray())
                            for (int i = 0; i < arr->size(); ++i)
                            {
                                const auto arc = (*arr)[i];
                                const auto doc = arc.getProperty ("guerreroDoc", juce::var());
                                const auto b = upic::guerreroio::bindingFromVar (doc);
                                if (b.bound) { out = b; return true; }
                            }
                    }
            return false;
        };



        auto staleMcOwner = std::make_unique<MainComponent>();
        auto& staleMc = *staleMcOwner;
        staleMc.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (staleMc, c);

        t.check (HostTestAccess::projectGuerreroComposition (staleMc) == 1,
                 "Guerrero stale: the projection is inserted");

        upic::GuerreroDocumentBinding binding;
        {
            const juce::var piece = staleMc.pieceToVar();
            t.check (bindingOfFirstArc (piece, binding) && binding.bound,
                     "Guerrero stale: the projected arc is bound to the document");
            t.check (binding.projection == (int) upic::GuerreroProjectionKind::threads,
                     "Guerrero stale: the binding says which projection made the arc",
                     juce::String (binding.projection));
        }

        t.check (staleMc.staleGuerreroArcCount() == 0,
                 "Guerrero stale: a fresh projection is not stale",
                 juce::String (staleMc.staleGuerreroArcCount()));

        // a changed document makes the projection stale
        guerrero::Composition changed = c;
        changed.name = "changed";
        HostTestAccess::setGuerreroComposition (staleMc, changed);

        t.check (staleMc.staleGuerreroArcCount() == 1,
                 "Guerrero stale: a changed document makes the projection stale",
                 juce::String (staleMc.staleGuerreroArcCount()));

        // the binding survives a save and a load
        {
            const juce::var piece = staleMc.pieceToVar();
            upic::GuerreroDocumentBinding readBack;
            t.check (bindingOfFirstArc (piece, readBack) && readBack.bound
                         && readBack.documentIdentity == binding.documentIdentity
                         && readBack.pageId == HostTestAccess::page (staleMc).id
                         && upic::exactlyEqual (readBack.pageDurationSec, HostTestAccess::page (staleMc).durationSec),
                     "Guerrero stale: the document and page binding survive the save");
            auto legacy = upic::guerreroio::bindingToVar (readBack);
            legacy.getDynamicObject()->removeProperty ("pageId");
            legacy.getDynamicObject()->removeProperty ("pageDuration");
            const auto imported = upic::guerreroio::bindingFromVar (legacy);
            t.check (imported.bound && imported.documentIdentity == binding.documentIdentity
                         && imported.pageId == 0 && upic::exactlyEqual (imported.pageDurationSec, 0.0),
                     "Guerrero stale: a legacy binding retains its document link");
        }

        // the re-bake: the stale arc goes and the projection is made again
        const int beforeBake = SelfTestAccess::pageArcCount (staleMc, SelfTestAccess::currentPage (staleMc));
        staleMc.rebakeGuerreroDocument();
        t.check (staleMc.staleGuerreroArcCount() == 0,
                 "Guerrero stale: the re-bake makes the projection fresh again",
                 juce::String (staleMc.staleGuerreroArcCount()));
        t.check (SelfTestAccess::pageArcCount (staleMc, SelfTestAccess::currentPage (staleMc)) == beforeBake,
                 "Guerrero stale: the re-bake replaces the stale arc",
                 juce::String (SelfTestAccess::pageArcCount (staleMc, SelfTestAccess::currentPage (staleMc))));

        // the re-bake is one undo step
        staleMc.undo();
        t.check (staleMc.staleGuerreroArcCount() == 1,
                 "Guerrero stale: one undo brings the stale arc back",
                 juce::String (staleMc.staleGuerreroArcCount()));
    }

    {
        auto host = std::make_unique<MainComponent> (true);
        host->setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (*host, c);
        std::function<juce::Component* (juce::Component&, const char*)> find = [&find] (auto& root, const char* name)
            -> juce::Component*
        {
            if (root.getName() == name)
                return &root;
            for (auto* child : root.getChildren())
                if (auto* match = find (*child, name))
                    return match;
            return nullptr;
        };
        auto* addPage = dynamic_cast<juce::Button*> (find (*host, "pageAddBtn"));
        auto* duplicatePage = dynamic_cast<juce::Button*> (find (*host, "pageDupBtn"));
        auto* duration = dynamic_cast<juce::Slider*> (find (*host, "durSlider"));
        auto* pageBox = dynamic_cast<juce::ComboBox*> (find (*host, "pageBox"));
        t.check (addPage != nullptr && duplicatePage != nullptr && duration != nullptr && pageBox != nullptr,
                 "Guerrero multi-page re-bake: page and duration controls are available");
        if (addPage != nullptr && duplicatePage != nullptr && duration != nullptr && pageBox != nullptr)
        {
            const bool first = HostTestAccess::projectGuerreroComposition (*host) == 1;
            duplicatePage->onClick();
            t.check (first && HostTestAccess::page (*host, 0).id != HostTestAccess::page (*host, 1).id
                         && host->staleGuerreroArcCount() == 1,
                     "Guerrero multi-page re-bake: a copied projection is stale on its new page");
            host->rebakeGuerreroDocument();
            t.check (host->staleGuerreroArcCount() == 0,
                     "Guerrero multi-page re-bake: baking a copy binds it to its own page");

            duration->setValue (duration->getValue() + 1.0, juce::sendNotificationSync);
            t.check (host->staleGuerreroArcCount() == 1,
                     "Guerrero multi-page re-bake: the duration control marks only its page stale");
            addPage->onClick();
            const auto blankPageId = HostTestAccess::page (*host).id;
            auto changed = c;
            changed.name = "two pages stale";
            HostTestAccess::setGuerreroComposition (*host, changed);
            t.check (host->staleGuerreroArcCount() == 2 && HostTestAccess::page (*host).arcs.empty(),
                     "Guerrero multi-page re-bake: both stale projections are counted from a blank page");
            host->rebakeGuerreroDocument();
            t.check (host->staleGuerreroArcCount() == 0
                         && HostTestAccess::page (*host).id == blankPageId
                         && HostTestAccess::page (*host).arcs.empty(),
                     "Guerrero multi-page re-bake: both pages re-bake without leaving the selected blank page");

            host->undo();
            t.check (host->staleGuerreroArcCount() == 2,
                     "Guerrero multi-page re-bake: one undo restores both stale projections");
            host->redo();
            t.check (host->staleGuerreroArcCount() == 0,
                     "Guerrero multi-page re-bake: one redo refreshes both projections");

            pageBox->setSelectedId (2, juce::sendNotificationSync);
            const auto& page = HostTestAccess::page (*host);
            const auto stamped = std::find_if (page.arcs.begin(), page.arcs.end(), [&page] (const auto& arc)
            {
                return arc.documentBinding.bound && arc.documentBinding.pageId == page.id
                    && upic::exactlyEqual (arc.documentBinding.pageDurationSec, page.durationSec);
            });
            t.check (stamped != page.arcs.end(),
                     "Guerrero multi-page re-bake: the refreshed arc records its page and edited duration");
        }
    }

    {
        const juce::TemporaryFile temp (".upic-piece-guerrero");
        const auto root = temp.getFile();
        const auto created = root.createDirectory();
        t.check (created.wasOk(), "Guerrero piece file: temporary fixture directory is available");
        if (created.wasOk())
        {
            auto host = std::make_unique<MainComponent> (true);
            host->setSize (1280, 800);
            const auto open = [&host] (const juce::File& path)
            {
                return HostTestAccess::loadFromURL (*host, juce::URL (path));
            };
            const auto sidecarName = [] (const juce::File& path)
            {
                return juce::JSON::parse (path.loadFileAsString()).getProperty ("guerreroComposition", {})
                    .getProperty ("file", {}).toString();
            };
            const auto a = root.getChildFile ("a.upic.json");
            const auto b = root.getChildFile ("b.upic.json");
            const auto copy = root.getChildFile ("copy.upic.json");
            const auto renamed = root.getChildFile ("renamed.upic.json");
            const auto legacy = root.getChildFile ("legacy.upic.json");
            HostTestAccess::setGuerreroComposition (*host, c);
            const auto identityA = HostTestAccess::guerreroDocument (*host).identity();
            const bool projectedA = HostTestAccess::projectGuerreroComposition (*host) == 1;
            const bool savedA = host->savePieceToFile (a);
            const auto nameA = sidecarName (a);
            const auto sidecarA = root.getChildFile (nameA);
            t.check (projectedA && savedA && nameA.isNotEmpty() && sidecarA.existsAsFile()
                         && ! host->pieceHasUnsavedChanges(),
                     "Guerrero piece file: native save writes a named sibling composition");

            const bool savedCopy = host->savePieceToFile (copy);
            const auto nameCopy = sidecarName (copy);
            t.check (savedCopy && nameCopy.isNotEmpty() && nameCopy != nameA
                         && root.getChildFile (nameCopy).existsAsFile(),
                     "Guerrero piece file: Save As gives the duplicate its own sidecar");
            auto other = c;
            other.name = "piece B score";
            HostTestAccess::setGuerreroComposition (*host, other);
            const auto identityB = HostTestAccess::guerreroDocument (*host).identity();
            const bool dirtyScore = host->pieceHasUnsavedChanges();
            host->rebakeGuerreroDocument();
            const bool savedB = host->savePieceToFile (b);
            const auto nameB = sidecarName (b);
            t.check (dirtyScore && identityA != identityB && savedB && nameB.isNotEmpty()
                         && root.getChildFile (nameB).existsAsFile(),
                     "Guerrero piece file: an independent score dirties the piece and saves separately");

            t.check (open (a) && HostTestAccess::guerreroDocument (*host).identity() == identityA
                         && host->staleGuerreroArcCount() == 0,
                     "Guerrero piece file: opening A restores A's score and fresh projection");
            const bool legacySaved = legacy.replaceWithText (juce::JSON::toString (host->pieceToVar(), false));
            t.check (legacySaved && open (legacy) && HostTestAccess::guerreroDocument (*host).identity() == identityA
                         && host->pieceHasUnsavedChanges(),
                     "Guerrero piece file: an exact legacy match is recovered and offered for saving");
            t.check (open (b) && HostTestAccess::guerreroDocument (*host).identity() == identityB
                         && host->staleGuerreroArcCount() == 0,
                     "Guerrero piece file: opening B restores B's score");
            t.check (open (copy) && HostTestAccess::guerreroDocument (*host).identity() == identityA,
                     "Guerrero piece file: the duplicate restores its independent saved score");

            t.check (a.moveFileTo (renamed) && open (renamed)
                         && HostTestAccess::guerreroDocument (*host).identity() == identityA
                         && SelfTestAccess::flashMessage (*host).contains (nameA),
                     "Guerrero piece file: a rename preserves the sibling reference and names it on open");

            const auto original = sidecarA.loadFileAsString();
            const auto wrong = root.getChildFile (nameB).loadFileAsString();
            t.check (sidecarA.replaceWithText (wrong) && open (renamed)
                         && ! HostTestAccess::guerreroDocument (*host).hasDocument()
                         && SelfTestAccess::flashMessage (*host).contains ("does not match"),
                     "Guerrero piece file: a substituted score is reported and never attached");
            const auto missing = root.getChildFile ("stored-guerrero.json");
            t.check (sidecarA.replaceWithText (original) && sidecarA.moveFileTo (missing) && open (renamed)
                         && ! HostTestAccess::guerreroDocument (*host).hasDocument()
                         && SelfTestAccess::flashMessage (*host).contains (nameA),
                     "Guerrero piece file: a missing sidecar is reported by name without using the previous score");

            const auto plain = root.getChildFile ("plain.upic.json");
            auto plainWriter = std::make_unique<MainComponent> (true);
            t.check (plainWriter->savePieceToFile (plain) && sidecarName (plain).isEmpty()
                         && open (copy) && open (plain) && ! HostTestAccess::guerreroDocument (*host).hasDocument(),
                     "Guerrero piece file: a piece without a score has no attachment and clears the previous score");
            root.deleteRecursively();
        }
    }

#if UPIC_LAB_WORKSPACE
    {
        auto host = std::make_unique<MainComponent> (true);
        host->setSize (1280, 900);
        guerrero::Composition score;
        score.tempoMap = {{{0, 1}, 120.0}};
        guerrero::MusicalEvent event;
        event.id = 1;
        event.voiceId = 1;
        event.pitch = guerrero::QuarterTonePitch {80};
        event.duration = {1, 1};
        score.events.push_back (event);
        event.id = 2;
        event.voiceId = 2;
        score.events.push_back (event);
        HostTestAccess::setGuerreroComposition (*host, score);

        auto findButton = [] (juce::Component& parent, const juce::String& text) -> juce::Button*
        {
            std::vector<juce::Component*> pending { &parent };
            while (! pending.empty())
            {
                auto* next = pending.back();
                pending.pop_back();
                if (auto* button = dynamic_cast<juce::Button*> (next))
                    if (button->getButtonText() == text)
                        return button;
                for (auto* child : next->getChildren())
                    pending.push_back (child);
            }
            return nullptr;
        };
        auto* pm = findButton (*host, "PM");
        auto* osc = findButton (*host, "Osc");
        t.check (pm != nullptr && osc != nullptr,
                 "Guerrero voice material: the normal Performance material tabs are available");
        if (pm != nullptr && osc != nullptr)
        {
            pm->onClick();
            host->showLabWorkspace();
            auto& lab = HostTestAccess::labWorkspace (*host)->labComponent();
            lab.setTabsView (true);
            lab.selectTab (5); // Voices
            auto* assign = findButton (lab, "Use draw material");
            auto* clear = findButton (lab, "Use default");
            t.check (assign != nullptr && clear != nullptr && ! assign->isEnabled()
                         && lab.selectVoiceRowForTest (0) && assign->isEnabled(),
                     "Guerrero voice material: choosing a Lab voice enables the assignment");
            if (assign != nullptr && clear != nullptr)
            {
                assign->onClick();
                osc->onClick();
                lab.selectVoiceRowForTest (1);
                assign->onClick();

                const auto checkSchedule = [&]
                {
                    juce::AudioBuffer<float> buffer (2, 64);
                    juce::AudioSourceChannelInfo info (&buffer, 0, 64);
                    host->getNextAudioBlock (info);
                    const auto* schedule = SelfTestAccess::currentGuerreroSchedule (*host);
                    return schedule != nullptr && schedule->commands.size() == 4
                        && schedule->voiceMaterials.size() == 2
                        && schedule->voiceMaterials[0].voiceId == 1 && schedule->voiceMaterials[0].material.mode == 3
                        && schedule->voiceMaterials[1].voiceId == 2 && schedule->voiceMaterials[1].material.mode == 0;
                };

                host->prepareToPlay (64, 8000.0);
                t.check (checkSchedule(),
                         "Guerrero voice material: the audio snapshot carries different materials for both voices");
                if (const auto* schedule = SelfTestAccess::currentGuerreroSchedule (*host))
                {
                    auto renderVoice = [schedule] (int voice)
                    {
                        upic::GuerreroScheduleSnapshot part;
                        part.generation = schedule->generation;
                        part.material = schedule->material;
                        part.voiceMaterials = schedule->voiceMaterials;
                        for (const auto& command : schedule->commands)
                            if (command.voiceId == voice)
                                part.commands.push_back (command);
                        std::array<float, 128> left {}, right {};
                        upic::GuerreroEventRenderer renderer;
                        renderer.prepare (8000.0);
                        renderer.render (&part, nullptr, true, (int) left.size(), left.data(), right.data());
                        return left;
                    };
                    const auto firstVoice = renderVoice (1);
                    const auto secondVoice = renderVoice (2);
                    float firstPeak = 0.0f, secondPeak = 0.0f, difference = 0.0f;
                    for (std::size_t sample = 0; sample < firstVoice.size(); ++sample)
                    {
                        firstPeak = std::max (firstPeak, std::abs (firstVoice[sample]));
                        secondPeak = std::max (secondPeak, std::abs (secondVoice[sample]));
                        difference = std::max (difference, std::abs (firstVoice[sample] - secondVoice[sample]));
                    }
                    t.check (firstPeak > 0.01f && secondPeak > 0.01f && difference > 0.01f,
                             "Guerrero voice material: equal-pitch voices produce distinct audible waveforms");
                }


                clear->onClick();
                const auto saved = host->pieceToVar();
                t.check (saved.getProperty ("guerreroVoiceMaterials", {}).getArray() != nullptr
                             && saved.getProperty ("guerreroVoiceMaterials", {}).getArray()->size() == 1,
                         "Guerrero voice material: Use default clears the selected piece binding");
                host->undo();
                t.check (checkSchedule(), "Guerrero voice material: piece undo restores the scheduled assignment");

                const juce::TemporaryFile file (".upic.json");
                auto fresh = std::make_unique<MainComponent> (true);
                fresh->setSize (1280, 900);
                const bool savedPiece = host->savePieceToFile (file.getFile())
                                     && HostTestAccess::loadFromURL (*fresh, juce::URL (file.getFile()));
                fresh->prepareToPlay (64, 8000.0);
                juce::AudioBuffer<float> buffer (2, 64);
                juce::AudioSourceChannelInfo info (&buffer, 0, 64);
                fresh->getNextAudioBlock (info);
                const auto* restored = SelfTestAccess::currentGuerreroSchedule (*fresh);
                t.check (savedPiece && restored != nullptr && restored->voiceMaterials.size() == 2
                             && restored->voiceMaterials[0].material.mode == 3
                             && restored->voiceMaterials[1].material.mode == 0,
                         "Guerrero voice material: saving and opening the piece restores both scheduled materials");
                auto* liveTab = findButton (*host, "Live");
                if (liveTab != nullptr)
                {
                    liveTab->onClick();
                    lab.selectVoiceRowForTest (0);
                    assign->onClick();
                }
                const auto voiceBindings = host->pieceToVar().getProperty ("guerreroVoiceMaterials", {});
                const auto* rows = voiceBindings.getArray();
                t.check (liveTab != nullptr && rows != nullptr && rows->size() == 2
                             && (int) rows->getReference (0).getProperty ("mode", -1) == 2
                             && host->loadFromVar (host->pieceToVar())
                             && (int) host->pieceToVar()["guerreroVoiceMaterials"][0]["mode"] == 2,
                         "Scheduled Live: a Lab voice can capture Live and round-trip the assignment");

                const auto attachment = juce::JSON::parse (file.getFile().loadFileAsString())
                    .getProperty ("guerreroComposition", {}).getProperty ("file", {}).toString();
                if (attachment.startsWith ("guerrero-") && attachment.endsWith (".json"))
                    file.getFile().getSiblingFile (attachment).deleteFile();
            }
        }
    }
#endif

    // --- P2: shared document identity and staleness across lab edits -------
    {
        auto labMcOwner = std::make_unique<MainComponent>();
        auto& labMc = *labMcOwner;
        labMc.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (labMc, c);
        t.check (HostTestAccess::projectGuerreroComposition (labMc) == 1,
                 "Guerrero shared document: the projection is inserted");
        t.check (labMc.staleGuerreroArcCount() == 0,
                 "Guerrero shared document: a fresh projection is not stale",
                 juce::String (labMc.staleGuerreroArcCount()));

        // A composition laboratory panel edits the shared document in place
        // and commits it with a label: one revision, a new identity, and the
        // host projection goes stale. The host's onDocumentEdited callback
        // republishes the schedule, as it does in the unified workspace.
        auto& shared = HostTestAccess::guerreroDocument (labMc);
        const auto revisionBeforeLabEdit = shared.revision();
        const auto identityBeforeLabEdit = shared.identity();
        shared.composition().name = "lab edited";
        std::string labError;
        const bool labCommitted = shared.commitEdited ("Generate lab", labError);
        SelfTestAccess::publishGuerreroSchedule (labMc);
        t.check (labCommitted
                     && shared.revision() == revisionBeforeLabEdit + 1
                     && shared.identity() != identityBeforeLabEdit
                     && shared.nextUndoLabel() == "Generate lab"
                     && labMc.staleGuerreroArcCount() == 1,
                 "Guerrero shared document: a lab edit marks the projection stale",
                 juce::String (labError));

        // Undoing that edit in the shared history restores the identity, so
        // the projection is fresh again without a rebake.
        const bool labUndone = shared.undo();
        SelfTestAccess::publishGuerreroSchedule (labMc);
        t.check (labUndone
                     && shared.revision() == revisionBeforeLabEdit
                     && shared.identity() == identityBeforeLabEdit
                     && shared.nextRedoLabel() == "Generate lab"
                     && labMc.staleGuerreroArcCount() == 0,
                 "Guerrero shared document: undoing the lab edit refreshes the projection",
                 juce::String (labMc.staleGuerreroArcCount()));
    }

    // --- P0.1g+: freeze, rebind and the unbound-arc migration --------------
    {
        // Two more MainComponents would overflow this function's stack frame;
        // they live on the heap like the other large fixtures.
        auto mcHolder = std::make_unique<MainComponent>();
        auto& testHost = *mcHolder;
        testHost.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (testHost, c);
        t.check (HostTestAccess::projectGuerreroComposition (testHost) == 1,
                 "Guerrero freeze: the projection is inserted");

        guerrero::Composition changed = c;
        changed.name = "freeze-changed";
        HostTestAccess::setGuerreroComposition (testHost, changed);
        t.check (testHost.staleGuerreroArcCount() == 1,
                 "Guerrero freeze: the changed document makes it stale");

        const int frozenChanged = HostTestAccess::freezeGuerreroProjection (testHost, true);
        const int frozenStale = testHost.staleGuerreroArcCount();
        t.check (frozenChanged == 1 && frozenStale == 0,
                 "Guerrero freeze: a frozen projection is not stale",
                 juce::String (frozenStale));

        const int unfrozenChanged = HostTestAccess::freezeGuerreroProjection (testHost, false);
        const int unfrozenStale = testHost.staleGuerreroArcCount();
        t.check (unfrozenChanged == 1 && unfrozenStale == 1,
                 "Guerrero freeze: unfreezing brings the stale state back",
                 juce::String (unfrozenStale));

        const int rebound = HostTestAccess::rebindGuerreroProjection (testHost);
        const int reboundStale = testHost.staleGuerreroArcCount();
        t.check (rebound == 1 && reboundStale == 0,
                 "Guerrero rebind: the arcs adopt the current document",
                 juce::String (reboundStale));

        // A frozen binding survives a save and a load: a DIFFERENT document
        // after the load still leaves it fresh.
        HostTestAccess::freezeGuerreroProjection (testHost, true);
        const auto frozenPiece = testHost.pieceToVar();

        auto mc2Holder = std::make_unique<MainComponent>();
        auto& mc2 = *mc2Holder;
        mc2.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (mc2, changed);
        t.check (mc2.loadFromVar (frozenPiece), "Guerrero freeze: the piece reloads");
        guerrero::Composition other = c;
        other.name = "freeze-other";
        HostTestAccess::setGuerreroComposition (mc2, other);
        t.check (mc2.staleGuerreroArcCount() == 0,
                 "Guerrero freeze: the frozen binding survives the save",
                 juce::String (mc2.staleGuerreroArcCount()));

        // Migration: an arc saved before the binding existed is adopted, and an
        // adopted arc is never stale.
        t.check (HostTestAccess::clearGuerreroBindings (testHost) == 1,
                 "Guerrero migration: the fixture has one bound arc");
        t.check (HostTestAccess::adoptUnboundGuerreroArcs (testHost) == 1,
                 "Guerrero migration: the unbound arc is adopted");
        guerrero::Composition adopted = c;
        adopted.name = "adopt-changed";
        HostTestAccess::setGuerreroComposition (testHost, adopted);
        t.check (testHost.staleGuerreroArcCount() == 0,
                 "Guerrero migration: an adopted arc is never stale",
                 juce::String (testHost.staleGuerreroArcCount()));
    }

    // --- P2/H9 M1: the workbench shell -------------------------------------
    // The shell reports the document it is given and the page's stale arcs; it
    // edits nothing yet (M1).
    {
        auto wbOwner = std::make_unique<MainComponent>();
        auto& wb = *wbOwner;
        wb.setSize (1280, 800);

        auto& workbench = HostTestAccess::guerreroWorkbench (wb);
        t.check (! workbench.isVisible(), "Guerrero workbench: it starts hidden");
        t.check (wb.workbenchSidebarWidth() == 0,
                 "Guerrero workbench: a hidden sidebar has no width");
        t.check (! HostTestAccess::workbenchSidebarOpen (wb)
                     && ! (bool) wb.sessionSettingsToVar()
                                     .getProperty ("workbenchSidebarOpen", true),
                 "Guerrero workbench: the open state starts off");

        wb.showGuerreroWorkbench();
        t.check (workbench.isVisible(), "Guerrero workbench: it opens");
        t.check (HostTestAccess::workbenchSidebarOpen (wb)
                     && (bool) wb.sessionSettingsToVar()
                                     .getProperty ("workbenchSidebarOpen", false),
                 "Guerrero workbench: opening remembers the sidebar open state");
        t.check (wb.workbenchSidebarWidth() >= 220
                     && wb.workbenchSidebarWidth() <= 640,
                 "Guerrero workbench: the sidebar width is in its band",
                 juce::String (wb.workbenchSidebarWidth()));
        t.check (wb.shellContentBounds().getRight()
                     <= wb.getWidth() - wb.workbenchSidebarWidth(),
                 "Guerrero workbench: the shell keeps the area left of the sidebar",
                 juce::String (wb.shellContentBounds().getRight()) + "/"
                     + juce::String (wb.getWidth() - wb.workbenchSidebarWidth()));
        wb.setSize (500, 800);
        wb.resized();
        t.check (wb.workbenchInSheetMode() && wb.workbenchSidebarWidth() == 0
                     && workbench.getBounds() == wb.getLocalBounds(),
                 "Guerrero workbench: a narrow window makes it a full-window sheet",
                 juce::String (wb.workbenchSidebarWidth()) + " / "
                     + workbench.getBounds().toString());
        wb.setSize (1280, 800);
        wb.resized();
        t.check (workbench.getParentComponent() == &wb,
                 "Guerrero workbench: it is a child of the window",
                 workbench.getParentComponent() == nullptr ? juce::String ("no parent")
                                                           : juce::String ("attached"));

        // --- W6: the sidebar splitter resizes and remembers its width -------
        {
            const int initialWidth = wb.workbenchSidebarWidth();
            t.check (SelfTestAccess::workbenchSplitterVisible (wb)
                         && initialWidth > 0,
                     "Guerrero workbench: the sidebar splitter is visible when docked");
            SelfTestAccess::workbenchSidebarDragStart (wb);
            SelfTestAccess::workbenchSidebarDragBy (wb, 70);
            const int draggedWidth = wb.workbenchSidebarWidth();
            t.check (draggedWidth == initialWidth - 70
                         && draggedWidth >= upic::ui_metrics::surfaces::workbenchSidebarMinWidth
                         && draggedWidth <= upic::ui_metrics::surfaces::workbenchSidebarMaxWidth
                         && workbench.getWidth() == draggedWidth
                         && (int) wb.sessionSettingsToVar()
                                     .getProperty ("workbenchSidebarWidth", 0) == draggedWidth,
                     "Guerrero workbench: dragging the splitter resizes the sidebar and remembers the width",
                     juce::String (initialWidth) + " -> " + juce::String (draggedWidth));

            SelfTestAccess::workbenchSidebarDragStart (wb);
            SelfTestAccess::workbenchSidebarDragBy (wb, 5000);
            t.check (wb.workbenchSidebarWidth()
                         == upic::ui_metrics::surfaces::workbenchSidebarMinWidth,
                     "Guerrero workbench: a drag past the left edge clamps at the sidebar minimum",
                     juce::String (wb.workbenchSidebarWidth()));
            SelfTestAccess::workbenchSidebarDragStart (wb);
            SelfTestAccess::workbenchSidebarDragBy (wb, -5000);
            t.check (wb.workbenchSidebarWidth()
                         == upic::ui_metrics::surfaces::workbenchSidebarMaxWidth,
                     "Guerrero workbench: a drag past the right edge clamps at the sidebar maximum",
                     juce::String (wb.workbenchSidebarWidth()));

            // Settle on a remembered mid-band width.
            SelfTestAccess::workbenchSidebarDragStart (wb);
            SelfTestAccess::workbenchSidebarDragBy (wb,
                wb.workbenchSidebarWidth() - 340);
            const int rememberedWidth = wb.workbenchSidebarWidth();
            const auto openSession = wb.sessionSettingsToVar();

            // Hide via the workbench's own Hide callback.
            workbench.onClose();
            t.check (! workbench.isVisible()
                         && ! SelfTestAccess::workbenchSplitterVisible (wb)
                         && wb.workbenchSidebarWidth() == 0
                         && ! HostTestAccess::workbenchSidebarOpen (wb)
                         && ! (bool) wb.sessionSettingsToVar()
                                      .getProperty ("workbenchSidebarOpen", true),
                     "Guerrero workbench: Hide closes the sidebar and remembers the hidden state");

            // A fresh shell reading the saved session gets the same width and
            // open state back.
            auto restoredOwner = std::make_unique<MainComponent> (true);
            auto& restored = *restoredOwner;
            restored.setSize (1280, 800);
            restored.sessionSettingsFromVar (
                juce::JSON::parse (juce::JSON::toString (openSession)));
            restored.showGuerreroWorkbench();
            t.check (HostTestAccess::workbenchSidebarOpen (restored)
                         && HostTestAccess::guerreroWorkbench (restored).isVisible()
                         && SelfTestAccess::workbenchSplitterVisible (restored)
                         && restored.workbenchSidebarWidth() == rememberedWidth
                         && HostTestAccess::guerreroWorkbench (restored).getWidth()
                                == rememberedWidth
                         && (int) restored.sessionSettingsToVar()
                                        .getProperty ("workbenchSidebarWidth", 0)
                                == rememberedWidth,
                     "Guerrero workbench: the remembered width and open state survive a session reload",
                     juce::String (restored.workbenchSidebarWidth()) + " / "
                         + juce::String (rememberedWidth));

            auto hiddenOwner = std::make_unique<MainComponent> (true);
            auto& hidden = *hiddenOwner;
            hidden.setSize (1280, 800);
            hidden.sessionSettingsFromVar (wb.sessionSettingsToVar());
            t.check (! HostTestAccess::workbenchSidebarOpen (hidden)
                         && ! HostTestAccess::guerreroWorkbench (hidden).isVisible()
                         && hidden.workbenchSidebarWidth() == 0,
                     "Guerrero workbench: a hidden sidebar stays hidden on reload");

            // Double-click resets to the default width; restore the shell.
            SelfTestAccess::workbenchSidebarReset (wb);
            t.check ((int) wb.sessionSettingsToVar()
                                 .getProperty ("workbenchSidebarWidth", -1) == 0,
                     "Guerrero workbench: a splitter double-click resets the remembered width");
            wb.showGuerreroWorkbench();
            t.check (wb.workbenchSidebarWidth() == initialWidth,
                     "Guerrero workbench: the default width returns after a reset",
                     juce::String (wb.workbenchSidebarWidth()) + " / "
                         + juce::String (initialWidth));
        }

        t.check (workbench.statusText().contains ("no Guerrero composition loaded"),
                 "Guerrero workbench: the status reports an empty document",
                 workbench.statusText());

        // An empty tab must not reserve a blank canvas band above its text:
        // the strip only exists when there is something to draw.
        t.check (workbench.curvePreviewBounds().isEmpty(),
                 "Guerrero workbench: an empty Geometry tab reserves no strip",
                 juce::String (workbench.curvePreviewBounds().getHeight()));
        workbench.setTab (1);
        t.check (workbench.rhythmCanvasBoundsForTest().isEmpty()
                     && workbench.eventsCanvasBoundsForTest().isEmpty(),
                 "Guerrero workbench: an empty Rhythm tab reserves no canvas",
                 juce::String (workbench.rhythmCanvasBoundsForTest().getHeight())
                     + "x" + juce::String (workbench.eventsCanvasBoundsForTest().getHeight()));
        workbench.setTab (3);
        t.check (workbench.massCanvasBoundsForTest().isEmpty(),
                 "Guerrero workbench: an empty Masses tab reserves no canvas",
                 juce::String (workbench.massCanvasBoundsForTest().getHeight()));
        workbench.setTab (0);

        // The A4 realisation requires a voice assignment on the thread.
        c.threads[0].voiceId = 1;
        HostTestAccess::setGuerreroComposition (wb, c);
        wb.showGuerreroWorkbench();
        t.check (workbench.statusText().contains ("revision 1")
                     && workbench.statusText().contains ("identity"),
                 "Guerrero workbench: the status reports the document",
                 workbench.statusText());

        // --- P7: the workbench is on the shared token set ---------------------
        // The tabs are tabs, the two action rows are rows of actions, and a
        // caption that does not fit is carried by the tooltip.
        {
            // The tabs declare the tab role, so the shell's grammar reads
            // them the way it reads its own.
            int tabCount = 0, wrongTabs = 0;
            std::function<void (juce::Component&)> walkTabs =
                [&] (juce::Component& child)
            {
                for (int i = 0; i < child.getNumChildComponents(); ++i)
                    walkTabs (*child.getChildComponent (i));

                auto* b = dynamic_cast<juce::TextButton*> (&child);
                if (b == nullptr) return;

                for (int i = 0; i < upic::GuerreroWorkbench::kTabCount; ++i)
                    if (b->getButtonText() == upic::GuerreroWorkbench::tabName (i))
                    {
                        ++tabCount;
                        if (! upic::buttonIcons::hasRole (*b,
                                upic::ui_metrics::control_roles::tab))
                            ++wrongTabs;
                    }
            };
            walkTabs (workbench);
            t.check (tabCount == upic::GuerreroWorkbench::kTabCount && wrongTabs == 0,
                     "P7 the workbench's tabs declare the tab role",
                     juce::String (tabCount) + " tabs, " + juce::String (wrongTabs)
                     + " wrong");

            // The two action rows are rows of actions: they can be read back
            // as a row, and the two of them are two rows.
            const auto projectionRow =
                upic::buttonIcons::actionRowOf (workbench.actionButton (0));
            const auto documentRow =
                upic::buttonIcons::actionRowOf (workbench.actionButton (5));
            bool oneRowEach = ! projectionRow.isEmpty() && ! documentRow.isEmpty()
                              && projectionRow != documentRow;
            for (int i = 0; i < upic::GuerreroWorkbench::kActionCount; ++i)
            {
                const auto row = upic::buttonIcons::actionRowOf (workbench.actionButton (i));
                const auto expected = (i < 5) ? projectionRow : documentRow;
                if (row != expected) oneRowEach = false;
            }
            t.check (oneRowEach,
                     "P7 the workbench's two action rows are declared rows",
                     projectionRow + " / " + documentRow);

            // The caption-tooltip rule: a caption that does not fit its
            // button is ellipsized, and the tooltip carries the whole
            // caption. The narrowest window is where it shows.
            {
                upic::GuerreroWorkbench narrow;
                upic::UpicLookAndFeel narrowLaf;
                narrow.setLookAndFeel (&narrowLaf);
                narrow.setSize (460, 360);

                int ellipsized = 0, missing = 0;
                juce::String missingList;
                std::function<void (juce::Component&)> walkCaptions =
                    [&] (juce::Component& child)
                {
                    for (int i = 0; i < child.getNumChildComponents(); ++i)
                        walkCaptions (*child.getChildComponent (i));

                    if (! child.isVisible() || child.getWidth() <= 0) return;
                    auto* b = dynamic_cast<juce::TextButton*> (&child);
                    if (b == nullptr) return;

                    const auto caption = b->getButtonText();
                    if (caption.isEmpty()) return;
                    if (! narrowLaf.captionIsEllipsized (child)) return;

                    ++ellipsized;
                    if (! b->getTooltip().contains (caption))
                    {
                        ++missing;
                        if (missingList.isEmpty()) missingList = caption;
                    }
                };
                walkCaptions (narrow);
                t.check (ellipsized > 0 && missing == 0,
                         "P7 the workbench carries a caption that does not fit in "
                         "the tooltip",
                         juce::String (ellipsized) + " ellipsized, missing: "
                         + missingList);
            }
        }

        // --- M2: the Geometry tab edits the document -----------------------
        auto& document = HostTestAccess::guerreroDocument (wb);
        t.check (workbench.curveListText().contains ("Envelope 1")
                     && workbench.curveListText().contains ("Seed 2")
                     && workbench.curveListText().contains ("Thread 3"),
                 "Guerrero workbench: the curve list is the document",
                 workbench.curveListText());

        juce::String editError;
        const auto revisionBefore = document.revision();
        const bool applied = workbench.applyKnots (0, "0 7.5 1\n2 8.5 1", editError);
        t.check (applied
                     && std::abs (document.composition().envelopes[0].knots[0].log2Hz - 7.5)
                            < 1.0e-9,
                 "Guerrero workbench: a knot edit is applied", editError);
        t.check (document.revision() == revisionBefore + 1
                     && document.composition().envelopes[0].knots.size() == 2,
                 "Guerrero workbench: the edit is one revision",
                 juce::String ((juce::int64) document.revision()));

        document.undo();
        t.check (std::abs (document.composition().envelopes[0].knots[0].log2Hz
                           - std::log2 (100.0)) < 1.0e-9,
                 "Guerrero workbench: one undo restores the curve",
                 juce::String (document.composition().envelopes[0].knots[0].log2Hz));

        const auto revisionAfterUndo = document.revision();
        const bool refused = workbench.applyKnots (0, "x y z", editError);
        t.check (! refused && editError.isNotEmpty()
                     && document.revision() == revisionAfterUndo,
                 "Guerrero workbench: a refused edit changes nothing", editError);

        // --- M2: the Rhythm tab previews -----------------------------------
        const auto preview = workbench.previewRhythmAndMaterials (0, "5 6 7 8", "3 2", 3);
        t.check (preview.contains ("Resultant:")
                     && preview.contains ("counterpoint:")
                     && preview.contains ("held:")
                     && preview.contains ("repeated (x3):"),
                 "Guerrero workbench: the rhythm and material previews run", preview);
        t.check (workbench.rhythmLaneCountForTest() == 3,
                 "Guerrero workbench: the rhythm canvas has three lanes",
                 juce::String (workbench.rhythmLaneCountForTest()));

        // The widened mesh (4-32) and the hierarchical address.
        const auto mesh = workbench.previewRhythmAndMaterials (0, "6 5 6 4", "3 2", 1);
        t.check (mesh.contains ("Resultant:") && mesh.contains ("address: m0 b0 t6 p0 slot0"),
                 "Guerrero workbench: the rhythmic mesh and its address", mesh);
        const auto randomA = workbench.previewRhythmAndMaterials (0, "6 5 6 4", "3 2", 1, 1, "7");
        const auto randomB = workbench.previewRhythmAndMaterials (0, "6 5 6 4", "3 2", 1, 1, "7");
        t.check (randomA.contains ("policy: random") && randomA == randomB,
                 "Guerrero workbench: the random yacente policy is deterministic", randomA);
        t.check (workbench.previewRhythmAndMaterials (0, "6 5 6 4", "3 2", 1, 1, "")
                     .contains ("needs a seed"),
                 "Guerrero workbench: a random policy without a seed is refused");

        // --- Event editing + material assignment (A4) ----------------------
        juce::String eventError;
        const auto previewBase = document.revision();
        t.check (workbench.realiseSelectedThreadToEvents (eventError),
                 "Guerrero workbench: the realisation becomes document events",
                 eventError);
        t.check (workbench.eventCountForTest() == 2
                     && document.revision() == previewBase + 1,
                 "Guerrero workbench: the realised events are one revision",
                 juce::String (workbench.eventCountForTest()) + " / "
                     + juce::String ((juce::int64) document.revision()));

        // Add an event after the realisation, then edit and delete it.
        const auto& realised = document.composition().events;
        const double lastEnd = realised.back().startTime.toDouble()
                             + realised.back().duration.toDouble();
        const juce::String after = juce::String (lastEnd + 0.5, 3) + " 0.5 60 0.8";

        const auto eventsBeforeAdd = workbench.eventCountForTest();
        t.check (workbench.addEvent (after, eventError),
                 "Guerrero workbench: an event can be added", eventError);
        t.check (workbench.eventCountForTest() == eventsBeforeAdd + 1,
                 "Guerrero workbench: the added event is in the document",
                 juce::String (workbench.eventCountForTest()));

        const int addedIndex = workbench.eventCountForTest() - 1;
        t.check (workbench.editEvent (addedIndex,
                                      juce::String (lastEnd + 0.5, 3) + " 0.5 62 0.5",
                                      eventError)
                     && document.composition().events.back().pitch.has_value()
                     && document.composition().events.back().pitch->value == 62,
                 "Guerrero workbench: an event can be edited", eventError);

        t.check (workbench.deleteEvent (addedIndex, eventError)
                     && workbench.eventCountForTest() == eventsBeforeAdd,
                 "Guerrero workbench: an event can be deleted", eventError);

        // An event overlapping the first realised one is refused.
        const auto firstStart = document.composition().events.front().startTime.toDouble();
        const auto firstDuration = document.composition().events.front().duration.toDouble();
        const auto revBeforeOverlap = document.revision();
        t.check (! workbench.addEvent (juce::String (firstStart, 3) + " "
                                           + juce::String (firstDuration * 0.5, 3) + " 60 0.8",
                                       eventError)
                     && eventError.isNotEmpty()
                     && document.revision() == revBeforeOverlap,
                 "Guerrero workbench: an overlapping event is refused", eventError);

        // Technique metadata: the model's articulation/flags slots are editable
        // and listed (the composition codec persists both).
        {
            const auto& firstEvent = document.composition().events.front();
            const juce::String technique = juce::String (firstEvent.startTime.toDouble(), 3)
                + " " + juce::String (firstEvent.duration.toDouble(), 3)
                + " " + juce::String (firstEvent.pitch->value) + " 0.8 3 5";

            t.check (workbench.editEvent (0, technique, eventError)
                         && document.composition().events.front().articulation == 3
                         && document.composition().events.front().flags == 5,
                     "Guerrero workbench: the technique slots are editable", eventError);
            t.check (workbench.eventListText().contains ("art 3, flags 5"),
                     "Guerrero workbench: the technique slots are listed",
                     workbench.eventListText());
        }

        // Material assignment: C on the thread, previewed and in the record.
        t.check (workbench.setMaterialAssignment (0, 2),
                 "Guerrero workbench: a material can be assigned");
        t.check (workbench.materialAssignmentText().contains ("Thread 3: C"),
                 "Guerrero workbench: the assignment names A/B/C",
                 workbench.materialAssignmentText());
        t.check (workbench.previewAssignedMaterial (0).contains ("Assigned (C)"),
                 "Guerrero workbench: the assigned behaviour previews",
                 workbench.previewAssignedMaterial (0));

        {
            const auto record = workbench.provenanceText (workbench.oleadaScheduleText());
            guerrero::GenerationProvenance parsed;
            std::string parseError;
            const bool parsedOk = guerrero::generationProvenanceFromText (
                record.toStdString(), parsed, parseError);
            bool assignmentOk = false;
            for (const auto& assignment : parsed.assignments)
                if (assignment.lineId == document.composition().threads[0].id)
                    assignmentOk = assignment.kind == guerrero::MaterialType::RepeatedNotes;
            t.check (parsedOk && assignmentOk,
                     "Guerrero workbench: the provenance carries the assignment",
                     juce::String (parseError));
        }

        {
            auto constant = document.composition();
            auto& testThread = constant.threads.front();
            testThread.rhythmicMaterial = {};
            for (auto& knot : testThread.knots)
                knot.log2Hz = std::log2 (180.0);
            const auto threadId = testThread.id;
            upic::GuerreroDocument rhythmDoc;
            rhythmDoc.setComposition (constant);
            auto rhythm = std::make_unique<upic::GuerreroWorkbench>();
            rhythm->setDocument (&rhythmDoc);
            const auto initialIdentity = rhythmDoc.identity();
            juce::String status;
            const bool realizedA = rhythm->realiseSelectedThreadToEvents (status);
            const auto baseEvents = rhythmDoc.composition().events;
            t.check (realizedA && baseEvents.size() == 2 && baseEvents[0].rhythmicProvenance.has_value()
                         && baseEvents[1].rhythmicProvenance.has_value(),
                     "Assigned rhythm: A keeps the two original attacks and cell provenance", status);
            if (realizedA && baseEvents.size() == 2)
            {
                const auto end = baseEvents.back().startTime + baseEvents.back().duration;
                const auto beforeB = rhythmDoc.identity();
                const bool assignedB = rhythm->setMaterialAssignment (0, 1)
                                    && rhythmDoc.identity() != beforeB
                                    && rhythmDoc.nextUndoLabel() == "Assign rhythmic material";
                const bool undoB = rhythmDoc.undo() && rhythmDoc.identity() == beforeB;
                const bool redoB = rhythmDoc.redo();
                const bool realizedB = rhythm->realiseSelectedThreadToEvents (status);
                const auto& heldEvents = rhythmDoc.composition().events;
                t.check (assignedB && undoB && redoB && realizedB && heldEvents.size() == 1
                             && heldEvents.front().startTime == baseEvents.front().startTime
                             && heldEvents.front().startTime + heldEvents.front().duration == end
                             && ! heldEvents.front().rhythmicProvenance.has_value(),
                         "Assigned rhythm: B assignment undoes and redoes, then joins adjacent equal pitches", status);

                const bool assignedC = rhythm->setMaterialAssignment (0, 2, 3);
                const auto scoreAsText = guerrero::saveComposition (rhythmDoc.composition());
                const auto loaded = scoreAsText.success ? guerrero::loadComposition (scoreAsText.text)
                                                       : guerrero::CompositionLoadResult {};
                t.check (assignedC && loaded.success && ! loaded.composition.threads.empty()
                             && loaded.composition.threads.front().rhythmicMaterial.kind == guerrero::MaterialType::RepeatedNotes
                             && loaded.composition.threads.front().rhythmicMaterial.repeats == 3,
                         "Assigned rhythm: C survives V8 reload with its explicit attack count");

                if (loaded.success)
                {
                    rhythmDoc.setComposition (loaded.composition);
                    rhythm->setDocument (&rhythmDoc);
                    const auto materialPreview = rhythm->previewAssignedMaterial (0);
                    const bool realizedC = rhythm->realiseSelectedThreadToEvents (status);
                    const auto& repeated = rhythmDoc.composition().events;
                    bool exact = realizedC && repeated.size() == 6;
                    if (exact)
                        for (std::size_t n = 0; n < repeated.size(); ++n)
                        {
                            const auto& original = baseEvents[n / 3];
                            const auto beat = original.duration / guerrero::RationalBeatTime (3, 1);
                            const auto& attack = repeated[n];
                            exact = exact && attack.duration == beat
                                && attack.startTime == original.startTime + beat * guerrero::RationalBeatTime ((int) (n % 3), 1)
                                && attack.pitch == original.pitch && attack.sourceCurveId == threadId
                                && attack.voiceId == original.voiceId && ! attack.rhythmicProvenance.has_value();
                        }
                    upic::GuerreroScheduleOptions rhythmOptions;
                    rhythmOptions.sampleRate = 48000.0;
                    const auto schedule = upic::buildGuerreroSchedule (rhythmDoc.composition(), rhythmOptions);
                    t.check (exact && materialPreview.contains ("6 event(s)") && schedule.success
                                 && schedule.commands.size() == 12 && rhythmDoc.identity() != initialIdentity,
                             "Assigned rhythm: reopening C produces the previewed six exact attacks in the schedule", status);
                }
            }
        }

        // --- M3: a transform, one revision, undo ---------------------------
        t.check (workbench.threadListText().contains ("Thread 3"),
                 "Guerrero workbench: the thread list is the document",
                 workbench.threadListText());

        const auto transformBase = document.revision();
        juce::String transformError;
        const bool transformed = workbench.applyTransform (0, 4, "12", transformError);
        t.check (transformed
                     && std::abs (document.composition().threads[0].knots[0].log2Hz
                                  - (std::log2 (220.0) + 1.0)) < 1.0e-9
                     && document.composition().threads[0].transformOperations.size() == 1,
                 "Guerrero workbench: a transpose is baked into the thread",
                 transformError);
        t.check (document.revision() == transformBase + 1,
                 "Guerrero workbench: the transform is one revision",
                 juce::String ((juce::int64) document.revision()));

        t.check (workbench.undoEdit (transformError),
                 "Guerrero workbench: the transform edit undoes", transformError);
        t.check (std::abs (document.composition().threads[0].knots[0].log2Hz
                           - std::log2 (220.0)) < 1.0e-9
                     && document.composition().threads[0].transformOperations.empty(),
                 "Guerrero workbench: undo restores the thread");

        // --- M3: the mass edit and its realisation -------------------------
        t.check (workbench.massListText().contains ("Mass"),
                 "Guerrero workbench: the mass list is the document",
                 workbench.massListText());

        const auto massBase = document.revision();
        const bool massApplied = workbench.applyMass (0, "0 4 1 1 3", transformError);
        t.check (massApplied
                     && document.composition().masses[0].duration
                            == guerrero::RationalBeatTime (4, 1)
                     && document.composition().masses[0].threadIds.size() == 1,
                 "Guerrero workbench: a mass edit is applied", transformError);
        t.check (document.revision() == massBase + 1,
                 "Guerrero workbench: the mass edit is one revision",
                 juce::String ((juce::int64) document.revision()));

        const auto massPreview = workbench.previewMass (0);
        t.check (massPreview.contains ("instance(s)")
                     && massPreview.contains ("ratio"),
                 "Guerrero workbench: the mass preview realises", massPreview);
        t.check (workbench.massLineCountForTest() == 1,
                 "Guerrero workbench: the mass canvas has the instance lines",
                 juce::String (workbench.massLineCountForTest()));

        // --- M4: the formal plan, a section and the schedule ----------------
        const auto plan = workbench.planSections (188, "93 60 21 14");
        t.check (plan.contains ("4 section(s)") && plan.contains ("93 60 21 14"),
                 "Guerrero workbench: the formal plan previews", plan);

        const auto sectionBase = document.revision();
        juce::String sectionError;
        const bool sectionApplied = workbench.applySection (0, "I 0 8 10", sectionError);
        t.check (sectionApplied
                     && std::abs ((double) document.composition().sections[0].duration.numerator
                                  / (double) document.composition().sections[0].duration.denominator
                                  - 8.0) < 1.0e-9,
                 "Guerrero workbench: a section edit is applied", sectionError);
        t.check (document.revision() == sectionBase + 1,
                 "Guerrero workbench: the section edit is one revision",
                 juce::String ((juce::int64) document.revision()));
        t.check (workbench.undoEdit (sectionError),
                 "Guerrero workbench: the section edit undoes", sectionError);

        const auto schedule = workbench.validateSchedule (workbench.oleadaScheduleText(), 188);
        t.check (schedule.contains ("4 segment(s)"),
                 "Guerrero workbench: the Oleada schedule validates", schedule);

        const auto shortSchedule = workbench.validateSchedule (
            "alpha 93 0 1:0\nbeta 60 0 1:0\ngamma 21 0 1:0", 188);
        t.check (shortSchedule.contains ("fill"),
                 "Guerrero workbench: a schedule that does not fill the form is refused",
                 shortSchedule);

        // --- M4: the provenance record -------------------------------------
        const auto record = workbench.provenanceText (workbench.oleadaScheduleText());
        guerrero::GenerationProvenance parsed;
        std::string parseError;
        t.check (guerrero::generationProvenanceFromText (record.toStdString(), parsed, parseError),
                 "Guerrero workbench: the provenance record round-trips",
                 juce::String (parseError));
        t.check (record.contains ("\"version\": 1")
                     && record.contains ("contentHash")
                     && parsed.assignments.size() == document.composition().threads.size(),
                 "Guerrero workbench: the provenance reports the version and the assignments");

        // --- M5: the action bar uses the host's own commands ---------------
        const int arcsBefore = SelfTestAccess::pageArcCount (wb, SelfTestAccess::currentPage (wb));
        t.check (workbench.triggerAction (0),
                 "Guerrero workbench: the project action runs");
        t.check (SelfTestAccess::pageArcCount (wb, SelfTestAccess::currentPage (wb)) == arcsBefore + 1
                     && wb.staleGuerreroArcCount() == 0,
                 "Guerrero workbench: projecting threads inserts a fresh arc",
                 juce::String (SelfTestAccess::pageArcCount (wb, SelfTestAccess::currentPage (wb)) - arcsBefore));
        t.check (! workbench.triggerAction (upic::GuerreroWorkbench::kActionCount),
                 "Guerrero workbench: an unknown action does nothing");

        // --- M6: the document row (the Guerrero file commands) --------------
        // The app's File menu used to keep these; the workbench now carries
        // them as buttons that call the host's own commands.
        t.check (upic::GuerreroWorkbench::kActionCount == 12
                     && workbench.actionButton (11).getButtonText() == "Import station...",
                 "Guerrero workbench: the action bar includes Station import");

        // The freeze button is the toggle, end to end: the freshly projected
        // arc is held, then released. (The real callbacks are bound here.)
        t.check (! wb.hasFrozenGuerreroArcs(),
                 "Guerrero workbench: a fresh projection starts unfrozen");
        t.check (workbench.triggerAction (9) && wb.hasFrozenGuerreroArcs(),
                 "Guerrero workbench: Freeze holds the projection");
        t.check (workbench.triggerAction (9) && ! wb.hasFrozenGuerreroArcs(),
                 "Guerrero workbench: Unfreeze releases it");

        // Every document action is bound: the counters prove one call each.
        int loads = 0, saves = 0, undos = 0, redos = 0, freezes = 0, adopts = 0;
        auto savedLoad   = workbench.onLoadDocument;
        auto savedSave   = workbench.onSaveDocument;
        auto savedUndo   = workbench.onUndoDocument;
        auto savedRedo   = workbench.onRedoDocument;
        auto savedFreeze = workbench.onFreezeProjection;
        auto savedAdopt  = workbench.onAdoptArcs;

        workbench.onLoadDocument     = [&loads]  { ++loads; };
        workbench.onSaveDocument     = [&saves]  { ++saves; };
        workbench.onUndoDocument     = [&undos]  { ++undos; };
        workbench.onRedoDocument     = [&redos]  { ++redos; };
        workbench.onFreezeProjection = [&freezes] { ++freezes; };
        workbench.onAdoptArcs        = [&adopts] { ++adopts; };

        const bool allBound = workbench.triggerAction (5) && workbench.triggerAction (6)
                           && workbench.triggerAction (7) && workbench.triggerAction (8)
                           && workbench.triggerAction (9) && workbench.triggerAction (10);
        t.check (allBound && loads == 1 && saves == 1 && undos == 1 && redos == 1
                     && freezes == 1 && adopts == 1,
                 "Guerrero workbench: every document action is bound and runs once",
                 juce::String (loads) + juce::String (saves) + juce::String (undos)
                     + juce::String (redos) + juce::String (freezes) + juce::String (adopts));

        workbench.onLoadDocument     = savedLoad;
        workbench.onSaveDocument     = savedSave;
        workbench.onUndoDocument     = savedUndo;
        workbench.onRedoDocument     = savedRedo;
        workbench.onFreezeProjection = savedFreeze;
        workbench.onAdoptArcs        = savedAdopt;

        // The enable states follow the document and the page: Save/Undo/Redo
        // are not offered for an empty document, and Re-bake only when there
        // is something stale to replace.
        workbench.setStatus (upic::GuerreroWorkbench::statusFor (document, 3, true));
        t.check (workbench.actionButton (6).isEnabled()
                     && workbench.actionButton (3).isEnabled()
                     && workbench.actionButton (3).getButtonText().contains ("3")
                     && workbench.actionButton (9).getButtonText() == "Unfreeze",
                 "Guerrero workbench: a stale, frozen page offers Save, Re-bake (3) and Unfreeze",
                 workbench.actionButton (3).getButtonText());

        workbench.setStatus (upic::GuerreroWorkbench::statusFor (document, 0, false));
        t.check (! workbench.actionButton (3).isEnabled()
                     && workbench.actionButton (9).getButtonText() == "Freeze"
                     && workbench.actionButton (7).isEnabled() == document.canUndo()
                     && workbench.actionButton (8).isEnabled() == document.canRedo(),
                 "Guerrero workbench: a fresh page disables Re-bake and reads Freeze");
        t.check (workbench.actionButton (5).isEnabled(),
                 "Guerrero workbench: Load is always offered");

        // Restore the status the rest of the suite expects.
        workbench.setStatus (upic::GuerreroWorkbench::statusFor (
            document, wb.staleGuerreroArcCount(), wb.hasFrozenGuerreroArcs()));

        // --- Polish: curve add/delete, send-to-voices, the preview strip ----
        const auto polishBase = document.revision();

        juce::String polishError;
        const auto envelopesBefore = (int) document.composition().envelopes.size();
        t.check (workbench.addCurve (0, polishError)
                     && (int) document.composition().envelopes.size() == envelopesBefore + 1,
                 "Guerrero workbench: a curve can be added", polishError);
        t.check (document.revision() == polishBase + 1,
                 "Guerrero workbench: adding a curve is one revision",
                 juce::String ((juce::int64) document.revision()));

        // The new envelope is unreferenced, so deleting it works; deleting the
        // original (referenced by the seed) is refused.
        const auto newIndex = (int) document.composition().envelopes.size() - 1;
        t.check (workbench.deleteCurve (newIndex, polishError)
                     && (int) document.composition().envelopes.size() == envelopesBefore,
                 "Guerrero workbench: an unreferenced curve can be deleted", polishError);

        const auto revBeforeRefusedDelete = document.revision();
        t.check (! workbench.deleteCurve (0, polishError) && polishError.isNotEmpty()
                     && document.revision() == revBeforeRefusedDelete,
                 "Guerrero workbench: deleting a referenced curve is refused", polishError);

        // A thread added from Geometry is voiced, so the Rhythm realisation
        // accepts it (the old thread had voice 0 and was refused).
        const auto threadCountBeforeAdd = (int) document.composition().threads.size();
        t.check (workbench.addCurve (2, polishError)
                     && (int) document.composition().threads.size() == threadCountBeforeAdd + 1,
                 "Guerrero workbench: a thread can be added", polishError);
        t.check (document.composition().threads.back().voiceId > 0,
                 "Guerrero workbench: an added thread is assigned a voice",
                 juce::String (document.composition().threads.back().voiceId));
        const auto addedThreadPreview = workbench.previewRhythmAndMaterials (
            (int) document.composition().threads.size() - 1, "5 6 7 8", "3 2", 1);
        t.check (addedThreadPreview.contains ("counterpoint:")
                     && addedThreadPreview.contains ("held:")
                     && addedThreadPreview.contains ("repeated"),
                 "Guerrero workbench: the added thread realises", addedThreadPreview);

        // Send the seed to two voices.
        const auto threadsBefore = (int) document.composition().threads.size();
        const auto sendBase = document.revision();
        t.check (workbench.sendSeedToVoices (0, 2, polishError)
                     && (int) document.composition().threads.size() == threadsBefore + 2,
                 "Guerrero workbench: a seed is sent to voices", polishError);
        t.check (document.revision() == sendBase + 1
                     && document.composition().threads.back().voiceId == 2,
                 "Guerrero workbench: the derived voices are one revision",
                 juce::String ((juce::int64) document.revision()));
        t.check (workbench.voiceBoxItemCountForTest()
                     == (int) document.composition().threads.size()
                     && workbench.threadBoxItemCountForTest()
                            == (int) document.composition().threads.size(),
                 "Guerrero workbench: the voice list is rebuilt, not appended to",
                 juce::String (workbench.voiceBoxItemCountForTest()) + " voice / "
                     + juce::String (workbench.threadBoxItemCountForTest()) + " thread");
        t.check (document.composition().threads.back().sourceSeedId
                     == document.composition().seeds[0].id,
                 "Guerrero workbench: the derived threads keep their seed");
        t.check (workbench.undoEdit (polishError),
                 "Guerrero workbench: the send undoes", polishError);

        // U11 on the real picker rather than on a synthetic one: the thread box is
        // named by its own tooltip, and it is *choosing* a thread that gives the
        // preview button its words. That choice is also the one line the branch
        // and upstream both assign, so these rows are what makes a merge that
        // drops this side fail here instead of passing quietly.
        auto& threadBox = workbench.threadBoxForTest();
        auto& previewButton = workbench.previewButtonForTest();
        t.check (upic::a11y::nameFor (threadBox) == "Thread"
                     && threadBox.getTooltip().containsIgnoreCase ("grid")
                     && threadBox.getTooltip().containsIgnoreCase ("yacente"),
                 "Guerrero workbench: the thread picker is named by what it picks",
                 upic::a11y::nameFor (threadBox) + " / "
                     + threadBox.getTooltip().fromFirstOccurrenceOf ("\n", false, false));

        const int lastThread = threadBox.getNumItems() - 1;
        const auto previewBefore = previewButton.getTooltip();
        threadBox.setSelectedItemIndex (lastThread, juce::sendNotificationSync);
        const auto previewAfter = previewButton.getTooltip();
        t.check (lastThread > 0 && previewAfter.isNotEmpty()
                     && previewAfter != previewBefore
                     && previewAfter.containsIgnoreCase ("thread"),
                 "Guerrero workbench: choosing a thread re-titles the preview",
                 previewBefore + " -> " + previewAfter);
        threadBox.setSelectedItemIndex (0, juce::dontSendNotification);

        // U11 asked whether the naming pass ever reached this region. It was only
        // ever counted on the performance page, and countAnonymous ignores hidden
        // controls, so a zero here has to be told apart from the zero a tree nobody
        // made visible returns - hence the count of what is interactive at all.
        std::vector<juce::Component*> wbTree;
        upic::a11y::collect (workbench, wbTree);
        int interactive = 0, nameless = 0;
        juce::String namelessList;
        for (auto* child : wbTree)
        {
            if (child == nullptr || ! upic::a11y::isInteractive (*child)) continue;
            ++interactive;
            if (child->getTitle().isNotEmpty() || ! child->isVisible()) continue;
            ++nameless;
            if (namelessList.isNotEmpty()) namelessList += ", ";
            namelessList += (child->getName().isNotEmpty() ? child->getName()
                             : (dynamic_cast<juce::Slider*> (child) != nullptr ? "a slider"
                                : dynamic_cast<juce::ComboBox*> (child) != nullptr ? "a combo"
                                                                               : "a button"))
                          + " @" + juce::String (child->getX()) + "," + juce::String (child->getY());
        }
        t.note ("guerrero workbench: " + juce::String (interactive)
                + " interactive controls under its own root, "
                + juce::String (nameless) + " of them anonymous");
        t.check (interactive > 0 && nameless == 0,
                 "Guerrero workbench: the naming pass reaches its controls",
                 juce::String (interactive) + " interactive / " + namelessList);

        workbench.setTab (0);
        t.check (workbench.curvePreviewBounds().getWidth() > 0
                     && workbench.curvePreviewBounds().getHeight() > 0,
                 "Guerrero workbench: the curve preview reserves a strip",
                 juce::String (workbench.curvePreviewBounds().getWidth()) + "x"
                     + juce::String (workbench.curvePreviewBounds().getHeight()));

        workbench.setTab (1);
        t.check (workbench.rhythmCanvasBoundsForTest().getHeight() > 0,
                 "Guerrero workbench: the rhythm canvas is laid out",
                 juce::String (workbench.rhythmCanvasBoundsForTest().getHeight()));
        t.check (workbench.eventsCanvasBoundsForTest().getHeight() > 0,
                 "Guerrero workbench: the event notation is laid out",
                 juce::String (workbench.eventsCanvasBoundsForTest().getHeight()));

        workbench.setTab (3);
        t.check (workbench.massCanvasBoundsForTest().getHeight() > 0,
                 "Guerrero workbench: the mass canvas is laid out",
                 juce::String (workbench.massCanvasBoundsForTest().getHeight()));
        t.check (workbench.getTab() == 3
                     && juce::String (upic::GuerreroWorkbench::tabName (3)) == "Masses",
                 "Guerrero workbench: the tabs switch");

        wb.closeGuerreroWorkbench();
        t.check (! workbench.isVisible(), "Guerrero workbench: it closes");
    }

    // --- W6: guarded autosave and restore ----------------------------------
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("upic_autosave_"
                                            + juce::String (juce::Random::getSystemRandom()
                                                                .nextInt (1000000)));
        dir.createDirectory();
        const auto autosaveFile = dir.getChildFile ("guerrero-autosave.json");
        autosaveFile.deleteFile();

        auto firstOwner = std::make_unique<MainComponent> (true);
        auto& first = *firstOwner;
        first.setSize (1280, 800);
        HostTestAccess::setGuerreroAutosaveFile (first, autosaveFile);
        HostTestAccess::setGuerreroComposition (first, c);
        first.showGuerreroWorkbench();
        auto& workbench = HostTestAccess::guerreroWorkbench (first);
        auto& document = HostTestAccess::guerreroDocument (first);

        t.check (workbench.statusText().contains ("Autosave: unsaved"),
                 "Workbench autosave: a new working document starts unsaved",
                 workbench.statusText());

        const auto revisionBefore = document.revision();
        const auto undoBefore = document.undoCount();
        juce::String editError;
        t.check (! workbench.applyKnots (0, "x y z", editError)
                     && ! autosaveFile.existsAsFile()
                     && document.revision() == revisionBefore
                     && document.undoCount() == undoBefore
                     && workbench.statusText().contains ("Autosave: unsaved"),
                 "Workbench autosave: a refused edit writes nothing",
                 editError);

        const bool applied = workbench.applyKnots (0, "0 7.5 1\n2 8.5 1", editError);
        t.check (applied && autosaveFile.existsAsFile()
                     && autosaveFile.getSize() > 0
                     && document.revision() == revisionBefore + 1
                     && document.undoCount() == undoBefore + 1
                     && std::abs (document.composition().envelopes[0].knots[0].log2Hz
                                  - 7.5) < 1.0e-9
                     && workbench.statusText().contains ("Autosave: saved"),
                 "Workbench autosave: a committed edit saves one undo step and reports saved",
                 editError + " / " + workbench.statusText());

        const auto savedIdentity = document.identity();

        // Reopen: a fresh shell restores the same content from the snapshot.
        auto reopenedOwner = std::make_unique<MainComponent> (true);
        auto& reopened = *reopenedOwner;
        reopened.setSize (1280, 800);
        HostTestAccess::setGuerreroAutosaveFile (reopened, autosaveFile);
        const bool restored = HostTestAccess::restoreGuerreroDocumentAutosave (reopened);
        t.check (restored
                     && HostTestAccess::guerreroDocument (reopened).hasDocument()
                     && HostTestAccess::guerreroDocument (reopened).identity() == savedIdentity
                     && std::abs (HostTestAccess::guerreroDocument (reopened)
                                      .composition().envelopes[0].knots[0].log2Hz
                                  - 7.5) < 1.0e-9
                     && ! HostTestAccess::guerreroDocument (reopened).canUndo()
                     && HostTestAccess::guerreroWorkbench (reopened).statusText().contains (
                            "Autosave: saved"),
                 "Workbench autosave: reopen restores the working document",
                 HostTestAccess::guerreroAutosaveStatus (reopened));

        // A failed write is reported and leaves the blocked destination alone;
        // the edit itself still commits and autosave adds no undo step.
        autosaveFile.deleteFile();
        autosaveFile.createDirectory();
        const auto keep = autosaveFile.getChildFile ("keep.txt");
        keep.replaceWithText ("not empty");
        const auto revisionBeforeFail = document.revision();
        const auto undoBeforeFail = document.undoCount();
        t.check (workbench.addCurve (0, editError)
                     && document.revision() == revisionBeforeFail + 1
                     && document.undoCount() == undoBeforeFail + 1
                     && HostTestAccess::guerreroAutosaveFailed (first)
                     && workbench.statusText().contains ("Autosave: failed")
                     && workbench.statusText().contains ("last saved")
                     && autosaveFile.isDirectory() && keep.existsAsFile(),
                 "Workbench autosave: a failed write is reported and leaves the destination alone",
                 editError + " / " + workbench.statusText());
        autosaveFile.deleteRecursively();

        // A malformed snapshot is refused and leaves a fresh shell empty.
        const auto corruptFile = dir.getChildFile ("corrupt-autosave.json");
        corruptFile.replaceWithText ("{ not a composition");
        auto corruptOwner = std::make_unique<MainComponent> (true);
        auto& corrupt = *corruptOwner;
        corrupt.setSize (1280, 800);
        HostTestAccess::setGuerreroAutosaveFile (corrupt, corruptFile);
        const bool corruptRestored = HostTestAccess::restoreGuerreroDocumentAutosave (corrupt);
        t.check (! corruptRestored
                     && ! HostTestAccess::guerreroDocument (corrupt).hasDocument()
                     && HostTestAccess::guerreroAutosaveStatus (corrupt).contains ("failed"),
                 "Workbench autosave: a malformed snapshot is refused safely",
                 HostTestAccess::guerreroAutosaveStatus (corrupt));

        dir.deleteRecursively();
    }

    // --- W6: structured workbench editors ----------------------------------
    {
        auto w6Owner = std::make_unique<MainComponent> (true);
        auto& w6 = *w6Owner;
        w6.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (w6, c);
        w6.showGuerreroWorkbench();
        auto& wb = HostTestAccess::guerreroWorkbench (w6);
        auto& doc = HostTestAccess::guerreroDocument (w6);
        juce::String w6Error;

        t.check (wb.directWritableTextEditorCountForTest() == 0,
                 "Workbench W6: the workbench exposes no direct writable raw parser editor",
                 juce::String (wb.directWritableTextEditorCountForTest()));

        // --- Geometry: the typed knots table with Add/Remove/Duplicate ----
        t.check (wb.knotTableRowCountForTest() == 2
                     && wb.knotTableColumnCountForTest() == 4
                     && wb.knotTableCaptionForTest (0) == "Time"
                     && wb.knotTableCaptionForTest (1) == "log2(Hz)"
                     && wb.knotTableCaptionForTest (2) == "Amplitude"
                     && wb.knotTableCaptionForTest (3) == "Flags",
                 "Workbench W6: the knots table loads the selected curve into typed columns",
                 wb.knotTableTextForTest());

        t.check (wb.knotTableAddRowForTest() && wb.knotTableRowCountForTest() == 3
                     && wb.knotTableSetCellForTest (0, 1, "7.25")
                     && wb.knotTableSetCellForTest (2, 0, "8")
                     && wb.knotTableSetCellForTest (2, 1, "8.25")
                     && wb.knotTableSetCellForTest (2, 2, "1"),
                 "Workbench W6: a knot row can be added and edited cell by cell");
        const auto knotRevision = doc.revision();
        const auto knotUndo = doc.undoCount();
        t.check (wb.applyKnotsFromTable (w6Error)
                     && doc.revision() == knotRevision + 1
                     && doc.undoCount() == knotUndo + 1
                     && doc.composition().envelopes[0].knots.size() == 3
                     && std::abs (doc.composition().envelopes[0].knots[0].log2Hz - 7.25)
                            < 1.0e-9
                     && std::abs (doc.composition().envelopes[0].knots[2].time - 8.0)
                            < 1.0e-9,
                 "Workbench W6: the knots table applies as one revision", w6Error);
        t.check (wb.undoEdit (w6Error)
                     && doc.composition().envelopes[0].knots.size() == 2
                     && wb.knotTableRowCountForTest() == 2,
                 "Workbench W6: one undo restores the curve and the table", w6Error);

        t.check (wb.knotTableDuplicateRowForTest (0)
                     && wb.knotTableRowCountForTest() == 3
                     && wb.knotTableRemoveRowForTest (2)
                     && wb.knotTableRowCountForTest() == 2,
                 "Workbench W6: a knot row can be duplicated and removed");

        const auto badKnotRevision = doc.revision();
        wb.knotTableSetCellForTest (0, 1, "oops");
        t.check (! wb.applyKnotsFromTable (w6Error) && w6Error.isNotEmpty()
                     && wb.knotTableValidationForTest().isNotEmpty()
                     && doc.revision() == badKnotRevision,
                 "Workbench W6: an invalid knot cell is refused inline and changes nothing",
                 w6Error);
        wb.knotTableSetCellForTest (0, 1, "6.64385619");

        // --- Layers: the typed meters/phrases/grids/segments tables --------
        t.check (wb.layerTableRowCountForTest (0) == 0
                     && wb.layerTableColumnCountForTest (0) == 3
                     && wb.layerTableColumnCountForTest (1) == 5
                     && wb.layerTableColumnCountForTest (2) == 3
                     && wb.layerTableColumnCountForTest (3) == 9,
                 "Workbench W6: the layers tables declare their typed columns");

        // Meters: add, fill, apply; a repeated measure is refused inline.
        t.check (wb.layerTableAddRowForTest (0)
                     && wb.layerTableSetCellForTest (0, 0, 0, "1")
                     && wb.layerTableSetCellForTest (0, 0, 1, "3")
                     && wb.layerTableSetCellForTest (0, 0, 2, "4"),
                 "Workbench W6: a meter row can be added and filled");
        const auto meterRevision = doc.revision();
        const auto meterUndo = doc.undoCount();
        t.check (wb.applyLayerTableForTest (0, w6Error)
                     && doc.revision() == meterRevision + 1
                     && doc.undoCount() == meterUndo + 1
                     && doc.composition().meters.size() == 1
                     && doc.composition().meters[0].numerator == 3,
                 "Workbench W6: the meters table applies as one revision", w6Error);
        t.check (wb.layerTableDuplicateRowForTest (0, 0)
                     && wb.layerTableRowCountForTest (0) == 2,
                 "Workbench W6: a meter row can be duplicated");
        const auto badMeterRevision = doc.revision();
        t.check (! wb.applyLayerTableForTest (0, w6Error) && w6Error.isNotEmpty()
                     && wb.layerTableValidationForTest (0).isNotEmpty()
                     && doc.revision() == badMeterRevision,
                 "Workbench W6: duplicate meter measures are refused inline", w6Error);
        t.check (wb.undoEdit (w6Error)
                     && doc.composition().meters.empty()
                     && wb.layerTableRowCountForTest (0) == 0,
                 "Workbench W6: the meters edit undoes and reloads the table", w6Error);

        // Phrases: choice + text cells.
        t.check (wb.layerTableAddRowForTest (1)
                     && wb.layerTableSetCellForTest (1, 0, 0, "7")
                     && wb.layerTableSetCellForTest (1, 0, 1, "articulation")
                     && wb.layerTableSetCellForTest (1, 0, 2, "1")
                     && wb.layerTableSetCellForTest (1, 0, 3, "4")
                     && wb.layerTableSetCellForTest (1, 0, 4, "Opening"),
                 "Workbench W6: a phrase row can be added and filled with typed fields");
        const auto phraseRevision = doc.revision();
        t.check (wb.applyLayerTableForTest (1, w6Error)
                     && doc.revision() == phraseRevision + 1
                     && doc.composition().phrases.size() == 1
                     && doc.composition().phrases[0].id == 7
                     && doc.composition().phrases[0].kind
                            == guerrero::PhraseKind::Articulation
                     && doc.composition().phrases[0].name == "Opening",
                 "Workbench W6: the phrases table applies its choice and text cells",
                 w6Error);
        t.check (wb.undoEdit (w6Error) && doc.composition().phrases.empty(),
                 "Workbench W6: the phrases edit undoes", w6Error);

        // Grids: a subdivision outside 4..32 is refused inline before apply.
        t.check (wb.layerTableAddRowForTest (2)
                     && wb.layerTableSetCellForTest (2, 0, 0, "1")
                     && wb.layerTableSetCellForTest (2, 0, 1, "1")
                     && wb.layerTableSetCellForTest (2, 0, 2, "3 4 4 4"),
                 "Workbench W6: a grid row can be added and filled");
        const auto badGridRevision = doc.revision();
        t.check (! wb.applyLayerTableForTest (2, w6Error)
                     && w6Error.contains ("4..32")
                     && doc.revision() == badGridRevision,
                 "Workbench W6: an out-of-range grid subdivision is refused inline",
                 w6Error);
        t.check (wb.layerTableSetCellForTest (2, 0, 2, "4 4 4 4"),
                 "Workbench W6: the grid cell can be corrected");
        const auto gridRevision = doc.revision();
        t.check (wb.applyLayerTableForTest (2, w6Error)
                     && doc.revision() == gridRevision + 1
                     && doc.composition().rhythmGrids.size() == 1
                     && doc.composition().rhythmGrids[0].measures.size() == 1
                     && doc.composition().rhythmGrids[0].measures[0].subdivisions.size() == 4,
                 "Workbench W6: the grids table applies as one revision", w6Error);
        t.check (wb.undoEdit (w6Error) && doc.composition().rhythmGrids.empty(),
                 "Workbench W6: the grids edit undoes", w6Error);

        // Segments: invalid voices refused inline; valid row applies.
        t.check (wb.layerTableAddRowForTest (3)
                     && wb.layerTableSetCellForTest (3, 0, 0, "1")
                     && wb.layerTableSetCellForTest (3, 0, 1, "seg")
                     && wb.layerTableSetCellForTest (3, 0, 2, "proportional")
                     && wb.layerTableSetCellForTest (3, 0, 3, "16")
                     && wb.layerTableSetCellForTest (3, 0, 4, "0")
                     && wb.layerTableSetCellForTest (3, 0, 5, "2")
                     && wb.layerTableSetCellForTest (3, 0, 6, "4")
                     && wb.layerTableSetCellForTest (3, 0, 7, "2")
                     && wb.layerTableSetCellForTest (3, 0, 8, "0"),
                 "Workbench W6: a segment row can be added and filled");
        const auto badSegmentRevision = doc.revision();
        t.check (! wb.applyLayerTableForTest (3, w6Error)
                     && w6Error.contains ("1..128")
                     && doc.revision() == badSegmentRevision,
                 "Workbench W6: an out-of-range segment voice is refused inline",
                 w6Error);
        t.check (wb.layerTableSetCellForTest (3, 0, 8, "1"),
                 "Workbench W6: the segment voice cell can be corrected");
        const auto segmentRevision = doc.revision();
        t.check (wb.applyLayerTableForTest (3, w6Error)
                     && doc.revision() == segmentRevision + 1
                     && doc.composition().segmentations.size() == 1
                     && doc.composition().segmentations[0].name == "seg"
                     && doc.composition().segmentations[0].sourceVoices.size() == 1
                     && doc.composition().segmentations[0].sourceVoices[0] == 1,
                 "Workbench W6: the segments table applies as one revision", w6Error);
        t.check (wb.undoEdit (w6Error) && doc.composition().segmentations.empty(),
                 "Workbench W6: the segments edit undoes", w6Error);

        // --- Events: the structured form replaces the raw line parser ------
        // The fixture already carries its two projection events; the form
        // adds after them, so the added event is the last in start order.
        wb.setDocument (&doc);
        const int eventsBeforeForm = (int) doc.composition().events.size();
        wb.setEventFormForTest (8, 1, false, 60, 0.8, 1, 2);
        t.check (wb.eventFieldsTextForTest() == "8 1 60 0.8 1 2",
                 "Workbench W6: the event form builds canonical text from typed fields",
                 wb.eventFieldsTextForTest());
        const auto eventRevision = doc.revision();
        t.check (wb.addEventFromFormForTest (w6Error)
                     && doc.revision() == eventRevision + 1
                     && (int) doc.composition().events.size() == eventsBeforeForm + 1
                     && doc.composition().events.back().pitch.has_value()
                     && doc.composition().events.back().pitch->value == 60
                     && std::abs (doc.composition().events.back().dynamics - 0.8) < 1.0e-9
                     && doc.composition().events.back().articulation == 1
                     && doc.composition().events.back().flags == 2,
                 "Workbench W6: the event form adds one undoable event", w6Error);
        wb.setEventFormForTest (8, 1, false, 62, 0.5, 0, 0);
        t.check (wb.editEventFromFormForTest (eventsBeforeForm, w6Error)
                     && doc.composition().events.back().pitch->value == 62
                     && std::abs (doc.composition().events.back().dynamics - 0.5) < 1.0e-9,
                 "Workbench W6: the event form edits the selected event", w6Error);
        const auto badEventRevision = doc.revision();
        wb.setEventFormForTest (10, 1, false, 60, 0.8, 0, 0);
        wb.setEventChordForTest ({ "72", "x" });
        t.check (! wb.addEventFromFormForTest (w6Error)
                     && w6Error.contains ("chord")
                     && doc.revision() == badEventRevision,
                 "Workbench W6: an invalid chord pitch is refused before the document changes",
                 w6Error);
        wb.setEventFormForTest (10, 1, true, 0, 0.8, 0, 0);
        wb.setEventChordForTest ({ "72" });
        t.check (! wb.addEventFromFormForTest (w6Error)
                     && w6Error.contains ("rest")
                     && doc.revision() == badEventRevision,
                 "Workbench W6: a rest with chord pitches is refused", w6Error);
        wb.setEventFormForTest (10, 1, true, 0, 0.8, 0, 0);
        t.check (wb.addEventFromFormForTest (w6Error)
                     && (int) doc.composition().events.size() == eventsBeforeForm + 2
                     && ! doc.composition().events.back().pitch.has_value(),
                 "Workbench W6: a rest can be added from the structured form", w6Error);
        t.check (wb.undoEdit (w6Error)
                     && (int) doc.composition().events.size() == eventsBeforeForm + 1
                     && doc.composition().events.back().pitch->value == 62,
                 "Workbench W6: the form edits undo in one step", w6Error);

        // --- Transform form: fixed choice and parameters --------------------
        wb.setTransformFormForTest (4, 12, 0);
        t.check (wb.transformParamsTextForTest() == "12",
                 "Workbench W6: the transform form builds canonical parameters",
                 wb.transformParamsTextForTest());
        const auto transformRevision = doc.revision();
        t.check (wb.transformFormForTest (0, w6Error)
                     && doc.revision() == transformRevision + 1
                     && doc.composition().threads[0].transformOperations.size() == 1
                     && std::abs (doc.composition().threads[0].knots[0].log2Hz
                                  - (std::log2 (220.0) + 1.0)) < 1.0e-9,
                 "Workbench W6: the transform form applies one undoable operation",
                 w6Error);
        t.check (wb.undoEdit (w6Error), "Workbench W6: the transform form undoes", w6Error);
        wb.setTransformFormForTest (4, 1.5, 0);
        const auto badTransformRevision = doc.revision();
        t.check (! wb.transformFormForTest (0, w6Error)
                     && w6Error.contains ("whole semitone")
                     && doc.revision() == badTransformRevision,
                 "Workbench W6: a fractional transpose is refused before the document changes",
                 w6Error);
        wb.setTransformFormForTest (1, 0, 0);
        t.check (wb.transformParamsTextForTest().isEmpty()
                     && wb.transformFormForTest (0, w6Error),
                 "Workbench W6: a parameterless transform uses an empty parameter line",
                 w6Error);
        t.check (wb.undoEdit (w6Error), "Workbench W6: the retrograde undoes", w6Error);

        // --- Mass form: structured fields and references --------------------
        wb.setMassFormForTest (0, 4, 1, 1, { "3" });
        t.check (wb.massFieldsTextForTest() == "0 4 1 1 3",
                 "Workbench W6: the mass form builds canonical fields",
                 wb.massFieldsTextForTest());
        const auto massRevision = doc.revision();
        t.check (wb.massFormForTest (0, w6Error)
                     && doc.revision() == massRevision + 1
                     && doc.composition().masses[0].duration
                            == guerrero::RationalBeatTime (4, 1)
                     && doc.composition().masses[0].threadIds.size() == 1
                     && doc.composition().masses[0].threadIds[0] == 3,
                 "Workbench W6: the mass form applies one revision", w6Error);
        t.check (wb.undoEdit (w6Error), "Workbench W6: the mass form undoes", w6Error);

        wb.setMassFormForTest (0, 4, 1, 1, { "0" });
        const auto badMassRevision = doc.revision();
        t.check (! wb.massFormForTest (0, w6Error)
                     && w6Error.contains ("thread id")
                     && doc.revision() == badMassRevision,
                 "Workbench W6: an invalid mass thread id is refused before the document changes",
                 w6Error);
        wb.setMassFormForTest (0, 4, 1, 1, { "3" });
        t.check (! wb.massFormForTest (99, w6Error)
                     && doc.revision() == badMassRevision,
                 "Workbench W6: applying a mass form to no mass changes nothing", w6Error);

        // --- Section form: name, window and mass references -----------------
        wb.setSectionFormForTest ("II", 8, 8, { "10" });
        t.check (wb.sectionFieldsTextForTest() == "II 8 8 10",
                 "Workbench W6: the section form builds canonical fields",
                 wb.sectionFieldsTextForTest());
        const auto sectionRevision = doc.revision();
        t.check (wb.sectionFormForTest (0, w6Error)
                     && doc.revision() == sectionRevision + 1
                     && doc.composition().sections[0].name == "II"
                     && doc.composition().sections[0].duration
                            == guerrero::RationalBeatTime (8, 1)
                     && doc.composition().sections[0].massIds.size() == 1
                     && doc.composition().sections[0].massIds[0] == 10,
                 "Workbench W6: the section form applies one revision", w6Error);
        t.check (wb.undoEdit (w6Error), "Workbench W6: the section form undoes", w6Error);

        wb.setSectionFormForTest ("Bad name", 0, 8, { "10" });
        const auto badSectionRevision = doc.revision();
        t.check (! wb.sectionFormForTest (0, w6Error)
                     && w6Error.contains ("name")
                     && doc.revision() == badSectionRevision,
                 "Workbench W6: a section name with whitespace is refused before the document changes",
                 w6Error);
        wb.setSectionFormForTest ("I", 0, 8, { "0" });
        t.check (! wb.sectionFormForTest (0, w6Error)
                     && w6Error.contains ("mass id")
                     && doc.revision() == badSectionRevision,
                 "Workbench W6: an invalid section mass id is refused before the document changes",
                 w6Error);

        // --- Rhythm structured controls: grid, yacente, policy, seed --------
        t.check (wb.rhythmFieldsForTest()
                     && wb.gridTextForTest() == "6 5 6 4"
                     && wb.yacenteTextForTest() == "3 2",
                 "Workbench W6: the rhythm controls hold the structured default grid and yacente",
                 wb.gridTextForTest() + " / " + wb.yacenteTextForTest());
        wb.setGridItemsForTest ({ "3", "5", "6", "4" });
        t.check (! wb.rhythmFieldsForTest()
                     && wb.rhythmFieldsErrorForTest().contains ("4-32"),
                 "Workbench W6: a grid subdivision outside 4-32 is refused inline",
                 wb.rhythmFieldsErrorForTest());
        wb.setGridItemsForTest ({ "6", "5", "6" });
        t.check (! wb.rhythmFieldsForTest()
                     && wb.rhythmFieldsErrorForTest().contains ("four"),
                 "Workbench W6: a grid of the wrong length is refused inline",
                 wb.rhythmFieldsErrorForTest());
        wb.setGridItemsForTest ({ "6", "5", "6", "4" });
        wb.setYacenteItemsForTest ({ "0" });
        t.check (! wb.rhythmFieldsForTest()
                     && wb.rhythmFieldsErrorForTest().contains ("at least 1"),
                 "Workbench W6: a zero yacente count is refused inline",
                 wb.rhythmFieldsErrorForTest());
        wb.setYacenteItemsForTest ({ "3:1", "2:0.5" });
        wb.setDurationPolicyForTest (2);
        wb.setRepeatForTest (2);
        t.check (wb.rhythmFieldsForTest()
                     && wb.rhythmFieldsErrorForTest().isEmpty()
                     && wb.yacenteTextForTest() == "3:1 2:0.5",
                 "Workbench W6: weighted yacente tokens and policy commit cleanly",
                 wb.rhythmFieldsErrorForTest());
        wb.setYacenteItemsForTest ({ "3", "2" });
        wb.setDurationPolicyForTest (0);
        wb.setRepeatForTest (3);

        // --- Schedule table: typed columns and inline placement validation --
        wb.setDocument (&doc);
        t.check (wb.scheduleTableRowCountForTest() == 4,
                 "Workbench W6: the schedule table loads the four texture segments",
                 juce::String (wb.scheduleTableRowCountForTest()));
        t.check (wb.validateScheduleTableForTest (w6Error)
                     && wb.scheduleTableValidationForTest().isEmpty(),
                 "Workbench W6: the preset schedule validates", w6Error);
        wb.scheduleTableSetCellForTest (0, 3, "bad");
        t.check (! wb.validateScheduleTableForTest (w6Error)
                     && w6Error.contains ("mass:group")
                     && wb.scheduleTableValidationForTest().contains ("mass:group"),
                 "Workbench W6: an invalid schedule placement is refused inline",
                 w6Error);

        w6.closeGuerreroWorkbench();
    }

    // --- Phase 3: the unified workspace shell -------------------------------
#if UPIC_LAB_WORKSPACE
    {
        // Plugin-mode host component: no audio device is opened, so the
        // checks drive the audio callback and the workspace deterministically.
        auto wsOwner = std::make_unique<MainComponent> (true);
        auto& ws = *wsOwner;
        ws.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (ws, c);
        t.check (HostTestAccess::projectGuerreroComposition (ws) == 1
                     && ws.staleGuerreroArcCount() == 0,
                 "Lab workspace: the shared document projects fresh",
                 juce::String (ws.staleGuerreroArcCount()));

        t.check (! HostTestAccess::isLabWorkspaceActive (ws)
                     && HostTestAccess::labWorkspace (ws) == nullptr
                     && HostTestAccess::labWorkspaceCreatedCount (ws) == 0,
                 "Lab workspace: Performance starts active and the lab is not built yet");

        // The host transport is playing when the workspace switch is pressed.
        ws.prepareToPlay (256, 1000.0);
        SelfTestAccess::clickPlay (ws);
        t.check (SelfTestAccess::isPlaying (ws),
                 "Lab workspace: the host transport plays before the switch");

        ws.showLabWorkspace();
        LabWorkspace* labWs = HostTestAccess::labWorkspace (ws);
        t.check (HostTestAccess::isLabWorkspaceActive (ws) && labWs != nullptr
                     && HostTestAccess::labWorkspaceCreatedCount (ws) == 1
                     && labWs->isVisible() && labWs->getParentComponent() == &ws,
                 "Lab workspace: first entry creates the lab once and shows it");
        auto& lab = labWs->labComponent();
        t.check (! lab.isStandalonePlayback(),
                 "Lab workspace: the host owns the audio device (the lab has no PlaybackEngine)");
        t.check (SelfTestAccess::stopPending (ws) || ! SelfTestAccess::isPlaying (ws),
                 "Lab workspace: entering the lab stops the host transport",
                 juce::String ((int) SelfTestAccess::transportState (ws)));

        // Space must not start the hidden Performance transport while the lab
        // is the active workspace.
        const bool spaceHandled = ws.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
        t.check (! spaceHandled
                     && (SelfTestAccess::stopPending (ws) || ! SelfTestAccess::isPlaying (ws)),
                 "Lab workspace: Space does not start the Performance transport behind the lab");

        // Without a host audio adapter the lab's Play must never construct its
        // own audio device; with the Phase 4 adapter it uses the host's audio.
        lab.togglePlayback();
        t.check (! lab.isStandalonePlayback() && HostTestAccess::labPlaybackActive (ws),
                 "Lab workspace: lab Play uses the shared host audio adapter, not a second device",
                 HostTestAccess::labPlaybackError (ws));

        // Leaving and re-entering reuses the same instance.
        ws.showPerformanceWorkspace();
        t.check (! HostTestAccess::isLabWorkspaceActive (ws) && ! labWs->isVisible(),
                 "Lab workspace: Performance hides the lab");
        t.check (! HostTestAccess::labPlaybackActive (ws),
                 "Lab workspace: leaving the lab releases the lab audition");
        ws.showLabWorkspace();
        t.check (HostTestAccess::isLabWorkspaceActive (ws) && HostTestAccess::labWorkspace (ws) == labWs
                     && HostTestAccess::labWorkspaceCreatedCount (ws) == 1,
                 "Lab workspace: re-entry reuses the same instance");

        // The workbench and the lab read the same document and revision; the
        // workbench opens above the lab.
        auto& sharedDoc = HostTestAccess::guerreroDocument (ws);
        auto& workbench = HostTestAccess::guerreroWorkbench (ws);
        const auto revision0 = sharedDoc.revision();
        const auto identity0 = sharedDoc.identity();
        ws.showGuerreroWorkbench();
        t.check (workbench.isVisible()
                     && ws.getIndexOfChildComponent (&workbench)
                            > ws.getIndexOfChildComponent (labWs)
                     && HostTestAccess::workbenchSidebarOpen (ws)
                     && (bool) ws.sessionSettingsToVar()
                                     .getProperty ("workbenchSidebarOpen", false),
                 "Lab workspace: the workbench opens above the lab and remembers it is open");
        t.check (workbench.statusText().contains ("revision "
                     + juce::String ((juce::int64) revision0)),
                 "Lab workspace: the workbench reports the shared document and revision",
                 workbench.statusText());

        // W6: resizing the sidebar survives a workspace switch.
        SelfTestAccess::workbenchSidebarDragStart (ws);
        const int wsWidthBefore = ws.workbenchSidebarWidth();
        SelfTestAccess::workbenchSidebarDragBy (ws, 50);
        const int wsWidthAfter = ws.workbenchSidebarWidth();
        ws.showPerformanceWorkspace();
        t.check (workbench.isVisible()
                     && wsWidthAfter == wsWidthBefore - 50
                     && ws.workbenchSidebarWidth() == wsWidthAfter
                     && workbench.getWidth() == wsWidthAfter,
                 "Lab workspace: the sidebar width survives a workspace switch",
                 juce::String (wsWidthBefore) + " -> " + juce::String (wsWidthAfter));
        ws.showLabWorkspace();
        SelfTestAccess::workbenchSidebarReset (ws);
        ws.closeGuerreroWorkbench();
        t.check (! workbench.isVisible()
                     && ! HostTestAccess::workbenchSidebarOpen (ws)
                     && ! (bool) ws.sessionSettingsToVar()
                                      .getProperty ("workbenchSidebarOpen", true),
                 "Lab workspace: the workbench closes back to the lab and remembers it is closed");

        // A workbench edit through the shared document marks the host
        // projection stale; undoing it from the lab clears the staleness.
        juce::String wsError;
        const auto envelopesBefore = (int) sharedDoc.composition().envelopes.size();
        const bool addedCurve = workbench.addCurve (0, wsError);
        t.check (addedCurve
                     && sharedDoc.revision() == revision0 + 1
                     && (int) sharedDoc.composition().envelopes.size() == envelopesBefore + 1
                     && ws.staleGuerreroArcCount() == 1,
                 "Lab workspace: a workbench edit marks the host projection stale",
                 wsError);

        lab.undoDocument();
        t.check (sharedDoc.revision() == revision0
                     && sharedDoc.identity() == identity0
                     && ws.staleGuerreroArcCount() == 0,
                 "Lab workspace: undo from the lab reverses the workbench edit and refreshes the projection",
                 juce::String (ws.staleGuerreroArcCount()));

        lab.redoDocument();
        t.check (sharedDoc.revision() == revision0 + 1
                     && ws.staleGuerreroArcCount() == 1,
                 "Lab workspace: redo from the lab moves the same history",
                 juce::String (ws.staleGuerreroArcCount()));

        ws.showPerformanceWorkspace();
        ws.showGuerreroWorkbench();
        const juce::KeyPress undoKey ('z', juce::ModifierKeys (juce::ModifierKeys::commandModifier), 0);
        const juce::KeyPress redoKey ('Z', juce::ModifierKeys (juce::ModifierKeys::commandModifier
                                                           | juce::ModifierKeys::shiftModifier), 0);
        t.check (! HostTestAccess::isLabWorkspaceActive (ws) && workbench.isVisible()
                     && workbench.keyPressed (undoKey) && sharedDoc.revision() == revision0
                     && sharedDoc.identity() == identity0 && ws.staleGuerreroArcCount() == 0,
                 "Workbench shortcut: Command/Ctrl+Z undoes a shared revision in Performance");
        t.check (workbench.keyPressed (redoKey) && sharedDoc.revision() == revision0 + 1
                     && ws.staleGuerreroArcCount() == 1,
                 "Workbench shortcut: Command/Ctrl+Shift+Z redoes the shared revision in Performance");
        ws.closeGuerreroWorkbench();
        ws.showLabWorkspace();

        ws.undoGuerreroDocument();
        t.check (sharedDoc.revision() == revision0
                     && sharedDoc.identity() == identity0
                     && ws.staleGuerreroArcCount() == 0
                     && workbench.statusText().contains ("no stale arcs"),
                 "Lab workspace: the host's undo moves the same history and clears staleness",
                 workbench.statusText());

        // A lab New composition is a labelled commit on the shared document;
        // the workbench status follows the same revision.
        compositionlab::StarterOptions options;
        options.name = "Workspace starter";
        lab.createStarter (options);
        t.check (sharedDoc.revision() == revision0 + 1
                     && sharedDoc.composition().name == "Workspace starter"
                     && sharedDoc.nextUndoLabel() == "New composition"
                     && ws.staleGuerreroArcCount() == 1,
                 "Lab workspace: a lab edit commits the shared history and marks the projection stale",
                 juce::String ((juce::int64) sharedDoc.revision()));
        t.check (workbench.statusText().contains ("revision "
                     + juce::String ((juce::int64) sharedDoc.revision())),
                 "Lab workspace: the workbench follows a lab edit's revision",
                 workbench.statusText());

        lab.undoDocument();
        t.check (sharedDoc.revision() == revision0
                     && sharedDoc.identity() == identity0
                     && sharedDoc.nextRedoLabel() == "New composition"
                     && ws.staleGuerreroArcCount() == 0,
                 "Lab workspace: undoing the lab edit restores the projected identity",
                 juce::String (ws.staleGuerreroArcCount()));

        lab.redoDocument();
        t.check (sharedDoc.revision() == revision0 + 1
                     && ws.staleGuerreroArcCount() == 1,
                 "Lab workspace: redoing the lab edit marks the projection stale again");

        // W6: the Lab <-> Workbench handoff keeps one document and history.
        // Bring Lab to workbench opens the sidebar over the live lab, and
        // Open in Lab returns to the same lab instance without a file load.
        const auto handoffRevision = sharedDoc.revision();
        const auto handoffIdentity = sharedDoc.identity();
        ws.showLabWorkspace();
        ws.bringLabToWorkbench();
        t.check (workbench.isVisible()
                     && HostTestAccess::isLabWorkspaceActive (ws)
                     && HostTestAccess::labWorkspace (ws) == labWs
                     && sharedDoc.revision() == handoffRevision
                     && sharedDoc.identity() == handoffIdentity,
                 "Lab workspace: Bring Lab to workbench keeps the same document and history");
        ws.showPerformanceWorkspace();
        t.check (! HostTestAccess::isLabWorkspaceActive (ws) && workbench.isVisible()
                     && sharedDoc.revision() == handoffRevision
                     && sharedDoc.identity() == handoffIdentity,
                 "Lab workspace: switching to Performance keeps the workbench open on the same document");
        ws.showLabWorkspace();
        t.check (HostTestAccess::isLabWorkspaceActive (ws) && workbench.isVisible()
                     && HostTestAccess::labWorkspace (ws) == labWs
                     && sharedDoc.revision() == handoffRevision,
                 "Lab workspace: returning to the lab keeps the workbench open");
        ws.openLabFromWorkbench();
        t.check (! workbench.isVisible()
                     && HostTestAccess::isLabWorkspaceActive (ws)
                     && HostTestAccess::labWorkspace (ws) == labWs
                     && sharedDoc.revision() == handoffRevision
                     && sharedDoc.identity() == handoffIdentity,
                 "Lab workspace: Open in Lab returns to the same document without a file round-trip");

        ws.showPerformanceWorkspace();
        t.check (! HostTestAccess::isLabWorkspaceActive (ws) && ! labWs->isVisible()
                     && HostTestAccess::labWorkspaceCreatedCount (ws) == 1,
                 "Lab workspace: returning to Performance hides the lab without rebuilding it");

        // --- lab layout: the Tabs/Grid switch, wrapping and scrolling ------
        // With the toolbar snapped, a narrow Performance window raises its
        // 3-dot overflow controls. Entering the lab hides them, and a resize
        // while the lab is up re-runs the Performance layout behind it without
        // ever raising them above the lab.
        SelfTestAccess::setSnapUi (ws, true);
        ws.setSize (560, 420);
        ws.resized();
        t.check (HostTestAccess::hostOverflowVisible (ws),
                 "Lab layout: a narrow snapped Performance layout raises its 3-dot overflow");
        ws.showLabWorkspace();
        t.check (! HostTestAccess::hostOverflowVisible (ws),
                 "Lab layout: entering the lab hides the host's 3-dot overflow");
        ws.setSize (540, 400);
        ws.resized();
        t.check (HostTestAccess::isLabWorkspaceActive (ws)
                     && ! HostTestAccess::hostOverflowVisible (ws),
                 "Lab layout: resizing while the lab is active never raises the host's 3-dot overflow above it");
        SelfTestAccess::setSnapUi (ws, false);

        auto& labUi = labWs->labComponent();
        labUi.setTabsView (false);
        ws.setSize (560, 420);
        const auto gridAtNarrow = labUi.scoreGridBounds();
        t.check (labUi.isScoreGridVisible() && ! labUi.isTabsPanelVisible()
                     && gridAtNarrow.getWidth() > 0
                     && gridAtNarrow.getHeight()
                            >= upic::ui_metrics::surfaces::labMinBodyHeight
                     && labUi.tabsButtonBounds().getWidth() > 0
                     && labUi.tabsButtonBounds().getHeight() > 0
                     && labUi.labCanScrollVertically()
                     && labUi.contentBounds().getHeight() > gridAtNarrow.getBottom(),
                 "Lab layout: a narrow, short window keeps the grid and scrolls the lab",
                 "grid " + gridAtNarrow.toString()
                     + " content " + labUi.contentBounds().toString());

        labUi.setTabsView (true);
        t.check (labUi.isTabsView() && labUi.isTabsPanelVisible()
                     && ! labUi.isScoreGridVisible()
                     && labUi.tabsPanelBounds().getWidth() > 0,
                 "Lab layout: the Tabs/Grid switch shows the tabs screen in place of the grid");

        bool everyTabScrolls = true;
        juce::String scrollDetail;
        for (int tab = 0; tab < 6; ++tab)
        {
            labUi.selectTab (tab);
            auto* viewport = labUi.currentTabViewport();
            if (viewport == nullptr || viewport->getViewedComponent() == nullptr
                || ! viewport->canScrollVertically()
                || ! viewport->getVerticalScrollBar().isVisible())
            {
                everyTabScrolls = false;
                scrollDetail << " tab " << tab << " no vertical scroll;";
                continue;
            }
            viewport->setViewPosition (0, 0);
            const int top = viewport->getViewPositionY();
            viewport->setViewPosition (0, 1000000);
            if (viewport->getViewPositionY() <= top)
            {
                everyTabScrolls = false;
                scrollDetail << " tab " << tab << " did not move;";
            }
            viewport->setViewPosition (0, 0);
            if (viewport->getViewedComponent()->getWidth()
                    < upic::ui_metrics::surfaces::labTabMinContentWidth)
            {
                everyTabScrolls = false;
                scrollDetail << " tab " << tab << " too narrow;";
            }
        }
        t.check (everyTabScrolls,
                 "Lab layout: every tab page scrolls vertically when the panel is short",
                 scrollDetail);

        // Wide again: the grid and the tab panel share the body, and the
        // switch still swaps the tab screen in and back out.
        ws.setSize (1280, 800);
        labUi.setTabsView (false);
        const auto gridAtWide = labUi.scoreGridBounds();
        const auto tabsAtWide = labUi.tabsPanelBounds();
        t.check (labUi.isScoreGridVisible() && labUi.isTabsPanelVisible()
                     && gridAtWide.getWidth()
                            >= upic::ui_metrics::surfaces::labMinSplitGridWidth
                     && tabsAtWide.getWidth()
                            == upic::ui_metrics::surfaces::labSidePanelWidth,
                 "Lab layout: a wide window keeps the grid and the tab panel side by side",
                 "grid " + gridAtWide.toString() + " tabs " + tabsAtWide.toString());
        labUi.setTabsView (true);
        t.check (labUi.isTabsView() && labUi.isTabsPanelVisible()
                     && ! labUi.isScoreGridVisible()
                     && labUi.tabsPanelBounds().getWidth() > tabsAtWide.getWidth(),
                 "Lab layout: the Tabs/Grid switch widens the tabs screen over the body");
        labUi.setTabsView (false);
        t.check (labUi.isScoreGridVisible() && labUi.isTabsPanelVisible(),
                 "Lab layout: the Tabs/Grid switch returns to the grid");

        // Leaving the lab restores the shell's layout, overflow included.
        SelfTestAccess::setSnapUi (ws, true);
        ws.setSize (560, 420);
        ws.showPerformanceWorkspace();
        t.check (! HostTestAccess::isLabWorkspaceActive (ws)
                     && HostTestAccess::hostOverflowVisible (ws),
                 "Lab layout: returning to Performance restores the host's 3-dot overflow");
    }

    // --- Lab: segment list, poured ownership and exact removal ---------------
    {
        auto note = [] (guerrero::EventId id, int halfBeatIndex)
        {
            guerrero::MusicalEvent event;
            event.id = id;
            event.voiceId = 1;
            event.startTime =
                guerrero::RationalBeatTime ((int64_t) halfBeatIndex, 2);
            event.duration = guerrero::RationalBeatTime (1, 2);
            event.pitch = guerrero::QuarterTonePitch{60 + halfBeatIndex};
            event.dynamics = 0.8;
            return event;
        };
        guerrero::Composition seedValue;
        seedValue.name = "lab pour";
        for (int i = 0; i < 16; ++i)
            seedValue.events.push_back (note ((guerrero::EventId) (i + 1), i));

        upic::GuerreroDocument doc;
        doc.setComposition (seedValue);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        t.check (lab->hasComposition(),
                 "Lab pour: the shared document reaches the laboratory");

        t.check (lab->takeSampleForTest(),
                 "Lab pour: a sample is taken from the measure range",
                 lab->statusTextForTest());
        lab->dumpSampleForTest();
        const auto afterPour = doc.composition();
        const auto pouredCount = (int) afterPour.secondLayer.size();
        const auto segmentId =
            afterPour.segmentations.empty() ? 0u
                                            : afterPour.segmentations[0].id;
        t.check (afterPour.segmentations.size() == 1 && pouredCount > 0
                     && (int) afterPour.segmentations[0].pouredEventIds.size()
                            == pouredCount,
                 "Lab pour: the segment records the second-layer events it poured",
                 lab->statusTextForTest());
        t.check (lab->segmentListRowCountForTest() == 1
                     && lab->selectedSegmentRowForTest() == 0
                     && lab->segmentPouredCountForTest (0) == pouredCount
                     && lab->selectedSegmentInScoreForTest() == segmentId,
                 "Lab segments: the list shows the new pour and highlights it in the score",
                 lab->statusTextForTest());

        // Save and reload: the ownership link is part of the document.
        const auto savedPour = guerrero::saveComposition (afterPour);
        const auto loadedPour =
            savedPour.success ? guerrero::loadComposition (savedPour.text)
                              : guerrero::CompositionLoadResult{};
        t.check (loadedPour.success
                     && loadedPour.composition.segmentations.size() == 1
                     && loadedPour.composition.segmentations[0].pouredEventIds
                            == afterPour.segmentations[0].pouredEventIds,
                 "Lab pour: the poured-event ownership survives save/load",
                 savedPour.error + loadedPour.error);

        // Two reloaded segments, each owning its own second-layer events.
        guerrero::Composition two = seedValue;
        auto layerEvent = [&note] (guerrero::EventId id, int beat)
        {
            auto event = note (id, 0);
            event.startTime = guerrero::RationalBeatTime ((int64_t) beat, 1);
            return event;
        };
        two.secondLayer = {layerEvent (101, 8), layerEvent (102, 9),
                           layerEvent (201, 10), layerEvent (202, 11)};
        guerrero::Segmentation first;
        first.id = 1;
        first.name = "first";
        first.sourceStart = guerrero::RationalBeatTime (0, 1);
        first.sourceDuration = guerrero::RationalBeatTime (4, 1);
        first.destinationStart = guerrero::RationalBeatTime (8, 1);
        first.destinationDuration = guerrero::RationalBeatTime (2, 1);
        first.slotCount = 8;
        first.pouredEventIds = {101, 102};
        guerrero::Segmentation second = first;
        second.id = 2;
        second.name = "second";
        second.destinationStart = guerrero::RationalBeatTime (12, 1);
        second.pouredEventIds = {201, 202};
        two.segmentations = {first, second};
        const auto twoSaved = guerrero::saveComposition (two);
        const auto twoLoaded =
            twoSaved.success ? guerrero::loadComposition (twoSaved.text)
                             : guerrero::CompositionLoadResult{};
        t.check (two.validate() && twoSaved.success && twoLoaded.success
                     && twoLoaded.composition.segmentations.size() == 2,
                 "Lab segments: the two-segment fixture round-trips",
                 twoSaved.error + twoLoaded.error);

        upic::GuerreroDocument doc2;
        doc2.setComposition (twoLoaded.success ? twoLoaded.composition : two);
        auto lab2 = std::make_unique<CompositionLabComponent>();
        lab2->setSize (1280, 800);
        lab2->setDocument (&doc2);
        t.check (lab2->segmentListRowCountForTest() == 2
                     && lab2->segmentPouredCountForTest (0) == 2
                     && lab2->segmentPouredCountForTest (1) == 2
                     && lab2->selectedSegmentRowForTest() == 1,
                 "Lab segments: reloaded ownership gives the right poured counts");
        t.check (lab2->selectSegmentRowForTest (0)
                     && lab2->selectedSegmentInScoreForTest() == 1,
                 "Lab segments: choosing a row highlights that segment in the score");
        t.check (lab2->selectSecondLayerEventInScoreForTest (2)
                     && lab2->selectedSegmentRowForTest() == 1
                     && lab2->selectedSegmentInScoreForTest() == 2,
                 "Lab segments: selecting a poured event in the score selects its row");
        t.check (lab2->selectSegmentRowForTest (0)
                     && lab2->removeSelectedSegmentForTest(),
                 "Lab segments: Remove deletes the selected segment",
                 lab2->statusTextForTest());
        {
            const auto remaining = doc2.composition();
            t.check (remaining.segmentations.size() == 1
                         && remaining.segmentations[0].id == 2
                         && remaining.secondLayer.size() == 2
                         && remaining.secondLayer[0].id == 201
                         && remaining.secondLayer[1].id == 202
                         && remaining.validate(),
                     "Lab segments: removing a segment removes exactly its poured events",
                     remaining.getValidationErrors().empty()
                         ? juce::String() : juce::String (remaining.getValidationErrors().front()));
        }

        lab2->undoDocument();
        t.check (doc2.composition().segmentations.size() == 2
                     && doc2.composition().secondLayer.size() == 4
                     && lab2->segmentListRowCountForTest() == 2,
                 "Lab segments: undo restores the removed segment and its poured events");

        lab2->deleteEventForTest (true, 201);
        {
            const auto afterDelete = doc2.composition();
            t.check (afterDelete.secondLayer.size() == 3
                         && afterDelete.segmentations.size() == 2
                         && afterDelete.segmentations[1].pouredEventIds.size() == 1
                         && afterDelete.segmentations[1].pouredEventIds[0] == 202
                         && lab2->segmentPouredCountForTest (1) == 1
                         && afterDelete.validate(),
                     "Lab segments: deleting a poured event prunes its ownership",
                     lab2->statusTextForTest());
        }
        lab2.reset();

        // Two pours in a row: Undo poured removes only the newest segment and
        // its own second-layer events.
        upic::GuerreroDocument doc3;
        doc3.setComposition (seedValue);
        auto lab3 = std::make_unique<CompositionLabComponent>();
        lab3->setSize (1280, 800);
        lab3->setDocument (&doc3);
        const bool firstSample = lab3->takeSampleForTest();
        lab3->dumpSampleForTest();
        t.check (firstSample && lab3->segmentCountForTest() == 1,
                 "Lab pour: the first pour commits", lab3->statusTextForTest());
        const auto firstIds =
            doc3.composition().segmentations[0].pouredEventIds;
        const bool secondSample = lab3->takeSampleForTest();
        lab3->dumpSampleForTest();
        t.check (secondSample && lab3->segmentCountForTest() == 2
                     && lab3->selectedSegmentRowForTest() == 1,
                 "Lab pour: the second pour commits and is selected",
                 lab3->statusTextForTest());
        const auto secondIds =
            doc3.composition().segmentations[1].pouredEventIds;
        t.check (! firstIds.empty() && ! secondIds.empty()
                     && firstIds != secondIds
                     && doc3.composition().secondLayer.size()
                            == firstIds.size() + secondIds.size(),
                 "Lab pour: each pour owns distinct second-layer events");
        lab3->undoPouredForTest();
        {
            const auto afterUndo = doc3.composition();
            t.check (afterUndo.segmentations.size() == 1
                         && afterUndo.segmentations[0].pouredEventIds == firstIds
                         && afterUndo.secondLayer.size() == firstIds.size()
                         && lab3->segmentPouredCountForTest (0)
                                == (int) firstIds.size()
                         && afterUndo.validate(),
                     "Lab pour: Undo poured removes only the last pour's events",
                     lab3->statusTextForTest());
        }
        lab3->undoDocument();
        t.check (doc3.composition().segmentations.size() == 2
                     && doc3.composition().secondLayer.size()
                            == firstIds.size() + secondIds.size()
                     && lab3->segmentCountForTest() == 2
                     && lab3->segmentPouredCountForTest (1)
                            == (int) secondIds.size(),
                 "Lab pour: document undo restores the poured segment and its events");
        lab3.reset();

        // Multi-selection: Shift/Ctrl tap builds a set, Delete removes the whole
        // set in one undo revision.
        upic::GuerreroDocument doc4;
        doc4.setComposition (seedValue);
        auto lab4 = std::make_unique<CompositionLabComponent>();
        lab4->setSize (1280, 800);
        lab4->setDocument (&doc4);
        t.check (lab4->selectEventInScoreForTest (false, 0)
                     && lab4->selectEventInScoreForTest (false, 1, true)
                     && lab4->selectEventInScoreForTest (false, 2, true)
                     && lab4->scoreSelectionCountForTest() == 3,
                 "Lab multi-select: toggling adds events to the selection");
        t.check (lab4->selectEventInScoreForTest (false, 2, true)
                     && lab4->scoreSelectionCountForTest() == 2
                     && lab4->selectedEventInScoreForTest() == 2,
                 "Lab multi-select: toggling an event again removes it");
        const auto revBeforeMulti = doc4.revision();
        const auto undoBeforeMulti = doc4.undoCount();
        t.check (lab4->deleteSelectedEventsForTest(),
                 "Lab multi-select: delete removes the selected set",
                 lab4->statusTextForTest());
        {
            const auto afterMulti = doc4.composition();
            const bool keptOthers = std::all_of (
                afterMulti.events.begin(), afterMulti.events.end(),
                [] (const guerrero::MusicalEvent& event)
                { return event.id != 1 && event.id != 2; });
            t.check (afterMulti.events.size() == 14 && keptOthers
                         && doc4.revision() == revBeforeMulti + 1
                         && doc4.undoCount() == undoBeforeMulti + 1,
                     "Lab multi-select: the delete is one undo revision",
                     "events " + juce::String ((int) afterMulti.events.size())
                         + " rev " + juce::String ((int) doc4.revision()));
        }
        lab4->undoDocument();
        t.check (doc4.composition().events.size() == 16
                     && doc4.composition().events[0].id == 1
                     && doc4.composition().events[1].id == 2,
                 "Lab multi-select: undo restores the whole deleted set");
        lab4.reset();

        // Multi-selection across second-layer segments prunes both owners and
        // is undone as one revision.
        upic::GuerreroDocument doc5;
        doc5.setComposition (two);
        auto lab5 = std::make_unique<CompositionLabComponent>();
        lab5->setSize (1280, 800);
        lab5->setDocument (&doc5);
        t.check (lab5->selectEventInScoreForTest (true, 0)
                     && lab5->selectEventInScoreForTest (true, 2, true)
                     && lab5->scoreSelectionCountForTest() == 2
                     && lab5->selectedSegmentRowForTest() == 1
                     && lab5->selectedSegmentInScoreForTest() == 2,
                 "Lab multi-select: a second-layer set syncs the owning segment row");
        const auto revBeforeLayerMulti = doc5.revision();
        const auto undoBeforeLayerMulti = doc5.undoCount();
        t.check (lab5->deleteSelectedEventsForTest(),
                 "Lab multi-select: delete removes the second-layer set",
                 lab5->statusTextForTest());
        {
            const auto afterLayer = doc5.composition();
            t.check (afterLayer.secondLayer.size() == 2
                         && afterLayer.secondLayer[0].id == 102
                         && afterLayer.secondLayer[1].id == 202
                         && afterLayer.segmentations[0].pouredEventIds
                                == std::vector<guerrero::EventId>{102}
                         && afterLayer.segmentations[1].pouredEventIds
                                == std::vector<guerrero::EventId>{202}
                         && lab5->segmentPouredCountForTest (0) == 1
                         && lab5->segmentPouredCountForTest (1) == 1
                         && doc5.revision() == revBeforeLayerMulti + 1
                         && doc5.undoCount() == undoBeforeLayerMulti + 1
                         && afterLayer.validate(),
                     "Lab multi-select: the delete prunes every owner in one revision",
                     afterLayer.getValidationErrors().empty()
                         ? juce::String() : juce::String (afterLayer.getValidationErrors().front()));
        }
        lab5->undoDocument();
        t.check (doc5.composition().secondLayer.size() == 4
                     && doc5.composition().segmentations[0].pouredEventIds
                            == std::vector<guerrero::EventId>{101, 102}
                     && doc5.composition().segmentations[1].pouredEventIds
                            == std::vector<guerrero::EventId>{201, 202}
                     && lab5->segmentPouredCountForTest (0) == 2
                     && lab5->segmentPouredCountForTest (1) == 2,
                 "Lab multi-select: undo restores the second-layer set and ownership");
        lab5.reset();

        // First-layer event list deletion: Remove selected and Clear first
        // layer are visible controls over composition.events, keep the
        // second-layer pours, and undo as one revision.
        {
            auto gridFor = [] (guerrero::VoiceId voice)
            {
                guerrero::RhythmGrid grid;
                grid.voiceId = voice;
                grid.measures = {{0, {4, 4, 4, 4}}};
                return grid;
            };
            guerrero::Composition multi = seedValue;
            for (int i = 0; i < 4; ++i)
            {
                auto event = note ((guerrero::EventId) (17 + i), i);
                event.voiceId = 2;
                multi.events.push_back (event);
            }
            multi.secondLayer = {layerEvent (101, 8), layerEvent (102, 9),
                                 layerEvent (201, 10), layerEvent (202, 11)};
            for (auto& event : multi.secondLayer)
                if (event.id >= 200)
                    event.voiceId = 2;
            multi.segmentations = {first, second};
            for (auto& segment : multi.segmentations)
                segment.sourceVoices = {1, 2};
            multi.rhythmGrids = {gridFor (1), gridFor (2)};

            upic::GuerreroDocument docList;
            docList.setComposition (multi);
            auto labList = std::make_unique<CompositionLabComponent>();
            labList->setSize (1280, 800);
            labList->setDocument (&docList);
            t.check (multi.validate()
                         && labList->firstLayerEventListRowCountForTest() == 20
                         && labList->firstLayerEventCountForTest() == 20,
                     "Lab first-layer list: the list mirrors composition.events",
                     multi.getValidationErrors().empty()
                         ? juce::String()
                         : juce::String (multi.getValidationErrors().front()));

            const auto revList = docList.revision();
            const auto undoList = docList.undoCount();
            t.check (labList->selectFirstLayerEventListRowForTest (0)
                         && labList->selectFirstLayerEventListRowForTest (1, true)
                         && labList->removeSelectedFirstLayerEventForTest(),
                     "Lab first-layer list: Remove selected deletes the selected rows",
                     labList->statusTextForTest());
            {
                const auto afterList = docList.composition();
                const bool keptIds = std::none_of (
                    afterList.events.begin(), afterList.events.end(),
                    [] (const guerrero::MusicalEvent& event)
                    { return event.id == 1 || event.id == 2; });
                t.check (afterList.events.size() == 18 && keptIds
                             && afterList.secondLayer.size() == 4
                             && afterList.segmentations.size() == 2
                             && docList.revision() == revList + 1
                             && docList.undoCount() == undoList + 1
                             && afterList.validate(),
                         "Lab first-layer list: removing events keeps pours and is one revision",
                         afterList.getValidationErrors().empty()
                             ? juce::String()
                             : juce::String (afterList.getValidationErrors().front()));
            }
            labList->undoDocument();
            t.check (docList.composition().events.size() == 20
                         && labList->firstLayerEventListRowCountForTest() == 20,
                     "Lab first-layer list: undo restores the deleted events");

            t.check (labList->clearFirstLayerEventsForTest(),
                     "Lab first-layer list: Clear first layer removes every event",
                     labList->statusTextForTest());
            {
                const auto afterClear = docList.composition();
                t.check (afterClear.events.empty()
                             && afterClear.secondLayer.size() == 4
                             && afterClear.segmentations.size() == 2
                             && afterClear.validate(),
                         "Lab first-layer list: clearing keeps the second layer valid",
                         afterClear.getValidationErrors().empty()
                             ? juce::String()
                             : juce::String (afterClear.getValidationErrors().front()));
            }
            labList->undoDocument();
            t.check (docList.composition().events.size() == 20,
                     "Lab first-layer list: undo restores a cleared first layer");

            // Voice deletion through the Voices tab: every event of the voice,
            // its poured copies, its rhythm grid and its source-voice entries
            // are removed, and the edit is undoable as one revision.
            upic::GuerreroDocument docVoice;
            docVoice.setComposition (multi);
            auto labVoice = std::make_unique<CompositionLabComponent>();
            labVoice->setSize (1280, 800);
            labVoice->setDocument (&docVoice);
            const int voice2Row =
                labVoice->voicePanelForTest().rowForVoiceForTest (2);
            t.check (labVoice->voiceRowCountForTest() == 2 && voice2Row >= 0
                         && labVoice->selectVoiceRowForTest (voice2Row)
                         && labVoice->selectedVoiceForTest() == 2,
                     "Lab voices: the dashboard selects the voice row to delete");
            const auto revVoice = docVoice.revision();
            const auto undoVoice = docVoice.undoCount();
            t.check (labVoice->deleteSelectedVoiceForTest(),
                     "Lab voices: Delete voice runs for the selected voice");
            {
                const auto afterVoice = docVoice.composition();
                const bool noVoice2 = std::all_of (
                    afterVoice.events.begin(), afterVoice.events.end(),
                    [] (const guerrero::MusicalEvent& event)
                    { return event.voiceId != 2; });
                const bool keptLayer = afterVoice.secondLayer.size() == 2
                    && afterVoice.secondLayer[0].id == 101
                    && afterVoice.secondLayer[1].id == 102;
                t.check (afterVoice.events.size() == 16 && noVoice2 && keptLayer
                             && afterVoice.segmentations.size() == 2
                             && afterVoice.segmentations[0].pouredEventIds
                                    == std::vector<guerrero::EventId>{101, 102}
                             && afterVoice.segmentations[1].pouredEventIds.empty()
                             && afterVoice.segmentations[0].sourceVoices
                                    == std::vector<guerrero::VoiceId>{1}
                             && afterVoice.segmentations[1].sourceVoices
                                    == std::vector<guerrero::VoiceId>{1}
                             && afterVoice.rhythmGrids.size() == 1
                             && afterVoice.rhythmGrids[0].voiceId == 1
                             && labVoice->voiceRowCountForTest() == 1
                             && labVoice->statusTextForTest().contains ("Deleted voice 2")
                             && docVoice.revision() == revVoice + 1
                             && docVoice.undoCount() == undoVoice + 1
                             && afterVoice.validate(),
                         "Lab voices: Delete voice removes its events, pours and grid cleanly",
                         afterVoice.getValidationErrors().empty()
                             ? labVoice->statusTextForTest()
                             : juce::String (afterVoice.getValidationErrors().front()));
            }
            labVoice->undoDocument();
            {
                const auto restored = docVoice.composition();
                t.check (restored.events.size() == 20
                             && restored.secondLayer.size() == 4
                             && restored.rhythmGrids.size() == 2
                             && restored.segmentations[0].sourceVoices
                                    == std::vector<guerrero::VoiceId>{1, 2}
                             && restored.segmentations[1].sourceVoices
                                    == std::vector<guerrero::VoiceId>{1, 2}
                             && restored.segmentations[1].pouredEventIds
                                    == std::vector<guerrero::EventId>{201, 202}
                             && labVoice->voiceRowCountForTest() == 2
                             && restored.validate(),
                         "Lab voices: undo restores the deleted voice and its records",
                         restored.getValidationErrors().empty()
                             ? juce::String()
                             : juce::String (restored.getValidationErrors().front()));
            }
            labVoice.reset();
            labList.reset();
        }
    }

    // --- Phase 4: one audio owner for the lab's audition --------------------
    {
        auto wsOwner = std::make_unique<MainComponent> (true);
        auto& ws = *wsOwner;
        ws.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (ws, c);
        ws.prepareToPlay (256, 44100.0);
        ws.showLabWorkspace();
        LabWorkspace* labWs = HostTestAccess::labWorkspace (ws);
        t.check (labWs != nullptr, "Lab audio: the host workspace owns the lab");
        if (labWs != nullptr)
        {
            auto& lab = labWs->labComponent();
            juce::AudioBuffer<float> audio (2, 256);
            juce::AudioSourceChannelInfo info (&audio, 0, 256);

            // The lab's Play renders the shared composition and the host's
            // audio callback streams it; no second audio device exists.
            lab.togglePlayback();
            t.check (HostTestAccess::labPlaybackActive (ws)
                         && HostTestAccess::labPlaybackLength (ws) > 0.0
                         && HostTestAccess::labPlaybackError (ws).isEmpty(),
                     "Lab audio: Play starts the host audio adapter",
                     HostTestAccess::labPlaybackError (ws));

            float magnitude = 0.0f;
            for (int block = 0; block < 8; ++block)
            {
                audio.clear();
                ws.getNextAudioBlock (info);
                magnitude = juce::jmax (magnitude,
                                        audio.getMagnitude (0, 0, 256));
            }
            t.check (magnitude > 0.0f,
                     "Lab audio: the host callback plays the rendered lab buffer",
                     juce::String (magnitude));
            t.check (HostTestAccess::labPlaybackPosition (ws) > 0.0,
                     "Lab audio: the host playhead advances",
                     juce::String (HostTestAccess::labPlaybackPosition (ws)));

            // Play/Stop toggles the host buffer off and the callback goes back
            // to silence.
            lab.togglePlayback();
            t.check (! HostTestAccess::labPlaybackActive (ws)
                         && upic::exactlyEqual (HostTestAccess::labPlaybackPosition (ws), 0.0),
                     "Lab audio: Stop releases the lab buffer");
            audio.clear();
            ws.getNextAudioBlock (info);
            t.check (upic::exactlyEqual (audio.getMagnitude (0, 0, 256), 0.0f),
                     "Lab audio: a stopped lab is silent in the host callback",
                     juce::String (audio.getMagnitude (0, 0, 256)));

            // Starting the host transport ends lab playback (one playing
            // surface), and stopping it lets the lab start again.
            lab.togglePlayback();
            t.check (HostTestAccess::labPlaybackActive (ws),
                     "Lab audio: the lab starts again after a stop");
            SelfTestAccess::clickPlay (ws);
            t.check (! HostTestAccess::labPlaybackActive (ws)
                         && SelfTestAccess::isPlaying (ws),
                     "Lab audio: starting the host transport ends lab playback");
            SelfTestAccess::clickStop (ws);
            for (int block = 0; block < 16; ++block)
            {
                audio.clear();
                ws.getNextAudioBlock (info);
            }
            t.check (! SelfTestAccess::isPlaying (ws)
                         && ! SelfTestAccess::stopPending (ws),
                     "Lab audio: the host transport stops cleanly after lab playback",
                     juce::String ((int) SelfTestAccess::transportState (ws)));

            // Entering Performance stops the lab audition.
            lab.togglePlayback();
            t.check (HostTestAccess::labPlaybackActive (ws),
                     "Lab audio: the lab plays before leaving");
            ws.showPerformanceWorkspace();
            t.check (! HostTestAccess::labPlaybackActive (ws),
                     "Lab audio: leaving the lab stops lab playback");
            ws.showLabWorkspace();

            // Seeking moves the host playback cursor.
            lab.togglePlayback();
            t.check (HostTestAccess::labPlaybackActive (ws),
                     "Lab audio: the lab plays before seeking");
            HostTestAccess::labSeek (ws, 0.5);
            audio.clear();
            ws.getNextAudioBlock (info);
            const double length = HostTestAccess::labPlaybackLength (ws);
            const double position = HostTestAccess::labPlaybackPosition (ws);
            t.check (length > 0.0 && position > 0.4 * length,
                     "Lab audio: seeking moves the host playback cursor",
                     juce::String (position) + " / " + juce::String (length));

            // A document edit stops the lab audition.
            compositionlab::StarterOptions starter;
            starter.name = "Lab audio edit";
            lab.createStarter (starter);
            t.check (! HostTestAccess::labPlaybackActive (ws),
                     "Lab audio: a document edit stops the lab audition");
        }

        // Without prepared audio the adapter reports the device error and
        // never starts a private device.
        auto idleOwner = std::make_unique<MainComponent> (true);
        auto& idle = *idleOwner;
        idle.setSize (1280, 800);
        HostTestAccess::setGuerreroComposition (idle, c);
        idle.showLabWorkspace();
        LabWorkspace* idleLabWs = HostTestAccess::labWorkspace (idle);
        if (idleLabWs != nullptr)
        {
            idleLabWs->labComponent().togglePlayback();
            t.check (! HostTestAccess::labPlaybackActive (idle)
                         && HostTestAccess::labPlaybackError (idle).contains ("audio")
                         && ! idleLabWs->labComponent().isStandalonePlayback(),
                     "Lab audio: Play without prepared audio reports the host device error",
                     HostTestAccess::labPlaybackError (idle));
        }
    }

    // --- Phase 5: shared recents and explicit handoff ----------------------
    {
        // One recent-document list for the shell and the laboratory, under the
        // application's own data folder (the same root as recovery/library).
        const auto sharedRecent = compositionlab::recentDocumentsFile();
        const auto appData = upic::paths::applicationDataDirectory();
        t.check (sharedRecent
                     == appData.getChildFile ("recent-documents.txt")
                     && ! sharedRecent.getFullPathName().contains ("CompositionLab"),
                 "Lab persistence: the shell and the lab share one recent list",
                 sharedRecent.getFullPathName());

        // The shared list helper keeps its contract on an explicit file.
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getChildFile ("opencode-p5-recent");
        dir.createDirectory();
        const auto a = dir.getChildFile ("a.json");
        const auto b = dir.getChildFile ("b.json");
        const auto listFile = dir.getChildFile ("recent.txt");
        a.replaceWithText ("{}");
        b.replaceWithText ("{}");
        listFile.deleteFile();
        auto list = compositionlab::rememberRecentDocument ({}, a);
        list = compositionlab::rememberRecentDocument (list, b);
        compositionlab::saveRecentDocuments (listFile, list);
        const auto loaded = compositionlab::loadRecentDocuments (listFile);
        t.check (loaded.size() == 2
                     && loaded[0] == b.getFullPathName()
                     && loaded[1] == a.getFullPathName(),
                 "Lab persistence: the shared recent list round-trips");
        a.deleteFile();
        b.deleteFile();
        listFile.deleteFile();
    }
#else
    juce::ignoreUnused (t);
#endif
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// W7: the Performance generator sidebar with live preview and one-step Apply.
//==============================================================================
void upic::runGeneratorSidebarChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION
    auto findComboByName = [] (juce::Component& root, const juce::String& name)
        -> juce::ComboBox*
    {
        std::function<juce::ComboBox* (juce::Component&)> walk =
            [&walk, &name] (juce::Component& c) -> juce::ComboBox*
        {
            if (c.getName() == name)
                if (auto* cb = dynamic_cast<juce::ComboBox*> (&c))
                    return cb;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = walk (*c.getChildComponent (i)))
                    return r;
            return nullptr;
        };
        return walk (root);
    };

    auto visibleInTree = [] (const juce::Component* c,
                             const juce::Component* stopAt)
    {
        while (c != nullptr && c != stopAt)
        {
            if (! c->isVisible()) return false;
            c = c->getParentComponent();
        }
        return stopAt == nullptr || stopAt->isVisible();
    };

    // Collect every visible +/- step button in the sidebar and report the
    // smallest hit box. Touch steppers must be at least 28 x 34 px. The walk
    // stops visibility checks at the sidebar itself: a standalone selftest
    // window is not attached to a desktop.
    auto collectStepButtons = [&visibleInTree] (juce::Component& root,
                                               int& count, int& minW, int& minH)
    {
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
            {
                const auto text = b->getButtonText();
                if ((text == "+" || text == "-")
                    && visibleInTree (b, &root))
                {
                    ++count;
                    minW = juce::jmin (minW, b->getWidth());
                    minH = juce::jmin (minH, b->getHeight());
                }
            }
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                walk (*c.getChildComponent (i));
        };
        walk (root);
    };

    auto fingerprintOf = [] (const std::vector<upic::Arc>& arcs)
    {
        juce::uint64 h = 1469598103934665603ULL;
        auto mix = [&h] (juce::uint64 v)
        {
            h ^= v;
            h *= 1099511628211ULL;
        };
        mix ((juce::uint64) arcs.size());
        for (const auto& a : arcs)
        {
            mix ((juce::uint64) a.points.size());
            for (const auto& p : a.points)
            {
                mix ((juce::uint64) (juce::int64) std::llround (p.t * 1.0e6));
                mix ((juce::uint64) (juce::int64) std::llround (p.freq * 1.0e3));
                mix ((juce::uint64) (juce::int64) std::llround ((double) p.i * 1.0e6));
            }
        }
        return h;
    };

    auto mcOwner = std::make_unique<MainComponent> (true);
    auto& mc = *mcOwner;
    mc.setSize (1280, 800);
    auto& sidebar = HostTestAccess::generatorSidebar (mc);

    // The toolbar combo keeps the generator ID contract 1..5 (5 = Guerrero).
    if (auto* gen = findComboByName (mc, "genBox"))
    {
        t.check (gen->getNumItems() == 5
                     && gen->getItemText (4).contains ("Guerrero"),
                 "Generator sidebar: the toolbar combo keeps generator ids 1..5",
                 gen->getItemText (4));
    }
    else
    {
        t.check (false, "Generator sidebar: the toolbar combo is present");
    }

    const int arcsBefore = SelfTestAccess::pageArcCount (mc, 0);
    const int undoBefore = mc.undoDepth();
    const auto revisionBefore = SelfTestAccess::documentRevision (mc);
    const auto pieceBefore = juce::JSON::toString (mc.pieceToVar(), false);

    // --- opening the sidebar docks it and draws a ghost preview ------------
    SelfTestAccess::showGeneratorSidebar (mc, 0);
    const int dockedWidth = HostTestAccess::generatorSidebarWidth (mc);
    t.check (HostTestAccess::generatorSidebarOpen (mc)
                 && sidebar.isVisible()
                 && SelfTestAccess::generatorSplitterVisible (mc)
                 && dockedWidth >= upic::ui_metrics::surfaces::generatorSidebarMinWidth
                 && dockedWidth <= upic::ui_metrics::surfaces::generatorSidebarMaxWidth
                 && sidebar.getWidth() == dockedWidth
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0
                 && SelfTestAccess::generatorScoreGhostCount (mc)
                        == SelfTestAccess::generatorPreviewArcCount (mc)
                 && sidebar.previewStatusText().contains ("Preview")
                 && sidebar.previewStatusText().contains ("not inserted"),
             "Generator sidebar: opening docks it and draws a live ghost preview",
             juce::String (dockedWidth) + " / " + sidebar.previewStatusText());

    // Preview must not touch the document, page, undo stack or serialized piece.
    t.check (SelfTestAccess::pageArcCount (mc, 0) == arcsBefore
                 && mc.undoDepth() == undoBefore
                 && SelfTestAccess::documentRevision (mc) == revisionBefore
                 && juce::JSON::toString (mc.pieceToVar(), false) == pieceBefore,
             "Generator sidebar: opening and previewing never mutates the document",
             "arcs " + juce::String (SelfTestAccess::pageArcCount (mc, 0))
                 + " undo " + juce::String (mc.undoDepth())
                 + " rev " + juce::String ((juce::int64) SelfTestAccess::documentRevision (mc)));

    // --- changing a parameter or generator refreshes the preview ----------
    const auto fp0 = fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc));
    t.check (sidebar.setNumberForTest ("seed", 2.0, true)
                 && fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc)) != fp0
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0
                 && SelfTestAccess::generatorScoreGhostCount (mc)
                        == SelfTestAccess::generatorPreviewArcCount (mc)
                 && SelfTestAccess::documentRevision (mc) == revisionBefore,
             "Generator sidebar: changing the seed immediately refreshes the preview ghost",
             sidebar.previewStatusText());

    const auto fpSeed = fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc));
    sidebar.setKindForTest (2, true);
    t.check (sidebar.selectedKind() == 2
                 && fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc)) != fpSeed
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0
                 && SelfTestAccess::documentRevision (mc) == revisionBefore,
             "Generator sidebar: changing the generator immediately refreshes the preview ghost",
             sidebar.previewStatusText());

    // Invalid text refuses inline, clears the stale ghost and never edits.
    const bool invalidRefused = sidebar.commitTextForTest ("f1", "not a number");
    const juce::String invalidStatus = sidebar.previewStatusText();
    t.check (! invalidRefused
                 && sidebar.fieldHasErrorForTest ("f1")
                 && invalidStatus.contains ("refused")
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 0
                 && SelfTestAccess::generatorScoreGhostCount (mc) == 0
                 && SelfTestAccess::documentRevision (mc) == revisionBefore,
             "Generator sidebar: an invalid field refuses and clears the preview ghost",
             invalidStatus);
    const bool fixed = sidebar.setNumberForTest ("f1", 4000.0, true);
    t.check (fixed
                 && ! sidebar.fieldHasErrorForTest ("f1")
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0,
             "Generator sidebar: fixing the field restores the preview",
             sidebar.previewStatusText());

    // Reset restores the current generator's defaults and refreshes.
    sidebar.setNumberForTest ("t0", 1.5, true);
    sidebar.pressResetForTest();
    t.check (sidebar.selectedKind() == 2
                 && std::abs (sidebar.numberForTest ("t0") - 0.0) < 1e-9
                 && std::abs (sidebar.numberForTest ("seed") - 1.0) < 1e-9
                 && std::abs (sidebar.numberForTest ("f1") - 4000.0) < 1e-9
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0
                 && SelfTestAccess::documentRevision (mc) == revisionBefore,
             "Generator sidebar: Reset restores defaults and refreshes the preview",
             sidebar.previewStatusText());

    // Clear preview removes the ghost without touching the document.
    sidebar.pressClearForTest();
    t.check (SelfTestAccess::generatorPreviewArcCount (mc) == 0
                 && SelfTestAccess::generatorScoreGhostCount (mc) == 0
                 && sidebar.previewStatusText().contains ("cleared")
                 && SelfTestAccess::documentRevision (mc) == revisionBefore,
             "Generator sidebar: Clear preview removes the ghost without editing the piece",
             sidebar.previewStatusText());

    // --- Apply is exactly one undo step -----------------------------------
    sidebar.setKindForTest (0, true);
    const int expectedFromPreview = SelfTestAccess::generatorPreviewArcCount (mc);
    const int pageBeforeApply = SelfTestAccess::pageArcCount (mc, 0);
    const int undoBeforeApply = mc.undoDepth();
    const auto revBeforeApply = SelfTestAccess::documentRevision (mc);
    const bool applied = SelfTestAccess::applyGeneratorSidebar (mc);
    t.check (applied
                 && expectedFromPreview > 0
                 && SelfTestAccess::pageArcCount (mc, 0)
                        == pageBeforeApply + expectedFromPreview
                 && mc.undoDepth() == undoBeforeApply + 1
                 && SelfTestAccess::documentRevision (mc) > revBeforeApply
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 0
                 && SelfTestAccess::generatorScoreGhostCount (mc) == 0
                 && sidebar.previewStatusText().contains ("Applied"),
             "Generator sidebar: Apply inserts exactly the previewed arcs as one undo step",
             sidebar.previewStatusText() + " arcs "
                 + juce::String (SelfTestAccess::pageArcCount (mc, 0)));
    mc.undo();
    t.check (SelfTestAccess::pageArcCount (mc, 0) == pageBeforeApply
                 && mc.undoDepth() == undoBeforeApply,
             "Generator sidebar: one undo removes the whole generated batch",
             juce::String (SelfTestAccess::pageArcCount (mc, 0)) + " / undo "
                 + juce::String (mc.undoDepth()));

    // --- Guerrero recipe: structured fields, seeds list, target mode -------
    const auto revisionBeforeGuerrero = SelfTestAccess::documentRevision (mc);
    sidebar.setKindForTest (4, true);
    t.check (sidebar.selectedKind() == 4
                 && sidebar.seedsForTest().size() == 3
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 1
                 && SelfTestAccess::generatorScoreGhostCount (mc) == 1
                 && SelfTestAccess::documentRevision (mc) == revisionBeforeGuerrero
                 && sidebar.previewStatusText().contains ("not inserted"),
             "Generator sidebar: Guerrero selection previews one arc from the recipe",
             sidebar.previewStatusText());

    const auto fpRecipe = fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc));
    sidebar.setNumberForTest ("g.bpm", 127.0, true);
    t.check (SelfTestAccess::generatorPreviewArcCount (mc) == 1
                 && fingerprintOf (SelfTestAccess::generatorPreviewArcs (mc)) != fpRecipe,
             "Generator sidebar: changing a Guerrero recipe field refreshes its preview",
             sidebar.previewStatusText());

    // The seeds list is structured: remove one -> refused, add it back -> ok.
    t.check (sidebar.removeSeedForTest (0)
                 && sidebar.seedsForTest().size() == 2
                 && sidebar.previewStatusText().contains ("three")
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 0,
             "Generator sidebar: the seeds list rejects a recipe without three seeds",
             sidebar.previewStatusText());
    t.check (sidebar.addSeedForTest ("20261118")
                 && sidebar.seedsForTest().size() == 3
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 1,
             "Generator sidebar: adding the third seed restores the Guerrero preview",
             sidebar.previewStatusText());

    sidebar.pressResetForTest();
    t.check (std::abs (sidebar.numberForTest ("g.lowerRough") - 0.35) < 1e-9
                 && std::abs (sidebar.numberForTest ("g.bpm") - 120.0) < 1e-9
                 && sidebar.seedsForTest().size() == 3
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 1,
             "Generator sidebar: Reset restores the Guerrero recipe defaults",
             sidebar.previewStatusText());

    // Target selection stamps the committed Guerrero arc's mode.
    sidebar.setTargetForTest (1, false);
    const int guErrPageBefore = SelfTestAccess::pageArcCount (mc, 0);
    const int guErrUndoBefore = mc.undoDepth();
    const bool guErrApplied = SelfTestAccess::applyGeneratorSidebar (mc);
    const bool guErrHasLast = ! HostTestAccess::page (mc, 0).arcs.empty();
    const int guErrMode = guErrHasLast ? HostTestAccess::page (mc, 0).arcs.back().mode : -1;
    const bool guErrHasProvenance =
        guErrHasLast && HostTestAccess::page (mc, 0).arcs.back().hasGuerrero;
    t.check (guErrApplied
                 && SelfTestAccess::pageArcCount (mc, 0) == guErrPageBefore + 1
                 && mc.undoDepth() == guErrUndoBefore + 1
                 && guErrHasProvenance
                 && guErrMode == 1
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 0,
             "Generator sidebar: Apply commits the Guerrero recipe with the selected target in one undo step",
             "mode " + juce::String (guErrMode) + " / " + sidebar.previewStatusText());
    mc.undo();
    t.check (SelfTestAccess::pageArcCount (mc, 0) == guErrPageBefore
                 && mc.undoDepth() == guErrUndoBefore,
             "Generator sidebar: one undo removes the Guerrero arc");

    // --- resize, clamp, persist, hide/restore -----------------------------
    sidebar.setKindForTest (0, true);
    const int widthBeforeDrag = HostTestAccess::generatorSidebarWidth (mc);
    SelfTestAccess::generatorSidebarDragStart (mc);
    SelfTestAccess::generatorSidebarDragBy (mc, -60);
    const int draggedWidth = HostTestAccess::generatorSidebarWidth (mc);
    t.check (draggedWidth == widthBeforeDrag + 60
                 && sidebar.getWidth() == draggedWidth
                 && (int) mc.sessionSettingsToVar()
                              .getProperty ("generatorSidebarWidth", 0) == draggedWidth,
             "Generator sidebar: dragging the splitter resizes it and remembers the width",
             juce::String (widthBeforeDrag) + " -> " + juce::String (draggedWidth));

    SelfTestAccess::generatorSidebarDragStart (mc);
    SelfTestAccess::generatorSidebarDragBy (mc, 5000);
    t.check (HostTestAccess::generatorSidebarWidth (mc)
                 == upic::ui_metrics::surfaces::generatorSidebarMinWidth,
             "Generator sidebar: a drag past the left edge clamps at the minimum",
             juce::String (HostTestAccess::generatorSidebarWidth (mc)));
    SelfTestAccess::generatorSidebarDragStart (mc);
    SelfTestAccess::generatorSidebarDragBy (mc, -5000);
    t.check (HostTestAccess::generatorSidebarWidth (mc)
                 == upic::ui_metrics::surfaces::generatorSidebarMaxWidth,
             "Generator sidebar: a drag past the right edge clamps at the maximum",
             juce::String (HostTestAccess::generatorSidebarWidth (mc)));

    SelfTestAccess::generatorSidebarDragStart (mc);
    SelfTestAccess::generatorSidebarDragBy (mc,
        HostTestAccess::generatorSidebarWidth (mc) - 340);
    const int rememberedWidth = HostTestAccess::generatorSidebarWidth (mc);
    const auto openSession = mc.sessionSettingsToVar();

    // A fresh shell gets the same docked width and open state back.
    auto restoredOwner = std::make_unique<MainComponent> (true);
    auto& restored = *restoredOwner;
    restored.setSize (1280, 800);
    restored.sessionSettingsFromVar (
        juce::JSON::parse (juce::JSON::toString (openSession)));
    SelfTestAccess::showGeneratorSidebar (restored, 0);
    t.check (HostTestAccess::generatorSidebarOpen (restored)
                 && SelfTestAccess::generatorSidebarVisible (restored)
                 && SelfTestAccess::generatorSplitterVisible (restored)
                 && HostTestAccess::generatorSidebarWidth (restored) == rememberedWidth
                 && HostTestAccess::generatorSidebar (restored).getWidth() == rememberedWidth
                 && (int) restored.sessionSettingsToVar()
                                .getProperty ("generatorSidebarWidth", 0)
                        == rememberedWidth,
             "Generator sidebar: the remembered width and open state survive a session reload",
             juce::String (HostTestAccess::generatorSidebarWidth (restored)) + " / "
                 + juce::String (rememberedWidth));

    // Hide via the sidebar's own Hide callback and check the hidden state.
    sidebar.pressHideForTest();
    t.check (! SelfTestAccess::generatorSidebarVisible (mc)
                 && ! SelfTestAccess::generatorSplitterVisible (mc)
                 && HostTestAccess::generatorSidebarWidth (mc) == 0
                 && ! HostTestAccess::generatorSidebarOpen (mc)
                 && SelfTestAccess::generatorPreviewArcCount (mc) == 0
                 && ! (bool) mc.sessionSettingsToVar()
                                 .getProperty ("generatorSidebarOpen", true),
             "Generator sidebar: Hide closes it, clears the ghost and remembers hidden");

    auto hiddenOwner = std::make_unique<MainComponent> (true);
    auto& hidden = *hiddenOwner;
    hidden.setSize (1280, 800);
    hidden.sessionSettingsFromVar (mc.sessionSettingsToVar());
    t.check (! HostTestAccess::generatorSidebarOpen (hidden)
                 && ! SelfTestAccess::generatorSidebarVisible (hidden)
                 && HostTestAccess::generatorSidebarWidth (hidden) == 0,
             "Generator sidebar: a hidden sidebar stays hidden on reload");

    // --- touch sizing and narrow (phone/tablet) sheet policy --------------
    SelfTestAccess::showGeneratorSidebar (mc, 0);
    SelfTestAccess::generatorSidebarDragStart (mc);
    SelfTestAccess::generatorSidebarReset (mc);
    t.check ((int) mc.sessionSettingsToVar()
                         .getProperty ("generatorSidebarWidth", -1) == 0
                 && HostTestAccess::generatorSidebarWidth (mc) > 0,
             "Generator sidebar: a splitter double-click resets the remembered width");

    // Tablet docked: step buttons are touch-sized.
    mc.setSize (1280, 800);
    mc.resized();
    int stepCount = 0, minStepW = 9999, minStepH = 9999;
    collectStepButtons (sidebar, stepCount, minStepW, minStepH);
    t.check (stepCount >= 10 && minStepW >= 28 && minStepH >= 34,
             "Generator sidebar: docked tablet step buttons are touch-sized",
             juce::String (stepCount) + " buttons, min "
                 + juce::String (minStepW) + "x" + juce::String (minStepH));

    // Phone: too narrow for shell + sidebar -> full-height sheet.
    mc.setSize (560, 800);
    mc.resized();
    t.check (mc.generatorInSheetMode()
                 && HostTestAccess::generatorSidebarWidth (mc) == 0
                 && ! SelfTestAccess::generatorSplitterVisible (mc)
                 && SelfTestAccess::generatorSidebarBounds (mc)
                        == mc.getLocalBounds()
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0,
             "Generator sidebar: a narrow phone window makes it a full-height sheet",
             SelfTestAccess::generatorSidebarBounds (mc).toString());

    stepCount = 0; minStepW = 9999; minStepH = 9999;
    collectStepButtons (sidebar, stepCount, minStepW, minStepH);
    t.check (stepCount >= 10 && minStepW >= 28 && minStepH >= 34,
             "Generator sidebar: phone sheet step buttons are touch-sized",
             juce::String (stepCount) + " buttons, min "
                 + juce::String (minStepW) + "x" + juce::String (minStepH));

    // Back to tablet restores the docked sidebar and its preview.
    mc.setSize (1280, 800);
    mc.resized();
    t.check (! mc.generatorInSheetMode()
                 && HostTestAccess::generatorSidebarWidth (mc) > 0
                 && SelfTestAccess::generatorSplitterVisible (mc)
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0,
             "Generator sidebar: returning to tablet width restores the docked sidebar");

#if UPIC_LAB_WORKSPACE
    // --- workspace switch: hide behind the lab and restore on return ------
    const int beforeSwitchWidth = HostTestAccess::generatorSidebarWidth (mc);
    const auto revisionBeforeSwitch = SelfTestAccess::documentRevision (mc);
    mc.showLabWorkspace();
    t.check (HostTestAccess::isLabWorkspaceActive (mc)
                 && HostTestAccess::generatorSidebarOpen (mc)
                 && ! SelfTestAccess::generatorSidebarVisible (mc)
                 && HostTestAccess::generatorSidebarWidth (mc) == 0
                 && SelfTestAccess::documentRevision (mc) == revisionBeforeSwitch,
             "Generator sidebar: entering the lab hides it without losing its open state");
    mc.showPerformanceWorkspace();
    t.check (! HostTestAccess::isLabWorkspaceActive (mc)
                 && SelfTestAccess::generatorSidebarVisible (mc)
                 && HostTestAccess::generatorSidebarOpen (mc)
                 && HostTestAccess::generatorSidebarWidth (mc) == beforeSwitchWidth
                 && SelfTestAccess::generatorPreviewArcCount (mc) > 0
                 && SelfTestAccess::documentRevision (mc) == revisionBeforeSwitch,
             "Generator sidebar: returning to Performance restores width, open state and preview",
             juce::String (HostTestAccess::generatorSidebarWidth (mc)) + " / "
                 + juce::String (beforeSwitchWidth));
#endif

    // Closing leaves no ghost and no document change.
    const auto revisionBeforeClose = SelfTestAccess::documentRevision (mc);
    SelfTestAccess::closeGeneratorSidebar (mc);
    t.check (! HostTestAccess::generatorSidebarOpen (mc)
                 && ! SelfTestAccess::generatorSidebarVisible (mc)
                 && SelfTestAccess::generatorScoreGhostCount (mc) == 0
                 && SelfTestAccess::documentRevision (mc) == revisionBeforeClose,
             "Generator sidebar: closing clears the preview but never changes the document",
             juce::String ((juce::int64) SelfTestAccess::documentRevision (mc)));
#else
    juce::ignoreUnused (t);
#endif
}

//==============================================================================
// W3: live previews, inline refusals and shared undo for Modulate, Reduce and
// the 3D station. A parameter or selection change refreshes a preview overlay
// without editing the document; Apply/Send commits one shared-history step and
// each panel's Undo button drives that same history.
//==============================================================================
void upic::runLabLivePreviewChecks (SelfTest& t)
{
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    auto makeFixture = []
    {
        guerrero::Composition seed;
        seed.name = "w3 live preview";
        seed.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
        for (int i = 0; i < 8; ++i)
        {
            guerrero::MusicalEvent event;
            event.id = (guerrero::EventId) (i + 1);
            event.voiceId = (guerrero::VoiceId) (1 + (i % 2));
            event.startTime = guerrero::RationalBeatTime (i, 2);
            event.duration = guerrero::RationalBeatTime (1, 2);
            event.pitch = guerrero::QuarterTonePitch{60 + (i % 2 ? 2 : 0)};
            event.dynamics = 0.5;
            event.materialId = (guerrero::MaterialId) (10 + (i % 2));
            seed.events.push_back (event);
        }
        return seed;
    };

    auto sameEvents = [] (const std::vector<guerrero::MusicalEvent>& a,
                          const std::vector<guerrero::MusicalEvent>& b)
    {
        if (a.size() != b.size())
            return false;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const auto& x = a[i];
            const auto& y = b[i];
            if (x.id != y.id || x.voiceId != y.voiceId
                || x.startTime != y.startTime || x.duration != y.duration
                || ! upic::exactlyEqual (x.dynamics, y.dynamics) || x.materialId != y.materialId)
                return false;
            if (x.pitch.has_value() != y.pitch.has_value())
                return false;
            if (x.pitch.has_value() && x.pitch->value != y.pitch->value)
                return false;
        }
        return true;
    };

    // --- Generate: debounced preview, last valid keeps, Send, no edit -------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& gen = lab->generatorPanelForTest();

        gen.selectGenerator ("cantor-set", false);
        t.check (gen.isPreviewPendingForTest()
                     && gen.statusTextForTest().contains ("Preview updating")
                     && ! gen.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: selecting a generator schedules a debounced preview without editing the document",
                 gen.statusTextForTest());

        gen.flushPreviewForTest();
        const auto* first = gen.previewEvents();
        t.check (gen.hasPreview() && first != nullptr && ! first->empty()
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) first->size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: flushing builds the preview overlay and leaves the document revision untouched",
                 gen.statusTextForTest());
        const size_t firstCount = first != nullptr ? first->size() : 0;

        gen.setParameterNumber ("iterations", 1.0, false);
        t.check (gen.isPreviewPendingForTest()
                     && gen.statusTextForTest().contains ("Preview updating")
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: a parameter change schedules a debounced preview without editing the document",
                 gen.statusTextForTest());
        gen.flushPreviewForTest();
        t.check (gen.hasPreview() && gen.previewEvents() != nullptr
                     && gen.previewEvents()->size() != firstCount
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) gen.previewEvents()->size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: the parameter change rebuilds the preview without editing the document",
                 gen.statusTextForTest());

        gen.selectGenerator ("image-pgm", false);
        gen.flushPreviewForTest();
        const auto validPgm =
            gen.previewEvents() != nullptr
                ? *gen.previewEvents()
                : std::vector<guerrero::MusicalEvent>{};
        t.check (gen.hasPreview() && ! validPgm.empty(),
                 "W3 Generate: selecting another generator previews its material",
                 gen.statusTextForTest());

        gen.setParameterNumber ("durationBeats", 0.001, true);
        t.check (gen.hasPreview() && gen.previewEvents() != nullptr
                     && gen.statusTextForTest().startsWith ("Preview failed")
                     && sameEvents (*gen.previewEvents(), validPgm)
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) validPgm.size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Generate: a failed preview keeps the last valid preview and reports inline",
                 gen.statusTextForTest());

        gen.sendToDocumentForTest();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents)
                     && gen.hasPreview()
                     && gen.statusTextForTest().startsWith ("Preview refused"),
                 "W3 Generate: Send refuses while the current parameters are invalid",
                 gen.statusTextForTest());

        gen.setParameterNumber ("durationBeats", 4.0, true);
        t.check (gen.hasPreview() && gen.previewEvents() != nullptr
                     && ! gen.statusTextForTest().startsWith ("Preview failed"),
                 "W3 Generate: fixing the parameters restores the preview",
                 gen.statusTextForTest());

        gen.setParameterNumber ("columns", 12.0, false);
        t.check (gen.isPreviewPendingForTest()
                     && gen.statusTextForTest().contains ("Preview updating"),
                 "W3 Generate: another change shows the updating status again",
                 gen.statusTextForTest());
        gen.cancelPreviewForTest();
        t.check (! gen.isPreviewPendingForTest() && ! gen.hasPreview()
                     && gen.statusTextForTest().contains ("cancelled")
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Generate: Cancel drops the pending preview and clears the overlay",
                 gen.statusTextForTest());

        gen.selectGenerator ("cantor-set", true);
        const int previewCount = gen.previewEvents() != nullptr
                                     ? (int) gen.previewEvents()->size()
                                     : 0;
        t.check (gen.hasPreview() && previewCount > 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Generate: choosing a generator previews again",
                 gen.statusTextForTest());
        gen.sendToDocumentForTest();
        t.check (doc.revision() == revision0 + 1
                     && doc.undoCount() == undo0 + 1
                     && doc.composition().events.size()
                            == baseEvents.size() + (size_t) previewCount
                     && ! gen.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && lab->statusTextForTest().contains ("Generate"),
                 "W3 Generate: Send commits the preview as one shared-history step",
                 lab->statusTextForTest());
        lab->undoDocument();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: document undo restores the pre-generator events",
                 lab->statusTextForTest());
    }

    // --- Generate completion: descriptor controls, Cantor, chaos, L-system, Bezier
    {
        t.check (compositionlab::ui::quarterToneNoteName (72) == "C4"
                     && compositionlab::ui::quarterToneNoteName (48) == "C3"
                     && compositionlab::ui::quarterToneNoteName (84) == "F#4"
                     && compositionlab::ui::quarterToneNoteName (73) == "C+4",
                 "W3 Generate: the quarter-tone note-name helper matches the score/voice names",
                 compositionlab::ui::quarterToneNoteName (73));

        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& gen = lab->generatorPanelForTest();
        const auto registry = guerrero::generator::GeneratorRegistry::builtins();

        bool allKinds = true;
        std::string missingKind;
        for (const auto& id : registry.ids())
        {
            gen.selectGenerator (id, false);
            const auto* generator = registry.find (id);
            const auto descriptor = generator->describe();
            const auto keys = gen.parameterKeysForTest();
            if (keys.size() != descriptor.params.size())
            {
                allKinds = false;
                missingKind = id + " row count";
            }
            for (const auto& spec : descriptor.params)
                if (gen.parameterControlKindForTest (spec.key).empty())
                {
                    allKinds = false;
                    missingKind = id + "/" + spec.key;
                }
        }
        t.check (allKinds,
                 "W3 Generate: every descriptor parameter builds a control",
                 juce::String (missingKind));

        // Cantor: voice/material/dynamics controls and pitch note-name units.
        gen.selectGenerator ("cantor-set", true);
        t.check (gen.parameterControlKindForTest ("voice") == "number"
                     && gen.parameterControlKindForTest ("material") == "number"
                     && gen.parameterControlKindForTest ("dynamics") == "number"
                     && gen.getParameterUnitForTest ("lowHz") == "Hz"
                     && gen.getParameterUnitForTest ("highHz") == "Hz",
                 "W3 Generate: Cantor exposes voice/material/dynamics controls",
                 gen.getParameterUnitForTest ("lowHz"));
        const auto cantorHash0 = gen.previewHashForTest();
        gen.setParameterNumber ("voice", 7.0, false);
        gen.setParameterNumber ("material", 42.0, false);
        gen.setParameterNumber ("dynamics", 0.25, true);
        const auto* cantorEvents = gen.previewEvents();
        bool cantorApplied = cantorEvents != nullptr && ! cantorEvents->empty();
        if (cantorApplied)
            for (const auto& event : *cantorEvents)
                if (static_cast<int> (event.voiceId) != 7
                    || static_cast<int> (event.materialId) != 42
                    || std::abs (event.dynamics - 0.25) > 1e-6)
                {
                    cantorApplied = false;
                    break;
                }
        t.check (cantorApplied && gen.previewHashForTest() != cantorHash0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: Cantor controls apply to the preview without editing the document",
                 gen.statusTextForTest());

        // Chaos: mode and vertices are choices; voices mode distributes and
        // refuses voice + vertices - 1 above 128.
        gen.selectGenerator ("chaos-game", true);
        t.check (gen.parameterControlKindForTest ("mode") == "choice"
                     && gen.parameterControlKindForTest ("vertices") == "choice"
                     && gen.getParameterChoiceTextForTest ("mode") == "Points"
                     && gen.getParameterChoiceTextForTest ("vertices") == "3",
                 "W3 Generate: chaos exposes mode and vertices as choices",
                 gen.getParameterChoiceTextForTest ("mode"));
        const auto chaosPointsHash = gen.previewHashForTest();
        gen.setParameterChoice ("mode", "voices", true);
        const auto* chaosEvents = gen.previewEvents();
        bool chaosRange = chaosEvents != nullptr && ! chaosEvents->empty();
        int voicesSeen = 0;
        bool seen[128] = {};
        if (chaosRange)
            for (const auto& event : *chaosEvents)
            {
                const int voice = static_cast<int> (event.voiceId);
                if (voice < 1 || voice > 3)
                {
                    chaosRange = false;
                    break;
                }
                if (! seen[voice - 1])
                {
                    seen[voice - 1] = true;
                    ++voicesSeen;
                }
            }
        t.check (chaosRange && voicesSeen >= 2
                     && gen.getParameterChoiceTextForTest ("mode") == "Voices"
                     && gen.previewHashForTest() != chaosPointsHash
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: chaos voices mode distributes events over the vertex voices",
                 gen.statusTextForTest());
        const auto voicesHash = gen.previewHashForTest();
        gen.setParameterNumber ("voice", 127.0, true);
        t.check (gen.statusTextForTest().startsWith ("Preview failed")
                     && gen.previewHashForTest() == voicesHash
                     && gen.hasPreview()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: chaos voices mode refuses a range above voice 128",
                 gen.statusTextForTest());
        gen.setParameterNumber ("voice", 1.0, true);
        t.check (! gen.statusTextForTest().startsWith ("Preview failed")
                     && gen.previewHashForTest() == voicesHash,
                 "W3 Generate: restoring the chaos voice restores the preview",
                 gen.statusTextForTest());

        // L-system: rules/graft lists, iteration-colour toggle and materials.
        gen.selectGenerator ("l-system", true);
        t.check (gen.parameterControlKindForTest ("rules") == "list"
                     && gen.parameterControlKindForTest ("graftA") == "list"
                     && gen.parameterControlKindForTest ("iterationColour") == "boolean"
                     && gen.getParameterListForTest ("rules").size() == 1
                     && gen.getParameterListForTest ("rules")[0] == "F=F[+F]F[-F]F"
                     && gen.getParameterListForTest ("graftA").isEmpty(),
                 "W3 Generate: L-system exposes rules/grafts as lists and iteration colour as a toggle",
                 gen.getParameterListForTest ("rules").joinIntoString ("|"));
        t.check (gen.getParameterUnitForTest ("lowPitch") == "q.t. (C3)"
                     && gen.getParameterUnitForTest ("highPitch") == "q.t. (F#4)",
                 "W3 Generate: pitch controls show quarter-tone note-name units",
                 gen.getParameterUnitForTest ("lowPitch"));
        gen.setParameterNumber ("lowPitch", 72.0, false);
        t.check (gen.getParameterUnitForTest ("lowPitch") == "q.t. (C4)",
                 "W3 Generate: a pitch control updates its note-name unit on change",
                 gen.getParameterUnitForTest ("lowPitch"));
        gen.setParameterText ("axiom", "FX", false);
        gen.setParameterList ("rules", juce::StringArray {"X=FX"}, false);
        gen.setParameterNumber ("iterations", 3.0, false);
        gen.setParameterBoolean ("iterationColour", true, true);
        const auto* lEvents = gen.previewEvents();
        bool colours[4] = {false, false, false, false};
        bool lOk = lEvents != nullptr && lEvents->size() == 4;
        if (lOk)
            for (const auto& event : *lEvents)
            {
                const int material = static_cast<int> (event.materialId);
                if (material < 0 || material > 3)
                {
                    lOk = false;
                    break;
                }
                colours[material] = true;
            }
        t.check (lOk && colours[0] && colours[1] && colours[2] && colours[3]
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: L-system iteration colour paints generations 0..3 in the preview",
                 gen.statusTextForTest());
        gen.setParameterNumber ("material", 254.0, true);
        bool wrapSeen[4] = {false, false, false, false};
        const auto* wrappedEvents = gen.previewEvents();
        bool wrapOk = wrappedEvents != nullptr && wrappedEvents->size() == 4;
        if (wrapOk)
            for (const auto& event : *wrappedEvents)
            {
                const int material = static_cast<int> (event.materialId);
                if (material == 254) wrapSeen[0] = true;
                else if (material == 255) wrapSeen[1] = true;
                else if (material == 0) wrapSeen[2] = true;
                else if (material == 1) wrapSeen[3] = true;
                else wrapOk = false;
            }
        t.check (wrapOk && wrapSeen[0] && wrapSeen[1] && wrapSeen[2] && wrapSeen[3]
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: L-system iteration colour wraps materials at 256",
                 gen.statusTextForTest());

        // Bezier: 2x2 matrix entries with six presets and manual sync.
        gen.selectGenerator ("bezier-contour", true);
        t.check (gen.getMatrixPresetCountForTest() == 6
                     && gen.getMatrixPresetTextForTest() == "Identity"
                     && gen.parameterControlKindForTest ("m00") == "number"
                     && gen.parameterControlKindForTest ("m01") == "number"
                     && gen.parameterControlKindForTest ("m10") == "number"
                     && gen.parameterControlKindForTest ("m11") == "number",
                 "W3 Generate: Bezier exposes a 2x2 matrix grid with six presets",
                 gen.getMatrixPresetTextForTest());
        const auto bezierHash0 = gen.previewHashForTest();
        t.check (gen.applyMatrixPresetForTest ("Shrink 0.5")
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m00"), 0.5)
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m11"), 0.5)
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m01"), 0.0)
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m10"), 0.0)
                     && gen.getMatrixPresetTextForTest() == "Shrink 0.5"
                     && gen.previewHashForTest() != bezierHash0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: applying the Bezier shrink preset changes the preview without editing the document",
                 gen.statusTextForTest());
        t.check (gen.applyMatrixPresetForTest ("Identity")
                     && gen.getMatrixPresetTextForTest() == "Identity"
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m00"), 1.0)
                     && upic::exactlyEqual (gen.getParameterNumberForTest ("m11"), 1.0)
                     && gen.previewHashForTest() == bezierHash0,
                 "W3 Generate: applying the Bezier identity preset restores the preview",
                 gen.statusTextForTest());
        gen.setParameterNumber ("m00", 0.5, false);
        gen.setParameterNumber ("m11", 0.5, true);
        t.check (gen.getMatrixPresetTextForTest() == "Shrink 0.5"
                     && gen.previewHashForTest() != bezierHash0,
                 "W3 Generate: manual matrix edits sync the Bezier preset selection",
                 gen.getMatrixPresetTextForTest());
        gen.setParameterNumber ("m00", 2.0, true);
        t.check (gen.getMatrixPresetTextForTest().isEmpty()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Generate: a manual matrix outside the presets clears the preset selection",
                 gen.getMatrixPresetTextForTest());
    }

    // --- Modulate: debounced preview, last valid keeps, Apply, undo, V8 -----
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& mod = lab->modulationPanelForTest();

        mod.setAmountForTest (4.0, false);
        t.check (mod.isPreviewPendingForTest()
                     && mod.statusTextForTest().contains ("Preview updating")
                     && ! mod.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: a parameter change schedules a debounced preview without editing the document",
                 mod.statusTextForTest());

        mod.flushPreviewForTest();
        const auto* firstPreview = mod.previewEvents();
        t.check (mod.hasPreview() && firstPreview != nullptr
                     && firstPreview->size() == baseEvents.size()
                     && mod.previewAffectedCount() == baseEvents.size()
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) firstPreview->size()
                     && firstPreview->front().pitch.has_value()
                     && firstPreview->front().pitch->value
                            == baseEvents.front().pitch->value + 4
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: flushing builds the preview overlay and leaves the document revision untouched",
                 mod.statusTextForTest());

        mod.setVoicesForTest ({"2"}, true);
        t.check (mod.hasPreview() && mod.previewAffectedCount() == 4,
                 "W3 Modulate: a selection change rebuilds the preview and reports the affected count",
                 mod.statusTextForTest());

        mod.setAmountForTest (2.0, true);
        {
            bool voice2MovedByTwo = true;
            bool voice1Untouched = true;
            const auto& preview = *mod.previewEvents();
            for (size_t i = 0; i < baseEvents.size() && i < preview.size(); ++i)
            {
                if (baseEvents[i].voiceId == 2)
                {
                    if (! preview[i].pitch.has_value()
                        || preview[i].pitch->value
                               != baseEvents[i].pitch->value + 2)
                        voice2MovedByTwo = false;
                }
                else if (baseEvents[i].pitch.has_value()
                         && (! preview[i].pitch.has_value()
                             || preview[i].pitch->value
                                    != baseEvents[i].pitch->value))
                    voice1Untouched = false;
            }
            t.check (voice2MovedByTwo && voice1Untouched,
                     "W3 Modulate: the preview follows the selected voices and the new amount",
                     mod.statusTextForTest());
        }

        const auto validPreview = *mod.previewEvents();
        mod.setBeatRangeForTest (4.0, 2.0, true);
        t.check (mod.hasPreview() && mod.previewEvents() != nullptr
                     && mod.statusTextForTest().startsWith ("Preview refused")
                     && sameEvents (*mod.previewEvents(), validPreview)
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) validPreview.size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: an invalid beat range shows an inline refusal and keeps the last valid preview",
                 mod.statusTextForTest());

        mod.clearBeatRangeForTest (true);
        t.check (mod.hasPreview()
                     && ! mod.statusTextForTest().startsWith ("Preview refused"),
                 "W3 Modulate: fixing the selection restores the preview",
                 mod.statusTextForTest());

        mod.setAmountForTest (6.0, false);
        t.check (mod.isPreviewPendingForTest()
                     && mod.statusTextForTest().contains ("Preview updating"),
                 "W3 Modulate: another change shows the updating status again",
                 mod.statusTextForTest());
        mod.cancelPreviewForTest();
        t.check (! mod.isPreviewPendingForTest() && ! mod.hasPreview()
                     && mod.statusTextForTest().contains ("cancelled")
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Modulate: Cancel drops a pending preview and clears the overlay",
                 mod.statusTextForTest());

        mod.setAmountForTest (2.0, true);
        mod.applyForTest();
        const auto appliedRevision = doc.revision();
        t.check (appliedRevision == revision0 + 1
                     && doc.undoCount() == undo0 + 1
                     && doc.composition().modulations.size() == 1
                     && ! mod.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.composition().modulations[0].voices
                            == std::vector<guerrero::VoiceId>{2}
                     && doc.composition().modulations[0].changedEvents == 4,
                 "W3 Modulate: Apply commits the preview as one shared-history step",
                 lab->statusTextForTest());

        {
            const auto saved = guerrero::saveComposition (doc.composition());
            const auto loaded =
                saved.success ? guerrero::loadComposition (saved.text)
                              : guerrero::CompositionLoadResult{};
            const auto& record = doc.composition().modulations[0];
            t.check (saved.success && loaded.success
                         && loaded.composition.modulations.size() == 1
                         && loaded.composition.modulations[0].operation
                                == record.operation
                         && loaded.composition.modulations[0].changedEvents
                                == record.changedEvents
                         && loaded.composition.modulations[0].amount
                                == record.amount
                         && loaded.composition.modulations[0].voices
                                == record.voices
                         && loaded.composition.modulations[0].outputHash
                                == record.outputHash,
                     "W3 Modulate: the modulation record round-trips through the V8 composition codec",
                     saved.error + loaded.error);
        }

        mod.pressUndoForTest();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && doc.composition().modulations.empty()
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: panel Undo uses the shared document history",
                 lab->statusTextForTest());
        lab->redoDocument();
        t.check (doc.revision() == appliedRevision
                     && doc.composition().modulations.size() == 1,
                 "W3 Modulate: redo restores the applied modulation",
                 lab->statusTextForTest());
    }

    // --- Modulate: material palette, seeded random and spline resample ------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& mod = lab->modulationPanelForTest();

        t.check (mod.setSwatchForTest (3, false)
                     && upic::exactlyEqual (mod.materialForTest(), 3.0),
                 "W3 Modulate: a palette swatch selects the target material");

        mod.setOperationForTest (9);
        mod.setPaletteForTest ({"0", "3", "5"}, true);
        mod.setAmountForTest (1.0, true);
        t.check (mod.hasPreview() && mod.previewAffectedCount() == 8
                     && mod.statusTextForTest().contains ("cycle-material")
                     && mod.previewEvents() != nullptr
                     && mod.previewEvents()->front().materialId == 3
                     && doc.revision() == revision0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: a palette cycle previews without editing the document",
                 mod.statusTextForTest());
        const auto palettePreview = *mod.previewEvents();
        mod.setPaletteForTest ({"0", "3"}, true);
        mod.setAmountForTest (2.0, true);
        t.check (mod.hasPreview()
                     && mod.previewEvents() != nullptr
                     && mod.previewEvents()->front().materialId == 0
                     && ! sameEvents (*mod.previewEvents(), palettePreview),
                 "W3 Modulate: changing the palette or steps rebuilds the preview",
                 mod.statusTextForTest());
        mod.setPaletteForTest ({"0", "3", "5"}, true);
        mod.setAmountForTest (1.0, true);
        mod.applyForTest();
        t.check (doc.revision() == revision0 + 1
                     && doc.composition().modulations.size() == 1
                     && doc.composition().modulations[0].operation
                            == "cycle-material"
                     && doc.composition().modulations[0].palette
                            == std::vector<guerrero::MaterialId>{0, 3, 5}
                     && doc.composition().events.front().materialId == 3,
                 "W3 Modulate: palette cycle Apply persists the palette and rewrites events",
                 lab->statusTextForTest());
        {
            const auto saved = guerrero::saveComposition (doc.composition());
            const auto loaded =
                saved.success ? guerrero::loadComposition (saved.text)
                              : guerrero::CompositionLoadResult{};
            t.check (saved.success && loaded.success
                         && loaded.composition.modulations.size() == 1
                         && loaded.composition.modulations[0].palette
                                == std::vector<guerrero::MaterialId>{0, 3, 5},
                     "W3 Modulate: the palette record round-trips through V8",
                     saved.error + loaded.error);
        }
    }
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& mod = lab->modulationPanelForTest();

        mod.setOperationForTest (10);
        mod.setAmountForTest (4.0, true);
        mod.setWeightForTest (0.5, true);
        mod.setSeedForTest (12345.0, true);
        t.check (mod.hasPreview() && mod.previewAffectedCount() > 0
                     && mod.statusTextForTest().contains ("random-weighted-pitch")
                     && doc.revision() == revision0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: seeded weighted random pitch previews without editing the document",
                 mod.statusTextForTest());
        std::vector<int> seededPitches;
        if (mod.previewEvents() != nullptr)
            for (const auto& event : *mod.previewEvents())
                seededPitches.push_back (event.pitch.has_value()
                                             ? event.pitch->value : -1);
        mod.setSeedForTest (999.0, true);
        std::vector<int> otherPitches;
        if (mod.previewEvents() != nullptr)
            for (const auto& event : *mod.previewEvents())
                otherPitches.push_back (event.pitch.has_value()
                                            ? event.pitch->value : -1);
        t.check (! otherPitches.empty() && otherPitches != seededPitches,
                 "W3 Modulate: changing the seed rebuilds the random preview");
        mod.setSeedForTest (12345.0, true);
        std::vector<int> restoredPitches;
        if (mod.previewEvents() != nullptr)
            for (const auto& event : *mod.previewEvents())
                restoredPitches.push_back (event.pitch.has_value()
                                               ? event.pitch->value : -1);
        t.check (restoredPitches == seededPitches,
                 "W3 Modulate: the same seed reproduces the random preview");
        mod.setWeightForTest (2.0, true);
        mod.setWeightForTest (0.5, true);
        mod.applyForTest();
        t.check (doc.revision() == revision0 + 1
                     && doc.composition().modulations.size() == 1
                     && doc.composition().modulations[0].operation
                            == "random-weighted-pitch"
                     && doc.composition().modulations[0].seed == 12345
                     && upic::exactlyEqual (doc.composition().modulations[0].scale, 0.5)
                     && doc.composition().modulations[0].amount == 4,
                 "W3 Modulate: random pitch Apply persists the seed and weight",
                 lab->statusTextForTest());
        {
            const auto saved = guerrero::saveComposition (doc.composition());
            const auto loaded =
                saved.success ? guerrero::loadComposition (saved.text)
                              : guerrero::CompositionLoadResult{};
            t.check (saved.success && loaded.success
                         && loaded.composition.modulations.size() == 1
                         && loaded.composition.modulations[0].seed == 12345
                         && upic::exactlyEqual (loaded.composition.modulations[0].scale, 0.5),
                     "W3 Modulate: the random pitch record round-trips through V8",
                     saved.error + loaded.error);
        }
    }
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& mod = lab->modulationPanelForTest();

        mod.setOperationForTest (11);
        t.check (mod.hasPreview() && mod.previewAffectedCount() == 8
                     && mod.previewEvents() != nullptr
                     && mod.previewEvents()->size() == 16
                     && mod.statusTextForTest().contains ("spline-resample")
                     && doc.revision() == revision0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: spline resample previews without editing the document",
                 mod.statusTextForTest());
        mod.setResampleStepsForTest (8, true);
        t.check (mod.hasPreview() && mod.previewEvents() != nullptr
                     && mod.previewEvents()->size() == 8,
                 "W3 Modulate: changing the resample steps rebuilds the preview",
                 mod.statusTextForTest());
        const auto naturalPreview = *mod.previewEvents();
        mod.setSplineKindForTest (1, true);
        mod.setTensionForTest (0.2, true);
        t.check (mod.hasPreview() && mod.previewEvents() != nullptr
                     && mod.previewEvents()->size() == 8
                     && ! sameEvents (*mod.previewEvents(), naturalPreview)
                     && doc.revision() == revision0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Modulate: spline kind and tension rebuild the preview",
                 mod.statusTextForTest());
        mod.applyForTest();
        t.check (doc.revision() == revision0 + 1
                     && doc.composition().modulations.size() == 1
                     && doc.composition().modulations[0].operation
                            == "spline-resample"
                     && doc.composition().modulations[0].resampleSteps == 8
                     && doc.composition().modulations[0].splineKind
                            == "catmull-rom"
                     && upic::exactlyEqual (doc.composition().modulations[0].tension, 0.2)
                     && doc.composition().events.size() == 8,
                 "W3 Modulate: spline resample Apply persists steps, kind and tension",
                 lab->statusTextForTest());
        {
            const auto saved = guerrero::saveComposition (doc.composition());
            const auto loaded =
                saved.success ? guerrero::loadComposition (saved.text)
                              : guerrero::CompositionLoadResult{};
            t.check (saved.success && loaded.success
                         && loaded.composition.modulations.size() == 1
                         && loaded.composition.modulations[0].resampleSteps == 8
                         && loaded.composition.modulations[0].splineKind
                                == "catmull-rom"
                         && upic::exactlyEqual (loaded.composition.modulations[0].tension, 0.2),
                     "W3 Modulate: the spline resample record round-trips through V8",
                     saved.error + loaded.error);
        }
    }

    // --- Reduce: debounced preview, last valid keeps, Apply, undo, V8 -------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& red = lab->reductionPanelForTest();

        red.setNumberForTest ("targetVoices", 1.0, false);
        t.check (red.isPreviewPendingForTest()
                     && red.statusTextForTest().contains ("Preview updating")
                     && ! red.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Reduce: a parameter change schedules a debounced preview without editing the document",
                 red.statusTextForTest());

        red.flushPreviewForTest();
        t.check (red.hasPreview() && red.previewEvents() != nullptr
                     && ! red.previewEvents()->empty()
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) red.previewEvents()->size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Reduce: flushing builds the preview overlay and leaves the document revision untouched",
                 red.statusTextForTest());

        const auto validPreview = *red.previewEvents();
        red.setNumberForTest ("fromBeat", 2.0, true);
        t.check (red.hasPreview() && red.previewEvents() != nullptr
                     && red.statusTextForTest().startsWith ("Preview refused")
                     && sameEvents (*red.previewEvents(), validPreview)
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) validPreview.size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Reduce: a selection validation failure keeps the last valid preview",
                 red.statusTextForTest());

        red.clearBeatRangeForTest (true);
        t.check (red.hasPreview() && red.previewEvents() != nullptr
                     && ! red.statusTextForTest().startsWith ("Preview refused"),
                 "W3 Reduce: clearing the invalid range restores the preview",
                 red.statusTextForTest());

        red.setNumberForTest ("targetVoices", 2.0, false);
        t.check (red.isPreviewPendingForTest()
                     && red.statusTextForTest().contains ("Preview updating"),
                 "W3 Reduce: another change shows the updating status again",
                 red.statusTextForTest());
        red.cancelPreviewForTest();
        t.check (! red.isPreviewPendingForTest() && ! red.hasPreview()
                     && red.statusTextForTest().contains ("cancelled")
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Reduce: Cancel drops the pending preview and clears the overlay",
                 red.statusTextForTest());

        red.setOperationForTest (2, true);
        t.check (red.statusTextForTest().startsWith ("Preview refused")
                     && red.statusTextForTest().contains ("source region")
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 Reduce: TimeCompression without a source region is refused inline",
                 red.statusTextForTest());

        red.setNumberForTest ("fromBeat", 0.0, false);
        t.check (red.isPreviewPendingForTest()
                     && red.statusTextForTest().contains ("Preview updating"),
                 "W3 Reduce: changing the source range schedules a preview",
                 red.statusTextForTest());
        red.setNumberForTest ("toBeat", 4.0, true);
        t.check (red.hasPreview() && red.previewEvents() != nullptr,
                 "W3 Reduce: a complete source range previews the compression",
                 red.statusTextForTest());
        const auto compressedPreview =
            red.previewEvents() != nullptr ? *red.previewEvents()
                                           : std::vector<guerrero::MusicalEvent>{};
        red.setNumberForTest ("destinationDuration", 1.0, true);
        t.check (red.hasPreview() && red.previewEvents() != nullptr
                     && ! sameEvents (*red.previewEvents(), compressedPreview),
                 "W3 Reduce: changing a reduction parameter rebuilds the preview",
                 red.statusTextForTest());

        red.setVoicesForTest ({"1"}, true);
        red.applyForTest();
        const auto appliedRevision = doc.revision();
        t.check (appliedRevision == revision0 + 1
                     && doc.undoCount() == undo0 + 1
                     && doc.composition().reductions.size() == 1
                     && doc.composition().reductions[0].kind
                            == guerrero::ReductionKind::TimeCompression
                     && doc.composition().reductions[0].voices
                            == std::vector<guerrero::VoiceId>{1}
                     && doc.composition().reductions[0].destinationStart
                            == guerrero::RationalBeatTime (8, 1)
                     && doc.composition().reductions[0].destinationDuration
                            == guerrero::RationalBeatTime (1, 1)
                     && doc.composition().reductions[0].selectionStart
                            == guerrero::RationalBeatTime (0, 1)
                     && doc.composition().reductions[0].selectionEnd
                            == guerrero::RationalBeatTime (4, 1)
                     && ! red.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0,
                 "W3 Reduce: Apply commits the preview and its record as one shared-history step",
                 lab->statusTextForTest());

        {
            const auto saved = guerrero::saveComposition (doc.composition());
            const auto loaded =
                saved.success ? guerrero::loadComposition (saved.text)
                              : guerrero::CompositionLoadResult{};
            const auto& record = doc.composition().reductions[0];
            t.check (saved.success && loaded.success
                         && loaded.composition.reductions.size() == 1
                         && loaded.composition.reductions[0].kind
                                == record.kind
                         && loaded.composition.reductions[0].voices
                                == record.voices
                         && loaded.composition.reductions[0].destinationStart
                                == record.destinationStart
                         && loaded.composition.reductions[0].destinationDuration
                                == record.destinationDuration
                         && loaded.composition.reductions[0].selectionStart
                                == record.selectionStart
                         && loaded.composition.reductions[0].selectionEnd
                                == record.selectionEnd
                         && loaded.composition.reductions[0].outputHash
                                == record.outputHash,
                     "W3 Reduce: the reduction record round-trips through the V8 composition codec",
                     saved.error + loaded.error);
        }

        red.pressUndoForTest();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && doc.composition().reductions.empty()
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 Reduce: panel Undo uses the shared document history",
                 lab->statusTextForTest());
        lab->redoDocument();
        t.check (doc.revision() == appliedRevision
                     && doc.composition().reductions.size() == 1,
                 "W3 Reduce: redo restores the applied reduction",
                 lab->statusTextForTest());
    }

    // --- 3D station: debounced preview, refusals, Send, shared undo ---------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& station = lab->stationPanelForTest();

        station.setSelectionListsForTest ({"1"}, {});
        station.setSelectionRangeForTest (0.0, 2.0);
        const bool imported = station.importSelectionForTest();
        t.check (imported && station.isPreviewPending()
                     && station.statusTextForTest().contains ("Preview updating")
                     && ! station.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 3D station: importing a selection schedules a preview without editing the document",
                 station.statusTextForTest());

        station.flushPreviewForTest();
        const auto* firstPreview = station.previewEvents();
        t.check (station.hasPreview() && firstPreview != nullptr
                     && station.previewEventCount() > 0
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) station.previewEventCount()
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 3D station: flushing projects the preview overlay and leaves the document untouched",
                 station.statusTextForTest());

        station.setToggleForTest ("compress", false, false);
        t.check (station.isPreviewPending()
                     && station.statusTextForTest().contains ("Preview updating"),
                 "W3 3D station: a projection toggle schedules a preview",
                 station.statusTextForTest());
        station.flushPreviewForTest();
        t.check (station.hasPreview() && station.previewEventCount() > 0
                     && ! station.statusTextForTest().startsWith ("Preview refused"),
                 "W3 3D station: the projection toggle refreshes the preview",
                 station.statusTextForTest());

        const auto beforeMove = *station.previewEvents();
        station.setNumberForTest ("moveX", 2.0, false);
        t.check (station.isPreviewPending()
                     && station.statusTextForTest().contains ("Preview updating")
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 3D station: a transform change schedules a debounced preview",
                 station.statusTextForTest());
        station.flushPreviewForTest();
        t.check (station.hasPreview() && station.previewEvents() != nullptr
                     && ! sameEvents (*station.previewEvents(), beforeMove)
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) station.previewEventCount()
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 3D station: the transform rebuilds the preview without editing the document",
                 station.statusTextForTest());

        const auto validPreview = *station.previewEvents();
        station.setNumberForTest ("beatMax", 0.0, true);
        t.check (station.hasPreview() && station.previewEvents() != nullptr
                     && station.statusTextForTest().startsWith ("Preview refused")
                     && station.statusTextForTest().contains ("beat region")
                     && sameEvents (*station.previewEvents(), validPreview)
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) validPreview.size()
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 3D station: a failed projection keeps the last valid preview and reports inline",
                 station.statusTextForTest());

        station.sendToDocumentForTest();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents)
                     && station.hasPreview()
                     && station.statusTextForTest().contains ("Preview refused"),
                 "W3 3D station: Send refuses while the current projection is invalid",
                 station.statusTextForTest());

        station.setNumberForTest ("beatMax", 16.0, true);
        t.check (station.hasPreview()
                     && ! station.statusTextForTest().startsWith ("Preview refused"),
                 "W3 3D station: fixing the projection restores the preview",
                 station.statusTextForTest());

        station.setNumberForTest ("scale", 1.5, false);
        t.check (station.isPreviewPending()
                     && station.statusTextForTest().contains ("Preview updating"),
                 "W3 3D station: another change shows the updating status again",
                 station.statusTextForTest());
        station.cancelPreviewForTest();
        t.check (! station.isPreviewPending() && ! station.hasPreview()
                     && station.statusTextForTest().contains ("cancelled")
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W3 3D station: Cancel drops the pending preview and clears the overlay",
                 station.statusTextForTest());

        station.setNumberForTest ("scale", 1.2, true);
        t.check (station.hasPreview() && station.previewEventCount() > 0,
                 "W3 3D station: changing the scale previews again",
                 station.statusTextForTest());
        const int stationEvents = (int) station.previewEventCount();
        station.sendToDocumentForTest();
        t.check (doc.revision() == revision0 + 1
                     && doc.undoCount() == undo0 + 1
                     && doc.composition().events.size()
                            == baseEvents.size() + (size_t) stationEvents
                     && ! station.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0
                     && lab->statusTextForTest().contains ("Station import"),
                 "W3 3D station: Send commits the preview as one shared-history step",
                 lab->statusTextForTest());
        station.pressUndoForTest();
        t.check (doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 3D station: panel Undo uses the shared document history",
                 lab->statusTextForTest());
        lab->redoDocument();
        t.check (doc.composition().events.size()
                     == baseEvents.size() + (size_t) stationEvents,
                 "W3 3D station: redo restores the sent events",
                 lab->statusTextForTest());
    }

    // --- 3D station W4: filters, viewport controls and allocation warning ----
    {
        upic::GuerreroDocument doc;
        guerrero::Composition seed;
        seed.name = "w4 station";
        seed.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
        auto addEvent = [&seed] (guerrero::EventId id, guerrero::VoiceId voice,
                                 std::int64_t startN, std::int64_t startD,
                                 std::int64_t durN, std::int64_t durD,
                                 int pitch, guerrero::MaterialId material,
                                 double dynamics)
        {
            guerrero::MusicalEvent event;
            event.id = id;
            event.voiceId = voice;
            event.materialId = material;
            event.startTime = guerrero::RationalBeatTime (startN, startD);
            event.duration = guerrero::RationalBeatTime (durN, durD);
            event.pitch = guerrero::QuarterTonePitch{pitch};
            event.dynamics = dynamics;
            seed.events.push_back (event);
        };
        addEvent (1, 1, 0, 1, 1, 1, 60, 10, 0.4);
        addEvent (2, 1, 1, 2, 1, 1, 64, 10, 0.7);
        addEvent (3, 2, 0, 1, 2, 1, 72, 20, 0.9);
        addEvent (4, 2, 2, 1, 1, 1, 76, 20, 0.2);
        doc.setComposition (seed);
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& station = lab->stationPanelForTest();
        station.setSize (520, 1400);
        station.setSelectionListsForTest ({}, {});
        station.clearSelectionRangeForTest();
        station.setToggleForTest ("compress", false, false);
        const bool imported = station.importSelectionForTest();
        station.flushPreviewForTest();
        t.check (imported && station.basePointCountForTest() == 4
                     && station.displayedPointCountForTest() == 4
                     && station.directTextEditorCountForTest() == 0
                     && station.hasPreview() && station.previewEventCount() == 4
                     && station.polyphonyReportForTest().needsAllocationWarning
                     && station.polyphonyReportForTest().peakVoicePolyphony == 2
                     && station.polyphonyReportForTest().overlappingVoiceCount == 1
                     && station.polyphonyReportForTest().voicesUsed == 2
                     && station.statusTextForTest().contains ("allocation warning")
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W4 3D station: import reports overlapping voice allocation and has no raw parser field",
                 station.statusTextForTest());

        station.setFilterListsForTest ({"1"}, {}, true);
        t.check (station.displayedPointCountForTest() == 2
                     && station.basePointCountForTest() == 4
                     && station.hasPreview() && station.previewEventCount() == 2
                     && ! station.statusTextForTest().startsWith ("Preview refused")
                     && doc.revision() == revision0 && doc.undoCount() == undo0
                     && sameEvents (doc.composition().events, baseEvents),
                 "W4 3D station: a voice filter narrows the displayed model and preview",
                 station.statusTextForTest());

        const auto filteredPreview = *station.previewEvents();
        station.setFilterListsForTest ({"1"}, {"20"}, true);
        t.check (station.displayedPointCountForTest() == 2
                     && station.statusTextForTest().startsWith ("Preview refused")
                     && station.statusTextForTest().contains ("no station points match")
                     && station.hasPreview()
                     && sameEvents (*station.previewEvents(), filteredPreview)
                     && station.previewEventCount() == 2
                     && doc.revision() == revision0 && doc.undoCount() == undo0,
                 "W4 3D station: an empty combined filter is refused and keeps the last valid preview",
                 station.statusTextForTest());

        station.setFilterListsForTest ({"1"}, {"10"}, true);
        t.check (station.displayedPointCountForTest() == 2
                     && ! station.statusTextForTest().startsWith ("Preview refused")
                     && station.hasPreview() && station.previewEventCount() == 2,
                 "W4 3D station: correcting the material filter restores the preview",
                 station.statusTextForTest());

        station.setFilterListsForTest ({}, {}, true);
        station.setOptionalNumberForTest ("colour", 20.0, true);
        t.check (station.displayedPointCountForTest() == 2
                     && upic::exactlyEqual (station.getNumberForTest ("colour"), 20.0)
                     && ! station.statusTextForTest().startsWith ("Preview refused")
                     && station.hasPreview() && station.previewEventCount() == 2,
                 "W4 3D station: the colour filter keeps only matching material ids",
                 station.statusTextForTest());

        station.setOptionalNumberForTest ("colour", std::nullopt, true);
        station.setOptionalNumberForTest ("zoneMaxX", 0.25, true);
        t.check (station.displayedPointCountForTest() == 2
                     && upic::exactlyEqual (station.getNumberForTest ("zoneMaxX"), 0.25)
                     && ! station.statusTextForTest().startsWith ("Preview refused"),
                 "W4 3D station: the zone maximum filters points inclusively",
                 station.statusTextForTest());

        station.setOptionalNumberForTest ("zoneMaxY", 70.0, true);
        t.check (station.displayedPointCountForTest() == 1
                     && ! station.statusTextForTest().startsWith ("Preview refused"),
                 "W4 3D station: combined X/Y zone bounds select a single point",
                 station.statusTextForTest());

        station.setOptionalNumberForTest ("zoneMinZ", 0.5, true);
        t.check (station.displayedPointCountForTest() == 1
                     && station.statusTextForTest().startsWith ("Preview refused")
                     && station.hasPreview(),
                 "W4 3D station: a zone with no matching points is refused",
                 station.statusTextForTest());

        station.setOptionalNumberForTest ("zoneMinZ", std::nullopt, true);
        station.setOptionalNumberForTest ("zoneMinX", 3.0, true);
        t.check (station.displayedPointCountForTest() == 1
                     && station.statusTextForTest().startsWith ("Preview refused")
                     && station.statusTextForTest().contains ("zone is invalid"),
                 "W4 3D station: an inverted zone is refused inline",
                 station.statusTextForTest());

        station.setOptionalNumberForTest ("zoneMinX", std::nullopt, true);
        station.setOptionalNumberForTest ("zoneMaxX", std::nullopt, true);
        station.setOptionalNumberForTest ("zoneMaxY", std::nullopt, true);
        t.check (station.displayedPointCountForTest() == 4
                     && ! station.statusTextForTest().startsWith ("Preview refused")
                     && station.hasPreview() && station.previewEventCount() == 4
                     && station.polyphonyReportForTest().needsAllocationWarning
                     && ! station.setOptionalNumberForTest ("noSuchFilter", 1.0, true),
                 "W4 3D station: clearing the filters restores all points and the allocation report",
                 station.statusTextForTest());

        auto& view = station.viewForTest();
        t.check (view.getWidth() > 100 && view.getHeight() > 100
                     && view.axisViewForTest() == Station3DView::AxisView::XY
                     && view.colourModeForTest() == Station3DView::ColourMode::Voice
                     && view.tracerModeForTest() == Station3DView::TracerMode::None
                     && view.tracerPathCountForTest() == 0,
                 "W4 3D station: the viewport defaults to XY voice colour with no tracers");

        const guerrero::geometry::Point3 sample {0.0, 72.0, 0.2};
        const auto xyPoint = view.projectPointForTest (sample);
        const bool xzChosen = station.setViewChoiceForTest ("axis", "XZ");
        const auto xzPoint = view.projectPointForTest (sample);
        const bool yzChosen = station.setViewChoiceForTest ("axis", "YZ");
        const auto yzPoint = view.projectPointForTest (sample);
        t.check (xzChosen && yzChosen
                     && view.axisViewForTest() == Station3DView::AxisView::YZ
                     && std::abs (xyPoint.x - xzPoint.x) < 0.01f
                     && std::abs (xyPoint.y - xzPoint.y) > 1.0f
                     && std::abs (xzPoint.x - yzPoint.x) > 1.0f,
                 "W4 3D station: XY, XZ and YZ axis views project the model differently");

        const bool arbitraryChosen =
            station.setViewChoiceForTest ("axis", "Arbitrary");
        const bool yawSet = station.setViewAngleForTest ("yaw", 45.0);
        const bool pitchSet = station.setViewAngleForTest ("pitch", 30.0);
        const auto arbitraryPoint = view.projectPointForTest (sample);
        t.check (arbitraryChosen && yawSet && pitchSet
                     && view.axisViewForTest() == Station3DView::AxisView::Arbitrary
                     && upic::exactlyEqual (view.getViewYawDegrees(), 45.0)
                     && upic::exactlyEqual (view.getViewPitchDegrees(), 30.0)
                     && upic::exactlyEqual (station.getNumberForTest ("yaw"), 45.0)
                     && (std::abs (arbitraryPoint.x - xyPoint.x) > 1.0f
                         || std::abs (arbitraryPoint.y - xyPoint.y) > 1.0f)
                     && ! station.setViewChoiceForTest ("axis", "bad"),
                 "W4 3D station: arbitrary view angles change the projection and reject unknown choices");

        station.resetViewForTest();
        t.check (upic::exactlyEqual (view.getViewYawDegrees(), 0.0)
                     && upic::exactlyEqual (view.getViewPitchDegrees(), 0.0)
                     && upic::exactlyEqual (view.zoomForTest(), 1.0)
                     && upic::exactlyEqual (view.panForTest().x, 0.0f)
                     && upic::exactlyEqual (view.panForTest().y, 0.0f),
                 "W4 3D station: Reset view clears zoom, pan and angles");

        const bool materialChosen =
            station.setViewChoiceForTest ("colourMode", "Material");
        const bool dynamicsChosen =
            station.setViewChoiceForTest ("colourMode", "Dynamics");
        const bool voiceTracer = station.setViewChoiceForTest ("tracer", "Voice");
        const int voicePaths = view.tracerPathCountForTest();
        const bool materialTracer =
            station.setViewChoiceForTest ("tracer", "Material");
        const int materialPaths = view.tracerPathCountForTest();
        const bool noneTracer = station.setViewChoiceForTest ("tracer", "None");
        t.check (materialChosen && dynamicsChosen && voiceTracer && materialTracer
                     && noneTracer
                     && view.colourModeForTest()
                            == Station3DView::ColourMode::Dynamics
                     && view.tracerModeForTest() == Station3DView::TracerMode::None
                     && voicePaths == 2 && materialPaths == 2
                     && view.tracerPathCountForTest() == 0,
                 "W4 3D station: colour and tracer choices reach the viewport");
        station.setViewChoiceForTest ("colourMode", "Voice");
        station.setViewChoiceForTest ("axis", "XY");

        const auto revisionBeforeSend = doc.revision();
        const auto undoBeforeSend = doc.undoCount();
        station.sendToDocumentForTest();
        t.check (doc.revision() == revisionBeforeSend
                     && doc.undoCount() == undoBeforeSend
                     && sameEvents (doc.composition().events, baseEvents)
                     && station.isPolyphonyWarningArmedForTest()
                     && station.hasPreview() && station.previewEventCount() == 4
                     && station.statusTextForTest().contains ("Allocation warning")
                     && station.statusTextForTest().contains ("Send again to confirm"),
                 "W4 3D station: the first Send warns about overlapping voice allocation without editing the document",
                 station.statusTextForTest());

        station.sendToDocumentForTest();
        t.check (doc.revision() == revisionBeforeSend + 1
                     && doc.undoCount() == undoBeforeSend + 1
                     && doc.composition().events.size() == baseEvents.size() + 4
                     && ! station.isPolyphonyWarningArmedForTest()
                     && ! station.hasPreview()
                     && station.statusTextForTest().startsWith ("Sent 4 events"),
                 "W4 3D station: the second Send confirms and commits the allocation",
                 station.statusTextForTest());

        station.pressUndoForTest();
        t.check (doc.revision() == revisionBeforeSend
                     && sameEvents (doc.composition().events, baseEvents),
                 "W4 3D station: Undo reverts the confirmed allocation send",
                 lab->statusTextForTest());
        lab->redoDocument();
        t.check (doc.composition().events.size() == baseEvents.size() + 4,
                 "W4 3D station: Redo restores the confirmed allocation send",
                 lab->statusTextForTest());

        const auto revisionBeforeGestures = doc.revision();
        const auto eventsBeforeGestures = doc.composition().events;
        view.pointerDown (0, {100.0f, 100.0f});
        const bool onePointer = view.activePointerCountForTest() == 1;
        view.pointerMove (0, {140.0f, 110.0f});
        view.pointerUp (0, {140.0f, 110.0f});
        t.check (onePointer && view.activePointerCountForTest() == 0
                     && upic::exactlyEqual (station.getNumberForTest ("rotY"), 20.0)
                     && upic::exactlyEqual (station.getNumberForTest ("rotX"), 5.0)
                     && station.isPreviewPending()
                     && doc.revision() == revisionBeforeGestures
                     && sameEvents (doc.composition().events, eventsBeforeGestures),
                 "W4 3D station: a single-pointer drag rotates the model without editing the document",
                 station.statusTextForTest());
        station.flushPreviewForTest();

        view.pointerDown (1, {120.0f, 90.0f},
                          juce::ModifierKeys (juce::ModifierKeys::shiftModifier));
        view.pointerMove (1, {145.0f, 80.0f});
        const bool shiftPan = std::abs (view.panForTest().x - 25.0f) < 0.01f
                              && std::abs (view.panForTest().y + 10.0f) < 0.01f;
        view.pointerUp (1, {145.0f, 80.0f});
        t.check (shiftPan && view.activePointerCountForTest() == 0
                     && ! station.isPreviewPending()
                     && doc.revision() == revisionBeforeGestures,
                 "W4 3D station: Shift-drag pans the viewport without re-previewing or editing");

        view.resetView();
        view.pointerDown (0, {100.0f, 100.0f});
        view.pointerDown (1, {200.0f, 100.0f});
        const bool twoPointers = view.activePointerCountForTest() == 2;
        view.pointerMove (1, {300.0f, 100.0f});
        const double pinchZoom = view.zoomForTest();
        const auto pinchPan = view.panForTest();
        view.pointerUp (0, {100.0f, 100.0f});
        view.pointerUp (1, {300.0f, 100.0f});
        t.check (twoPointers && view.activePointerCountForTest() == 0
                     && std::abs (pinchZoom - 2.0) < 0.05
                     && std::abs (pinchPan.x) > 10.0f
                     && doc.revision() == revisionBeforeGestures,
                 "W4 3D station: a two-pointer pinch zooms and pans the viewport");
        station.resetViewForTest();
        t.check (upic::exactlyEqual (view.zoomForTest(), 1.0)
                     && upic::exactlyEqual (view.panForTest().x, 0.0f)
                     && upic::exactlyEqual (view.panForTest().y, 0.0f),
                 "W4 3D station: Reset view restores zoom and pan after gestures");
    }

    // --- 3D station W4: non-overlapping voices send once ---------------------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto revision0 = doc.revision();
        const auto undo0 = doc.undoCount();
        const auto baseSize = doc.composition().events.size();

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& station = lab->stationPanelForTest();
        station.setSelectionListsForTest ({}, {});
        station.clearSelectionRangeForTest();
        station.setToggleForTest ("compress", false, false);
        station.importSelectionForTest();
        station.flushPreviewForTest();
        const int count = (int) station.previewEventCount();
        const bool noWarning = station.hasPreview() && count == 8
                               && ! station.polyphonyReportForTest()
                                       .needsAllocationWarning;
        station.sendToDocumentForTest();
        t.check (noWarning && doc.revision() == revision0 + 1
                     && doc.undoCount() == undo0 + 1
                     && doc.composition().events.size() == baseSize + (size_t) count
                     && station.statusTextForTest().startsWith ("Sent"),
                 "W4 3D station: non-overlapping voices send in one step without an allocation warning",
                 station.statusTextForTest());
    }

    // --- Export loss diff W5: the table mirrors the engine loss lists -------
    {
        auto makeRichLossFixture = []
        {
            guerrero::Composition c;
            c.name = "w5 loss diff";
            c.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });

            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.startTime = guerrero::RationalBeatTime (0, 1);
            note.duration = guerrero::RationalBeatTime (1, 1);
            note.pitch = guerrero::QuarterTonePitch{91};
            note.dynamics = 0.8;
            note.articulation = 2;
            c.events = { note };

            guerrero::MusicalEvent layer = note;
            layer.id = 10;
            layer.voiceId = 2;
            layer.startTime = guerrero::RationalBeatTime (4, 1);
            layer.articulation = 0;
            c.secondLayer = { layer };
            c.phrases = {
                { 1, guerrero::PhraseKind::Architectural, "A", 0, 1 }
            };

            guerrero::Segmentation segment;
            segment.id = 1;
            segment.name = "mesh";
            segment.sourceStart = guerrero::RationalBeatTime (0, 1);
            segment.sourceDuration = guerrero::RationalBeatTime (1, 1);
            segment.destinationStart = guerrero::RationalBeatTime (0, 1);
            segment.destinationDuration = guerrero::RationalBeatTime (1, 1);
            segment.slotCount = 16;
            segment.relationship =
                guerrero::SegmentationRelationship::Proportional;
            segment.sourceVoices = { 1 };
            segment.pouredEventIds = { 10 };
            c.segmentations = { segment };

            guerrero::ReductionRecord reduction;
            reduction.id = 1;
            reduction.name = "condense";
            reduction.kind = guerrero::ReductionKind::VoiceCondensation;
            reduction.sourceEvents = 1;
            reduction.resultEvents = 1;
            reduction.targetVoices = 1;
            reduction.factor = 1.0;
            reduction.destinationStart = guerrero::RationalBeatTime (0, 1);
            reduction.destinationDuration = guerrero::RationalBeatTime (1, 1);
            reduction.voices = { 1 };
            c.reductions = { reduction };
            return c;
        };
        auto makeSimpleLossFixture = []
        {
            guerrero::Composition c;
            c.name = "w5 simple";
            c.tempoMap.push_back ({ guerrero::RationalBeatTime (0, 1), 120.0 });
            guerrero::MusicalEvent note;
            note.id = 1;
            note.voiceId = 1;
            note.startTime = guerrero::RationalBeatTime (0, 1);
            note.duration = guerrero::RationalBeatTime (1, 1);
            note.pitch = guerrero::QuarterTonePitch{60};
            note.dynamics = 0.5;
            c.events = { note };
            return c;
        };

        const auto rich = makeRichLossFixture();
        t.check (rich.validate(),
                 "W5 loss diff: the rich fixture validates",
                 rich.getValidationErrors().empty() ? juce::String()
                                                    : juce::String (rich.getValidationErrors().front()));

        const auto midi = guerrero::exportCompositionMidi (rich);
        guerrero::MidiExportOptions quarterOptions;
        quarterOptions.quarterTones = true;
        const auto midiQuarterTone =
            guerrero::exportCompositionMidi (rich, quarterOptions);
        const auto xml = guerrero::exportCompositionMusicXml (rich);
        const auto diff = compositionlab::buildExportLossDiff (rich);

        auto cellFor = [&diff] (guerrero::EventId id, bool secondLayer,
                                int column)
        {
            for (const auto& row : diff.rows)
                if (row.eventId == id && row.secondLayer == secondLayer)
                    return row.cells[(size_t) column];
            return juce::String();
        };
        auto itemsMatch = [&] (const std::vector<guerrero::ExportLossItem>& items,
                               int column)
        {
            for (const auto& item : items)
                if (! cellFor (item.eventId, item.secondLayer, column)
                           .contains (juce::String (item.detail)))
                    return false;
            return true;
        };
        bool handoffOk = ! diff.rows.empty();
        for (const auto& row : diff.rows)
            handoffOk = handoffOk
                && row.cells[(size_t) compositionlab::ExportLossColumn::Handoff]
                       == "lossless";

        t.check (diff.valid && diff.handoffLossless
                     && diff.midiLossItems == (int) midi.lossItems.size()
                     && diff.midiQuarterToneLossItems
                            == (int) midiQuarterTone.lossItems.size()
                     && diff.musicXmlLossItems == (int) xml.lossItems.size()
                     // Two rounded pitches plus four document losses. Quarter-tone
                     // MIDI preserves both pitches. MusicXML writes a second part.
                     && diff.midiLossItems == 6
                     && diff.midiQuarterToneLossItems == 4
                     && diff.musicXmlLossItems == 3
                     && xml.text.find ("<part-name>Voice 2 (Layer 2)</part-name>") != std::string::npos
                     && diff.rows.size() == 3
                     && itemsMatch (midi.lossItems,
                                    (int) compositionlab::ExportLossColumn::Midi)
                     && itemsMatch (midiQuarterTone.lossItems,
                                    (int) compositionlab::ExportLossColumn::MidiQuarterTone)
                     && itemsMatch (xml.lossItems,
                                    (int) compositionlab::ExportLossColumn::MusicXml)
                     && handoffOk,
                 "W5 loss diff: rows and cells match the engine's structured loss lists",
                 juce::String ((int) diff.rows.size()) + " rows, MIDI "
                     + juce::String (diff.midiLossItems) + ", q.t. "
                     + juce::String (diff.midiQuarterToneLossItems)
                     + ", MusicXML " + juce::String (diff.musicXmlLossItems));

        t.check (diff.summary.contains ("format 0")
                     && diff.summary.contains ("format 2")
                     && diff.summary.contains ("not offered")
                     && diff.summary.contains ("lossless"),
                 "W5 loss diff: the summary records MIDI format 0, format-2 not offered and the lossless handoff",
                 diff.summary);

        t.check (cellFor (1, false,
                          (int) compositionlab::ExportLossColumn::Midi) != "ok"
                     && cellFor (1, false,
                                 (int) compositionlab::ExportLossColumn::MidiQuarterTone)
                            == "ok"
                     && cellFor (1, false,
                                 (int) compositionlab::ExportLossColumn::MusicXml)
                            != "ok"
                     && cellFor (10, true, (int) compositionlab::ExportLossColumn::Midi)
                            .contains ("quarter-tone pitch 91")
                     && cellFor (10, true, (int) compositionlab::ExportLossColumn::MidiQuarterTone) == "ok"
                     && cellFor (10, true, (int) compositionlab::ExportLossColumn::MusicXml) == "ok"
                     && cellFor (0, false, (int) compositionlab::ExportLossColumn::Midi)
                            .contains ("MIDI does not retain layer assignments")
                     && cellFor (0, false,
                                 (int) compositionlab::ExportLossColumn::MusicXml)
                            != "ok",
                 "W5 loss diff: per-event, second-layer and document-level rows carry the right formats' losses");

        const auto simple = makeSimpleLossFixture();
        const auto simpleDiff = compositionlab::buildExportLossDiff (simple);
        t.check (simpleDiff.valid && simpleDiff.rows.empty()
                     && simpleDiff.handoffLossless
                     && simpleDiff.midiLossItems == 0
                     && simpleDiff.midiQuarterToneLossItems == 0
                     && simpleDiff.musicXmlLossItems == 0
                     && simpleDiff.summary.contains ("format 0")
                     && simpleDiff.summary.contains ("format 2"),
                 "W5 loss diff: a simple composition has no loss rows");

        guerrero::Composition invalid = simple;
        invalid.events[0].dynamics = 1.5;
        const auto invalidDiff = compositionlab::buildExportLossDiff (invalid);
        t.check (! invalidDiff.valid && invalidDiff.error.isNotEmpty()
                     && invalidDiff.rows.empty()
                     && invalidDiff.summary.contains ("unavailable"),
                 "W5 loss diff: an invalid composition is refused with an error",
                 invalidDiff.error);

        // The ExportPanel owns the painted table and its viewport.
        upic::GuerreroDocument doc;
        doc.setComposition (rich);
        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 900);
        lab->setDocument (&doc);
        auto& panel = lab->exportPanelForTest();
        const auto& panelDiff = panel.lossDiffForTest();
        const bool headersOk =
            panel.lossTableHeaderForTest (0) == "Event"
            && panel.lossTableHeaderForTest (1) == "MIDI"
            && panel.lossTableHeaderForTest (2) == "MIDI q.t."
            && panel.lossTableHeaderForTest (3) == "MusicXML"
            && panel.lossTableHeaderForTest (4) == "Handoff"
            && panel.lossTableHeaderForTest (5).isEmpty();
        const int tableRows = panel.lossTableRowCountForTest();
        bool cellsOk = tableRows == (int) panelDiff.rows.size()
                       && tableRows == 3;
        for (int r = 0; cellsOk && r < tableRows; ++r)
        {
            const auto& row = panelDiff.rows[(size_t) r];
            cellsOk = cellsOk
                && panel.lossTableCellForTest (r, 0) == row.cells[0]
                && panel.lossTableCellForTest (r, 1) == row.cells[1]
                && panel.lossTableCellForTest (r, 2) == row.cells[2]
                && panel.lossTableCellForTest (r, 3) == row.cells[3]
                && panel.lossTableCellForTest (r, 4) == "lossless";
        }
        t.check (headersOk && cellsOk && panel.lossTableViewportShownForTest()
                     && panelDiff.valid && panelDiff.midiLossItems == diff.midiLossItems
                     && panelDiff.midiQuarterToneLossItems == diff.midiQuarterToneLossItems
                     && panelDiff.musicXmlLossItems == diff.musicXmlLossItems,
                 "W5 loss table: ExportPanel shows the five-column diff in its viewport",
                 juce::String (tableRows) + " rows; header "
                     + panel.lossTableHeaderForTest (2));

        auto host = std::make_unique<MainComponent> (true);
        host->setSize (1280, 900);
        auto projectedScore = simple;
        projectedScore.events.front().articulation = 2;
        projectedScore.events.front().flags = 4;
        projectedScore.events.front().chord = {{68}};
        auto lateNote = simple.events.front();
        lateNote.id = 2;
        lateNote.startTime = { (std::int64_t) std::ceil (2.0 * HostTestAccess::page (*host).durationSec) + 1, 1 };
        projectedScore.secondLayer.push_back (lateNote);
        HostTestAccess::setGuerreroComposition (*host, projectedScore);
        host->showLabWorkspace();
        auto& hostPanel = HostTestAccess::labWorkspace (*host)->labComponent().exportPanelForTest();
        const auto projection = upic::projectCompositionEvents (projectedScore, HostTestAccess::page (*host).durationSec);
        const auto projectionColumn = (int) compositionlab::ExportLossColumn::UpicProjection;
        const auto& hostDiff = hostPanel.lossDiffForTest();
        bool exactRows = hostDiff.valid && hostDiff.upicPageNumber == 1
                      && hostPanel.lossTableHeaderForTest (projectionColumn) == "UPIC projection"
                      && projection.success && projection.projectedNotes == 2 && projection.lossItems.size() == 3;
        for (const auto& loss : projection.lossItems)
        {
            const auto row = std::find_if (hostDiff.rows.begin(), hostDiff.rows.end(), [&loss] (const auto& entry)
            {
                return entry.eventId == loss.eventId && entry.secondLayer == loss.secondLayer;
            });
            exactRows = exactRows && row != hostDiff.rows.end()
                && hostPanel.lossTableCellForTest ((int) (row - hostDiff.rows.begin()), projectionColumn)
                    .contains (juce::String (loss.detail));
        }
        t.check (exactRows && HostTestAccess::projectGuerreroEvents (*host) == 2,
                 "UPIC loss table: the Lab previews exact event and second-layer losses for the host page");

        auto cappedProjection = upic::projectCompositionEvents (projectedScore, HostTestAccess::page (*host).durationSec,
                                                               std::nullopt, 1);
        const compositionlab::UpicProjectionLossPreview capPreview {2, std::move (cappedProjection.lossItems)};
        const auto cappedDiff = compositionlab::buildExportLossDiff (projectedScore, &capPreview);
        t.check (cappedProjection.capacitySkipped == 2 && cappedDiff.upicPageNumber == 2
                 && ! cappedDiff.rows.empty()
                 && cappedDiff.rows.front().cells[(size_t) projectionColumn] == "2 tone(s) omitted: Page arc limit",
                 "UPIC loss table: a chord that cannot fit shows the full count in its score row");

        doc.setComposition (simple);
        panel.refreshLossDiff();
        t.check (panel.lossTableRowCountForTest() == 0
                     && panel.lossDiffForTest().valid
                     && panel.lossTableViewportShownForTest(),
                 "W5 loss table: refreshing after a document change clears the rows and keeps the viewport");

        doc.clear();
        lab->setDocument (&doc);
        t.check (panel.lossTableRowCountForTest() == 0
                     && ! panel.lossDiffForTest().valid
                     && panel.lossDiffForTest().summary.contains ("Load a document"),
                 "W5 loss table: no document shows the load prompt, not stale rows");
    }

    // --- One shared history: one panel's Undo reverts another's change ------
    {
        upic::GuerreroDocument doc;
        doc.setComposition (makeFixture());
        const auto undo0 = doc.undoCount();
        const auto baseEvents = doc.composition().events;

        auto lab = std::make_unique<CompositionLabComponent>();
        lab->setSize (1280, 800);
        lab->setDocument (&doc);
        auto& mod = lab->modulationPanelForTest();
        auto& red = lab->reductionPanelForTest();
        auto& station = lab->stationPanelForTest();

        mod.setAmountForTest (2.0, true);
        t.check (mod.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) mod.previewEvents()->size(),
                 "W3 shared preview: Modulate shows its overlay on the score");
        red.setNumberForTest ("targetVoices", 1.0, true);
        t.check (red.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) red.previewEvents()->size(),
                 "W3 shared preview: a second panel replaces the score overlay");
        station.setSelectionListsForTest ({}, {});
        station.importSelectionForTest();
        station.flushPreviewForTest();
        t.check (station.hasPreview()
                     && station.previewEventCount() > 0
                     && lab->scoreViewForTest().previewEventCountForTest()
                            == (int) station.previewEventCount(),
                 "W3 shared preview: the station replaces the overlay too",
                 station.statusTextForTest());

        red.applyForTest();
        t.check (doc.undoCount() == undo0 + 1
                     && doc.composition().reductions.size() == 1
                     && doc.composition().modulations.empty()
                     && ! mod.hasPreview() && ! red.hasPreview()
                     && ! station.hasPreview()
                     && lab->scoreViewForTest().previewEventCountForTest() == 0,
                 "W3 shared preview: applying one panel clears the other panels' stale previews",
                 lab->statusTextForTest());

        mod.setAmountForTest (4.0, true);
        mod.applyForTest();
        t.check (doc.undoCount() == undo0 + 2
                     && doc.composition().modulations.size() == 1
                     && doc.composition().reductions.size() == 1
                     && lab->scoreViewForTest().previewEventCountForTest() == 0,
                 "W3 shared history: a second panel commits on top of the first",
                 lab->statusTextForTest());

        station.importSelectionForTest();
        station.flushPreviewForTest();
        const int stationCount = (int) station.previewEventCount();
        station.sendToDocumentForTest();
        if (station.isPolyphonyWarningArmedForTest())
            station.sendToDocumentForTest();
        t.check (doc.undoCount() == undo0 + 3
                     && doc.composition().events.size()
                            == baseEvents.size() + (size_t) stationCount
                     && lab->scoreViewForTest().previewEventCountForTest() == 0,
                 "W3 shared history: the station commits on top of both panels",
                 lab->statusTextForTest());

        mod.pressUndoForTest();
        t.check (doc.undoCount() == undo0 + 2
                     && doc.composition().events.size() == baseEvents.size()
                     && doc.composition().modulations.size() == 1
                     && doc.composition().reductions.size() == 1,
                 "W3 shared history: a panel's Undo reverts the latest change from another panel",
                 lab->statusTextForTest());
        mod.pressUndoForTest();
        t.check (doc.undoCount() == undo0 + 1
                     && doc.composition().modulations.empty()
                     && doc.composition().reductions.size() == 1,
                 "W3 shared history: repeated Undo walks the common history",
                 lab->statusTextForTest());
        red.pressUndoForTest();
        t.check (doc.undoCount() == undo0
                     && doc.composition().reductions.empty()
                     && doc.composition().modulations.empty()
                     && sameEvents (doc.composition().events, baseEvents),
                 "W3 shared history: Reduce Undo restores the original document",
                 lab->statusTextForTest());
    }
#else
    juce::ignoreUnused (t);
#endif
}
