#pragma once
#include "../MainComponent.h"

#if GUERRERO_INTEGRATION && UPIC_ALLOW_TEST_HOOKS
// This fixture holds no state. The workbench, document and sidebar belong
// to the same host for the lifetime of each integration check.
struct HostTestAccess
{
    static int guerreroOverlayGeneration (MainComponent& host) { return host.guerreroOverlayGeneration; }
    static auto& guerreroWorkbench (MainComponent& host) { return host.guerreroWorkbench; }
    static auto& guerreroDocument (MainComponent& host) { return host.guerreroDocument; }
    static void setGuerreroAutosaveFile (MainComponent& host, const juce::File& file)
    {
        host.guerreroAutosaveFileOverride = file;
    }
    static bool restoreGuerreroDocumentAutosave (MainComponent& host) { return host.restoreGuerreroDocumentAutosave(); }
    static bool importGuerreroStation (MainComponent& host, const juce::File& file)
    {
        return host.importGuerreroStation (juce::URL (file));
    }
    static juce::String guerreroAutosaveStatus (MainComponent& host) { return host.guerreroAutosaveStatusText(); }
    static bool guerreroAutosaveFailed (MainComponent& host) { return host.guerreroAutosaveError.isNotEmpty(); }
    static int freezeGuerreroProjection (MainComponent& host, bool frozen) { return host.freezeGuerreroProjection (frozen); }
    static int rebindGuerreroProjection (MainComponent& host) { return host.rebindGuerreroProjection(); }
    static int adoptUnboundGuerreroArcs (MainComponent& host) { return host.adoptUnboundGuerreroArcs(); }
    static bool workbenchSidebarOpen (MainComponent& host) { return host.workbenchSidebarOpen; }
    static auto& generatorSidebar (MainComponent& host) { return host.generatorSidebar; }
    static bool generatorSidebarOpen (MainComponent& host) { return host.generatorSidebarOpen; }
    static int generatorSidebarWidth (MainComponent& host) { return host.generatorSidebarWidth(); }

    static int clearGuerreroBindings (MainComponent& host)
    {
        const juce::ScopedLock lock (host.dataLock);
        int count = 0;
        for (auto& arc : host.curPage().arcs)
            if (arc.documentBinding.bound)
            {
                arc.documentBinding = {};
                arc.hasGuerrero = true;
                ++count;
            }
        return count;
    }
};
#endif
