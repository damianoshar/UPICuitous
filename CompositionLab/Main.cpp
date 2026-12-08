#include <JuceHeader.h>

#include "CompositionLabComponent.h"
#include "CompositionLabDocument.h"
#include "guerrero/core/CompositionIO.h"
#include "guerrero/core/Segmentation.h"

#include <algorithm>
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

        const int segmentationCheck = args.indexOf ("--segmentation-check");
        if (segmentationCheck >= 0 && segmentationCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[segmentationCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else if (composition.segmentations.empty())
            {
                std::cout << "FAIL no segmentations in the document\n";
                setApplicationReturnValue (1);
            }
            else
            {
                int exact = 0;
                int total = 0;
                bool proportionalAllExact = true;
                for (const auto& segment : composition.segmentations)
                {
                    const auto embedded =
                        guerrero::embedSegmentation (composition, segment);
                    const auto expanded = embedded.success
                        ? guerrero::expandSegmentation (segment, embedded.events)
                        : guerrero::SegmentationResult{};
                    if (! embedded.success || ! expanded.success)
                    {
                        std::cout << "FAIL "
                                  << (embedded.success ? expanded.error : embedded.error)
                                  << '\n';
                        setApplicationReturnValue (1);
                        continue;
                    }
                    int segmentExact = 0;
                    int segmentTotal = 0;
                    for (const auto& mapped : expanded.events)
                    {
                        const auto it = std::find_if (
                            composition.events.begin(), composition.events.end(),
                            [&mapped] (const guerrero::MusicalEvent& original)
                            {
                                return original.id == mapped.id;
                            });
                        if (it == composition.events.end())
                            continue;
                        ++total;
                        ++segmentTotal;
                        if (it->startTime == mapped.startTime
                            && it->duration == mapped.duration)
                        {
                            ++exact;
                            ++segmentExact;
                        }
                    }
                    const bool proportional =
                        segment.relationship
                        != guerrero::SegmentationRelationship::EqualMesh;
                    if (proportional && segmentExact != segmentTotal)
                        proportionalAllExact = false;
                    std::cout << "segment " << segment.id << ": embedded "
                              << embedded.events.size() << ", slots "
                              << segment.slotCount << ", "
                              << (proportional ? "proportional" : "equal mesh")
                              << (embedded.exact ? ", exact" : ", quantised")
                              << ", return " << segmentExact << "/"
                              << segmentTotal << '\n';
                }
                std::cout << "exact " << exact << "/" << total << '\n';
                if (! proportionalAllExact)
                    setApplicationReturnValue (1);
            }
            quit();
            return;
        }

        const int secondLayerCheck = args.indexOf ("--second-layer-check");
        if (secondLayerCheck >= 0 && secondLayerCheck + 1 < args.size())
        {
            guerrero::Composition composition;
            juce::String error;
            if (! loadDocumentFile (juce::File (args[secondLayerCheck + 1]),
                                    composition, error))
            {
                std::cout << "FAIL " << error << '\n';
                setApplicationReturnValue (1);
            }
            else if (composition.segmentations.empty())
            {
                std::cout << "FAIL no segmentations to pour\n";
                setApplicationReturnValue (1);
            }
            else
            {
                const auto& sample = composition.segmentations.front();
                const auto embedded =
                    guerrero::embedSegmentation (composition, sample);
                if (! embedded.success)
                {
                    std::cout << "FAIL " << embedded.error << '\n';
                    setApplicationReturnValue (1);
                }
                else
                {
                    guerrero::EventId nextId = 1;
                    for (const auto& event : composition.events)
                        nextId = std::max (nextId, event.id + 1);
                    for (const auto& event : composition.secondLayer)
                        nextId = std::max (nextId, event.id + 1);
                    for (auto mapped : embedded.events)
                    {
                        mapped.id = nextId++;
                        composition.secondLayer.push_back (mapped);
                    }

                    const auto saved = guerrero::saveComposition (composition);
                    const auto reloaded = saved.success
                        ? guerrero::loadComposition (saved.text)
                        : guerrero::CompositionLoadResult{};
                    if (! saved.success || ! reloaded.success
                        || reloaded.composition.secondLayer.size()
                               != composition.secondLayer.size()
                        || reloaded.composition.segmentations.size()
                               != composition.segmentations.size())
                    {
                        std::cout << "FAIL the pour did not round-trip: saved="
                                  << (int) saved.success << " loaded="
                                  << (int) reloaded.success << " layer "
                                  << (int) composition.secondLayer.size() << "->"
                                  << (int) reloaded.composition.secondLayer.size()
                                  << " segs "
                                  << (int) composition.segmentations.size() << "->"
                                  << (int) reloaded.composition.segmentations.size()
                                  << " '" << saved.error << "' '"
                                  << reloaded.error << "'\n";
                        setApplicationReturnValue (1);
                    }
                    else
                    {
                        std::cout << "poured " << embedded.events.size()
                                  << " events from segment " << sample.id
                                  << " ("
                                  << (sample.relationship
                                              == guerrero::SegmentationRelationship::EqualMesh
                                          ? "equal mesh" : "proportional")
                                  << "), reloaded "
                                  << reloaded.composition.secondLayer.size()
                                  << '\n';
                    }
                }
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
            centreWithSize (980, 680);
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
