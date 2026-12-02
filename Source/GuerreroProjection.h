#pragma once

//==============================================================================
// P0.1b: project the canonical composition's threads into host import arcs.
//
// A thread is a continuous time/pitch curve, so it maps to a UPIC-style arc
// without inventing discrete notes. The projection converts beat time through
// the composition tempo map, frequency from log2 Hz, and leaves the host to
// assign identities, materials and undo (insertGuerreroArcs).
//
// Events, masses and formal sections are not projected yet: an arc cannot
// represent rests, note-offs or independent voices losslessly. Those need the
// event renderer and a projection-loss report, not a silent gluing of notes
// into a glissando.

#if GUERRERO_INTEGRATION

#include "GuerreroImport.h"
#include "guerrero/core/Types.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace upic
{
    struct GuerreroProjectionResult
    {
        bool success = false;
        std::string error;
        std::vector<GuerreroImportArc> arcs;
        std::size_t skipped = 0;
        std::size_t projectedNotes = 0;   // event projection only
        std::size_t rests = 0;            // event projection only
    };

    // Project every thread that fits `pageSeconds`. A thread that is empty,
    // cannot replay its live transforms, or reaches outside the page/host
    // frequency range is skipped and counted; when nothing fits, `error`
    // explains the furthest time seen.
    GuerreroProjectionResult projectCompositionThreads (
        const guerrero::Composition& composition,
        double pageSeconds,
        std::optional<double> fallbackBpm = std::nullopt);

    // Project the realized form: formal sections (or, when none exist, the
    // sound masses themselves). Each realized thread instance becomes one arc.
    GuerreroProjectionResult projectCompositionForm (
        const guerrero::Composition& composition,
        double pageSeconds,
        std::optional<double> fallbackBpm = std::nullopt);

    // Project discrete events as one short constant-pitch arc per note. Rests
    // are omitted and counted; note-off/rest semantics are not representable, so
    // the caller must present this as an approximate projection.
    GuerreroProjectionResult projectCompositionEvents (
        const guerrero::Composition& composition,
        double pageSeconds,
        std::optional<double> fallbackBpm = std::nullopt);
}

#endif // GUERRERO_INTEGRATION
