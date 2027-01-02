#include "CompositionLabComponent.h"
#include "guerrero/core/RhythmicRealization.h"

#include "RecentDocuments.h"
#include "guerrero/upic/MidiImport.h"
#include "ScoreColours.h"
#include "StarterComposition.h"

// P7: the shared caption-tooltip rule, the same one the shell runs.
#include "UpicCaptionTooltips.h"

#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/DynamicMark.h"
#include "guerrero/core/Modulation.h"
#include "guerrero/core/Rational.h"
#include "guerrero/core/Segmentation.h"
#include "guerrero/upic/CompositionMusicXml.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <set>
#include <string_view>
#include <type_traits>

namespace {

constexpr int kVoicePolyphonicItem = 1000;
constexpr int kVoicePeakLastItem = kVoicePolyphonicItem + 5;

bool readFilterId (const std::string& value, std::uint32_t minimum, std::uint32_t& id)
{
    const auto* end = value.data() + value.size();
    const auto parsed = std::from_chars (value.data(), end, id);
    return parsed.ec == std::errc {} && parsed.ptr == end && id >= minimum;
}

std::optional<std::uint32_t> readRgb (const juce::String& text)
{
    const auto hex = text.startsWithChar ('#') ? text.substring (1) : text;
    if (hex.length() != 6 || ! hex.containsOnly ("0123456789ABCDEFabcdef"))
        return std::nullopt;
    return static_cast<std::uint32_t> (hex.getHexValue32());
}

// Frame 172942 uses black, green, blue, red and cyan for peaks 1 to 5.
// Keep the exact number readable even without colour or a pointing device.
juce::Colour peakColour (std::uint32_t peak)
{
    switch (peak)
    {
        case 0: return juce::Colours::lightgrey;
        case 1: return juce::Colours::black;
        case 2: return juce::Colours::lime;
        case 3: return juce::Colours::blue;
        case 4: return juce::Colours::red;
        case 5: return juce::Colours::cyan;
        default: return juce::Colours::orange;
    }
}

void drawPeak (juce::Graphics& g, juce::Rectangle<int> area, std::uint32_t peak, bool legend)
{
    const auto colour = peakColour (peak);
    g.setColour (colour);
    g.fillRoundedRectangle (area.toFloat(), 3.0f);
    g.setColour (colour.contrasting());
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawFittedText (legend && peak >= 6 ? juce::String ("6+") : juce::String (peak),
                      area, juce::Justification::centred, 1);
}

class VoicePeakToggle final : public juce::ToggleButton
{
public:
    VoicePeakToggle (guerrero::VoiceId voice, std::uint32_t count, std::uint32_t instrument)
        : ToggleButton (juce::String (voice)), peak (count)
    {
        const auto description = peak == 0 ? juce::String ("No sounding pitches")
                                           : "Peak simultaneous pitches: " + juce::String (peak);
        setTitle ("Voice " + getButtonText() + ", " + description
                  + (instrument ? ", instrument " + juce::String (instrument) : juce::String (", unassigned")));
        setTooltip (getTitle());
    }

    void paintButton (juce::Graphics& g, bool hover, bool down) override
    {
        const auto box = getLocalBounds().reduced (1);
        const auto selected = getToggleState();
        g.setColour (selected ? juce::Colours::lightblue : juce::Colours::darkslategrey);
        g.fillRoundedRectangle (box.toFloat(), 4.0f);
        g.setColour (selected ? juce::Colours::black : juce::Colours::white);
        g.setFont (juce::FontOptions (14.0f, selected ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText (getButtonText(), box.withHeight (20), juce::Justification::centred, 1);
        drawPeak (g, box.withTrimmedTop (20).reduced (4, 2), peak, false);
        if (hasKeyboardFocus (true) || hover || down)
        {
            g.setColour (hasKeyboardFocus (true) ? juce::Colours::yellow : juce::Colours::white);
            g.drawRoundedRectangle (box.toFloat(), 4.0f, 2.0f);
        }
    }

private:
    const std::uint32_t peak;
};

class ScoreVoicePicker final : public juce::Component
{
public:
    using Selection = std::optional<ScoreView::IdRanges>;

    ScoreVoicePicker (const std::set<guerrero::VoiceId>& available, const Selection& selection,
                      std::map<guerrero::VoiceId, std::uint32_t> peaks,
                      ScoreView::VoiceAttributes attributes,
                      const std::map<guerrero::VoiceId, std::uint32_t>& instruments,
                      std::function<bool (const std::vector<guerrero::VoiceId>&, std::uint32_t)> assign,
                      std::function<void (Selection)> apply)
        : pitchPeaks (std::move (peaks))
    {
        std::map<std::uint32_t, ScoreView::VoiceAttributes::Voices> byInstrument;
        for (const auto voice : available)
        {
            const auto found = instruments.find (voice);
            const auto instrument = found == instruments.end() ? 0u : found->second;
            byInstrument[instrument].insert (voice);
            auto button = std::make_unique<VoicePeakToggle> (voice, peakForVoice (voice), instrument);
            button->onClick = [this] { updateCount(); };
            const bool enabled = ! selection || std::any_of (selection->begin(), selection->end(),
                [voice] (const auto& range) { return range.first <= voice && voice <= range.second; });
            button->setToggleState (enabled, juce::dontSendNotification);
            grid.addAndMakeVisible (*button);
            voices.emplace_back (voice, std::move (button));
        }
        addAndMakeVisible (selectionCount);
        selectionCount.setJustificationType (juce::Justification::centredRight);
        updateCount();
        viewport.setViewedComponent (&grid, false);
        viewport.setScrollBarsShown (true, false);
        for (auto* control : std::initializer_list<juce::Component*> {
                 &viewport, &first, &last, &range, &all, &none, &applyButton, &feedback})
            addAndMakeVisible (*control);
        first.setName ("First voice");
        first.setTextToShowWhenEmpty ("From", juce::Colours::grey);
        last.setName ("Last voice");
        last.setTextToShowWhenEmpty ("To", juce::Colours::grey);
        range.onClick = [this]
        {
            guerrero::VoiceId low = 0, high = 0;
            if (! readFilterId (first.getText().trim().toStdString(), 1, low)
                || ! readFilterId (last.getText().trim().toStdString(), 1, high) || high < low)
            {
                feedback.setText ("Enter an ascending range.", juce::dontSendNotification);
                return;
            }
            if (std::none_of (voices.begin(), voices.end(), [low, high] (const auto& item)
                { return low <= item.first && item.first <= high; }))
            {
                feedback.setText ("No voices fall in that range.", juce::dontSendNotification);
                return;
            }
            selectRange (low, high);
        };
        all.onClick = [this] { selectRange (1, std::numeric_limits<guerrero::VoiceId>::max()); };
        none.onClick = [this] { selectRange (0, 0); };
        for (size_t i = 0; i < polyphony.size(); ++i)
        {
            auto& button = polyphony[i];
            button.setButtonText (i == 0 ? juce::String ("Polyphonic") : i == 1 ? juce::String ("Monophonic")
                                  : i == 6 ? juce::String ("6+ pitches") : i == 7 ? juce::String ("Silent")
                                  : juce::String (static_cast<int> (i)) + " pitches");
            button.onClick = [this, i]
            {
                for (auto& [voice, toggle] : voices)
                {
                    const auto peak = peakForVoice (voice);
                    const bool matches = i == 0 ? peak > 1 : i == 6 ? peak >= 6 : i == 7 ? peak == 0 : peak == i;
                    toggle->setToggleState (matches, juce::dontSendNotification);
                }
                updateCount();
                feedback.setText ({}, juce::dontSendNotification);
            };
            addAndMakeVisible (button);
        }
        attribute.setName ("Voice attribute");
        attribute.addItemList ({"Pitch", "Dynamics", "Articulation", "Duration", "Instrument"}, 1);
        for (auto& [id, ids] : byInstrument)
            choices[4].emplace_back (id ? "Instrument " + juce::String (id) : juce::String ("Unassigned"),
                                     std::move (ids));
        value.setName ("Attribute value");
        for (auto& [pitch, ids] : attributes.pitches)
            choices[0].emplace_back (juce::String (pitch) + " q.t.", std::move (ids));
        for (auto& [mark, ids] : attributes.dynamics)
            choices[1].emplace_back (mark, std::move (ids));
        for (auto& [mark, ids] : attributes.articulations)
            choices[2].emplace_back (mark, std::move (ids));
        for (auto& [duration, ids] : attributes.durations)
            choices[3].emplace_back (juce::String (duration.numerator) + "/" + juce::String (duration.denominator)
                                     + " beats", std::move (ids));
        attribute.onChange = [this]
        {
            value.clear (juce::dontSendNotification);
            if (attribute.getSelectedItemIndex() < 0)
            {
                match.setEnabled (false);
                return;
            }
            const auto& items = choices[(size_t) attribute.getSelectedItemIndex()];
            int id = 0;
            for (const auto& item : items)
                value.addItem (item.first, ++id);
            value.setTextWhenNothingSelected ("No pitched notes");
            value.setSelectedId (items.empty() ? 0 : 1, juce::dontSendNotification);
            match.setEnabled (! items.empty());
        };
        match.onClick = [this]
        {
            if (attribute.getSelectedItemIndex() < 0)
                return;
            const auto& items = choices[(size_t) attribute.getSelectedItemIndex()];
            const auto index = (size_t) value.getSelectedItemIndex();
            if (index >= items.size())
                return;
            const auto& ids = items[index].second;
            for (auto& [voice, toggle] : voices)
                toggle->setToggleState (ids.count (voice) != 0, juce::dontSendNotification);
            updateCount();
            feedback.setText ("Matching voices: " + juce::String ((int) ids.size()), juce::dontSendNotification);
        };
        attribute.setSelectedId (1, juce::sendNotificationSync);
        addAndMakeVisible (attribute);
        addAndMakeVisible (value);
        addAndMakeVisible (match);
        applyButton.onClick = [this, apply = std::move (apply)]
        {
            ScoreView::IdRanges selected;
            for (const auto& [id, button] : voices)
                if (button->getToggleState())
                    selected.emplace_back (id, id);
            apply (selected.size() == voices.size() ? Selection {} : Selection {std::move (selected)});
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        instrumentId.setName ("Instrument ID");
        instrumentId.setTextToShowWhenEmpty ("ID (0 clears)", juce::Colours::grey);
        assignButton.setTooltip ("Assign this instrument to the selected voices and close without changing the voice filter.");
        assignButton.onClick = [this, assign = std::move (assign)]
        {
            std::uint32_t id = 0;
            if (! readFilterId (instrumentId.getText().trim().toStdString(), 0, id))
            {
                feedback.setText ("Enter an instrument ID or 0 to clear.", juce::dontSendNotification);
                return;
            }
            std::vector<guerrero::VoiceId> selected;
            for (const auto& [voice, toggle] : voices)
                if (toggle->getToggleState())
                    selected.push_back (voice);
            if (selected.empty() || ! assign (selected, id))
            {
                feedback.setText (selected.empty() ? "Select voices to assign." : "Assignment failed. Reopen the picker.",
                                  juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addAndMakeVisible (assignmentLabel);
        addAndMakeVisible (instrumentId);
        addAndMakeVisible (assignButton);
        applyButton.setTooltip ("Apply the voice filter without changing instrument assignments.");
        // Sparse imported voice IDs can be wider than a three-digit tile.
        if (! voices.empty())
            columns = std::min (20, 660 / (8 + 8 * juce::String (voices.back().first).length()));
        setSize (696, 216 + std::min (8, ((int) voices.size() + columns - 1) / columns) * rowHeight);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (14.0f));
        g.drawText ("Peak pitches", 10, 8, 100, 22, juce::Justification::centredLeft);
        for (int peak = 0; peak <= 6; ++peak)
            drawPeak (g, {110 + peak * 30, 10, 26, 18}, (std::uint32_t) peak, true);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        auto buttons = area.removeFromBottom (28);
        all.setBounds (buttons.removeFromLeft (108).reduced (2, 0));
        none.setBounds (buttons.removeFromLeft (116).reduced (2, 0));
        applyButton.setBounds (buttons.removeFromRight (100).reduced (2, 0));
        auto assignment = area.removeFromBottom (32);
        assignButton.setBounds (assignment.removeFromRight (162).reduced (2, 2));
        instrumentId.setBounds (assignment.removeFromRight (144).reduced (4, 2));
        assignmentLabel.setBounds (assignment);
        auto rangeRow = area.removeFromBottom (28);
        first.setBounds (rangeRow.removeFromLeft (98).reduced (2, 2));
        last.setBounds (rangeRow.removeFromLeft (98).reduced (2, 2));
        range.setBounds (rangeRow.removeFromLeft (112).reduced (2, 2));
        feedback.setBounds (rangeRow.reduced (2, 0));
        auto attributesRow = area.removeFromBottom (32);
        attribute.setBounds (attributesRow.removeFromLeft (132).reduced (2, 2));
        match.setBounds (attributesRow.removeFromRight (128).reduced (2, 2));
        value.setBounds (attributesRow.reduced (2, 2));
        auto polyphonyRow = area.removeFromBottom (28);
        for (size_t i = 0; i < polyphony.size(); ++i)
            polyphony[i].setBounds (polyphonyRow.removeFromLeft (i < 2 ? 106 : 78).reduced (2, 1));
        selectionCount.setBounds (area.removeFromTop (28).removeFromRight (270));
        viewport.setBounds (area.withTrimmedBottom (8));
        const auto height = ((int) voices.size() + columns - 1) / columns * rowHeight;
        const auto scrollbar = height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0;
        const auto width = (viewport.getWidth() - scrollbar) / columns;
        grid.setSize (width * columns, height);
        for (size_t i = 0; i < voices.size(); ++i)
            voices[i].second->setBounds ((int) i % columns * width, (int) i / columns * rowHeight, width, rowHeight);
    }

private:
    std::uint32_t peakForVoice (guerrero::VoiceId voice) const
    {
        const auto peak = pitchPeaks.find (voice);
        return peak == pitchPeaks.end() ? 0 : peak->second;
    }

    void selectRange (guerrero::VoiceId low, guerrero::VoiceId high)
    {
        for (auto& [id, button] : voices)
            button->setToggleState (low <= id && id <= high, juce::dontSendNotification);
        updateCount();
        feedback.setText ({}, juce::dontSendNotification);
    }

    void updateCount()
    {
        const auto count = std::count_if (voices.begin(), voices.end(),
                                         [] (const auto& voice) { return voice.second->getToggleState(); });
        selectionCount.setText (juce::String ((int) count) + " of " + juce::String ((int) voices.size())
                                + " voices selected", juce::dontSendNotification);
    }

    int columns = 20;
    static constexpr int rowHeight = 42;
    juce::Label selectionCount;
    juce::Component grid;
    juce::Viewport viewport;
    std::vector<std::pair<guerrero::VoiceId, std::unique_ptr<juce::ToggleButton>>> voices;
    std::map<guerrero::VoiceId, std::uint32_t> pitchPeaks;
    std::array<juce::TextButton, 8> polyphony;
    std::array<std::vector<std::pair<juce::String, ScoreView::VoiceAttributes::Voices>>, 5> choices;
    juce::Label assignmentLabel {"", "Edit selected voices in the score (0 clears assignment)"};
    juce::TextEditor instrumentId;
    juce::TextButton assignButton {"Assign instrument"};
    juce::ComboBox attribute, value;
    juce::TextButton match {"Select matches"};
    juce::TextEditor first, last;
    juce::TextButton range {"Select range"};
    juce::TextButton all {"Select all"};
    juce::TextButton none {"Deselect all"};
    juce::TextButton applyButton {"Apply filter"};
    juce::Label feedback;
};

void sortClipboardEvents (std::vector<guerrero::MusicalEvent>& events)
{
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
    {
        return std::tie (a.startTime, a.voiceId, a.id) < std::tie (b.startTime, b.voiceId, b.id);
    });
}

class ScoreMatrixView final : public juce::Component, private juce::TableListBoxModel
{
public:
    ScoreMatrixView (std::map<guerrero::RationalBeatTime, ScoreView::ScoreMatrixRow> matrix, bool showDynamics)
    {
        std::set<ScoreView::ScoreMatrixColumn> found;
        rows.reserve (matrix.size());
        for (auto& [onset, cells] : matrix)
        {
            for (const auto& entry : cells)
                found.insert (entry.first);
            rows.emplace_back (onset, std::move (cells));
        }
        columns.assign (found.begin(), found.end());

        view.setName ("Score matrix view");
        view.addItem ("Pitches", pitches);
        view.addItem ("Durations", durations);
        view.addItem ("Dynamics", dynamics);
        view.setSelectedId (showDynamics ? dynamics : pitches, juce::dontSendNotification);
        view.onChange = [this] { updateDetails(); table.repaint(); };
        updateDetails();
        addAndMakeVisible (view);
        addAndMakeVisible (details);
        auto& header = table.getHeader();
        header.addColumn ("Onset (beats)", 1, 120, 80, -1, juce::TableHeaderComponent::visible);
        for (size_t i = 0; i < columns.size(); ++i)
        {
            const auto [voice, secondLayer] = columns[i];
            header.addColumn ("Voice " + juce::String (voice) + (secondLayer ? " · L2" : " · L1"),
                              (int) i + 2, 136, 90, -1,
                              juce::TableHeaderComponent::visible | juce::TableHeaderComponent::resizable);
        }
        table.setModel (this);
        addAndMakeVisible (table);
    }

    ~ScoreMatrixView() override { table.setModel (nullptr); }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        auto heading = area.removeFromTop (28);
        view.setBounds (heading.removeFromLeft (108));
        details.setBounds (heading.withTrimmedLeft (8));
        table.setBounds (area);
    }

private:
    int getNumRows() override { return (int) rows.size(); }

    void updateDetails()
    {
        const auto mode = view.getSelectedId();
        details.setText (mode == pitches ? "Quarter-tone pitches at each onset."
                         : mode == durations ? "Exact durations in beats, including rests."
                         : "Levels at note onsets. * includes an unmarked note.", juce::dontSendNotification);
    }

    void paintRowBackground (juce::Graphics& g, int row, int, int, bool selected) override
    {
        auto colour = table.findColour (juce::ListBox::backgroundColourId);
        if (row % 2 != 0 || selected)
            colour = colour.interpolatedWith (table.findColour (juce::ListBox::textColourId), selected ? 0.18f : 0.06f);
        g.fillAll (colour);
    }

    static juce::String beatText (const guerrero::RationalBeatTime& time)
    {
        auto text = juce::String ((juce::int64) time.numerator);
        if (time.denominator != 1)
            text << "/" << (juce::int64) time.denominator;
        return text;
    }

    juce::String cellText (int row, int column) const
    {
        if (row < 0 || (size_t) row >= rows.size() || column < 1 || (size_t) column > columns.size() + 1)
            return {};
        const auto& [onset, cells] = rows[(size_t) row];
        if (column == 1)
            return beatText (onset);
        const auto entry = cells.find (columns[(size_t) column - 2]);
        if (entry == cells.end())
            return {};
        const auto& cell = entry->second;
        if (view.getSelectedId() == dynamics)
        {
            if (cell.count == 0)
                return {};
            auto text = juce::String (cell.low, 3);
            if (cell.low < cell.high)
                text << "–" << juce::String (cell.high, 3);
            if (cell.unmarked != 0)
                text << " *";
            return text;
        }
        juce::StringArray values;
        if (view.getSelectedId() == pitches)
        {
            for (const auto pitch : cell.pitches)
                values.add (juce::String (pitch));
            if (cell.rests != 0)
                values.add ("rest");
        }
        else
        {
            for (const auto& duration : cell.durations)
                values.add (beatText (duration));
        }
        return values.joinIntoString (", ");
    }

    juce::String getCellTooltip (int row, int column) override { return cellText (row, column); }

    void paintCell (juce::Graphics& g, int row, int column, int width, int height, bool) override
    {
        g.setColour (table.findColour (juce::ListBox::textColourId));
        g.drawText (cellText (row, column), 6, 0, std::max (0, width - 12), height, juce::Justification::centredLeft);
    }

    enum { pitches = 1, durations, dynamics };
    std::vector<std::pair<guerrero::RationalBeatTime, ScoreView::ScoreMatrixRow>> rows;
    std::vector<ScoreView::ScoreMatrixColumn> columns;
    juce::ComboBox view;
    juce::Label details;
    juce::TableListBox table;
};

bool readUnsignedPair (const juce::String& token, std::uint32_t& first, std::uint32_t& second)
{
    const auto text = token.toStdString();
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    const auto* colon = std::find (begin, end, ':');
    if (colon == end)
        return false;
    const auto left = std::from_chars (begin, colon, first);
    const auto right = std::from_chars (colon + 1, end, second);
    return left.ec == std::errc {} && left.ptr == colon
        && right.ec == std::errc {} && right.ptr == end;
}

bool readUnsignedNumber (const juce::String& value, std::uint32_t& number)
{
    const auto text = value.trim().toStdString();
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars (text.data(), end, number);
    return result.ec == std::errc {} && result.ptr == end;
}

// A poured second-layer event is a visual copy of a main event; for documents
// written before a segment recorded its poured-event ids, fall back to
// matching the segment's embedded events by their shape in the second layer.
bool samePouredShape (const guerrero::MusicalEvent& a,
                      const guerrero::MusicalEvent& b)
{
    return a.startTime == b.startTime
        && a.duration == b.duration
        && a.voiceId == b.voiceId
        && a.materialId == b.materialId
        && a.pitch == b.pitch
        && a.chord == b.chord
        && a.dynamics == b.dynamics
        && a.sustain.code() == b.sustain.code()
        && a.articulation == b.articulation
        && a.flags == b.flags;
}

bool ownsPouredId (const guerrero::Segmentation& segment,
                   guerrero::EventId id)
{
    return std::find (segment.pouredEventIds.begin(),
                      segment.pouredEventIds.end(), id)
           != segment.pouredEventIds.end();
}

void erasePouredEventsForSegment (guerrero::Composition& composition,
                                  const guerrero::Segmentation& segment)
{
    if (! segment.pouredEventIds.empty())
    {
        composition.secondLayer.erase (
            std::remove_if (composition.secondLayer.begin(),
                            composition.secondLayer.end(),
                            [&segment] (const guerrero::MusicalEvent& event)
                            { return ownsPouredId (segment, event.id); }),
            composition.secondLayer.end());
        return;
    }
    if (segment.encapsulationSource)
        return;

    // Legacy segment without an ownership list (a document written before
    // the ids were persisted, or a segment edited by the workbench): recompute
    // the mapped events and remove the matching second-layer copies.
    const auto embedded = guerrero::embedSegmentation (composition, segment);
    if (! embedded.success)
        return;
    for (const auto& expected : embedded.events)
    {
        auto it = std::find_if (composition.secondLayer.begin(),
                                composition.secondLayer.end(),
                                [&expected] (const guerrero::MusicalEvent& e)
                                {
                                    return samePouredShape (expected, e);
                                });
        if (it == composition.secondLayer.end())
        {
            // The main events may have been transposed after the pour:
            // match the timing/voice/material shape.
            it = std::find_if (composition.secondLayer.begin(),
                               composition.secondLayer.end(),
                               [&expected] (const guerrero::MusicalEvent& e)
                               {
                                   return e.startTime == expected.startTime
                                       && e.duration == expected.duration
                                       && e.voiceId == expected.voiceId
                                       && e.materialId == expected.materialId
                                       && e.dynamics == expected.dynamics;
                               });
        }
        if (it != composition.secondLayer.end())
            composition.secondLayer.erase (it);
    }
}

int countPouredEventsForSegment (const guerrero::Composition& composition,
                                 const guerrero::Segmentation& segment)
{
    if (! segment.pouredEventIds.empty())
        return (int) std::count_if (
            composition.secondLayer.begin(), composition.secondLayer.end(),
            [&segment] (const guerrero::MusicalEvent& event)
            { return ownsPouredId (segment, event.id); });
    if (segment.encapsulationSource)
        return 0;

    const auto embedded = guerrero::embedSegmentation (composition, segment);
    if (! embedded.success)
        return 0;

    int count = 0;
    for (const auto& expected : embedded.events)
    {
        auto it = std::find_if (composition.secondLayer.begin(),
                                composition.secondLayer.end(),
                                [&expected] (const guerrero::MusicalEvent& e)
                                { return samePouredShape (expected, e); });
        if (it == composition.secondLayer.end())
            it = std::find_if (composition.secondLayer.begin(),
                               composition.secondLayer.end(),
                               [&expected] (const guerrero::MusicalEvent& e)
                               {
                                   return e.startTime == expected.startTime
                                       && e.duration == expected.duration
                                       && e.voiceId == expected.voiceId
                                       && e.materialId == expected.materialId
                                       && e.dynamics == expected.dynamics;
                               });
        if (it != composition.secondLayer.end())
            ++count;
    }
    return count;
}

void forgetPouredEvent (guerrero::Composition& composition,
                        guerrero::EventId id)
{
    for (auto& segment : composition.segmentations)
        segment.pouredEventIds.erase (
            std::remove (segment.pouredEventIds.begin(),
                         segment.pouredEventIds.end(), id),
            segment.pouredEventIds.end());
}

} // anonymous namespace

namespace {

// P7: the laboratory's metrics come from the shared table. The rows, the
// gaps, the paddings and the action widths are named there; the editors'
// own widths stay where they are, because they are the content's widths.
namespace srf = upic::ui_metrics::surfaces;
namespace met = upic::ui_metrics;

juce::String timeText (double seconds)
{
    const int total = (int) std::floor (juce::jmax (0.0, seconds));
    return juce::String (total / 60) + ":"
           + juce::String (total % 60).paddedLeft ('0', 2);
}

// The label shown for a history step: a step that carries no label (a host
// command that does not name itself) still reads as a change in the tooltip.
juce::String changeLabel (const std::string& label)
{
    return label.empty() ? juce::String ("change") : juce::String (label);
}

// A row of controls that flows left to right and wraps onto another line
// when the next control would not fit. A narrow window therefore wraps its
// buttons onto more lines instead of squeezing them to zero width, and the
// laboratory's outer viewport scrolls to the wrapped rows.
struct FlowRow
{
    juce::Rectangle<int> bounds;   // x and width are used; y is the first line
    int rowHeight = 0;
    int gap = 0;
    int lineGap = 0;
    int lineTop = 0;
    int cursorX = 0;
    bool lineHasItems = false;

    FlowRow (juce::Rectangle<int> area, int height, int itemGap, int wrappedGap)
        : bounds (area), rowHeight (height), gap (itemGap), lineGap (wrappedGap),
          lineTop (area.getY()), cursorX (area.getX())
    {
    }

    juce::Rectangle<int> take (int width, bool trim = true)
    {
        const int w = juce::jlimit (0, bounds.getWidth(), width);
        if (lineHasItems && cursorX + w > bounds.getRight())
        {
            lineTop += rowHeight + lineGap;
            cursorX = bounds.getX();
            lineHasItems = false;
        }
        auto result = juce::Rectangle<int> (cursorX, lineTop, w, rowHeight);
        cursorX += w + gap;
        lineHasItems = true;
        return trim ? result.reduced (0, 1) : result;
    }

    // Adds an extra space after the last control, but only while a line is
    // open: a wrapped line starts at the left edge again.
    void gapBefore (int pixels)
    {
        if (lineHasItems)
            cursorX += pixels;
    }

    // Takes the rest of the current line when at least `minimumWidth` remains,
    // otherwise wraps and takes a whole line.
    juce::Rectangle<int> takeRest (int minimumWidth, bool trim = false)
    {
        int available = bounds.getRight() - cursorX;
        if (lineHasItems && available < minimumWidth)
        {
            lineTop += rowHeight + lineGap;
            cursorX = bounds.getX();
            lineHasItems = false;
            available = bounds.getWidth();
        }
        auto result = juce::Rectangle<int> (cursorX, lineTop,
                                            juce::jmax (0, available), rowHeight);
        cursorX = bounds.getRight();
        lineHasItems = true;
        return trim ? result.reduced (0, 1) : result;
    }

    int finish() const
    {
        return lineTop + rowHeight - bounds.getY();
    }
};

} // anonymous namespace

const std::vector<CompositionLabComponent::ScoreLayerControl>& CompositionLabComponent::scoreLayerControls()
{
    static const std::vector<ScoreLayerControl> controls {
        {&CompositionLabComponent::pitchBtn, &ScoreView::setShowPitch, true, 60, true,
         "the score draws the pitch lines", "the score draws no pitch lines"},
        {&CompositionLabComponent::dynamicsBtn, &ScoreView::setShowDynamics, true, 82, true,
         "the score draws the dynamic marks", "the score draws no dynamic marks"},
        {&CompositionLabComponent::materialsBtn, &ScoreView::setShowMaterials, true, 82, true,
         "the score draws the material bands", "the score draws no material bands"},
        {&CompositionLabComponent::measuresBtn, &ScoreView::setShowMeasures, true, 82, true,
         "the score draws the measure lines", "the score draws no measure lines"},
        {&CompositionLabComponent::tempiBtn, &ScoreView::setShowTempi, false, 62, true,
         "the score shows tempo changes", "the score hides tempo changes"},
        {&CompositionLabComponent::massesBtn, &ScoreView::setShowMasses, true, 72, true,
         "the score draws the mass spans", "the score draws no mass spans"},
        {&CompositionLabComponent::sectionsBtn, &ScoreView::setShowSections, true, 76, true,
         "the score draws the section spans", "the score draws no section spans"},
        {&CompositionLabComponent::densityBtn, &ScoreView::setShowDensity, false, 72, false,
         "show blue event counts and orange density targets", "show the score's density map"},
        {&CompositionLabComponent::architecturalPhrasesBtn, &ScoreView::setShowArchitecturalPhrases, true, 150, false,
         "the score draws architectural phrases", "the score hides architectural phrases"},
        {&CompositionLabComponent::articulationPhrasesBtn, &ScoreView::setShowArticulationPhrases, true, 147, false,
         "the score draws articulation phrases", "the score hides articulation phrases"},
        {&CompositionLabComponent::noteNamesBtn, &ScoreView::setShowNoteNames, true, 90, false,
         "the score names the notes", "the score names no notes"},
        {&CompositionLabComponent::techniquesBtn, &ScoreView::setShowTechniques, true, 90, false,
         "the score shows legacy event marks", "the score hides legacy event marks"},
        {&CompositionLabComponent::articulationsBtn, &ScoreView::setShowArticulations, true, 104, false,
         "the score shows articulation marks", "the score hides articulation marks"},
        {&CompositionLabComponent::graceNotesBtn, &ScoreView::setShowGraceNotes, true, 105, false,
         "the score shows grace notes", "the score hides grace notes"},
        {&CompositionLabComponent::tupletsBtn, &ScoreView::setShowTuplets, false, 72, false,
         "the score shows tuplet counts", "the score hides tuplet counts"},
        {&CompositionLabComponent::tupletMeshBtn, &ScoreView::setShowTupletMesh, false, 102, false,
         "the score shows the tuplet mesh", "the score hides the tuplet mesh"},
        {&CompositionLabComponent::staffBtn, &ScoreView::setShowStaff, false, 98, false,
         "notes are shown on a timeline staff for each voice", "show a timeline staff for each voice"},
        {&CompositionLabComponent::pointerPitchBtn, &ScoreView::setShowPointerPitch, false, 112, false,
         "the pointer shows written pitch and frequency", "the pointer pitch readout is hidden"},
        {&CompositionLabComponent::bassClefBtn, &ScoreView::setBassClef, false, 88, false,
         "the voice staff uses bass clef", "the voice staff uses treble clef"},
        {&CompositionLabComponent::verticalStaffBtn, &ScoreView::setShowVerticalStaff, false, 107, false,
         "the side staff shows pitches at the pointer or edit cursor", "show a side staff for pitches at the pointer or edit cursor"},
        {&CompositionLabComponent::segmentsBtn, &ScoreView::setShowSegments, true, 82, false,
         "the score draws segment spans", "the score hides segment spans"},
        {&CompositionLabComponent::secondLayerBtn, &ScoreView::setShowSecondLayer, true, 80, false,
         "the score draws the second layer", "the score draws no second layer"},
    };
    return controls;
}

juce::StringArray CompositionLabComponent::scoreLayerNamesForTest() const
{
    juce::StringArray names;
    for (const auto& layer : scoreLayerControls())
        names.add ((this->*layer.button).getButtonText());
    return names;
}

CompositionLabComponent::CompositionLabComponent()
{
    // P7: the application's look and feel. A caption is one line here as
    // well, and a caption that does not fit is ellipsized - the tooltip
    // carries the whole caption.
    setLookAndFeel (&labLaf);

    // The whole laboratory scrolls vertically when the window is short, so a
    // control is never lost below the edge; the body keeps its minimum height
    // (labMinBodyHeight) and the content is taller than the window instead.
    labViewport.setViewedComponent (&labContent, false);
    labViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (labViewport);
    auto addLab = [this] (juce::Component& component) { labContent.addAndMakeVisible (component); };

    title.setText ("CompositionLab - multi-layer score", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addLab (title);

    addLab (newButton);
    addLab (loadButton);
    exportButton.setEnabled (false);
    saveButton.setEnabled (false);
    addLab (exportButton);
    addLab (saveButton);
    addLab (takeSampleButton);
    addLab (dumpButton);
    addLab (undoPouredButton);
    addLab (previewButton);
    addLab (removeSegmentButton);
    addLab (deleteEventButton);
    addLab (makeGraceButton);
    addLab (eraserButton);
    addLab (setMaterialButton);
    addLab (setFlavourButton);
    addLab (editDynamicsButton);
    addLab (enharmonyButton);
    addLab (zoomTimeOutButton);
    addLab (zoomTimeInButton);
    addLab (zoomPitchOutButton);
    addLab (zoomPitchInButton);
    addLab (resetViewButton);
    addLab (startMeasureBox);
    addLab (endMeasureBox);
    addLab (slotBox);
    addLab (encapsulateAreaButton);
    addLab (instantEncapsulateButton);
    addLab (encapsulateSecondLayerButton);
    addLab (relationshipBox);
    addLab (sampleVoicesEditor);
    addLab (eventsTitle);
    addLab (eventsList);
    addLab (removeFirstLayerButton);
    addLab (clearFirstLayerButton);
    addLab (segmentsTitle);
    addLab (segmentsList);

    for (const auto& layer : scoreLayerControls())
    {
        auto& button = this->*layer.button;
        button.setClickingTogglesState (true);
        addLab (button);
        button.setToggleState (layer.enabledByDefault, juce::dontSendNotification);
        (scoreView.*layer.setter) (layer.enabledByDefault);
        upic::buttonIcons::declareToggleRole (button,
            upic::ui_metrics::control_roles::parameterSwitch, layer.shown, layer.hidden);
        button.onClick = [this, layer]
        {
            const bool enabled = (this->*layer.button).getToggleState();
            (scoreView.*layer.setter) (enabled);
            if (layer.button == &CompositionLabComponent::staffBtn)
                bassClefBtn.setEnabled (enabled);
            if (layer.button == &CompositionLabComponent::secondLayerBtn && enabled)
                syncSegmentSelectionFromScore();
        };
    }
    bassClefBtn.setEnabled (staffBtn.getToggleState());

    // P7: the buttons wear the application's face, so the laboratory's
    // chrome is the application's chrome.
    for (auto* button : { &newButton, &loadButton, &importMidiButton,
                           &exportButton, &saveButton, &playButton,
                           &undoButton, &redoButton, &takeSampleButton,
                           &dumpButton, &undoPouredButton, &previewButton,
                           &removeSegmentButton, &deleteEventButton,
                           &removeFirstLayerButton, &clearFirstLayerButton,
                           &tabsViewButton })
        button->setColour (juce::TextButton::buttonColourId,
                            juce::Colour (upic::control_theme::look().buttonFace));

    voiceFilterBox.addItem ("All voices", 1);
    voiceFilterBox.setTooltip ("Show one voice or filter by peak simultaneous pitches across the displayed layers.");
    voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
    voiceFilterBox.setTooltip ("Which voices the score shows");
    voiceFilterBox.onChange = [this]
    {
        const int id = voiceFilterBox.getSelectedId();
        int voice = -1;
        if (id >= 2 && id - 2 < (int) filterVoices.size())
            voice = filterVoices[(size_t) (id - 2)];
        const int peak = id == kVoicePolyphonicItem ? -1
                       : id > kVoicePolyphonicItem && id <= kVoicePeakLastItem ? id - kVoicePolyphonicItem : 0;
        scoreView.setVoiceFilter (voice, peak);
        voicePanel.setSelectedVoice (voice);
        if (voice > 0)
            positionVoiceField.setValue (voice);
    };
    addLab (voiceFilterBox);
    scoreSystemBox.setTitle ("Score system");
    scoreSystemBox.setTooltip ("Show the full score or a named group of voices");
    scoreSystemBox.onChange = [this]
    {
        const int row = scoreSystemBox.getSelectedId() - 2;
        if (hasComposition() && row >= 0
            && (size_t) row < document->composition().scoreSystems.size())
            selectScoreSystem (document->composition().scoreSystems[(size_t) row].id);
        else
            selectScoreSystem (0);
    };
    editSystemsButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "New system...");
        menu.addItem (2, "Edit selected system...", selectedSystemId != 0);
        menu.addItem (3, "Remove selected system", selectedSystemId != 0);
        auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&editSystemsButton),
            [safe] (int item)
            {
                if (safe == nullptr || ! safe->hasComposition())
                    return;
                if (item == 1 || item == 2)
                    safe->showSystemEditor (item == 1 ? 0 : safe->selectedSystemId);
                else if (item == 3)
                    safe->removeSelectedSystem();
            });
    };
    seeDataButton.onClick = [this] { showCompositionData(); };
    addLab (scoreSystemBox);
    addLab (editSystemsButton);
    addLab (seeDataButton);

