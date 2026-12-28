#include "ExportPanel.h"

#include "ApplicationPaths.h"
#include "LabControls.h"
#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/OfflineRender.h"
#include "guerrero/upic/CompositionMusicXml.h"
#include "guerrero/upic/MidiExport.h"

#include <algorithm>
#include <string>

namespace compositionlab
{

juce::String exportLossColumnName (int column)
{
    switch ((ExportLossColumn) column)
    {
        case ExportLossColumn::Event:            return "Event";
        case ExportLossColumn::Midi:             return "MIDI";
        case ExportLossColumn::MidiQuarterTone:  return "MIDI q.t.";
        case ExportLossColumn::MusicXml:         return "MusicXML";
        case ExportLossColumn::Handoff:          return "Handoff";
        case ExportLossColumn::Count:            break;
    }
    return {};
}

namespace
{

struct RowKey
{
    guerrero::EventId eventId = 0;
    bool secondLayer = false;

    bool operator== (const RowKey& other) const noexcept
    {
        return eventId == other.eventId && secondLayer == other.secondLayer;
    }
};

juce::String joinDetails (const std::vector<guerrero::ExportLossItem>& items)
{
    juce::StringArray parts;
    for (const auto& item : items)
        if (! item.detail.empty())
            parts.add (juce::String (item.detail));
    return parts.joinIntoString ("; ");
}

} // namespace

} // namespace compositionlab

// ---------------------------------------------------------------------------
// The painted table: one header row and one row per event/document-level
// loss, five columns (Event / MIDI / MIDI q.t. / MusicXML / Handoff).
// ---------------------------------------------------------------------------
class ExportPanel::LossTable : public juce::Component
{
public:
    LossTable() = default;

    void setDiff (const compositionlab::ExportLossDiff* newDiff)
    {
        diff = newDiff;
        repaint();
    }

    int rowCount() const
    {
        return diff == nullptr ? 0 : (int) diff->rows.size();
    }

    juce::String headerFor (int column) const
    {
        if (column < 0 || column >= compositionlab::kExportLossColumnCount)
            return {};
        return compositionlab::exportLossColumnName (column);
    }

    juce::String cellFor (int row, int column) const
    {
        if (diff == nullptr || row < 0 || row >= (int) diff->rows.size()
            || column < 0 || column >= compositionlab::kExportLossColumnCount)
            return {};
        return diff->rows[(size_t) row].cells[(size_t) column];
    }

    static constexpr int headerHeight = 22;
    static constexpr int rowHeight = 20;

    static int contentHeight (int rows)
    {
        return headerHeight + juce::jmax (1, rows) * rowHeight + 4;
    }

    juce::Rectangle<float> cellBounds (int row, int column) const
    {
        const float weights[] = {2.2f, 2.6f, 1.8f, 2.6f, 1.4f};
        float total = 0.0f;
        for (const float weight : weights)
            total += weight;
        const auto usable = (float) juce::jmax (1, getWidth());
        float x = 0.0f;
        for (int i = 0; i < column; ++i)
            x += usable * weights[i] / total;
        const auto width = usable * weights[(size_t) column] / total;
        return juce::Rectangle<float> (x, row < 0 ? 0.0f : (float) (headerHeight + row * rowHeight),
                                       width, (float) (row < 0 ? headerHeight : rowHeight)).reduced (5.0f, 0.0f);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace compositionlab::ui;
        g.fillAll (labFieldColour());

        if (diff != nullptr && ! diff->valid && diff->error.isNotEmpty())
        {
            g.setColour (labErrorColour());
            g.setFont (labFont (11.5f));
            g.drawText ("Loss diff unavailable: " + diff->error,
                        getLocalBounds().reduced (6, 2),
                        juce::Justification::centredLeft, true);
            return;
        }

        if (diff == nullptr || diff->rows.empty())
        {
            g.setColour (labDimTextColour());
            g.setFont (labFont (11.5f));
            g.drawText ("No losses: every format carries this document.",
                        getLocalBounds().reduced (6, 2),
                        juce::Justification::centredLeft, true);
            return;
        }

        auto header = getLocalBounds().removeFromTop (headerHeight);
        g.setColour (labHeaderColour());
        g.fillRect (header);
        g.setColour (labOutlineColour());
        g.drawHorizontalLine (headerHeight - 1, 0.0f,
                              (float) getWidth());

        g.setFont (labFont (11.5f, true));
        for (int c = 0; c < compositionlab::kExportLossColumnCount; ++c)
        {
            auto bounds = cellBounds (-1, c);
            g.setColour (labTextColour());
            g.drawText (headerFor (c), bounds,
                        juce::Justification::centredLeft, true);
            if (c > 0)
            {
                g.setColour (labOutlineColour());
                g.drawVerticalLine ((int) bounds.getX() - 5,
                                    0.0f, (float) headerHeight);
            }
        }

        g.setFont (labFont (11.5f));
        for (int r = 0; r < (int) diff->rows.size(); ++r)
        {
            const int y = headerHeight + r * rowHeight;
            auto rowBounds = juce::Rectangle<int> (0, y, getWidth(), rowHeight);

            g.setColour ((r % 2) == 0 ? labPanelColour() : labFieldColour());
            g.fillRect (rowBounds);

            for (int c = 0; c < compositionlab::kExportLossColumnCount; ++c)
            {
                auto bounds = cellBounds (r, c);
                const auto text = cellFor (r, c);
                const bool isLoss = c != (int) compositionlab::ExportLossColumn::Event
                    && c != (int) compositionlab::ExportLossColumn::Handoff
                    && text != "ok";
                g.setColour (c == (int) compositionlab::ExportLossColumn::Event
                                 ? labTextColour()
                                 : (isLoss ? labErrorColour()
                                           : labDimTextColour()));
                g.drawText (text, bounds,
                            juce::Justification::centredLeft, true);
                if (c > 0)
                {
                    g.setColour (labOutlineColour());
                    g.drawVerticalLine ((int) bounds.getX() - 5,
                                        (float) y, (float) (y + rowHeight));
                }
            }

            g.setColour (labOutlineColour());
            g.drawHorizontalLine (y + rowHeight - 1, 0.0f,
                                  (float) getWidth());
        }
    }

private:
    const compositionlab::ExportLossDiff* diff = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LossTable)
};

