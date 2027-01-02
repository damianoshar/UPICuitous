#pragma once

// Structured row tables and single-value text fields for the workbench forms.
// They complete the LabControls kit (number, fixed choice, item list) with a
// header + editable rows table: every value lives in its own typed cell, rows
// are added/removed/duplicated explicitly and invalid cells are highlighted
// with the exact message instead of a raw comma/space parser field.

#include "../CompositionLab/LabControls.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace compositionlab::ui
{
    // A caption plus a single-value text field (a name or identifier, never a
    // multi-field parser string).
    class LabTextField : public juce::Component
    {
    public:
        explicit LabTextField (juce::String captionText = {},
                               juce::String placeholderText = {})
            : caption (std::move (captionText))
        {
            label.setText (caption, juce::dontSendNotification);
            label.setFont (labFont (12.0f));
            label.setColour (juce::Label::textColourId, labDimTextColour());
            label.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (label);

            editor.setFont (labFont (12.0f));
            editor.setTextToShowWhenEmpty (placeholderText, labDimTextColour());
            editor.setColour (juce::TextEditor::backgroundColourId, labFieldColour());
            editor.setColour (juce::TextEditor::outlineColourId, labOutlineColour());
            editor.setColour (juce::TextEditor::focusedOutlineColourId, labFocusColour());
            editor.setColour (juce::TextEditor::textColourId, labTextColour());
            editor.onTextChange = [this]
            {
                if (onTextChanged != nullptr)
                    onTextChanged();
            };
            addAndMakeVisible (editor);
        }

        std::function<void()> onTextChanged;

        void setCaption (const juce::String& text)
        {
            caption = text;
            label.setText (caption, juce::dontSendNotification);
            label.setVisible (caption.isNotEmpty());
            resized();
        }

        void setCaptionWidth (int width)
        {
            captionWidth = std::max (0, width);
            resized();
        }

        void setText (const juce::String& text, bool sendNotification = false)
        {
            editor.setText (text, sendNotification ? juce::sendNotificationSync
                                                   : juce::dontSendNotification);
        }

        juce::String getText() const { return editor.getText().trim(); }

        void setTooltip (const juce::String& text)
        {
            label.setTooltip (text);
            editor.setTooltip (text);
        }

        void setFieldEnabled (bool enabled)
        {
            setEnabled (enabled);
            label.setEnabled (enabled);
            editor.setEnabled (enabled);
        }

        juce::TextEditor& getEditor() { return editor; }
        const juce::TextEditor& getEditor() const { return editor; }

        void resized() override
        {
            auto r = getLocalBounds();
            if (caption.isNotEmpty())
                label.setBounds (r.removeFromLeft (captionWidth));
            else
                label.setBounds ({});
            editor.setBounds (r.reduced (2, 3));
        }

        void paint (juce::Graphics&) override {}

    private:
        juce::String caption;
        int captionWidth = 110;
        juce::Label label;
        juce::TextEditor editor;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabTextField)
    };

    //==========================================================================
    // A column schema for LabTableField. Numeric and choice columns validate
    // each cell; `optional` allows an empty last cell (e.g. knot flags).
    struct LabTableColumn
    {
        juce::String caption;
        float weight = 1.0f;
        int minWidth = 44;
        bool numeric = false;
        bool optional = false;
        juce::StringArray choices;
        juce::String defaultValue;
        std::function<juce::String (const juce::String&)> validator;

        static LabTableColumn number (const juce::String& name, float w = 1.0f,
                                      int minW = 44, bool optionalCell = false,
                                      const juce::String& defaultText = {})
        {
            LabTableColumn c;
            c.caption = name;
            c.weight = w;
            c.minWidth = minW;
            c.numeric = true;
            c.optional = optionalCell;
            c.defaultValue = defaultText;
            return c;
        }

        static LabTableColumn text (const juce::String& name, float w = 1.2f,
                                    int minW = 60, bool optionalCell = false)
        {
            LabTableColumn c;
            c.caption = name;
            c.weight = w;
            c.minWidth = minW;
            c.optional = optionalCell;
            c.defaultValue = {};
            return c;
        }

        static LabTableColumn choice (const juce::String& name,
                                      const juce::StringArray& options,
                                      float w = 1.2f, int minW = 76)
        {
            LabTableColumn c;
            c.caption = name;
            c.weight = w;
            c.minWidth = minW;
            c.choices = options;
            c.defaultValue = options.isEmpty() ? juce::String() : options[0];
            return c;
        }
    };

    class LabTableField : public juce::Component
    {
    public:
        explicit LabTableField (juce::String captionText = {},
                                juce::String buttonAddText = "Add",
                                juce::String buttonRemoveText = "Remove",
                                juce::String buttonDuplicateText = "Duplicate")
            : caption (std::move (captionText)),
              addCaption (std::move (buttonAddText)),
              removeCaption (std::move (buttonRemoveText)),
              duplicateCaption (std::move (buttonDuplicateText))
        {
            label.setText (caption, juce::dontSendNotification);
            label.setFont (labFont (12.0f));
            label.setColour (juce::Label::textColourId, labDimTextColour());
            addAndMakeVisible (label);

            viewport.setViewedComponent (&rowsComponent, false);
            viewport.setScrollBarsShown (true, true);
            addAndMakeVisible (viewport);

            addButton.setButtonText (addCaption);
            addButton.onClick = [this] { addRow(); };
            addAndMakeVisible (addButton);

            removeButton.setButtonText (removeCaption);
            removeButton.onClick = [this] { removeSelectedRow(); };
            addAndMakeVisible (removeButton);

            duplicateButton.setButtonText (duplicateCaption);
            duplicateButton.onClick = [this] { duplicateSelectedRow(); };
            addAndMakeVisible (duplicateButton);

            feedback.setFont (labFont (11.0f));
            feedback.setColour (juce::Label::textColourId, labErrorColour());
            feedback.setJustificationType (juce::Justification::centredLeft);
            addAndMakeVisible (feedback);

            refreshButtons();
        }

        std::function<void()> onRowsChanged;

        void setCaption (const juce::String& text)
        {
            caption = text;
            label.setText (caption, juce::dontSendNotification);
            label.setVisible (caption.isNotEmpty());
            resized();
        }

        void setButtonCaptions (const juce::String& addText,
                                const juce::String& removeText,
                                const juce::String& duplicateText)
        {
            addCaption = addText;
            removeCaption = removeText;
            duplicateCaption = duplicateText;
            addButton.setButtonText (addCaption);
            removeButton.setButtonText (removeCaption);
            duplicateButton.setButtonText (duplicateCaption);
            if (baseTooltip.isNotEmpty())
                setTooltip (baseTooltip);
            else
            {
                addButton.setTooltip (addCaption);
                removeButton.setTooltip (removeCaption);
                duplicateButton.setTooltip (duplicateCaption);
            }
        }

        void setColumns (const std::vector<LabTableColumn>& newColumns)
        {
            clearRows();
            columns = newColumns;
            resized();
        }

        int getColumnCount() const { return (int) columns.size(); }
        juce::String getColumnCaption (int col) const
        {
            return col >= 0 && col < (int) columns.size()
                       ? columns[(size_t) col].caption : juce::String();
        }

        bool setColumnValidator (int col,
                                 std::function<juce::String (const juce::String&)> fn)
        {
            if (col < 0 || col >= (int) columns.size())
                return false;
            columns[(size_t) col].validator = std::move (fn);
            return true;
        }

        int getRowCount() const { return (int) rows.size(); }

        int getSelectedRow() const
        {
            return selectedRow != nullptr ? indexOfRow (selectedRow) : -1;
        }

        void selectRow (int row)
        {
            if (row < 0 || row >= (int) rows.size())
                selectedRow = nullptr;
            else
                selectedRow = rows[(size_t) row].get();
            repaint();
            refreshButtons();
        }

        int addRow()
        {
            auto row = std::make_unique<Row>();
            row->component = new RowComponent (*this, row.get());
            rowsComponent.addAndMakeVisible (*row->component);
            row->cells.resize (columns.size());

            for (size_t c = 0; c < columns.size(); ++c)
            {
                auto& column = columns[c];
                auto& cell = row->cells[c];
                if (! column.choices.isEmpty())
                {
                    cell.combo = new juce::ComboBox();
                    auto* combo = cell.combo;
                    combo->setColour (juce::ComboBox::backgroundColourId, labFieldColour());
                    combo->setColour (juce::ComboBox::outlineColourId, labOutlineColour());
                    combo->setColour (juce::ComboBox::textColourId, labTextColour());
                    for (int i = 0; i < column.choices.size(); ++i)
                        combo->addItem (column.choices[i], i + 1);
                    int selected = 1;
                    for (int i = 0; i < column.choices.size(); ++i)
                        if (column.choices[i] == column.defaultValue)
                            selected = i + 1;
                    if (column.choices.size() > 0)
                        combo->setSelectedId (selected, juce::dontSendNotification);
                    Row* rowPtr = row.get();
                    combo->onChange = [this, rowPtr]
                    {
                        if (rowIndexOf (rowPtr) >= 0)
                        {
                            validateToFeedback();
                            if (onRowsChanged != nullptr)
                                onRowsChanged();
                        }
                    };
                    combo->addMouseListener (row->component, false);
                    row->component->addAndMakeVisible (combo);
                }
                else
                {
                    cell.editor = new juce::TextEditor();
                    auto* editor = cell.editor;
                    editor->setFont (labFont (12.0f));
                    editor->setColour (juce::TextEditor::backgroundColourId, labFieldColour());
                    editor->setColour (juce::TextEditor::outlineColourId, labOutlineColour());
                    editor->setColour (juce::TextEditor::focusedOutlineColourId,
                                       labFocusColour());
                    editor->setColour (juce::TextEditor::textColourId, labTextColour());
                    editor->setInputRestrictions (column.numeric ? 24 : 80,
                                                  column.numeric
                                                      ? "0123456789+-.eE"
                                                      : juce::String());
                    editor->setText (column.defaultValue, juce::dontSendNotification);
                    Row* rowPtr = row.get();
                    editor->onTextChange = [this, rowPtr]
                    {
                        if (rowIndexOf (rowPtr) < 0)
                            return;
                        validateToFeedback();
                        if (onRowsChanged != nullptr)
                            onRowsChanged();
                    };
                    editor->addMouseListener (row->component, false);
                    row->component->addAndMakeVisible (editor);
                }
            }

            Row* newRow = row.get();
            rows.push_back (std::move (row));
            selectedRow = newRow;
            resized();
            validateToFeedback();
            repaint();
            refreshButtons();
            if (onRowsChanged != nullptr)
                onRowsChanged();
            return (int) rows.size() - 1;
        }

        bool removeSelectedRow()
        {
            const int index = getSelectedRow();
            if (index < 0)
            {
                setError ("Select a row first.");
                return false;
            }
            delete rows[(size_t) index]->component;
            rows.erase (rows.begin() + index);
            selectedRow = rows.empty()
                              ? nullptr
                              : rows[(size_t) std::min (index, (int) rows.size() - 1)].get();
            resized();
            validateToFeedback();
            repaint();
            refreshButtons();
            if (onRowsChanged != nullptr)
                onRowsChanged();
            return true;
        }

        bool removeRowAt (int index)
        {
            selectRow (index);
            return removeSelectedRow();
        }

        bool duplicateSelectedRow()
        {
            const int index = getSelectedRow();
            if (index < 0)
            {
                setError ("Select a row first.");
                return false;
            }
            const auto copied = getRowCells (index);
            const int newIndex = (int) rows.size();
            // Add first, then fill and move it beside its source.
            addRow();
            for (int c = 0; (size_t) c < columns.size() && c < copied.size(); ++c)
                setCellText (newIndex, c, copied[c], false);
            auto duplicate = std::move (rows.back());
            rows.pop_back();
            rows.insert (rows.begin() + index + 1, std::move (duplicate));
            selectedRow = rows[(size_t) index + 1].get();
            resized();
            validateToFeedback();
            repaint();
            refreshButtons();
            if (onRowsChanged != nullptr)
                onRowsChanged();
            return true;
        }

        void clearRows()
        {
            for (auto& row : rows)
                delete row->component;
            rows.clear();
            selectedRow = nullptr;
            clearError();
            resized();
            refreshButtons();
        }

        juce::StringArray getRowCells (int row) const
        {
            juce::StringArray cells;
            if (row < 0 || row >= (int) rows.size())
                return cells;
            for (const auto& cell : rows[(size_t) row]->cells)
                cells.add (cellText (cell));
            return cells;
        }

        juce::String getCellText (int row, int col) const
        {
            if (row < 0 || row >= (int) rows.size())
                return {};
            if (col < 0 || col >= (int) rows[(size_t) row]->cells.size())
                return {};
            return cellText (rows[(size_t) row]->cells[(size_t) col]);
        }

        bool setCellText (int row, int col, const juce::String& text,
                          bool sendNotification = true)
        {
            if (row < 0 || row >= (int) rows.size())
                return false;
            if (col < 0 || col >= (int) rows[(size_t) row]->cells.size())
                return false;
            auto& cell = rows[(size_t) row]->cells[(size_t) col];
            if (cell.combo != nullptr)
            {
                for (int i = 0; i < columns[(size_t) col].choices.size(); ++i)
                    if (columns[(size_t) col].choices[i] == text.trim())
                    {
                        cell.combo->setSelectedId (i + 1, juce::dontSendNotification);
                        break;
                    }
            }
            else if (cell.editor != nullptr)
            {
                cell.editor->setText (text, juce::dontSendNotification);
            }
            if (sendNotification)
            {
                validateToFeedback();
                if (onRowsChanged != nullptr)
                    onRowsChanged();
            }
            return true;
        }

        // Builds canonical space-separated lines from the rows, one per row.
        juce::String getText() const
        {
            juce::StringArray lines;
            for (const auto& row : rows)
            {
                juce::StringArray cells;
                for (const auto& cell : row->cells)
                    cells.add (cellText (cell).trim());
                int last = cells.size() - 1;
                while (last >= 0 && cells[last].isEmpty())
                    --last;
                if (last < 0)
                    continue;
                juce::StringArray used;
                for (int i = 0; i <= last; ++i)
                    used.add (cells[i]);
                lines.add (used.joinIntoString (" "));
            }
            return lines.joinIntoString ("\n");
        }

        void setText (const juce::String& text) { setLines (text); }

        // Loads lines into typed cells. Tokens beyond the schema merge into the
        // last column (a list column or a multi-word name).
        void setLines (const juce::String& text)
        {
            clearRows();

            for (const auto& line : juce::StringArray::fromLines (text))
            {
                const auto trimmed = line.trim();
                if (trimmed.isEmpty())
                    continue;

                juce::StringArray tokens;
                tokens.addTokens (trimmed, " ,\t", "");
                tokens.removeEmptyStrings();
                if (tokens.isEmpty())
                    continue;

                const int index = addRowSilently();
                const int cols = (int) columns.size();
                for (int c = 0; c < cols && c < tokens.size(); ++c)
                {
                    juce::String value = tokens[c];
                    if (c == cols - 1 && tokens.size() > cols)
                    {
                        juce::StringArray rest;
                        for (int r = c; r < tokens.size(); ++r)
                            rest.add (tokens[r]);
                        value = rest.joinIntoString (" ");
                    }
                    setCellTextRaw (index, c, value);
                }
            }

            if (! rows.empty())
                selectedRow = rows[0].get();
            resized();
            validateToFeedback();
            repaint();
            refreshButtons();
        }

        ~LabTableField() override
        {
            for (auto& row : rows)
                delete row->component;
            rows.clear();
        }

        bool validate (juce::String& errorText)
        {
            errorText = validateInternal();
            setFeedback (errorText);
            return errorText.isEmpty();
        }

        juce::String getValidationError() const { return error; }

        void setError (const juce::String& message)
        {
            error = message;
            setFeedback (message);
        }

        void clearError()
        {
            error.clear();
            setFeedback ({});
        }

        void setFieldEnabled (bool enabled)
        {
            setEnabled (enabled);
            label.setEnabled (enabled);
            viewport.setEnabled (enabled);
            addButton.setEnabled (enabled);
            removeButton.setEnabled (enabled && getSelectedRow() >= 0);
            duplicateButton.setEnabled (enabled && getSelectedRow() >= 0);
            feedback.setEnabled (enabled);
        }

        void setTooltip (const juce::String& text)
        {
            baseTooltip = text;
            label.setTooltip (text);
            addButton.setTooltip (text.isNotEmpty() ? text + " (" + addCaption + ")"
                                                    : addCaption);
            removeButton.setTooltip (text.isNotEmpty() ? text + " (" + removeCaption + ")"
                                                       : removeCaption);
            duplicateButton.setTooltip (text.isNotEmpty()
                                            ? text + " (" + duplicateCaption + ")"
                                            : duplicateCaption);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            if (caption.isNotEmpty())
                label.setBounds (r.removeFromTop (16));
            else
                label.setBounds ({});

            feedback.setBounds (r.removeFromBottom (15));
            auto buttonRow = r.removeFromBottom (24);
            buttonRow.removeFromTop (2);
            addButton.setBounds (buttonRow.removeFromLeft (64).reduced (1, 0));
            buttonRow.removeFromLeft (4);
            removeButton.setBounds (buttonRow.removeFromLeft (72).reduced (1, 0));
            buttonRow.removeFromLeft (4);
            duplicateButton.setBounds (buttonRow.removeFromLeft (80).reduced (1, 0));

            headerBounds = r.removeFromTop (20);
            viewport.setBounds (r);
            updateLayout();
        }

        void paint (juce::Graphics& g) override
        {
            if (columns.empty() || headerBounds.isEmpty())
                return;

            g.setColour (labHeaderColour());
            g.fillRect (headerBounds);

            const int xOffset = -viewport.getViewPositionX();
            auto x = headerBounds.getX() + xOffset;
            const int totalWidth = getContentWidth();
            const auto widths = computeColumnWidths (totalWidth);
            for (size_t c = 0; c < columns.size() && c < widths.size(); ++c)
            {
                const juce::Rectangle<int> cell (x, headerBounds.getY(),
                                                 widths[c], headerBounds.getHeight());
                g.setColour (labDimTextColour());
                g.setFont (labFont (11.0f));
                g.drawText (columns[c].caption, cell.reduced (4, 0),
                            juce::Justification::centredLeft, true);
                g.setColour (labOutlineColour());
                g.drawVerticalLine (cell.getRight(), (float) cell.getY(),
                                    (float) cell.getBottom());
                x += widths[c];
            }
            g.setColour (labOutlineColour());
            g.drawRect (headerBounds);
        }

    private:
        struct Cell
        {
            juce::TextEditor* editor = nullptr;
            juce::ComboBox* combo = nullptr;
        };

        struct Row;
        class RowComponent;

        struct Row
        {
            // Owned by rowsComponent; Row owns only the non-Component state.
            RowComponent* component = nullptr;
            std::vector<Cell> cells;
            juce::String error;
        };

        class RowComponent : public juce::Component
        {
        public:
            RowComponent (LabTableField& ownerField, Row* rowPtr)
                : owner (ownerField), row (rowPtr)
            {
            }

            void paint (juce::Graphics& g) override
            {
                const bool selected = owner.selectedRow == row;
                if (selected)
                {
                    g.setColour (labSelectionColour());
                    g.fillRect (getLocalBounds());
                }
                if (row->error.isNotEmpty())
                {
                    g.setColour (labErrorColour().withAlpha (0.12f));
                    g.fillRect (getLocalBounds());
                }
                g.setColour (labOutlineColour());
                g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
            }

            void mouseDown (const juce::MouseEvent&) override
            {
                owner.selectRow (owner.indexOfRow (row));
            }

        private:
            LabTableField& owner;
            Row* row;
        };

        int indexOfRow (const Row* row) const
        {
            for (size_t i = 0; i < rows.size(); ++i)
                if (rows[i].get() == row)
                    return (int) i;
            return -1;
        }

        int rowIndexOf (const Row* row) const { return indexOfRow (row); }

        static juce::String cellText (const Cell& cell)
        {
            if (cell.combo != nullptr)
                return cell.combo->getText();
            if (cell.editor != nullptr)
                return cell.editor->getText();
            return {};
        }

        int addRowSilently()
        {
            // Same as addRow without firing structural callbacks while loading.
            auto saved = onRowsChanged;
            onRowsChanged = nullptr;
            const int index = addRow();
            onRowsChanged = saved;
            return index;
        }

        void setCellTextRaw (int row, int col, const juce::String& text)
        {
            if (row < 0 || row >= (int) rows.size())
                return;
            if (col < 0 || col >= (int) rows[(size_t) row]->cells.size())
                return;
            auto& cell = rows[(size_t) row]->cells[(size_t) col];
            if (cell.combo != nullptr)
            {
                for (int i = 0; i < columns[(size_t) col].choices.size(); ++i)
                    if (columns[(size_t) col].choices[i] == text)
                    {
                        cell.combo->setSelectedId (i + 1, juce::dontSendNotification);
                        return;
                    }
                if (columns[(size_t) col].choices.size() > 0)
                    cell.combo->setSelectedId (1, juce::dontSendNotification);
            }
            else if (cell.editor != nullptr)
            {
                cell.editor->setText (text, juce::dontSendNotification);
            }
        }

        juce::String validateCell (const LabTableColumn& column,
                                   const juce::String& raw) const
        {
            const auto value = raw.trim();
            if (value.isEmpty())
                return column.optional ? juce::String()
                                       : "\"" + column.caption + "\" is empty.";
            if (! column.choices.isEmpty())
            {
                bool found = false;
                for (const auto& option : column.choices)
                    if (option.equalsIgnoreCase (value))
                        found = true;
                if (! found)
                    return "\"" + value + "\" is not a valid " + column.caption + ".";
            }
            if (column.numeric)
            {
                const auto utf8 = value.toRawUTF8();
                char* end = nullptr;
                errno = 0;
                const double parsed = std::strtod (utf8, &end);
                if (end == utf8 || end == nullptr || *end != 0 || errno == ERANGE
                    || ! std::isfinite (parsed))
                    return "\"" + column.caption + "\" is not a number: \"" + value + "\".";
            }
            if (column.validator != nullptr)
                return column.validator (value);
            return {};
        }

        juce::String validateInternal()
        {
            juce::String firstError;
            for (size_t r = 0; r < rows.size(); ++r)
            {
                auto& row = *rows[r];
                row.error.clear();
                const int cols = std::min ((int) columns.size(),
                                           (int) row.cells.size());
                bool allEmpty = true;
                for (int c = 0; c < cols; ++c)
                    if (cellText (row.cells[(size_t) c]).trim().isNotEmpty())
                        allEmpty = false;
                if (! allEmpty)
                {
                    for (int c = 0; c < cols; ++c)
                    {
                        const auto failure = validateCell (columns[(size_t) c],
                                                           cellText (row.cells[(size_t) c]));
                        if (failure.isNotEmpty())
                        {
                            row.error = "Row " + juce::String ((int) r + 1) + ": " + failure;
                            break;
                        }
                    }
                }
                if (firstError.isEmpty() && row.error.isNotEmpty())
                    firstError = row.error;

                for (int c = 0; c < cols; ++c)
                {
                    auto& cell = row.cells[(size_t) c];
                    const auto colour = row.error.isNotEmpty() ? labErrorColour()
                                                               : labTextColour();
                    if (cell.editor != nullptr)
                        cell.editor->setColour (juce::TextEditor::textColourId, colour);
                    if (cell.combo != nullptr)
                        cell.combo->setColour (juce::ComboBox::textColourId, colour);
                }
                row.component->repaint();
            }
            return firstError;
        }

        void validateToFeedback()
        {
            const auto failure = validateInternal();
            error = failure;
            setFeedback (failure);
        }

        void setFeedback (const juce::String& text)
        {
            error = text;
            feedback.setText (text, juce::dontSendNotification);
            feedback.setTooltip (text);
        }

        void refreshButtons()
        {
            const bool hasSelection = getSelectedRow() >= 0;
            removeButton.setEnabled (isEnabled() && hasSelection);
            duplicateButton.setEnabled (isEnabled() && hasSelection);
            syncCellNames();
        }

        // U11: a table cell has no caption of its own - the column's name above
        // it and its place in the grid are what say what it holds, so those are
        // the words a reader gets. Re-said whenever the rows change, so removing
        // a row cannot leave the reader counting twice.
        void syncCellNames()
        {
            for (size_t r = 0; r < rows.size(); ++r)
            {
                const auto& cells = rows[r]->cells;
                for (size_t c = 0; c < cells.size() && c < columns.size(); ++c)
                {
                    const auto name = columns[c].caption + ", row "
                                    + juce::String ((int) r + 1);
                    if (auto* combo = cells[c].combo)   combo->setTitle (name);
                    if (auto* editor = cells[c].editor) editor->setTitle (name);
                }
            }
        }

        int getContentWidth() const
        {
            int minWidth = 0;
            for (const auto& column : columns)
                minWidth += std::max (1, column.minWidth);
            return std::max (viewport.getWidth(), minWidth);
        }

        std::vector<int> computeColumnWidths (int totalWidth) const
        {
            std::vector<int> widths (columns.size(), 0);
            if (columns.empty())
                return widths;
            float totalWeight = 0.0f;
            for (const auto& column : columns)
                totalWeight += std::max (0.1f, column.weight);
            int used = 0;
            for (size_t c = 0; c < columns.size(); ++c)
            {
                const float share = std::max (0.1f, columns[c].weight) / totalWeight;
                widths[c] = std::max (columns[c].minWidth,
                                      (int) std::llround (share * (float) totalWidth));
                used += widths[c];
            }
            if (used > totalWidth && ! columns.empty())
            {
                // Keep min widths: shrink only the widest column(s) to fit.
                int excess = used - totalWidth;
                while (excess > 0)
                {
                    int widest = -1;
                    for (size_t c = 0; c < widths.size(); ++c)
                        if (widths[c] > columns[c].minWidth
                            && (widest < 0 || widths[c] > widths[(size_t) widest]))
                            widest = (int) c;
                    if (widest < 0)
                        break;
                    const int reducible = widths[(size_t) widest]
                                          - columns[(size_t) widest].minWidth;
                    const int cut = std::min (excess, reducible);
                    widths[(size_t) widest] -= cut;
                    excess -= cut;
                }
            }
            return widths;
        }

        void updateLayout()
        {
            const int rowHeight = 26;
            const int contentWidth = getContentWidth();
            const int contentHeight = std::max (1, (int) rows.size() * rowHeight);
            rowsComponent.setSize (contentWidth, contentHeight);

            const auto widths = computeColumnWidths (contentWidth);
            for (size_t r = 0; r < rows.size(); ++r)
            {
                auto& row = *rows[r];
                row.component->setBounds (0, (int) r * rowHeight,
                                          contentWidth, rowHeight);
                int x = 0;
                for (size_t c = 0; c < widths.size() && c < row.cells.size(); ++c)
                {
                    auto& cell = row.cells[c];
                    const juce::Rectangle<int> bounds (x, 0, widths[c], rowHeight);
                    if (cell.editor != nullptr)
                        cell.editor->setBounds (bounds.reduced (2, 3));
                    if (cell.combo != nullptr)
                        cell.combo->setBounds (bounds.reduced (2, 3));
                    x += widths[c];
                }
            }
        }

        juce::String caption;
        juce::String addCaption, removeCaption, duplicateCaption;
        juce::String baseTooltip;
        juce::String error;
        std::vector<LabTableColumn> columns;
        std::vector<std::unique_ptr<Row>> rows;
        Row* selectedRow = nullptr;

        juce::Label label, feedback;
        juce::Viewport viewport;
        juce::Component rowsComponent;
        juce::Rectangle<int> headerBounds;
        juce::TextButton addButton, removeButton, duplicateButton;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabTableField)
    };
}
