#include "GeneratorLabPanel.h"

#include "ImageDecode.h"

#include <algorithm>
#include <cmath>

GeneratorLabPanel::GeneratorLabPanel()
{
    registry = guerrero::generator::GeneratorRegistry::builtins();

    title.setText ("Generator lab", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (title);

    for (const auto& id : registry.ids())
        generatorBox.addItem (id, (int) generatorBox.getNumItems() + 1);
    if (generatorBox.getNumItems() > 0)
        generatorBox.setSelectedId (1, juce::dontSendNotification);
    generatorBox.onChange = [this] { rebuildForGenerator(); };
    addAndMakeVisible (generatorBox);

    summary.setFont (juce::Font (juce::FontOptions (11.5f)));
    summary.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    summary.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (summary);

    seedLabel.setText ("Seed", juce::dontSendNotification);
    seedLabel.setFont (juce::Font (juce::FontOptions (12.0f)));
    seedLabel.setColour (juce::Label::textColourId, juce::Colour (0xffb8bdc8));
    addAndMakeVisible (seedLabel);

    seedEditor.setText ("12345", juce::dontSendNotification);
    seedEditor.setInputRestrictions (20, "0123456789");
    seedEditor.setFont (juce::Font (juce::FontOptions (12.0f)));
    addAndMakeVisible (seedEditor);

    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);

    runButton.onClick = [this] { runPreview(); };
    sendButton.onClick = [this] { sendToDocument(); };
    clearButton.onClick = [this] { clearPreview(); };
    addAndMakeVisible (runButton);
    addAndMakeVisible (sendButton);
    addAndMakeVisible (clearButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId, juce::Colour (0xffc8ccd6));
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Run a preview, then send it to the document.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    rebuildForGenerator();
}

void GeneratorLabPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
}

void GeneratorLabPanel::selectGenerator (const juce::String& id)
{
    for (int i = 1; i <= generatorBox.getNumItems(); ++i)
    {
        if (generatorBox.getItemText (i - 1) == id)
        {
            generatorBox.setSelectedId (i, juce::dontSendNotification);
            rebuildForGenerator();
            return;
        }
    }
}

std::vector<std::string> GeneratorLabPanel::sliderStepProblems()
{
    std::vector<std::string> problems;
    const int previous = generatorBox.getSelectedId();
    for (int i = 1; i <= generatorBox.getNumItems(); ++i)
    {
        generatorBox.setSelectedId (i, juce::dontSendNotification);
        rebuildForGenerator();
        for (const auto& row : rows)
            if (row.slider != nullptr)
            {
                const double interval = row.slider->getInterval();
                if (! (interval > 0.0) || ! std::isfinite (interval))
                    problems.push_back (generatorBox.getText().toStdString()
                                        + "/" + row.key);
            }
    }
    generatorBox.setSelectedId (previous, juce::dontSendNotification);
    rebuildForGenerator();
    return problems;
}

const guerrero::generator::GeneratedMaterial* GeneratorLabPanel::preview() const
{
    return hasPreview ? &previewResult.material : nullptr;
}

const std::vector<guerrero::MusicalEvent>* GeneratorLabPanel::previewEvents() const
{
    return hasPreview ? &previewResult.material.events : nullptr;
}

std::string GeneratorLabPanel::selectedId() const
{
    return generatorBox.getText().toStdString();
}

