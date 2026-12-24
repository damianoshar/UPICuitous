#pragma once

//==============================================================================
// R7.3 (the review's R078): the application's folders.
//
// The app stores its own data in one root and starts its choosers in a few
// well-known folders. The names were scattered over the recovery repository,
// the library repository and the shell; this header is the one place they
// are built. The bodies are the old expressions, folder for folder.
//
// The header carries the JUCE file type it returns, like the edges it
// serves; the plan defers the type migration (section 2).

#include <JuceHeader.h>

namespace upic::paths
{
    // The app's own folder under the user's application data (the roaming
    // one on Windows). The recovery snapshot and the user library live
    // below it.
    inline juce::File applicationDataDirectory()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                    .getChildFile ("UPICuitous");
    }

    // The crash-recovery snapshots (R4.3).
    inline juce::File recoveryDirectory()
    {
        return applicationDataDirectory().getChildFile ("recovery");
    }

    // W6: the workbench's automatic snapshot of the working document. It is
    // written through the atomic picked-file path and restored on reopen.
    inline juce::File guerreroAutosaveFile()
    {
        return applicationDataDirectory().getChildFile ("guerrero-autosave.json");
    }

    // The user library's assets (R4.4).
    inline juce::File libraryDirectory()
    {
        return applicationDataDirectory().getChildFile ("Library");
    }

    // The folder a piece, a render or a tuning chooser starts in.
    inline juce::File documentsDirectory()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    }

    // The folder the audio-material chooser starts in.
    inline juce::File homeDirectory()
    {
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    }

    // The folder the stems export renders into when the destination is a
    // document tree (Android).
    inline juce::File tempDirectory()
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory);
    }
}
