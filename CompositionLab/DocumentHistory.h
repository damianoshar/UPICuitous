#pragma once

// Lab-wide undo/redo for the composition document. Each entry is a full
// snapshot of the V8 Composition plus the label of the operation that moved
// the document from that snapshot to the newer one. Snapshots are capped so a
// long session with a large piece stays bounded.

#include "guerrero/core/Types.h"

#include <JuceHeader.h>

#include <vector>

namespace compositionlab {

class DocumentHistory
{
public:
    void clear();

    // Keep at most this many undo entries; the oldest are dropped.
    void setLimit (int entries);
    int limit() const { return maxEntries; }

    // `before` is the state prior to the change; `label` names the change.
    void record (const guerrero::Composition& before, const juce::String& label);

    bool canUndo() const { return ! undoEntries.empty(); }
    bool canRedo() const { return ! redoEntries.empty(); }
    int undoCount() const { return (int) undoEntries.size(); }
    int redoCount() const { return (int) redoEntries.size(); }

    juce::String nextUndoLabel() const;
    juce::String nextRedoLabel() const;

    // Restore the previous state into `current`. Returns the operation label.
    bool undo (guerrero::Composition& current, juce::String& label);
    bool redo (guerrero::Composition& current, juce::String& label);

private:
    struct Entry
    {
        guerrero::Composition state;
        juce::String label;
    };

    std::vector<Entry> undoEntries;
    std::vector<Entry> redoEntries;
    int maxEntries = 40;
};

} // namespace compositionlab