    for (int mode = 0; mode < compositionlab::kScoreColourModeCount; ++mode)
        colourBox.addItem (
            compositionlab::scoreColourModeName (
                (compositionlab::ScoreColourMode) mode),
            mode + 1);
    colourBox.setSelectedId (1, juce::dontSendNotification);
    colourBox.setTooltip ("Colour by material, pitch, voice, instrument, duration or dynamics. "
                          "Poly uses each note's level. Mono uses the strongest visible note sounding at its onset.");
    colourBox.onChange = [this]
    {
        const int mode = juce::jlimit (
            0, compositionlab::kScoreColourModeCount - 1,
            colourBox.getSelectedId() - 1);
        scoreView.setColourMode ((compositionlab::ScoreColourMode) mode);
    };
    addLab (colourBox);
    redrawScoreButton.onClick = [this]
    {
        juce::PopupMenu menu;
        juce::PopupMenu::Item durations ("Redraw Instruments–Durations");
        durations.itemID = 1;
        durations.shortcutKeyDescription = "Ctrl+R";
        menu.addItem (durations);
        juce::PopupMenu::Item pitches ("Redraw Pitches");
        pitches.itemID = 2;
        pitches.shortcutKeyDescription = "Ctrl+A";
        menu.addItem (pitches);
        if (auto* window = standaloneWindow())
        {
            juce::PopupMenu::Item fullScreen (window->isKioskMode() ? "Exit full screen" : "Enter full screen");
            fullScreen.itemID = 25;
            fullScreen.shortcutKeyDescription = "F11";
            menu.addItem (fullScreen);
        }
        menu.addSeparator();
        menu.addItem (37, "Dynamics and articulations palette...", hasComposition());
        menu.addItem (12, "Duration overview", hasComposition(), scoreView.showsDurationOverview());
        menu.addItem (38, "Thin pitch lines", hasComposition(), scoreView.showsPitchLines());
        menu.addItem (40, "Mark Brownian model points", hasComposition(), scoreView.showsBrownianPoints());
        menu.addItem (36, "Duration lines with end ticks", hasComposition(), scoreView.showsDurationLines());
        menu.addItem (13, "Measure bar below score", hasComposition(), scoreView.isMeasureBarBelowScore());
        menu.addItem (14, "Pointer time", hasComposition(), scoreView.showsPointerTime());
        menu.addItem (6, "Complete pitch information", hasComposition(), scoreView.hasCompletePitchInformation());
        menu.addItem (35, "Show dynamic hairpins", hasComposition() && dynamicsBtn.getToggleState(),
                      scoreView.showsDynamicHairpins());
        menu.addItem (7, "Dynamics beside notes", hasComposition(), scoreView.showsDynamicsBesideNotes());
        menu.addItem (11, "Working under tuplet mesh", hasComposition()
                       && ! document->composition().rhythmGrids.empty(), workingTupletMesh);
        menu.addItem (9, "Preview tuplet mesh", ! workingTupletMesh && hasComposition() && scoreView.hasSelection()
                       && ! document->composition().rhythmGrids.empty(), ! workingTupletMesh && tupletMeshPreview != nullptr);
        menu.addItem (8, "Apply tuplet mesh to selection", ! workingTupletMesh && hasComposition() && scoreView.hasSelection()
                       && ! document->composition().rhythmGrids.empty());
        juce::PopupMenu::Item staff ("Open vertical staff window");
        staff.itemID = 3;
        staff.shortcutKeyDescription = "Ctrl+P";
        staff.isEnabled = hasComposition();
        menu.addItem (staff);
        menu.addItem (41, "Combine voices in vertical staff", hasComposition(), scoreView.combinesStaffVoices());
        juce::PopupMenu::Item transpose ("Transpose selection...");
        transpose.itemID = 10;
        transpose.shortcutKeyDescription = "Ctrl+T";
        transpose.isEnabled = hasComposition() && scoreView.hasSelection();
        menu.addItem (transpose);
        juce::PopupMenu durationsMenu;
        durationsMenu.addSectionHeader ("Alt-drag a note left or right to resize");
        durationsMenu.addItem (16, "Extend to next note");
        durationsMenu.addItem (17, "Shorten to one slot");
        durationsMenu.addSeparator();
        durationsMenu.addItem (18, "Lengthen by one slot");
        durationsMenu.addItem (19, "Shorten by one slot");
        const bool hasSelection = hasComposition() && scoreView.hasSelection();
        menu.addSubMenu ("Note duration", durationsMenu, hasSelection);
        juce::PopupMenu scrollMenu;
        scrollMenu.addItem (20, "Left by one slot");
        scrollMenu.addItem (21, "Right by one slot");
        scrollMenu.addItem (22, "Left to limit");
        scrollMenu.addItem (23, "Right to limit");
        menu.addSubMenu ("Scroll selection", scrollMenu, hasSelection);
        juce::PopupMenu replace;
        replace.addItem (27, "Keep copied colours");
        replace.addItem (28, "Use selected note colour");
        menu.addSubMenu ("Replace note with copy", replace, hasSelection && ! copiedScoreEvents.empty()
                         && scoreView.selectedEvents().size() == 1 && ! scoreView.selectedEvents().front().secondLayer);
        menu.addItem (4, "Score filters...", hasComposition());
        menu.addItem (15, "Choose voices...", hasComposition());
        menu.addItem (24, "Instrument colours...", hasComposition());
        const auto ids = playbackMaterials();
        juce::PopupMenu colours;
        colours.addItem (26, "Play all", ! mutedMaterials.empty());
        colours.addSeparator();
        juce::PopupMenu guides;
        guides.addItem (30, "Show sealed notes in white", true, scoreView.showsSealed());
        guides.addItem (31, "Seal selection", hasSelection);
        guides.addItem (32, "Unseal selection", hasSelection);
        guides.addItem (33, "Fit selection to harmony...", hasSelection);
        guides.addItem (34, "Fit from scale...", hasSelection);
        guides.addItem (39, "Fit from copied pitches...", hasSelection && ! copiedScoreEvents.empty());
        menu.addSubMenu ("Sealed notes", guides, hasComposition());
        constexpr int firstMaterial = 100;
        int command = firstMaterial;
        for (auto id : ids)
            colours.addItem (command++, "Material " + juce::String (id), true, ! mutedMaterials.count (id));
        menu.addSubMenu ("Playback colours", colours, ! ids.empty());
        menu.addItem (5, "Clear score filters", scoreView.scoreVoiceFilter().has_value()
                      || ! scoreView.scoreMaterialFilter().empty() || ! scoreView.scoreInstrumentFilter().empty());
        auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&redrawScoreButton),
                           [safe, ids, firstMaterial] (int item)
        {
            if (safe == nullptr)
                return;
            if (item == 26)
                safe->setMutedMaterials ({});
            else if (item == 27 || item == 28)
                safe->replaceNoteWithCopy (item == 28);
            else if (item == 37)
                safe->showExpressionPalette();
            else if (item == 30)
                safe->scoreView.setShowSealed (! safe->scoreView.showsSealed());
            else if (item == 31 || item == 32)
                safe->editHarmonicGuides (item == 31);
            else if (item == 39)
                safe->showCopiedScaleFit();
            else if (item == 33 || item == 34)
                safe->showHarmonicFit (item == 34);
            else if (item >= firstMaterial && item - firstMaterial < (int) ids.size())
            {
                const auto id = *std::next (ids.begin(), item - firstMaterial);
                auto muted = safe->mutedMaterials;
                if (! muted.erase (id))
                    muted.insert (id);
                safe->setMutedMaterials (std::move (muted));
            }
            else if (item == 3)
                safe->scoreView.showVerticalStaffWindow();
            else if (item == 41)
                safe->scoreView.setCombineStaffVoices (! safe->scoreView.combinesStaffVoices());
            else if (item == 4)
                safe->showScoreFilterEditor();
            else if (item == 5)
                safe->setScoreFilters ({}, {}, {});
            else if (item == 6)
                safe->scoreView.setCompletePitchInformation (! safe->scoreView.hasCompletePitchInformation());
            else if (item == 7)
                safe->scoreView.setDynamicsBesideNotes (! safe->scoreView.showsDynamicsBesideNotes());
            else if (item == 40)
                safe->scoreView.setShowBrownianPoints (! safe->scoreView.showsBrownianPoints());
            else if (item == 38)
                safe->scoreView.setPitchLines (! safe->scoreView.showsPitchLines());
            else if (item == 36)
                safe->scoreView.setDurationLines (! safe->scoreView.showsDurationLines());
            else if (item == 35)
                safe->scoreView.setDynamicHairpins (! safe->scoreView.showsDynamicHairpins());
            else if (item == 8)
                safe->applySelectedTupletMesh();
            else if (item == 9)
                safe->toggleTupletMeshPreview();
            else if (item == 10)
                safe->showTransposition();
            else if (item == 11)
                safe->toggleWorkingTupletMesh();
            else if (item == 12)
                safe->scoreView.setShowDurationOverview (! safe->scoreView.showsDurationOverview());
            else if (item == 13)
                safe->scoreView.setMeasureBarBelowScore (! safe->scoreView.isMeasureBarBelowScore());
            else if (item == 14)
                safe->scoreView.setShowPointerTime (! safe->scoreView.showsPointerTime());
            else if (item == 15)
                safe->showScoreVoicePicker();
            else if (item >= 16 && item <= 19)
                safe->editSelectedDurations (item == 16 || item == 18, item >= 18);
            else if (item >= 20 && item <= 23)
                safe->scrollSelectedNotes (item == 21 || item == 23, item >= 22);
            else if (item == 24)
                safe->showInstrumentColourEditor();
            else if (item == 25)
                safe->toggleFullScreen();
            else if (item == 1 || item == 2)
                safe->redrawScore (item == 2);
        });
    };
    scoreView.onRedrawScore = [this] (bool pitches) { redrawScore (pitches); };
    scoreView.onToggleMeasures = [this]
    {
        measuresBtn.setToggleState (! measuresBtn.getToggleState(), juce::sendNotificationSync);
    };
    scoreView.onToolShortcut = [this] (const juce::KeyPress& key)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && stopMouseExpression())
            return true;
        if (! hasComposition())
            return false;
        const auto code = key.getKeyCode();
        const auto mods = key.getModifiers().getRawFlags() & juce::ModifierKeys::allKeyboardModifiers;
        if (mods == (juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier))
        {
            if (code == 'R' || code == 'r' || code == 'E' || code == 'e')
            {
                showScoreMatrix (code == 'E' || code == 'e');
                return true;
            }
        }
        if (mods != juce::ModifierKeys::ctrlModifier)
            return false;
        if (code == 'P' || code == 'p')
        {
            scoreView.showVerticalStaffWindow();
            return true;
        }
        if (code == 'I' || code == 'i')
        {
            showInstrumentEditor();
            return true;
        }
        if (! scoreView.hasSelection())
            return false;
        switch (code)
        {
            case 'T': case 't': showTransposition(); return true;
            case 'D': case 'd': showEraser(); return true;
            case 'E': case 'e': showEnharmony(); return true;
            default: return false;
        }
    };
    addLab (redrawScoreButton);
    editInstrumentsButton.onClick = [this] { showInstrumentEditor(); };
    editInstrumentsButton.setTooltip ("Assign instruments to score voices (Ctrl+I)");
    addLab (editInstrumentsButton);

    voicePanel.onVoiceSelected = [this] (int voice)
    {
        int id = 1;
        if (voice >= 0)
        {
            for (size_t i = 0; i < filterVoices.size(); ++i)
                if (filterVoices[i] == voice)
                {
                    id = 2 + (int) i;
                    break;
                }
        }
        if (id == 1)
            voicePanel.setSelectedVoice (-1);
        voiceFilterBox.setSelectedId (id, juce::sendNotificationSync);
    };
    voicePanel.onDeleteVoice = [this] (int voice) { deleteVoice (voice); };

    recentBox.setTextWhenNothingSelected ("Recent documents...");
    recentBox.setTooltip ("Open a recently loaded or saved composition");
    recentBox.onChange = [this]
    {
        const int id = recentBox.getSelectedId();
        if (id < 1 || id - 1 >= recentFiles.size())
            return;
        const auto path = recentFiles[id - 1];
        recentBox.setSelectedId (0, juce::dontSendNotification);
        loadDocument (juce::File (path));
    };
    addLab (recentBox);

    status.setFont (juce::Font (juce::FontOptions (13.0f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setText ("Load a composition to see its score.", juce::dontSendNotification);
    addLab (status);

    addLab (scoreView);
    // Every tab page sits in its own vertical viewport with a minimum content
    // size, so a short window scrolls the panel instead of cutting its lower
    // controls away. The tab bar itself stays fixed above the viewport.
    auto addScrollableTab = [this] (const juce::String& name, juce::Component& panel)
    {
        auto viewport = std::make_unique<juce::Viewport>();
        viewport->setViewedComponent (&panel, false);
        viewport->setScrollBarsShown (true, true);
        auto* page = viewport.get();
        tabViewports.push_back (std::move (viewport));
        tabs.addTab (name, juce::Colour (0xff23252e), page, false);
    };
    addScrollableTab ("Generate", generatorPanel);
    addScrollableTab ("Modulate", modulationPanel);
    addScrollableTab ("Reduce", reductionPanel);
    addScrollableTab ("3D station", stationPanel);
    addScrollableTab ("Export", exportPanel);
    addScrollableTab ("Voices", voicePanel);
    addScrollableTab ("Composition", compositionTree);
    compositionTree.onSelection = [this] (const auto& events, bool isolate)
    {
        scoreView.selectTreeEvents (events, isolate);
        if (onCompositionTreeSelection)
            onCompositionTreeSelection (events);
    };
    addLab (tabs);
    // The first addTab above has already made the Generate page current, so
    // this hook never fires during construction - only when a page arrives
    // later, from a click on the bar or from selectTab.
    tabs.onPageShown = [this] (int index) { pageBecameCurrent (index); };

    addLab (startScreen);
    startScreen.onCreate = [this] (const compositionlab::StarterOptions& options)
    { createStarter (options); };
    startScreen.onOpen = [this] { chooseDocument(); };
    startScreen.onOpenRecent = [this] (const juce::String& path)
    { loadDocument (juce::File (path)); };
    startScreen.onCancel = [this] { hideStartScreen(); };
    startScreen.onClearRecent = [this] { clearRecent(); };
    startScreen.onRemoveMissing = [this] { removeMissingRecent(); };
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    startScreen.setCanCancel (false);
    startScreen.setVisible (true);

    generatorPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (generatorPanel.previewEvents(), generatorPanel.previewUsesPassColours(),
                                    generatorPanel.previewRecipe());
    };
    generatorPanel.getSelectedScoreEvents = [this] { return selectedScoreEvents(); };
    generatorPanel.onAuditionRequested = [this] (const guerrero::Composition& audition,
                                                 guerrero::OfflineRenderTimbre timbre, bool repeat)
    {
        stopPlayback();
        if (standalonePlayback)
            return startStandalonePlayback (audition, timbre, repeat);
        return onAuditionRequested != nullptr ? onAuditionRequested (audition, timbre, repeat)
                                              : juce::String ("Playback needs the shared host audio.");
    };
    generatorPanel.onAuditionStopped = [this] { stopPlayback(); };
    generatorPanel.onObjectOpened = [this] (const auto& material, const auto& source)
    {
        stationPanel.loadGeometryPoints (material.objectPoints, source, material.objectVoices, material.objectMaterials);
        selectTab (3);
    };
    generatorPanel.onObjectFileRequested = [this]
    {
        selectTab (3);
        stationPanel.importGeometryFile();
    };
    generatorPanel.makeSectionSender = [this]() -> GeneratorLabPanel::SectionSender
    {
        if (! hasComposition())
            return {};
        auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
        auto* owner = document;
        const auto revision = owner->revision();
        return [safe, owner, revision] (guerrero::MassId massId, const auto& plan) -> juce::String
        {
            if (safe == nullptr || safe->document != owner || owner->revision() != revision)
                return "The score changed. Reopen Work L-system.";
            auto& score = owner->composition();
            if (plan.empty() || plan.size() + score.sections.size() > guerrero::limits::kMaxSectionsPerComposition)
                return "Too many sections for this score. Choose an earlier iteration.";
            if (std::none_of (score.masses.begin(), score.masses.end(),
                              [massId] (const auto& mass) { return mass.id == massId; }))
                return "Choose a sound mass from the score.";
            std::set<guerrero::SectionId> used;
            for (const auto& section : score.sections)
                used.insert (section.id);
            guerrero::SectionId next = 1;
            int index = 0;
            for (const auto& entry : plan)
            {
                while (used.count (next))
                    ++next;
                guerrero::FormalSection section;
                section.id = next++;
                section.name = std::string ("L ") + std::to_string (++index) + " " + entry.symbol;
                section.startTime = entry.start;
                section.duration = entry.duration;
                section.massIds = {massId};
                score.sections.push_back (std::move (section));
            }
            if (! safe->recordDocumentChange ("Add L-system sections"))
                return safe->status.getText();
            safe->refreshAfterEdit();
            safe->status.setText ("Added " + juce::String (index) + " L-system sections.", juce::dontSendNotification);
            return {};
        };
    };
    generatorPanel.onCopyForPaste = [this] (auto events, const juce::String& source)
    {
        sortClipboardEvents (events);
        setScoreClipboard (std::move (events));
        status.setText (source + " copied. Choose a voice and slot, then Paste.",
                        juce::dontSendNotification);
    };
    modulationPanel.getSelectedPrimaryIds = [this]
    {
        std::vector<guerrero::EventId> ids;
        for (const auto& ref : scoreView.selectedEvents())
        {
            if (ref.secondLayer)
                return std::vector<guerrero::EventId> {};
            ids.push_back (ref.id);
        }
        return ids;
    };
    modulationPanel.onTintChanged = [this] (const auto& ids) { scoreView.setModulationTint (ids); };
    modulationPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (modulationPanel.previewEvents());
    };
    auto refreshDocument = [this] (const juce::String& label)
    {
        if (! recordDocumentChange (label))
            return;
        refreshAfterEdit();
        status.setText (label + ": "
                            + juce::String ((int) document->composition().events.size())
                            + " events.",
                        juce::dontSendNotification);
    };
    generatorPanel.onDocumentChanged = refreshDocument;
    const auto prepareScoreTiming = [this] (auto& events)
    {
        return convertWorkingMeshTimes (events) ? juce::String() : status.getText();
    };
    generatorPanel.prepareScoreTiming = prepareScoreTiming;
    generatorPanel.prepareReplayTiming = [this] (auto& events)
    {
        return convertWorkingMeshTimes (events, guerrero::MeshDirection::ToSubdivisions)
            ? juce::String() : status.getText();
    };
    modulationPanel.onDocumentChanged = refreshDocument;
    reductionPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (reductionPanel.previewEvents());
    };
    stationPanel.onPreviewChanged = [this]
    {
        scoreView.setPreviewEvents (stationPanel.previewEvents());
    };
    reductionPanel.onDocumentChanged = refreshDocument;
    reductionPanel.getScoreCopy = [this] { return copiedScoreEvents; };
    reductionPanel.onCopyForPaste = [this] (auto events) { setScoreClipboard (std::move (events)); };
    stationPanel.onDocumentChanged = refreshDocument;
    stationPanel.scoreEventsForImport = [this]() -> const std::vector<guerrero::MusicalEvent>&
    {
        const auto& score = workingTupletMesh && tupletMeshPreview != nullptr
            ? *tupletMeshPreview : document->composition();
        return score.events;
    };
    stationPanel.prepareScoreTiming = prepareScoreTiming;
    stationPanel.selectedScoreEventsForImport = [this] { return selectedScoreEvents(); };
    stationPanel.onWorkspaceChange = [this] (std::shared_ptr<const guerrero::station::Workspace> workspace,
                                              std::string& error)
    {
        if (! hasComposition())
        {
            error = "Open a composition first.";
            return false;
        }
        const auto& previous = document->composition().stationWorkspace;
        if (previous && workspace && guerrero::station::saveWorkspace (*previous) == guerrero::station::saveWorkspace (*workspace))
            return true;
        const auto label = workspace ? "Keep Station model" : "Remove Station model";
        if (! document->editComposition ([&] (auto& score, std::string& failure)
            {
                score.stationWorkspace = std::move (workspace);
                if (! score.stationWorkspace)
                    return true;
                const auto saved = guerrero::saveComposition (score);
                failure = saved.error;
                return saved.success;
            }, error, label))
            return false;
        refreshAfterEdit();
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
        return true;
    };
    stationPanel.onCopyForPaste = [this] (const auto& events)
    {
        setScoreClipboard (events);
        status.setText ("Station projection copied. Choose a voice and slot, then Paste.",
                        juce::dontSendNotification);
    };
    modulationPanel.onUndoRequested = [this] { undoDocument(); };
    reductionPanel.onUndoRequested = [this] { undoDocument(); };
    stationPanel.onUndoRequested = [this] { undoDocument(); };

    setWantsKeyboardFocus (true);
    undoButton.setTooltip ("Undo the last document change (Ctrl+Z)");
    redoButton.setTooltip ("Redo the last undone change (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { undoDocument(); };
    redoButton.onClick = [this] { redoDocument(); };
    addLab (undoButton);
    addLab (redoButton);
    syncHistoryButtons();

    addLab (playButton);
    playButton.setEnabled (false);
    playheadSlider.setRange (0.0, 1.0, 0.0);
    playheadSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    playheadSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    playheadSlider.setEnabled (false);
    playheadSlider.setTooltip ("Drag to scrub the audition");
    playheadSlider.onValueChange = [this]
    {
        if (! hasComposition())
            return;
        if (! standalonePlayback)
        {
            const PlaybackStatus state = onPlaybackState != nullptr
                                             ? onPlaybackState()
                                             : PlaybackStatus {};
            const double fraction = playheadSlider.getValue();
            if (onSeekRequested != nullptr)
                onSeekRequested (fraction);
            playheadLabel.setText (
                timeText (fraction * state.lengthSeconds) + " / "
                    + timeText (state.lengthSeconds),
                juce::dontSendNotification);
            scoreView.setPlayheadSeconds (fraction * state.lengthSeconds);
            return;
        }
        if (playback == nullptr)
            return;
        const double length = playback->lengthSeconds();
        playback->seekSeconds (playheadSlider.getValue() * length);
        playheadLabel.setText (
            timeText (playheadSlider.getValue() * length) + " / "
                + timeText (length),
            juce::dontSendNotification);
        scoreView.setPlayheadSeconds (playheadSlider.getValue() * length);
    };
    addLab (playheadSlider);
    playheadLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    playheadLabel.setColour (juce::Label::textColourId,
                             juce::Colour (0xffb8bdc8));
    playheadLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    addLab (playheadLabel);
    playButton.setTooltip ("Audition the composition through the audio device");
    playButton.onClick = [this] { togglePlayback(); };

    // Lab layout: one button toggles the body between the tabs screen and the
    // score grid; its caption says what pressing it shows next.
    tabsViewButton.setTooltip ("Show the tabs panel instead of the score grid");
    tabsViewButton.onClick = [this] { setTabsView (! tabsTakeOver); };
    addLab (tabsViewButton);

    newButton.onClick = [this] { showStartScreen(); };

    loadButton.onClick = [this] { chooseDocument(); };
    importMidiButton.onClick = [this] { importMidi(); };
    addLab (importMidiButton);

    exportButton.onClick = [this]
    {
        if (! hasComposition())
        {
            status.setText ("Load a composition first.", juce::dontSendNotification);
            return;
        }
        exportChooser = std::make_unique<juce::FileChooser> (
            "Export the composition as MusicXML", juce::File(), "*.musicxml");
        exportChooser->launchAsync (
            juce::FileBrowserComponent::saveMode
                | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (file == juce::File() || ! hasComposition())
                    return;
                const auto exported =
                    guerrero::exportCompositionMusicXml (document->composition());
                if (! exported.success)
                {
                    status.setText ("Export failed: " + juce::String (exported.error),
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
                status.setText ("Exported " + file.getFileName()
                                    + (exported.lossy ? " (lossy)" : ""),
                                juce::dontSendNotification);
            });
    };

    saveButton.onClick = [this]
    {
        if (! hasComposition())
        {
            status.setText ("Load a composition first.", juce::dontSendNotification);
            return;
        }
        saveChooser = std::make_unique<juce::FileChooser> (
            "Save the composition document", juce::File(), "*.json");
        saveChooser->launchAsync (
            juce::FileBrowserComponent::saveMode
                | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (file == juce::File() || ! hasComposition())
                    return;
                juce::String error;
                if (! document->saveToURL (juce::URL (file), error))
                {
                    status.setText ("Save failed: " + error,
                                    juce::dontSendNotification);
                    return;
                }
                status.setText ("Saved " + file.getFileName(), juce::dontSendNotification);
                rememberRecent (file);
            });
    };

    slotBox.addItem ("8 slots", 8);
    slotBox.addItem ("16 slots (working)", guerrero::limits::kEncapsulationSlotLimit);
    slotBox.addItem ("32 slots (extension)", guerrero::limits::kMaxSegmentationSlots);
    slotBox.setSelectedId (guerrero::limits::kEncapsulationSlotLimit, juce::dontSendNotification);
    slotBox.setTooltip ("Slot limit a segmentation may use (16 is the working limit)");

    relationshipBox.addItem ("Proportional", 1);
    relationshipBox.addItem ("Equal mesh", 2);
    relationshipBox.setSelectedId (1, juce::dontSendNotification);
    relationshipBox.setTooltip ("How the poured second layer's mesh relates to the first layer's");
    startMeasureBox.setTooltip ("First measure of the range the encapsulation reads");
    endMeasureBox.setTooltip ("Last measure of the range the encapsulation reads");

    sampleVoicesEditor.setText ("all", juce::dontSendNotification);
    sampleVoicesEditor.setTooltip (
        "Source voices in click order (for example 1, 3, 5); 'all' samples every voice.");
    sampleVoicesEditor.setMultiLine (false);
    sampleVoicesEditor.setReturnKeyStartsNewLine (false);
    sampleVoicesEditor.setInputRestrictions (48, "0123456789, ");
    sampleVoicesEditor.setFont (juce::Font (juce::FontOptions (13.0f)));

    eventsTitle.setText ("Events (first layer)", juce::dontSendNotification);
    eventsTitle.setFont (juce::Font (juce::FontOptions (12.0f)));
    eventsTitle.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    firstLayerListModel.owner = this;
    eventsList.setModel (&firstLayerListModel);
    eventsList.setMultipleSelectionEnabled (true);
    eventsList.setRowHeight (20);
    eventsList.setOutlineThickness (1);
    eventsList.setColour (juce::ListBox::backgroundColourId,
                          juce::Colour (0xff14161c));
    eventsList.setColour (juce::ListBox::outlineColourId,
                          juce::Colour (0xff2a2c36));
    eventsList.setColour (juce::ListBox::textColourId,
                          juce::Colour (0xffd8dbe4));
    removeFirstLayerButton.setTooltip (
        "Delete the selected first-layer event(s) (undoable)");
    removeFirstLayerButton.setEnabled (false);
    removeFirstLayerButton.onClick = [this] { removeSelectedFirstLayerEvents(); };
    clearFirstLayerButton.setTooltip (
        "Delete every first-layer event (second-layer pours are kept)");
    clearFirstLayerButton.setEnabled (false);
    clearFirstLayerButton.onClick = [this] { clearFirstLayerEvents(); };

    segmentsTitle.setText ("Segments (second-layer pours)", juce::dontSendNotification);
    segmentsTitle.setFont (juce::Font (juce::FontOptions (12.0f)));
    segmentsTitle.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    segmentsList.setModel (this);
    segmentsList.setRowHeight (20);
    segmentsList.setOutlineThickness (1);
    segmentsList.setColour (juce::ListBox::backgroundColourId,
                            juce::Colour (0xff14161c));
    segmentsList.setColour (juce::ListBox::outlineColourId,
                            juce::Colour (0xff2a2c36));
    segmentsList.setColour (juce::ListBox::textColourId,
                            juce::Colour (0xffd8dbe4));

    takeSampleButton.onClick = [this] { takeSample(); };
    encapsulateAreaButton.setTooltip (
        "Prepare the selected measure range for one score slot. Preview or Dump to second layer next.");
    encapsulateAreaButton.onClick = [this] { encapsulateArea (false); };
    instantEncapsulateButton.setTooltip (
        "Pour the selected measure range into the chosen voice and slot in one step. "
        "The chosen voice supplies both meshes, and the slot menu sets the source limit.");
    instantEncapsulateButton.onClick = [this] { encapsulateArea (true); };
    encapsulateSecondLayerButton.setTooltip (
        "Use second-layer events as the source. The chosen voice's rhythmic grid stays the same.");
    encapsulateSecondLayerButton.onClick = [this]
    {
        const auto start = startMeasureBox.getSelectedId();
        const auto end = endMeasureBox.getSelectedId();
        refreshMeasureBoxes();
        if (start > 0 && end <= endMeasureBox.getNumItems())
        {
            startMeasureBox.setSelectedId (start, juce::dontSendNotification);
            endMeasureBox.setSelectedId (end, juce::dontSendNotification);
        }
    };
    dumpButton.onClick = [this] { dumpSample(); };
    undoPouredButton.onClick = [this] { undoPoured(); };
    previewButton.onClick = [this] { previewSample(); };
    removeSegmentButton.onClick = [this] { removeSelectedSegment(); };

    deleteEventButton.setEnabled (false);
    deleteEventButton.setTooltip (
        "Delete the selected event(s) from the document (Del)");
    deleteEventButton.onClick = [this] { deleteSelectedEvents(); };
    makeGraceButton.setEnabled (false);
    makeGraceButton.setTooltip ("Turn the selected pitched events into unmetered grace notes");
    makeGraceButton.onClick = [this] { makeSelectedGraceNotes(); };
    eraserButton.setEnabled (false);
    eraserButton.setTooltip ("Erase notes or attributes within the current score selection (Ctrl+D)");
    eraserButton.onClick = [this] { showEraser(); };
    setMaterialButton.setEnabled (false);
    setMaterialButton.setTooltip ("Assign a material ID to the selected score events");
    setMaterialButton.onClick = [this] { showCategoryEditor (false); };
    setFlavourButton.setEnabled (false);
    setFlavourButton.setTooltip ("Assign or clear the flavour colour of the selected score events");
    setFlavourButton.onClick = [this] { showCategoryEditor (true); };
    editDynamicsButton.setEnabled (false);
    editDynamicsButton.setTooltip (expressionTooltip);
    editDynamicsButton.onClick = [this] { if (! stopMouseExpression()) showDynamicsEditor(); };
    enharmonyButton.setEnabled (false);
    enharmonyButton.setTooltip ("Choose sharp or flat spelling for selected pitches (Ctrl+E)");
    enharmonyButton.onClick = [this] { showEnharmony(); };
    scoreView.onDurationDrag = [this] (int steps)
    {
        editSelectedDurations (steps > 0, true, std::abs (steps));
    };
    scoreView.onSelectionChanged = [this]
    {
        if (! workingTupletMesh)
            clearTupletMeshPreview();
        deleteEventButton.setEnabled (scoreView.hasSelection());
        makeGraceButton.setEnabled (scoreView.hasSelection());
        eraserButton.setEnabled (scoreView.hasSelection());
        setMaterialButton.setEnabled (scoreView.hasSelection());
        setFlavourButton.setEnabled (scoreView.hasSelection());
        editDynamicsButton.setEnabled (scoreView.hasSelection() || scoreView.onNoteTap);
        enharmonyButton.setEnabled (scoreView.hasSelection());
        copyScoreButton.setEnabled (scoreView.hasSelection());
        syncSegmentSelectionFromScore();
    };
    scoreView.onDeleteEvent = [this] (bool secondLayer, guerrero::EventId id)
    {
        deleteSelectedEvent (secondLayer, id);
    };
    scoreView.onDeleteSelection = [this] { deleteSelectedEvents(); };

    zoomTimeOutButton.setTooltip ("Zoom out in time");
    zoomTimeInButton.setTooltip ("Zoom in in time");
    zoomPitchOutButton.setTooltip ("Zoom out in pitch");
    zoomPitchInButton.setTooltip ("Zoom in in pitch");
    resetViewButton.setTooltip ("Reset the score view (Home)");
    zoomTimeOutButton.onClick = [this] { scoreView.zoomTime (1.25); };
    zoomTimeInButton.onClick = [this] { scoreView.zoomTime (0.8); };
    zoomPitchOutButton.onClick = [this] { scoreView.zoomPitch (1.25); };
    zoomPitchInButton.onClick = [this] { scoreView.zoomPitch (0.8); };
    resetViewButton.onClick = [this] { scoreView.resetView(); };
    jumpSectionButton.onClick = [this] { showSectionJumpList(); };
    jumpSectionButton.setTooltip ("Frame a formal section in the score");
    addLab (jumpSectionButton);
    rhythmGridButton.onClick = [this] { chooseRhythmGridMeasure(); };
    rhythmGridButton.setTooltip ("Edit beat subdivisions for a voice and measure");
    addLab (rhythmGridButton);
    repeatNotesButton.onClick = [this] { showRepeatedNotesEditor(); };
    repeatNotesButton.setTooltip ("Split notes in one voice into equal attacks or a weighted duration pattern");
    addLab (repeatNotesButton);

    positionVoiceField.setCaptionWidth (40);
    positionVoiceField.setTooltip ("Voice whose rhythmic grid defines the slot");
    positionSlotField.setCaptionWidth (32);
    positionSlotField.setTooltip ("One-based general slot in the voice's rhythmic grid");
    jumpSlotButton.onClick = [this]
    {
        if (commitScorePosition())
            jumpToSlot ((guerrero::VoiceId) positionVoiceField.getValue(),
                        (std::uint32_t) positionSlotField.getValue());
    };
    dynamicsMatrixButton.onClick = [this] { showScoreMatrix (true); };
    dynamicsMatrixButton.setTooltip ("Review dynamics for visible score events ("
        + juce::KeyPress ('E', juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier, 0)
              .getTextDescription() + ")");
    addLab (dynamicsMatrixButton);
    scoreMatrixButton.onClick = [this] { showScoreMatrix (false); };
    scoreMatrixButton.setTooltip ("Review pitches and durations for visible score events ("
        + juce::KeyPress ('R', juce::ModifierKeys::altModifier | juce::ModifierKeys::commandModifier, 0)
              .getTextDescription() + ")");
    addLab (scoreMatrixButton);
    polyphonyButton.onClick = [this] { showPolyphonyReview(); };
    addLab (polyphonyButton);
    screenColourButton.onClick = [this] { showScreenColourEditor(); };
    screenColourButton.setTooltip ("Tint the score grid background");
    addLab (screenColourButton);
    firstMeasureButton.onClick = [this] { showFirstMeasureEditor(); };
    addLab (firstMeasureButton);
    tempoMapButton.onClick = [this] { showTempoMapMenu(); };
    tempoMapButton.setTooltip ("Edit, load or save tempo changes at exact quarter-note beat positions");
    addLab (tempoMapButton);
    densityMapButton.onClick = [this] { showDensityMenu(); };
    densityMapButton.setTooltip ("Edit measure targets or compare them with the current System");
    addLab (densityMapButton);
    pitchInformationButton.onClick = [this] { showPitchInformation(); };
    addLab (pitchInformationButton);
    insertSlotButton.onClick = [this] { showInsertAtSlot(); };
    copyScoreButton.setEnabled (false);
    pasteScoreButton.setEnabled (false);
    pasteModifyButton.setEnabled (false);
    copyScoreButton.setTooltip ("Copy selected score events");
    pasteScoreButton.setTooltip ("Paste at the chosen voice and slot");
    pasteModifyButton.setTooltip ("Transpose, scale, reverse in time or invert the copied events while pasting");
    loadScoreClipboardButton.setTooltip ("Stage notes from a saved Lab composition or handoff");
    loadScoreClipboardButton.onClick = [this] { chooseScoreClipboardFile (false); };
    addLab (loadScoreClipboardButton);
    saveScoreClipboardButton.setEnabled (false);
    saveScoreClipboardButton.setTooltip ("Save the staged score events as a Lab handoff file");
    saveScoreClipboardButton.onClick = [this] { chooseScoreClipboardFile (true); };
    addLab (saveScoreClipboardButton);
    clearScoreClipboardButton.setEnabled (false);
    clearScoreClipboardButton.setTooltip ("Release the staged score events");
    clearScoreClipboardButton.onClick = [this]
    {
        setScoreClipboard ({});
        status.setText ("Cleared the score copy.", juce::dontSendNotification);
    };
    addLab (clearScoreClipboardButton);
    copyScoreButton.onClick = [this] { copyScoreSelection(); };
    pasteScoreButton.onClick = [this]
    {
        if (commitScorePosition())
            pasteScoreAtSlot ((guerrero::VoiceId) positionVoiceField.getValue(),
                              (std::uint32_t) positionSlotField.getValue(), std::nullopt);
    };
    pasteModifyButton.onClick = [this] { showPasteModify(); };
    scoreView.onCopySelection = copyScoreButton.onClick;
    scoreView.onPasteSelection = pasteScoreButton.onClick;
    addLab (positionVoiceField);
    addLab (positionSlotField);
    addLab (jumpSlotButton);
    addLab (insertSlotButton);
    addLab (copyScoreButton);
    addLab (pasteScoreButton);
    addLab (pasteModifyButton);

    // U11's lab half: this tree is never named by anything else. In the
    // unified application the laboratory is built after the shell's
    // constructor pass has run, and the standalone window has no shell at
    // all - so the laboratory names itself by the same rule: a name comes
    // from the wording the control already carries, and nothing is invented
    // for the reader.
    upic::a11y::nameEverything (*this);
}

