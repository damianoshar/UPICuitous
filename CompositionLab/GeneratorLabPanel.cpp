#include "GeneratorLabPanel.h"

#include "ImageDecode.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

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
    if (key == "lowHz") return {"Low pitch", "Hz"};
    if (key == "highHz") return {"High pitch", "Hz"};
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
    if (key == "mode") return {"Mode", ""};
    if (key == "axiom") return {"Axiom", ""};
    if (key == "rules") return {"Rules", ""};
    if (key == "graftA") return {"Graft A", ""};
    if (key == "graftB") return {"Graft B", ""};
    if (key == "graftC") return {"Graft C", ""};
    if (key == "graftD") return {"Graft D", ""};
    if (key == "iterationColour") return {"Iteration colour", ""};
    return {juce::String (key), ""};
}

struct MatrixPreset
{
    const char* name;
    double m00;
    double m01;
    double m10;
    double m11;
};

const std::vector<MatrixPreset>& matrixPresets()
{
    static const std::vector<MatrixPreset> presets = {
        {"Identity", 1.0, 0.0, 0.0, 1.0},
        {"Mirror horizontally", -1.0, 0.0, 0.0, 1.0},
        {"Mirror vertically", 1.0, 0.0, 0.0, -1.0},
        {"Rotate 180\xC2\xB0", -1.0, 0.0, 0.0, -1.0},
        {"Swap axes", 0.0, 1.0, 1.0, 0.0},
        {"Shrink 0.5", 0.5, 0.0, 0.0, 0.5}
    };
    return presets;
}

juce::StringArray splitListItems (const juce::String& text, char separator)
{
    juce::StringArray items;
    if (separator == '\0')
    {
        const auto trimmed = text.trim();
        if (trimmed.isNotEmpty())
            items.add (trimmed);
        return items;
    }
    const juce::String sep = juce::String::charToString (
        static_cast<juce::juce_wchar> (static_cast<unsigned char> (separator)));
    juce::StringArray tokens;
    tokens.addTokens (text, sep, "");
    for (const auto& token : tokens)
    {
        const auto trimmed = token.trim();
        if (trimmed.isNotEmpty())
            items.add (trimmed);
    }
    return items;
}

juce::String joinListItems (const juce::StringArray& items, char separator)
{
    if (separator == '\0')
        return items.joinIntoString ("");
    const juce::String sep = juce::String::charToString (
        static_cast<juce::juce_wchar> (static_cast<unsigned char> (separator)));
    return items.joinIntoString (sep);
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

    const auto& presets = matrixPresets();
    for (size_t i = 0; i < presets.size(); ++i)
        matrixPresetField.addOption (juce::String (presets[i].name), (int) i + 1);
    matrixPresetField.setCaptionWidth (118);
    matrixPresetField.onChange = [this]
    {
        const int id = matrixPresetField.getSelectedId();
        if (id > 0)
            applyMatrixPresetIndex (id - 1, false);
    };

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
        if (row.key == key)
        {
            if (row.number != nullptr)
            {
                row.number->setValue (value, true);
                if (flush)
                    previewScheduler.flush();
                return true;
            }
            if (row.isChoice && row.isInteger && row.choice != nullptr)
            {
                const auto target =
                    juce::String (static_cast<juce::int64> (std::llround (value)));
                for (size_t i = 0; i < row.choiceValues.size(); ++i)
                    if (juce::String (row.choiceValues[i]) == target)
                    {
                        row.choice->setSelectedId ((int) i + 1, true);
                        if (flush)
                            previewScheduler.flush();
                        return true;
                    }
                return false;
            }
        }
    return false;
}

bool GeneratorLabPanel::setParameterChoice (const std::string& key,
                                            const juce::String& valueOrLabel,
                                            bool flush)
{
    for (auto& row : rows)
        if (row.key == key && row.choice != nullptr)
        {
            for (size_t i = 0; i < row.choiceValues.size(); ++i)
            {
                const juce::String value (row.choiceValues[i]);
                const juce::String label =
                    row.choice->getComboBox().getItemText ((int) i);
                if (value == valueOrLabel || label == valueOrLabel)
                {
                    row.choice->setSelectedId ((int) i + 1);
                    if (autoPreview && ! suppressPreview)
                        requestPreview();
                    if (flush)
                        previewScheduler.flush();
                    return true;
                }
            }
            return false;
        }
    return false;
}

