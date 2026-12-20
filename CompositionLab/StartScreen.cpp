#include "StartScreen.h"

#include <string>

namespace {

constexpr int kRecentCount = 6;

} // anonymous namespace

StartScreen::StartScreen()
{
    title.setText ("CompositionLab", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (26.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    subtitle.setText ("Create a composition or open a document.",
                      juce::dontSendNotification);
    subtitle.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitle.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    addAndMakeVisible (subtitle);

    auto makeLabel = [this] (juce::Label& label, const char* text)
    {
        label.setText (text, juce::dontSendNotification);
        label.setFont (juce::Font (juce::FontOptions (12.5f)));
        label.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
        addAndMakeVisible (label);
    };
    auto makeEditor = [this] (juce::TextEditor& editor, const char* text,
                              const char* restriction)
    {
        editor.setText (text, juce::dontSendNotification);
        editor.setInputRestrictions (32, restriction);
        editor.setFont (juce::Font (juce::FontOptions (13.0f)));
        addAndMakeVisible (editor);
    };

    makeLabel (nameLabel, "Name");
    makeEditor (nameEditor, "Untitled", "");
    makeLabel (tempoLabel, "Tempo (bpm)");
    makeEditor (tempoEditor, "120", "0123456789.");
    makeLabel (meterLabel, "Meter (numerator / denominator)");
    makeEditor (numeratorEditor, "4", "0123456789");
    makeEditor (denominatorEditor, "4", "0123456789");
    makeLabel (templateLabel, "Template");
    templateBox.addItem ("Empty", 1);
    templateBox.addItem ("Two-voice study", 2);
    templateBox.addItem ("Slow 3/4", 3);
    templateBox.addItem ("Fast 5/16", 4);
    templateBox.setSelectedId (1, juce::dontSendNotification);
    templateBox.onChange = [this] { applyTemplate(); };
    addAndMakeVisible (templateBox);

    createButton.onClick = [this] { create(); };
    openButton.onClick = [this] { if (onOpen) onOpen(); };
    cancelButton.onClick = [this] { if (onCancel) onCancel(); };
    addAndMakeVisible (createButton);
    addAndMakeVisible (openButton);
    addAndMakeVisible (cancelButton);

    recentTitle.setText ("Recent documents", juce::dontSendNotification);
    recentTitle.setFont (juce::Font (juce::FontOptions (15.0f)));
    recentTitle.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (recentTitle);

    clearRecentButton.onClick = [this] { if (onClearRecent) onClearRecent(); };
    removeMissingButton.onClick = [this]
    { if (onRemoveMissing) onRemoveMissing(); };
    addAndMakeVisible (clearRecentButton);
    addAndMakeVisible (removeMissingButton);

    recentEmpty.setText ("No recent documents.", juce::dontSendNotification);
    recentEmpty.setFont (juce::Font (juce::FontOptions (12.0f)));
    recentEmpty.setColour (juce::Label::textColourId,
                           juce::Colour (0xff8a8f9e));
    addAndMakeVisible (recentEmpty);

    for (int i = 0; i < kRecentCount; ++i)
    {
        auto& button = recentButtons[i];
        button.setVisible (false);
        button.onClick = [this, i]
        {
            if (i < recentPaths.size() && onOpenRecent)
                onOpenRecent (recentPaths[i]);
        };
        addAndMakeVisible (button);
    }

    error.setFont (juce::Font (juce::FontOptions (12.0f)));
    error.setColour (juce::Label::textColourId, juce::Colour (0xffff9a8a));
    error.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (error);

    cancelButton.setVisible (false);
}

void StartScreen::setRecentFiles (const juce::StringArray& files)
{
    recentPaths = files;
    int shown = 0;
    bool anyMissing = false;
    for (int i = 0; i < kRecentCount; ++i)
    {
        auto& button = recentButtons[i];
        if (i >= files.size())
        {
            button.setVisible (false);
            continue;
        }
        const juce::File file (files[i]);
        if (! file.existsAsFile())
        {
            anyMissing = true;
            button.setVisible (false);
            continue;
        }
        button.setButtonText (file.getFileName() + "  ("
                              + file.getParentDirectory().getFileName() + ")");
        button.setTooltip (file.getFullPathName());
        button.setVisible (true);
        ++shown;
    }
    recentEmpty.setVisible (shown == 0);
    clearRecentButton.setEnabled (! files.isEmpty());
    removeMissingButton.setEnabled (anyMissing);
    resized();
}

bool StartScreen::keyPressed (const juce::KeyPress& key)
{
    // Escape closes the start screen only when there is a document behind it
    // (canCancel); with no document it is the only surface in the workspace.
    if (key.getKeyCode() == juce::KeyPress::escapeKey && canCancel)
    {
        if (onCancel != nullptr)
            onCancel();
        return true;
    }
    return false;
}

void StartScreen::setCanCancel (bool can)
{
    canCancel = can;
    cancelButton.setVisible (can);
    resized();
}

void StartScreen::applyTemplate()
{
    studyTemplate = templateBox.getSelectedId() == 2;
    int numerator = 4, denominator = 4;
    double bpm = 120.0;
    switch (templateBox.getSelectedId())
    {
        case 3: numerator = 3; denominator = 4; bpm = 60.0; break;
        case 4: numerator = 5; denominator = 16; bpm = 160.0; break;
        default: break;
    }
    tempoEditor.setText (juce::String (bpm, 0), juce::dontSendNotification);
    numeratorEditor.setText (juce::String (numerator),
                             juce::dontSendNotification);
    denominatorEditor.setText (juce::String (denominator),
                               juce::dontSendNotification);
    error.setText ({}, juce::dontSendNotification);
}

void StartScreen::create()
{
    compositionlab::StarterOptions options;
    const auto name = nameEditor.getText().trim();
    options.name = name.isEmpty() ? "Untitled" : name.toStdString();
    options.bpm = tempoEditor.getText().trim().getDoubleValue();
    options.numerator = numeratorEditor.getText().trim().getIntValue();
    options.denominator = denominatorEditor.getText().trim().getIntValue();
    options.twoVoiceStudy = studyTemplate;

    std::string failure;
    if (! compositionlab::validateStarterOptions (options, failure))
    {
        error.setText (juce::String (failure), juce::dontSendNotification);
        return;
    }
    error.setText ({}, juce::dontSendNotification);
    if (onCreate)
        onCreate (options);
}

void StartScreen::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff111318));

    auto panel = getLocalBounds().toFloat().reduced (24.0f);
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (panel, 6.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (panel, 6.0f, 1.0f);

    auto content = panel.reduced (28.0f, 22.0f);
    const float split = content.getX() + content.getWidth() * 0.52f;
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawLine (split, content.getY() + 70.0f, split,
                content.getBottom() - 10.0f, 1.0f);
}