void CompositionLabComponent::setDocument (upic::GuerreroDocument* newDocument)
{
    expressionPalette.reset();
    stopMouseExpression();
    stopPlayback();
    workingTupletMesh = false;
    clearTupletMeshPreview();
    if (newDocument != document)
    {
        selectedSystemId = 0;
        voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
        scoreView.setVoiceFilter (-1);
    }
    document = newDocument;
    hasSample = false;

    if (! hasComposition())
    {
        // The panels and views must not keep a pointer into a previous
        // document's composition.
        generatorPanel.setComposition (nullptr);
        modulationPanel.setComposition (nullptr);
        reductionPanel.setComposition (nullptr);
        stationPanel.setComposition (nullptr);
        exportPanel.setComposition (nullptr);
        voicePanel.setComposition (nullptr);
        compositionTree.setComposition (nullptr);
        scoreView.setComposition (nullptr);
        refreshScoreSystems();
        refreshMeasureBoxes();
        refreshSegments();
        refreshEvents();
        syncHistoryButtons();
        playButton.setEnabled (false);
        exportButton.setEnabled (false);
        saveButton.setEnabled (false);
        status.setText ("Create or load a composition to begin.",
                        juce::dontSendNotification);
        // Entering the lab with no document offers the starter / open flow.
        // The start screen cannot be cancelled: there is nothing behind it.
        showStartScreen();
        return;
    }

    syncDocumentViews (true, true);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    status.setText ("Document: "
                        + juce::String ((int) document->composition().events.size())
                        + " events, revision "
                        + juce::String ((juce::int64) document->revision()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::refreshFromDocument (bool reopenStation)
{
    if (! hasComposition())
        return;

    if (isPlaybackActive())
        stopPlayback();
    hasSample = false;

    syncDocumentViews (true, reopenStation);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    if (startScreen.isVisible())
        hideStartScreen();
    else
        resized();
    scoreView.repaint();
    status.setText ("Document: "
                        + juce::String ((int) document->composition().events.size())
                        + " events, revision "
                        + juce::String ((juce::int64) document->revision()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::syncDocumentViews (bool clearPreview, bool reopenStation)
{
    stopMouseExpression();
    if (! hasComposition())
        return;

    clearTupletMeshPreview();
    if (! mutedMaterials.empty())
        setMutedMaterials ({});
    // Every panel and view reads the shared document's composition in place.
    auto& composition = document->composition();
    scoreView.setComposition (&composition);
    generatorPanel.setComposition (&composition);
    modulationPanel.setComposition (&composition);
    reductionPanel.setComposition (&composition);
    stationPanel.setComposition (&composition, reopenStation);
    exportPanel.setComposition (&composition);
    voicePanel.setComposition (&composition);
    compositionTree.setComposition (&composition);
    if (clearPreview)
        scoreView.setPreviewEvents (nullptr);
    refreshScoreSystems();
    refreshMeasureBoxes();
    refreshSegments();
    refreshEvents();
    syncHistoryButtons();
    if (workingTupletMesh)
        workingTupletMesh = showTupletMeshPreview (true);
}

void CompositionLabComponent::importStationPassage()
{
    stationPanel.importCurrentSelection();
}

void CompositionLabComponent::showStartScreen()
{
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    startScreen.setCanCancel (hasComposition());
    startScreen.setVisible (true);
    resized();
    startScreen.toFront (false);
    // The recent list may have rebuilt the screen's rows while it was
    // hidden; name the screen's tree again once it is dressed and laid out.
    upic::a11y::nameEverything (startScreen);
}

void CompositionLabComponent::hideStartScreen()
{
    startScreen.setVisible (false);
    resized();
}

void CompositionLabComponent::createStarter (
    const compositionlab::StarterOptions& options)
{
    auto fresh = compositionlab::makeStarterComposition (options);
    if (! fresh.validate())
    {
        status.setText ("The starter composition is not valid: "
                            + juce::String (fresh.getValidationErrors().empty()
                                                ? "unknown error"
                                                : fresh.getValidationErrors().front()),
                        juce::dontSendNotification);
        return;
    }

    if (document == nullptr)
    {
        status.setText ("No document owner.", juce::dontSendNotification);
        return;
    }

    document->setComposition (std::move (fresh), "New composition");
    hasSample = false;
    stopPlayback();
    syncDocumentViews (true, true);
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText ("New composition: "
                        + juce::String (document->composition().name)
                        + " (" + juce::String (options.numerator) + "/"
                        + juce::String (options.denominator) + ", "
                        + juce::String (options.bpm, 1) + " bpm)",
                    juce::dontSendNotification);
}

void CompositionLabComponent::chooseDocument()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Load composition", juce::File(), "*.json");
    fileChooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file.existsAsFile())
                loadDocument (file);
        });
}

void CompositionLabComponent::importMidi()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Import MIDI", juce::File(), "*.mid;*.midi");
    fileChooser->launchAsync (
        juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (! file.existsAsFile())
                return;

            juce::MemoryBlock bytes;
            if (! file.loadFileAsData (bytes))
            {
                status.setText ("Could not read " + file.getFileName(),
                                juce::dontSendNotification);
                return;
            }
            const auto imported = guerrero::importMidi (
                static_cast<const std::uint8_t*> (bytes.getData()),
                bytes.getSize());
            if (! imported.success)
            {
                status.setText ("MIDI import failed: "
                                    + juce::String (imported.error),
                                juce::dontSendNotification);
                return;
            }
            if (document == nullptr)
            {
                status.setText ("No document owner.", juce::dontSendNotification);
                return;
            }

            document->setComposition (std::move (imported.composition),
                                      "Import MIDI");
            hasSample = false;
            syncDocumentViews (true, true);
            exportButton.setEnabled (true);
            saveButton.setEnabled (true);
            hideStartScreen();
            if (onDocumentEdited != nullptr)
                onDocumentEdited();
            status.setText ("Imported " + file.getFileName() + ": "
                                + juce::String ((int) imported.notes)
                                + " notes"
                                + (imported.losses.empty()
                                       ? juce::String()
                                       : ", " + juce::String ((int) imported.losses.size())
                                             + " losses"),
                            juce::dontSendNotification);
        });
}

void CompositionLabComponent::loadRecentList()
{
    recentFiles = compositionlab::loadRecentDocuments (
        compositionlab::recentDocumentsFile());
}

void CompositionLabComponent::saveRecentList()
{
    compositionlab::saveRecentDocuments (compositionlab::recentDocumentsFile(),
                                         recentFiles);
}

void CompositionLabComponent::refreshRecentDocuments()
{
    // Phase 5: the shell writes the same shared list (a document loaded or
    // saved through the workbench), so reload it before showing it again.
    loadRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
}

void CompositionLabComponent::refreshRecentCombo()
{
    recentBox.clear (juce::dontSendNotification);
    for (int i = 0; i < recentFiles.size(); ++i)
    {
        const juce::File file (recentFiles[i]);
        recentBox.addItem (file.getFileName() + "  ("
                               + file.getParentDirectory().getFileName() + ")",
                           i + 1);
    }
    recentBox.setSelectedId (0, juce::dontSendNotification);
    recentBox.setEnabled (! recentFiles.isEmpty());
}

void CompositionLabComponent::clearRecent()
{
    recentFiles.clear();
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    status.setText ("Recent documents cleared.", juce::dontSendNotification);
}

void CompositionLabComponent::removeMissingRecent()
{
    const int before = recentFiles.size();
    recentFiles = compositionlab::removeMissingRecentDocuments (recentFiles);
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
    status.setText ("Removed " + juce::String (before - recentFiles.size())
                        + " missing recent document(s).",
                    juce::dontSendNotification);
}

void CompositionLabComponent::rememberRecent (const juce::File& file)
{
    recentFiles = compositionlab::rememberRecentDocument (recentFiles, file);
    saveRecentList();
    startScreen.setRecentFiles (recentFiles);
    refreshRecentCombo();
}

void CompositionLabComponent::selectGenerator (const juce::String& id)
{
    generatorPanel.selectGenerator (id);
}

void CompositionLabComponent::setScoreColourMode (int mode)
{
    colourBox.setSelectedId (
        juce::jlimit (1, compositionlab::kScoreColourModeCount, mode),
        juce::sendNotificationSync);
}

void CompositionLabComponent::redrawScore (bool pitches)
{
    staffBtn.setToggleState (false, juce::sendNotificationSync);
    pitchBtn.setToggleState (pitches, juce::sendNotificationSync);
}

void CompositionLabComponent::applyStationExtra (const juce::String& name)
{
    if (name == "golden")
        stationPanel.applyGolden();
    else if (name == "plastic")
        stationPanel.applyPlastic();
    else if (name == "toroidal")
        stationPanel.applyToroidal();
    else if (name == "perspective")
        stationPanel.applyPerspectiveExtra();
}

void CompositionLabComponent::setUpicProjectionLossPreview (
    std::function<compositionlab::UpicProjectionLossPreview (const guerrero::Composition&)> preview)
{
    exportPanel.getUpicProjectionLossPreview = std::move (preview);
}

void CompositionLabComponent::selectTab (int index)
{
    tabs.setCurrentTabIndex (
        juce::jlimit (0, juce::jmax (0, tabs.getNumTabs() - 1), index));
    // A preview belongs to the tab that made it; leaving that tab hides it
    // so an unrelated tab never shows a stale outline over the document.
    scoreView.setPreviewEvents (nullptr);
    pageBecameCurrent (tabs.getCurrentTabIndex());
    tabs.repaint();
    scoreView.repaint();
}

void CompositionLabComponent::pageBecameCurrent (int index)
{
    // A page arrives detached from the tree - the tab component re-attaches
    // only the page it shows - so the naming pass that ran in the constructor
    // has never seen it. Name the page when it becomes current, the same rule
    // as the shell's naming of its lazily-built panels, and lay the page out
    // first, so a label beside its control is found by geometry and not only
    // by build order.
    layoutTabPages();
    if (auto* page = tabs.getTabContentComponent (index))
        upic::a11y::nameEverything (*page);
}

void CompositionLabComponent::setTabsView (bool showTabsFullScreen)
{
    if (tabsTakeOver == showTabsFullScreen)
        return;
    tabsTakeOver = showTabsFullScreen;
    resized();
}

bool CompositionLabComponent::isScoreGridVisible() const
{
    return ! startScreen.isVisible() && scoreView.isVisible()
           && ! scoreView.getBounds().isEmpty();
}

bool CompositionLabComponent::isTabsPanelVisible() const
{
    return ! startScreen.isVisible() && tabs.isVisible()
           && ! tabs.getBounds().isEmpty();
}

juce::Rectangle<int> CompositionLabComponent::scoreGridBounds() const
{
    return isScoreGridVisible() ? scoreView.getBounds()
                                : juce::Rectangle<int>();
}

juce::Rectangle<int> CompositionLabComponent::tabsPanelBounds() const
{
    return isTabsPanelVisible() ? tabs.getBounds() : juce::Rectangle<int>();
}

juce::Viewport* CompositionLabComponent::currentTabViewport()
{
    const int index = tabs.getCurrentTabIndex();
    if (index < 0 || index >= (int) tabViewports.size())
        return nullptr;
    return tabViewports[(size_t) index].get();
}

void CompositionLabComponent::layoutTabPages()
{
    // Each tab page is laid out at no less than its own minimum size and at
    // least as large as the visible viewport; when the tab panel is smaller
    // than that, the page's viewport scrolls (horizontally too) instead of
    // hiding the lower controls below the edge. Generator and Voices keep
    // their own inner viewports, so their page minimums only hold the header,
    // the inner viewport and the button rows.
    struct PageSize
    {
        juce::Component* panel;
        int minWidth;
        int minHeight;
    };
    const PageSize pages[] = {
        { &generatorPanel,  srf::labTabMinContentWidth, 420 },
        { &modulationPanel, srf::labTabMinContentWidth, 780 },
        { &reductionPanel,  srf::labTabMinContentWidth, 756 },
        { &stationPanel,    srf::labTabMinContentWidth, Station3DPanel::minimumContentHeight },
        { &exportPanel,     srf::labTabMinContentWidth, 680 },
        { &voicePanel,      srf::labTabMinContentWidth, 340 },
        { &compositionTree, srf::labTabMinContentWidth, 420 },
    };
    const int count = juce::jmin ((int) tabViewports.size(),
                                  (int) juce::numElementsInArray (pages));
    for (int i = 0; i < count; ++i)
    {
        auto* viewport = tabViewports[(size_t) i].get();
        auto* panel = pages[i].panel;
        if (viewport == nullptr || panel == nullptr)
            continue;
        // A few passes: the first sizes the page against the viewport, the
        // next ones account for the width and height the scrollbars take.
        for (int pass = 0; pass < 3; ++pass)
        {
            const int w = juce::jmax (pages[i].minWidth,
                                      viewport->getMaximumVisibleWidth());
            const int h = juce::jmax (pages[i].minHeight,
                                      viewport->getMaximumVisibleHeight());
            if (panel->getWidth() == w && panel->getHeight() == h)
                break;
            panel->setSize (w, h);
        }
    }
}

void CompositionLabComponent::loadDocument (const juce::File& file)
{
    if (document == nullptr)
    {
        status.setText ("No document owner.", juce::dontSendNotification);
        return;
    }

    juce::String error;
    if (! document->loadFromURL (juce::URL (file), error, "Load document"))
    {
        status.setText ("Could not load " + file.getFileName() + ": " + error,
                        juce::dontSendNotification);
        return;
    }

    const auto& composition = document->composition();
    hasSample = false;
    syncDocumentViews (true, true);
    rememberRecent (file);
    stopPlayback();
    playButton.setEnabled (true);
    exportButton.setEnabled (true);
    saveButton.setEnabled (true);
    hideStartScreen();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText ("Loaded " + file.getFileName() + ": "
                        + juce::String ((int) composition.events.size()) + " events, "
                        + juce::String ((int) composition.masses.size()) + " masses, "
                        + juce::String ((int) composition.sections.size()) + " sections"
                        + (composition.secondLayer.empty()
                               ? juce::String()
                               : ", " + juce::String ((int) composition.secondLayer.size())
                                     + " second-layer events"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::refreshScoreSystems()
{
    scoreSystemBox.clear (juce::dontSendNotification);
    scoreSystemBox.addItem ("Full score", 1);
    const bool enabled = hasComposition();
    scoreSystemBox.setEnabled (enabled);
    editSystemsButton.setEnabled (enabled);
    seeDataButton.setEnabled (enabled);
    if (enabled)
    {
        const auto& systems = document->composition().scoreSystems;
        for (size_t i = 0; i < systems.size(); ++i)
            scoreSystemBox.addItem (juce::String (systems[i].name), (int) i + 2);
    }
    selectScoreSystem (selectedSystemId);
}

void CompositionLabComponent::selectScoreSystem (std::uint32_t id)
{
    selectedSystemId = 0;
    int item = 1;
    std::optional<std::vector<guerrero::VoiceId>> voices;
    if (id != 0 && hasComposition())
    {
        const auto& systems = document->composition().scoreSystems;
        const auto found = std::find_if (systems.begin(), systems.end(),
                                         [id] (const auto& system) { return system.id == id; });
        if (found != systems.end())
        {
            selectedSystemId = id;
            item = (int) (found - systems.begin()) + 2;
            voices = found->voices;
        }
    }
    scoreSystemBox.setSelectedId (item, juce::dontSendNotification);
    scoreView.setSystemVoices (std::move (voices));
    refreshVoiceFilter();
}

void CompositionLabComponent::showSystemEditor (std::uint32_t id)
{
    juce::String name;
    juce::StringArray voices;
    const auto& systems = document->composition().scoreSystems;
    const auto found = std::find_if (systems.begin(), systems.end(),
                                     [id] (const auto& system) { return system.id == id; });
    if (found != systems.end())
    {
        name = juce::String (found->name);
        for (const auto voice : found->voices)
            voices.add (juce::String (voice));
    }
    auto* window = new juce::AlertWindow (id == 0 ? "New score system" : "Edit score system",
        "Enter the voice IDs separated by commas or spaces. Leave the list blank for an empty view.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("name", name, "Name");
    window->addTextEditor ("voices", voices.joinIntoString (", "), "Voice IDs");
    window->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto revision = document->revision();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, revision, id] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision)
                return;
            guerrero::ScoreSystem system { id, dialog->getTextEditorContents ("name").trim().toStdString(), {} };
            const auto tokens = juce::StringArray::fromTokens (
                dialog->getTextEditorContents ("voices"), ", \t\r\n", {});
            for (const auto& token : tokens)
            {
                if (token.isEmpty())
                    continue;
                const auto number = token.toStdString();
                guerrero::VoiceId voice = 0;
                const auto* end = number.data() + number.size();
                const auto converted = std::from_chars (number.data(), end, voice);
                if (converted.ec != std::errc{} || converted.ptr != end || voice == 0)
                {
                    safe->status.setText ("Enter positive numeric voice IDs.", juce::dontSendNotification);
                    return;
                }
                if (std::find (system.voices.begin(), system.voices.end(), voice) == system.voices.end())
                    system.voices.push_back (voice);
            }
            safe->saveScoreSystem (std::move (system));
        }), true);
}

bool CompositionLabComponent::saveScoreSystem (guerrero::ScoreSystem system)
{
    if (! hasComposition())
        return false;
    if (system.name.size() > guerrero::kMaxMetadataStringLength)
    {
        status.setText ("The system name exceeds the document's metadata limit.",
                        juce::dontSendNotification);
        return false;
    }
    auto& systems = document->composition().scoreSystems;
    const auto hasId = [&systems] (std::uint32_t id)
    {
        return std::find_if (systems.begin(), systems.end(),
                             [id] (const auto& candidate) { return candidate.id == id; });
    };
    if (system.id == 0)
    {
        system.id = 1;
        while (hasId (system.id) != systems.end())
            ++system.id;
    }
    const auto id = system.id;
    const auto found = hasId (id);
    if (found == systems.end())
        systems.push_back (std::move (system));
    else
        *found = std::move (system);
    if (! recordDocumentChange ("Save score system"))
        return false;
    selectedSystemId = id;
    refreshAfterEdit();
    return true;
}

void CompositionLabComponent::removeSelectedSystem()
{
    if (! hasComposition() || selectedSystemId == 0)
        return;
    auto& systems = document->composition().scoreSystems;
    systems.erase (std::remove_if (systems.begin(), systems.end(),
        [this] (const auto& system) { return system.id == selectedSystemId; }), systems.end());
    if (recordDocumentChange ("Remove score system"))
        refreshAfterEdit();
}

juce::String CompositionLabComponent::compositionData() const
{
    if (! hasComposition())
        return {};
    const auto saved = guerrero::saveComposition (document->composition());
    return saved.success ? juce::String (saved.text) : juce::String();
}

void CompositionLabComponent::showScoreVoicePicker()
{
    if (! hasComposition())
        return;
    const auto& score = document->composition();
    std::set<guerrero::VoiceId> voices;
    for (const auto* layer : {&score.events, &score.secondLayer})
        for (const auto& event : *layer)
            voices.insert (event.voiceId);
    for (const auto& grid : score.rhythmGrids)
        voices.insert (grid.voiceId);
    if (voices.empty())
    {
        status.setText ("The score has no voices to choose.", juce::dontSendNotification);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new ScoreVoicePicker (voices, scoreView.scoreVoiceFilter(), scoreView.voicePitchPeaks(),
        scoreView.voiceAttributes(), score.voiceInstruments,
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this), owner = document,
         revision = document->revision()] (const std::vector<guerrero::VoiceId>& selected, std::uint32_t id)
        {
            if (safe == nullptr || ! safe->hasComposition() || safe->document != owner || owner->revision() != revision)
                return false;
            auto assignments = owner->composition().voiceInstruments;
            for (const auto voice : selected)
            {
                if (id == 0)
                    assignments.erase (voice);
                else
                    assignments[voice] = id;
            }
            return safe->applyVoiceInstruments (std::move (assignments));
        },
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this), owner = document]
        (ScoreVoicePicker::Selection selected)
        {
            if (safe == nullptr || safe->document != owner)
                return;
            auto& view = safe->scoreView;
            const auto message = ! selected ? "Voice filter cleared."
                               : selected->empty() ? "All voices hidden." : "Voice filter applied.";
            view.setScoreFilters (std::move (selected), view.scoreMaterialFilter(), view.scoreInstrumentFilter());
            safe->status.setText (message, juce::dontSendNotification);
        }));
    options.dialogTitle = "Choose voices";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void CompositionLabComponent::showScoreFilterEditor()
{
    if (! hasComposition())
        return;
    const auto format = [] (const ScoreView::IdRanges& ranges)
    {
        juce::StringArray entries;
        for (const auto& [first, last] : ranges)
            entries.add (first == last ? juce::String (first)
                                       : juce::String (first) + "-" + juce::String (last));
        return entries.joinIntoString (", ");
    };
    auto* window = new juce::AlertWindow ("Score filters",
        "Enter IDs or inclusive ranges, such as 1, 5, 8-10. Leave a field blank to show every ID. "
        "Enter 'none' for voices to hide them all. "
        "Use instrument ID 0 for voices without an assignment.",
        juce::MessageBoxIconType::NoIcon, this);
    const auto& voiceFilter = scoreView.scoreVoiceFilter();
    window->addTextEditor ("voices", ! voiceFilter ? juce::String()
                                   : voiceFilter->empty() ? juce::String ("none") : format (*voiceFilter), "Voice IDs");
    window->addTextEditor ("materials", format (scoreView.scoreMaterialFilter()), "Material IDs");
    window->addTextEditor ("instruments", format (scoreView.scoreInstrumentFilter()), "Instrument IDs");
    window->addButton ("Apply", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->document == owner)
                safe->setScoreFilters (dialog->getTextEditorContents ("voices"),
                                       dialog->getTextEditorContents ("materials"),
                                       dialog->getTextEditorContents ("instruments"));
        }), true);
}

bool CompositionLabComponent::setScoreFilters (const juce::String& voiceText,
                                               const juce::String& materialText,
                                               const juce::String& instrumentText)
{
    ScoreView::IdRanges voices, materials, instruments;
    const auto parse = [] (const juce::String& text, std::uint32_t minimum, ScoreView::IdRanges& ranges)
    {
        for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
        {
            if (token.isEmpty())
                continue;
            const auto entry = token.toStdString();
            const auto dash = entry.find ('-');
            std::uint32_t first = 0, last = 0;
            if (! readFilterId (entry.substr (0, dash), minimum, first))
                return false;
            last = first;
            if (dash != std::string::npos && (! readFilterId (entry.substr (dash + 1), minimum, last) || last < first))
                return false;
            ranges.emplace_back (first, last);
        }
        std::sort (ranges.begin(), ranges.end());
        ranges.erase (std::unique (ranges.begin(), ranges.end()), ranges.end());
        return true;
    };
    const bool hideVoices = voiceText.trim().equalsIgnoreCase ("none");
    if ((! hideVoices && ! parse (voiceText, 1, voices))
        || ! parse (materialText, 0, materials) || ! parse (instrumentText, 0, instruments))
    {
        status.setText ("Enter valid score filter IDs or ascending ranges.", juce::dontSendNotification);
        return false;
    }
    const bool hasVoiceFilter = hideVoices || ! voices.empty();
    const bool active = hasVoiceFilter || ! materials.empty() || ! instruments.empty();
    scoreView.setScoreFilters (hasVoiceFilter ? std::optional {std::move (voices)} : std::nullopt,
                              std::move (materials), std::move (instruments));
    status.setText (active ? "Score filters applied." : "Score filters cleared.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showInstrumentEditor()
{
    if (! hasComposition())
        return;
    juce::StringArray entries;
    for (const auto& [voice, instrument] : document->composition().voiceInstruments)
        entries.add (juce::String (voice) + ":" + juce::String (instrument));
    auto* window = new juce::AlertWindow ("Score instruments",
        "Enter voice:instrument pairs, such as 1:5, 2:5. Voices assigned the same "
        "instrument share a colour. Leave blank to clear all assignments.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("assignments", entries.joinIntoString (", "), "Assignments");
    window->getTextEditor ("assignments")->setMultiLine (true);
    window->addButton ("Apply", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto identity = document->identity();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, identity] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->hasComposition()
                && safe->document == openedDocument && safe->document->identity() == identity)
                safe->setVoiceInstruments (dialog->getTextEditorContents ("assignments"));
        }), true);
}

bool CompositionLabComponent::setVoiceInstruments (const juce::String& text)
{
    if (! hasComposition())
        return false;
    std::map<guerrero::VoiceId, std::uint32_t> assignments;
    for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
    {
        if (token.isEmpty())
            continue;
        std::uint32_t voice = 0, instrument = 0;
        if (! readUnsignedPair (token, voice, instrument) || instrument == 0
            || ! assignments.emplace (voice, instrument).second)
        {
            status.setText ("Enter one positive instrument ID per voice. Check " + token + ".",
                            juce::dontSendNotification);
            return false;
        }
    }
    return applyVoiceInstruments (std::move (assignments));
}

bool CompositionLabComponent::applyVoiceInstruments (std::map<guerrero::VoiceId, std::uint32_t> assignments)
{
    if (assignments.size() > guerrero::limits::kMaxVoicesPerComposition)
    {
        status.setText ("Too many instrument assignments.", juce::dontSendNotification);
        return false;
    }
    auto& current = document->composition().voiceInstruments;
    if (current != assignments)
    {
        current = std::move (assignments);
        if (! recordDocumentChange ("Assign score instruments"))
            return false;
        refreshAfterEdit();
    }
    const auto mode = compositionlab::ScoreColourMode::Instrument;
    colourBox.setSelectedId ((int) mode + 1, juce::dontSendNotification);
    scoreView.setColourMode (mode);
    status.setText ("Score coloured by instrument.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showInstrumentColourEditor()
{
    if (! hasComposition())
        return;
    juce::StringArray entries;
    for (const auto& [instrument, rgb] : document->composition().instrumentColours)
        entries.add (juce::String (instrument) + ":#" + juce::Colour (0xff000000u | rgb).toDisplayString (false));
    auto* window = new juce::AlertWindow ("Instrument colours",
        "Enter instrument IDs and hex colours, such as 12:#3452A0. Separate entries with commas or line breaks. "
        "Delete an entry to restore its default colour.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("colours", entries.joinIntoString (", "), "Colours");
    window->getTextEditor ("colours")->setMultiLine (true);
    window->addButton ("Apply", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision()] (int choice)
        {
            if (choice == 1 && safe != nullptr && dialog != nullptr && safe->document == owner
                && owner->revision() == revision)
                safe->setInstrumentColours (dialog->getTextEditorContents ("colours"));
        }), true);
}

bool CompositionLabComponent::setInstrumentColours (const juce::String& text)
{
    if (! hasComposition())
        return false;
    std::map<std::uint32_t, std::uint32_t> colours;
    for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
    {
        if (token.isEmpty())
            continue;
        std::uint32_t instrument = 0;
        const auto separator = token.indexOfChar (':');
        const auto rgb = separator > 0 ? readRgb (token.substring (separator + 1)) : std::nullopt;
        if (! rgb || ! readFilterId (token.substring (0, separator).toStdString(), 1, instrument)
            || ! colours.emplace (instrument, *rgb).second)
        {
            status.setText ("Enter one hex colour per positive instrument ID. Check " + token + ".",
                            juce::dontSendNotification);
            return false;
        }
    }
    if (colours.size() > guerrero::limits::kMaxVoicesPerComposition)
    {
        status.setText ("Too many instrument colours.", juce::dontSendNotification);
        return false;
    }
    auto& current = document->composition().instrumentColours;
    if (current != colours)
    {
        current = std::move (colours);
        if (! recordDocumentChange ("Set instrument colours"))
            return false;
        refreshAfterEdit();
    }
    setScoreColourMode (static_cast<int> (compositionlab::ScoreColourMode::Instrument) + 1);
    status.setText ("Instrument colours applied.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showCompositionData()
{
    const auto data = compositionData();
    if (data.isEmpty())
    {
        status.setText ("Could not serialize the composition.", juce::dontSendNotification);
        return;
    }
    showTextReport ("Composition data", data);
}

void CompositionLabComponent::showScreenColourEditor()
{
    auto* window = new juce::AlertWindow ("Screen colour",
        "Enter a hex colour such as #3452A0 to tint the dark score grid. Leave it blank for the default.",
        juce::MessageBoxIconType::NoIcon, this);
    const auto tint = scoreView.getPlotTint();
    window->addTextEditor ("colour", tint ? "#" + tint->toDisplayString (false) : juce::String(), "Tint");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    const auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, dialog] (int result)
    {
        if (result == 1 && safe != nullptr && dialog != nullptr)
            safe->setScreenColour (dialog->getTextEditorContents ("colour"));
    }), true);
}

bool CompositionLabComponent::setScreenColour (const juce::String& value)
{
    const auto text = value.trim();
    if (text.isEmpty())
    {
        scoreView.setPlotTint (std::nullopt);
        return true;
    }
    const auto rgb = readRgb (text);
    if (! rgb)
    {
        status.setText ("Enter a six-digit hex colour for the score grid.", juce::dontSendNotification);
        return false;
    }
    scoreView.setPlotTint (juce::Colour (0xff000000u | *rgb));
    return true;
}

void CompositionLabComponent::showPitchInformation()
{
    const auto text = scoreView.selectedPitchInformation();
    if (text.isEmpty())
    {
        status.setText ("Select pitched notes in the score to see their pitch information.", juce::dontSendNotification);
        return;
    }
    showTextReport ("Pitch information", text);
}

void CompositionLabComponent::showTextReport (const juce::String& title, const juce::String& text)
{
    auto editor = std::make_unique<juce::TextEditor> (title);
    editor->setMultiLine (true, false);
    editor->setReadOnly (true);
    editor->setScrollbarsShown (true);
    editor->setText (text, false);
    editor->setCaretPosition (0);
    editor->setSize (juce::jlimit (320, 900, getWidth() - 48),
                     juce::jlimit (200, 640, getHeight() - 48));
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (editor.release());
    options.dialogTitle = title;
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void CompositionLabComponent::showScoreMatrix (bool showDynamics)
{
    auto matrix = scoreView.scoreMatrix();
    if (matrix.empty())
    {
        status.setText ("No visible events to review.", juce::dontSendNotification);
        return;
    }
    auto view = std::make_unique<ScoreMatrixView> (std::move (matrix), showDynamics);
    view->setSize (juce::jlimit (340, 900, getWidth() - 48),
                   juce::jlimit (220, 640, getHeight() - 48));
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (view.release());
    options.dialogTitle = showDynamics ? "Dynamics matrix" : "Total matrix";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void CompositionLabComponent::showDensityMenu()
{
    if (! hasComposition())
        return;
    juce::PopupMenu menu;
    menu.addItem (1, "Edit density targets...");
    menu.addItem (2, "Compare with targets", ! document->composition().densityTargets.empty());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&densityMapButton),
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this)] (int item)
        {
            if (safe == nullptr || ! safe->hasComposition())
                return;
            if (item == 1)
                safe->showDensityTargetEditor();
            else if (item == 2)
                safe->showTextReport ("Density comparison", safe->densityComparison());
        });
}

void CompositionLabComponent::showDensityTargetEditor()
{
    const auto& score = document->composition();
    juce::StringArray entries;
    for (const auto& [measure, count] : score.densityTargets)
        entries.add (juce::String (score.measureNumber (measure)) + ":" + juce::String (count));

    auto* window = new juce::AlertWindow ("Density targets",
        "Enter bar:event count pairs such as 12:4, 13:0. Use the printed bar numbers. "
        "Leave the list empty to clear the targets.", juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("targets", entries.joinIntoString ("\n"), "Targets");
    window->getTextEditor ("targets")->setMultiLine (true);
    window->addButton ("Apply", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto revision = document->revision();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window),
         owner = document, revision] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->hasComposition()
                && safe->document == owner && owner->revision() == revision)
                safe->setDensityTargets (dialog->getTextEditorContents ("targets"));
        }), true);
}

bool CompositionLabComponent::setDensityTargets (const juce::String& text)
{
    if (! hasComposition())
        return false;
    auto& score = document->composition();
    std::map<std::uint32_t, std::uint32_t> targets;
    for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
    {
        if (token.isEmpty())
            continue;
        std::uint32_t bar = 0, count = 0;
        if (! readUnsignedPair (token, bar, count) || bar < score.firstMeasureNumber
            || bar - score.firstMeasureNumber >= guerrero::limits::kMaxRhythmMeasures
            || count > guerrero::limits::kMaxEventsPerComposition
            || ! targets.emplace (bar - score.firstMeasureNumber, count).second)
        {
            status.setText ("Enter one valid target per bar. Check " + token + ".", juce::dontSendNotification);
            return false;
        }
    }
    if (score.densityTargets != targets)
    {
        score.densityTargets = std::move (targets);
        if (! recordDocumentChange ("Edit density targets"))
            return false;
        refreshAfterEdit();
    }
    densityBtn.setToggleState (true, juce::dontSendNotification);
    scoreView.setShowDensity (true);
    status.setText (score.densityTargets.empty() ? "Density targets cleared." : "Density targets saved in the score.",
                    juce::dontSendNotification);
    return true;
}

juce::String CompositionLabComponent::densityComparison() const
{
    if (! hasComposition())
        return {};
    const auto counts = scoreView.densityCounts();
    const auto& score = document->composition();
    juce::String report = "Primary-layer events in the current System, including rests and grace notes.\n\n";
    for (const auto& [measure, target] : score.densityTargets)
    {
        const auto actual = measure < counts.size() ? counts[measure] : 0u;
        const auto difference = (int) actual - (int) target;
        report << "Bar " << juce::String (score.measureNumber (measure)) << "    Actual " << juce::String (actual)
               << "    Target " << juce::String (target)
               << "    Difference " << (difference > 0 ? "+" : "") << difference << "\n";
    }
    return report;
}

void CompositionLabComponent::showPolyphonyReview()
{
    const auto report = scoreView.polyphonySummary();
    if (report.isEmpty())
    {
        status.setText ("No visible sounding notes to review.", juce::dontSendNotification);
        return;
    }
    showTextReport ("Score polyphony", report);
}

void CompositionLabComponent::refreshVoiceFilter()
{
    const int previous = voiceFilterBox.getSelectedId();
    filterVoices.clear();
    voiceFilterBox.clear (juce::dontSendNotification);
    voiceFilterBox.addItem ("All voices", 1);

    if (! hasComposition())
    {
        voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
        scoreView.setVoiceFilter (-1);
        return;
    }

    juce::PopupMenu polyphony;
    polyphony.addItem (kVoicePolyphonicItem + 1, "Monophonic");
    polyphony.addItem (kVoicePolyphonicItem, "Polyphonic");
    for (int peak = 2; peak <= 5; ++peak)
        polyphony.addItem (kVoicePolyphonicItem + peak, juce::String (peak) + " pitches");
    voiceFilterBox.getRootMenu()->addSubMenu ("By peak polyphony", polyphony);

    const auto& composition = document->composition();
    std::set<int> voices;
    if (selectedSystemId == 0)
    {
        for (const auto& event : composition.events)
            voices.insert ((int) event.voiceId);
    }
    else
    {
        const auto& systems = composition.scoreSystems;
        const auto found = std::find_if (systems.begin(), systems.end(),
            [this] (const auto& system) { return system.id == selectedSystemId; });
        if (found != systems.end())
            for (const auto voice : found->voices)
                voices.insert ((int) voice);
    }
    for (const int voice : voices)
    {
        filterVoices.push_back (voice);
        voiceFilterBox.addItem ("Voice " + juce::String (voice),
                                2 + (int) filterVoices.size() - 1);
    }

    const bool keepPolyphony = previous >= kVoicePolyphonicItem && previous <= kVoicePeakLastItem;
    voiceFilterBox.setSelectedId (keepPolyphony ? previous : 1, juce::dontSendNotification);
    voicePanel.setSelectedVoice (-1);
    if (! keepPolyphony)
        scoreView.setVoiceFilter (-1);
}

void CompositionLabComponent::refreshMeasureBoxes()
{
    measureBeatStarts.clear();
    startMeasureBox.clear (juce::dontSendNotification);
    endMeasureBox.clear (juce::dontSendNotification);

    if (! hasComposition())
    {
        startMeasureBox.addItem ("m1", 1);
        endMeasureBox.addItem ("m1", 1);
        startMeasureBox.setSelectedId (1, juce::dontSendNotification);
        endMeasureBox.setSelectedId (1, juce::dontSendNotification);
        return;
    }

    const auto& composition = document->composition();
    double end = 0.0;
    for (const auto& event : composition.events)
        end = std::max (end, event.startTime.toDouble() + event.duration.toDouble());
    if (encapsulateSecondLayerButton.getToggleState())
        for (const auto& event : composition.secondLayer)
            end = std::max (end, event.startTime.toDouble() + event.duration.toDouble());
    for (const auto& mass : composition.masses)
        end = std::max (end, mass.startTime.toDouble() + mass.duration.toDouble());
    for (const auto& section : composition.sections)
        end = std::max (end, section.startTime.toDouble() + section.duration.toDouble());
    if (end <= 0.0)
        end = 4.0;

    guerrero::RationalBeatTime t;
    measureBeatStarts.push_back (t);
    while (t.toDouble() < end && measureBeatStarts.size() < 2001)
    {
        const auto meter = composition.meterForMeasure (
            (std::uint32_t) (measureBeatStarts.size() - 1));
        t = (t + guerrero::RationalBeatTime (
                 4LL * (std::int64_t) meter.numerator, meter.denominator)).canonical();
        measureBeatStarts.push_back (t);
    }

    const int count = juce::jmax (1, (int) measureBeatStarts.size() - 1);
    for (int i = 1; i <= count; ++i)
    {
        const auto label = "m" + juce::String (composition.measureNumber (static_cast<std::uint32_t> (i - 1)));
        startMeasureBox.addItem (label, i);
        endMeasureBox.addItem (label, i);
    }
    startMeasureBox.setSelectedId (1, juce::dontSendNotification);
    endMeasureBox.setSelectedId (count, juce::dontSendNotification);
}

