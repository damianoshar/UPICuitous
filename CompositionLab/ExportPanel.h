#pragma once

// Export and interop: the offline audition WAV, MIDI and MusicXML with their
// loss reports, and the document handoff file that the host can open.

#include <JuceHeader.h>

#include "guerrero/core/Types.h"

#include <memory>

class ExportPanel : public juce::Component
{
public:
    ExportPanel();

    void setComposition (guerrero::Composition* composition);

    void resized() override;
    void paint (juce::Graphics& g) override;

private:
    void renderWav();
    void exportMidi();
    void exportMusicXml();
    void saveHandoff();
    void revealHandoff();
    void copyHandoffPath();
    void setReport (const juce::String& text);
    juce::File handoffFile() const;

    juce::Label title;
    juce::TextButton renderButton {"Render WAV..."};
    juce::TextButton midiButton {"Export MIDI..."};
    juce::TextButton xmlButton {"Export MusicXML..."};
    juce::TextButton handoffButton {"Save handoff"};
    juce::TextButton revealButton {"Reveal handoff"};
    juce::TextButton copyButton {"Copy path"};
    juce::ToggleButton quarterToneToggle {"MIDI quarter tones"};
    juce::TextEditor report;
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    juce::File lastHandoff;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};