void GeneratorLabPanel::rebuildForGenerator()
{
    rows.clear();
    content.removeAllChildren();

    const auto* generator = registry.find (selectedId());
    if (generator == nullptr)
    {
        summary.setText ("No generator selected.", juce::dontSendNotification);
        resized();
        return;
    }

    const auto descriptor = generator->describe();
    summary.setText (juce::String (descriptor.id) + " v"
                         + juce::String ((int) descriptor.version)
                         + ": " + juce::String (descriptor.summary),
                     juce::dontSendNotification);

    for (const auto& spec : descriptor.params)
    {
        ParamRow row;
        row.key = spec.key;
        row.isText = spec.kind == guerrero::generator::GeneratorParam::Kind::Text;
        row.isBoolean =
            spec.kind == guerrero::generator::GeneratorParam::Kind::Boolean;
        row.isInteger =
            spec.kind == guerrero::generator::GeneratorParam::Kind::Integer;

        row.label = std::make_unique<juce::Label>();
        row.label->setText (juce::String (spec.key), juce::dontSendNotification);
        row.label->setTooltip (juce::String (spec.description));
        row.label->setFont (juce::Font (juce::FontOptions (11.5f)));
        row.label->setColour (juce::Label::textColourId,
                              juce::Colour (0xffb8bdc8));
        content.addAndMakeVisible (*row.label);

        if (row.isText)
        {
            row.text = std::make_unique<juce::TextEditor>();
            row.text->setText (juce::String (spec.defaultText),
                               juce::dontSendNotification);
            row.text->setMultiLine (true, true);
            row.text->setReturnKeyStartsNewLine (true);
            row.text->setFont (juce::Font (juce::FontOptions (12.0f)));
            content.addAndMakeVisible (*row.text);

            if (spec.key == "path")
            {
                row.browse = std::make_unique<juce::TextButton> ("Load image...");
                row.browse->setTooltip ("Choose PGM, PNG, JPEG or BMP");
                juce::Component::SafePointer<juce::TextEditor> target (row.text.get());
                row.browse->onClick = [this, target]
                {
                    fileChooser = std::make_unique<juce::FileChooser> (
                        "Load an image", juce::File(),
                        "*.pgm;*.png;*.jpg;*.jpeg;*.bmp");
                    fileChooser->launchAsync (
                        juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectFiles,
                        [this, target] (const juce::FileChooser& chooser)
                        {
                            const auto file = chooser.getResult();
                            if (target == nullptr || ! file.existsAsFile())
                                return;
                            if (file.hasFileExtension ("pgm"))
                            {
                                target->setText (file.getFullPathName(),
                                                 juce::dontSendNotification);
                                return;
                            }
                            const auto pgm = juce::File::getSpecialLocation (
                                                 juce::File::tempDirectory)
                                                 .getChildFile (
                                                     "compositionlab-image.pgm");
                            juce::String error;
                            if (! compositionlab::decodeImageToPgm (
                                    file, pgm, error))
                            {
                                status.setText ("Image decode failed: " + error,
                                                juce::dontSendNotification);
                                return;
                            }
                            target->setText (pgm.getFullPathName(),
                                             juce::dontSendNotification);
                            status.setText ("Decoded " + file.getFileName()
                                                + " to a PGM.",
                                            juce::dontSendNotification);
                        });
                };
                content.addAndMakeVisible (*row.browse);
            }
        }
        else if (row.isBoolean)
        {
            row.toggle = std::make_unique<juce::ToggleButton>();
            row.toggle->setToggleState (spec.defaultBoolean,
                                        juce::dontSendNotification);
            content.addAndMakeVisible (*row.toggle);
        }
        else
        {
            row.slider = std::make_unique<juce::Slider>();
            row.slider->setSliderStyle (juce::Slider::IncDecButtons);
            row.slider->setTextBoxStyle (juce::Slider::TextBoxLeft, false,
                                         72, 20);
            // A zero interval makes the IncDec buttons move by zero; choose a
            // step from the parameter's magnitude and range instead.
            double interval = 1.0;
            if (! row.isInteger)
            {
                const double magnitude =
                    std::max (std::abs (spec.defaultValue), 0.001);
                interval = spec.defaultValue == 0.0
                               ? 0.1
                               : std::pow (10.0,
                                           std::floor (std::log10 (magnitude)) - 1.0);
                interval = std::clamp (interval, 0.001, 100.0);
                const double span = spec.maximum - spec.minimum;
                if (span > 0.0)
                    interval = std::min (interval,
                                         std::max (0.001, span / 10.0));
            }
            row.slider->setRange (spec.minimum, spec.maximum, interval);
            row.slider->setValue (spec.defaultValue, juce::dontSendNotification);
            row.slider->setTooltip (juce::String (spec.description));
            content.addAndMakeVisible (*row.slider);
        }

        rows.push_back (std::move (row));
    }

    hasPreview = false;
    previewResult = {};
    if (onPreviewChanged)
        onPreviewChanged();
    status.setText ("Parameters restored to their defaults.",
                    juce::dontSendNotification);
    resized();
}

void GeneratorLabPanel::layoutRows()
{
    const int width = juce::jmax (120, content.getWidth());
    int y = 2;
    for (auto& row : rows)
    {
        const int height = row.isText ? 48 : 24;
        row.bounds = juce::Rectangle<int> (2, y, width - 4, height);
        if (row.label != nullptr)
            row.label->setBounds (row.bounds.getX(), row.bounds.getY(),
                                  118, juce::jmin (22, height));
        const auto control = juce::Rectangle<int> (row.bounds.getX() + 122,
                                                   row.bounds.getY(),
                                                   juce::jmax (40, width - 128),
                                                   height);
        if (row.slider != nullptr)
            row.slider->setBounds (control.withHeight (22));
        if (row.text != nullptr)
        {
            auto textArea = control;
            if (row.browse != nullptr)
                row.browse->setBounds (textArea.removeFromRight (70)
                                           .withHeight (22));
            row.text->setBounds (textArea);
        }
        if (row.toggle != nullptr)
            row.toggle->setBounds (control.withHeight (22));
        y += height + 4;
    }
    content.setSize (width, y + 4);
}

