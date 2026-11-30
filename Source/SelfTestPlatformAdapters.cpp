#include <JuceHeader.h>
#include "SelfTest.h"
#include "LibraryRepository.h"
#include "MidiHub.h"
#include "PickedFile.h"
#include "RecoveryRepository.h"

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
    upic::library_repository::clearRootForTest();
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
}
