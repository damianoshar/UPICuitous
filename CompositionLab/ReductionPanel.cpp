#include "ReductionPanel.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr int kTicksPerBeat = 960;

bool parseBeat (const juce::String& text, guerrero::RationalBeatTime& out)
{
    const auto trimmed = text.trim();
    if (trimmed.isEmpty())
        return false;
    const double value = trimmed.getDoubleValue();
    if (! std::isfinite (value))
        return false;
    out = guerrero::RationalBeatTime (
              static_cast<std::int64_t> (std::llround (value * kTicksPerBeat)),
              kTicksPerBeat)
              .canonical();
    return out.isValid();
}

bool parseList (const juce::String& text, std::vector<int>& out,
                std::string& error)
{
    out.clear();
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || trimmed.equalsIgnoreCase ("all"))
        return true;

    juce::StringArray parts;
    parts.addTokens (trimmed, ",", "");
    for (const auto& part : parts)
    {
        const auto value = part.trim();
        if (value.isEmpty())
            continue;
        if (! value.containsOnly ("0123456789"))
        {
            error = "voices and materials must be 'all' or a comma list";
            return false;
        }
        out.push_back (value.getIntValue());
    }
    return true;
}

juce::String kindName (guerrero::ReductionKind kind)
{
    switch (kind)
    {
        case guerrero::ReductionKind::VoiceCondensation:
            return "voice-condensation";
        case guerrero::ReductionKind::TimeCompression:
            return "time-compression";
        case guerrero::ReductionKind::Basins:
            return "basins";
        case guerrero::ReductionKind::Migration:
            return "migration";
    }
    return "unknown";
}

} // anonymous namespace

ReductionPanel::ReductionPanel()
{
    title.setText ("Reduce the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationBox.addItem ("Condense voices", 1);
    operationBox.addItem ("Compress to region", 2);
    operationBox.addItem ("Basins reduction", 3);
    operationBox.addItem ("Migrate material", 4);
    operationBox.setSelectedId (1, juce::dontSendNotification);
    operationBox.onChange = [this] { updateFields(); };
    addAndMakeVisible (operationBox);

    auto makeLabel = [this] (juce::Label& label, const char* text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (12.0f)));
        label.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
        addAndMakeVisible (label);
    };
    auto makeEditor = [this] (juce::TextEditor& editor, const char* text,
                              const char* restriction)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setInputRestrictions (32, restriction);
        editor.setFont (juce::Font (juce::FontOptions (12.0f)));
        addAndMakeVisible (editor);
    };

    makeLabel (targetVoicesLabel, "Target voices");
    makeEditor (targetVoicesEditor, "3", "0123456789");
    makeLabel (maxPolyphonyLabel, "Max polyphony (0 = off)");
    makeEditor (maxPolyphonyEditor, "0", "0123456789");
    maxPolyphonyEditor.setTooltip ("Refuse a condensation whose simultaneous events exceed this");
    preserveVoicesToggle.setTooltip (
        "Give each source voice its own consecutive block of output voices");
    makeLabel (destinationStartLabel, "Destination start (beats)");
    makeEditor (destinationStartEditor, "8", "-0123456789.");
    makeLabel (destinationDurationLabel, "Destination duration (beats)");
    makeEditor (destinationDurationEditor, "2", "0123456789.");
    makeLabel (factorLabel, "Basins factor (0..1)");
    makeEditor (factorEditor, "0.1", "0123456789.");
    makeLabel (attractionBeatsLabel, "Attraction beats");
    makeEditor (attractionBeatsEditor, "0", "0123456789.");
    makeLabel (attractionSemitonesLabel, "Attraction semitones");
    makeEditor (attractionSemitonesEditor, "0", "0123456789.");
    makeLabel (attractionForceLabel, "Attraction force (0..1)");
    makeEditor (attractionForceEditor, "1", "0123456789.");

    addAndMakeVisible (preserveVoicesToggle);
    addAndMakeVisible (removeSourceToggle);
    addAndMakeVisible (remapVoicesToggle);
    remapVoicesToggle.setToggleState (true, juce::dontSendNotification);

    selectionTitle.setText ("Selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);

    makeLabel (voicesLabel, "Voices (all, or 1, 3)");
    makeEditor (voicesEditor, "all", "0123456789, ");
    makeLabel (materialsLabel, "Materials (all, or 0, 2)");
    makeEditor (materialsEditor, "all", "0123456789, ");
    makeLabel (fromLabel, "Source from beat");
    makeEditor (fromEditor, "", "-0123456789.");
    makeLabel (toLabel, "Source to beat");
    makeEditor (toEditor, "", "-0123456789.");

    previewButton.onClick = [this] { preview(); };
    applyButton.onClick = [this] { apply(); };
    undoButton.onClick = [this] { undo(); };
    clearButton.onClick = [this] { clearPreview(); };
    addAndMakeVisible (previewButton);
    addAndMakeVisible (applyButton);
    addAndMakeVisible (undoButton);
    addAndMakeVisible (clearButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Preview, then apply; Undo restores the document.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    updateFields();
}

void ReductionPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    undoStack.clear();
    hasPreview = false;
}

