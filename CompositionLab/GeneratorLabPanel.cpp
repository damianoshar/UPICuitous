#include "GeneratorLabPanel.h"

#include "ImageDecode.h"

#include <algorithm>
#include <cmath>

namespace {

struct ParamMeta
{
    juce::String label;
    juce::String unit;
};

ParamMeta paramMeta (const std::string& key)
{
    if (key == "lowPitch") return {"Low pitch", "q.t."};
    if (key == "highPitch") return {"High pitch", "q.t."};
    if (key == "startBeat") return {"Start beat", "beats"};
    if (key == "durationBeats") return {"Duration", "beats"};
    if (key == "iterations") return {"Iterations", ""};
    if (key == "count") return {"Count", ""};
    if (key == "vertices") return {"Vertices", ""};
    if (key == "contractor") return {"Contractor", ""};
    if (key == "rotationDegrees") return {"Rotation", "deg"};
    if (key == "angleDegrees") return {"Angle", "deg"};
    if (key == "stepLength") return {"Step length", ""};
    if (key == "threshold") return {"Threshold", ""};
    if (key == "columns") return {"Columns", ""};
    if (key == "rows") return {"Rows", ""};
    if (key == "voice") return {"Voice", ""};
    if (key == "material") return {"Material", ""};
    if (key == "dynamics") return {"Dynamics", "0..1"};
    if (key == "steps") return {"Steps", ""};
    if (key == "levels") return {"Levels", ""};
    if (key == "minPoints") return {"Min points", ""};
    if (key == "m00") return {"Matrix m00", ""};
    if (key == "m01") return {"Matrix m01", ""};
    if (key == "m10") return {"Matrix m10", ""};
    if (key == "m11") return {"Matrix m11", ""};
    return {juce::String (key), ""};
}

} // anonymous namespace

GeneratorLabPanel::GeneratorLabPanel()
{
    registry = guerrero::generator::GeneratorRegistry::builtins();

    previewScheduler.onUpdating = [this]
    {
        status.setText ("Preview updating...", juce::dontSendNotification);
    };
    previewScheduler.onPreview = [this] { refreshPreviewNow(); };

    title.setText ("Generator lab", juce::dontSendNotification);
    title.setFont (juce::Font (juce::FontOptions (16.0f)));
    title.setColour (juce::Label::textColourId,
                     compositionlab::ui::labTextColour());
    addAndMakeVisible (title);

    for (const auto& id : registry.ids())
        generatorField.addOption (id, (int) generatorField.getComboBox().getNumItems() + 1);
    if (generatorField.getComboBox().getNumItems() > 0)
        generatorField.setSelectedId (1);
    generatorField.onChange = [this] { rebuildForGenerator(); };
    addAndMakeVisible (generatorField);

    summary.setFont (juce::Font (juce::FontOptions (11.5f)));
    summary.setColour (juce::Label::textColourId,
                       compositionlab::ui::labDimTextColour());
    summary.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (summary);

    seedField.setCaptionWidth (40);
    seedField.setValue (12345.0);
    seedField.onValueChanged = [this]
    {
        if (autoPreview && ! suppressPreview)
            requestPreview();
    };
    addAndMakeVisible (seedField);

    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);

    runButton.onClick = [this] { previewScheduler.flush(); };
    sendButton.onClick = [this] { sendToDocument(); };
    clearButton.onClick = [this] { clearPreview(); };
    cancelButton.onClick = [this] { cancelPreview(); };
    addAndMakeVisible (runButton);
    addAndMakeVisible (sendButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (cancelButton);

    status.setFont (juce::Font (juce::FontOptions (11.5f)));
    status.setColour (juce::Label::textColourId,
                      compositionlab::ui::labDimTextColour());
    status.setJustificationType (juce::Justification::topLeft);
    status.setText ("Changing a value refreshes the preview; send it to the document when ready.",
                    juce::dontSendNotification);
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);

    rebuildForGenerator();
    previewScheduler.flush();
}

void GeneratorLabPanel::setComposition (guerrero::Composition* newComposition)
{
    composition = newComposition;
    discardPreview();
}

void GeneratorLabPanel::discardPreview()
{
    const bool pending = previewScheduler.isPending();
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    if (pending && status.getText().startsWith ("Preview updating"))
        status.setText ("Preview cancelled.", juce::dontSendNotification);
    if (hadPreview)
        notifyPreviewChanged();
}

