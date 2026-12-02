#pragma once

//==============================================================================
// P0: the canonical Guerrero composition document.
//
// The host's UPIC piece is a renderable projection (pages, arcs, materials).
// The Guerrero `Composition` is the authoritative musical document: envelopes,
// seeds, threads, exact events, masses, formal sections and provenance. This
// wrapper owns that document on the message thread and loads/saves it through
// the engine's V7 JSON codec.
//
// It is deliberately NOT embedded in `.upic.json` yet: the proposals keep the
// canonical document independent of the host projection, and a failed load
// must leave the previous document untouched. Projection of the loaded
// composition into arcs/events is the next P0 step, not this one.
//
// The class is only compiled when the Guerrero engine is integrated. A build
// without the engine has no canonical document and no menu entries for it.

#if GUERRERO_INTEGRATION

#include <JuceHeader.h>

#include "guerrero/core/Types.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace upic
{
    class GuerreroDocument
    {
    public:
        bool hasDocument() const noexcept { return loaded; }

        const guerrero::Composition& composition() const noexcept { return document; }
        guerrero::Composition& composition() noexcept { return document; }

        // Replace the document without touching the file system. Used by tests
        // and by the future composition commands (A3/A4/A5/A6).
        void setComposition (guerrero::Composition value);

        void clear() noexcept;

        // Document-level history. One commit is one revision; undo/redo restore
        // the exact composition and its revision number. The history is bounded
        // so a long editing session cannot grow without limit.
        bool canUndo() const noexcept { return historyIndex > 0; }
        bool canRedo() const noexcept
        {
            return ! history.empty() && historyIndex + 1 < history.size();
        }
        bool undo();
        bool redo();
        std::uint64_t revision() const noexcept { return currentRevision; }

        // Edit a copy and commit only when `edit` returns true AND the result
        // validates. One revision and one history entry on success; on failure
        // the document, the revision and the history are untouched.
        bool editComposition (const std::function<bool (guerrero::Composition&, std::string&)>& edit,
                              std::string& error);

        // The document's identity: a hash of its CONTENT. Two documents with
        // the same content have the same identity, so a projection stays
        // fresh across an undo (which brings the earlier content back) and
        // goes stale only when the content really changed. 0 means "the
        // identity could not be computed" - nothing can be said then.
        std::uint64_t identity() const noexcept { return currentIdentity; }

        // Atomic in the sense that matters: the current document is replaced
        // only when the engine accepts the text. A malformed or unsupported
        // document leaves the previous composition (and `hasDocument`) as it
        // was.
        bool loadFromText (const juce::String& text, juce::String& error);
        bool saveToText (juce::String& text, juce::String& error) const;

        // The same two operations through the picked-file layer, so a local
        // file and an Android document-provider URL both work.
        bool loadFromURL (const juce::URL& url, juce::String& error);
        bool saveToURL (const juce::URL& url, juce::String& error) const;

    private:
        struct Entry
        {
            guerrero::Composition composition;
            std::uint64_t revision = 0;
            std::uint64_t identity = 0;
            bool loaded = false;
        };

        void commit (guerrero::Composition value);

        guerrero::Composition document;
        bool loaded = false;

        static constexpr std::size_t kMaxHistory = 32;
        std::vector<Entry> history;
        std::size_t historyIndex = 0;
        std::uint64_t currentRevision = 0;
        std::uint64_t currentIdentity = 0;
    };
}

#endif // GUERRERO_INTEGRATION
