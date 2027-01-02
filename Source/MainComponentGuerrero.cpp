#include "ExactValue.h"
#include "MainComponent.h"

#if GUERRERO_INTEGRATION

#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"
#include "GuerreroProjection.h"
#include "MaterialInspector.h"   // U9g: the host's material domain, not the canvas's
#if UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#include "RecentDocuments.h"
#endif

#include "guerrero/core/CompositionIO.h"
#include "guerrero/geometry/Station3D.h"

#include <algorithm>
#include <set>

//==============================================================================
// P0.2b: the message-thread half of the audio handoff.
//
// The composition is built into a bounded command stream once, here, and the
// immutable snapshot is published through the same handover the model uses.
// The audio thread never builds, allocates or parses.
//==============================================================================

//==============================================================================
// P0.1g: the projections, behind one door.
//
// The three projections (the threads, the realized form, the discrete events)
// differ only in WHAT they project. The host does the same three things
// with every one of them: it projects, it binds the arcs to the canonical
// document they came from, and it inserts them in one transaction.
//==============================================================================
namespace
{
    std::size_t remainingPageArcs (std::size_t existing)
    {
        constexpr std::size_t limit = upic::limits::kMaxArcsPerPage;
        return limit - std::min (existing, limit);
    }

    upic::GuerreroProjectionResult projectKind (const guerrero::Composition& c,
                                                double pageSeconds,
                                                upic::GuerreroProjectionKind kind,
                                                std::size_t maxArcs)
    {
        switch (kind)
        {
            case upic::GuerreroProjectionKind::form:
                return upic::projectCompositionForm (c, pageSeconds);
            case upic::GuerreroProjectionKind::events:
                return upic::projectCompositionEvents (c, pageSeconds, std::nullopt, maxArcs);
            case upic::GuerreroProjectionKind::none:
            case upic::GuerreroProjectionKind::adopted:
            case upic::GuerreroProjectionKind::threads:
                break;
        }
        return upic::projectCompositionThreads (c, pageSeconds);
    }

    juce::String projectionLabel (upic::GuerreroProjectionKind kind)
    {
        switch (kind)
        {
            case upic::GuerreroProjectionKind::form:
                return "Project the Guerrero form";
            case upic::GuerreroProjectionKind::events:
                return "Project the Guerrero events (approximate)";
            case upic::GuerreroProjectionKind::none:
            case upic::GuerreroProjectionKind::adopted:
            case upic::GuerreroProjectionKind::threads:
                break;
        }
        return "Project the Guerrero composition";
    }
}

upic::GuerreroHostMaterial MainComponent::currentGuerreroMaterial() const
{
    upic::GuerreroHostMaterial material;

    material.waveformId = document.selection().wave;
    material.envelopeId = document.selection().envelope;
    material.mode = upic::material_inspector::hostMaterialModeFor (drawMatMode);
    material.sampleId = drawSampleId;
    material.refFreq = drawRef;

    // The PM part: the host's own chain. The toolbar carries the first
    // stage's ratio and index, the feedback and the operator count.
    material.pmRatio = pmRatioSlider.getValue();
    material.pmIndex = pmIndexSlider.getValue();
    material.pmFeedback = pmFeedbackSlider.getValue();
    material.pmOps =
        upic::phase_modulation::opsCountForItemId (pmOpsBox.getSelectedId());

    // The index envelope: the toolbar's selection, or 0 - the amplitude
    // envelope - when the toolbar says "(amp env)".
    {
        const int itemId = pmIndexEnvBox.getSelectedId();
        int envId = 0;
        if (itemId >= 2)
        {
            const juce::ScopedLock l (dataLock);
            if (itemId - 2 < (int) envelopes.size())
                envId = envelopes[(size_t)(itemId - 2)].id;
        }
        material.pmIndexEnvId = envId;
    }

    // The deeper stages of the chain: the toolbar carries only the first
    // stage, so a selected PM arc's own values are used when there is one.
    {
        const int selected = score.getSelectedArc();
        if (selected >= 0)
        {
            const juce::ScopedLock l (dataLock);
            for (const auto& a : curPage().arcs)
                if (a.id == selected && a.mode == 3)
                {
                    material.pmR2 = a.pmR2;
                    material.pmR3 = a.pmR3;
                    material.pmI2 = a.pmI2;
                    material.pmI3 = a.pmI3;
                    break;
                }
        }
    }

    return material;
}

juce::String MainComponent::describeGuerreroVoiceMaterial (int voice) const
{
    const auto found = guerreroVoiceMaterials.find (voice);
    const auto heading = "Performance material for voice " + juce::String (voice) + " · ";
    if (found == guerreroVoiceMaterials.end())
        return heading + "Draw material";

    const auto& material = found->second;
    if (material.mode == 1)
        return heading + "Sample " + juce::String (material.sampleId);
    if (material.mode == 2)
        return heading + "Live input";
    if (material.mode == 4)
        return heading + (gendynPlaybackReady.load() ? "GENDYN" : "GENDYN (unavailable)");
    if (material.mode == 3)
        return heading + "PM · " + juce::String (material.pmOps) + " operators";
    return heading + "Oscillator · wave " + juce::String (material.waveformId);
}

juce::String MainComponent::editGuerreroVoiceMaterial (int voice, bool capture, bool useGendyn)
{
    if (voice <= 0 || ! guerreroDocument.hasDocument())
        return "Select a score voice first.";

    const auto found = guerreroVoiceMaterials.find (voice);
    upic::GuerreroHostMaterial material;
    if (capture)
    {
        if (found == guerreroVoiceMaterials.end()
            && guerreroVoiceMaterials.size() == upic::kMaxGuerreroVoiceMaterials)
            return "This piece has no free voice material slots.";

        material = currentGuerreroMaterial();
        if (useGendyn)
        {
            if (! gendynPlaybackReady.load (std::memory_order_relaxed))
                return "GENDYN is unavailable. Check the development library and ABI 1.";
            material.mode = 4;
        }
        if (material.mode == 1)
        {
            const juce::ScopedLock l (dataLock);
            const auto loaded = std::any_of (sampleSlots.begin(), sampleSlots.end(), [&] (const auto& slot)
            {
                return slot.id == material.sampleId && slot.loaded();
            });
            if (! loaded)
                return "Load the selected sample before assigning it.";
        }
    }
    else if (found == guerreroVoiceMaterials.end())
        return {};

    beginEdit (capture ? "Set score voice material" : "Clear score voice material");
    if (capture)
        guerreroVoiceMaterials[voice] = material;
    else
        guerreroVoiceMaterials.erase (found);
    markModelChanged();
    publishGuerreroSchedule();
    endEdit();
    return {};
}

