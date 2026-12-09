#include "DocumentHistory.h"

namespace compositionlab {

void DocumentHistory::clear()
{
    undoEntries.clear();
    redoEntries.clear();
}

void DocumentHistory::setLimit (int entries)
{
    maxEntries = juce::jlimit (1, 200, entries);
    while ((int) undoEntries.size() > maxEntries)
        undoEntries.erase (undoEntries.begin());
}

void DocumentHistory::record (const guerrero::Composition& before,
                              const juce::String& label)
{
    undoEntries.push_back ({ before, label });
    if ((int) undoEntries.size() > maxEntries)
        undoEntries.erase (undoEntries.begin());
    redoEntries.clear();
}

juce::String DocumentHistory::nextUndoLabel() const
{
    return undoEntries.empty() ? juce::String() : undoEntries.back().label;
}

juce::String DocumentHistory::nextRedoLabel() const
{
    return redoEntries.empty() ? juce::String() : redoEntries.back().label;
}

bool DocumentHistory::undo (guerrero::Composition& current, juce::String& label)
{
    if (undoEntries.empty())
        return false;

    Entry entry = std::move (undoEntries.back());
    undoEntries.pop_back();
    redoEntries.push_back ({ current, entry.label });
    while ((int) redoEntries.size() > maxEntries)
        redoEntries.erase (redoEntries.begin());

    current = std::move (entry.state);
    label = entry.label;
    return true;
}

bool DocumentHistory::redo (guerrero::Composition& current, juce::String& label)
{
    if (redoEntries.empty())
        return false;

    Entry entry = std::move (redoEntries.back());
    redoEntries.pop_back();
    undoEntries.push_back ({ current, entry.label });
    while ((int) undoEntries.size() > maxEntries)
        undoEntries.erase (undoEntries.begin());

    current = std::move (entry.state);
    label = entry.label;
    return true;
}

} // namespace compositionlab