void StartScreen::resized()
{
    auto panel = getLocalBounds().reduced (24);
    panel = panel.reduced (28, 22);

    title.setBounds (panel.removeFromTop (34));
    subtitle.setBounds (panel.removeFromTop (20));
    panel.removeFromTop (16);

    auto columns = panel;
    auto left = columns.removeFromLeft ((int) (columns.getWidth() * 0.52f));
    left.removeFromRight (28);
    auto right = columns;

    auto row = [&left] (int height = 24)
    {
        auto result = left.removeFromTop (height);
        left.removeFromTop (6);
        return result;
    };

    auto nameRow = row();
    nameLabel.setBounds (nameRow.removeFromLeft (110));
    nameEditor.setBounds (nameRow.removeFromLeft (300).reduced (0, 2));
    auto tempoRow = row();
    tempoLabel.setBounds (tempoRow.removeFromLeft (110));
    tempoEditor.setBounds (tempoRow.removeFromLeft (100).reduced (0, 2));
    auto meterRow = row();
    meterLabel.setBounds (meterRow.removeFromLeft (110));
    numeratorEditor.setBounds (meterRow.removeFromLeft (60).reduced (0, 2));
    meterRow.removeFromLeft (6);
    denominatorEditor.setBounds (meterRow.removeFromLeft (60).reduced (0, 2));
    auto templateRow = row();
    templateLabel.setBounds (templateRow.removeFromLeft (110));
    templateBox.setBounds (templateRow.removeFromLeft (220).reduced (0, 2));

    left.removeFromTop (10);
    auto actions = left.removeFromTop (28);
    createButton.setBounds (actions.removeFromLeft (130).reduced (0, 1));
    actions.removeFromLeft (8);
    openButton.setBounds (actions.removeFromLeft (150).reduced (0, 1));
    actions.removeFromLeft (8);
    cancelButton.setBounds (actions.removeFromLeft (90).reduced (0, 1));
    left.removeFromTop (10);
    error.setBounds (left.removeFromTop (40));

    auto recent = right.removeFromTop (24);
    recentTitle.setBounds (recent);
    right.removeFromTop (8);
    for (auto& button : recentButtons)
    {
        button.setBounds (right.removeFromTop (26).reduced (0, 1));
        right.removeFromTop (4);
    }
    recentEmpty.setBounds (right.removeFromTop (24));
    right.removeFromTop (8);
    clearRecentButton.setBounds (right.removeFromTop (26).removeFromLeft (120).reduced (0, 1));
    right.removeFromTop (4);
    removeMissingButton.setBounds (right.removeFromTop (26).removeFromLeft (140).reduced (0, 1));
}