bool MainComponent::publishGuerreroSchedule()
{
    bool usesLiveInput = false;
    auto* snapshot = new upic::GuerreroScheduleSnapshot();
    snapshot->generation = ++guerreroScheduleGeneration;

    // The host material the events are played with: the current draw voice.
    snapshot->material = currentGuerreroMaterial();

    snapshot->voiceMaterials.reserve (guerreroVoiceMaterials.size());
    for (const auto& entry : guerreroVoiceMaterials)
        snapshot->voiceMaterials.push_back ({ entry.first, entry.second });

    // The score overlay: one marker per sounded event, at the same sample
    // positions the renderer plays. Built from the schedule, so the picture
    // and the sound cannot disagree about where an event is.
    std::vector<upic::score_render::EventMarker> markers;

    if (guerreroDocument.hasDocument())
    {
        upic::GuerreroScheduleOptions options;
        options.sampleRate = audioSampleRate();

        auto built = upic::buildGuerreroSchedule (guerreroDocument.composition(),
                                                  options);
        if (built.success)
        {
            snapshot->commands = std::move (built.commands);

            const double rate = juce::jmax (1.0, options.sampleRate);
            for (const auto& command : snapshot->commands)
            {
                if (command.kind != upic::GuerreroCommandKind::NoteOn)
                    continue;

                if (! usesLiveInput)
                {
                    const auto found = guerreroVoiceMaterials.find (command.voiceId);
                    usesLiveInput = (found != guerreroVoiceMaterials.end() ? found->second.mode
                                                                         : snapshot->material.mode) == 2;
                }

                upic::score_render::EventMarker marker;
                marker.startSec = (double) command.sample / rate;
                marker.endSec = (double) (command.sample + command.durationSamples) / rate;
                marker.hz = command.frequencyHz;
                markers.push_back (marker);
            }
        }
        else
        {
            flash ("Guerrero schedule: " + juce::String (built.error));
        }
    }

    score.setGuerreroEventMarkers (std::move (markers));
    guerreroSchedulePublisher.publish (snapshot);
    return usesLiveInput;
}

#if UPIC_ALLOW_TEST_HOOKS
void MainComponent::setGuerreroCompositionForTest (guerrero::Composition value)
{
    guerreroDocument.setComposition (std::move (value));
    publishGuerreroSchedule();
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument();
}
#endif

#if UPIC_ALLOW_TEST_HOOKS
void MainComponent::setGuerreroVoiceMaterialForTest (
    std::int64_t voiceId, const upic::GuerreroHostMaterial& material)
{
    guerreroVoiceMaterials[voiceId] = material;
    publishGuerreroSchedule();
}
#endif

void MainComponent::projectGuerreroComposition()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    auto projected = upic::projectCompositionThreads (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
    {
        flash ("Guerrero projection: " + juce::String (projected.error));
        return;
    }

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::threads, curPage());

    const int added = insertGuerreroArcs (projected.arcs,
                                          "Project the Guerrero composition");

    if (added > 0 && projected.skipped > 0)
        flash ("Projected " + juce::String (added) + " Guerrero threads; "
               + juce::String ((int) projected.skipped)
               + " did not fit the page");
}

#if UPIC_ALLOW_TEST_HOOKS
int MainComponent::projectGuerreroCompositionForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    auto projected = upic::projectCompositionThreads (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
        return -1;

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::threads, curPage());

    return insertGuerreroArcs (projected.arcs,
                               "Project the Guerrero composition");
}
#endif

void MainComponent::projectGuerreroForm()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    auto projected = upic::projectCompositionForm (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
    {
        flash ("Guerrero form projection: " + juce::String (projected.error));
        return;
    }

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::form, curPage());

    const int added = insertGuerreroArcs (projected.arcs,
                                          "Project the Guerrero form");

    if (added > 0 && projected.skipped > 0)
        flash ("Projected " + juce::String (added) + " realized parts; "
               + juce::String ((int) projected.skipped)
               + " did not fit the page");
}

#if UPIC_ALLOW_TEST_HOOKS
int MainComponent::projectGuerreroFormForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    auto projected = upic::projectCompositionForm (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
        return -1;

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::form, curPage());

    return insertGuerreroArcs (projected.arcs,
                               "Project the Guerrero form");
}
#endif

void MainComponent::projectGuerreroEvents()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    auto projected = upic::projectCompositionEvents (
        guerreroDocument.composition(), curPage().durationSec, std::nullopt,
        remainingPageArcs (curPage().arcs.size()));

    if (! projected.success)
    {
        flash ("Guerrero event projection: " + juce::String (projected.error));
        return;
    }

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::events, curPage());

    const int added = insertGuerreroArcs (
        projected.arcs, "Project the Guerrero events (approximate)");

    if (added > 0)
    {
        juce::String message = "Projected " + juce::String (added) + " note arcs";
        if (projected.rests > 0)
            message += "; " + juce::String ((int) projected.rests) + " rests omitted";
        if (projected.capacitySkipped > 0)
            message += "; " + juce::String ((int) projected.capacitySkipped)
                     + " tones did not fit under the page arc limit";
        if (projected.skipped > projected.capacitySkipped)
            message += "; " + juce::String ((int) (projected.skipped - projected.capacitySkipped))
                     + " tones outside the time or pitch range";
        message += " (arcs cannot represent note-off/rest semantics)";
        flash (message);
    }
}

