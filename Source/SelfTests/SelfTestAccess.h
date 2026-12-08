#pragma once

//==============================================================================
// The shell's UI state, as the suites read it.
//
// The shell owns the panels, the editors and the combo boxes. A check that
// asks the shell to open something then asserts the owned object's open
// state or its selection - the model and the page are read through their own
// doors, this is the other half.
//
// These helpers read the members through the one friend, `SelfTestAccess`,
// which `MainComponent` names and this file defines. The bodies are the
// hooks' own, moved here unchanged, so the production header keeps no
// `*ForTest` mirror for them.
//==============================================================================

#include "SelfTestAccess.h"
#include "../MainComponent.h"

struct SelfTestAccess
{
    static bool freqTableOpen (const MainComponent& mc)            { return mc.freqTableEd.isVisible(); }
    static bool ampTableEditorOpen (const MainComponent& mc)       { return mc.ampTableEd.isVisible(); }
    static bool channelPanelOpen (const MainComponent& mc)         { return mc.channelPanel != nullptr && mc.channelPanel->isVisible(); }
    static bool groupPanelOpen (const MainComponent& mc)           { return mc.groupPanel.isVisible(); }
    static bool seqPanelOpen (const MainComponent& mc)             { return mc.seqPanel.isVisible(); }
    static bool perfViewOpen (const MainComponent& mc)             { return mc.perfView.isVisible(); }
    static bool scoreVisible (const MainComponent& mc)             { return mc.score.isVisible(); }
    static bool viewBarVisible (const MainComponent& mc)           { return mc.viewBar.isVisible(); }
    static bool waveEditorVisible (const MainComponent& mc)        { return mc.waveEd.isVisible(); }
    static bool envelopeEditorVisible (const MainComponent& mc)    { return mc.envEd.isVisible(); }
    static bool arcListPanelVisible (const MainComponent& mc)      { return mc.arcListPanel.isVisible(); }
    static bool workspaceSplitterVisible (const MainComponent& mc) { return mc.workspaceSplitter.isVisible(); }

    static bool sampleExtractPanelOpen (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr && mc.sampleExtractPanel->isVisible();
    }

    static int channelBoxSelection (const MainComponent& mc)   { return mc.channelBox.getSelectedId(); }
    static int ampTableBoxSelection (const MainComponent& mc)  { return mc.ampTableBox.getSelectedId(); }
    static int arcModBoxSelection (const MainComponent& mc)    { return mc.arcModBox.getSelectedId(); }
    static int arcModTargetSelection (const MainComponent& mc) { return mc.arcModTgtBox.getSelectedId(); }
};
