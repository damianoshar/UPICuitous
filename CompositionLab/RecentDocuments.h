#pragma once

// Recent document bookkeeping for the lab. The list lives in the user
// application data; missing files are dropped on load and on demand.

#include <JuceHeader.h>

namespace compositionlab {

juce::File recentDocumentsFile();

juce::StringArray loadRecentDocuments (const juce::File& file);

void saveRecentDocuments (const juce::File& file,
                          const juce::StringArray& paths);

// Move the file to the front, removing duplicates and capping the list.
juce::StringArray rememberRecentDocument (const juce::StringArray& paths,
                                          const juce::File& file);

juce::StringArray removeMissingRecentDocuments (const juce::StringArray& paths);

} // namespace compositionlab