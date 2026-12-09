#pragma once

//==============================================================================
// The shell, as the suites drive and read it.
//
// The shell owns the panels, the editors, the buttons and the combo boxes. A
// check that asks the shell to open something then asserts the owned object's
// open state or its selection; a check that clicks a button or fires the
// editor's callback does so through the same member. The model and the page
// have their own doors; this is the UI half.
//
// These helpers read and drive the members through the one friend,
// `SelfTestAccess`, which `MainComponent` names and this file defines. The
// bodies are the hooks' own, moved here unchanged, so the production header
// keeps no `*ForTest` mirror for them.
//==============================================================================

#include "../MainComponent.h"

struct SelfTestAccess
{
    // --- the open state and the selection ---------------------------------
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

    // --- the transport and the sample material ----------------------------
    static void clickPlay (MainComponent& mc) { mc.playBtn.onClick(); }
    static void clickStop (MainComponent& mc) { mc.stopBtn.onClick(); }

    static void sampleReverse (MainComponent& mc)
    {
        mc.revBtn.setToggleState (! mc.revBtn.getToggleState(), juce::dontSendNotification);
        mc.revBtn.onClick();
    }

    static void sampleRef (MainComponent& mc, double hz)
    {
        mc.drawMatMode = 1;
        mc.refSlider.setValue (hz, juce::dontSendNotification);
        mc.refSlider.onValueChange();
    }

    static void sampleLevel (MainComponent& mc, double level)
    {
        mc.levelSlider.setValue (level, juce::dontSendNotification);
        mc.levelSlider.onValueChange();
    }

    // --- the extraction's preview callbacks -------------------------------
    static void sampleExtractDetect (MainComponent& mc)
    {
        if (mc.sampleExtractPanel == nullptr) return;

        // Use the panel's command callback, not the analysis method alone:
        // the real Detect button also refreshes the published preview route.
        if (mc.sampleExtractPanel->onDetect) mc.sampleExtractPanel->onDetect();
        else mc.sampleExtractPanel->analyse();
    }

    static void sampleExtractAlign (MainComponent& mc)
    {
        if (mc.sampleExtractPanel == nullptr) return;
        if (mc.sampleExtractPanel->onAlign) mc.sampleExtractPanel->onAlign();
        else mc.sampleExtractPanel->alignCycle();
    }

    static void sampleExtractFreeze (MainComponent& mc, double timeSec)
    {
        if (mc.score.onScrubFreezeStart) mc.score.onScrubFreezeStart (timeSec);
    }

    static void sampleExtractFreezeStop (MainComponent& mc)
    {
        if (mc.score.onScrubFreezeStop) mc.score.onScrubFreezeStop();
    }

    static void sampleExtractFreezeCancel (MainComponent& mc)
    {
        if (mc.score.onScrubFreezeCancel) mc.score.onScrubFreezeCancel();
    }

    // --- the workspace and the arc list -----------------------------------
    static void workspaceSplitDrag (MainComponent& mc, double f)
    {
        if (mc.workspaceSplitter.onSplitStart) mc.workspaceSplitter.onSplitStart();
        if (mc.workspaceSplitter.onSplit) mc.workspaceSplitter.onSplit (f);
        if (mc.workspaceSplitter.onSplitEnd) mc.workspaceSplitter.onSplitEnd();
    }

    static void arcListReverse (MainComponent& mc, int page, int arcId, bool reversed)
    {
        if (mc.arcListPanel.onReverseToggled)
            mc.arcListPanel.onReverseToggled (page, arcId, reversed);
    }

    static void arcListMode (MainComponent& mc, int page, int arcId, int mode)
    {
        if (mc.arcListPanel.onModeChosen)
            mc.arcListPanel.onModeChosen (page, arcId, mode);
    }

    static void setEditorsVisible (MainComponent& mc, bool wave, bool env)
    {
        mc.showWaveEd = wave;
        mc.showEnvEd = env;
        mc.waveTog.setToggleState (wave, juce::dontSendNotification);
        mc.envTog.setToggleState (env, juce::dontSendNotification);
        mc.resized();
    }

    static void setArcListVisible (MainComponent& mc, bool on)
    {
        mc.showArcList = on;
        mc.arcListBtn.setToggleState (on, juce::dontSendNotification);
        mc.arcListDirty = true;
        mc.resized();
    }

    // --- the control bindings ---------------------------------------------
    static juce::Component* modulationControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= arrayCount (mc.modulationControls)) return nullptr;
        return mc.modulationControls[(size_t) role].control;
    }

    static juce::Component* modulationControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= arrayCount (mc.modulationControls)) return nullptr;
        return mc.modulationControls[(size_t) role].label;
    }

    static juce::Component* phaseModulationControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= arrayCount (mc.phaseModulationControls)) return nullptr;
        return mc.phaseModulationControls[(size_t) role].control;
    }

private:
    template <typename T, size_t N>
    static int arrayCount (const T (&)[N]) { return (int) N; }
};