int CompositionLabComponent::FirstLayerListModel::getNumRows()
{
    return owner != nullptr ? owner->firstLayerEventListRowCountForTest() : 0;
}

void CompositionLabComponent::FirstLayerListModel::paintListBoxItem (
    int row, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (owner == nullptr || ! owner->hasComposition())
        return;
    const auto& events = owner->document->composition().events;
    if (row < 0 || row >= (int) events.size())
        return;
    const auto& event = events[(size_t) row];

    if (rowIsSelected)
    {
        g.setColour (juce::Colour (0xff3a3f52));
        g.fillRect (0, 0, width, height);
    }
    g.setColour (juce::Colour (rowIsSelected ? 0xffffffff : 0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    juce::String text;
    text << (row + 1) << ". event " << (juce::int64) event.id
         << "   voice " << (int) event.voiceId
         << "   @" << juce::String (event.startTime.toDouble(), 2)
         << " +" << juce::String (event.duration.toDouble(), 2);
    if (event.pitch.has_value())
        text << "   pitch " << (int) event.pitch->value;
    else
        text << "   rest";
    text << "   mat " << (int) event.materialId;
    g.drawText (text, 6, 0, width - 10, height,
                juce::Justification::centredLeft, true);
}

void CompositionLabComponent::FirstLayerListModel::selectedRowsChanged (int)
{
    if (owner != nullptr)
        owner->updateEventListButtons();
}

void CompositionLabComponent::refreshEvents()
{
    eventsList.updateContent();
    eventsList.deselectAllRows();
    updateEventListButtons();
    eventsList.repaint();
}

void CompositionLabComponent::updateEventListButtons()
{
    const bool hasDoc = hasComposition();
    removeFirstLayerButton.setEnabled (hasDoc && ! eventsList.getSelectedRows().isEmpty());
    clearFirstLayerButton.setEnabled (
        hasDoc && ! document->composition().events.empty());
}

void CompositionLabComponent::refreshAfterEdit()
{
    if (! hasComposition())
        return;
    if (! mutedMaterials.empty())
        setMutedMaterials ({});
    clearTupletMeshPreview();
    auto& composition = document->composition();
    if (hasSample && pendingSample.encapsulationSource)
        hasSample = false;
    voicePanel.setComposition (&composition);
    compositionTree.setComposition (&composition);
    scoreView.setComposition (&composition);
    // A document change clears any preview: the stale pink outline must not
    // look like a second copy of the events that were just edited.
    generatorPanel.discardPreview();
    modulationPanel.discardPreview();
    reductionPanel.discardPreview();
    stationPanel.discardPreview();
    scoreView.setPreviewEvents (nullptr);
    refreshScoreSystems();
    refreshMeasureBoxes();
    refreshSegments();
    refreshEvents();
    syncHistoryButtons();
    if (workingTupletMesh)
        workingTupletMesh = showTupletMeshPreview (true);
}

void CompositionLabComponent::refreshSegments()
{
    segmentEventCounts.clear();
    if (! hasComposition())
    {
        segmentsList.updateContent();
        segmentsList.deselectAllRows();
        scoreView.setSelectedSegment (0);
        scoreView.repaint();
        return;
    }

    const auto& composition = document->composition();
    const int previousRow = segmentsList.getSelectedRow();
    const uint32_t previousId =
        previousRow >= 0 && previousRow < (int) composition.segmentations.size()
            ? composition.segmentations[(size_t) previousRow].id
            : 0;

    segmentEventCounts.reserve (composition.segmentations.size());
    for (const auto& segment : composition.segmentations)
        segmentEventCounts.push_back (
            countPouredEventsForSegment (composition, segment));

    segmentsList.updateContent();
    int rowToSelect = -1;
    if (previousId != 0)
        for (size_t i = 0; i < composition.segmentations.size(); ++i)
            if (composition.segmentations[i].id == previousId)
            {
                rowToSelect = (int) i;
                break;
            }
    if (rowToSelect < 0 && ! composition.segmentations.empty())
        rowToSelect = (int) composition.segmentations.size() - 1;
    if (rowToSelect >= 0)
        segmentsList.selectRow (rowToSelect, true, true);
    else
        segmentsList.deselectAllRows();
    selectedRowsChanged (rowToSelect);
    scoreView.repaint();
}

void CompositionLabComponent::syncSelectedSegmentHighlight()
{
    const int index = selectedSegmentIndex();
    const uint32_t id =
        index >= 0 && hasComposition()
            ? document->composition().segmentations[(size_t) index].id
            : 0;
    scoreView.setSelectedSegment (id);
}

void CompositionLabComponent::syncSegmentSelectionFromScore()
{
    if (! hasComposition() || ! scoreView.hasSelection()
        || ! scoreView.selectedIsSecondLayer())
        return;
    const auto& composition = document->composition();
    const auto id = scoreView.selectedEvent();
    for (size_t i = 0; i < composition.segmentations.size(); ++i)
        if (ownsPouredId (composition.segmentations[i], id))
        {
            if (segmentsList.getSelectedRow() != (int) i)
                segmentsList.selectRow ((int) i);
            return;
        }
}

int CompositionLabComponent::getNumRows()
{
    return hasComposition() ? (int) document->composition().segmentations.size() : 0;
}

void CompositionLabComponent::paintListBoxItem (int row, juce::Graphics& g,
                                                int width, int height,
                                                bool rowIsSelected)
{
    if (! hasComposition() || row < 0)
        return;
    const auto& composition = document->composition();
    if (row >= (int) composition.segmentations.size())
        return;

    const auto& segment = composition.segmentations[(size_t) row];
    const bool equalMesh =
        segment.relationship == guerrero::SegmentationRelationship::EqualMesh;
    const double srcStart = segment.sourceStart.toDouble();
    const double srcEnd = (segment.sourceStart + segment.sourceDuration).toDouble();
    const double dstStart = segment.destinationStart.toDouble();
    const double dstEnd =
        (segment.destinationStart + guerrero::resolvedDestinationDuration (segment))
            .toDouble();
    const int poured = row < (int) segmentEventCounts.size()
                           ? segmentEventCounts[(size_t) row] : 0;

    if (rowIsSelected)
    {
        g.setColour (juce::Colour (0xff3a3f52));
        g.fillRect (0, 0, width, height);
    }
    g.setColour (juce::Colour (rowIsSelected ? 0xffffffff : 0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    const juce::String text =
        juce::String (row + 1) + ". " + juce::String (segment.name)
        + "   src " + juce::String (srcStart, 2) + "-" + juce::String (srcEnd, 2)
        + "  -> " + juce::String (dstStart, 2) + "-" + juce::String (dstEnd, 2)
        + "   " + juce::String (segment.slotCount)
        + (segment.encapsulationSource ? " source slots in one, " : " slots, ")
        + (equalMesh ? "equal mesh" : "proportional")
        + "   " + juce::String (poured) + " poured";
    g.drawText (text, 6, 0, width - 10, height,
                juce::Justification::centredLeft, true);
}

void CompositionLabComponent::selectedRowsChanged (int)
{
    syncSelectedSegmentHighlight();
    scoreView.repaint();
}

int CompositionLabComponent::selectedSegmentIndex() const
{
    if (! hasComposition())
        return -1;
    const auto& composition = document->composition();
    const int row = segmentsList.getSelectedRow();
    if (row < 0 || row >= (int) composition.segmentations.size())
        return -1;
    return row;
}

bool CompositionLabComponent::makeSample (guerrero::Segmentation& sample)
{
    if (! hasComposition() || measureBeatStarts.size() < 2)
    {
        status.setText ("Load a composition first.", juce::dontSendNotification);
        return false;
    }

    const auto& composition = document->composition();

    const int count = (int) measureBeatStarts.size() - 1;
    const int startId = startMeasureBox.getSelectedId();
    const int endId = endMeasureBox.getSelectedId();
    if (startId < 1 || endId < 1 || startId > count || endId > count
        || endId < startId)
    {
        status.setText ("Choose a measure range whose end is at or after its start.",
                        juce::dontSendNotification);
        return false;
    }

    sample = guerrero::Segmentation{};
    std::set<std::uint32_t> usedIds;
    for (const auto& existing : composition.segmentations)
        usedIds.insert (existing.id);
    sample.id = usedIds.empty() ? 1 : *usedIds.rbegin() + 1;
    if (sample.id == 0)
    {
        sample.id = 1;
        while (usedIds.count (sample.id) != 0)
            ++sample.id;
    }
    sample.name = "segment " + std::to_string (sample.id);
    sample.sourceStart = measureBeatStarts[(size_t) (startId - 1)];
    sample.sourceDuration = measureBeatStarts[(size_t) endId] - sample.sourceStart;
    sample.destinationStart = measureBeatStarts.back();

    const int slots = juce::jlimit (1, 32, slotBox.getSelectedId());
    sample.slotCount = (std::uint32_t) slots;
    // The destination region is the mesh itself at one slot per quarter beat,
    // matching the band the score draws for a segment.
    sample.destinationDuration = guerrero::RationalBeatTime (slots, 1);
    sample.relationship = relationshipBox.getSelectedId() == 2
        ? guerrero::SegmentationRelationship::EqualMesh
        : guerrero::SegmentationRelationship::Proportional;

    sample.sourceVoices.clear();
    const auto text = sampleVoicesEditor.getText().trim();
    if (! text.equalsIgnoreCase ("all") && text.isNotEmpty())
    {
        juce::StringArray parts;
        parts.addTokens (text, ",", "");
        for (const auto& part : parts)
        {
            const auto trimmed = part.trim();
            if (trimmed.isEmpty())
                continue;
            const int voice = trimmed.getIntValue();
            if (voice <= 0)
            {
                status.setText ("Voices must be positive numbers, for example 1, 3.",
                                juce::dontSendNotification);
                return false;
            }
            sample.sourceVoices.push_back ((guerrero::VoiceId) voice);
        }
    }
    return true;
}

bool CompositionLabComponent::recordDocumentChange (const juce::String& label)
{
    if (! hasComposition())
        return false;
    if (isPlaybackActive())
        stopPlayback();
    std::string error;
    if (! document->commitEdited (label.toStdString(), error))
    {
        status.setText ("Not changed: " + juce::String (error),
                        juce::dontSendNotification);
        syncHistoryButtons();
        scoreView.repaint();
        return false;
    }
    syncHistoryButtons();
    scoreView.repaint();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    return true;
}

void CompositionLabComponent::refreshAfterHistory (const juce::String& message)
{
    stopPlayback();
    hasSample = false;

    syncDocumentViews (true);
    scoreView.repaint();
    if (onDocumentEdited != nullptr)
        onDocumentEdited();
    status.setText (message + ": "
                        + juce::String ((int) document->composition().events.size())
                        + " events, "
                        + juce::String ((int) document->undoCount()) + " undo / "
                        + juce::String ((int) document->redoCount()) + " redo",
                    juce::dontSendNotification);
}

void CompositionLabComponent::syncHistoryButtons()
{
    const bool canUndo = hasComposition() && document->canUndo();
    const bool canRedo = hasComposition() && document->canRedo();
    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    undoButton.setTooltip (canUndo
                               ? "Undo "
                                     + changeLabel (document->nextUndoLabel())
                                     + " (Ctrl+Z)"
                               : juce::String ("Nothing to undo"));
    redoButton.setTooltip (canRedo
                               ? "Redo "
                                     + changeLabel (document->nextRedoLabel())
                                     + " (Ctrl+Shift+Z)"
                               : juce::String ("Nothing to redo"));
}

void CompositionLabComponent::undoDocument()
{
    if (! hasComposition())
        return;
    std::string label;
    if (! document->undo (label))
    {
        status.setText ("There is nothing to undo.", juce::dontSendNotification);
        return;
    }
    refreshAfterHistory ("Undid " + changeLabel (label));
}

void CompositionLabComponent::redoDocument()
{
    if (! hasComposition())
        return;
    std::string label;
    if (! document->redo (label))
    {
        status.setText ("There is nothing to redo.", juce::dontSendNotification);
        return;
    }
    refreshAfterHistory ("Redid " + changeLabel (label));
}

juce::DocumentWindow* CompositionLabComponent::standaloneWindow() const
{
    auto* window = findParentComponentOfClass<juce::DocumentWindow>();
    return window != nullptr && window->isOnDesktop() && window->getContentComponent() == this
        ? window : nullptr;
}

bool CompositionLabComponent::toggleFullScreen()
{
    auto* window = standaloneWindow();
    if (window == nullptr)
        return false;

    auto& desktop = juce::Desktop::getInstance();
    desktop.setKioskModeComponent (window->isKioskMode() ? nullptr : window);
    return true;
}

bool CompositionLabComponent::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::F11Key && ! mods.isAnyModifierKeyDown())
        return toggleFullScreen();
    // Escape closes the start screen when there is a document behind it
    // (the same rule as its Cancel button); with no document it is the only
    // surface in the workspace.
    if (code == juce::KeyPress::escapeKey)
    {
        if (startScreen.isVisible() && hasComposition())
        {
            hideStartScreen();
            return true;
        }
        return stopMouseExpression();
    }
    const auto lower = code >= 'A' && code <= 'Z' ? code + ('a' - 'A') : code;
    if (mods.isCommandDown() && ! mods.isShiftDown() && lower == 'z')
    {
        undoDocument();
        return true;
    }
    if (mods.isCommandDown() && ! mods.isShiftDown() && lower == 'y')
    {
        redoDocument();
        return true;
    }
    if (mods.isCommandDown() && mods.isShiftDown() && lower == 'z')
    {
        redoDocument();
        return true;
    }
    return false;
}

std::set<guerrero::MaterialId> CompositionLabComponent::playbackMaterials() const
{
    std::set<guerrero::MaterialId> ids;
    if (hasComposition())
    {
        const auto& score = tupletMeshPreview != nullptr ? *tupletMeshPreview : document->composition();
        for (const auto* layer : { &score.events, &score.secondLayer })
            for (const auto& event : *layer)
                if (! event.isRest() && ! event.isGraceNote() && event.hasSoundingLevel())
                    ids.insert (event.materialId);
    }
    return ids;
}

bool CompositionLabComponent::setMutedMaterials (std::set<guerrero::MaterialId> ids)
{
    if (! ids.empty())
    {
        const auto available = playbackMaterials();
        if (ids.size() >= available.size()
            || ! std::includes (available.begin(), available.end(), ids.begin(), ids.end()))
        {
            status.setText ("Keep at least one available material audible.", juce::dontSendNotification);
            return false;
        }
    }
    if (isPlaybackActive())
        stopPlayback();
    mutedMaterials = std::move (ids);
    const auto message = mutedMaterials.empty() ? juce::String ("Play all materials")
        : juce::String ((int) mutedMaterials.size()) + " muted. Choose Score view > Playback colours to change.";
    playButton.setButtonText (mutedMaterials.empty() ? "Play" : "Play*");
    playButton.setTooltip (message);
    status.setText (message, juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::togglePlayback()
{
    if (! hasComposition())
    {
        status.setText ("Load a composition first.", juce::dontSendNotification);
        return;
    }

    if ((standalonePlayback || tupletMeshPreview != nullptr || ! mutedMaterials.empty()) && isPlaybackActive())
    {
        stopPlayback();
        status.setText ("Playback stopped.", juce::dontSendNotification);
        return;
    }
    const auto& source = tupletMeshPreview != nullptr ? *tupletMeshPreview : document->composition();
    std::unique_ptr<guerrero::Composition> filtered;
    if (! mutedMaterials.empty())
    {
        filtered = std::make_unique<guerrero::Composition> (source);
        for (auto* layer : { &filtered->events, &filtered->secondLayer })
            for (auto& event : *layer)
                if (mutedMaterials.count (event.materialId))
                {
                    event.dynamics = 0.0;
                    event.sustain = {};
                }
    }
    const auto& composition = filtered ? *filtered : source;

    // The unified app's host owns the audio device. This component never
    // constructs its own PlaybackEngine there (no second AudioDeviceManager);
    // the host adapter is asked through onPlayRequested and polled for state.
    if (! standalonePlayback)
    {
        if (tupletMeshPreview != nullptr || filtered)
        {
            const auto error = onAuditionRequested != nullptr
                ? onAuditionRequested (composition, guerrero::OfflineRenderTimbre::Sine, false)
                : juce::String ("Score audition needs the shared host audio.");
            if (error.isNotEmpty())
            {
                status.setText (error, juce::dontSendNotification);
                return;
            }
        }
        else if (onPlayRequested == nullptr)
        {
            status.setText ("Playback needs the shared host audio.",
                            juce::dontSendNotification);
            return;
        }
        else
            onPlayRequested();
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        if (state.playing)
        {
            playButton.setButtonText ("Stop");
            playheadSlider.setEnabled (true);
            startTimer (100);
            status.setText ("Playing " + juce::String (document->composition().name) + ".",
                            juce::dontSendNotification);
            return;
        }
        if (state.error.isNotEmpty())
        {
            const auto error = state.error;
            stopPlayback();
            status.setText ("Playback failed: " + error,
                            juce::dontSendNotification);
            return;
        }
        stopPlayback();
        status.setText ("Playback stopped.", juce::dontSendNotification);
        return;
    }

    const auto error = startStandalonePlayback (composition);
    if (error.isNotEmpty())
    {
        status.setText (error, juce::dontSendNotification);
        return;
    }
    playButton.setButtonText ("Stop");
    playheadSlider.setEnabled (true);
    startTimer (100);
    status.setText ("Playing " + juce::String (composition.name) + ".",
                    juce::dontSendNotification);
}

juce::String CompositionLabComponent::startStandalonePlayback (const guerrero::Composition& composition,
                                                              guerrero::OfflineRenderTimbre timbre, bool repeat)
{
    if (playback == nullptr)
    {
        playback = std::make_unique<PlaybackEngine>();
        if (! playback->open())
        {
            const auto error = "No audio device: " + playback->lastError();
            playback.reset();
            return error;
        }
    }

    if (! playback->play (composition, timbre, repeat))
        return "Playback failed: " + playback->lastError();
    return {};
}

bool CompositionLabComponent::isPlaybackActive() const
{
    if (! standalonePlayback)
        return onPlaybackState != nullptr && onPlaybackState().playing;
    return playback != nullptr && playback->isPlaying();
}

void CompositionLabComponent::stopPlayback()
{
    if (! standalonePlayback)
    {
        if (onStopRequested != nullptr)
            onStopRequested();
    }
    else if (playback != nullptr)
    {
        playback->stop();
    }
    playButton.setButtonText (mutedMaterials.empty() ? "Play" : "Play*");
    playheadSlider.setValue (0.0, juce::dontSendNotification);
    playheadSlider.setEnabled (false);
    playheadLabel.setText ("0:00 / 0:00", juce::dontSendNotification);
    scoreView.setPlayheadSeconds (-1.0);
    stopTimer();
}

void CompositionLabComponent::updatePlayheadUi()
{
    if (! standalonePlayback)
    {
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        const double length = state.lengthSeconds;
        const double position = juce::jlimit (0.0, length, state.positionSeconds);
        if (length > 0.0)
        {
            playheadSlider.setValue (
                juce::jlimit (0.0, 1.0, position / length),
                juce::dontSendNotification);
            playheadLabel.setText (
                timeText (position) + " / " + timeText (length),
                juce::dontSendNotification);
            scoreView.setPlayheadSeconds (position);
        }
        return;
    }
    if (playback == nullptr)
        return;
    const double length = playback->lengthSeconds();
    const double position = playback->positionSeconds();
    if (length > 0.0)
    {
        playheadSlider.setValue (
            juce::jlimit (0.0, 1.0, position / length),
            juce::dontSendNotification);
        playheadLabel.setText (timeText (position) + " / " + timeText (length),
                               juce::dontSendNotification);
        scoreView.setPlayheadSeconds (position);
    }
}

void CompositionLabComponent::timerCallback()
{
    if (! standalonePlayback)
    {
        const PlaybackStatus state = onPlaybackState != nullptr
                                         ? onPlaybackState()
                                         : PlaybackStatus {};
        updatePlayheadUi();
        if (! state.playing && playButton.getButtonText() == "Stop")
        {
            playButton.setButtonText (mutedMaterials.empty() ? "Play" : "Play*");
            playheadSlider.setEnabled (false);
            stopTimer();
            const bool reachedEnd = state.lengthSeconds > 0.0
                                    && state.positionSeconds
                                           >= state.lengthSeconds - 1.0e-3;
            status.setText (state.error.isNotEmpty()
                                ? "Playback failed: " + state.error
                                : (reachedEnd ? "Playback finished."
                                              : "Playback stopped."),
                            juce::dontSendNotification);
        }
        return;
    }
    updatePlayheadUi();
    if (playback != nullptr && ! playback->isPlaying()
        && playButton.getButtonText() == "Stop")
    {
        playButton.setButtonText (mutedMaterials.empty() ? "Play" : "Play*");
        playheadSlider.setEnabled (false);
        stopTimer();
        status.setText ("Playback finished.", juce::dontSendNotification);
    }
}

void CompositionLabComponent::takeSample()
{
    if (! makeSample (pendingSample))
        return;

    const auto embedded =
        guerrero::embedSegmentation (document->composition(), pendingSample);
    if (! embedded.success)
    {
        hasSample = false;
        status.setText ("Take sample: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }

    hasSample = true;
    status.setText ("Sample " + juce::String ((int) pendingSample.id) + ": "
                        + juce::String ((int) embedded.events.size())
                        + " events, " + juce::String (pendingSample.slotCount)
                        + " slots, "
                        + (pendingSample.relationship
                                   == guerrero::SegmentationRelationship::EqualMesh
                               ? "equal mesh" : "proportional")
                        + (embedded.exact ? ", exact" : ", quantised"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::encapsulateArea (bool instant)
{
    using guerrero::EncapsulationSource;
    hasSample = false;
    if (! makeSample (pendingSample))
        return;

    const auto voice = (guerrero::VoiceId) positionVoiceField.getValue();
    const auto slot = (std::uint32_t) positionSlotField.getValue();
    const auto sourceStart = scoreView.positionAtBeat (voice, pendingSample.sourceStart);
    const auto endTime = pendingSample.sourceStart + pendingSample.sourceDuration;
    const auto sourceEnd = scoreView.positionAtBeat (voice, endTime);
    const auto destination = scoreView.positionForSlot (voice, slot);
    if (! sourceStart || ! sourceEnd || ! destination)
    {
        status.setText ("The source or destination is outside the supported score mesh.",
                        juce::dontSendNotification);
        return;
    }

    const auto required = sourceEnd->slot - sourceStart->slot + (endTime == sourceEnd->start ? 0u : 1u);
    const auto limit = pendingSample.slotCount;
    if (required > limit)
    {
        status.setText ("Encapsulation needs " + juce::String (required)
                            + " source slots. Limit " + juce::String (limit) + ".",
                        juce::dontSendNotification);
        return;
    }

    pendingSample.name = "encapsulation " + std::to_string (pendingSample.id);
    pendingSample.destinationStart = destination->start;
    pendingSample.destinationDuration = destination->duration;
    pendingSample.slotCount = required;
    pendingSample.relationship = guerrero::SegmentationRelationship::Proportional;
    pendingSample.encapsulationSource = encapsulateSecondLayerButton.getToggleState()
        ? EncapsulationSource::SecondLayer : EncapsulationSource::FirstLayer;
    if (instant)
    {
        hasSample = true;
        dumpSample();
        hasSample = false;
        return;
    }

    const auto embedded = guerrero::embedSegmentation (document->composition(), pendingSample);
    if (! embedded.success)
    {
        status.setText ("Encapsulation: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }
    hasSample = true;
    status.setText ("Prepared " + juce::String ((int) embedded.events.size())
                        + " events in " + juce::String (required)
                        + " source slots for destination slot " + juce::String (slot)
                        + ". Preview or dump to the second layer.",
                    juce::dontSendNotification);
}

void CompositionLabComponent::dumpSample()
{
    if (! hasSample || ! hasComposition())
    {
        status.setText ("Take a sample first.", juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto embedded = guerrero::embedSegmentation (composition, pendingSample);
    if (! embedded.success)
    {
        status.setText ("Dump: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }

    guerrero::EventId lastId = 0;
    for (const auto& event : composition.events)
        lastId = std::max (lastId, event.id);
    for (const auto& event : composition.secondLayer)
        lastId = std::max (lastId, event.id);
    if (embedded.events.size() > std::numeric_limits<guerrero::EventId>::max() - lastId
        || embedded.events.size() > guerrero::limits::kMaxSecondLayerEvents - composition.secondLayer.size()
        || composition.segmentations.size() >= guerrero::limits::kMaxSegmentationsPerComposition)
    {
        status.setText ("The pour exceeds the available event IDs or composition limits.",
                        juce::dontSendNotification);
        return;
    }

    std::vector<guerrero::EventId> ids;
    ids.reserve (embedded.events.size());
    for (auto mapped : embedded.events)
    {
        mapped.id = ++lastId;
        composition.secondLayer.push_back (mapped);
        ids.push_back (mapped.id);
    }

    const auto pouredCount = ids.size();
    // The segment records exactly which second-layer events it poured, so a
    // later removal is exact after a reload or an undo/redo restore.
    pendingSample.pouredEventIds = std::move (ids);
    composition.segmentations.push_back (pendingSample);
    const bool encapsulated = pendingSample.encapsulationSource.has_value();
    if (! recordDocumentChange (encapsulated ? "Encapsulate area" : "Dump to second layer"))
        return;
    hasSample = false;
    refreshAfterEdit();
    // The newest pour is the one just added: keep it selected and highlighted.
    if (! composition.segmentations.empty())
        segmentsList.selectRow ((int) composition.segmentations.size() - 1);
    if (encapsulated)
    {
        secondLayerBtn.setToggleState (true, juce::dontSendNotification);
        scoreView.setShowSecondLayer (true);
    }
    status.setText (encapsulated
                        ? "Encapsulated " + juce::String ((int) pouredCount)
                              + " events into one second-layer slot."
                        : "Poured " + juce::String ((int) pouredCount)
                              + " events into the second layer.",
                    juce::dontSendNotification);
}

void CompositionLabComponent::undoPoured()
{
    if (! hasComposition())
        return;
    auto& composition = document->composition();
    if (composition.segmentations.empty())
    {
        status.setText ("There is no pour to undo.", juce::dontSendNotification);
        return;
    }

    const auto savedSecond = composition.secondLayer;
    const auto savedSegments = composition.segmentations;

    // The last segment is the last pour; it owns the second-layer events it
    // poured (older documents without the ownership link fall back to matching
    // the embedded shape).
    const auto segment = composition.segmentations.back();
    erasePouredEventsForSegment (composition, segment);
    composition.segmentations.pop_back();

    if (! recordDocumentChange ("Undo poured"))
    {
        composition.secondLayer = savedSecond;
        composition.segmentations = savedSegments;
        return;
    }
    refreshAfterEdit();
    status.setText ("Undid the last pour.", juce::dontSendNotification);
}

void CompositionLabComponent::previewSample()
{
    if (! hasComposition())
        return;

    const auto& composition = document->composition();
    guerrero::Segmentation sample;
    if (hasSample)
        sample = pendingSample;
    else
    {
        const int index = selectedSegmentIndex();
        if (index < 0)
        {
            status.setText ("Take a sample or select a segment first.",
                            juce::dontSendNotification);
            return;
        }
        sample = composition.segmentations[(size_t) index];
    }

    const auto embedded = guerrero::embedSegmentation (composition, sample);
    if (! embedded.success)
    {
        status.setText ("Preview: " + juce::String (embedded.error),
                        juce::dontSendNotification);
        return;
    }
    const auto expanded = guerrero::expandSegmentation (sample, embedded.events);
    if (! expanded.success)
    {
        status.setText ("Preview: " + juce::String (expanded.error),
                        juce::dontSendNotification);
        return;
    }

    int exact = 0;
    const auto& source = sample.encapsulationSource == guerrero::EncapsulationSource::SecondLayer
        ? composition.secondLayer : composition.events;
    for (const auto& mapped : expanded.events)
    {
        const auto it = std::find_if (
            source.begin(), source.end(),
            [&mapped] (const guerrero::MusicalEvent& original)
            { return original.id == mapped.id; });
        if (it != source.end() && it->startTime == mapped.startTime
            && it->duration == mapped.duration)
            ++exact;
    }

    status.setText ("Preview: " + juce::String ((int) embedded.events.size())
                        + " events, " + juce::String (sample.slotCount)
                        + " slots, "
                        + (sample.relationship
                                   == guerrero::SegmentationRelationship::EqualMesh
                               ? "equal mesh" : "proportional")
                        + ", round-trip exact " + juce::String (exact) + "/"
                        + juce::String ((int) expanded.events.size()),
                    juce::dontSendNotification);
}

void CompositionLabComponent::removeSelectedSegment()
{
    const int index = selectedSegmentIndex();
    if (index < 0)
    {
        status.setText ("Select a segment first.", juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto savedSecond = composition.secondLayer;
    const auto savedSegments = composition.segmentations;

    erasePouredEventsForSegment (composition, composition.segmentations[(size_t) index]);
    composition.segmentations.erase (composition.segmentations.begin() + index);
    if (! recordDocumentChange ("Remove segment"))
    {
        composition.secondLayer = savedSecond;
        composition.segmentations = savedSegments;
        return;
    }
    refreshAfterEdit();
    status.setText ("Removed segment " + juce::String (index + 1),
                    juce::dontSendNotification);
}

void CompositionLabComponent::removeSelectedFirstLayerEvents()
{
    if (! hasComposition())
        return;
    const auto rows = eventsList.getSelectedRows();
    if (rows.isEmpty())
    {
        status.setText ("Select a first-layer event first.",
                        juce::dontSendNotification);
        return;
    }

    auto& composition = document->composition();
    const auto saved = composition;
    std::vector<guerrero::EventId> ids;
    ids.reserve ((size_t) rows.size());
    for (int i = 0; i < rows.size(); ++i)
    {
        const int row = rows[i];
        if (row >= 0 && row < (int) composition.events.size())
            ids.push_back (composition.events[(size_t) row].id);
    }
    if (ids.empty())
        return;

    const size_t before = composition.events.size();
    composition.events.erase (
        std::remove_if (composition.events.begin(), composition.events.end(),
                        [&ids] (const guerrero::MusicalEvent& event)
                        {
                            return std::find (ids.begin(), ids.end(), event.id)
                                   != ids.end();
                        }),
        composition.events.end());
    const int deleted = (int) (before - composition.events.size());
    if (deleted == 0)
        return;

    const juce::String label = deleted == 1 ? "Delete event" : "Delete events";
    if (! recordDocumentChange (label))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Deleted " + juce::String (deleted)
                        + (deleted == 1 ? " first-layer event"
                                        : " first-layer events"),
                    juce::dontSendNotification);
}

void CompositionLabComponent::clearFirstLayerEvents()
{
    if (! hasComposition())
        return;
    auto& composition = document->composition();
    if (composition.events.empty())
    {
        status.setText ("The first layer is already empty.",
                        juce::dontSendNotification);
        return;
    }

    const auto saved = composition;
    const int removed = (int) composition.events.size();
    composition.events.clear();
    if (! recordDocumentChange ("Clear first layer"))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Cleared " + juce::String (removed)
                        + (removed == 1 ? " first-layer event."
                                        : " first-layer events."),
                    juce::dontSendNotification);
}

void CompositionLabComponent::deleteVoice (int voice)
{
    if (! hasComposition() || voice <= 0)
        return;
    auto& composition = document->composition();
    const auto saved = composition;

    const size_t firstBefore = composition.events.size();
    composition.events.erase (
        std::remove_if (composition.events.begin(), composition.events.end(),
                        [voice] (const guerrero::MusicalEvent& event)
                        { return (int) event.voiceId == voice; }),
        composition.events.end());
    const int removedFirst = (int) (firstBefore - composition.events.size());

    std::vector<guerrero::EventId> removedSecond;
    for (const auto& event : composition.secondLayer)
        if ((int) event.voiceId == voice)
            removedSecond.push_back (event.id);
    composition.secondLayer.erase (
        std::remove_if (composition.secondLayer.begin(),
                        composition.secondLayer.end(),
                        [voice] (const guerrero::MusicalEvent& event)
                        { return (int) event.voiceId == voice; }),
        composition.secondLayer.end());
    for (const auto id : removedSecond)
        forgetPouredEvent (composition, id);

    const size_t gridsBefore = composition.rhythmGrids.size();
    composition.rhythmGrids.erase (
        std::remove_if (composition.rhythmGrids.begin(),
                        composition.rhythmGrids.end(),
                        [voice] (const guerrero::RhythmGrid& grid)
                        { return (int) grid.voiceId == voice; }),
        composition.rhythmGrids.end());
    bool sourceVoiceChanged = false;
    for (auto& segment : composition.segmentations)
    {
        const size_t before = segment.sourceVoices.size();
        segment.sourceVoices.erase (
            std::remove (segment.sourceVoices.begin(), segment.sourceVoices.end(),
                         (guerrero::VoiceId) voice),
            segment.sourceVoices.end());
        sourceVoiceChanged = sourceVoiceChanged
                             || segment.sourceVoices.size() != before;
    }

    const int removed = removedFirst + (int) removedSecond.size();
    if (removed == 0 && composition.rhythmGrids.size() == gridsBefore
        && ! sourceVoiceChanged)
    {
        status.setText ("Voice " + juce::String (voice)
                            + " has no events to delete.",
                        juce::dontSendNotification);
        return;
    }
    if (! recordDocumentChange ("Delete voice"))
    {
        composition = saved;
        return;
    }
    refreshAfterEdit();
    status.setText ("Deleted voice " + juce::String (voice) + " ("
                        + juce::String (removed)
                        + (removed == 1 ? " event)." : " events)."),
                    juce::dontSendNotification);
}

bool CompositionLabComponent::commitScorePosition()
{
    if (! hasComposition())
        return false;
    for (auto* field : {&positionVoiceField, &positionSlotField})
    {
        if (field->commit())
            continue;
        status.setText (field->getValidationError(), juce::dontSendNotification);
        return false;
    }
    return true;
}

bool CompositionLabComponent::jumpToSlot (guerrero::VoiceId voice, std::uint32_t slot)
{
    if (! hasComposition())
        return false;
    const auto position = scoreView.positionForSlot (voice, slot);
    if (! position)
    {
        status.setText ("The slot is outside the supported score range.", juce::dontSendNotification);
        return false;
    }
    positionVoiceField.setValue (voice);
    positionSlotField.setValue (slot);
    scoreView.moveEditCursor (*position);
    status.setText ("Voice " + juce::String ((juce::int64) voice)
                        + ", slot " + juce::String ((juce::int64) slot)
                        + " · measure " + juce::String (document->composition().measureNumber (position->measure))
                        + ", beat " + juce::String ((int) position->beat + 1)
                        + ", position " + juce::String ((int) position->subdivision + 1)
                        + "/" + juce::String ((int) position->subdivisions),
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showSectionJumpList()
{
    if (! hasComposition() || document->composition().sections.empty())
    {
        status.setText ("The score has no formal sections.", juce::dontSendNotification);
        return;
    }

    std::vector<const guerrero::FormalSection*> ordered;
    for (const auto& section : document->composition().sections)
        ordered.push_back (&section);
    std::stable_sort (ordered.begin(), ordered.end(), [] (const auto* first, const auto* second)
    {
        return first->startTime < second->startTime;
    });

    juce::PopupMenu menu;
    std::vector<guerrero::SectionId> ids;
    for (const auto* section : ordered)
    {
        ids.push_back (section->id);
        const auto name = section->name.empty() ? juce::String ("Section ") + juce::String (std::to_string (section->id))
                                                : juce::String (section->name);
        menu.addItem ((int) ids.size(), name + " · beat " + juce::String (section->startTime.toDouble(), 3));
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&jumpSectionButton),
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this), owner = document,
         revision = document->revision(), ids = std::move (ids)] (int item)
        {
            if (safe != nullptr && safe->document == owner && owner->revision() == revision
                && item > 0 && (size_t) item <= ids.size())
                safe->jumpToSection (ids[(size_t) item - 1]);
        });
}

bool CompositionLabComponent::jumpToSection (guerrero::SectionId id)
{
    if (! hasComposition())
        return false;

    const auto& sections = document->composition().sections;
    const auto section = std::find_if (sections.begin(), sections.end(),
        [id] (const auto& entry) { return entry.id == id; });
    if (section == sections.end() || ! scoreView.frameTimeRange (section->startTime, section->duration))
        return false;

    const auto name = section->name.empty() ? juce::String ("Section ") + juce::String (std::to_string (id))
                                            : juce::String (section->name);
    status.setText (name + " · beat " + juce::String (section->startTime.toDouble(), 3)
                    + "–" + juce::String ((section->startTime + section->duration).toDouble(), 3),
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showRepeatedNotesEditor()
{
    if (! hasComposition())
        return;
    if (scoreView.selectedEvents().empty())
    {
        status.setText ("Select notes in one score voice to repeat.", juce::dontSendNotification);
        return;
    }

    auto* window = new juce::AlertWindow ("Repeated notes · Material C",
        "Enter a count from 2 to 64 for equal attacks, or comma-separated weights. "
        "For example, 3,1,2 divides each selected note into half, a sixth and a third.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("repeats", "2", "Count or weights");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selected = scoreView.selectedEvents()] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != owner || owner->revision() != revision || safe->scoreView.selectedEvents() != selected)
                return;
            safe->repeatSelectedNotes (dialog->getTextEditorContents ("repeats"));
        }), true);
}

bool CompositionLabComponent::repeatSelectedNotes (const juce::String& input)
{
    if (! hasComposition())
        return false;
    guerrero::MaterialBehaviourOptions options;
    options.kind = guerrero::MaterialType::RepeatedNotes;
    if (input.containsChar (','))
    {
        const auto tokens = juce::StringArray::fromTokens (input, ",", "");
        for (const auto& token : tokens)
        {
            std::uint32_t weight = 0;
            if (tokens.size() > guerrero::kMaxMaterialRepeats || ! readUnsignedNumber (token, weight) || weight == 0)
            {
                status.setText ("Enter 2 to 64 positive whole weights separated by commas.", juce::dontSendNotification);
                return false;
            }
            options.repeatWeights.push_back (weight);
        }
        options.repeatCount = tokens.size();
    }
    else
    {
        std::uint32_t count = 0;
        if (! readUnsignedNumber (input, count) || count < 2 || count > guerrero::kMaxMaterialRepeats)
        {
            status.setText ("Enter a count from 2 to 64 or a pattern such as 3,1,2.", juce::dontSendNotification);
            return false;
        }
        options.repeatCount = (int) count;
    }
    const auto& selection = scoreView.selectedEvents();
    if (selection.empty() || std::any_of (selection.begin(), selection.end(),
                                         [] (const auto& ref) { return ref.secondLayer; }))
    {
        status.setText ("Select primary-layer notes in one voice.", juce::dontSendNotification);
        return false;
    }

    auto& score = document->composition();
    std::set<guerrero::EventId> selectedIds;
    for (const auto& ref : selection)
        selectedIds.insert (ref.id);
    std::vector<guerrero::MusicalEvent> line;
    guerrero::EventId highest = 0;
    for (const auto& event : score.events)
    {
        highest = std::max (highest, event.id);
        if (selectedIds.count (event.id) != 0 && ! event.isRest() && ! event.isGraceNote())
            line.push_back (event);
    }
    for (const auto& event : score.secondLayer)
        highest = std::max (highest, event.id);
    if (line.empty() || std::any_of (line.begin(), line.end(),
                                    [&] (const auto& e) { return e.voiceId != line.front().voiceId; }))
    {
        status.setText ("Select pitched notes in one voice.", juce::dontSendNotification);
        return false;
    }
    const auto added = line.size() * (size_t) (options.repeatCount - 1);
    constexpr auto maxId = (guerrero::EventId) std::numeric_limits<std::int64_t>::max();
    if (added > guerrero::limits::kMaxEventsPerComposition - score.events.size()
        || highest > maxId || added > maxId - highest)
    {
        status.setText ("The repeated notes would exceed the score's event or ID limit.", juce::dontSendNotification);
        return false;
    }

    std::stable_sort (line.begin(), line.end(),
        [] (const auto& a, const auto& b) { return a.startTime < b.startTime; });
    auto result = guerrero::applyMaterialBehaviour (line, options);
    if (! result.success)
    {
        status.setText ("Repeat notes refused: " + juce::String (result.message), juce::dontSendNotification);
        return false;
    }

    std::set<guerrero::EventId> replaced;
    for (const auto& event : line)
        replaced.insert (event.id);
    for (auto& event : result.events)
        if (replaced.count (event.id) == 0)
            event.id = ++highest;
    auto& events = score.events;
    events.erase (std::remove_if (events.begin(), events.end(),
        [&] (const auto& event) { return replaced.count (event.id) != 0; }), events.end());
    events.insert (events.end(), result.events.begin(), result.events.end());
    std::stable_sort (events.begin(), events.end(),
        [] (const auto& a, const auto& b) { return a.startTime < b.startTime; });
    if (! recordDocumentChange ("Repeat notes (Material C)"))
        return false;
    refreshAfterEdit();
    status.setText ("Repeated " + juce::String ((int) line.size()) + " notes into "
                    + juce::String ((int) result.events.size()) + " attacks.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::chooseRhythmGridMeasure()
{
    if (! hasComposition())
        return;

    const auto position = scoreView.editPosition();
    const auto bar = document->composition().measureNumber (position ? position->measure : 0);
    auto* window = new juce::AlertWindow ("Rhythm grid", "Choose a voice and a printed bar number.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("voice", juce::String ((int) positionVoiceField.getValue()), "Voice");
    window->addTextEditor ("bar", juce::String (bar), "Bar");
    window->addButton ("Edit subdivisions", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Fill, copy or paste...", 2);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window),
         owner = document, revision = document->revision()] (int result)
        {
            if (result == 0 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != owner || owner->revision() != revision)
                return;
            std::uint32_t voice = 0, printedBar = 0;
            if (! readUnsignedNumber (dialog->getTextEditorContents ("voice"), voice)
                || ! readUnsignedNumber (dialog->getTextEditorContents ("bar"), printedBar))
            {
                safe->status.setText ("Enter a whole voice ID and bar number.", juce::dontSendNotification);
                return;
            }
            if (result == 2)
                safe->showRhythmGridFill (voice, printedBar);
            else
                safe->showRhythmGridEditor (voice, printedBar);
        }), true);
}

void CompositionLabComponent::showRhythmGridFill (guerrero::VoiceId voice, std::uint32_t firstBar)
{
    juce::String message = "Fill 4/4 bars with permutations of 4, 5, 6, 7 or copy the chosen range. ";
    if (gridClipboard.rows.empty())
        message << "Copy a range here first to enable paste.";
    else
        message << "Paste replaces " << (int) gridClipboard.denominators.size()
                << " bar(s) from First bar, ignoring Last bar. Enter " << (int) gridClipboard.rows.size()
                << " destination voice ID(s) in order.";
    auto* window = new juce::AlertWindow ("Rhythm grid range", message,
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("voices", juce::String (voice), "Voice IDs (comma-separated)");
    window->addTextEditor ("first", juce::String (firstBar), "First bar");
    window->addTextEditor ("last", juce::String (firstBar), "Last bar");
    window->addButton ("Fill 4/4", 1);
    window->addButton ("Copy range", 2);
    if (! gridClipboard.rows.empty())
        window->addButton ("Paste range", 3);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window),
         owner = document, revision = document->revision()] (int result)
        {
            if (result == 0 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != owner || owner->revision() != revision)
                return;
            std::uint32_t first = 0, last = 0;
            if (! readUnsignedNumber (dialog->getTextEditorContents ("first"), first)
                || (result != 3 && ! readUnsignedNumber (dialog->getTextEditorContents ("last"), last)))
            {
                safe->status.setText ("Enter whole numbers for the first and last bars.",
                                      juce::dontSendNotification);
                return;
            }
            const auto action = result == 3 ? GridAction::paste : result == 2 ? GridAction::copy : GridAction::fill;
            safe->editGridRange (action, dialog->getTextEditorContents ("voices"), first, last);
        }), true);
}

bool CompositionLabComponent::editGridRange (GridAction action, const juce::String& text,
                                              std::uint32_t firstBar, std::uint32_t lastBar)
{
    if (! hasComposition())
        return false;

    auto& score = document->composition();
    if (action == GridAction::paste)
    {
        if (gridClipboard.denominators.empty()
            || gridClipboard.denominators.size() - 1 > std::numeric_limits<std::uint32_t>::max() - firstBar)
            return false;
        lastBar = firstBar + (std::uint32_t) (gridClipboard.denominators.size() - 1);
    }
    if (firstBar < score.firstMeasureNumber || lastBar < firstBar
        || lastBar - score.firstMeasureNumber >= guerrero::limits::kMaxRhythmMeasures)
    {
        status.setText ("Choose an ordered range of printed bars within the rhythm-grid limit.",
                        juce::dontSendNotification);
        return false;
    }

    std::vector<guerrero::VoiceId> voices;
    std::set<guerrero::VoiceId> seen;
    for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
    {
        if (token.isEmpty())
            continue;
        guerrero::VoiceId voice = 0;
        if (! readUnsignedNumber (token, voice) || voice == 0
            || voice > (std::uint32_t) std::numeric_limits<int>::max() || ! seen.insert (voice).second
            || voices.size() >= guerrero::limits::kMaxVoicesPerComposition)
        {
            status.setText ("Enter a list of distinct positive voice IDs.", juce::dontSendNotification);
            return false;
        }
        voices.push_back (voice);
    }
    if (voices.empty())
    {
        status.setText ("Enter at least one voice ID.", juce::dontSendNotification);
        return false;
    }

    const auto firstMeasure = firstBar - score.firstMeasureNumber;
    const auto lastMeasure = lastBar - score.firstMeasureNumber;
    if (action == GridAction::copy)
    {
        GridClipboard snapshot;
        for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
            snapshot.denominators.push_back (score.meterForMeasure (measure).denominator);
        for (auto voice : voices)
        {
            auto& bars = snapshot.rows.emplace_back();
            for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
                bars.push_back (scoreView.subdivisionsForMeasure (voice, measure));
        }
        gridClipboard = std::move (snapshot);
        status.setText ("Copied rhythm grid. Choose a starting bar and destination voices to paste.",
                        juce::dontSendNotification);
        return true;
    }
    if (action == GridAction::paste && voices.size() != gridClipboard.rows.size())
    {
        status.setText ("Enter one destination voice for each copied voice.", juce::dontSendNotification);
        return false;
    }
    for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
    {
        const auto meter = score.meterForMeasure (measure);
        if (action == GridAction::paste)
        {
            const auto offset = measure - firstMeasure;
            if (meter.numerator != gridClipboard.rows.front()[offset].size()
                || meter.denominator != gridClipboard.denominators[offset])
            {
                status.setText ("Different meter at bar " + juce::String (score.measureNumber (measure)) + ".",
                                juce::dontSendNotification);
                return false;
            }
        }
        else if (meter.numerator != 4 || meter.denominator != 4)
        {
            status.setText ("Bar " + juce::String (score.measureNumber (measure)) + " is outside 4/4.",
                            juce::dontSendNotification);
            return false;
        }
    }

    auto grids = score.rhythmGrids;
    bool changed = false;
    for (size_t voiceIndex = 0; voiceIndex < voices.size(); ++voiceIndex)
    {
        const auto voice = voices[voiceIndex];
        auto grid = std::find_if (grids.begin(), grids.end(),
                                  [voice] (const auto& entry) { return entry.voiceId == voice; });
        if (grid == grids.end())
        {
            if (grids.size() >= guerrero::limits::kMaxVoicesPerComposition)
            {
                status.setText ("The score is at its rhythm-grid voice limit.", juce::dontSendNotification);
                return false;
            }
            grids.push_back ({voice, {}});
            grid = std::prev (grids.end());
        }
        while (grid->measures.size() < firstMeasure)
        {
            const auto barIndex = (std::uint32_t) grid->measures.size();
            grid->measures.push_back ({barIndex, scoreView.subdivisionsForMeasure (voice, barIndex)});
        }
        for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
        {
            std::vector<std::uint32_t> row;
            if (action == GridAction::paste)
                row = gridClipboard.rows[voiceIndex][measure - firstMeasure];
            else
            {
                // Six orders of 5–7, each with four rotations of the full row.
                // A group of four adjacent voices uses distinct counts on each beat.
                row = {4, 5, 6, 7};
                const auto permutation = (measure + voiceIndex / 4) % 6;
                for (size_t i = 0; i < permutation; ++i)
                    std::next_permutation (row.begin() + 1, row.end());
                const auto rotation = (measure / 6 + voiceIndex % 4) % 4;
                std::rotate (row.begin(), row.begin() + (std::ptrdiff_t) rotation, row.end());
            }
            if (measure == grid->measures.size())
            {
                grid->measures.push_back ({measure, std::move (row)});
                changed = true;
            }
            else if (grid->measures[measure].subdivisions != row)
            {
                grid->measures[measure].subdivisions = std::move (row);
                changed = true;
            }
        }
    }

    if (changed)
    {
        score.rhythmGrids = std::move (grids);
        if (! recordDocumentChange (action == GridAction::paste ? "Paste rhythm grid" : "Fill 4/4 rhythm grid"))
            return false;
        refreshAfterEdit();
    }
    tupletMeshBtn.setToggleState (true, juce::dontSendNotification);
    scoreView.setShowTupletMesh (true);
    status.setText (action == GridAction::paste ? "Pasted the rhythm grid." : "Filled the rhythm grid for the selected voices and bars.",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::retimeSelectedTuplets (guerrero::Composition& composition,
                                                     std::size_t& changed)
{
    std::set<guerrero::EventId> primary, secondary;
    for (const auto& event : scoreView.selectedEvents())
        (event.secondLayer ? secondary : primary).insert (event.id);

    const auto result = guerrero::applyTupletMesh (composition, primary, secondary);
    if (! result.error.empty())
    {
        status.setText (juce::String (result.error), juce::dontSendNotification);
        return false;
    }
    changed = result.changedEvents;
    return true;
}

bool CompositionLabComponent::toggleTupletMeshPreview()
{
    if (workingTupletMesh)
        return false;
    if (tupletMeshPreview != nullptr)
    {
        clearTupletMeshPreview();
        status.setText ("Showing the score's saved timing.", juce::dontSendNotification);
        return true;
    }
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    return showTupletMeshPreview (false);
}

bool CompositionLabComponent::toggleWorkingTupletMesh()
{
    clearTupletMeshPreview();
    if (workingTupletMesh)
    {
        workingTupletMesh = false;
        generatorPanel.refreshReplayTiming();
        status.setText ("Showing the score's saved timing.", juce::dontSendNotification);
        return true;
    }
    workingTupletMesh = showTupletMeshPreview (true);
    generatorPanel.refreshReplayTiming();
    return workingTupletMesh;
}

bool CompositionLabComponent::showTupletMeshPreview (bool wholeScore)
{
    if (! hasComposition() || document->composition().rhythmGrids.empty())
        return false;
    auto preview = std::make_unique<guerrero::Composition> (document->composition());
    std::size_t changed = 0;
    if (wholeScore)
    {
        std::set<guerrero::EventId> primary, secondary;
        for (const auto& event : preview->events)
            primary.insert (event.id);
        for (const auto& event : preview->secondLayer)
            secondary.insert (event.id);
        const auto result = guerrero::applyTupletMesh (*preview, primary, secondary);
        if (! result.error.empty())
        {
            status.setText (juce::String (result.error), juce::dontSendNotification);
            return false;
        }
    }
    else if (! retimeSelectedTuplets (*preview, changed))
        return false;
    if (! wholeScore && changed == 0)
    {
        status.setText ("The tuplet mesh did not change the selected note times.", juce::dontSendNotification);
        return true;
    }
    const auto errors = preview->getValidationErrors();
    if (! errors.empty())
    {
        status.setText (juce::String (errors.front()), juce::dontSendNotification);
        return false;
    }
    if (isPlaybackActive())
        stopPlayback();
    tupletMeshPreview = std::move (preview);
    scoreView.setComposition (tupletMeshPreview.get(), true);
    status.setText (wholeScore ? "Working under the tuplet mesh. Score view and playback use the mapped timing."
                               : "Previewing the tuplet mesh. Apply it to save the new timing.",
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::clearTupletMeshPreview()
{
    if (tupletMeshPreview == nullptr)
        return;
    auto oldPreview = std::move (tupletMeshPreview);
    if (isPlaybackActive())
        stopPlayback();
    scoreView.setComposition (hasComposition() ? &document->composition() : nullptr, true);
}

bool CompositionLabComponent::applySelectedTupletMesh()
{
    if (workingTupletMesh || ! hasComposition() || ! scoreView.hasSelection())
        return false;
    std::size_t changed = 0;
    if (! retimeSelectedTuplets (document->composition(), changed))
        return false;
    if (changed == 0)
    {
        status.setText ("The tuplet mesh did not change the selected note times.", juce::dontSendNotification);
        return true;
    }
    if (! recordDocumentChange ("Apply tuplet mesh"))
        return false;
    refreshAfterEdit();
    status.setText ("Applied the tuplet mesh to " + juce::String (static_cast<int> (changed)) + " events.",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::convertWorkingMeshTimes (std::vector<guerrero::MusicalEvent>& events,
                                                        guerrero::MeshDirection direction)
{
    if (! workingTupletMesh)
        return true;
    const auto& score = document->composition();
    auto placement = std::make_unique<guerrero::Composition>();
    placement->meters = score.meters;
    placement->rhythmGrids = score.rhythmGrids;
    placement->events = std::move (events);
    std::set<guerrero::EventId> ids;
    for (const auto& event : placement->events)
        ids.insert (event.id);
    const auto result = guerrero::applyTupletMesh (*placement, ids, {}, direction);
    events = std::move (placement->events);
    if (result.error.empty())
        return true;
    status.setText (juce::String (result.error), juce::dontSendNotification);
    return false;
}

void CompositionLabComponent::showRhythmGridEditor (guerrero::VoiceId voice, std::uint32_t bar)
{
    const auto firstBar = document->composition().firstMeasureNumber;
    if (voice == 0 || voice > (std::uint32_t) std::numeric_limits<int>::max()
        || bar < firstBar || bar - firstBar >= guerrero::limits::kMaxRhythmMeasures)
    {
        status.setText ("Choose a valid voice and bar for the rhythm grid.", juce::dontSendNotification);
        return;
    }

    const auto counts = scoreView.subdivisionsForMeasure (voice, bar - firstBar);
    juce::StringArray beats;
    for (const auto count : counts)
        beats.add (juce::String (count));
    auto* window = new juce::AlertWindow ("Voice " + juce::String (voice) + " · bar " + juce::String (bar),
        "Enter " + juce::String ((int) counts.size()) + " subdivision counts, one per beat. Each count is 4–32.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("subdivisions", beats.joinIntoString (" "), "Subdivisions");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), voice, bar,
         owner = document, revision = document->revision()] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->hasComposition()
                && safe->document == owner && owner->revision() == revision)
                safe->setRhythmGrid (voice, bar, dialog->getTextEditorContents ("subdivisions"));
        }), true);
}

bool CompositionLabComponent::setRhythmGrid (guerrero::VoiceId voice, std::uint32_t bar, const juce::String& text)
{
    if (! hasComposition())
        return false;
    auto& score = document->composition();
    if (voice == 0 || voice > (std::uint32_t) std::numeric_limits<int>::max()
        || bar < score.firstMeasureNumber || bar - score.firstMeasureNumber >= guerrero::limits::kMaxRhythmMeasures)
        return false;

    const auto measure = bar - score.firstMeasureNumber;
    const auto beatCount = score.meterForMeasure (measure).numerator;
    std::vector<std::uint32_t> subdivisions;
    for (const auto& token : juce::StringArray::fromTokens (text, ", \t\r\n", {}))
    {
        if (token.isEmpty())
            continue;
        std::uint32_t count = 0;
        if (! readUnsignedNumber (token, count) || count < 4 || count > 32)
        {
            status.setText ("Each beat needs a whole subdivision count from 4 to 32.", juce::dontSendNotification);
            return false;
        }
        subdivisions.push_back (count);
    }
    if (subdivisions.size() != beatCount)
    {
        status.setText ("This bar needs " + juce::String (beatCount) + " subdivision counts.", juce::dontSendNotification);
        return false;
    }
    if (subdivisions != scoreView.subdivisionsForMeasure (voice, measure))
    {
        const auto existing = std::find_if (score.rhythmGrids.begin(), score.rhythmGrids.end(),
            [voice] (const auto& grid) { return grid.voiceId == voice; });
        auto grid = existing != score.rhythmGrids.end() ? *existing : guerrero::RhythmGrid {voice, {}};
        while (grid.measures.size() <= measure)
        {
            const auto barIndex = (std::uint32_t) grid.measures.size();
            grid.measures.push_back ({barIndex, scoreView.subdivisionsForMeasure (voice, barIndex)});
        }
        grid.measures[measure].subdivisions = std::move (subdivisions);
        if (existing == score.rhythmGrids.end())
            score.rhythmGrids.push_back (std::move (grid));
        else
            *existing = std::move (grid);
        if (! recordDocumentChange ("Edit rhythm grid"))
            return false;
        refreshAfterEdit();
    }
    tupletMeshBtn.setToggleState (true, juce::dontSendNotification);
    scoreView.setShowTupletMesh (true);
    status.setText ("Rhythm grid set for voice " + juce::String (voice) + " · bar " + juce::String (bar) + ".",
                    juce::dontSendNotification);
    return true;
}

namespace {
constexpr size_t kMaxTempoFileBytes = 8 * 1024 * 1024;
constexpr auto kTempoFileHeader = "beat,bpm";
}

void CompositionLabComponent::showTempoMapMenu()
{
    if (! hasComposition())
        return;
    juce::PopupMenu menu;
    menu.addItem (1, "Edit tempo map...");
    menu.addItem (2, "Load tempo CSV...");
    menu.addItem (3, "Save tempo CSV...");
    menu.addSeparator();
    menu.addItem (4, "Save event timing CSV...");
    menu.addItem (5, "Save selected event timing CSV...", scoreView.hasSelection());
    menu.addItem (6, "Save level timing CSV...");
    menu.addItem (7, "Save selected level timing CSV...", scoreView.hasSelection());
    const auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tempoMapButton), [safe] (int item)
    {
        if (safe == nullptr || ! safe->hasComposition())
            return;
        if (item == 1)
            safe->showTempoMapEditor();
        else if (item >= 2 && item <= 7)
            safe->chooseTempoFile (item == 7 ? TempoFileAction::saveSelectedLevels
                                   : item == 6 ? TempoFileAction::saveLevels
                                   : item == 5 ? TempoFileAction::saveSelection
                                   : item == 4 ? TempoFileAction::saveEvents
                                   : item == 3 ? TempoFileAction::saveMap : TempoFileAction::loadMap);
    });
}

void CompositionLabComponent::chooseTempoFile (TempoFileAction action)
{
    const bool save = action != TempoFileAction::loadMap;
    const bool selectionOnly = action == TempoFileAction::saveSelection || action == TempoFileAction::saveSelectedLevels;
    const bool levels = action == TempoFileAction::saveLevels || action == TempoFileAction::saveSelectedLevels;
    if (selectionOnly && ! scoreView.hasSelection())
        return;
    const bool events = levels || selectionOnly || action == TempoFileAction::saveEvents;
    const auto name = events ? juce::String (selectionOnly ? "selected-" : "") + (levels ? "level-timing.csv" : "event-timing.csv")
                             : juce::String ("tempo-map.csv");
    const auto title = events ? juce::String (selectionOnly ? "Save selected " : "Save ") + (levels ? "level timing CSV" : "event timing CSV")
                              : juce::String (save ? "Save score tempo map" : "Load score tempo map");
    const auto initial = save ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (name)
                              : juce::File {};
    fileChooser = std::make_unique<juce::FileChooser> (title, initial, "*.csv");
    const auto mode = save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                           : juce::FileBrowserComponent::openMode;
    fileChooser->launchAsync (mode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         owner = document, revision = document->revision(), save, events, selectionOnly, levels,
         selected = selectionOnly ? scoreView.selectedEvents() : std::vector<ScoreView::EventRef> {},
         mesh = tupletMeshPreview != nullptr] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (file == juce::File {} || safe == nullptr || ! safe->hasComposition()
                || safe->document != owner || owner->revision() != revision)
                return;
            if (events && (mesh != (safe->tupletMeshPreview != nullptr)
                || (selectionOnly && selected != safe->scoreView.selectedEvents())))
            {
                safe->status.setText ("The score view changed. Choose the timing export again.", juce::dontSendNotification);
                return;
            }
            if (events)
                safe->status.setText (safe->scoreView.saveEventTimingCsv (file, selectionOnly, levels)
                    ? "Saved timing to " + file.getFileName()
                    : "Could not save timing to " + file.getFileName(), juce::dontSendNotification);
            else if (save)
                safe->saveTempoFile (file);
            else
                safe->loadTempoFile (file);
        });
}

bool CompositionLabComponent::loadTempoFile (const juce::File& file)
{
    if (! hasComposition())
        return false;
    auto stream = file.createInputStream();
    juce::MemoryBlock bytes;
    if (stream != nullptr && stream->getTotalLength() <= static_cast<juce::int64> (kMaxTempoFileBytes))
        stream->readIntoMemoryBlock (bytes, kMaxTempoFileBytes + 1);
    if (stream == nullptr || stream->getStatus().failed() || bytes.getSize() == 0
        || bytes.getSize() > kMaxTempoFileBytes)
    {
        status.setText ("Tempo map unchanged. The file is empty, unreadable or larger than 8 MiB.", juce::dontSendNotification);
        return false;
    }
    if (std::memchr (bytes.getData(), 0, bytes.getSize()) != nullptr)
    {
        status.setText ("Tempo map unchanged. A tempo CSV must be a text file.", juce::dontSendNotification);
        return false;
    }
    const auto text = juce::String::createStringFromData (bytes.getData(), static_cast<int> (bytes.getSize()));
    if (text.upToFirstOccurrenceOf ("\n", false, false).trim() != kTempoFileHeader)
    {
        status.setText ("Tempo map unchanged. The first line must be beat,bpm.", juce::dontSendNotification);
        return false;
    }
    return setTempoMap (text.fromFirstOccurrenceOf ("\n", false, false));
}

bool CompositionLabComponent::saveTempoFile (const juce::File& file)
{
    if (! hasComposition())
        return false;
    const auto saved = file.replaceWithText (juce::String (kTempoFileHeader) + "\n" + tempoMapText());
    status.setText (saved ? "Saved tempo map to " + file.getFileName()
                          : "Could not save tempo map to " + file.getFileName(),
                    juce::dontSendNotification);
    return saved;
}

juce::String CompositionLabComponent::tempoMapText() const
{
    juce::StringArray entries;
    for (const auto& entry : document->composition().tempoMap)
    {
        char buffer[48];
        const auto bpm = std::to_chars (buffer, buffer + sizeof (buffer), entry.bpm);
        entries.add (juce::String (guerrero::rational::toString (entry.beatPosition)) + ", "
                     + juce::String::fromUTF8 (buffer, static_cast<int> (bpm.ptr - buffer)));
    }
    return entries.joinIntoString ("\n");
}

void CompositionLabComponent::showTempoMapEditor()
{
    if (! hasComposition())
        return;
    auto* window = new juce::AlertWindow ("Tempo map",
        "Enter one beat, BPM pair per line, such as 0, 120 or 7/2, 96. "
        "Beats are quarter notes from the start. An empty map uses the default tempo.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("tempos", tempoMapText(), "Beat, BPM");
    window->getTextEditor ("tempos")->setMultiLine (true, true);
    window->addButton ("Apply", 1);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto revision = document->revision();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window),
         owner = document, revision] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->hasComposition()
                && safe->document == owner && owner->revision() == revision)
                safe->setTempoMap (dialog->getTextEditorContents ("tempos"));
        }), true);
}

bool CompositionLabComponent::setTempoMap (const juce::String& text)
{
    if (! hasComposition())
        return false;
    std::vector<guerrero::Composition::TempoEntry> entries;
    const auto lines = juce::StringArray::fromLines (text);
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto line = lines[i].trim();
        if (line.isEmpty())
            continue;
        const auto beat = guerrero::rational::parse (line.upToFirstOccurrenceOf (",", false, false).trim().toStdString()).canonical();
        const auto value = line.fromFirstOccurrenceOf (",", false, false).trim().toStdString();
        double bpm = 0.0;
        const auto end = value.data() + value.size();
        const auto parsed = std::from_chars (value.data(), end, bpm);
        if (! line.containsChar (',') || ! beat.isValid() || beat.numerator < 0
            || parsed.ec != std::errc {} || parsed.ptr != end || ! std::isfinite (bpm) || bpm <= 0.0
            || entries.size() >= guerrero::limits::kMaxTempoEntries)
        {
            status.setText ("Tempo map unchanged. Check line " + juce::String (i + 1)
                + " for a nonnegative beat and positive BPM.", juce::dontSendNotification);
            return false;
        }
        entries.push_back ({beat, bpm});
    }
    // Keep the declared order at a shared onset, as in the composition codec.
    std::stable_sort (entries.begin(), entries.end(), [] (const auto& a, const auto& b)
                      { return a.beatPosition < b.beatPosition; });
    auto& tempoMap = document->composition().tempoMap;
    if (entries.size() != tempoMap.size() || ! std::equal (entries.begin(), entries.end(), tempoMap.begin(),
        [] (const auto& a, const auto& b) { return a.beatPosition == b.beatPosition && a.bpm == b.bpm; }))
    {
        tempoMap = std::move (entries);
        if (! recordDocumentChange ("Edit tempo map"))
            return false;
        refreshAfterEdit();
    }
    if (! tempoMap.empty())
        tempiBtn.setToggleState (true, juce::sendNotificationSync);
    status.setText (tempoMap.empty() ? "Tempo map cleared." : "Tempo map saved in the score.",
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showFirstMeasureEditor()
{
    if (! hasComposition())
        return;
    auto* window = new juce::AlertWindow ("First measure number",
        "Set the starting bar number for this score and its MusicXML export.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("number", juce::String (document->composition().firstMeasureNumber), "Number");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    const auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto identity = document->identity();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, identity] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->hasComposition()
                && safe->document == openedDocument && safe->document->identity() == identity)
                safe->setFirstMeasure (dialog->getTextEditorContents ("number"));
        }), true);
}

bool CompositionLabComponent::setFirstMeasure (const juce::String& text)
{
    if (! hasComposition())
        return false;
    const auto value = text.trim();
    constexpr auto maxNumber = guerrero::limits::kMaxFirstMeasureNumber;
    const int number = value.length() <= juce::String (maxNumber).length()
        && value.containsOnly ("0123456789") ? value.getIntValue() : 0;
    if (number < 1 || number > (int) maxNumber)
    {
        status.setText ("Enter a first measure number from 1 to " + juce::String (maxNumber) + ".",
                        juce::dontSendNotification);
        return false;
    }
    auto& composition = document->composition();
    if (composition.firstMeasureNumber == (std::uint32_t) number)
        return true;
    composition.firstMeasureNumber = (std::uint32_t) number;
    if (! recordDocumentChange ("Set first measure number"))
        return false;
    const int start = startMeasureBox.getSelectedId();
    const int end = endMeasureBox.getSelectedId();
    refreshMeasureBoxes();
    startMeasureBox.setSelectedId (start, juce::dontSendNotification);
    endMeasureBox.setSelectedId (end, juce::dontSendNotification);
    status.setText ("First measure is now " + juce::String (number) + ".", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showInsertAtSlot()
{
    if (! commitScorePosition())
        return;
    const auto voice = (guerrero::VoiceId) positionVoiceField.getValue();
    const auto slot = (std::uint32_t) positionSlotField.getValue();
    if (! jumpToSlot (voice, slot))
        return;

    auto* window = new juce::AlertWindow (
        "Insert note", "Voice " + juce::String ((juce::int64) voice)
                           + ", slot " + juce::String ((juce::int64) slot),
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("pitch", "72", "Pitch (quarter tones)");
    window->addTextEditor ("length", "1", "Length (slots)");
    window->addTextEditor ("material", "0", "Material ID");
    window->addTextEditor ("dynamics", "0.8", "Dynamics (0–1)");
    window->addButton ("Insert", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto revision = document->revision();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, revision, voice, slot] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision)
                return;
            const auto readNumber = [&dialog] (const char* key, auto& value)
            {
                const auto text = dialog->getTextEditorContents (key).trim().toStdString();
                const auto* end = text.data() + text.size();
                const auto parsed = std::from_chars (text.data(), end, value);
                return parsed.ec == std::errc{} && parsed.ptr == end;
            };
            int pitch = 0;
            std::uint32_t length = 0;
            guerrero::MaterialId material = 0;
            double dynamics = 0.0;
            if (! readNumber ("pitch", pitch) || ! readNumber ("length", length)
                || ! readNumber ("material", material) || ! readNumber ("dynamics", dynamics))
            {
                safe->status.setText ("Enter a pitch, positive slot count, material ID and dynamics.",
                                      juce::dontSendNotification);
                return;
            }
            safe->insertAtSlot (voice, slot, length, pitch, material, dynamics);
        }), true);
}

bool CompositionLabComponent::insertAtSlot (guerrero::VoiceId voice, std::uint32_t slot,
                                            std::uint32_t length, int pitch,
                                            guerrero::MaterialId material, double dynamics)
{
    if (! hasComposition())
        return false;
    if (slot == 0 || length == 0 || length - 1 > std::numeric_limits<std::uint32_t>::max() - slot
        || pitch < 0 || voice == 0 || voice > (guerrero::VoiceId) std::numeric_limits<int>::max()
        || ! std::isfinite (dynamics) || dynamics < 0.0 || dynamics > 1.0)
    {
        status.setText ("Enter a valid score position, duration, pitch and dynamics.",
                        juce::dontSendNotification);
        return false;
    }

    const auto first = scoreView.positionForSlot (voice, slot);
    const auto last = length == 1 ? first : scoreView.positionForSlot (voice, slot + (length - 1));
    if (! first || ! last)
    {
        status.setText ("The note would extend beyond the supported score range.",
                        juce::dontSendNotification);
        return false;
    }
    const auto end = last->start + last->duration;
    auto& events = document->composition().events;
    guerrero::EventId lastId = 0;
    for (const auto& event : events)
        lastId = std::max (lastId, event.id);
    if (events.size() >= guerrero::limits::kMaxEventsPerComposition
        || lastId == std::numeric_limits<guerrero::EventId>::max())
    {
        status.setText ("The document has no capacity for another event.", juce::dontSendNotification);
        return false;
    }

    guerrero::MusicalEvent event;
    event.id = lastId + 1;
    event.voiceId = voice;
    event.materialId = material;
    event.startTime = first->start;
    event.duration = end - first->start;
    event.pitch = guerrero::QuarterTonePitch {pitch};
    event.dynamics = dynamics;
    std::vector<guerrero::MusicalEvent> placed {event};
    if (! convertWorkingMeshTimes (placed))
        return false;
    auto& note = placed.front();
    const auto storedEnd = note.startTime + note.duration;
    if (std::any_of (events.begin(), events.end(), [&] (const auto& existing)
        {
            return existing.voiceId == voice && ! existing.isGraceNote() && existing.startTime < storedEnd
                && note.startTime < existing.startTime + existing.duration;
        }))
    {
        status.setText ("That span overlaps an event in the destination voice.", juce::dontSendNotification);
        return false;
    }
    events.push_back (std::move (note));
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
    {
        return a.startTime < b.startTime;
    });
    if (! recordDocumentChange ("Insert note at slot"))
        return false;
    refreshAfterEdit();
    jumpToSlot (voice, slot);
    status.setText ("Inserted a note at voice " + juce::String ((juce::int64) voice)
                        + ", slot " + juce::String ((juce::int64) slot) + ".",
                    juce::dontSendNotification);
    return true;
}

std::vector<guerrero::MusicalEvent> CompositionLabComponent::selectedScoreEvents() const
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return {};
    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);

    const auto& composition = workingTupletMesh && tupletMeshPreview != nullptr
                            ? *tupletMeshPreview : document->composition();
    std::vector<guerrero::MusicalEvent> copied;
    const auto copyFrom = [&copied] (const auto& events, const auto& ids)
    {
        for (const auto& event : events)
            if (ids.count (event.id) != 0)
                copied.push_back (event);
    };
    copyFrom (composition.events, firstIds);
    copyFrom (composition.secondLayer, secondIds);
    sortClipboardEvents (copied);
    return copied;
}