const std::vector<guerrero::MusicalEvent>* ReductionPanel::previewEvents() const
{
    return hasPreview ? &previewResult.events : nullptr;
}

guerrero::ReductionKind ReductionPanel::selectedKind() const
{
    switch (operationBox.getSelectedId())
    {
        case 2: return guerrero::ReductionKind::TimeCompression;
        case 3: return guerrero::ReductionKind::Basins;
        case 4: return guerrero::ReductionKind::Migration;
        default: return guerrero::ReductionKind::VoiceCondensation;
    }
}

void ReductionPanel::updateFields()
{
    const auto kind = selectedKind();
    const bool condense = kind == guerrero::ReductionKind::VoiceCondensation;
    const bool compress = kind == guerrero::ReductionKind::TimeCompression;
    const bool basins = kind == guerrero::ReductionKind::Basins;
    const bool migrate = kind == guerrero::ReductionKind::Migration;

    targetVoicesLabel.setEnabled (condense);
    targetVoicesEditor.setEnabled (condense);
    maxPolyphonyLabel.setEnabled (condense);
    maxPolyphonyEditor.setEnabled (condense);
    preserveVoicesToggle.setEnabled (condense);
    destinationStartLabel.setEnabled (compress || migrate);
    destinationStartEditor.setEnabled (compress || migrate);
    destinationDurationLabel.setEnabled (compress);
    destinationDurationEditor.setEnabled (compress);
    factorLabel.setEnabled (basins);
    factorEditor.setEnabled (basins);
    attractionBeatsLabel.setEnabled (basins);
    attractionBeatsEditor.setEnabled (basins);
    attractionSemitonesLabel.setEnabled (basins);
    attractionSemitonesEditor.setEnabled (basins);
    attractionForceLabel.setEnabled (basins);
    attractionForceEditor.setEnabled (basins);
    removeSourceToggle.setEnabled (migrate);
    remapVoicesToggle.setEnabled (migrate);
}

bool ReductionPanel::readSelection (guerrero::EventSelection& selection,
                                    bool requireRange, std::string& error) const
{
    std::vector<int> voices;
    std::vector<int> materials;
    if (! parseList (voicesEditor.getText(), voices, error)
        || ! parseList (materialsEditor.getText(), materials, error))
        return false;

    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    const auto from = fromEditor.getText().trim();
    const auto to = toEditor.getText().trim();
    if (from.isEmpty() != to.isEmpty())
    {
        error = "give both source beats or neither";
        return false;
    }
    if (from.isEmpty())
    {
        if (requireRange)
        {
            error = "this operation needs a source region";
            return false;
        }
        return true;
    }

    guerrero::RationalBeatTime start, end;
    if (! parseBeat (from, start) || ! parseBeat (to, end))
    {
        error = "the source region is not a number";
        return false;
    }
    if (! (start < end))
    {
        error = "the source region is empty";
        return false;
    }
    selection.startBeat = start;
    selection.endBeat = end;
    return true;
}