#if UPIC_ALLOW_TEST_HOOKS
int MainComponent::projectGuerreroEventsForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    auto projected = upic::projectCompositionEvents (
        guerreroDocument.composition(), curPage().durationSec, std::nullopt,
        remainingPageArcs (curPage().arcs.size()));

    if (! projected.success)
        return -1;

    bindGuerreroProjection (projected.arcs, upic::GuerreroProjectionKind::events, curPage());

    return insertGuerreroArcs (
        projected.arcs, "Project the Guerrero events (approximate)");
}
#endif

//==============================================================================
// P0.1g: the stale state of a projection.
//
// An arc that was projected from the canonical document remembers which
// document it came from (the document's content identity). When the
// document's content changes, those arcs are STALE: they do not show the
// document any more. The host says so, and it can bake them again: the
// stale arcs go and the projection is made anew from the current document.
//
// The identity is the document's CONTENT, so an undo (which brings the
// earlier content back) makes the projection fresh again - nothing has to
// be baked then.
//==============================================================================
void MainComponent::bindGuerreroProjection (std::vector<upic::GuerreroImportArc>& arcs,
                                            upic::GuerreroProjectionKind kind,
                                            const upic::Page& page) const
{
    const auto identity = guerreroDocument.identity();

    // An identity of zero means the document's content could not be hashed.
    // Nothing can be said about such a document, so nothing is bound.
    if (identity == 0)
        return;

    for (auto& a : arcs)
    {
        a.documentBinding.bound = true;
        a.documentBinding.documentIdentity = identity;
        a.documentBinding.documentRevision = guerreroDocument.revision();
        a.documentBinding.projection = (int) kind;
        a.documentBinding.pageId = page.id;
        a.documentBinding.pageDurationSec = page.durationSec;
    }
}

int MainComponent::staleGuerreroArcCount()
{
    const auto identity = guerreroDocument.identity();
    if (identity == 0)
        return 0;

    int n = 0;
    const juce::ScopedLock l (dataLock);
    for (const auto& page : pages)
        for (const auto& a : page.arcs)
            if (isStaleGuerreroBinding (a.documentBinding, identity, page))
                ++n;
    return n;
}

// A live projection must match the document and its target page.
// Older bindings without a page stamp become fresh after a re-bake.
bool MainComponent::isStaleGuerreroBinding (const upic::GuerreroDocumentBinding& binding,
                                            std::uint64_t identity,
                                            const upic::Page& page)
{
    return binding.bound
        && ! binding.frozen
        && binding.projection != (int) upic::GuerreroProjectionKind::adopted
        && (binding.documentIdentity != identity
            || binding.pageId != page.id
            || ! upic::exactlyEqual (binding.pageDurationSec, page.durationSec));
}

int MainComponent::freezeGuerreroProjection (bool frozen)
{
    const auto identity = guerreroDocument.identity();
    if (identity == 0)
    {
        flash ("Load a Guerrero composition first");
        return 0;
    }

    int changed = 0;
    beginEdit (frozen ? "Freeze the Guerrero projection"
                      : "Unfreeze the Guerrero projection");
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
        {
            if (! a.documentBinding.bound) continue;
            if (a.documentBinding.projection == (int) upic::GuerreroProjectionKind::adopted)
                continue;
            if (a.documentBinding.frozen == frozen) continue;
            a.documentBinding.frozen = frozen;
            ++changed;
        }
    }

    if (changed > 0)
    {
        refreshBoxes();
        updateStatus();
        score.repaint();
        markModelChanged();
        publishModelSnapshot();
    }
    endEdit();

    flash ((frozen ? "Froze " : "Unfroze ") + juce::String (changed)
           + " Guerrero arc(s)");
    return changed;
}

int MainComponent::rebindGuerreroProjection()
{
    const auto identity = guerreroDocument.identity();
    if (identity == 0)
    {
        flash ("Load a Guerrero composition first");
        return 0;
    }

    int changed = 0;
    beginEdit ("Rebind the Guerrero projection to the current document");
    {
        const juce::ScopedLock l (dataLock);
        auto& page = curPage();
        for (auto& a : page.arcs)
        {
            auto& binding = a.documentBinding;
            if (! binding.bound) continue;
            const bool projected = binding.projection != (int) upic::GuerreroProjectionKind::adopted;
            const bool matchesPage = ! projected
                || (binding.pageId == page.id && upic::exactlyEqual (binding.pageDurationSec, page.durationSec));
            if (binding.documentIdentity == identity
                && binding.documentRevision == guerreroDocument.revision() && matchesPage)
                continue;
            binding.documentIdentity = identity;
            binding.documentRevision = guerreroDocument.revision();
            if (projected)
            {
                binding.pageId = page.id;
                binding.pageDurationSec = page.durationSec;
            }
            ++changed;
        }
    }

    if (changed > 0)
    {
        refreshBoxes();
        updateStatus();
        score.repaint();
        markModelChanged();
        publishModelSnapshot();
    }
    endEdit();

    flash ("Rebound " + juce::String (changed)
           + " Guerrero arc(s) to the current document");
    return changed;
}

// The workbench's freeze button is a toggle: a page whose bound projections
// are all held is offered "Unfreeze", anything else "Freeze".
bool MainComponent::hasFrozenGuerreroArcs()
{
    const juce::ScopedLock l (dataLock);
    for (const auto& a : curPage().arcs)
        if (a.documentBinding.bound
            && a.documentBinding.projection != (int) upic::GuerreroProjectionKind::adopted
            && a.documentBinding.frozen)
            return true;
    return false;
}

