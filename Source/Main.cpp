#include <JuceHeader.h>
#include "MainComponent.h"
#include "AndroidBars.h"
#include "RecoveryRepository.h"
#include "SelfTest.h"

#include "guerrero/core/CompositionIO.h"

#include <iostream>
#include <atomic>

#ifndef UPIC_ALLOW_TEST_HOOKS
 #define UPIC_ALLOW_TEST_HOOKS 1
#endif

//==============================================================================
// The documentation screenshots. The app renders its own window offscreen -
// no window is shown, nothing is captured from the screen and no focus is
// taken - so a README image is a build artefact of the piece it shows:
//
//   UPICuitous.exe --screenshot <piece.upic.json> <out.png> [tab] [scale] [hints] [playhead]
//
// `tab` names the material tab to open (Osc, Sample, Live or PM), `scale` is
// the pixel density of the image (1.25 = the 125% display the README images
// use, so a 1280x800 window is written as 1600x1000), `hints` is "on" or
// "off" for the hints sidebar, and `playhead` is the time the playhead is
// moved to (in seconds). Returns 0 when the image was written.
static int writeScreenshot (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--screenshot");
    if (i < 0 || i + 2 >= args.size())
        return 1;

    const juce::File piece (args[i + 1]);
    const juce::File out (args[i + 2]);
    const juce::String tab = (i + 3 < args.size()) ? args[i + 3] : "Osc";
    const float scale = (i + 4 < args.size())
                            ? juce::jlimit (1.0f, 3.0f, (float) args[i + 4].getDoubleValue())
                            : 1.25f;
    const bool hints = (i + 5 < args.size()) && args[i + 5].equalsIgnoreCase ("on");
    const double playhead = (i + 6 < args.size()) ? args[i + 6].getDoubleValue() : -1.0;

    if (! piece.existsAsFile())
        return 2;

    // The loaded piece is "changed", so the app must not leave a recovery
    // snapshot behind - a screenshot must not offer itself at the next start.
    MainComponent::setRecoveryAllowed (false);

    auto mc = std::make_unique<MainComponent> ();
    mc->setSize (1280, 800);
    if (! mc->loadFromURLForTest (juce::URL (piece)))
        return 3;

    // click the material tab (the tabs are named for their text)
    std::function<juce::Component* (juce::Component&, const juce::String&)> findIn;
    findIn = [&findIn] (juce::Component& c, const juce::String& n) -> juce::Component*
    {
        if (c.getName() == n)
            return &c;
        for (int k = 0; k < c.getNumChildComponents(); ++k)
            if (auto* r = findIn (*c.getChildComponent (k), n))
                return r;
        return nullptr;
    };
    if (auto* tabBtn = dynamic_cast<juce::Button*> (findIn (*mc, tab)))
    {
        tabBtn->setToggleState (true, juce::dontSendNotification);
        if (tabBtn->onClick)
            tabBtn->onClick();
    }

    if (auto* hintsBtn = dynamic_cast<juce::Button*> (findIn (*mc, "Hints")))
    {
        if (hintsBtn->getToggleState() != hints)
        {
            hintsBtn->setToggleState (hints, juce::dontSendNotification);
            if (hintsBtn->onClick)
                hintsBtn->onClick();
        }
    }

    mc->resized();   // the tab and the hints changed the cards

    if (playhead >= 0.0)
    {
        const double t = juce::jlimit (0.0, mc->pageDurationForTest(), playhead);
        mc->seekPlayheadForTest (t);
        // the sample material's time bar follows the scrub position
        mc->sampleExtractScrubForTest (t);
    }

    // The clock and the status line are published by the app's timer; there
    // is no message loop here, so tick it once - otherwise the image would
    // show two empty cards - and re-flow for the status card's new text.
    mc->timerCallback();
    mc->resized();

    const auto image = mc->createComponentSnapshot (mc->getLocalBounds(), true, scale);
    out.deleteFile();
    if (auto stream = out.createOutputStream())
    {
        juce::PNGImageFormat png;
        if (png.writeImageToStream (image, *stream))
        {
            stream->flush();
            return 0;
        }
    }
    return 4;
}

