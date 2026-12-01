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

#include <utility>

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
        void setComposition (guerrero::Composition value)
        {
            document = std::move (value);
            loaded = true;
        }

        void clear() noexcept
        {
            document = {};
            loaded = false;
        }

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
        guerrero::Composition document;
        bool loaded = false;
    };
}

#endif // GUERRERO_INTEGRATION