int MainComponent::adoptUnboundGuerreroArcs()
{
    const auto identity = guerreroDocument.identity();
    if (identity == 0)
    {
        flash ("Load a Guerrero composition first");
        return 0;
    }

    int changed = 0;
    beginEdit ("Adopt the page's unbound Guerrero arcs");
    {
        const juce::ScopedLock l (dataLock);
        for (auto& a : curPage().arcs)
        {
            // An arc with Guerrero provenance but no binding is a projection
            // from a piece written before the binding existed.
            if (a.documentBinding.bound || ! a.hasGuerrero) continue;
            a.documentBinding.bound = true;
            a.documentBinding.documentIdentity = identity;
            a.documentBinding.documentRevision = guerreroDocument.revision();
            a.documentBinding.projection = (int) upic::GuerreroProjectionKind::adopted;
            ++changed;
        }
    }

    if (changed > 0)
    {
        refreshBoxes();
        updateStatus();
        score.repaint();
        markModelChanged();
        publishModelSnapshot();
    }
    endEdit();

    flash ("Adopted " + juce::String (changed)
           + " unbound Guerrero arc(s) into the current document");
    return changed;
}

void MainComponent::rebakeGuerreroDocument()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    const auto identity = guerreroDocument.identity();
    if (identity == 0)
    {
        flash ("The Guerrero document has no identity: it cannot be re-baked");
        return;
    }

    struct StalePage
    {
        std::size_t index;
        std::set<upic::GuerreroProjectionKind> kinds;
    };
    std::vector<StalePage> targets;
    {
        const juce::ScopedLock l (dataLock);
        for (std::size_t index = 0; index < pages.size(); ++index)
        {
            const auto& page = pages[index];
            StalePage target {index, {}};
            for (const auto& arc : page.arcs)
                if (isStaleGuerreroBinding (arc.documentBinding, identity, page))
                    target.kinds.insert ((upic::GuerreroProjectionKind) arc.documentBinding.projection);
            if (! target.kinds.empty())
                targets.push_back (std::move (target));
        }
    }

    if (targets.empty())
    {
        flash ("The Guerrero projections in this piece are fresh");
        return;
    }

    beginEdit ("Re-bake the Guerrero projection");

    int added = 0;
    int removed = 0;
    std::size_t capacitySkipped = 0;
    std::size_t otherSkipped = 0;
    juce::String firstFailure;
    for (const auto& target : targets)
    {
        auto& page = pages[target.index];
        {
            const juce::ScopedLock l (dataLock);
            const auto stale = std::remove_if (page.arcs.begin(), page.arcs.end(), [&] (const upic::Arc& arc)
            {
                return isStaleGuerreroBinding (arc.documentBinding, identity, page);
            });
            removed += (int) (page.arcs.end() - stale);
            page.arcs.erase (stale, page.arcs.end());
        }

        for (const auto kind : target.kinds)
        {
            auto projected = projectKind (guerreroDocument.composition(), page.durationSec,
                                          kind, remainingPageArcs (page.arcs.size()));
            capacitySkipped += projected.capacitySkipped;
            otherSkipped += projected.skipped - projected.capacitySkipped;
            if (! projected.success)
            {
                if (firstFailure.isEmpty())
                    firstFailure = "Page " + juce::String ((int) target.index + 1)
                                 + " — " + juce::String (projected.error);
                continue;
            }

            bindGuerreroProjection (projected.arcs, kind, page);
            int skipped = 0;
            juce::String reason;
            added += insertGuerreroArcsInCommand (page, projected.arcs, nullptr, skipped, reason);
            otherSkipped += (std::size_t) skipped;
        }
    }

    refreshBoxes();
    updateStatus();
    score.repaint();
    markModelChanged();
    publishModelSnapshot();
    endEdit();

    auto message = "Re-baked " + juce::String ((int) targets.size()) + " page(s): " + juce::String (removed)
                 + " stale arc(s) replaced by " + juce::String (added);
    if (capacitySkipped > 0)
        message += "; " + juce::String ((int) capacitySkipped)
                 + " tones did not fit under the page arc limit";
    if (otherSkipped > 0)
        message += "; " + juce::String ((int) otherSkipped) + " other item(s) omitted";
    if (firstFailure.isNotEmpty())
        message += "; " + firstFailure;
    flash (message);
}

void MainComponent::undoGuerreroDocument()
{
    if (! guerreroDocument.undo())
    {
        flash ("No Guerrero document change to undo");
        return;
    }

    publishGuerreroSchedule();
    saveGuerreroDocumentAutosave();
    // Both editor surfaces read the same document: the workbench status and
    // (when it exists) the laboratory views follow the history step.
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument();
    updateStatus();
    flash ("Guerrero document revision "
           + juce::String ((int) guerreroDocument.revision()));
}

void MainComponent::redoGuerreroDocument()
{
    if (! guerreroDocument.redo())
    {
        flash ("No Guerrero document change to redo");
        return;
    }

    publishGuerreroSchedule();
    saveGuerreroDocumentAutosave();
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument();
    updateStatus();
    flash ("Guerrero document revision "
           + juce::String ((int) guerreroDocument.revision()));
}

//==============================================================================
// W6: the guarded autosave of the working composition document.
//
// The document is written after every successful edit/undo/redo/load through
// the same atomic picked-file writer as Save, so a failed write leaves the
// previous snapshot untouched and is reported in the workbench's status line.
// It never adds an undo step or touches the document.
//==============================================================================

juce::File MainComponent::guerreroAutosaveFile() const
{
    if (guerreroAutosaveFileOverride.getFullPathName().isNotEmpty())
        return guerreroAutosaveFileOverride;
    return upic::paths::guerreroAutosaveFile();
}

bool MainComponent::guerreroAutosaveEnabled() const
{
    // The app enables session persistence; the selftest never touches the
    // user's application-data files unless it supplies its own path.
    return sessionSettingsArePersistent()
           || guerreroAutosaveFileOverride.getFullPathName().isNotEmpty();
}