bool CompositionLabComponent::copyScoreSelection()
{
    auto copied = selectedScoreEvents();
    if (copied.empty())
        return false;
    setScoreClipboard (std::move (copied));
    status.setText ("Copied " + juce::String ((int) copiedScoreEvents.size()) + " score events.",
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::setScoreClipboard (std::vector<guerrero::MusicalEvent> events)
{
    copiedScoreEvents = std::move (events);
    ++scoreClipboardRevision;
    const auto hasCopy = ! copiedScoreEvents.empty();
    pasteScoreButton.setEnabled (hasCopy);
    pasteModifyButton.setEnabled (hasCopy);
    saveScoreClipboardButton.setEnabled (hasCopy);
    clearScoreClipboardButton.setEnabled (hasCopy);
}

void CompositionLabComponent::chooseScoreClipboardFile (bool save)
{
    if (save && copiedScoreEvents.empty())
        return;
    fileChooser = std::make_unique<juce::FileChooser> (
        save ? "Save score copy for pasting" : "Load score events for pasting", juce::File(), "*.json");
    const auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    const auto chooserMode = save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                                  : juce::FileBrowserComponent::openMode;
    fileChooser->launchAsync (chooserMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, save, revision = scoreClipboardRevision] (const juce::FileChooser& chooser)
        {
            if (safe == nullptr || chooser.getResult() == juce::File())
                return;
            if (! save)
                safe->loadScoreClipboard (chooser.getResult());
            else if (safe->scoreClipboardRevision == revision)
                safe->saveScoreClipboard (chooser.getResult());
            else
                safe->status.setText ("The score copy changed while choosing a file.", juce::dontSendNotification);
        });
}

bool CompositionLabComponent::saveScoreClipboard (const juce::File& file)
{
    if (copiedScoreEvents.empty())
        return false;
    guerrero::Composition handoff;
    handoff.name = "Score copy";
    handoff.events = copiedScoreEvents;
    guerrero::EventId id = 1;
    for (auto& event : handoff.events)
    {
        event.id = id++;
        event.sourceCurveId = guerrero::kInvalidId;
        event.rhythmicProvenance.reset();
    }
    const auto saved = guerrero::saveComposition (handoff);
    if (! saved.success || ! file.replaceWithText (juce::String (saved.text)))
    {
        status.setText ("Could not save score copy. " + (saved.success ? file.getFileName() : juce::String (saved.error)),
                        juce::dontSendNotification);
        return false;
    }
    status.setText ("Saved score copy to " + file.getFileName() + ".", juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::loadScoreClipboard (const juce::File& file)
{
    const auto fail = [this] (const juce::String& reason)
    {
        status.setText ("Could not load score clipboard. " + reason, juce::dontSendNotification);
        return false;
    };
    auto input = file.createInputStream();
    if (input == nullptr || input->getTotalLength() > (juce::int64) guerrero::kMaxCompositionDocumentBytes)
        return fail ("Choose a readable Lab composition or handoff file within the size limit.");
    juce::MemoryBlock bytes;
    input->readIntoMemoryBlock (bytes, guerrero::kMaxCompositionDocumentBytes + 1);
    if (bytes.getSize() == 0 || bytes.getSize() > guerrero::kMaxCompositionDocumentBytes)
        return fail ("The file is empty or too large.");
    const auto text = juce::String::createStringFromData (bytes.getData(), (int) bytes.getSize());
    auto loaded = guerrero::loadComposition (text.toStdString());
    if (! loaded.success)
        return fail (juce::String (loaded.error));

    auto& first = loaded.composition.events;
    auto& second = loaded.composition.secondLayer;
    const auto count = first.size() + second.size();
    if (count == 0 || count > guerrero::limits::kMaxEventsPerComposition)
        return fail ("The file must contain at least one event and fit within one score layer.");
    first.reserve (count);
    first.insert (first.end(), std::make_move_iterator (second.begin()), std::make_move_iterator (second.end()));
    sortClipboardEvents (first);
    setScoreClipboard (std::move (first));
    status.setText ("Loaded " + juce::String ((int) count) + " events for pasting from " + file.getFileName() + ".",
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showPasteModify()
{
    if (! commitScorePosition() || copiedScoreEvents.empty())
        return;
    const auto pitched = std::find_if (copiedScoreEvents.begin(), copiedScoreEvents.end(),
                                       [] (const auto& event) { return ! event.isRest(); });
    const bool hasPitches = pitched != copiedScoreEvents.end();
    const auto voice = (guerrero::VoiceId) positionVoiceField.getValue();
    const auto slot = (std::uint32_t) positionSlotField.getValue();
    if (! jumpToSlot (voice, slot))
        return;

    auto* window = new juce::AlertWindow (
        "Paste modify", "Scale time by a whole number or fraction, such as 3/2. "
                        "Pitch changes use the first copied pitched event as the anchor.",
        juce::MessageBoxIconType::NoIcon, this);
    if (hasPitches)
        window->addTextEditor ("pitch", juce::String (pitched->pitch->value), "Anchor pitch (quarter tones)");
    window->addTextEditor ("scale", "1", "Time scale");
    juce::StringArray transforms {"Original order", "Retrograde"};
    if (hasPitches)
        transforms.addArray (juce::StringArray {"Pitch inversion", "Retrograde and pitch inversion"});
    window->addComboBox ("transform", transforms, "Transformation");
    window->getComboBoxComponent ("transform")->setSelectedId (1, juce::dontSendNotification);
    window->addButton ("Paste", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto revision = document->revision();
    const auto copyRevision = scoreClipboardRevision;
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, revision, copyRevision, voice, slot, hasPitches] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision
                || safe->scoreClipboardRevision != copyRevision)
                return;
            std::optional<int> pitch;
            if (hasPitches)
            {
                std::uint32_t number = 0;
                if (! readUnsignedNumber (dialog->getTextEditorContents ("pitch"), number)
                    || number > (std::uint32_t) std::numeric_limits<int>::max())
                {
                    safe->status.setText ("Enter a non-negative quarter-tone pitch.",
                                          juce::dontSendNotification);
                    return;
                }
                pitch = (int) number;
            }
            const auto scale = guerrero::rational::parse (dialog->getTextEditorContents ("scale").trim().toStdString());
            const auto transform = dialog->getComboBoxComponent ("transform")->getSelectedId();
            safe->pasteScoreAtSlot (voice, slot, pitch, scale, transform == 2 || transform == 4, transform >= 3);
        }), true);
}

bool CompositionLabComponent::pasteScoreAtSlot (guerrero::VoiceId voice, std::uint32_t slot,
                                                std::optional<int> pitch, guerrero::RationalBeatTime scale,
                                                bool retrograde, bool invert)
{
    if (! hasComposition() || copiedScoreEvents.empty())
        return false;
    if (! (guerrero::RationalBeatTime {} < scale))
    {
        status.setText ("Enter a positive time scale, such as 1 or 3/2.", juce::dontSendNotification);
        return false;
    }
    const auto destination = scoreView.positionForSlot (voice, slot);
    if (! destination)
    {
        status.setText ("Choose a destination slot in the score.", juce::dontSendNotification);
        return false;
    }

    if (! pasteScoreAtTime (voice, destination->start, pitch, scale, retrograde, invert, {}, {}))
        return false;
    jumpToSlot (voice, slot);
    status.setText ("Pasted " + juce::String ((int) copiedScoreEvents.size()) + " score events.",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::replaceNoteWithCopy (bool keepTargetColour)
{
    const auto& selection = scoreView.selectedEvents();
    if (! hasComposition() || copiedScoreEvents.empty() || selection.size() != 1
        || selection.front().secondLayer)
        return false;
    const auto target = selectedScoreEvents();
    if (target.size() != 1 || target.front().isRest() || target.front().isGraceNote())
    {
        status.setText ("Select one sustained primary-layer note.", juce::dontSendNotification);
        return false;
    }
    const auto& note = target.front();
    auto first = copiedScoreEvents.front().startTime;
    auto last = first;
    bool hasNote = false;
    for (const auto& event : copiedScoreEvents)
    {
        first = std::min (first, event.startTime);
        last = std::max (last, event.startTime + event.duration);
        hasNote |= ! event.isRest() && ! event.isGraceNote();
    }
    const auto span = last - first;
    if (! hasNote || ! (guerrero::RationalBeatTime {} < span))
    {
        status.setText ("Copy a passage with a sustained note first.", juce::dontSendNotification);
        return false;
    }
    const auto scale = note.duration / span;
    if (! scale.isValid() || ! (guerrero::RationalBeatTime {} < scale))
    {
        status.setText ("The passage cannot fit this duration.", juce::dontSendNotification);
        return false;
    }
    if (! pasteScoreAtTime (note.voiceId, note.startTime, {}, scale, false, false, note.id,
                            keepTargetColour ? std::optional { note.materialId } : std::nullopt))
        return false;
    status.setText ("Replaced the selected note with the copied passage.", juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::pasteScoreAtTime (guerrero::VoiceId voice, guerrero::RationalBeatTime start,
                                                std::optional<int> pitch, guerrero::RationalBeatTime scale,
                                                bool retrograde, bool invert, std::optional<guerrero::EventId> replaced,
                                                std::optional<guerrero::MaterialId> colour)
{
    std::int64_t pitchOffset = 0;
    if (pitch || invert)
    {
        const auto firstNote = std::find_if (copiedScoreEvents.begin(), copiedScoreEvents.end(),
                                             [] (const auto& event) { return ! event.isRest(); });
        if ((pitch && *pitch < 0) || firstNote == copiedScoreEvents.end())
            return false;
        const auto anchor = firstNote->pitch->value;
        pitchOffset = (std::int64_t) pitch.value_or (anchor) + (invert ? anchor : -anchor);
    }

    auto& events = document->composition().events;
    auto lastId = guerrero::EventId {0};
    for (const auto& event : events)
        lastId = std::max (lastId, event.id);
    for (const auto& event : document->composition().secondLayer)
        lastId = std::max (lastId, event.id);
    constexpr auto maxId = (guerrero::EventId) std::numeric_limits<std::int64_t>::max();
    if (copiedScoreEvents.size() > guerrero::limits::kMaxEventsPerComposition - events.size() + (replaced ? 1 : 0)
        || lastId > maxId || copiedScoreEvents.size() > maxId - lastId)
    {
        status.setText ("The document has no capacity for the copied events.",
                        juce::dontSendNotification);
        return false;
    }

    const auto sourceStart = std::min_element (copiedScoreEvents.begin(), copiedScoreEvents.end(),
        [] (const auto& a, const auto& b) { return a.startTime < b.startTime; })->startTime;
    auto sourceEnd = sourceStart;
    if (retrograde)
        for (const auto& event : copiedScoreEvents)
            sourceEnd = std::max (sourceEnd, event.startTime + event.duration);
    const auto sourceVoice = std::min_element (copiedScoreEvents.begin(), copiedScoreEvents.end(),
        [] (const auto& a, const auto& b) { return a.voiceId < b.voiceId; })->voiceId;
    std::vector<guerrero::MusicalEvent> pasted;
    pasted.reserve (copiedScoreEvents.size());
    const auto transformPitch = [pitchOffset, invert] (guerrero::QuarterTonePitch& value)
    {
        const auto shifted = pitchOffset + (invert ? -(std::int64_t) value.value : value.value);
        if (shifted < 0 || shifted > std::numeric_limits<std::int32_t>::max())
            return false;
        value.value = (std::int32_t) shifted;
        return true;
    };
    for (auto event : copiedScoreEvents)
    {
        const auto mappedVoice = (std::uint64_t) voice + (event.voiceId - sourceVoice);
        const auto offset = retrograde ? sourceEnd - (event.startTime + event.duration)
                                       : event.startTime - sourceStart;
        if (colour)
            event.materialId = *colour;
        event.startTime = start + offset * scale;
        event.duration = event.duration * scale;
        if (mappedVoice > (std::uint64_t) std::numeric_limits<int>::max()
            || ! event.startTime.isValid() || ! event.duration.isValid()
            || ! (event.startTime + event.duration).isValid()
            || (event.pitch && ! transformPitch (*event.pitch))
            || ! std::all_of (event.chord.begin(), event.chord.end(), transformPitch))
        {
            status.setText ("The pasted passage would exceed the score's pitch, voice or time limits.",
                            juce::dontSendNotification);
            return false;
        }
        if (invert && ! event.chord.empty())
        {
            std::reverse (event.chord.begin(), event.chord.end());
            std::swap (*event.pitch, event.chord.front());
            std::rotate (event.chord.begin(), event.chord.begin() + 1, event.chord.end());
        }
        event.id = ++lastId;
        event.voiceId = (guerrero::VoiceId) mappedVoice;
        event.sourceCurveId = guerrero::kInvalidId;
        event.rhythmicProvenance.reset();
        pasted.push_back (std::move (event));
    }

    if (! convertWorkingMeshTimes (pasted))
        return false;
    const bool modified = pitch.has_value() || scale != guerrero::RationalBeatTime (1, 1) || retrograde || invert;
    const juce::String label = replaced ? "Replace note with copy"
                              : modified ? "Paste modified score events" : "Paste score events";
    if (replaced)
    {
        const auto target = std::find_if (events.begin(), events.end(),
                                          [&] (const auto& event) { return event.id == *replaced; });
        if (target == events.end())
            return false;
        events.erase (target);
    }
    events.insert (events.end(), pasted.begin(), pasted.end());
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
    {
        return a.startTime < b.startTime;
    });
    if (! recordDocumentChange (label))
        return false;
    refreshAfterEdit();
    return true;
}

bool CompositionLabComponent::editSelectedDurations (bool extend, bool relative, int slots)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    if (! workingTupletMesh)
        clearTupletMeshPreview();

    using namespace guerrero;
    auto& score = document->composition();
    const auto& displayed = workingTupletMesh && tupletMeshPreview != nullptr ? *tupletMeshPreview : score;
    std::set<EventId> primary, secondary;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondary : primary).insert (ref.id);

    const auto prepare = [&] (const auto& events, const auto& selected, auto& changes)
    {
        if (selected.empty())
            return true;
        std::map<VoiceId, std::vector<RationalBeatTime>> attacks;
        if (extend)
        {
            for (const auto& event : events)
                if (event.pitch && ! event.isGraceNote())
                    attacks[event.voiceId].push_back (event.startTime);
            for (auto& entry : attacks)
                std::sort (entry.second.begin(), entry.second.end());
        }
        for (const auto& event : events)
        {
            if (! event.pitch || event.isGraceNote() || selected.count (event.id) == 0)
                continue;
            RationalBeatTime duration = event.duration;
            const auto slot = relative || ! extend ? scoreView.positionAtBeat (event.voiceId, event.startTime) : std::nullopt;
            if ((relative || ! extend) && ! slot)
                continue;
            if (extend)
            {
                const auto& times = attacks.at (event.voiceId);
                const auto next = std::upper_bound (times.begin(), times.end(), event.startTime);
                if (relative)
                    duration = event.duration + slot->duration * RationalBeatTime (slots);
                if (next != times.end() && duration.isValid())
                {
                    const auto gap = *next - event.startTime;
                    if (! gap.isValid())
                    {
                        status.setText ("The next attack exceeds the score's timing limits.", juce::dontSendNotification);
                        return false;
                    }
                    const auto target = relative ? std::min (duration, gap) : gap;
                    duration = std::max (event.duration, target);
                }
            }
            else if (slot->duration < event.duration)
            {
                duration = relative ? event.duration - slot->duration * RationalBeatTime (slots) : slot->duration;
                if (duration.isValid() && duration < slot->duration)
                    duration = slot->duration;
            }
            if (! duration.isValid() || duration <= RationalBeatTime (0) || ! (event.startTime + duration).isValid())
            {
                status.setText ("The new duration would exceed the score's timing limits.", juce::dontSendNotification);
                return false;
            }
            if (duration != event.duration)
            {
                auto& edit = changes.emplace_back();
                edit.id = event.id;
                edit.voiceId = event.voiceId;
                edit.startTime = event.startTime;
                edit.duration = duration;
            }
        }
        return changes.empty() || convertWorkingMeshTimes (changes);
    };

    std::vector<MusicalEvent> firstEdits, secondEdits;
    if (! prepare (displayed.events, primary, firstEdits) || ! prepare (displayed.secondLayer, secondary, secondEdits))
        return false;
    const auto count = firstEdits.size() + secondEdits.size();
    if (count == 0)
    {
        status.setText ("No selected notes need a duration change.", juce::dontSendNotification);
        return false;
    }
    const juce::String label = slots > 1 ? "Resize note" : extend ? (relative ? "Lengthen by one slot" : "Extend to next note")
                                      : (relative ? "Shorten by one slot" : "Shorten to one slot");
    if (! commitScoreTimingEdits (firstEdits, secondEdits, label))
        return false;
    status.setText ("Changed the duration of " + juce::String ((int) count) + " notes.", juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::scrollSelectedNotes (bool right, bool toLimit)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    if (! workingTupletMesh)
        clearTupletMeshPreview();

    using namespace guerrero;
    const auto& score = document->composition();
    const auto& displayed = workingTupletMesh && tupletMeshPreview != nullptr ? *tupletMeshPreview : score;
    std::set<EventId> primary, secondary;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondary : primary).insert (ref.id);

    const RationalBeatTime zero (0);
    const MusicalEvent* first = nullptr;
    std::optional<RationalBeatTime> limit;
    const auto includeLimit = [&] (RationalBeatTime gap)
    {
        if (! gap.isValid())
            return false;
        const auto available = std::max (zero, gap);
        limit = limit ? std::min (*limit, available) : available;
        return true;
    };
    const auto collect = [&] (const auto& events, const auto& selected, auto& moved)
    {
        if (selected.empty())
            return true;
        std::map<VoiceId, std::vector<RationalBeatTime>> edges;
        for (const auto& event : events)
        {
            if (selected.count (event.id) != 0)
            {
                if (first == nullptr || std::tie (event.startTime, event.voiceId) < std::tie (first->startTime, first->voiceId))
                    first = &event;
                auto& edit = moved.emplace_back();
                edit.id = event.id;
                edit.voiceId = event.voiceId;
                edit.startTime = event.startTime;
                edit.duration = event.duration;
                edit.notationFlags = event.notationFlags;
            }
            else if (event.pitch && ! event.isGraceNote())
            {
                const auto edge = right ? event.startTime : event.startTime + event.duration;
                if (! edge.isValid())
                    return false;
                edges[event.voiceId].push_back (edge);
            }
        }
        for (auto& entry : edges)
            std::sort (entry.second.begin(), entry.second.end());
        for (const auto& edit : moved)
        {
            const auto& times = edges[edit.voiceId];
            const auto end = edit.startTime + edit.duration;
            if (! end.isValid())
                return false;
            if (right)
            {
                const auto next = std::lower_bound (times.begin(), times.end(), edit.startTime);
                if (next != times.end() && ! includeLimit (*next - end))
                    return false;
            }
            else
            {
                const auto previous = std::upper_bound (times.begin(), times.end(), end);
                const auto edge = previous == times.begin() ? zero : std::max (zero, *std::prev (previous));
                if (! includeLimit (edit.startTime - edge))
                    return false;
            }
        }
        return true;
    };

    std::vector<MusicalEvent> firstEdits, secondEdits;
    if (! collect (displayed.events, primary, firstEdits) || ! collect (displayed.secondLayer, secondary, secondEdits))
    {
        status.setText ("The selection exceeds the score's timing limits.", juce::dontSendNotification);
        return false;
    }
    if (first == nullptr)
        return false;
    if (! toLimit)
    {
        const auto slot = scoreView.positionAtBeat (first->voiceId, first->startTime);
        if (! slot || ! includeLimit (slot->duration))
        {
            status.setText ("The first selected event is outside the voice grid.", juce::dontSendNotification);
            return false;
        }
    }
    if (! limit || *limit == zero)
    {
        status.setText (limit ? "The selection is already at its limit." : "There is no later attack to scroll to.",
                        juce::dontSendNotification);
        return false;
    }

    const auto shift = right ? *limit : -*limit;
    const auto move = [&] (auto& edits)
    {
        for (auto& event : edits)
        {
            event.startTime = event.startTime + shift;
            if (! event.startTime.isValid() || event.startTime < zero || ! (event.startTime + event.duration).isValid())
            {
                status.setText ("Scrolling would exceed the score's timing limits.", juce::dontSendNotification);
                return false;
            }
        }
        return edits.empty() || convertWorkingMeshTimes (edits);
    };
    if (! move (firstEdits) || ! move (secondEdits)
        || ! commitScoreTimingEdits (firstEdits, secondEdits, right ? "Scroll selection right" : "Scroll selection left"))
        return false;
    status.setText ("Scrolled " + juce::String ((int) (firstEdits.size() + secondEdits.size())) + " score events.",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::commitScoreTimingEdits (const std::vector<guerrero::MusicalEvent>& firstEdits,
                                                       const std::vector<guerrero::MusicalEvent>& secondEdits,
                                                       const juce::String& label)
{
    using namespace guerrero;
    auto& score = document->composition();
    // Timing edits invalidate the original rhythmic sequence as a whole.
    std::set<EventId> detached;
    const auto apply = [&] (auto& events, const auto& edits)
    {
        std::map<EventId, const MusicalEvent*> byId;
        for (const auto& edit : edits)
            byId.emplace (edit.id, &edit);
        for (auto& event : events)
            if (const auto found = byId.find (event.id); found != byId.end())
            {
                event.startTime = found->second->startTime;
                event.duration = found->second->duration;
                if (event.rhythmicProvenance)
                    detached.insert (event.rhythmicProvenance->sequenceId);
            }
    };
    apply (score.events, firstEdits);
    apply (score.secondLayer, secondEdits);
    if (! detached.empty())
        for (auto* events : {&score.events, &score.secondLayer})
            for (auto& event : *events)
                if (event.rhythmicProvenance && detached.count (event.rhythmicProvenance->sequenceId) != 0)
                    event.rhythmicProvenance.reset();

    if (! recordDocumentChange (label))
        return false;
    refreshAfterEdit();
    return true;
}

void CompositionLabComponent::makeSelectedGraceNotes()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;

    auto& composition = document->composition();
    int changed = 0;
    for (const auto& selection : scoreView.selectedEvents())
    {
        auto& events = selection.secondLayer ? composition.secondLayer : composition.events;
        const auto event = std::find_if (events.begin(), events.end(), [&] (const auto& candidate) {
            return candidate.id == selection.id;
        });
        if (event == events.end() || event->isRest() || event->isGraceNote())
            continue;
        event->sustain = {};
        event->notationFlags |= guerrero::MusicalEvent::kFlagGraceNote;
        event->duration = guerrero::RationalBeatTime (0, 1);
        event->rhythmicProvenance.reset();
        ++changed;
    }

    if (changed == 0)
    {
        status.setText ("Select a pitched event to make a grace note.", juce::dontSendNotification);
        return;
    }
    if (recordDocumentChange ("Make grace notes"))
    {
        refreshAfterEdit();
        status.setText ("Grace notes created: " + juce::String (changed),
                        juce::dontSendNotification);
    }
}

void CompositionLabComponent::showTransposition()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    auto* window = new juce::AlertWindow ("Transpose selection",
        "Enter a signed interval in quarter tones, from −127 to 127.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("interval", {}, "Quarter tones");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents()] (int choice)
        {
            if (choice != 1 || safe == nullptr || dialog == nullptr || safe->document != owner
                || owner->revision() != revision || safe->scoreView.selectedEvents() != selection)
                return;
            auto text = dialog->getTextEditorContents ("interval").trim().toStdString();
            if (text.size() > 1 && text[0] == '+' && text[1] >= '0' && text[1] <= '9')
                text.erase (0, 1);
            int amount = 0;
            const auto* end = text.data() + text.size();
            const auto parsed = std::from_chars (text.data(), end, amount);
            if (parsed.ec != std::errc {} || parsed.ptr != end)
                safe->status.setText ("Enter a whole number of quarter tones.", juce::dontSendNotification);
            else
                safe->transposeSelection (amount);
        }), true);
}

bool CompositionLabComponent::transposeSelection (int quarterTones)
{
    if (! hasComposition() || ! scoreView.hasSelection() || quarterTones == 0)
        return false;
    if (quarterTones < -127 || quarterTones > 127)
    {
        status.setText ("Enter an interval from −127 to 127 quarter tones.", juce::dontSendNotification);
        return false;
    }

    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& event : scoreView.selectedEvents())
        (event.secondLayer ? secondIds : firstIds).insert (event.id);
    std::vector<std::pair<guerrero::MusicalEvent*, guerrero::MusicalEvent>> edits;
    const auto prepare = [&] (auto& events, const auto& ids)
    {
        for (auto& event : events)
            if (event.pitch && ids.count (event.id) != 0)
            {
                auto shifted = event;
                if (! guerrero::transposeEventPitch (shifted, quarterTones))
                    return false;
                edits.emplace_back (&event, std::move (shifted));
            }
        return true;
    };
    auto& score = document->composition();
    if (! prepare (score.events, firstIds) || ! prepare (score.secondLayer, secondIds))
    {
        status.setText ("The transposition would move a selected pitch outside 0–127.", juce::dontSendNotification);
        return false;
    }
    if (edits.empty())
    {
        status.setText ("Select pitched events to transpose.", juce::dontSendNotification);
        return false;
    }
    for (auto& [original, shifted] : edits)
        *original = std::move (shifted);
    if (! recordDocumentChange ("Transpose score selection"))
        return false;
    refreshAfterEdit();
    status.setText ("Transposed " + juce::String (static_cast<int> (edits.size())) + " events.",
                    juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showEnharmony()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;

    juce::PopupMenu menu;
    menu.addItem (1, "Prefer sharps");
    menu.addItem (2, "Prefer flats");
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto* openedDocument = document;
    const auto revision = document->revision();
    const auto selection = scoreView.selectedEvents();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&enharmonyButton),
        [safe, openedDocument, revision, selection] (int choice)
        {
            if (choice == 0 || safe == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision
                || safe->scoreView.selectedEvents() != selection)
                return;
            safe->setSelectedSpelling (choice == 2);
        });
}

