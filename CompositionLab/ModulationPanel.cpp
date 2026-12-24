#include "ModulationPanel.h"

#include <cmath>

namespace {

constexpr int kTicksPerBeat = 960;

guerrero::RationalBeatTime beatFromDouble (double value)
{
    return guerrero::RationalBeatTime (
               static_cast<std::int64_t> (std::llround (value * kTicksPerBeat)),
               kTicksPerBeat)
        .canonical();
}

} // anonymous namespace

ModulationPanel::ModulationPanel()
{
    title.setText ("Modulate the document", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    operationField.addOption ("Transpose pitch",
                              (int) guerrero::ModulationKind::TransposePitch + 1);
    operationField.addOption ("Invert pitch",
                              (int) guerrero::ModulationKind::InvertPitch + 1);
    operationField.addOption ("Retrograde time",
                              (int) guerrero::ModulationKind::RetrogradeTime + 1);
    operationField.addOption ("Scale durations",
                              (int) guerrero::ModulationKind::ScaleDurations + 1);
    operationField.addOption ("Offset time",
                              (int) guerrero::ModulationKind::OffsetTime + 1);
    operationField.addOption ("Dynamic transpose",
                              (int) guerrero::ModulationKind::DynamicTranspose + 1);
    operationField.addOption ("Dynamic scale",
                              (int) guerrero::ModulationKind::DynamicScale + 1);
    operationField.addOption ("Set material",
                              (int) guerrero::ModulationKind::ReassignMaterial + 1);
    operationField.addOption ("Fractalize (Cantor)",
                              (int) guerrero::ModulationKind::Fractalize + 1);
    operationField.setSelectedId (1);
    operationField.onChange = [this] { updateFields(); };
    operationField.setCaptionWidth (170);
    addAndMakeVisible (operationField);

    amountField.setCaptionWidth (170);
    amountField.setTooltip ("Pitch amounts are in quarter tones (2 = one semitone, "
                            "24 = one octave).");
    amountField.setValue (2.0);
    addAndMakeVisible (amountField);

    centreField.setCaptionWidth (170);
    centreField.setValue (72.0);
    addAndMakeVisible (centreField);

    materialField.setCaptionWidth (170);
    materialField.setValue (0.0);
    addAndMakeVisible (materialField);

    selectionTitle.setText ("Selection", juce::dontSendNotification);
    selectionTitle.setFont (juce::Font (juce::FontOptions (14.0f)));
    selectionTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (selectionTitle);

    voicesField.setInputRestrictions (32, "0123456789");
    voicesField.setTooltip ("Add voice numbers; leave the list empty for all voices.");
    addAndMakeVisible (voicesField);

    materialsField.setInputRestrictions (32, "0123456789");
    materialsField.setTooltip ("Add material numbers; leave the list empty for all materials.");
    addAndMakeVisible (materialsField);

    fromField.setCaptionWidth (170);
    fromField.setOptional (true);
    fromField.setTooltip ("Leave empty to start at the beginning of the document.");
    addAndMakeVisible (fromField);

    toField.setCaptionWidth (170);
    toField.setOptional (true);
    toField.setTooltip ("Leave empty to select to the end of the document.");
    addAndMakeVisible (toField);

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
    const auto kind = (guerrero::ModulationKind) (operationField.getSelectedId() - 1);
    const bool usesAmount = kind == guerrero::ModulationKind::TransposePitch
                            || kind == guerrero::ModulationKind::ScaleDurations
                            || kind == guerrero::ModulationKind::OffsetTime
                            || kind == guerrero::ModulationKind::DynamicTranspose
                            || kind == guerrero::ModulationKind::DynamicScale
                            || kind == guerrero::ModulationKind::Fractalize;
    amountField.setFieldEnabled (usesAmount);
    if (kind == guerrero::ModulationKind::OffsetTime)
    {
        amountField.setUnit ("beats");
        amountField.setStep (0.25);
        amountField.setDecimals (2);
    }
    else if (kind == guerrero::ModulationKind::ScaleDurations
             || kind == guerrero::ModulationKind::DynamicScale)
    {
        amountField.setUnit ("x");
        amountField.setStep (0.1);
        amountField.setDecimals (2);
    }
    else
    {
        amountField.setUnit ("q.t.");
        amountField.setStep (1.0);
        amountField.setDecimals (0);
    }
    centreField.setFieldEnabled (kind == guerrero::ModulationKind::InvertPitch);
    materialField.setFieldEnabled (kind == guerrero::ModulationKind::ReassignMaterial);
}

bool ModulationPanel::readSelection (guerrero::EventSelection& selection)
{
    std::vector<int> voices;
    std::vector<int> materials;
    if (! voicesField.getIntItems (voices)
        || ! materialsField.getIntItems (materials))
    {
        status.setText ("Voices and materials must be whole numbers.",
                        juce::dontSendNotification);
        return false;
    }
    for (const int voice : voices)
        selection.voices.push_back ((guerrero::VoiceId) voice);
    for (const int material : materials)
        selection.materials.push_back ((guerrero::MaterialId) material);

    const bool hasFrom = fromField.hasValue();
    const bool hasTo = toField.hasValue();
    if (hasFrom != hasTo)
    {
        status.setText ("Give both beats or neither.", juce::dontSendNotification);
        return false;
    }
    if (hasFrom)
    {
        if (! fromField.commit() || ! toField.commit())
        {
            const auto message = fromField.hasValidationError()
                                     ? fromField.getValidationError()
                                     : toField.getValidationError();
            status.setText (message, juce::dontSendNotification);
            return false;
        }
        selection.startBeat = beatFromDouble (fromField.getValue());
        selection.endBeat = beatFromDouble (toField.getValue());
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

    if (amountField.isEnabled() && ! amountField.commit())
    {
        status.setText (amountField.getValidationError(), juce::dontSendNotification);
        return;
    }
    if (centreField.isEnabled() && ! centreField.commit())
    {
        status.setText (centreField.getValidationError(), juce::dontSendNotification);
        return;
    }
    if (materialField.isEnabled() && ! materialField.commit())
    {
        status.setText (materialField.getValidationError(), juce::dontSendNotification);
        return;
    }

    guerrero::EventSelection selection;
    if (! readSelection (selection))
        return;

    guerrero::ModulationSpec spec;
    spec.kind = (guerrero::ModulationKind) (operationField.getSelectedId() - 1);
    spec.amount = (int) std::llround (amountField.getValue());
    spec.scale = amountField.getValue();
    spec.material = (guerrero::MaterialId) std::llround (materialField.getValue());
    if (spec.kind == guerrero::ModulationKind::InvertPitch)
        spec.amount = (int) std::llround (centreField.getValue());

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
    operationField.setBounds (area.removeFromTop (26)
                                  .removeFromLeft (juce::jmin (
                                      area.getWidth(),
                                      operationField.getPreferredWidth())));
    area.removeFromTop (6);

    amountField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    centreField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    materialField.setBounds (area.removeFromTop (24));

    area.removeFromTop (10);
    selectionTitle.setBounds (area.removeFromTop (20));
    area.removeFromTop (4);
    voicesField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    materialsField.setBounds (area.removeFromTop (84));
    area.removeFromTop (2);
    fromField.setBounds (area.removeFromTop (24));
    area.removeFromTop (2);
    toField.setBounds (area.removeFromTop (24));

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
