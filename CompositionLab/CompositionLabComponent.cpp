#include "CompositionLabComponent.h"

#include "guerrero/generator/Generator.h"

CompositionLabComponent::CompositionLabComponent()
{
    title.setText ("CompositionLab - Phase 0 shell", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    addAndMakeVisible (loadButton);
    addAndMakeVisible (scaffoldButton);

    log.setMultiLine (true);
    log.setReadOnly (true);
    log.setScrollbarsShown (true);
    log.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff101014));
    log.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe0e0e6));
    log.setText ("Load a composition document to begin.\n", juce::dontSendNotification);
    addAndMakeVisible (log);

    loadButton.onClick = [this]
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
    };

    scaffoldButton.onClick = [this] { runScaffold(); };
}

void CompositionLabComponent::loadDocument (const juce::File& file)
{
    guerrero::Composition composition;
    juce::String error;
    if (loadDocumentFile (file, composition, error))
    {
        log.setText ("Loaded " + file.getFileName() + "\n\n"
                         + describeDocument (composition),
                     juce::dontSendNotification);
    }
    else
    {
        log.setText ("Could not load " + file.getFileName() + ":\n" + error,
                     juce::dontSendNotification);
    }
}

void CompositionLabComponent::runScaffold()
{
    using namespace guerrero::generator;

    auto registry = GeneratorRegistry::builtins();
    GeneratorParams params;
    params["iterations"] = GeneratorParam::makeInteger (4);
    params["lowHz"] = GeneratorParam::makeNumber (220.0);
    params["highHz"] = GeneratorParam::makeNumber (440.0);

    const auto result = registry.run ("cantor-set", params, 1);
    if (result.success)
    {
        log.setText ("Scaffold generator:\n"
                         + juce::String (static_cast<int> (result.material.events.size()))
                         + " events\nhash "
                         + juce::String (static_cast<juce::int64> (result.provenance.outputHash)),
                     juce::dontSendNotification);
    }
    else
    {
        log.setText ("Scaffold generator failed:\n" + juce::String (result.error),
                     juce::dontSendNotification);
    }
}

void CompositionLabComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void CompositionLabComponent::resized()
{
    auto area = getLocalBounds().reduced (12);
    title.setBounds (area.removeFromTop (28));
    area.removeFromTop (6);

    auto row = area.removeFromTop (30);
    loadButton.setBounds (row.removeFromLeft (170).reduced (0, 1));
    row.removeFromLeft (8);
    scaffoldButton.setBounds (row.removeFromLeft (200).reduced (0, 1));

    area.removeFromTop (8);
    log.setBounds (area);
}