void GeneratorLabPanel::resized()
{
    auto area = getLocalBounds().reduced (8);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);
    generatorBox.setBounds (area.removeFromTop (26));
    area.removeFromTop (4);
    summary.setBounds (area.removeFromTop (38));

    auto seedRow = area.removeFromTop (24);
    seedLabel.setBounds (seedRow.removeFromLeft (40));
    seedEditor.setBounds (seedRow.removeFromLeft (90).reduced (0, 2));
    area.removeFromTop (4);

    status.setBounds (area.removeFromBottom (44));
    area.removeFromBottom (2);
    auto buttons = area.removeFromBottom (28);
    runButton.setBounds (buttons.removeFromLeft (96).reduced (0, 1));
    buttons.removeFromLeft (4);
    sendButton.setBounds (buttons.removeFromLeft (124).reduced (0, 1));
    buttons.removeFromLeft (4);
    clearButton.setBounds (buttons.removeFromLeft (96).reduced (0, 1));
    area.removeFromBottom (4);

    viewport.setBounds (area);
    content.setSize (juce::jmax (120, viewport.getMaximumVisibleWidth()),
                     content.getHeight());
    layoutRows();
}

void GeneratorLabPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1b1d24));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (juce::Colour (0xff2a2c36));
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}

guerrero::generator::GeneratorParams GeneratorLabPanel::collectParams() const
{
    guerrero::generator::GeneratorParams params;
    using Param = guerrero::generator::GeneratorParam;

    for (const auto& row : rows)
    {
        if (row.slider != nullptr)
        {
            if (row.isInteger)
                params[row.key] = Param::makeInteger (
                    static_cast<std::int64_t> (std::llround (row.slider->getValue())));
            else
                params[row.key] = Param::makeNumber (row.slider->getValue());
        }
        else if (row.text != nullptr)
        {
            params[row.key] = Param::makeText (row.text->getText().toStdString());
        }
        else if (row.toggle != nullptr)
        {
            params[row.key] =
                Param::makeBoolean (row.toggle->getToggleState());
        }
    }
    return params;
}

void GeneratorLabPanel::runPreview()
{
    const auto id = selectedId();
    if (id.empty())
        return;

    std::int64_t seed = seedEditor.getText().trim().getLargeIntValue();
    if (seed < 0)
        seed = 0;
    previewResult = registry.run (id, collectParams(),
                                  static_cast<std::uint64_t> (seed));
    hasPreview = previewResult.success;

    if (! hasPreview)
    {
        status.setText ("Preview failed: " + juce::String (previewResult.error),
                        juce::dontSendNotification);
    }
    else
    {
        status.setText ("Preview: "
                            + juce::String ((int) previewResult.material.events.size())
                            + " events, hash "
                            + juce::String (static_cast<juce::int64> (
                                  previewResult.provenance.outputHash)),
                        juce::dontSendNotification);
    }
    if (onPreviewChanged)
        onPreviewChanged();
}

void GeneratorLabPanel::clearPreview()
{
    hasPreview = false;
    previewResult = {};
    status.setText ("Preview cleared.", juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
}

void GeneratorLabPanel::sendToDocument()
{
    if (! hasPreview || composition == nullptr)
    {
        status.setText ("Run a preview with a document loaded first.",
                        juce::dontSendNotification);
        return;
    }

    guerrero::EventId nextId = 1;
    for (const auto& event : composition->events)
        nextId = std::max (nextId, event.id + 1);
    for (const auto& event : composition->secondLayer)
        nextId = std::max (nextId, event.id + 1);

    int added = 0;
    for (auto event : previewResult.material.events)
    {
        event.id = nextId++;
        composition->events.push_back (std::move (event));
        ++added;
    }

    // The preview has been applied: clear it so the pink outline does not
    // stay on the score as a misleading duplicate of the document events.
    hasPreview = false;
    previewResult = {};
    status.setText ("Added " + juce::String (added) + " events to the document.",
                    juce::dontSendNotification);
    if (onPreviewChanged)
        onPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Generate " + generatorBox.getText());
}