bool CompositionLabComponent::setSelectedSpelling (bool preferFlats)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);

    int changed = 0;
    auto& composition = document->composition();
    const auto apply = [&] (auto& events, const auto& ids)
    {
        for (auto& event : events)
        {
            if (event.isRest() || ids.count (event.id) == 0 || event.prefersFlats() == preferFlats)
                continue;
            if (preferFlats)
                event.notationFlags |= guerrero::MusicalEvent::kFlagPreferFlats;
            else
                event.notationFlags &= ~guerrero::MusicalEvent::kFlagPreferFlats;
            ++changed;
        }
    };
    apply (composition.events, firstIds);
    apply (composition.secondLayer, secondIds);

    if (changed == 0)
    {
        status.setText ("No selected pitched events need that spelling.", juce::dontSendNotification);
        return false;
    }
    if (! recordDocumentChange ("Change enharmonic spelling"))
        return false;
    refreshAfterEdit();
    status.setText ("Changed the spelling of " + juce::String (changed) + " pitched events.",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::showCopiedScaleFit()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    // Keep distinct octaves until the scale degrees have been counted.
    std::set<int> pitches;
    for (const auto& event : copiedScoreEvents)
    {
        if (! event.pitch || event.isGraceNote())
            continue;
        pitches.insert (event.pitch->value);
        for (const auto tone : event.chord)
            pitches.insert (tone.value);
        if (pitches.size() > 32)
            break;
    }
    if (pitches.size() < 2 || pitches.size() > 32)
    {
        status.setText ("Copy 2 to 32 distinct pitches from notes or chords. Rests and grace notes are skipped.",
                        juce::dontSendNotification);
        return false;
    }
    juce::StringArray degrees;
    for (const auto pitch : pitches)
        degrees.add (juce::String (pitch));
    showHarmonicFit (true, degrees);
    return true;
}

void CompositionLabComponent::showHarmonicFit (bool fromScale, const juce::StringArray& initialScale)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    juce::String instructions = fromScale
        ? "Enter ascending quarter-tone pitches. Start a shape on each degree and wrap around. An interval of 4 takes degrees 1, 4, 7 and so on."
        : "Enter quarter-tone classes 0 to 23, separated by spaces. Separate shapes with |.";
    instructions << " All transpositions are tried. Sounding sealed notes in both layers stay fixed. "
                    "A material ID limits both guides and changes. Leave blank for all.";
    if (workingTupletMesh)
        instructions << " Matching uses the working tuplet mesh.";
    auto* window = new juce::AlertWindow (fromScale ? "Fit from scale" : "Fit selection to harmony",
        instructions, juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("shapes", fromScale ? initialScale.joinIntoString (" ") : juce::String ("0 8 14 | 0 6 14"),
                           ! initialScale.isEmpty() ? "Copied scale pitches (editable)" : fromScale ? "Scale pitches" : "Chord shapes");
    if (fromScale)
    {
        const int count = initialScale.size();
        // Fall back to adjacent degrees when a stride of three cycles too soon.
        const bool shortCycle = count > 0 && (count < 4 || (count % 3 == 0 && count / 3 < 6));
        window->addTextEditor ("interval", shortCycle ? "2" : "4", "Inclusive interval");
        window->addTextEditor ("tones", juce::String (count ? std::min (count, 6) : 6), "Tones per shape");
    }
    window->addComboBox ("grouping", {"All voices together", "Each score system separately"}, "Harmonic guides");
    auto* grouping = window->getComboBoxComponent ("grouping");
    grouping->setSelectedId (1, juce::dontSendNotification);
    grouping->setEnabled (! document->composition().scoreSystems.empty());
    grouping->setTooltip ("Define voice groups in Systems. Each voice to change must belong to exactly one system. "
                          "A sealed guide may belong to several.");
    window->addTextEditor ("material", "", "Material ID (optional)");
    window->addComboBox ("scope", {"Sounding selection", "New attacks only",
                                    "Sounding + pitch selected rests", "Attacks + pitch selected rests"}, "Match pitches");
    window->getComboBoxComponent ("scope")->setSelectedId (1, juce::dontSendNotification);
    window->getComboBoxComponent ("scope")->setTooltip (
        "Sounding includes earlier fitted pitches until release. Pitch selected rests turns each selected rest "
        "into a note near middle C or the centre of its range. Rests do not influence chord ranking.");
    window->addComboBox ("repeats", {"Avoid repeats on ties", "Avoid repeats on refit"}, "Consecutive chords");
    window->getComboBoxComponent ("repeats")->setSelectedId (1, juce::dontSendNotification);
    window->getComboBoxComponent ("repeats")->setTooltip (
        "On refit, prefer a different playable chord even if more pitches must move. Exact harmonies stay intact.");
    window->addTextEditor ("ranges", "", "Voice ranges (optional)");
    window->getTextEditor ("ranges")->setTooltip (
        "Enter voice, low and high in quarter tones, e.g. 1 60 96 | 4 72 112. Recorded instrument limits still apply.");
    window->addTextEditor ("seed", "", "Unguided seed (optional)");
    window->getTextEditor ("seed")->setTooltip (
        "Use an unsigned whole number to choose among tied chords when no sealed notes sound. Blank uses a fixed order.");
    window->addButton ("Fit", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents(), fromScale, mesh = workingTupletMesh] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || safe->document != owner
                || owner->revision() != revision || safe->scoreView.selectedEvents() != selection
                || mesh != safe->workingTupletMesh)
                return;
            std::optional<std::pair<juce::String, juce::String>> settings;
            if (fromScale)
                settings.emplace (dialog->getTextEditorContents ("interval"), dialog->getTextEditorContents ("tones"));
            const int scope = dialog->getComboBoxComponent ("scope")->getSelectedId();
            safe->editHarmonicGuides (std::nullopt, dialog->getTextEditorContents ("shapes"),
                                      dialog->getTextEditorContents ("material"), settings,
                                      scope == 1 || scope == 3,
                                      dialog->getTextEditorContents ("seed"), dialog->getTextEditorContents ("ranges"),
                                      dialog->getComboBoxComponent ("repeats")->getSelectedId() == 2, scope == 3 || scope == 4,
                                      dialog->getComboBoxComponent ("grouping")->getSelectedId() == 2);
        }), true);
}

// Work on the caller's scratch events so a failure in any group cancels the entire edit.
static std::string fitHarmonyBySystem (std::vector<guerrero::MusicalEvent>& events,
                                       const std::vector<guerrero::ScoreSystem>& systems,
                                       const std::vector<std::vector<int>>& shapes,
                                       const guerrero::HarmonyFitOptions& options)
{
    std::map<guerrero::VoiceId, std::vector<size_t>> membership;
    for (size_t s = 0; s < systems.size(); ++s)
        for (auto voice : systems[s].voices)
            membership[voice].push_back (s);

    std::map<size_t, std::vector<size_t>> groups;
    for (const auto& event : events)
    {
        if (event.isSealed())
            continue;
        const auto& owners = membership[event.voiceId];
        if (owners.size() != 1)
            return "Assign selected voice " + std::to_string (event.voiceId) + " to exactly one score system.";
        groups.try_emplace (owners.front());
    }
    if (groups.empty())
        return "Select unsealed notes or eligible rests to fit.";

    // Preserve event ordering across both layers. Shared guides are read-only.
    for (size_t i = 0; i < events.size(); ++i)
        for (auto s : membership[events[i].voiceId])
            if (auto it = groups.find (s); it != groups.end())
                it->second.push_back (i);

    for (const auto& [s, indices] : groups)
    {
        std::vector<guerrero::MusicalEvent> line;
        line.reserve (indices.size());
        for (auto i : indices)
            line.push_back (events[i]);
        const auto error = guerrero::fitSealedHarmony (line, shapes, options);
        if (! error.empty())
            return systems[s].name + " - " + error;
        for (size_t i = 0; i < line.size(); ++i)
            if (! line[i].isSealed())
                events[indices[i]] = std::move (line[i]);
    }
    return {};
}

bool CompositionLabComponent::editHarmonicGuides (std::optional<bool> seal, const juce::String& text,
    const juce::String& material, std::optional<std::pair<juce::String, juce::String>> scaleSettings,
    bool sounding, const juce::String& seed, const juce::String& ranges, bool avoidRepeatsOnRefit, bool pitchRests,
    bool bySystem)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    const bool restricted = material.trim().isNotEmpty();
    guerrero::MaterialId materialId = 0;
    if (restricted && ! readUnsignedNumber (material, materialId))
    {
        status.setText ("Enter a non-negative material ID or leave it blank.", juce::dontSendNotification);
        return false;
    }
    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);
    std::vector<guerrero::MusicalEvent*> refs;
    std::vector<guerrero::MusicalEvent> work;
    auto& score = document->composition();
    const auto& timing = ! seal && workingTupletMesh && tupletMeshPreview ? *tupletMeshPreview : score;
    const auto collect = [&] (auto& layer, const auto& displayed, const auto& ids)
    {
        // The working mesh remaps boundaries in place on a score copy.
        // Keep the original instrument constraints even when remapping
        // has detached rhythmic provenance in that copy.
        if (layer.size() != displayed.size())
            return false;
        for (size_t i = 0; i < layer.size(); ++i)
        {
            auto& event = layer[i];
            if (event.id != displayed[i].id)
                return false;
            if (event.isGraceNote() || (restricted && event.materialId != materialId))
                continue;
            const bool selected = ids.count (event.id) != 0;
            if (event.isRest() && (seal.has_value() || ! pitchRests || ! selected || event.isSealed()))
                continue;
            if (seal ? (selected && event.isSealed() != *seal) : (selected || event.isSealed()))
            {
                refs.push_back (&event);
                auto& input = work.emplace_back (event);
                input.startTime = displayed[i].startTime;
                input.duration = displayed[i].duration;
            }
        }
        return true;
    };
    if (! collect (score.events, timing.events, firstIds)
        || ! collect (score.secondLayer, timing.secondLayer, secondIds))
    {
        status.setText ("The mesh no longer matches the score. Reopen the working mesh.", juce::dontSendNotification);
        return false;
    }
    if (seal)
    {
        for (auto& event : work)
            if (*seal)
                event.notationFlags |= guerrero::MusicalEvent::kFlagSealed;
            else
                event.notationFlags &= ~guerrero::MusicalEvent::kFlagSealed;
    }
    else
    {
        std::vector<std::vector<int>> shapes;
        for (const auto& group : juce::StringArray::fromTokens (text, "|", {}))
        {
            auto& shape = shapes.emplace_back();
            for (const auto& token : juce::StringArray::fromTokens (group, " ,\t", {}))
            {
                if (token.isEmpty())
                    continue;
                std::uint32_t value = 0;
                if (! readUnsignedNumber (token, value)
                    || value > (scaleSettings ? (std::uint32_t) std::numeric_limits<int>::max() : 23u))
                {
                    status.setText (scaleSettings ? "Enter non-negative quarter-tone pitches."
                                                  : "Enter quarter-tone classes from 0 to 23.", juce::dontSendNotification);
                    return false;
                }
                shape.push_back ((int) value);
            }
        }
        if (scaleSettings)
        {
            std::uint32_t interval = 0, tones = 0;
            if (shapes.size() != 1 || ! readUnsignedNumber (scaleSettings->first, interval)
                || ! readUnsignedNumber (scaleSettings->second, tones))
            {
                status.setText ("Enter one scale and whole numbers for interval and tones.", juce::dontSendNotification);
                return false;
            }
            const auto scale = std::move (shapes.front());
            const auto problem = guerrero::harmonicScaleShapes (scale, interval, tones, shapes);
            if (! problem.empty())
            {
                status.setText (juce::String (problem), juce::dontSendNotification);
                return false;
            }
        }
        guerrero::HarmonyFitOptions options;
        options.includeSustains = sounding;
        options.avoidRepeatsOnRefit = avoidRepeatsOnRefit;
        options.pitchRests = pitchRests;
        if (ranges.trim().isNotEmpty())
        {
            std::set<guerrero::VoiceId> eligible;
            for (const auto& note : work)
                if (! note.isSealed())
                    eligible.insert (note.voiceId);
            for (const auto& row : juce::StringArray::fromTokens (ranges, "|", {}))
            {
                auto fields = juce::StringArray::fromTokens (row, " ,\t", {});
                fields.removeEmptyStrings();
                std::uint32_t voice = 0, low = 0, high = 0;
                if (fields.size() != 3 || ! readUnsignedNumber (fields[0], voice)
                    || ! readUnsignedNumber (fields[1], low) || ! readUnsignedNumber (fields[2], high)
                    || low > high || high > (std::uint32_t) std::numeric_limits<int>::max()
                    || ! eligible.count (voice) || ! options.voiceRanges.emplace (voice, std::make_pair ((int) low, (int) high)).second)
                {
                    status.setText ("Enter each selected unsealed voice once with low and high pitches, e.g. 1 60 96 | 4 72 112.",
                                    juce::dontSendNotification);
                    return false;
                }
            }
        }
        if (seed.trim().isNotEmpty())
        {
            std::uint32_t value = 0;
            if (! readUnsignedNumber (seed, value))
            {
                status.setText ("Enter an unguided seed from 0 to 4294967295 or leave it blank.", juce::dontSendNotification);
                return false;
            }
            options.unguidedSeed = value;
        }
        const auto error = bySystem ? fitHarmonyBySystem (work, score.scoreSystems, shapes, options)
                                    : guerrero::fitSealedHarmony (work, shapes, options);
        if (! error.empty())
        {
            status.setText (juce::String (error), juce::dontSendNotification);
            return false;
        }
    }
    int changed = 0;
    for (size_t i = 0; i < work.size(); ++i)
        if (refs[i]->notationFlags != work[i].notationFlags || refs[i]->pitch != work[i].pitch
            || refs[i]->chord != work[i].chord)
        {
            // The fitted times belong to the display. Only pitches and
            // seal flags are part of this score edit.
            refs[i]->notationFlags = work[i].notationFlags;
            refs[i]->pitch = work[i].pitch;
            refs[i]->chord = std::move (work[i].chord);
            ++changed;
        }
    if (! changed)
    {
        status.setText ("No sustained notes needed changing.", juce::dontSendNotification);
        return false;
    }
    const juce::String label = scaleSettings ? "Fit from scale" : ! seal ? "Fit selection to harmony"
                                                                      : *seal ? "Seal notes" : "Unseal notes";
    if (! recordDocumentChange (label))
        return false;
    if (seal.value_or (false))
        scoreView.setShowSealed (true);
    refreshAfterEdit();
    status.setText (label + " (" + juce::String (changed) + " events).", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showCategoryEditor (bool isFlavour)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    auto* window = new juce::AlertWindow (isFlavour ? "Set flavour" : "Set material",
        isFlavour ? "Enter a flavour ID from 1 to 255 or enter 0 to clear it."
                  : "Enter a material ID from 0 to 255 for the selected score events.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("category", {}, isFlavour ? "Flavour ID" : "Material ID");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents(), isFlavour] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->document == owner
                && owner->revision() == revision && safe->scoreView.selectedEvents() == selection)
                safe->setSelectedCategory (dialog->getTextEditorContents ("category"), isFlavour);
        }), true);
}

