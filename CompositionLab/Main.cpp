#include <JuceHeader.h>

#include "CompositionLabComponent.h"
#include "CompositionLabDocument.h"

#include <iostream>

// Phase 0: the composition laboratory shell. A separate JUCE app that links
// the same JUCE-free engine and the canonical composition document. The score,
// generator lab, 3D station and reductions arrive in later phases.
class CompositionLabApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "CompositionLab"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise (const juce::String& commandLine) override
    {
        juce::StringArray args;
        args.addTokens (commandLine, true);

        // Headless acceptance: load a document, print its counts, exit.
        const int check = args.indexOf ("--check");
        if (check >= 0 && check + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[check + 1]), composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << describeDocument (composition) << '\n';
            }
            quit();
            return;
        }

        const int scoreCheck = args.indexOf ("--score-check");
        if (scoreCheck >= 0 && scoreCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[scoreCheck + 1]), composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else
            {
                std::cout << describeScore (composition) << '\n';
            }
            quit();
            return;
        }

        mainWindow = std::make_unique<MainWindow> (getApplicationName());

        const int document = args.indexOf ("--document");
        if (document >= 0 && document + 1 < args.size())
            mainWindow->getLabComponent().loadDocument (juce::File (args[document + 1]));
    }

    void shutdown() override { mainWindow.reset(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const juce::String&) override {}

    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (juce::String name)
            : DocumentWindow (name, juce::Colours::black, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new CompositionLabComponent(), true);
            centreWithSize (760, 520);
            setVisible (true);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        CompositionLabComponent& getLabComponent()
        {
            return *static_cast<CompositionLabComponent*> (getContentComponent());
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION (CompositionLabApplication)
