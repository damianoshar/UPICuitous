#include "ExportPanel.h"

#include "ApplicationPaths.h"
#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/OfflineRender.h"
#include "guerrero/upic/CompositionMusicXml.h"
#include "guerrero/upic/MidiExport.h"

#include <string>

ExportPanel::ExportPanel()
{
    title.setText ("Export and handoff", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    renderButton.onClick = [this] { renderWav(); };
    midiButton.onClick = [this] { exportMidi(); };
    quarterToneToggle.setTooltip (
        "One channel per note with a pitch bend; notes past 16 channels are dropped");
    addAndMakeVisible (quarterToneToggle);
    xmlButton.onClick = [this] { exportMusicXml(); };
    handoffButton.onClick = [this] { saveHandoff(); };
    handoffButton.setTooltip (
        "Write an explicit copy of the V8 document for another app or machine; "
        "the workspace already shares the open document with the host");
    revealButton.onClick = [this] { revealHandoff(); };
    copyButton.onClick = [this] { copyHandoffPath(); };
    for (auto* button : { &renderButton, &midiButton, &xmlButton,
                          &handoffButton, &revealButton, &copyButton })
        addAndMakeVisible (*button);

    report.setMultiLine (true, true);
    report.setReadOnly (true);
    report.setScrollbarsShown (true);
    report.setFont (juce::Font (juce::FontOptions (11.5f)));
    report.setText ("Run an export to see its loss report.",
                    juce::dontSendNotification);
    addAndMakeVisible (report);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("The document is shared with the host; handoff is an explicit export.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);
}

void ExportPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    report.setText ("Run an export to see its loss report.",
                    juce::dontSendNotification);
}

juce::File ExportPanel::defaultHandoffFile() const
{
    // Phase 5: no implicit temp-folder handoff. An explicit export starts in
    // the documents folder (or beside the last export) and asks for a path.
    return upic::paths::documentsDirectory()
        .getChildFile ("guerrero-handoff.json");
}

void ExportPanel::setReport (const juce::String& text)
{
    report.setText (text, juce::dontSendNotification);
}

void ExportPanel::renderWav()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> (
        "Render the composition as a WAV", juce::File(), "*.wav");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;

            guerrero::OfflineRenderOptions options;
            const auto rendered =
                guerrero::renderComposition (*composition, options);
            if (! rendered.success)
            {
                status.setText ("Render failed: " + juce::String (rendered.error),
                                juce::dontSendNotification);
                return;
            }

            std::vector<std::uint8_t> wav;
            std::string error;
            if (! guerrero::writeWavPcm16 (rendered.samples, options.channels,
                                           options.sampleRate, wav, error))
            {
                status.setText ("WAV failed: " + juce::String (error),
                                juce::dontSendNotification);
                return;
            }
            if (! file.replaceWithData (wav.data(), wav.size()))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }

            const double seconds =
                static_cast<double> (rendered.frames) / options.sampleRate;
            status.setText ("Rendered " + juce::String (seconds, 2) + " s to "
                                + file.getFileName(),
                            juce::dontSendNotification);
            setReport ("Audition WAV\n"
                       "  file: " + file.getFullPathName() + "\n"
                       "  frames: " + juce::String ((juce::int64) rendered.frames)
                           + "\n  seconds: " + juce::String (seconds, 3)
                           + "\n  clipped samples: "
                           + juce::String ((juce::int64) rendered.clippedSamples));
        });
}

void ExportPanel::exportMidi()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> (
        "Export the composition as MIDI", juce::File(), "*.mid");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;

            guerrero::MidiExportOptions options;
            options.quarterTones = quarterToneToggle.getToggleState();
            const auto exported =
                guerrero::exportCompositionMidi (*composition, options);
            if (! exported.success)
            {
                status.setText ("MIDI failed: " + juce::String (exported.error),
                                juce::dontSendNotification);
                return;
            }
            if (! file.replaceWithData (exported.bytes.data(),
                                        exported.bytes.size()))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }

            juce::String text;
            text << "MIDI export\n"
                 << "  file: " << file.getFullPathName() << "\n"
                 << "  notes: " << (int) exported.notes << "\n"
                 << "  quarter-tone notes: " << (int) exported.quarterToneNotes << "\n"
                 << "  dropped (channel overflow): " << (int) exported.droppedNotes << "\n"
                 << "  quarter-tone roundings: " << (int) exported.roundedPitches << "\n"
                 << "  clamped pitches: " << (int) exported.clampedPitches << "\n"
                 << "  folded voices: " << (int) exported.foldedVoices << "\n"
                 << "  lossy: " << (exported.lossy ? "yes" : "no");
            if (! exported.losses.empty())
            {
                text << "\n  losses:";
                for (const auto& loss : exported.losses)
                    text << "\n    - " << juce::String (loss);
            }
            setReport (text);
            status.setText ("Wrote " + file.getFileName() + " ("
                                + juce::String ((int) exported.notes) + " notes"
                                + (exported.lossy ? ", lossy" : "") + ")",
                            juce::dontSendNotification);
        });
}

