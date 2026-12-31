#pragma once

// The shared control kit for the composition laboratory and the workbench
// forms: a number field with +/- steps and validation, a fixed-width choice
// field, and a list field with Add/Remove. Header-only so the laboratory's
// static library and the Android build pick it up without new targets.

#include <JuceHeader.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace compositionlab::ui
{

inline juce::Font labFont (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold
                                                     : juce::Font::plain));
}

inline juce::Colour labTextColour() { return juce::Colour (0xffd8dbe4); }
inline juce::Colour labDimTextColour() { return juce::Colour (0xffb8bdc8); }
inline juce::Colour labPanelColour() { return juce::Colour (0xff1b1d24); }
inline juce::Colour labFieldColour() { return juce::Colour (0xff14161c); }
inline juce::Colour labOutlineColour() { return juce::Colour (0xff2a2c36); }
inline juce::Colour labSelectionColour() { return juce::Colour (0xff3a3f52); }
inline juce::Colour labErrorColour() { return juce::Colour (0xffff9a8a); }
inline juce::Colour labFocusColour() { return juce::Colour (0xff5a6a9a); }
inline juce::Colour labHeaderColour() { return juce::Colour (0xff232633); }

// The same quarter-tone note name the score and voice dashboard show:
// 72 -> "C4", 48 -> "C3", 84 -> "F#4"; quarter tones get a trailing "+".
inline juce::String quarterToneNoteName (int quarterTone)
{
    static const char* const chromatic[] = {"C", "C#", "D", "D#", "E", "F",
                                            "F#", "G", "G#", "A", "A#", "B"};
    const double midi = 60.0 + (quarterTone - 72) / 2.0;
    const int note = static_cast<int> (std::floor (midi));
    const double fraction = midi - static_cast<double> (note);
    const int pitchClass = ((note % 12) + 12) % 12;
    juce::String name = chromatic[pitchClass];
    if (fraction >= 0.25)
        name << "+";
    name << juce::String (note / 12 - 1);
    return name;
}

//==============================================================================
// W3: coalesces rapid control changes into one preview refresh. While a
// refresh is pending `onUpdating` lets the panel show "Preview updating...";
// the timer callback (or flush(), used by Apply and by the headless checks)
// runs `onPreview` once. cancel() drops a pending refresh without computing.
class LabPreviewScheduler : private juce::Timer
{
public:
    LabPreviewScheduler() = default;

    std::function<void()> onUpdating;
    std::function<void()> onPreview;

    void setDelayMs (int ms) { delayMs = juce::jmax (0, ms); }
    int getDelayMs() const { return delayMs; }

    void request()
    {
        if (onUpdating != nullptr)
            onUpdating();
        stopTimer();
        if (delayMs <= 0)
        {
            if (onPreview != nullptr)
                onPreview();
            return;
        }
        startTimer (delayMs);
    }

    void flush()
    {
        stopTimer();
        if (onPreview != nullptr)
            onPreview();
    }

    void cancel() { stopTimer(); }
    bool isPending() const { return isTimerRunning(); }

private:
    void timerCallback() override
    {
        stopTimer();
        if (onPreview != nullptr)
            onPreview();
    }

    int delayMs = 120;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabPreviewScheduler)
};

//==============================================================================
// A numeric text field with -/+ step buttons, bounds, decimals and an
// optional unit suffix. Enter or focus loss commits; Escape reverts; an
// invalid or out-of-range value is refused and flagged inline.
class LabNumberField : public juce::Component
{
public:
    LabNumberField (juce::String captionText,
                    double minimumValue,
                    double maximumValue,
                    double stepValue,
                    int decimalPlaces = 0,
                    juce::String unitText = {})
        : caption (std::move (captionText)),
          minimumValue (minimumValue),
          maximumValue (maximumValue),
          stepValue (stepValue > 0.0 ? stepValue : 1.0),
          decimals (std::max (0, decimalPlaces)),
          unit (std::move (unitText))
    {
        label.setText (caption, juce::dontSendNotification);
        label.setFont (labFont (12.0f));
        label.setColour (juce::Label::textColourId, labDimTextColour());
        label.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);

