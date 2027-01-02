#include "PointPathEditor.h"
#include "GeneratorLabPanel.h"
#include "Station3DView.h"
#include "StationObject.h"
#include "guerrero/core/PieceLimits.h"

#include "ImageDecode.h"
#include "ScoreColours.h"
#include "guerrero/geometry/PointCloudIO.h"
#include "guerrero/generator/ExpandedElementSpectra.h"
#include "guerrero/image/Pgm.h"

#include <algorithm>
#include <bitset>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>
#include <utility>

FractalCursor FractalCursor::at (juce::Point<int> p, juce::Rectangle<int> bounds,
                                 const guerrero::generator::FractalWorkMatrix& matrix)
{
    // Campos cursor units are independent of the sampled score grid.
    const auto offset = [] (int pixel, int size)
    {
        if (size <= 1)
            return 0;
        return juce::roundToInt (500.0 * juce::jlimit (0, size - 1, pixel) / (size - 1)) - 250;
    };
    const int x = offset (p.x - bounds.getX(), bounds.getWidth());
    const int y = offset (bounds.getBottom() - 1 - p.y, bounds.getHeight());
    return {{x, y}, {matrix.centreX + x * matrix.span / 500.0,
                     matrix.centreY + y * matrix.verticalSpan / 500.0}};
}

namespace {

struct ParamMeta
{
    juce::String label;
    juce::String unit;
};

constexpr std::array<const char*, 4> graftKeys {"graftA", "graftB", "graftC", "graftD"};

juce::String graftLabel (const juce::String& text)
{
    if (! text.startsWith ("score:"))
        return text;
    const auto info = guerrero::generator::LSystemGenerator::inspectScoreGraft (text.toStdString());
    if (info.tones == 0)
        return "Invalid score graft";
    return juce::String ("Score / ") + juce::String ((int) info.tones) + (info.tones == 1 ? " tone / " : " tones / ")
        + juce::String ((int) info.voices) + (info.voices == 1 ? " voice" : " voices");
}

juce::StringArray camposRgbSwatches()
{
    juce::StringArray rows;
    for (int id = 1; id <= compositionlab::kCamposMaterialCount; ++id)
    {
        const auto colour = compositionlab::materialColour (id);
        rows.add (juce::String (id) + "," + juce::String ((int) colour.getRed())
                  + "," + juce::String ((int) colour.getGreen()) + "," + juce::String ((int) colour.getBlue()));
    }
    return rows;
}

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
    if (key == "iterationAngleDegrees") return {"Angle growth per iteration", "deg"};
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

struct FractalViewport
{
    std::string mode;
    double x, y, span, juliaReal, juliaImag;
    double verticalSpan; // Zero links the height to the width.
    int filterClass, filterPalette;
    std::string areaMode;
    juce::StringArray paletteIds;
    juce::StringArray exclusionLines;
    double areaLeft, areaRight, areaLow, areaHigh;
    juce::String scoreModel;

    guerrero::generator::GeneratorParams parameters() const
    {
        using P = guerrero::generator::GeneratorParam;
        return {{"mode", P::makeText (mode)}, {"centreX", P::makeNumber (x)},
                {"centreY", P::makeNumber (y)}, {"span", P::makeNumber (span)},
                {"juliaReal", P::makeNumber (juliaReal)}, {"juliaImag", P::makeNumber (juliaImag)},
                {"fractalVerticalSpan", P::makeNumber (verticalSpan)},
                {"matrixClass", P::makeInteger (filterClass)}, {"matrixPalette", P::makeInteger (filterPalette)},
                {"fractalArea", P::makeText (areaMode)},
                {"matrixPaletteIds", P::makeText (joinListItems (paletteIds, ',').toStdString())},
                {"fractalExclusionLines", P::makeText (joinListItems (exclusionLines, ';').toStdString())},
                {"areaLeft", P::makeNumber (areaLeft)}, {"areaRight", P::makeNumber (areaRight)},
                {"areaLow", P::makeNumber (areaLow)}, {"areaHigh", P::makeNumber (areaHigh)}};
    }

    static FractalViewport fromMatrix (const guerrero::generator::FractalWorkMatrix& matrix,
                                       const guerrero::generator::GeneratorParams& params)
    {
        juce::StringArray ids;
        for (const auto& entry : splitListItems (juce::String (params.at ("matrixPaletteIds").text), ','))
            ids.addIfNotAlreadyThere (juce::String (entry.getIntValue()));
        return {matrix.mode, matrix.centreX, matrix.centreY, matrix.span,
                params.at ("juliaReal").number, params.at ("juliaImag").number,
                params.at ("fractalVerticalSpan").number, (int) params.at ("matrixClass").integer,
                (int) params.at ("matrixPalette").integer,
                params.at ("fractalArea").text, std::move (ids),
                splitListItems (juce::String (params.at ("fractalExclusionLines").text), ';'),
                params.at ("areaLeft").number, params.at ("areaRight").number,
                params.at ("areaLow").number, params.at ("areaHigh").number,
                matrix.mode == "score-model" ? juce::String (params.at ("fractalScoreModel").text) : juce::String {}};
    }
};

bool areLinkedFractals (const std::string& active, const std::string& companion)
{
    return (active == "mandelbrot" && companion == "julia") || (active == "julia" && companion == "mandelbrot");
}

bool isPairedFractalMode (const std::string& mode)
{
    return mode == "mandelbrot" || mode == "julia";
}

constexpr auto cloudFileTypes = "*.station3d;*.obj;*.ply";
constexpr auto cloudSaveHint = "Save .station3d to keep voices and materials, or .obj or .ply for coordinates only.";

juce::String writePointCloud (const juce::File& file, const guerrero::generator::GeneratedMaterial& cloud)
{
    const auto& points = cloud.objectPoints;
    std::string text;
    if (file.hasFileExtension ("station3d"))
    {
        if (points.empty() || points.size() > guerrero::limits::kMaxEventsPerComposition)
            return "Station objects need 1 to 100000 points. Use OBJ or PLY for larger clouds.";
        if ((! cloud.objectVoices.empty() && cloud.objectVoices.size() != points.size())
            || (! cloud.objectMaterials.empty() && cloud.objectMaterials.size() != points.size()))
            return "The object assignments do not match its point count.";
        const auto model = compositionlab::stationObject (points, cloud.objectVoices, cloud.objectMaterials);
        for (const auto& point : model.points)
            if (point.voiceId == 0 || ! std::isfinite (point.position.x)
                || ! std::isfinite (point.position.y) || ! std::isfinite (point.position.z))
                return "The Station object contains an invalid voice or coordinate.";
        text = guerrero::station::saveStationModel (model);
    }
    else if (file.hasFileExtension ("obj;ply"))
        text = file.hasFileExtension ("ply") ? guerrero::geometry::writePlyPoints (points)
                                              : guerrero::geometry::writeObjPoints (points);
    else
        return "Choose a .station3d, .obj or .ply filename.";

    return file.replaceWithText (juce::String::fromUTF8 (text.c_str()))
        ? juce::String() : "Could not write " + file.getFullPathName();
}

struct FractalIterationRange
{
    bool enabled;
    int first, last;
    bool group;
};

struct FractalSampling
{
    int maxIterations;
    double escapeRadius;
    bool campos;
    bool colourModeOne;
};

struct FractalIterationEdit
{
    FractalIterationRange range;
    FractalSampling sampling;
};

class FractalIterationPicker final : public juce::Component
{
public:
    FractalIterationPicker (FractalIterationEdit initial, std::function<bool (FractalIterationEdit)> apply)
    {
        maxIterations.setCaptionWidth (124);
        escapeRadius.setCaptionWidth (124);
        maxIterations.setValue (initial.sampling.maxIterations);
        escapeRadius.setValue (initial.sampling.escapeRadius);
        addAndMakeVisible (maxIterations);
        addAndMakeVisible (escapeRadius);
        campos.setToggleState (initial.sampling.campos, juce::dontSendNotification);
        campos.setTooltip ("Start at the sampled point. Use 10 Mandelbrot iterations for the filmed colour bands.");
        addAndMakeVisible (campos);
        colourModeOne.setToggleState (initial.sampling.colourModeOne, juce::dontSendNotification);
        colourModeOne.setTooltip ("Use inferred iteration RGB values for display and swatch matching.");
        addAndMakeVisible (colourModeOne);
        first.setCaptionWidth (112);
        last.setCaptionWidth (112);
        first.setValue (initial.range.first);
        last.setValue (initial.range.last);
        group.setToggleState (initial.range.group, juce::dontSendNotification);
        group.setTooltip ("Use the first iteration as the colour class for all included points. Select a cell to inspect its original count.");
        addAndMakeVisible (group);
        enabled.setToggleState (initial.range.enabled, juce::dontSendNotification);
        enabled.onClick = [this] { updateFields(); };
        updateFields();
        addAndMakeVisible (enabled);
        addAndMakeVisible (first);
        addAndMakeVisible (last);
        addAndMakeVisible (status);
        addAndMakeVisible (applyButton);
        applyButton.onClick = [this, apply = std::move (apply), initial]
        {
            if (! maxIterations.commit() || ! escapeRadius.commit())
                return;
            auto next = initial;
            next.sampling = {(int) maxIterations.getValue(), escapeRadius.getValue(), campos.getToggleState(),
                             colourModeOne.getToggleState()};
            next.range.enabled = enabled.getToggleState();
            next.range.group = group.getToggleState();
            if (next.range.enabled)
            {
                if (! first.commit() || ! last.commit() || first.getValue() > last.getValue())
                {
                    status.setText ("Enter an ordered range from 0 to 511.", juce::dontSendNotification);
                    return;
                }
                next.range.first = (int) first.getValue();
                next.range.last = (int) last.getValue();
            }
            if (! apply (next))
            {
                status.setText ("Could not update the work matrix.", juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (318, 296);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        maxIterations.setBounds (area.removeFromTop (28).reduced (2));
        escapeRadius.setBounds (area.removeFromTop (28).reduced (2));
        campos.setBounds (area.removeFromTop (28));
        colourModeOne.setBounds (area.removeFromTop (28));
        enabled.setBounds (area.removeFromTop (28));
        group.setBounds (area.removeFromTop (28));
        first.setBounds (area.removeFromTop (28).reduced (2));
        last.setBounds (area.removeFromTop (28).reduced (2));
        status.setBounds (area.removeFromTop (24));
        applyButton.setBounds (area.removeFromTop (28).removeFromRight (84));
    }

private:
    void updateFields()
    {
        group.setEnabled (enabled.getToggleState());
        first.setEnabled (enabled.getToggleState());
        last.setEnabled (enabled.getToggleState());
    }

    compositionlab::ui::LabNumberField maxIterations {"Maximum iterations", 8, 512, 1};
    juce::ToggleButton campos {"Campos sampling (squared radius)"};
    juce::ToggleButton colourModeOne {"Campos colour mode 1"};
    compositionlab::ui::LabNumberField escapeRadius {"Escape value", 1.5, 16, 0.1, 1};
    juce::ToggleButton enabled {"Filter by iteration"};
    juce::ToggleButton group {"One colour for range"};
    compositionlab::ui::LabNumberField first {"First iteration", 0, 511, 1};
    compositionlab::ui::LabNumberField last {"Last iteration", 0, 511, 1};
    juce::Label status;
    juce::TextButton applyButton {"Apply"};
};

struct FractalPaletteSettings
{
    int first, last;
    bool transfer, swatches, merges;
};

class FractalColourFilterEditor final : public juce::Component
{
public:
    FractalColourFilterEditor (const FractalViewport& view, FractalPaletteSettings settings, bool pitchByPalette,
                               std::function<bool (FractalViewport, FractalPaletteSettings)> apply)
    {
        sourceClass.setCaptionWidth (145);
        sourceClass.setValue (view.filterClass);
        sourceClass.setTooltip ("Escape iteration or visit count. Enter -1 for all classes.");
        paletteIds.setName ("Palette IDs");
        paletteIds.setTextToShowWhenEmpty ("All palette IDs", compositionlab::ui::labDimTextColour());
        paletteIds.setInputRestrictions (1024);
        paletteIds.setText (view.paletteIds.isEmpty() && view.filterPalette >= 0
                                ? juce::String (view.filterPalette) : view.paletteIds.joinIntoString (", "), false);
        first.setName ("First palette ID");
        last.setName ("Last palette ID");
        first.setCaptionWidth (63);
        last.setCaptionWidth (63);
        first.setValue (settings.first);
        last.setValue (settings.last);
        transfer.setToggleState (settings.transfer, juce::dontSendNotification);
        transfer.onClick = [this, settings, pitchByPalette]
        {
            const bool active = transfer.getToggleState() || settings.swatches || settings.merges || pitchByPalette;
            paletteIds.setEnabled (active);
            paletteLabel.setText (active ? "Keep IDs (0 to 127)" : "Palette is inactive", juce::dontSendNotification);
            first.setFieldEnabled (active && ! settings.swatches);
            last.setFieldEnabled (active && ! settings.swatches);
        };
        transfer.onClick();
        hint.setText (settings.swatches ? "RGB swatches supply the IDs instead of a range."
                      : "Map source classes to this range before merging IDs.", juce::dontSendNotification);
        addAndMakeVisible (first);
        addAndMakeVisible (last);
        addAndMakeVisible (transfer);
        addAndMakeVisible (hint);
        sourceClass.setName ("Source class");
        addAndMakeVisible (sourceClass);
        addAndMakeVisible (paletteLabel);
        addAndMakeVisible (paletteIds);
        addAndMakeVisible (status);
        addAndMakeVisible (applyButton);
        applyButton.onClick = [this, view, settings, apply = std::move (apply)]
        {
            if (! sourceClass.commit())
                return;
            auto palette = settings;
            palette.transfer = transfer.getToggleState();
            if (paletteIds.isEnabled() && ! settings.swatches)
            {
                if (! first.commit() || ! last.commit())
                    return;
                palette.first = (int) first.getValue();
                palette.last = (int) last.getValue();
                if (palette.first > palette.last)
                {
                    status.setText ("First palette ID must not exceed the last.", juce::dontSendNotification);
                    return;
                }
            }
            auto next = view;
            next.filterClass = (int) sourceClass.getValue();
            if (paletteIds.isEnabled())
            {
                next.filterPalette = -1;
                next.paletteIds.clear();
                for (const auto& entry : splitListItems (paletteIds.getText(), ','))
                {
                    const auto text = entry.toStdString();
                    const auto* end = text.data() + text.size();
                    int id = -1;
                    const auto parsed = std::from_chars (text.data(), end, id);
                    if (parsed.ec != std::errc {} || parsed.ptr != end || id < 0 || id > 127)
                    {
                        status.setText ("Enter comma-separated palette IDs from 0 to 127.", juce::dontSendNotification);
                        return;
                    }
                    next.paletteIds.addIfNotAlreadyThere (juce::String (id));
                }
            }
            if (! apply (std::move (next), palette))
            {
                status.setText ("Could not update the work matrix.", juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (420, 210);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        transfer.setBounds (area.removeFromTop (28));
        hint.setBounds (area.removeFromTop (26));
        auto row = area.removeFromTop (30);
        first.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2));
        last.setBounds (row.reduced (2));
        sourceClass.setBounds (area.removeFromTop (28).reduced (2));
        auto paletteRow = area.removeFromTop (28);
        paletteLabel.setBounds (paletteRow.removeFromLeft (145));
        paletteIds.setBounds (paletteRow.reduced (2));
        status.setBounds (area.removeFromTop (24));
        applyButton.setBounds (area.removeFromTop (28).removeFromRight (84));
    }

private:
    compositionlab::ui::LabNumberField sourceClass {"Source class (-1 = all)", -1,
        (double) guerrero::limits::kMaxEventsPerComposition, 1};
    juce::ToggleButton transfer {"Transfer matrix colours as score materials"};
    compositionlab::ui::LabNumberField first {"First ID", 0, 127, 1}, last {"Last ID", 0, 127, 1};
    juce::Label paletteLabel, hint;
    juce::TextEditor paletteIds;
    juce::Label status;
    juce::TextButton applyButton {"Apply"};
};

class FractalBoundsEditor final : public juce::Component
{
public:
    FractalBoundsEditor (const FractalViewport& view, double verticalSize,
                         std::function<bool (FractalViewport)> apply)
        : fieldCount (view.mode == "julia" || view.mode == "inverse-julia" ? 6 : 4)
    {
        const std::array<double, 6> initial {
            view.x - view.span / 2.0, view.x + view.span / 2.0,
            view.y - verticalSize / 2.0, view.y + verticalSize / 2.0,
            view.juliaReal, view.juliaImag};
        for (size_t i = 0; i < fieldCount; ++i)
        {
            auto& field = fields[i];
            field.setName (labels[i].getText());
            field.setText (juce::String (initial[i], 12), false);
            addAndMakeVisible (labels[i]);
            addAndMakeVisible (field);
        }
        addAndMakeVisible (status);
        addAndMakeVisible (applyButton);
        applyButton.onClick = [this, view, initial, apply = std::move (apply)]
        {
            auto values = initial;
            for (size_t i = 0; i < fieldCount; ++i)
            {
                const auto text = fields[i].getText().trim().toStdString();
                const auto* end = text.data() + text.size();
                const auto parsed = std::from_chars (text.data(), end, values[i]);
                if (parsed.ec != std::errc {} || parsed.ptr != end || ! std::isfinite (values[i]))
                {
                    status.setText ("Enter a finite number for " + labels[i].getText() + ".",
                                    juce::dontSendNotification);
                    return;
                }
            }
            const double width = values[1] - values[0];
            const double height = values[3] - values[2];
            const double x = values[0] + width / 2.0;
            const double y = values[2] + height / 2.0;
            if (width < 0.01 - 1e-12 || width > 6.0 + 1e-12
                || height < 0.01 - 1e-12 || height > 6.0 + 1e-12
                || std::abs (x) > 2.0 || std::abs (y) > 2.0)
            {
                status.setText ("Use spans of 0.01 to 6 and centres from -2 to 2.", juce::dontSendNotification);
                return;
            }
            if (std::abs (values[4]) > 2.0 || std::abs (values[5]) > 2.0)
            {
                status.setText ("Use Julia parameters from -2 to 2.", juce::dontSendNotification);
                return;
            }
            auto next = view;
            const bool sameBounds = std::equal (values.begin(), values.begin() + 4, initial.begin(),
                [] (double value, double original)
                {
                    return juce::String (value, 12) == juce::String (original, 12);
                });
            if (! sameBounds)
            {
                next.x = x;
                next.y = y;
                next.span = std::clamp (width, 0.01, 6.0);
                next.verticalSpan = std::clamp (height, 0.01, 6.0);
            }
            next.juliaReal = values[4];
            next.juliaImag = values[5];
            if (! apply (std::move (next)))
            {
                status.setText ("Could not update the work matrix.", juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (350, 70 + (int) fieldCount * 28);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        for (size_t i = 0; i < fieldCount; ++i)
        {
            auto row = area.removeFromTop (28).reduced (2);
            labels[i].setBounds (row.removeFromLeft (122));
            fields[i].setBounds (row);
        }
        status.setBounds (area.removeFromTop (24));
        applyButton.setBounds (area.removeFromRight (84));
    }

private:
    const size_t fieldCount;
    juce::Label labels[6] {{"", "Minimum real"}, {"", "Maximum real"},
                          {"", "Minimum imaginary"}, {"", "Maximum imaginary"},
                          {"", "Julia real"}, {"", "Julia imaginary"}};
    std::array<juce::TextEditor, 6> fields;
    juce::Label status;
    juce::TextButton applyButton {"Apply"};
};

struct FractalModelSettings
{
    double shiftX = 0;
    double shiftY = 0;
    int steps = 0;
    int durationBreaks = 0;
    bool colourByOrigin = false;
    int axes = 1;
    double condensation = 1.0;
    bool fill = false;
    int fillLimit = 5;
    static constexpr std::array<const char*, 3> axisModes {"xy", "x", "y"};
};

class FractalModelEditor final : public juce::Component
{
public:
    FractalModelEditor (FractalModelSettings settings, std::function<bool (FractalModelSettings)> apply)
    {
        shiftX.setValue (settings.shiftX);
        shiftY.setValue (settings.shiftY);
        condensation.setValue (settings.condensation);
        const auto linkSlider = [this] (juce::Slider& slider, compositionlab::ui::LabNumberField& field,
                                        double minimum, double maximum, double reset)
        {
            slider.setTitle (field.getCaption());
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            slider.setRange (minimum, maximum, 0.1);
            slider.setDoubleClickReturnValue (true, reset);
            slider.setValue (field.getValue(), juce::dontSendNotification);
            slider.onValueChange = [&slider, &field] { field.setValue (slider.getValue()); };
            field.onValueChanged = [&slider, &field]
            {
                slider.setValue (field.getValue(), juce::dontSendNotification);
            };
            addAndMakeVisible (slider);
        };
        linkSlider (shiftXSlider, shiftX, -6, 6, 0);
        linkSlider (shiftYSlider, shiftY, -6, 6, 0);
        linkSlider (condensationSlider, condensation, 1, 100, 1);
        condensationSlider.setSkewFactorFromMidPoint (5);
        condensationSlider.setTooltip ("Divide the score width and height by this factor before shifting. Double-click to reset.");
        axes.setTitle ("Interaction axes");
        axes.addItemList ({"Take X and Y", "Take X only", "Take Y only"}, 1);
        axes.setSelectedId (settings.axes, juce::dontSendNotification);
        axes.setTooltip ("X changes time and Y changes pitch. An unselected axis keeps its shifted input coordinate.");
        addAndMakeVisible (axes);
        steps.setValue (settings.steps);
        durationBreaks.setValue (settings.durationBreaks);
        fill.setToggleState (settings.fill, juce::dontSendNotification);
        fill.setTooltip ("Extend notes across short gaps in each voice before splitting durations.");
        fillLimit.setValue (settings.fillLimit);
        fillLimit.setCaptionWidth (134);
        fillLimit.setEnabled (settings.fill);
        fill.onClick = [this] { fillLimit.setEnabled (fill.getToggleState()); };
        addAndMakeVisible (fill);
        addAndMakeVisible (fillLimit);
        colourByOrigin.setToggleState (settings.colourByOrigin, juce::dontSendNotification);
        for (auto* field : {&shiftX, &shiftY, &condensation, &steps, &durationBreaks})
        {
            field->setCaptionWidth (134);
            addAndMakeVisible (*field);
        }
        addAndMakeVisible (colourByOrigin);
        addAndMakeVisible (status);
        addAndMakeVisible (applyButton);
        applyButton.onClick = [this, apply = std::move (apply)]
        {
            if (! shiftX.commit() || ! shiftY.commit() || ! condensation.commit() || ! steps.commit()
                || ! durationBreaks.commit() || (fill.getToggleState() && ! fillLimit.commit()))
                return;
            const FractalModelSettings next {shiftX.getValue(), shiftY.getValue(), (int) steps.getValue(),
                                             (int) durationBreaks.getValue(), colourByOrigin.getToggleState(),
                                             axes.getSelectedId(), condensation.getValue(),
                                             fill.getToggleState(), (int) fillLimit.getValue()};
            if (! apply (next))
            {
                status.setText ("Could not update the score model.", juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (480, 266);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        for (auto* field : {&condensation, &shiftX, &shiftY})
        {
            auto row = area.removeFromTop (28).reduced (2);
            auto& slider = field == &condensation ? condensationSlider : field == &shiftX ? shiftXSlider : shiftYSlider;
            slider.setBounds (row.removeFromRight (row.getWidth() / 3));
            field->setBounds (row);
        }
        steps.setBounds (area.removeFromTop (28).reduced (2));
        auto filling = area.removeFromTop (28);
        fill.setBounds (filling.removeFromLeft (150));
        fillLimit.setBounds (filling.reduced (2));
        durationBreaks.setBounds (area.removeFromTop (28).reduced (2));
        auto interaction = area.removeFromTop (28);
        axes.setBounds (interaction.removeFromRight (196).reduced (2));
        colourByOrigin.setBounds (interaction);
        status.setBounds (area.removeFromTop (24));
        applyButton.setBounds (area.removeFromTop (28).removeFromRight (84));
    }

private:
    compositionlab::ui::LabNumberField shiftX {"Shift model X", -6, 6, 0.1, 1};
    compositionlab::ui::LabNumberField shiftY {"Shift model Y", -6, 6, 0.1, 1};
    compositionlab::ui::LabNumberField condensation {"Condensation", 1, 100, 0.1, 1};
    juce::Slider shiftXSlider, shiftYSlider, condensationSlider;
    juce::ComboBox axes;
    compositionlab::ui::LabNumberField steps {"Mandelbrot steps", 0, 32, 1};
    juce::ToggleButton fill {"Fill short gaps"};
    compositionlab::ui::LabNumberField fillLimit {"Max empty columns", 1, 499, 1};
    compositionlab::ui::LabNumberField durationBreaks {"Breaks per duration", 0, 31, 1};
    juce::ToggleButton colourByOrigin {"Colour by origin"};
    juce::Label status;
    juce::TextButton applyButton {"Apply"};
};

class FractalInversePicker final : public juce::Component
{
public:
    FractalInversePicker (int initial, std::function<bool (int)> apply)
    {
        points.setCaptionWidth (115);
        points.setValue (initial);
        addAndMakeVisible (points);
        addAndMakeVisible (status);
        addAndMakeVisible (applyButton);
        applyButton.onClick = [this, apply = std::move (apply)]
        {
            if (! points.commit())
                return;
            if (! apply ((int) points.getValue()))
            {
                status.setText ("Could not open the Inverse Julia matrix.", juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (310, 96);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        points.setBounds (area.removeFromTop (28).reduced (2));
        status.setBounds (area.removeFromTop (24));
        applyButton.setBounds (area.removeFromTop (28).removeFromRight (84));
    }

private:
    compositionlab::ui::LabNumberField points {"Inverse points", 1, (double) guerrero::limits::kMaxEventsPerComposition, 1};
    juce::Label status;
    juce::TextButton applyButton {"Apply"};
};

struct FractalMatrixRouting
{
    bool pitchByPalette = false;
    int scanVoices = 4;
    juce::String destinationVoices;
    juce::String voicePolyphony;
    int edges = 1;
    juce::String edgeMaterials;
    bool retrograde = false;
    int lowerShift = 0;
};

class FractalMatrixView final : public juce::Component
{
public:
    using Matrix = guerrero::generator::FractalWorkMatrix;
    using Events = std::vector<guerrero::MusicalEvent>;
    using Recipe = guerrero::generator::GeneratorProvenance;
    struct MosaicActions
    {
        std::function<juce::String (const Events&, const Recipe&, std::optional<guerrero::MaterialId>)> add;
        std::function<bool()> hasTiles;
        std::function<bool()> see;
        std::function<void()> clear;
    };
    struct Reading
    {
        Matrix matrix;
        Events events;
        Recipe recipe;
        juce::String transferError;
    };
    struct Comparison { FractalViewport viewport; Matrix matrix; };
    struct ScoreReading
    {
        int mode = 1;
        bool skipEmptyColumns = false;
        bool joinRepeats = true;
        double contractY = 1.0;
        int shiftY = 0;
        double microintervalDepth = 1.0;
        int filamentMode = 1;
        int filamentColours = 8;
        FractalModelSettings model;
        int inversePoints = 1000;
        FractalMatrixRouting routing;
        FractalPaletteSettings palette;
    };
    static constexpr std::array<const char*, 7> scoreReadingModes {"points", "top-down", "bottom-up", "rows", "edges", "y-sequence", "y-voices"};
    static constexpr std::array<const char*, 4> edgeModes {"all", "upper", "lower", "both"};
    static constexpr std::array<const char*, 3> filamentModes {"off", "rgb", "unit"};

    FractalMatrixView (Reading initial, FractalViewport viewport, ScoreReading initialScoreReading,
                       std::function<Reading (const FractalViewport&, std::optional<FractalIterationEdit>,
                                              std::optional<ScoreReading>)> redraw,
                       std::function<void (Events)> copyReading, std::optional<Comparison> companion,
                       std::function<void (const FractalViewport&)> rememberCompanion,
                       std::array<FractalIterationRange, 2> filters, FractalSampling samplingSettings,
                       std::function<Matrix (const FractalViewport&)> redrawCompanion, int material,
                       std::function<void (const guerrero::generator::GeneratedMaterial&)> openCloud,
                       int scanOrder, std::function<void (int)> rememberScanOrder,
                       std::function<juce::String (const Events&, const Recipe&)> send,
                       MosaicActions mosaicActions,
                       std::function<Reading (FractalViewport&, juce::String&)> captureModel,
                       std::function<void (juce::Component*, juce::Component*)> openSettings)
        : matrix (std::move (initial.matrix)), comparison (std::move (companion)),
          comparisonVisible (comparison.has_value()), events (std::move (initial.events)),
          recipe (std::move (initial.recipe)), transferError (std::move (initial.transferError)),
          view (std::move (viewport)), rebuild (std::move (redraw)), stage (std::move (copyReading)),
          remember (std::move (rememberCompanion)), iterationRanges (filters), sampling (samplingSettings),
          rebuildCompanion (std::move (redrawCompanion)),
          fallbackMaterial (material), openInStation (std::move (openCloud)), scoreReading (initialScoreReading),
          mosaic (std::move (mosaicActions))
    {
        for (auto* button : {&back, &zoom, &julia, &isolate, &unfilter, &preserve, &exclude, &clearArea, &togglePalette})
            addAndMakeVisible (*button);
        for (auto* button : {&panLeft, &panRight, &panUp, &panDown, &zoomOut, &defaultView})
            addAndMakeVisible (*button);
        addAndMakeVisible (editBounds);
        addAndMakeVisible (editColourFilter);
        editColourFilter.onClick = [this]
        {
            const auto safe = juce::Component::SafePointer<FractalMatrixView> (this);
            auto editor = std::make_unique<FractalColourFilterEditor> (view, scoreReading.palette, scoreReading.routing.pitchByPalette,
                [safe] (FractalViewport next, FractalPaletteSettings palette)
                {
                    if (safe == nullptr || safe->view.mode != next.mode)
                        return false;
                    auto settings = safe->scoreReading;
                    settings.palette = palette;
                    if (! safe->update (next, std::nullopt, std::nullopt, settings))
                        return false;
                    safe->scoreReading = settings;
                    return true;
                });
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (editor.release());
            options.dialogTitle = "Matrix colour filter";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        };
        editBounds.onClick = [this]
        {
            const auto safe = juce::Component::SafePointer<FractalMatrixView> (this);
            auto editor = std::make_unique<FractalBoundsEditor> (view, matrix.verticalSpan,
                [safe] (FractalViewport next)
                {
                    return safe != nullptr && safe->view.mode == next.mode
                        && safe->navigate (std::move (next));
                });
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (editor.release());
            options.dialogTitle = view.mode == "julia" || view.mode == "inverse-julia"
                ? "Matrix bounds and Julia parameter" : "Matrix bounds";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        };
        addAndMakeVisible (iterationFilter);
        addAndMakeVisible (toggleIterationFilter);
        toggleIterationFilter.setTooltip ("Enable or disable the active grid's saved iteration range");
        toggleIterationFilter.onClick = [this]
        {
            if (! isPairedFractalMode (view.mode))
                return;
            const size_t index = view.mode == "julia" ? 1 : 0;
            auto range = iterationRanges[index];
            range.enabled = ! range.enabled;
            applyIterationEdit (index, {range, sampling});
        };
        addAndMakeVisible (fileSettings);
        fileSettings.onClick = [this, openSettings = std::move (openSettings)] { openSettings (&fileSettings, this); };
        fileSettings.setTooltip ("Save or load the active matrix and generator settings");
        addChildComponent (inverseJulia);
        inverseJulia.onClick = [this]
        {
            const auto safe = juce::Component::SafePointer<FractalMatrixView> (this);
            const auto mode = view.mode;
            auto editor = std::make_unique<FractalInversePicker> (scoreReading.inversePoints,
                [safe, mode] (int points)
                {
                    if (safe == nullptr || safe->view.mode != mode)
                        return false;
                    auto next = safe->view;
                    auto settings = safe->scoreReading;
                    settings.inversePoints = points;
                    if (mode == "julia")
                    {
                        next.mode = "inverse-julia";
                        next.x = next.y = 0.0;
                        next.span = 3.0;
                        next.verticalSpan = 0.0;
                        next.filterClass = next.filterPalette = -1;
                        next.paletteIds.clear();
                        next.areaMode = "all";
                        next.areaLeft = next.areaLow = 0.0;
                        next.areaRight = next.areaHigh = 1.0;
                        next.exclusionLines.clear();
                        if (! safe->navigate (std::move (next), false, settings))
                            return false;
                    }
                    else if (! safe->update (next, std::nullopt, std::nullopt, settings))
                        return false;
                    safe->scoreReading = settings;
                    return true;
                });
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (editor.release());
            options.dialogTitle = "Inverse Julia";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        };
        iterationFilter.onClick = [this]
        {
            const auto mode = view.mode;
            const size_t index = mode == "julia" ? 1 : 0;
            const juce::Component::SafePointer<FractalMatrixView> safe (this);
            auto picker = std::make_unique<FractalIterationPicker> (FractalIterationEdit {iterationRanges[index], sampling},
                [safe, mode, index] (FractalIterationEdit edit)
                {
                    return safe != nullptr && safe->view.mode == mode && safe->applyIterationEdit (index, edit);
                });
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (picker.release());
            options.dialogTitle = mode == "julia" ? "Julia iteration filter" : "Mandelbrot iteration filter";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        };
        addAndMakeVisible (addLine);
        addAndMakeVisible (clearLines);
        addAndMakeVisible (copy);
        addAndMakeVisible (station);
        addAndMakeVisible (saveCloud);
        saveCloud.setTooltip (cloudSaveHint);
        saveCloud.onClick = [this] { chooseCloudFile(); };
        cloudOrder.addItemList ({"Left to right, bottom to top", "Left to right, top to bottom",
                                "Right to left, bottom to top", "Right to left, top to bottom"}, 1);
        cloudOrder.setTitle ("3D scan order");
        cloudOrder.setName ("3D scan order");
        cloudOrder.setTooltip ("Point order for Station transfer and .station3d, OBJ or PLY export");
        cloudOrder.setSelectedId (scanOrder, juce::dontSendNotification);
        cloudOrder.onChange = [this, rememberScanOrder = std::move (rememberScanOrder)]
        {
            rememberScanOrder (cloudOrder.getSelectedId());
        };
        cloudOrderLabel.setText ("3D scan order", juce::dontSendNotification);
        addAndMakeVisible (cloudOrderLabel);
        addAndMakeVisible (cloudOrder);
        station.setTooltip ("Open transferable cells as a point cloud with escape iterations or visit counts on Z");
        station.onClick = [this]
        {
            if (! station.isEnabled())
                return;
            const auto cloud = matrixCloud();
            if (cloud.objectPoints.empty())
                return;
            openInStation (cloud);
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addAndMakeVisible (switchMatrix);
        switchMatrix.onClick = [this]
        {
            if (comparison)
                navigate (comparison->viewport, true);
        };
        copy.setTooltip ("Copy the score reading of the displayed matrix for pasting at a score slot");
        copy.onClick = [this]
        {
            if (! stage || events.empty())
                return;
            stage (events);
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        canSend = send != nullptr;
        sendToScore.setTooltip ("Add the displayed matrix reading and its recipe at the generated beats and voices");
        sendToScore.onClick = [this, send = std::move (send)]
        {
            if (! send || events.empty())
                return;
            const auto error = send (events, recipe);
            if (error.isNotEmpty())
                details.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addAndMakeVisible (sendToScore);
        addAndMakeVisible (fromScore);
        addChildComponent (editModel);
        editModel.onClick = [this]
        {
            const auto safe = juce::Component::SafePointer<FractalMatrixView> (this);
            auto editor = std::make_unique<FractalModelEditor> (scoreReading.model,
                [safe] (FractalModelSettings model)
                {
                    if (safe == nullptr || safe->view.mode != "score-model")
                        return false;
                    auto next = safe->scoreReading;
                    next.model = model;
                    if (! safe->update (safe->view, std::nullopt, std::nullopt, next))
                        return false;
                    safe->scoreReading = next;
                    return true;
                });
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (editor.release());
            options.dialogTitle = "Score model settings";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.resizable = false;
            options.launchAsync();
        };
        fromScore.setEnabled (captureModel != nullptr);
        fromScore.setTooltip ("Import selected pitched onsets and chord tones into the work matrix");
        fromScore.onClick = [this, captureModel = std::move (captureModel)]
        {
            if (! captureModel)
                return;
            juce::String error;
            auto next = view;
            auto imported = captureModel (next, error);
            if (imported.matrix.cells.empty())
            {
                details.setText (error, juce::dontSendNotification);
                return;
            }
            if (next.mode != view.mode || next.scoreModel != view.scoreModel)
                history.push_back ({view, comparisonVisible});
            selected = {-1, -1};
            pendingArea = {};
            displayReading (next, std::move (imported), false, "Imported score selection");
        };
        const auto addTile = [this] (std::optional<guerrero::MaterialId> colour)
        {
            if (events.empty())
                return;
            const auto error = mosaic.add (events, recipe, colour);
            updateControls();
            details.setText (error.isEmpty() ? "Added " + juce::String ((int) events.size()) + " events to the mosaic."
                                             : error, juce::dontSendNotification);
        };
        addToMosaic.onClick = [addTile] { addTile (std::nullopt); };
        addColouredTile.onClick = [this, addTile] { addTile ((guerrero::MaterialId) mosaicColour.getValue()); };
        viewMosaic.onClick = [this]
        {
            if (mosaic.see())
                if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                    dialog->exitModalState (1);
        };
        deleteMosaic.onClick = [this]
        {
            mosaic.clear();
            updateControls();
            details.setText ("Mosaic deleted.", juce::dontSendNotification);
        };
        for (auto* button : {&addToMosaic, &addColouredTile, &viewMosaic, &deleteMosaic})
            addAndMakeVisible (*button);
        mosaicColour.setValue (1);
        mosaicColour.setCaptionWidth (23);
        mosaicColour.setTooltip ("Material ID for Add with colour");
        addAndMakeVisible (mosaicColour);
        readingMode.setTitle ("Matrix reading");
        readingMode.addItemList ({"Direct points", "Top down into voices", "Bottom up into voices", "Rows into voices", "Edges into voices", "Y sequence", "Y into voices"}, 1);
        filamentLabel.setText ("Filaments", juce::dontSendNotification);
        filamentMode.setTitle ("Filaments");
        filamentMode.addItemList ({"Off", "From full escape classes", "From unit colours"}, 1);
        const auto showReading = [this]
        {
            readingMode.setSelectedId (scoreReading.mode, juce::dontSendNotification);
            skipColumns.setToggleState (scoreReading.skipEmptyColumns, juce::dontSendNotification);
            joinPitches.setToggleState (scoreReading.joinRepeats, juce::dontSendNotification);
            contractPitch.setValue (scoreReading.contractY);
            shiftPitch.setValue (scoreReading.shiftY);
            microintervalDepth.setValue (scoreReading.microintervalDepth);
            filamentMode.setSelectedId (scoreReading.filamentMode, juce::dontSendNotification);
            filamentColours.setValue (scoreReading.filamentColours);
        };
        showReading();
        const auto changeReading = [this, showReading]
        {
            const ScoreReading next {readingMode.getSelectedId(), skipColumns.getToggleState(), joinPitches.getToggleState(),
                                     contractPitch.getValue(), (int) shiftPitch.getValue(), microintervalDepth.getValue(),
                                     filamentMode.getSelectedId(), (int) filamentColours.getValue(), scoreReading.model,
                                     scoreReading.inversePoints, scoreReading.routing, scoreReading.palette};
            if (update (view, std::nullopt, std::nullopt, next))
                scoreReading = next;
            else
                showReading();
        };
        readingMode.onChange = changeReading;
        skipColumns.onClick = changeReading;
        joinPitches.onClick = changeReading;
        addAndMakeVisible (readingMode);
        addAndMakeVisible (editRouting);
        editRouting.onClick = [this] { showRoutingEditor(); };
        addAndMakeVisible (skipColumns);
        addAndMakeVisible (joinPitches);
        filamentMode.onChange = changeReading;
        addAndMakeVisible (filamentLabel);
        addAndMakeVisible (filamentMode);
        contractPitch.setTooltip ("Scale the mapped pitch spread around its midpoint");
        shiftPitch.setTooltip ("Transpose the mapped pitches in quarter tones");
        microintervalDepth.setTooltip ("0 uses semitones, 1 uses the full quarter-tone grid");
        contractPitch.setCaptionWidth (66);
        shiftPitch.setCaptionWidth (50);
        microintervalDepth.setCaptionWidth (110);
        filamentColours.setCaptionWidth (83);
        filamentColours.setTooltip ("Number of bands used to find unit-colour boundaries when no palette is active");
        for (auto* field : {&contractPitch, &shiftPitch, &microintervalDepth, &filamentColours})
        {
            field->onValueChanged = changeReading;
            addAndMakeVisible (*field);
        }
        addLine.setTooltip ("Keep cells to the left of the drag direction");
        addLine.onClick = [this]
        {
            if (pendingArea.isEmpty() || selected == dragEnd || view.exclusionLines.size() >= 16)
                return;
            auto next = view;
            const auto x = [this] (int column) { return juce::String ((double) column / (matrix.columns - 1), 16); };
            const auto y = [this] (int row) { return juce::String ((double) row / (matrix.rows - 1), 16); };
            next.exclusionLines.add (x (selected.x) + "," + y (selected.y) + "," + x (dragEnd.x) + "," + y (dragEnd.y));
            if (update (next))
            {
                pendingArea = {};
                updateControls();
                repaint();
            }
        };
        clearLines.onClick = [this]
        {
            auto next = view;
            next.exclusionLines.clear();
            update (next);
        };
        lastAction.setTooltip ("Information about the latest matrix calculation and its score reading");
        lastAction.onClick = [this]
        {
            auto report = std::make_unique<juce::TextEditor>();
            report->setTitle ("Latest matrix action");
            report->setMultiLine (true, true);
            report->setReadOnly (true);
            report->setSize (510, 310);
            report->setText (actionReport, false);
            report->moveCaretToTop (false);
            juce::DialogWindow::LaunchOptions options;
            options.content.setOwned (report.release());
            options.dialogTitle = "Information about the latest action";
            options.componentToCentreAround = this;
            options.escapeKeyTriggersCloseButton = true;
            options.useNativeTitleBar = true;
            options.launchAsync();
        };
        addAndMakeVisible (lastAction);
        currentSummary = readingSummary (matrix, events, transferError);
        actionReport = "Opened work matrix\n\n" + currentSummary;
        details.setBorderSize ({0, 4, 0, 4});
        details.setFont (juce::FontOptions (13.0f));
        addAndMakeVisible (details);
        cursorReadout.setFont (juce::FontOptions (13.0f));
        addChildComponent (cursorReadout);
        addChildComponent (matrixBack);
        matrixBack.setTooltip ("Restore the active matrix's previous bounds, retaining filters and the Julia point");
        matrixBack.onClick = [this]
        {
            auto& past = boundsHistory[view.mode == "julia" ? 1 : 0];
            if (past.empty())
                return;
            auto next = view;
            const auto prior = past.back();
            next.x = prior.x;
            next.y = prior.y;
            next.span = prior.span;
            next.verticalSpan = prior.verticalSpan;
            if (navigate (std::move (next), std::nullopt, std::nullopt, true))
            {
                past.pop_back();
                updateControls();
            }
        };
        back.onClick = [this]
        {
            if (history.empty())
                return;
            const auto oldBounds = boundsOf (view);
            const auto change = history.back().boundsChange;
            if (update (history.back().viewport, history.back().comparisonVisible))
            {
                auto& past = boundsHistory[view.mode == "julia" ? 1 : 0];
                if (change == BoundsChange::Restore)
                    past.push_back (oldBounds);
                else if (change == BoundsChange::Move && ! past.empty())
                    past.pop_back();
                history.pop_back();
                selected = {-1, -1};
                pendingArea = {};
                updateControls();
                repaint();
            }
        };
        zoom.onClick = [this]
        {
            auto next = view;
            const auto [x, y] = selectedCoordinates();
            next.x = x;
            next.y = y;
            scaleSpans (next, 0.5);
            navigate (std::move (next));
        };
        panLeft.onClick = [this] { pan (-1.0, 0.0); };
        panRight.onClick = [this] { pan (1.0, 0.0); };
        panUp.onClick = [this] { pan (0.0, 1.0); };
        panDown.onClick = [this] { pan (0.0, -1.0); };
        zoomOut.onClick = [this]
        {
            auto next = view;
            scaleSpans (next, 2.0);
            navigate (std::move (next));
        };
        defaultView.onClick = [this]
        {
            auto next = view;
            next.x = defaultCentreX();
            next.y = 0.0;
            next.span = 3.0;
            next.verticalSpan = 0.0;
            navigate (std::move (next));
        };
        julia.onClick = [this]
        {
            if (view.mode == "julia")
            {
                auto centred = view;
                centred.x = centred.y = 0.0;
                navigate (std::move (centred));
                return;
            }
            if (selected.x < 0 || view.mode != "mandelbrot")
                return;
            auto next = view;
            const auto [x, y] = selectedCoordinates();
            if (comparison && comparison->viewport.mode == "julia")
                next = comparison->viewport;
            else
            {
                next.mode = "julia";
                next.x = 0.0;
                next.y = 0.0;
                next.filterClass = -1;
                next.filterPalette = -1;
                next.paletteIds.clear();
                next.areaMode = "all";
                next.areaLeft = next.areaLow = 0.0;
                next.areaRight = next.areaHigh = 1.0;
                next.exclusionLines.clear();
            }
            next.juliaReal = x;
            next.juliaImag = y;
            navigate (std::move (next), true);
        };
        isolate.onClick = [this]
        {
            auto next = view;
            const auto& sample = cell (selected);
            next.filterClass = sample.paletteIndex < 0 ? sample.sourceClass : -1;
            next.filterPalette = sample.paletteIndex;
            next.paletteIds.clear();
            update (next);
        };
        togglePalette.onClick = [this]
        {
            if (selected.x < 0)
                return;
            const auto id = cell (selected).paletteIndex;
            if (id < 0)
                return;
            auto next = view;
            if (next.paletteIds.isEmpty() && next.filterPalette >= 0)
                next.paletteIds.add (juce::String (next.filterPalette));
            next.filterPalette = -1;
            next.filterClass = -1;
            const juce::String item (id);
            if (next.paletteIds.contains (item))
                next.paletteIds.removeString (item);
            else
                next.paletteIds.add (item);
            update (next);
        };
        unfilter.onClick = [this]
        {
            auto next = view;
            next.filterClass = -1;
            next.filterPalette = -1;
            next.paletteIds.clear();
            update (next);
        };
        preserve.onClick = [this] { applyArea ("preserve"); };
        exclude.onClick = [this] { applyArea ("exclude"); };
        clearArea.onClick = [this]
        {
            auto next = view;
            next.areaMode = "all";
            if (update (next))
            {
                pendingArea = {};
                updateControls();
            }
        };
        soloColour.setTooltip ("Show only cells with the selected colour. Score and 3D transfers keep their current filters.");
        soloColour.onClick = [this]
        {
            if (displayColour)
                displayColour.reset();
            else if (selected.x >= 0)
                displayColour = cellColour (cell (selected));
            updateControls();
            repaint();
        };
        addAndMakeVisible (soloColour);
        compareSource.setTooltip ("Compare the work colours with the source RGB before palette mapping. Both panes edit the same matrix.");
        compareSource.onClick = [this]
        {
            showSource = ! showSource;
            compareSource.setButtonText (showSource ? "Hide source" : "See source");
            resized();
            updateControls();
            repaint();
        };
        addAndMakeVisible (compareSource);
        updateControls();
    }

    void showStatus (const juce::String& message)
    {
        details.setText (message, juce::dontSendNotification);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10);
        auto actions = area.removeFromTop (28);
        back.setBounds (actions.removeFromLeft (49).reduced (2, 0));
        zoom.setBounds (actions.removeFromLeft (61).reduced (2, 0));
        julia.setBounds (actions.removeFromLeft (99).reduced (2, 0));
        isolate.setBounds (actions.removeFromLeft (92).reduced (2, 0));
        unfilter.setBounds (actions.removeFromLeft (102).reduced (2, 0));
        editColourFilter.setBounds (actions.reduced (2, 0));
        auto detailRow = area.removeFromBottom (30);
        soloColour.setBounds (detailRow.removeFromRight (110).reduced (2, 2));
        cursorReadout.setBounds (detailRow);
        lastAction.setBounds (detailRow.removeFromRight (92).reduced (2, 2));
        details.setBounds (detailRow);
        auto cloudActions = area.removeFromBottom (28);
        compareSource.setBounds (cloudActions.removeFromLeft (96).reduced (2, 0));
        matrixBack.setVisible (isPairedFractalMode (view.mode));
        if (matrixBack.isVisible())
            matrixBack.setBounds (cloudActions.removeFromLeft (82).reduced (2, 0));
        cloudOrderLabel.setVisible (cloudActions.getWidth() >= 510);
        if (cloudOrderLabel.isVisible())
            cloudOrderLabel.setBounds (cloudActions.removeFromLeft (108));
        saveCloud.setBounds (cloudActions.removeFromRight (100).reduced (2, 0));
        station.setBounds (cloudActions.removeFromRight (82).reduced (2, 0));
        cloudOrder.setBounds (cloudActions.reduced (2, 0));
        auto mosaicRow = area.removeFromBottom (28);
        addToMosaic.setBounds (mosaicRow.removeFromLeft (108).reduced (2, 0));
        addColouredTile.setBounds (mosaicRow.removeFromLeft (110).reduced (2, 0));
        mosaicColour.setBounds (mosaicRow.removeFromLeft (109).reduced (2, 2));
        viewMosaic.setBounds (mosaicRow.removeFromLeft (83).reduced (2, 0));
        deleteMosaic.setBounds (mosaicRow.reduced (2, 0));
        auto readingActions = area.removeFromBottom (28);
        readingMode.setBounds (readingActions.removeFromLeft (157).reduced (2, 0));
        skipColumns.setBounds (readingActions.removeFromLeft (135).reduced (2, 0));
        joinPitches.setBounds (readingActions.removeFromLeft (132).reduced (2, 0));
        editRouting.setBounds (readingActions.reduced (2, 0));
        auto areas = area.removeFromBottom (28);
        preserve.setBounds (areas.removeFromLeft (93).reduced (2, 0));
        exclude.setBounds (areas.removeFromLeft (91).reduced (2, 0));
        clearArea.setBounds (areas.removeFromLeft (76).reduced (2, 0));
        togglePalette.setBounds (areas.removeFromLeft (108).reduced (2, 0));
        fromScore.setBounds (areas.removeFromRight (80).reduced (2, 0));
        editBounds.setBounds (areas.reduced (2, 0));
        auto lineActions = area.removeFromBottom (28);
        addLine.setBounds (lineActions.removeFromLeft (122).reduced (2, 0));
        clearLines.setBounds (lineActions.removeFromLeft (74).reduced (2, 0));
        copy.setBounds (lineActions.removeFromRight (104).reduced (2, 0));
        sendToScore.setBounds (lineActions.removeFromRight (94).reduced (2, 0));
        switchMatrix.setBounds (lineActions.reduced (2, 0));
        editModel.setBounds (lineActions.reduced (2, 0));
        auto pitchActions = area.removeFromBottom (28);
        contractPitch.setBounds (pitchActions.removeFromLeft (153).reduced (2, 2));
        shiftPitch.setBounds (pitchActions.removeFromLeft (145).reduced (2, 2));
        microintervalDepth.setBounds (pitchActions.reduced (2, 2));
        auto filamentActions = area.removeFromBottom (28);
        filamentLabel.setBounds (filamentActions.removeFromLeft (62));
        filamentMode.setBounds (filamentActions.removeFromLeft (154).reduced (2, 0));
        filamentColours.setBounds (filamentActions.removeFromLeft (133).reduced (2, 2));
        fileSettings.setBounds (filamentActions.removeFromRight (73).reduced (2, 0));
        inverseJulia.setBounds (filamentActions.reduced (2, 0));
        auto navigation = area.removeFromBottom (28);
        for (auto* button : {&panLeft, &panRight, &panUp, &panDown})
            button->setBounds (navigation.removeFromLeft (42).reduced (2, 0));
        zoomOut.setBounds (navigation.removeFromLeft (69).reduced (2, 0));
        defaultView.setBounds (navigation.removeFromLeft (84).reduced (2, 0));
        toggleIterationFilter.setBounds (navigation.removeFromRight (88).reduced (2, 0));
        iterationFilter.setBounds (navigation.reduced (2, 0));
        grid = area.reduced (2, 6);
        comparisonGrid = {};
        rgbGrid = {};
        if (showSource)
        {
            rgbGrid = grid.removeFromRight (grid.getWidth() / 2);
            rgbGrid.removeFromLeft (4);
            grid.removeFromRight (4);
            grid.removeFromTop (18);
            rgbGrid.removeFromTop (18);
        }
        else if (comparisonVisible && comparison && areLinkedFractals (view.mode, comparison->viewport.mode))
        {
            comparisonGrid = view.mode == "julia" ? grid.removeFromLeft (grid.getWidth() / 2)
                                                  : grid.removeFromRight (grid.getWidth() / 2);
            if (view.mode == "julia")
            {
                comparisonGrid.removeFromRight (4);
                grid.removeFromLeft (4);
            }
            else
            {
                comparisonGrid.removeFromLeft (4);
                grid.removeFromRight (4);
            }
            comparisonGrid.removeFromTop (18);
            grid.removeFromTop (18);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
        drawGrid (g, matrix, grid, displayColour);
        if (! rgbGrid.isEmpty())
        {
            drawGrid (g, matrix, rgbGrid, std::nullopt, true);
            g.setColour (findColour (juce::Label::textColourId));
            g.drawText ("Work matrix", grid.translated (0, -18).withHeight (18), juce::Justification::centredLeft);
            g.drawText (juce::String (view.mode) + " source RGB",
                        rgbGrid.translated (0, -18).withHeight (18), juce::Justification::centredLeft);
        }
        if (! comparisonGrid.isEmpty())
        {
            const bool juliaActive = view.mode == "julia";
            const auto& source = juliaActive ? comparison->matrix : matrix;
            const auto& sourceGrid = juliaActive ? comparisonGrid : grid;
            const auto& juliaView = juliaActive ? view : comparison->viewport;
            drawGrid (g, comparison->matrix, comparisonGrid);
            const juce::Point<int> origin {
                juce::roundToInt (((juliaView.juliaReal - source.centreX) / source.span + 0.5) * (source.columns - 1)),
                juce::roundToInt (((juliaView.juliaImag - source.centreY) / source.verticalSpan + 0.5) * (source.rows - 1))};
            g.setColour (findColour (juce::Label::textColourId));
            g.drawText (juce::String (juliaActive ? L"Mandelbrot \u00b7 click to change Julia" : L"Julia \u00b7 click to work here"),
                        comparisonGrid.withY (comparisonGrid.getY() - 18).withHeight (18),
                        juce::Justification::centredLeft);
            g.drawText (juce::String (juliaActive ? L"Julia \u00b7 active matrix" : L"Mandelbrot \u00b7 active matrix"),
                        grid.withY (grid.getY() - 18).withHeight (18),
                        juce::Justification::centredLeft);
            if (juce::Rectangle<int> (source.columns, source.rows).contains (origin))
            {
                g.setColour (juce::Colours::white);
                g.drawRect (cellBounds (origin, source, sourceGrid), 2);
            }
        }
        drawOverlays (g, grid);
        if (! rgbGrid.isEmpty())
            drawOverlays (g, rgbGrid);
    }

    void drawOverlays (juce::Graphics& g, juce::Rectangle<int> pane) const
    {
        const auto boundsAt = [&] (juce::Point<int> position) { return cellBounds (position, matrix, pane); };
        const auto matrixPoint = [this, &boundsAt] (double x, double y)
        {
            const auto first = boundsAt ({0, 0}).getCentre().toFloat();
            const auto last = boundsAt ({matrix.columns - 1, matrix.rows - 1}).getCentre().toFloat();
            return juce::Point<float> {first.x + (float) x * (last.x - first.x),
                                       first.y + (float) y * (last.y - first.y)};
        };
        g.setColour (juce::Colours::white);
        for (const auto& [x1, y1, x2, y2] : matrix.exclusionLines)
            g.drawArrow ({matrixPoint (x1, y1), matrixPoint (x2, y2)}, 1.5f, 7.0f, 9.0f);
        if (selected.x >= 0)
        {
            g.setColour (juce::Colours::white);
            g.drawRect (boundsAt (selected), 2);
        }
        if (view.areaMode != "all")
        {
            const auto corner = boundsAt ({(int) std::ceil (view.areaLeft * (matrix.columns - 1) - 1e-10),
                                            (int) std::ceil (view.areaLow * (matrix.rows - 1) - 1e-10)});
            const auto opposite = boundsAt ({(int) std::floor (view.areaRight * (matrix.columns - 1) + 1e-10),
                                              (int) std::floor (view.areaHigh * (matrix.rows - 1) + 1e-10)});
            g.setColour (view.areaMode == "preserve" ? juce::Colour (0xff86dba7)
                                                     : juce::Colour (0xfffba88f));
            if (opposite.getRight() > corner.getX() && corner.getBottom() > opposite.getY())
                g.drawRect (juce::Rectangle<int>::leftTopRightBottom (
                    corner.getX(), opposite.getY(), opposite.getRight(), corner.getBottom()), 2);
        }
        if (! pendingArea.isEmpty())
        {
            const auto corner = boundsAt (pendingArea.getPosition());
            const auto opposite = boundsAt ({pendingArea.getRight() - 1, pendingArea.getBottom() - 1});
            g.setColour (juce::Colours::white);
            g.drawRect (corner.getUnion (opposite), 2);
        }
    }

    void hideCursor()
    {
        lastAction.setVisible (true);
        cursorReadout.setVisible (false);
        details.setVisible (true);
    }

    static juce::String sourceDescription (const Matrix& data, const Matrix::Cell& sample)
    {
        juce::String message;
        const juce::Colour rgb (sample.sourceRgb);
        const auto channels = sample.sourceClass < 0 || data.modeOneRgb.empty()
            ? std::array<double, 3> {rgb.getRed() / 255.0, rgb.getGreen() / 255.0, rgb.getBlue() / 255.0}
            : data.modeOneRgb[(size_t) sample.sourceClass];
        message << "Source RGB #" << juce::String::toHexString ((int) (sample.sourceRgb & 0x00ffffffu))
                                        .paddedLeft ('0', 6).toUpperCase()
                << "  (" << juce::String (channels[0], 5)
                << ", " << juce::String (channels[1], 5)
                << ", " << juce::String (channels[2], 5) << ")";
        return message;
    }

    void mouseExit (const juce::MouseEvent&) override { hideCursor(); }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const auto p = event.getPosition();
        const bool linked = comparison && comparisonGrid.contains (p);
        const auto pane = rgbGrid.contains (p) ? rgbGrid : grid;
        if (! isPairedFractalMode (view.mode) || (! linked && ! pane.contains (p)))
            return hideCursor();

        const auto [index, coord] = linked ? FractalCursor::at (p, comparisonGrid, comparison->matrix)
                                           : FractalCursor::at (p, pane, matrix);
        juce::String text;
        text << "X " << index.x << "   Y " << index.y << "     (" << juce::String (coord.x, 7)
             << ", " << juce::String (coord.y, 7) << ")    ";
        if (linked && view.mode == "mandelbrot")
            text << "Click to work on Julia";
        else if (std::abs (coord.x) > 2.0 || std::abs (coord.y) > 2.0)
            text << "Outside centre range";
        else if (linked)
            text << "Shift-click to set Julia c";
        else if (view.span > 0.01 || matrix.verticalSpan > 0.01)
            text << "Shift-click to zoom";
        const auto& data = linked ? comparison->matrix : matrix;
        const auto sample = data.probe (coord.x, coord.y);
        text << "\nIteration " << sample.escapeCount;
        if (sample.sourceClass < 0)
            text << "   Background";
        else if (sample.sourceClass != sample.escapeCount)
            text << "   Class " << sample.sourceClass;
        if (sample.sourceRgb != 0)
            text << "   " << sourceDescription (data, sample);
        cursorReadout.setText (text, juce::dontSendNotification);
        details.setVisible (false);
        lastAction.setVisible (false);
        cursorReadout.setVisible (true);
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        hideCursor();
        if (comparisonGrid.contains (event.getPosition()))
        {
            if (view.mode == "mandelbrot")
            {
                navigate (comparison->viewport, true);
                return;
            }
            const auto& source = comparison->matrix;
            const auto point = cellAt (event.getPosition(), source, comparisonGrid);
            auto [x, y] = coordinates (point, source);
            if (event.mods.isShiftDown())
            {
                const auto c = FractalCursor::at (event.getPosition(), comparisonGrid, source).coordinate;
                x = c.x;
                y = c.y;
            }
            if (std::abs (x) <= 2.0 && std::abs (y) <= 2.0
                && (std::abs (x - view.juliaReal) > 1e-12 || std::abs (y - view.juliaImag) > 1e-12))
            {
                auto next = view;
                next.juliaReal = x;
                next.juliaImag = y;
                navigate (std::move (next));
            }
            return;
        }
        const auto pane = rgbGrid.contains (event.getPosition()) ? rgbGrid : grid;
        if (! pane.contains (event.getPosition()))
            return;
        if (event.mods.isShiftDown() && isPairedFractalMode (view.mode))
        {
            const auto c = FractalCursor::at (event.getPosition(), pane, matrix).coordinate;
            if (std::abs (c.x) <= 2.0 && std::abs (c.y) <= 2.0
                && (view.span > 0.01 || matrix.verticalSpan > 0.01))
            {
                auto next = view;
                next.x = c.x;
                next.y = c.y;
                scaleSpans (next, 0.5);
                navigate (std::move (next));
            }
            return;
        }
        selected = cellAt (event.getPosition(), matrix, pane);
        pendingArea = {};
        updateControls();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        const auto pane = rgbGrid.contains (event.getMouseDownPosition()) ? rgbGrid : grid;
        if (selected.x < 0 || ! pane.contains (event.getMouseDownPosition()))
            return;
        const auto end = cellAt (event.getPosition(), matrix, pane);
        dragEnd = end;
        const auto left = std::min (selected.x, end.x);
        const auto low = std::min (selected.y, end.y);
        pendingArea = {left, low, std::abs (selected.x - end.x) + 1,
                      std::abs (selected.y - end.y) + 1};
        updateControls();
        repaint();
    }

private:
    guerrero::generator::GeneratedMaterial matrixCloud() const
    {
        guerrero::generator::GeneratedMaterial cloud;
        const auto order = cloudOrder.getSelectedId();
        const bool rightToLeft = order == 3 || order == 4;
        const bool topToBottom = order == 2 || order == 4;
        for (int i = 0; i < matrix.rows; ++i)
        {
            const int row = topToBottom ? matrix.rows - 1 - i : i;
            for (int j = 0; j < matrix.columns; ++j)
            {
                const int column = rightToLeft ? matrix.columns - 1 - j : j;
                const auto& sample = cell ({column, row});
                if (! sample.transferred)
                    continue;
                const auto [x, y] = coordinates ({column, row}, matrix);
                cloud.objectPoints.push_back ({x, y, (double) sample.sourceClass});
                cloud.objectMaterials.push_back (static_cast<guerrero::MaterialId> (
                    sample.edgeMaterial >= 0 ? sample.edgeMaterial : sample.originMaterial >= 0 ? sample.originMaterial
                        : (sample.paletteIndex >= 0 ? sample.paletteIndex : fallbackMaterial)));
            }
        }
        return cloud;
    }

    void chooseCloudFile()
    {
        auto cloud = matrixCloud();
        if (cloud.objectPoints.empty())
            return;
        const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        cloudChooser = std::make_unique<juce::FileChooser> ("Save the matrix point cloud",
            folder.getChildFile ("fractal-matrix.station3d"), cloudFileTypes, true, false, this);
        const juce::Component::SafePointer<FractalMatrixView> safe (this);
        cloudChooser->launchAsync (juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, cloud = std::move (cloud)] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (safe == nullptr || file == juce::File())
                    return;
                const auto error = writePointCloud (file, cloud);
                safe->details.setText (error.isEmpty()
                    ? "Saved " + juce::String ((int) cloud.objectPoints.size()) + " points to " + file.getFileName()
                    : error, juce::dontSendNotification);
            });
    }

    static juce::Point<int> cellAt (juce::Point<int> position, const Matrix& matrix, juce::Rectangle<int> grid)
    {
        const auto x = juce::jlimit (grid.getX(), grid.getRight() - 1, position.x);
        const auto y = juce::jlimit (grid.getY(), grid.getBottom() - 1, position.y);
        return {(x - grid.getX()) * matrix.columns / grid.getWidth(),
                (grid.getBottom() - 1 - y) * matrix.rows / grid.getHeight()};
    }

    const Matrix::Cell& cell (juce::Point<int> position) const
    {
        return matrix.cells[(size_t) (position.y * matrix.columns + position.x)];
    }

    static juce::Rectangle<int> cellBounds (juce::Point<int> position, const Matrix& matrix, juce::Rectangle<int> grid)
    {
        const auto x = [&] (int col) { return grid.getX() + (col * grid.getWidth() + matrix.columns - 1) / matrix.columns; };
        const auto y = [&] (int row) { return grid.getBottom() - (row * grid.getHeight() + matrix.rows - 1) / matrix.rows; };
        return juce::Rectangle<int>::leftTopRightBottom (x (position.x), y (position.y + 1),
                                                          x (position.x + 1), y (position.y));
    }

    static std::optional<juce::Colour> cellColour (const Matrix::Cell& sample)
    {
        if (sample.edgeMaterial >= 0)
            return compositionlab::materialColour (sample.edgeMaterial);
        if (sample.originMaterial >= 0)
            return compositionlab::materialColour (sample.originMaterial);
        if (sample.paletteIndex >= 0)
            return sample.paletteRgb != 0 ? juce::Colour (sample.paletteRgb)
                                          : compositionlab::materialColour (sample.paletteIndex);
        if (sample.sourceClass >= 0)
            return juce::Colour (sample.sourceRgb);
        return std::nullopt;
    }

    static void drawGrid (juce::Graphics& g, const Matrix& matrix, juce::Rectangle<int> grid,
                          std::optional<juce::Colour> displayColour = std::nullopt, bool sourceOnly = false)
    {
        if (grid.isEmpty())
            return;
        // Rasterise dense grids in one pass. Each pixel uses the same cell
        // boundaries as hit testing, including downsampled linked views.
        const bool dense = matrix.cells.size() > 4096;
        juce::Image image;
        std::optional<juce::Image::BitmapData> pixels;
        if (dense)
        {
            image = juce::Image (juce::Image::RGB, grid.getWidth(), grid.getHeight(), false);
            pixels.emplace (image, juce::Image::BitmapData::writeOnly);
        }
        for (int row = 0; row < matrix.rows; ++row)
            for (int column = 0; column < matrix.columns; ++column)
            {
                const auto bounds = cellBounds ({column, row}, matrix, grid);
                if (bounds.isEmpty())
                    continue;
                const auto& sample = matrix.cells[(size_t) (row * matrix.columns + column)];
                auto colour = juce::Colour (sample.sourceClass < 0 && sample.sourceRgb != 0 && ! displayColour
                    ? sample.sourceRgb : 0xff171b24u);
                const auto base = cellColour (sample);
                if (sourceOnly && sample.sourceRgb != 0)
                    colour = juce::Colour (sample.sourceRgb);
                else if (! displayColour && sample.backgroundRgb != 0)
                    colour = juce::Colour (sample.backgroundRgb);
                else if (base && (! displayColour || base == displayColour))
                {
                    colour = *base;
                    if (! sample.transferred)
                        colour = sample.edgeMaterial >= 0 || sample.originMaterial >= 0 || sample.paletteIndex >= 0
                            ? colour.darker (2.5f) : colour.withBrightness (0.30f);
                }
                if (pixels)
                {
                    for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
                        for (int x = bounds.getX(); x < bounds.getRight(); ++x)
                            pixels->setPixelColour (x - grid.getX(), y - grid.getY(), colour);
                }
                else
                {
                    g.setColour (colour);
                    g.fillRect (bounds);
                }
            }
        if (pixels)
        {
            pixels.reset();
            g.drawImageAt (image, grid.getX(), grid.getY());
        }
    }

    static std::pair<double, double> coordinates (juce::Point<int> point, const Matrix& matrix)
    {
        return {matrix.centreX + ((double) point.x / (matrix.columns - 1) - 0.5) * matrix.span,
                matrix.centreY + ((double) point.y / (matrix.rows - 1) - 0.5) * matrix.verticalSpan};
    }

    std::pair<double, double> selectedCoordinates() const
    {
        return coordinates (selected, matrix);
    }

    bool update (const FractalViewport& next, std::optional<bool> showComparison = std::nullopt,
                 std::optional<FractalIterationEdit> iterationEdit = std::nullopt,
                 std::optional<ScoreReading> reading = std::nullopt)
    {
        auto replacement = rebuild (next, iterationEdit, reading);
        if (replacement.matrix.cells.empty())
        {
            details.setText ("The requested view has no work matrix.", juce::dontSendNotification);
            return false;
        }
        if (matrix.usesPalette != replacement.matrix.usesPalette
            || (reading && (reading->palette.first != scoreReading.palette.first
                         || reading->palette.last != scoreReading.palette.last)))
            displayColour.reset();
        const auto action = iterationEdit ? "Changed iteration settings"
            : view.mode != next.mode ? "Switched matrix"
            : view.scoreModel != next.scoreModel ? "Restored score selection"
            : view.juliaReal != next.juliaReal || view.juliaImag != next.juliaImag ? "Changed Julia point"
            : view.x != next.x || view.y != next.y || view.span != next.span || view.verticalSpan != next.verticalSpan
                ? "Changed matrix bounds"
            : reading ? "Updated matrix and score reading" : "Updated matrix filters";
        displayReading (next, std::move (replacement), showComparison, action);
        const bool samplingChanged = iterationEdit
            && (sampling.maxIterations != iterationEdit->sampling.maxIterations
                || sampling.escapeRadius != iterationEdit->sampling.escapeRadius
                || sampling.campos != iterationEdit->sampling.campos
                || sampling.colourModeOne != iterationEdit->sampling.colourModeOne);
        if ((reading || samplingChanged) && comparison)
        {
            auto updatedCompanion = rebuildCompanion (comparison->viewport);
            if (! updatedCompanion.cells.empty())
                comparison->matrix = std::move (updatedCompanion);
            repaint();
        }
        return true;
    }

    bool applyIterationEdit (size_t index, const FractalIterationEdit& edit)
    {
        if (! update (view, std::nullopt, edit))
            return false;
        iterationRanges[index] = edit.range;
        sampling = edit.sampling;
        updateControls();
        return true;
    }

    static juce::String readingSummary (const Matrix& data, const Events& notes, const juce::String& error)
    {
        const auto mode = data.mode == "mandelbrot" ? "Mandelbrot" : data.mode == "julia" ? "Julia"
                        : data.mode == "score-model" ? "Score model" : "Inverse Julia";
        int classified = 0, transferred = 0, pitches = 0;
        for (const auto& sample : data.cells)
        {
            classified += sample.sourceClass >= 0;
            transferred += sample.transferred;
        }
        std::set<guerrero::VoiceId> voices;
        for (const auto& event : notes)
        {
            voices.insert (event.voiceId);
            if (event.pitch)
                pitches += 1 + (int) event.chord.size();
        }
        juce::String result;
        result << mode << "    " << data.columns << " x " << data.rows << "\n"
               << "Classified cells  " << classified << "     Transferable cells  " << transferred << "\n"
               << "Score events  " << (int) notes.size() << "     Pitches  " << pitches
               << "     Voices  " << (int) voices.size();
        if (error.isNotEmpty())
            result << "\n" << error;
        return result;
    }

    static juce::String actionChanges (const Recipe& before, const Recipe& after)
    {
        using Param = guerrero::generator::GeneratorParam;
        static const auto descriptor = guerrero::generator::FractalScapeGenerator().describe();
        juce::String changes;
        for (const auto& spec : descriptor.params)
        {
            const auto prior = before.params.find (spec.key), next = after.params.find (spec.key);
            if (prior == before.params.end() || next == after.params.end())
                continue;
            const auto format = [&spec] (const Param& value) -> juce::String
            {
                if (value.kind == Param::Kind::Boolean)
                    return value.boolean ? "On" : "Off";
                if (value.kind == Param::Kind::Integer)
                    return juce::String ((juce::int64) value.integer);
                if (value.kind == Param::Kind::Number)
                    return juce::String (value.number, 10).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
                for (const auto& choice : spec.choices)
                    if (choice.value == value.text)
                        return juce::String (choice.label);
                if (value.text.empty())
                    return "None";
                if (spec.isList && (spec.key == "fractalScoreModel" || value.text.size() > 64))
                    return juce::String ((int) splitListItems (juce::String (value.text), spec.listSeparator).size()) + " rows";
                return juce::String (value.text);
            };
            const auto oldValue = format (prior->second), newValue = format (next->second);
            if (oldValue == newValue && prior->second.text == next->second.text)
                continue;
            const auto name = spec.label.empty() ? paramMeta (spec.key).label : juce::String (spec.label);
            changes << "\n" << name << "    " << oldValue;
            if (oldValue == newValue)
                changes << " (contents changed)";
            else
                changes << "  ->  " << newValue;
        }
        return changes;
    }

    void displayReading (const FractalViewport& next, Reading replacement, std::optional<bool> showComparison,
                         const juce::String& action)
    {
        const auto previousSummary = currentSummary;
        currentSummary = readingSummary (replacement.matrix, replacement.events, replacement.transferError);
        actionReport = action + "\n\nCurrent\n" + currentSummary + "\n\nPrevious\n" + previousSummary;
        const auto changes = actionChanges (recipe, replacement.recipe);
        if (changes.isNotEmpty())
            actionReport << "\n\nChanged settings" << changes;
        if (areLinkedFractals (view.mode, next.mode))
        {
            comparison = Comparison {view, std::move (matrix)};
            remember (comparison->viewport);
        }
        comparisonVisible = showComparison.value_or (comparisonVisible);
        if (view.mode != next.mode || view.scoreModel != next.scoreModel)
            displayColour.reset();
        view = next;
        view.x = replacement.matrix.centreX;
        view.y = replacement.matrix.centreY;
        view.span = replacement.matrix.span;
        if (next.verticalSpan != 0.0)
            view.verticalSpan = replacement.matrix.verticalSpan;
        matrix = std::move (replacement.matrix);
        events = std::move (replacement.events);
        recipe = std::move (replacement.recipe);
        transferError = std::move (replacement.transferError);
        resized();
        updateControls();
        repaint();
    }

    void showRoutingEditor()
    {
        auto* editor = new juce::AlertWindow ("Matrix transfer settings",
            scoreReading.mode == 7
                ? "Unroll each half across the full duration. The first voice takes rows at or above the centre. The second takes rows below it."
                : scoreReading.mode == 5
                ? "The first two voices receive the upper and lower edges. All cells uses both edges. A shared point goes to the upper voice."
                : scoreReading.mode == 6
                ? "Y sequence reads one pitch per cell, left to right and bottom to top, on the generator voice."
                : "Enter destination voice IDs in transfer order. For column readings, enter one pitch limit or one per destination.",
            juce::MessageBoxIconType::NoIcon, this);
        const auto& routing = scoreReading.routing;
        editor->addComboBox ("direction", {"Forward", "Retrograde"}, "Score direction");
        editor->getComboBoxComponent ("direction")->setSelectedId (routing.retrograde ? 2 : 1);
        if (scoreReading.mode < 6)
        {
            editor->addComboBox ("pitch", {"Image height", "Palette ID"}, "Pitch source");
            editor->getComboBoxComponent ("pitch")->setSelectedId (routing.pitchByPalette ? 2 : 1);
        }
        editor->addComboBox ("edges", {"All cells", "Upper edge", "Lower edge", "Upper and lower edges"}, "Column edges");
        editor->getComboBoxComponent ("edges")->setSelectedId (routing.edges);
        const auto reading = scoreReading.mode;
        if (reading > 1 && reading != 6)
        {
            editor->addTextEditor ("scan", juce::String (routing.scanVoices), "Scan voices (1–128)");
            editor->addTextEditor ("destinations", routing.destinationVoices, "Destination voice IDs");
        }
        if (reading == 5 || reading == 7)
        {
            editor->addTextEditor ("edgeMaterials", routing.edgeMaterials, "Optional upper,lower material IDs (0-255)");
            editor->addTextEditor ("lowerShift", juce::String (routing.lowerShift), "Lower edge shift (quarter tones)");
        }
        if (reading == 2 || reading == 3)
            editor->addTextEditor ("polyphony", routing.voicePolyphony, "Pitches per voice");
        if (reading < 6)
            editor->addTextEditor ("fillLimit", juce::String (scoreReading.model.fill ? scoreReading.model.fillLimit : 0),
                                   "Fill gaps up to this many empty columns (0 off, 1-499)");
        editor->addTextEditor ("breaks", juce::String (scoreReading.model.durationBreaks), "Breaks per duration (0-31)");
        if (reading > 1 && reading < 6)
            editor->addTextBlock ("Fill extends notes within each voice before splitting them. One break gives two attacks.");
        editor->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
        editor->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<FractalMatrixView> safe (this);
        const juce::Component::SafePointer<juce::AlertWindow> dialog (editor);
        editor->getButton ("Apply")->onClick = [safe, dialog, reading]
        {
            if (safe == nullptr || dialog == nullptr || safe->scoreReading.mode != reading)
                return;
            auto next = safe->scoreReading;
            const auto readCount = [&dialog] (const char* key, int maximum, int& value)
            {
                const auto text = dialog->getTextEditorContents (key).trim().toStdString();
                const auto* end = text.data() + text.size();
                const auto parsed = std::from_chars (text.data(), end, value);
                return parsed.ec == std::errc {} && parsed.ptr == end && value >= 0 && value <= maximum;
            };
            int limit = 0;
            if (reading < 6)
            {
                if (! readCount ("fillLimit", 499, limit))
                {
                    dialog->setMessage ("Enter 1 to 499 empty columns, or 0 to turn off gap filling.");
                    return;
                }
                next.model.fill = limit > 0;
                if (next.model.fill)
                    next.model.fillLimit = limit;
            }
            if (! readCount ("breaks", 31, next.model.durationBreaks))
            {
                dialog->setMessage ("Enter a whole number of breaks from 0 to 31.");
                return;
            }
            next.routing.edges = dialog->getComboBoxComponent ("edges")->getSelectedId();
            next.routing.retrograde = dialog->getComboBoxComponent ("direction")->getSelectedId() == 2;
            if (reading < 6)
                next.routing.pitchByPalette = dialog->getComboBoxComponent ("pitch")->getSelectedId() == 2;
            if (reading > 1 && reading != 6)
            {
                int count = 0;
                if (! readCount ("scan", 128, count) || count == 0)
                {
                    dialog->setMessage ("Enter a scan voice count from 1 to 128.");
                    return;
                }
                next.routing.scanVoices = count;
                next.routing.destinationVoices = dialog->getTextEditorContents ("destinations").trim();
            }
            if (reading == 5 || reading == 7)
            {
                next.routing.edgeMaterials = dialog->getTextEditorContents ("edgeMaterials").trim();
                const auto shift = dialog->getTextEditorContents ("lowerShift").trim().toStdString();
                const auto* end = shift.data() + shift.size();
                const auto parsed = std::from_chars (shift.data(), end, next.routing.lowerShift);
                if (parsed.ec != std::errc {} || parsed.ptr != end || next.routing.lowerShift < -127 || next.routing.lowerShift > 127)
                {
                    dialog->setMessage ("Enter a whole lower edge shift from -127 to 127.");
                    return;
                }
            }
            if (reading == 2 || reading == 3)
                next.routing.voicePolyphony = dialog->getTextEditorContents ("polyphony").trim();
            if (safe->update (safe->view, std::nullopt, std::nullopt, next))
            {
                safe->scoreReading = std::move (next);
                dialog->exitModalState (1);
            }
            else
                dialog->setMessage (reading == 5 || reading == 7 ? "Use at least two distinct voices and leave materials empty or enter two IDs from 0 to 255."
                                                  : "Use distinct positive destination voice IDs and valid pitch limits.");
        };
        editor->enterModalState (true, nullptr, true);
    }

    void applyArea (const char* mode)
    {
        auto next = view;
        next.areaMode = mode;
        // Store the gaps between grid samples so rounding in the editable
        // bounds cannot drop a cell that the drag included.
        const auto columns = (double) matrix.columns - 1.0;
        const auto rows = (double) matrix.rows - 1.0;
        next.areaLeft = std::max (0.0, (pendingArea.getX() - 0.5) / columns);
        next.areaRight = std::min (1.0, (pendingArea.getRight() - 0.5) / columns);
        next.areaLow = std::max (0.0, (pendingArea.getY() - 0.5) / rows);
        next.areaHigh = std::min (1.0, (pendingArea.getBottom() - 0.5) / rows);
        update (next);
    }

    double defaultCentreX() const
    {
        return view.mode == "mandelbrot" || view.mode == "score-model" ? -0.5 : 0.0;
    }

    static void scaleSpans (FractalViewport& window, double factor)
    {
        window.span = std::clamp (window.span * factor, 0.01, 6.0);
        if (window.verticalSpan != 0.0)
            window.verticalSpan = std::clamp (window.verticalSpan * factor, 0.01, 6.0);
    }

    void pan (double dx, double dy)
    {
        auto next = view;
        next.x = std::clamp (next.x + dx * next.span * 0.25, -2.0, 2.0);
        next.y = std::clamp (next.y + dy * matrix.verticalSpan * 0.25, -2.0, 2.0);
        navigate (std::move (next));
    }

    bool navigate (FractalViewport next, std::optional<bool> showComparison = std::nullopt,
                   std::optional<ScoreReading> reading = std::nullopt, bool restoreBounds = false)
    {
        HistoryEntry previous {view, comparisonVisible};
        if (update (next, showComparison, std::nullopt, reading))
        {
            if (restoreBounds)
                previous.boundsChange = BoundsChange::Restore;
            else if (view.mode == previous.viewport.mode && isPairedFractalMode (view.mode)
                     && (view.x != previous.viewport.x || view.y != previous.viewport.y
                         || view.span != previous.viewport.span || view.verticalSpan != previous.viewport.verticalSpan))
            {
                boundsHistory[view.mode == "julia" ? 1 : 0].push_back (boundsOf (previous.viewport));
                previous.boundsChange = BoundsChange::Move;
            }
            history.push_back (std::move (previous));
            selected = {-1, -1};
            pendingArea = {};
            updateControls();
            repaint();
            return true;
        }
        return false;
    }

    void updateControls()
    {
        const auto modeId = readingMode.getSelectedId();
        skipColumns.setEnabled (modeId == 2 || modeId == 3 || modeId == 5);
        joinPitches.setEnabled (modeId > 1 && modeId < 6);
        const bool picked = selected.x >= 0;
        const auto [x, y] = selectedCoordinates();
        const bool inRange = std::abs (x) <= 2.0 && std::abs (y) <= 2.0;
        back.setEnabled (! history.empty());
        matrixBack.setButtonText (view.mode == "julia" ? "J. back" : "M. back");
        matrixBack.setEnabled (! boundsHistory[view.mode == "julia" ? 1 : 0].empty());
        switchMatrix.setVisible (comparison.has_value() && areLinkedFractals (view.mode, comparison->viewport.mode));
        editModel.setVisible (view.mode == "score-model");
        inverseJulia.setVisible (view.mode == "julia" || view.mode == "inverse-julia");
        inverseJulia.setButtonText (view.mode == "inverse-julia" ? "Inverse points..." : "Julia inverse...");
        switchMatrix.setButtonText (view.mode == "julia" ? "Work on Mandelbrot" : "Work on Julia");
        iterationFilter.setEnabled (isPairedFractalMode (view.mode));
        toggleIterationFilter.setEnabled (iterationFilter.isEnabled());
        const auto& range = iterationRanges[view.mode == "julia" ? 1 : 0];
        toggleIterationFilter.setButtonText (range.enabled && toggleIterationFilter.isEnabled()
            ? "Disable filter" : "Enable filter");
        iterationFilter.setButtonText (range.enabled && iterationFilter.isEnabled()
            ? "Iterations " + juce::String (range.first) + juce::String::charToString (0x2013) + juce::String (range.last)
            : juce::String ("Iteration filter"));
        zoom.setEnabled (picked && inRange && (view.span > 0.01 || matrix.verticalSpan > 0.01));
        zoomOut.setEnabled (view.span < 6.0 || matrix.verticalSpan < 6.0);
        panLeft.setEnabled (view.x > -2.0);
        panRight.setEnabled (view.x < 2.0);
        panUp.setEnabled (view.y < 2.0);
        panDown.setEnabled (view.y > -2.0);
        defaultView.setEnabled (view.x != defaultCentreX() || view.y != 0.0
                                || view.span != 3.0 || view.verticalSpan != 0.0);
        const bool centreJulia = view.mode == "julia";
        julia.setButtonText (centreJulia ? "Julia centered" : "Julia at point");
        julia.setTooltip (centreJulia ? "Centre Julia on (0, 0) without changing zoom, filters or the Julia parameter"
                                     : "Use the selected Mandelbrot point as the Julia parameter");
        julia.setEnabled (centreJulia ? view.x != 0.0 || view.y != 0.0
                                      : picked && inRange && view.mode == "mandelbrot");
        const auto sample = picked ? cell (selected) : Matrix::Cell {};
        soloColour.setEnabled (displayColour.has_value() || (picked && cellColour (sample).has_value()));
        soloColour.setButtonText (displayColour ? "Show all colours" : "Solo colour");
        const bool usesPalette = sample.paletteIndex >= 0;
        const auto id = juce::String (sample.paletteIndex);
        const bool inPalette = view.paletteIds.isEmpty() ? view.filterPalette == sample.paletteIndex
                                                        : view.paletteIds.contains (id);
        togglePalette.setEnabled (usesPalette);
        togglePalette.setButtonText (usesPalette && inPalette ? "Remove palette ID" : "Add palette ID");
        isolate.setButtonText (usesPalette ? "Keep palette ID" : "Keep this class");
        isolate.setEnabled (sample.sourceClass >= 0
                            && (usesPalette ? sample.paletteIndex != view.filterPalette || view.filterClass >= 0 || ! view.paletteIds.isEmpty()
                                            : sample.sourceClass != view.filterClass));
        unfilter.setEnabled (view.filterClass >= 0 || view.filterPalette >= 0 || ! view.paletteIds.isEmpty());
        preserve.setEnabled (! pendingArea.isEmpty());
        exclude.setEnabled (! pendingArea.isEmpty());
        clearArea.setEnabled (view.areaMode != "all");
        addLine.setEnabled (! pendingArea.isEmpty() && selected != dragEnd && view.exclusionLines.size() < 16);
        clearLines.setEnabled (! view.exclusionLines.isEmpty());
        copy.setEnabled (stage && ! events.empty());
        sendToScore.setEnabled (canSend && ! events.empty());
        filamentColours.setFieldEnabled (filamentMode.getSelectedId() == 3 && ! matrix.usesPalette);
        addToMosaic.setEnabled (! events.empty());
        addColouredTile.setEnabled (! events.empty());
        mosaicColour.setFieldEnabled (! events.empty());
        const bool hasTiles = mosaic.hasTiles();
        viewMosaic.setEnabled (hasTiles);
        deleteMosaic.setEnabled (hasTiles);
        const bool hasCloud = std::any_of (matrix.cells.begin(), matrix.cells.end(),
            [] (const auto& sample) { return sample.transferred; });
        station.setEnabled (openInStation && hasCloud);
        saveCloud.setEnabled (hasCloud);
        const auto mode = view.mode == "mandelbrot" ? "Mandelbrot"
                          : view.mode == "julia" ? "Julia"
                          : view.mode == "score-model" ? "Score model" : "Inverse Julia";
        const juce::String separator (L" \u00b7 ");
        juce::String message (mode);
        if (view.filterClass >= 0)
            message << separator << "Class " << view.filterClass;
        if (matrix.usesPalette && ! view.paletteIds.isEmpty())
            message << separator << "Palette " << view.paletteIds.joinIntoString (", ");
        else if (matrix.usesPalette && view.filterPalette >= 0)
            message << separator << "Palette " << view.filterPalette;
        if (! pendingArea.isEmpty())
            message << separator << pendingArea.getWidth() << juce::String (L" \u00d7 ")
                    << pendingArea.getHeight() << " cells";
        else if (picked)
        {
            message << separator << juce::String (x, 5) << ", " << juce::String (y, 5)
                    << separator << (sample.sourceClass < 0 ? juce::String ("Background")
                                                          : "Class " + juce::String (sample.sourceClass));
            if (sample.escapeCount >= 0)
                message << separator << "Iteration " << sample.escapeCount;
            if (usesPalette && sample.paletteIndex >= 0)
                message << separator << "Palette ID " << sample.paletteIndex;
            if (sample.edgeMaterial >= 0)
                message << separator << "Edge material " << sample.edgeMaterial;
            if (sample.originMaterial >= 0)
                message << separator << "Source material " << sample.originMaterial;
            if (sample.sourceRgb != 0)
            {
                message << "\n" << sourceDescription (matrix, sample);
                if (sample.backgroundRgb != 0)
                    message << "   Work #" << juce::Colour (sample.backgroundRgb).toDisplayString (false);
            }
        }
        else if (transferError.isNotEmpty())
            message << separator << transferError;
        else if (view.mode == "julia" && ! comparisonGrid.isEmpty())
            message << separator << "c = (" << juce::String (view.juliaReal, 5) << ", "
                    << juce::String (view.juliaImag, 5) << ")";
        else
            message << separator << "Select a cell or drag an area";
        juce::String scales;
        if (isPairedFractalMode (view.mode))
        {
            const auto appendScale = [&scales] (const auto& data)
            {
                scales << (data.mode == "julia" ? "J. autoscale " : "M. autoscale ")
                       << juce::String (data.span / 3.0, 8);
                if (data.verticalSpan != data.span)
                    scales << " / " << juce::String (data.verticalSpan / 3.0, 8);
            };
            appendScale (matrix);
            if (comparisonVisible && comparison && areLinkedFractals (view.mode, comparison->viewport.mode))
            {
                scales << separator;
                appendScale (comparison->matrix);
            }
            if (! picked && pendingArea.isEmpty() && transferError.isEmpty())
                message << "\n" << scales;
        }
        editBounds.setTooltip (scales);
        details.setText (message, juce::dontSendNotification);
        details.setTooltip (message);
    }

    struct MatrixBounds { double x, y, span, verticalSpan; };
    static MatrixBounds boundsOf (const FractalViewport& window)
    {
        return {window.x, window.y, window.span, window.verticalSpan};
    }
    std::array<std::vector<MatrixBounds>, 2> boundsHistory;
    enum class BoundsChange { None, Move, Restore };
    struct HistoryEntry
    {
        FractalViewport viewport;
        bool comparisonVisible;
        BoundsChange boundsChange = BoundsChange::None;
    };
    Matrix matrix;
    std::optional<Comparison> comparison;
    bool comparisonVisible = false;
    Events events;
    Recipe recipe;
    juce::String transferError;
    FractalViewport view;
    std::function<Reading (const FractalViewport&, std::optional<FractalIterationEdit>, std::optional<ScoreReading>)> rebuild;
    std::function<void (Events)> stage;
    std::function<void (const FractalViewport&)> remember;
    std::array<FractalIterationRange, 2> iterationRanges;
    FractalSampling sampling;
    std::function<Matrix (const FractalViewport&)> rebuildCompanion;
    int fallbackMaterial;
    std::function<void (const guerrero::generator::GeneratedMaterial&)> openInStation;
    ScoreReading scoreReading;
    juce::ComboBox readingMode;
    juce::TextButton editRouting {"Transfer..."};
    juce::TextButton fileSettings {"Settings..."};
    juce::ToggleButton skipColumns {"Skip empty columns"};
    juce::ToggleButton joinPitches {"Join repeated pitches"};
    compositionlab::ui::LabNumberField contractPitch {"Contract Y", 0, 1, 0.01, 2};
    compositionlab::ui::LabNumberField shiftPitch {"Shift Y", -127, 127, 1};
    compositionlab::ui::LabNumberField microintervalDepth {"Microinterval depth", 0, 1, 0.01, 2};
    juce::Label filamentLabel;
    juce::ComboBox filamentMode;
    compositionlab::ui::LabNumberField filamentColours {"Unit colours", 2, 128, 1};
    MosaicActions mosaic;
    juce::TextButton addToMosaic {"Add to mosaic"};
    juce::TextButton addColouredTile {"Add with colour"};
    compositionlab::ui::LabNumberField mosaicColour {"ID", 0, 255, 1};
    juce::TextButton viewMosaic {"See mosaic"};
    juce::TextButton deleteMosaic {"Delete mosaic"};
    std::vector<HistoryEntry> history;
    juce::Point<int> dragEnd {-1, -1};
    juce::Point<int> selected {-1, -1};
    juce::Rectangle<int> grid;
    juce::Rectangle<int> comparisonGrid, rgbGrid;
    bool showSource = false;
    juce::TextButton compareSource {"See source"};
    juce::Rectangle<int> pendingArea;
    juce::TextButton back {"Back"}, matrixBack;
    juce::TextButton zoom {"Zoom in"};
    juce::TextButton togglePalette {"Add palette ID"};
    juce::TextButton addLine {"Add exclusion line"};
    juce::TextButton clearLines {"Clear lines"};
    juce::TextButton copy {"Copy for paste"};
    juce::TextButton sendToScore {"Send to score"};
    bool canSend = false;
    juce::TextButton station {"3D Station"};
    juce::TextButton saveCloud {"Save 3D file..."};
    juce::Label cloudOrderLabel;
    juce::ComboBox cloudOrder;
    std::unique_ptr<juce::FileChooser> cloudChooser;
    juce::TextButton switchMatrix;
    juce::TextButton iterationFilter;
    juce::TextButton toggleIterationFilter;
    juce::TextButton zoomOut {"Zoom out"};
    juce::TextButton panLeft {"Left"};
    juce::TextButton panRight {"Right"};
    juce::TextButton panUp {"Up"};
    juce::TextButton panDown {"Down"};
    juce::TextButton defaultView {"Default view"};
    juce::TextButton editBounds {"Bounds..."};
    juce::TextButton editColourFilter {"Colour filter..."};
    juce::TextButton fromScore {"From score"};
    juce::TextButton editModel {"Model settings..."};
    juce::TextButton inverseJulia {"Julia inverse..."};
    juce::TextButton julia {"Julia at point"};
    juce::TextButton isolate {"Keep this class"};
    juce::TextButton unfilter {"Clear class filter"};
    juce::TextButton preserve {"Preserve area"};
    juce::TextButton exclude {"Exclude area"};
    juce::TextButton clearArea {"Clear area"};
    std::optional<juce::Colour> displayColour;
    juce::TextButton soloColour {"Solo colour"};
    juce::Label details, cursorReadout;
    juce::TextButton lastAction {"Last action"};
    juce::String currentSummary, actionReport;
};

guerrero::generator::GeneratorResult generateVisibleSpectrum (
    guerrero::generator::GeneratorParams params,
    const std::vector<guerrero::generator::SpectralLine>& selected,
    const guerrero::generator::SpectrumPitchMapping& mapping)
{
    using guerrero::generator::GeneratorParam;
    std::string wavelengths;
    const bool useBands = params.at ("spectrumDynamics").boolean;
    for (const auto& line : selected)
    {
        char buffer[32];
        const auto converted = std::to_chars (buffer, buffer + sizeof (buffer), line.wavelengthNm);
        if (converted.ec != std::errc {})
        {
            guerrero::generator::GeneratorResult result;
            result.error = "A wavelength could not be read.";
            return result;
        }
        if (! wavelengths.empty())
            wavelengths += ',';
        wavelengths.append (buffer, converted.ptr);
        if (useBands && line.relativeIntensity > 0)
            wavelengths += ":" + std::to_string (line.relativeIntensity);
    }
    if (useBands && ! selected.empty())
        params["spectrumPeak"] = GeneratorParam::makeInteger (selected.front().sourcePeak);
    params["wavelengths"] = GeneratorParam::makeText (std::move (wavelengths));
    params["lowPitch"] = GeneratorParam::makeInteger (mapping.low);
    params["highPitch"] = GeneratorParam::makeInteger (mapping.high);
    params["spectrumContractor"] = GeneratorParam::makeNumber (mapping.contractor);
    params["spectrumTranspose"] = GeneratorParam::makeInteger (mapping.transpose);
    return guerrero::generator::SpectraToPitchGenerator().generate (params, 0);
}

class LSystemMaterialPicker final : public juce::Component
{
public:
    LSystemMaterialPicker (const juce::StringArray& selected,
                           std::function<void (const juce::StringArray&)> apply)
    {
        std::set<int> active;
        for (const auto& entry : selected)
            if (entry.isNotEmpty() && entry.length() <= 9 && entry.containsOnly ("0123456789"))
                active.insert (entry.getIntValue());
        hint.setText ("Select materials to keep. An empty selection keeps all materials.", juce::dontSendNotification);
        addAndMakeVisible (hint);
        for (size_t i = 0; i < swatches.size(); ++i)
        {
            auto& button = swatches[i];
            const auto id = (int) i;
            const auto colour = compositionlab::materialColour (id);
            button.setButtonText (juce::String (id));
            button.setTitle ("Material " + juce::String (id));
            button.setClickingTogglesState (true);
            button.setColour (juce::TextButton::buttonColourId, colour.interpolatedWith (juce::Colour (0xff171b24), 0.62f));
            button.setColour (juce::TextButton::buttonOnColourId, colour);
            button.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
            button.setColour (juce::TextButton::textColourOnId, colour.contrasting());
            button.setToggleState (active.count (id) != 0, juce::dontSendNotification);
            addAndMakeVisible (button);
        }
        clearButton.onClick = [this]
        {
            for (auto& swatch : swatches)
                swatch.setToggleState (false, juce::dontSendNotification);
        };
        applyButton.onClick = [this, apply = std::move (apply)]
        {
            juce::StringArray activeIds;
            for (const auto& swatch : swatches)
                if (swatch.getToggleState())
                    activeIds.add (swatch.getButtonText());
            apply (activeIds);
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addAndMakeVisible (clearButton);
        addAndMakeVisible (applyButton);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        hint.setBounds (area.removeFromTop (28));
        auto actions = area.removeFromBottom (30);
        applyButton.setBounds (actions.removeFromRight (84).reduced (2, 1));
        clearButton.setBounds (actions.removeFromRight (116).reduced (2, 1));
        const auto width = area.getWidth() / 16;
        const auto height = area.getHeight() / 16;
        for (int i = 0; i < (int) swatches.size(); ++i)
            swatches[(size_t) i].setBounds (area.getX() + i % 16 * width, area.getY() + i / 16 * height,
                                           width - 2, height - 2);
    }

private:
    std::array<juce::TextButton, 256> swatches;
    juce::TextButton clearButton {"Clear selection"};
    juce::TextButton applyButton {"Apply"};
    juce::Label hint;
};

class TerritoryPicker final : public juce::Component
{
public:
    TerritoryPicker (int levels, const juce::StringArray& selected,
                     const std::vector<std::pair<int, int>>& assignments,
                     std::function<juce::String (const juce::StringArray&)> apply)
    {
        for (int i = 1; i <= levels; ++i)
        {
            const auto number = juce::String (i);
            const auto [material, source] = assignments[(size_t) i - 1];
            territoryMaterials.push_back (material);
            auto button = std::make_unique<juce::ToggleButton>();
            button->setButtonText (number);
            button->setTitle ("Territory " + number);
            button->setTooltip ("Territory " + number + " · Material " + juce::String (material)
                + (source == i ? " · Original contour" : " · Contour from " + juce::String (source)));
            button->setToggleState (selected.contains (number), juce::dontSendNotification);
            button->onClick = [this]
            {
                applyButton.setEnabled (std::any_of (territories.begin(), territories.end(),
                    [] (const auto& territory) { return territory->getToggleState(); }));
            };
            addAndMakeVisible (*button);
            territories.push_back (std::move (button));
        }
        addAndMakeVisible (allButton);
        addAndMakeVisible (clearButton);
        addAndMakeVisible (applyButton);
        addAndMakeVisible (feedback);
        feedback.setColour (juce::Label::textColourId, compositionlab::ui::labErrorColour());
        applyButton.setEnabled (! selected.isEmpty());
        allButton.onClick = [this]
        {
            for (auto& territory : territories)
                territory->setToggleState (true, juce::dontSendNotification);
            applyButton.setEnabled (true);
        };
        clearButton.onClick = [this]
        {
            for (auto& territory : territories)
                territory->setToggleState (false, juce::dontSendNotification);
            applyButton.setEnabled (false);
        };
        applyButton.onClick = [this, apply = std::move (apply)]
        {
            juce::StringArray active;
            for (const auto& territory : territories)
                if (territory->getToggleState())
                    active.add (territory->getButtonText());
            if (static_cast<size_t> (active.size()) == territories.size())
                active.clear();
            if (const auto error = apply (active); error.isNotEmpty())
            {
                feedback.setText (error, juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        setSize (540, 72 + static_cast<int> ((territories.size() + 9) / 10) * 28);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        auto buttons = area.removeFromBottom (28);
        allButton.setBounds (buttons.removeFromLeft (108).reduced (2, 0));
        clearButton.setBounds (buttons.removeFromLeft (88).reduced (2, 0));
        applyButton.setBounds (buttons.removeFromRight (100).reduced (2, 0));
        feedback.setBounds (area.removeFromBottom (24));
        const auto width = area.getWidth() / 10;
        auto row = area.removeFromTop (28);
        for (size_t i = 0; i < territories.size(); ++i)
        {
            if (i > 0 && i % 10 == 0)
                row = area.removeFromTop (28);
            territories[i]->setBounds (row.removeFromLeft (width));
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        for (size_t i = 0; i < territories.size(); ++i)
        {
            const auto bounds = territories[i]->getBounds().reduced (1, 0);
            g.setColour (compositionlab::materialColour (territoryMaterials[i]));
            g.fillRect (bounds.withTop (bounds.getBottom() - 3));
        }
    }

private:
    std::vector<std::unique_ptr<juce::ToggleButton>> territories;
    std::vector<int> territoryMaterials;
    juce::TextButton allButton {"Select all"};
    juce::TextButton clearButton {"Clear"};
    juce::TextButton applyButton {"Apply"};
    juce::Label feedback;
};

void openImageTerritoryPicker (juce::Component& target, const guerrero::generator::GeneratorParams& params,
                               std::function<juce::String (const juce::StringArray&)> apply);

void openTerritoryCopyDialog (juce::Component& target, int levels, bool contour,
                              std::function<juce::String (int, int)> copy)
{
    juce::StringArray territories;
    for (int i = 1; i <= levels; ++i)
        territories.add (juce::String (i));
    auto* alert = new juce::AlertWindow (contour ? "Copy contour" : "Copy colour", {},
                                        juce::MessageBoxIconType::NoIcon, &target);
    alert->addComboBox ("source", territories, "Source territory");
    alert->addComboBox ("destination", territories, "Destination territory");
    alert->getComboBoxComponent ("source")->setSelectedId (1, juce::dontSendNotification);
    alert->getComboBoxComponent ("destination")->setSelectedId (2, juce::dontSendNotification);
    alert->addButton ("Copy", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const juce::Component::SafePointer<juce::AlertWindow> dialog (alert);
    alert->getButton ("Copy")->onClick = [dialog, copy = std::move (copy)]
    {
        if (dialog == nullptr)
            return;
        const auto error = copy (dialog->getComboBoxComponent ("source")->getSelectedId(),
                                 dialog->getComboBoxComponent ("destination")->getSelectedId());
        if (error.isNotEmpty())
            dialog->setMessage (error);
        else
            dialog->exitModalState (1);
    };
    alert->enterModalState (true, nullptr, true);
}

using GrammarParams = guerrero::generator::GeneratorParams;

enum class ExampleDrawing { keep, tutorial, tree };

void applyExampleDrawing (GeneratorLabPanel& panel, ExampleDrawing drawing)
{
    if (drawing == ExampleDrawing::keep)
        return;
    const bool radial = drawing == ExampleDrawing::tree;
    panel.setParameterBoolean ("lsystemPlusRight", ! radial, false);
    panel.setParameterNumber ("lsystemObjects", radial ? 5 : 1, false);
    panel.setParameterNumber ("lsystemAdvanceZ", radial ? 72 : 0, false);
    panel.setParameterNumber ("lsystemAdvanceY", 0, false);
    panel.setParameterNumber ("lsystemAdvanceX", 0, false);
    panel.setParameterNumber ("angleDegrees", 45, false);
    for (const auto* key : {"iterationAngleDegrees", "phiDegrees", "xAngleDegrees", "globalRotateX",
                            "globalRotateY", "globalRotateZ", "stepNoise", "thetaNoise", "phiNoise", "xAngleNoise"})
        panel.setParameterNumber (key, 0, false);
    panel.setParameterNumber ("stepLength", 10, false);
    panel.setParameterNumber ("lsystemSystemScale", radial ? 5 : 1, false);
    if (radial)
        panel.setParameterNumber ("globalRotateZ", -90, false);
    panel.setParameterChoice ("globalRotationOrder", "zyx", false);
    panel.setParameterNumber ("branchContractor", 0.618, false);
}

GrammarParams grammarPreset (int passes, bool radial = false)
{
    using guerrero::generator::GeneratorParam;
    guerrero::generator::GeneratorParams grammar;
    for (const auto& spec : guerrero::generator::LSystemGenerator().describe().params)
    {
        if (spec.key == "growthAvoidFirst" || spec.key == "growthLastBranch" || spec.key == "growthAlternateSides")
            grammar.emplace (spec.key, GeneratorParam::makeBoolean (spec.defaultBoolean));
        else if (spec.key == "growthAxes" || spec.key == "growthAlternateAxes" || spec.key == "growthReverseAxes")
            grammar.emplace (spec.key, GeneratorParam::makeText (spec.defaultText));
        else if (spec.key == "iterations" || spec.key == "growthIterations")
            grammar.emplace (spec.key, GeneratorParam::makeInteger (static_cast<std::int64_t> (spec.defaultValue)));
        else if (spec.key == "rules" || spec.key == "axiom" || spec.key == "localRulesW"
                 || spec.key == "localRulesX" || spec.key == "localRulesY" || spec.key == "localRulesZ")
            grammar.emplace (spec.key, GeneratorParam::makeText (spec.defaultText));
    }

    if (passes > 0)
    {
        // Tutorial 09 shows the same grammar at one and three rewrites (181312, 181359).
        grammar["axiom"] = GeneratorParam::makeText (radial ? "F+[F]" : "F+[F-F]");
        grammar["rules"] = GeneratorParam::makeText (radial ? "F=F[+F-F[-F+F]+F-F[+F]]" : "F=F[+F[--F]-F]");
        grammar["iterations"] = GeneratorParam::makeInteger (passes);
        grammar["growthIterations"] = GeneratorParam::makeInteger (0);
        grammar["growthAvoidFirst"] = GeneratorParam::makeBoolean (true);
        grammar["growthAlternateAxes"] = GeneratorParam::makeText ("z");
        // The third row ("Change toggle") is also checked for Z in both examples.
        grammar["growthReverseAxes"] = GeneratorParam::makeText ("z");
    }
    return grammar;
}

juce::String grammarGuideText()
{
    return
        "Axiom and rules\n"
        "The axiom is the starting string. Each iteration replaces symbols with their rule. "
        "Enter one rule per row, such as F=F[+F]F[-F]. In the local W, X, Y and Z fields, "
        "enter only the replacement string.\n\n"
        "Drawing\n"
        "F draws a step. f takes the same step in silence.\n"
        "+ and - turn by the current theta angle. With Campos turns enabled, "
        "+ turns right and - turns left in XY. Otherwise + turns left and - turns right. "
        "P and Q turn by phi. "
        "R and S turn about the X axis.\n"
        "(45) sets the theta turn to 45 degrees. ?30? sets phi to 30. "
        "{-15} sets the X-axis turn to -15.\n\n"
        "Branches and positions\n"
        "[ saves the turtle state and opens a branch. ] ends the branch and restores the state. "
        "> saves only the current position. < restores that position and keeps the current heading.\n\n"
        "Grafts\n"
        "A, B, C and D draw the corresponding graft slots. "
        "a, b, c and d follow those grafts silently. "
        "Use From Campos to capture selected score notes into a slot.\n\n"
        "Try an axiom of F[+F]-F with no rules and zero iterations. "
        "Open Work L-system to inspect the two trunk segments and the branch.";
}

GrammarParams modelSettings (const GrammarParams& params)
{
    GrammarParams model;
    for (const auto* key : {"lsystemSymbolDurations", "lsystemSectionSplits", "lsystemSectionMaterials",
                            "lsystemSectionVoices", "lsystemSymbolInstruments", "lsystemAbsoluteDurations"})
        model.emplace (key, params.at (key));
    return model;
}

bool saveGrammarText (const juce::File& file, const juce::String& text, juce::Label& feedback)
{
    const bool saved = file.replaceWithText (text);
    feedback.setText (saved ? "Saved expanded grammar to " + file.getFileName()
                            : "Could not write " + file.getFullPathName(), juce::dontSendNotification);
    return saved;
}

void chooseGrammarText (std::unique_ptr<juce::FileChooser>& picker, juce::Label& feedback, juce::String text)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    picker = std::make_unique<juce::FileChooser> (
        "Save resulting L-system text", folder.getChildFile ("l-system.txt"), "*.txt");
    const auto safe = juce::Component::SafePointer<juce::Label> (&feedback);
    picker->launchAsync (juce::FileBrowserComponent::saveMode
                             | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, text = std::move (text)] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe && file != juce::File())
                saveGrammarText (file, text, *safe);
        });
}

class LSystemGrammarEditor final : public juce::Component
{
    using Params = guerrero::generator::GeneratorParams;
    using Param = guerrero::generator::GeneratorParam;
    using Engine = guerrero::generator::LSystemGenerator;
    static constexpr std::array<const char*, 6> keys {
        "rules", "axiom", "localRulesW", "localRulesX", "localRulesY", "localRulesZ"};
    static constexpr std::array<const char*, 6> titles {"Rules", "Axiom", "W", "X", "Y", "Z"};

public:
    LSystemGrammarEditor (const Params& input, const std::optional<Params>& saved,
                          const std::vector<Params>& bank, std::optional<size_t> selected,
                          std::function<void (const Params&, const std::optional<Params>&,
                                              const std::vector<Params>&, std::optional<size_t>, ExampleDrawing)> commit)
        : models (bank), current (selected), settings (modelSettings (input)),
          reserved (saved)
    {
        hint.setText ("Enter the F production or rules like F=FF;A=F[+F].",
                      juce::dontSendNotification);
        addAndMakeVisible (hint);
        for (size_t i = 0; i < fields.size(); ++i)
        {
            auto& field = fields[i];
            labels[i].setText (titles[i], juce::dontSendNotification);
            addAndMakeVisible (labels[i]);
            field.setTitle (titles[i]);
            field.setMultiLine (i < 2, true);
            field.setText (fieldText (input, i), false);
            field.onTextChange = [this] { clearResult(); };
            addAndMakeVisible (field);
        }
        constexpr std::array<const char*, 3> names {"Branch axes", "Alternate sides", "Reverse starting turns"};
        for (size_t row = 0; row < axes.size(); ++row)
        {
            axisLabels[row].setText (names[row], juce::dontSendNotification);
            addAndMakeVisible (axisLabels[row]);
            for (size_t col = 0; col < axes[row].size(); ++col)
            {
                auto& box = axes[row][col];
                const auto letter = juce::String::charToString ("ZYX"[col]);
                box.setButtonText (letter);
                box.setTitle (juce::String (names[row]) + " " + letter);
                box.setComponentID (juce::String (axisKeys[row]) + letter);
                if (row == 0)
                    box.onClick = [this] { updateAxes(); };
                addAndMakeVisible (box);
            }
        }
        addAndMakeVisible (skipFirst);
        addAndMakeVisible (includeLast);
        passes.setTitle ("Growth passes");
        passes.setComponentID ("growthIterations");
        for (int i = 0; i <= 6; ++i)
            passes.addItem (juce::String (i) + (i == 1 ? " pass" : " passes"), i + 1);
        showGrowth (input);
        addAndMakeVisible (passes);
        restore.setEnabled (reserved.has_value());
        reserve.onClick = [this]
        {
            auto draft = parameters();
            const auto error = Engine::validateRules (draft);
            if (error.empty())
            {
                reserved = std::move (draft);
                restore.setEnabled (true);
            }
            report (error, "Reserved the main and local productions.");
        };
        restore.onClick = [this]
        {
            if (reserved)
                showProductions (*reserved);
        };
        grow.onClick = [this]
        {
            auto draft = parameters();
            const auto error = Engine::growRules (draft);
            if (! error.empty())
                return report (error, {});
            if (passes.getSelectedItemIndex() == 0)
                return report ({}, "Zero passes. Rules unchanged.");
            if (! reserved)
            {
                reserved = parameters();
                restore.setEnabled (true);
            }
            showProductions (draft);
        };
        model.setTitle ("Draft model");
        model.setComponentID ("draftModel");
        model.setTextWhenNothingSelected ("Choose model");
        model.onChange = [this]
        {
            const int index = model.getSelectedItemIndex();
            if (index >= 0)
                loadModel ((size_t) index);
        };
        addAndMakeVisible (model);
        for (auto* button : {&add, &remove, &previous, &next, &save})
            addAndMakeVisible (*button);
        previous.onClick = [this] { loadModel (current.value_or (models.size()) - 1); };
        next.onClick = [this] { loadModel (current ? *current + 1 : 0); };
        add.onClick = [this]
        {
            const auto draft = parameters();
            if (! expand (draft))
                return;
            auto snapshot = settings;
            for (const auto* key : keys)
                snapshot.emplace (key, draft.at (key));
            snapshot.emplace ("iterations", draft.at ("iterations"));
            models.push_back (std::move (snapshot));
            current = models.size() - 1;
            refreshModels();
            report ({}, "Added model " + juce::String ((int) models.size()) + ". Apply to keep it.");
        };
        remove.onClick = [this]
        {
            if (! current)
                return;
            models.erase (models.begin() + (std::ptrdiff_t) *current);
            current.reset();
            refreshModels();
            report ({}, "Removed model from the draft. Apply to keep this change.");
        };
        save.onClick = [this]
        {
            if (expand (parameters()))
                chooseGrammarText (picker, message, result.getText());
        };
        refreshModels();
        iterations.setTitle ("Iterations");
        iterations.setComponentID ("iterations");
        for (int i = 0; i <= 6; ++i)
            iterations.addItem (juce::String (i) + (i == 1 ? " iteration" : " iterations"), i + 1);
        iterations.setSelectedId ((int) input.at ("iterations").integer + 1, juce::dontSendNotification);
        iterations.onChange = [this] { clearResult(); };
        addAndMakeVisible (iterations);
        result.setTitle ("Expanded axiom");
        result.setMultiLine (true, true);
        result.setReadOnly (true);
        addAndMakeVisible (result);
        addAndMakeVisible (message);
        for (auto* button : {&rules, &work, &apply, &cancel, &grow, &reserve, &restore})
            addAndMakeVisible (*button);
        rules.onClick = [this]
        {
            const auto error = Engine::validateRules (parameters());
            report (error, "Rules are valid.");
        };
        work.onClick = [this] { expand (parameters()); };
        apply.onClick = [this, commit = std::move (commit)]
        {
            const auto candidate = parameters();
            if (expand (candidate))
            {
                commit (candidate, reserved, models, current,
                        useDrawing.getToggleState() ? drawing : ExampleDrawing::keep);
                close (1);
            }
        };
        cancel.onClick = [this] { close (0); };
        for (auto* button : {&defaults, &alphabet, &validate})
            addAndMakeVisible (*button);
        defaults.onClick = [this] { loadPreset (0); };
        examples.setTitle ("Campos examples");
        examples.setComponentID ("grammarExamples");
        examples.setTextWhenNothingSelected ("Load example...");
        examples.addItem ("Campos Example 1", 1);
        examples.addItem ("Example 1 (3 iterations)", 2);
        examples.addItem ("Five-object tree", 3);
        examples.onChange = [this]
        {
            const auto choice = examples.getSelectedId();
            if (choice > 0)
                loadPreset (choice == 1 ? 1 : 3, choice == 3);
            examples.setSelectedId (0, juce::dontSendNotification);
        };
        addAndMakeVisible (examples);
        useDrawing.setEnabled (false);
        useDrawing.setTooltip ("Also apply the example's scale, turns, noise, rotations and object count on Apply.");
        addAndMakeVisible (useDrawing);
        guide.setTitle ("L-system alphabet");
        guide.setMultiLine (true, true);
        guide.setReadOnly (true);
        guide.setText (grammarGuideText(), false);
        guide.moveCaretToTop (false);
        addChildComponent (guide);
        alphabet.onClick = [this] { showGuide (! guide.isVisible()); };
        validate.onClick = [this]
        {
            const auto error = Engine::validateAxiom (parameters());
            report (error, "Expanded axiom is valid.");
        };
        setSize (640, 644);
        expand (parameters());
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced (12);
        auto presets = body.removeFromTop (34).reduced (0, 3);
        defaults.setBounds (presets.removeFromLeft (154));
        examples.setBounds (presets.removeFromLeft (182).reduced (4, 0));
        alphabet.setBounds (presets.removeFromRight (128));
        validate.setBounds (presets.reduced (4, 0));
        auto guidance = body.removeFromTop (28);
        useDrawing.setBounds (guidance.removeFromRight (254));
        hint.setBounds (guidance);
        for (size_t i = 0; i < fields.size(); ++i)
        {
            auto row = body.removeFromTop (i < 2 ? 52 : 30).reduced (0, 2);
            labels[i].setBounds (row.removeFromLeft (58));
            fields[i].setBounds (row);
        }
        auto library = body.removeFromTop (34).reduced (0, 4);
        previous.setBounds (library.removeFromLeft (30));
        model.setBounds (library.removeFromLeft (144).reduced (3, 0));
        next.setBounds (library.removeFromLeft (30));
        add.setBounds (library.removeFromLeft (102).reduced (3, 0));
        remove.setBounds (library.removeFromLeft (124));
        save.setBounds (library.removeFromRight (162));
        auto growth = body.removeFromTop (96).reduced (0, 3);
        auto grid = growth.removeFromLeft (322);
        for (size_t i = 0; i < axes.size(); ++i)
        {
            auto row = grid.removeFromTop (30);
            axisLabels[i].setBounds (row.removeFromLeft (172));
            for (auto& box : axes[i])
                box.setBounds (row.removeFromLeft (48));
        }
        auto options = growth.removeFromTop (30);
        skipFirst.setBounds (options.removeFromLeft (150));
        includeLast.setBounds (options);
        auto actions = growth.removeFromTop (30).reduced (2, 2);
        passes.setBounds (actions.removeFromLeft (134));
        grow.setBounds (actions.withTrimmedLeft (4));
        auto recovery = growth.reduced (2, 2);
        reserve.setBounds (recovery.removeFromLeft (134));
        restore.setBounds (recovery.withTrimmedLeft (4));
        auto controls = body.removeFromTop (36).reduced (0, 4);
        iterations.setBounds (controls.removeFromLeft (134));
        rules.setBounds (controls.removeFromLeft (118).reduced (3, 0));
        work.setBounds (controls.removeFromLeft (86));
        apply.setBounds (controls.removeFromRight (84));
        cancel.setBounds (controls.removeFromRight (84).reduced (4, 0));
        message.setBounds (body.removeFromTop (34));
        result.setBounds (body);
        guide.setBounds (body);
    }

    bool saveDraft (const juce::File& file)
    {
        return expand (parameters()) && saveGrammarText (file, result.getText(), message);
    }

private:
    void showGuide (bool visible)
    {
        guide.setVisible (visible);
        result.setVisible (! visible);
        alphabet.setButtonText (visible ? "Show result" : "Alphabet");
    }

    void setDrawingOption (ExampleDrawing option)
    {
        drawing = option;
        useDrawing.setToggleState (false, juce::dontSendNotification);
        useDrawing.setEnabled (option != ExampleDrawing::keep);
        useDrawing.setButtonText (option == ExampleDrawing::tree ? "Use five-object tree settings"
            : option == ExampleDrawing::tutorial ? "Use Example 1 drawing settings" : "Use example drawing settings");
    }

    void loadPreset (int depth, bool radial = false)
    {
        current.reset();
        refreshModels();
        setDrawingOption (depth == 0 ? ExampleDrawing::keep
            : radial ? ExampleDrawing::tree : ExampleDrawing::tutorial);
        const auto preset = grammarPreset (depth, radial);
        showGrowth (preset);
        showGrammar (preset);
    }

    void showGrowth (const Params& input)
    {
        passes.setSelectedItemIndex ((int) input.at ("growthIterations").integer, juce::dontSendNotification);
        skipFirst.setToggleState (input.at ("growthAvoidFirst").boolean, juce::dontSendNotification);
        includeLast.setToggleState (input.at ("growthLastBranch").boolean, juce::dontSendNotification);
        alternateFallback = input.at ("growthAlternateAxes").text;
        for (size_t row = 0; row < axes.size(); ++row)
            for (size_t col = 0; col < axes[row].size(); ++col)
                axes[row][col].setToggleState ((row != 1 || input.at ("growthAlternateSides").boolean)
                    && input.at (axisKeys[row]).text.find ("zyx"[col]) != std::string::npos, juce::dontSendNotification);
        updateAxes();
    }

    void refreshModels()
    {
        model.clear (juce::dontSendNotification);
        for (size_t i = 0; i < models.size(); ++i)
            model.addItem ("Model " + juce::String ((int) i + 1), (int) i + 1);
        model.setSelectedId (current ? (int) *current + 1 : 0, juce::dontSendNotification);
        model.setEnabled (! models.empty());
        remove.setEnabled (current.has_value());
        previous.setEnabled (current.value_or (models.size()) > 0);
        next.setEnabled ((current ? *current + 1 : 0) < models.size());
    }

    void loadModel (size_t index)
    {
        if (index >= models.size())
            return;
        current = index;
        const auto& snapshot = models[index];
        setDrawingOption (ExampleDrawing::keep);
        settings = modelSettings (snapshot);
        showGrammar (snapshot);
        refreshModels();
    }

    void showGrammar (const Params& snapshot)
    {
        fields[1].setText (fieldText (snapshot, 1), false);
        iterations.setSelectedId ((int) snapshot.at ("iterations").integer + 1, juce::dontSendNotification);
        showProductions (snapshot);
    }

    static juce::String fieldText (const Params& params, size_t i)
    {
        auto text = juce::String (params.at (keys[i]).text);
        if (i == 0 && text.startsWith ("F=") && ! text.containsChar (';') && text.length() > 2)
            return text.substring (2);
        return text;
    }

    void showProductions (const Params& draft)
    {
        for (size_t i = 0; i < fields.size(); ++i)
            if (i != 1)
                fields[i].setText (fieldText (draft, i), false);
        expand (parameters());
    }

    std::string axisChoice (size_t row) const
    {
        std::string value;
        for (size_t col = 0; col < axes[row].size(); ++col)
            if (axes[row][col].getToggleState())
                value += "zyx"[col];
        return value;
    }

    void updateAxes()
    {
        const bool valid = ! axisChoice (0).empty();
        grow.setEnabled (valid);
        apply.setEnabled (valid);
        axisLabels[0].setText (valid ? "Branch axes" : "Choose a branch axis", juce::dontSendNotification);
    }

    Params parameters() const
    {
        Params params = settings;
        params["growthIterations"] = Param::makeInteger (passes.getSelectedItemIndex());
        params["growthAvoidFirst"] = Param::makeBoolean (skipFirst.getToggleState());
        params["growthLastBranch"] = Param::makeBoolean (includeLast.getToggleState());
        params["growthAlternateSides"] = Param::makeBoolean (! axisChoice (1).empty());
        for (size_t i = 0; i < axes.size(); ++i)
        {
            const auto value = axisChoice (i);
            params[axisKeys[i]] = Param::makeText (i == 1 && value.empty() ? alternateFallback : value);
        }
        for (size_t i = 0; i < fields.size(); ++i)
        {
            auto text = fields[i].getText();
            if (i == 0 && text.trim().isNotEmpty() && ! text.containsAnyOf ("=;"))
                text = "F=" + text.trim();
            params[keys[i]] = Param::makeText (text.toStdString());
        }
        params["iterations"] = Param::makeInteger (iterations.getSelectedId() - 1);
        return params;
    }

    void report (const std::string& error, const juce::String& success)
    {
        message.setColour (juce::Label::textColourId, juce::Colour (error.empty() ? 0xff95d4ad : 0xffffa4a4));
        message.setText (error.empty() ? success : juce::String (error), juce::dontSendNotification);
    }

    void clearResult()
    {
        result.clear();
        message.setText ("Press Work to preview the expanded axiom.", juce::dontSendNotification);
        message.setColour (juce::Label::textColourId, juce::Colours::white);
    }

    bool expand (const Params& params)
    {
        std::string text;
        showGuide (false);
        const auto error = Engine::expandedText (params, text);
        const auto expanded = juce::String (text);
        result.setText (expanded, false);
        result.moveCaretToTop (false);
        report (error, "Expanded axiom (" + juce::String (expanded.length()) + " characters)");
        return error.empty();
    }

    void close (int code)
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState (code);
    }

    static constexpr std::array<const char*, 3> axisKeys {"growthAxes", "growthAlternateAxes", "growthReverseAxes"};
    std::vector<Params> models;
    std::optional<size_t> current;
    Params settings;
    juce::ComboBox model;
    juce::TextButton add {"Add model"}, remove {"Remove model"}, previous {"<"}, next {">"}, save {"Save resulting text"};
    std::unique_ptr<juce::FileChooser> picker;
    std::optional<Params> reserved;
    std::string alternateFallback;
    std::array<juce::Label, 3> axisLabels;
    std::array<std::array<juce::ToggleButton, 3>, 3> axes;
    juce::ToggleButton skipFirst {"Avoid first branch"}, includeLast {"Add last branch"};
    juce::ComboBox passes;
    juce::TextButton grow {"Grow"}, reserve {"Reserve rules"}, restore {"Return to reserved"};
    juce::Label hint, message;
    std::array<juce::Label, 6> labels;
    std::array<juce::TextEditor, 6> fields;
    juce::TextEditor result, guide;
    ExampleDrawing drawing = ExampleDrawing::keep;
    juce::ComboBox examples;
    juce::ToggleButton useDrawing {"Use example drawing settings"};
    juce::TextButton defaults {"Default grammar"}, alphabet {"Alphabet"}, validate {"Validate axiom"};
    juce::ComboBox iterations;
    juce::TextButton rules {"Validate rules"}, work {"Work"}, apply {"Apply"}, cancel {"Cancel"};
};

class LSystemGrammarGuide final : public juce::DocumentWindow
{
public:
    explicit LSystemGrammarGuide (juce::Component& editor)
        : juce::DocumentWindow ("L-system grammar guide", compositionlab::ui::labPanelColour(),
                                juce::DocumentWindow::closeButton)
    {
        auto* guide = new juce::TextEditor();
        guide->setTitle ("L-system grammar and symbols");
        guide->setMultiLine (true, true);
        guide->setReadOnly (true);
        guide->setFont (juce::Font (juce::FontOptions (15.0f)));
        guide->setText (
            grammarGuideText(),
            false);
        guide->moveCaretToTop (false);
        guide->setSize (480, 420);
        setUsingNativeTitleBar (true);
        setContentOwned (guide, true);
        setResizable (true, false);
        setResizeLimits (320, 260, 1000, 900);
        centreAroundComponent (&editor, getWidth(), getHeight());
    }

    void closeButtonPressed() override { setVisible (false); }
};

class CantorCurveView final : public juce::Component
{
public:
    using Cantor = guerrero::generator::CantorSetGenerator;

    CantorCurveView (guerrero::generator::GeneratorParams parameters, Cantor::Layer curveLayer, int depth,
                     std::function<juce::String (int)> useIteration)
        : params (std::move (parameters)), layer (curveLayer), iteration (depth), maxIteration (depth)
    {
        previous.onClick = [this] { --iteration; updateCurve(); };
        next.onClick = [this] { ++iteration; updateCurve(); };
        stage.setJustificationType (juce::Justification::centred);
        stage.setAccessible (true);
        addAndMakeVisible (previous);
        addAndMakeVisible (next);
        addAndMakeVisible (stage);
        addAndMakeVisible (status);
        addAndMakeVisible (applyIteration);
        applyIteration.onClick = [this, useIteration = std::move (useIteration)]
        {
            const auto error = useIteration (iteration);
            if (error.isNotEmpty())
                status.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        const auto companionKey = layer == Cantor::Layer::Pitch ? "cantorDynamicsIterations" : "iterations";
        const auto companionLayer = layer == Cantor::Layer::Pitch ? Cantor::Layer::Dynamics : Cantor::Layer::Pitch;
        const bool compareAvailable = params.at ("cantorDynamicsLayer").boolean;
        if (compareAvailable)
        {
            const auto error = Cantor::curveAtIteration (params, companionLayer, (int) params.at (companionKey).integer, companion);
            if (! error.empty())
                compareLayers.setTooltip (juce::String (error));
            compareLayers.setButtonText (layer == Cantor::Layer::Pitch ? "Overlay dynamics curve" : "Overlay pitch curve");
            compareLayers.setEnabled (error.empty() && ! companion.empty());
            compareLayers.onClick = [this] { repaint(); };
            addAndMakeVisible (compareLayers);
        }
        setSize (540, 360);
        updateCurve();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        auto controls = area.removeFromTop (28);
        previous.setBounds (controls.removeFromLeft (108));
        next.setBounds (controls.removeFromRight (108));
        stage.setBounds (controls);
        auto footer = area.removeFromBottom (42);
        applyIteration.setBounds (footer.removeFromRight (126).reduced (2, 7));
        if (compareLayers.isVisible())
            compareLayers.setBounds (footer.removeFromRight (162));
        status.setBounds (footer);
        plot = area.withTrimmedTop (8).withTrimmedBottom (8).toFloat();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
        g.setColour (juce::Colour (0xff111820));
        g.fillRect (plot);
        const auto fit = params.find (layer == Cantor::Layer::Dynamics ? "cantorDynamicsFit" : "cantorFit");
        const bool diagonal = fit != params.end() && fit->second.text == "diagonal";
        const auto rotation = params.find (layer == Cantor::Layer::Dynamics ? "cantorDynamicsGlobalRotation" : "cantorGlobalRotation");
        const auto scaleX = params.find (layer == Cantor::Layer::Dynamics ? "cantorDynamicsScaleX" : "cantorScaleX");
        const auto scaleY = params.find (layer == Cantor::Layer::Dynamics ? "cantorDynamicsScaleY" : "cantorScaleY");
        const bool compare = compareLayers.getToggleState();
        const bool fitGeometry = compare || diagonal || (rotation != params.end() && rotation->second.number != 0.0)
            || (scaleX != params.end() && scaleX->second.number != 1.0)
            || (scaleY != params.end() && scaleY->second.number != 1.0);
        double minX = 0.0, maxX = 1.0, minY = 0.0, maxY = 1.0;
        if (fitGeometry)
        {
            const auto includeBounds = [&] (const Cantor::Curve& points)
            {
                for (const auto& [x, y] : points)
                {
                    minX = std::min (minX, x);
                    maxX = std::max (maxX, x);
                    minY = std::min (minY, y);
                    maxY = std::max (maxY, y);
                }
            };
            includeBounds (curve);
            includeBounds (parent);
            if (compare)
                includeBounds (companion);
        }
        const auto width = static_cast<float> (maxX - minX);
        const auto height = static_cast<float> (maxY - minY);
        auto view = plot;
        if (fitGeometry)
        {
            const auto scale = std::min (plot.getWidth() / width, plot.getHeight() / height);
            view = view.withSizeKeepingCentre (width * scale, height * scale);
        }
        const auto position = [&] (const auto& point)
        {
            return juce::Point<float> {view.getX() + static_cast<float> (point.first - minX) * view.getWidth() / width,
                                      view.getBottom() - static_cast<float> (point.second - minY) * view.getHeight() / height};
        };
        g.saveState();
        g.reduceClipRegion (plot.getSmallestIntegerContainer());
        if (parent.size() <= 129)
        {
            g.setColour (juce::Colour (0xff526575));
            for (std::size_t index = 1; index < parent.size(); ++index)
            {
                const auto from = position (parent[index - 1]);
                const auto to = position (parent[index]);
                if (diagonal)
                    g.drawLine ({from, to});
                else
                    g.drawRect (juce::Rectangle<float> (from, to));
            }
        }
        const auto drawCurve = [&] (const Cantor::Curve& points, juce::Colour colour)
        {
            if (points.empty())
                return;
            juce::Path line;
            line.startNewSubPath (position (points.front()));
            for (auto point = std::next (points.begin()); point != points.end(); ++point)
                line.lineTo (position (*point));
            g.setColour (colour);
            g.strokePath (line, juce::PathStrokeType (1.5f));
        };
        if (compare)
            drawCurve (companion, juce::Colour (0xfff0ac62));
        drawCurve (curve, juce::Colour (0xff7ddfc7));
        g.restoreState();
        g.setColour (juce::Colour (0xff526575));
        g.drawRect (plot);
    }

private:
    void updateCurve()
    {
        curve.clear();
        parent.clear();
        const auto error = Cantor::curveAtIteration (params, layer, iteration, curve);
        if (error.empty() && iteration > 0)
            Cantor::curveAtIteration (params, layer, iteration - 1, parent);
        auto message = juce::String (error);
        if (error.empty())
        {
            const auto count = static_cast<int> (curve.size() - 1);
            message = juce::String (count) + (count == 1 ? " segment" : " segments");
        }
        status.setText (message, juce::dontSendNotification);
        applyIteration.setEnabled (error.empty());
        stage.setText (iteration == 0 ? juce::String ("Initiating curve")
                                      : "Iteration " + juce::String (iteration),
                       juce::dontSendNotification);
        previous.setEnabled (iteration > 0);
        next.setEnabled (iteration < maxIteration);
        repaint();
    }

    guerrero::generator::GeneratorParams params;
    Cantor::Layer layer;
    int iteration;
    const int maxIteration;
    Cantor::Curve curve, parent, companion;
    juce::Rectangle<float> plot;
    juce::TextButton previous {"Previous"}, next {"Next"};
    juce::TextButton applyIteration {"Use this iteration"};
    juce::ToggleButton compareLayers;
    juce::Label stage {"Cantor iteration", {}}, status {"Cantor curve status", {}};
};

class SectionVoiceChart final : public juce::Component
{
public:
    using Entry = guerrero::generator::LSystemGenerator::SectionPlanEntry;
    std::function<void (int)> onSelect;

    SectionVoiceChart()
    {
        setTitle ("Section voice chart");
        setWantsKeyboardFocus (true);
    }

    void setPlan (const std::vector<Entry>& entries)
    {
        boundaries.assign (1, 0.0);
        symbols.clear();
        rows.clear();
        for (const auto& entry : entries)
        {
            const auto index = symbols.size();
            symbols.push_back (entry.symbol);
            boundaries.push_back (boundaries.back() + entry.duration.toDouble());
            for (auto voice : entry.voices)
                rows[voice].push_back (index);
        }
        const auto total = boundaries.back();
        if (total > 0)
            for (auto& edge : boundaries)
                edge /= total;
        repaint();
    }

    int requiredHeight() const { return header + rowHeight * (int) rows.size(); }

    void select (int section)
    {
        selected = section - 1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (symbols.empty() || event.x < left || getWidth() <= left)
            return;
        const double x = (event.position.x - left) / (getWidth() - left);
        const auto it = std::upper_bound (boundaries.begin(), boundaries.end(), x);
        if (onSelect)
            onSelect (juce::jlimit (1, (int) symbols.size(), (int) (it - boundaries.begin())));
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int offset = key == juce::KeyPress::leftKey ? -1 : key == juce::KeyPress::rightKey ? 1 : 0;
        if (offset == 0 || ! onSelect || symbols.empty())
            return false;
        onSelect (juce::jlimit (1, (int) symbols.size(), selected + 1 + offset));
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace compositionlab::ui;
        g.fillAll (labFieldColour());
        g.setFont (labFont (12.0f));
        g.setColour (labTextColour());
        if (symbols.empty() || rows.empty())
        {
            g.drawText (symbols.empty() ? "Set duration weights to build a section plan."
                                        : "Assign instruments by symbol or section voice groups.",
                        getLocalBounds(), juce::Justification::centred);
            return;
        }
        const auto xAt = [&] (size_t i)
        {
            return left + (float) (boundaries[i] * (getWidth() - left));
        };
        g.drawText ("Voice", 6, 0, left - 8, header, juce::Justification::centredLeft);
        for (size_t i = 0; i < symbols.size(); ++i)
        {
            const float x = xAt (i), width = xAt (i + 1) - x;
            if ((int) i == selected)
            {
                g.setColour (labSelectionColour());
                g.fillRect (x, 0.0f, std::max (1.0f, width), (float) requiredHeight());
            }
            g.setColour (labOutlineColour());
            g.drawVerticalLine ((int) x, 0.0f, (float) requiredHeight());
            if (width >= 14)
            {
                g.setColour (labTextColour());
                auto name = juce::String::charToString (symbols[i]);
                if (width >= 48)
                    name = juce::String ((int) i + 1) + " " + name;
                g.drawText (name, (int) x, 0, (int) width, header, juce::Justification::centred);
            }
        }
        int y = header;
        for (const auto& [voice, indices] : rows)
        {
            if (g.clipRegionIntersects ({0, y, getWidth(), rowHeight}))
            {
                g.setColour (labTextColour());
                g.drawText (juce::String (voice), 6, y, left - 12, rowHeight, juce::Justification::centredRight);
                g.setColour (labOutlineColour());
                g.drawHorizontalLine (y, 0.0f, (float) getWidth());
                g.setColour (juce::Colour (0xffff789b));
                const auto centre = (float) (y + rowHeight / 2);
                for (auto i : indices)
                {
                    const auto a = xAt (i), b = xAt (i + 1);
                    const auto inset = std::min (2.0f, (b - a) * 0.25f);
                    g.fillRect (a + inset, centre - 1, std::max (1.0f, b - a - 2 * inset), 2.0f);
                    g.drawVerticalLine ((int) (a + inset), centre - 5, centre + 5);
                    g.drawVerticalLine ((int) (b - inset), centre - 5, centre + 5);
                }
            }
            y += rowHeight;
        }
    }

private:
    static constexpr int left = 64, header = 24, rowHeight = 24;
    std::vector<double> boundaries;
    std::vector<char> symbols;
    std::map<guerrero::VoiceId, std::vector<size_t>> rows;
    int selected = 0;
};

class LSystemWorkView final : public juce::Component, private juce::ListBoxModel
{
public:
    struct Stage
    {
        guerrero::generator::LSystemDrawing drawing;
        std::string text;
        std::string error;
        juce::String graftSummary;
        juce::String materialText;
        juce::String instrumentText;
        std::vector<guerrero::generator::LSystemGenerator::SectionPlanEntry> plan;
        juce::String planError;
    };

    LSystemWorkView (Stage initial, int depth, std::int64_t initialBranch,
                     std::array<bool, 4> occupiedGrafts, std::function<Stage (int, int, const juce::StringArray&)> readStage,
                     const guerrero::Composition* score, GeneratorLabPanel::SectionSender sendSections,
                     juce::StringArray splits, GeneratorLabPanel& panel)
        : generation (depth), maxGeneration (depth), loadStage (std::move (readStage)),
          splitRows (std::move (splits)), generator (&panel)
    {
        shape.setSegmentModel (&model);
        branch.setTooltip ("Enter -1 for all branches or a branch number to isolate it in this drawing.");
        branch.onValueChanged = [this] { updateBranch(); };
        branch.setCaptionWidth (60);
        addChildComponent (branch);
        allBranches.onClick = [this] { branch.setValue (-1, true); };
        addChildComponent (allBranches);
        shape.segmentVisible = [this] (size_t index)
        {
            return (activeBranch == -1 || branches[index] == activeBranch)
                && (! horizontalOnly.getToggleState()
                    || guerrero::generator::LSystemDrawing::isHorizontal (model.points[2 * index].position,
                                                                         model.points[2 * index + 1].position));
        };
        shape.segmentColour = [this] (size_t index)
        {
            const auto material = static_cast<int> (model.points[2 * index].materialId);
            if (shape.showsZBands())
                return shape.zBandColour (segmentMidZ (index));
            if (drawingColour.getSelectedId() == 2)
                return compositionlab::dynamicsColour (dynamics[index]);
            if (drawingColour.getSelectedId() == 3 || drawingColour.getSelectedId() == 8)
                return branchColour (branches[index]);
            if (drawingColour.getSelectedId() == 4)
                return compositionlab::materialColour (graftSlots[index] + 1);
            if (drawingColour.getSelectedId() == 5 && ! assignedVoices[index].empty())
            {
                const auto& route = assignedVoices[index];
                auto colour = compositionlab::instrumentColour (route.front());
                for (std::size_t i = 1; i < route.size(); ++i)
                    colour = colour.interpolatedWith (compositionlab::instrumentColour (route[i]),
                                                      1.0f / static_cast<float> (i + 1));
                return colour;
            }
            if (drawingColour.getSelectedId() == 5 && voices[index].first != 0)
            {
                const auto [first, second] = voices[index];
                const auto colour = compositionlab::instrumentColour (first);
                return second == 0 ? colour : colour.interpolatedWith (compositionlab::instrumentColour (second), 0.5f);
            }
            return compositionlab::materialColour (material);
        };
        drawingColour.setTitle ("L-system drawing colours");
        drawingColour.setTooltip ("Signed Z matches segment midpoint height. Z x 127 scales unit heights before matching.");
        drawingColour.addItemList ({"Material colours", "Dynamics colours", "Branch colours", "Origin colours",
                                    "Voice colours", "Signed Z", "Z x 127", "Branch depth"}, 1);
        drawingColour.setSelectedId (initial.drawing.objectCount > 1 ? 8 : 1, juce::dontSendNotification);
        drawingColour.onChange = [this]
        {
            using Mode = Station3DView::ColourMode;
            shape.setColourMode (drawingColour.getSelectedId() == 6 ? Mode::SignedZ
                               : drawingColour.getSelectedId() == 7 ? Mode::UnitZ : Mode::Material);
            updateBranch();
            resized();
        };
        addChildComponent (drawingColour);
        for (size_t i = 0; i < levelLabels.size(); ++i)
        {
            const auto level = juce::roundToInt (127.0 * i / (levelLabels.size() - 1));
            const auto colour = compositionlab::dynamicsColour (level / 127.0);
            auto& label = levelLabels[i];
            label.setTitle ("Drawing dynamics " + juce::String (level));
            label.setText (juce::String (level), juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centred);
            label.setColour (juce::Label::backgroundColourId, colour);
            label.setColour (juce::Label::textColourId, colour.contrasting());
            addChildComponent (label);
        }
        horizontalOnly.setTooltip ("Show only segments that are horizontal in XY in this drawing");
        horizontalOnly.onClick = [this] { updateBranch(); };
        addChildComponent (horizontalOnly);
        zoomLevel.setTitle ("L-system drawing scale");
        zoomLevel.setJustificationType (juce::Justification::centred);
        addChildComponent (zoomLevel);
        shape.onZoomChanged = [this] (double scale)
        {
            zoomLevel.setText ("Scale " + juce::String (scale, 2), juce::dontSendNotification);
            coordinates.setText ({}, juce::dontSendNotification);
        };
        shape.onZoomChanged (shape.getZoom());
        coordinates.setTitle ("L-system segment coordinates");
        shape.onPlaneHover = [this] (juce::Point<double> p)
        {
            const auto view = shape.getAxisView();
            const auto value = [] (double n) { return juce::String (std::abs (n) < 0.00005 ? 0.0 : n, 4); };
            coordinates.setText (juce::String ("Cursor   ") + (view == Station3DView::AxisView::YZ ? "Y " : "X ")
                + value (p.x) + (view == Station3DView::AxisView::XY ? "   Y " : "   Z ") + value (p.y),
                juce::dontSendNotification);
        };
        shape.onSegmentHover = [this] (const auto& hit)
        {
            if (! hit)
            {
                coordinates.setText ({}, juce::dontSendNotification);
                return;
            }
            const auto& p = hit->position;
            const auto graft = graftSlots[hit->index];
            const auto origin = graft < 0 ? juce::String ("Grammar")
                                          : "Graft " + juce::String::charToString ('A' + graft);
            juce::String prefix;
            if (shape.showsZBands())
                prefix = "Band " + juce::String (shape.zBandLevel (segmentMidZ (hit->index))) + "   ";
            else if (drawingColour.getSelectedId() == 8)
                prefix = "Depth " + juce::String ((juce::int64) depthByBranch.at (branches[hit->index])) + "   ";
            else if (drawingColour.getSelectedId() == 4)
                prefix = origin + "   ·   ";
            else if (drawingColour.getSelectedId() == 5 && ! assignedVoices[hit->index].empty())
            {
                juce::StringArray ids;
                for (const auto voice : assignedVoices[hit->index])
                    ids.add (juce::String (voice));
                prefix = (ids.size() == 1 ? "Voice " : "Voices ") + ids.joinIntoString (" / ") + "   ·   ";
            }
            else if (drawingColour.getSelectedId() == 5 && voices[hit->index].first != 0)
            {
                const auto [first, second] = voices[hit->index];
                prefix = second == 0 ? "Voice " + juce::String (first)
                                     : "Voices " + juce::String (first) + " / " + juce::String (second);
                prefix += "   ·   ";
            }
            juce::String level (dynamics[hit->index], 3);
            if (drawingColour.getSelectedId() == 2)
                level << " (" << juce::roundToInt (127.0 * dynamics[hit->index]) << "/127)";
            coordinates.setText (prefix + "X " + juce::String (p.x, 4)
                + "   Y " + juce::String (p.y, 4) + "   Z " + juce::String (p.z, 4)
                + "   ·   Branch " + juce::String (static_cast<juce::int64> (branches[hit->index]))
                + "   ·   Material " + juce::String (static_cast<int> (model.points[2 * hit->index].materialId))
                + "   ·   Level " + level,
                juce::dontSendNotification);
        };
        addChildComponent (coordinates);
        shape.onRotate = [this] (double yaw, double pitch)
        {
            shape.setViewAngles (shape.getViewYawDegrees() + yaw, shape.getViewPitchDegrees() + pitch);
        };
        addChildComponent (shape);
        expandedText.setTitle ("Expanded L-system text");
        expandedText.setMultiLine (true, true);
        expandedText.setReadOnly (true);
        addChildComponent (expandedText);
        branchPalette.setName ("L-system branch palette");
        branchPalette.setTitle ("Branch colours and segment counts");
        branchPalette.setRowHeight (27);
        branchPalette.setModel (this);
        addChildComponent (branchPalette);
        plane.setTitle ("L-system drawing plane");
        plane.addItem ("XY", 1);
        plane.addItem ("XZ", 2);
        plane.addItem ("YZ", 3);
        plane.addItem ("3D", 4);
        plane.setSelectedId (1, juce::dontSendNotification);
        plane.onChange = [this]
        {
            shape.setAxisView (static_cast<Station3DView::AxisView> (plane.getSelectedId() - 1));
            resetDrawingView();
        };
        addChildComponent (plane);
        resetView.onClick = [this]
        {
            resetDrawingView();
        };
        addChildComponent (resetView);
        const auto moveDrawing = [this] (float x, float y)
        {
            shape.setPan (shape.getPan() + juce::Point<float> {x, y});
            coordinates.setText ({}, juce::dontSendNotification);
        };
        panLeft.onClick = [moveDrawing] { moveDrawing (-32, 0); };
        panRight.onClick = [moveDrawing] { moveDrawing (32, 0); };
        panUp.onClick = [moveDrawing] { moveDrawing (0, -32); };
        panDown.onClick = [moveDrawing] { moveDrawing (0, 32); };
        const auto scaleDrawing = [this] (double factor)
        {
            shape.setZoom (shape.getZoom() * factor);
            coordinates.setText ({}, juce::dontSendNotification);
        };
        zoomIn.onClick = [scaleDrawing] { scaleDrawing (1.25); };
        zoomOut.onClick = [scaleDrawing] { scaleDrawing (1.0 / 1.25); };
        for (auto* button : navigationButtons())
            addChildComponent (*button);
        viewChoice.setTitle ("L-system work view");
        viewChoice.addItem ("Drawing", 1);
        viewChoice.addItem ("Expanded text", 2);
        viewChoice.addItem ("Material sequence", 3);
        viewChoice.addItem ("Instrument sequence", 4);
        viewChoice.addItem ("Branch palette", 5);
        viewChoice.addItem ("Section plan", 6);
        viewChoice.addItem ("Voice chart", 7);
        chartViewport.setTitle ("Section voices");
        chartViewport.setScrollBarsShown (true, false);
        chartViewport.setViewedComponent (&chart, false);
        addChildComponent (chartViewport);
        chart.onSelect = [this] (int number) { sectionNumber.setValue (number, true); };
        sectionNumber.onValueChanged = [this] { updateChartSelection(); };
        massChoice.setTitle ("Section sound mass");
        massChoice.setTextWhenNothingSelected ("Choose a sound mass");
        if (score != nullptr)
            for (const auto& mass : score->masses)
            {
                massIds.push_back (mass.id);
                massChoice.addItem ("Mass " + juce::String (std::to_string (mass.id))
                                    + " (material " + juce::String (mass.materialId) + ")", (int) massIds.size());
            }
        massChoice.onChange = [this] { addSections.setEnabled (! plan.empty() && massChoice.getSelectedId() > 0); };
        addSections.onClick = [this, send = std::move (sendSections)]
        {
            const int index = massChoice.getSelectedItemIndex();
            if (index < 0 || ! send || plan.empty())
                return;
            const auto error = send (massIds[(size_t) index], plan);
            if (error.isNotEmpty())
                summary.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        copyPlan.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (expandedText.getText()); };
        addChildComponent (massChoice);
        addChildComponent (addSections);
        addChildComponent (copyPlan);
        sectionNumber.setCaptionWidth (56);
        subdivide.setTooltip ("Fit this generation's original pattern into the numbered section.");
        subdivide.onClick = [this] { editSplit (false); };
        undoSplit.onClick = [this] { editSplit (true); };
        addChildComponent (sectionNumber);
        addChildComponent (subdivide);
        addChildComponent (undoSplit);
        viewChoice.onChange = [this]
        {
            preferredView = viewChoice.getSelectedId();
            updateView();
        };
        addAndMakeVisible (viewChoice);
        previousGeneration.onClick = [this] { step (-1); };
        nextGeneration.onClick = [this] { step (1); };
        addAndMakeVisible (previousGeneration);
        addAndMakeVisible (nextGeneration);
        drawingSource.setTitle ("L-system drawing source");
        drawingSource.addItem ("Full grammar", 1);
        for (size_t slot = 0; slot < occupiedGrafts.size(); ++slot)
        {
            const auto item = (int) slot + 2;
            drawingSource.addItem ("Graft " + juce::String::charToString ('A' + (int) slot), item);
            drawingSource.setItemEnabled (item, occupiedGrafts[slot]);
        }
        drawingSource.setSelectedId (1, juce::dontSendNotification);
        drawingSource.onChange = [this]
        {
            if (graftSlot < 0)
                grammarBranch = activeBranch;
            graftSlot = drawingSource.getSelectedId() - 2;
            showStage (loadStage (generation, graftSlot, splitRows), graftSlot < 0 ? grammarBranch : -1);
        };
        if (std::any_of (occupiedGrafts.begin(), occupiedGrafts.end(), [] (bool occupied) { return occupied; }))
            addAndMakeVisible (drawingSource);
        generationLabel.setTitle ("L-system rewrite generation");
        addAndMakeVisible (generationLabel);
        summary.setTitle ("L-system work summary");
        addAndMakeVisible (summary);
        showStage (std::move (initial), initialBranch);
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced (8);
        auto controls = bounds.removeFromTop (28);
        viewChoice.setBounds (controls.removeFromLeft (152));
        controls.removeFromLeft (8);
        if (sectionNumber.isVisible())
        {
            undoSplit.setBounds (controls.removeFromRight (108).reduced (2, 0));
            subdivide.setBounds (controls.removeFromRight (108).reduced (2, 0));
            sectionNumber.setBounds (controls);
        }
        else
        {
            plane.setBounds (controls.removeFromLeft (76));
            controls.removeFromLeft (8);
            resetView.setBounds (controls.removeFromLeft (104));
            controls.removeFromLeft (8);
            drawingColour.setBounds (controls.removeFromLeft (148));
        }
        auto steps = bounds.removeFromTop (30);
        previousGeneration.setBounds (steps.removeFromLeft (116).reduced (0, 3));
        steps.removeFromLeft (6);
        nextGeneration.setBounds (steps.removeFromLeft (104).reduced (0, 3));
        if (drawingSource.isVisible())
            drawingSource.setBounds (steps.removeFromRight (130).reduced (0, 3));
        generationLabel.setBounds (steps.reduced (6, 0));
        if (branch.isVisible())
        {
            auto branchRow = bounds.removeFromTop (30);
            branch.setBounds (branchRow.removeFromLeft (176).reduced (0, 3));
            branchRow.removeFromLeft (8);
            allBranches.setBounds (branchRow.removeFromLeft (114).reduced (0, 3));
            horizontalOnly.setBounds (branchRow.reduced (8, 3));
        }
        if (shape.isVisible())
        {
            auto navigation = bounds.removeFromTop (28);
            zoomLevel.setBounds (navigation.removeFromRight (94));
            const auto buttons = navigationButtons();
            const auto width = std::min (76, navigation.getWidth() / static_cast<int> (buttons.size()));
            for (auto* button : buttons)
                button->setBounds (navigation.removeFromLeft (width).reduced (2, 2));
        }
        summary.setBounds (bounds.removeFromBottom (25));
        if (viewChoice.getSelectedId() == 6)
        {
            auto row = bounds.removeFromBottom (30);
            copyPlan.setBounds (row.removeFromLeft (108).reduced (2));
            addSections.setBounds (row.removeFromRight (128).reduced (2));
            massChoice.setBounds (row.reduced (2));
        }
        else
            coordinates.setBounds (bounds.removeFromBottom (24));
        const bool showScale = shape.isVisible() && drawingColour.getSelectedId() == 2;
        auto scale = bounds.removeFromBottom (showScale ? 22 : 0);
        for (size_t i = 0; i < levelLabels.size(); ++i)
        {
            levelLabels[i].setVisible (showScale);
            levelLabels[i].setBounds (scale.removeFromLeft (scale.getWidth() / (int) (levelLabels.size() - i)));
        }
        shape.setBounds (bounds);
        expandedText.setBounds (bounds.reduced (0, 4));
        branchPalette.setBounds (bounds.reduced (0, 4));
        chartViewport.setBounds (bounds.reduced (0, 4));
        const int scroll = chart.requiredHeight() > chartViewport.getHeight() ? chartViewport.getScrollBarThickness() : 0;
        chart.setSize (std::max (0, chartViewport.getWidth() - scroll),
                       std::max (chart.requiredHeight(), chartViewport.getHeight()));
    }

private:
    double segmentMidZ (size_t index) const
    {
        return model.points[2 * index].position.z * 0.5 + model.points[2 * index + 1].position.z * 0.5;
    }

    juce::Colour branchColour (std::int64_t number) const
    {
        if (drawingColour.getSelectedId() == 8)
            return compositionlab::materialColour (guerrero::generator::LSystemDrawing::depthMaterial (depthByBranch.at (number)));
        return compositionlab::instrumentColour (static_cast<std::uint32_t> (number) + 1u);
    }

    int getNumRows() override { return static_cast<int> (paletteRows.size()); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        const auto [number, count] = paletteRows[static_cast<std::size_t> (row)];
        if (selected)
            g.fillAll (compositionlab::ui::labOutlineColour());
        g.setColour (branchColour (number));
        g.fillRoundedRectangle (7.0f, (height - 13.0f) * 0.5f, 19.0f, 13.0f, 2.0f);
        g.setColour (compositionlab::ui::labTextColour());
        auto bounds = juce::Rectangle<int> (36, 0, juce::jmax (0, width - 43), height);
        g.drawText (juce::String (static_cast<juce::int64> (count)) + (count == 1 ? " segment" : " segments"),
                    bounds.removeFromRight (110), juce::Justification::centredRight);
        auto caption = "Branch " + juce::String (static_cast<juce::int64> (number));
        if (drawingColour.getSelectedId() == 8)
            caption << "   Depth " << (juce::int64) depthByBranch.at (number);
        g.drawText (caption, bounds, juce::Justification::centredLeft);
    }

    juce::String getNameForRow (int row) override
    {
        if (row < 0 || row >= getNumRows())
            return {};
        return "Branch " + juce::String (static_cast<juce::int64> (paletteRows[static_cast<std::size_t> (row)].first));
    }

    void listBoxItemClicked (int row, const juce::MouseEvent&) override { returnKeyPressed (row); }

    void returnKeyPressed (int row) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        branch.setValue (static_cast<double> (paletteRows[static_cast<std::size_t> (row)].first), true);
        if (drawingColour.getSelectedId() != 8)
            drawingColour.setSelectedId (3, juce::sendNotificationSync);
        preferredView = 1;
        viewChoice.setSelectedId (1, juce::sendNotificationSync);
        viewChoice.grabKeyboardFocus();
    }

    std::array<juce::TextButton*, 6> navigationButtons()
    {
        return {&panLeft, &panRight, &panUp, &panDown, &zoomOut, &zoomIn};
    }

    void step (int offset)
    {
        const auto next = generation + offset;
        if (graftSlot >= 0 || next < 0 || next > maxGeneration)
            return;
        generation = next;
        showStage (loadStage (generation, graftSlot, splitRows), activeBranch);
    }

    int lastSplit() const
    {
        for (int i = splitRows.size(); --i >= 0;)
            if (splitRows[i].upToFirstOccurrenceOf (",", false, false).trim().getIntValue() == generation)
                return i;
        return -1;
    }

    void editSplit (bool undo)
    {
        if (generator == nullptr || graftSlot >= 0)
            return;
        auto rows = splitRows;
        if (undo)
        {
            const int last = lastSplit();
            if (last < 0)
                return;
            rows.remove (last);
        }
        else
        {
            if (! sectionNumber.commit())
                return;
            rows.add (juce::String (generation) + "," + juce::String ((int) sectionNumber.getValue()));
        }
        auto candidate = loadStage (generation, graftSlot, rows);
        if (! undo && candidate.planError.isNotEmpty())
        {
            summary.setText (candidate.planError, juce::dontSendNotification);
            return;
        }
        if (! generator->setParameterList ("lsystemSectionSplits", rows, false))
            return;
        splitRows = std::move (rows);
        showStage (std::move (candidate), activeBranch);
    }

    void showStage (Stage stage, std::int64_t requestedBranch)
    {
        model.points.clear();
        branches.clear();
        depthByBranch.clear();
        dynamics.clear();
        graftSlots.clear();
        voices.clear();
        assignedVoices.clear();
        model.points.reserve (stage.drawing.segments.size() * 2);
        branches.reserve (stage.drawing.segments.size());
        dynamics.reserve (stage.drawing.segments.size());
        graftSlots.reserve (stage.drawing.segments.size());
        voices.reserve (stage.drawing.segments.size());
        assignedVoices.reserve (stage.drawing.segments.size());
        for (auto& segment : stage.drawing.segments)
        {
            guerrero::station::StationPoint point;
            point.materialId = segment.material;
            point.position = segment.from;
            model.points.push_back (point);
            point.position = segment.to;
            model.points.push_back (point);
            branches.push_back (segment.branch);
            depthByBranch.emplace (segment.branch, segment.depth);
            dynamics.push_back (segment.dynamics);
            graftSlots.push_back (segment.graftSlot);
            voices.emplace_back (segment.firstVoice, segment.secondVoice);
            assignedVoices.push_back (std::move (segment.assignedVoices));
        }
        std::map<std::int64_t, std::size_t> counts;
        for (const auto number : branches)
            ++counts[number];
        paletteRows.assign (counts.begin(), counts.end());
        branchPalette.deselectAllRows();
        branchPalette.updateContent();
        viewChoice.setItemEnabled (5, ! paletteRows.empty());
        lastBranch = stage.drawing.lastBranch;
        objectCount = stage.drawing.objectCount;
        shape.setCentreSegmentOrigin (objectCount > 1);
        drawingErrorText = stage.error;
        voiceErrorText = juce::String (stage.drawing.voiceError);
        branch.setRange (-1, static_cast<double> (lastBranch));
        branch.setValue (static_cast<double> (requestedBranch <= lastBranch ? requestedBranch : -1));
        grammarText = juce::String (stage.text);
        materialText = std::move (stage.materialText);
        instrumentText = std::move (stage.instrumentText);
        plan = std::move (stage.plan);
        chart.setPlan (plan);
        sectionNumber.setRange (1.0, std::max (1.0, (double) plan.size()));
        planError = std::move (stage.planError);
        viewChoice.setItemEnabled (1, ! model.points.empty());
        const auto wantsGeometry = preferredView == 1 || preferredView == 5;
        viewChoice.setSelectedId (wantsGeometry && model.points.empty() ? 2 : preferredView,
                                  juce::dontSendNotification);
        previousGeneration.setEnabled (graftSlot < 0 && generation > 0);
        nextGeneration.setEnabled (graftSlot < 0 && generation < maxGeneration);
        generationLabel.setText (stage.graftSummary.isNotEmpty() ? stage.graftSummary
                                  : graftSlot >= 0 ? juce::String ("Isolated graft")
                                  : generation == 0 ? juce::String ("Axiom")
                                  : "Iteration " + juce::String (generation) + " of " + juce::String (maxGeneration),
                                  juce::dontSendNotification);
        updateBranch();
        updateView();
    }

    void updateBranch()
    {
        activeBranch = static_cast<std::int64_t> (branch.getValue());
        size_t count = 0;
        for (size_t index = 0; index < branches.size(); ++index)
            if (shape.segmentVisible (index))
                ++count;
        const juce::String range = "Branches 0–" + juce::String (static_cast<juce::int64> (lastBranch));
        const auto error = drawingColour.getSelectedId() == 5 && voiceErrorText.isNotEmpty()
            ? voiceErrorText : drawingErrorText;
        const auto generated = objectCount > 1 && count == branches.size()
            ? juce::String ((int) (count + objectCount)) + " points / " + juce::String ((int) objectCount) + " objects   "
            : juce::String();
        summary.setText (error.isNotEmpty() ? error
            : count == 0 ? "No visible segments  ·  " + range
                         : generated + juce::String (static_cast<juce::int64> (count)) + " segments  ·  " + range,
            juce::dontSendNotification);
        allBranches.setEnabled (activeBranch >= 0);
        coordinates.setText ({}, juce::dontSendNotification);
        shape.repaint();
    }

    void resetDrawingView()
    {
        const auto perspective = shape.getAxisView() == Station3DView::AxisView::Arbitrary;
        shape.setViewAngles (perspective ? 28.0 : 0.0, perspective ? 22.0 : 0.0);
        shape.resetView();
        coordinates.setText ({}, juce::dontSendNotification);
    }

    static juce::String beat (const guerrero::RationalBeatTime& t)
    {
        return juce::String (t.numerator) + (t.denominator == 1 ? juce::String()
            : "/" + juce::String (t.denominator));
    }

    void updateChartSelection()
    {
        if (viewChoice.getSelectedId() != 7)
            return;
        const int number = (int) sectionNumber.getValue();
        chart.select (number);
        if (number < 1 || number > (int) plan.size())
        {
            summary.setText (planError, juce::dontSendNotification);
            return;
        }
        const auto& entry = plan[(size_t) number - 1];
        juce::StringArray ids;
        for (auto voice : entry.voices)
            ids.add (juce::String (voice));
        juce::String label;
        label << "Section " << number << "   " << juce::String::charToString (entry.symbol)
              << "   Start " << beat (entry.start) << "   Duration " << beat (entry.duration)
              << "   Voices " << (ids.isEmpty() ? juce::String ("none") : ids.joinIntoString (", "));
        summary.setText (label, juce::dontSendNotification);
        summary.setTooltip (label);
    }

    void updateView()
    {
        const auto mode = viewChoice.getSelectedId();
        summary.setTooltip ({});
        const bool planning = mode == 6 || mode == 7;
        chartViewport.setVisible (mode == 7);
        const auto drawing = mode == 1;
        const auto palette = mode == 5;
        shape.setVisible (drawing);
        plane.setVisible (drawing);
        resetView.setVisible (drawing);
        drawingColour.setVisible (drawing);
        horizontalOnly.setVisible (drawing);
        branch.setVisible (drawing);
        allBranches.setVisible (drawing);
        for (auto* button : navigationButtons())
            button->setVisible (drawing);
        zoomLevel.setVisible (drawing);
        coordinates.setVisible (drawing);
        coordinates.setText ({}, juce::dontSendNotification);
        expandedText.setVisible (! drawing && ! palette && mode != 7);
        branchPalette.setVisible (palette);
        sectionNumber.setVisible (planning && graftSlot < 0);
        subdivide.setVisible (planning && graftSlot < 0);
        undoSplit.setVisible (planning && graftSlot < 0);
        sectionNumber.setEnabled (plan.size() >= 2);
        subdivide.setEnabled (plan.size() >= 2);
        undoSplit.setEnabled (lastSplit() >= 0);
        copyPlan.setVisible (mode == 6);
        copyPlan.setEnabled (! plan.empty());
        massChoice.setVisible (mode == 6);
        massChoice.setEnabled (! massIds.empty());
        addSections.setVisible (mode == 6);
        addSections.setEnabled (! plan.empty() && massChoice.getSelectedId() > 0);
        if (! planning)
            updateBranch();
        switch (viewChoice.getSelectedId())
        {
            case 7: updateChartSelection(); break;
            case 3: expandedText.setText (materialText, false); break;
            case 4: expandedText.setText (instrumentText, false); break;
            case 6:
            {
                juce::String report;
                if (! plan.empty())
                    report << "Section\tSymbol\tWeight\tStart\tDuration\tMaterial\tVoices\n";
                int index = 0;
                for (const auto& entry : plan)
                {
                    report << ++index << "\t" << juce::String::charToString (entry.symbol) << "\t"
                           << beat (entry.weight) << "\t" << beat (entry.start) << "\t"
                           << beat (entry.duration) << "\t";
                    if (! entry.materialGroup.empty())
                    {
                        for (auto id : entry.materialGroup)
                            report << (id == entry.materialGroup.front() ? "" : ",") << juce::String (id);
                    }
                    else if (entry.material)
                        report << juce::String (*entry.material);
                    report << "\t";
                    for (auto voice : entry.voices)
                        report << (voice == entry.voices.front() ? "" : ",") << juce::String (voice);
                    report << "\n";
                }
                expandedText.setText (planError.isEmpty() ? report : planError, false);
                summary.setText (plan.empty() ? "Set duration weights in the Generator Lab."
                    : massIds.empty() ? "Copy the plan. Adding formal sections requires a score with a sound mass."
                                      : "Choose the sound mass to link to all new sections.", juce::dontSendNotification);
                break;
            }
            default: expandedText.setText (grammarText, false); break;
        }
        expandedText.moveCaretToTop (false);
        resized();
    }

    guerrero::station::StationModel model;
    std::vector<std::int64_t> branches;
    std::vector<double> dynamics;
    std::vector<int> graftSlots;
    std::vector<std::pair<guerrero::VoiceId, guerrero::VoiceId>> voices;
    std::vector<std::vector<guerrero::VoiceId>> assignedVoices;
    std::int64_t activeBranch = -1;
    std::int64_t lastBranch = 0;
    size_t objectCount = 1;
    int generation, maxGeneration;
    std::function<Stage (int, int, const juce::StringArray&)> loadStage;
    juce::StringArray splitRows;
    juce::Component::SafePointer<GeneratorLabPanel> generator;
    compositionlab::ui::LabNumberField sectionNumber {"Section", 1, 4096, 1};
    juce::TextButton subdivide {"Subdivide"}, undoSplit {"Undo split"};
    std::int64_t grammarBranch = -1;
    int graftSlot = -1;
    int preferredView = 1;
    juce::String drawingErrorText, grammarText, materialText, instrumentText, planError;
    std::vector<guerrero::generator::LSystemGenerator::SectionPlanEntry> plan;
    std::vector<guerrero::MassId> massIds;
    juce::ComboBox massChoice;
    juce::TextButton addSections {"Add sections"}, copyPlan {"Copy plan"};
    juce::String voiceErrorText;
    Station3DView shape;
    juce::TextEditor expandedText;
    std::map<std::int64_t, size_t> depthByBranch;
    std::vector<std::pair<std::int64_t, std::size_t>> paletteRows;
    juce::ListBox branchPalette;
    SectionVoiceChart chart;
    juce::Viewport chartViewport;
    juce::ComboBox viewChoice, plane, drawingSource;
    juce::TextButton resetView {"Reset view"};
    juce::TextButton panLeft {"Left"}, panRight {"Right"}, panUp {"Up"}, panDown {"Down"};
    juce::TextButton zoomOut {"Zoom out"}, zoomIn {"Zoom in"};
    juce::TextButton previousGeneration {"Previous iteration"};
    juce::TextButton nextGeneration {"Next iteration"};
    juce::ComboBox drawingColour;
    std::array<juce::Label, 11> levelLabels;
    juce::ToggleButton horizontalOnly {"Horizontal only in drawing"};
    compositionlab::ui::LabNumberField branch {"Branch", -1, 0, 1};
    juce::TextButton allBranches {"All branches"};
    juce::Label summary;
    juce::Label coordinates, zoomLevel;
    juce::Label generationLabel;
};

class IfsMapEditor final : public juce::Component
{
public:
    using Apply = std::function<juce::String (const juce::String&, int)>;

    IfsMapEditor (std::vector<guerrero::MusicalEvent> model, double span, int mapCount, Apply applyMap)
        : notes (std::move (model)), timeExtent (span)
    {
        bounds = {notes.front().startTime.toDouble(), notes.front().startTime.toDouble(),
                  notes.front().pitch->value, notes.front().pitch->value};
        for (const auto& note : notes)
        {
            bounds.left = std::min (bounds.left, note.startTime.toDouble());
            bounds.right = std::max (bounds.right, note.startTime.toDouble() + note.duration.toDouble());
            bounds.low = std::min (bounds.low, note.pitch->value);
            bounds.high = std::max (bounds.high, note.pitch->value);
            for (const auto pitch : note.chord)
                bounds.high = std::max (bounds.high, pitch.value);
        }
        timeExtent = std::max (timeExtent, bounds.right);
        destination.setTitle ("Map destination");
        destination.addItem ("New map", 1);
        for (int i = 0; i < mapCount; ++i)
            destination.addItem ("Replace map " + juce::String (i + 1), i + 2);
        destination.setSelectedId (mapCount < 16 ? 1 : 2);
        destination.setItemEnabled (1, mapCount < 16);
        description.setText ("Drag a destination rectangle.", juce::dontSendNotification);
        description.setAccessible (true);
        apply.setEnabled (false);
        apply.onClick = [this, applyMap = std::move (applyMap)]
        {
            const auto coefficients = mapCoefficients();
            if (! coefficients)
                return;
            const auto [sx, sy, tx, ty] = *coefficients;
            const auto row = juce::String (sx, 12) + ",0,0," + juce::String (sy, 12)
                           + "," + juce::String (tx, 12) + "," + juce::String (ty, 12);
            const auto error = applyMap (row, destination.getSelectedId() - 2);
            if (error.isNotEmpty())
                description.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (0);
        };
        for (auto* control : std::initializer_list<juce::Component*> {&description, &destination, &apply})
            addAndMakeVisible (*control);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        description.setBounds (area.removeFromTop (28));
        auto actions = area.removeFromBottom (28);
        apply.setBounds (actions.removeFromRight (110));
        destination.setBounds (actions.removeFromLeft (168));
        plot = area.withTrimmedLeft (36).withTrimmedTop (4).withTrimmedBottom (24).toFloat();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (compositionlab::ui::labPanelColour());
        g.setColour (juce::Colour (0xff0b0d11));
        g.fillRect (plot);
        g.setColour (compositionlab::ui::labOutlineColour());
        for (int i = 0; i <= 4; ++i)
        {
            const auto x = plot.getX() + i * plot.getWidth() / 4;
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        }
        g.drawRect (plot);
        g.setColour (juce::Colour (0xffcbd3e1));
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText ("127", 12, (int) plot.getY(), 32, 16, juce::Justification::centredRight);
        g.drawText ("0", 12, (int) plot.getBottom() - 16, 32, 16, juce::Justification::centredRight);
        g.drawText ("0", plot.toNearestInt().withY ((int) plot.getBottom()).withHeight (18),
                    juce::Justification::centredLeft);
        g.drawText (juce::String (timeExtent, 2) + " beats",
                    plot.toNearestInt().withY ((int) plot.getBottom()).withHeight (18),
                    juce::Justification::centredRight);
        const auto drawModel = [&] (const std::array<double, 4>& map, juce::Colour colour)
        {
            const auto [sx, sy, tx, ty] = map;
            g.setColour (colour);
            for (const auto& note : notes)
            {
                const auto x = note.startTime.toDouble() * sx + tx;
                const auto duration = note.duration.toDouble() * sx;
                const auto drawPitch = [&] (guerrero::QuarterTonePitch pitch)
                {
                    const auto y = static_cast<float> (pitch.value * sy + ty) / 127.0f;
                    const auto left = plot.getX() + static_cast<float> (x / timeExtent) * plot.getWidth();
                    const auto width = static_cast<float> (duration / timeExtent) * plot.getWidth();
                    g.fillRect (left, plot.getBottom() - y * plot.getHeight() - 1.0f, std::max (2.0f, width), 2.0f);
                };
                drawPitch (*note.pitch);
                for (const auto pitch : note.chord)
                    drawPitch (pitch);
            }
        };
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (plot.getSmallestIntegerContainer());
        drawModel ({1.0, 1.0, 0.0, 0.0}, juce::Colour (0xffa4cdee));
        if (target)
        {
            g.setColour (juce::Colour (0x4465c1a8));
            g.fillRect (*target);
            g.setColour (juce::Colour (0xff65c1a8));
            g.drawRect (*target);
            if (const auto map = mapCoefficients())
                drawModel (*map, juce::Colour (0xff87f6d2));
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && plot.contains (event.position))
        {
            anchor = event.position;
            mouseDrag (event);
        }
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! anchor)
            return;
        const auto point = juce::Point<float> {juce::jlimit (plot.getX(), plot.getRight(), event.position.x),
                                               juce::jlimit (plot.getY(), plot.getBottom(), event.position.y)};
        target = juce::Rectangle<float> (*anchor, point);
        const auto map = mapCoefficients();
        apply.setEnabled (map.has_value());
        if (map)
        {
            const auto [sx, sy, tx, ty] = *map;
            description.setText ("Time scale " + juce::String (sx, 3) + "   Pitch scale " + juce::String (sy, 3)
                + "   Offset " + juce::String (tx, 3) + " beats, " + juce::String (ty, 2) + " q.t.",
                juce::dontSendNotification);
        }
        else
            description.setText ("Drag a destination rectangle.", juce::dontSendNotification);
        repaint();
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        mouseDrag (event);
        anchor.reset();
    }

private:
    std::optional<std::array<double, 4>> mapCoefficients() const
    {
        if (! target || (target->getWidth() < 3.0f && bounds.right > bounds.left)
            || (target->getHeight() < 3.0f && bounds.high > bounds.low))
            return std::nullopt;
        const auto x = (target->getX() - plot.getX()) / plot.getWidth() * timeExtent;
        const auto w = target->getWidth() / plot.getWidth() * timeExtent;
        const double y = (plot.getBottom() - target->getBottom()) / plot.getHeight() * 127.0;
        const double h = target->getHeight() / plot.getHeight() * 127.0;
        const auto sx = bounds.right > bounds.left ? w / (bounds.right - bounds.left) : 1.0;
        const auto sy = bounds.high > bounds.low ? h / (bounds.high - bounds.low) : 1.0;
        const auto tx = x - sx * bounds.left + (bounds.right == bounds.left ? w * 0.5 : 0.0);
        const auto ty = y - sy * bounds.low + (bounds.high == bounds.low ? h * 0.5 : 0.0);
        return std::array<double, 4> {sx, sy, tx, ty};
    }

    std::vector<guerrero::MusicalEvent> notes;
    double timeExtent;
    struct { double left, right; int low, high; } bounds;
    juce::Rectangle<float> plot;
    std::optional<juce::Point<float>> anchor;
    std::optional<juce::Rectangle<float>> target;
    juce::Label description;
    juce::ComboBox destination;
    juce::TextButton apply {"Apply map"};
};

class ImageContourView final : public juce::Component
{
public:
    using Cloud = guerrero::generator::GeneratedMaterial;
    using Recipe = guerrero::generator::GeneratorProvenance;
    using Result = guerrero::generator::GeneratorResult;
    using Params = guerrero::generator::GeneratorParams;
    ImageContourView (guerrero::generator::GeneratedMaterial cloud,
                      Result reading, bool startInMatrix,
                      juce::StringArray exclusionLines,
                      std::function<juce::String (juce::String)> editExclusions,
                      std::function<void (std::vector<guerrero::MusicalEvent>)> copy,
                      std::function<juce::String (const std::vector<guerrero::MusicalEvent>&, const Recipe&)> send,
                      std::function<Result (const Params&)> readScore,
                      std::function<void (const Cloud&)> openCloud)
        : points (std::move (cloud.objectPoints)), materials (std::move (cloud.objectMaterials)),
          events (std::move (reading.material.events)), recipe (std::move (reading.provenance)),
          lines (std::move (exclusionLines)), regenerate (std::move (readScore))
    {
        view.setName ("Image contour view");
        view.addItem ("Contour", contour);
        view.addItem ("Luminance", luminance);
        view.addItem ("Pitches", pitches);
        view.addItem ("Durations", durations);
        view.addItem ("Score matrix", scoreMatrix);
        view.addItem ("Material colours", materialColours);
        view.setItemEnabled (contour, ! points.empty());
        view.setItemEnabled (luminance, ! points.empty());
        view.setItemEnabled (pitches, ! events.empty());
        view.setItemEnabled (durations, ! events.empty());
        view.setItemEnabled (scoreMatrix, ! events.empty());
        view.setItemEnabled (materialColours, ! points.empty());
        view.setSelectedId (startInMatrix ? scoreMatrix : points.empty() ? pitches : contour,
                            juce::dontSendNotification);
        view.onChange = [this]
        {
            copyForPaste.setVisible (view.getSelectedId() == scoreMatrix);
            sendToScore.setVisible (view.getSelectedId() == scoreMatrix);
            transpose.setVisible (view.getSelectedId() == scoreMatrix);
            pitchRanges.setVisible (view.getSelectedId() == scoreMatrix);
            chooseTerritories.setVisible (view.getSelectedId() == scoreMatrix);
            updateTerritoryButtons();
            updateExclusionButtons();
            updateCloudButtons();
            resized();
            repaint();
        };
        addAndMakeVisible (view);
        copyForPaste.setEnabled (copy != nullptr && ! events.empty());
        copyForPaste.setVisible (view.getSelectedId() == scoreMatrix);
        copyForPaste.setTooltip ("Stage the matrix notes for pasting at a score voice and slot");
        copyForPaste.onClick = [this, copy = std::move (copy)]
        {
            if (! copy || events.empty())
                return;
            copy (events);
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addChildComponent (copyForPaste);
        sendToScore.setEnabled (send != nullptr && ! events.empty());
        sendToScore.setVisible (view.getSelectedId() == scoreMatrix);
        sendToScore.setTooltip ("Add the displayed score reading and its generator recipe to the document");
        sendToScore.onClick = [this, send = std::move (send)]
        {
            if (! send || events.empty())
                return;
            const auto error = send (events, recipe);
            if (error.isNotEmpty())
            {
                transferStatus.setText (error, juce::dontSendNotification);
                return;
            }
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addChildComponent (sendToScore);
        addChildComponent (transpose);
        transpose.setVisible (view.getSelectedId() == scoreMatrix);
        transpose.setFieldEnabled (reading.success);
        transpose.setCaptionWidth (72);
        transpose.setTooltip ("Transpose the matrix's score reading in quarter tones");
        if (reading.success)
            transpose.setValue ((double) recipe.params.at ("imageContourTranspose").integer);
        transpose.onValueChanged = [this]
        {
            const auto previous = (int) recipe.params.at ("imageContourTranspose").integer;
            const auto shift = (int) transpose.getValue();
            if (previous == shift)
                return;
            auto candidate = recipe.params;
            candidate["imageContourTranspose"] = guerrero::generator::GeneratorParam::makeInteger (shift);
            if (const auto error = replaceReading (candidate); error.isNotEmpty())
            {
                transferStatus.setText (error, juce::dontSendNotification);
                transpose.setValue (previous);
            }
        };
        addChildComponent (pitchRanges);
        pitchRanges.setVisible (view.getSelectedId() == scoreMatrix);
        pitchRanges.setEnabled (reading.success);
        pitchRanges.onClick = [this] { editPitchRanges(); };
        addChildComponent (chooseTerritories);
        chooseTerritories.setVisible (view.getSelectedId() == scoreMatrix);
        chooseTerritories.setEnabled (reading.success);
        chooseTerritories.onClick = [this]
        {
            const juce::Component::SafePointer<ImageContourView> safe (this);
            openImageTerritoryPicker (*this, recipe.params, [safe] (const juce::StringArray& selected)
            {
                if (safe == nullptr)
                    return juce::String ("Reopen the matrix to choose territories.");
                using P = guerrero::generator::GeneratorParam;
                auto candidate = safe->recipe.params;
                candidate["imageContourTerritory"] = P::makeInteger (0);
                candidate["imageContourActiveTerritories"] = P::makeText (joinListItems (selected, ',').toStdString());
                return safe->replaceReading (candidate, true);
            });
        };
        for (auto* button : {&copyContour, &copyColour, &clearTerritories, &undoTerritories})
            addChildComponent (*button);
        copyContour.onClick = [this] { copyTerritoryInMatrix (true); };
        copyColour.onClick = [this] { copyTerritoryInMatrix (false); };
        clearTerritories.onClick = [this] { showTerritoryError (setTerritoryEdits ({"", ""}, true)); };
        undoTerritories.onClick = [this]
        {
            if (territoryEdits.empty())
                return;
            const auto error = setTerritoryEdits (territoryEdits.back(), false);
            if (error.isEmpty())
                territoryEdits.pop_back();
            showTerritoryError (error);
            updateTerritoryButtons();
        };
        updateTerritoryButtons();
        addChildComponent (addExclusion);
        addChildComponent (clearExclusions);
        addChildComponent (station);
        addChildComponent (saveCloud);
        saveCloud.setTooltip (cloudSaveHint);
        station.setTooltip ("Open the displayed contours and territory materials in the 3D Station");
        station.onClick = [this, openCloud = std::move (openCloud)]
        {
            if (! openCloud || points.empty())
                return;
            Cloud cloud;
            cloud.objectPoints = points;
            cloud.objectMaterials = materials;
            openCloud (cloud);
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        saveCloud.onClick = [this] { chooseCloudFile(); };
        updateCloudButtons();
        addExclusion.setTooltip ("Drag on the image, then keep the points on the left side of the arrow");
        clearExclusions.setTooltip ("Restore the full contours for the selected territories");
        const auto apply = [this, edit = std::move (editExclusions)] (juce::String entry)
        {
            const auto error = edit (std::move (entry));
            if (error.isNotEmpty())
                transferStatus.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        addExclusion.onClick = [this, apply]
        {
            if (! pendingLine)
                return;
            const auto [start, end] = *pendingLine;
            apply (juce::String (start.x, 9) + "," + juce::String (start.y, 9)
                   + "," + juce::String (end.x, 9) + "," + juce::String (end.y, 9));
        };
        clearExclusions.onClick = [apply] { apply ({}); };
        updateExclusionButtons();
        transferStatus.setColour (juce::Label::textColourId, compositionlab::ui::labErrorColour());
        addAndMakeVisible (transferStatus);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        auto controls = area.removeFromTop (28);
        view.setBounds (controls.removeFromLeft (168));
        auto geometryControls = controls;
        addExclusion.setBounds (geometryControls.removeFromLeft (150).withTrimmedLeft (4));
        clearExclusions.setBounds (geometryControls.removeFromLeft (90).withTrimmedLeft (4));
        sendToScore.setBounds (controls.removeFromRight (118));
        copyForPaste.setBounds (controls.removeFromRight (126).withTrimmedRight (4));
        auto detailRow = area.removeFromTop (24);
        if (isGeometryView())
        {
            saveCloud.setBounds (detailRow.removeFromRight (110).reduced (2, 1));
            station.setBounds (detailRow.removeFromRight (96).reduced (2, 1));
        }
        if (transpose.isVisible())
            transpose.setBounds (detailRow.removeFromRight (192).reduced (2, 1));
        if (pitchRanges.isVisible())
            pitchRanges.setBounds (detailRow.removeFromRight (114).reduced (2, 1));
        if (chooseTerritories.isVisible())
            chooseTerritories.setBounds (detailRow.removeFromRight (96).reduced (2, 1));
        transferStatus.setBounds (detailRow);
        if (copyContour.isVisible())
        {
            auto edits = area.removeFromTop (28);
            for (auto* button : {&copyContour, &copyColour, &clearTerritories, &undoTerritories})
                button->setBounds (edits.removeFromLeft (122).reduced (2, 1));
        }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        drawingExclusion = false;
        if (! event.mods.isLeftButtonDown() || ! isGeometryView() || points.empty()
            || ! plotBounds().contains (event.position))
            return;
        const auto start = imagePoint (event.position);
        pendingLine = std::pair {start, start};
        drawingExclusion = true;
        transferStatus.setText ({}, juce::dontSendNotification);
        updateExclusionButtons();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (! drawingExclusion)
            return;
        pendingLine->second = imagePoint (event.position);
        updateExclusionButtons();
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override { drawingExclusion = false; }

    void paint (juce::Graphics& g) override
    {
        using namespace compositionlab::ui;
        g.fillAll (labPanelColour());
        const auto plot = plotBounds().toNearestInt();
        g.setColour (labOutlineColour());
        g.drawRect (plot);

        const auto mode = view.getSelectedId();
        const bool geometry = isGeometryView();
        const bool matrix = mode == scoreMatrix;
        if (geometry ? points.empty() : events.empty())
            return;
        const auto ordinate = [mode] (const guerrero::MusicalEvent& event)
        {
            if (mode == durations)
                return event.duration.toDouble();
            return mode == scoreMatrix ? static_cast<double> (event.voiceId) : event.pitch->value;
        };
        double xMin = 0.0, xMax = 1.0, yMin = 0.0, yMax = 1.0;
        if (! geometry)
        {
            xMin = events.front().startTime.toDouble();
            xMax = xMin;
            yMin = yMax = ordinate (events.front());
            for (const auto& event : events)
            {
                xMax = std::max (xMax, (event.startTime + event.duration).toDouble());
                yMin = std::min (yMin, ordinate (event));
                yMax = std::max (yMax, ordinate (event));
            }
        }
        const auto draw = [&] (double x, double y)
        {
            const auto u = xMax > xMin ? (x - xMin) / (xMax - xMin) : 0.5;
            const auto v = yMax > yMin ? (y - yMin) / (yMax - yMin) : 0.5;
            g.fillEllipse ((float) (plot.getX() + u * plot.getWidth()) - 2.0f,
                           (float) (plot.getBottom() - v * plot.getHeight()) - 2.0f, 4.0f, 4.0f);
        };
        g.setColour (labTextColour());
        if (geometry)
        {
            for (size_t i = 0; i < points.size(); ++i)
            {
                const auto& point = points[i];
                if (mode == luminance)
                    g.setColour (labDimTextColour().interpolatedWith (labTextColour(), (float) point.z));
                else if (mode == materialColours)
                    g.setColour (compositionlab::materialColour (materials.empty() ? 0 : static_cast<int> (materials[i])));
                draw (point.x, point.y);
            }
            const auto drawExclusion = [&] (juce::Point<float> start, juce::Point<float> end)
            {
                g.drawArrow ({plotBounds().getRelativePoint (start.x, 1.0f - start.y),
                              plotBounds().getRelativePoint (end.x, 1.0f - end.y)}, 1.5f, 7.0f, 9.0f);
            };
            g.setColour (labDimTextColour());
            for (const auto& entry : lines)
            {
                const auto fields = splitListItems (entry, ',');
                if (fields.size() == 4)
                    drawExclusion ({fields[0].getFloatValue(), fields[1].getFloatValue()},
                                   {fields[2].getFloatValue(), fields[3].getFloatValue()});
            }
            g.setColour (labTextColour());
            if (pendingLine && pendingLine->first != pendingLine->second)
                drawExclusion (pendingLine->first, pendingLine->second);
        }
        else
        {
            const auto timeSpan = xMax - xMin;
            const auto laneHeight = (float) plot.getHeight() / (float) (yMax - yMin + 1.0);
            for (const auto& event : events)
            {
                g.setColour (compositionlab::materialColour ((int) event.materialId));
                if (matrix && timeSpan > 0.0)
                {
                    const auto x = plot.getX() + (float) ((event.startTime.toDouble() - xMin) / timeSpan) * plot.getWidth();
                    const auto y = plot.getBottom() - (float) (event.voiceId - yMin + 1.0) * laneHeight;
                    const auto width = (float) (event.duration.toDouble() / timeSpan) * plot.getWidth();
                    g.fillRect (x, y + laneHeight * 0.2f, std::max (1.0f, width), laneHeight * 0.6f);
                }
                else
                    draw (event.startTime.toDouble(), ordinate (event));
            }
        }

        g.setColour (labTextColour());
        const juce::String yLabel = geometry ? "Image Y" : matrix ? "Voice"
            : mode == durations ? "Duration (beats)" : "Pitch (quarter tones)";
        g.drawText (yLabel, plot.getX(), plot.getY() - 24, plot.getWidth(), 20, juce::Justification::centredLeft);
        const auto edgeLabel = [&] (double value, int y)
        {
            g.drawText (juce::String (value, mode == pitches || matrix ? 0 : 3), 8, y - 10,
                        plot.getX() - 16, 20, juce::Justification::centredRight);
        };
        if (yMin == yMax)
            edgeLabel (yMin, plot.getCentreY());
        else
        {
            edgeLabel (yMax, plot.getY());
            edgeLabel (yMin, plot.getBottom());
        }
        const auto xLabel = geometry ? "Image X" : "Start (beats)";
        const auto axis = plot.withY (plot.getBottom() + 8).withHeight (22);
        g.drawText (xLabel, axis, juce::Justification::centred);
        g.drawText (juce::String (xMin, 3), axis, juce::Justification::centredLeft);
        g.drawText (juce::String (xMax, 3), axis, juce::Justification::centredRight);
    }

private:
    enum { contour = 1, luminance, pitches, durations, scoreMatrix, materialColours };
    using TerritoryEdits = std::pair<std::string, std::string>;

    void showTerritoryError (const juce::String& error)
    {
        transferStatus.setText (error, juce::dontSendNotification);
    }

    static TerritoryEdits getTerritoryEdits (const Params& params)
    {
        return {params.at ("imageContourPalette").text, params.at ("imageContourCopies").text};
    }

    void updateTerritoryButtons()
    {
        const bool matrix = view.getSelectedId() == scoreMatrix && ! events.empty();
        for (auto* button : {&copyContour, &copyColour, &clearTerritories, &undoTerritories})
            button->setVisible (matrix);
        if (! matrix)
            return;
        const bool multiple = recipe.params.at ("levels").integer > 1;
        copyContour.setEnabled (multiple);
        copyColour.setEnabled (multiple);
        const auto [palette, copies] = getTerritoryEdits (recipe.params);
        clearTerritories.setEnabled (! palette.empty() || ! copies.empty());
        undoTerritories.setEnabled (! territoryEdits.empty());
    }

    juce::String setTerritoryEdits (const TerritoryEdits& edits, bool remember)
    {
        const auto previous = getTerritoryEdits (recipe.params);
        if (previous == edits)
            return {};
        using P = guerrero::generator::GeneratorParam;
        auto candidate = recipe.params;
        candidate["imageContourPalette"] = P::makeText (edits.first);
        candidate["imageContourCopies"] = P::makeText (edits.second);
        const auto error = replaceReading (candidate, true);
        if (error.isEmpty() && remember)
        {
            if (territoryEdits.size() == 32)
                territoryEdits.erase (territoryEdits.begin());
            territoryEdits.push_back (previous);
        }
        updateTerritoryButtons();
        return error;
    }

    void copyTerritoryInMatrix (bool contour)
    {
        const juce::Component::SafePointer<ImageContourView> safe (this);
        openTerritoryCopyDialog (*this, (int) recipe.params.at ("levels").integer, contour,
            [safe, contour] (int source, int destination)
            {
                if (safe == nullptr)
                    return juce::String ("Reopen the matrix to edit territories.");
                using guerrero::generator::ImageContoursGenerator;
                auto candidate = safe->recipe.params;
                const auto error = contour ? ImageContoursGenerator::copyTerritoryContour (candidate, source, destination)
                                           : ImageContoursGenerator::copyTerritoryColour (candidate, source, destination);
                return error.empty() ? safe->setTerritoryEdits (getTerritoryEdits (candidate), true) : juce::String (error);
            });
    }

    juce::String replaceReading (const Params& candidate, bool refreshGeometry = false)
    {
        auto updated = regenerate (candidate);
        if (! updated.success)
            return juce::String (updated.error);
        events = std::move (updated.material.events);
        recipe = std::move (updated.provenance);
        if (refreshGeometry)
        {
            auto geometryParams = recipe.params;
            geometryParams["imageContourOutput"] = guerrero::generator::GeneratorParam::makeText ("point-cloud");
            auto geometry = regenerate (geometryParams);
            points = std::move (geometry.material.objectPoints);
            materials = std::move (geometry.material.objectMaterials);
            for (const int mode : {contour, luminance, materialColours})
                view.setItemEnabled (mode, ! points.empty());
            updateCloudButtons();
        }
        transferStatus.setText ({}, juce::dontSendNotification);
        repaint();
        return {};
    }

    void editPitchRanges()
    {
        auto* dialog = new juce::AlertWindow ("Matrix pitch ranges",
            "Enter pitch bounds in quarter tones (0–127). Choose a pitch grid for each contour group.",
            juce::MessageBoxIconType::NoIcon, this);
        const auto addPitch = [this, dialog] (const char* key, const char* label)
        {
            dialog->addTextEditor (key, juce::String ((int) recipe.params.at (key).integer), label);
        };
        const auto addGrid = [this, dialog] (const char* key, const char* label)
        {
            dialog->addComboBox (key, {"Quarter tones", "Semitones"}, label);
            dialog->getComboBoxComponent (key)->setSelectedId (recipe.params.at (key).boolean ? 1 : 2);
        };
        addPitch ("lowPitch", "Image low pitch");
        addPitch ("highPitch", "Image high pitch");
        addGrid ("imageContourQuarterTones", "Image pitch grid");
        dialog->addComboBox ("imageContourSeparateCopyRange", {"Use image range", "Use separate range"}, "Copy range");
        auto* copyRange = dialog->getComboBoxComponent ("imageContourSeparateCopyRange");
        copyRange->setSelectedId (recipe.params.at ("imageContourSeparateCopyRange").boolean ? 2 : 1);
        addPitch ("imageContourCopyLow", "Copy low pitch");
        addPitch ("imageContourCopyHigh", "Copy high pitch");
        addGrid ("imageContourCopyQuarterTones", "Copy pitch grid");
        copyRange->onChange = [dialog, copyRange]
        {
            const bool separate = copyRange->getSelectedId() == 2;
            dialog->getTextEditor ("imageContourCopyLow")->setEnabled (separate);
            dialog->getTextEditor ("imageContourCopyHigh")->setEnabled (separate);
        };
        copyRange->onChange();
        dialog->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
        dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<ImageContourView> safe (this);
        const juce::Component::SafePointer<juce::AlertWindow> editor (dialog);
        dialog->getButton ("Apply")->onClick = [safe, editor]
        {
            if (safe == nullptr || editor == nullptr)
                return;
            using P = guerrero::generator::GeneratorParam;
            auto candidate = safe->recipe.params;
            const bool separate = editor->getComboBoxComponent ("imageContourSeparateCopyRange")->getSelectedId() == 2;
            for (const auto* key : {"lowPitch", "highPitch", "imageContourCopyLow", "imageContourCopyHigh"})
            {
                if (! editor->getTextEditor (key)->isEnabled())
                    continue;
                const auto text = editor->getTextEditorContents (key).trim().toStdString();
                const auto* end = text.data() + text.size();
                int pitch = -1;
                const auto parsed = std::from_chars (text.data(), end, pitch);
                if (parsed.ec != std::errc {} || parsed.ptr != end || pitch < 0 || pitch > 127)
                {
                    editor->setMessage ("Enter integer pitch bounds from 0 to 127.");
                    return;
                }
                candidate[key] = P::makeInteger (pitch);
            }
            candidate["imageContourSeparateCopyRange"] = P::makeBoolean (separate);
            for (const auto* key : {"imageContourQuarterTones", "imageContourCopyQuarterTones"})
                candidate[key] = P::makeBoolean (editor->getComboBoxComponent (key)->getSelectedId() == 1);
            const auto validRange = [&candidate] (const char* lowKey, const char* highKey, const char* gridKey)
            {
                const auto low = candidate.at (lowKey).integer;
                const auto high = candidate.at (highKey).integer;
                return low <= high && (candidate.at (gridKey).boolean || low + low % 2 <= high);
            };
            const auto* copyLow = separate ? "imageContourCopyLow" : "lowPitch";
            const auto* copyHigh = separate ? "imageContourCopyHigh" : "highPitch";
            if (! validRange ("lowPitch", "highPitch", "imageContourQuarterTones")
                || ! validRange (copyLow, copyHigh, "imageContourCopyQuarterTones"))
            {
                editor->setMessage ("Each range must be ordered and include a pitch on its chosen grid.");
                return;
            }
            if (const auto error = safe->replaceReading (candidate); error.isNotEmpty())
                editor->setMessage (error);
            else
                editor->exitModalState (1);
        };
        dialog->enterModalState (true, nullptr, true);
    }

    bool isGeometryView() const
    {
        const auto mode = view.getSelectedId();
        return mode == contour || mode == luminance || mode == materialColours;
    }
    void updateCloudButtons()
    {
        const bool available = isGeometryView() && ! points.empty();
        station.setVisible (available);
        saveCloud.setVisible (available);
    }

    void chooseCloudFile()
    {
        if (points.empty())
            return;
        const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        cloudChooser = std::make_unique<juce::FileChooser> ("Save the displayed contour geometry",
            folder.getChildFile ("image-contours.station3d"), cloudFileTypes, true, false, this);
        guerrero::generator::GeneratedMaterial cloud;
        cloud.objectPoints = points;
        cloud.objectMaterials = materials;
        const juce::Component::SafePointer<ImageContourView> safe (this);
        cloudChooser->launchAsync (juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, cloud = std::move (cloud)] (const juce::FileChooser& chooser)
            {
                const auto file = chooser.getResult();
                if (safe == nullptr || file == juce::File())
                    return;
                const auto error = writePointCloud (file, cloud);
                safe->transferStatus.setText (error.isEmpty() ? "Saved " + file.getFileName() : error,
                                              juce::dontSendNotification);
            });
    }
    juce::Rectangle<float> plotBounds() const
    {
        return getLocalBounds().reduced (12).withTrimmedTop (copyContour.isVisible() ? 88 : 60)
            .withTrimmedLeft (52).withTrimmedBottom (38).toFloat();
    }
    juce::Point<float> imagePoint (juce::Point<float> position) const
    {
        const auto plot = plotBounds();
        return {juce::jlimit (0.0f, 1.0f, (position.x - plot.getX()) / plot.getWidth()),
                juce::jlimit (0.0f, 1.0f, (plot.getBottom() - position.y) / plot.getHeight())};
    }
    void updateExclusionButtons()
    {
        const bool geometry = isGeometryView();
        addExclusion.setVisible (geometry);
        addExclusion.setEnabled (lines.size() < 16 && pendingLine && pendingLine->first != pendingLine->second);
        clearExclusions.setVisible (geometry);
        clearExclusions.setEnabled (! lines.isEmpty());
    }
    std::vector<guerrero::geometry::Point3> points;
    std::vector<guerrero::MaterialId> materials;
    std::vector<guerrero::MusicalEvent> events;
    Recipe recipe;
    juce::StringArray lines;
    std::function<Result (const Params&)> regenerate;
    std::vector<TerritoryEdits> territoryEdits;
    std::optional<std::pair<juce::Point<float>, juce::Point<float>>> pendingLine;
    bool drawingExclusion = false;
    juce::ComboBox view;
    juce::TextButton copyForPaste {"Copy for paste"};
    juce::TextButton sendToScore {"Send to score"};
    compositionlab::ui::LabNumberField transpose {"Transpose", -127, 127, 1, 0, "q.t."};
    juce::TextButton pitchRanges {"Pitch ranges..."};
    juce::TextButton chooseTerritories {"Territories..."};
    juce::TextButton copyContour {"Copy contour..."}, copyColour {"Copy colour..."};
    juce::TextButton clearTerritories {"Clear edits"}, undoTerritories {"Undo territory edit"};
    juce::TextButton addExclusion {"Add exclusion line"};
    juce::TextButton clearExclusions {"Clear lines"};
    juce::TextButton station {"3D Station"}, saveCloud {"Save 3D file..."};
    std::unique_ptr<juce::FileChooser> cloudChooser;
    juce::Label transferStatus;
};

static constexpr std::array<const char*, 7> bandNames {"ppp", "pp", "p", "mf", "f", "ff", "fff"};
static constexpr std::array<juce::uint32, bandNames.size()> bandColours {
    // Median RGB of the seven swatches in Elements frame 162637.
    0xffffffff, 0xffdee43c, 0xff00ff00, 0xff008dff, 0xff0400ff, 0xffe828e7, 0xfff90000};


double wavelengthPosition (double nm, bool wide)
{
    return wide ? std::log (nm / 30.0) / std::log (13000.0 / 30.0)
                : std::log (nm / 100.0) / std::log (20.0);
}

class ElementPicker;

class SpectrumChart final : public juce::Component
{
public:
    using Line = guerrero::generator::SpectralLine;
    using PitchMapping = guerrero::generator::SpectrumPitchMapping;
    using Timbre = guerrero::OfflineRenderTimbre;
    using PlayReading = std::function<juce::String (const std::string&, const std::vector<Line>&, const PitchMapping&, Timbre, bool, bool)>;
    using SendReading = std::function<juce::String (const std::string&, const std::vector<Line>&, const PitchMapping&, const char*, bool, bool)>;
    using MapSelection = std::function<juce::String (const std::vector<Line>&, const PitchMapping&,
                                                     std::optional<Timbre>, bool)>;

    SpectrumChart (std::string element, std::vector<Line> source, PitchMapping mapping, PlayReading play,
                   std::function<void()> stop, SendReading send, MapSelection map, bool eliminateRepeated, bool allowCopy,
                   bool expanded, bool wide, bool complete)
        : wideRange (wide), expandedRange (expanded), completeRange (complete), playVisible (std::move (play)),
          stopAudition (std::move (stop)), sendVisible (std::move (send))
    {
        pitchLow.setValue (mapping.low);
        pitchHigh.setValue (mapping.high);
        pitchContractor.setValue (mapping.contractor);
        pitchShift.setValue (mapping.transpose);
        pitchShift.setTooltip ("Shift the folded, contracted spectrum in quarter tones. Keep the shifted range inside 0..127.");
        pitchContractor.setTooltip ("1 keeps the octave-folded pitches. 0 puts every pitch at the range midpoint.");
        for (auto* field : {&pitchLow, &pitchHigh, &pitchContractor, &pitchShift})
        {
            field->setCaptionWidth (field == &pitchContractor ? 86 : field == &pitchShift ? 66 : 53);
            field->setUnitWidth (32);
            field->onValueChanged = [this] { updateLines(); };
            addAndMakeVisible (*field);
        }
        thresholdLabel.setText ("Minimum intensity (%)", juce::dontSendNotification);
        addAndMakeVisible (thresholdLabel);
        chartLimit.setTitle ("Chart line limit");
        chartLimit.setTooltip ("Keep the strongest eligible lines before removing repeated pitches. Applies to display, listening and score transfer.");
        chartLimit.onChange = [this] { updateLines(); };
        addAndMakeVisible (chartLimit);
        threshold.setTitle ("Chart minimum intensity");
        threshold.setRange (0.0, 100.0, 1.0);
        threshold.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
        threshold.onValueChange = [this] { updateLines(); };
        addAndMakeVisible (threshold);
        for (size_t i = 0; i < bands.size(); ++i)
        {
            auto& button = bands[i];
            button.setButtonText (bandNames[i]);
            button.setTooltip ("Include the " + juce::String (bandNames[i]) + " intensity band");
            button.onClick = [this] { updateLines(); };
            addAndMakeVisible (button);
        }
        unfiltered.onClick = [this]
        {
            for (auto& band : bands)
                band.setToggleState (false, juce::dontSendNotification);
            threshold.setValue (0, juce::dontSendNotification);
            chartLimit.setSelectedId (1, juce::dontSendNotification);
            updateLines();
        };
        addAndMakeVisible (unfiltered);
        intervalFirst.setTitle ("First interval line");
        intervalFirst.setTextWhenNothingSelected ("First line");
        intervalSecond.setTitle ("Second interval line");
        intervalSecond.setTextWhenNothingSelected ("Second line");
        for (auto* box : {&intervalFirst, &intervalSecond})
        {
            box->onChange = [this] { updateInterval(); };
            addAndMakeVisible (*box);
        }
        intervalResult.setTitle ("Spectral interval");
        addAndMakeVisible (intervalResult);
        useInterval.setTooltip ("Set Transpose to the signed frequency interval from the first line to the second, rounded to quarter tones");
        useInterval.onClick = [this]
        {
            if (useInterval.isEnabled())
                pitchShift.setValue (intervalShift, true);
        };
        addAndMakeVisible (useInterval);
        table.setTitle ("Spectral line values");
        table.setMultiLine (true, false);
        table.setReadOnly (true);
        table.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(),
                                                       14.0f, juce::Font::plain)));
        addAndMakeVisible (table);
        sendLabel.setText ("Send to score", juce::dontSendNotification);
        addAndMakeVisible (sendLabel);
        addChildComponent (copyForPaste);
        copyForPaste.setVisible (allowCopy);
        copyForPaste.setTooltip ("Stage the chosen reading for a destination voice and slot");
        addChildComponent (mapSelection);
        mapSelection.setVisible (map != nullptr);
        mapSelection.setTooltip ("Use the visible spectral pitches to map the score selection and stage it for paste");
        addChildComponent (listenMapped);
        listenMapped.setVisible (map != nullptr);
        listenMapped.setTooltip ("Hear the passage Map score selection would copy, using score timing and the visible chart lines.");
        listenMapped.onClick = [this, map]
        {
            stopListening();
            if (! map || ! commitPitchMapping())
                return;
            auditionResult (map (visibleLines(), pitchMapping(), selectedTimbre(), repeatAudition.getToggleState()));
        };
        mapSelection.onClick = [this, map = std::move (map)]
        {
            stopListening();
            if (! map || ! commitPitchMapping())
                return;
            const auto error = map (visibleLines(), pitchMapping(), std::nullopt, false);
            if (error.isNotEmpty())
                sendStatus.setText (error, juce::dontSendNotification);
            else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
        };
        for (auto* button : {&sendHorizontal, &sendChord, &sendVoices})
            addAndMakeVisible (*button);
        sendHorizontal.onClick = [this] { sendReading ("horizontal"); };
        sendChord.setName ("spectrum-send-chord-voice");
        sendChord.onClick = [this] { sendReading ("chord-voice"); };
        sendVoices.onClick = [this] { sendReading ("chord-voices"); };
        uniqueSend.setToggleState (eliminateRepeated, juce::dontSendNotification);
        uniqueSend.setTooltip ("Merge repeated mapped pitches when sending visible lines to the score.");
        uniqueSend.setEnabled (sendVisible != nullptr);
        addAndMakeVisible (uniqueSend);
        uniqueAudition.setToggleState (eliminateRepeated, juce::dontSendNotification);
        uniqueAudition.setTooltip ("Audition each mapped pitch once, using its first eligible wavelength.");
        uniqueAudition.onClick = [this] { updateAudition(); };
        addAndMakeVisible (uniqueAudition);
        auditionThresholdLabel.setText ("Audition minimum (%)", juce::dontSendNotification);
        addAndMakeVisible (auditionThresholdLabel);
        auditionThreshold.setTitle ("Audition minimum intensity");
        auditionThreshold.setRange (0.0, 100.0, 1.0);
        auditionThreshold.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 22);
        auditionThreshold.onValueChange = [this] { updateAudition(); };
        addAndMakeVisible (auditionThreshold);
        auditionLimit.setTitle ("Audition line limit");
        auditionLimit.setTooltip ("Keep the strongest eligible lines before removing repeated pitches. Only affects listening.");
        auditionLimit.onChange = [this] { updateAudition(); };
        addAndMakeVisible (auditionLimit);
        addAndMakeVisible (sendStatus);
        for (auto* button : {&listen, &stopButton})
            addAndMakeVisible (*button);
        listen.onClick = [this] { playAudition (false); };
        auditionLine.setTitle ("Audition line");
        auditionLine.setTextWhenNothingSelected ("No audition lines");
        auditionLine.onChange = [this]
        {
            stopListening();
            updateLineButtons();
        };
        previousLine.onClick = [this] { stepAuditionLine (-1); };
        nextLine.onClick = [this] { stepAuditionLine (1); };
        listenToLine.onClick = [this] { playAudition (true); };
        for (auto* button : {&previousLine, &nextLine, &listenToLine})
            addAndMakeVisible (*button);
        addAndMakeVisible (auditionLine);
        stopButton.setEnabled (false);
        stopButton.onClick = [this] { stopListening(); };
        repeatAudition.setTooltip ("Repeat the spectrum or selected line until stopped.");
        repeatAudition.onClick = [this] { stopListening(); };
        repeatAudition.setEnabled (playVisible != nullptr);
        addAndMakeVisible (repeatAudition);
        timbre.setTitle ("Audition sound");
        timbre.addItem ("Sine waves", 1);
        timbre.addItem ("Piano", 2);
        timbre.addItem ("Bands", 3);
        timbre.setSelectedId (1, juce::dontSendNotification);
        timbre.onChange = [this] { stopListening(); };
        addAndMakeVisible (timbre);
        chartView.setTitle ("Spectrum view");
        chartView.addItemList ({"Wavelength", "Mapped pitch", "Vertical spectrum (nm)", "Intensity (%)",
                                "Linear wavelength (nm)", "Linear 0-43000 nm (estimate)"}, 1);
        chartView.setTooltip ("Vertical views split overlapping lines left to right by wavelength. Click a segment to measure it. "
                              "The 43000 nm scale estimates the hydrogen display in frame 162637.");
        chartColour.setTitle ("Spectrum colour");
        chartColour.addItemList ({"Intensity gradient", "Dynamic bands", "Monochrome"}, 1);
        for (auto* control : {&chartView, &chartColour})
        {
            control->setSelectedId (1, juce::dontSendNotification);
            addAndMakeVisible (*control);
        }
        chartColour.onChange = [this] { repaint(); };
        chartView.onChange = [this] { matchBrowserAxis(); resized(); repaint(); };
        elementButton.setTooltip ("Choose another preset from the periodic table");
        elementButton.onClick = [this] { chooseElement(); };
        showTable.setTooltip ("Show the periodic table and all preset spectra beside the chart on a wide display.");
        showTable.onClick = [this] { toggleBrowser(); };
        addAndMakeVisible (showTable);
        addAndMakeVisible (elementButton);
        setSource (std::move (element), std::move (source));
    }

    ~SpectrumChart() override;

    int comparisonAxis() const { return std::max (3, chartView.getSelectedId()); }

    void setSource (std::string element, std::vector<Line> source)
    {
        stopListening();
        elementName = std::move (element);
        lines = std::move (source);
        std::stable_sort (lines.begin(), lines.end(), [] (const auto& a, const auto& b)
                          { return a.wavelengthNm < b.wavelengthNm; });
        strongest = 0;
        for (const auto& line : lines)
            strongest = std::max (strongest, line.relativeIntensity);
        threshold.setEnabled (strongest > 0);
        auditionThreshold.setEnabled (strongest > 0);
        for (auto* limit : {&chartLimit, &auditionLimit})
        {
            limit->clear (juce::dontSendNotification);
            limit->addItem ("All " + juce::String ((int) lines.size()) + " lines", 1);
            for (int count = 1; count < (int) lines.size(); ++count)
                limit->addItem ("Strongest " + juce::String (count), count + 1);
            limit->setSelectedId (1, juce::dontSendNotification);
            limit->setEnabled (strongest > 0 && lines.size() > 1);
        }
        for (auto& band : bands)
        {
            band.setEnabled (strongest > 0);
            if (strongest == 0)
                band.setToggleState (false, juce::dontSendNotification);
        }
        const auto label = juce::String (elementName);
        elementButton.setButtonText ("Element: " + label.substring (0, 1).toUpperCase() + label.substring (1));
        intervalFirst.setSelectedId (0, juce::dontSendNotification);
        intervalSecond.setSelectedId (0, juce::dontSendNotification);
        auditionLine.setSelectedId (0, juce::dontSendNotification);
        sendStatus.setText ({}, juce::dontSendNotification);
        updateLines();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        layoutBrowser (area);
        auto pitchRow = area.removeFromTop (30);
        const auto pitchFieldWidth = pitchRow.getWidth() / 4;
        for (auto* field : {&pitchLow, &pitchHigh, &pitchContractor, &pitchShift})
            field->setBounds (pitchRow.removeFromLeft (pitchFieldWidth).reduced (2, 2));
        auto controls = area.removeFromTop (28);
        thresholdLabel.setBounds (controls.removeFromLeft (168));
        chartLimit.setBounds (controls.removeFromRight (142).reduced (2, 0));
        threshold.setBounds (controls);
        auto bandRow = area.removeFromTop (28);
        unfiltered.setBounds (bandRow.removeFromRight (100).reduced (2, 0));
        const auto bandWidth = bandRow.getWidth() / (int) bands.size();
        for (auto& band : bands)
            band.setBounds (bandRow.removeFromLeft (bandWidth));
        auto display = area.removeFromTop (28);
        elementButton.setBounds (display.removeFromLeft (158).reduced (2, 1));
        chartView.setBounds (display.removeFromLeft (display.getWidth() / 2).reduced (2, 1));
        chartColour.setBounds (display.reduced (2, 1));
        if (! verticalSpectrum())
        {
            auto chart = area.removeFromTop (132);
            plot = chart.withTrimmedBottom (22).withTrimmedTop (8).reduced (20, 0).toFloat();
        }
        auto interval = area.removeFromTop (28);
        const auto lineWidth = juce::jmin (130, interval.getWidth() / 4);
        intervalFirst.setBounds (interval.removeFromLeft (lineWidth).reduced (2, 0));
        intervalSecond.setBounds (interval.removeFromLeft (lineWidth).reduced (2, 0));
        useInterval.setBounds (interval.removeFromRight (126).reduced (2, 0));
        intervalResult.setBounds (interval.reduced (4, 0));
        sendStatus.setBounds (area.removeFromBottom (24));
        auto audition = area.removeFromBottom (28);
        listen.setBounds (audition.removeFromLeft (108).reduced (2, 0));
        stopButton.setBounds (audition.removeFromLeft (56).reduced (2, 0));
        timbre.setBounds (audition.removeFromLeft (130).reduced (2, 0));
        repeatAudition.setBounds (audition.removeFromLeft (90).reduced (2, 0));
        showTable.setBounds (audition.removeFromRight (154).reduced (2, 0));
        auto lineAudition = area.removeFromBottom (28);
        previousLine.setBounds (lineAudition.removeFromLeft (100).reduced (2, 0));
        nextLine.setBounds (lineAudition.removeFromLeft (86).reduced (2, 0));
        listenToLine.setBounds (lineAudition.removeFromRight (110).reduced (2, 0));
        auditionLine.setBounds (lineAudition.reduced (2, 0));
        auto auditionFilter = area.removeFromBottom (28);
        auditionThresholdLabel.setBounds (auditionFilter.removeFromLeft (168));
        auditionLimit.setBounds (auditionFilter.removeFromRight (142).reduced (2, 0));
        auditionThreshold.setBounds (auditionFilter);
        auto repeats = area.removeFromBottom (28);
        uniqueSend.setBounds (repeats.removeFromLeft (repeats.getWidth() / 2));
        uniqueAudition.setBounds (repeats);
        auto transfer = area.removeFromBottom (28);
        sendLabel.setBounds (transfer.removeFromLeft (98));
        const auto buttonWidth = transfer.getWidth() / 3;
        for (auto* button : {&sendHorizontal, &sendChord, &sendVoices})
            button->setBounds (transfer.removeFromLeft (buttonWidth).reduced (2, 0));
        if (copyForPaste.isVisible())
        {
            auto copyRow = area.removeFromBottom (26);
            copyForPaste.setBounds (copyRow.removeFromLeft (160));
            mapSelection.setBounds (copyRow.removeFromLeft (190).reduced (2, 0));
            listenMapped.setBounds (copyRow.removeFromLeft (190).reduced (2, 0));
        }
        if (verticalSpectrum())
            plot = area.removeFromLeft (168).withTrimmedLeft (54).reduced (6, 10).toFloat();
        table.setBounds (area.withTrimmedTop (4));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (findColour (juce::ResizableWindow::backgroundColourId));
        for (size_t i = 0; i < bands.size(); ++i)
        {
            const auto row = bands[i].getBounds();
            g.setColour (juce::Colour (bandColours[i]));
            g.fillRect (row.getX() + 24, row.getBottom() - 3, 18, 3);
        }
        const bool vertical = verticalSpectrum();
        g.setColour (vertical ? juce::Colours::black : juce::Colour (0xff171b24));
        g.fillRect (plot);
        const bool pitchView = chartView.getSelectedId() == 2;
        const auto mapping = pitchMapping();
        g.setFont (12.0f);
        const auto ticks = pitchView ? std::array<int, 5> {0, 32, 64, 96, 127}
                         : intensityView() ? std::array<int, 5> {0, 25, 50, 75, 100}
                         : linearLimit() > 0 ? std::array<int, 5> {0, linearLimit() / 4, linearLimit() / 2,
                                                                    linearLimit() * 3 / 4, linearLimit()}
                         : wideRange ? std::array<int, 5> {30, 150, 600, 3000, 13000}
                                     : std::array<int, 5> {100, 200, 400, 800, 2000};
        for (const auto value : ticks)
        {
            const auto tick = juce::roundToInt (axisPosition (value));
            if (vertical)
            {
                g.setColour (findColour (juce::Label::textColourId));
                g.drawText (juce::String (value) + (intensityView() ? "%" : " nm"), (int) plot.getX() - 59,
                            tick - 8, 54, 16, juce::Justification::centredRight);
                continue;
            }
            g.setColour (juce::Colour (0xff343b48));
            g.drawVerticalLine (tick, plot.getY(), plot.getBottom());
            g.setColour (findColour (juce::Label::textColourId));
            g.drawText (juce::String (value) + (pitchView ? " q.t." : " nm"), tick - 25,
                        (int) plot.getBottom() + 2, 50, 16, juce::Justification::centred);
        }
        if (intensityView() && unknownRow())
        {
            g.setColour (findColour (juce::Label::textColourId));
            g.drawText ("Unknown", (int) plot.getX() - 59, (int) plot.getBottom() - 9, 54, 16,
                        juce::Justification::centredRight);
        }
        const auto segments = verticalSegments();
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const auto& line = lines[i];
            if (! shown[i])
                continue;
            const auto position = linePosition (line, mapping);
            if (! position)
                continue;
            const auto strength = fraction (line);
            const auto known = line.relativeIntensity > 0;
            auto ink = juce::Colour (0xffabb2bc);
            if (known && chartColour.getSelectedId() == 1)
                ink = juce::Colour (0xff418ee0).interpolatedWith (juce::Colour (0xffff8c43), strength);
            else if (known && chartColour.getSelectedId() == 2)
                ink = juce::Colour (bandColours[bandFor (line)]);
            g.setColour (ink);
            const auto height = known ? juce::jmax (3.0f, strength * (plot.getHeight() - 3.0f)) : 8.0f;
            if (vertical)
            {
                const auto segment = segments[i];
                const int gap = segment.getWidth() > 5 && segment.getRight() < (int) plot.getRight() ? 1 : 0;
                g.fillRect (segment.withTrimmedRight (gap));
            }
            else
                g.fillRect (*position - 1.0f, plot.getBottom() - height, 2.0f, height);
        }
        g.setColour (juce::Colours::white);
        for (const auto* box : {&intervalFirst, &intervalSecond})
            if (const auto id = box->getSelectedId(); id > 0)
            {
                if (const auto position = linePosition (lines[(size_t) id - 1], mapping))
                {
                    if (vertical)
                    {
                        const auto segment = segments[(size_t) id - 1];
                        g.fillRect (segment.getCentreX() - 1, segment.getY() - 2, 3, 5);
                    }
                    else
                        g.fillRect (*position - 3.0f, plot.getY(), 6.0f, 3.0f);
                }
            }
    }

    void mouseDown (const juce::MouseEvent& event) override
    {
        if (! event.mods.isLeftButtonDown() || ! plot.contains (event.position))
            return;
        const auto mapping = pitchMapping();
        int picked = 0;
        float distance = 7.0f;
        const auto segments = verticalSegments();
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const auto& line = lines[i];
            if (! shown[i])
                continue;
            if (const auto position = linePosition (line, mapping))
            {
                if (verticalSpectrum() && (event.position.x < segments[i].getX()
                                           || event.position.x >= segments[i].getRight()))
                    continue;
                const auto offset = verticalSpectrum() ? std::abs (event.position.y - (float) segments[i].getY())
                                                       : std::abs (event.position.x - *position);
                if (offset < distance)
                {
                    distance = offset;
                    picked = (int) i + 1;
                }
            }
        }
        if (picked == 0)
            return;
        const auto first = intervalFirst.getSelectedId();
        const auto second = intervalSecond.getSelectedId();
        if (first != 0 && second != 0)
        {
            intervalFirst.setSelectedId (picked, juce::dontSendNotification);
            intervalSecond.setSelectedId (0, juce::dontSendNotification);
        }
        else if (first == 0 && picked != second)
            intervalFirst.setSelectedId (picked, juce::dontSendNotification);
        else if (second == 0 && picked != first)
            intervalSecond.setSelectedId (picked, juce::dontSendNotification);
        updateInterval();
    }

private:
    bool intensityView() const { return chartView.getSelectedId() == 4; }
    int linearLimit() const
    {
        // A zero-origin fit to the five highest isolated hydrogen rows in
        // frame 162637 gives about 42756 nm. Keep this estimate opt-in.
        if (chartView.getSelectedId() == 6) return 43000;
        if (chartView.getSelectedId() == 5) return wideRange ? 13000 : 2000;
        return 0;
    }
    bool verticalSpectrum() const { return chartView.getSelectedId() >= 3; }

    bool unknownRow() const
    {
        return std::any_of (lines.begin(), lines.end(), [] (const auto& line) { return line.relativeIntensity == 0; });
    }

    // The source is wavelength sorted. Share the same integer pixel bounds
    // between painting and interval selection, including after filtering.
    std::vector<juce::Rectangle<int>> verticalSegments() const
    {
        if (! verticalSpectrum())
            return {};
        std::vector<juce::Rectangle<int>> result (lines.size());
        std::map<int, std::vector<size_t>> rows;
        const auto mapping = pitchMapping();
        for (size_t i = 0; i < lines.size(); ++i)
            if (shown[i])
                if (const auto y = linePosition (lines[i], mapping))
                    rows[juce::roundToInt (*y)].push_back (i);
        for (const auto& [y, indices] : rows)
        {
            const auto edge = [&] (size_t n)
            {
                return (int) plot.getX() + (int) plot.getWidth() * (int) n / (int) indices.size();
            };
            for (size_t n = 0; n < indices.size(); ++n)
                result[indices[n]] = {edge (n), y, edge (n + 1) - edge (n), 1};
        }
        return result;
    }

    float axisPosition (double value) const
    {
        if (intensityView())
        {
            const auto height = plot.getHeight() - 1.0f - (unknownRow() ? 18.0f : 0.0f);
            return plot.getY() + height * (1.0f - (float) (value / 100.0));
        }
        const auto unit = chartView.getSelectedId() == 2 ? value / 127.0
                        : linearLimit() > 0 ? value / linearLimit() : wavelengthPosition (value, wideRange);
        if (verticalSpectrum())
            return plot.getBottom() - 1.0f - (plot.getHeight() - 1.0f) * static_cast<float> (unit);
        return plot.getX() + plot.getWidth() * static_cast<float> (unit);
    }

    std::optional<float> linePosition (const Line& line, const PitchMapping& mapping) const
    {
        if (intensityView())
            return line.relativeIntensity == 0 ? plot.getBottom() - 1.0f : axisPosition (100.0 * fraction (line));
        if (chartView.getSelectedId() != 2)
            return axisPosition (line.wavelengthNm);
        const auto pitch = mapping.map (line);
        return pitch ? std::optional<float> (axisPosition (pitch->value)) : std::nullopt;
    }

    float fraction (const Line& line) const
    {
        return strongest > 0 ? (float) line.relativeIntensity / (float) strongest : 0.0f;
    }

    size_t bandFor (const Line& line) const
    {
        return (size_t) std::max (0, line.dynamicBand());
    }

    void keepStrongest (std::vector<size_t>& eligible, int limit) const
    {
        if (limit > 0 && (size_t) limit < eligible.size())
        {
            // Keep earlier wavelengths on intensity ties, then restore reading order.
            std::stable_sort (eligible.begin(), eligible.end(), [this] (size_t a, size_t b)
                { return lines[a].relativeIntensity > lines[b].relativeIntensity; });
            eligible.resize ((size_t) limit);
            std::sort (eligible.begin(), eligible.end());
        }
    }

    bool eligibleLine (const Line& line) const
    {
        if (hasSelectedBands && (line.relativeIntensity == 0 || ! bands[bandFor (line)].getToggleState()))
            return false;
        return passesMinimum (line, threshold.getValue());
    }

    bool passesMinimum (const Line& line, double minimum) const
    {
        return line.relativeIntensity == 0 || 100.0 * line.relativeIntensity >= minimum * strongest;
    }

    PitchMapping pitchMapping() const
    {
        return {static_cast<int> (pitchLow.getValue()), static_cast<int> (pitchHigh.getValue()),
                pitchContractor.getValue(), (int) pitchShift.getValue()};
    }

    bool commitPitchMapping()
    {
        for (auto* field : {&pitchLow, &pitchHigh, &pitchContractor, &pitchShift})
            if (! field->commit())
            {
                sendStatus.setText (field->getValidationError(), juce::dontSendNotification);
                return false;
            }
        return pitchMapping().isValid();
    }

    std::vector<Line> auditionLines() const
    {
        std::vector<Line> selected;
        for (int i = 0; i < auditionLine.getNumItems(); ++i)
            selected.push_back (lines[(size_t) auditionLine.getItemId (i) - 1]);
        return selected;
    }

    static juce::String wavelengthLabel (const Line& line)
    {
        return juce::String (line.wavelengthNm, 7).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " nm";
    }

    void updateLineButtons()
    {
        const auto index = auditionLine.getSelectedItemIndex();
        const bool available = playVisible != nullptr && pitchMapping().isValid() && index >= 0;
        auditionLine.setEnabled (available);
        listenToLine.setEnabled (available);
        previousLine.setEnabled (available && index > 0);
        nextLine.setEnabled (available && index + 1 < auditionLine.getNumItems());
    }

    void updateAudition()
    {
        stopListening();
        const auto prior = auditionLine.getSelectedId();
        auditionLine.clear (juce::dontSendNotification);
        const auto mapping = pitchMapping();
        std::vector<size_t> eligible;
        for (size_t i = 0; i < lines.size(); ++i)
            if (shown[i] && passesMinimum (lines[i], auditionThreshold.getValue()))
                eligible.push_back (i);

        keepStrongest (eligible, auditionLimit.getSelectedItemIndex());
        std::bitset<128> seen;
        for (const auto i : eligible)
        {
            const auto& line = lines[i];
            if (uniqueAudition.getToggleState())
            {
                const auto pitch = mapping.map (line);
                if (! pitch || seen.test ((size_t) pitch->value))
                    continue;
                seen.set ((size_t) pitch->value);
            }
            auditionLine.addItem (wavelengthLabel (line), (int) i + 1);
        }
        auditionLine.setSelectedId (prior, juce::dontSendNotification);
        if (auditionLine.getSelectedId() == 0 && auditionLine.getNumItems() > 0)
            auditionLine.setSelectedItemIndex (0, juce::dontSendNotification);
        listen.setEnabled (playVisible != nullptr && pitchMapping().isValid() && auditionLine.getNumItems() > 0);
        updateLineButtons();
    }

    void stepAuditionLine (int delta)
    {
        const auto index = auditionLine.getSelectedItemIndex() + delta;
        if (index >= 0 && index < auditionLine.getNumItems())
        {
            auditionLine.setSelectedItemIndex (index, juce::dontSendNotification);
            updateLineButtons();
            playAudition (true);
        }
    }

    void playAudition (bool singleLine)
    {
        stopListening();
        if (! commitPitchMapping() || ! playVisible)
            return;
        const auto selectedId = auditionLine.getSelectedId();
        const auto selected = ! singleLine ? auditionLines()
            : selectedId > 0 ? std::vector<Line> {lines[(size_t) selectedId - 1]} : std::vector<Line> {};
        if (selected.empty())
            return;
        auditionResult (playVisible (elementName, selected, pitchMapping(), selectedTimbre(),
                                     uniqueAudition.getToggleState(), repeatAudition.getToggleState()));
    }

    Timbre selectedTimbre() const
    {
        const auto id = timbre.getSelectedId();
        return id == 2 ? Timbre::Piano : id == 3 ? Timbre::Bands : Timbre::Sine;
    }

    void auditionResult (const juce::String& error)
    {
        auditionStarted = error.isEmpty();
        stopButton.setEnabled (auditionStarted);
        sendStatus.setText (auditionStarted ? "Audition started." : error, juce::dontSendNotification);
    }

    std::vector<Line> visibleLines() const
    {
        std::vector<Line> selected;
        for (size_t i = 0; i < lines.size(); ++i)
            if (shown[i])
                selected.push_back (lines[i]);
        return selected;
    }

    void stopListening()
    {
        if (auditionStarted && stopAudition)
            stopAudition();
        auditionStarted = false;
        stopButton.setEnabled (false);
        sendStatus.setText ({}, juce::dontSendNotification);
    }

    void sendReading (const char* reading)
    {
        stopListening();
        if (! commitPitchMapping())
            return;
        const auto selected = visibleLines();
        if (selected.empty() || ! sendVisible)
            return;

        const bool copy = copyForPaste.getToggleState();
        const auto error = sendVisible (elementName, selected, pitchMapping(), reading, uniqueSend.getToggleState(), copy);
        if (copy && error.isEmpty())
        {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                dialog->exitModalState (1);
            return;
        }
        sendStatus.setText (error.isEmpty() ? "Sent visible lines to the score." : error,
                            juce::dontSendNotification);
    }

    void updateIntervalChoices()
    {
        const auto first = intervalFirst.getSelectedId();
        const auto second = intervalSecond.getSelectedId();
        intervalFirst.clear (juce::dontSendNotification);
        intervalSecond.clear (juce::dontSendNotification);
        for (size_t i = 0; i < lines.size(); ++i)
        {
            if (! shown[i])
                continue;
            const auto label = wavelengthLabel (lines[i]);
            intervalFirst.addItem (label, (int) i + 1);
            intervalSecond.addItem (label, (int) i + 1);
        }
        intervalFirst.setSelectedId (first, juce::dontSendNotification);
        intervalSecond.setSelectedId (second, juce::dontSendNotification);
        intervalFirst.setEnabled (intervalFirst.getNumItems() > 0);
        intervalSecond.setEnabled (intervalSecond.getNumItems() > 0);
        updateInterval();
    }

    void updateInterval()
    {
        const auto first = intervalFirst.getSelectedId();
        const auto second = intervalSecond.getSelectedId();
        juce::String message = "Select two lines to measure an interval.";
        const bool measured = first > 0 && second > 0 && first != second;
        useInterval.setEnabled (false);
        if (measured)
        {
            const auto a = lines[(size_t) first - 1].frequencyHz();
            const auto b = lines[(size_t) second - 1].frequencyHz();
            intervalShift = (int) std::lround (24.0 * std::log2 (b / a));
            auto candidate = pitchMapping();
            candidate.transpose = intervalShift;
            useInterval.setEnabled (candidate.isValid());
            const auto ratio = std::max (a, b) / std::min (a, b);
            message = juce::String (ratio, 5) + ":1 · "
                      + juce::String (1200.0 * std::log2 (ratio), 2) + " cents";
        }
        if (measured)
            message << "   " << (intervalShift > 0 ? "+" : "") << intervalShift << " q.t.";
        intervalResult.setText (message, juce::dontSendNotification);
        intervalResult.setTooltip (measured && ! useInterval.isEnabled()
            ? message + "   Shifted pitch range outside 0..127" : message);
        repaint();
    }

    void updateLines()
    {
        hasSelectedBands = std::any_of (bands.begin(), bands.end(),
                                         [] (const auto& band) { return band.getToggleState(); });
        const int limit = chartLimit.getSelectedItemIndex();
        unfiltered.setEnabled (hasSelectedBands || threshold.getValue() > 0 || limit > 0);
        std::vector<size_t> eligible;
        for (size_t i = 0; i < lines.size(); ++i)
            if (eligibleLine (lines[i]))
                eligible.push_back (i);
        keepStrongest (eligible, limit);
        shown.assign (lines.size(), false);
        for (const auto i : eligible)
            shown[i] = true;
        int visibleCount = 0;
        const auto mapping = pitchMapping();
        juce::String values = "Wavelength (nm)  Frequency (THz)  Intensity      Band  Pitch (q.t.)\n";
        for (size_t i = 0; i < lines.size(); ++i)
        {
            if (! shown[i])
                continue;
            const auto& line = lines[i];
            ++visibleCount;
            const auto intensity = line.relativeIntensity > 0
                ? juce::String (line.relativeIntensity) + " (" + juce::String (100.0f * fraction (line), 1) + "%)"
                : juce::String ("Unknown");
            const auto pitch = mapping.map (line);
            values << juce::String (line.wavelengthNm, 7).paddedRight (' ', 17)
                   << juce::String (line.frequencyHz() / 1.0e12, 3).paddedRight (' ', 17)
                   << intensity.paddedRight (' ', 15)
                   << juce::String (line.relativeIntensity > 0 ? bandNames[bandFor (line)] : "—").paddedRight (' ', 6)
                   << (pitch ? juce::String (pitch->value) : "—") << "\n";
        }
        const bool hasVisibleLines = visibleCount > 0;
        thresholdLabel.setText ("Min (%)   " + juce::String (visibleCount) + "/" + juce::String ((int) lines.size())
                                + " lines", juce::dontSendNotification);
        if (! hasVisibleLines)
            values << "\nNo lines match the selected filters.\n";
        table.setText (values, false);
        table.moveCaretToTop (false);
        updateIntervalChoices();
        for (auto* button : {&sendHorizontal, &sendChord, &sendVoices})
            button->setEnabled (hasVisibleLines && mapping.isValid() && sendVisible != nullptr);
        mapSelection.setEnabled (hasVisibleLines && mapping.isValid());
        listenMapped.setEnabled (mapSelection.isEnabled() && playVisible != nullptr);
        updateAudition();
        if (! mapping.isValid())
            sendStatus.setText (mapping.low > mapping.high ? "Low pitch must be at or below high pitch."
                : "Keep the transposed pitch range within 0..127.", juce::dontSendNotification);
    }

    void chooseElement();
    void selectPreset (int atomicNumber);
    void toggleBrowser();
    void matchBrowserAxis();
    void layoutBrowser (juce::Rectangle<int>& area);
    static constexpr int browserWidth = 1330;
    bool wideRange, expandedRange, completeRange;
    juce::TextButton showTable {"Table + spectra"};
    std::unique_ptr<ElementPicker> elements, stacks;
    std::string elementName;
    std::vector<Line> lines;
    juce::TextButton elementButton;
    PlayReading playVisible;
    std::function<void()> stopAudition;
    SendReading sendVisible;
    bool auditionStarted = false;
    bool hasSelectedBands = false;
    int strongest = 0;
    juce::Rectangle<float> plot;
    compositionlab::ui::LabNumberField pitchLow {"Low pitch", 0, 127, 1, 0, "q.t."};
    compositionlab::ui::LabNumberField pitchHigh {"High pitch", 0, 127, 1, 0, "q.t."};
    compositionlab::ui::LabNumberField pitchContractor {"Pitch contractor", 0, 1, 0.01, 3};
    juce::Label thresholdLabel;
    juce::Slider threshold;
    std::array<juce::ToggleButton, bandNames.size()> bands;
    juce::TextButton unfiltered {"Unfiltered"};
    juce::TextEditor table;
    juce::ComboBox intervalFirst;
    juce::ComboBox intervalSecond;
    juce::Label intervalResult;
    juce::TextButton useInterval {"Use interval"};
    int intervalShift = 0;
    compositionlab::ui::LabNumberField pitchShift {"Transpose", -127, 127, 1, 0, "q.t."};
    juce::Label sendLabel;
    juce::ToggleButton copyForPaste {"Copy for paste"};
    juce::TextButton mapSelection {"Map score selection"};
    juce::TextButton listenMapped {"Listen to mapped score"};
    juce::TextButton sendHorizontal {"Horizontal reading"};
    juce::TextButton sendChord {"Chord – Voice"};
    juce::TextButton sendVoices {"Chord – Voices"};
    juce::Label sendStatus;
    juce::TextButton listen {"Listen to"};
    juce::TextButton stopButton {"Stop"};
    juce::ToggleButton repeatAudition {"Repeat"};
    juce::TextButton previousLine {"Previous line"};
    juce::TextButton nextLine {"Next line"};
    juce::TextButton listenToLine {"Listen to line"};
    juce::ComboBox timbre;
    std::vector<bool> shown;
    juce::ComboBox chartLimit, auditionLine, auditionLimit;
    juce::ToggleButton uniqueSend {"Unique pitches on send"};
    juce::ToggleButton uniqueAudition {"Unique pitches in audition"};
    juce::Label auditionThresholdLabel;
    juce::Slider auditionThreshold;
    juce::ComboBox chartView, chartColour;
};

struct ElementFamily
{
    const char* name;
    juce::uint32 accent;
};

ElementFamily elementFamily (int atomicNumber)
{
    if (atomicNumber >= 57 && atomicNumber <= 71)
        return {"Lanthanide", 0xff63c5c6};
    if (atomicNumber >= 89 && atomicNumber <= 103)
        return {"Actinide", 0xff57aaab};
    switch (atomicNumber)
    {
        case 3: case 11: case 19: case 37: case 55: case 87:
            return {"Alkali metal", 0xff9fca73};
        case 4: case 12: case 20: case 38: case 56: case 88:
            return {"Alkaline earth metal", 0xffc6b969};
        case 13: case 31: case 49: case 50: case 81: case 82: case 83: case 84:
        case 113: case 114: case 115: case 116:
            return {"Post-transition metal", 0xffd18bb9};
        case 5: case 14: case 32: case 33: case 51: case 52:
            return {"Metalloid", 0xffb3a5ed};
        case 1: case 6: case 7: case 8: case 15: case 16: case 34:
            return {"Other nonmetal", 0xffe78a88};
        case 9: case 17: case 35: case 53: case 85: case 117:
            return {"Halogen", 0xffefad69};
        case 2: case 10: case 18: case 36: case 54: case 86: case 118:
            return {"Noble gas", 0xffa4b9f1};
        default:
            return {"Transition metal", 0xff72b8dc};
    }
}

// PubChem periodic table, AtomicWeight and StandardState, in atomic number order.
// https://pubchem.ncbi.nlm.nih.gov/rest/pug/periodictable/JSON
constexpr std::array elementWeights {
    "1.0080", "4.00260", "7.0", "9.012183", "10.81", "12.011", "14.007", "15.999",
    "18.99840316", "20.180", "22.9897693", "24.305", "26.981538", "28.085", "30.97376200", "32.07",
    "35.45", "39.9", "39.0983", "40.08", "44.95591", "47.867", "50.9415", "51.996",
    "54.93804", "55.84", "58.93319", "58.693", "63.55", "65.4", "69.723", "72.63",
    "74.92159", "78.97", "79.90", "83.80", "85.468", "87.62", "88.90584", "91.22",
    "92.90637", "95.95", "96.906366", "101.1", "102.9055", "106.42", "107.868", "112.41",
    "114.818", "118.71", "121.760", "127.6", "126.9045", "131.29", "132.9054520", "137.33",
    "138.9055", "140.116", "140.90766", "144.24", "144.91275", "150.4", "151.964", "157.25",
    "158.92535", "162.500", "164.93033", "167.26", "168.93422", "173.05", "174.9667", "178.49",
    "180.9479", "183.84", "186.207", "190.2", "192.22", "195.08", "196.96657", "200.59",
    "204.383", "207", "208.98040", "208.982429", "209.98715", "222.01757", "223.019734", "226.025407",
    "227.027750", "232.038", "231.03588", "238.0289", "237.048170", "244.064192", "243.061381", "247.07035",
    "247.07031", "251.07958", "252.0829", "257.09509", "258.09843", "259.10099", "266.120", "267.122",
    "268.126", "269.128", "270.133", "271.137", "278.157", "282.166", "282.170", "286.179",
    "286.183", "291.195", "286.190", "293.205", "294.211", "295.216"
};
static_assert (elementWeights.size() == guerrero::generator::elementSpectra.size());

constexpr std::array<ElementFamily, 4> stateLegend {{
    {"Gas", 0xffec94ff}, {"Liquid", 0xffff7777}, {"Solid", 0xffeeeeee}, {"Predicted", 0xff86e778}
}};

size_t elementState (int number)
{
    switch (number)
    {
        case 1: case 2: case 7: case 8: case 9: case 10: case 17: case 18: case 36: case 54: case 86:
            return 0;
        case 35: case 80:
            return 1;
        default:
            return number >= 110 ? 3 : 2;
    }
}

class ElementPicker final : public juce::Component
{
    class ElementTile final : public juce::TextButton
    {
    public:
        void setPreset (const guerrero::generator::ElementSpectrum& element, int number,
                        const ElementFamily& family, bool expanded, bool wide, bool complete)
        {
            wideRange = wide || complete;
            atomicNumber = juce::String (number);
            elementName = element.name;
            const auto state = stateLegend[elementState (number)];
            stateColour = juce::Colour (state.accent);
            const juce::String weight (elementWeights[(size_t) number - 1]);
            shortWeight = juce::String (weight.getDoubleValue(), 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
            const auto phase = number >= 110 ? (number == 118 ? "Predicted gas" : "Predicted solid") : state.name;
            facts = atomicNumber + " " + elementName + "   " + weight + "   " + phase;
            accent = juce::Colour (family.accent);
            using namespace guerrero::generator;
            if (*element.wavelengthsNm == '\0')
                return;
            std::string error;
            lines = SpectraToPitchGenerator::resolveLines (
                {{"element", GeneratorParam::makeText (element.symbol)},
                 {"expandedSpectrum", GeneratorParam::makeBoolean (expanded)},
                 {"wideSpectrum", GeneratorParam::makeBoolean (wide)},
                 {"completeSpectrum", GeneratorParam::makeBoolean (complete)}}, error);
            // Presets are often stored in intensity order. Match the chart's left-to-right order.
            std::stable_sort (lines.begin(), lines.end(), [] (const auto& a, const auto& b)
            {
                return a.wavelengthNm < b.wavelengthNm;
            });
            for (const auto& line : lines)
                strongest = std::max (strongest, line.relativeIntensity);
        }

        std::function<void()> preview;
        void focusGained (FocusChangeType cause) override
        {
            juce::TextButton::focusGained (cause);
            if (preview)
                preview();
        }

        bool stacked = false, wideRange = false;
        int stackAxis = 3;
        juce::String elementName, facts;
        juce::Colour stateColour;

        juce::String countText() const
        {
            return lines.empty() ? "No preset" : juce::String ((int) lines.size()) + (lines.size() == 1 ? " line" : " lines");
        }

        void drawStack (juce::Graphics& g, juce::Rectangle<int> plot) const
        {
            g.setColour (juce::Colour (0xff0b0d11));
            g.fillRect (plot);
            if (plot.isEmpty() || lines.empty())
                return;
            const bool intensity = stackAxis == 4;
            const bool unknown = intensity && std::any_of (lines.begin(), lines.end(),
                [] (const auto& line) { return line.relativeIntensity == 0; });
            const int baseline = plot.getBottom() - 1;
            const int span = plot.getHeight() - 1 - (unknown ? std::min (18, plot.getHeight() / 4) : 0);
            // At thumbnail widths there may be more lines than pixels. Keep one
            // segment per distinct band, ordered by its first wavelength.
            std::map<int, std::vector<int>> rows;
            for (const auto& line : lines)
            {
                const double position = intensity ? (strongest > 0 ? (double) line.relativeIntensity / strongest : 0.0)
                    : stackAxis == 6 ? line.wavelengthNm / 43000.0
                    : stackAxis == 5 ? line.wavelengthNm / (wideRange ? 13000.0 : 2000.0)
                    : wavelengthPosition (line.wavelengthNm, wideRange);
                const int y = intensity && line.relativeIntensity == 0 ? baseline
                    : plot.getY() + span - juce::roundToInt (position * span);
                auto& colours = rows[y];
                const auto band = line.dynamicBand();
                if (std::find (colours.begin(), colours.end(), band) == colours.end())
                    colours.push_back (band);
            }
            for (const auto& [y, colours] : rows)
            {
                const auto x = [&] (int i) { return plot.getX() + i * plot.getWidth() / (int) colours.size(); };
                for (int i = 0; i < (int) colours.size(); ++i)
                {
                    const auto band = colours[(size_t) i];
                    g.setColour (juce::Colour (band < 0 ? 0xffabb2bc : bandColours[(size_t) band]));
                    g.fillRect (x (i), y, x (i + 1) - x (i), 1);
                }
            }
        }

    private:
        void paintButton (juce::Graphics& g, bool hovered, bool down) override
        {
            auto area = getLocalBounds().toFloat();
            auto background = findColour (juce::TextButton::buttonColourId);
            if (down || hovered || hasKeyboardFocus (false))
                background = background.brighter (down ? 0.30f : 0.15f);
            g.setColour (background);
            g.fillRoundedRectangle (area, 3.0f);
            if (stacked)
            {
                auto bounds = getLocalBounds();
                g.setColour (juce::Colours::white);
                g.setFont (11.0f);
                g.drawFittedText (atomicNumber, bounds.removeFromBottom (12), juce::Justification::centred, 1);
                g.drawFittedText (getButtonText(), bounds.removeFromBottom (14), juce::Justification::centred, 1);
                drawStack (g, bounds.reduced (1));
                return;
            }
            auto header = area.removeFromTop (19.0f);
            g.setColour (accent);
            g.fillRoundedRectangle (header.removeFromLeft (3.0f).reduced (0.0f, 3.0f), 1.0f);
            if (header.getWidth() >= 33.0f)
            {
                g.setFont (8.5f);
                g.drawText (atomicNumber, header.removeFromRight (15.0f).withTrimmedRight (1.0f),
                            juce::Justification::centredRight);
            }
            g.setColour (findColour (juce::TextButton::textColourOffId));
            g.setFont (12.0f);
            g.drawText (getButtonText(), header, juce::Justification::centred);
            if (area.getWidth() >= 32 && area.getHeight() >= 20)
            {
                g.setColour (stateColour);
                g.setFont (10.0f);
                g.drawFittedText (shortWeight, area.removeFromBottom (11).toNearestInt(),
                                  juce::Justification::centred, 1);
            }
            const auto plot = area.reduced (3.0f, 2.0f);
            g.setColour (juce::Colour (0xff171b24));
            g.fillRect (plot);
            for (const auto& line : lines)
            {
                const auto position = wavelengthPosition (line.wavelengthNm, wideRange);
                const auto x = plot.getX() + (float) position * (plot.getWidth() - 1.0f);
                const auto fraction = strongest > 0 ? (float) line.relativeIntensity / (float) strongest : 0.0f;
                const auto known = line.relativeIntensity > 0;
                const auto height = known ? juce::jmax (2.0f, fraction * plot.getHeight()) : 2.0f;
                g.setColour (known ? juce::Colour (0xff418ee0).interpolatedWith (
                                         juce::Colour (0xffff8c43), fraction)
                                    : juce::Colour (0xffabb2bc));
                g.fillRect (x, plot.getBottom() - height, 1.0f, height);
            }
        }

        std::vector<guerrero::generator::SpectralLine> lines;
        int strongest = 0;
        juce::String atomicNumber, shortWeight;
        juce::Colour accent;
    };

public:
    ElementPicker (std::function<void (int)> select, bool presetsOnly, bool expanded, bool wide, bool complete, int axis)
    {
        hint.setText (presetsOnly ? "Choose an element with a preset spectrum."
                                  : "Choose an element. Empty plots require custom wavelengths.",
                      juce::dontSendNotification);
        addAndMakeVisible (hint);
        comparison.setTitle ("Compare axis");
        comparison.addItemList ({"Log wavelength (nm)", "Intensity (%)", "Linear wavelength (nm)",
                                 "Linear 0-43000 nm (estimate)"}, 3);
        comparison.setSelectedId (axis, juce::dontSendNotification);
        comparison.setTooltip ("Compare full presets. Shared rows show each visible dynamic band once. "
                               "Intensity is relative to each element's strongest line. Grey means unknown.");
        comparison.onChange = [this] { resized(); repaint(); };
        addChildComponent (comparison);
        compare.onClick = [this] { resized(); repaint(); };
        addAndMakeVisible (compare);
        // Use the tile palette itself so the legend and the table agree.
        constexpr std::array<int, 10> representatives {3, 4, 57, 89, 26, 13, 5, 1, 9, 2};
        for (size_t i = 0; i < representatives.size(); ++i)
        {
            const auto family = elementFamily (representatives[i]);
            auto& label = familyLabels[i];
            label.setText (family.name, juce::dontSendNotification);
            label.setColour (juce::Label::textColourId, juce::Colour (family.accent));
            label.setFont (juce::Font {juce::FontOptions {13.0f}});
            addAndMakeVisible (label);
        }
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            const auto& element = complete ? guerrero::generator::completeElementSpectra[i]
                                 : wide ? guerrero::generator::wideElementSpectra[i]
                                 : expanded ? guerrero::generator::expandedElementSpectra[i]
                                           : guerrero::generator::elementSpectra[i];
            auto& button = buttons[i];
            const auto number = (int) i + 1;
            const auto family = elementFamily (number);
            button.setPreset (element, number, family, expanded, wide, complete);
            button.setButtonText (element.symbol);
            button.setTitle (juce::String (number) + " " + element.name + ", " + family.name);
            const auto description = *element.wavelengthsNm == '\0'
                ? "Requires custom wavelengths"
                : (*element.stage == '\0' ? "Original preset" : juce::String ("Preset, spectrum ") + element.stage);
            button.setTooltip (button.facts + "   " + family.name + "   " + description);
            if (*element.wavelengthsNm == '\0')
            {
                button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffa4a8ba));
                button.setEnabled (! presetsOnly);
            }
            button.preview = [this, i]
            {
                previewIndex = i;
                repaint();
                if (onPreview)
                    onPreview (i);
            };
            button.onStateChange = [this, i]
            {
                if (buttons[i].isOver())
                    buttons[i].preview();
            };
            button.onClick = [this, select, i]
            {
                const bool close = ! embedded;
                select ((int) i + 1);
                if (close)
                    if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
                        dialog->exitModalState (0);
            };
            addAndMakeVisible (button);
        }
    }

    void embed (bool stacked)
    {
        embedded = true;
        compare.setToggleState (stacked, juce::dontSendNotification);
        compare.setVisible (false);
        setComponentID (stacked ? "elementSpectra" : "periodicTable");
    }

    void highlight (size_t index)
    {
        previewIndex = index;
        repaint();
    }

    void matchAxis (int axis)
    {
        comparison.setSelectedId (axis, juce::sendNotificationSync);
    }

    std::function<void (size_t)> onPreview;

    void paintOverChildren (juce::Graphics& g) override
    {
        if (embedded)
        {
            g.setColour (juce::Colour (0xffffd060));
            g.drawRect (buttons[previewIndex].getBounds(), 1);
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto& tile = buttons[previewIndex];
        if (! compare.getToggleState())
        {
            // Use the gap above the transition metals, even at the narrowest picker size.
            auto gap = juce::Rectangle<int>::leftTopRightBottom (
                buttons[3].getRight() + 4, buttons[0].getY(), buttons[4].getX() - 4, buttons[3].getBottom());
            auto legend = gap.removeFromTop (24);
            g.setFont (13.0f);
            for (const auto& state : stateLegend)
            {
                g.setColour (juce::Colour (state.accent));
                g.drawFittedText (state.name, legend.removeFromLeft (gap.getWidth() / 4),
                                  juce::Justification::centred, 1);
            }
            g.setColour (tile.stateColour);
            g.drawFittedText (tile.facts, gap.removeFromTop (23), juce::Justification::centred, 1);
            g.setColour (juce::Colours::white);
            g.drawFittedText (tile.countText(), gap, juce::Justification::centredTop, 1);
            return;
        }
        auto area = previewArea;
        g.setColour (juce::Colours::white);
        g.setFont (14.0f);
        g.drawFittedText (tile.elementName, area.removeFromTop (24), juce::Justification::centred, 1);
        g.drawFittedText (tile.countText(), area.removeFromBottom (24), juce::Justification::centred, 1);
        tile.drawStack (g, area.reduced (4, 0));
        auto legend = getLocalBounds().reduced (8).removeFromBottom (28);
        const int width = legend.getWidth() / (int) bandNames.size();
        for (size_t i = 0; i < bandNames.size(); ++i)
        {
            auto key = legend.removeFromLeft (width).reduced (4, 0);
            g.setColour (juce::Colour (bandColours[i]));
            g.fillRect (key.removeFromBottom (3));
            g.setColour (juce::Colours::white);
            g.drawText (bandNames[i], key, juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (8);
        auto top = area.removeFromTop (28);
        compare.setBounds (top.removeFromRight (148));
        hint.setBounds (top);
        const bool stacked = compare.getToggleState();
        hint.setVisible (! stacked);
        comparison.setVisible (stacked);
        comparison.setBounds (top.removeFromLeft (240).reduced (0, 2));
        for (auto& label : familyLabels)
            label.setVisible (! stacked);
        for (auto& button : buttons)
        {
            button.stacked = stacked;
            button.stackAxis = comparison.getSelectedId();
        }
        if (stacked)
        {
            area.removeFromBottom (28);
            previewArea = area.removeFromRight (area.getWidth() >= 640 ? 104 : 80);
            const int across = area.getWidth() >= 540 ? 30 : 15;
            const int down = ((int) buttons.size() + across - 1) / across;
            for (int i = 0; i < (int) buttons.size(); ++i)
            {
                const int column = i % across, row = i / across;
                const int x = column * area.getWidth() / across;
                const int y = row * area.getHeight() / down;
                buttons[(size_t) i].setBounds (area.getX() + x, area.getY() + y,
                    (column + 1) * area.getWidth() / across - x - 1,
                    (row + 1) * area.getHeight() / down - y - 2);
            }
            return;
        }
        const int columns = area.getWidth() >= 600 ? 5 : 3;
        const int rows = ((int) familyLabels.size() + columns - 1) / columns;
        const auto legend = area.removeFromBottom (rows * 18);
        for (int i = 0; i < (int) familyLabels.size(); ++i)
            familyLabels[(size_t) i].setBounds (
                legend.getX() + i % columns * legend.getWidth() / columns,
                legend.getY() + i / columns * 18, legend.getWidth() / columns, 18);
        // Atomic numbers in their group positions. Lanthanides and actinides
        // occupy their own rows underneath the main table.
        static constexpr int positions[9][18] {
            {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
            {3,4,0,0,0,0,0,0,0,0,0,0,5,6,7,8,9,10},
            {11,12,0,0,0,0,0,0,0,0,0,0,13,14,15,16,17,18},
            {19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36},
            {37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54},
            {55,56,0,72,73,74,75,76,77,78,79,80,81,82,83,84,85,86},
            {87,88,0,104,105,106,107,108,109,110,111,112,113,114,115,116,117,118},
            {0,0,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,0},
            {0,0,89,90,91,92,93,94,95,96,97,98,99,100,101,102,103,0}
        };
        const auto width = area.getWidth() / 18;
        const auto height = (area.getHeight() - 8) / 9;
        for (int row = 0; row < 9; ++row)
            for (int col = 0; col < 18; ++col)
                if (const auto atomicNumber = positions[row][col]; atomicNumber != 0)
                    buttons[(size_t) atomicNumber - 1].setBounds (
                        area.getX() + col * width,
                        area.getY() + row * height + (row >= 7 ? 8 : 0),
                        width - 2, height - 2);
    }

private:
    juce::Label hint;
    bool embedded = false;
    juce::ToggleButton compare {"Compare spectra"};
    juce::ComboBox comparison;
    juce::Rectangle<int> previewArea;
    size_t previewIndex = 0;
    std::array<juce::Label, 10> familyLabels;
    std::array<ElementTile, guerrero::generator::elementSpectra.size()> buttons;
};

void openPeriodicTable (juce::Component& target, std::function<void (int)> select, bool presetsOnly, bool expanded, bool wide, bool complete, int axis = 3)
{
    auto picker = std::make_unique<ElementPicker> (std::move (select), presetsOnly, expanded, wide, complete, axis);
    const auto display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (target.getScreenBounds());
    const auto width = display != nullptr
        ? juce::jlimit (400, 710, juce::roundToInt (display->userBounds.getWidth()) - 32) : 710;
    picker->setSize (width, width >= 616 ? 468 : 504);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (picker.release());
    options.dialogTitle = "Elements";
    options.componentToCentreAround = &target;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

SpectrumChart::~SpectrumChart()
{
    stopListening();
}

void SpectrumChart::selectPreset (int atomicNumber)
{
    using namespace guerrero::generator;
    const auto index = (size_t) atomicNumber - 1;
    const auto& element = elementSpectra[index];
    std::string error;
    auto preset = SpectraToPitchGenerator::resolveLines (
        {{"element", GeneratorParam::makeText (element.name)},
         {"expandedSpectrum", GeneratorParam::makeBoolean (expandedRange)},
         {"wideSpectrum", GeneratorParam::makeBoolean (wideRange)},
         {"completeSpectrum", GeneratorParam::makeBoolean (completeRange)}}, error);
    if (preset.empty())
        return;
    setSource (element.name, std::move (preset));
    if (elements)
    {
        elements->highlight (index);
        stacks->highlight (index);
    }
}

void SpectrumChart::chooseElement()
{
    const juce::Component::SafePointer<SpectrumChart> safe (this);
    openPeriodicTable (*this, [safe] (int number)
    {
        if (safe)
            safe->selectPreset (number);
    }, true, expandedRange, wideRange, completeRange, comparisonAxis());
}

void SpectrumChart::matchBrowserAxis()
{
    if (stacks)
        stacks->matchAxis (comparisonAxis());
}

void SpectrumChart::toggleBrowser()
{
    auto* window = findParentComponentOfClass<juce::DialogWindow>();
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
    if (! window || ! display)
        return;
    const auto available = display->userBounds.toNearestInt().reduced (12, 24);
    const auto frame = window->getWidth() - getWidth();
    const bool collapse = elements && elements->isVisible();
    if (! collapse && (available.getWidth() < browserWidth + frame || getHeight() < 620))
    {
        chooseElement();
        return;
    }
    const auto width = collapse ? 758 + frame : std::min (1500 + frame, available.getWidth());
    auto bounds = window->getBounds().withSizeKeepingCentre (width, window->getHeight());
    bounds.setX (juce::jlimit (available.getX(), std::max (available.getX(), available.getRight() - width), bounds.getX()));
    window->setBounds (bounds);
}

void SpectrumChart::layoutBrowser (juce::Rectangle<int>& area)
{
    const bool visible = getWidth() >= browserWidth && getHeight() >= 620;
    showTable.setButtonText (visible ? "Chart only" : "Table + spectra");
    if (visible && ! elements)
    {
        const auto select = [this] (int number) { selectPreset (number); };
        const auto create = [&] (bool stacked)
        {
            auto picker = std::make_unique<ElementPicker> (select, true, expandedRange, wideRange, completeRange, comparisonAxis());
            picker->embed (stacked);
            addChildComponent (*picker);
            return picker;
        };
        elements = create (false);
        stacks = create (true);
        elements->onPreview = [this] (size_t index) { stacks->highlight (index); };
        stacks->onPreview = [this] (size_t index) { elements->highlight (index); };
        const auto& catalog = guerrero::generator::elementSpectra;
        for (size_t i = 0; i < catalog.size(); ++i)
            if (juce::String (elementName).equalsIgnoreCase (catalog[i].name)
                || juce::String (elementName).equalsIgnoreCase (catalog[i].symbol))
            {
                elements->highlight (i);
                stacks->highlight (i);
                break;
            }
    }
    if (! elements)
        return;
    elements->setVisible (visible);
    stacks->setVisible (visible);
    if (visible)
    {
        auto browser = area.removeFromLeft (std::min (920, area.getWidth() / 2));
        area.removeFromLeft (6);
        // Preserve four readable comparison rows and show tile masses when space allows.
        const int tableHeight = std::min (browser.getHeight() - 230, std::max (460, browser.getHeight() * 3 / 5));
        elements->setBounds (browser.removeFromTop (tableHeight));
        stacks->setBounds (browser);
    }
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
    generatorField.setTooltip ("The generator that shapes the passage; "
                               "its parameters fill the rows below");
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

    validateRulesButton.onClick = [this] { validateGrammar (true); };
    validateAxiomButton.onClick = [this] { validateGrammar (false); };
    grammarGuideButton.onClick = [this] { showLSystemGrammarGuide(); };
    addChildComponent (validateRulesButton);
    addChildComponent (validateAxiomButton);
    addChildComponent (grammarGuideButton);
    growRulesButton.onClick = [this] { growRules(); };
    reserveRulesButton.onClick = [this] { reserveRules(); };
    restoreRulesButton.onClick = [this] { restoreRules(); };
    growRulesButton.setTooltip ("Add branches to the current productions using the Growth controls");
    reserveRulesButton.setTooltip ("Save the current main and local productions for recovery");
    restoreRulesButton.setTooltip ("Recover the saved main and local productions");
    restoreRulesButton.setEnabled (false);
    for (auto* button : {&growRulesButton, &reserveRulesButton, &restoreRulesButton})
        addChildComponent (*button);
    grammarModelsButton.onClick = [this] { showGrammarModels(); };
    grammarModelsButton.setTooltip ("Add, load or remove grammar models for this Lab session");
    addChildComponent (grammarModelsButton);
    previousGrammarModelButton.setTitle ("Previous grammar model");
    previousGrammarModelButton.setTooltip ("Load previous grammar model");
    previousGrammarModelButton.onClick = [this]
    {
        if (previousGrammarModelButton.isEnabled())
            loadGrammarModel (grammarModelIndex.value_or (grammarModels.size()) - 1);
    };
    nextGrammarModelButton.setTitle ("Next grammar model");
    nextGrammarModelButton.setTooltip ("Load next grammar model");
    nextGrammarModelButton.onClick = [this]
    {
        if (nextGrammarModelButton.isEnabled())
            loadGrammarModel (grammarModelIndex ? *grammarModelIndex + 1 : 0);
    };
    addChildComponent (previousGrammarModelButton);
    addChildComponent (nextGrammarModelButton);
    updateGrammarModelNavigation();
    lSystemWorkButton.onClick = [this] { showLSystemWork(); };
    addChildComponent (lSystemWorkButton);
    lSystemCopyButton.onClick = [this] { copyScorePreviewForPaste ("L-system"); };
    lSystemCopyButton.setTooltip ("Stage the generated score passage for pasting at a voice and slot");
    addChildComponent (lSystemCopyButton);
    captureGraftButton.onClick = [this] { showGraftSlots (true); };
    captureGraftButton.setTooltip ("Capture the selected score notes into an L-system graft slot");
    addChildComponent (captureGraftButton);
    seeGraftButton.onClick = [this] { showGraftSlots (false); };
    seeGraftButton.setTooltip ("Preview one graft using the current output and drawing settings");
    addChildComponent (seeGraftButton);
    saveGrammarButton.onClick = [this] { chooseExpandedGrammarFile(); };
    saveGrammarButton.setTooltip ("Write the expanded axiom as UTF-8 text");
    addChildComponent (saveGrammarButton);
    grammarReport.setFont (juce::Font (juce::FontOptions (11.5f)));
    grammarReport.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (grammarReport);
    addChildComponent (saveObjectButton);
    saveObjectButton.onClick = [this] { chooseObjectFile(); };
    saveObjectButton.setTooltip (cloudSaveHint);
    addChildComponent (openObjectButton);
    openObjectButton.onClick = [this] { openObject(); };
    openObjectButton.setTooltip ("Load this point cloud into the 3D Station");
    addChildComponent (openObjectFileButton);
    openObjectFileButton.onClick = [this]
    {
        if (onObjectFileRequested)
            onObjectFileRequested();
    };
    openObjectFileButton.setTooltip ("Import a .station3d, OBJ or PLY file into the 3D Station");
    brownianModelFileButton.onClick = [this] { chooseBrownianModel(); };
    brownianModelFileButton.setTooltip ("Import ordered XYZ coordinates as an editable Brownian model");
    addChildComponent (brownianModelFileButton);
    drawBrownianPathButton.onClick = [this] { showBrownianPathEditor(); };
    addChildComponent (drawBrownianPathButton);
    resetMandelbulbButton.onClick = [this] { resetMandelbulbSettings(); };
    resetMandelbulbButton.setTooltip ("Restore the Mandelbulb bounds, escape and sampling settings");
    addChildComponent (resetMandelbulbButton);
    planeDown.onClick = [this] { syncBulbPlanes (-1); };
    planeUp.onClick = [this] { syncBulbPlanes (1); };
    planeDown.setTooltip ("Move the start one Z plane lower");
    planeUp.setTooltip ("Move the start one Z plane higher");
    planeRange.setJustificationType (juce::Justification::centred);
    planeRange.setTitle ("Selected Z planes");
    addChildComponent (planeDown);
    addChildComponent (planeUp);
    addChildComponent (planeRange);
    imageContourViewButton.onClick = [this] { showImageContourView(); };
    addChildComponent (imageContourViewButton);
    imageContourMatrixButton.onClick = [this] { showImageContourView (true); };
    addChildComponent (imageContourMatrixButton);
    territoryPickerButton.onClick = [this] { showTerritoryPicker(); };
    addChildComponent (territoryPickerButton);
    copyTerritoryColourButton.onClick = [this] { showTerritoryCopyMenu (false); };
    copyTerritoryColourButton.setTooltip ("Copy the material assignment between luminance territories");
    addChildComponent (copyTerritoryColourButton);
    copyTerritoryContourButton.onClick = [this] { showTerritoryCopyMenu (true); };
    copyTerritoryContourButton.setTooltip ("Copy the contour shape between luminance territories");
    addChildComponent (copyTerritoryContourButton);
    clearTerritoryEditsButton.onClick = [this] { clearTerritoryEdits(); };
    clearTerritoryEditsButton.setTooltip ("Reset territory materials and contour copies");
    addChildComponent (clearTerritoryEditsButton);
    undoTerritoryEditButton.onClick = [this] { undoTerritoryEdit(); };
    addChildComponent (undoTerritoryEditButton);
    elementsButton.onClick = [this] { showElementPicker(); };
    elementsButton.setTooltip ("Choose an element and use its preset in place of custom wavelengths");
    addChildComponent (elementsButton);
    spectrumButton.onClick = [this] { showSpectrumChart(); };
    spectrumButton.setTooltip ("Inspect source wavelengths, frequencies and reported line intensities");
    addChildComponent (spectrumButton);
    mosaicButton.onClick = [this] { showMosaicMenu(); };
    mosaicButton.setTooltip ("Collect Fractal Scape score tiles into a mosaic");
    addChildComponent (mosaicButton);
    generatorSettingsButton.onClick = [this] { showGeneratorSettingsMenu (&generatorSettingsButton); };
    addChildComponent (generatorSettingsButton);
    matrixButton.onClick = [this] { showFractalMatrix(); };
    matrixButton.setTooltip ("Inspect sampled cells and choose which class to transfer");
    addChildComponent (matrixButton);

    addAndMakeVisible (viewport);
    viewport.setViewedComponent (&content, false);
    chaosObjectPlane.setName ("Chaos object view");
    chaosObjectPlane.setTooltip ("Choose a projection. Drag the object to orbit, scroll to zoom, or Shift-drag to pan.");
    chaosObjectPlane.addItemList ({"XY", "XZ", "YZ", "3D"}, 1);
    chaosObjectPlane.setSelectedId (1, juce::dontSendNotification);
    chaosObjectPlane.onChange = [this]
    {
        chaosObjectView.setAxisView (static_cast<Station3DView::AxisView> (chaosObjectPlane.getSelectedId() - 1));
    };
    chaosObjectView.onRotate = [this] (double yaw, double pitch)
    {
        chaosObjectPlane.setSelectedId (4, juce::dontSendNotification);
        chaosObjectView.setAxisView (Station3DView::AxisView::Arbitrary);
        chaosObjectView.setViewAngles (std::remainder (chaosObjectView.getViewYawDegrees() + yaw, 360.0),
                                       chaosObjectView.getViewPitchDegrees() + pitch);
    };
    content.addChildComponent (chaosObjectView);
    content.addChildComponent (chaosObjectPlane);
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
    replayButton.setTooltip ("Preview or regenerate a saved generator passage");
    replayButton.onClick = [this] { showSavedGenerations(); };
    replayButton.setEnabled (false);
    addAndMakeVisible (replayButton);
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
    replayButton.setEnabled (composition != nullptr && ! composition->generatorPassages.empty());
    discardPreview();
}

void GeneratorLabPanel::discardPreview()
{
    const bool pending = previewScheduler.isPending();
    const bool hadPreview = previewActive;
    previewScheduler.cancel();
    previewActive = false;
    showingMosaic = false;
    previewValid = false;
    previewResult = {};
    storedReplayEvents.clear();
    if (pending && status.getText().startsWith ("Preview updating"))
        status.setText ("Preview cancelled.", juce::dontSendNotification);
    if (hadPreview)
        notifyPreviewChanged();
}

void GeneratorLabPanel::refreshReplayTiming()
{
    if (! previewActive || showingMosaic || storedReplayEvents.empty() || ! prepareReplayTiming)
        return;
    auto events = storedReplayEvents;
    const auto error = prepareReplayTiming (events);
    if (error.isNotEmpty())
    {
        discardPreview();
        status.setText ("Replay refused: " + error, juce::dontSendNotification);
        return;
    }
    previewResult.material.events = std::move (events);
    notifyPreviewChanged();
}

void GeneratorLabPanel::notifyPreviewChanged()
{
    const auto& geometry = previewResult.material;
    const bool showObject = previewActive && previewValid && previewResult.provenance.generatorId == "chaos-game"
        && selectedId() == "chaos-game" && ! geometry.objectPoints.empty();
    const bool layoutChanged = chaosObjectView.isVisible() != showObject;
    chaosObjectView.setVisible (showObject);
    chaosObjectPlane.setVisible (showObject);
    if (showObject)
    {
        chaosObjectModel = compositionlab::stationObject (geometry.objectPoints, geometry.objectVoices, geometry.objectMaterials);
        const bool hasMaterials = geometry.objectMaterials.size() == chaosObjectModel.points.size();
        chaosObjectView.setColourMode (hasMaterials ? Station3DView::ColourMode::Material
                                                   : Station3DView::ColourMode::Voice);
        chaosObjectView.setModel (&chaosObjectModel);
    }
    else if (layoutChanged)
    {
        chaosObjectView.setModel (nullptr);
        chaosObjectModel = {};
        chaosObjectView.resetView();
        chaosObjectView.setViewAngles (0, 0);
        chaosObjectView.setAxisView (Station3DView::AxisView::XY);
        chaosObjectPlane.setSelectedId (1, juce::dontSendNotification);
    }
    if (layoutChanged)
        layoutRows();
    if (onPreviewChanged)
        onPreviewChanged();
}

void GeneratorLabPanel::requestPreview()
{
    leaveMosaic();
    clearGrammarReport();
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
                    if (key == "mode" && selectedId() == "fractal-scape")
                        syncFractalControlMode();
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
            if (row.browse != nullptr && std::find (graftKeys.begin(), graftKeys.end(), key) != graftKeys.end())
                row.browse->setEnabled (! row.list->getItems().isEmpty());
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
    if (showingMosaic)
        return &mosaic;
    return previewActive ? &previewResult.material : nullptr;
}

const std::vector<guerrero::MusicalEvent>* GeneratorLabPanel::previewEvents() const
{
    const auto* material = preview();
    return material != nullptr ? &material->events : nullptr;
}

bool GeneratorLabPanel::previewUsesPassColours() const
{
    const auto& recipe = previewResult.provenance;
    if (! previewActive || showingMosaic || recipe.generatorId != "chaos-game")
        return false;
    const auto mode = recipe.params.find ("mode");
    const auto colour = recipe.params.find ("chaosOriginColours");
    return mode != recipe.params.end() && mode->second.text == "midpoint-score"
        && colour != recipe.params.end() && colour->second.boolean;
}

std::string GeneratorLabPanel::selectedId() const
{
    return generatorField.getText().toStdString();
}

void GeneratorLabPanel::rebuildForGenerator()
{
    territoryHistory.clear();
    rows.clear();
    content.removeAllChildren();
    matrixPresetField.setVisible (false);
    clearGrammarReport();
    const bool lSystem = selectedId() == "l-system";
    validateRulesButton.setVisible (lSystem);
    validateAxiomButton.setVisible (lSystem);
    grammarGuideButton.setVisible (lSystem);
    if (! lSystem && grammarGuideWindow != nullptr)
        grammarGuideWindow->setVisible (false);
    growRulesButton.setVisible (lSystem);
    reserveRulesButton.setVisible (lSystem);
    restoreRulesButton.setVisible (lSystem);
    grammarModelsButton.setVisible (lSystem);
    previousGrammarModelButton.setVisible (lSystem);
    nextGrammarModelButton.setVisible (lSystem);
    lSystemWorkButton.setVisible (lSystem);
    lSystemCopyButton.setVisible (lSystem);
    captureGraftButton.setVisible (lSystem);
    seeGraftButton.setVisible (lSystem);
    saveGrammarButton.setVisible (lSystem);
    grammarReport.setVisible (lSystem);
    const bool imageContours = selectedId() == "image-contours";
    const bool brownian = selectedId() == "brownian-3d";
    const bool chaos = selectedId() == "chaos-game";
    brownianModelFileButton.setVisible (brownian);
    drawBrownianPathButton.setVisible (brownian);
    const bool producesObjects = lSystem || imageContours || brownian
        || selectedId() == "fractal-scape" || chaos;
    saveObjectButton.setVisible (producesObjects);
    openObjectButton.setVisible (producesObjects);
    openObjectFileButton.setVisible (chaos);
    resetMandelbulbButton.setVisible (false);
    syncBulbPlanes();
    imageContourViewButton.setVisible (imageContours);
    imageContourMatrixButton.setVisible (imageContours);
    territoryPickerButton.setVisible (imageContours);
    copyTerritoryColourButton.setVisible (imageContours);
    copyTerritoryContourButton.setVisible (imageContours);
    clearTerritoryEditsButton.setVisible (imageContours);
    undoTerritoryEditButton.setVisible (imageContours);
    clearTerritoryEditsButton.setEnabled (false);
    undoTerritoryEditButton.setEnabled (false);
    mosaicButton.setVisible (selectedId() == "fractal-scape");
    matrixButton.setVisible (mosaicButton.isVisible());
    generatorSettingsButton.setVisible (mosaicButton.isVisible() || imageContours || brownian
                                        || chaos || selectedId() == "cantor-set" || selectedId() == "bezier-contour");
    showingMosaic = false;
    elementsButton.setVisible (selectedId() == "spectra-to-pitch");
    spectrumButton.setVisible (elementsButton.isVisible());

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
            row.choice->onChange = [this, key = spec.key]
            {
                if (key == "mode" && selectedId() == "fractal-scape")
                    syncFractalControlMode();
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
            if (spec.key == "brownianAnchors")
                row.list->setAllowDuplicates (true);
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
            if (spec.key == "rules")
            {
                row.browse = std::make_unique<juce::TextButton> ("Build L-system...");
                row.browse->onClick = [this]
                {
                    const juce::Component::SafePointer<GeneratorLabPanel> safe (this);
                    juce::DialogWindow::LaunchOptions options;
                    options.content.setOwned (new LSystemGrammarEditor (collectParams(), reservedRules,
                        grammarModels, grammarModelIndex, [safe] (const auto& grammar, const auto& saved,
                                                                  const auto& bank, auto selected, ExampleDrawing drawing)
                        {
                            if (! safe || safe->selectedId() != "l-system")
                                return;
                            const juce::ScopedValueSetter<bool> guard (safe->suppressPreview, true);
                            safe->grammarModels = bank;
                            safe->grammarModelIndex = selected;
                            safe->updateGrammarModelNavigation();
                            safe->reservedRules = saved;
                            safe->restoreRulesButton.setEnabled (saved.has_value());
                            applyExampleDrawing (*safe, drawing);
                            safe->applyRules (grammar, true);
                        }));
                    options.dialogTitle = "Build L-system";
                    options.componentToCentreAround = this;
                    options.escapeKeyTriggersCloseButton = true;
                    options.useNativeTitleBar = true;
                    options.resizable = false;
                    options.launchAsync();
                };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "matrixRgbPalette")
            {
                row.browse = std::make_unique<juce::TextButton> ("Campos RGB");
                row.browse->setTooltip ("Load 127 sampled Campos colours or choose how to replace existing swatches");
                row.browse->onClick = [this, list = row.list.get(), button = row.browse.get()]
                {
                    const auto previous = list->getItems();
                    if (previous.isEmpty())
                    {
                        setParameterList ("matrixRgbPalette", camposRgbSwatches());
                        return;
                    }
                    juce::PopupMenu menu;
                    menu.addItem (1, "Replace swatches with Campos RGB", previous != camposRgbSwatches());
                    menu.addItem (2, "Clear RGB swatches");
                    const juce::Component::SafePointer<GeneratorLabPanel> safe (this);
                    const juce::Component::SafePointer<compositionlab::ui::LabListField> field (list);
                    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button),
                        [safe, field, previous] (int choice)
                        {
                            if (choice == 0 || ! safe || ! field || field->getItems() != previous)
                                return;
                            safe->setParameterList ("matrixRgbPalette", choice == 1 ? camposRgbSwatches()
                                                                                   : juce::StringArray {});
                        });
                };
                content.addAndMakeVisible (*row.browse);
            }
            const auto graft = std::find (graftKeys.begin(), graftKeys.end(), spec.key);
            if (graft != graftKeys.end())
            {
                const auto slot = (size_t) (graft - graftKeys.begin());
                const auto label = "Graft " + juce::String::charToString ('A' + (int) slot);
                row.list->setTitle (label);
                row.list->setItemFormatter (graftLabel);
                row.list->setValidator ([list = row.list.get()] (const juce::String& text) -> juce::String
                {
                    const auto entries = list->getItems();
                    if (! entries.isEmpty() && (entries[0].startsWith ("score:") || text.startsWith ("score:")))
                        return "Remove the current graft first.";
                    if (text.startsWith ("score:") && ! guerrero::generator::LSystemGenerator::inspectScoreGraft (text.toStdString()).tones)
                        return "Invalid score graft.";
                    return {};
                });
                row.capture = std::make_unique<juce::TextButton> ("From score");
                row.capture->setTitle (label + " from score");
                row.capture->setTooltip ("Replace this slot with the current score selection");
                row.capture->onClick = [this, slot] { captureGraft (slot); };
                content.addAndMakeVisible (*row.capture);
                row.browse = std::make_unique<juce::TextButton> ("See graft");
                row.browse->setTitle ("See " + label);
                row.browse->setEnabled (! row.list->getItems().isEmpty());
                row.browse->onClick = [this, slot] { seeGraft (slot); };
                content.addAndMakeVisible (*row.browse);
                row.list->onItemsChanged = [this, list = row.list.get(), preview = row.browse.get()]
                {
                    preview->setEnabled (! list->getItems().isEmpty());
                    if (autoPreview && ! suppressPreview)
                        requestPreview();
                };
            }
            if (spec.key == "cantorInitiator" || spec.key == "cantorGenerator"
                || spec.key == "cantorDynamicsInitiator" || spec.key == "cantorDynamicsGenerator")
            {
                row.capture = std::make_unique<juce::TextButton> ("From score");
                row.capture->setTitle (juce::String (spec.label) + " from score");
                row.capture->onClick = [this, key = spec.key] { captureCantorCurve (key); };
                content.addAndMakeVisible (*row.capture);
            }
            if (spec.key == "cantorInitiator" || spec.key == "cantorDynamicsInitiator")
            {
                row.browse = std::make_unique<juce::TextButton> ("Work curve...");
                row.browse->onClick = [this, dynamics = spec.key == "cantorDynamicsInitiator"]
                {
                    showCantorCurve (dynamics);
                };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "fractalScoreModel")
            {
                row.browse = std::make_unique<juce::TextButton> ("From score");
                row.browse->onClick = [this]
                {
                    if (const auto error = captureFractalScoreModel(); error.isNotEmpty())
                        status.setText (error, juce::dontSendNotification);
                    else
                        refreshPreviewNow();
                };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "ifsMaps")
            {
                row.list->setInputRestrictions (512, "");
                row.browse = std::make_unique<juce::TextButton> ("Draw map...");
                row.browse->setTooltip ("Draw a 2D score map. Enter 3D maps as nine matrix values followed by X,Y,Z offsets.");
                row.browse->onClick = [this] { showIfsMapEditor(); };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "lsystemMaterialFilter")
            {
                row.browse = std::make_unique<juce::TextButton> ("Material palette...");
                row.browse->onClick = [this] { showLSystemMaterialPicker(); };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "manualSeedPoints")
            {
                row.browse = std::make_unique<juce::TextButton> ("Capture score seeds");
                row.browse->setTooltip ("Use the selected score pitches, including chord tones, as manual seeds");
                row.browse->onClick = [this] { captureScoreSeeds(); };
                content.addAndMakeVisible (*row.browse);
            }
            if (spec.key == "brownianAnchors")
            {
                row.browse = std::make_unique<juce::TextButton> ("From score");
                row.browse->setTooltip ("Use the selected score notes and chord tones as Brownian model points");
                row.browse->onClick = [this] { captureBrownianScoreModel(); };
                content.addAndMakeVisible (*row.browse);
            }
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

            if (spec.key == "matrixVoicePolyphony")
                row.text->setTooltip ("For column readings, enter one limit for all voices or comma-separated limits in destination order. Empty uses one pitch per voice.");
            if (spec.key == "bezierPitches")
            {
                row.text->setTooltip ("Comma-separated quarter-tone pitches. Clear for a single curve.");
                row.browse = std::make_unique<juce::TextButton> ("From score");
                row.browse->setTooltip ("Join the selected pitches in score order, including chord tones");
                row.browse->onClick = [this] { captureBezierPitches(); };
                content.addAndMakeVisible (*row.browse);
                row.capture = std::make_unique<juce::TextButton> ("Copy for paste");
                row.capture->onClick = [this] { copyScorePreviewForPaste ("Bezier"); };
                content.addAndMakeVisible (*row.capture);
            }
            if (spec.key == "ifsScoreModel")
            {
                row.browse = std::make_unique<juce::TextButton> ("From score");
                row.browse->onClick = [this] { captureIfsScoreModel(); };
                content.addAndMakeVisible (*row.browse);
                row.capture = std::make_unique<juce::TextButton> ("Copy for paste");
                row.capture->onClick = [this]
                {
                    if (collectParams().at ("mode").text == "midpoint-score")
                        copyScorePreviewForPaste ("Midpoint", "midpoint-score");
                    else
                        copyScorePreviewForPaste ("IFS", "ifs-score");
                };
                content.addAndMakeVisible (*row.capture);
            }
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
                if (spec.key == "branchContractor" || spec.key == "stepLength")
                    interval = 0.001; // The reference uses three decimal places (e.g. 0.618).
                if (spec.key.compare (0, 10, "graftScale") == 0)
                    interval = 0.01;
                if (spec.key == "lsystemFillGap" || spec.key == "lsystemSystemScale"
                    || spec.key == "lsystemFitXExtent" || spec.key == "lsystemMinY"
                    || spec.key == "lsystemMaxY" || spec.key == "lsystemMinZ" || spec.key == "lsystemMaxZ")
                    interval = 0.001;
                if (spec.key == "cantorTerminalDuration" || spec.key == "cantorAttackDuration"
                    || spec.key == "brownianNoteStep")
                    interval = 0.001;
                if (spec.key == "chaosCloudScale" || spec.key.compare (0, 8, "chaosDiv") == 0)
                    interval = 0.01;
                if (spec.key.compare (0, 7, "bulbMin") == 0 || spec.key.compare (0, 7, "bulbMax") == 0)
                    interval = 0.001;
                if (spec.key == "bulbEscape")
                    interval = 0.1;
                if (spec.key == "fractalContractY" || spec.key == "fractalMicrointervalDepth")
                    interval = 0.01;
                const bool complexCoordinate = selectedId() == "fractal-scape"
                    && (spec.key == "centreX" || spec.key == "centreY" || spec.key == "span"
                        || spec.key == "juliaReal" || spec.key == "juliaImag"
                        || spec.key == "fractalVerticalSpan");
                if (complexCoordinate)
                    interval = 0.001;
                // A source cell can land between the manual step increments.
                decimals = complexCoordinate ? 12
                           : interval >= 1.0 ? 0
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
            const bool planes = spec.key == "bulbSamples" || spec.key == "bulbStartPlane" || spec.key == "bulbPlaneCount";
            row.number->onValueChanged = [this, field, pitch, matrix, baseUnit, planes]
            {
                if (pitch)
                    field->setUnit (baseUnit + " ("
                        + compositionlab::ui::quarterToneNoteName (
                            (int) std::llround (field->getValue()))
                        + ")");
                if (matrix)
                    syncMatrixPreset();
                if (planes)
                    syncBulbPlanes();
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
    if (selectedId() == "fractal-scape")
    {
        fractalControlMode = collectParams().at ("mode").text;
        suspendedFractalViewport.clear();
    }

    previewScheduler.cancel();
    previewActive = false;
    previewValid = false;
    previewResult = {};
    storedReplayEvents.clear();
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
    if (chaosObjectView.isVisible())
    {
        chaosObjectPlane.setBounds (2, y, 92, 24);
        y += 26;
        chaosObjectView.setBounds (2, y, width - 4, 176);
        y += 180;
    }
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
            auto heading = row.bounds.withHeight (18);
            if (row.browse != nullptr)
                row.browse->setBounds (heading.removeFromRight (row.capture != nullptr ? 90 : 132));
            if (row.capture != nullptr)
                row.capture->setBounds (heading.removeFromRight (82).withTrimmedRight (4));
            if (row.label != nullptr)
                row.label->setBounds (heading);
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
            {
                auto actions = textArea.removeFromRight (row.capture != nullptr ? 98 : 70);
                row.browse->setBounds (actions.removeFromTop (22));
                if (row.capture != nullptr)
                    row.capture->setBounds (actions.removeFromBottom (22));
            }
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
    replayButton.setBounds (seedRow.removeFromLeft (150).withTrimmedLeft (4));
    area.removeFromTop (4);
    if (saveObjectButton.isVisible())
    {
        auto objects = area.removeFromTop (26);
        const auto buttonWidth = resetMandelbulbButton.isVisible() || openObjectFileButton.isVisible()
            ? juce::jmin (136, juce::jmax (0, (objects.getWidth() - 8) / 3)) : 136;
        saveObjectButton.setBounds (objects.removeFromLeft (buttonWidth));
        objects.removeFromLeft (4);
        openObjectButton.setBounds (objects.removeFromLeft (juce::jmin (132, buttonWidth)));
        if (resetMandelbulbButton.isVisible())
        {
            resetMandelbulbButton.setBounds (objects.removeFromLeft (buttonWidth + 4).withTrimmedLeft (4));
            area.removeFromTop (4);
            auto planes = area.removeFromTop (26);
            const int width = juce::jmin (92, planes.getWidth() / 3);
            planeDown.setBounds (planes.removeFromLeft (width));
            planeUp.setBounds (planes.removeFromRight (width));
            planeRange.setBounds (planes);
        }
        if (openObjectFileButton.isVisible())
            openObjectFileButton.setBounds (objects.removeFromLeft (buttonWidth + 4).withTrimmedLeft (4));
        if (imageContourViewButton.isVisible())
            imageContourViewButton.setBounds (objects.removeFromLeft (136).withTrimmedLeft (4));
        if (selectedId() == "brownian-3d")
        {
            area.removeFromTop (4);
            auto modelRow = area.removeFromTop (26);
            const auto width = juce::jlimit (0, 120, modelRow.getWidth() / 3);
            generatorSettingsButton.setBounds (modelRow.removeFromLeft (width).withTrimmedRight (4));
            drawBrownianPathButton.setBounds (modelRow.removeFromLeft (width).withTrimmedRight (4));
            brownianModelFileButton.setBounds (modelRow.removeFromLeft (width));
        }
        area.removeFromTop (4);
    }
    if (copyTerritoryColourButton.isVisible())
    {
        auto territories = area.removeFromTop (26);
        const auto width = juce::jmin (136, territories.getWidth() / 4);
        territoryPickerButton.setBounds (territories.removeFromLeft (width).withTrimmedRight (4));
        copyTerritoryColourButton.setBounds (territories.removeFromLeft (width).withTrimmedRight (4));
        copyTerritoryContourButton.setBounds (territories.removeFromLeft (width).withTrimmedRight (4));
        generatorSettingsButton.setBounds (territories.removeFromLeft (width));
        area.removeFromTop (4);
        auto edits = area.removeFromTop (26);
        const auto editWidth = juce::jmin (156, edits.getWidth() / 3);
        clearTerritoryEditsButton.setBounds (edits.removeFromLeft (editWidth).withTrimmedRight (4));
        undoTerritoryEditButton.setBounds (edits.removeFromLeft (editWidth).withTrimmedRight (4));
        imageContourMatrixButton.setBounds (edits.removeFromLeft (editWidth));
        area.removeFromTop (4);
    }
    if (matrixButton.isVisible())
    {
        auto views = area.removeFromTop (26);
        const auto width = juce::jmin (142, (views.getWidth() - 8) / 3);
        matrixButton.setBounds (views.removeFromLeft (width));
        views.removeFromLeft (4);
        mosaicButton.setBounds (views.removeFromLeft (width));
        views.removeFromLeft (4);
        generatorSettingsButton.setBounds (views.removeFromLeft (width));
        area.removeFromTop (4);
    }
    if (elementsButton.isVisible())
    {
        auto spectra = area.removeFromTop (26);
        const auto width = juce::jmin (142, (spectra.getWidth() - 4) / 2);
        elementsButton.setBounds (spectra.removeFromLeft (width));
        spectra.removeFromLeft (4);
        spectrumButton.setBounds (spectra.removeFromLeft (width));
        area.removeFromTop (4);
    }

    if (selectedId() == "chaos-game" || selectedId() == "cantor-set" || selectedId() == "bezier-contour")
        generatorSettingsButton.setBounds (area.removeFromTop (28).removeFromLeft (122).reduced (0, 1));

    if (validateRulesButton.isVisible())
    {
        auto grammarRow = area.removeFromTop (26);
        const auto buttonWidth = juce::jmin (118, (grammarRow.getWidth() - 8) / 3);
        validateRulesButton.setBounds (grammarRow.removeFromLeft (buttonWidth));
        grammarRow.removeFromLeft (4);
        validateAxiomButton.setBounds (grammarRow.removeFromLeft (buttonWidth));
        grammarRow.removeFromLeft (4);
        grammarGuideButton.setBounds (grammarRow.removeFromLeft (buttonWidth));
        auto growthRow = area.removeFromTop (28).reduced (0, 1);
        growRulesButton.setBounds (growthRow.removeFromLeft (54));
        growthRow.removeFromLeft (4);
        reserveRulesButton.setBounds (growthRow.removeFromLeft (96));
        growthRow.removeFromLeft (4);
        restoreRulesButton.setBounds (growthRow.removeFromLeft (128));
        auto modelRow = area.removeFromTop (28).reduced (0, 1);
        const auto sideWidth = juce::jmin (112, modelRow.getWidth() / 3);
        const auto labelWidth = juce::jmax (0, modelRow.getWidth() - 52);
        grammarModelsButton.setBounds (modelRow.removeFromLeft (juce::jmin (100, labelWidth / 3)).reduced (2, 0));
        previousGrammarModelButton.setBounds (modelRow.removeFromLeft (26).reduced (2, 0));
        nextGrammarModelButton.setBounds (modelRow.removeFromLeft (26).reduced (2, 0));
        saveGrammarButton.setBounds (modelRow.removeFromLeft (juce::jmin (154, 2 * labelWidth / 5)).reduced (2, 0));
        lSystemCopyButton.setBounds (modelRow.removeFromLeft (juce::jmin (114, modelRow.getWidth())).reduced (2, 0));
        auto graftRow = area.removeFromTop (28).reduced (0, 1);
        captureGraftButton.setBounds (graftRow.removeFromLeft (sideWidth).reduced (2, 0));
        seeGraftButton.setBounds (graftRow.removeFromLeft (sideWidth).reduced (2, 0));
        lSystemWorkButton.setBounds (graftRow.removeFromLeft (juce::jmin (132, graftRow.getWidth())).reduced (2, 0));
        grammarReport.setBounds (area.removeFromTop (32));
        area.removeFromTop (4);
    }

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

void GeneratorLabPanel::clearGrammarReport()
{
    grammarReport.setText ({}, juce::dontSendNotification);
    validateRulesButton.removeColour (juce::TextButton::textColourOffId);
    validateAxiomButton.removeColour (juce::TextButton::textColourOffId);
}

void GeneratorLabPanel::validateGrammar (bool rules)
{
    using guerrero::generator::LSystemGenerator;
    const auto params = collectParams();
    const auto error = rules ? LSystemGenerator::validateRules (params)
                             : LSystemGenerator::validateAxiom (params);
    const auto colour = juce::Colour (error.empty() ? 0xff95d4ad : 0xffffa4a4);
    auto& button = rules ? validateRulesButton : validateAxiomButton;
    button.setColour (juce::TextButton::textColourOffId, colour);
    grammarReport.setColour (juce::Label::textColourId, colour);
    grammarReport.setText (error.empty() ? (rules ? "Rules are valid." : "Expanded axiom is valid.")
                                         : juce::String (error),
                           juce::dontSendNotification);
}

bool GeneratorLabPanel::growRules()
{
    auto params = collectParams();
    auto grown = params;
    const auto error = guerrero::generator::LSystemGenerator::growRules (grown);
    if (! error.empty())
    {
        grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xffffa4a4));
        grammarReport.setText (juce::String (error), juce::dontSendNotification);
        return false;
    }
    if (params.at ("growthIterations").integer == 0)
    {
        grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
        grammarReport.setText ("Zero passes. Rules unchanged.", juce::dontSendNotification);
        return true;
    }
    if (! reservedRules)
    {
        reservedRules = std::move (params);
        restoreRulesButton.setEnabled (true);
    }
    applyRules (grown);
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
    grammarReport.setText ("Added branches to the rules.", juce::dontSendNotification);
    return true;
}

void GeneratorLabPanel::reserveRules()
{
    reservedRules = collectParams();
    restoreRulesButton.setEnabled (true);
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
    grammarReport.setText ("Saved current productions for recovery.", juce::dontSendNotification);
}

void GeneratorLabPanel::restoreRules()
{
    if (! reservedRules)
        return;
    applyRules (*reservedRules);
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
    grammarReport.setText ("Restored reserved productions.", juce::dontSendNotification);
}

void GeneratorLabPanel::applyRules (const guerrero::generator::GeneratorParams& params,
                                   bool includeAxiom)
{
    const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
    const auto& main = params.at ("rules").text;
    setParameterList ("rules", splitListItems (juce::String (main), ';'), false);
    for (const auto* key : {"localRulesW", "localRulesX", "localRulesY", "localRulesZ"})
        setParameterText (key, juce::String (params.at (key).text), false);
    if (includeAxiom)
    {
        if (params.count ("growthIterations"))
        {
            setParameterNumber ("growthIterations", (double) params.at ("growthIterations").integer, false);
            for (const auto* key : {"growthAvoidFirst", "growthLastBranch", "growthAlternateSides"})
                setParameterBoolean (key, params.at (key).boolean, false);
            for (const auto* key : {"growthAxes", "growthAlternateAxes", "growthReverseAxes"})
                setParameterChoice (key, params.at (key).text, false);
        }
        setParameterText ("axiom", juce::String (params.at ("axiom").text), false);
        setParameterNumber ("iterations", (double) params.at ("iterations").integer, false);
        if (params.count ("lsystemSymbolDurations"))
        {
            for (const auto* key : {"lsystemSymbolDurations", "lsystemSectionSplits", "lsystemSectionMaterials",
                                    "lsystemSectionVoices", "lsystemSymbolInstruments"})
            {
                const auto it = params.find (key);
                setParameterList (key, it == params.end() ? juce::StringArray{}
                    : splitListItems (juce::String (it->second.text), ';'), false);
            }
            setParameterBoolean ("lsystemAbsoluteDurations", params.at ("lsystemAbsoluteDurations").boolean, false);
        }
    }
    refreshPreviewNow();
}

namespace
{
void isolateGraft (guerrero::generator::GeneratorParams& params, size_t slot)
{
    using guerrero::generator::GeneratorParam;
    params["axiom"] = GeneratorParam::makeText (std::string (1, (char) ('A' + slot)));
    params["iterations"] = GeneratorParam::makeInteger (1);
    for (const auto* key : {"rules", "localRulesW", "localRulesX", "localRulesY", "localRulesZ",
                            "lsystemMaterialFilter"})
        params[key] = GeneratorParam::makeText ("");
    params["seedFromDocument"] = GeneratorParam::makeBoolean (false);
    params["manualSeedPoints"] = GeneratorParam::makeText ("");
    params["lsystemBranch"] = GeneratorParam::makeInteger (-1);
    params["lsystemTwoVoices"] = GeneratorParam::makeBoolean (false);
    params["lsystemApplyLimits"] = GeneratorParam::makeBoolean (false);
    params["lsystemHorizontalOnly"] = GeneratorParam::makeBoolean (false);
}
}

void GeneratorLabPanel::showGraftSlots (bool capture)
{
    auto selection = capture ? readScoreGraftSelection() : GraftSelection {};
    if (capture && selection.text.empty())
        return;
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const auto* sourceScore = composition;
    const auto params = collectParams();
    juce::PopupMenu menu;
    if (capture)
        menu.addSectionHeader (selection.summary);
    for (size_t slot = 0; slot < graftKeys.size(); ++slot)
    {
        const auto body = juce::String (params.at (graftKeys[slot]).text).trim();
        const bool occupied = body.isNotEmpty();
        juce::String label = capture && occupied ? "Replace graft " : "Graft ";
        label << juce::String::charToString ('A' + (int) slot);
        if (body.startsWith ("score:"))
            label << "    " << graftLabel (body);
        menu.addItem ((int) slot + 1, label, capture || occupied);
    }
    static constexpr int fullGrammar = (int) graftKeys.size() + 1;
    if (! capture)
    {
        menu.addSeparator();
        menu.addItem (fullGrammar, "Full grammar");
    }
    auto& button = capture ? captureGraftButton : seeGraftButton;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button),
        [safe, capture, sourceScore, selection = std::move (selection)] (int item)
        {
            if (safe == nullptr || item <= 0 || safe->composition != sourceScore)
                return;
            if (safe->selectedId() != "l-system")
                return;
            if (item == fullGrammar)
                safe->refreshPreviewNow();
            else if (capture)
                safe->storeCapturedGraft ((size_t) item - 1, selection);
            else
                safe->seeGraft ((size_t) item - 1);
        });
}

bool GeneratorLabPanel::captureGraft (size_t slot)
{
    if (selectedId() != "l-system" || slot >= graftKeys.size())
        return false;
    return storeCapturedGraft (slot, readScoreGraftSelection());
}

GeneratorLabPanel::GraftSelection GeneratorLabPanel::readScoreGraftSelection()
{
    std::string text;
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    const auto error = guerrero::generator::LSystemGenerator::captureScoreGraft (selected, text);
    grammarReport.setColour (juce::Label::textColourId,
                             juce::Colour (error.empty() ? 0xff95d4ad : 0xffffa4a4));
    if (! error.empty())
    {
        grammarReport.setText (juce::String (error), juce::dontSendNotification);
        return {};
    }
    std::set<guerrero::VoiceId> voices;
    int tones = 0, rests = 0;
    for (const auto& event : selected)
    {
        if (event.isRest())
            ++rests;
        else
        {
            voices.insert (event.voiceId);
            tones += 1 + (int) event.chord.size();
        }
    }
    juce::String counts;
    counts << tones << (tones == 1 ? " tone" : " tones")
           << " · " << (int) voices.size() << (voices.size() == 1 ? " voice" : " voices");
    if (rests > 0)
        counts << " · " << rests << (rests == 1 ? " rest" : " rests");
    return {std::move (text), counts};
}

bool GeneratorLabPanel::storeCapturedGraft (size_t slot, const GraftSelection& selection)
{
    if (selectedId() != "l-system" || slot >= graftKeys.size() || selection.text.empty())
        return false;
    if (! setParameterList (graftKeys[slot], {juce::String (selection.text)}, false))
        return false;
    refreshPreviewNow();
    grammarReport.setText ("Graft " + juce::String::charToString ((int) slot + 'A') + " · " + selection.summary,
                           juce::dontSendNotification);
    return true;
}

void GeneratorLabPanel::captureScoreSeeds()
{
    if (selectedId() != "l-system")
        return;
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    std::string text;
    const auto error = guerrero::generator::LSystemGenerator::captureManualSeeds (selected, text);
    grammarReport.setColour (juce::Label::textColourId,
                             juce::Colour (error.empty() ? 0xff95d4ad : 0xffffa4a4));
    if (! error.empty())
    {
        grammarReport.setText (juce::String (error), juce::dontSendNotification);
        return;
    }
    const auto seeds = splitListItems (juce::String (text), ';');
    if (setParameterList ("manualSeedPoints", seeds, false)
        && setParameterBoolean ("seedFromDocument", false, false))
    {
        refreshPreviewNow();
        grammarReport.setText ("Captured " + juce::String (seeds.size()) + " score seed points.",
                               juce::dontSendNotification);
    }
}

void GeneratorLabPanel::captureBrownianScoreModel()
{
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    std::string model, materials;
    const auto error = guerrero::generator::captureBrownianScorePaths (selected, model, &materials);
    if (! error.empty())
    {
        status.setText (juce::String (error), juce::dontSendNotification);
        return;
    }

    if (setParameterList ("brownianAnchors", splitListItems (juce::String (model), ';'), false)
        && setParameterList ("brownianVoiceMaterials", splitListItems (juce::String (materials), ';'), false))
        refreshPreviewNow();
}

juce::String GeneratorLabPanel::captureFractalScoreModel()
{
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    std::string text;
    const auto error = guerrero::generator::FractalScapeGenerator::captureScoreModel (selected, text);
    if (! error.empty())
        return juce::String (error);
    setParameterList ("fractalScoreModel", splitListItems (juce::String (text), ';'), false);
    const auto previous = collectParams();
    if (previous.at ("mode").text != "score-model")
    {
        // Switch first so a linked Mandelbrot/Julia pair retains its own viewport.
        setParameterChoice ("mode", "score-model", false);
        const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
        const FractalViewport model {"score-model", -0.5, 0.0, 3.0,
                                     previous.at ("juliaReal").number, previous.at ("juliaImag").number,
                                     0.0, -1, -1, "all", {}, {}, 0.0, 1.0, 0.0, 1.0, {}};
        applyFractalViewport (model.parameters());
    }
    return {};
}

void GeneratorLabPanel::captureBezierPitches()
{
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    std::vector<int> pitches;
    for (const auto& event : selected)
    {
        if (! event.pitch)
            continue;
        pitches.push_back (event.pitch->value);
        for (const auto& tone : event.chord)
            pitches.push_back (tone.value);
        if (pitches.size() > 256)
            break;
    }
    if (pitches.size() < 2 || pitches.size() > 256)
    {
        status.setText ("Select 2 to 256 pitches, including chord tones.", juce::dontSendNotification);
        return;
    }
    const auto [low, high] = std::minmax_element (pitches.begin(), pitches.end());
    if (*low < 0 || *high > 127)
    {
        status.setText ("Bezier sequence pitches must be in 0..127.", juce::dontSendNotification);
        return;
    }
    juce::StringArray values;
    for (const auto pitch : pitches)
        values.add (juce::String (pitch));
    const auto params = collectParams();
    setParameterNumber ("lowPitch", std::min (*low, (int) params.at ("lowPitch").integer), false);
    setParameterNumber ("highPitch", std::max (*high, (int) params.at ("highPitch").integer), false);
    setParameterNumber ("steps", std::max (2 * values.size() - 1, (int) params.at ("steps").integer), false);
    setParameterText ("bezierPitches", values.joinIntoString (", "), false);
    refreshPreviewNow();
}

void GeneratorLabPanel::captureIfsScoreModel()
{
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    std::string model;
    const auto error = guerrero::generator::ChaosGameGenerator::captureIfsScore (selected, model);
    if (! error.empty())
    {
        status.setText (juce::String (error), juce::dontSendNotification);
        return;
    }

    const bool midpoints = collectParams().at ("mode").text == "midpoint-score";
    setParameterText ("ifsScoreModel", juce::String (model), false);
    if (! midpoints)
        setParameterChoice ("mode", "ifs-score", false);
    refreshPreviewNow();
}

void GeneratorLabPanel::showIfsMapEditor()
{
    using guerrero::generator::ChaosGameGenerator;
    using guerrero::generator::GeneratorParam;
    const auto params = collectParams();
    const auto model = params.at ("ifsScoreModel").text;
    std::vector<guerrero::MusicalEvent> notes;
    const auto error = ChaosGameGenerator::readIfsScore (model, notes);
    if (! error.empty())
    {
        status.setText (juce::String (error), juce::dontSendNotification);
        return;
    }

    const auto currentRows = splitListItems (juce::String (params.at ("ifsMaps").text), ';');
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    auto editor = std::make_unique<IfsMapEditor> (std::move (notes), params.at ("durationBeats").number, currentRows.size(),
        [safe, model, currentRows] (const juce::String& affine, int replace) -> juce::String
        {
            if (safe == nullptr || safe->selectedId() != "chaos-game")
                return "Open Chaos Game to apply the map.";
            auto candidate = safe->collectParams();
            auto maps = splitListItems (juce::String (candidate.at ("ifsMaps").text), ';');
            if (candidate.at ("ifsScoreModel").text != model || maps != currentRows)
                return "The model or map list changed. Reopen Draw map.";

            auto row = affine;
            if (juce::isPositiveAndBelow (replace, maps.size()))
            {
                const auto fields = splitListItems (maps[replace], ',');
                if (fields.size() == 12 || fields.size() == 13)
                    return "Draw map edits only 2D maps. Append a map or choose a 2D row.";
                if (fields.size() == 7)
                    row << "," << fields[6];
                maps.set (replace, row);
            }
            else
                maps.add (row);
            auto unique = maps;
            unique.removeDuplicates (false);
            if (unique.size() != maps.size())
                return "That affine map is already in the list.";

            candidate["mode"] = GeneratorParam::makeText ("ifs-score");
            candidate["ifsMaps"] = GeneratorParam::makeText (joinListItems (maps, ';').toStdString());
            const auto checked = safe->registry.run ("chaos-game", candidate, 0);
            if (! checked.success)
                return juce::String (checked.error);
            safe->setParameterList ("ifsMaps", maps, false);
            safe->setParameterChoice ("mode", "ifs-score", false);
            safe->refreshPreviewNow();
            return {};
        });
    editor->setSize (560, 380);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (editor.release());
    options.dialogTitle = "Draw IFS map";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void GeneratorLabPanel::captureCantorCurve (const std::string& key)
{
    using Cantor = guerrero::generator::CantorSetGenerator;
    const auto selected = getSelectedScoreEvents ? getSelectedScoreEvents()
                                                : std::vector<guerrero::MusicalEvent> {};
    const auto dynamics = key == "cantorDynamicsInitiator" || key == "cantorDynamicsGenerator";
    const auto generator = key == "cantorGenerator" || key == "cantorDynamicsGenerator";
    std::string text;
    const auto error = Cantor::captureCurve (selected, dynamics ? Cantor::Layer::Dynamics : Cantor::Layer::Pitch,
                                            generator ? Cantor::Input::Generator : Cantor::Input::Initiator, text);
    if (! error.empty())
    {
        status.setText (juce::String (error), juce::dontSendNotification);
        return;
    }

    const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
    setParameterList (key, splitListItems (juce::String (text), ';'), false);
    setParameterChoice ("cantorMode", "curves", false);
    if (generator)
        setParameterChoice (dynamics ? "cantorDynamicsGeneratorSource" : "cantorGeneratorSource", "separate", false);
    if (dynamics)
        setParameterBoolean ("cantorDynamicsLayer", true, false);
    refreshPreviewNow();
}

void GeneratorLabPanel::showCantorCurve (bool dynamics)
{
    using Cantor = guerrero::generator::CantorSetGenerator;
    const auto key = dynamics ? "cantorDynamicsIterations" : "iterations";
    for (const auto& row : rows)
        if (row.key == key && row.number != nullptr && ! row.number->commit())
        {
            status.setText (row.number->getValidationError(), juce::dontSendNotification);
            return;
        }
    auto params = collectParams();
    const auto depth = static_cast<int> (params.at (key).integer);
    const auto layer = dynamics ? Cantor::Layer::Dynamics : Cantor::Layer::Pitch;
    const juce::Component::SafePointer<GeneratorLabPanel> safe (this);
    auto apply = [safe, key, dynamics] (int iteration) -> juce::String
    {
        if (safe == nullptr || safe->selectedId() != "cantor-set")
            return "Reopen the Cantor work curve to apply an iteration.";
        auto candidate = safe->collectParams();
        using P = guerrero::generator::GeneratorParam;
        candidate["cantorMode"] = P::makeText ("curves");
        candidate[key] = P::makeInteger (iteration);
        if (dynamics)
            candidate["cantorDynamicsLayer"] = P::makeBoolean (true);
        const auto generated = safe->registry.run ("cantor-set", candidate, (std::uint64_t) safe->seedField.getValue());
        if (! generated.success)
            return juce::String (generated.error);
        const juce::ScopedValueSetter<bool> guard (safe->suppressPreview, true);
        safe->setParameterChoice ("cantorMode", "curves", false);
        safe->setParameterNumber (key, iteration, false);
        if (dynamics)
            safe->setParameterBoolean ("cantorDynamicsLayer", true, false);
        safe->refreshPreviewNow();
        return {};
    };
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new CantorCurveView (std::move (params), layer, depth, std::move (apply)));
    options.dialogTitle = dynamics ? "Cantor dynamics curve" : "Cantor pitch curve";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void GeneratorLabPanel::showBrownianPathEditor()
{
    const auto voice = static_cast<guerrero::VoiceId> (collectParams().at ("voice").integer);
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    auto editor = std::make_unique<compositionlab::PointPathEditor> (
        "Brownian model plot", "Voice " + juce::String (voice) + " · Click to add points in order",
        std::nullopt, [safe, voice] (const compositionlab::PointPathEditor::Points& points, bool append) -> juce::String
        {
            if (safe == nullptr || safe->selectedId() != "brownian-3d")
                return "Select 3D Brownian before applying the path.";
            std::string model;
            const auto error = guerrero::generator::captureBrownianPointCloud (points, model);
            if (! error.empty())
                return juce::String (error);
            auto lines = append ? splitListItems (juce::String (safe->collectParams().at ("brownianAnchors").text), ';')
                                : juce::StringArray {};
            for (const auto& point : splitListItems (juce::String (model), ';'))
                lines.add (juce::String (voice) + "," + point);
            if ((size_t) lines.size() > guerrero::geometry::kMaxPointCloudVertices
                || joinListItems (lines, ';').getNumBytesAsUTF8() > guerrero::generator::kMaxBrownianModelBytes)
                return "The model exceeds its point or text limit.";
            if (! safe->setParameterList ("brownianAnchors", lines, false))
                return "The model points are unavailable.";
            safe->refreshPreviewNow();
            return {};
        });
    editor->setSize (480, 360);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (editor.release());
    options.dialogTitle = "Draw Brownian path";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void GeneratorLabPanel::chooseBrownianModel()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Import Brownian model points", juce::File(), "*.obj;*.ply;*.xyz;*.txt");
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& chooser)
        {
            if (safe != nullptr && chooser.getResult() != juce::File())
                safe->loadBrownianModel (chooser.getResult());
        });
}

bool GeneratorLabPanel::loadBrownianModel (const juce::File& file)
{
    if (selectedId() != "brownian-3d")
        return false;
    const auto fail = [this] (const juce::String& error)
    {
        status.setText ("Model import failed: " + error, juce::dontSendNotification);
        return false;
    };
    if (! file.hasFileExtension ("obj;ply;xyz;txt"))
        return fail ("Choose OBJ, ASCII PLY or OpenMusic XYZ points.");
    juce::FileInputStream input (file);
    if (! input.openedOk())
        return fail ("Could not open " + file.getFileName());
    juce::MemoryBlock bytes;
    constexpr auto maxFileBytes = guerrero::geometry::kMaxOpenMusicPointBytes;
    input.readIntoMemoryBlock (bytes, maxFileBytes + 1);
    if (bytes.getSize() == 0 || bytes.getSize() > maxFileBytes)
        return fail ("The file is empty or exceeds 4 MiB.");

    const std::string text (static_cast<const char*> (bytes.getData()), bytes.getSize());
    std::vector<guerrero::geometry::Point3> points;
    std::string error;
    const bool parsed = file.hasFileExtension ("obj") ? guerrero::geometry::parseObjPoints (text, points, error)
                      : file.hasFileExtension ("ply") ? guerrero::geometry::parsePlyPoints (text, points, error)
                                                       : guerrero::geometry::parseOpenMusicPoints (text, points, error);
    if (! parsed)
        return fail (juce::String (error));
    std::string model;
    error = guerrero::generator::captureBrownianPointCloud (points, model);
    if (! error.empty())
        return fail (juce::String (error));
    if (! setParameterList ("brownianAnchors", splitListItems (juce::String (model), ';'), false))
        return false;
    refreshPreviewNow();
    return true;
}

bool GeneratorLabPanel::seeGraft (size_t slot)
{
    if (selectedId() != "l-system" || slot >= graftKeys.size()
        || juce::String (collectParams().at (graftKeys[slot]).text).trim().isEmpty())
        return false;
    refreshPreviewNow (nullptr, slot);
    return previewValid;
}

void GeneratorLabPanel::showGrammarModels()
{
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    juce::PopupMenu menu;
    menu.addItem ("Campos Example 1", [safe] { if (safe != nullptr) safe->loadGrammarPreset (1); });
    menu.addItem ("Campos Example 1 (3 iterations)", [safe] { if (safe != nullptr) safe->loadGrammarPreset (3); });
    menu.addItem ("Campos five-object tree", [safe] { if (safe != nullptr) safe->loadGrammarPreset (3, true); });
    menu.addItem ("Reset grammar to Lab defaults", [safe] { if (safe != nullptr) safe->loadGrammarPreset (0); });
    menu.addSeparator();
    menu.addItem ("Add current model", [safe] { if (safe != nullptr) safe->addGrammarModel(); });
    juce::PopupMenu load;
    juce::PopupMenu remove;
    for (size_t i = 0; i < grammarModels.size(); ++i)
    {
        const auto choice = "Model " + juce::String ((int) i + 1);
        load.addItem (choice, [safe, i] { if (safe != nullptr) safe->loadGrammarModel (i); });
        remove.addItem (choice, [safe, i] { if (safe != nullptr) safe->removeGrammarModel (i); });
    }
    menu.addSubMenu ("Load model", load, ! grammarModels.empty());
    menu.addSubMenu ("Remove model", remove, ! grammarModels.empty());
    menu.addSeparator();
    menu.addItem (juce::String (L"Save L-system settings\u2026"), [safe]
    {
        if (safe != nullptr && safe->selectedId() == "l-system")
            safe->chooseGeneratorSettingsFile (true);
    });
    menu.addItem (juce::String (L"Load L-system settings\u2026"), [safe]
    {
        if (safe != nullptr && safe->selectedId() == "l-system")
            safe->chooseGeneratorSettingsFile (false);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&grammarModelsButton));
}

bool GeneratorLabPanel::loadGrammarPreset (int passes, bool radial)
{
    const auto* generator = registry.find ("l-system");
    if (selectedId() != "l-system" || generator == nullptr)
        return false;

    const auto grammar = grammarPreset (passes, radial);
    const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
    if (passes > 0)
        applyExampleDrawing (*this, radial ? ExampleDrawing::tree : ExampleDrawing::tutorial);
    applyRules (grammar, true);
    return true;
}

bool GeneratorLabPanel::addGrammarModel()
{
    if (selectedId() != "l-system")
        return false;
    auto params = collectParams();
    const auto error = guerrero::generator::LSystemGenerator::validateAxiom (params);
    grammarReport.setColour (juce::Label::textColourId,
                             juce::Colour (error.empty() ? 0xff95d4ad : 0xffffa4a4));
    if (! error.empty())
    {
        grammarReport.setText (juce::String (error), juce::dontSendNotification);
        return false;
    }
    guerrero::generator::GeneratorParams model;
    for (const auto* key : {"axiom", "iterations", "rules", "localRulesW",
                            "localRulesX", "localRulesY", "localRulesZ", "lsystemSymbolDurations",
                            "lsystemSectionSplits", "lsystemSectionMaterials", "lsystemSectionVoices",
                            "lsystemSymbolInstruments", "lsystemAbsoluteDurations"})
        model.emplace (key, std::move (params.at (key)));
    grammarModels.push_back (std::move (model));
    grammarModelIndex = grammarModels.size() - 1;
    updateGrammarModelNavigation();
    grammarReport.setText ("Added model " + juce::String ((int) grammarModels.size()) + ".",
                           juce::dontSendNotification);
    return true;
}

bool GeneratorLabPanel::loadGrammarModel (size_t index)
{
    if (selectedId() != "l-system" || index >= grammarModels.size())
        return false;
    applyRules (grammarModels[index], true);
    grammarModelIndex = index;
    updateGrammarModelNavigation();
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
    grammarReport.setText ("Loaded model " + juce::String ((int) index + 1) + ".",
                           juce::dontSendNotification);
    return true;
}

bool GeneratorLabPanel::removeGrammarModel (size_t index)
{
    if (selectedId() != "l-system" || index >= grammarModels.size())
        return false;
    grammarModels.erase (grammarModels.begin() + (std::ptrdiff_t) index);
    if (grammarModelIndex == index)
        grammarModelIndex.reset();
    else if (grammarModelIndex && index < *grammarModelIndex)
        --*grammarModelIndex;
    updateGrammarModelNavigation();
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xff95d4ad));
    grammarReport.setText ("Removed model " + juce::String ((int) index + 1) + ".",
                           juce::dontSendNotification);
    return true;
}

void GeneratorLabPanel::updateGrammarModelNavigation()
{
    const auto count = grammarModels.size();
    previousGrammarModelButton.setEnabled (grammarModelIndex.value_or (count) > 0);
    nextGrammarModelButton.setEnabled ((grammarModelIndex ? *grammarModelIndex + 1 : 0) < count);
}

bool GeneratorLabPanel::collectExpandedGrammar (std::string& text)
{
    const auto error = guerrero::generator::LSystemGenerator::expandedText (collectParams(), text);
    if (error.empty())
        return true;
    grammarReport.setColour (juce::Label::textColourId, juce::Colour (0xffffa4a4));
    grammarReport.setText (juce::String (error), juce::dontSendNotification);
    return false;
}

void GeneratorLabPanel::showLSystemWork()
{
    std::string text;
    if (! collectExpandedGrammar (text))
        return;
    if (! seedField.commit())
    {
        status.setText ("Work L-system: " + seedField.getValidationError(), juce::dontSendNotification);
        return;
    }
    auto params = collectParams();
    auto& branch = params.at ("lsystemBranch");
    const auto initialBranch = params.at ("lsystemBranchEnabled").boolean ? branch.integer : -1;
    branch = guerrero::generator::GeneratorParam::makeInteger (-1);
    if (params.at ("seedFromDocument").boolean && composition != nullptr)
    {
        std::string error;
        guerrero::generator::LSystemGenerator::captureScoreSeeds (params, *composition, error);
    }
    const auto depth = static_cast<int> (params.at ("iterations").integer);
    const auto seed = static_cast<std::uint64_t> (std::llround (seedField.getValue()));
    std::array<bool, 4> occupiedGrafts {};
    for (size_t slot = 0; slot < graftKeys.size(); ++slot)
        occupiedGrafts[slot] = juce::String (params.at (graftKeys[slot]).text).trim().isNotEmpty();
    auto splitRows = splitListItems (juce::String (params.at ("lsystemSectionSplits").text), ';');
    auto readStage = [params = std::move (params), seed] (int generation, int graftSlot, const juce::StringArray& splits)
    {
        using namespace guerrero::generator;
        auto stepParams = params;
        stepParams["lsystemSectionSplits"] = GeneratorParam::makeText (
            graftSlot >= 0 ? std::string() : splits.joinIntoString (";").toStdString());
        if (graftSlot >= 0)
            isolateGraft (stepParams, (size_t) graftSlot);
        else
            stepParams["iterations"] = GeneratorParam::makeInteger (generation);
        LSystemWorkView::Stage stage;
        if (graftSlot >= 0)
        {
            const auto body = juce::String (stepParams.at (graftKeys[(size_t) graftSlot]).text).trim();
            if (body.startsWith ("score:"))
                stage.graftSummary = graftLabel (body);
        }
        stage.error = LSystemGenerator::expandedText (stepParams, stage.text);
        if (stage.error.empty())
        {
            stage.planError = juce::String (LSystemGenerator::sectionPlan (stepParams, stage.plan));
            stage.error = LSystemGenerator().draw (stepParams, seed, stage.drawing);
            std::vector<guerrero::MaterialId> materials;
            const auto error = LSystemGenerator::materialSequence (stepParams, materials);
            if (! error.empty())
                stage.materialText = juce::String (error);
            else if (materials.empty())
                stage.materialText = "No mapped letters in this generation.";
            else
            {
                juce::StringArray ids;
                for (const auto material : materials)
                    ids.add (juce::String (material));
                stage.materialText = ids.joinIntoString (", ");
            }
            std::string instruments;
            const auto instrumentError = LSystemGenerator::instrumentSequence (stepParams, instruments);
            if (! instrumentError.empty())
                stage.instrumentText = juce::String (instrumentError);
            else if (instruments.empty())
                stage.instrumentText = "No mapped letters in this generation.";
            else
                stage.instrumentText = juce::String (instruments);
        }
        else
            stage.planError = juce::String (stage.error);
        return stage;
    };
    auto initial = readStage (depth, -1, splitRows);
    auto work = std::make_unique<LSystemWorkView> (std::move (initial), depth, initialBranch, occupiedGrafts, std::move (readStage),
                                                   composition, makeSectionSender ? makeSectionSender() : SectionSender {},
                                                   std::move (splitRows), *this);
    work->setSize (560, 426);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (work.release());
    options.dialogTitle = "L-system work view";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

void GeneratorLabPanel::showLSystemGrammarGuide()
{
    if (selectedId() != "l-system")
        return;
    if (grammarGuideWindow == nullptr)
        grammarGuideWindow = std::make_unique<LSystemGrammarGuide> (*this);
    grammarGuideWindow->setVisible (true);
    grammarGuideWindow->toFront (true);
}

void GeneratorLabPanel::showLSystemMaterialPicker()
{
    const auto selected = splitListItems (juce::String (collectParams().at ("lsystemMaterialFilter").text), ',');
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    auto picker = std::make_unique<LSystemMaterialPicker> (selected, [safe] (const auto& active)
    {
        if (safe != nullptr && safe->selectedId() == "l-system")
            safe->setParameterList ("lsystemMaterialFilter", active);
    });
    picker->setSize (592, 448);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (picker.release());
    options.dialogTitle = "L-system material filter";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

void GeneratorLabPanel::chooseExpandedGrammarFile()
{
    std::string text;
    if (! collectExpandedGrammar (text))
        return;
    chooseGrammarText (fileChooser, status, juce::String::fromUTF8 (text.c_str()));
}

bool GeneratorLabPanel::writeExpandedGrammar (const juce::File& file, const std::string& text)
{
    return saveGrammarText (file, juce::String::fromUTF8 (text.c_str()), status);
}

bool GeneratorLabPanel::saveDraftForTest (juce::Component& editor, const juce::File& file)
{
    auto* draft = dynamic_cast<LSystemGrammarEditor*> (&editor);
    return draft && draft->saveDraft (file);
}

bool GeneratorLabPanel::writeExpandedGrammarForTest (const juce::File& file)
{
    std::string text;
    return collectExpandedGrammar (text) && writeExpandedGrammar (file, text);
}

void GeneratorLabPanel::refreshPreviewNow (guerrero::generator::FractalWorkMatrix* matrix,
                                           std::optional<size_t> graftSlot)
{
    previewScheduler.cancel();
    leaveMosaic();
    const auto id = selectedId();
    if (id.empty())
        return;

    const auto failPreview = [this, graftSlot] (const juce::String& error, bool emptyTransfer)
    {
        // Keep ordinary edits visible, but never show a previous slot as the requested one.
        if (emptyTransfer || graftSlot || previewGraftSlot)
            clearPreview();
        else
            previewValid = false;
        auto message = juce::String ("Preview failed: ");
        if (graftSlot)
            message << "Graft " << juce::String::charToString ('A' + (int) *graftSlot) << " - ";
        status.setText (message + error, juce::dontSendNotification);
    };
    if (! seedField.commit())
    {
        failPreview (seedField.getValidationError(), false);
        return;
    }

    std::int64_t seed = static_cast<std::int64_t> (
        std::llround (seedField.getValue()));
    if (seed < 0)
        seed = 0;
    auto params = collectParams();
    if (id == "image-contours")
        syncTerritoryEditButtons (territoryEdits (params));
    if (graftSlot)
        isolateGraft (params, *graftSlot);
    guerrero::generator::GeneratorResult result;
    const auto seedFromScore = params.find ("seedFromDocument");
    const auto lsystemOutput = params.find ("lsystemOutput");
    if (id == "l-system" && seedFromScore != params.end() && seedFromScore->second.boolean
        && (lsystemOutput == params.end() || lsystemOutput->second.text == "score")
        && composition != nullptr)
        guerrero::generator::LSystemGenerator::captureScoreSeeds (params, *composition, result.error);
    if (result.error.empty())
        result = registry.run (id, params, static_cast<std::uint64_t> (seed));
    const bool emptyFractalTransfer = ! result.success && ! result.fractalMatrix.cells.empty();
    if (matrix != nullptr)
        *matrix = std::move (result.fractalMatrix);

    if (! result.success)
    {
        failPreview (juce::String (result.error), emptyFractalTransfer);
        return;
    }

    previewResult = std::move (result);
    storedReplayEvents.clear();
    previewActive = true;
    previewValid = true;
    previewGraftSlot = graftSlot;
    previewMaterialOverride.reset();
    const auto points = previewResult.material.objectPoints.size();
    auto message = points != 0
        ? "3D object: " + juce::String ((int) points) + " points. Open in 3D Station or save as .station3d, OBJ or PLY."
        : "Preview: " + juce::String ((int) previewResult.material.events.size())
            + " events, hash " + juce::String (static_cast<juce::int64> (previewResult.provenance.outputHash));
    if (previewGraftSlot)
        message = "Graft " + juce::String::charToString ('A' + (int) *previewGraftSlot) + " · " + message;
    if (id == "l-system")
    {
        const auto branch = params.at ("lsystemBranch").integer;
        if (params.at ("lsystemBranchEnabled").boolean && branch >= 0)
            message << " · Showing branch " << (juce::int64) branch;
        message << " · Branches 0–" << (juce::int64) previewResult.lsystemLastBranch;
    }
    status.setText (message, juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::showElementPicker()
{
    auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const auto params = collectParams();
    openPeriodicTable (*this, [safe] (int atomicNumber)
    {
        if (safe != nullptr)
            safe->pickElement (atomicNumber);
    }, false, params.at ("expandedSpectrum").boolean, params.at ("wideSpectrum").boolean,
       params.at ("completeSpectrum").boolean);
}

void GeneratorLabPanel::showSpectrumChart()
{
    std::string error;
    auto params = collectParams();
    auto lines = guerrero::generator::SpectraToPitchGenerator::resolveLines (params, error);
    if (lines.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                "Spectrum", juce::String (error));
        return;
    }

    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const bool eliminateRepeated = params.at ("eliminateRepeated").boolean;
    const bool expanded = params.at ("expandedSpectrum").boolean;
    const bool complete = params.at ("completeSpectrum").boolean;
    const bool wide = complete || params.at ("wideSpectrum").boolean;
    const auto elementName = params.at ("element").text;
    const SpectrumChart::PitchMapping mapping {static_cast<int> (params.at ("lowPitch").integer),
                                              static_cast<int> (params.at ("highPitch").integer),
                                              params.at ("spectrumContractor").number,
                                              static_cast<int> (params.at ("spectrumTranspose").integer)};
    auto play = [safe, params] (const auto& element, const auto& selected, const auto& pitchMapping,
                                guerrero::OfflineRenderTimbre timbre, bool unique, bool repeat)
    {
        if (safe == nullptr || ! safe->onAuditionRequested)
            return juce::String ("Playback is unavailable.");
        using guerrero::generator::GeneratorParam;
        auto auditionParams = params;
        auditionParams["element"] = GeneratorParam::makeText (element);
        auditionParams["startBeat"] = GeneratorParam::makeNumber (0);
        auditionParams["durationBeats"] = GeneratorParam::makeNumber (4);
        auditionParams["voice"] = GeneratorParam::makeInteger (1);
        auditionParams["eliminateRepeated"] = GeneratorParam::makeBoolean (unique);
        auto result = generateVisibleSpectrum (std::move (auditionParams), selected, pitchMapping);
        if (! result.success)
            return juce::String (result.error);
        guerrero::Composition audition;
        audition.name = "Elements spectrum";
        audition.events = std::move (result.material.events);
        return safe->onAuditionRequested (audition, timbre, repeat);
    };
    auto stop = [safe]
    {
        if (safe != nullptr && safe->onAuditionStopped)
            safe->onAuditionStopped();
    };
    SpectrumChart::SendReading send;
    SpectrumChart::MapSelection map;
    if (composition != nullptr)
    {
        const auto* targetScore = composition;
        if (getSelectedScoreEvents && onCopyForPaste)
            map = [safe, targetScore] (const auto& visible, const auto& pitchMapping,
                                       std::optional<guerrero::OfflineRenderTimbre> sound, bool repeat)
            {
                if (safe == nullptr || safe->composition != targetScore
                    || ! safe->getSelectedScoreEvents || ! safe->onCopyForPaste)
                    return juce::String ("Open the spectrum from the destination score.");
                auto events = safe->getSelectedScoreEvents();
                const auto error = pitchMapping.conformPitches (visible, events);
                if (! error.empty())
                    return juce::String (error);
                if (! sound)
                {
                    safe->onCopyForPaste (std::move (events), "Elements mapped selection");
                    return juce::String();
                }
                if (! safe->onAuditionRequested)
                    return juce::String ("Playback is unavailable.");
                if (std::none_of (events.begin(), events.end(), [] (const auto& e)
                    { return e.pitch && ! e.isGraceNote() && e.hasSoundingLevel(); }))
                    return juce::String ("Select a sounding note to hear the mapping.");

                // A selection may begin mid-tempo and contain duplicate IDs
                // from the two layers. Make an independent, playable clip.
                const auto origin = std::min_element (events.begin(), events.end(), [] (const auto& a, const auto& b)
                    { return a.startTime < b.startTime; })->startTime;
                guerrero::Composition clip;
                clip.name = "Elements mapped selection";
                guerrero::EventId id = 1;
                guerrero::RationalBeatTime end {0};
                for (auto& event : events)
                {
                    event.startTime = event.startTime - origin;
                    event.id = id++;
                    event.sourceCurveId = guerrero::kInvalidId;
                    event.rhythmicProvenance.reset();
                    end = std::max (end, event.startTime + event.duration);
                }
                clip.events = std::move (events);
                for (const auto& tempo : targetScore->tempoMap)
                {
                    if (tempo.beatPosition <= origin)
                        clip.tempoMap = {{{0}, tempo.bpm}};
                    else if (tempo.beatPosition - origin < end)
                        clip.tempoMap.push_back ({tempo.beatPosition - origin, tempo.bpm});
                }
                if (! clip.validate())
                    return juce::String ("The selected passage cannot be played as a separate score.");
                return safe->onAuditionRequested (clip, *sound, repeat);
            };
        send = [safe, targetScore, params = std::move (params)] (const auto& element, const auto& selected, const auto& pitchMapping,
                                                                 const char* reading, bool unique, bool copy)
        {
            if (safe == nullptr || safe->composition != targetScore)
                return juce::String ("Open the spectrum from the destination score.");

            auto transferParams = params;
            transferParams["element"] = guerrero::generator::GeneratorParam::makeText (element);
            transferParams["readingMode"] = guerrero::generator::GeneratorParam::makeText (reading);
            transferParams["eliminateRepeated"] = guerrero::generator::GeneratorParam::makeBoolean (unique);
            auto result = generateVisibleSpectrum (std::move (transferParams), selected, pitchMapping);
            if (! result.success)
                return juce::String (result.error);
            if (copy)
            {
                if (! safe->onCopyForPaste)
                    return juce::String ("Score clipboard is unavailable.");
                safe->onCopyForPaste (std::move (result.material.events), "Elements spectrum");
                return juce::String();
            }
            return safe->appendGeneratedEvents (result.material.events, "Send Elements spectrum", &result.provenance);
        };
    }
    const bool allowCopy = send != nullptr && onCopyForPaste != nullptr;
    auto chart = std::make_unique<SpectrumChart> (elementName, std::move (lines), mapping, std::move (play), std::move (stop),
        std::move (send), std::move (map), eliminateRepeated, allowCopy, expanded, wide, complete);
    // Reserve room for the vertical plot without wrapping the wavelength table.
    chart->setSize (758, allowCopy ? 690 : 664);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (chart.release());
    options.dialogTitle = "Spectrum";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.launchAsync();
}

namespace
{
void openImageTerritoryPicker (juce::Component& target, const guerrero::generator::GeneratorParams& params,
                               std::function<juce::String (const juce::StringArray&)> apply)
{
    const auto levels = static_cast<int> (params.at ("levels").integer);
    const auto fallbackMaterial = (int) params.at ("material").integer;
    std::vector<std::pair<int, int>> assignments;
    for (int i = 1; i <= levels; ++i)
        assignments.emplace_back (fallbackMaterial, i);
    const auto applyAssignments = [&] (const char* key, bool contour)
    {
        for (const auto& entry : splitListItems (juce::String (params.at (key).text), ';'))
        {
            const auto fields = splitListItems (entry, ',');
            if (fields.size() != 2 || ! fields[0].containsOnly ("0123456789")
                || ! fields[1].containsOnly ("0123456789") || fields[0].length() > 3 || fields[1].length() > 3)
                continue;
            const int territory = fields[0].getIntValue();
            const int value = fields[1].getIntValue();
            if (territory < 1 || territory > levels)
                continue;
            auto& assignment = assignments[(size_t) territory - 1];
            if (contour && value >= 1 && value <= levels)
                assignment.second = value;
            else if (! contour && value <= 255)
                assignment.first = value;
        }
    };
    applyAssignments ("imageContourPalette", false);
    applyAssignments ("imageContourCopies", true);
    auto active = splitListItems (juce::String (params.at ("imageContourActiveTerritories").text), ',');
    if (active.isEmpty())
    {
        const auto territory = (int) params.at ("imageContourTerritory").integer;
        if (territory > 0)
            active.add (juce::String (territory));
        else
            for (int i = 1; i <= levels; ++i)
                active.add (juce::String (i));
    }
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new TerritoryPicker (levels, active, assignments, std::move (apply)));
    options.dialogTitle = "Image territories";
    options.componentToCentreAround = &target;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}
}

void GeneratorLabPanel::showTerritoryPicker()
{
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    openImageTerritoryPicker (*this, collectParams(), [safe] (const auto& selected)
    {
        if (safe == nullptr || safe->selectedId() != "image-contours")
            return juce::String ("Reopen Image Contours to choose territories.");
        {
            const juce::ScopedValueSetter<bool> guard (safe->suppressPreview, true);
            safe->setParameterNumber ("imageContourTerritory", 0, false);
            safe->setParameterList ("imageContourActiveTerritories", selected, false);
        }
        safe->refreshPreviewNow();
        return juce::String {};
    });
}

void GeneratorLabPanel::showTerritoryCopyMenu (bool contour)
{
    const auto levels = (int) collectParams().at ("levels").integer;
    if (levels < 2)
    {
        status.setText ("Set at least two contour levels to copy between territories.", juce::dontSendNotification);
        return;
    }
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    openTerritoryCopyDialog (*this, levels, contour, [safe, contour] (int source, int destination)
    {
        if (safe == nullptr || safe->selectedId() != "image-contours")
            return juce::String ("Reopen Image Contours to edit territories.");
        return safe->copyTerritory (source, destination, contour) ? juce::String() : safe->status.getText();
    });
}

bool GeneratorLabPanel::copyTerritory (int source, int destination, bool contour)
{
    if (selectedId() != "image-contours")
        return false;
    auto params = collectParams();
    const auto current = territoryEdits (params);
    using guerrero::generator::ImageContoursGenerator;
    const auto error = contour ? ImageContoursGenerator::copyTerritoryContour (params, source, destination)
                               : ImageContoursGenerator::copyTerritoryColour (params, source, destination);
    if (! error.empty())
    {
        status.setText (juce::String (error), juce::dontSendNotification);
        return false;
    }
    applyTerritoryEdits (current, territoryEdits (params));
    return true;
}

GeneratorLabPanel::TerritoryEdits GeneratorLabPanel::territoryEdits (
    const guerrero::generator::GeneratorParams& params)
{
    return {static_cast<int> (params.at ("levels").integer),
            splitListItems (juce::String (params.at ("imageContourPalette").text), ';'),
            splitListItems (juce::String (params.at ("imageContourCopies").text), ';')};
}

void GeneratorLabPanel::syncTerritoryEditButtons (const TerritoryEdits& current)
{
    if (! territoryHistory.empty() && ! (territoryHistory.back().after == current))
        territoryHistory.clear();
    clearTerritoryEditsButton.setEnabled (! current.materials.isEmpty() || ! current.contours.isEmpty());
    undoTerritoryEditButton.setEnabled (! territoryHistory.empty());
}

void GeneratorLabPanel::applyTerritoryEdits (const TerritoryEdits& current, const TerritoryEdits& next)
{
    syncTerritoryEditButtons (current);
    if (current == next)
        return;
    constexpr size_t maxTerritoryEdits = 32;
    if (territoryHistory.size() == maxTerritoryEdits)
        territoryHistory.erase (territoryHistory.begin());
    territoryHistory.push_back ({current, next});
    writeTerritoryEdits (next);
}

void GeneratorLabPanel::writeTerritoryEdits (const TerritoryEdits& edits)
{
    {
        const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
        setParameterList ("imageContourPalette", edits.materials, false);
        setParameterList ("imageContourCopies", edits.contours, false);
    }
    refreshPreviewNow();
}

void GeneratorLabPanel::clearTerritoryEdits()
{
    const auto current = territoryEdits (collectParams());
    applyTerritoryEdits (current, {current.levels, {}, {}});
}

void GeneratorLabPanel::undoTerritoryEdit()
{
    syncTerritoryEditButtons (territoryEdits (collectParams()));
    if (territoryHistory.empty())
        return;
    auto edits = std::move (territoryHistory.back().before);
    territoryHistory.pop_back();
    writeTerritoryEdits (edits);
}

void GeneratorLabPanel::showImageContourView (bool startInMatrix)
{
    if (! seedField.commit())
    {
        status.setText ("Inspect contours: " + seedField.getValidationError(), juce::dontSendNotification);
        return;
    }
    using guerrero::generator::GeneratorParam;
    auto params = collectParams();
    const auto seed = static_cast<std::uint64_t> (std::llround (seedField.getValue()));
    params["imageContourOutput"] = GeneratorParam::makeText ("point-cloud");
    auto cloud = registry.run ("image-contours", params, seed);
    params["imageContourOutput"] = GeneratorParam::makeText ("score");
    auto score = registry.run ("image-contours", params, seed);
    if (startInMatrix && ! score.success)
    {
        status.setText ("Pour refused: " + juce::String (score.error), juce::dontSendNotification);
        return;
    }
    if (! cloud.success && ! score.success)
    {
        status.setText ("Inspect contours: " + juce::String (cloud.error), juce::dontSendNotification);
        return;
    }

    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    std::function<void (std::vector<guerrero::MusicalEvent>)> copy;
    if (onCopyForPaste)
        copy = [safe] (auto events)
        {
            if (safe != nullptr && safe->onCopyForPaste)
                safe->onCopyForPaste (std::move (events), "Image matrix");
        };
    std::function<juce::String (const std::vector<guerrero::MusicalEvent>&, const ImageContourView::Recipe&)> send;
    if (score.success && composition != nullptr)
        send = [safe, destination = composition] (const auto& events, const auto& recipe)
        {
            if (safe == nullptr || safe->composition != destination)
                return juce::String ("Reopen the matrix from the destination score.");
            return safe->appendGeneratedEvents (events, "Send image matrix to score", &recipe);
        };
    auto readScore = [safe, seed] (const ImageContourView::Params& candidate)
    {
        ImageContourView::Result result;
        if (safe == nullptr || safe->selectedId() != "image-contours")
        {
            result.error = "Reopen the image matrix before changing its reading.";
            return result;
        }
        return safe->registry.run ("image-contours", candidate, seed);
    };
    const auto exclusions = splitListItems (juce::String (params.at ("imageContourExclusionLines").text), ';');
    auto editExclusions = [safe, seed] (juce::String entry)
    {
        if (safe == nullptr || safe->selectedId() != "image-contours")
            return juce::String ("Reopen the image contours before editing exclusion lines.");
        auto candidate = safe->collectParams();
        juce::StringArray next;
        if (entry.isNotEmpty())
        {
            next = splitListItems (juce::String (candidate.at ("imageContourExclusionLines").text), ';');
            next.add (entry);
        }
        candidate["imageContourOutput"] = GeneratorParam::makeText ("point-cloud");
        candidate["imageContourExclusionLines"] = GeneratorParam::makeText (joinListItems (next, ';').toStdString());
        const auto checked = safe->registry.run ("image-contours", candidate, seed);
        if (! checked.success)
            return juce::String (checked.error);
        safe->setParameterList ("imageContourExclusionLines", next);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr && safe->selectedId() == "image-contours")
                safe->showImageContourView();
        });
        return juce::String {};
    };
    auto inspector = std::make_unique<ImageContourView> (std::move (cloud.material),
                                                        std::move (score), startInMatrix,
                                                        exclusions, std::move (editExclusions),
                                                        std::move (copy), std::move (send), std::move (readScore),
        [safe] (const auto& geometry)
        {
            if (safe != nullptr && safe->onObjectOpened)
                safe->onObjectOpened (geometry, "Image contour matrix");
        });
    inspector->setSize (540, 420);
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (inspector.release());
    options.dialogTitle = "Image contours";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.launchAsync();
}

bool GeneratorLabPanel::pickElement (int atomicNumber)
{
    const auto& catalog = guerrero::generator::elementSpectra;
    if (selectedId() != "spectra-to-pitch" || atomicNumber < 1 || (size_t) atomicNumber > catalog.size())
        return false;
    const auto& element = catalog[(size_t) atomicNumber - 1];
    if (! setParameterText ("element", element.name, false))
        return false;
    return setParameterText ("wavelengths", {}, true);
}

void GeneratorLabPanel::syncFractalControlMode()
{
    const auto params = collectParams();
    const auto& current = params.at ("mode").text;
    const bool showReset = current == "mandelbulb";
    if (showReset != resetMandelbulbButton.isVisible())
    {
        resetMandelbulbButton.setVisible (showReset);
        syncBulbPlanes();
        resized();
    }
    const auto previous = std::exchange (fractalControlMode, current);
    if (suppressPreview || previous == current || linkedFractalViewport.empty())
        return;

    const auto capturePrevious = [&]
    {
        guerrero::generator::GeneratorParams viewport;
        for (const auto& entry : linkedFractalViewport)
            viewport.emplace (entry.first, params.at (entry.first));
        viewport.at ("mode").text = previous;
        return viewport;
    };

    if (isPairedFractalMode (current))
    {
        if (suspendedFractalViewport.empty())
        {
            if (! areLinkedFractals (previous, current) || linkedFractalViewport.at ("mode").text != current)
                return;
            suspendedFractalViewport = capturePrevious();
        }

        if (linkedFractalViewport.at ("mode").text == current)
            linkedFractalViewport.swap (suspendedFractalViewport);
        const auto incoming = std::exchange (suspendedFractalViewport, {});
        const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
        applyFractalViewport (incoming);
    }
    else if (areLinkedFractals (previous, linkedFractalViewport.at ("mode").text))
        suspendedFractalViewport = capturePrevious();
}

void GeneratorLabPanel::syncBulbPlanes (int step)
{
    const bool active = resetMandelbulbButton.isVisible();
    planeDown.setVisible (active);
    planeUp.setVisible (active);
    planeRange.setVisible (active);
    if (! active)
        return;

    const auto params = collectParams();
    const int size = (int) params.at ("bulbSamples").integer;
    const int start = (int) params.at ("bulbStartPlane").integer;
    const int count = (int) params.at ("bulbPlaneCount").integer;
    // A count of zero follows the top of the grid as the start changes.
    const int lastStart = size - std::max (1, count);
    planeDown.setEnabled (start > 0 && lastStart >= 0);
    planeUp.setEnabled (start < lastStart);
    if (step != 0 && lastStart >= 0)
    {
        const int next = std::clamp (start + step, 0, lastStart);
        if (start != next)
            setParameterNumber ("bulbStartPlane", next, false);
        return;
    }
    const int end = count == 0 ? size - 1 : start + count - 1;
    planeRange.setText (start > lastStart ? "Out of range"
        : "Z " + juce::String (start) + (end == start ? "" : " to " + juce::String (end)),
        juce::dontSendNotification);
}

void GeneratorLabPanel::resetMandelbulbSettings()
{
    const auto* generator = registry.find ("fractal-scape");
    {
        const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
        for (const auto& spec : generator->describe().params)
            if (spec.key == "bulbCustomBounds" || spec.key == "bulbCustomEscape")
                setParameterBoolean (spec.key, true, false);
            else if (spec.key == "bulbIterationColours")
                setParameterBoolean (spec.key, false, false);
            else if (spec.key.compare (0, 4, "bulb") == 0 || spec.key == "centreZ" || spec.key == "objectScale")
                setParameterNumber (spec.key, spec.defaultValue, false);
    }
    if (autoPreview)
        requestPreview();
}

void GeneratorLabPanel::applyFractalViewport (const guerrero::generator::GeneratorParams& parameters)
{
    using Kind = guerrero::generator::GeneratorParam::Kind;
    for (const auto& [key, param] : parameters)
    {
        if (param.kind == Kind::Number)
            setParameterNumber (key, param.number, false);
        else if (param.kind == Kind::Integer)
            setParameterNumber (key, (double) param.integer, false);
        else if (key == "matrixPaletteIds" || key == "fractalExclusionLines")
            setParameterList (key, splitListItems (juce::String (param.text),
                key == "matrixPaletteIds" ? ',' : ';'), false);
        else
            setParameterChoice (key, juce::String (param.text), false);
    }
}

void GeneratorLabPanel::showFractalMatrix()
{
    auto matrixView = makeFractalMatrix();
    if (matrixView == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Work matrix",
            "Choose a matrix reading or enable the Inverse Julia work matrix, then check its parameters.");
        return;
    }
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (matrixView.release());
    options.dialogTitle = "Fractal Scape Work Matrix";
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    if (auto* dialog = options.launchAsync())
        dialog->setResizeLimits (530, 594, 4096, 4096);
}

std::unique_ptr<juce::Component> GeneratorLabPanel::makeFractalMatrix()
{
    using Reading = FractalMatrixView::Reading;
    const auto refreshReading = [] (GeneratorLabPanel& panel)
    {
        Reading reading;
        panel.refreshPreviewNow (&reading.matrix);
        if (! reading.matrix.cells.empty() && panel.previewValid)
        {
            reading.events = panel.previewResult.material.events;
            reading.recipe = panel.previewResult.provenance;
        }
        else if (! reading.matrix.cells.empty())
        {
            // Keep the settings available for comparisons even when no events can be sent.
            reading.recipe.params = panel.collectParams();
            reading.transferError = panel.status.getText();
        }
        return reading;
    };
    auto reading = refreshReading (*this);
    if (reading.matrix.cells.empty())
        return {};

    const auto params = collectParams();
    auto initialView = FractalViewport::fromMatrix (reading.matrix, params);
    const auto iterationRange = [&params] (const std::string& prefix)
    {
        return FractalIterationRange {params.at (prefix + "Enabled").boolean,
                                     (int) params.at (prefix + "Min").integer,
                                     (int) params.at (prefix + "Max").integer, params.at (prefix + "Group").boolean};
    };
    const std::array<FractalIterationRange, 2> filters {
        iterationRange ("mandelbrotFilter"), iterationRange ("juliaFilter")};
    const FractalSampling sampling {(int) params.at ("maxIterations").integer, params.at ("escapeRadius").number,
                                    params.at ("camposSampling").boolean, params.at ("camposColour").boolean};
    const auto sampleCompanion = [] (GeneratorLabPanel& panel, const auto& viewport)
    {
        auto companionParams = panel.collectParams();
        for (const auto& [key, value] : viewport)
            companionParams.insert_or_assign (key, value);
        auto result = panel.registry.run ("fractal-scape", companionParams, (std::uint64_t) panel.seedField.getValue());
        return std::pair {std::move (result.fractalMatrix), std::move (companionParams)};
    };
    std::optional<FractalMatrixView::Comparison> companion;
    if (! linkedFractalViewport.empty()
        && areLinkedFractals (initialView.mode, linkedFractalViewport.at ("mode").text))
    {
        auto [companionMatrix, companionParams] = sampleCompanion (*this, linkedFractalViewport);
        if (! companionMatrix.cells.empty())
            companion.emplace (FractalMatrixView::Comparison {
                FractalViewport::fromMatrix (companionMatrix, companionParams), std::move (companionMatrix)});
    }
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    std::function<void (FractalMatrixView::Events)> copyReading;
    if (onCopyForPaste)
        copyReading = [safe] (FractalMatrixView::Events events)
        {
            if (safe != nullptr && safe->onCopyForPaste)
                safe->onCopyForPaste (std::move (events), "Fractal Scape matrix");
        };
    std::function<void (const guerrero::generator::GeneratedMaterial&)> openCloud;
    if (onObjectOpened)
        openCloud = [safe] (const auto& cloud)
        {
            if (safe != nullptr && safe->onObjectOpened)
                safe->onObjectOpened (cloud, "Fractal Scape work matrix");
        };
    std::function<juce::String (const FractalMatrixView::Events&, const FractalMatrixView::Recipe&)> send;
    if (composition != nullptr)
        send = [safe, destination = composition] (const auto& events, const auto& recipe)
        {
            if (safe == nullptr || safe->composition != destination)
                return juce::String ("Reopen the matrix from the destination score.");
            return safe->appendGeneratedEvents (events, "Send Fractal Scape matrix to score", &recipe);
        };
    std::function<Reading (FractalViewport&, juce::String&)> captureModel;
    if (getSelectedScoreEvents)
        captureModel = [safe, refreshReading, source = composition] (FractalViewport& next, juce::String& error)
        {
            if (safe == nullptr || safe->selectedId() != "fractal-scape" || safe->composition != source)
            {
                error = "Reopen the matrix from the source score.";
                return Reading {};
            }
            const auto previous = safe->collectParams();
            const auto suspended = safe->suspendedFractalViewport;
            const auto priorView = next.parameters();
            error = safe->captureFractalScoreModel();
            if (error.isNotEmpty())
                return Reading {};
            const juce::ScopedValueSetter<bool> guard (safe->suppressPreview, true);
            auto imported = refreshReading (*safe);
            if (imported.matrix.cells.empty())
            {
                safe->setParameterList ("fractalScoreModel",
                    splitListItems (juce::String (previous.at ("fractalScoreModel").text), ';'), false);
                safe->applyFractalViewport (priorView);
                safe->suspendedFractalViewport = suspended;
                refreshReading (*safe);
                error = "Could not open a work matrix for the imported model.";
            }
            else
                next = FractalViewport::fromMatrix (imported.matrix, safe->collectParams());
            return imported;
        };
    const auto readScoreReading = [] (const auto& parameters)
    {
        const auto choiceId = [&parameters] (const char* key, const auto& choices)
        {
            const auto found = std::find (choices.begin(), choices.end(), parameters.at (key).text);
            return found == choices.end() ? 1 : (int) (found - choices.begin()) + 1;
        };
        return FractalMatrixView::ScoreReading {
            choiceId ("matrixReading", FractalMatrixView::scoreReadingModes),
            parameters.at ("matrixSkipEmptyColumns").boolean, parameters.at ("matrixJoinRepeats").boolean,
            parameters.at ("fractalContractY").number, (int) parameters.at ("fractalShiftY").integer,
            parameters.at ("fractalMicrointervalDepth").number,
            choiceId ("filamentMode", FractalMatrixView::filamentModes), (int) parameters.at ("filamentColours").integer,
            {parameters.at ("fractalModelShiftX").number, parameters.at ("fractalModelShiftY").number,
             (int) parameters.at ("fractalModelSteps").integer, (int) parameters.at ("fractalDurationBreaks").integer,
             parameters.at ("fractalModelColourByOrigin").boolean,
             choiceId ("fractalModelAxes", FractalModelSettings::axisModes),
             parameters.at ("fractalModelCondensation").number, parameters.at ("fractalFill").boolean,
             (int) parameters.at ("fractalFillLimit").integer}, (int) parameters.at ("inversePoints").integer,
            {parameters.at ("matrixPitchSource").text == "palette", (int) parameters.at ("matrixScanVoices").integer,
             juce::String (parameters.at ("matrixDestinationVoices").text),
             juce::String (parameters.at ("matrixVoicePolyphony").text),
             choiceId ("matrixEdges", FractalMatrixView::edgeModes), juce::String (parameters.at ("matrixEdgeMaterials").text),
             parameters.at ("matrixRetrograde").boolean, (int) parameters.at ("matrixLowerShift").integer},
            {(int) parameters.at ("paletteFirst").integer, (int) parameters.at ("paletteLast").integer,
             parameters.at ("matrixMaterials").boolean, ! parameters.at ("matrixRgbPalette").text.empty(),
             ! parameters.at ("matrixPaletteMerge").text.empty()}};
    };
    const auto initialScoreReading = readScoreReading (params);
    auto matrixView = std::make_unique<FractalMatrixView> (std::move (reading), std::move (initialView), initialScoreReading,
        [safe, refreshReading, readScoreReading] (const FractalViewport& next, std::optional<FractalIterationEdit> iterationEdit,
                                std::optional<FractalMatrixView::ScoreReading> scoreReading)
        {
            if (safe == nullptr || safe->selectedId() != "fractal-scape")
                return Reading {};
            const juce::ScopedValueSetter<bool> guard (safe->suppressPreview, true);
            // Back can revisit an earlier selection even when the viewport did not move.
            if (next.mode == "score-model" && ! scoreReading && ! iterationEdit)
            {
                const auto prior = safe->collectParams();
                const juce::String current (prior.at ("fractalScoreModel").text);
                if (current != next.scoreModel)
                {
                    safe->setParameterList ("fractalScoreModel", splitListItems (next.scoreModel, ';'), false);
                    safe->applyFractalViewport (next.parameters());
                    auto restored = refreshReading (*safe);
                    if (restored.matrix.cells.empty())
                    {
                        safe->setParameterList ("fractalScoreModel", splitListItems (current, ';'), false);
                        auto previousView = next.parameters();
                        for (auto& [key, value] : previousView)
                            value = prior.at (key);
                        safe->applyFractalViewport (previousView);
                        refreshReading (*safe);
                    }
                    return restored;
                }
            }
            const bool enteringInverse = next.mode == "inverse-julia" && safe->fractalControlMode == "julia";
            guerrero::generator::GeneratorParams priorViewport, priorSuspended;
            bool priorInverseMatrix = false;
            if (isPairedFractalMode (next.mode) && ! isPairedFractalMode (safe->fractalControlMode))
                safe->suspendedFractalViewport.clear();
            if (enteringInverse)
            {
                const auto prior = safe->collectParams();
                priorInverseMatrix = prior.at ("inverseMatrix").boolean;
                priorSuspended = safe->suspendedFractalViewport;
                for (const auto& entry : next.parameters())
                    priorViewport.emplace (entry.first, prior.at (entry.first));
                if (! safe->linkedFractalViewport.empty())
                    safe->suspendedFractalViewport = priorViewport;
            }
            safe->applyFractalViewport (next.parameters());
            if (iterationEdit)
            {
                const std::string prefix = next.mode == "julia" ? "juliaFilter" : "mandelbrotFilter";
                const auto applyIterations = [safe, &prefix] (const FractalIterationEdit& edit)
                {
                    safe->setParameterNumber (prefix + "Min", edit.range.first, false);
                    safe->setParameterNumber (prefix + "Max", edit.range.last, false);
                    safe->setParameterBoolean (prefix + "Enabled", edit.range.enabled, false);
                    safe->setParameterBoolean (prefix + "Group", edit.range.group, false);
                    safe->setParameterNumber ("maxIterations", edit.sampling.maxIterations, false);
                    safe->setParameterNumber ("escapeRadius", edit.sampling.escapeRadius, false);
                    safe->setParameterBoolean ("camposSampling", edit.sampling.campos, false);
                    safe->setParameterBoolean ("camposColour", edit.sampling.colourModeOne, false);
                };
                const auto before = safe->collectParams();
                const FractalIterationEdit previous {{before.at (prefix + "Enabled").boolean,
                    (int) before.at (prefix + "Min").integer, (int) before.at (prefix + "Max").integer,
                    before.at (prefix + "Group").boolean},
                    {(int) before.at ("maxIterations").integer, before.at ("escapeRadius").number,
                     before.at ("camposSampling").boolean, before.at ("camposColour").boolean}};
                applyIterations (*iterationEdit);
                auto result = refreshReading (*safe);
                if (result.matrix.cells.empty())
                {
                    applyIterations (previous);
                    refreshReading (*safe);
                }
                return result;
            }
            if (! scoreReading)
                return refreshReading (*safe);
            const auto& choices = FractalMatrixView::scoreReadingModes;
            const auto& filaments = FractalMatrixView::filamentModes;
            if (scoreReading->mode < 1 || scoreReading->mode > (int) choices.size()
                || scoreReading->model.axes < 1 || scoreReading->model.axes > (int) FractalModelSettings::axisModes.size()
                || scoreReading->routing.edges < 1 || scoreReading->routing.edges > (int) FractalMatrixView::edgeModes.size()
                || scoreReading->filamentMode < 1 || scoreReading->filamentMode > (int) filaments.size())
                return Reading {};
            const auto applyReading = [safe, &choices, &filaments, &next] (const auto& settings)
            {
                safe->setParameterChoice ("matrixReading", choices[(size_t) settings.mode - 1], false);
                safe->setParameterBoolean ("matrixSkipEmptyColumns", settings.skipEmptyColumns, false);
                safe->setParameterBoolean ("matrixJoinRepeats", settings.joinRepeats, false);
                safe->setParameterNumber ("fractalContractY", settings.contractY, false);
                safe->setParameterNumber ("fractalShiftY", settings.shiftY, false);
                safe->setParameterNumber ("fractalMicrointervalDepth", settings.microintervalDepth, false);
                safe->setParameterChoice ("filamentMode", filaments[(size_t) settings.filamentMode - 1], false);
                safe->setParameterNumber ("filamentColours", settings.filamentColours, false);
                safe->setParameterNumber ("paletteFirst", settings.palette.first, false);
                safe->setParameterNumber ("paletteLast", settings.palette.last, false);
                safe->setParameterBoolean ("matrixMaterials", settings.palette.transfer, false);
                safe->setParameterBoolean ("matrixRetrograde", settings.routing.retrograde, false);
                safe->setParameterNumber ("matrixLowerShift", settings.routing.lowerShift, false);
                safe->setParameterText ("matrixEdgeMaterials", settings.routing.edgeMaterials, false);
                safe->setParameterChoice ("matrixEdges", FractalMatrixView::edgeModes[(size_t) settings.routing.edges - 1], false);
                safe->setParameterChoice ("matrixPitchSource", settings.routing.pitchByPalette ? "palette" : "height", false);
                safe->setParameterNumber ("matrixScanVoices", settings.routing.scanVoices, false);
                safe->setParameterList ("matrixDestinationVoices", splitListItems (settings.routing.destinationVoices, ','), false);
                safe->setParameterText ("matrixVoicePolyphony", settings.routing.voicePolyphony, false);
                if (next.mode == "score-model")
                {
                    safe->setParameterNumber ("fractalModelCondensation", settings.model.condensation, false);
                    safe->setParameterNumber ("fractalModelShiftX", settings.model.shiftX, false);
                    safe->setParameterNumber ("fractalModelShiftY", settings.model.shiftY, false);
                    safe->setParameterNumber ("fractalModelSteps", settings.model.steps, false);
                    safe->setParameterChoice ("fractalModelAxes", FractalModelSettings::axisModes[(size_t) settings.model.axes - 1], false);
                    safe->setParameterBoolean ("fractalModelColourByOrigin", settings.model.colourByOrigin, false);
                }
                safe->setParameterBoolean ("fractalFill", settings.model.fill, false);
                safe->setParameterNumber ("fractalFillLimit", settings.model.fillLimit, false);
                safe->setParameterNumber ("fractalDurationBreaks", settings.model.durationBreaks, false);
                if (next.mode == "inverse-julia")
                    safe->setParameterNumber ("inversePoints", settings.inversePoints, false);
            };
            const auto previous = readScoreReading (safe->collectParams());
            if (next.mode == "inverse-julia")
                safe->setParameterBoolean ("inverseMatrix", true, false);
            applyReading (*scoreReading);
            auto updated = refreshReading (*safe);
            if (updated.matrix.cells.empty())
            {
                applyReading (previous);
                if (enteringInverse)
                {
                    safe->applyFractalViewport (priorViewport);
                    safe->suspendedFractalViewport = std::move (priorSuspended);
                    safe->setParameterBoolean ("inverseMatrix", priorInverseMatrix, false);
                }
                refreshReading (*safe);
            }
            return updated;
        }, std::move (copyReading), std::move (companion), [safe] (const FractalViewport& inactive)
        {
            if (safe != nullptr && safe->selectedId() == "fractal-scape")
                safe->linkedFractalViewport = inactive.parameters();
        }, filters, sampling, [safe, sampleCompanion] (const FractalViewport& viewport)
        {
            return safe != nullptr ? sampleCompanion (*safe, viewport.parameters()).first : FractalMatrixView::Matrix {};
        }, (int) params.at ("material").integer, std::move (openCloud),
        fractalCloudScanOrder, [safe] (int order)
        {
            if (safe != nullptr)
                safe->fractalCloudScanOrder = order;
        }, std::move (send), FractalMatrixView::MosaicActions {
            [safe] (const auto& events, const auto& recipe, auto colour)
            {
                if (safe == nullptr || safe->selectedId() != "fractal-scape")
                    return juce::String ("Reopen the matrix from Fractal Scape.");
                return safe->appendMosaicTile (events, recipe, colour);
            },
            [safe] { return safe != nullptr && ! safe->mosaic.events.empty(); },
            [safe] { return safe != nullptr && safe->seeMosaic(); },
            [safe]
            {
                if (safe != nullptr && safe->selectedId() == "fractal-scape")
                    safe->clearMosaic();
            }
        }, std::move (captureModel), [safe] (juce::Component* target, juce::Component* work)
        {
            if (safe == nullptr || safe->selectedId() != "fractal-scape")
                return;
            const juce::Component::SafePointer<juce::Component> matrix (work);
            safe->showGeneratorSettingsMenu (target, [safe, matrix] (bool saved, bool success)
            {
                if (safe == nullptr || matrix == nullptr)
                    return;
                if (saved || ! success)
                {
                    if (auto* view = dynamic_cast<FractalMatrixView*> (matrix.getComponent()))
                        view->showStatus (safe->status.getText());
                    return;
                }
                if (auto* window = matrix->findParentComponentOfClass<juce::DialogWindow>())
                {
                    if (auto updated = safe->makeFractalMatrix())
                        window->setContentOwned (updated.release(), true);
                    else
                        window->exitModalState (1);
                }
            });
        });
    matrixView->setSize (530, 594);
    return matrixView;
}

namespace
{
size_t settingsSizeLimit (const std::string& id)
{
    if (id == "l-system") return 4 * 1024 * 1024;
    if (id == "fractal-scape" || id == "cantor-set" || id == "bezier-contour") return 65536;
    if (id == "chaos-game") return 2 * 1024 * 1024;
    if (id == "brownian-3d") return guerrero::generator::kMaxBrownianModelBytes + 65536;
    if (id == "image-contours") return 4 * ((guerrero::image::kMaxPgmFileBytes + 2) / 3) + 65536;
    return 0;
}

juce::var encodeSettingsParameters (const guerrero::generator::GeneratorParams& parameters)
{
    using Kind = guerrero::generator::GeneratorParam::Kind;
    auto result = juce::var (new juce::DynamicObject());
    for (const auto& [key, value] : parameters)
    {
        juce::var encoded;
        switch (value.kind)
        {
            case Kind::Number:  encoded = value.number; break;
            case Kind::Integer: encoded = (juce::int64) value.integer; break;
            case Kind::Boolean: encoded = value.boolean; break;
            case Kind::Text:    encoded = juce::String (value.text); break;
        }
        result.getDynamicObject()->setProperty (juce::Identifier (key), encoded);
    }
    return result;
}
}

void GeneratorLabPanel::showGeneratorSettingsMenu (juce::Component* target, std::function<void (bool, bool)> completed)
{
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const auto id = selectedId();
    juce::PopupMenu menu;
    menu.addItem (juce::String (L"Save settings\u2026"), [safe, id, completed]
    {
        if (safe != nullptr && safe->selectedId() == id)
            safe->chooseGeneratorSettingsFile (true, completed);
    });
    menu.addItem (juce::String (L"Load settings\u2026"), [safe, id, completed]
    {
        if (safe != nullptr && safe->selectedId() == id)
            safe->chooseGeneratorSettingsFile (false, completed);
    });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target));
}

void GeneratorLabPanel::chooseGeneratorSettingsFile (bool save, std::function<void (bool, bool)> completed)
{
    const auto id = selectedId();
    const juce::String name = id == "l-system" ? "L-system"
                            : id == "cantor-set" ? "Cantor"
                            : id == "bezier-contour" ? "Bezier contour"
                            : id == "image-contours" ? "image contour"
                            : id == "chaos-game" ? "Chaos Game"
                            : id == "brownian-3d" ? "3D Brownian" : "Fractal Scape";
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    fileChooser = std::make_unique<juce::FileChooser> (
        (save ? "Save " : "Load ") + name + " settings",
        save ? folder.getChildFile (juce::String (id) + ".json") : folder, "*.json");
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const auto chooserFlags = juce::FileBrowserComponent::canSelectFiles |
        (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
              : juce::FileBrowserComponent::openMode);
    fileChooser->launchAsync (chooserFlags, [safe, save, id, completed = std::move (completed)] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        if (safe == nullptr || file == juce::File() || safe->selectedId() != id)
            return;
        const bool success = save ? safe->saveGeneratorSettings (file) : safe->loadGeneratorSettings (file);
        if (completed)
            completed (save, success);
    });
}

bool GeneratorLabPanel::saveGeneratorSettings (const juce::File& file)
{
    const auto id = selectedId();
    const auto sizeLimit = settingsSizeLimit (id);
    if (sizeLimit == 0 || ! seedField.commit())
        return false;
    const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
    for (const auto& row : rows)
        if (row.number != nullptr && ! row.number->commit())
        {
            status.setText ("Settings not saved: " + row.number->getValidationError(),
                            juce::dontSendNotification);
            return false;
        }
    const auto current = collectParams();
    if (id == "cantor-set" || id == "bezier-contour")
    {
        const auto candidate = registry.run (id, current, static_cast<std::uint64_t> (seedField.getValue()));
        if (! candidate.success)
        {
            status.setText ("Settings not saved: " + juce::String (candidate.error), juce::dontSendNotification);
            return false;
        }
    }
    auto params = encodeSettingsParameters (current);
    auto root = juce::var (new juce::DynamicObject());
    root.getDynamicObject()->setProperty ("format", juce::String (id));
    root.getDynamicObject()->setProperty ("version", 1);
    root.getDynamicObject()->setProperty ("seed", (juce::int64) seedField.getValue());
    root.getDynamicObject()->setProperty ("parameters", params);
    if (id == "fractal-scape")
        root.getDynamicObject()->setProperty ("cloudScanOrder", fractalCloudScanOrder);
    if (id == "fractal-scape" && ! linkedFractalViewport.empty())
    {
        const auto& mode = current.at ("mode").text;
        const auto& linkedMode = linkedFractalViewport.at ("mode").text;
        if (areLinkedFractals (mode, linkedMode))
            root.getDynamicObject()->setProperty ("linkedMatrix", encodeSettingsParameters (linkedFractalViewport));
        else if (! isPairedFractalMode (mode) && ! suspendedFractalViewport.empty())
        {
            juce::var suspended (new juce::DynamicObject());
            suspended.getDynamicObject()->setProperty ("active", encodeSettingsParameters (suspendedFractalViewport));
            suspended.getDynamicObject()->setProperty ("companion", encodeSettingsParameters (linkedFractalViewport));
            root.getDynamicObject()->setProperty ("suspendedMatrices", suspended);
        }
    }
    if (id == "image-contours")
    {
        const auto path = params["path"].toString().trim();
        params.getDynamicObject()->setProperty ("path", "");
        if (path.isNotEmpty())
        {
            const auto source = juce::File::getCurrentWorkingDirectory().getChildFile (path);
            auto input = source.createInputStream();
            juce::MemoryBlock bytes;
            if (input != nullptr)
                input->readIntoMemoryBlock (bytes, guerrero::image::kMaxPgmFileBytes + 1);
            guerrero::image::PgmImage pgm;
            std::string error;
            if (bytes.getSize() == 0 || ! guerrero::image::parsePgm (
                    static_cast<const std::uint8_t*> (bytes.getData()), bytes.getSize(), pgm, error))
            {
                status.setText ("Could not embed the contour image. " + juce::String (error),
                                juce::dontSendNotification);
                return false;
            }
            root.getDynamicObject()->setProperty ("imagePgm", juce::Base64::toBase64 (bytes.getData(), bytes.getSize()));
        }
    }
    const auto json = juce::JSON::toString (root, false, 17);
    if (json.getNumBytesAsUTF8() > sizeLimit)
    {
        status.setText ("The settings exceed the file size limit.", juce::dontSendNotification);
        return false;
    }
    const auto saved = file.replaceWithText (json);
    status.setText (saved ? "Saved settings to " + file.getFileName()
                          : "Could not write " + file.getFullPathName(), juce::dontSendNotification);
    return saved;
}

bool GeneratorLabPanel::loadGeneratorSettings (const juce::File& file)
{
    using guerrero::generator::GeneratorParam;
    using Kind = GeneratorParam::Kind;
    const auto id = selectedId();
    const auto sizeLimit = settingsSizeLimit (id);
    if (sizeLimit == 0)
        return false;
    const auto fail = [this] (const juce::String& reason)
    {
        status.setText ("Settings not loaded: " + reason, juce::dontSendNotification);
        return false;
    };
    auto input = file.createInputStream();
    if (input == nullptr || input->getTotalLength() > (juce::int64) sizeLimit)
        return fail ("choose a settings file for the selected generator.");
    juce::MemoryBlock json;
    input->readIntoMemoryBlock (json, sizeLimit + 1);
    if (json.getSize() == 0 || json.getSize() > sizeLimit)
        return fail ("the settings file is empty or too large.");
    juce::var root;
    const auto parsed = juce::JSON::parse (juce::String::createStringFromData (json.getData(), (int) json.getSize()), root);
    if (parsed.failed() || ! root.isObject() || root["format"].toString() != juce::String (id)
        || ! root["version"].isInt() || (int) root["version"] != 1)
        return fail ("unsupported settings format for the selected generator.");
    const auto seed = root["seed"];
    if ((! seed.isInt64() && ! seed.isInt()) || (juce::int64) seed < 0
        || (double) seed > seedField.getMaximum())
        return fail ("invalid seed.");
    const auto values = root["parameters"];
    if (! values.isObject())
        return fail ("missing parameters.");
    int savedCloudOrder = 1;
    if (id == "fractal-scape" && root.hasProperty ("cloudScanOrder"))
    {
        const auto order = root["cloudScanOrder"];
        if (! order.isInt() || (int) order < 1 || (int) order > 4)
            return fail ("invalid 3D scan order.");
        savedCloudOrder = (int) order;
    }

    guerrero::generator::GeneratorParams params;
    const auto descriptor = registry.find (id)->describe();
    const auto decodeValue = [] (const auto& spec, const juce::var& value,
                                 guerrero::generator::GeneratorParams& decoded)
    {
        const bool integer = value.isInt() || value.isInt64();
        const auto number = (double) value;
        const bool inRange = number >= spec.minimum && number <= spec.maximum;
        if (spec.kind == Kind::Boolean && value.isBool())
            decoded.emplace (spec.key, GeneratorParam::makeBoolean ((bool) value));
        else if (spec.kind == Kind::Integer && integer && inRange)
            decoded.emplace (spec.key, GeneratorParam::makeInteger ((juce::int64) value));
        else if (spec.kind == Kind::Number && (integer || value.isDouble()) && inRange)
            decoded.emplace (spec.key, GeneratorParam::makeNumber (number));
        else if (spec.kind == Kind::Text && value.isString()
                 && (spec.choices.empty()
                     || std::any_of (spec.choices.begin(), spec.choices.end(), [&] (const auto& choice)
                                     { return juce::String (choice.value) == value.toString(); })))
            decoded.emplace (spec.key, GeneratorParam::makeText (value.toString().toStdString()));
        else
            return false;
        return true;
    };
    const auto& parameterProperties = values.getDynamicObject()->getProperties();
    for (const auto& property : parameterProperties)
        if (std::none_of (descriptor.params.begin(), descriptor.params.end(), [&] (const auto& spec)
                         { return juce::String (spec.key) == property.name.toString(); }))
            return fail ("unsupported parameter " + property.name.toString() + ".");
    for (const auto& spec : descriptor.params)
    {
        const juce::Identifier key (spec.key);
        // Settings written before a control was added use its descriptor default.
        if (! values.hasProperty (key))
        {
            // Existing score grafts counted each tone when sizing adjacent strokes.
            if (id == "l-system" && spec.key == "lsystemGraftOneStep"
                && std::any_of (std::begin (graftKeys), std::end (graftKeys), [&] (const auto* slot)
                    { return values.getProperty (juce::Identifier (slot), {}).toString().trim().startsWith ("score:"); }))
            {
                params.emplace (spec.key, GeneratorParam::makeBoolean (false));
                continue;
            }
            const auto fallback = spec.kind == Kind::Boolean ? GeneratorParam::makeBoolean (spec.defaultBoolean)
                : spec.kind == Kind::Integer ? GeneratorParam::makeInteger ((std::int64_t) spec.defaultValue)
                : spec.kind == Kind::Text ? GeneratorParam::makeText (spec.defaultText)
                                          : GeneratorParam::makeNumber (spec.defaultValue);
            params.emplace (spec.key, fallback);
        }
        else if (! decodeValue (spec, values.getProperty (key, {}), params))
            return fail ("invalid parameter " + juce::String (spec.label) + ".");
    }

    if (id == "l-system")
        for (const auto* key : graftKeys)
        {
            const auto body = juce::String (params.at (key).text).trim();
            if (body.startsWith ("score:") && ! guerrero::generator::LSystemGenerator::inspectScoreGraft (body.toStdString()).tones)
                return fail ("invalid score graft in slot " + juce::String (key).getLastCharacters (1) + ".");
        }

    guerrero::generator::GeneratorParams companion, suspended;
    if (id == "fractal-scape" && (root.hasProperty ("linkedMatrix") || root.hasProperty ("suspendedMatrices")))
    {
        const auto& activeMode = params.at ("mode").text;
        const auto archived = root["suspendedMatrices"];
        const bool hasSuspended = root.hasProperty ("suspendedMatrices");
        const auto linked = hasSuspended ? archived["companion"] : root["linkedMatrix"];
        const auto parked = archived["active"];
        const auto linkedMode = linked["mode"].toString().toStdString();
        if (hasSuspended
            ? root.hasProperty ("linkedMatrix") || isPairedFractalMode (activeMode)
                || ! areLinkedFractals (parked["mode"].toString().toStdString(), linkedMode)
            : ! areLinkedFractals (activeMode, linkedMode))
            return fail ("invalid linked work matrix modes.");
        const auto viewportKeys = FractalViewport {}.parameters();
        const auto decodeMatrix = [&] (const juce::var& matrix, auto& viewport) -> juce::String
        {
            if (! matrix.isObject() || (size_t) matrix.getDynamicObject()->getProperties().size() != viewportKeys.size())
                return "invalid linked work matrix.";
            for (const auto& spec : descriptor.params)
                if (viewportKeys.count (spec.key) != 0
                    && ! decodeValue (spec, matrix.getProperty (juce::Identifier (spec.key), {}), viewport))
                    return "invalid linked matrix parameter " + juce::String (spec.label) + ".";
            auto matrixParams = params;
            for (const auto& [key, value] : viewport)
                matrixParams.insert_or_assign (key, value);
            const auto candidate = registry.run (id, matrixParams, (std::uint64_t) (juce::int64) seed);
            if (candidate.fractalMatrix.cells.empty())
                return "linked work matrix could not be rebuilt. " + juce::String (candidate.error);
            return {};
        };
        if (const auto error = decodeMatrix (linked, companion); error.isNotEmpty())
            return fail (error);
        if (hasSuspended)
            if (const auto error = decodeMatrix (parked, suspended); error.isNotEmpty())
                return fail (error);
    }

    std::unique_ptr<juce::TemporaryFile> restoredImage;
    if (id == "image-contours")
    {
        auto& path = params.at ("path");
        if (! path.text.empty())
            return fail ("a portable image recipe uses an embedded image.");
        if (root.hasProperty ("imagePgm"))
        {
            juce::MemoryOutputStream bytes;
            guerrero::image::PgmImage pgm;
            std::string error;
            const auto payload = root["imagePgm"];
            if (! payload.isString()
                || ! juce::Base64::convertFromBase64 (bytes, payload.toString())
                || ! guerrero::image::parsePgm (static_cast<const std::uint8_t*> (bytes.getData()),
                                               bytes.getDataSize(), pgm, error))
                return fail ("invalid embedded image.");

            restoredImage = std::make_unique<juce::TemporaryFile> (".pgm");
            const auto& source = restoredImage->getFile();
            if (! source.replaceWithData (bytes.getData(), bytes.getDataSize()))
                return fail ("could not restore the embedded image.");
            path.text = source.getFullPathName().toStdString();
        }
    }
    if (id == "image-contours" || id == "brownian-3d" || id == "cantor-set" || id == "bezier-contour")
    {
        const auto candidate = registry.run (id, params, static_cast<std::uint64_t> ((juce::int64) seed));
        if (! candidate.success)
            return fail (juce::String (candidate.error));
    }

    const juce::ScopedValueSetter<bool> guard (suppressPreview, true);
    for (const auto& spec : descriptor.params)
    {
        const auto& key = spec.key;
        const auto& param = params.at (key);
        switch (param.kind)
        {
            case Kind::Number:  setParameterNumber (key, param.number, false); break;
            case Kind::Integer: setParameterNumber (key, (double) param.integer, false); break;
            case Kind::Boolean: setParameterBoolean (key, param.boolean, false); break;
            case Kind::Text:
                if (! spec.choices.empty())
                    setParameterChoice (key, juce::String (param.text), false);
                else if (spec.isList)
                    setParameterList (key, splitListItems (juce::String (param.text), spec.listSeparator), false);
                else
                    setParameterText (key, juce::String (param.text), false);
                break;
        }
    }
    seedField.setValue ((double) seed);
    if (id == "fractal-scape")
    {
        linkedFractalViewport = std::move (companion);
        suspendedFractalViewport = std::move (suspended);
        fractalCloudScanOrder = savedCloudOrder;
    }
    if (id == "image-contours")
    {
        territoryHistory.clear();
        recipeImage = std::move (restoredImage);
    }
    refreshPreviewNow();
    status.setText ("Loaded " + file.getFileName() + ". " + status.getText(), juce::dontSendNotification);
    return true;
}

void GeneratorLabPanel::showMosaicMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Add current tile to mosaic");
    menu.addItem (2, "Add to mosaic with colour...");
    menu.addItem (3, "See mosaic", ! mosaic.events.empty());
    menu.addItem (4, "Delete mosaic", ! mosaic.events.empty());
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&mosaicButton),
        [safe] (int item)
        {
            if (safe == nullptr || safe->selectedId() != "fractal-scape")
                return;
            if (item == 1) safe->addToMosaic (std::nullopt);
            if (item == 2) safe->chooseMosaicColour();
            if (item == 3) safe->seeMosaic();
            if (item == 4) safe->clearMosaic();
        });
}

void GeneratorLabPanel::chooseMosaicColour()
{
    auto* alert = new juce::AlertWindow ("Mosaic colour", "Enter a material ID from 0 to 255.",
                                        juce::MessageBoxIconType::NoIcon, this);
    alert->addTextEditor ("colour", "1", "Material ID");
    alert->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    const auto safe = juce::Component::SafePointer<GeneratorLabPanel> (this);
    const auto dialog = juce::Component::SafePointer<juce::AlertWindow> (alert);
    alert->enterModalState (true, juce::ModalCallbackFunction::create ([safe, dialog] (int item)
    {
        if (item != 1 || safe == nullptr || dialog == nullptr)
            return;
        const auto text = dialog->getTextEditorContents ("colour").trim().toStdString();
        guerrero::MaterialId colour = 0;
        const auto* end = text.data() + text.size();
        const auto parsed = std::from_chars (text.data(), end, colour);
        if (parsed.ec != std::errc{} || parsed.ptr != end || colour > 255)
        {
            safe->status.setText ("Enter a mosaic material ID from 0 to 255.",
                                  juce::dontSendNotification);
            return;
        }
        safe->addToMosaic (colour);
    }), true);
}

bool GeneratorLabPanel::addToMosaic (std::optional<guerrero::MaterialId> colour)
{
    if (selectedId() != "fractal-scape")
        return false;
    if (previewScheduler.isPending())
        refreshPreviewNow();
    const auto& tile = previewResult.material.events;
    if (! previewValid || tile.empty())
    {
        status.setText ("Generate a valid 2D fractal score preview first.",
                        juce::dontSendNotification);
        return false;
    }
    const auto error = appendMosaicTile (tile, previewResult.provenance, colour, previewMaterialOverride);
    if (error.isNotEmpty())
        status.setText (error, juce::dontSendNotification);
    return error.isEmpty();
}

juce::String GeneratorLabPanel::appendMosaicTile (const std::vector<guerrero::MusicalEvent>& tile,
                                                  const guerrero::generator::GeneratorProvenance& recipe,
                                                  std::optional<guerrero::MaterialId> colour,
                                                  std::optional<guerrero::MaterialId> sourceOverride)
{
    if (tile.size() > guerrero::limits::kMaxEventsPerComposition - mosaic.events.size())
    {
        return "This tile would exceed the mosaic event limit.";
    }
    for (auto event : tile)
    {
        event.id = mosaic.events.size() + 1;
        if (colour)
            event.materialId = *colour;
        mosaic.events.push_back (std::move (event));
    }
    mosaicTiles.push_back ({recipe, tile.size(), colour ? colour : sourceOverride});
    status.setText ("Added " + juce::String ((int) tile.size()) + " events to the mosaic.",
                    juce::dontSendNotification);
    if (showingMosaic)
        notifyPreviewChanged();
    return {};
}

bool GeneratorLabPanel::seeMosaic()
{
    if (selectedId() != "fractal-scape" || mosaic.events.empty())
        return false;
    if (previewScheduler.isPending())
        refreshPreviewNow();
    showingMosaic = true;
    previewActive = true;
    status.setText ("Mosaic preview: " + juce::String ((int) mosaic.events.size()) + " events.",
                    juce::dontSendNotification);
    notifyPreviewChanged();
    return true;
}

void GeneratorLabPanel::clearMosaic()
{
    leaveMosaic();
    mosaic.events.clear();
    mosaicTiles.clear();
    status.setText ("Mosaic deleted.", juce::dontSendNotification);
}

void GeneratorLabPanel::leaveMosaic()
{
    if (showingMosaic)
    {
        showingMosaic = false;
        previewActive = previewResult.success;
        notifyPreviewChanged();
    }
}

namespace
{
bool isPolygonCloud (const guerrero::generator::GeneratorResult& result)
{
    const auto& params = result.provenance.params;
    const auto mode = params.find ("mode");
    return mode != params.end() && mode->second.text == "point-cloud";
}
}

void GeneratorLabPanel::chooseObjectFile()
{
    if (previewScheduler.isPending())
        refreshPreviewNow();
    if (! previewValid || previewResult.material.objectPoints.empty())
    {
        status.setText ("Generate a valid 3D object before saving.",
                        juce::dontSendNotification);
        return;
    }
    const auto id = selectedId();
    const auto name = id == "l-system" ? "l-system"
                    : id == "chaos-game" ? (isPolygonCloud (previewResult) ? "chaos-polygon" : "ifs")
                    : id == "brownian-3d" ? "brownian"
                    : id == "image-contours" ? "image-contours" : "mandelbulb";
    const auto& material = previewResult.material;
    const bool tagged = ! material.objectVoices.empty() || ! material.objectMaterials.empty();
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    fileChooser = std::make_unique<juce::FileChooser> (
        "Save the 3D object", folder.getChildFile (juce::String (name) + (tagged ? ".station3d" : ".obj")), cloudFileTypes);
    const juce::Component::SafePointer<GeneratorLabPanel> safe (this);
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode
                                  | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, cloud = material] (const juce::FileChooser& chooser)
        {
            const auto file = chooser.getResult();
            if (safe != nullptr && file != juce::File())
                safe->saveObject (file, cloud);
        });
}

bool GeneratorLabPanel::openObject()
{
    if (previewScheduler.isPending())
        refreshPreviewNow();
    const auto& points = previewResult.material.objectPoints;
    if (! previewValid || points.empty() || ! onObjectOpened)
    {
        status.setText ("Generate a valid object to open in the 3D Station.", juce::dontSendNotification);
        return false;
    }
    const auto id = selectedId();
    onObjectOpened (previewResult.material, id == "l-system" ? "L-system"
                          : id == "chaos-game" ? (isPolygonCloud (previewResult) ? "Chaos polygon" : "I.F.S. object")
                          : id == "brownian-3d" ? "3D Brownian"
                          : id == "image-contours" ? "Image contours" : "Mandelbulb");
    return true;
}

bool GeneratorLabPanel::saveObject (const juce::File& file)
{
    if (previewScheduler.isPending())
        refreshPreviewNow();
    const auto& points = previewResult.material.objectPoints;
    if (! previewValid || points.empty())
    {
        status.setText ("The current preview has no valid 3D object.",
                        juce::dontSendNotification);
        return false;
    }
    return saveObject (file, previewResult.material);
}

bool GeneratorLabPanel::saveObject (const juce::File& file, const guerrero::generator::GeneratedMaterial& cloud)
{
    const auto& points = cloud.objectPoints;
    const auto error = writePointCloud (file, cloud);
    status.setText (error.isEmpty() ? "Saved " + juce::String ((int) points.size()) + " points to " + file.getFileName()
                                    : error,
                    juce::dontSendNotification);
    return error.isEmpty();
}

void GeneratorLabPanel::cancelPreview()
{
    previewScheduler.cancel();
    previewActive = false;
    showingMosaic = false;
    previewValid = false;
    previewResult = {};
    storedReplayEvents.clear();
    status.setText ("Preview cancelled.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::clearPreview()
{
    previewScheduler.cancel();
    previewGraftSlot.reset();
    previewActive = false;
    showingMosaic = false;
    previewValid = false;
    previewResult = {};
    storedReplayEvents.clear();
    status.setText ("Preview cleared.", juce::dontSendNotification);
    notifyPreviewChanged();
}

void GeneratorLabPanel::showSavedGenerations()
{
    if (composition == nullptr || composition->generatorPassages.empty())
        return;
    juce::PopupMenu menu;
    const auto* activeDocument = composition;
    for (std::size_t i = 0; i < composition->generatorPassages.size(); ++i)
    {
        const auto& passage = composition->generatorPassages[i];
        juce::PopupMenu options;
        options.addItem ((int) (i * 2 + 1), "Replay original");
        options.addItem ((int) (i * 2 + 2), "Generate with current Seed");
        menu.addSubMenu (juce::String (passage.recipe.generatorId)
                         + " · beat " + juce::String (passage.startBeat.toDouble(), 3)
                         + " · " + juce::String (passage.eventCount) + " events", options);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&replayButton),
        [safe = juce::Component::SafePointer<GeneratorLabPanel> (this), activeDocument] (int item)
        {
            if (safe == nullptr || safe->composition != activeDocument || item <= 0)
                return;
            const auto index = (std::size_t) ((item - 1) / 2);
            if (item % 2 == 1)
                safe->replayPassage (index);
            else
                safe->regeneratePassage (index);
        });
}

bool GeneratorLabPanel::replayPassage (std::size_t index)
{
    if (composition == nullptr || index >= composition->generatorPassages.size())
        return false;
    auto result = guerrero::generator::replayPassage (registry, composition->generatorPassages[index]);
    if (! result.success)
    {
        status.setText ("Replay refused: " + juce::String (result.error), juce::dontSendNotification);
        return false;
    }
    auto storedEvents = result.material.events;
    if (prepareReplayTiming)
    {
        const auto error = prepareReplayTiming (result.material.events);
        if (error.isNotEmpty())
        {
            status.setText ("Replay refused: " + error, juce::dontSendNotification);
            return false;
        }
    }
    previewScheduler.cancel();
    showingMosaic = false;
    previewGraftSlot.reset();
    previewResult = std::move (result);
    storedReplayEvents = std::move (storedEvents);
    previewActive = true;
    previewValid = false;
    status.setText ("Replayed " + juce::String ((int) previewResult.material.events.size())
                        + " original events from " + juce::String (previewResult.provenance.generatorId) + ".",
                    juce::dontSendNotification);
    notifyPreviewChanged();
    return true;
}

bool GeneratorLabPanel::regeneratePassage (std::size_t index)
{
    if (composition == nullptr || index >= composition->generatorPassages.size())
        return false;
    const auto& passage = composition->generatorPassages[index];
    const auto& recipe = passage.recipe;
    const auto* generator = registry.find (recipe.generatorId);
    if (! seedField.commit() || generator == nullptr || generator->version() != recipe.generatorVersion
        || guerrero::generator::hashRecipe (recipe) != passage.recipeHash)
    {
        status.setText ("Generation refused: check the Seed field and saved recipe version.",
                        juce::dontSendNotification);
        return false;
    }
    const auto seed = (std::uint64_t) std::llround (seedField.getValue());
    auto result = registry.run (recipe.generatorId, recipe.params, seed);
    if (! result.success || result.material.events.empty())
    {
        status.setText ("Generation refused: " + juce::String (result.error.empty()
                           ? "the recipe produced no score events" : result.error),
                        juce::dontSendNotification);
        return false;
    }
    previewMaterialOverride = passage.materialOverride;
    if (previewMaterialOverride)
        for (auto& event : result.material.events)
            event.materialId = *previewMaterialOverride;
    previewScheduler.cancel();
    showingMosaic = false;
    previewGraftSlot.reset();
    previewResult = std::move (result);
    storedReplayEvents.clear();
    previewActive = true;
    previewValid = true;
    status.setText ("Preview: " + juce::String (recipe.generatorId)
                        + " with seed " + juce::String (std::to_string (seed)) + ".",
                    juce::dontSendNotification);
    notifyPreviewChanged();
    return true;
}

void GeneratorLabPanel::copyScorePreviewForPaste (const juce::String& name, const char* mode)
{
    if (! onCopyForPaste)
        return;
    if (previewScheduler.isPending())
        refreshPreviewNow();
    const auto& recipe = previewResult.provenance;
    const auto selectedMode = recipe.params.find ("mode");
    if (! previewActive || ! previewValid || previewGraftSlot
        || recipe.generatorId != selectedId() || previewResult.material.events.empty()
        || (mode != nullptr && (selectedMode == recipe.params.end() || selectedMode->second.text != mode)))
    {
        status.setText ("Generate a valid " + name + " score preview before copying.",
                        juce::dontSendNotification);
        return;
    }

    onCopyForPaste (previewResult.material.events, name + " passage");
    status.setText ("Copied the " + name + " passage. Choose a voice and slot, then Paste.",
                    juce::dontSendNotification);
}

void GeneratorLabPanel::sendToDocument()
{
    if (previewScheduler.isPending())
        refreshPreviewNow();
    if (previewActive && previewGraftSlot)
    {
        status.setText ("Refresh the full grammar preview before sending it to the score.",
                        juce::dontSendNotification);
        return;
    }
    if (! showingMosaic && previewValid && ! previewResult.material.objectPoints.empty())
    {
        status.setText ("Open the 3D object in the 3D Station to map it to score events.",
                        juce::dontSendNotification);
        return;
    }
    if (! previewActive || (! showingMosaic && ! previewValid) || composition == nullptr)
    {
        status.setText (composition == nullptr
                            ? juce::String ("Run a preview with a document loaded first.")
                            : juce::String ("Preview refused: fix the parameters before sending."),
                        juce::dontSendNotification);
        return;
    }

    const auto error = appendGeneratedEvents (showingMosaic ? mosaic.events : previewResult.material.events,
                                              showingMosaic ? "Send Fractal Scape mosaic"
                                                           : "Generate " + juce::String (previewResult.provenance.generatorId),
                                              showingMosaic ? nullptr : &previewResult.provenance,
                                              previewMaterialOverride);
    if (error.isNotEmpty())
        status.setText (error, juce::dontSendNotification);
}

juce::String GeneratorLabPanel::appendGeneratedEvents (const std::vector<guerrero::MusicalEvent>& events,
                                                       const juce::String& editName,
                                                       const guerrero::generator::GeneratorProvenance* recipe,
                                                       std::optional<guerrero::MaterialId> materialOverride)
{
    if (composition == nullptr || events.empty())
        return "Load a document and generate events before sending.";
    auto lastId = guerrero::EventId {0};
    for (const auto& event : composition->events)
        lastId = std::max (lastId, event.id);
    for (const auto& event : composition->secondLayer)
        lastId = std::max (lastId, event.id);
    for (const auto& passage : composition->generatorPassages)
        lastId = std::max (lastId, passage.firstEventId + (passage.eventCount - 1));
    const auto newRecords = recipe != nullptr ? std::size_t {1} : mosaicTiles.size();
    if (newRecords > guerrero::limits::kMaxGeneratorPassages - composition->generatorPassages.size())
        return "Sending would exceed the score's saved generator limit.";
    const auto limit = guerrero::limits::kMaxEventsPerComposition;
    if (composition->events.size() > limit || events.size() > limit - composition->events.size()
        || events.size() > std::numeric_limits<guerrero::EventId>::max() - lastId)
        return "Sending would exceed the score's event limit or available IDs.";
    auto added = events;
    for (auto& event : added)
        event.id = ++lastId;
    if (prepareScoreTiming)
        if (const auto error = prepareScoreTiming (added); error.isNotEmpty())
            return "Send refused: " + error;
    if (recipe != nullptr)
    {
        composition->generatorPassages.push_back (
            guerrero::generator::describePassage (*recipe, added, 0, added.size(), materialOverride, &events));
    }
    else
    {
        std::size_t offset = 0;
        for (const auto& tile : mosaicTiles)
        {
            composition->generatorPassages.push_back (
                guerrero::generator::describePassage (tile.recipe, added, offset, tile.count, tile.colour, &events));
            offset += tile.count;
        }
    }
    composition->events.insert (composition->events.end(),
                                std::make_move_iterator (added.begin()), std::make_move_iterator (added.end()));

    // The preview has been applied: clear it so the pink outline does not
    // stay on the score as a misleading duplicate of the document events.
    previewActive = false;
    showingMosaic = false;
    previewValid = false;
    previewResult = {};
    storedReplayEvents.clear();
    status.setText ("Added " + juce::String ((int) added.size()) + " events to the document.",
                    juce::dontSendNotification);
    replayButton.setEnabled (true);
    notifyPreviewChanged();
    if (onDocumentChanged)
        onDocumentChanged (editName);
    return {};
}
