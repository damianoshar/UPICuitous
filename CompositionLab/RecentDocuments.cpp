#include "RecentDocuments.h"

namespace compositionlab {
namespace {

constexpr int kMaxRecent = 8;

} // anonymous namespace

juce::File recentDocumentsFile()
{
    return juce::File::getSpecialLocation (
               juce::File::userApplicationDataDirectory)
        .getChildFile ("CompositionLab")
        .getChildFile ("recent.txt");
}

juce::StringArray loadRecentDocuments (const juce::File& file)
{
    juce::StringArray paths;
    if (! file.existsAsFile())
        return paths;

    const auto lines = juce::StringArray::fromLines (file.loadFileAsString());
    for (const auto& line : lines)
    {
        const auto path = line.trim();
        if (path.isEmpty() || paths.contains (path))
            continue;
        if (! juce::File (path).existsAsFile())
            continue;
        paths.add (path);
        if (paths.size() >= kMaxRecent)
            break;
    }
    return paths;
}

void saveRecentDocuments (const juce::File& file,
                          const juce::StringArray& paths)
{
    file.getParentDirectory().createDirectory();
    juce::StringArray lines;
    for (const auto& path : paths)
        lines.add (path);
    file.replaceWithText (lines.joinIntoString ("\n"));
}

juce::StringArray rememberRecentDocument (const juce::StringArray& paths,
                                          const juce::File& file)
{
    juce::StringArray updated = paths;
    if (! file.existsAsFile())
        return updated;

    const auto path = file.getFullPathName();
    updated.removeString (path);
    updated.insert (0, path);
    while (updated.size() > kMaxRecent)
        updated.remove (updated.size() - 1);
    return updated;
}

juce::StringArray removeMissingRecentDocuments (const juce::StringArray& paths)
{
    juce::StringArray existing;
    for (const auto& path : paths)
        if (juce::File (path).existsAsFile())
            existing.add (path);
    return existing;
}

} // namespace compositionlab