        minusButton.setButtonText ("-");
        minusButton.setTooltip ("Decrease " + caption);
        minusButton.setRepeatSpeed (400, 60);
        minusButton.onClick = [this] { stepBy (-1); };
        addAndMakeVisible (minusButton);

        plusButton.setButtonText ("+");
        plusButton.setTooltip ("Increase " + caption);
        plusButton.setRepeatSpeed (400, 60);
        plusButton.onClick = [this] { stepBy (1); };
        addAndMakeVisible (plusButton);

        editor.setFont (labFont (12.0f));
        editor.setJustification (juce::Justification::centredRight);
        editor.setColour (juce::TextEditor::backgroundColourId, labFieldColour());
        editor.setColour (juce::TextEditor::outlineColourId, labOutlineColour());
        editor.setColour (juce::TextEditor::focusedOutlineColourId,
                          juce::Colour (0xff5a6a9a));
        editor.setColour (juce::TextEditor::textColourId, labTextColour());
        editor.setInputRestrictions (24, "0123456789.-+eE");
        editor.onReturnKey = [this] { commit(); };
        editor.onFocusLost = [this] { commit(); };
        editor.onEscapeKey = [this]
        {
            editor.setText (format (value), juce::dontSendNotification);
            clearError();
            if (onValueChanged != nullptr)
                onValueChanged();
        };
        addAndMakeVisible (editor);

        unitLabel.setText (unit, juce::dontSendNotification);
        unitLabel.setFont (labFont (11.0f));
        unitLabel.setColour (juce::Label::textColourId, labDimTextColour());
        unitLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (unitLabel);

