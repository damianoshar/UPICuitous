#pragma once

#include "ExactValue.h"
#include <cstddef>
#include <cstdint>
#include <vector>

//==============================================================================
// The single import contract between the Guerrero engine and this host.
//
// Why a separate type and not upic::Arc:
//   - MainComponent.h must not depend on the Guerrero headers, and the Guerrero
//     headers must not depend on JUCE.
//   - upic::Arc carries host-only fields (id, waveformId, mode, pm*, space, ...)
//     that the engine has no opinion about.
//
// The flow is exactly one hop:
//
//   guerrero::Curve
//     -> guerrero::upicadapter::planArcFromCurve()   (engine side, JUCE-free)
//     -> upic::GuerreroImportArc                     (this type, plain data)
//     -> MainComponent::insertGuerreroArcs()         (assigns id, fills host fields)
//     -> upic::Arc
//
// Provenance lives on each import arc, not on the batch: a generator run that
// produces several threads must be able to give each arc its own record.
//==============================================================================

namespace upic
{
    constexpr std::size_t kMaxGuerreroVoiceMaterials = 128;

    struct GuerreroHostMaterial
    {
        int waveformId = 0;
        int envelopeId = 0;
        int mode = 0;          // 0 = Osc, 1 = Sample, 2 = Live, 3 = PM, 4 = GENDYN
        int sampleId = 0;
        double refFreq = 0.0;

        // PM material (mode 3). The event voice plays the HOST's chain: a
        // serial stack of 2 or 4 operators, the top one carrying the
        // feedback, each operator modulating the one below it. The depths
        // are radians of phase deviation, as in the host engine, so an
        // event note and a drawn PM arc are the same instrument.
        //
        // The first stage is the toolbar's ratio and index; the deeper
        // stages are the host's per-stage values (the selected arc's, or
        // the model's defaults).
        double pmRatio = 2.0;    // stage 1 ratio
        double pmIndex = 1.5;    // stage 1 depth
        double pmR2 = 2.0;       // stage 2 ratio
        double pmR3 = 3.0;       // stage 3 ratio
        double pmI2 = 1.0;       // stage 2 depth
        double pmI3 = 1.0;       // stage 3 depth
        double pmFeedback = 0.0;
        int pmOps = 2;
        int pmIndexEnvId = 0;    // the envelope shaping the index (0 = the amp envelope)

        // U7a: the piece carries a map of these (PieceModel::guerreroVoiceMaterials),
        // and that map is part of what an undo step restores. A field left out here
        // is an edit that books no undo step: the dispatcher compares the captures
        // at the close of a command, and an invisible change is a change undone by
        // nothing. Every field above is listed for that reason.
        bool operator== (const GuerreroHostMaterial& other) const
        {
            return waveformId == other.waveformId && envelopeId == other.envelopeId
                && mode == other.mode && sampleId == other.sampleId
                && upic::exactlyEqual (refFreq, other.refFreq) && upic::exactlyEqual (pmRatio, other.pmRatio)
                && upic::exactlyEqual (pmIndex, other.pmIndex) && upic::exactlyEqual (pmR2, other.pmR2) && upic::exactlyEqual (pmR3, other.pmR3)
                && upic::exactlyEqual (pmI2, other.pmI2) && upic::exactlyEqual (pmI3, other.pmI3)
                && upic::exactlyEqual (pmFeedback, other.pmFeedback) && pmOps == other.pmOps
                && pmIndexEnvId == other.pmIndexEnvId;
        }
    };

    struct GuerreroImportPoint
    {
        double t = 0.0;      // score seconds
        double freq = 440.0; // Hz
        float  i = 1.0f;     // 0..1 pressure

        bool operator== (const GuerreroImportPoint& other) const
        { return upic::exactlyEqual (t, other.t) && upic::exactlyEqual (freq, other.freq) && upic::exactlyEqual (i, other.i); }
    };

    //---- generation recipe -------------------------------------------------
    // Enough to regenerate the arc deterministically. This is a versioned
    // record: `generatorVersion` gates how the fields are interpreted, so a
    // future change of the generator cannot silently reinterpret old data.
    struct GuerreroEnvelopeRecipe
    {
        double roughness = 0.0;
        int    depth = 0;
        double freqLo = 0.0;
        double freqHi = 0.0;
        double timeStart = 0.0;
        double timeEnd = 0.0;
        bool   allowDegenerateRangeExpansion = false;

