#include "GuerreroDocument.h"

#if GUERRERO_INTEGRATION

#include "guerrero/core/CompositionIO.h"

#include "PickedFile.h"

namespace upic
{
    void GuerreroDocument::setComposition (guerrero::Composition value)
    {
        commit (std::move (value));
    }

    void GuerreroDocument::clear() noexcept
    {
        document = {};
        loaded = false;
        history.clear();
        historyIndex = 0;
        currentRevision = 0;
    }

    void GuerreroDocument::commit (guerrero::Composition value)
    {
        if (history.empty())
        {
            history.push_back ({ document, currentRevision, loaded });
            historyIndex = 0;
        }

        // A new commit after an undo discards the redo branch.
        if (historyIndex + 1 < history.size())
            history.resize (historyIndex + 1);

        document = std::move (value);
        loaded = true;
        ++currentRevision;

        history.push_back ({ document, currentRevision, loaded });
        historyIndex = history.size() - 1;

        if (history.size() > kMaxHistory)
        {
            const std::size_t excess = history.size() - kMaxHistory;
            history.erase (history.begin(), history.begin() + (std::ptrdiff_t) excess);
            historyIndex = historyIndex >= excess ? historyIndex - excess : 0;
        }
    }

    bool GuerreroDocument::undo()
    {
        if (historyIndex == 0)
            return false;

        --historyIndex;
        const auto& entry = history[historyIndex];
        document = entry.composition;
        loaded = entry.loaded;
        currentRevision = entry.revision;
        return true;
    }

    bool GuerreroDocument::redo()
    {
        if (history.empty() || historyIndex + 1 >= history.size())
            return false;

        ++historyIndex;
        const auto& entry = history[historyIndex];
        document = entry.composition;
        loaded = entry.loaded;
        currentRevision = entry.revision;
        return true;
    }

    bool GuerreroDocument::loadFromText (const juce::String& text, juce::String& error)
    {
        const auto result = guerrero::loadComposition (text.toStdString());
        if (! result.success)
        {
            error = juce::String (result.error);
            return false;
        }

        commit (result.composition);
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