bool GeneratorLabPanel::setParameterList (const std::string& key,
                                          const juce::StringArray& items,
                                          bool flush)
{
    for (auto& row : rows)
        if (row.key == key && row.list != nullptr)
        {
            row.list->setItems (items);
            if (autoPreview && ! suppressPreview)
                requestPreview();
            if (flush)
                previewScheduler.flush();
            return true;
        }
    return false;
}

bool GeneratorLabPanel::setParameterText (const std::string& key,
                                          const juce::String& value,
                                          bool flush)
{
    for (auto& row : rows)
        if (row.key == key && row.text != nullptr)
        {
            row.text->setText (value, juce::dontSendNotification);
            if (autoPreview && ! suppressPreview)
                requestPreview();
            if (flush)
                previewScheduler.flush();
            return true;
        }
    return false;
}

bool GeneratorLabPanel::setParameterBoolean (const std::string& key, bool value,
                                             bool flush)
{
    for (auto& row : rows)
        if (row.key == key && row.toggle != nullptr)
        {
            row.toggle->setToggleState (value, juce::dontSendNotification);
            if (autoPreview && ! suppressPreview)
                requestPreview();
            if (flush)
                previewScheduler.flush();
            return true;
        }
    return false;
}

std::vector<std::string> GeneratorLabPanel::parameterKeysForTest() const
{
    std::vector<std::string> keys;
    keys.reserve (rows.size());
    for (const auto& row : rows)
        keys.push_back (row.key);
    return keys;
}

std::string GeneratorLabPanel::parameterControlKindForTest (
    const std::string& key) const
{
    for (const auto& row : rows)
        if (row.key == key)
        {
            if (row.number != nullptr) return "number";
            if (row.choice != nullptr) return "choice";
            if (row.list != nullptr) return "list";
            if (row.toggle != nullptr) return "boolean";
            if (row.text != nullptr) return "text";
        }
    return {};
}

double GeneratorLabPanel::getParameterNumberForTest (const std::string& key) const
{
    for (const auto& row : rows)
        if (row.key == key && row.number != nullptr)
            return row.number->getValue();
    return std::numeric_limits<double>::quiet_NaN();
}

juce::StringArray GeneratorLabPanel::getParameterListForTest (
    const std::string& key) const
{
    for (const auto& row : rows)
        if (row.key == key && row.list != nullptr)
            return row.list->getItems();
    return {};
}

juce::String GeneratorLabPanel::getParameterUnitForTest (
    const std::string& key) const
{
    for (const auto& row : rows)
        if (row.key == key)
            return row.number != nullptr ? row.number->getUnit() : row.unit;
    return {};
}

juce::String GeneratorLabPanel::getParameterChoiceTextForTest (
    const std::string& key) const
{
    for (const auto& row : rows)
        if (row.key == key && row.choice != nullptr)
            return row.choice->getText();
    return {};
}

int GeneratorLabPanel::getMatrixPresetCountForTest() const
{
    if (selectedId() != "bezier-contour")
        return 0;
    return (int) matrixPresets().size();
}

juce::String GeneratorLabPanel::getMatrixPresetTextForTest() const
{
    if (selectedId() != "bezier-contour")
        return {};
    return matrixPresetField.getText();
}