        bool operator== (const GuerreroEnvelopeRecipe& other) const
        {
            return upic::exactlyEqual (roughness, other.roughness) && depth == other.depth
                && upic::exactlyEqual (freqLo, other.freqLo) && upic::exactlyEqual (freqHi, other.freqHi)
                && upic::exactlyEqual (timeStart, other.timeStart) && upic::exactlyEqual (timeEnd, other.timeEnd)
                && allowDegenerateRangeExpansion == other.allowDegenerateRangeExpansion;
        }
    };

    struct GuerreroSeedRecipe
    {
        double roughness = 0.0;
        int    depth = 0;

        bool operator== (const GuerreroSeedRecipe& other) const
        { return upic::exactlyEqual (roughness, other.roughness) && depth == other.depth; }
    };

    enum class GuerreroOutOfRange { Reject = 0, Compress = 1 };
    enum class GuerreroPointPolicy { Reject = 0, Downsample = 1 };

    struct GuerreroRecipe
    {
        int generatorVersion = 1;   // recipe schema version
        int generator = 0;          // 0 = envelope + confined seed

        GuerreroEnvelopeRecipe lower;
        GuerreroEnvelopeRecipe upper;
        GuerreroSeedRecipe     seed;

        uint64_t lowerSeed = 0;
        uint64_t upperSeed = 0;
        uint64_t seedSeed  = 0;

        double   bpm = 120.0;       // single tempo marker at beat zero
        GuerreroOutOfRange frequencyPolicy = GuerreroOutOfRange::Reject;
        GuerreroPointPolicy pointsPolicy = GuerreroPointPolicy::Reject;
        int      maxPoints = 1000;

        bool operator== (const GuerreroRecipe& other) const
        {
            return generatorVersion == other.generatorVersion
                && generator == other.generator && lower == other.lower
                && upper == other.upper && seed == other.seed
                && lowerSeed == other.lowerSeed && upperSeed == other.upperSeed
                && seedSeed == other.seedSeed && upic::exactlyEqual (bpm, other.bpm)
                && frequencyPolicy == other.frequencyPolicy
                && pointsPolicy == other.pointsPolicy && maxPoints == other.maxPoints;
        }
    };

    // The single executable-recipe contract. Both the dialog and the
    // persistence reader call this, so a recipe that passes validation is
    // guaranteed to be runnable by the current generator. Keep it in sync with
    // GuerreroUpicAdapter.cpp (generatorVersion/generator) and the engine
    // domains in Curves.cpp / GuerreroUpicPlan.cpp.
    inline bool isRecipeExecutable (const GuerreroRecipe& r)
    {
        if (r.generatorVersion != 1 || r.generator != 0)
            return false;   // unknown generator: refuse rather than guess

        if (! (r.bpm > 0.0 && r.bpm <= 1000.0))
            return false;
        if (r.maxPoints < 2 || r.maxPoints > 100000)
            return false;

        const GuerreroEnvelopeRecipe* envelopes[] = { &r.lower, &r.upper };
        for (const auto* e : envelopes)
        {
            if (! (e->roughness >= 0.0 && e->roughness <= 8.0)) return false;
            if (e->depth < 0 || e->depth > 30) return false;
            // The engine's frequency domain is [1, 100000] Hz; a value outside
            // it produces an empty envelope and the recipe cannot be rebuilt.
            if (! (e->freqLo >= 1.0 && e->freqLo <= 100000.0)) return false;
            if (! (e->freqHi >= 1.0 && e->freqHi <= 100000.0)) return false;
            if (e->freqHi < e->freqLo) return false;
            if (upic::exactlyEqual (e->freqHi, e->freqLo) && ! e->allowDegenerateRangeExpansion)
                return false;
            // Score time is nonnegative; the UPIC conversion maps a negative
            // beat to zero, which would silently displace the whole curve.
            if (! (e->timeStart >= 0.0)) return false;
            if (! (e->timeEnd > e->timeStart)) return false;
        }

        if (! (r.seed.roughness >= 0.0 && r.seed.roughness <= 8.0)) return false;
        if (r.seed.depth < 0 || r.seed.depth > 30) return false;

        return true;
    }

    struct GuerreroProvenance
    {
        int version = 1;

        // --- identity ------------------------------------------------------
        uint64_t compositionSeed = 0;
        uint64_t sourceSeedId = 0;   // Guerrero SeedCurve id (unsigned 64-bit)
        uint64_t sourceCurveId = 0;  // id of the converted curve
        uint64_t randomSeed = 0;     // RNG seed for this arc

        // --- the complete recipe -------------------------------------------
        GuerreroRecipe recipe;

        // --- conversion outcome --------------------------------------------
        bool     lossy = false;
        uint32_t omittedPoints = 0;

        // --- editing state -------------------------------------------------
        // Whether the GENERATED GEOMETRY has been modified. Deliberately scoped
        // to the curve: changing an arc's waveform, envelope, intensity or
        // synthesis mode is a host material override, not a change to the
        // generated material, and regeneration must not be blocked by it.
        int  revision = 1;
        bool geometryEdited = false;