bool CompositionLabComponent::setSelectedCategory (const juce::String& text, bool isFlavour)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    std::uint32_t category = 0;
    const juce::String name (isFlavour ? "flavour" : "material");
    const auto value = text.trim().toStdString();
    const auto* end = value.data() + value.size();
    const auto parsed = std::from_chars (value.data(), end, category);
    if (parsed.ec != std::errc {} || parsed.ptr != end || category > 255)
    {
        status.setText ("Enter a " + name + " ID from 0 to 255.", juce::dontSendNotification);
        return false;
    }
    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);

    size_t changed = 0;
    auto& composition = document->composition();
    const auto apply = [&] (auto& events, const auto& ids)
    {
        for (auto& event : events)
            if ((isFlavour ? event.flavour : event.materialId) != category && ids.count (event.id) != 0)
            {
                if (isFlavour)
                    event.flavour = static_cast<std::uint8_t> (category);
                else
                    event.materialId = category;
                ++changed;
            }
    };
    apply (composition.events, firstIds);
    apply (composition.secondLayer, secondIds);
    if (changed == 0)
    {
        status.setText ("The selection already uses that " + name + ".", juce::dontSendNotification);
        return true;
    }
    if (! recordDocumentChange ("Set selected " + name))
        return false;
    if (! isFlavour && ! scoreView.scoreMaterialFilter().empty())
        scoreView.clearSelection();
    refreshAfterEdit();
    status.setText ("Set " + name + " " + juce::String (category) + " on "
                        + juce::String ((int) changed) + " events.", juce::dontSendNotification);
    return true;
}

namespace
{
constexpr std::array<double, 9> dynamicPalette {0.05, 0.15, 0.25, 0.36, 0.50, 0.65, 0.77, 0.87, 0.96};

bool assignDynamic (guerrero::MusicalEvent& event, std::optional<double> level, guerrero::WrittenDynamic written)
{
    if ((! level || event.dynamics == *level) && event.hasDynamicMark() && event.writtenDynamic() == written)
        return false;
    if (level)
        event.dynamics = *level;
    event.setWrittenDynamic (written);
    event.notationFlags &= ~guerrero::MusicalEvent::kFlagHideDynamicMark;
    return true;
}

struct ExpressionStep
{
    std::optional<double> level;
    std::optional<guerrero::WrittenDynamic> dynamic;
    std::uint8_t articulations = 0;

    bool parse (const juce::String& step)
    {
        if (step == ".")
            return true;
        if (step.isEmpty() || step.endsWithChar ('+'))
            return false;
        for (const auto& part : juce::StringArray::fromTokens (step, "+", ""))
        {
            const auto token = part.trim().toLowerCase();
            if (token.isEmpty())
                return false;
            const auto* mark = std::find_if (std::begin (guerrero::kWrittenArticulations),
                std::end (guerrero::kWrittenArticulations), [&] (const auto& item)
                { return token == item.xml || token.equalsIgnoreCase (item.label); });
            if (mark != std::end (guerrero::kWrittenArticulations))
            {
                const auto bit = static_cast<std::uint8_t> (mark->mark);
                if (articulations & bit)
                    return false;
                articulations |= bit;
                continue;
            }
            if (dynamic)
                return false;
            if (token == "n")
            {
                level = 0.0;
                dynamic = guerrero::WrittenDynamic::Automatic;
                continue;
            }
            // Keep the written sign independent of the velocity. The frames
            // establish specific pairs, not the boundaries of dynamic bands.
            if (token.startsWith ("mf@") || token.startsWith ("ff@") || token.startsWith ("fff@"))
            {
                std::uint32_t velocity = 0;
                if (! readUnsignedNumber (token.fromFirstOccurrenceOf ("@", false, false), velocity)
                    || velocity > 127)
                    return false;
                level = velocity / 127.0;
                dynamic = token.startsWith ("mf@") ? guerrero::WrittenDynamic::Mf
                        : token.startsWith ("ff@") ? guerrero::WrittenDynamic::Ff : guerrero::WrittenDynamic::Fff;
                continue;
            }
            for (double value : dynamicPalette)
                if (token == guerrero::dynamicMarkName (value))
                {
                    level = value;
                    dynamic = guerrero::WrittenDynamic::Automatic;
                }
            for (size_t i = 1; i < static_cast<size_t> (guerrero::WrittenDynamic::Ff); ++i)
                if (token == guerrero::kWrittenDynamicNames[i])
                {
                    dynamic = static_cast<guerrero::WrittenDynamic> (i);
                    if (*dynamic == guerrero::WrittenDynamic::Ffff)
                        level = 1.0;
                }
            if (! dynamic)
                return false;
        }
        return dynamic || articulations;
    }
};
}

void CompositionLabComponent::showDynamicsPattern (std::optional<guerrero::MaterialId> material)
{
    juce::String patternTitle = "Apply pattern";
    if (material)
        patternTitle << " (material " << juce::String (*material) << ")";
    auto* window = new juce::AlertWindow (patternTitle,
        "Separate attacks with commas. Use + to combine signs and . to skip an attack. "
        "The pattern repeats in each voice and layer.\n"
        "Try mf+accent, ., p, sfz. Use n for a silent attack. Use mf@73, ff@93 or fff@116 for an explicit level (0-127).\n"
        "Use accent, staccato, staccatissimo, marcato, tenuto, trill, tremolo or fermata.\n"
        "Use beats such as 1/4 or 2. Zero removes a limit. Every 2 marks the first, third and fifth matching attacks.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("pattern", lastDynamicsPattern, "Dynamics and articulations");
    window->addTextEditor ("shortest", "0", "Minimum duration (beats)");
    window->addTextEditor ("longest", "0", "Maximum duration (beats)");
    window->addTextEditor ("every", "0", "Every N attacks (0 for all)");
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents(), material] (int result)
        {
            if (result == 1 && safe && dialog && safe->document == owner
                && owner->revision() == revision && safe->scoreView.selectedEvents() == selection)
                safe->applyDynamicsPattern (dialog->getTextEditorContents ("pattern"), material,
                                            dialog->getTextEditorContents ("shortest"),
                                            dialog->getTextEditorContents ("longest"),
                                            dialog->getTextEditorContents ("every"));
        }), true);
}

std::vector<CompositionLabComponent::PatternLine> CompositionLabComponent::selectedPatternLines (
    std::optional<guerrero::MaterialId> material, guerrero::RationalBeatTime shortest,
    guerrero::RationalBeatTime longest)
{
    using Event = guerrero::MusicalEvent;
    std::set<Event*> pending;
    for (auto* note : selectedPitchedEvents (material))
        if (! note->isGraceNote() && note->hasSoundingLevel())
            pending.insert (note);
    if (pending.empty())
    {
        status.setText ("Select sounding notes first.", juce::dontSendNotification);
        return {};
    }
    auto& saved = document->composition();
    const auto& displayed = workingTupletMesh && tupletMeshPreview ? *tupletMeshPreview : saved;
    std::vector<PatternLine> lines;
    const auto plan = [&] (auto& events, const auto& visible)
    {
        std::map<guerrero::EventId, Event*> selected;
        for (auto& note : events)
            if (pending.count (&note))
                selected.emplace (note.id, &note);
        std::map<guerrero::VoiceId, std::map<guerrero::RationalBeatTime, std::vector<Event*>>> attacks;
        for (const auto& point : visible)
            if (const auto it = selected.find (point.id); it != selected.end())
            {
                if (shortest <= point.duration && (longest.numerator == 0 || point.duration <= longest))
                    attacks[point.voiceId][point.startTime].push_back (it->second);
                pending.erase (it->second);
                selected.erase (it);
            }
        for (auto& voice : attacks)
        {
            auto& line = lines.emplace_back();
            for (auto& onset : voice.second)
                line.push_back (std::move (onset.second));
        }
    };
    plan (saved.events, displayed.events);
    plan (saved.secondLayer, displayed.secondLayer);
    if (! pending.empty())
    {
        status.setText ("Could not resolve the displayed attack times.", juce::dontSendNotification);
        return {};
    }
    if (lines.empty())
        status.setText ("No selected notes match the duration range.", juce::dontSendNotification);
    return lines;
}

bool CompositionLabComponent::buildDynamicsPattern (std::optional<guerrero::MaterialId> material)
{
    const auto lines = selectedPatternLines (material);
    if (lines.empty())
        return false;
    if (lines.size() != 1)
    {
        status.setText ("Build a pattern from one voice on one layer.", juce::dontSendNotification);
        return false;
    }
    const auto signs = [] (const guerrero::MusicalEvent& note)
    {
        juce::StringArray names;
        if (note.hasDynamicMark())
        {
            juce::String sign (guerrero::dynamicMarkName (note.dynamics, note.writtenDynamic()));
            if (note.writtenDynamic() == guerrero::WrittenDynamic::Mf
                || note.writtenDynamic() == guerrero::WrittenDynamic::Ff || note.writtenDynamic() == guerrero::WrittenDynamic::Fff)
                sign << "@" << (int) std::lround (note.dynamics * 127.0);
            names.add (sign);
        }
        for (const auto& item : guerrero::kWrittenArticulations)
            if (note.hasWrittenArticulation (item.mark))
                names.add (item.mark == guerrero::WrittenArticulation::Tremolo
                    ? juce::String ("tremolo") : juce::String (item.label).toLowerCase());
        return names.isEmpty() ? juce::String (".") : names.joinIntoString ("+");
    };
    juce::StringArray pattern;
    for (const auto& attack : lines.front())
    {
        const auto token = signs (*attack.front());
        for (size_t i = 1; i < attack.size(); ++i)
            if (signs (*attack[i]) != token)
            {
                status.setText ("Conflicting signs at attack " + juce::String (pattern.size() + 1)
                    + ". Select one note at this beat.", juce::dontSendNotification);
                return false;
            }
        pattern.add (token);
    }
    lastDynamicsPattern = pattern.joinIntoString (", ");
    status.setText ("Captured " + juce::String (pattern.size()) + " steps. Select notes and choose Apply pattern.",
                    juce::dontSendNotification);
    return true;
}

namespace
{
struct AttackLimits
{
    guerrero::RationalBeatTime minimum, maximum;
    size_t stride = 1;

    juce::String parse (const juce::String& shortest, const juce::String& longest, const juce::String& every)
    {
        const auto durationLimit = [] (const juce::String& input)
        {
            const auto value = input.trim();
            return value.isEmpty() ? guerrero::RationalBeatTime {} : guerrero::rational::parse (value.toStdString());
        };
        minimum = durationLimit (shortest);
        maximum = durationLimit (longest);
        if (! minimum.isValid() || ! maximum.isValid() || minimum.numerator < 0 || maximum.numerator < 0
            || (maximum.numerator != 0 && maximum < minimum))
            return "Use nonnegative beat limits in ascending order, such as 1/4 and 1.";
        std::uint32_t interval = 0;
        if (every.trim().isNotEmpty() && ! readUnsignedNumber (every, interval))
            return "Enter a whole number of attacks or zero for all attacks.";
        stride = std::max (std::uint32_t {1}, interval);
        return {};
    }
};
}

bool CompositionLabComponent::applyDynamicsPattern (const juce::String& text, std::optional<guerrero::MaterialId> material,
                                                   const juce::String& shortest, const juce::String& longest,
                                                   const juce::String& every)
{
    const auto fail = [this] (const juce::String& message)
    {
        status.setText (message, juce::dontSendNotification);
        return false;
    };
    const auto tokens = juce::StringArray::fromTokens (text.trim(), ",", "");
    if (tokens.isEmpty() || text.trim().endsWithChar (','))
        return fail ("Enter a pattern such as mf+accent, ., p.");
    std::vector<ExpressionStep> steps;
    for (const auto& token : tokens)
        if (! steps.emplace_back().parse (token.trim()))
            return fail ("Invalid pattern step " + juce::String ((int) steps.size()) + ". Use one dynamic, articulations or .");

    AttackLimits limits;
    if (const auto error = limits.parse (shortest, longest, every); error.isNotEmpty())
        return fail (error);
    const auto stride = limits.stride;
    const auto lines = selectedPatternLines (material, limits.minimum, limits.maximum);
    if (lines.empty())
        return false;
    int changed = 0;
    for (const auto& line : lines)
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (i % stride != 0)
                continue;
            const auto& step = steps[(i / stride) % steps.size()];
            for (auto* note : line[i])
            {
                const auto before = note->writtenArticulations;
                note->writtenArticulations |= step.articulations;
                const bool marked = step.dynamic && assignDynamic (*note, step.level, *step.dynamic);
                if (marked || before != note->writtenArticulations)
                    ++changed;
            }
        }
    lastDynamicsPattern = text.trim();
    if (changed)
    {
        if (! recordDocumentChange ("Apply dynamics and articulations pattern"))
            return false;
        refreshAfterEdit();
    }
    status.setText ("Pattern changed " + juce::String (changed) + " events.", juce::dontSendNotification);
    return true;
}

namespace expressionMenu
{
    constexpr auto levels = dynamicPalette;
    constexpr int writtenOffset = (int) levels.size();
    constexpr int removeRepeats = writtenOffset + (int) guerrero::WrittenDynamic::Ff;
    constexpr int balance = removeRepeats + 1;
    constexpr int contour = balance + 1;
    constexpr int sustain = contour + 1;
    constexpr int pattern = sustain + 1;
    constexpr int buildPattern = pattern + 1;
    constexpr int mouseMode = buildPattern + 1;
    constexpr int openPalette = mouseMode + 1;
    constexpr int firstArticulation = openPalette + 1;
    constexpr int firstTechnique = firstArticulation + (int) std::size (guerrero::kWrittenArticulations);
    constexpr int firstReference = firstTechnique + (int) std::size (guerrero::kWrittenTechniques);
    constexpr std::array<const char*, 5> referencePairs {"mf@73", "ff@93", "ff@105", "ff@109", "fff@116"};
    constexpr int firstMaterial = firstReference + (int) referencePairs.size();
}

namespace
{
class ExpressionPalette final : public juce::DocumentWindow
{
public:
    using Material = std::optional<guerrero::MaterialId>;
    ExpressionPalette (const guerrero::Composition& score, std::function<void()> stop,
                       std::function<void (int, Material, bool, const std::array<juce::String, 3>&)> choose)
        : DocumentWindow ("Dynamics & Articulations", juce::Colour (0xff20232d), closeButton, false),
          stopEditing (std::move (stop))
    {
        using namespace expressionMenu;
        setAlwaysOnTop (true);
        setResizable (false, false);
        setResizeLimits (1, 1, 592, 476);
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 90, 28, 90);
        setContentNonOwned (&viewport, false);
        viewport.setViewedComponent (&panel, false);
        panel.setSize (576, 432);
        panel.addAndMakeVisible (mouse);
        mouse.setBounds (10, 6, 112, 28);
        mouse.onClick = [this]
        {
            stopEditing();
            for (auto& field : limits)
                field.setEnabled (! mouse.getToggleState());
        };
        constexpr std::array names {"Min beats", "Max beats", "Every N"};
        for (size_t i = 0; i < limits.size(); ++i)
        {
            auto& field = limits[i];
            auto& caption = captions[i];
            panel.addAndMakeVisible (caption);
            panel.addAndMakeVisible (field);
            caption.setText (names[i], juce::dontSendNotification);
            caption.setBounds (8 + 188 * (int) i, 396, 82, 28);
            field.setBounds (90 + 188 * (int) i, 396, 98, 28);
            field.setTitle (names[i]);
            field.setText ("0", false);
            field.setSelectAllWhenFocused (true);
            field.setTooltip (i == 2 ? "Count eligible attacks per voice and layer. 2 selects the first, third and fifth."
                                      : "Inclusive duration in beats, such as 1/4. Zero removes the limit.");
        }
        panel.addAndMakeVisible (materials);
        materials.setBounds (128, 6, 160, 28);
        materials.setTitle ("Palette material");
        materials.addItem ("All materials", 1);
        std::set<guerrero::MaterialId> ids;
        for (const auto* layer : {&score.events, &score.secondLayer})
            for (const auto& event : *layer)
                if (event.pitch)
                    ids.insert (event.materialId);
        for (auto id : ids)
        {
            materialIds.push_back (id);
            materials.addItem ("Material " + juce::String (id), (int) materialIds.size() + 1);
        }
        materials.setSelectedId (1, juce::dontSendNotification);
        materials.onChange = [this] { stopEditing(); };
        panel.addAndMakeVisible (hint);
        hint.setBounds (296, 6, 276, 28);
        hint.setText ("Choose a mark for the selection", juce::dontSendNotification);
        const auto add = [this, choose] (int item, const juce::String& name, int index, int columns, int top)
        {
            auto& button = *marks.add (new juce::TextButton (name));
            panel.addAndMakeVisible (button);
            const auto width = (panel.getWidth() - 12) / columns;
            button.setBounds (8 + index % columns * width, top + index / columns * 32, width - 4, 28);
            button.setTooltip (name);
            button.onClick = [this, item, name, choose]
            {
                const auto choice = materials.getSelectedId() - 2;
                const auto material = choice < 0 ? Material {} : Material {materialIds[(size_t) choice]};
                if (mouse.getToggleState())
                    hint.setText ("Click notes for " + name, juce::dontSendNotification);
                choose (item, material, mouse.getToggleState(),
                        {limits[0].getText(), limits[1].getText(), limits[2].getText()});
            };
        };
        for (int i = 0; i < writtenOffset; ++i)
            add (i + 1, guerrero::dynamicMarkName (levels[(size_t) i]), i, 10, 44);
        for (int i = 1; i < (int) guerrero::WrittenDynamic::Ff; ++i)
            add (writtenOffset + i, guerrero::kWrittenDynamicNames[(size_t) i], writtenOffset + i - 1, 10, 44);
        for (int i = firstArticulation; i < firstTechnique; ++i)
            add (i, guerrero::kWrittenArticulations[i - firstArticulation].label, i - firstArticulation, 4, 118);
        for (int i = firstTechnique; i < firstReference; ++i)
            add (i, i == firstTechnique ? "Clear technique" : guerrero::kWrittenTechniques[i - firstTechnique],
                 i - firstTechnique, 6, 192);
    }

    ~ExpressionPalette() override { clearContentComponent(); }

    void resetHint()
    {
        hint.setText (mouse.getToggleState() ? "Choose a mark, then click notes" : "Choose a mark for the selection",
                      juce::dontSendNotification);
    }

    void closeButtonPressed() override
    {
        stopEditing();
        setVisible (false);
    }

private:
    std::function<void()> stopEditing;
    juce::Component panel;
    juce::Viewport viewport;
    std::array<juce::Label, 3> captions;
    std::array<juce::TextEditor, 3> limits;
    juce::ToggleButton mouse {"By mouse"};
    juce::ComboBox materials;
    juce::Label hint;
    std::vector<guerrero::MaterialId> materialIds;
    juce::OwnedArray<juce::TextButton> marks;
};
}

void CompositionLabComponent::showExpressionPalette()
{
    if (! hasComposition())
        return;
    if (! expressionPalette || ! expressionPalette->isVisible())
    {
        stopMouseExpression();
        expressionPalette = std::make_unique<ExpressionPalette> (document->composition(),
            [this] { stopMouseExpression(); },
            [this] (int item, auto material, bool byMouse, const auto& fields)
            {
                if (! hasComposition())
                    return;
                if (! byMouse && ! scoreView.hasSelection())
                {
                    status.setText ("Select notes or turn on By mouse.", juce::dontSendNotification);
                    return;
                }
                chooseExpressionMark (item, material, byMouse, fields);
            });
        addAndMakeVisible (*expressionPalette);
        expressionPalette->setTopLeftPosition (std::max (0, getWidth() - 606), std::max (0, getHeight() - 492));
        fitExpressionPalette();
    }
    expressionPalette->toFront (true);
}

void CompositionLabComponent::fitExpressionPalette()
{
    if (expressionPalette)
    {
        const auto bounds = expressionPalette->getBounds().withSize (std::min (592, getWidth()), std::min (476, getHeight()));
        expressionPalette->setBounds (bounds.constrainedWithin (getLocalBounds()));
    }
}

void CompositionLabComponent::armExpressionForTest (const juce::String& label, std::optional<guerrero::MaterialId> material)
{
    using namespace expressionMenu;
    for (int i = 0; i < writtenOffset; ++i)
        if (label == guerrero::dynamicMarkName (levels[(size_t) i]))
            return chooseExpressionMark (i + 1, material, true);
    for (int i = 1; i < (int) guerrero::WrittenDynamic::Ff; ++i)
        if (label == guerrero::kWrittenDynamicNames[(size_t) i])
            return chooseExpressionMark (writtenOffset + i, material, true);
    for (int i = firstReference; i < firstMaterial; ++i)
        if (label == referencePairs[(size_t) (i - firstReference)])
            return chooseExpressionMark (i, material, true);
    for (int i = firstArticulation; i < firstTechnique; ++i)
        if (label == guerrero::kWrittenArticulations[i - firstArticulation].label)
            return chooseExpressionMark (i, material, true);
    for (int i = firstTechnique; i < firstReference; ++i)
        if (label == guerrero::kWrittenTechniques[i - firstTechnique])
            return chooseExpressionMark (i, material, true);
}

bool CompositionLabComponent::stopMouseExpression()
{
    if (expressionPalette)
        static_cast<ExpressionPalette*> (expressionPalette.get())->resetHint();
    if (! scoreView.onNoteTap)
        return false;
    scoreView.onNoteTap = nullptr;
    editDynamicsButton.setButtonText ("Set dynamics...");
    editDynamicsButton.setTooltip (expressionTooltip);
    editDynamicsButton.setEnabled (scoreView.hasSelection());
    status.setText ("Mouse editing stopped.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::chooseExpressionMark (int item, std::optional<guerrero::MaterialId> material,
                                                     bool byMouse, const std::array<juce::String, 3>& fields)
{
    using namespace expressionMenu;
    MarkTargets filtered;
    if (! byMouse)
    {
        AttackLimits limits;
        if (const auto error = limits.parse (fields[0], fields[1], fields[2]); error.isNotEmpty())
        {
            status.setText (error, juce::dontSendNotification);
            return;
        }
        if (limits.minimum.numerator || limits.maximum.numerator || limits.stride > 1)
        {
            const auto lines = selectedPatternLines (material, limits.minimum, limits.maximum);
            for (const auto& line : lines)
                for (size_t i = 0; i < line.size(); ++i)
                    if (i % limits.stride == 0)
                        filtered.insert (filtered.end(), line[i].begin(), line[i].end());
            if (filtered.empty())
                return;
        }
    }
    juce::String label;
    std::function<void()> apply;
    if (item >= firstReference && item < firstMaterial)
    {
        label = referencePairs[(size_t) (item - firstReference)];
        ExpressionStep pair;
        if (! pair.parse (label) || ! pair.dynamic || ! pair.level)
            return;
        apply = [this, pair, material] { editSelectedDynamics (pair.level, *pair.dynamic, material); };
    }
    else if (item >= firstTechnique && item < firstReference)
    {
        const auto technique = static_cast<std::uint8_t> (item - firstTechnique);
        if (! filtered.empty())
        {
            setTechniqueOn (filtered, technique);
            return;
        }
        label = technique == 0 ? "Clear technique" : guerrero::kWrittenTechniques[technique];
        apply = [this, technique, material] { setSelectedTechnique (technique, material); };
    }
    else if (item >= firstArticulation && item < firstTechnique)
    {
        const auto option = guerrero::kWrittenArticulations[item - firstArticulation];
        if (! filtered.empty())
        {
            toggleArticulationOn (filtered, option.mark);
            return;
        }
        label = option.label;
        apply = [this, option, material] { toggleSelectedArticulation (option.mark, material); };
    }
    else if (item > 0 && item < removeRepeats)
    {
        const auto mark = item <= writtenOffset ? guerrero::WrittenDynamic::Automatic
                                               : static_cast<guerrero::WrittenDynamic> (item - writtenOffset);
        std::optional<double> level;
        if (item <= writtenOffset)
            level = levels[(size_t) item - 1];
        else if (mark == guerrero::WrittenDynamic::Ffff)
            level = 1.0;
        if (! filtered.empty())
        {
            int changed = 0;
            for (auto* note : filtered)
                if (assignDynamic (*note, level, mark))
                    ++changed;
            if (changed)
            {
                if (! recordDocumentChange ("Set filtered dynamics"))
                    return;
                refreshAfterEdit();
            }
            status.setText ("Set dynamics on " + juce::String (changed) + " events.", juce::dontSendNotification);
            return;
        }
        label = guerrero::dynamicMarkName (level.value_or (0.0), mark);
        apply = [this, level, mark, material] { editSelectedDynamics (level, mark, material); };
    }
    else
        return;

    if (! byMouse)
        return apply();

    scoreView.onNoteTap = std::move (apply);
    editDynamicsButton.setButtonText ("Stop " + label);
    if (material)
        label << " (material " << juce::String (*material) << ")";
    editDynamicsButton.setTooltip ("Click notes to apply " + label + ". Click here or press Escape to stop.");
    status.setText (editDynamicsButton.getTooltip(), juce::dontSendNotification);
    scoreView.grabKeyboardFocus();
}

void CompositionLabComponent::showDynamicsEditor (std::optional<guerrero::MaterialId> material, bool byMouse)
{
    using namespace expressionMenu;
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    juce::PopupMenu menu;
    auto selected = selectedScoreEvents();
    std::vector<guerrero::MaterialId> materials;
    if (! byMouse && ! material)
        menu.addItem (openPalette, "Open palette...");
    if (byMouse)
        menu.addSectionHeader ("Choose a mark, then click notes");
    else
        menu.addItem (mouseMode, "By mouse...");
    if (material)
    {
        menu.addSectionHeader ("Material " + juce::String (*material));
        selected.erase (std::remove_if (selected.begin(), selected.end(),
                                         [material] (const auto& event) { return event.materialId != *material; }),
                        selected.end());
    }
    else if (! byMouse)
    {
        std::set<guerrero::MaterialId> ids;
        for (const auto& event : selected)
            if (event.pitch)
                ids.insert (event.materialId);
        materials.assign (ids.begin(), ids.end());
        juce::PopupMenu byMaterial;
        int id = firstMaterial;
        for (const auto value : materials)
            byMaterial.addItem (id++, "Material " + juce::String (value));
        menu.addSubMenu ("By material", byMaterial, ! materials.empty());
        menu.addSeparator();
    }
    for (size_t i = 0; i < levels.size(); ++i)
        menu.addItem ((int) i + 1, guerrero::dynamicMarkName (levels[i]));
    menu.addItem (writtenOffset + 1, "ffff");
    juce::PopupMenu reference;
    for (size_t i = 0; i < referencePairs.size(); ++i)
        reference.addItem (firstReference + (int) i, referencePairs[i]);
    menu.addSubMenu ("Campos dynamic levels", reference);
    juce::PopupMenu accents;
    for (size_t i = 2; i < static_cast<size_t> (guerrero::WrittenDynamic::Ff); ++i)
        accents.addItem (writtenOffset + (int) i, guerrero::kWrittenDynamicNames[i]);
    menu.addSubMenu ("Sforzando markings", accents);
    juce::PopupMenu articulationMenu;
    const bool hasPitchedSelection = std::any_of (selected.begin(), selected.end(),
                                                [] (const auto& event) { return ! event.isRest(); });
    int itemId = firstArticulation;
    for (const auto& option : guerrero::kWrittenArticulations)
    {
        const auto allMarked = std::all_of (selected.begin(), selected.end(), [&] (const auto& event)
        {
            return event.isRest() || event.hasWrittenArticulation (option.mark);
        });
        articulationMenu.addItem (itemId++, option.label, hasPitchedSelection, hasPitchedSelection && allMarked);
    }
    menu.addSubMenu ("Articulations", articulationMenu);
    juce::PopupMenu techniques, strings, mutes, sticks, accordion, piano;
    for (size_t i = 0; i < std::size (guerrero::kWrittenTechniques); ++i)
    {
        const auto allMarked = std::all_of (selected.begin(), selected.end(), [i] (const auto& event)
        {
            return event.isRest() || event.writtenTechnique == i;
        });
        // Preserve the stored technique IDs regardless of menu grouping.
        auto& group = i == 0 ? techniques : i <= 11 ? strings : i <= 23 ? mutes : i <= 28 ? sticks
                    : i <= 30 ? accordion : i <= 32 ? piano : techniques;
        group.addItem (firstTechnique + (int) i, i == 0 ? "Clear technique" : guerrero::kWrittenTechniques[i],
                       hasPitchedSelection, hasPitchedSelection && allMarked);
        if (i == 0)
            techniques.addSeparator();
    }
    techniques.addSeparator();
    techniques.addSubMenu ("Strings", strings);
    techniques.addSubMenu ("Mutes", mutes);
    techniques.addSubMenu ("Sticks", sticks);
    techniques.addSubMenu ("Accordion", accordion);
    techniques.addSubMenu ("Piano", piano);
    menu.addSubMenu ("Techniques", techniques);
    if (! byMouse)
    {
        menu.addSeparator();
        menu.addItem (buildPattern, "Build pattern from selection", hasPitchedSelection);
        menu.addItem (pattern, "Apply pattern...", hasPitchedSelection);
        menu.addItem (sustain, "Sustained dynamics...", std::any_of (selected.begin(), selected.end(),
            [] (const auto& event) { return event.pitch && ! event.isGraceNote(); }));
        menu.addItem (balance, "Balance dynamics...", hasPitchedSelection);
        menu.addItem (contour, "Follow pitch contour...", hasPitchedSelection);
        menu.addItem (removeRepeats, "Hide repeated dynamics");
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&editDynamicsButton),
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents(),
         byMouse, material, materials = std::move (materials)] (int item)
        {
            if (item == 0 || safe == nullptr || safe->document != owner || owner->revision() != revision
                || safe->scoreView.selectedEvents() != selection)
                return;
            if (item == openPalette)
                safe->showExpressionPalette();
            else if (item >= firstMaterial)
                safe->showDynamicsEditor (materials[(size_t) (item - firstMaterial)]);
            else if (item == mouseMode)
                safe->showDynamicsEditor (material, true);
            else if (item == buildPattern)
                safe->buildDynamicsPattern (material);
            else if (item == pattern)
                safe->showDynamicsPattern (material);
            else if (item == sustain)
                safe->showSustain (material);
            else if (item == balance || item == contour)
                safe->showDynamicsShape (item == contour, material);
            else if (item == removeRepeats)
                safe->editSelectedDynamics (std::nullopt, guerrero::WrittenDynamic::Automatic, material);
            else
                safe->chooseExpressionMark (item, material, byMouse);
        });
}

void CompositionLabComponent::showSustain (std::optional<guerrero::MaterialId> material)
{
    const auto notes = selectedPitchedEvents (material);
    const auto first = std::find_if (notes.begin(), notes.end(), [] (auto* note) { return ! note->isGraceNote(); });
    if (first == notes.end())
        return;
    const auto shape = (*first)->sustain;
    juce::StringArray levels;
    for (size_t i = 0; i < shape.changes(); ++i)
        levels.add (juce::String ((int) shape.level (i)));
    auto* window = new juce::AlertWindow ("Sustained dynamics",
        "Keep each attack. Enter one to three later levels (0 to 127, 0 is silent) for two to four spans. "
        "Only the first weights needed are used. The fields start from the first selected pitched note.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("levels", levels.joinIntoString (", "), "Levels after attack");
    window->addComboBox ("weights", {"Forward   5 : 10 : 8 : 3", "Retrograde   3 : 8 : 10 : 5"}, "Duration weights");
    window->getComboBoxComponent ("weights")->setSelectedId (shape.retrograde ? 2 : 1, juce::dontSendNotification);
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Clear changes", 2);
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), material,
         owner = document, revision = document->revision(), selected = scoreView.selectedEvents()] (int choice)
        {
            if (choice == 0 || ! safe || ! dialog || safe->document != owner
                || owner->revision() != revision || safe->scoreView.selectedEvents() != selected)
                return;
            const auto text = dialog->getTextEditorContents ("levels").trim();
            if (choice == 1 && text.isEmpty())
            {
                safe->status.setText ("Enter later levels or choose Clear changes.", juce::dontSendNotification);
                return;
            }
            safe->setSustain (choice == 2 ? juce::String() : text,
                              dialog->getComboBoxComponent ("weights")->getSelectedId() == 2, material);
        }), true);
}

bool CompositionLabComponent::setSustain (const juce::String& text, bool reverse,
                                          std::optional<guerrero::MaterialId> material)
{
    guerrero::SustainDynamics shape;
    if (text.isNotEmpty())
    {
        const auto tokens = juce::StringArray::fromTokens (text, ",", {});
        size_t index = 0;
        for (const auto& token : tokens)
        {
            std::uint32_t level = 0;
            if (index >= shape.levels.size() || ! readFilterId (token.trim().toStdString(), 0, level) || level > 127)
            {
                status.setText ("Use one to three comma-separated levels from 0 to 127.", juce::dontSendNotification);
                return false;
            }
            shape.setLevel (index++, static_cast<uint8_t> (level));
        }
        shape.retrograde = reverse;
    }
    int changed = 0;
    for (auto* note : selectedPitchedEvents (material))
    {
        if (note->isGraceNote() || note->sustain.code() == shape.code())
            continue;
        note->sustain = shape;
        ++changed;
    }
    if (! changed)
    {
        status.setText ("No sustained notes needed changing.", juce::dontSendNotification);
        return true;
    }
    if (! recordDocumentChange ("Edit sustained dynamics"))
        return false;
    refreshAfterEdit();
    status.setText ("Updated sustained dynamics on " + juce::String (changed) + " events.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showDynamicsShape (bool contour, std::optional<guerrero::MaterialId> material)
{
    const auto selected = selectedPitchedEvents (material);
    double sum = 0.0;
    int count = 0;
    for (auto* note : selected)
        if (! note->isGraceNote() && note->dynamics > 0.0)
        {
            sum += note->dynamics;
            ++count;
        }
    if (! count)
    {
        status.setText ("Select sounding notes first.", juce::dontSendNotification);
        return;
    }
    juce::String shapeTitle = contour ? "Follow pitch contour" : "Balance dynamics";
    if (material)
        shapeTitle << " (material " << juce::String (*material) << ")";
    auto* window = new juce::AlertWindow (shapeTitle,
        contour ? "Set levels from 1 to 127 for the lowest and highest pitches. Chords follow their top note."
                : "Enter a level (1 to 127) or a sign such as p, mf or ff@93. Named targets replace steady signs. Use 100% to keep the spread or 0% for a flat level.",
        juce::MessageBoxIconType::NoIcon, this);
    const auto mean = std::clamp (juce::roundToInt (127.0 * sum / count), 1, 127);
    window->addTextEditor ("a", juce::String (contour ? 32 : mean), contour ? "Low pitch level" : "Target level");
    window->addTextEditor ("b", contour ? "96" : "100", contour ? "High pitch level" : "Spread (%) 0-400");
    const bool hasSections = ! contour && ! document->composition().sections.empty();
    if (hasSections)
    {
        const auto countText = juce::String ((int) document->composition().sections.size());
        window->addTextEditor ("sections", "", "Override target by section (" + countText + " levels in time order, - skips)");
        window->getTextEditor ("sections")->setTooltip (
            "Optional. Enter one target per section, e.g. p 65 - mf. Notes outside those sections stay unchanged.");
    }
    if (! contour && ! material)
    {
        window->addComboBox ("groups", {"All materials together", "Each material separately"}, "Balance");
        window->getComboBoxComponent ("groups")->setSelectedId (1, juce::dontSendNotification);
    }
    if (contour)
    {
        window->addComboBox ("path", {"By pitch", "Smooth between turns"}, "Level changes");
        auto* path = window->getComboBoxComponent ("path");
        path->setSelectedId (1, juce::dontSendNotification);
        path->setTooltip ("Smooth each voice and layer separately by beat time between pitch peaks and valleys.");
    }
    window->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<CompositionLabComponent> (this),
         dialog = juce::Component::SafePointer<juce::AlertWindow> (window), owner = document,
         revision = document->revision(), selection = scoreView.selectedEvents(), contour, material, hasSections] (int result)
        {
            if (result == 1 && safe != nullptr && dialog != nullptr && safe->document == owner
                && owner->revision() == revision && safe->scoreView.selectedEvents() == selection)
                safe->shapeDynamics (contour, dialog->getTextEditorContents ("a"),
                                     dialog->getTextEditorContents ("b"), material,
                                     contour && dialog->getComboBoxComponent ("path")->getSelectedId() == 2,
                                     ! contour && ! material && dialog->getComboBoxComponent ("groups")->getSelectedId() == 2,
                                     hasSections ? dialog->getTextEditorContents ("sections") : juce::String {});
        }), true);
}

