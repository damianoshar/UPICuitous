#pragma once

// The page lookups the suites need.
//
// The page itself is the source of truth: HostTestAccess::page() returns
// the page the shell really holds. These helpers only walk it - an arc by id,
// the group that holds an arc, an arc's flattened points - so a lookup does
// not keep a public *ForTest name in the shell's header. The fallbacks are the
// hooks' own: -2 for an arc field whose arc does not exist, -1 for the rest,
// and an empty vector for the points.

#include "HostTestAccess.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"

namespace upic::selftest
{
    inline const Arc* arcById (const MainComponent& mc, int page, int arcId)
    {
        if (page >= 0 && page >= SelfTestAccess::pageCount (mc))
            return nullptr;

        for (const auto& a : HostTestAccess::page (mc, page).arcs)
            if (a.id == arcId)
                return &a;

        return nullptr;
    }

    inline int arcAmpTableId (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->amplitudeTableId : -2;
    }

    inline int arcChannel (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->channelId : -2;
    }

    inline int arcGroupId (const MainComponent& mc, int arcId)
    {
        for (const auto& g : HostTestAccess::page (mc).groups)
            for (int aid : g.arcIds)
                if (aid == arcId)
                    return g.id;

        return -1;
    }

    inline int arcModulator (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->modulatorArcId : -2;
    }

    inline int arcModTarget (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->modTarget : -1;
    }

    inline double arcModDepth (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->modArcDepth : -1.0;
    }

    inline int arcWaveformId (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->waveformId : -1;
    }

    inline int arcEnvelopeId (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->envelopeId : -1;
    }

    inline int arcPmIndexEnv (const MainComponent& mc, int arcId)
    {
        const auto* a = arcById (mc, -1, arcId);
        return a != nullptr ? a->pmIndexEnv : -1;
    }

    inline int pageArcWaveformId (const MainComponent& mc, int page, int arcId)
    {
        const auto* a = arcById (mc, page, arcId);
        return a != nullptr ? a->waveformId : -1;
    }

    inline int pageArcEnvelopeId (const MainComponent& mc, int page, int arcId)
    {
        const auto* a = arcById (mc, page, arcId);
        return a != nullptr ? a->envelopeId : -1;
    }

    inline int pageArcPmIndexEnv (const MainComponent& mc, int page, int arcId)
    {
        const auto* a = arcById (mc, page, arcId);
        return a != nullptr ? a->pmIndexEnv : -1;
    }

    inline std::vector<double> arcPoints (const MainComponent& mc, int arcId)
    {
        std::vector<double> out;

        for (const auto& a : HostTestAccess::page (mc).arcs)
        {
            if (a.id != arcId)
                continue;

            for (const auto& p : a.points)
            {
                out.push_back (p.t);
                out.push_back (p.freq);
            }

            break;
        }

        return out;
    }

    inline std::vector<TablePoint> spaceTable (const MainComponent& mc, int space)
    {
        return HostTestAccess::page (mc).spaceDefs[(size_t) juce::jlimit (0, 3, space)].points;
    }
}