        value = juce::jlimit (minimumValue, maximumValue,
                              snapToDecimals (value));
        editor.setText (format (value), juce::dontSendNotification);
        updateUnitVisibility();
    }

    std::function<void()> onValueChanged;
    std::function<void (const juce::String&)> onValidationError;

    void setCaption (const juce::String& text)
    {
        caption = text;
        label.setText (caption, juce::dontSendNotification);
    }

    void setUnit (const juce::String& text)
    {
        unit = text;
        unitLabel.setText (unit, juce::dontSendNotification);
        updateUnitVisibility();
        resized();
    }

    void setUnitWidth (int width)
    {
        unitWidth = std::max (0, width);
        resized();
    }

    juce::String getUnit() const { return unit; }
    juce::String getCaption() const { return caption; }

    void setRange (double minimum, double maximum)
    {
        minimumValue = minimum;
        maximumValue = maximum;
        setValue (value, false);
    }

    void setStep (double newStep)
    {
        if (newStep > 0.0)
            stepValue = newStep;
    }

    void setDecimals (int newDecimals)
    {
        decimals = std::max (0, newDecimals);
        value = snapToDecimals (value);
        editor.setText (format (value), juce::dontSendNotification);
    }

    void setCaptionWidth (int width)
    {
        captionWidth = std::max (0, width);
        resized();
    }

    void setTooltip (const juce::String& text)
    {
        baseTooltip = text;
        label.setTooltip (text);
        editor.setTooltip (error.isNotEmpty() ? error : text);
        minusButton.setTooltip (text.isNotEmpty() ? text : "Decrease " + caption);
        plusButton.setTooltip (text.isNotEmpty() ? text : "Increase " + caption);
        unitLabel.setTooltip (text);
    }

    void setFieldEnabled (bool enabled)
    {
        setEnabled (enabled);
        label.setEnabled (enabled);
        editor.setEnabled (enabled);
        minusButton.setEnabled (enabled);
        plusButton.setEnabled (enabled);
        unitLabel.setEnabled (enabled);
    }

    // Larger +/- hit targets for touch/narrow sidebars. The editor keeps the
    // middle of the row; the steps grow from 18-24 px to 30-36 px wide.
    void setLargeStepButtons (bool on)
    {
        largeStepButtons = on;
        resized();
    }
    bool areStepButtonsLarge() const { return largeStepButtons; }

    // An optional field may be left empty: hasValue() is then false.
    void setOptional (bool isOptional)
    {
        optional = isOptional;
        if (! optional)
            hasValueFlag = true;
    }

    bool hasValue() const { return ! optional || hasValueFlag; }
    bool isOptional() const { return optional; }

    void clearValue (bool sendNotification = false)
    {
        const bool changed = hasValueFlag;
        hasValueFlag = false;
        clearError();
        editor.clear();
        if (sendNotification && changed && onValueChanged != nullptr)
            onValueChanged();
    }

    double getValue() const { return value; }
    juce::String getText() const { return editor.getText(); }
    bool commitText (const juce::String& text)
    {
        editor.setText (text, juce::dontSendNotification);
        return commit();
    }

    void increment() { stepBy (1); }
    void decrement() { stepBy (-1); }

    int getDecimals() const { return decimals; }
    double getStep() const { return stepValue; }
    double getMinimum() const { return minimumValue; }
    double getMaximum() const { return maximumValue; }
    bool hasValidationError() const { return error.isNotEmpty(); }
    juce::String getValidationError() const { return error; }

    void setValue (double newValue, bool sendNotification = false)
    {
        const double clamped = juce::jlimit (minimumValue, maximumValue,
                                             snapToDecimals (newValue));
        const bool changed = ! hasValueFlag || std::abs (clamped - value) > 1e-12;
        value = clamped;
        hasValueFlag = true;
        clearError();
        editor.setText (format (value), juce::dontSendNotification);
        if (sendNotification && changed && onValueChanged != nullptr)
            onValueChanged();
    }

    bool commit()
    {
        const auto text = editor.getText().trim();
        double parsed = 0.0;
        juce::String failure;
        if (text.isEmpty())
        {
            if (optional)
            {
                const bool changed = hasValueFlag;
                hasValueFlag = false;
                clearError();
                editor.clear();
                if (changed && onValueChanged != nullptr)
                    onValueChanged();
                return true;
            }
            failure = caption + " needs a number.";
        }
        else
        {
            const auto utf8 = text.toRawUTF8();
            char* end = nullptr;
            errno = 0;
            parsed = std::strtod (utf8, &end);
            if (end == utf8 || end == nullptr || *end != 0 || errno == ERANGE
                || ! std::isfinite (parsed))
                failure = caption + " is not a number.";
            else if (parsed < minimumValue - 1e-9 || parsed > maximumValue + 1e-9)
                failure = caption + " must be between "
                          + format (minimumValue) + " and " + format (maximumValue)
                          + ".";
        }

        if (failure.isNotEmpty())
        {
            setError (failure);
            if (onValidationError != nullptr)
                onValidationError (failure);
            return false;
        }

        const double next = snapToDecimals (juce::jlimit (minimumValue,
                                                          maximumValue,
                                                          parsed));
        const bool changed = ! hasValueFlag || std::abs (next - value) > 1e-12;
        value = next;
        hasValueFlag = true;
        clearError();
        editor.setText (format (value), juce::dontSendNotification);
        if (changed && onValueChanged != nullptr)
            onValueChanged();
        return true;
    }

    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromLeft (captionWidth));
        if (unit.isNotEmpty())
            unitLabel.setBounds (r.removeFromRight (unitWidth).reduced (3, 0));
        else
            unitLabel.setBounds ({});
        const int buttonWidth = largeStepButtons
                                    ? std::min (36, std::max (30, r.getWidth() / 4))
                                    : std::min (24, std::max (18, r.getWidth() / 6));
        plusButton.setBounds (r.removeFromRight (buttonWidth).reduced (1, 1));
        minusButton.setBounds (r.removeFromLeft (buttonWidth).reduced (1, 1));
        editor.setBounds (r.reduced (1, 1));
    }

    void paint (juce::Graphics&) override {}