void GeneratorLabPanel::notifyPreviewChanged()
{
    if (onPreviewChanged)
        onPreviewChanged();
}

void GeneratorLabPanel::requestPreview()
{
    previewValid = false;
    previewScheduler.request();
}

void GeneratorLabPanel::selectGenerator (const juce::String& id, bool flush)
{
    for (int i = 0; i < generatorField.getComboBox().getNumItems(); ++i)
    {
        if (generatorField.getComboBox().getItemText (i) == id)
        {
            generatorField.setSelectedId (i + 1, juce::dontSendNotification);
            rebuildForGenerator();
            if (flush)
                previewScheduler.flush();
            return;
        }
    }
}

bool GeneratorLabPanel::setParameterNumber (const std::string& key, double value,
                                            bool flush)
{
    for (auto& row : rows)
        if (row.key == key && row.number != nullptr)
        {
            row.number->setValue (value, true);
            if (flush)
                previewScheduler.flush();
            return true;
        }
    return false;
}

std::vector<std::string> GeneratorLabPanel::sliderStepProblems()
{
    std::vector<std::string> problems;
    const bool previousAuto = autoPreview;
    autoPreview = false;
    suppressPreview = true;
    const int previous = generatorField.getSelectedId();
    for (int i = 1; i <= generatorField.getComboBox().getNumItems(); ++i)
    {
        generatorField.setSelectedId (i, juce::dontSendNotification);
        rebuildForGenerator();
        for (const auto& row : rows)
            if (row.number != nullptr)
            {
                const double interval = row.number->getStep();
                if (! (interval > 0.0) || ! std::isfinite (interval))
                    problems.push_back (generatorField.getText().toStdString()
                                        + "/" + row.key);
            }
    }
    generatorField.setSelectedId (previous, juce::dontSendNotification);
    suppressPreview = false;
    autoPreview = previousAuto;
    rebuildForGenerator();
    if (autoPreview && ! suppressPreview)
        previewScheduler.flush();
    return problems;
}

const guerrero::generator::GeneratedMaterial* GeneratorLabPanel::preview() const
{
    return previewActive ? &previewResult.material : nullptr;
}

const std::vector<guerrero::MusicalEvent>* GeneratorLabPanel::previewEvents() const
{
    return previewActive ? &previewResult.material.events : nullptr;
}