namespace
{
// Work from the upper pitch at each onset. Keep a flat peak or valley
// level across its full span, even with irregularly spaced attacks.
using ContourLevels = std::map<const guerrero::MusicalEvent*, double>;
bool smoothContourLayer (const std::vector<guerrero::MusicalEvent>& saved,
                         const std::vector<guerrero::MusicalEvent>& displayed,
                         ContourLevels& levels, double lowLevel, double highLevel)
{
    struct Attack
    {
        double beat = 0;
        int pitch = 0;
        std::vector<const guerrero::MusicalEvent*> notes;
    };
    std::map<guerrero::EventId, const guerrero::MusicalEvent*> selected;
    for (const auto& note : saved)
        if (levels.count (&note))
            selected.emplace (note.id, &note);
    std::map<guerrero::VoiceId, std::map<guerrero::RationalBeatTime, Attack>> voices;
    for (const auto& event : displayed)
        if (const auto found = selected.find (event.id); found != selected.end())
        {
            const auto* note = found->second;
            auto& attack = voices[note->voiceId][event.startTime];
            attack.beat = event.startTime.toDouble();
            attack.pitch = std::max (attack.pitch, note->chord.empty() ? note->pitch->value : note->chord.back().value);
            attack.notes.push_back (note);
            selected.erase (found);
        }
    if (! selected.empty())
        return false;
    for (const auto& voice : voices)
    {
        std::vector<const Attack*> line;
        for (const auto& entry : voice.second)
            line.push_back (&entry.second);
        const auto bounds = std::minmax_element (line.begin(), line.end(),
            [] (const Attack* left, const Attack* right) { return left->pitch < right->pitch; });
        const auto low = (*bounds.first)->pitch;
        const auto high = (*bounds.second)->pitch;
        const auto levelAt = [&] (size_t i)
        {
            const auto fraction = high == low ? 0.5 : (double) (line[i]->pitch - low) / (high - low);
            return lowLevel + (highLevel - lowLevel) * fraction;
        };
        size_t left = 0;
        const auto ramp = [&] (size_t right)
        {
            const double span = line[right]->beat - line[left]->beat;
            if (right != left && span <= 0.0)
                return false;
            for (size_t i = left; i <= right; ++i)
            {
                const auto t = right == left ? 0.0 : (line[i]->beat - line[left]->beat) / span;
                const double level = levelAt (left) + (levelAt (right) - levelAt (left)) * t;
                for (auto* note : line[i]->notes)
                    levels.at (note) = level;
            }
            left = right;
            return true;
        };
        for (size_t i = 0; i < line.size();)
        {
            auto end = i;
            while (end + 1 < line.size() && line[end + 1]->pitch == line[i]->pitch)
                ++end;
            const bool turn = i == 0 || end + 1 == line.size()
                || (line[i - 1]->pitch < line[i]->pitch) == (line[end + 1]->pitch < line[i]->pitch);
            if (turn && (! ramp (i) || (end != i && ! ramp (end))))
                return false;
            i = end + 1;
        }
    }
    return true;
}

struct BalanceTarget
{
    std::uint32_t level = 0;
    std::optional<guerrero::WrittenDynamic> sign;

    bool parse (const juce::String& text, bool allowSign = true)
    {
        if (readUnsignedNumber (text, level))
            return level >= 1 && level <= 127;
        ExpressionStep step;
        if (! allowSign || ! step.parse (text.trim()) || ! step.level || ! step.dynamic
            || step.articulations || guerrero::isDynamicAccent (*step.dynamic))
            return false;
        level = static_cast<std::uint32_t> (std::lround (*step.level * 127.0));
        sign = step.dynamic;
        return level >= 1 && level <= 127;
    }
};
}

bool CompositionLabComponent::shapeDynamics (bool contour, const juce::String& a, const juce::String& b,
                                              std::optional<guerrero::MaterialId> material, bool smooth,
                                              bool separate, const juce::String& sectionLevels)
{
    BalanceTarget defaultTarget;
    std::uint32_t second = 0;
    if (! defaultTarget.parse (a, ! contour)
        || ! readUnsignedNumber (b, second) || (contour ? second == 0 || second > 127 : second > 400))
    {
        status.setText (contour ? "Use whole levels from 1 to 127."
                                : "Use a steady sign or level from 1 to 127 and a spread from 0 to 400 percent.",
                        juce::dontSendNotification);
        return false;
    }
    const auto first = defaultTarget.level;
    auto notes = selectedPitchedEvents (material);
    notes.erase (std::remove_if (notes.begin(), notes.end(), [] (auto* note)
        { return note->isGraceNote() || note->dynamics <= 0.0; }), notes.end());
    if (notes.empty())
        return false;
    ContourLevels ramps;
    if (contour && smooth)
    {
        for (auto* note : notes)
            ramps.emplace (note, 0.0);
        const auto& saved = document->composition();
        const auto& displayed = workingTupletMesh && tupletMeshPreview != nullptr ? *tupletMeshPreview : saved;
        if (! smoothContourLayer (saved.events, displayed.events, ramps, first, second)
            || ! smoothContourLayer (saved.secondLayer, displayed.secondLayer, ramps, first, second))
        {
            status.setText ("Could not resolve the displayed attack times.", juce::dontSendNotification);
            return false;
        }
    }
    const auto input = [contour] (const auto& note) -> double
    {
        if (contour)
            return note.chord.empty() ? note.pitch->value : note.chord.back().value;
        return note.dynamics * 127.0;
    };
    struct Group
    {
        std::vector<guerrero::MusicalEvent*> notes;
        BalanceTarget target;
    };
    std::map<std::pair<size_t, guerrero::MaterialId>, Group> groups;
    const auto add = [&] (auto* note, size_t index, BalanceTarget target)
    {
        auto& group = groups[{index, ! contour && separate ? note->materialId : 0}];
        group.target = target;
        group.notes.push_back (note);
    };
    if (contour || sectionLevels.trim().isEmpty())
    {
        for (auto* note : notes)
            add (note, 0, defaultTarget);
    }
    else
    {
        const auto& score = document->composition();
        std::vector<const guerrero::FormalSection*> sections;
        for (const auto& section : score.sections)
            sections.push_back (&section);
        std::sort (sections.begin(), sections.end(), [] (auto* left, auto* right)
            { return left->startTime < right->startTime; });
        auto tokens = juce::StringArray::fromTokens (sectionLevels, " ,\t", {});
        tokens.removeEmptyStrings();
        std::vector<BalanceTarget> targets (sections.size());
        if (sections.empty() || (size_t) tokens.size() != sections.size())
        {
            status.setText ("Enter one level per section in time order. Use - to skip a section.", juce::dontSendNotification);
            return false;
        }
        for (size_t i = 0; i < sections.size(); ++i)
        {
            const auto& token = tokens[(int) i];
            if (token != "-" && ! targets[i].parse (token))
            {
                status.setText ("Use steady signs, levels from 1 to 127 or - to skip.", juce::dontSendNotification);
                return false;
            }
            const auto end = sections[i]->startTime + sections[i]->duration;
            if (! end.isValid() || (i + 1 < sections.size() && sections[i + 1]->startTime < end))
            {
                status.setText ("Section levels require non-overlapping sections with valid ends.", juce::dontSendNotification);
                return false;
            }
        }
        const auto& displayed = workingTupletMesh && tupletMeshPreview ? *tupletMeshPreview : score;
        std::set<const guerrero::MusicalEvent*> pending (notes.begin(), notes.end());
        const auto assign = [&] (auto& saved, const auto& visible)
        {
            std::map<guerrero::EventId, guerrero::RationalBeatTime> times;
            for (const auto& point : visible)
                times.emplace (point.id, point.startTime);
            for (auto& note : saved)
            {
                if (! pending.count (&note))
                    continue;
                const auto it = times.find (note.id);
                if (it == times.end())
                    continue;
                pending.erase (&note);
                const auto time = it->second;
                const auto next = std::upper_bound (sections.begin(), sections.end(), time,
                    [] (const auto& beat, auto* section) { return beat < section->startTime; });
                if (next == sections.begin())
                    continue;
                const auto i = (size_t) (next - sections.begin() - 1);
                if (targets[i].level && time < sections[i]->startTime + sections[i]->duration)
                    add (&note, i, targets[i]);
            }
        };
        assign (document->composition().events, displayed.events);
        assign (document->composition().secondLayer, displayed.secondLayer);
        if (! pending.empty() || groups.empty())
        {
            status.setText ("Could not match selected attacks to the requested sections.", juce::dontSendNotification);
            return false;
        }
    }
    int changed = 0;
    double minimumSpread = second / 100.0;
    for (const auto& entry : groups)
    {
        const auto& group = entry.second;
        double low = input (*group.notes.front()), high = low, sum = 0.0;
        for (auto* note : group.notes)
        {
            const auto value = input (*note);
            sum += value;
            low = std::min (low, value);
            high = std::max (high, value);
        }
        const double mean = sum / (double) group.notes.size();
        double spread = second / 100.0;
        if (! contour && high > low)
        {
            // Reduce both sides by the same factor to keep the requested centre.
            if (mean > low)
                spread = std::min (spread, (group.target.level - 1.0) / (mean - low));
            if (high > mean)
                spread = std::min (spread, (127.0 - group.target.level) / (high - mean));
        }
        for (auto* note : group.notes)
        {
            const auto value = input (*note);
            const auto fraction = high == low ? 0.5 : (value - low) / (high - low);
            const auto level = ! ramps.empty() ? ramps.at (note)
                             : contour ? first + ((double) second - first) * fraction
                                       : group.target.level + (value - mean) * spread;
            const auto velocity = static_cast<unsigned> (std::clamp (std::lround (level), 1L, 127L));
            const double output = velocity / 127.0;
            auto written = note->writtenDynamic();
            // An explicit pair describes only its own level. Do not infer a
            // band of neighbouring velocities from a single observed pair.
            if (group.target.sign && ! guerrero::isDynamicAccent (written))
                written = velocity == group.target.level ? *group.target.sign : guerrero::WrittenDynamic::Automatic;
            else if (written == guerrero::WrittenDynamic::Ffff && output < 1.0)
                written = guerrero::WrittenDynamic::Automatic;
            if (output == note->dynamics && written == note->writtenDynamic())
                continue;
            note->dynamics = output;
            note->setWrittenDynamic (written);
            ++changed;
        }
        minimumSpread = std::min (minimumSpread, spread);
    }
    if (! changed)
    {
        status.setText ("No selected levels needed changing.", juce::dontSendNotification);
        return true;
    }
    if (! recordDocumentChange (contour ? "Follow pitch contour" : "Balance dynamics"))
        return false;
    refreshAfterEdit();
    juce::String message = "Changed " + juce::String (changed) + " levels.";
    if (! contour && minimumSpread < second / 100.0)
        message << " Minimum spread reduced to " << juce::String (minimumSpread * 100.0, 1) << "% to fit.";
    status.setText (message, juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::editSelectedDynamics (std::optional<double> level, guerrero::WrittenDynamic written,
                                                     std::optional<guerrero::MaterialId> material)
{
    if (! hasComposition() || ! scoreView.hasSelection()
        || (level && ! (0.0 <= *level && *level <= 1.0)))
        return false;
    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);
    const auto targeted = [material] (const auto& event, const auto& ids)
    {
        return ids.count (event.id) != 0 && (! material || event.materialId == *material);
    };

    size_t changed = 0;
    const auto setLevel = [&] (auto& events, const auto& ids)
    {
        for (auto& event : events)
            if (event.pitch && ! event.isGraceNote() && targeted (event, ids)
                && assignDynamic (event, level, written))
                ++changed;
    };
    const auto hideRepeats = [&] (auto& events, const auto& ids)
    {
        if (ids.empty())
            return;
        std::vector<guerrero::MusicalEvent*> marked;
        for (auto& event : events)
            if (event.pitch && ! event.isGraceNote() && event.hasDynamicMark()
                && ! guerrero::isDynamicAccent (event.writtenDynamic()))
                marked.push_back (&event);
        std::sort (marked.begin(), marked.end(), [] (const auto* a, const auto* b)
        {
            return std::tie (a->voiceId, a->startTime, a->id) < std::tie (b->voiceId, b->startTime, b->id);
        });
        std::string_view previous;
        guerrero::VoiceId voice = 0;
        for (auto first = marked.begin(); first != marked.end();)
        {
            if (voice != (*first)->voiceId)
            {
                voice = (*first)->voiceId;
                previous = {};
            }
            const auto time = (*first)->startTime;
            auto end = first + 1;
            while (end != marked.end() && (*end)->voiceId == voice && (*end)->startTime == time)
                ++end;
            const std::string_view mark = guerrero::dynamicMarkName ((*first)->dynamics, (*first)->writtenDynamic());
            const bool uniform = std::all_of (first, end, [mark] (const auto* event)
            {
                return guerrero::dynamicMarkName (event->dynamics, event->writtenDynamic()) == mark;
            });
            if (uniform)
            {
                bool alreadyWritten = mark == previous || std::any_of (first, end, [&] (const auto* event)
                {
                    return ! targeted (*event, ids);
                });
                for (auto it = first; it != end; ++it)
                    if (targeted (**it, ids))
                    {
                        if (alreadyWritten)
                        {
                            (*it)->notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
                            ++changed;
                        }
                        alreadyWritten = true;
                    }
            }
            previous = uniform ? mark : std::string_view {};
            first = end;
        }
    };
    auto& composition = document->composition();
    const bool setMark = level || written != guerrero::WrittenDynamic::Automatic;
    if (setMark)
    {
        setLevel (composition.events, firstIds);
        setLevel (composition.secondLayer, secondIds);
    }
    else
    {
        hideRepeats (composition.events, firstIds);
        hideRepeats (composition.secondLayer, secondIds);
    }
    if (changed == 0)
    {
        status.setText ("No selected dynamics needed changing.", juce::dontSendNotification);
        return true;
    }
    if (! recordDocumentChange (setMark ? "Set selected dynamics" : "Hide repeated dynamics"))
        return false;
    refreshAfterEdit();
    status.setText ((setMark ? "Set dynamics on " : "Hid repeated dynamics on ")
                        + juce::String ((int) changed) + " events.", juce::dontSendNotification);
    return true;
}

std::vector<guerrero::MusicalEvent*> CompositionLabComponent::selectedPitchedEvents (
    std::optional<guerrero::MaterialId> material)
{
    const auto references = scoreView.selectedEvents();
    if (! hasComposition() || references.empty())
        return {};
    std::set<std::pair<bool, guerrero::EventId>> ids;
    for (const auto& ref : references)
        ids.emplace (ref.secondLayer, ref.id);

    auto& composition = document->composition();
    std::vector<guerrero::MusicalEvent*> selected;
    const auto collect = [&] (auto& events, bool secondLayer)
    {
        for (auto& event : events)
            if (event.pitch && ids.count ({secondLayer, event.id}) != 0
                && (! material || event.materialId == *material))
                selected.push_back (&event);
    };
    collect (composition.events, false);
    collect (composition.secondLayer, true);
    return selected;
}

bool CompositionLabComponent::setSelectedTechnique (std::uint8_t technique,
                                                   std::optional<guerrero::MaterialId> material)
{
    return setTechniqueOn (selectedPitchedEvents (material), technique);
}

bool CompositionLabComponent::setTechniqueOn (const MarkTargets& selected, std::uint8_t technique)
{
    if (technique >= std::size (guerrero::kWrittenTechniques))
        return false;
    if (std::all_of (selected.begin(), selected.end(),
                     [technique] (const auto* event) { return event->writtenTechnique == technique; }))
        return false;
    for (auto* event : selected)
        event->writtenTechnique = technique;
    if (! recordDocumentChange (technique == 0 ? "Clear written technique" : "Set written technique"))
        return false;
    refreshAfterEdit();
    status.setText (technique == 0 ? juce::String ("Cleared technique.")
                                   : "Set technique to " + juce::String (guerrero::kWrittenTechniques[technique]) + ".",
                    juce::dontSendNotification);
    return true;
}

bool CompositionLabComponent::toggleSelectedArticulation (guerrero::WrittenArticulation mark,
                                                         std::optional<guerrero::MaterialId> material)
{
    return toggleArticulationOn (selectedPitchedEvents (material), mark);
}

bool CompositionLabComponent::toggleArticulationOn (const MarkTargets& selected, guerrero::WrittenArticulation mark)
{
    if (selected.empty())
        return false;
    const bool clear = std::all_of (selected.begin(), selected.end(),
                                    [mark] (const auto* event) { return event->hasWrittenArticulation (mark); });
    const auto flag = static_cast<std::uint8_t> (mark);
    for (auto* event : selected)
        if (clear)
            event->writtenArticulations &= static_cast<std::uint8_t> (~flag);
        else
            event->writtenArticulations |= flag;
    if (! recordDocumentChange (clear ? "Remove written articulation" : "Set written articulation"))
        return false;
    refreshAfterEdit();
    status.setText (clear ? "Removed articulation." : "Set articulation.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::showEraser()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;

    juce::PopupMenu menu;
    menu.addItem ((int) EraseMode::Dynamics, "Erase dynamics");
    menu.addItem ((int) EraseMode::Articulations, "Erase articulations");
    menu.addItem ((int) EraseMode::Techniques, "Erase written techniques");
    menu.addItem ((int) EraseMode::GraceNotes, "Erase grace notes");
    menu.addSeparator();
    menu.addItem ((int) EraseMode::ArticulationPhrases, "Erase articulation phrases in selected measures");
    menu.addItem ((int) EraseMode::ArchitecturalPhrases, "Erase architectural phrases in selected measures");
    menu.addItem ((int) EraseMode::Expression, "Erase dynamics, articulations, techniques and phrase spans");
    menu.addItem ((int) EraseMode::WholePhrases, "Erase whole phrases touching selected measures");
    menu.addSeparator();
    menu.addItem ((int) EraseMode::Events, "Erase all selected events");
    menu.addItem ((int) EraseMode::FilteredEvents, "Erase events by materials and voices...");
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto* openedDocument = document;
    const auto revision = document->revision();
    const auto selection = scoreView.selectedEvents();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&eraserButton),
        [safe, openedDocument, revision, selection] (int choice)
        {
            if (choice == 0 || safe == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision
                || safe->scoreView.selectedEvents() != selection)
                return;
            const auto mode = static_cast<EraseMode> (choice);
            if (mode == EraseMode::FilteredEvents)
                safe->showEraserFilter();
            else
                safe->eraseSelected (mode);
        });
}

void CompositionLabComponent::showEraserFilter()
{
    auto* window = new juce::AlertWindow (
        "Erase events by materials and voices",
        "Enter numeric IDs separated by commas or spaces. Leave either list blank to ignore that filter.",
        juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("materials", {}, "Material IDs");
    window->addTextEditor ("voices", {}, "Voice IDs");
    window->addButton ("Erase matching events", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    auto safe = juce::Component::SafePointer<CompositionLabComponent> (this);
    auto dialog = juce::Component::SafePointer<juce::AlertWindow> (window);
    auto* openedDocument = document;
    const auto revision = document->revision();
    const auto selection = scoreView.selectedEvents();
    window->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe, dialog, openedDocument, revision, selection] (int result)
        {
            if (result != 1 || safe == nullptr || dialog == nullptr || ! safe->hasComposition()
                || safe->document != openedDocument || safe->document->revision() != revision
                || safe->scoreView.selectedEvents() != selection)
                return;
            safe->eraseSelected (EraseMode::FilteredEvents,
                                 dialog->getTextEditorContents ("voices"),
                                 dialog->getTextEditorContents ("materials"));
        }), true);
}

bool CompositionLabComponent::eraseSelected (EraseMode mode, const juce::String& voicesText,
                                              const juce::String& materialsText)
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return false;
    if (mode == EraseMode::Events)
    {
        const auto revision = document->revision();
        deleteSelectedEvents();
        return document->revision() != revision;
    }

    std::set<guerrero::VoiceId> voices;
    std::set<guerrero::MaterialId> materials;
    const auto parseIds = [] (const juce::String& text, auto& ids)
    {
        const auto tokens = juce::StringArray::fromTokens (text, ", \t\r\n", {});
        for (const auto& token : tokens)
        {
            if (token.isEmpty())
                continue;
            typename std::decay_t<decltype (ids)>::value_type id = 0;
            const auto number = token.toStdString();
            const auto* end = number.data() + number.size();
            const auto result = std::from_chars (number.data(), end, id);
            if (result.ec != std::errc{} || result.ptr != end)
                return false;
            ids.insert (id);
        }
        return true;
    };
    if (mode == EraseMode::FilteredEvents
        && (! parseIds (voicesText, voices) || ! parseIds (materialsText, materials)
            || voices.count (0) != 0 || (voices.empty() && materials.empty())))
    {
        status.setText ("Enter at least one valid voice or material ID.",
                        juce::dontSendNotification);
        return false;
    }

    std::set<guerrero::EventId> firstIds, secondIds;
    for (const auto& ref : scoreView.selectedEvents())
        (ref.secondLayer ? secondIds : firstIds).insert (ref.id);

    const bool clearDynamics = mode == EraseMode::Dynamics || mode == EraseMode::Expression;
    const bool clearArticulations = mode == EraseMode::Articulations || mode == EraseMode::Expression;
    const bool clearBothPhrases = mode == EraseMode::WholePhrases || mode == EraseMode::Expression;
    const bool clearArticulationPhrases = clearBothPhrases || mode == EraseMode::ArticulationPhrases;
    const bool clearArchitecturalPhrases = clearBothPhrases || mode == EraseMode::ArchitecturalPhrases;
    const bool clearPhrases = clearArticulationPhrases || clearArchitecturalPhrases;
    auto composition = document->composition();
    bool changed = false;
    std::set<guerrero::RationalBeatTime> onsets;

    auto applyToLayer = [&] (auto& events, const auto& ids, bool secondLayer)
    {
        const bool removeEvents = mode == EraseMode::GraceNotes || mode == EraseMode::FilteredEvents;
        if (removeEvents)
        {
            events.erase (std::remove_if (events.begin(), events.end(), [&] (const auto& event)
            {
                if (ids.count (event.id) == 0)
                    return false;
                const bool remove = mode == EraseMode::GraceNotes ? event.isGraceNote()
                    : (voices.empty() || voices.count (event.voiceId) != 0)
                      && (materials.empty() || materials.count (event.materialId) != 0);
                if (remove)
                {
                    changed = true;
                    if (secondLayer)
                        forgetPouredEvent (composition, event.id);
                }
                return remove;
            }), events.end());
            return;
        }

        for (auto& event : events)
        {
            if (ids.count (event.id) == 0)
                continue;

            if (clearPhrases)
                onsets.insert (event.startTime);
            if (clearDynamics && event.hasDynamicMark() && ! event.isRest() && ! event.isGraceNote())
            {
                event.notationFlags |= guerrero::MusicalEvent::kFlagHideDynamicMark;
                changed = true;
            }
            if ((mode == EraseMode::Techniques || mode == EraseMode::Expression) && event.writtenTechnique != 0)
            {
                event.writtenTechnique = 0;
                changed = true;
            }
            if (clearArticulations && (event.articulation != 0 || event.writtenArticulations != 0))
            {
                event.articulation = 0;
                event.writtenArticulations = 0;
                changed = true;
            }

        }
    };
    applyToLayer (composition.events, firstIds, false);
    applyToLayer (composition.secondLayer, secondIds, true);

    if (clearPhrases && ! onsets.empty() && ! composition.phrases.empty())
    {
        std::set<std::uint32_t> touched;
        std::uint32_t measure = 0;
        guerrero::RationalBeatTime end (0, 1);
        for (const auto& onset : onsets)
        {
            while (end <= onset && measure < guerrero::limits::kMaxRhythmMeasures)
            {
                const auto meter = composition.meterForMeasure (measure++);
                end = end + guerrero::RationalBeatTime (4 * meter.numerator, meter.denominator);
            }
            if (measure > 0 && onset < end)
                touched.insert (measure - 1);
        }

        std::set<std::uint32_t> usedIds;
        for (const auto& phrase : composition.phrases)
            usedIds.insert (phrase.id);
        std::uint32_t nextId = 1;
        std::vector<guerrero::Phrase> kept;
        for (const auto& phrase : composition.phrases)
        {
            auto cut = touched.lower_bound (phrase.startMeasure);
            const bool eraseKind = phrase.kind == guerrero::PhraseKind::Architectural
                ? clearArchitecturalPhrases : clearArticulationPhrases;
            if (! eraseKind || cut == touched.end() || *cut >= phrase.endMeasure)
            {
                kept.push_back (phrase);
                continue;
            }
            changed = true;
            if (mode == EraseMode::WholePhrases)
                continue;

            bool keptOriginalId = false;
            const auto keep = [&] (std::uint32_t start, std::uint32_t finish)
            {
                if (start >= finish)
                    return;
                auto fragment = phrase;
                if (keptOriginalId)
                {
                    while (usedIds.count (nextId) != 0)
                        ++nextId;
                    fragment.id = nextId++;
                }
                keptOriginalId = true;
                fragment.startMeasure = start;
                fragment.endMeasure = finish;
                kept.push_back (std::move (fragment));
            };
            auto start = phrase.startMeasure;
            for (; cut != touched.end() && *cut < phrase.endMeasure; ++cut)
            {
                keep (start, *cut);
                start = *cut + 1;
            }
            keep (start, phrase.endMeasure);
            if (kept.size() > guerrero::limits::kMaxPhrasesPerComposition)
            {
                status.setText ("Erasing would split the phrases beyond the document limit.",
                                juce::dontSendNotification);
                return false;
            }
        }
        composition.phrases = std::move (kept);
    }

    if (! changed)
    {
        status.setText ("No matching attributes or events in the selection.",
                        juce::dontSendNotification);
        return false;
    }
    document->composition() = std::move (composition);
    if (! recordDocumentChange ("Erase score selection"))
        return false;
    refreshAfterEdit();
    status.setText ("Erased from the score selection.", juce::dontSendNotification);
    return true;
}

void CompositionLabComponent::deleteSelectedEvents()
{
    if (! hasComposition() || ! scoreView.hasSelection())
        return;
    const auto selected = scoreView.selectedEvents();
    auto& composition = document->composition();
    const auto saved = composition;
    int deleted = 0;
    int deletedSecond = 0;
    for (const auto& ref : selected)
    {
        auto& list = ref.secondLayer ? composition.secondLayer
                                     : composition.events;
        const auto it = std::find_if (
            list.begin(), list.end(),
            [&ref] (const guerrero::MusicalEvent& event)
            { return event.id == ref.id; });
        if (it == list.end())
            continue;
        list.erase (it);
        if (ref.secondLayer)
        {
            forgetPouredEvent (composition, ref.id);
            ++deletedSecond;
        }
        ++deleted;
    }
    if (deleted == 0)
    {
        scoreView.clearSelection();
        return;
    }
    const juce::String label = deleted == 1 ? "Delete event" : "Delete events";
    if (! recordDocumentChange (label))
    {
        composition = saved;
        return;
    }
    scoreView.clearSelection();
    refreshAfterEdit();

    juce::String message;
    if (deleted == 1)
        message = deletedSecond ? "Deleted a second-layer event"
                                : "Deleted an event";
    else
        message = "Deleted " + juce::String (deleted) + " events"
                  + (deletedSecond > 0
                         ? " (" + juce::String (deletedSecond)
                               + " in the 2nd layer)"
                         : juce::String());
    status.setText (message, juce::dontSendNotification);
}

void CompositionLabComponent::deleteSelectedEvent (bool secondLayer,
                                                   guerrero::EventId id)
{
    if (! hasComposition() || id == 0)
        return;
    auto& composition = document->composition();
    const auto saved = composition;
    auto& list = secondLayer ? composition.secondLayer : composition.events;
    const auto it = std::find_if (list.begin(), list.end(),
                                  [id] (const guerrero::MusicalEvent& event)
                                  { return event.id == id; });
    if (it == list.end())
    {
        scoreView.clearSelection();
        return;
    }
    list.erase (it);
    if (secondLayer)
        forgetPouredEvent (composition, id);
    if (! recordDocumentChange ("Delete event"))
    {
        composition = saved;
        return;
    }
    scoreView.clearSelection();
    refreshAfterEdit();
    status.setText (juce::String (secondLayer ? "Deleted a second-layer event"
                                              : "Deleted an event"), 
                    juce::dontSendNotification);
}

void CompositionLabComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void CompositionLabComponent::resized()
{
    fitExpressionPalette();
    labViewport.setBounds (getLocalBounds());

    const int shellMargin = srf::labShellMargin;
    const int viewportHeight = labViewport.getHeight();

    // Runs the top-down layout at `width` (the content width inside the outer
    // viewport), sets every bound and returns the height the content needs.
    auto layoutAt = [this, shellMargin, viewportHeight] (int width) -> int
    {
        const int contentWidth = juce::jmax (1, width);
        auto area = juce::Rectangle<int> (0, 0, contentWidth,
                                          juce::jmax (1, viewportHeight))
                        .reduced (shellMargin);
        const int left = area.getX();
        const int usableWidth = area.getWidth();
        int y = area.getY();

        title.setBounds (left, y, usableWidth, srf::labTitleRow);
        y += srf::labTitleRow + met::inlineGap;

        // The command row flows: on a narrow window its buttons wrap onto
        // further lines instead of being squeezed to zero width.
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labCommandRow, met::rowGap, met::hairlineGap);
            newButton.setBounds (row.take (130));
            loadButton.setBounds (row.take (130));
            importMidiButton.setBounds (row.take (120));
            exportButton.setBounds (row.take (130));
            saveButton.setBounds (row.take (120));
            playButton.setBounds (row.take (64));
            // The Tabs/Grid switch belongs to a loaded composition; the
            // start screen owns the body while it is up.
            tabsViewButton.setVisible (! startScreen.isVisible());
            if (! startScreen.isVisible())
                tabsViewButton.setBounds (row.take (64));
            undoButton.setBounds (row.take (64));
            redoButton.setBounds (row.take (64));
            recentBox.setBounds (row.take (170));
            voiceFilterBox.setBounds (row.take (110));
            scoreSystemBox.setBounds (row.take (150));
            editSystemsButton.setBounds (row.take (90));
            seeDataButton.setBounds (row.take (92));
            row.gapBefore (met::sectionGap - met::rowGap);
            status.setBounds (row.takeRest (140));
            y += row.finish();
        }

        if (startScreen.isVisible())
        {
            // The start screen keeps its minimum height; on a short window the
            // outer viewport scrolls to it.
            const int bodyHeight = juce::jmax (srf::labMinStartHeight,
                                               viewportHeight - shellMargin - y);
            startScreen.setBounds (left, y, usableWidth, bodyHeight);
            scoreView.setBounds ({});
            tabs.setBounds ({});
            scoreView.setVisible (false);
            tabs.setVisible (false);
            return juce::jmax (viewportHeight, y + bodyHeight + shellMargin);
        }
        startScreen.setBounds ({});

        y += met::inlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labPlayheadRow, met::rowGap, met::hairlineGap);
            playheadSlider.setBounds (row.take (360, false));
            playheadLabel.setBounds (row.take (130, false));
            y += row.finish();
        }

        y += met::rowGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            for (const auto& layer : scoreLayerControls())
                if (layer.firstRow)
                    (this->*layer.button).setBounds (row.take (layer.width, false));
            row.gapBefore (met::wideGap - met::rowGap);
            colourBox.setBounds (row.take (150));
            editInstrumentsButton.setBounds (row.take (110));
            redrawScoreButton.setBounds (row.take (126));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            for (const auto& layer : scoreLayerControls())
                if (! layer.firstRow)
                    (this->*layer.button).setBounds (row.take (layer.width, false));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labLayerRow, met::rowGap, met::hairlineGap);
            zoomTimeOutButton.setBounds (row.take (58));
            zoomTimeInButton.setBounds (row.take (58));
            zoomPitchOutButton.setBounds (row.take (58));
            zoomPitchInButton.setBounds (row.take (58));
            resetViewButton.setBounds (row.take (90));
            positionVoiceField.setBounds (row.take (136, false));
            positionSlotField.setBounds (row.take (149, false));
            scoreMatrixButton.setBounds (row.take (120, false));
            dynamicsMatrixButton.setBounds (row.take (140, false));
            polyphonyButton.setBounds (row.take (100, false));
            pitchInformationButton.setBounds (row.take (142, false));
            screenColourButton.setBounds (row.take (118, false));
            firstMeasureButton.setBounds (row.take (120, false));
            tempoMapButton.setBounds (row.take (112, false));
            densityMapButton.setBounds (row.take (120, false));
            jumpSlotButton.setBounds (row.take (90, false));
            jumpSectionButton.setBounds (row.take (124, false));
            rhythmGridButton.setBounds (row.take (116, false));
            repeatNotesButton.setBounds (row.take (119, false));
            insertSlotButton.setBounds (row.take (104, false));
            loadScoreClipboardButton.setBounds (row.take (116, false));
            saveScoreClipboardButton.setBounds (row.take (100, false));
            clearScoreClipboardButton.setBounds (row.take (95, false));
            copyScoreButton.setBounds (row.take (58, false));
            pasteScoreButton.setBounds (row.take (63, false));
            pasteModifyButton.setBounds (row.take (115, false));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labSourceRow, met::rowGap, met::hairlineGap);
            startMeasureBox.setBounds (row.take (64));
            endMeasureBox.setBounds (row.take (64));
            slotBox.setBounds (row.take (130));
            relationshipBox.setBounds (row.take (130));
            sampleVoicesEditor.setBounds (row.take (200));
            encapsulateSecondLayerButton.setBounds (row.take (192));
            y += row.finish();
        }

        y += met::hairlineGap;
        {
            FlowRow row (juce::Rectangle<int> (left, y, usableWidth, 0),
                         srf::labActionRow, met::rowGap, met::hairlineGap);
            // The action row's buttons live in the named band: never below its
            // floor, never above its cap.
            const auto actionWidth = [] (int wanted)
            {
                return juce::jlimit (srf::labActionWidthMin,
                                     srf::labActionWidthMax, wanted);
            };
            takeSampleButton.setBounds (row.take (
                actionWidth (srf::labTakeSampleWidth)));
            encapsulateAreaButton.setBounds (row.take (177));
            instantEncapsulateButton.setBounds (row.take (140));
            dumpButton.setBounds (row.take (
                actionWidth (srf::labDumpWidth)));
            undoPouredButton.setBounds (row.take (
                actionWidth (srf::labUndoPouredWidth)));
            previewButton.setBounds (row.take (
                actionWidth (srf::labPreviewWidth)));
            removeSegmentButton.setBounds (row.take (
                actionWidth (srf::labRemoveSegmentWidth)));
            deleteEventButton.setBounds (row.take (110));
            makeGraceButton.setBounds (row.take (135));
            eraserButton.setBounds (row.take (76));
            setMaterialButton.setBounds (row.take (102));
            setFlavourButton.setBounds (row.take (102));
            editDynamicsButton.setBounds (row.take (110));
            enharmonyButton.setBounds (row.take (112));
            y += row.finish();
        }

        // The first-layer event list mirrors composition.events and owns its
        // own deletion controls, so generated events have a visible delete
        // path as well as the score selection.
        y += met::hairlineGap;
        {
            auto header = juce::Rectangle<int> (left, y, usableWidth,
                                                srf::labActionRow);
            removeFirstLayerButton.setBounds (
                header.removeFromRight (juce::jmin (130, usableWidth / 3))
                    .reduced (0, 1));
            header.removeFromRight (met::hairlineGap);
            clearFirstLayerButton.setBounds (
                header.removeFromRight (juce::jmin (130, usableWidth / 3))
                    .reduced (0, 1));
            header.removeFromRight (met::hairlineGap);
            eventsTitle.setBounds (header);
            y += srf::labActionRow;
        }
        y += met::hairlineGap;
        eventsList.setBounds (left, y, usableWidth, srf::labSegmentListHeight);
        y += srf::labSegmentListHeight;

        y += met::hairlineGap;
        segmentsTitle.setBounds (left, y, usableWidth, srf::labSegmentHeaderRow);
        y += srf::labSegmentHeaderRow + met::hairlineGap;
        segmentsList.setBounds (left, y, usableWidth, srf::labSegmentListHeight);
        y += srf::labSegmentListHeight;

        y += met::sectionGap;
        const int bodyTop = y;
        // The body never collapses below its minimum height: a short window
        // scrolls the outer viewport instead of hiding the score grid or the
        // tab panel.
        const int bodyHeight = juce::jmax (srf::labMinBodyHeight,
                                           viewportHeight - shellMargin - bodyTop);
        auto body = juce::Rectangle<int> (left, bodyTop, usableWidth, bodyHeight);

        // On a narrow window the grid takes the body on its own and the
        // Tabs/Grid switch brings the tabs back full-body; on a wide window
        // the grid shares the body with the tab panel unless the switch asks
        // for the tabs screen.
        const bool canSplit = usableWidth >= srf::labSidePanelWidth
                                                + met::sectionGap
                                                + srf::labMinSplitGridWidth;
        const bool showTabs = tabsTakeOver || canSplit;
        const bool showGrid = ! tabsTakeOver;
        scoreView.setVisible (showGrid);
        tabs.setVisible (showTabs);
        if (showTabs && showGrid)
        {
            auto rightPanel = body.removeFromRight (srf::labSidePanelWidth);
            body.removeFromRight (met::sectionGap);
            tabs.setBounds (rightPanel);
            scoreView.setBounds (body);
        }
        else if (showTabs)
        {
            tabs.setBounds (body);
            scoreView.setBounds ({});
        }
        else
        {
            scoreView.setBounds (body);
            tabs.setBounds ({});
        }

        // The Tabs/Grid switch's caption says what pressing it shows next.
        tabsViewButton.setButtonText (tabsTakeOver ? "Grid" : "Tabs");
        tabsViewButton.setTooltip (tabsTakeOver
                                       ? "Show the score grid"
                                       : "Show the tabs panel");

        layoutTabPages();
        return juce::jmax (viewportHeight, bodyTop + bodyHeight + shellMargin);
    };

    // The outer viewport shows its vertical scrollbar when the content is
    // taller than the window, and the scrollbar narrows the content; lay out
    // once more at the width that leaves.
    int contentWidth = juce::jmax (1, labViewport.getWidth());
    int contentHeight = layoutAt (contentWidth);
    const int scrollbarWidth = labViewport.getScrollBarThickness();
    if (contentHeight > labViewport.getHeight() && contentWidth > scrollbarWidth)
    {
        contentWidth -= scrollbarWidth;
        contentHeight = layoutAt (contentWidth);
    }
    labContent.setSize (contentWidth, contentHeight);

    // P7: the caption-tooltip rule, the same one the shell runs. A caption
    // that does not fit its control is ellipsized, and the tooltip carries
    // the whole caption.
    captionTooltips.apply (*this, &labLaf);
}
