#include "GuerreroDocument.h"

#if GUERRERO_INTEGRATION

#include "guerrero/core/CompositionIO.h"

#include "PickedFile.h"

namespace upic
{
    bool GuerreroDocument::loadFromText (const juce::String& text, juce::String& error)
    {
        const auto result = guerrero::loadComposition (text.toStdString());
        if (! result.success)
        {
            error = juce::String (result.error);
            return false;
        }

        document = result.composition;
        loaded = true;
        error.clear();
        return true;
    }

    bool GuerreroDocument::saveToText (juce::String& text, juce::String& error) const
    {
        text.clear();

        if (! loaded)
        {
            error = "There is no Guerrero composition to save";
            return false;
        }

        const auto result = guerrero::saveComposition (document);
        if (! result.success)
        {
            error = juce::String (result.error);
            return false;
        }

        text = juce::String::fromUTF8 (result.text.c_str(), (int) result.text.size());
        error.clear();
        return true;
    }

    bool GuerreroDocument::loadFromURL (const juce::URL& url, juce::String& error)
    {
        PickedFile picked;
        if (! readPickedFile (url, picked,
                              (juce::int64) guerrero::kMaxCompositionDocumentBytes,
                              error))
            return false;

        const auto text = picked.file.loadFileAsString();
        picked.release();
        return loadFromText (text, error);
    }

    bool GuerreroDocument::saveToURL (const juce::URL& url, juce::String& error) const
    {
        juce::String text;
        if (! saveToText (text, error))
            return false;

        return writePickedBytes (url, text.toRawUTF8(),
                                 (size_t) text.getNumBytesAsUTF8(), error);
    }
}

#endif // GUERRERO_INTEGRATION