// Headless handoff check: load a V8 composition, compute the host document
// identity and project it into the page, then report. This is the host's side
// of the CompositionLab handoff without opening a window.
static int checkHandoffDocument (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--document-check");
    if (i < 0 || i + 1 >= args.size())
        return 1;

    const juce::File file (args[i + 1].unquoted());
    if (! file.existsAsFile())
    {
        std::cout << "FAIL the file does not exist: "
                  << file.getFullPathName() << '\n';
        return 1;
    }

    const auto loaded = guerrero::loadComposition (
        file.loadFileAsString().toStdString());
    if (! loaded.success)
    {
        std::cout << "FAIL " << loaded.error << '\n';
        return 1;
    }

    const auto& c = loaded.composition;
    upic::GuerreroDocument document;
    document.setComposition (c);

    std::cout << "document: " << (int) c.events.size() << " events, "
              << (int) c.secondLayer.size() << " second-layer, "
              << (int) c.meters.size() << " meters, "
              << (int) c.phrases.size() << " phrases, "
              << (int) c.segmentations.size() << " segments, "
              << (int) c.rhythmGrids.size() << " grids, "
              << (int) c.reductions.size() << " reductions, identity "
              << document.identity() << '\n';

    MainComponent component;
    component.setSize (1280, 800);
    component.setGuerreroCompositionForTest (c);
    const int projected = component.projectGuerreroCompositionForTest();
    const int stale = component.staleGuerreroArcCount();
    std::cout << "projection: " << projected << " arc(s) inserted, "
              << stale << " stale\n";
    return projected > 0 ? 0 : 1;
}

//==============================================================================
// The golden dump: a piece rendered offline at a given rate, with the
// frequency contour beside it.
//
//   UPICuitous.exe --golden-dump <piece.upic.json> <out.wav> [sampleRate] [trace.csv]
//
// The render is the engine's own offline path, so the file is exactly what
// the engine produces for that piece.  The FPGA RTL is checked against it:
// the RTL plays the same score and the two renders are compared.
//
// The trace is the reference's frequency contour - the arcs' own frequency
// at every millisecond - so a comparison can tell a pitch error apart from
// a timing error.  It is optional.
//
// Returns 0 when the file was written.
static int writeGoldenDump (const juce::String& commandLine)
{
    const auto args = juce::StringArray::fromTokens (commandLine, true);
    const int i = args.indexOf ("--golden-dump");
    if (i < 0 || i + 2 >= args.size())
        return 1;

    const juce::File piece (args[i + 1]);
    const juce::File out (args[i + 2]);
    const double sr = (i + 3 < args.size()) ? args[i + 3].getDoubleValue() : 48000.0;
    const juce::File trace = (i + 4 < args.size()) ? juce::File (args[i + 4]) : juce::File();

    if (! piece.existsAsFile())
        return 2;
    if (sr <= 0.0)
        return 5;

    // The loaded piece is "changed", so the app must not leave a recovery
    // snapshot behind - a dump must not offer itself at the next start.
    MainComponent::setRecoveryAllowed (false);

    auto mc = std::make_unique<MainComponent> ();
    if (! mc->loadFromURLForTest (juce::URL (piece)))
        return 3;

    auto model = mc->captureExportModel();
    model.sr = sr;

    if (! writePageToWavFile (out, model.page, model.waves, model.envs, model.slots,
                              model.sr, model.masterGain, model.samplePitchMode,
                              model.sampleGrainMs, model.liveGrainMs,
                              &model.ampTables, &model.channels, -1, {}))
        return 4;

    // The frequency contour: the loudest arc's frequency at every
    // millisecond of the page.  An arc that is not sounding at that time
    // does not count, so a rest reads as a zero.
    if (trace != juce::File())
    {
        trace.deleteFile();
        if (auto stream = trace.createOutputStream())
        {
            const double dur = model.page.durationSec;
            const int steps = (int) std::ceil (dur * 1000.0);
            stream->setPosition (0);
            stream->truncate();
            stream->writeText ("t_ms,arc_id,freq\n", false, false, nullptr);

            for (int k = 0; k <= steps; ++k)
            {
                const double t = (double) k / 1000.0;
                int bestArc = 0;
                double bestFreq = 0.0;
                for (const auto& arc : model.page.arcs)
                {
                    if (arc.muted) continue;
                    if (t < arc.startTime() || t > arc.endTime()) continue;
                    const double f = arc.freqAt (t);
                    if (f > bestFreq)
                    {
                        bestFreq = f;
                        bestArc = arc.id;
                    }
                }
                stream->writeText (juce::String (t, 3) + "," + juce::String (bestArc)
                                   + "," + juce::String (bestFreq, 4) + "\n",
                                   false, false, nullptr);
            }
            stream->flush();
        }
    }

    return 0;
}

class UpicApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "UPICuitous"; }
    const juce::String getApplicationVersion() override { return "0.38.0"; } // keep in sync with Plugin/CMakeLists.txt
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override
    {
        if (commandLine.contains("--screenshot"))
        {
            // The documentation screenshot: the window is rendered offscreen
            // and written to the file. Nothing is shown, so the desktop is
            // never disturbed.
            if (writeScreenshot (commandLine) != 0)
                std::exit(1);
            quit();
            return;
        }
        if (commandLine.contains("--document-check"))
        {
            if (checkHandoffDocument (commandLine) != 0)
                std::exit (1);
            quit();
            return;
        }
        if (commandLine.contains("--golden-dump"))
        {
            // The golden render: a piece rendered offline at a given rate,
            // so the FPGA RTL can be checked against the engine's own
            // output.  Nothing is shown, so the desktop is never disturbed.
            if (writeGoldenDump (commandLine) != 0)
                std::exit(1);
            quit();
            return;
        }
        if (commandLine.contains ("--device-check"))
        {
            // The device pass: open the platform's default output, let it run
            // briefly and count the callbacks. No device in the environment is
            // reported, not treated as a failure.
            juce::AudioDeviceManager manager;
            const auto error = manager.initialiseWithDefaultDevices (0, 2);
            if (error.isNotEmpty())
            {
                std::cout << "device: unavailable (" << error << '\n';
                quit();
                return;
            }

            struct Counter : public juce::AudioIODeviceCallback
            {
                std::atomic<int> blocks { 0 };
                std::atomic<juce::int64> frames { 0 };

                void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
                void audioDeviceStopped() override {}
                void audioDeviceIOCallbackWithContext (
                    const float* const*, int, float* const* outputChannels,
                    int totalNumOutputChannels, int numSamples,
                    const juce::AudioIODeviceCallbackContext&) override
                {
                    for (int channel = 0; channel < totalNumOutputChannels;
                         ++channel)
                        if (outputChannels[channel] != nullptr)
                            std::memset (outputChannels[channel], 0,
                                         (size_t) numSamples * sizeof (float));
                    ++blocks;
                    frames += numSamples;
                }
            } counter;

            manager.addAudioCallback (&counter);
            juce::Thread::sleep (1500);
            manager.removeAudioCallback (&counter);
            auto* device = manager.getCurrentAudioDevice();
            std::cout << "device: " << (device != nullptr ? device->getTypeName()
                                                          : juce::String ("-"))
                      << " / "
                      << (device != nullptr ? device->getName()
                                            : juce::String ("-"))
                      << " rate "
                      << (device != nullptr ? device->getCurrentSampleRate() : 0.0)
                      << " block "
                      << (device != nullptr ? device->getCurrentBufferSizeSamples()
                                            : 0)
                      << " blocks " << counter.blocks.load() << " frames "
                      << (juce::int64) counter.frames.load() << '\n';
            manager.closeAudioDevice();
            quit();
            return;
        }

#if UPIC_ALLOW_TEST_HOOKS
        if (commandLine.contains("--selftest"))
        {
            // The headless checks live in SelfTest.cpp - they are much too
            // big for this file.
            if (upic::runSelfTest() > 0)
                std::exit(1);
            quit();
            return;
        }
#endif
        // F5: the app remembers the toolbar's fold levels and the view
        // toggles. The plugin leaves the file alone (a host session owns its
        // own window), and the selftest never enables it.
        MainComponent::setSessionSettingsPersistent (true);
        mainWindow.reset(new MainWindow(getApplicationName()));

        // v1.33.4 (L15, part 3): the crash recovery. The snapshot of the
        // last session is offered when the app did not close cleanly - the
        // offer waits for the window to be up (the message manager runs it
        // after the constructor).
        if (mainWindow != nullptr)
        {
            juce::Component::SafePointer<MainComponent> safeMc (
                dynamic_cast<MainComponent*> (mainWindow->getContentComponent()));
            juce::MessageManager::callAsync ([safeMc]
            {
                if (safeMc != nullptr)
                    safeMc->offerRecovery();
            });
        }
    }
    void shutdown() override { mainWindow = nullptr; }
    void systemRequestedQuit() override
    {
        // v1.33.4 (L15): the piece may have changes that are not saved. The
        // app asks before it closes - an accidental close must not throw the
        // work away (the review: "application close directly calls quit()").
        if (mainWindow != nullptr && ! mainWindow->askBeforeClosing())
            return;   // the window closes the app itself when the answer is known
        quit();
    }
    void anotherInstanceStarted(const juce::String&) override {}


    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow(juce::String name)
            : DocumentWindow(name, upic::uiBackground(),
                             DocumentWindow::allButtons)
        {
            // JUCE 8 works in logical pixels (dp) everywhere: the window
            // peers multiply component bounds/fonts by the display scale
            // themselves, so all layout sizes below are density-independent
            // and controls keep a constant physical size on tablets/HiDPI.
            auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();

            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
            setResizable(true, true);
            setResizeLimits(460, 360, 100000, 100000); // dp — layout reflows below this

#if JUCE_ANDROID
            // Android (targetSdk 35 = enforced edge-to-edge): the content
            // frame spans the whole display, so start from the full display
            // area in logical px. The immersive switch + refit timer below
            // take it from there.
            if (display != nullptr)
                setSize (juce::roundToInt (display->userBounds.getWidth()),
                         juce::roundToInt (display->userBounds.getHeight()));
            else
                setSize(1024, 768);
#else
            // Default window: the 1280x800 dp design, clamped to the screen
            // (userBounds is in logical px too).
            int w = 1280, h = 800;
            if (display != nullptr)
            {
                const int availW = juce::roundToInt (display->userBounds.getWidth())  - 16;
                const int availH = juce::roundToInt (display->userBounds.getHeight()) - 48;
                w = juce::jmin(w, juce::jmax(460, availW));
                h = juce::jmin(h, juce::jmax(360, availH));
            }
            centreWithSize(w, h);
#endif
            setVisible(true);
#if JUCE_ANDROID
            // Kiosk mode is what makes JUCE's own fullscreen handling hide
            // the bars instead of showing them: on focus and display changes
            // the peer calls setFullScreen(true), and shouldNavBarsBeHidden()
            // is true only for the kiosk component. Without it, hiding the
            // bars changes the display insets, JUCE reacts with
            // setFullScreen(true), and its non-kiosk path calls
            // show(systemBars()) - the bars come straight back and the hide
            // request repeats forever (the Android 15 flicker).
            // setKioskComponent() enters fullscreen on Android, so the peer
            // is not sent a second, animation-restarting request.
            if (getPeer() != nullptr)
                juce::Desktop::getInstance().setKioskModeComponent(this);

            // Kiosk mode already hides the bars through the same
            // WindowInsetsController path; this keeps the startup state
            // explicit as a fallback for the first layout.
            hideSystemBars();

            // Rotation/fold: JUCE refreshes its Displays data from the
            // activity's layout listener, but never re-applies top-level
            // bounds, so follow the display ourselves. The target mirrors
            // the peer's own fullscreen rule: logicalBounds while the bars
            // are hidden, userBounds otherwise.
            refitter = std::make_unique<WindowRefitter>(*this);
#endif
        }
        void closeButtonPressed() override
        {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

        // v1.33.4 (L15): the unsaved-changes prompt.
        //
        // It returns true when the app may close right away, and false when
        // the answer is pending: the save is a job (M28), so it cannot be
        // waited for - the window closes the app itself when the piece
        // really was written.
        bool askBeforeClosing()
        {
            auto* comp = getContentComponent();
            auto* mc = dynamic_cast<MainComponent*> (comp);
            if (mc == nullptr || ! mc->pieceHasUnsavedChanges())
                return true;

            juce::Component::SafePointer<MainComponent> safeMc (mc);
            auto options = juce::MessageBoxOptions()
                .withIconType (juce::MessageBoxIconType::WarningIcon)
                .withTitle ("Unsaved changes")
                .withMessage ("The piece has changes that are not saved. "
                              "Save them before closing?")
                .withButton ("Save")
                .withButton ("Discard")
                .withButton ("Cancel")
                .withAssociatedComponent (this);

            juce::AlertWindow::showAsync (options, [safeMc] (int buttonId)
            {
                if (safeMc == nullptr) return;
                if (buttonId == 1)   // Save
                {
                    safeMc->savePieceWithDialog ([safeMc] (bool saved)
                    {
                        // the app closes only when the piece was written and
                        // nothing changed since - a cancelled chooser, or an
                        // edit made while the save was running, leaves the
                        // window open (the work is not thrown away)
                        if (saved && safeMc != nullptr && ! safeMc->pieceHasUnsavedChanges())
                            JUCEApplication::getInstance()->quit();
                    });
                }
                else if (buttonId == 2)   // Discard
                {
                    // v1.33.4 (L15, part 3): the work is thrown away on
                    // purpose, so the recovery snapshot must not offer it
                    // again at the next start
                    upic::deleteRecoverySnapshot (upic::recoveryDirectory());
                    JUCEApplication::getInstance()->quit();
                }
                // 0 = Cancel: the app stays open
            });
            return false;
        }
    private:
#if JUCE_ANDROID
        // Keeps the window glued to the display across rotations, folds and
        // other display changes (5 Hz - JUCE refreshes the Displays data for
        // us, but never re-applies top-level bounds itself).
        class WindowRefitter final : private juce::Timer
        {
        public:
            explicit WindowRefitter (juce::DocumentWindow& w) : window (w) { startTimerHz (5); }

        private:
            void timerCallback() override
            {
                auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
                if (d == nullptr) return;

                const auto target = (window.getPeer() != nullptr && window.getPeer()->isFullScreen())
                                        ? d->logicalBounds.toNearestInt()
                                        : d->userBounds.toNearestInt();

                if (! target.isEmpty() && window.getBounds() != target)
                    window.setBounds (target);
                // The bars are not re-asserted here: kiosk mode makes JUCE
                // re-apply the hide itself on focus, display and resume
                // changes. Hiding from this tick restarted the system
                // animation every 200 ms - the original flicker.
            }

            juce::DocumentWindow& window;
        };

        std::unique_ptr<WindowRefitter> refitter;
#endif

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(UpicApplication)
