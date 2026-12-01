#include "MainComponent.h"

#if GUERRERO_INTEGRATION

#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"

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
