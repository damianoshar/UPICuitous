#pragma once

#include <JuceHeader.h>

#include "CompositionLabComponent.h"
#include "ControlTheme.h"
#include "GuerreroDocument.h"
#include "UiMetrics.h"

#include <functional>

// The unified application's laboratory workspace: a full-window child of the
// host shell holding the common workspace header (Performance | Lab, File and
// the workbench door) above the composition laboratory. It owns no document:
// the host's shared GuerreroDocument is set on it, and the laboratory reads
// that same document and history.
class LabWorkspace : public juce::Component
{
public:
    LabWorkspace();

    // Point the laboratory at the host's shared document (non-owning).
    void setDocument (upic::GuerreroDocument* newDocument);
    CompositionLabComponent& labComponent() noexcept { return lab; }
    const CompositionLabComponent& labComponent() const noexcept { return lab; }
    void stopLabPlayback();

    // Mirror the active workspace in the header's Performance | Lab switch:
    // true lights Lab, false lights Performance.
    void setActiveWorkspace (bool labActive);

    // The host's hooks. The File button hands itself to the shell so the one
    // common File menu opens under it; the workbench and the workspace switch
    // are the host's commands.
    std::function<void (juce::Component*)> onShowFileMenu;
    std::function<void()> onShowPerformance;
    std::function<void()> onShowWorkbench;
    // The laboratory already updated its own views; the host republishes the
    // schedule and refreshes the workbench and its status.
    std::function<void()> onDocumentEdited;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    juce::TextButton performanceButton {"Performance"};
    juce::TextButton labButton {"Lab"};
    juce::TextButton fileButton {"File"};
    juce::TextButton workbenchButton {"Workbench"};
    CompositionLabComponent lab;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LabWorkspace)
};
