#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../ApplicationPaths.h"
#include "../FilePickerService.h"
#include "../LibraryRepository.h"
#include "../MainComponent.h"
#include "../MidiHub.h"
#include "../PickedFile.h"
#include "../RecoveryRepository.h"

//==============================================================================
// R7.3 (the review's R078): the file and device platform APIs.
//
// The app reaches the platform in four places: the folders it stores its own
// data in, the folders a chooser starts in, the URL a chooser returns (a
// local file on the desktop, a document provider on Android), and the MIDI
// input devices it can listen to. R078 consolidates those behind named
// edges. These checks pin what the edges have to keep:
//
//   - the app's folders are the same literal folders;
//   - a plain file URL is a local file and a provider URL is not;
//   - the extension rule keeps the desktop behaviour and the provider name;
//   - the MIDI device list is JUCE's list.
//
// Nothing here opens a chooser or a MIDI device: the checks read the paths
// and the classification, not a dialog or a keyboard.

void upic::runPlatformAdapterChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    const auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("UPICuitous");

    // --- the folders ------------------------------------------------------
    check (upic::recoveryDirectory() == appData.getChildFile ("recovery"),
           "R7.3 the recovery folder is the app's application-data folder",
           upic::recoveryDirectory().getFullPathName());

    // the library root is overridable for the library tests; clear it so the
    // check reads the production folder
    SelfTestAccess::clearLibraryRoot ();
    check (upic::library_repository::rootFolder() == appData.getChildFile ("Library"),
           "R7.3 the library folder is the app's application-data folder",
           upic::library_repository::rootFolder().getFullPathName());

    check (upic::recoveryDirectory() != upic::library_repository::rootFolder(),
           "R7.3 the recovery and library folders are separate");

    check (upic::recoveryDirectory().getParentDirectory()
               == upic::library_repository::rootFolder().getParentDirectory(),
           "R7.3 the recovery and library folders share the app's root");

    // --- the URL the chooser returns -------------------------------------
    const auto local = juce::URL (juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("upic-r73-local.json"));
    check (upic::isPlainFileURL (local),
           "R7.3 a plain file URL is a local file");

    const auto provider = juce::URL ("content://com.example.documents/document/1");
    check (! upic::isPlainFileURL (provider),
           "R7.3 a provider URL is not a local file");

    const auto localJson = upic::pickedURLWithExtension (local, "json");
    check (upic::isPlainFileURL (localJson)
               && localJson.getLocalFile().getFileExtension() == ".json",
           "R7.3 a local destination gets the forced extension",
           localJson.getLocalFile().getFullPathName());

    const auto providerJson = upic::pickedURLWithExtension (provider, "json");
    check (providerJson.toString (true) == provider.toString (true),
           "R7.3 a provider destination keeps the name the user chose");

    // --- the MIDI devices -------------------------------------------------
    check (MidiHub::deviceInfos().size()
               == juce::MidiInput::getAvailableDevices().size(),
           "R7.3 the MIDI device list is JUCE's device list");

    // --- the application paths --------------------------------------------
    check (upic::paths::applicationDataDirectory() == appData,
           "R7.3 the application-data root is the app's folder",
           upic::paths::applicationDataDirectory().getFullPathName());

    check (upic::paths::recoveryDirectory() == upic::recoveryDirectory(),
           "R7.3 the recovery edge is the application paths' recovery folder");

    SelfTestAccess::clearLibraryRoot ();
    check (upic::paths::libraryDirectory() == upic::library_repository::rootFolder(),
           "R7.3 the library edge is the application paths' library folder");

    check (upic::paths::documentsDirectory()
               == juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
           "R7.3 the documents folder is the user's documents folder");

    check (upic::paths::homeDirectory()
               == juce::File::getSpecialLocation (juce::File::userHomeDirectory),
           "R7.3 the home folder is the user's home folder");

    check (upic::paths::tempDirectory()
               == juce::File::getSpecialLocation (juce::File::tempDirectory),
           "R7.3 the temp folder is the user's temp folder");

    // --- the file picker's request ----------------------------------------
    {
        const auto start = juce::File::getSpecialLocation (juce::File::tempDirectory);
        upic::file_picker::Request seen;
        int calls = 0;
        upic::file_picker::setLauncherForTest (
            [&seen, &calls] (const upic::file_picker::Request& r,
                             upic::file_picker::Completion)
            {
                seen = r;
                ++calls;
            });

        upic::file_picker::openFile ("Open", start, "*.json", {});
        check (calls == 1
                   && seen.title == "Open"
                   && seen.initial == start
                   && seen.pattern == "*.json"
                   && seen.flags == (juce::FileBrowserComponent::openMode
                                     | juce::FileBrowserComponent::canSelectFiles),
               "R7.3 the file picker asks for an open file",
               seen.title + " | " + seen.pattern);

        upic::file_picker::saveFile ("Save", start.getChildFile ("piece.json"), "*.json", {});
        check (calls == 2
                   && seen.title == "Save"
                   && seen.initial == start.getChildFile ("piece.json")
                   && seen.flags == (juce::FileBrowserComponent::saveMode
                                     | juce::FileBrowserComponent::canSelectFiles),
               "R7.3 the file picker asks for a save file");

        upic::file_picker::chooseDirectory ("Folder", start, {});
        check (calls == 3
                   && seen.title == "Folder"
                   && seen.pattern.isEmpty()
                   && seen.flags == (juce::FileBrowserComponent::openMode
                                     | juce::FileBrowserComponent::canSelectDirectories),
               "R7.3 the file picker asks for a folder");

        // the completion gets the URL the chooser returned, unchanged
        juce::URL delivered;
        upic::file_picker::setLauncherForTest (
            [] (const upic::file_picker::Request&, upic::file_picker::Completion done)
            {
                if (done) done (juce::URL ("content://com.example.documents/document/7"));
            });
        upic::file_picker::openFile ("Open", start, "*.json",
                                     [&delivered] (const juce::URL& url) { delivered = url; });
        check (delivered == juce::URL ("content://com.example.documents/document/7"),
               "R7.3 the file picker hands the chooser's URL to the shell",
               delivered.toString (true));

        // a cancelled chooser is an invalid URL, not a local file
        juce::URL cancelled ("file:///x");
        upic::file_picker::setLauncherForTest (
            [] (const upic::file_picker::Request&, upic::file_picker::Completion done)
            {
                if (done) done ({});
            });
        upic::file_picker::openFile ("Open", start, "*.json",
                                     [&cancelled] (const juce::URL& url) { cancelled = url; });
        check (! cancelled.isWellFormed(),
               "R7.3 a cancelled chooser hands the shell no destination");

        upic::file_picker::clearLauncherForTest();
    }

    // --- the shell's dialogs go through the picker ------------------------
    {
        upic::file_picker::Request seen;
        int calls = 0;
        upic::file_picker::setLauncherForTest (
            [&seen, &calls] (const upic::file_picker::Request& r,
                             upic::file_picker::Completion)
            {
                seen = r;
                ++calls;
            });

        auto mcHolder = std::make_unique<MainComponent> (true);   // plugin mode: no device
        auto& mc = *mcHolder;

        mc.savePieceWithDialog ({});
        check (calls == 1
                   && seen.title == "Save UPIC piece"
                   && seen.initial == upic::paths::documentsDirectory()
                                          .getChildFile ("piece.upic.json")
                   && seen.pattern == "*.json"
                   && seen.flags == (juce::FileBrowserComponent::saveMode
                                     | juce::FileBrowserComponent::canSelectFiles),
               "R7.3 the shell's save dialog goes through the file picker",
               seen.title + " | " + seen.pattern);

        calls = 0;
        mc.importScalaTuning();
        check (calls == 1
                   && seen.title == "Import a Scala tuning (.scl)"
                   && seen.initial == upic::paths::documentsDirectory()
                   && seen.pattern == "*.scl;*.SCL;*.txt"
                   && seen.flags == (juce::FileBrowserComponent::openMode
                                     | juce::FileBrowserComponent::canSelectFiles),
               "R7.3 the shell's tuning dialog goes through the file picker",
               seen.title + " | " + seen.pattern);

        upic::file_picker::clearLauncherForTest();
    }
}