private:
    juce::String format (double v) const
    {
        if (optional && ! hasValueFlag)
            return {};
        if (decimals <= 0)
            return juce::String (static_cast<juce::int64> (std::llround (v)));
        auto s = juce::String (v, decimals);
        if (s.containsChar ('.'))
        {
            while (s.endsWithChar ('0'))
                s = s.dropLastCharacters (1);
            if (s.endsWithChar ('.'))
                s = s.dropLastCharacters (1);
        }
        return s;
    }

    double snapToDecimals (double v) const
    {
        if (decimals <= 0)
            return std::round (v);
        const double factor = std::pow (10.0, decimals);
        return std::round (v * factor) / factor;
    }

    void stepBy (int direction)
    {
        const double base = (optional && ! hasValueFlag)
                                ? juce::jlimit (minimumValue, maximumValue, 0.0)
                                : value;
        const double next = juce::jlimit (minimumValue, maximumValue,
                                          snapToDecimals (base
                                              + (double) direction * stepValue));
        const bool changed = ! hasValueFlag || std::abs (next - value) > 1e-12;
        value = next;
        hasValueFlag = true;
        clearError();
        editor.setText (format (value), juce::dontSendNotification);
        if (changed && onValueChanged != nullptr)
            onValueChanged();
    }

    void setError (const juce::String& message)
    {
        error = message;
        editor.setColour (juce::TextEditor::textColourId, labErrorColour());
        editor.setTooltip (message);
    }

    void clearError()
    {
        if (error.isEmpty())
            return;
        error.clear();
        editor.setColour (juce::TextEditor::textColourId, labTextColour());
        editor.setTooltip (baseTooltip);
    }

    void updateUnitVisibility()
    {
        unitLabel.setVisible (unit.isNotEmpty());
    }

    juce::String caption;
    double minimumValue;
    double maximumValue;
    double stepValue;
    int decimals;
    juce::String unit;
    double value = 0.0;
    bool optional = false;
    bool hasValueFlag = true;
    juce::String error;
    juce::String baseTooltip;
    int captionWidth = 170;
    int unitWidth = 56;
    bool largeStepButtons = false;

    juce::Label label, unitLabel;
    juce::TextEditor editor;
    juce::TextButton minusButton, plusButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabNumberField)
};

//==============================================================================
// A caption plus a ComboBox whose width is measured from the longest option
// and never reflows when the selection changes.
class LabChoiceField : public juce::Component
{
public:
    explicit LabChoiceField (juce::String captionText = {})
        : caption (std::move (captionText))
    {
        label.setText (caption, juce::dontSendNotification);
        label.setFont (labFont (12.0f));
        label.setColour (juce::Label::textColourId, labDimTextColour());
        label.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (label);

        combo.setColour (juce::ComboBox::backgroundColourId, labFieldColour());
        combo.setColour (juce::ComboBox::outlineColourId, labOutlineColour());
        combo.setColour (juce::ComboBox::textColourId, labTextColour());
        combo.onChange = [this]
        {
            if (onChange != nullptr)
                onChange();
        };
        addAndMakeVisible (combo);
        label.setVisible (caption.isNotEmpty());
    }

    std::function<void()> onChange;

    void setCaption (const juce::String& text)
    {
        caption = text;
        label.setText (caption, juce::dontSendNotification);
        label.setVisible (caption.isNotEmpty());
        resized();
    }

    void clearOptions()
    {
        combo.clear (juce::dontSendNotification);
        maxOptionWidth = 0;
    }

    void addOption (const juce::String& text, int id)
    {
        combo.addItem (text, id);
        measureOption (text);
    }

    void setOptions (const juce::StringArray& texts, int selectedId = 1)
    {
        clearOptions();
        for (int i = 0; i < texts.size(); ++i)
            addOption (texts[i], i + 1);
        if (combo.getNumItems() > 0)
            combo.setSelectedId (juce::jlimit (1, combo.getNumItems(), selectedId),
                                 juce::dontSendNotification);
    }