guerrero::reduction::ReductionResult ReductionPanel::compute()
{
    using namespace guerrero::reduction;

    ReductionResult result;
    if (composition == nullptr)
    {
        result.error = "load a document first";
        return result;
    }

    const auto kind = selectedKind();
    guerrero::EventSelection selection;
    if (! readSelection (selection,
                         kind == guerrero::ReductionKind::TimeCompression,
                         result.error))
        return result;

    if (kind == guerrero::ReductionKind::VoiceCondensation)
    {
        CondenseVoicesOptions options;
        options.targetVoices = (std::uint32_t) juce::jlimit (
            1, 128, targetVoicesEditor.getText().trim().getIntValue());
        options.maxPolyphony = (std::uint32_t) juce::jlimit (
            0, 128, maxPolyphonyEditor.getText().trim().getIntValue());
        options.preserveSourceVoices = preserveVoicesToggle.getToggleState();
        return reduceVoices (composition->events, options);
    }

    if (kind == guerrero::ReductionKind::Basins)
    {
        BasinsOptions options;
        options.factor = factorEditor.getText().trim().getDoubleValue();
        options.attractionBeats =
            attractionBeatsEditor.getText().trim().getDoubleValue();
        options.attractionSemitones =
            attractionSemitonesEditor.getText().trim().getDoubleValue();
        options.attractionForce =
            attractionForceEditor.getText().trim().getDoubleValue();
        return reduceBasins (composition->events, options);
    }

    if (kind == guerrero::ReductionKind::TimeCompression)
    {
        CompressRegionOptions options;
        options.sourceStart = *selection.startBeat;
        options.sourceEnd = *selection.endBeat;
        if (! parseBeat (destinationStartEditor.getText(),
                         options.destinationStart)
            || ! parseBeat (destinationDurationEditor.getText(),
                            options.destinationDuration))
        {
            result.error = "the destination region is not a number";
            return result;
        }
        options.voices = selection.voices;
        options.materials = selection.materials;
        return compressToRegion (composition->events, options);
    }

    MigrateOptions options;
    options.voices = selection.voices;
    options.materials = selection.materials;
    options.sourceStart = selection.startBeat.value_or (
        guerrero::RationalBeatTime (0, 1));
    if (selection.startBeat.has_value())
        options.sourceDuration =
            (*selection.endBeat - *selection.startBeat).canonical();
    if (! parseBeat (destinationStartEditor.getText(),
                     options.destinationStart))
    {
        result.error = "the destination start is not a number";
        return result;
    }
    options.removeFromSource = removeSourceToggle.getToggleState();
    options.remapVoices = remapVoicesToggle.getToggleState();
    return migrateEvents (composition->events, options);
}

guerrero::ReductionRecord ReductionPanel::makeRecord (
    const guerrero::reduction::ReductionResult& result) const
{
    guerrero::ReductionRecord record;
    record.id = 1;
    if (composition != nullptr)
        for (const auto& existing : composition->reductions)
            record.id = std::max (record.id, existing.id + 1);
    record.name = "reduction " + std::to_string (record.id);

    const auto kind = selectedKind();
    if (kind == guerrero::ReductionKind::VoiceCondensation)
        record.kind = guerrero::ReductionKind::VoiceCondensation;
    else if (kind == guerrero::ReductionKind::TimeCompression)
        record.kind = guerrero::ReductionKind::TimeCompression;
    else if (kind == guerrero::ReductionKind::Basins)
        record.kind = guerrero::ReductionKind::Basins;
    else
        record.kind = guerrero::ReductionKind::Migration;

    record.sourceEvents = result.provenance.sourceEvents;
    record.resultEvents = result.provenance.resultEvents;
    record.targetVoices = result.provenance.targetVoices;
    record.factor = result.provenance.factor;
    if (kind == guerrero::ReductionKind::TimeCompression
        || kind == guerrero::ReductionKind::Migration)
    {
        parseBeat (destinationStartEditor.getText(), record.destinationStart);
        if (kind == guerrero::ReductionKind::TimeCompression)
            parseBeat (destinationDurationEditor.getText(),
                       record.destinationDuration);
    }
    record.outputHash = result.provenance.outputHash;

    guerrero::EventSelection selection;
    std::string ignored;
    readSelection (selection, false, ignored);
    record.voices = selection.voices;
    record.materials = selection.materials;
    return record;
}

