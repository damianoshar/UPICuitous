#pragma once

// W7: the Performance workspace's right-hand generator sidebar. It is a
// docked, resizable, hideable panel with a fixed generator choice, labelled
// structured parameter controls (number fields with +/- steps, fixed choices,
// a seed list), a target selection and a live preview of the generated arc(s).
// Editing controls only asks the host to recompute a preview; nothing here
// touches the page, its arcs or the undo history until Apply.

#include "Generators.h"
#include "GuerreroImport.h"
#include "MaterialInspector.h"
#include "WorkbenchControls.h"
#include "../CompositionLab/LabControls.h"

#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class GeneratorSidebar : public juce::Component
{
public:
    GeneratorSidebar()
    {
        setOpaque (true);

        title.setText ("Generator", juce::dontSendNotification);
        title.setFont (compositionlab::ui::labFont (14.0f, true));
        title.setColour (juce::Label::textColourId,
                         compositionlab::ui::labTextColour());
        title.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (title);

        hideButton.setButtonText ("Hide");
        hideButton.setTooltip ("Hide the generator sidebar");
        styleButton (hideButton);
        hideButton.onClick = [this] { if (onHide != nullptr) onHide(); };
        addAndMakeVisible (hideButton);

        generatorField.setCaptionWidth (96);
        generatorField.setOptions ({
            "Stochastic arborescence",
            "Convergent arborescence",
            "Echelon (Bourbaki)",
            "Ordinal spine + branches",
            "Guerrero: envelope + seed"
        }, 1);
        generatorField.onChange = [this]
        {
            if (suppressEvents) return;
            updateSections();
            layoutContent();
            emitChanged();
        };
        // U11: these rows carry no caption, so the picker's words have to live
        // on the combo itself for a reader to say anything but "combo box".
        generatorField.getComboBox().setTooltip (
            "Generator\nwhich family of curve the arcs are grown from");
        content.addAndMakeVisible (generatorField);

        targetField.setCaptionWidth (96);
        // U9h-d: the list is the canvas's own set, read through the edge that
        // names the tabs, and the words are the strip's words - a target called
        // "Oscillator" beside a tab called "Osc" is two names for one material,
        // and a fourth option here once silently meant there were four materials.
        {
            juce::StringArray targets;
            targets.add ("Current tab");
            for (const int m : upic::material_inspector::canvasModes())
                targets.add (juce::String (
                    upic::material_inspector::describe (m).name));
            targetField.setOptions (targets, 1);
        }
        targetField.onChange = [this] { if (! suppressEvents) emitChanged(); };
        targetField.getComboBox().setTooltip (
            "Target\nwhere the generated arcs are placed");
        content.addAndMakeVisible (targetField);

        addNumberField ("seed", "Seed", 0.0, 9007199254740991.0, 1.0, 0);
        addNumberField ("t0", "Time start (s)", 0.0, 3600.0, 0.1, 2);
        addNumberField ("t1", "Time end (s)", 0.02, 3600.0, 0.1, 2);
        addNumberField ("f0", "Freq low (Hz)", 20.0, 12000.0, 1.0, 0);
        addNumberField ("f1", "Freq high (Hz)", 20.0, 12000.0, 1.0, 0);

        // Guerrero envelope + seed structured recipe fields.
        addNumberField ("g.lowerRough", "Lower rough", 0.0, 8.0, 0.05, 2);
        addNumberField ("g.lowerDepth", "Lower depth", 0.0, 30.0, 1.0, 0);
        addNumberField ("g.lowerLo", "Lower low (Hz)", 1.0, 100000.0, 1.0, 0);
        addNumberField ("g.lowerHi", "Lower high (Hz)", 1.0, 100000.0, 1.0, 0);
        addNumberField ("g.lowerT0", "Lower start (s)", 0.0, 3600.0, 0.1, 2);
        addNumberField ("g.lowerT1", "Lower end (s)", 0.02, 3600.0, 0.1, 2);
        addNumberField ("g.upperRough", "Upper rough", 0.0, 8.0, 0.05, 2);
        addNumberField ("g.upperDepth", "Upper depth", 0.0, 30.0, 1.0, 0);
        addNumberField ("g.upperLo", "Upper low (Hz)", 1.0, 100000.0, 1.0, 0);
        addNumberField ("g.upperHi", "Upper high (Hz)", 1.0, 100000.0, 1.0, 0);
        addNumberField ("g.upperT0", "Upper start (s)", 0.0, 3600.0, 0.1, 2);
        addNumberField ("g.upperT1", "Upper end (s)", 0.02, 3600.0, 0.1, 2);
        addNumberField ("g.seedRough", "Seed rough", 0.0, 8.0, 0.05, 2);
        addNumberField ("g.seedDepth", "Seed depth", 0.0, 30.0, 1.0, 0);

        seedsField.setCaption ("Seeds (lower, upper, curve)");
        seedsField.setAllowDuplicates (true);
        seedsField.setInputRestrictions (16, "0123456789");
        // U11: the field hands its tooltip to every control inside it, which is
        // how the reader gets past "combo box" for the box's entry row.
        seedsField.setTooltip ("Seeds\none number per row; each seed grows its own version");
        seedsField.setValidator ([] (const juce::String& text)
        {
            if (text.isEmpty() || ! text.containsOnly ("0123456789"))
                return juce::String ("A seed must be a whole number.");
            if (text.length() > 16
                || text.getLargeIntValue() > (juce::int64) 9007199254740991LL)
                return juce::String ("A seed must be at most 9007199254740991.");
            return juce::String();
        });
        seedsField.onItemsChanged = [this]
        {
            if (! suppressEvents) emitChanged();
        };
        content.addAndMakeVisible (seedsField);

        addNumberField ("g.bpm", "Tempo (BPM)", 1.0, 1000.0, 1.0, 2);
        addNumberField ("g.maxPoints", "Max points", 2.0, 100000.0, 1.0, 0);

        freqPolicyField.setCaptionWidth (96);
        freqPolicyField.setOptions ({
            "Reject out of range", "Compress into range"
        }, 2);
        freqPolicyField.onChange = [this] { if (! suppressEvents) emitChanged(); };
        freqPolicyField.getComboBox().setTooltip (
            "Frequency policy\nwhat to do with a point outside the band");
        content.addAndMakeVisible (freqPolicyField);

        ptsPolicyField.setCaptionWidth (96);
        ptsPolicyField.setOptions ({
            "Reject over limit", "Downsample to limit"
        }, 2);
        ptsPolicyField.onChange = [this] { if (! suppressEvents) emitChanged(); };
        ptsPolicyField.getComboBox().setTooltip (
            "Point policy\nwhat to do when an arc wants more points than the limit");
        content.addAndMakeVisible (ptsPolicyField);

        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        applyButton.setButtonText ("Apply");
        applyButton.setTooltip ("Insert the previewed arc(s) as one undoable edit");
        styleButton (applyButton);
        applyButton.onClick = [this] { if (onApply != nullptr) onApply(); };
        addAndMakeVisible (applyButton);

        resetButton.setButtonText ("Reset");
        resetButton.setTooltip ("Restore this generator's defaults");
        styleButton (resetButton);
        resetButton.onClick = [this] { resetToDefaults(); emitChanged(); };
        addAndMakeVisible (resetButton);

        clearButton.setButtonText ("Clear preview");
        clearButton.setTooltip ("Remove the preview ghost from the score");
        styleButton (clearButton);
        clearButton.onClick = [this]
        {
            previewText.clear();
            previewIsError = false;
            if (onClear != nullptr) onClear();
        };
        addAndMakeVisible (clearButton);

        status.setFont (compositionlab::ui::labFont (11.0f));
        status.setColour (juce::Label::textColourId,
                          compositionlab::ui::labDimTextColour());
        status.setJustificationType (juce::Justification::topLeft);
        status.setMinimumHorizontalScale (0.75f);
        addAndMakeVisible (status);

        resetToDefaults();
        updateSections();
    }

    std::function<void()> onChanged;
    std::function<void()> onApply;
    std::function<void()> onClear;
    std::function<void()> onHide;

    int selectedKind() const
    {
        return juce::jlimit (0, 4, generatorField.getSelectedId() - 1);
    }

    // -1 = the current drawing tab; otherwise the mode the selected option names.
    // The ids are positions in the edge's table, not modes: subtracting 2 used to
    // work while there were three materials, and past that it would hand back 4 -
    // which is GENDYN on a host voice and no arc at all - for the fifth option.
    int targetMode() const
    {
        const int id = targetField.getSelectedId();
        if (id <= 1) return -1;
        const auto& modes = upic::material_inspector::canvasModes();
        const int i = id - 2;
        return i < (int) modes.size() ? modes[(size_t) i] : -1;
    }

    void setKind (int kind, bool notify = false)
    {
        suppressEvents = true;
        generatorField.setSelectedId (juce::jlimit (1, 5, kind + 1), false);
        for (auto& entry : fields)
            if (entry.field->hasValidationError())
                entry.field->setValue (entry.field->getValue(), false);
        suppressEvents = false;
        updateSections();
        layoutContent();
        if (notify) emitChanged();
    }

    void setPageDuration (double seconds)
    {
        pageDurationSeconds = seconds > 0.0 ? seconds : 30.0;
        if (! pageDefaultsApplied)
        {
            pageDefaultsApplied = true;
            const double fallback = juce::jlimit (0.2, 3600.0,
                                                  pageDurationSeconds * 0.92);
            if (auto* f = findField ("t1")) f->setValue (fallback, false);
        }
    }

    void setPreviewStatus (const juce::String& text, bool error = false)
    {
        previewText = text;
        previewIsError = error;
        status.setText (text, juce::dontSendNotification);
        status.setTooltip (text);
        status.setColour (juce::Label::textColourId,
                          error ? compositionlab::ui::labErrorColour()
                                : compositionlab::ui::labDimTextColour());
    }

    juce::String previewStatusText() const { return previewText; }

    void resetToDefaults()
    {
        const int keepKind = selectedKind();
        suppressEvents = true;
        generatorField.setSelectedId (keepKind + 1, false);
        targetField.setSelectedId (1, false);
        setFieldValue ("seed", (double) upic::generatorDefaultSeed);
        setFieldValue ("t0", 0.0);
        const double fallback = juce::jlimit (0.2, 3600.0,
                                              pageDurationSeconds * 0.92);
        setFieldValue ("t1", fallback);
        setFieldValue ("f0", 90.0);
        setFieldValue ("f1", 4000.0);

        setFieldValue ("g.lowerRough", 0.35);
        setFieldValue ("g.lowerDepth", 7.0);
        setFieldValue ("g.lowerLo", 110.0);
        setFieldValue ("g.lowerHi", 880.0);
        setFieldValue ("g.lowerT0", 0.0);
        setFieldValue ("g.lowerT1", 16.0);
        setFieldValue ("g.upperRough", 0.35);
        setFieldValue ("g.upperDepth", 7.0);
        setFieldValue ("g.upperLo", 880.0);
        setFieldValue ("g.upperHi", 1760.0);
        setFieldValue ("g.upperT0", 0.0);
        setFieldValue ("g.upperT1", 16.0);
        setFieldValue ("g.seedRough", 0.55);
        setFieldValue ("g.seedDepth", 7.0);
        seedsField.setItems ({ "20261118", "20261119", "20261120" });
        setFieldValue ("g.bpm", 120.0);
        setFieldValue ("g.maxPoints", 1000.0);
        freqPolicyField.setSelectedId (2, false);
        ptsPolicyField.setSelectedId (2, false);
        previewText.clear();
        previewIsError = false;
        status.setText ({}, juce::dontSendNotification);
        status.setTooltip ({});
        suppressEvents = false;
        updateSections();
        layoutContent();
    }

    // --- structured value collection/validation ---------------------------
    bool collectProcedural (upic::GenParams& params, std::uint64_t& seed,
                            juce::String& error) const
    {
        error.clear();
        if (! checkFields (error)) return false;
        const auto* f0 = findField ("f0");
        const auto* f1 = findField ("f1");
        const auto* t0 = findField ("t0");
        const auto* t1 = findField ("t1");
        const auto* fs = findField ("seed");
        if (f0 == nullptr || f1 == nullptr || t0 == nullptr || t1 == nullptr
            || fs == nullptr)
        {
            error = "generator parameters are unavailable";
            return false;
        }
        if (f1->getValue() <= f0->getValue())
        {
            error = "Freq high must be greater than Freq low.";
            return false;
        }
        if (t1->getValue() - t0->getValue() < 0.2 - 1e-9)
        {
            error = "Time end must be at least 0.2 s after Time start.";
            return false;
        }
        params.t0 = t0->getValue();
        params.t1 = t1->getValue();
        params.f0 = f0->getValue();
        params.f1 = f1->getValue();
        if (! upic::gen::usable (params))
        {
            error = "These generator bounds are not usable.";
            return false;
        }
        const auto s = fs->getValue();
        if (! (s >= 0.0) || s > 9007199254740991.0
            || std::abs (s - std::round (s)) > 1e-6)
        {
            error = "Seed must be a whole number.";
            return false;
        }
        seed = (std::uint64_t) std::llround (s);
        return true;
    }

    bool collectRecipe (upic::GuerreroRecipe& recipe, juce::String& error) const
    {
        error.clear();
        if (! checkFields (error)) return false;
        recipe = upic::GuerreroRecipe();
        recipe.generatorVersion = 1;
        recipe.generator = 0;

        recipe.lower.roughness = valueOr ("g.lowerRough", 0.35);
        recipe.lower.depth = (int) std::llround (valueOr ("g.lowerDepth", 7.0));
        recipe.lower.freqLo = valueOr ("g.lowerLo", 110.0);
        recipe.lower.freqHi = valueOr ("g.lowerHi", 880.0);
        recipe.lower.timeStart = valueOr ("g.lowerT0", 0.0);
        recipe.lower.timeEnd = valueOr ("g.lowerT1", 16.0);
        recipe.upper.roughness = valueOr ("g.upperRough", 0.35);
        recipe.upper.depth = (int) std::llround (valueOr ("g.upperDepth", 7.0));
        recipe.upper.freqLo = valueOr ("g.upperLo", 880.0);
        recipe.upper.freqHi = valueOr ("g.upperHi", 1760.0);
        recipe.upper.timeStart = valueOr ("g.upperT0", 0.0);
        recipe.upper.timeEnd = valueOr ("g.upperT1", 16.0);
        recipe.seed.roughness = valueOr ("g.seedRough", 0.55);
        recipe.seed.depth = (int) std::llround (valueOr ("g.seedDepth", 7.0));

        const auto seeds = seedsField.getItems();
        if (seeds.size() != 3)
        {
            error = "Seeds needs exactly three entries (lower, upper, curve).";
            return false;
        }
        std::uint64_t parsed[3] { 0, 0, 0 };
        for (int i = 0; i < 3; ++i)
        {
            const auto text = seeds[i].trim();
            if (text.isEmpty() || ! text.containsOnly ("0123456789")
                || text.length() > 16
                || text.getLargeIntValue() > (juce::int64) 9007199254740991LL)
            {
                error = "Seed entries must be whole numbers at most 9007199254740991.";
                return false;
            }
            parsed[i] = (std::uint64_t) text.getLargeIntValue();
        }
        recipe.lowerSeed = parsed[0];
        recipe.upperSeed = parsed[1];
        recipe.seedSeed = parsed[2];

        recipe.bpm = valueOr ("g.bpm", 120.0);
        recipe.maxPoints = (int) std::llround (valueOr ("g.maxPoints", 1000.0));
        recipe.frequencyPolicy = freqPolicyField.getSelectedId() == 2
            ? upic::GuerreroOutOfRange::Compress
            : upic::GuerreroOutOfRange::Reject;
        recipe.pointsPolicy = ptsPolicyField.getSelectedId() == 2
            ? upic::GuerreroPointPolicy::Downsample
            : upic::GuerreroPointPolicy::Reject;

        if (recipe.lower.freqHi < recipe.lower.freqLo)
        {
            error = "Lower high must be at least Lower low.";
            return false;
        }
        if (recipe.upper.freqHi < recipe.upper.freqLo)
        {
            error = "Upper high must be at least Upper low.";
            return false;
        }
        if (! (recipe.lower.timeEnd > recipe.lower.timeStart))
        {
            error = "Lower end must be after Lower start.";
            return false;
        }
        if (! (recipe.upper.timeEnd > recipe.upper.timeStart))
        {
            error = "Upper end must be after Upper start.";
            return false;
        }
        if (! upic::isRecipeExecutable (recipe))
        {
            error = "The Guerrero recipe is not executable.";
            return false;
        }
        return true;
    }

    // --- test hooks --------------------------------------------------------
    void setKindForTest (int kind, bool notify = true) { setKind (kind, notify); }

    void setTargetForTest (int mode, bool notify = true)
    {
        // U9h-d: the mode is looked up in the edge's table instead of shifted into
        // an id, so a mode the canvas cannot hold lands on "Current tab" rather
        // than on whichever option happened to be last - which is what the old
        // clamp did, quietly asking for the bank and placing the arc on Live.
        const auto& modes = upic::material_inspector::canvasModes();
        int id = 1;
        for (int i = 0; i < (int) modes.size(); ++i)
            if (modes[(size_t) i] == mode) { id = 2 + i; break; }
        targetField.setSelectedId (id, false);
        if (notify) emitChanged();
    }

    // The captions the composer sees, so a row can compare them with the strip's
    // words instead of trusting that both were written from the same list.
    juce::StringArray targetOptionsForTest()
    {
        juce::StringArray texts;
        auto& combo = targetField.getComboBox();
        for (int i = 0; i < combo.getNumItems(); ++i)
            texts.add (combo.getItemText (i));
        return texts;
    }

    bool setNumberForTest (const juce::String& key, double value,
                           bool notify = true)
    {
        auto* f = findField (key);
        if (f == nullptr) return false;
        suppressEvents = ! notify;
        f->setValue (value, false);
        suppressEvents = false;
        if (notify) emitChanged();
        return true;
    }

    bool commitTextForTest (const juce::String& key, const juce::String& text)
    {
        auto* f = findField (key);
        if (f == nullptr) return false;
        return f->commitText (text);
    }

    double numberForTest (const juce::String& key) const
    {
        const auto* f = findField (key);
        return f == nullptr ? 0.0 : f->getValue();
    }

    bool fieldHasErrorForTest (const juce::String& key) const
    {
        const auto* f = findField (key);
        return f != nullptr && f->hasValidationError();
    }

    void setSeedsForTest (const juce::StringArray& items, bool notify = true)
    {
        suppressEvents = ! notify;
        seedsField.setItems (items);
        suppressEvents = false;
        if (notify) emitChanged();
    }

    juce::StringArray seedsForTest() const { return seedsField.getItems(); }
    bool addSeedForTest (const juce::String& text) { return seedsField.addItem (text); }
    bool removeSeedForTest (int row) { return seedsField.removeItemAt (row); }

    void pressApplyForTest() { if (onApply != nullptr) onApply(); }
    void pressClearForTest() { if (onClear != nullptr) onClear(); }
    void pressHideForTest() { if (onHide != nullptr) onHide(); }
    void pressResetForTest() { resetButton.onClick(); }

    // --- Component ---------------------------------------------------------
    void paint (juce::Graphics& g) override
    {
        g.fillAll (compositionlab::ui::labPanelColour());
        g.setColour (compositionlab::ui::labOutlineColour());
        g.drawVerticalLine (0, 0.0f, (float) getHeight());
        g.setColour (compositionlab::ui::labHeaderColour());
        g.fillRect (0, 0, getWidth(), headerHeight);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto header = r.removeFromTop (headerHeight).reduced (8, 4);
        hideButton.setBounds (header.removeFromRight (68));
        header.removeFromRight (6);
        title.setBounds (header);

        auto footer = r.removeFromBottom (footerHeight).reduced (8, 4);
        auto statusRow = footer.removeFromTop (42);
        status.setBounds (statusRow);
        footer.removeFromTop (4);
        const int gap = 4;
        const int bw = juce::jmax (48, (footer.getWidth() - 2 * gap) / 3);
        applyButton.setBounds (footer.removeFromLeft (bw).reduced (0, 2));
        footer.removeFromLeft (gap);
        resetButton.setBounds (footer.removeFromLeft (bw).reduced (0, 2));
        footer.removeFromLeft (gap);
        clearButton.setBounds (footer.removeFromLeft (bw).reduced (0, 2));

        viewport.setBounds (r);
        layoutContent();
    }

private:
    static constexpr int headerHeight = 42;
    static constexpr int footerHeight = 100;
    static constexpr int rowHeight = 40;
    static constexpr int rowGap = 4;
    static constexpr int listHeight = 132;

    struct NumberEntry
    {
        juce::String key;
        std::unique_ptr<compositionlab::ui::LabNumberField> field;
    };

    void styleButton (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonColourId,
                     compositionlab::ui::labFieldColour());
        b.setColour (juce::TextButton::buttonOnColourId,
                     compositionlab::ui::labSelectionColour());
        b.setColour (juce::TextButton::textColourOffId,
                     compositionlab::ui::labTextColour());
        b.setColour (juce::TextButton::textColourOnId,
                     compositionlab::ui::labTextColour());
        b.setWantsKeyboardFocus (true);
        b.setMouseClickGrabsKeyboardFocus (true);
    }

    void addNumberField (const juce::String& key, const juce::String& caption,
                         double minValue, double maxValue, double step,
                         int decimals)
    {
        auto field = std::make_unique<compositionlab::ui::LabNumberField> (
            caption, minValue, maxValue, step, decimals);
        field->setCaptionWidth (96);
        field->setLargeStepButtons (true);
        field->onValueChanged = [this] { if (! suppressEvents) emitChanged(); };
        field->onValidationError = [this] (const juce::String&)
        {
            // The field already shows its own inline message; refreshing the
            // preview here clears any stale ghost and reports the refusal in
            // the sidebar's status line.
            if (! suppressEvents) emitChanged();
        };
        content.addAndMakeVisible (*field);
        fields.push_back ({ key, std::move (field) });
    }

    compositionlab::ui::LabNumberField* findField (const juce::String& key)
    {
        for (auto& entry : fields)
            if (entry.key == key) return entry.field.get();
        return nullptr;
    }

    const compositionlab::ui::LabNumberField* findField (const juce::String& key) const
    {
        for (const auto& entry : fields)
            if (entry.key == key) return entry.field.get();
        return nullptr;
    }

    void setFieldValue (const juce::String& key, double value)
    {
        if (auto* f = findField (key)) f->setValue (value, false);
    }

    double valueOr (const juce::String& key, double fallback) const
    {
        const auto* f = findField (key);
        return f == nullptr ? fallback : f->getValue();
    }

    bool checkFields (juce::String& error) const
    {
        for (const auto& entry : fields)
        {
            if (! entry.field->isVisible())
                continue;
            if (entry.field->hasValidationError())
            {
                error = entry.field->getValidationError();
                return false;
            }
        }
        return true;
    }

    void updateSections()
    {
        const bool guerrero = selectedKind() == 4;
        generatorField.setVisible (true);
        targetField.setVisible (true);
        for (auto& entry : fields)
        {
            const bool isGuerrero = entry.key.startsWith ("g.");
            const bool isProcedural = entry.key == "seed" || entry.key == "t0"
                                      || entry.key == "t1" || entry.key == "f0"
                                      || entry.key == "f1";
            entry.field->setVisible (guerrero ? isGuerrero : isProcedural);
        }
        seedsField.setVisible (guerrero);
        freqPolicyField.setVisible (guerrero);
        ptsPolicyField.setVisible (guerrero);
    }

    void layoutContent()
    {
        const int width = juce::jmax (120, viewport.getWidth() - 14);
        int y = 4;
        auto place = [&] (juce::Component& c, int height = rowHeight)
        {
            if (! c.isVisible()) return;
            c.setBounds (4, y, juce::jmax (80, width - 8), height);
            y += height + rowGap;
        };
        place (generatorField);
        place (targetField);
        for (auto& entry : fields) place (*entry.field);
        place (seedsField, listHeight);
        place (freqPolicyField);
        place (ptsPolicyField);
        content.setSize (width, juce::jmax (y, viewport.getHeight()));
    }

    void emitChanged()
    {
        if (onChanged != nullptr) onChanged();
    }

    juce::Label title;
    juce::TextButton hideButton;
    compositionlab::ui::LabChoiceField generatorField;
    compositionlab::ui::LabChoiceField targetField;
    compositionlab::ui::LabChoiceField freqPolicyField;
    compositionlab::ui::LabChoiceField ptsPolicyField;
    compositionlab::ui::LabListField seedsField;
    std::vector<NumberEntry> fields;

    juce::Component content;
    juce::Viewport viewport;
    juce::TextButton applyButton, resetButton, clearButton;
    juce::Label status;

    juce::String previewText;
    bool previewIsError = false;
    bool suppressEvents = false;
    bool pageDefaultsApplied = false;
    double pageDurationSeconds = 30.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GeneratorSidebar)
};