void ExportPanel::exportMusicXml()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    chooser = std::make_unique<juce::FileChooser> (
        "Export the composition as MusicXML", juce::File(), "*.musicxml");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File())
                return;

            const auto exported =
                guerrero::exportCompositionMusicXml (*composition);
            if (! exported.success)
            {
                status.setText ("MusicXML failed: " + juce::String (exported.error),
                                juce::dontSendNotification);
                return;
            }
            const auto text = juce::String::fromUTF8 (
                exported.text.data(), (int) exported.text.size());
            if (! file.replaceWithText (text))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }

            juce::String reportText;
            reportText << "MusicXML export\n"
                       << "  file: " << file.getFullPathName() << "\n"
                       << "  lossy: " << (exported.lossy ? "yes" : "no");
            if (! exported.losses.empty())
            {
                reportText << "\n  losses:";
                for (const auto& loss : exported.losses)
                    reportText << "\n    - " << juce::String (loss);
            }
            setReport (reportText);
            status.setText ("Wrote " + file.getFileName()
                                + (exported.lossy ? " (lossy)" : ""),
                            juce::dontSendNotification);
        });
}

void ExportPanel::saveHandoff()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    const auto initial = lastHandoff.existsAsFile() ? lastHandoff : defaultHandoffFile();
    chooser = std::make_unique<juce::FileChooser> (
        "Export the document handoff", initial, "*.json");
    chooser->launchAsync (
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fileChooser)
        {
            const auto file = fileChooser.getResult();
            if (file == juce::File() || composition == nullptr)
                return;

            const auto saved = guerrero::saveComposition (*composition);
            if (! saved.success)
            {
                status.setText ("Handoff failed: " + juce::String (saved.error),
                                juce::dontSendNotification);
                return;
            }
            const auto text = juce::String::fromUTF8 (saved.text.data(),
                                                      (int) saved.text.size());
            if (! file.replaceWithText (text))
            {
                status.setText ("Could not write " + file.getFullPathName(),
                                juce::dontSendNotification);
                return;
            }

            lastHandoff = file;
            status.setText ("Handoff exported: " + file.getFullPathName(),
                            juce::dontSendNotification);
            setReport ("Document handoff (explicit export)\n"
                       "  file: " + file.getFullPathName() + "\n"
                       "  the unified workspace already shares the open document\n"
                       "  with the host; this file is for another app or machine.\n"
                       "  bytes: " + juce::String ((juce::int64) saved.text.size()));
        });
}

void ExportPanel::revealHandoff()
{
    if (lastHandoff.existsAsFile())
        lastHandoff.revealToUser();
    else
        status.setText ("Export a handoff first.", juce::dontSendNotification);
}

void ExportPanel::copyHandoffPath()
{
    if (! lastHandoff.existsAsFile())
    {
        status.setText ("Export a handoff first.", juce::dontSendNotification);
        return;
    }
    juce::SystemClipboard::copyTextToClipboard (lastHandoff.getFullPathName());
    status.setText ("Copied the handoff path.", juce::dontSendNotification);
}

void ExportPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);

    auto row = area.removeFromTop (28);
    renderButton.setBounds (row.removeFromLeft (110).reduced (0, 1));
    row.removeFromLeft (6);
    midiButton.setBounds (row.removeFromLeft (110).reduced (0, 1));
    row.removeFromLeft (6);
    xmlButton.setBounds (row.removeFromLeft (130).reduced (0, 1));
    area.removeFromTop (6);
    row = area.removeFromTop (28);
    handoffButton.setBounds (row.removeFromLeft (120).reduced (0, 1));
    row.removeFromLeft (6);
    revealButton.setBounds (row.removeFromLeft (90).reduced (0, 1));
    row.removeFromLeft (6);
    copyButton.setBounds (row.removeFromLeft (90).reduced (0, 1));
    area.removeFromTop (6);
    quarterToneToggle.setBounds (area.removeFromTop (24).removeFromLeft (180));

    area.removeFromTop (6);
    status.setBounds (area.removeFromBottom (46));
    area.removeFromBottom (4);
    report.setBounds (area);
}

void ExportPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}