void ReductionPanel::preview()
{
    previewResult = compute();
    hasPreview = previewResult.success;
    if (! hasPreview)
        status.setText ("Preview failed: " + juce::String (previewResult.error),
                        juce::dontSendNotification);
    else
        status.setText ("Preview: "
                            + juce::String ((int) previewResult.provenance.sourceEvents)
                            + " -> "
                            + juce::String ((int) previewResult.provenance.resultEvents)
                            + " events, "
                            + juce::String ((int) previewResult.provenance.usedVoices)
                            + " voices",
                        juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void ReductionPanel::apply()
{
    previewResult = compute();
    if (! previewResult.success)
    {
        hasPreview = false;
        status.setText ("Reduction failed: " + juce::String (previewResult.error),
                        juce::dontSendNotification);
        if (onPreviewChanged)
            onPreviewChanged();
        return;
    }
    if (composition == nullptr)
        return;

    undoStack.push_back ({ composition->events, composition->reductions.size() });
    if (undoStack.size() > 20)
        undoStack.erase (undoStack.begin());

    composition->events = previewResult.events;
    composition->reductions.push_back (makeRecord (previewResult));
    hasPreview = false;
    status.setText ("Applied: " + juce::String (kindName (selectedKind()))
                        + ", " + juce::String ((int) composition->events.size())
                        + " events, record "
                        + juce::String ((int) composition->reductions.back().id),
                    juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Reduce");
}

void ReductionPanel::undo()
{
    if (undoStack.empty() || composition == nullptr)
    {
        status.setText ("There is no reduction to undo.", juce::dontSendNotification);
        return;
    }
    auto entry = std::move (undoStack.back());
    undoStack.pop_back();
    composition->events = std::move (entry.events);
    if (composition->reductions.size() > entry.reductionCount)
        composition->reductions.resize (entry.reductionCount);
    hasPreview = false;
    status.setText ("Restored the previous document.", juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Undo reduction");
}

void ReductionPanel::clearPreview()
{
    hasPreview = false;
    previewResult = {};
    status.setText ("Preview cleared.", juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void ReductionPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    operationBox.setBounds (area.removeFromTop (26));
    area.removeFromTop (6);

    auto row = area.removeFromTop (22);
    targetVoicesLabel.setBounds (row.removeFromLeft (170));
    targetVoicesEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    maxPolyphonyLabel.setBounds (row.removeFromLeft (170));
    maxPolyphonyEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    destinationStartLabel.setBounds (row.removeFromLeft (170));
    destinationStartEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    destinationDurationLabel.setBounds (row.removeFromLeft (170));
    destinationDurationEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    factorLabel.setBounds (row.removeFromLeft (170));
    factorEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    attractionBeatsLabel.setBounds (row.removeFromLeft (170));
    attractionBeatsEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    attractionSemitonesLabel.setBounds (row.removeFromLeft (170));
    attractionSemitonesEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    attractionForceLabel.setBounds (row.removeFromLeft (170));
    attractionForceEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    preserveVoicesToggle.setBounds (area.removeFromTop (22).removeFromLeft (170));
    removeSourceToggle.setBounds (area.removeFromTop (22).removeFromLeft (170));
    remapVoicesToggle.setBounds (area.removeFromTop (22).removeFromLeft (170));

    area.removeFromTop (8);
    selectionTitle.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);
    row = area.removeFromTop (22);
    voicesLabel.setBounds (row.removeFromLeft (170));
    voicesEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    materialsLabel.setBounds (row.removeFromLeft (170));
    materialsEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    fromLabel.setBounds (row.removeFromLeft (170));
    fromEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    toLabel.setBounds (row.removeFromLeft (170));
    toEditor.setBounds (row.removeFromLeft (100));

    status.setBounds (area.removeFromBottom (44));
    auto buttons = area.removeFromBottom (28);
    previewButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons.removeFromLeft (4);
    applyButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    buttons.removeFromLeft (4);
    undoButton.setBounds (buttons.removeFromLeft (90).reduced (0, 1));
    buttons.removeFromLeft (4);
    clearButton.setBounds (buttons.removeFromLeft (70).reduced (0, 1));
}

void ReductionPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}