void MainComponent::saveGuerreroDocumentAutosave()
{
    if (! guerreroDocument.hasDocument() || ! guerreroAutosaveEnabled())
        return;

    const auto file = guerreroAutosaveFile();
    const auto parent = file.getParentDirectory();
    juce::String error;
    if (! parent.exists() && ! parent.createDirectory())
        error = "could not create " + parent.getFullPathName();
    else
        guerreroDocument.saveToURL (juce::URL (file), error);

    if (error.isNotEmpty())
        guerreroAutosaveError = error;
    else
    {
        guerreroAutosaveTimeMs = juce::Time::currentTimeMillis();
        guerreroAutosaveError.clear();
    }
}

bool MainComponent::restoreGuerreroDocumentAutosave()
{
    if (! guerreroAutosaveEnabled())
        return false;

    const auto file = guerreroAutosaveFile();
    if (! file.existsAsFile())
        return false;

    juce::String error;
    if (! guerreroDocument.loadFromURL (juce::URL (file), error, "Restore autosave"))
    {
        guerreroAutosaveError = "restore: " + error;
        publishGuerreroSchedule();
        refreshGuerreroWorkbench();
        updateStatus();
        return false;
    }

    guerreroAutosaveTimeMs = file.getLastModificationTime().toMilliseconds();
    if (guerreroAutosaveTimeMs <= 0)
        guerreroAutosaveTimeMs = juce::Time::currentTimeMillis();
    guerreroAutosaveError.clear();
    publishGuerreroSchedule();
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument (true);
    updateStatus();
    return true;
}

juce::String MainComponent::guerreroAutosaveStatusText() const
{
    if (guerreroAutosaveError.isNotEmpty())
    {
        juce::String text = "Autosave: failed - " + guerreroAutosaveError;
        if (guerreroAutosaveTimeMs > 0)
            text << " (last saved "
                 << juce::Time (guerreroAutosaveTimeMs).formatted ("%H:%M:%S")
                 << ")";
        return text;
    }

    if (! guerreroDocument.hasDocument())
        return "Autosave: no document";
    if (guerreroAutosaveTimeMs > 0)
        return "Autosave: saved "
               + juce::Time (guerreroAutosaveTimeMs).formatted ("%H:%M:%S");
    return "Autosave: unsaved";
}

//==============================================================================
// P0: the canonical composition document's file commands.
//
// These are deliberately separate from the UPIC piece's Save/Open: the
// composition is the authoritative Guerrero document, while the piece is the
// renderable projection. Loading one must never replace or invalidate the
// other, and a failed parse leaves the current composition untouched.
//==============================================================================

void MainComponent::loadGuerreroDocumentWithDialog()
{
    juce::Component::SafePointer<MainComponent> sp (this);

    upic::file_picker::openFile ("Load Guerrero composition",
                                 upic::paths::documentsDirectory(),
                                 "*.json",
        [sp] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

#if UPIC_LAB_WORKSPACE
            // A plain local file has a path worth remembering; a provider
            // URL (Android) stays on the URL path and is not in the list.
            if (upic::isPlainFileURL (url))
                sp->loadGuerreroDocumentFromFile (url.getLocalFile());
            else
                sp->flash ("Guerrero composition not loaded: the file is not a local document");
#else
            juce::String error;
            if (! sp->guerreroDocument.loadFromURL (url, error))
            {
                sp->flash ("Guerrero composition not loaded: " + error);
                return;
            }

            const auto& c = sp->guerreroDocument.composition();
            sp->publishGuerreroSchedule();
            sp->saveGuerreroDocumentAutosave();
            // The workbench (when it is the one that asked) reloads its lists
            // and its status from the document that just arrived; the lab
            // workspace, when it exists, resyncs to the same document.
            sp->guerreroWorkbench.setDocument (&sp->guerreroDocument);
            sp->refreshGuerreroWorkbench();
            sp->refreshLabWorkspaceFromDocument (true);
            sp->updateStatus();
            sp->flash ("Loaded the Guerrero composition: "
                       + juce::String ((int) c.envelopes.size()) + " envelopes, "
                       + juce::String ((int) c.threads.size()) + " threads, "
                       + juce::String ((int) c.events.size()) + " events, "
                       + juce::String ((int) c.masses.size()) + " masses, "
                       + juce::String ((int) c.sections.size()) + " sections");
#endif
        });
}

void MainComponent::importGuerreroStationWithDialog()
{
    upic::file_picker::openFile ("Import 3D Station score",
                               upic::paths::documentsDirectory(), "*.station3d",
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::URL& url)
        {
            if (safe != nullptr && url.isWellFormed())
                safe->importGuerreroStation (url);
        });
}

bool MainComponent::importGuerreroStation (const juce::URL& url)
{
    upic::PickedFile picked;
    juce::String readError;
    if (! upic::readPickedFile (url, picked, (juce::int64) guerrero::kMaxCompositionDocumentBytes, readError))
    {
        flash ("Station import refused: " + readError);
        return false;
    }

    const auto text = picked.file.loadFileAsString().toStdString();
    const auto filename = picked.name.toStdString();
    std::size_t count = 0;
    std::string error;
    const std::string label = "Import station";
    const auto import = [&] (guerrero::Composition& composition, std::string& reason)
    {
        return guerrero::station::importStationScore (text, filename, composition, count, reason);
    };
    bool success = false;
    if (guerreroDocument.hasDocument())
    {
        success = guerreroDocument.editComposition (import, error, label);
    }
    else
    {
        guerrero::Composition composition;
        composition.name = filename;
        composition.tempoMap = {{guerrero::RationalBeatTime {}, 120.0}};
        success = import (composition, error);
        if (success)
            guerreroDocument.setComposition (std::move (composition), label);
    }
    if (! success)
    {
        flash ("Station import refused: " + juce::String (error));
        return false;
    }

    publishGuerreroSchedule();
    saveGuerreroDocumentAutosave();
    guerreroWorkbench.setDocument (&guerreroDocument);
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument();
    updateStatus();
    flash ("Imported " + juce::String ((int) count) + " station events from " + picked.name);
    return true;
}

