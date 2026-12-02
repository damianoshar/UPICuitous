#include "GuerreroWorkbench.h"

#if GUERRERO_INTEGRATION

#include "CardTheme.h"
#include "TypeTheme.h"

namespace upic
{
    const char* GuerreroWorkbench::tabName (int index) noexcept
    {
        static const char* const names[kTabCount] =
            { "Geometry", "Rhythm", "Voices", "Masses", "Form" };

        return (index >= 0 && index < kTabCount) ? names[index] : "";
    }

    GuerreroWorkbench::Status GuerreroWorkbench::statusFor (const GuerreroDocument& document,
                                                           int staleArcs)
    {
        Status s;

        if (! document.hasDocument())
        {
            s.document = "Document: no Guerrero composition loaded "
                         "(File > Load Guerrero composition...)";
        }
        else
        {
            const auto& c = document.composition();
            s.document = "Document: " + juce::String ((int) c.envelopes.size()) + " envelope(s), "
                       + juce::String ((int) c.seeds.size()) + " seed(s), "
                       + juce::String ((int) c.threads.size()) + " thread(s), "
                       + juce::String ((int) c.events.size()) + " event(s), "
                       + juce::String ((int) c.masses.size()) + " mass(es), "
                       + juce::String ((int) c.sections.size()) + " section(s)"
                       + " | revision " + juce::String ((juce::int64) document.revision())
                       + " | identity " + juce::String (document.identity());
        }

        s.projection = staleArcs > 0
            ? "Projection: " + juce::String (staleArcs)
              + " stale arc(s) - re-bake from the File menu"
            : "Projection: no stale arcs on this page";

        return s;
    }

    GuerreroWorkbench::GuerreroWorkbench()
    {
        title.setText ("Guerrero workbench", juce::dontSendNotification);
        title.setFont (upic::type_theme::font (upic::type_theme::look().warningTitle));
        title.setColour (juce::Label::textColourId, juce::Colour (0xffe8e8f0));
        addAndMakeVisible (title);

        for (int i = 0; i < kTabCount; ++i)
        {
            tabs[i].setButtonText (tabName (i));
            tabs[i].setClickingTogglesState (true);
            tabs[i].setRadioGroupId (0x6775a1);
            tabs[i].onClick = [this, i] { setTab (i); };
            addAndMakeVisible (tabs[i]);
        }

        placeholder.setJustificationType (juce::Justification::centred);
        placeholder.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        placeholder.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8b4));
        addAndMakeVisible (placeholder);

        documentLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        documentLine.setColour (juce::Label::textColourId, juce::Colour (0xffc8c8d0));
        addAndMakeVisible (documentLine);

        projectionLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        projectionLine.setColour (juce::Label::textColourId, juce::Colour (0xffc8c8d0));
        addAndMakeVisible (projectionLine);

        closeButton.setButtonText ("Close");
        closeButton.onClick = [this] { if (onClose != nullptr) onClose(); };
        addAndMakeVisible (closeButton);

        setWantsKeyboardFocus (true);
        setTab (0);
    }

    void GuerreroWorkbench::setStatus (Status newStatus)
    {
        status = std::move (newStatus);
        documentLine.setText (status.document, juce::dontSendNotification);
        projectionLine.setText (status.projection, juce::dontSendNotification);
    }

    juce::String GuerreroWorkbench::statusText() const
    {
        return status.document + "\n" + status.projection;
    }

    void GuerreroWorkbench::setTab (int index)
    {
        if (index < 0 || index >= kTabCount)
            return;

        currentTab = index;
        for (int i = 0; i < kTabCount; ++i)
            tabs[i].setToggleState (i == index, juce::dontSendNotification);

        static const char* const planned[kTabCount] =
        {
            "Geometry - the A1/A2 curves and the generator (planned: M2)",
            "Rhythm - the A4 grid, yacente, resultant and material previews (planned: M2)",
            "Voices - A3 transforms and send-to-voices (planned: M3)",
            "Masses - A5 references, scaling and the realisation preview (planned: M3)",
            "Form - the A6 plan, sections, textures and provenance (planned: M4)"
        };
        placeholder.setText (planned[index], juce::dontSendNotification);
    }

    void GuerreroWorkbench::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colour (0xdd0e0e12));

        const auto panel = getLocalBounds().reduced (24);
        g.setColour (juce::Colour (0xff1c1c22));
        g.fillRoundedRectangle (panel.toFloat(), 8.0f);
        g.setColour (juce::Colour (0xff44444e));
        g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    void GuerreroWorkbench::resized()
    {
        auto panel = getLocalBounds().reduced (24);
        panel.reduce (12, 10);

        auto header = panel.removeFromTop (34);
        closeButton.setBounds (header.removeFromRight (88).reduced (0, 4));
        title.setBounds (header);

        auto row = panel.removeFromTop (32);
        const int tabWidth = juce::jmin (130, row.getWidth() / kTabCount);
        for (auto& t : tabs)
            t.setBounds (row.removeFromLeft (tabWidth).reduced (2, 2));

        panel.removeFromTop (8);

        auto statusArea = panel.removeFromBottom (50);
        documentLine.setBounds (statusArea.removeFromTop (24));
        projectionLine.setBounds (statusArea);

        placeholder.setBounds (panel.reduced (12));
    }

    bool GuerreroWorkbench::keyPressed (const juce::KeyPress& key)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && onClose != nullptr)
        {
            onClose();
            return true;
        }
        return false;
    }
}

#endif // GUERRERO_INTEGRATION
