#include <JuceHeader.h>
#include "MainComponent.h"
#include "AndroidBars.h"
#include "RecoveryRepository.h"
#include "SelfTests/SelfTest.h"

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
        const double t = juce::jlimit (0.0, mc->pageForTest().durationSec, playhead);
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
        if (commandLine.contains("--selftest"))
        {
            // The headless checks live in SelfTest.cpp - they are much too
            // big for this file.
            if (upic::runSelfTest() > 0)
                std::exit(1);
            quit();
            return;
        }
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
