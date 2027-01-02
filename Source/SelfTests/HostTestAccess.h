#pragma once
#include "../MainComponent.h"

// The offscreen screenshot command also needs these four operations in
// release builds. The rest of the fixture is development-only.
struct HostTestAccess
{
    static const upic::Page& page (const MainComponent& host, int index = -1)
    {
        return index < 0 ? host.curPage() : host.pages.at ((size_t) index);
    }
    static bool loadFromURL (MainComponent& host, const juce::URL& url)
    {
        return host.loadFromURL (url, false);
    }
    static void seekPlayhead (MainComponent& host, double time) { host.seekPlayhead (time); }
    static void sampleExtractScrub (MainComponent& host, double time)
    {
        if (host.score.onScrubPreview) host.score.onScrubPreview (time);
    }

#if UPIC_ALLOW_TEST_HOOKS
    static void transformPage (MainComponent& host, int op) { host.transformPage (op); }
    static int addPageCopy (MainComponent& host)
    {
        const juce::ScopedLock l (host.dataLock);
        // P0.1f: the copy is a page of its own, so it gets its own id.
        upic::Page copy = host.curPage();
        copy.id = host.nextPageIdLocked();
        host.pages.insert (host.pages.begin() + host.currentPage + 1, copy);
        host.currentPage++;
        return host.currentPage;
    }

    static bool guerreroArcGeometryEdited (const MainComponent& host, int arcId)
    {
        const juce::ScopedLock l (host.dataLock);
        for (const auto& a : host.curPage().arcs)
            if (a.id == arcId) return a.hasGuerrero && a.guerrero.geometryEdited;
        return false;
    }

    static bool guerreroArcHasProvenance (const MainComponent& host, int arcId)
    {
        const juce::ScopedLock l (host.dataLock);
        for (const auto& a : host.curPage().arcs)
            if (a.id == arcId) return a.hasGuerrero;
        return false;
    }

    static uint64_t guerreroArcHash (const MainComponent& host, int arcId)
    {
        const juce::ScopedLock l (host.dataLock);
        for (const auto& a : host.curPage().arcs)
            if (a.id == arcId) return a.guerrero.geometryHash;
        return 0;
    }

    static uint64_t guerreroArcLiveHash (const MainComponent& host, int arcId)
    {
        const juce::ScopedLock l (host.dataLock);
        for (const auto& a : host.curPage().arcs)
            if (a.id == arcId) return upic::Arc::geometryFingerprint (a.points);
        return 0;
    }

    static int pageCountWithIds (const MainComponent& host)
    {
        int n = 0;
        for (const auto& p : host.pages)
            if (p.id > 0) ++n;
        return n;
    }

    static int pageId (const MainComponent& host, int index)
    {
        if (index < 0 || index >= (int) host.pages.size()) return -1;
        return host.pages[(size_t) index].id;
    }

    static bool setGuerreroRecipe (MainComponent& host, int arcId, const upic::GuerreroRecipe& recipe)
    {
        const juce::ScopedLock l (host.dataLock);
        for (auto& a : host.curPage().arcs)
            if (a.id == arcId && a.hasGuerrero)
            {
                a.guerrero.recipe = recipe;
                return true;
            }
        return false;
    }

#if GUERRERO_INTEGRATION
    static upic::GuerreroHostMaterial guerreroMaterial (const MainComponent& host) { return host.currentGuerreroMaterial(); }
    static int projectGuerreroComposition (MainComponent& host) { return host.projectGuerreroComposition(); }
    static int projectGuerreroEvents (MainComponent& host) { return host.projectGuerreroEvents(); }
    static int projectGuerreroForm (MainComponent& host) { return host.projectGuerreroForm(); }
    static void setGuerreroComposition (MainComponent& host, guerrero::Composition value)
    {
        host.guerreroDocument.setComposition (std::move (value));
        host.publishGuerreroSchedule();
        host.refreshGuerreroWorkbench();
        host.refreshLabWorkspaceFromDocument();
    }

    static void setGuerreroVoiceMaterial (MainComponent& host, std::int64_t voiceId, const upic::GuerreroHostMaterial& material)
    {
        host.guerreroVoiceMaterials[voiceId] = material;
        host.publishGuerreroSchedule();
    }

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
#if UPIC_LAB_WORKSPACE
    static LabWorkspace* labWorkspace (MainComponent& host) { return host.labWorkspace.get(); }
    static std::size_t selectedArcCount (MainComponent& host) { return host.document.selection().arcSelection.size(); }
    static bool isLabWorkspaceActive (const MainComponent& host) { return host.isLabWorkspaceActive(); }
    static int labWorkspaceCreatedCount (const MainComponent& host) { return host.labWorkspaceCreatedCount; }
    static bool labPlaybackActive (const MainComponent& host) { return host.labPlaybackIsPlaying(); }
    static bool hostOverflowVisible (const MainComponent& host)
    {
        if (host.tabOverflowBtn.isVisible() || host.wavePresetOverflowBtn.isVisible()
            || host.envPresetOverflowBtn.isVisible())
            return true;
        for (const auto& b : host.bandOverflowBtns)
            if (b != nullptr && b->isVisible())
                return true;
        return false;
    }
    static double labPlaybackPosition (const MainComponent& host)
    {
        return host.labPlaybackPositionSeconds.load (std::memory_order_relaxed);
    }
    static double labPlaybackLength (const MainComponent& host)
    {
        return host.labPlaybackLengthSeconds.load (std::memory_order_relaxed);
    }
    static juce::String labPlaybackError (const MainComponent& host) { return host.labPlaybackError; }
    static void labSeek (MainComponent& host, double fraction) { host.seekLabPlayback (fraction); }
#endif
#endif
#endif
};