    int getSelectedId() const { return combo.getSelectedId(); }
    juce::String getText() const { return combo.getText(); }
    juce::ComboBox& getComboBox() { return combo; }
    const juce::ComboBox& getComboBox() const { return combo; }

    void setSelectedId (int id, bool sendNotification = false)
    {
        combo.setSelectedId (id, sendNotification ? juce::sendNotificationSync
                                                  : juce::dontSendNotification);
    }

    void setSelectedText (const juce::String& text, bool sendNotification = false)
    {
        for (int i = 0; i < combo.getNumItems(); ++i)
            if (combo.getItemText (i) == text)
            {
                setSelectedId (i + 1, sendNotification);
                return;
            }
    }

    void setCaptionWidth (int width)
    {
        captionWidth = std::max (0, width);
        resized();
    }

    void setTooltip (const juce::String& text)
    {
        label.setTooltip (text);
        combo.setTooltip (text);
    }

    void setFieldEnabled (bool enabled)
    {
        setEnabled (enabled);
        label.setEnabled (enabled);
        combo.setEnabled (enabled);
    }

    int getComboPreferredWidth() const
    {
        return std::max (80, maxOptionWidth + 40);
    }

    int getPreferredWidth() const
    {
        return (caption.isNotEmpty() ? captionWidth : 0) + getComboPreferredWidth();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (caption.isNotEmpty())
            label.setBounds (r.removeFromLeft (captionWidth));
        else
            label.setBounds ({});
        combo.setBounds (r);
    }

    void paint (juce::Graphics&) override {}

private:
    void measureOption (const juce::String& text)
    {
        const int w = juce::GlyphArrangement::getStringWidthInt (labFont (12.0f),
                                                                 text);
        maxOptionWidth = std::max (maxOptionWidth, w);
    }

    juce::String caption;
    int captionWidth = 150;
    int maxOptionWidth = 0;

    juce::Label label;
    juce::ComboBox combo;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabChoiceField)
};

