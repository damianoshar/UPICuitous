#pragma once

//==============================================================================
// R7.3 (the review's R078): the file picker.
//
// Every chooser in the shell repeated the same three things: a title, an
// initial folder and a pattern; the flags that say open/save and file/folder;
// and the lifetime rule that the chooser must outlive the asynchronous
// selection (a stack-local FileChooser is destroyed when the handler returns
// and JUCE drops the pending callback with it). The service owns all three.
//
// The result is a juce::URL, not a juce::File: on Android the chooser returns
// a document-provider URL (content://...), which JUCE's getResult() throws
// away. The service reads getURLResult() once, here, so a call site cannot
// regress to the local-only result.
//
// The header carries the JUCE types it needs, like the shell it serves. The
// selftest installs a launcher that records the request instead of opening a
// dialog; production code never calls the test seam.

#include <JuceHeader.h>
#include <functional>
#include <memory>

namespace upic::file_picker
{
    // What the shell asks for: the dialog's words, where it starts and what
    // it accepts, plus the flags that pick the mode.
    struct Request
    {
        juce::String title;
        juce::File initial;
        juce::String pattern;
        int flags = 0;
    };

    // The chooser's result: a local file URL on the desktop, a document
    // provider URL on Android, or an invalid URL when the user cancelled.
    using Completion = std::function<void (const juce::URL&)>;

    // The one step that opens the dialog. The selftest replaces it; the
    // production launcher is the juce::FileChooser below.
    using Launcher = std::function<void (const Request&, Completion)>;

    namespace detail
    {
        inline Launcher& launcherOverride()
        {
            static Launcher launcher;
            return launcher;
        }
    }

    inline void setLauncherForTest (Launcher launcher)
    {
        detail::launcherOverride() = std::move (launcher);
    }

    inline void clearLauncherForTest()
    {
        detail::launcherOverride() = {};
    }

    inline void launch (const Request& request, Completion completion)
    {
        if (auto& launcher = detail::launcherOverride())
        {
            launcher (request, std::move (completion));
            return;
        }

        // The chooser is kept alive by the callback that JUCE holds for it;
        // the callback is cleared when the chooser dies, so the selection
        // cannot outlive the shell's own lifetime check.
        auto chooser = std::make_shared<juce::FileChooser> (request.title, request.initial,
                                                           request.pattern);
        chooser->launchAsync (request.flags,
                              [chooser, completion = std::move (completion)]
                              (const juce::FileChooser& c)
                              {
                                  if (completion)
                                      completion (c.getURLResult());
                              });
    }

    inline void openFile (const juce::String& title, const juce::File& initial,
                          const juce::String& pattern, Completion completion)
    {
        launch ({ title, initial, pattern,
                  juce::FileBrowserComponent::openMode
                      | juce::FileBrowserComponent::canSelectFiles },
                std::move (completion));
    }

    inline void saveFile (const juce::String& title, const juce::File& initial,
                          const juce::String& pattern, Completion completion)
    {
        launch ({ title, initial, pattern,
                  juce::FileBrowserComponent::saveMode
                      | juce::FileBrowserComponent::canSelectFiles },
                std::move (completion));
    }

    inline void chooseDirectory (const juce::String& title, const juce::File& initial,
                                 Completion completion)
    {
        launch ({ title, initial, {},
                  juce::FileBrowserComponent::openMode
                      | juce::FileBrowserComponent::canSelectDirectories },
                std::move (completion));
    }
}