namespace compositionlab
{

ExportLossDiff buildExportLossDiff (const guerrero::Composition& composition)
{
    ExportLossDiff diff;
    diff.handoffLossless = true;

    const auto midi = guerrero::exportCompositionMidi (composition);
    guerrero::MidiExportOptions quarterOptions;
    quarterOptions.quarterTones = true;
    const auto midiQuarterTone =
        guerrero::exportCompositionMidi (composition, quarterOptions);
    const auto musicXml = guerrero::exportCompositionMusicXml (composition);

    if (! midi.success || ! midiQuarterTone.success || ! musicXml.success)
    {
        diff.valid = false;
        juce::StringArray errors;
        if (! midi.success)
            errors.add ("MIDI: " + juce::String (midi.error));
        if (! midiQuarterTone.success)
            errors.add ("MIDI q.t.: " + juce::String (midiQuarterTone.error));
        if (! musicXml.success)
            errors.add ("MusicXML: " + juce::String (musicXml.error));
        diff.error = errors.joinIntoString ("; ");
        diff.summary = "Loss diff unavailable: " + diff.error;
        return diff;
    }

    diff.valid = true;
    diff.midiLossItems = (int) midi.lossItems.size();
    diff.midiQuarterToneLossItems = (int) midiQuarterTone.lossItems.size();
    diff.musicXmlLossItems = (int) musicXml.lossItems.size();

    // Build rows in document order: primary events, then the second layer,
    // with the single document-level row appended last when any format
    // carries a whole-document loss.
    auto eventLabel = [&composition] (const RowKey& key)
    {
        if (key.eventId == 0)
            return juce::String ("Document");

        const auto& list = key.secondLayer ? composition.secondLayer
                                           : composition.events;
        for (const auto& event : list)
            if (event.id == key.eventId)
            {
                return juce::String (key.secondLayer ? "Second-layer "
                                                     : "Event ")
                    + juce::String ((int) event.id) + " (voice "
                    + juce::String ((int) event.voiceId) + ")";
            }
        return juce::String (key.secondLayer ? "Second-layer " : "Event ")
            + juce::String ((int) key.eventId);
    };

    std::vector<RowKey> order;
    auto noteOrder = [&order] (const RowKey& key)
    {
        if (std::find (order.begin(), order.end(), key) == order.end())
            order.push_back (key);
    };
    for (const auto& event : composition.events)
        noteOrder ({ event.id, false });
    for (const auto& event : composition.secondLayer)
        noteOrder ({ event.id, true });
    noteOrder ({ 0, false });

    for (const auto& key : order)
    {
        std::vector<guerrero::ExportLossItem> m, q, x;
        for (const auto& item : midi.lossItems)
            if (item.eventId == key.eventId
                && item.secondLayer == key.secondLayer)
                m.push_back (item);
        for (const auto& item : midiQuarterTone.lossItems)
            if (item.eventId == key.eventId
                && item.secondLayer == key.secondLayer)
                q.push_back (item);
        for (const auto& item : musicXml.lossItems)
            if (item.eventId == key.eventId
                && item.secondLayer == key.secondLayer)
                x.push_back (item);
        if (m.empty() && q.empty() && x.empty())
            continue;

        ExportLossRow row;
        row.eventId = key.eventId;
        row.secondLayer = key.secondLayer;
        row.documentLevel = key.eventId == 0;
        row.event = eventLabel (key);
        row.cells[(size_t) ExportLossColumn::Event] = row.event;
        row.cells[(size_t) ExportLossColumn::Midi] =
            m.empty() ? juce::String ("ok") : joinDetails (m);
        row.cells[(size_t) ExportLossColumn::MidiQuarterTone] =
            q.empty() ? juce::String ("ok") : joinDetails (q);
        row.cells[(size_t) ExportLossColumn::MusicXml] =
            x.empty() ? juce::String ("ok") : joinDetails (x);
        row.cells[(size_t) ExportLossColumn::Handoff] = "lossless";
        diff.rows.push_back (std::move (row));
    }

    diff.summary = "MIDI format 0 (single track); format 2 is not offered "
                   "(one shared timeline). MIDI q.t. bends each note; handoff "
                   "V8 is lossless. Losses: MIDI "
                   + juce::String (diff.midiLossItems) + ", MIDI q.t. "
                   + juce::String (diff.midiQuarterToneLossItems)
                   + ", MusicXML " + juce::String (diff.musicXmlLossItems)
                   + ".";
    return diff;
}

} // namespace compositionlab