bool GeneratorLabPanel::applyMatrixPresetForTest (const juce::String& presetText)
{
    if (selectedId() != "bezier-contour")
        return false;
    const auto& presets = matrixPresets();
    for (size_t i = 0; i < presets.size(); ++i)
        if (presetText == juce::String (presets[i].name))
        {
            applyMatrixPresetIndex ((int) i, true);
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
    matrixPresetField.setVisible (false);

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
    const bool bezier = descriptor.id == "bezier-contour";

    for (const auto& spec : descriptor.params)
    {
        using Kind = guerrero::generator::GeneratorParam::Kind;
        ParamRow row;
        row.key = spec.key;
        row.isText = spec.kind == Kind::Text;
        row.isBoolean = spec.kind == Kind::Boolean;
        row.isInteger = spec.kind == Kind::Integer;
        row.isChoice = ! spec.choices.empty();
        row.isList = spec.isList && ! row.isChoice && spec.kind == Kind::Text;
        row.isPitch = spec.pitch;
        row.isMatrix = bezier
                       && (spec.key == "m00" || spec.key == "m01"
                           || spec.key == "m10" || spec.key == "m11");
        row.listSeparator = spec.listSeparator;

        const auto fallback = paramMeta (spec.key);
        ParamMeta meta;
        meta.label = spec.label.empty() ? fallback.label
                                        : juce::String (spec.label);
        meta.unit = spec.unit.empty() ? fallback.unit
                                      : juce::String (spec.unit);
        row.unit = meta.unit;

        row.label = std::make_unique<juce::Label>();
        row.label->setText (meta.label, juce::dontSendNotification);
        row.label->setTooltip (juce::String (spec.description));
        row.label->setFont (juce::Font (juce::FontOptions (11.5f)));
        row.label->setColour (juce::Label::textColourId,
                              compositionlab::ui::labDimTextColour());
        content.addAndMakeVisible (*row.label);
        row.label->setVisible (! row.isMatrix);

        if (row.isChoice)
        {
            row.choice = std::make_unique<compositionlab::ui::LabChoiceField>();
            for (const auto& choice : spec.choices)
            {
                const juce::String label =
                    choice.label.empty() ? juce::String (choice.value)
                                         : juce::String (choice.label);
                row.choiceValues.push_back (choice.value);
                row.choice->addOption (label, (int) row.choiceValues.size());
            }
            const juce::String defaultChoice =
                spec.kind == Kind::Integer
                    ? juce::String (static_cast<juce::int64> (
                          std::llround (spec.defaultValue)))
                    : juce::String (spec.defaultText);
            int selected = 0;
            for (size_t i = 0; i < row.choiceValues.size(); ++i)
            {
                if (juce::String (row.choiceValues[i]) == defaultChoice
                    || row.choice->getComboBox().getItemText ((int) i)
                           == defaultChoice)
                {
                    selected = (int) i;
                    break;
                }
            }
            if (! row.choiceValues.empty())
                row.choice->setSelectedId (selected + 1);
            row.choice->setTooltip (juce::String (spec.description));
            row.choice->onChange = [this]
            {
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
            content.addAndMakeVisible (*row.choice);
        }
        else if (row.isList)
        {
            row.list = std::make_unique<compositionlab::ui::LabListField>();
            row.list->setInputRestrictions (200, "");
            row.list->setTooltip (juce::String (spec.description));
            if (spec.key == "rules")
            {
                row.list->setValidator (
                    [] (const juce::String& item) -> juce::String
                    {
                        const auto trimmed = item.trim();
                        const juce::juce_wchar first =
                            trimmed.isNotEmpty() ? trimmed[0] : 0;
                        const bool letter =
                            (first >= 'A' && first <= 'Z')
                            || (first >= 'a' && first <= 'z');
                        if (trimmed.length() < 3 || trimmed[1] != '='
                            || ! letter)
                            return "A rule must be L=production.";
                        return {};
                    });
            }
            row.list->setItems (
                splitListItems (juce::String (spec.defaultText),
                                row.listSeparator));
            row.list->onItemsChanged = [this]
            {
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
            content.addAndMakeVisible (*row.list);
        }
        else if (row.isText)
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
            const juce::String caption =
                row.isMatrix ? juce::String (spec.key) : juce::String();
            row.number = std::make_unique<compositionlab::ui::LabNumberField> (
                caption, spec.minimum, spec.maximum, interval, decimals,
                meta.unit);
            row.number->setCaptionWidth (row.isMatrix ? 42 : 0);
            row.number->setValue (spec.defaultValue);
            row.number->setTooltip (juce::String (spec.description));
            const juce::String baseUnit =
                meta.unit.isNotEmpty() ? meta.unit : juce::String ("q.t.");
            if (row.isPitch)
            {
                row.number->setUnit (
                    baseUnit + " ("
                    + compositionlab::ui::quarterToneNoteName (
                        (int) std::llround (row.number->getValue()))
                    + ")");
                row.number->setUnitWidth (90);
            }
            auto* field = row.number.get();
            const bool pitch = row.isPitch;
            const bool matrix = row.isMatrix;
            row.number->onValueChanged = [this, field, pitch, matrix, baseUnit]
            {
                if (pitch)
                    field->setUnit (baseUnit + " ("
                        + compositionlab::ui::quarterToneNoteName (
                            (int) std::llround (field->getValue()))
                        + ")");
                if (matrix)
                    syncMatrixPreset();
                if (autoPreview && ! suppressPreview)
                    requestPreview();
            };
            content.addAndMakeVisible (*row.number);
        }

        rows.push_back (std::move (row));
    }

    if (bezier)
    {
        content.addAndMakeVisible (matrixPresetField);
        matrixPresetField.setVisible (true);
    }
    syncMatrixPreset();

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

void GeneratorLabPanel::syncMatrixPreset()
{
    double values[4] = {0.0, 0.0, 0.0, 0.0};
    const char* keys[4] = {"m00", "m01", "m10", "m11"};
    bool haveAll = true;
    for (int i = 0; i < 4; ++i)
    {
        bool found = false;
        for (const auto& row : rows)
            if (row.key == keys[i] && row.number != nullptr)
            {
                values[i] = row.number->getValue();
                found = true;
                break;
            }
        if (! found)
            haveAll = false;
    }
    int selected = 0;
    if (haveAll)
    {
        const auto& presets = matrixPresets();
        for (size_t i = 0; i < presets.size(); ++i)
        {
            const auto& p = presets[i];
            if (std::abs (values[0] - p.m00) < 1e-9
                && std::abs (values[1] - p.m01) < 1e-9
                && std::abs (values[2] - p.m10) < 1e-9
                && std::abs (values[3] - p.m11) < 1e-9)
            {
                selected = (int) i + 1;
                break;
            }
        }
    }
    matrixPresetField.setSelectedId (selected);
}

void GeneratorLabPanel::applyMatrixPresetIndex (int index, bool flush)
{
    const auto& presets = matrixPresets();
    if (index < 0 || index >= (int) presets.size())
        return;
    const auto& preset = presets[(size_t) index];
    const double values[4] = {preset.m00, preset.m01, preset.m10, preset.m11};
    const char* keys[4] = {"m00", "m01", "m10", "m11"};
    for (int i = 0; i < 4; ++i)
        for (auto& row : rows)
            if (row.key == keys[i] && row.number != nullptr)
            {
                row.number->setValue (values[i]);
                break;
            }
    syncMatrixPreset();
    if (autoPreview && ! suppressPreview)
        previewScheduler.request();
    if (flush)
        previewScheduler.flush();
}

void GeneratorLabPanel::layoutRows()
{
    const int width = juce::jmax (120, content.getWidth());
    int y = 2;
    int matrixPlaced = 0;
    for (auto& row : rows)
    {
        if (row.isMatrix)
        {
            if (matrixPlaced == 0)
            {
                matrixPresetField.setBounds (2, y, width - 4, 24);
                y += 26;
            }
            const int gap = 4;
            const int cellWidth =
                juce::jmax (60, (width - 8 - gap) / 2);
            const int col = matrixPlaced % 2;
            const int gridRow = matrixPlaced / 2;
            const int cellX = 2 + col * (cellWidth + gap);
            const int cellY = y + gridRow * 28;
            row.bounds = juce::Rectangle<int> (cellX, cellY, cellWidth, 26);
            if (row.number != nullptr)
                row.number->setBounds (row.bounds);
            if (row.label != nullptr)
                row.label->setBounds ({});
            ++matrixPlaced;
            if (matrixPlaced == 4)
                y += 2 * 28 + 2;
            continue;
        }

        const int height = row.list != nullptr
                               ? 132
                               : (row.text != nullptr ? 48 : 26);
        row.bounds = juce::Rectangle<int> (2, y, width - 4, height);
        if (row.list != nullptr)
        {
            if (row.label != nullptr)
                row.label->setBounds (row.bounds.getX(), row.bounds.getY(),
                                      row.bounds.getWidth(), 16);
            row.list->setBounds (row.bounds.getX(), row.bounds.getY() + 18,
                                 row.bounds.getWidth(), height - 18);
            y += height + 4;
            continue;
        }
        if (row.label != nullptr)
            row.label->setBounds (row.bounds.getX(), row.bounds.getY(),
                                  118, juce::jmin (22, height));
        const auto control = juce::Rectangle<int> (
            row.bounds.getX() + 122, row.bounds.getY(),
            juce::jmax (40, width - 128), height);
        if (row.number != nullptr)
            row.number->setBounds (control.withHeight (24));
        if (row.choice != nullptr)
            row.choice->setBounds (control.withHeight (24));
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
        else if (row.choice != nullptr)
        {
            const int id = row.choice->getSelectedId();
            const size_t index = id > 0 ? (size_t) (id - 1) : 0;
            const std::string value =
                index < row.choiceValues.size() ? row.choiceValues[index]
                                                : std::string();
            if (row.isInteger)
                params[row.key] = Param::makeInteger (
                    std::strtoll (value.c_str(), nullptr, 10));
            else
                params[row.key] = Param::makeText (value);
        }
        else if (row.list != nullptr)
        {
            params[row.key] = Param::makeText (
                joinListItems (row.list->getItems(), row.listSeparator)
                    .toStdString());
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
