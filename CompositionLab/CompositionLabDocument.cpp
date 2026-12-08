#include "CompositionLabDocument.h"

#include "guerrero/core/CompositionIO.h"

#include <algorithm>
#include <set>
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

juce::String describeScore (const guerrero::Composition& composition)
{
    juce::String text;
    text << "events: " << static_cast<int> (composition.events.size()) << "\n";

    std::set<int> voices;
    bool havePitch = false;
    int low = 0;
    int high = 0;
    double end = 0.0;
    for (const auto& event : composition.events)
    {
        voices.insert (static_cast<int> (event.voiceId));
        end = std::max (end, event.startTime.toDouble() + event.duration.toDouble());
        if (event.pitch.has_value())
        {
            if (! havePitch)
            {
                low = high = event.pitch->value;
                havePitch = true;
            }
            else
            {
                low = std::min (low, event.pitch->value);
                high = std::max (high, event.pitch->value);
            }
        }
    }
    text << "voices: " << static_cast<int> (voices.size()) << "\n";

    if (end <= 0.0)
        end = 4.0;

    double t = 0.0;
    int measures = 0;
    while (t < end && measures < 100000)
    {
        ++measures;
        const auto meter = composition.meterForMeasure (static_cast<std::uint32_t> (measures - 1));
        t += 4.0 * static_cast<double> (meter.numerator)
             / static_cast<double> (meter.denominator);
    }
    text << "measures: " << measures << "\n";
    text << "masses: " << static_cast<int> (composition.masses.size()) << "\n";
    text << "sections: " << static_cast<int> (composition.sections.size()) << "\n";
    text << "meters: " << static_cast<int> (composition.meters.size()) << "\n";
    text << "phrases: " << static_cast<int> (composition.phrases.size()) << "\n";
    text << "segmentations: " << static_cast<int> (composition.segmentations.size())
         << "\n";
    text << "second layer: " << static_cast<int> (composition.secondLayer.size())
         << "\n";
    text << "rhythm grids: " << static_cast<int> (composition.rhythmGrids.size())
         << "\n";
    text << "beats: " << juce::String (end, 3) << "\n";
    text << "pitch range: "
         << (havePitch ? juce::String (low) + ".." + juce::String (high)
                       : juce::String ("none"));
    return text;
}