//==============================================================================
// A boxed list of items with an entry field (or fixed choice) and Add/Remove
// buttons. Empty means "all" to callers that pass it to a selection parser.
class LabListField : public juce::Component,
                     private juce::ListBoxModel
{
public:
    explicit LabListField (juce::String captionText = {})
        : caption (std::move (captionText))
    {
        label.setText (caption, juce::dontSendNotification);
        label.setFont (labFont (12.0f));
        label.setColour (juce::Label::textColourId, labDimTextColour());
        addAndMakeVisible (label);

        listBox.setModel (this);
        listBox.setRowHeight (20);
        listBox.setOutlineThickness (1);
        listBox.setColour (juce::ListBox::backgroundColourId, labFieldColour());
        listBox.setColour (juce::ListBox::outlineColourId, labOutlineColour());
        listBox.setColour (juce::ListBox::textColourId, labTextColour());
        addAndMakeVisible (listBox);

        entryEditor.setFont (labFont (12.0f));
        entryEditor.setColour (juce::TextEditor::backgroundColourId, labFieldColour());
        entryEditor.setColour (juce::TextEditor::outlineColourId, labOutlineColour());
        entryEditor.setColour (juce::TextEditor::textColourId, labTextColour());
        entryEditor.setInputRestrictions (32, "0123456789");
        entryEditor.onReturnKey = [this] { addCurrentEntry(); };
        addAndMakeVisible (entryEditor);

        entryChoice.setColour (juce::ComboBox::backgroundColourId, labFieldColour());
        entryChoice.setColour (juce::ComboBox::outlineColourId, labOutlineColour());
        entryChoice.setColour (juce::ComboBox::textColourId, labTextColour());
        entryChoice.setVisible (false);
        addAndMakeVisible (entryChoice);

        addButton.setButtonText ("Add");
        addButton.onClick = [this] { addCurrentEntry(); };
        addAndMakeVisible (addButton);

        removeButton.setButtonText ("Remove");
        removeButton.onClick = [this] { removeSelected(); };
        addAndMakeVisible (removeButton);

        feedback.setFont (labFont (11.0f));
        feedback.setColour (juce::Label::textColourId, labErrorColour());
        feedback.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (feedback);

        refreshRemoveButton();
    }

    std::function<void()> onItemsChanged;

    void setCaption (const juce::String& text)
    {
        caption = text;
        label.setText (caption, juce::dontSendNotification);
        resized();
    }

    void setAllowDuplicates (bool allow)
    {
        allowDuplicates = allow;
    }

    // Optional validator: returns an empty string when the item is valid.
    void setValidator (std::function<juce::String (const juce::String&)> fn)
    {
        validator = std::move (fn);
    }

    // Switches the entry row to a fixed dropdown of choices.
    void setChoices (const juce::StringArray& choices)
    {
        entryChoice.clear (juce::dontSendNotification);
        for (int i = 0; i < choices.size(); ++i)
            entryChoice.addItem (choices[i], i + 1);
        if (entryChoice.getNumItems() > 0)
            entryChoice.setSelectedId (1, juce::dontSendNotification);
        useChoices = ! choices.isEmpty();
        entryChoice.setVisible (useChoices);
        entryEditor.setVisible (! useChoices);
        resized();
    }

    void setInputRestrictions (int maxLength, const juce::String& allowed)
    {
        entryEditor.setInputRestrictions (maxLength, allowed);
    }

    // Format when the list changes. Painting a captured score should not
    // reparse or lay out a potentially large serialized graft on every frame.
    void setItemFormatter (std::function<juce::String (const juce::String&)> format)
    {
        itemFormatter = std::move (format);
        refreshLabels();
    }

    juce::String itemLabel (int index) const
    {
        return itemFormatter ? itemLabels[index] : items[index];
    }

    void setItems (const juce::StringArray& newItems)
    {
        items = newItems;
        setFeedback ({});
        refreshLabels();
        refreshRemoveButton();
        repaint();
    }

    // "all" or empty clears the list; otherwise comma-separated items.
    void setItemsFromText (const juce::String& text)
    {
        juce::StringArray parsed;
        const auto trimmed = text.trim();
        if (trimmed.isNotEmpty() && ! trimmed.equalsIgnoreCase ("all"))
        {
            juce::StringArray tokens;
            tokens.addTokens (trimmed, ",", "");
            for (const auto& token : tokens)
            {
                const auto t = token.trim();
                if (t.isNotEmpty())
                    parsed.add (t);
            }
        }
        setItems (parsed);
    }

    juce::StringArray getItems() const { return items; }

    juce::String getItemsText() const
    {
        if (items.isEmpty())
            return "all";
        return items.joinIntoString (", ");
    }

    bool getIntItems (std::vector<int>& out) const
    {
        out.clear();
        for (const auto& item : items)
        {
            const auto t = item.trim();
            if (t.isEmpty() || ! t.containsOnly ("0123456789"))
                return false;
            out.push_back (t.getIntValue());
        }
        return true;
    }

    void setTooltip (const juce::String& text)
    {
        baseTooltip = text;
        label.setTooltip (text);
        listBox.setTooltip (text);
        entryEditor.setTooltip (text);
        entryChoice.setTooltip (text);
        addButton.setTooltip (text);
        removeButton.setTooltip (text);
    }

    void setFieldEnabled (bool enabled)
    {
        setEnabled (enabled);
        label.setEnabled (enabled);
        listBox.setEnabled (enabled);
        entryEditor.setEnabled (enabled);
        entryChoice.setEnabled (enabled);
        addButton.setEnabled (enabled);
        removeButton.setEnabled (enabled && listBox.getSelectedRow() >= 0);
        feedback.setEnabled (enabled);
    }

    bool addItem (const juce::String& rawText)
    {
        const auto text = rawText.trim();
        juce::String failure;
        if (text.isEmpty())
            failure = "Type or choose an item first.";
        else if (! allowDuplicates && items.contains (text))
            failure = "\"" + text + "\" is already in the list.";
        else if (validator != nullptr)
            failure = validator (text);

        if (failure.isNotEmpty())
        {
            setFeedback (failure);
            return false;
        }

        items.add (text);
        refreshLabels();
        listBox.selectRow ((int) items.size() - 1);
        setFeedback ({});
        refreshRemoveButton();
        if (onItemsChanged != nullptr)
            onItemsChanged();
        return true;
    }

    bool addCurrentEntry()
    {
        const auto text = (useChoices ? entryChoice.getText()
                                      : entryEditor.getText()).trim();
        if (! addItem (text))
            return false;
        if (! useChoices)
            entryEditor.clear();
        return true;
    }

    bool removeItemAt (int row)
    {
        if (row < 0 || row >= (int) items.size())
            return false;
        items.remove (row);
        refreshLabels();
        if (items.isEmpty())
            listBox.deselectAllRows();
        else
            listBox.selectRow (std::min (row, (int) items.size() - 1));
        setFeedback ({});
        refreshRemoveButton();
        if (onItemsChanged != nullptr)
            onItemsChanged();
        return true;
    }

    void removeSelected()
    {
        removeItemAt (listBox.getSelectedRow());
    }

    int getNumRows() override { return (int) items.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height,
                           bool rowIsSelected) override
    {
        if (row < 0 || row >= (int) items.size())
            return;
        if (rowIsSelected)
        {
            g.setColour (labSelectionColour());
            g.fillRect (0, 0, width, height);
        }
        g.setColour (labTextColour());
        g.setFont (labFont (12.0f));
        g.drawText (itemLabel (row), 6, 0, width - 10, height,
                    juce::Justification::centredLeft, true);
    }

    void selectedRowsChanged (int) override { refreshRemoveButton(); }

    void resized() override
    {
        auto r = getLocalBounds();
        if (caption.isNotEmpty())
            label.setBounds (r.removeFromTop (16));
        else
            label.setBounds ({});
        feedback.setBounds (r.removeFromBottom (14));
        auto entryRow = r.removeFromBottom (24);
        r.removeFromTop (2);
        listBox.setBounds (r);

        removeButton.setBounds (entryRow.removeFromRight (64).reduced (1, 0));
        entryRow.removeFromRight (4);
        addButton.setBounds (entryRow.removeFromRight (46).reduced (1, 0));
        entryRow.removeFromRight (4);
        if (useChoices)
            entryChoice.setBounds (entryRow.reduced (0, 1));
        else
            entryEditor.setBounds (entryRow.reduced (0, 1));
    }

    void paint (juce::Graphics&) override {}

private:
    void setFeedback (const juce::String& text)
    {
        feedback.setText (text, juce::dontSendNotification);
        entryEditor.setColour (juce::TextEditor::textColourId,
                               text.isEmpty() ? labTextColour() : labErrorColour());
        entryEditor.setTooltip (text.isEmpty() ? baseTooltip : text);
    }

    void refreshLabels()
    {
        itemLabels.clear();
        if (itemFormatter)
            for (const auto& item : items)
                itemLabels.add (itemFormatter (item));
        listBox.updateContent();
        listBox.repaint();
    }

    void refreshRemoveButton()
    {
        removeButton.setEnabled (isEnabled() && listBox.getSelectedRow() >= 0);
    }

    juce::String caption;
    juce::String baseTooltip;
    bool allowDuplicates = false;
    bool useChoices = false;
    std::function<juce::String (const juce::String&)> validator;
    juce::StringArray items, itemLabels;
    std::function<juce::String (const juce::String&)> itemFormatter;

    juce::Label label, feedback;
    juce::ListBox listBox;
    juce::TextEditor entryEditor;
    juce::ComboBox entryChoice;
    juce::TextButton addButton, removeButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabListField)
};

} // namespace compositionlab::ui
