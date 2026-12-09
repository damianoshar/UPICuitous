#include "ModulationPanel.h"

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

bool parseList (const juce::String& text, std::vector<int>& out)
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
            return false;
        const int number = value.getIntValue();
        if (number < 0)
            return false;
        out.push_back (number);
    }
    return true;
}

} // anonymous namespace

ModulationPanel::ModulationPanel()
{
    title.setText ("Modulate the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationBox.addItem ("Transpose pitch", (int) guerrero::ModulationKind::TransposePitch + 1);
    operationBox.addItem ("Invert pitch", (int) guerrero::ModulationKind::InvertPitch + 1);
    operationBox.addItem ("Retrograde time", (int) guerrero::ModulationKind::RetrogradeTime + 1);
    operationBox.addItem ("Scale durations", (int) guerrero::ModulationKind::ScaleDurations + 1);
    operationBox.addItem ("Offset time", (int) guerrero::ModulationKind::OffsetTime + 1);
    operationBox.addItem ("Dynamic transpose", (int) guerrero::ModulationKind::DynamicTranspose + 1);
    operationBox.addItem ("Dynamic scale", (int) guerrero::ModulationKind::DynamicScale + 1);
    operationBox.addItem ("Set material", (int) guerrero::ModulationKind::ReassignMaterial + 1);
    operationBox.addItem ("Fractalize (Cantor)", (int) guerrero::ModulationKind::Fractalize + 1);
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

    makeLabel (amountLabel, "Amount");
    makeEditor (amountEditor, "2", "-0123456789.");
    makeLabel (centreLabel, "Invert centre");
    makeEditor (centreEditor, "72", "0123456789");
    makeLabel (materialLabel, "Material");
    makeEditor (materialEditor, "0", "0123456789");

    selectionTitle.setText ("Selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);

    makeLabel (voicesLabel, "Voices (all, or 1, 3)");
    makeEditor (voicesEditor, "all", "0123456789, ");
    makeLabel (materialsLabel, "Materials (all, or 0, 2)");
    makeEditor (materialsEditor, "all", "0123456789, ");
    makeLabel (fromLabel, "From beat (empty = start)");
    makeEditor (fromEditor, "", "-0123456789.");
    makeLabel (toLabel, "To beat (empty = end)");
    makeEditor (toEditor, "", "-0123456789.");

    applyButton.onClick = [this] { apply(); };
    undoButton.onClick = [this] { undo(); };
    addAndMakeVisible (applyButton);
    addAndMakeVisible (undoButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Apply; Undo restores the previous events.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    updateFields();
}

void ModulationPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    undoStack.clear();
}

void ModulationPanel::updateFields()
{
    const auto kind = (guerrero::ModulationKind) (operationBox.getSelectedId() - 1);
    const bool usesAmount = kind == guerrero::ModulationKind::TransposePitch
                            || kind == guerrero::ModulationKind::ScaleDurations
                            || kind == guerrero::ModulationKind::OffsetTime
                            || kind == guerrero::ModulationKind::DynamicTranspose
                            || kind == guerrero::ModulationKind::DynamicScale
                            || kind == guerrero::ModulationKind::Fractalize;
    amountLabel.setEnabled (usesAmount);
    amountEditor.setEnabled (usesAmount);
    centreLabel.setEnabled (kind == guerrero::ModulationKind::InvertPitch);
    centreEditor.setEnabled (kind == guerrero::ModulationKind::InvertPitch);
    materialLabel.setEnabled (kind == guerrero::ModulationKind::ReassignMaterial);
    materialEditor.setEnabled (kind == guerrero::ModulationKind::ReassignMaterial);
}

bool ModulationPanel::readSelection (guerrero::EventSelection& selection)
{
    std::vector<int> voices;
    std::vector<int> materials;
    if (! parseList (voicesEditor.getText(), voices)
        || ! parseList (materialsEditor.getText(), materials))
    {
        status.setText ("Voices and materials must be 'all' or a comma list.",
                        juce::dontSendNotification);
        return false;
    }
    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    const auto from = fromEditor.getText().trim();
    const auto to = toEditor.getText().trim();
    if (from.isEmpty() != to.isEmpty())
    {
        status.setText ("Give both beats or neither.", juce::dontSendNotification);
        return false;
    }
    if (! from.isEmpty())
    {
        guerrero::RationalBeatTime start, end;
        if (! parseBeat (from, start) || ! parseBeat (to, end))
        {
            status.setText ("The beat range is not a number.", juce::dontSendNotification);
            return false;
        }
        selection.startBeat = start;
        selection.endBeat = end;
    }
    return true;
}

void ModulationPanel::apply()
{
    if (composition == nullptr)
    {
        status.setText ("Load a document first.", juce::dontSendNotification);
        return;
    }

    guerrero::EventSelection selection;
    if (! readSelection (selection))
        return;

    guerrero::ModulationSpec spec;
    spec.kind = (guerrero::ModulationKind) (operationBox.getSelectedId() - 1);
    spec.amount = amountEditor.getText().trim().getIntValue();
    spec.scale = amountEditor.getText().trim().getDoubleValue();
    spec.material = (guerrero::MaterialId) materialEditor.getText().trim().getIntValue();
    if (spec.kind == guerrero::ModulationKind::InvertPitch)
        spec.amount = centreEditor.getText().trim().getIntValue();

    const auto result =
        guerrero::modulateEvents (composition->events, selection, spec);
    if (! result.success)
    {
        status.setText ("Modulation failed: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    undoStack.push_back ({ composition->events,
                           composition->modulations.size() });
    if (undoStack.size() > 20)
        undoStack.erase (undoStack.begin());
    composition->events = result.events;

    guerrero::ModulationRecord record;
    record.id = 1;
    for (const auto& existing : composition->modulations)
        record.id = std::max (record.id, existing.id + 1);
    record.name = "modulation " + std::to_string (record.id);
    record.operation = result.provenance.operation;
    record.sourceEvents = (std::uint32_t) result.provenance.sourceEvents;
    record.changedEvents = (std::uint32_t) result.provenance.changedEvents;
    record.resultEvents = (std::uint32_t) result.provenance.resultEvents;
    record.amount = result.provenance.amount;
    record.scale = result.provenance.scale;
    record.material = result.provenance.material;
    record.voices = selection.voices;
    record.materials = selection.materials;
    record.outputHash = result.provenance.outputHash;
    composition->modulations.push_back (record);

    status.setText ("Changed " + juce::String ((int) result.provenance.changedEvents)
                        + " events (" + juce::String (result.provenance.operation)
                        + "), " + juce::String ((int) result.provenance.resultEvents)
                        + " total, hash "
                        + juce::String (static_cast<juce::int64> (
                              result.provenance.outputHash)),
                    juce::dontSendNotification);
    if (onDocumentChanged)
        onDocumentChanged ("Modulate");
}

void ModulationPanel::undo()
{
    if (undoStack.empty())
    {
        status.setText ("There is no modulation to undo.", juce::dontSendNotification);
        return;
    }
    if (composition == nullptr)
        return;
    auto entry = std::move (undoStack.back());
    undoStack.pop_back();
    composition->events = std::move (entry.events);
    if (composition->modulations.size() > entry.modulationCount)
        composition->modulations.resize (entry.modulationCount);
    status.setText ("Restored the previous events.", juce::dontSendNotification);
    if (onDocumentChanged)
        onDocumentChanged ("Undo modulation");
}

void ModulationPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    operationBox.setBounds (area.removeFromTop (26));
    area.removeFromTop (6);

    auto row = area.removeFromTop (22);
    amountLabel.setBounds (row.removeFromLeft (170));
    amountEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    centreLabel.setBounds (row.removeFromLeft (170));
    centreEditor.setBounds (row.removeFromLeft (100));
    area.removeFromTop (2);
    row = area.removeFromTop (22);
    materialLabel.setBounds (row.removeFromLeft (170));
    materialEditor.setBounds (row.removeFromLeft (100));

    area.removeFromTop (10);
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

    status.setBounds (area.removeFromBottom (54));
    area.removeFromBottom (2);
    auto buttons = area.removeFromBottom (28);
    applyButton.setBounds (buttons.removeFromLeft (150).reduced (0, 1));
    buttons.removeFromLeft (6);
    undoButton.setBounds (buttons.removeFromLeft (100).reduced (0, 1));
}

void ModulationPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}