        // Fingerprint of the geometry as generated. endEdit() compares the
        // current arc against it, so an edit is detected on EVERY path (drag,
        // transpose, invert, reverse, point insert/remove) without having to
        // instrument each one.
        uint64_t geometryHash = 0;
        int      pointCount = 0;

        // True only when the fingerprint fields above were present and usable.
        // A recipe-bearing record WITHOUT a fingerprint cannot be integrity
        // checked, so it must not be regenerable: "no fingerprint" must never
        // mean "skip the check and proceed".
        bool hasFingerprint = false;

        // Which algorithm produced geometryHash. 1 = exact bits (records from
        // before quantisation), 2 = quantised to 1e-6. Old records carry no such
        // field and are treated as 1, then upgraded once verified.
        int fingerprintAlgorithm = 2;

        // --- record integrity ----------------------------------------------
        // False for a record written before the recipe existed. Such an arc is
        // NOT regenerable: its parameters are unknown, and fabricating defaults
        // would produce different music while looking authoritative.
        bool recipeValid = false;
        // True when a present field could not be parsed. The record must not be
        // trusted for regeneration.
        bool malformed = false;

        bool operator== (const GuerreroProvenance& other) const
        {
            return version == other.version
                && compositionSeed == other.compositionSeed
                && sourceSeedId == other.sourceSeedId
                && sourceCurveId == other.sourceCurveId
                && randomSeed == other.randomSeed && recipe == other.recipe
                && lossy == other.lossy && omittedPoints == other.omittedPoints
                && revision == other.revision && geometryEdited == other.geometryEdited
                && geometryHash == other.geometryHash && pointCount == other.pointCount
                && hasFingerprint == other.hasFingerprint
                && fingerprintAlgorithm == other.fingerprintAlgorithm
                && recipeValid == other.recipeValid && malformed == other.malformed;
        }
    };

    //---- the canonical document a projection was baked from ------------------
    //
    // The arcs that a canonical Guerrero document was projected into remember
    // which document they came from. The identity is the document's own
    // content hash: the same content has the same identity, so an undo (which
    // brings the earlier content back) makes the projection fresh again, and
    // only a real change makes it stale. The revision is the document's
    // revision number when the arc was baked - it says which version of the
    // document it was, even when the content is the same.
    //
    // "bound" means "we know which document this came from". An arc that was
    // drawn by hand, or that was projected from a document whose identity
    // could not be computed, is not bound: nothing can be said about it.
    struct GuerreroDocumentBinding
    {
        bool     bound = false;          // the arc was projected from a document
        uint64_t documentIdentity = 0;   // the identity of that document
        uint64_t documentRevision = 0;   // its revision when the arc was baked
        int      projection = 0;         // which projection made it
        bool     frozen = false;         // the projection is kept as it stands
        uint64_t sourceEventId = 0;      // zero when the arc has no score event link
        bool     sourceIsSecondLayer = false;
        int      pageId = 0;            // absent in legacy bindings
        double   pageDurationSec = 0.0; // the time range used for the projection

        // U7a: a binding is compared field by field so a command can tell whether
        // the piece moved. The four above arrived with the merge from origin/main
        // (874150d) and are part of that comparison - a field left out is an edit
        // that books no undo step, which is the fault U7a exists to prevent.
        bool operator== (const GuerreroDocumentBinding& other) const
        {
            return bound == other.bound && documentIdentity == other.documentIdentity
                && documentRevision == other.documentRevision
                && projection == other.projection && frozen == other.frozen
                && sourceEventId == other.sourceEventId
                && sourceIsSecondLayer == other.sourceIsSecondLayer
                && pageId == other.pageId && upic::exactlyEqual (pageDurationSec, other.pageDurationSec);
        }
    };

    // Which projection made an arc. The kind is what lets a stale projection
    // be baked again: the host knows which projection to run.
    enum class GuerreroProjectionKind
    {
        none = 0,
        threads = 1,
        form = 2,
        events = 3,
        adopted = 4    // an unbound arc taken over: never stale, never re-baked
    };

    struct GuerreroImportArc
    {
        std::vector<GuerreroImportPoint> points;
        float intensity = 0.8f;

        bool hasProvenance = false;
        GuerreroProvenance provenance;

        // The canonical document this arc was projected from (P0.1g).
        GuerreroDocumentBinding documentBinding;

        double startTime() const { return points.empty() ? 0.0 : points.front().t; }
        double endTime()   const { return points.empty() ? 0.0 : points.back().t; }
    };
}