ExportPanel::ExportPanel()
{
    using namespace compositionlab::ui;

    title.setText ("Export and handoff", juce::dontSendNotification);
    title.setFont (labFont (16.0f));
    title.setColour (juce::Label::textColourId, labTextColour());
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

    lossTitle.setText ("Export loss diff (what each format cannot carry)",
                       juce::dontSendNotification);
    lossTitle.setFont (labFont (13.0f, true));
    lossTitle.setColour (juce::Label::textColourId, labTextColour());
    addAndMakeVisible (lossTitle);

    lossTable = std::make_unique<LossTable>();
    lossViewport.setViewedComponent (lossTable.get(), false);
    lossViewport.setScrollBarsShown (true, true);
    addAndMakeVisible (lossViewport);

    report.setMultiLine (true, true);
    report.setReadOnly (true);
    report.setScrollbarsShown (true);
    report.setFont (labFont (11.5f));
    report.setColour (juce::TextEditor::backgroundColourId, labFieldColour());
    report.setColour (juce::TextEditor::outlineColourId, labOutlineColour());
    report.setColour (juce::TextEditor::textColourId, labTextColour());
    report.setText ("Run an export to see its loss report.",
                    juce::dontSendNotification);
    addAndMakeVisible (report);

    status.setFont (labFont (11.5f));
    status.setColour (juce::Label::textColourId, labDimTextColour());
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("The document is shared with the host; handoff is an explicit export.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    refreshLossDiff();
}

ExportPanel::~ExportPanel() = default;

void ExportPanel::refreshLossDiff()
{
    if (composition == nullptr)
    {
        lossDiff = compositionlab::ExportLossDiff{};
        lossDiff.handoffLossless = true;
        lossDiff.summary = "Load a document to compare export losses.";
    }
    else
    {
        lossDiff = compositionlab::buildExportLossDiff (*composition);
    }

    if (lossTable != nullptr)
        lossTable->setDiff (&lossDiff);
    updateLossTableSize();
    repaint();
}

void ExportPanel::updateLossTableSize()
{
    if (lossTable == nullptr)
        return;
    const int width = juce::jmax (620,
                                  lossViewport.getMaximumVisibleWidth());
    const int rows = lossTable->rowCount();
    const int height = LossTable::contentHeight (rows);
    lossTable->setSize (width, height);
}

int ExportPanel::lossTableRowCountForTest() const noexcept
{
    return lossTable == nullptr ? 0 : lossTable->rowCount();
}

juce::String ExportPanel::lossTableHeaderForTest (int column) const
{
    if (column < 0 || column >= compositionlab::kExportLossColumnCount)
        return {};
    if (lossTable != nullptr)
        return lossTable->headerFor (column);
    return compositionlab::exportLossColumnName (column);
}

juce::String ExportPanel::lossTableCellForTest (int row, int column) const
{
    return lossTable == nullptr ? juce::String()
                                : lossTable->cellFor (row, column);
}

bool ExportPanel::lossTableViewportShownForTest() const noexcept
{
    return lossViewport.isVisible() && lossViewport.getWidth() > 0
        && lossViewport.getHeight() > 0;
}

juce::Rectangle<float> ExportPanel::lossTableCellBoundsForTest (int row, int column) const
{
    if (lossTable == nullptr || column < 0 || column >= compositionlab::kExportLossColumnCount
        || row < 0 || row >= lossTable->rowCount())
        return {};
    return lossTable->cellBounds (row, column);
}

void ExportPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    report.setText ("Run an export to see its loss report.",
                    juce::dontSendNotification);
    refreshLossDiff();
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
    lossTitle.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);
    lossViewport.setBounds (area.removeFromTop (220));
    updateLossTableSize();
    area.removeFromTop (6);
    status.setBounds (area.removeFromBottom (46));
    area.removeFromBottom (4);
    report.setBounds (area);
}

void ExportPanel::paint (juce::Graphics& g)
{
    using namespace compositionlab::ui;
    g.setColour (labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}
