#include "MainComponent.h"

#if GUERRERO_INTEGRATION

#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"
#include "GuerreroProjection.h"

//==============================================================================
// P0.2b: the message-thread half of the audio handoff.
//
// The composition is built into a bounded command stream once, here, and the
// immutable snapshot is published through the same handover the model uses.
// The audio thread never builds, allocates or parses.
//==============================================================================

void MainComponent::publishGuerreroSchedule()
{
    auto* snapshot = new upic::GuerreroScheduleSnapshot();
    snapshot->generation = ++guerreroScheduleGeneration;

    // The first material-routing slice: every Guerrero event uses the host's
    // current draw voice. Per-voice assignment and Sample/PM routing follow.
    snapshot->material.waveformId = document.selection().wave;
    snapshot->material.envelopeId = document.selection().envelope;
    snapshot->material.mode = drawMatMode;
    snapshot->material.sampleId = drawSampleId;
    snapshot->material.refFreq = drawRef;
    snapshot->material.pmRatio = pmRatioSlider.getValue();
    snapshot->material.pmIndex = pmIndexSlider.getValue();
    snapshot->material.pmFeedback = pmFeedbackSlider.getValue();
    snapshot->material.pmOps =
        upic::phase_modulation::opsCountForItemId (pmOpsBox.getSelectedId());

    snapshot->voiceMaterials.reserve (guerreroVoiceMaterials.size());
    for (const auto& entry : guerreroVoiceMaterials)
        snapshot->voiceMaterials.push_back ({ entry.first, entry.second });

    if (guerreroDocument.hasDocument())
    {
        upic::GuerreroScheduleOptions options;
        options.sampleRate = audioSampleRate();

        auto built = upic::buildGuerreroSchedule (guerreroDocument.composition(),
                                                  options);
        if (built.success)
        {
            snapshot->commands = std::move (built.commands);
        }
        else
        {
            flash ("Guerrero schedule: " + juce::String (built.error));
        }
    }

    guerreroSchedulePublisher.publish (snapshot);
}

void MainComponent::setGuerreroCompositionForTest (guerrero::Composition value)
{
    guerreroDocument.setComposition (std::move (value));
    publishGuerreroSchedule();
}

void MainComponent::setGuerreroVoiceMaterialForTest (
    std::int64_t voiceId, const upic::GuerreroHostMaterial& material)
{
    guerreroVoiceMaterials[voiceId] = material;
    publishGuerreroSchedule();
}

void MainComponent::projectGuerreroComposition()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    const auto projected = upic::projectCompositionThreads (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
    {
        flash ("Guerrero projection: " + juce::String (projected.error));
        return;
    }

    const int added = insertGuerreroArcs (projected.arcs,
                                          "Project the Guerrero composition");

    if (added > 0 && projected.skipped > 0)
        flash ("Projected " + juce::String (added) + " Guerrero threads; "
               + juce::String ((int) projected.skipped)
               + " did not fit the page");
}

int MainComponent::projectGuerreroCompositionForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    const auto projected = upic::projectCompositionThreads (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
        return -1;

    return insertGuerreroArcs (projected.arcs,
                               "Project the Guerrero composition");
}

void MainComponent::projectGuerreroForm()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    const auto projected = upic::projectCompositionForm (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
    {
        flash ("Guerrero form projection: " + juce::String (projected.error));
        return;
    }

    const int added = insertGuerreroArcs (projected.arcs,
                                          "Project the Guerrero form");

    if (added > 0 && projected.skipped > 0)
        flash ("Projected " + juce::String (added) + " realized parts; "
               + juce::String ((int) projected.skipped)
               + " did not fit the page");
}

int MainComponent::projectGuerreroFormForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    const auto projected = upic::projectCompositionForm (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
        return -1;

    return insertGuerreroArcs (projected.arcs,
                               "Project the Guerrero form");
}

void MainComponent::projectGuerreroEvents()
{
    if (! guerreroDocument.hasDocument())
    {
        flash ("Load a Guerrero composition first");
        return;
    }

    const auto projected = upic::projectCompositionEvents (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
    {
        flash ("Guerrero event projection: " + juce::String (projected.error));
        return;
    }

    const int added = insertGuerreroArcs (
        projected.arcs, "Project the Guerrero events (approximate)");

    if (added > 0)
    {
        juce::String message = "Projected " + juce::String (added) + " note arcs";
        if (projected.rests > 0)
            message += "; " + juce::String ((int) projected.rests) + " rests omitted";
        if (projected.skipped > 0)
            message += "; " + juce::String ((int) projected.skipped) + " did not fit";
        message += " (arcs cannot represent note-off/rest semantics)";
        flash (message);
    }
}

int MainComponent::projectGuerreroEventsForTest()
{
    if (! guerreroDocument.hasDocument())
        return -1;

    const auto projected = upic::projectCompositionEvents (
        guerreroDocument.composition(), curPage().durationSec);

    if (! projected.success)
        return -1;

    return insertGuerreroArcs (
        projected.arcs, "Project the Guerrero events (approximate)");
}

void MainComponent::undoGuerreroDocument()
{
    if (! guerreroDocument.undo())
    {
        flash ("No Guerrero document change to undo");
        return;
    }

    publishGuerreroSchedule();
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
    flash ("Guerrero document revision "
           + juce::String ((int) guerreroDocument.revision()));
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
            if (sp == nullptr)
                return;

            juce::String error;
            if (! sp->guerreroDocument.loadFromURL (url, error))
            {
                sp->flash ("Guerrero composition not loaded: " + error);
                return;
            }

            const auto& c = sp->guerreroDocument.composition();
            sp->publishGuerreroSchedule();
            sp->flash ("Loaded the Guerrero composition: "
                       + juce::String ((int) c.envelopes.size()) + " envelopes, "
                       + juce::String ((int) c.threads.size()) + " threads, "
                       + juce::String ((int) c.events.size()) + " events, "
                       + juce::String ((int) c.masses.size()) + " masses, "
                       + juce::String ((int) c.sections.size()) + " sections");
        });
}

void MainComponent::saveGuerreroDocumentWithDialog()
{
    juce::Component::SafePointer<MainComponent> sp (this);

    upic::file_picker::saveFile ("Save Guerrero composition",
                                 upic::paths::documentsDirectory(),
                                 "*.json",
        [sp] (const juce::URL& url)
        {
            if (sp == nullptr)
                return;

            juce::String error;
            if (! sp->guerreroDocument.saveToURL (url, error))
            {
                sp->flash ("Guerrero composition not saved: " + error);
                return;
            }

            sp->flash ("Saved the Guerrero composition as "
                       + upic::pickedFileName (url));
        });
}

#endif // GUERRERO_INTEGRATION
