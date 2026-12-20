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
        // and by the composition commands. `label` names the operation in the
        // shared history (the workbench does not display labels; the lab does).
        void setComposition (guerrero::Composition value,
                             const std::string& label = {});

        void clear() noexcept;

        // Document-level history. One commit is one revision; undo/redo restore
        // the exact composition and its revision number. The history is bounded
        // so a long editing session cannot grow without limit: at most
        // kMaxUndoEntries undo steps (the composition laboratory's limit).
        bool canUndo() const noexcept { return historyIndex > 0; }
        bool canRedo() const noexcept
        {
            return ! history.empty() && historyIndex + 1 < history.size();
        }
        bool undo();
        bool redo();
        // The same two operations, also reporting the label of the change that
        // was undone or redone (empty when the change carried no label).
        bool undo (std::string& label);
        bool redo (std::string& label);
        std::size_t undoCount() const noexcept { return historyIndex; }
        std::size_t redoCount() const noexcept
        {
            return history.empty() ? 0 : history.size() - 1 - historyIndex;
        }
        // The label of the change the next undo/redo would move across.
        std::string nextUndoLabel() const;
        std::string nextRedoLabel() const;
        std::uint64_t revision() const noexcept { return currentRevision; }

        // Edit a copy and commit only when `edit` returns true AND the result
        // validates. One revision and one history entry on success; on failure
        // the document, the revision and the history are untouched.
        bool editComposition (const std::function<bool (guerrero::Composition&, std::string&)>& edit,
                              std::string& error,
                              const std::string& label = {});

        // Commit the current `composition()` - which a panel command changed
        // in place - as one labelled revision, provided the engine accepts it.
        // On failure the last committed composition is put back, so a refused
        // edit leaves the document, the revision and the history as they were.
        bool commitEdited (const std::string& label, std::string& error);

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
        bool loadFromText (const juce::String& text, juce::String& error,
                           const std::string& label = {});
        bool saveToText (juce::String& text, juce::String& error) const;

        // The same two operations through the picked-file layer, so a local
        // file and an Android document-provider URL both work.
        bool loadFromURL (const juce::URL& url, juce::String& error,
                          const std::string& label = {});
        bool saveToURL (const juce::URL& url, juce::String& error) const;

    private:
        struct Entry
        {
            guerrero::Composition composition;
            std::uint64_t revision = 0;
            std::uint64_t identity = 0;
            bool loaded = false;
            // Names the operation that produced this state. The first entry's
            // label is never undone; undo/redo labels read the state they move
            // across.
            std::string label;
        };

        void commit (guerrero::Composition value, const std::string& label);

        guerrero::Composition document;
        bool loaded = false;

        static constexpr std::size_t kMaxUndoEntries = 40;
        static constexpr std::size_t kMaxHistory = kMaxUndoEntries + 1;
        std::vector<Entry> history;
        std::size_t historyIndex = 0;
        std::uint64_t currentRevision = 0;
        std::uint64_t currentIdentity = 0;
    };
}

#endif // GUERRERO_INTEGRATION
