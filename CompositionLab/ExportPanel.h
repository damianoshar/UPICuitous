#pragma once

// Export and interop: the offline audition WAV, MIDI and MusicXML with their
// loss reports, the graphical loss diff table (what each format cannot carry)
// and the explicit document handoff export for another app or machine (the
// unified workspace shares the open document directly).

#include <JuceHeader.h>

#include "guerrero/core/Types.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace compositionlab
{

// W5: the columns of the export loss diff table.
enum class ExportLossColumn : int
{
    Event = 0,
    Midi,
    MidiQuarterTone,
    MusicXml,
    Handoff,
    UpicProjection,
    Count
};

constexpr int kExportLossColumnCount = (int) ExportLossColumn::Count;

struct UpicProjectionLossPreview
{
    int pageNumber = 0;
    std::vector<guerrero::ExportLossItem> items;
};

// One row of the loss diff: either one event (primary or second layer) or a
// document-level row (eventId == 0) for whole-document features a format
// cannot carry. `cells` holds the engine loss details for each column, or
// "ok" when the format has no loss for the row; Handoff is always "lossless".
struct ExportLossRow
{
    juce::String event;
    guerrero::EventId eventId = 0;
    bool secondLayer = false;
    bool documentLevel = false;
    std::array<juce::String, kExportLossColumnCount> cells;
};

struct ExportLossDiff
{
    bool valid = false;
    juce::String error;
    std::vector<ExportLossRow> rows;
    juce::String summary;
    int midiLossItems = 0;
    int midiQuarterToneLossItems = 0;
    int musicXmlLossItems = 0;
    bool handoffLossless = true;
    std::optional<int> upicPageNumber;
};

// Build the diff directly from the engine's structured loss lists: MIDI
// format 0, MIDI quarter-tone mode and MusicXML. The handoff column is the
// lossless V8 document. The summary states the MIDI format-2 decision.
ExportLossDiff buildExportLossDiff (const guerrero::Composition& composition,
                                   const UpicProjectionLossPreview* upicPreview = nullptr);

juce::String exportLossColumnName (int column);

} // namespace compositionlab

class ExportPanel : public juce::Component
{
public:
    ExportPanel();
    ~ExportPanel() override;

    void setComposition (guerrero::Composition* composition);
    std::function<compositionlab::UpicProjectionLossPreview (const guerrero::Composition&)>
        getUpicProjectionLossPreview;

    void resized() override;
    void paint (juce::Graphics& g) override;

    // W5 loss diff hooks for the headless checks.
    void refreshLossDiff();
    const compositionlab::ExportLossDiff& lossDiffForTest() const noexcept
    {
        return lossDiff;
    }
    int lossTableRowCountForTest() const noexcept;
    juce::String lossTableHeaderForTest (int column) const;
    juce::String lossTableCellForTest (int row, int column) const;
    bool lossTableViewportShownForTest() const noexcept;
    juce::Component* lossTableComponentForTest() const noexcept { return lossViewport.getViewedComponent(); }
    juce::Rectangle<float> lossTableCellBoundsForTest (int row, int column) const;

private:
    class LossTable;

    void renderWav();
    void exportMidi();
    void exportMusicXml();
    void saveHandoff();
    void revealHandoff();
    void copyHandoffPath();
    void updateLossTableSize();
    void showLossRow (int index);
    void setReport (const juce::String& text);
    juce::File defaultHandoffFile() const;

    juce::Label title;
    juce::TextButton renderButton {"Render WAV..."};
    juce::TextButton midiButton {"Export MIDI..."};
    juce::TextButton xmlButton {"Export MusicXML..."};
    juce::TextButton handoffButton {"Export handoff..."};
    juce::TextButton revealButton {"Reveal"};
    juce::TextButton copyButton {"Copy path"};
    juce::ToggleButton quarterToneToggle {"MIDI quarter tones"};
    juce::Label lossTitle;
    std::unique_ptr<LossTable> lossTable;
    juce::Viewport lossViewport;
    juce::TextEditor report;
    juce::Label status;

    guerrero::Composition* composition = nullptr;
    compositionlab::ExportLossDiff lossDiff;
    juce::File lastHandoff;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ExportPanel)
};
