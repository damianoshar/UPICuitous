#pragma once

//==============================================================================
// P0.1b: project the canonical composition's threads into host import arcs.
//
// A thread is a continuous time/pitch curve, so it maps to a UPIC-style arc
// without inventing discrete notes. The projection converts beat time through
// the composition tempo map, frequency from log2 Hz, and leaves the host to
// assign identities, materials and undo (insertGuerreroArcs).
//
#if GUERRERO_INTEGRATION

#include "GuerreroImport.h"
#include "PieceLimits.h"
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
        std::size_t capacitySkipped = 0; // event projection only
        std::vector<guerrero::ExportLossItem> lossItems;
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

    // Project one constant-pitch arc per tone. Chords only fit as whole events.
    // Rests and unsupported event data are reported as projection losses.
    GuerreroProjectionResult projectCompositionEvents (
        const guerrero::Composition& composition,
        double pageSeconds,
        std::optional<double> fallbackBpm = std::nullopt,
        std::size_t maxArcs = limits::kMaxArcsPerPage);
}

#endif // GUERRERO_INTEGRATION
