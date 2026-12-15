#pragma once

//==============================================================================
// The caption-tooltip rule (P3, P7).
//
// A caption that does not fit its control is ellipsized by the look and feel
// (one line, never wrapped), so the user has to be able to read it another
// way: the tooltip carries the whole caption. A control that already has a
// tooltip keeps it - the caption is added to it, not swapped for it.
//
// The rule belongs to no surface. The shell, the Guerrero workbench and the
// composition laboratory all run it, so all three answer the same question
// the same way: a caption that does not fit is in the tooltip.
//
// The rule is reversible. The tooltip the app set is remembered, so a
// control that fits again gets it back; and a control whose tooltip the app
// changed is read as the app's new wording, not as the rule's own.
//
// The rule is a class and not a function because it owns that memory: the
// map is per surface, and two surfaces must not share one.
//==============================================================================

#include <JuceHeader.h>

#include "UpicButtonIcons.h"
#include "UpicLookAndFeel.h"

#include <functional>
#include <map>

namespace upic
{
    class CaptionTooltipRule
    {
    public:
        /** Run the rule over a surface: the root and everything under it.

            The look and feel is the one that draws the captions - the
            measure of "does the caption fit" is its own. It is found
            through the root when it is not given, so a surface that lives
            inside the shell uses the shell's look and feel without knowing
            about it.
        */
        void apply (juce::Component& root,
                    const upic::UpicLookAndFeel* laf = nullptr)
        {
            if (laf == nullptr)
                laf = dynamic_cast<const upic::UpicLookAndFeel*> (&root.getLookAndFeel());

            // A control inside a hidden card is not on the screen: its
            // bounds are the last ones it had, so it cannot be measured.
            // The walk therefore asks the whole chain of parents, not the
            // control's own flag. The root is the end of the walk - it has
            // no parent, and its own flag says nothing about its children.
            auto onScreen = [&root] (const juce::Component* c) -> bool
            {
                for (auto* p = c; p != nullptr && p != &root; p = p->getParentComponent())
                    if (! p->isVisible()) return false;
                return true;
            };

            // The rule is reversible: the tooltip the app set is remembered,
            // so a control that fits again gets it back.
            std::map<juce::Component*, Record> live;

            std::function<void (juce::Component&)> walk =
                [&] (juce::Component& c)
            {
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    walk (*c.getChildComponent (i));

                if (! onScreen (&c)) return;
                if (c.getWidth() <= 0) return;

                juce::String caption;
                juce::SettableTooltipClient* tipClient = nullptr;
                if (auto* t = dynamic_cast<juce::ToggleButton*> (&c))
                { caption = t->getButtonText(); tipClient = t; }
                else if (auto* b = dynamic_cast<juce::TextButton*> (&c))
                { caption = b->getButtonText(); tipClient = b; }
                else if (auto* cb = dynamic_cast<juce::ComboBox*> (&c))
                { caption = cb->getText(); tipClient = cb; }
                else return;

                if (caption.isEmpty() || tipClient == nullptr) return;

                const juce::String current = tipClient->getTooltip();
                Record rec;
                if (auto it = records.find (&c); it != records.end())
                {
                    rec = it->second;
                    // the app changed the tooltip: that is the new base.
                    if (current != rec.written) rec.base = current;
                }
                else
                {
                    rec.base = current;
                }

                juce::String wanted = rec.base;

                // P6: a toggle with a role says its state and what that
                // state does. The two texts are the control's own, so the
                // tooltip follows the state - it is rebuilt on every layout.
                // The app's own wording (the edge's explanations) stays the
                // tooltip's tail.
                const auto stateTexts = upic::buttonIcons::toggleTexts (c);
                if (stateTexts.valid())
                {
                    const bool isOn = dynamic_cast<juce::ToggleButton*> (&c) != nullptr
                                   && dynamic_cast<juce::ToggleButton*> (&c)->getToggleState();
                    wanted = upic::buttonIcons::toggleTooltip (c, isOn);
                }
                else if (laf != nullptr
                         && laf->captionIsEllipsized (c)
                         && ! rec.base.contains (caption))
                {
                    wanted = rec.base.isEmpty() ? caption : caption + " - " + rec.base;
                }

                if (wanted != current) tipClient->setTooltip (wanted);
                rec.written = wanted;
                live[&c] = rec;
            };

            walk (root);
            records = std::move (live);
        }

    private:
        struct Record
        {
            juce::String base;      // the tooltip the app set
            juce::String written;   // what the rule last wrote
        };

        std::map<juce::Component*, Record> records;
    };
} // namespace upic
