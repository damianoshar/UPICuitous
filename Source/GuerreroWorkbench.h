#pragma once

//==============================================================================
// P2/H9 M1: the Guerrero workbench shell.
//
// The workbench edits the canonical Guerrero document, not the arc projection.
// M1 is the shell only: the document header (identity, revision), the five
// tabs, the inspector/status line and the stale-projection count. The tabs are
// placeholders until their milestones (Geometry/Rhythm M2, Voices/Masses M3,
// Form/provenance M4, projections/export M5).
//
// The component holds no model: the owner sets the status before showing it and
// receives the close request through `onClose`, the same way the app's other
// overlays work.
//==============================================================================

#if GUERRERO_INTEGRATION

#include <JuceHeader.h>

#include "GuerreroDocument.h"

#include <functional>

namespace upic
{
    class GuerreroWorkbench : public juce::Component
    {
    public:
        static constexpr int kTabCount = 5;

        static const char* tabName (int index) noexcept;

        struct Status
        {
            juce::String document;
            juce::String projection;
        };

        // The two status lines, built from the document and the page's stale
        // arc count. Pure, so the self-test checks the text without a window.
        static Status statusFor (const GuerreroDocument& document, int staleArcs);

        GuerreroWorkbench();

        void setStatus (Status newStatus);
        Status getStatus() const { return status; }
        juce::String statusText() const;

        void setTab (int index);
        int getTab() const noexcept { return currentTab; }

        std::function<void()> onClose;

        void paint (juce::Graphics& g) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress& key) override;

    private:
        juce::Label title;
        juce::TextButton tabs[kTabCount];
        juce::Label placeholder;
        juce::Label documentLine, projectionLine;
        juce::TextButton closeButton;

        Status status;
        int currentTab = 0;
    };
}

#endif // GUERRERO_INTEGRATION