void MainComponent::saveGuerreroDocumentWithDialog()
{
    juce::Component::SafePointer<MainComponent> sp (this);

    upic::file_picker::saveFile ("Save Guerrero composition",
                                 upic::paths::documentsDirectory(),
                                 "*.json",
        [sp] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            juce::String error;
            if (! sp->guerreroDocument.saveToURL (url, error))
            {
                sp->flash ("Guerrero composition not saved: " + error);
                return;
            }

#if UPIC_LAB_WORKSPACE
            if (upic::isPlainFileURL (url))
                sp->rememberRecentGuerreroDocument (url.getLocalFile());
#endif
            sp->flash ("Saved the Guerrero composition as "
                       + upic::pickedFileName (url));
        });
}

#if UPIC_LAB_WORKSPACE
void MainComponent::loadGuerreroDocumentFromFile (const juce::File& file)
{
    juce::String error;
    if (! guerreroDocument.loadFromURL (juce::URL (file), error))
    {
        flash ("Guerrero composition not loaded: " + error);
        return;
    }

    const auto& c = guerreroDocument.composition();
    publishGuerreroSchedule();
    saveGuerreroDocumentAutosave();
    // The workbench (when it is the one that asked) reloads its lists
    // and its status from the document that just arrived; the lab
    // workspace, when it exists, resyncs to the same document.
    guerreroWorkbench.setDocument (&guerreroDocument);
    refreshGuerreroWorkbench();
    refreshLabWorkspaceFromDocument (true);
    updateStatus();
    rememberRecentGuerreroDocument (file);
    flash ("Loaded the Guerrero composition: "
           + juce::String ((int) c.envelopes.size()) + " envelopes, "
           + juce::String ((int) c.threads.size()) + " threads, "
           + juce::String ((int) c.events.size()) + " events, "
           + juce::String ((int) c.masses.size()) + " masses, "
           + juce::String ((int) c.sections.size()) + " sections");
}

void MainComponent::rememberRecentGuerreroDocument (const juce::File& file)
{
    if (file == juce::File() || ! file.existsAsFile())
        return;

    // The one shared list: the laboratory's Recent documents box and start
    // screen read the same file; refresh them so both surfaces agree.
    auto list = compositionlab::loadRecentDocuments (
        compositionlab::recentDocumentsFile());
    list = compositionlab::rememberRecentDocument (list, file);
    compositionlab::saveRecentDocuments (compositionlab::recentDocumentsFile(),
                                         list);
    refreshRecentGuerreroDocuments();
}

void MainComponent::refreshRecentGuerreroDocuments()
{
    if (labWorkspace != nullptr)
        labWorkspace->labComponent().refreshRecentDocuments();
}

void MainComponent::clearRecentGuerreroDocuments()
{
    compositionlab::saveRecentDocuments (compositionlab::recentDocumentsFile(),
                                         juce::StringArray{});
    refreshRecentGuerreroDocuments();
}
#endif // UPIC_LAB_WORKSPACE

#endif // GUERRERO_INTEGRATION

//==============================================================================
// P2/H9 M1: the workbench shell.
//
// The shell lives inside the same guard as the rest of the integration: the
// workbench is a member of MainComponent, so a build without the engine has
// no workbench to show.
//==============================================================================
#if GUERRERO_INTEGRATION

void MainComponent::showGuerreroWorkbench()
{
#if GUERRERO_INTEGRATION
    // One right-hand sidebar at a time: opening the workbench hides the
    // Performance generator sidebar (and its preview ghost).
    if (generatorSidebarOpen || generatorSidebar.isVisible())
        closeGeneratorSidebar();
#endif
#if UPIC_LAB_WORKSPACE
    // The workbench covers the laboratory: stop any lab audition before its
    // editors open over it.
    if (activeWorkspace == Workspace::lab && labWorkspace != nullptr)
        labWorkspace->stopLabPlayback();
#endif
    guerreroWorkbench.setDocument (&guerreroDocument);

    std::function<void()> refresh = [this] { refreshGuerreroWorkbench(); };

#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
    guerreroWorkbench.onGendynMaterial = [this] (int voice, bool assign)
    {
        const auto error = editGuerreroVoiceMaterial (voice, assign, assign);
        return error.isEmpty() ? describeGuerreroVoiceMaterial (voice) : error;
    };
#endif
    guerreroWorkbench.onDocumentEdited = [this, refresh]
    {
        // A committed edit changes the canonical document: republish the
        // schedule and refresh the shell's status (the stale count is ours).
        // The laboratory, when it exists, reads the same document and resyncs.
        publishGuerreroSchedule();
        saveGuerreroDocumentAutosave();
        refresh();
        refreshLabWorkspaceFromDocument();
        updateStatus();
    };

    // M5: the action bar uses the host's existing commands, never a copy.
    guerreroWorkbench.onProjectThreads = [this, refresh] { projectGuerreroComposition(); refresh(); };
    guerreroWorkbench.onProjectForm    = [this, refresh] { projectGuerreroForm(); refresh(); };
    guerreroWorkbench.onProjectEvents  = [this, refresh] { projectGuerreroEvents(); refresh(); };
    guerreroWorkbench.onRebake         = [this, refresh] { rebakeGuerreroDocument(); refresh(); };
    guerreroWorkbench.onExport         = [this] { showExportInspector(); };

    // M6: the document row. The file commands and the history are the host's;
    // the load runs through the asynchronous picker, so the status is rebuilt
    // when the picker answers (see loadGuerreroDocumentWithDialog).
    guerreroWorkbench.onLoadDocument = [this] { loadGuerreroDocumentWithDialog(); };
    guerreroWorkbench.onSaveDocument = [this] { saveGuerreroDocumentWithDialog(); };
    guerreroWorkbench.onUndoDocument = [this, refresh]
    {
        // The history moves the document, so the lists reload as well as the
        // status. A no-op undo leaves a half-typed editor alone.
        const bool can = guerreroDocument.canUndo();
        undoGuerreroDocument();
        if (can)
            guerreroWorkbench.setDocument (&guerreroDocument);
        refresh();
    };
    guerreroWorkbench.onRedoDocument = [this, refresh]
    {
        const bool can = guerreroDocument.canRedo();
        redoGuerreroDocument();
        if (can)
            guerreroWorkbench.setDocument (&guerreroDocument);
        refresh();
    };
    guerreroWorkbench.onFreezeProjection = [this, refresh]
    {
        freezeGuerreroProjection (! hasFrozenGuerreroArcs());
        refresh();
    };
    guerreroWorkbench.onImportStation = [this] { importGuerreroStationWithDialog(); };
    guerreroWorkbench.onAdoptArcs = [this, refresh] { adoptUnboundGuerreroArcs(); refresh(); };
#if UPIC_LAB_WORKSPACE
    guerreroWorkbench.onOpenInLab = [this] { openLabFromWorkbench(); };
#endif

    refreshGuerreroWorkbench();
    guerreroWorkbench.onClose = [this] { closeGuerreroWorkbench(); };
    workbenchSidebarOpen = true;
    saveSessionSettings();
    guerreroWorkbench.setVisible (true);
    // M40: the workbench docks on the right; the shell reflows into the
    // remaining left area. resized() places both and puts the sidebar on top.
    resized();
    guerreroWorkbench.toFront (true);
    guerreroWorkbench.grabKeyboardFocus();
    raiseCollapseControls();
}

