#include "LabWorkspace.h"

namespace
{
namespace met = upic::ui_metrics;

juce::Colour controlFace()
{
    return juce::Colour (upic::control_theme::look().buttonFace);
}
} // anonymous namespace

LabWorkspace::LabWorkspace()
{
    const auto& theme = upic::theme_registry::active();
    const auto face = controlFace();
    const auto onFace = juce::Colour (theme.window.toolbarFill[1]);
    const auto textOff = juce::Colour (theme.text.secondary);
    const auto textOn = juce::Colour (theme.text.strong);

    for (auto* b : { &performanceButton, &labButton, &fileButton, &workbenchButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonColourId, face);
        b->setColour (juce::TextButton::textColourOffId, textOff);
        b->setColour (juce::TextButton::textColourOnId, textOn);
        addAndMakeVisible (*b);
    }
    // The two workspace segments light their on-colour; the command buttons
    // (File, Workbench) stay momentary.
    performanceButton.setColour (juce::TextButton::buttonOnColourId, onFace);
    labButton.setColour (juce::TextButton::buttonOnColourId, onFace);

    performanceButton.setName ("labWorkspacePerfBtn");
    labButton.setName ("labWorkspaceLabBtn");
    fileButton.setName ("labWorkspaceFileBtn");
    workbenchButton.setName ("labWorkspaceWorkbenchBtn");

    performanceButton.setTooltip ("Return to the Performance workspace");
    labButton.setTooltip ("The composition laboratory is the active workspace");
    fileButton.setTooltip ("Save, Open, Render, Undo/Redo and the Guerrero workbench");
    workbenchButton.setTooltip ("Bring this Lab document to the workbench (same document and history)");

    performanceButton.onClick = [this]
    {
        if (onShowPerformance != nullptr)
            onShowPerformance();
    };
    fileButton.onClick = [this]
    {
        if (onShowFileMenu != nullptr)
            onShowFileMenu (&fileButton);
    };
    workbenchButton.onClick = [this]
    {
        if (onShowWorkbench != nullptr)
            onShowWorkbench();
    };

    // In the unified application the host owns the audio device: the lab
    // never constructs its own PlaybackEngine here.
    lab.setStandalonePlayback (false);
    lab.onDocumentEdited = [this]
    {
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
    };
    addAndMakeVisible (lab);
    setActiveWorkspace (true);
}

void LabWorkspace::setDocument (upic::GuerreroDocument* newDocument)
{
    lab.setDocument (newDocument);
}

void LabWorkspace::stopLabPlayback()
{
    lab.stopPlayback();
}

void LabWorkspace::setActiveWorkspace (bool labActive)
{
    labButton.setToggleState (labActive, juce::dontSendNotification);
    performanceButton.setToggleState (! labActive, juce::dontSendNotification);
}

void LabWorkspace::paint (juce::Graphics& g)
{
    const auto& window = upic::theme_registry::active().window;
    g.fillAll (juce::Colour (window.backdrop));
    auto header = getLocalBounds().removeFromTop (met::permanentStrip);
    g.setColour (juce::Colour (window.toolbarFill[0]));
    g.fillRect (header);
    g.setColour (juce::Colour (window.toolbarBorder[0]));
    g.drawHorizontalLine (header.getBottom() - 1, 0.0f, (float) getWidth());
}

void LabWorkspace::resized()
{
    auto area = getLocalBounds();
    auto header = area.removeFromTop (met::permanentStrip);
    header = header.reduced (met::shellMargin, 0);
    const int pad = juce::jmax (1, met::inlineGap / 2);

    performanceButton.setBounds (header.removeFromLeft (92).reduced (0, pad));
    header.removeFromLeft (met::inlineGap);
    labButton.setBounds (header.removeFromLeft (52).reduced (0, pad));
    header.removeFromLeft (met::rowGap);
    fileButton.setBounds (header.removeFromLeft (72).reduced (0, pad));
    header.removeFromLeft (met::inlineGap);
    workbenchButton.setBounds (header.removeFromLeft (104).reduced (0, pad));

    area.removeFromTop (met::inlineGap);
    lab.setBounds (area);
}
