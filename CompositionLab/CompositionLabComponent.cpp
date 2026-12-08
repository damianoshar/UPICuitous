#include "CompositionLabComponent.h"

#include "guerrero/generator/Generator.h"
#include "guerrero/upic/CompositionMusicXml.h"

#include <algorithm>
#include <set>

CompositionLabComponent::CompositionLabComponent()
{
    title.setText ("CompositionLab - multi-layer score", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (20.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    addAndMakeVisible (loadButton);
    addAndMakeVisible (scaffoldButton);
    addAndMakeVisible (exportButton);

    for (auto* button : { &pitchBtn, &dynamicsBtn, &materialsBtn, &measuresBtn,
                          &massesBtn, &sectionsBtn, &densityBtn, &phrasesBtn,
                          &noteNamesBtn, &techniquesBtn, &tupletsBtn, &staffBtn })
    {
        button->setClickingTogglesState (true);
        addAndMakeVisible (*button);
    }
    pitchBtn.setToggleState (true, juce::dontSendNotification);
    dynamicsBtn.setToggleState (true, juce::dontSendNotification);
    materialsBtn.setToggleState (true, juce::dontSendNotification);
    measuresBtn.setToggleState (true, juce::dontSendNotification);
    massesBtn.setToggleState (true, juce::dontSendNotification);
    sectionsBtn.setToggleState (true, juce::dontSendNotification);
    densityBtn.setToggleState (false, juce::dontSendNotification);
    phrasesBtn.setToggleState (true, juce::dontSendNotification);
    noteNamesBtn.setToggleState (true, juce::dontSendNotification);
    techniquesBtn.setToggleState (true, juce::dontSendNotification);
    tupletsBtn.setToggleState (false, juce::dontSendNotification);
    staffBtn.setToggleState (false, juce::dontSendNotification);

    pitchBtn.onClick = [this] { scoreView.setShowPitch (pitchBtn.getToggleState()); };
    dynamicsBtn.onClick = [this] { scoreView.setShowDynamics (dynamicsBtn.getToggleState()); };
    materialsBtn.onClick = [this] { scoreView.setShowMaterials (materialsBtn.getToggleState()); };
    measuresBtn.onClick = [this] { scoreView.setShowMeasures (measuresBtn.getToggleState()); };
    massesBtn.onClick = [this] { scoreView.setShowMasses (massesBtn.getToggleState()); };
    sectionsBtn.onClick = [this] { scoreView.setShowSections (sectionsBtn.getToggleState()); };
    densityBtn.onClick = [this] { scoreView.setShowDensity (densityBtn.getToggleState()); };
    phrasesBtn.onClick = [this] { scoreView.setShowPhrases (phrasesBtn.getToggleState()); };
    noteNamesBtn.onClick = [this] { scoreView.setShowNoteNames (noteNamesBtn.getToggleState()); };
    techniquesBtn.onClick = [this] { scoreView.setShowTechniques (techniquesBtn.getToggleState()); };
    tupletsBtn.onClick = [this] { scoreView.setShowTuplets (tupletsBtn.getToggleState()); };
    staffBtn.onClick = [this] { scoreView.setShowStaff (staffBtn.getToggleState()); };

    voiceFilterBox.addItem ("All voices", 1);
    voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
    voiceFilterBox.onChange = [this]
    {
        const int id = voiceFilterBox.getSelectedId();
        int voice = -1;
        if (id >= 2 && id - 2 < (int) filterVoices.size())
            voice = filterVoices[(size_t) (id - 2)];
        scoreView.setVoiceFilter (voice);
    };
    addAndMakeVisible (voiceFilterBox);

    status.setFont (juce::Font (juce::FontOptions (13.0f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setText ("Load a composition to see its score.", juce::dontSendNotification);
    addAndMakeVisible (status);

    addAndMakeVisible (scoreView);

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

    exportButton.onClick = [this]
    {
        if (! hasComposition)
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
                if (file == juce::File())
                    return;
                const auto exported = guerrero::exportCompositionMusicXml (composition);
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
}

void CompositionLabComponent::loadDocument (const juce::File& file)
{
    guerrero::Composition loaded;
    juce::String error;
    if (! loadDocumentFile (file, loaded, error))
    {
        status.setText ("Could not load " + file.getFileName() + ": " + error,
                        juce::dontSendNotification);
        return;
    }

    composition = std::move (loaded);
    hasComposition = true;
    scoreView.setComposition (&composition);
    refreshVoiceFilter();
    status.setText ("Loaded " + file.getFileName() + ": "
                        + juce::String ((int) composition.events.size()) + " events, "
                        + juce::String ((int) composition.masses.size()) + " masses, "
                        + juce::String ((int) composition.sections.size()) + " sections",
                    juce::dontSendNotification);
}

void CompositionLabComponent::refreshVoiceFilter()
{
    filterVoices.clear();
    voiceFilterBox.clear (juce::dontSendNotification);
    voiceFilterBox.addItem ("All voices", 1);

    std::set<int> voices;
    for (const auto& event : composition.events)
        voices.insert ((int) event.voiceId);
    for (const int voice : voices)
    {
        filterVoices.push_back (voice);
        voiceFilterBox.addItem ("Voice " + juce::String (voice),
                                2 + (int) filterVoices.size() - 1);
    }

    voiceFilterBox.setSelectedId (1, juce::dontSendNotification);
    scoreView.setVoiceFilter (-1);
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
        status.setText ("Scaffold generator: "
                            + juce::String ((int) result.material.events.size())
                            + " events, hash "
                            + juce::String ((juce::int64) result.provenance.outputHash),
                        juce::dontSendNotification);
    else
        status.setText ("Scaffold generator failed: " + juce::String (result.error),
                        juce::dontSendNotification);
}

void CompositionLabComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void CompositionLabComponent::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (26));
    area.removeFromTop (4);

    auto top = area.removeFromTop (28);
    loadButton.setBounds (top.removeFromLeft (150).reduced (0, 1));
    top.removeFromLeft (6);
    scaffoldButton.setBounds (top.removeFromLeft (180).reduced (0, 1));
    top.removeFromLeft (6);
    exportButton.setBounds (top.removeFromLeft (150).reduced (0, 1));
    top.removeFromLeft (6);
    voiceFilterBox.setBounds (top.removeFromLeft (130).reduced (0, 1));
    top.removeFromLeft (8);
    status.setBounds (top);

    area.removeFromTop (6);
    auto layers = area.removeFromTop (22);
    pitchBtn.setBounds (layers.removeFromLeft (60));
    dynamicsBtn.setBounds (layers.removeFromLeft (82));
    materialsBtn.setBounds (layers.removeFromLeft (82));
    measuresBtn.setBounds (layers.removeFromLeft (82));
    massesBtn.setBounds (layers.removeFromLeft (72));
    sectionsBtn.setBounds (layers.removeFromLeft (76));

    area.removeFromTop (2);
    auto layers2 = area.removeFromTop (22);
    densityBtn.setBounds (layers2.removeFromLeft (72));
    phrasesBtn.setBounds (layers2.removeFromLeft (72));
    noteNamesBtn.setBounds (layers2.removeFromLeft (90));
    techniquesBtn.setBounds (layers2.removeFromLeft (90));
    tupletsBtn.setBounds (layers2.removeFromLeft (72));
    staffBtn.setBounds (layers2.removeFromLeft (60));

    area.removeFromTop (6);
    scoreView.setBounds (area);
    juce::ignoreUnused (hasComposition);
}