std::string GeneratorLabPanel::selectedId() const
{
    return generatorField.getText().toStdString();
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

        const auto meta = paramMeta (spec.key);
        row.label = std::make_unique<juce::Label>();
        row.label->setText (meta.label, juce::dontSendNotification);
        row.label->setTooltip (juce::String (spec.description));
        row.label->setFont (juce::Font (juce::FontOptions (11.5f)));
        row.label->setColour (juce::Label::textColourId,
                              compositionlab::ui::labDimTextColour());
        content.addAndMakeVisible (*row.label);

        if (row.isText)
        {
            row.text = std::make_unique<juce::TextEditor>();
            row.text->setText (juce::String (spec.defaultText),
                               juce::dontSendNotification);
            row.text->setMultiLine (true, true);
            row.text->setReturnKeyStartsNewLine (true);
            row.text->setFont (juce::Font (juce::FontOptions (12.0f)));
            row.text->onFocusLost = [this]
            {
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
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
                                if (autoPreview && ! suppressPreview)
                                    requestPreview();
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
                            if (autoPreview && ! suppressPreview)
                                requestPreview();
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
            row.toggle->onClick = [this]
            {
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
            content.addAndMakeVisible (*row.toggle);
        }
        else
        {
            double interval = 1.0;
            int decimals = 0;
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
                decimals = interval >= 1.0 ? 0
                           : interval >= 0.1 ? 1
                           : interval >= 0.01 ? 2
                           : 3;
            }
            row.number = std::make_unique<compositionlab::ui::LabNumberField> (
                meta.label, spec.minimum, spec.maximum, interval, decimals,
                meta.unit);
            row.number->setCaptionWidth (122);
            row.number->setValue (spec.defaultValue);
            row.number->setTooltip (juce::String (spec.description));
            row.number->onValueChanged = [this]
            {
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
            content.addAndMakeVisible (*row.number);
        }

        rows.push_back (std::move (row));
    }

    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    notifyPreviewChanged();
    status.setText ("Parameters restored to their defaults.",
                    juce::dontSendNotification);
    resized();
    if (autoPreview && ! suppressPreview)
        requestPreview();
}

void GeneratorLabPanel::layoutRows()
{
    const int width = juce::jmax (120, content.getWidth());
    int y = 2;
    for (auto& row : rows)
    {
        const int height = row.isText ? 48 : 26;
        row.bounds = juce::Rectangle<int> (2, y, width - 4, height);
        if (row.label != nullptr)
            row.label->setBounds (row.bounds.getX(), row.bounds.getY(),
                                  118, juce::jmin (22, height));
        const auto control = juce::Rectangle<int> (row.bounds.getX() + 122,
                                                   row.bounds.getY(),
                                                   juce::jmax (40, width - 128),
                                                   height);
        if (row.number != nullptr)
            row.number->setBounds (control.withHeight (24));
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
    generatorField.setBounds (area.removeFromTop (26)
                                  .removeFromLeft (juce::jmin (
                                      area.getWidth(),
                                      generatorField.getPreferredWidth())));
    area.removeFromTop (4);
    summary.setBounds (area.removeFromTop (38));

    auto seedRow = area.removeFromTop (24);
    seedField.setBounds (seedRow.removeFromLeft (170));
    area.removeFromTop (4);

    status.setBounds (area.removeFromBottom (44));
    area.removeFromBottom (2);
    auto buttons = area.removeFromBottom (28);
    runButton.setBounds (buttons.removeFromLeft (116).reduced (0, 1));
    buttons.removeFromLeft (4);
    sendButton.setBounds (buttons.removeFromLeft (124).reduced (0, 1));
    buttons.removeFromLeft (4);
    clearButton.setBounds (buttons.removeFromLeft (96).reduced (0, 1));
    buttons.removeFromLeft (4);
    cancelButton.setBounds (buttons.removeFromLeft (80).reduced (0, 1));
    area.removeFromBottom (4);

    viewport.setBounds (area);
    content.setSize (juce::jmax (120, viewport.getMaximumVisibleWidth()),
                     content.getHeight());
    layoutRows();
}

void GeneratorLabPanel::paint (juce::Graphics& g)
{
    g.setColour (compositionlab::ui::labPanelColour());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (compositionlab::ui::labOutlineColour());
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f,
                            1.0f);
}

guerrero::generator::GeneratorParams GeneratorLabPanel::collectParams() const
{
    guerrero::generator::GeneratorParams params;
    using Param = guerrero::generator::GeneratorParam;

    for (const auto& row : rows)
    {
        if (row.number != nullptr)
        {
            if (row.isInteger)
                params[row.key] = Param::makeInteger (
                    static_cast<std::int64_t> (std::llround (row.number->getValue())));
            else
                params[row.key] = Param::makeNumber (row.number->getValue());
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

void GeneratorLabPanel::refreshPreviewNow()
{
    previewScheduler.cancel();
    const auto id = selectedId();
    if (id.empty())
        return;

    if (! seedField.commit())
    {
        previewValid = false;
        status.setText ("Preview failed: " + seedField.getValidationError(),
                        juce::dontSendNotification);
        return;
    }

    std::int64_t seed = static_cast<std::int64_t> (
        std::llround (seedField.getValue()));
    if (seed < 0)
        seed = 0;
    auto result = registry.run (id, collectParams(),
                                static_cast<std::uint64_t> (seed));

    if (! result.success)
    {
        // Keep the last valid preview visible while the edited parameters are
        // invalid; only the status reports the failure.
        previewValid = false;
        status.setText ("Preview failed: " + juce::String (result.error),
                        juce::dontSendNotification);
        return;
    }

    previewResult = std::move (result);
    previewActive = true;
    previewValid = true;
    status.setText ("Preview: "
                        + juce::String ((int) previewResult.material.events.size())
                        + " events, hash "
                        + juce::String (static_cast<juce::int64> (
                              previewResult.provenance.outputHash)),
                    juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::cancelPreview()
{
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::clearPreview()
{
    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    status.setText ("Preview cleared.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::sendToDocument()
{
    if (previewScheduler.isPending())
        refreshPreviewNow();
    if (! previewActive || ! previewValid || composition == nullptr)
    {
        status.setText (composition == nullptr
                            ? juce::String ("Run a preview with a document loaded first.")
                            : juce::String ("Preview refused: fix the parameters before sending."),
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
    previewActive = false;
    previewValid = false;
    previewResult = {};
    status.setText ("Added " + juce::String (added) + " events to the document.",
                    juce::dontSendNotification);
    notifyPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged ("Generate " + generatorField.getText());
}