void MainComponent::refreshGuerreroWorkbench()
{
    guerreroWorkbench.setStatus (upic::GuerreroWorkbench::statusFor (
        guerreroDocument, staleGuerreroArcCount(), hasFrozenGuerreroArcs(),
        guerreroAutosaveStatusText()));
}

void MainComponent::closeGuerreroWorkbench()
{
    guerreroWorkbench.setVisible (false);
    workbenchSplitter.setVisible (false);
    workbenchSidebarOpen = false;
    saveSessionSettings();
    // Restore the shell (and the lab, if it is active) to the full window.
    resized();
#if UPIC_LAB_WORKSPACE
    // The workbench is opened above the lab workspace; closing it reveals
    // the lab again and gives it the keyboard focus back.
    if (activeWorkspace == Workspace::lab && labWorkspace != nullptr)
    {
        labWorkspace->toFront (false);
        labWorkspace->labComponent().grabKeyboardFocus();
    }
#endif
}

void MainComponent::bringLabToWorkbench()
{
#if UPIC_LAB_WORKSPACE
    // W6: the lab document is already the shared canonical document, so the
    // handoff only opens (or raises) the workbench on the same history.
    showGuerreroWorkbench();
#endif
}

void MainComponent::openLabFromWorkbench()
{
#if UPIC_LAB_WORKSPACE
    // W6: the other direction of the handoff. Closing the workbench returns to
    // the lab instance behind it; if the performance workspace was active, the
    // lab is created/reused over the same document without a file round-trip.
    if (guerreroWorkbench.isVisible())
        closeGuerreroWorkbench();
    showLabWorkspace();
    if (labWorkspace != nullptr)
    {
        labWorkspace->labComponent().refreshFromDocument();
        labWorkspace->labComponent().grabKeyboardFocus();
    }
#endif
}

#if UPIC_LAB_WORKSPACE
void MainComponent::refreshLabVoiceMaterial()
{
    if (labWorkspace != nullptr)
        labWorkspace->labComponent().refreshHostVoiceMaterial();
}
#endif

void MainComponent::refreshLabWorkspaceFromDocument (bool reopenStation)
{
#if UPIC_LAB_WORKSPACE
    if (labWorkspace != nullptr)
    {
        // A host-side edit, undo/redo or load ends any lab audition.
        labWorkspace->stopLabPlayback();
        labWorkspace->labComponent().refreshFromDocument (reopenStation);
    }
#else
    juce::ignoreUnused (reopenStation);
#endif
}

#if UPIC_LAB_WORKSPACE
bool MainComponent::isLabWorkspaceActive() const
{
    return activeWorkspace == Workspace::lab;
}

void MainComponent::refreshWorkspaceButtons()
{
    workspacePerfBtn.setToggleState (activeWorkspace == Workspace::performance,
                                     juce::dontSendNotification);
    workspaceLabBtn.setToggleState (activeWorkspace == Workspace::lab,
                                    juce::dontSendNotification);
    if (labWorkspace != nullptr)
        labWorkspace->setActiveWorkspace (activeWorkspace == Workspace::lab);
}

void MainComponent::closeHostOverlaysForLab()
{
    // The lab is an opaque full-window workspace, so the host's floating
    // tool surfaces and modal overlays must not be left half-open above or
    // below it. Close each the way its own close button does. The workbench
    // is not closed here: it opens above the lab from the common File menu
    // and closes by its own button.
    closeAudioSettings();
    closeSettings();
    closeClearWarning();
    closeFreqTableEditor();
    closeAmpTableEditor();
    closeGroupPanel();
    closeSequencePanel();
    closePerformanceView();
    closeChannelPanel();
    if (sampleExtractPanel != nullptr)
        closeSampleExtractPanel();
    if (hintsDrawer.isVisible())
        hintsDrawer.onDismiss();
}

// Lab layout fix: while the lab workspace covers the shell, the shell's 3-dot
// overflow buttons must stay hidden - a resize re-runs the Performance layout
// and would otherwise raise them above the lab.
void MainComponent::hideHostOverflowForLab()
{
    for (auto& b : bandOverflowBtns)
        if (b != nullptr)
            b->setVisible (false);
    tabOverflowBtn.setVisible (false);
    wavePresetOverflowBtn.setVisible (false);
    envPresetOverflowBtn.setVisible (false);
}

