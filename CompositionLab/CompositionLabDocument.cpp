#include "CompositionLabDocument.h"

#include "guerrero/core/CompositionIO.h"

#include <string>

bool loadDocumentFile (const juce::File& file,
                       guerrero::Composition& out,
                       juce::String& error)
{
    error.clear();

    if (! file.existsAsFile())
    {
        error = "the file does not exist: " + file.getFullPathName();
        return false;
    }

    const auto text = file.loadFileAsString();
    if (text.isEmpty())
    {
        error = "the file is empty";
        return false;
    }

    const auto loaded = guerrero::loadComposition (text.toStdString());
    if (! loaded.success)
    {
        error = juce::String (loaded.error);
        return false;
    }

    out = loaded.composition;
    return true;
}

juce::String describeDocument (const guerrero::Composition& composition)
{
    juce::String text;
    text << "name: " << juce::String (composition.name) << "\n"
         << "version: " << static_cast<int> (composition.version) << "\n"
         << "envelopes: " << static_cast<int> (composition.envelopes.size()) << "\n"
         << "seeds: " << static_cast<int> (composition.seeds.size()) << "\n"
         << "threads: " << static_cast<int> (composition.threads.size()) << "\n"
         << "events: " << static_cast<int> (composition.events.size()) << "\n"
         << "masses: " << static_cast<int> (composition.masses.size()) << "\n"
         << "sections: " << static_cast<int> (composition.sections.size()) << "\n"
         << "tempo markers: " << static_cast<int> (composition.tempoMap.size());
    return text;
}