void MainComponent::showLabWorkspace()
{
    if (activeWorkspace == Workspace::lab)
    {
        refreshWorkspaceButtons();
        return;
    }

    // One audio owner and one playing surface: entering the lab stops the
    // host transport. The host audio host stays alive underneath.
    if (transportActive() || transportStopping())
        stopPlayback();

    closeHostOverlaysForLab();

    // The lab is an opaque full-window workspace; hide the Performance
    // generator sidebar while keeping its remembered open state so returning
    // to Performance restores the docked sidebar.
#if GUERRERO_INTEGRATION
    if (generatorSidebar.isVisible())
    {
        generatorSidebar.setVisible (false);
        generatorSplitter.setVisible (false);
    }
#endif

    if (labWorkspace == nullptr)
    {
        // Lazily created on first entry and reused afterwards. It reads the
        // host's shared canonical document and history, never a copy.
        labWorkspace = std::make_unique<LabWorkspace>();
        ++labWorkspaceCreatedCount;
        labWorkspace->setDocument (&guerreroDocument);
        labWorkspace->onShowFileMenu = [this] (juce::Component* target)
        {
            showFileMenu (target);
        };
        labWorkspace->onShowPerformance = [this] { showPerformanceWorkspace(); };
        labWorkspace->onShowWorkbench = [this] { bringLabToWorkbench(); };
        // Phase 4: lab Play/Stop is served by the host's own audio callback;
        // the lab never constructs a second audio device here.
        auto& labUi = labWorkspace->labComponent();
        labUi.setHostVoiceMaterials ([this] (int voice) { return describeGuerreroVoiceMaterial (voice); },
                                     [this] (int voice, bool capture) { return editGuerreroVoiceMaterial (voice, capture); });
        labUi.setUpicProjectionLossPreview ([this] (const guerrero::Composition& composition)
        {
            const auto& page = curPage();
            auto projected = upic::projectCompositionEvents (
                composition, page.durationSec, std::nullopt, remainingPageArcs (page.arcs.size()));
            return compositionlab::UpicProjectionLossPreview {currentPage + 1, std::move (projected.lossItems)};
        });
        labUi.onCompositionTreeSelection = [this] (const auto& events)
        {
            std::set<std::pair<bool, std::uint64_t>> selectedEvents;
            for (const auto& event : events)
                selectedEvents.emplace (event.secondLayer, event.id);
            const auto identity = guerreroDocument.identity();
            std::vector<int> selectedArcs;
            for (const auto& arc : curPage().arcs)
            {
                const auto& binding = arc.documentBinding;
                if (binding.bound && binding.documentIdentity == identity
                    && binding.projection == (int) upic::GuerreroProjectionKind::events
                    && selectedEvents.count ({binding.sourceIsSecondLayer, binding.sourceEventId}) != 0)
                    selectedArcs.push_back (arc.id);
            }
            score.setSelectedArcs (selectedArcs);
            document.selection().arcSelection = selectedArcs;
            document.selection().arc = selectedArcs.empty() ? -1 : selectedArcs.front();
            if (arcListDirty)
                rebuildArcList();
            arcListPanel.setSelectedArcs (currentPage, selectedArcs);
        };
        labUi.onPlayRequested = [this] { toggleLabPlayback(); };
        labUi.onAuditionRequested = [this] (const guerrero::Composition& audition,
                                           guerrero::OfflineRenderTimbre timbre, bool repeat)
        {
            startLabPlayback (&audition, timbre, repeat);
            return labPlaybackError;
        };
        labUi.onStopRequested = [this] { stopLabPlayback(); };
        labUi.onSeekRequested = [this] (double fraction) { seekLabPlayback (fraction); };
        labUi.onPlaybackState = [this]
        {
            CompositionLabComponent::PlaybackStatus state;
            state.playing = labPlaybackIsPlaying();
            state.positionSeconds =
                labPlaybackPositionSeconds.load (std::memory_order_relaxed);
            state.lengthSeconds =
                labPlaybackLengthSeconds.load (std::memory_order_relaxed);
            state.error = labPlaybackError;
            return state;
        };
        labWorkspace->onDocumentEdited = [this]
        {
            // The lab already updated its own views; the host republishes
            // the schedule and refreshes the workbench and status.
            publishGuerreroSchedule();
            saveGuerreroDocumentAutosave();
            refreshGuerreroWorkbench();
            updateStatus();
        };
        addChildComponent (*labWorkspace);
    }

    activeWorkspace = Workspace::lab;
    hideHostOverflowForLab();
    refreshWorkspaceButtons();
    labWorkspace->setBounds (shellContentBounds());
    labWorkspace->setVisible (true);
    labWorkspace->setActiveWorkspace (true);
    // Above every host surface, including the hints drawer; the workbench
    // opens above the lab when asked from the File menu.
    labWorkspace->toFront (true);
    // W6: the workbench stays above the lab (in sheet mode it covers the whole
    // window) when the lab is raised again.
    if (guerreroWorkbench.isVisible())
        guerreroWorkbench.toFront (false);
    labWorkspace->labComponent().refreshFromDocument();
    labWorkspace->labComponent().grabKeyboardFocus();
    repaint();
}

void MainComponent::showPerformanceWorkspace()
{
    if (activeWorkspace != Workspace::lab)
    {
        refreshWorkspaceButtons();
        return;
    }

    if (labWorkspace != nullptr)
    {
        labWorkspace->stopLabPlayback();
        labWorkspace->setVisible (false);
    }

    activeWorkspace = Workspace::performance;
    refreshWorkspaceButtons();
#if GUERRERO_INTEGRATION
    // Returning to Performance restores a generator sidebar that was open
    // before the lab covered the shell.
    if (generatorSidebarOpen && ! generatorSidebar.isVisible())
    {
        generatorSidebar.setVisible (true);
        generatorSplitter.setVisible (true);
        generatorSidebar.setPageDuration (curPage().durationSec);
        refreshGeneratorPreview();
    }
#endif
    // Leaving the lab refreshes the host status and the workbench from the
    // shared document (every lab edit already republished the schedule).
    refreshGuerreroWorkbench();
    updateStatus();
    resized();
    repaint();
    grabKeyboardFocus();
}
#endif // UPIC_LAB_WORKSPACE

#endif // GUERRERO_INTEGRATION
