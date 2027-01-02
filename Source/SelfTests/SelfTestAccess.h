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
// bodies are the hooks' own, moved here unchanged, so the production headers
// keep no `*ForTest` mirror for them.
//==============================================================================

#include "../ExactValue.h"
#include "../MainComponent.h"
#include "../LibraryRepository.h"
#include "../FilePickerService.h"
#include "../../Plugin/PluginSession.h"
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#endif

struct SelfTestAccess
{
    // --- the plugin's session ---------------------------------------------
    static MainComponent& mainComponent (upic::PluginSession& session)
    {
        // The session's component() face is the app component; the editor
        // attaches it, and the suite checks the same object.
        return static_cast<MainComponent&> (session.component());
    }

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
    static void publishGuerreroSchedule (MainComponent& mc)
    {
#if GUERRERO_INTEGRATION
        mc.publishGuerreroSchedule();
#else
        juce::ignoreUnused (mc);
#endif
    }
#if GUERRERO_INTEGRATION
    static const upic::GuerreroScheduleSnapshot* currentGuerreroSchedule (const MainComponent& mc)
    {
        return mc.guerreroScheduleLive;
    }
#endif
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
    static void setMuteWhileDragging (MainComponent& mc, bool mute)
    {
        mc.muteWhileDragging.store (mute, std::memory_order_relaxed);
        mc.muteDragBtn.setToggleState (mute, juce::dontSendNotification);
    }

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

    // --- the mixer channels ------------------------------------------------
    static void channelNew (MainComponent& mc)
    {
        if (mc.channelPanel != nullptr && mc.channelPanel->onNew)
            mc.channelPanel->onNew();
    }

    static void channelDelete (MainComponent& mc)
    {
        if (mc.channelPanel != nullptr && mc.channelPanel->onDelete)
            mc.channelPanel->onDelete();
    }

    static void channelSelect (MainComponent& mc, int i)
    {
        if (mc.channelPanel == nullptr) return;

        auto& p = *mc.channelPanel;
        if (i < 0 || i >= (int) p.shown.size()) return;

        p.sel = i;
        if (p.onSelectIndex) p.onSelectIndex (i);
        p.ensureSelectionVisible();
        p.repaint();
    }

    static void channelMute (MainComponent& mc, bool on)
    {
        if (mc.channelPanel != nullptr)
            mc.channelPanel->muteBtn.setToggleState (on, juce::sendNotificationSync);
    }

    static void channelGain (MainComponent& mc, float v)
    {
        if (mc.channelPanel != nullptr)
            mc.channelPanel->gainSl.setValue (v, juce::sendNotificationSync);
    }

    static void channelGainDragStart (MainComponent& mc)
    {
        if (mc.channelPanel == nullptr) return;

        auto& p = *mc.channelPanel;
        if (p.sel < 0 || p.sel >= (int) p.shown.size()) return;
        if (p.onGainBegin) p.onGainBegin (p.sel);
    }

    static void channelGainDragEnd (MainComponent& mc)
    {
        if (mc.channelPanel == nullptr) return;

        auto& p = *mc.channelPanel;
        if (p.sel < 0 || p.sel >= (int) p.shown.size()) return;
        if (p.onGain) p.onGain (p.sel, (float) p.gainSl.getValue());
        if (p.onGainEnd) p.onGainEnd (p.sel);
    }

    static void channelCurve (MainComponent& mc, const std::vector<upic::EnvPoint>& pts)
    {
        if (mc.channelPanel == nullptr) return;

        auto& p = *mc.channelPanel;
        if (p.sel < 0 || p.sel >= (int) p.shown.size()) return;

        // the same cap the drawn curve obeys
        std::vector<upic::EnvPoint> capped = pts;
        if ((int) capped.size() > ChannelPanel::maxCurvePoints)
            capped.resize ((size_t) ChannelPanel::maxCurvePoints);

        if (p.onCurve) p.onCurve (p.sel, capped);
        p.shown[(size_t) p.sel].envelope = capped;
        p.repaint();
    }

    static void channelRename (MainComponent& mc, const juce::String& n)
    {
        if (mc.channelPanel == nullptr) return;
        mc.channelPanel->nameEd.setText (n, false);
        mc.channelPanel->commitRename();
    }

    static void channelAssign (MainComponent& mc, int id) { mc.setChannelOnSelection (id); }

    static int channelListScroll (const MainComponent& mc)
    {
        return mc.channelPanel != nullptr ? mc.channelPanel->listScroll : 0;
    }

    static int channelListVisibleRows (const MainComponent& mc)
    {
        return mc.channelPanel != nullptr ? mc.channelPanel->visibleRows() : 0;
    }

    static void channelListScroll (MainComponent& mc, int row)
    {
        if (mc.channelPanel != nullptr) mc.channelPanel->scrollListTo (row);
    }

    // --- the groups --------------------------------------------------------
    static void groupNew (MainComponent& mc)
    {
        if (mc.groupPanel.onNew) mc.groupPanel.onNew();
    }

    static void groupDelete (MainComponent& mc)
    {
        if (mc.groupPanel.onDelete) mc.groupPanel.onDelete();
    }

    static void groupAddSel (MainComponent& mc)
    {
        if (mc.groupPanel.onAddSelection) mc.groupPanel.onAddSelection();
    }

    static void groupRemoveSel (MainComponent& mc)
    {
        if (mc.groupPanel.onRemoveSelection) mc.groupPanel.onRemoveSelection();
    }

    static void groupSelectMembers (MainComponent& mc)
    {
        if (mc.groupPanel.onSelectMembers) mc.groupPanel.onSelectMembers();
    }

    static void groupRename (MainComponent& mc, const juce::String& n)
    {
        mc.groupPanel.nameEd.setText (n, false);
        mc.groupPanel.commitRename();
    }

    static void groupMute (MainComponent& mc, bool on)
    {
        mc.groupPanel.muteBtn.setToggleState (on, juce::sendNotificationSync);
    }

    static void groupGain (MainComponent& mc, float v)
    {
        mc.groupPanel.gainSl.setValue (v, juce::sendNotificationSync);
    }

    static void groupTranspose (MainComponent& mc, double v)
    {
        mc.groupPanel.transposeSl.setValue (v, juce::sendNotificationSync);
    }

    static void groupOverride (MainComponent& mc, int kind, int id)
    {
        if (kind < 0 || kind > 3) return;
        mc.groupPanel.overrideBox[kind].setSelectedId (id < 0 ? 1 : id + 2,
                                                       juce::sendNotificationSync);
    }

    // --- the sequence panel ------------------------------------------------
    static void seqRecordToggle (MainComponent& mc)
    {
        if (mc.seqPanel.onRecordToggle) mc.seqPanel.onRecordToggle();
    }

    static void seqPlayToggle (MainComponent& mc)
    {
        if (mc.seqPanel.onPlayToggle) mc.seqPanel.onPlayToggle();
    }

    static void seqClear (MainComponent& mc)
    {
        if (mc.seqPanel.onClear) mc.seqPanel.onClear();
    }

    static void seqLoopToggle (MainComponent& mc)
    {
        if (mc.seqPanel.onLoopToggle) mc.seqPanel.onLoopToggle();
    }

    static void seqSelectPoint (MainComponent& mc, int i)
    {
        auto& p = mc.seqPanel;
        if (p.sel < 0 || i < 0 || i >= (int) p.seqs[(size_t) p.sel].points.size()) return;

        p.selectedPoint = i;
        p.refreshEditButtons();
        p.repaint();
    }

    static void seqTrim (MainComponent& mc)
    {
        if (mc.seqPanel.onTrim) mc.seqPanel.onTrim();
    }

    static void seqDragPoint (MainComponent& mc, int i, double t, int page, double pos)
    {
        auto& p = mc.seqPanel;
        if (p.sel < 0 || i < 0 || i >= (int) p.seqs[(size_t) p.sel].points.size()) return;

        p.selectedPoint = i;
        p.dragPoints = p.seqs[(size_t) p.sel].points;
        auto& pt = p.dragPoints[(size_t) i];
        pt.t = juce::jlimit (0.0, (double) upic::limits::kMaxSequenceSeconds, t);
        pt.page = juce::jlimit (0, p.pageCount() - 1, page);
        pt.pos = juce::jlimit (0.0, p.pageDuration (pt.page), pos);
        std::sort (p.dragPoints.begin(), p.dragPoints.end(),
                   [] (const upic::PerformancePoint& a, const upic::PerformancePoint& b)
                   { return a.t < b.t; });
        if (p.onPointsEdited) p.onPointsEdited (p.dragPoints);
    }

    static void seqReplace (MainComponent& mc)
    {
        if (mc.seqPanel.onReplace) mc.seqPanel.onReplace();
    }

    static void seqAppend (MainComponent& mc, double t, int page, double pos)
    {
        mc.sequenceAppendRecorderPoint (t, page, pos);
    }

    // --- the performance view ----------------------------------------------
    static void perfSetPage (MainComponent& mc, int page)
    {
        mc.perfView.pageBox.setSelectedId (page + 1, juce::sendNotificationSync);
    }

    static int perfSelectedPage (const MainComponent& mc)
    {
        return mc.perfView.pageBox.getSelectedId() - 1;
    }

    static void perfSetScrub (MainComponent& mc, bool on)
    {
        mc.perfView.scrubToggle.setToggleState (on, juce::sendNotificationSync);
    }

    static void perfSetReverse (MainComponent& mc, bool on)
    {
        mc.perfView.reverseToggle.setToggleState (on, juce::sendNotificationSync);
    }

    static void perfSetLoop (MainComponent& mc, bool on)
    {
        mc.perfView.loopToggle.setToggleState (on, juce::sendNotificationSync);
    }

    static void perfSetTempo (MainComponent& mc, double bpm)
    {
        mc.perfView.tempoSlider.setValue (bpm, juce::sendNotificationSync);
    }

    static void perfSetGroupMute (MainComponent& mc, int index, bool on)
    {
        auto& v = mc.perfView;
        if (index < 0 || index >= (int) v.groupRows.size()) return;
        v.groupRows[(size_t) index]->mute.setToggleState (on, juce::sendNotificationSync);
    }

    static void perfSetGroupSolo (MainComponent& mc, int index, bool on)
    {
        auto& v = mc.perfView;
        if (index < 0 || index >= (int) v.groupRows.size()) return;
        v.groupRows[(size_t) index]->solo.setToggleState (on, juce::sendNotificationSync);
    }

    static void perfSetGroupGain (MainComponent& mc, int index, float v)
    {
        auto& view = mc.perfView;
        if (index < 0 || index >= (int) view.groupRows.size()) return;
        view.groupRows[(size_t) index]->gain.setValue (v, juce::sendNotificationSync);
    }

    static void perfSetGroupTranspose (MainComponent& mc, int index, double v)
    {
        auto& view = mc.perfView;
        if (index < 0 || index >= (int) view.groupRows.size()) return;
        view.groupRows[(size_t) index]->transpose.setValue (v, juce::sendNotificationSync);
    }

    static void perfRecord (MainComponent& mc)
    {
        if (mc.perfView.onSequenceRecord) mc.perfView.onSequenceRecord();
    }

    static int perfTrajectoryPoints (const MainComponent& mc)
    {
        return mc.perfView.trajectoryPointCount();
    }

    static void perfAddTrajectoryPoint (MainComponent& mc, int page, double pos, double t)
    {
        mc.perfView.addTrajectoryPoint (page, pos, t);
    }

    // --- the sample extraction panel --------------------------------------
    static bool sampleExtractEscape (MainComponent& mc)
    {
        if (mc.sampleExtractPanel == nullptr) return false;
        return mc.sampleExtractPanel->keyPressed (
            juce::KeyPress (juce::KeyPress::escapeKey));
    }

    static void sampleExtractPreview (MainComponent& mc)
    {
        mc.previewSampleExtract();
    }

    static void cancelSampleExtractPreviewGeneration (MainComponent& mc,
                                                      std::uint64_t generation)
    {
        mc.cancelSampleExtractPreviewGeneration (generation);
    }

    static int sampleExtractCycleLength (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->cycleInfo.lengthSamples : 0;
    }

    static int sampleExtractCycleStart (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->cycleInfo.startSample : 0;
    }

    static int sampleExtractSourceSlotId (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->sourceSlotId() : -1;
    }

    static std::vector<upic::EnvPoint> sampleExtractEnvelopePoints (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->envPts : std::vector<upic::EnvPoint>();
    }

    static int sampleExtractAnalysisChannel (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->analysisChannel : -1;
    }

    static int sampleExtractSourceChannelCount (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
             ? mc.sampleExtractPanel->sourceChannelCount() : 0;
    }

    static void sampleExtractSelectChannel (MainComponent& mc, int channel)
    {
        auto* p = mc.sampleExtractPanel.get();
        if (p == nullptr) return;

        if (channel >= 0 && channel < p->sourceChannelCount())
        {
            p->channelSelectionExplicit = true;
            p->analysisChannel = channel;
            p->channelBox.setSelectedId (channel + 1, juce::dontSendNotification);
            p->analyse();
        }

        if (p->isPreviewOn())
            mc.restartSampleExtractPreview();
    }

    static bool sampleExtractPreviewRequestedExtracted (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
            && mc.sampleExtractPanel->previewRequestedExtracted;
    }

    static void sampleExtractSetEnvelopeMode (MainComponent& mc, upic::EnvelopeMode newMode)
    {
        auto* p = mc.sampleExtractPanel.get();
        if (p == nullptr) return;

        p->mode = newMode;
        p->modeBox.setSelectedId (newMode == upic::EnvelopeMode::Peak ? 2 : 1,
                                  juce::dontSendNotification);
        p->extractEnvelopePoints();
        p->updateInfo();
    }

    static bool sampleExtractPreviewMatchesWave (const MainComponent& mc, int waveId)
    {
        const auto* preview = previewWaveform (mc);
        if (preview == nullptr) return false;

        for (const auto& wave : mc.waveforms)
        {
            if (wave.id != waveId || wave.samples.size() != preview->samples.size()) continue;
            return std::memcmp (wave.samples.data(), preview->samples.data(),
                                wave.samples.size() * sizeof (float)) == 0;
        }
        return false;
    }

    static bool sampleExtractSnapshotMatchesPreview (const MainComponent& mc)
    {
        const auto* preview = previewWaveform (mc);
        if (preview == nullptr
            || mc.publishedSampleExtractPreview.state.route != SampleExtractRoute::extracted)
            return false;

        // Read the isolated vector directly. The renderer's route accessor is
        // deliberately not part of this check: a renderer that accidentally
        // selected the piece's same-id wave must fail this test.
        const auto& routeWaves = mc.publishedSampleExtractPreview.waves;
        if (routeWaves.size() != 1 || preview->samples.size() != routeWaves.front().samples.size())
            return false;
        return std::memcmp (preview->samples.data(), routeWaves.front().samples.data(),
                            preview->samples.size() * sizeof (float)) == 0;
    }

    // --- the waveform editor's trim ---------------------------------------
    static bool setSampleRegion (WaveformEditor& ed, int startFrame, int endFrame)
    {
        const juce::ScopedLock modelSl (ed.modelLock != nullptr ? *ed.modelLock : ed.dummyLock);
        auto* s = ed.currentSampleMutable();
        if (s == nullptr) return false;
        const int n = s->totalFrames();
        if (n <= 0) return false;
        s->loopStart = juce::jlimit (0, n - 1, startFrame);
        s->loopEnd = juce::jlimit (s->loopStart + 1, n, endFrame);
        ed.repaint();
        return true;
    }

    static bool trimSample (WaveformEditor& ed, int startFrame, int endFrame)
    {
        {
            const juce::ScopedLock modelSl (ed.modelLock != nullptr ? *ed.modelLock : ed.dummyLock);
            if (ed.currentSampleMutable() == nullptr) return false;
        }
        if (ed.onSampleEditStart && ! ed.onSampleEditStart()) return false;
        const bool ok = setSampleRegion (ed, startFrame, endFrame);
        if (ok && ed.onSampleChanged) ed.onSampleChanged();
        if (ed.onSampleEditEnd) ed.onSampleEditEnd();
        return ok;
    }

    static bool trimSample (MainComponent& mc, int startFrame, int endFrame)
    {
        return trimSample (mc.waveEd, startFrame, endFrame);
    }

    static juce::Rectangle<int> waveEditorBounds (const MainComponent& mc)
    {
        return mc.waveEd.getBounds();
    }

    static juce::Rectangle<int> envelopeEditorBounds (const MainComponent& mc)
    {
        return mc.envEd.getBounds();
    }

    // --- the amplitude and frequency table editors ------------------------
    static void ampTableSelect (MainComponent& mc, int i)
    {
        auto& ed = mc.ampTableEd;
        if (i < 0 || i >= (int) ed.bank.size()) return;
        ed.sel = i;
        ed.nameEd.setText (ed.bank[(size_t) i].name, false);
        ed.library.selectAsset (ed.bank[(size_t) i].id);
        if (ed.onSelectIndex) ed.onSelectIndex (ed.sel);
        ed.repaint();
    }

    static void ampTableDraw (MainComponent& mc, const std::vector<upic::EnvPoint>& pts)
    {
        mc.ampTableEd.commitCurve (pts);
    }

    static void ampTableNew (MainComponent& mc)
    {
        if (mc.ampTableEd.onNew) mc.ampTableEd.onNew();
    }

    static void ampTableDuplicate (MainComponent& mc)
    {
        if (mc.ampTableEd.onDuplicate) mc.ampTableEd.onDuplicate();
    }

    static void ampTableDelete (MainComponent& mc)
    {
        if (mc.ampTableEd.onDelete) mc.ampTableEd.onDelete();
    }

    static void ampTableAssign (MainComponent& mc, int id)
    {
        mc.applyAmpTableToSelection (id);
    }

    static void freqTableCommitCurve (MainComponent& mc,
                                      const std::vector<upic::TablePoint>& pts)
    {
        auto& ed = mc.freqTableEd;
        if (ed.onCommitCurve) ed.onCommitCurve (pts);
        ed.shownDef.points = pts;
        ed.shownDef.editable = true;
        ed.repaint();
    }

    static void freqTableCommitFlags (MainComponent& mc)
    {
        mc.freqTableEd.commitFlags();
    }

    // --- the library managers ---------------------------------------------
    static int libraryItemCount (const LibraryManager& lib)
    {
        return (int) lib.activeItems().size();
    }

    static int libraryUses (const LibraryManager& lib, int index)
    {
        const auto& list = lib.activeItems();
        return index >= 0 && index < (int) list.size() ? list[(size_t) index].uses : -1;
    }

    static bool libraryIsRenameMode (const LibraryManager& lib)
    {
        return lib.mode == LibraryManager::Mode::rename;
    }

    static bool libraryIsDeleteMode (const LibraryManager& lib)
    {
        return lib.mode == LibraryManager::Mode::remove;
    }

    static int libraryUserItemCount (const LibraryManager& lib)
    {
        return (int) lib.userItems.size();
    }

    static int librarySelectedAssetId (const LibraryManager& lib)
    {
        return lib.selectedAssetId();
    }

    static juce::String librarySelectedFileName (const LibraryManager& lib)
    {
        return lib.selectedFileName();
    }

    static void librarySetSource (LibraryManager& lib, bool user)
    {
        lib.setSource (user ? LibraryManager::Source::User : LibraryManager::Source::Piece);
    }

    static void librarySelectIndex (LibraryManager& lib, int index)
    {
        lib.selected = index;
        if (lib.selector != nullptr)
            lib.selector->setSelectedId (index + 1, juce::dontSendNotification);
        lib.updateButtons();
    }

    // The shell's five managers, chosen the way the user library names them.
    static LibraryManager& libraryManager (MainComponent& mc, upic::UserAssetKind kind)
    {
        switch (kind)
        {
            case upic::UserAssetKind::Wave:      return mc.waveLib;
            case upic::UserAssetKind::Envelope:  return mc.envLib;
            case upic::UserAssetKind::AmpTable:  return mc.ampTableEd.library;
            case upic::UserAssetKind::FreqTable: return mc.freqTableEd.library;
            case upic::UserAssetKind::Sequence:  return mc.seqPanel.library;
        }
        return mc.waveLib;
    }

    static int libraryItemCount (MainComponent& mc, upic::UserAssetKind kind)
    {
        return libraryItemCount (libraryManager (mc, kind));
    }

    static int libraryUses (MainComponent& mc, upic::UserAssetKind kind, int index)
    {
        return libraryUses (libraryManager (mc, kind), index);
    }

    static bool libraryIsRenameMode (MainComponent& mc, upic::UserAssetKind kind)
    {
        return libraryIsRenameMode (libraryManager (mc, kind));
    }

    static bool libraryIsDeleteMode (MainComponent& mc, upic::UserAssetKind kind)
    {
        return libraryIsDeleteMode (libraryManager (mc, kind));
    }

    static int libraryUserItemCount (MainComponent& mc, upic::UserAssetKind kind)
    {
        return libraryUserItemCount (libraryManager (mc, kind));
    }

    static int librarySelectedAssetId (MainComponent& mc, upic::UserAssetKind kind)
    {
        return librarySelectedAssetId (libraryManager (mc, kind));
    }

    static juce::String librarySelectedFileName (MainComponent& mc, upic::UserAssetKind kind)
    {
        return librarySelectedFileName (libraryManager (mc, kind));
    }

    static void librarySetSource (MainComponent& mc, upic::UserAssetKind kind, bool user)
    {
        librarySetSource (libraryManager (mc, kind), user);
    }

    static void librarySelectIndex (MainComponent& mc, upic::UserAssetKind kind, int index)
    {
        librarySelectIndex (libraryManager (mc, kind), index);
    }

    // --- the library repository's redirect --------------------------------
    static void setLibraryRoot (const juce::File& root)
    {
        upic::library_repository::rootOverride() = root;
    }

    static void clearLibraryRoot()
    {
        upic::library_repository::rootOverride() = juce::File();
    }

    static bool libraryRootIsOverridden()
    {
        return upic::library_repository::rootOverride() != juce::File();
    }

    // --- the shell's library commands -------------------------------------
    static bool libraryPublishWave (MainComponent& mc)             { return mc.libraryPublishWave(); }
    static bool libraryPublishEnvelope (MainComponent& mc)         { return mc.libraryPublishEnvelope(); }
    static bool libraryPublishAmpTable (MainComponent& mc)         { return mc.libraryPublishAmpTable(); }
    static bool libraryPublishFreqTable (MainComponent& mc)        { return mc.libraryPublishFreqTable(); }
    static bool libraryPublishSequence (MainComponent& mc)         { return mc.libraryPublishSequence(); }

    static bool libraryImportWaveTransaction (MainComponent& mc)
    {
        mc.beginEdit ("Import the wavetable");
        const bool ok = mc.libraryImportWave();
        mc.endEdit();
        return ok;
    }

    static bool libraryImportEnvelopeTransaction (MainComponent& mc)
    {
        mc.beginEdit ("Import the envelope");
        const bool ok = mc.libraryImportEnvelope();
        mc.endEdit();
        return ok;
    }

    static bool libraryImportAmpTableTransaction (MainComponent& mc)
    {
        mc.beginEdit ("Import the amplitude table");
        const bool ok = mc.libraryImportAmpTable();
        mc.endEdit();
        return ok;
    }

    static bool libraryImportFreqTableTransaction (MainComponent& mc)
    {
        mc.beginEdit ("Import the frequency table");
        const bool ok = mc.libraryImportFreqTable();
        mc.endEdit();
        return ok;
    }

    static bool libraryImportSequenceTransaction (MainComponent& mc)
    {
        mc.beginEdit ("Import the performance sequence");
        const bool ok = mc.libraryImportSequence();
        mc.endEdit();
        return ok;
    }

    static void refreshUserLibrary (MainComponent& mc, upic::UserAssetKind kind)
    {
        mc.refreshUserLibraryBoxes (kind);
    }

    static juce::String lastUserLibraryFailureText (const MainComponent& mc)
    {
        return mc.lastUserLibraryFailureText;
    }

    static juce::Rectangle<int> waveLibraryBounds (const MainComponent& mc)     { return mc.waveLib.getBounds(); }
    static juce::Rectangle<int> envelopeLibraryBounds (const MainComponent& mc) { return mc.envLib.getBounds(); }

    // --- the score canvas --------------------------------------------------
    static juce::Rectangle<float> timeStripHitRect (const ScoreEditor& ed)
    {
        return ed.timeStripHitRect();
    }

    static juce::Rectangle<float> zoneRect (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return {};
        for (auto& z : ed.page->zones) if (z.id == id) return ed.zoneRect (z);
        return {};
    }

    static double zoneTime (const ScoreEditor& ed, int id, int which)
    {
        if (ed.page == nullptr) return -1.0;
        for (auto& z : ed.page->zones)
            if (z.id == id) return which == 0 ? z.t0 : z.t1;
        return -1.0;
    }

    static void beginZoneDrag (ScoreEditor& ed, juce::Point<float> pos)
    {
        ed.beginZoneDrag (pos);
    }

    static void dragZoneTo (ScoreEditor& ed, juce::Point<float> pos)
    {
        ed.dragZoneTo (pos);
    }

    static bool commitLine (ScoreEditor& ed, juce::Point<float> p0, juce::Point<float> p1)
    {
        return ed.commitLine (p0, p1);
    }

    // D3: the Cut tool's model commands, driven directly for the refusal and
    // invariant checks; the suite also drives the tool with pointer events.
    static bool setSelectedInterpolation (ScoreEditor& ed, int mode)
    {
        return ed.setSelectedInterpolation (mode);
    }

    static bool beautify (ScoreEditor& ed, int command,
                          const std::map<int, std::pair<int, int>>* ranges = nullptr)
    {
        return ed.applyBeautify (command, ranges);
    }

    static bool generateHarmonics (ScoreEditor& ed, int highest, bool fundamental, const juce::String& name)
    {
        return ed.generateHarmonics (highest, fundamental, name);
    }

    static void arrayArcs (ScoreEditor& ed, int count, double seconds, double semitones)
    {
        ed.arrayArcs (count, seconds, semitones);
    }

    static bool splitArcAt (ScoreEditor& ed, int id, double t)
    {
        return ed.splitArcAt (id, t);
    }

    static bool trimArc (ScoreEditor& ed, int id, double t0, double t1)
    {
        return ed.trimArc (id, t0, t1);
    }

    static bool joinArcs (ScoreEditor& ed, int idA, int idB)
    {
        return ed.joinArcs (idA, idB);
    }

    static int cutPreviewArc (const ScoreEditor& ed)       { return ed.cutArcId; }
    static bool cutPreviewDragging (const ScoreEditor& ed) { return ed.cutDragging; }
    static bool cutPreviewJoinFrom (const ScoreEditor& ed) { return ed.cutHasJoinFrom; }
    static bool cutPreviewJoinTo (const ScoreEditor& ed)   { return ed.cutHasJoinTo; }

    // D4: the symmetry and harmonic brush preview and labels, driven the way
    // the renderer drives them (no model change).
    static int symmetryGhostCount (ScoreEditor& ed)
    {
        ed.buildSymmetryPreview();
        return (int) ed.symmetryGhostPts.size();
    }

    static std::vector<std::vector<juce::Point<float>>> symmetryGhosts (ScoreEditor& ed)
    {
        ed.buildSymmetryPreview();
        return ed.symmetryGhostPts;
    }

    static bool symmetryAxesShown (ScoreEditor& ed, bool& timeAxis, bool& pitchAxis)
    {
        ed.buildSymmetryPreview();
        timeAxis = ed.symmetryShowTimeAxis;
        pitchAxis = ed.symmetryShowPitchAxis;
        return timeAxis || pitchAxis;
    }

    static juce::String gestureLabel (const ScoreEditor& ed, const juce::String& base)
    {
        return ed.gestureLabel (base);
    }

    // D5: the stamp and repeat brush - the picker, the last-touched arc and
    // the preview outline (built the way the renderer builds it).
    static int stampArcId (const ScoreEditor& ed) { return ed.pickStampArcId(); }
    static int lastTouchedArcId (const ScoreEditor& ed) { return ed.lastTouchedArcId; }
    static bool stampPreviewShown (const ScoreEditor& ed) { return ed.stampPreviewShown; }
    static juce::String toolName (const ScoreEditor& ed) { return ed.toolName(); }

    static std::vector<juce::Point<float>> stampPreviewPoints (ScoreEditor& ed)
    {
        ed.buildStampPreview();
        return ed.stampPreviewPts;
    }

    // D6: the Measure tool's transient overlay and readout.
    static bool measureShown (const ScoreEditor& ed)       { return ed.measureShown; }
    static bool measureDragging (const ScoreEditor& ed)    { return ed.measureDragging; }
    static juce::Point<float> measureA (const ScoreEditor& ed) { return ed.measureA; }
    static juce::Point<float> measureB (const ScoreEditor& ed) { return ed.measureB; }
    static upic::measure::Readout measureReadout (const ScoreEditor& ed)
    {
        return ed.measureReadout();
    }
    static juce::String measureText (const ScoreEditor& ed) { return ed.measureReadoutText(); }

    // D7: geometry magnets, angle lock and guide layers.
    static bool snapToGeometryState (const ScoreEditor& ed) { return ed.snapToGeometry; }
    static bool snapMarkerShown (const ScoreEditor& ed)     { return ed.snapMarkerShown; }
    static juce::Point<float> snapMarkerPos (const ScoreEditor& ed) { return ed.snapMarkerPos; }
    static juce::String snapMarkerLabel (const ScoreEditor& ed)     { return ed.snapMarkerLabel; }
    static upic::geom_snap::Kind measureSnapA (const ScoreEditor& ed) { return ed.measureSnapA; }
    static upic::geom_snap::Kind measureSnapB (const ScoreEditor& ed) { return ed.measureSnapB; }
    static bool angleLockedGesture (const ScoreEditor& ed) { return ed.angleLockedGesture; }
    static int geometryTargetCount (const ScoreEditor& ed)
    {
        std::vector<upic::geom_snap::Target> targets;
        ed.buildGeometryTargets (targets);
        return (int) targets.size();
    }
    static std::vector<upic::geom_snap::Target> geometryTargets (const ScoreEditor& ed)
    {
        std::vector<upic::geom_snap::Target> targets;
        ed.buildGeometryTargets (targets);
        return targets;
    }
    static upic::geom_snap::Scale geometrySnapScale (const ScoreEditor& ed)
    {
        return ed.geometrySnapScale();
    }
    static bool geometrySnapPoint (const ScoreEditor& ed, double& t, double& f,
                                   upic::geom_snap::Kind* kind = nullptr)
    {
        upic::geom_snap::Result r;
        const bool hit = ed.geometrySnapPoint (t, f, &r);
        if (kind != nullptr) *kind = hit ? r.target.kind : upic::geom_snap::Kind::none;
        return hit;
    }
    static void quantizeXY (const ScoreEditor& ed, double& t, double& f, bool allowGeometry)
    {
        ed.quantizeXY (t, f, allowGeometry);
    }
    static juce::Point<float> snapMeasurePoint (const ScoreEditor& ed, juce::Point<float> p,
                                                upic::geom_snap::Kind* kind = nullptr)
    {
        upic::geom_snap::Kind k = upic::geom_snap::Kind::none;
        const auto out = ed.snapMeasurePoint (p, k);
        if (kind != nullptr) *kind = k;
        return out;
    }

    static bool commitStroke (ScoreEditor& ed, const std::vector<juce::Point<float>>& points)
    {
        ed.strokePts.clear();
        for (const auto& point : points)
            ed.strokePts.push_back ({ point, 1.0f });
        const bool added = ed.commitStroke();
        ed.strokePts.clear();
        return added;
    }

    static bool lastArcPointsSorted (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return false;
        const auto& pts = ed.page->arcs.back().points;
        for (size_t i = 1; i < pts.size(); ++i)
            if (pts[i].t < pts[i - 1].t) return false;
        return true;
    }

    static bool lastArcHasStaircase (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return false;
        const auto& pts = ed.page->arcs.back().points;
        for (size_t i = 1; i < pts.size(); ++i)
            if (std::abs (pts[i].t - pts[i - 1].t) < 1e-9
                && std::abs (pts[i].freq - pts[i - 1].freq) > 1e-9)
                return true;
        return false;
    }

    static std::vector<double> lastArcFreqs (const ScoreEditor& ed)
    {
        std::vector<double> f;
        if (ed.page == nullptr || ed.page->arcs.empty()) return f;
        for (auto& p : ed.page->arcs.back().points) f.push_back (p.freq);
        return f;
    }

    static int lastArcPointCount (const ScoreEditor& ed)
    {
        if (ed.page == nullptr || ed.page->arcs.empty()) return 0;
        return (int) ed.page->arcs.back().points.size();
    }

    static void applyZoneMenu (ScoreEditor& ed, int id, int action)
    {
        ed.applyZoneMenu (id, action);
    }

    static juce::String remaindersText (const std::vector<int>& r)
    {
        return ScoreEditor::remaindersText (r);
    }

    static int zoneSieveM (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -1;
        for (auto& z : ed.page->zones) if (z.id == id) return z.m;
        return -1;
    }

    static std::vector<int> zoneSieveR (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return {};
        for (auto& z : ed.page->zones) if (z.id == id) return z.remainders;
        return {};
    }

    static double zoneTimeGrid (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -1.0;
        for (auto& z : ed.page->zones) if (z.id == id) return z.timeGrid;
        return -1.0;
    }

    static double zoneStickiness (const ScoreEditor& ed, int id)
    {
        if (ed.page == nullptr) return -2.0;
        for (auto& z : ed.page->zones) if (z.id == id) return z.stickiness;
        return -2.0;
    }

    static std::vector<int> arcsNear (const ScoreEditor& ed, juce::Point<float> pos, float maxD = -1.0f)
    {
        return ed.hitTester().arcsNear (pos, maxD);
    }

    static int pickArc (const ScoreEditor& ed, juce::Point<float> pos)
    {
        return ed.hitTester().pickArc (pos);
    }

    // U9b: the arc whose endpoint is under pos, or -1. The endpoint index and
    // distance are not part of the contract the rows ask about.
    static int pickArcEndpoint (const ScoreEditor& ed, juce::Point<float> pos,
                                float maxD = -1.0f)
    {
        return ed.hitTester().pickArcEndpoint (pos, maxD).arcId;
    }

    // U9b: the point the dot-grab finds, as "arc:index", or empty.
    static juce::String pickPointRef (const ScoreEditor& ed, juce::Point<float> pos)
    {
        const auto ref = ed.hitTester().pickPoint (pos);
        return ref ? juce::String (ref->arcId) + ":" + juce::String (ref->index) : juce::String();
    }

    // U9b: the arc the Cut tool is holding, without the click that would cut it.
    // The highlight is the canvas's second drawing of an arc and only shows while
    // the tool has one; -1 takes the mark off the page.
    static void setCutArc (ScoreEditor& ed, int arcId)
    {
        ed.cutArcId = arcId;
    }

    static int pickZone (const ScoreEditor& ed, juce::Point<float> pos)
    {
        return ed.hitTester().pickZone (pos);
    }

    static int zoneHandleAt (const ScoreEditor& ed, int zoneId, juce::Point<float> pos)
    {
        if (ed.page == nullptr) return 0;
        for (const auto& z : ed.page->zones)
            if (z.id == zoneId) return ed.hitTester().zoneHandleAt (z, pos);
        return 0;
    }

    // --- the engine and the audio host -------------------------------------
    static void prepareSource (upic::StandaloneAudioHost& host, double sampleRate, int blockSize)
    {
        host.prepareSource (sampleRate, blockSize, 0, 2);
    }

    static juce::AudioSource& source (const upic::StandaloneAudioHost& host)
    {
        return host.source_;
    }

    static double preparedSampleRate (const upic::StandaloneAudioHost& host)
    {
        return host.sampleRate_;
    }

    static int preparedBlockSize (const upic::StandaloneAudioHost& host)
    {
        return host.blockSize_;
    }

    static void setGuardLimit (UpicEngine& engine, int limit)
    {
        engine.guardMaxArcs = juce::jmax (0, limit);
        engine.guardAdaptive = false;
    }

    static float guardGain (const UpicEngine& engine, int id)
    {
        return engine.guardGainOf (id);
    }

    static int poolCapacity() { return UpicEngine::kPoolCapacity; }

    static bool voicePoolLimits (UpicEngine& engine)
    {
        const int cap = poolCapacity();
        auto exercise = [&] (auto acquire)
        {
            const auto drops = engine.droppedVoiceRequests();
            for (int id = 1; id <= cap; ++id)
                if ((engine.*acquire) (id) == nullptr) return false;
            if ((engine.*acquire) (cap + 1) != nullptr || engine.droppedVoiceRequests() != drops + 1)
                return false;
            engine.noteOffArc (1);
            if ((engine.*acquire) (cap + 1) == nullptr) return false;
            engine.reset();
            return (engine.*acquire) (1) != nullptr;
        };
        return exercise (&UpicEngine::acquirePmSlot) && exercise (&UpicEngine::acquireAdditiveSlot)
            && exercise (&UpicEngine::acquireSampleSlot) && exercise (&UpicEngine::acquireLiveSlot);
    }

    static int activeVoiceCount (const UpicEngine& engine)
    {
        // The oscillator phase slots are not counted: the phase is
        // free-running state that survives a reset on purpose (v1.15), so a
        // stopped piece still has one. The sounding pools - sample, phase
        // modulation, the additive bank and live - are the ones a stuck voice
        // would live in, and reset() empties them.
        int count = 0;
        for (const auto& s : engine.sampleVoices) if (s.id >= 0) ++count;
        for (const auto& s : engine.pmVoices)     if (s.id >= 0) ++count;
        for (const auto& s : engine.additiveVoices) if (s.id >= 0) ++count;
        for (const auto& s : engine.liveShift)    if (s.id >= 0) ++count;
        return count;
    }

    static int activeVoiceCount (const MainComponent& mc)
    {
        return activeVoiceCount (mc.engine);
    }

    // How many ids the oscillator phase pool is holding. Counted separately from
    // activeVoiceCount because reset() empties the sounding pools and deliberately
    // leaves this one alone (v1.15), so its occupancy is what a whole performance
    // accumulates rather than what a page is sounding.
    static int phaseOccupancy (const UpicEngine& engine)
    {
        int count = 0;
        for (const auto& s : engine.phases) if (s.id >= 0) ++count;
        return count;
    }

    // U31: a released pool keeps its size and its floats - releasePhaseSlots clears ids only
    // (UpicEngine.cpp:974) - so occupancy alone cannot tell "destroyed" from "unreachable". These three
    // read the pool's shape and the contents of one slot by index, which is the only way to name a slot
    // whose id has been wiped.
    static int phasePoolSize (const UpicEngine& engine)
    {
        return (int) engine.phases.size();
    }

    static int phaseIdAt (const UpicEngine& engine, int i)
    {
        return i >= 0 && (size_t) i < engine.phases.size() ? engine.phases[(size_t) i].id : -2;
    }

    static double phaseValueAt (const UpicEngine& engine, int i)
    {
        return i >= 0 && (size_t) i < engine.phases.size() ? engine.phases[(size_t) i].phase : -1.0;
    }

    // The two buffers prepare() sizes behind its `if (blockSize > 0)` guard (:34). Their sizes are what
    // a render is judged against at :253 and :266, so a row that asks what an un-sized prepare leaves
    // needs them rather than the engine's silence.
    static int scratchSamples (const UpicEngine& engine) { return (int) engine.scratch.size(); }
    static int chanBufSamples (const UpicEngine& engine) { return (int) engine.chanBuf.size(); }

    static void injectRaw (MidiHub& hub, int type, int channel, int number, int value)
    {
        hub.publishRaw (type, channel, number, value);
    }

    static void setHubSeams (MidiHub& hub, MidiHub::DeviceList list, MidiHub::Opener opener)
    {
        hub.deviceList = std::move (list);
        hub.opener = std::move (opener);
    }

    // --- the document, the banks and the libraries -------------------------
    static upic::DocumentSession& document (MainComponent& mc)             { return mc.document; }
    static const upic::DocumentSession& document (const MainComponent& mc) { return mc.document; }
    static const std::vector<upic::Waveform>& waveforms (const MainComponent& mc)             { return mc.waveforms; }
    static const std::vector<upic::Envelope>& envelopes (const MainComponent& mc)             { return mc.envelopes; }
    // D17: the envelope tools' tests set up a known curve before a command.
    static std::vector<upic::Envelope>& envelopesMut (MainComponent& mc)                      { return mc.envelopes; }
    static EnvelopeEditor& envEditor (MainComponent& mc)                                       { return mc.envEd; }
    static juce::TextButton& envPercussivePreset (MainComponent& mc)                          { return mc.ePerc; }
    static const std::vector<upic::Channel>& channels (const MainComponent& mc)               { return mc.channels; }
    static const std::vector<upic::PerformanceSequence>& sequences (const MainComponent& mc)  { return mc.sequences; }
    static const std::vector<upic::AmplitudeTable>& ampTables (const MainComponent& mc)       { return mc.ampTables; }
    static const upic::SnapshotPublisher& snapshotPublisher (const MainComponent& mc)         { return mc.snapshotPublisher; }
    static upic::SnapshotPublisher& snapshotPublisher (MainComponent& mc)                 { return mc.snapshotPublisher; }
    // D7: guide commands and the geometry magnet quick toggle.
    static void addGuideAtPlayhead (MainComponent& mc, bool vertical) { mc.addGuideAtPlayhead (vertical); }
    static void removeAllGuides (MainComponent& mc)                   { mc.removeAllGuides(); }
    static void setSnapToGeometryUi (MainComponent& mc, bool on)      { mc.setSnapToGeometryUi (on); }
    static int waveformUseCount (const MainComponent& mc, int id)   { return mc.waveUseCount (id); }
    static int envelopeUseCount (const MainComponent& mc, int id)   { return mc.envelopeUseCount (id); }
    static juce::String flashMessage (const MainComponent& mc)      { return mc.flashMsg; }
    static bool waveFromSelectedSlot (MainComponent& mc)            { return mc.waveFromSelectedSlot(); }

    // --- the OSC receiver, the audio runtime and the preview router --------
    static int oscPort (const MainComponent& mc)                    { return mc.osc.getPort(); }
    static int oscMulticastPort (const MainComponent& mc)           { return mc.osc.getMulticastPort(); }
    static juce::String oscMulticastGroup (const MainComponent& mc) { return mc.osc.getMulticastGroup(); }
    static bool oscEnabled (const MainComponent& mc)                { return mc.osc.isEnabled(); }
    static void useEphemeralOscPort (MainComponent& mc)
    {
        mc.osc.setPort (0);
        mc.osc.setMulticastEnabled (false);
    }
    static void mixDrawingTone (MainComponent& mc, float* buffer, int samples)
    {
        mc.audioRuntime.mixDrawingTone (buffer, nullptr, samples, 48000.0, 1.0f, true);
    }
    static bool audioPreparationIsCurrent (const MainComponent& mc) { return mc.audioRuntime.audioIsPrepared(); }
    static std::uint64_t audioPreparationGeneration (const MainComponent& mc)
    {
        return mc.audioRuntime.publishedGeneration();
    }
    static std::uint64_t audioRequestedPreparationGeneration (const MainComponent& mc)
    {
        return mc.audioRuntime.requestedGeneration();
    }
    static const upic::AudioRuntime& audioRuntime (const MainComponent& mc) { return mc.audioRuntime; }
    static const upic::StandaloneAudioHost* standaloneAudioHost (const MainComponent& mc)
    {
        return mc.standaloneAudioHost.get();
    }
    static const upic::PreviewRouter& previewRouter (const MainComponent& mc) { return mc.previewRouter; }
    static AudioPreviewRoute audioPreviewRoute (const MainComponent& mc)      { return mc.previewRouter.route(); }
    static std::uint64_t audioPreviewRouteGeneration (const MainComponent& mc)
    {
        return mc.previewRouter.routeGeneration();
    }
    static std::uint64_t ordinaryPreviewGeneration (const MainComponent& mc)
    {
        return mc.previewRouter.ordinaryGeneration();
    }
    static std::uint64_t ordinaryPreviewCoherenceFailureCount (const MainComponent& mc)
    {
        return mc.previewRouter.coherenceFailureCount();
    }
    static SampleExtractRoute sampleExtractPreviewRoute (const MainComponent& mc)
    {
        return mc.sampleExtractPreviewState.route;
    }
    static uint64_t sampleExtractPreviewGeneration (const MainComponent& mc)
    {
        return mc.sampleExtractPreviewState.generation;
    }
    static bool audioFreezeActive (const MainComponent& mc)     { return mc.audioFreezeActive; }
    static bool audioFreezeExpired (const MainComponent& mc)    { return mc.audioFreezeExpired; }
    static std::uint64_t audioFreezeGeneration (const MainComponent& mc)
    {
        return mc.audioFreezeGeneration;
    }

    // the scrub preview's freeze window, straight off the router's snapshot
    static bool scrubPreviewActive (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().scrubActive;
    }
    static bool scrubFreezeActive (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().freezeActive;
    }
    static int scrubPreviewRemaining (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().scrubRemaining;
    }
    static double scrubFreezeStopAt (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().freezeStopAtMs;
    }
    static double scrubFreezeTransitionStart (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().transitionStartMs;
    }
    static double scrubFreezeTransitionEnd (const MainComponent& mc)
    {
        return mc.previewRouter.copyOrdinaryState().transitionEndMs;
    }

    // --- the tables, the sequences and the page ----------------------------
    static int freqTablePage (const MainComponent& mc)              { return mc.freqTablePage; }
    static int freqTableSpace (const MainComponent& mc)             { return mc.freqTableSpace; }
    static int convertedTableSpace (const MainComponent& mc)        { return mc.convertedTableSpace; }
    static bool transformArcs (MainComponent& mc, int op)           { return mc.transformArcs (op); }
    static bool convertAs (MainComponent& mc, int op)               { return mc.convertAs (op); }
    static bool seqRecording (const MainComponent& mc)              { return mc.seqRecording; }
    static bool seqPlayActive (const MainComponent& mc)             { return mc.seqPlayActive.load(); }
    static bool scrubAudition (const MainComponent& mc)             { return mc.scrubAudition; }
    static bool loopPage (const MainComponent& mc)                  { return mc.loopPage; }
    static int currentPage (const MainComponent& mc)                { return mc.currentPage; }
    static ScoreEditor& scoreEditor (MainComponent& mc)             { return mc.score; }

    // --- the workspace -----------------------------------------------------
    static bool workspaceOpen (const MainComponent& mc)             { return mc.workspaceOpen; }
    static int workspaceCanvasCount (const MainComponent& mc)       { return mc.workspace.canvasCount(); }
    static int workspacePageForCanvas (const MainComponent& mc, int i)
    {
        return mc.workspace.pageForCanvas (i);
    }
    static double workspaceSplit (const MainComponent& mc)          { return mc.workspace.getSplit(); }
    static int workspaceActiveCanvas (const MainComponent& mc)      { return mc.workspace.activeCanvas(); }
    static int workspaceActivePage (const MainComponent& mc)        { return mc.workspace.getActivePage(); }
    static ScoreEditor* workspaceCanvas (const MainComponent& mc, int i)
    {
        return mc.workspace.canvas (i);
    }

    // --- the pitch modes and the transport --------------------------------
    static int samplePitchMode (const MainComponent& mc)            { return mc.engine.getSamplePitchMode(); }
    static int livePitchMode (const MainComponent& mc)              { return mc.engine.getLivePitchMode(); }
    static double playhead (const MainComponent& mc)                 { return mc.playheadSec; }
    static bool isPlaying (const MainComponent& mc)                 { return mc.transportActive(); }
    static bool stopPending (const MainComponent& mc)               { return mc.transportStopping(); }
    static MainComponent::TransportState transportState (const MainComponent& mc)  { return mc.transport(); }
    static MainComponent::TransportState transportMachineState (const MainComponent& mc)
    {
        return mc.transportMachine.state();
    }
    static int drainedAudioMessages (const MainComponent& mc)       { return mc.audioMessagesDrained; }
    static std::uint64_t scoreTimerRepaintRequestCount (const MainComponent& mc)
    {
        return mc.scoreTimerRepaintRequestCount;
    }

    // --- the layout the suites measure ------------------------------------
    static juce::Rectangle<int> permanentStripBounds (const MainComponent& mc) { return mc.permanentStripBounds; }
    static int toolbarRowCount (const MainComponent& mc)                        { return mc.toolbarRows; }
    static juce::Rectangle<int> toolbarBounds (const MainComponent& mc)         { return mc.toolbarBounds; }
    static juce::Rectangle<int> scoreBounds (const MainComponent& mc)           { return mc.score.getBounds(); }
    static float layoutScale (const MainComponent& mc)                          { return mc.appLaf.uiScale; }
    static upic::UpicLookAndFeel& lookAndFeel (MainComponent& mc)               { return mc.appLaf; }
    static juce::Rectangle<int> viewBarBounds (const MainComponent& mc)         { return mc.viewBar.getBounds(); }
    static juce::Rectangle<int> voiceLabelBounds (const MainComponent& mc)      { return mc.voiceLab.getBounds(); }
    static juce::Rectangle<int> arcListPanelBounds (const MainComponent& mc)    { return mc.arcListPanel.getBounds(); }
    static juce::Rectangle<int> workspaceBounds (const MainComponent& mc)       { return mc.workspace.getBounds(); }
    // U8: the piece's band, which takes its room off the top of that area.
    static juce::Rectangle<int> workspaceOverviewBounds (const MainComponent& mc)
    {
        return mc.workspace.getOverview().getBounds();
    }
    // U8: the band's voice, which the app asks for separately from its room.
    static bool workspaceBandSpoken (const MainComponent& mc)
    {
        return mc.workspace.getBandSpoken();
    }
    static juce::Rectangle<int> workspaceSplitterBounds (const MainComponent& mc)
    {
        return mc.workspaceSplitter.getBounds();
    }
    static MainComponent::FocusPanel focusedPanel (const MainComponent& mc)                    { return mc.focusedPanel; }

    // --- the panels and the editors ---------------------------------------
    static void openFreqTable (MainComponent& mc, int s)          { mc.showFreqTableEditor (s); }
    static void openAmpTableEditor (MainComponent& mc)            { mc.showAmpTableEditor(); }
static void closeAmpTableEditor (MainComponent& mc)           { mc.closeAmpTableEditor(); }
    static void openChannelPanel (MainComponent& mc)              { mc.showChannelPanel(); }
    static void closeChannelPanel (MainComponent& mc)             { mc.closeChannelPanel(); }
    static void openGroupPanel (MainComponent& mc)                { mc.showGroupPanel(); }
    static void closeGroupPanel (MainComponent& mc)               { mc.closeGroupPanel(); }
    static void openSeqPanel (MainComponent& mc)                  { mc.showSequencePanel(); }
    static void closeSeqPanel (MainComponent& mc)                 { mc.closeSequencePanel(); }
    static void openPerfView (MainComponent& mc)                  { mc.showPerformanceView(); }
    static void closePerfView (MainComponent& mc)                 { mc.closePerformanceView(); }

    // The document session is not part of the Guerrero integration, and the rows
    // that watch its revision (history signing, snapshot publishing) are not
    // either - so the accessor stays outside the block below and the CI build,
    // which configures without the define, keeps those rows instead of losing them.
    static std::uint64_t documentRevision (const MainComponent& mc)
    {
        return mc.document.revision();
    }

#if GUERRERO_INTEGRATION
    // --- the workbench sidebar's splitter (W6) ----------------------------
    static void workbenchSidebarDragStart (MainComponent& mc)
    {
        if (mc.workbenchSplitter.onDragStart) mc.workbenchSplitter.onDragStart();
    }
    static void workbenchSidebarDragBy (MainComponent& mc, int deltaX)
    {
        if (mc.workbenchSplitter.onDragDelta) mc.workbenchSplitter.onDragDelta (deltaX);
    }
    static void workbenchSidebarReset (MainComponent& mc)
    {
        if (mc.workbenchSplitter.onReset) mc.workbenchSplitter.onReset();
    }
    static bool workbenchSplitterVisible (const MainComponent& mc)
    {
        return mc.workbenchSplitter.isVisible();
    }

    // --- the Performance generator sidebar (W7) ----------------------------
    static void generatorSidebarDragStart (MainComponent& mc)
    {
        if (mc.generatorSplitter.onDragStart) mc.generatorSplitter.onDragStart();
    }
    static void generatorSidebarDragBy (MainComponent& mc, int deltaX)
    {
        if (mc.generatorSplitter.onDragDelta) mc.generatorSplitter.onDragDelta (deltaX);
    }
    static void generatorSidebarReset (MainComponent& mc)
    {
        if (mc.generatorSplitter.onReset) mc.generatorSplitter.onReset();
    }
    static bool generatorSplitterVisible (const MainComponent& mc)
    {
        return mc.generatorSplitter.isVisible();
    }
    static bool generatorSidebarVisible (const MainComponent& mc)
    {
        return mc.generatorSidebar.isVisible();
    }
    static juce::Rectangle<int> generatorSidebarBounds (const MainComponent& mc)
    {
        return mc.generatorSidebar.getBounds();
    }
    static int generatorScoreGhostCount (const MainComponent& mc)
    {
        return mc.score.generatorPreviewArcCount();
    }
    static std::vector<upic::Arc> generatorPreviewArcs (const MainComponent& mc)
    {
        return mc.generatorPreviewArcs;
    }
    static int generatorPreviewArcCount (const MainComponent& mc)
    {
        return (int) mc.generatorPreviewArcs.size();
    }
    static void showGeneratorSidebar (MainComponent& mc, int kind = -1)
    {
        mc.showGeneratorSidebar (kind);
    }
    static void closeGeneratorSidebar (MainComponent& mc)
    {
        mc.closeGeneratorSidebar();
    }
    static bool applyGeneratorSidebar (MainComponent& mc)
    {
        return mc.applyGeneratorSidebar();
    }
#endif

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // --- the unified lab workspace (Phase 3) ------------------------------
    static LabWorkspace* labWorkspace (MainComponent& mc) { return mc.labWorkspaceForTest(); }
    static bool labWorkspaceActive (const MainComponent& mc) { return mc.isLabWorkspaceActiveForTest(); }
    static int labWorkspaceCreatedCount (const MainComponent& mc) { return mc.labWorkspaceCreatedCountForTest(); }
    static void showLabWorkspace (MainComponent& mc) { mc.showLabWorkspace(); }
    static void showPerformanceWorkspace (MainComponent& mc) { mc.showPerformanceWorkspace(); }
    static void showGuerreroWorkbench (MainComponent& mc) { mc.showGuerreroWorkbench(); }
    static void closeGuerreroWorkbench (MainComponent& mc) { mc.closeGuerreroWorkbench(); }
    static void undoGuerreroDocument (MainComponent& mc) { mc.undoGuerreroDocument(); }
    static void redoGuerreroDocument (MainComponent& mc) { mc.redoGuerreroDocument(); }
#endif
    static void openSampleExtract (MainComponent& mc)             { mc.openSampleExtractPanel(); }
    static void closeSampleExtract (MainComponent& mc)            { mc.closeSampleExtractPanel(); }
    static void modApply (MainComponent& mc, int modId, int target, double depth)
    {
        mc.setModOnSelection (modId, target, depth);
    }
    // U7k: the procedural generators, driven the way the card's buttons drive them. kind 0 is
    // the stochastic arborescence; the page's duration is what decides whether it yields arcs,
    // because runGenerator sets gp.t1 from it (MainComponentModel.cpp:2071).
    static void runGenerator (MainComponent& mc, int kind) { mc.runGenerator (kind); }

    // --- the page, the banks and the selection ----------------------------
    static int pageCount (const MainComponent& mc)                { return (int) mc.pages.size(); }
    static double pageDuration (const MainComponent& mc)          { return mc.curPage().durationSec; }
    // U7a: the page's acceleration, read back where a command wrote it. The
    // warp edit is the real-handler shape the command suite needs: it writes
    // the piece and marks it, and unlike the loader it does not decide on the
    // piece's behalf that it is saved.
    static double pageWarp (const MainComponent& mc)              { return mc.curPage().warp; }
    // U7b: the page's two axes, driven through the controls that own them -
    // the ambitus combo's own onChange (which is pushAmbitus) and the duration
    // knob's synchronous notification (which is the handler the card's drag
    // runs). Neither reaches into the model behind the control's back.
    static void editAmbitus (MainComponent& mc, int presetIndex)
    {
        mc.ambitusBox.setSelectedId (presetIndex + 1, juce::dontSendNotification);
        mc.ambitusBox.onChange();
    }
    static void editPageDuration (MainComponent& mc, double seconds)
    {
        mc.durSlider.setValue (seconds, juce::sendNotificationSync);
    }
    // U7n: the duration knob's silent set and drag edges, the doors U7g built
    // for the tempo. The equal-value tick cannot reach the handler any other
    // way (juce_Slider.cpp:218-238), and the gesture owns the transaction.
    static void setDurKnobSilently (MainComponent& mc, double seconds)
    {
        mc.durSlider.setValue (seconds, juce::dontSendNotification);
    }
    static void beginDurDrag (MainComponent& mc)
    {
        if (mc.durSlider.onDragStart) mc.durSlider.onDragStart();
    }
    static void endDurDrag (MainComponent& mc)
    {
        if (mc.durSlider.onDragEnd) mc.durSlider.onDragEnd();
    }
    // U7c: the acceleration knob, driven the way a drag drives it.
    static void editPageWarp (MainComponent& mc, double warp)
    {
        mc.warpSlider.setValue (warp, juce::sendNotificationSync);
    }
    // U7d: the four controls that published before they marked, driven through
    // their own handlers rather than behind the control's back. gate31 added the
    // toggle: applyStepToSelection (MainComponentControls.cpp:527-528) writes
    // zero divisions unless stepBtn is on, so a bare slider setValue measured the
    // control's disabled state instead of its handover. The toggle is set without
    // a notification so it cannot publish inside the row's own window.
    static void editStepDivisions (MainComponent& mc, double divs)
    {
        mc.stepBtn.setToggleState (true, juce::dontSendNotification);
        mc.stepDivSlider.setValue (divs, juce::sendNotificationSync);
    }
    static void chooseSpaceDef (MainComponent& mc, int i, int presetIndex)
    {
        mc.spaceDefBox[(size_t) i].setSelectedId (presetIndex + 1, juce::sendNotificationSync);
    }
    static void chooseArcSpace (MainComponent& mc, int s)
    {
        mc.spaceBox.setSelectedId (s + 1, juce::sendNotificationSync);
    }
    // One grain knob per call, not the pair. gate31 measured what a pair does:
    // two handovers in one tick, the second stamped with the epoch the first
    // tick's mark had already moved - which passes an epoch assertion for a
    // reason that has nothing to do with the ordering being tested.
    static void editPitchGrain (MainComponent& mc, int steps)
    {
        mc.pitchGrainKnob.setValue (steps, juce::sendNotificationSync);
    }
    static void editAmpGrain (MainComponent& mc, int steps)
    {
        mc.ampGrainKnob.setValue (steps, juce::sendNotificationSync);
    }
    // U7e: the phase modulation panel's doors, one control per call. The preset
    // is the interesting one: it writes four arc fields and, as written, it also
    // moves three sliders with notifications on, so a row counting its publishes
    // measures the panel's re-entrancy rather than the suite's.
    static void editPmRatio (MainComponent& mc, double ratio)
    {
        mc.pmRatioSlider.setValue (ratio, juce::sendNotificationSync);
    }
    static void choosePmOps (MainComponent& mc, int count)
    {
        mc.pmOpsBox.setSelectedId (upic::phase_modulation::opsItemId (count),
                                   juce::sendNotificationSync);
    }
    // The sixth door, and the one the controls-file audit missed: the PM index
    // envelope's box is wired in Source/MainComponent.cpp:1512, not in
    // MainComponentControls.cpp. Item 2 is the first envelope in the list.
    static void choosePmIndexEnv (MainComponent& mc, int i)
    {
        mc.pmIndexEnvBox.setSelectedId (i + 2, juce::sendNotificationSync);
    }
    static int pmIndexEnvSelected (const MainComponent& mc)
    {
        return mc.pmIndexEnvBox.getSelectedId();
    }
    static int pmIndexEnvItemId (const MainComponent& mc, int i)
    {
        const auto& envs = envelopes (mc);
        if (i < 0 || i >= (int) envs.size()) return -1;
        return envs[(size_t) i].id;
    }
    static int pmPresetItemId (int index)
    {
        const auto& presets = upic::phase_modulation::presets();
        if (index < 0 || index >= (int) presets.size()) return -1;
        return presets[(size_t) index].itemId;
    }
    static void choosePmPreset (MainComponent& mc, int index)
    {
        const int itemId = pmPresetItemId (index);
        if (itemId < 0) return;
        mc.pmPresetBox.setSelectedId (itemId, juce::sendNotificationSync);
    }
    // U7g: the tempo knob's doors. The first is the user turning it - a notification,
    // which is the whole point of the row. The next two are a gesture's edges: a drag
    // calls them once each with many value changes in between, and firing them here is
    // how a row can show the drag lands as one step instead of one per tick. The last
    // pair does the same on the performance overlay, whose knob drives the same
    // handler. Reading the page back is left to mc.pageForTest(), which the WP8 rows
    // already use - the widget's value is not the claim, the model's is.
    static void editTempo (MainComponent& mc, double bpm)
    {
        mc.tempoSlider.setValue (bpm, juce::sendNotificationSync);
    }
    // The same door the loader uses on itself: Slider::setValue ignores a set to the
    // value it already holds (juce_Slider.cpp:218-238), so a guard row that ticks to the
    // model's current value never reaches the handler. Moving the knob without a
    // notification is how the knob comes to disagree with the model in the real host,
    // and it is what lets the row tick back through the handler.
    static void setTempoKnobSilently (MainComponent& mc, double bpm)
    {
        mc.tempoSlider.setValue (bpm, juce::dontSendNotification);
    }
    static void beginTempoDrag (MainComponent& mc)
    {
        if (mc.tempoSlider.onDragStart) mc.tempoSlider.onDragStart();
    }
    static void endTempoDrag (MainComponent& mc)
    {
        if (mc.tempoSlider.onDragEnd) mc.tempoSlider.onDragEnd();
    }
    static double tempoKnobValue (const MainComponent& mc)
    {
        return mc.tempoSlider.getValue();
    }
    static void perfBeginTempoDrag (MainComponent& mc)
    {
        if (mc.perfView.onTempoDragBegin) mc.perfView.onTempoDragBegin();
    }
    static void perfEndTempoDrag (MainComponent& mc)
    {
        if (mc.perfView.onTempoDragEnd) mc.perfView.onTempoDragEnd();
    }
    // U7h: the Ref knob's doors, in the same four shapes as the tempo's above - the
    // turn, the gesture's two edges, and the widget's own value. The model reads are
    // what the rows argue against: the slot's ref is the Sample tab's target and an
    // arc's ref is both the Live tab's target and the fan-out the slot branch does
    // across every page, so a row that only watched the knob would pass on a handler
    // that moved nothing.
    static void editRef (MainComponent& mc, double hz)
    {
        mc.refSlider.setValue (hz, juce::sendNotificationSync);
    }
    static void beginRefDrag (MainComponent& mc)
    {
        if (mc.refSlider.onDragStart) mc.refSlider.onDragStart();
    }
    static void endRefDrag (MainComponent& mc)
    {
        if (mc.refSlider.onDragEnd) mc.refSlider.onDragEnd();
    }
    static double refKnobValue (MainComponent& mc)
    {
        return mc.refSlider.getValue();
    }
    // A guard row needs the knob to move without the handler hearing it, because
    // Slider::setValue swallows a set to the value it already holds - the callback
    // is inside the inequality test (juce_Slider.cpp:218-238). This is also what the
    // loader itself does (MainComponentPiece.cpp:243-244), so it is not a rig-only
    // trick: it is how the knob comes to sit at a value the slot does not hold.
    static void setRefKnobSilently (MainComponent& mc, double hz)
    {
        mc.refSlider.setValue (hz, juce::dontSendNotification);
    }
    static double slotRefFreq (MainComponent& mc, int index)
    {
        if (index < 0 || index >= (int) mc.sampleSlots.size()) return -1.0;
        const juce::ScopedLock sl (mc.dataLock);
        return mc.sampleSlots[(size_t) index].refFreq;
    }
    static int slotId (MainComponent& mc, int index)
    {
        if (index < 0 || index >= (int) mc.sampleSlots.size()) return -1;
        const juce::ScopedLock sl (mc.dataLock);
        return mc.sampleSlots[(size_t) index].id;
    }
    static double arcRefFreq (MainComponent& mc, int page, int arcId)
    {
        if (page < 0 || page >= (int) mc.pages.size()) return -1.0;
        const juce::ScopedLock sl (mc.dataLock);
        for (const auto& a : mc.pages[(size_t) page].arcs)
            if (a.id == arcId) return a.refFreq;
        return -1.0;
    }
    static void selectSampleSlot (MainComponent& mc, int index)
    {
        if (index < 0 || index >= (int) mc.sampleSlots.size()) return;
        mc.document.selection().sampleSlot = index;
    }
    // U7h: the Ref handler takes two different doors depending on which tab the
    // pen is on, so a row has to be able to stand on either. This is the field the
    // tab toggles write (setMaterial at MainComponentControls.cpp:2747-2750), not the
    // toggle - the rows are about the handler, and a click here would test the shell.
    static void setDrawMatMode (MainComponent& mc, int mode) { mc.drawMatMode = mode; }
    // U7j: the tab strip itself. setMaterial writes the flag and the score's layer in one
    // call (MainComponentInput.cpp:321-323), so a row that wants the Sample tab has to take
    // the pairing with it. Setting the flag alone - what sampleMaterialMode does, and what
    // the U7h rows had to correct on the next line - is a state the tabs cannot produce,
    // and it is the state the U7j booking was read out of.
    static void clickSampleTab (MainComponent& mc)
    {
        if (mc.matSampleTog.onClick) mc.matSampleTog.onClick();
    }
    static void clickOscTab (MainComponent& mc)
    {
        if (mc.matOscTog.onClick) mc.matOscTog.onClick();
    }
    // U9h-c: the fifth tab, added the same way - the click is what the strip
    // offers, and setMaterial pairs the mode with the canvas's own layer.
    static void clickBankTab (MainComponent& mc)
    {
        if (mc.matBankTog.onClick) mc.matBankTog.onClick();
    }
    static int scoreLayerOf (MainComponent& mc)         { return mc.score.getLayer(); }
    static int drawMatModeOf (const MainComponent& mc)  { return mc.drawMatMode; }
    // U9g: the Bank material had no tab button when this door was written, so a
    // row that wanted it took the door the tabs use - setMaterial pairs the flag
    // with the canvas's layer and the workspace's layers. U9h-a added the button,
    // so a row that means the tab itself now uses clickBankTab above.
    // setDrawMatMode is the flag alone, which is the state the U7j booking was
    // read out of.
    static void setMaterialMode (MainComponent& mc, int mode) { mc.setMaterial (mode); }
    // U9g: the bank's dials and switches, driven the way a drag drives them.
    // sendNotificationSync is what runs the slider's own handler on the spot
    // (juce_Slider.cpp:351-361); a silent set plus a hand-call of the member would
    // skip the range check the real drag passes through.
    static void bankCount (MainComponent& mc, double value)
    {
        mc.addCountSlider.setValue (value, juce::sendNotificationSync);
    }
    static void bankBase (MainComponent& mc, double value)
    {
        mc.addBaseSlider.setValue (value, juce::sendNotificationSync);
    }
    static void bankRolloff (MainComponent& mc, double value)
    {
        mc.addRolloffSlider.setValue (value, juce::sendNotificationSync);
    }
    static void bankOdd (MainComponent& mc, bool on)
    {
        mc.addOddBtn.setToggleState (on, juce::dontSendNotification);
        mc.addOddBtn.onClick();
    }
    static void bankNormalise (MainComponent& mc, bool on)
    {
        mc.addNormBtn.setToggleState (on, juce::dontSendNotification);
        mc.addNormBtn.onClick();
    }
    // U9g: the partials dial's drag edges. A turn of a knob opens one transaction
    // and every tick joins it (runEdit at MainComponentJobs.cpp:72-86), so a row
    // that wants a drag has to take the gesture, not just the value.
    static void bankDragBegin (MainComponent& mc)
    {
        if (mc.addCountSlider.onDragStart) mc.addCountSlider.onDragStart();
    }
    static void bankDragEnd (MainComponent& mc)
    {
        if (mc.addCountSlider.onDragEnd) mc.addCountSlider.onDragEnd();
    }
    // U9g: the arc on the current page, read back where a dial wrote it. A copy,
    // so the row cannot hold the model open past the lock.
    static upic::Arc arcOnPage (const MainComponent& mc, int id)
    {
        const juce::ScopedLock l (mc.dataLock);
        for (auto& a : mc.curPage().arcs)
            if (a.id == id) return a;
        return {};
    }
    // U9g: the three doors an arc reaches the bank layer through without the card
    // being turned - a drawn stroke, a paste across layers, and an assign. Each runs
    // the same member the mouse or the button runs. The stroke is given in score
    // coordinates and mapped through the editor's own screen mapping, because the
    // mapping is the editor's business and a hard-coded pixel would be a second
    // answer to it.
    static bool strokeOnScore (MainComponent& mc,
                               const std::vector<std::pair<double, double>>& points)
    {
        std::vector<juce::Point<float>> screen;
        for (const auto& p : points)
            screen.push_back ({ mc.score.timeToX (p.first), mc.score.freqToY (p.second) });
        return commitStroke (mc.score, screen);
    }
    static void copySelection (MainComponent& mc) { mc.copySelectedArcs(); }
    static void pasteArcsNow (MainComponent& mc)  { mc.pasteArcs(); }
    static void clickAssign (MainComponent& mc)   { mc.assignBtn.onClick(); }
    // U9g: the score's own bank, pushed past the dial's range to show the clamp
    // lives at the door and not only in the widget.
    static void pushBankVoice (MainComponent& mc, int count, double ratioBase,
                               double rolloff, bool oddOnly, bool normalise)
    { mc.score.setCurrentBankVoice (count, ratioBase, rolloff, oddOnly, normalise); }
    // U9g: the arc a birth door has just made, read off the page it landed on.
    static upic::Arc lastArcOnPage (const MainComponent& mc)
    {
        const juce::ScopedLock l (mc.dataLock);
        const auto& arcs = mc.curPage().arcs;
        return arcs.empty() ? upic::Arc{} : arcs.back();
    }
    // The history's own door, for the row that asks whether a PM edit can be
    // taken back at all.
    static void undoPiece (MainComponent& mc)            { mc.undo(); }
    static int  undoDepth (const MainComponent& mc)      { return document (mc).undoDepth(); }
    static bool pieceDirty (const MainComponent& mc)     { return document (mc).isDirty(); }
    // U42: the millisecond field's own door and what its rows read. editSelectionTime is private behind the friend,
    // and the fixture writes the point times directly instead of going through the piece text, because the doubles
    // under test are ulp-off by design and a setup that rounded them would answer the wrong question.
    static void fieldEditTime (MainComponent& mc, double tSec)  { mc.editSelectionTime (tSec); }
    static void setCurArcPoints (MainComponent& mc, const std::vector<std::pair<double, double>>& pts)
    {
        const juce::ScopedLock sl (mc.dataLock);
        if (mc.curPage().arcs.empty()) return;
        auto& arc = mc.curPage().arcs.back();
        arc.points.clear();
        for (const auto& p : pts) arc.points.push_back ({ p.first, p.second });
    }
    static std::vector<double> pointTimes (const MainComponent& mc)
    {
        const juce::ScopedLock sl (mc.dataLock);
        std::vector<double> out;
        const auto& arcs = mc.curPage().arcs;
        if (! arcs.empty()) for (const auto& p : arcs.back().points) out.push_back (p.t);
        return out;
    }
    static bool commandOpen (const MainComponent& mc)   { return document (mc).isCommandOpen(); }
    static int  redoDepthOf (const MainComponent& mc)   { return document (mc).redoDepth(); }
    static void redoPiece (MainComponent& mc)           { mc.redo(); }
    static int pageArcCount (const MainComponent& mc, int page)
    {
        if (page < 0 || page >= (int) mc.pages.size()) return -1;
        return (int) mc.pages[(size_t) page].arcs.size();
    }
    static float waveformSample (const MainComponent& mc, int id, int i)
    {
        for (const auto& w : mc.waveforms)
            if (w.id == id && i >= 0 && i < (int) w.samples.size())
                return w.samples[(size_t) i];
        return 0.0f;
    }
    static std::vector<upic::EnvPoint> envelopePoints (const MainComponent& mc, int index)
    {
        const juce::ScopedLock l (mc.dataLock);
        if (index < 0 || index >= (int) mc.envelopes.size()) return {};
        return mc.envelopes[(size_t) index].points;
    }
    static void setCurrentPage (MainComponent& mc, int page)
    {
        mc.currentPage = juce::jlimit (0, juce::jmax (0, (int) mc.pages.size() - 1), page);
    }
    static void selectWaveform (MainComponent& mc, int id)
    {
        mc.document.selection().wave = id;
        mc.waveEd.bind (&mc.waveforms, &mc.document.selection().wave,
                        [&mc] { mc.markModelChanged(); });
        mc.refreshBoxes();
        mc.pushVoice();
    }
    static void selectEnvelope (MainComponent& mc, int id)
    {
        mc.document.selection().envelope = id;
        mc.envEd.bind (&mc.envelopes, &mc.document.selection().envelope,
                       [&mc] { mc.markModelChanged(); });
        mc.refreshBoxes();
        mc.pushVoice();
    }
    static void selectArcs (MainComponent& mc, const std::vector<int>& ids)
    {
        mc.score.setSelectedArcs (ids);
    }
    // U7e: the score filters its selection by layer, so an arc the layer does not
    // show cannot be selected at all - a PM arc needs the PM layer.
    static void setScoreLayer (MainComponent& mc, int layer) { mc.score.setLayer (layer); }
    static void selectArcsAndSync (MainComponent& mc, const std::vector<int>& ids)
    {
        mc.score.setSelectedArcs (ids);
        mc.document.selection().arc = mc.score.getSelectedArc();
        mc.document.selection().arcSelection = mc.score.getSelectedArcs();
        mc.syncControlsToArc (mc.document.selection().arc);
    }
    static int selectedArcCount (const MainComponent& mc)
    {
        return (int) mc.score.getSelectedArcs().size();
    }
    static void setTransformScope (MainComponent& mc, int scope, int groupId)
    {
        mc.transformScope = (MainComponent::TransformScope) scope;
        mc.transformGroupId = groupId;
    }
    static juce::AlertWindow* pitchTraceDialog (MainComponent& mc) { return mc.pitchTraceDialog.getComponent(); }
    static bool pitchTracePending (const MainComponent& mc) { return ! mc.pitchTraceJob.expired(); }
    static juce::String transientNotice (const MainComponent& mc) { return mc.flashMsg; }

    static bool setSampleSlot (MainComponent& mc, int slotIndex,
                               const juce::AudioBuffer<float>& data, double sampleRate)
    {
        if (slotIndex < 0 || slotIndex >= (int) mc.sampleSlots.size()) return false;
        if (data.getNumChannels() < 1 || data.getNumChannels() > 2) return false;
        if (data.getNumSamples() <= 0
            || data.getNumSamples() > upic::limits::kMaxFramesPerSample) return false;
        if (! (sampleRate >= 1000.0 && sampleRate <= upic::limits::kMaxSampleRate)) return false;
        if ((double) data.getNumSamples() / sampleRate > upic::limits::kMaxSampleSeconds)
            return false;

        for (int c = 0; c < data.getNumChannels(); ++c)
            for (int i = 0; i < data.getNumSamples(); ++i)
                if (! std::isfinite (data.getSample (c, i))) return false;

        const juce::int64 newBytes = (juce::int64) data.getNumSamples()
                                   * (juce::int64) data.getNumChannels()
                                   * (juce::int64) sizeof (float);
        {
            const juce::ScopedLock l (mc.dataLock);
            juce::int64 totalBytes = 0;
            for (size_t i = 0; i < mc.sampleSlots.size(); ++i)
            {
                if ((int) i == slotIndex || ! mc.sampleSlots[i].loaded()) continue;
                totalBytes += (juce::int64) mc.sampleSlots[i].data->getNumSamples()
                            * (juce::int64) mc.sampleSlots[i].data->getNumChannels()
                            * (juce::int64) sizeof (float);
            }
            if (totalBytes + newBytes > (juce::int64) upic::limits::kMaxTotalSampleBytes)
                return false;

            // WP7: the suite's install follows the production replacement path.
            mc.invalidateSampleExtractSource();

            auto& slot = mc.sampleSlots[(size_t) slotIndex];
            slot.data = std::make_shared<const juce::AudioBuffer<float>> (data);
            slot.sampleRate = sampleRate;
            slot.resetEdits();
        }

        mc.document.selection().sampleSlot = slotIndex;
        mc.score.sampleDurations[mc.sampleSlots[(size_t) slotIndex].id] =
            mc.sampleSlots[(size_t) slotIndex].durationSec();
        mc.markModelChanged();
        mc.publishModelSnapshot();
        mc.updateSampleView();
        return true;
    }

    // --- the sample extraction and the preview routes ---------------------
    static bool sampleExtractPreviewUsesCycle (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr
            && mc.sampleExtractPanel->isPreviewExtracted();
    }
    static bool sampleExtractPreviewActive (const MainComponent& mc)
    {
        return mc.sampleExtractPreviewState.route != SampleExtractRoute::none;
    }
    static void sampleMaterialMode (MainComponent& mc)
    {
        mc.drawMatMode = 1;
        mc.updateSampleView();
    }
    static void cancelOrdinaryPreviewRoutes (MainComponent& mc)
    {
        mc.previewRouter.cancelOrdinary();
    }
    static void setAudioPreviewRouteOverride (MainComponent& mc, int route,
                                              int generationOffset = 0)
    {
        const auto packed = route < 0
            ? ~std::uint64_t { 0 }
            : (static_cast<std::uint64_t> (static_cast<std::uint32_t> (route))
               | (static_cast<std::uint64_t> (
                      static_cast<std::uint32_t> (juce::jmax (0, generationOffset)))
                  << 32));
        mc.audioPreviewRouteTestOverride.store (packed, std::memory_order_release);
    }
    static void setAudioPreviewSkipSnapshot (MainComponent& mc, bool skip)
    {
        mc.audioPreviewSkipSnapshotForTest.store (skip, std::memory_order_relaxed);
    }
    static void pauseNextAudioPreviewRouteClaim (MainComponent& mc)
    {
        mc.audioPreviewRouteClaimPausedFlagForTest.store (false, std::memory_order_relaxed);
        mc.audioPreviewRouteClaimResumeForTest.store (false, std::memory_order_relaxed);
        mc.audioPreviewRouteClaimPauseRequestedForTest.store (true, std::memory_order_release);
    }
    static bool audioPreviewRouteClaimPaused (const MainComponent& mc)
    {
        return mc.audioPreviewRouteClaimPausedFlagForTest.load (std::memory_order_acquire);
    }
    static void resumeAudioPreviewRouteClaim (MainComponent& mc)
    {
        mc.audioPreviewRouteClaimResumeForTest.store (true, std::memory_order_release);
    }
    static AudioPreviewRoute audioPreviewRouteSeen (const MainComponent& mc)
    {
        return audioPreviewRouteFromToken (mc.audioPreviewRouteTokenSeenForTest.load (
            std::memory_order_acquire));
    }
    static std::uint64_t audioPreviewRouteGenerationSeen (const MainComponent& mc)
    {
        return audioPreviewGenerationFromToken (mc.audioPreviewRouteTokenSeenForTest.load (
            std::memory_order_acquire));
    }
    static bool sampleExtractPublishedRouteIsNone (const MainComponent& mc)
    {
        const auto state = mc.publishedSampleExtractSnapshotState.load (
            std::memory_order_acquire);
        return static_cast<SampleExtractRoute> (state & 3u)
                 == SampleExtractRoute::none
            && (state & 4u) == 0;
    }
    static std::shared_ptr<std::atomic<bool>> audioPreviewCallbackGateAliveFlag (const MainComponent& mc)
    {
        // An aliasing shared_ptr: it keeps the gate alive and observes the
        // gate's own lifetime flag, so the production gate carries no
        // separate test-only observer.
        const auto gate = mc.audioRuntime.gate();
        if (gate == nullptr)
            return {};

        return std::shared_ptr<std::atomic<bool>> (gate, &gate->alive);
    }
    static juce::AudioDeviceManager* deviceManager (MainComponent& mc)
    {
        return mc.standaloneAudioHost != nullptr
             ? &mc.standaloneAudioHost->deviceManager() : nullptr;
    }
    static juce::AudioIODevice* currentAudioDevice (MainComponent& mc)
    {
        return mc.standaloneAudioHost != nullptr
             ? mc.standaloneAudioHost->currentDevice() : nullptr;
    }
    static void sampleExtractFreezeStopAt (MainComponent& mc, double stopAtMs)
    {
        mc.previewRouter.updateFreezeStop (stopAtMs);
    }
    static bool sampleExtractSnapshotUsesSourceChannel (const MainComponent& mc,
                                                        int channel, int frame)
    {
        if (mc.sampleExtractPanel == nullptr
            || mc.publishedSampleExtractPreview.slots.size() != 1)
            return false;

        const auto& previewSlot = mc.publishedSampleExtractPreview.slots.front();
        if (! previewSlot.loaded() || previewSlot.data == nullptr
            || previewSlot.data->getNumChannels() != 1)
            return false;

        const auto& source = mc.sampleExtractPanel->sourceSlot();
        if (! source.loaded() || source.data == nullptr
            || channel < 0 || channel >= source.data->getNumChannels()
            || frame < 0 || frame >= source.regionFrames())
            return false;

        const int sourceFrame = source.regionStart() + frame;
        if (sourceFrame < 0 || sourceFrame >= source.totalFrames())
            return false;

        // The original A/B side must contain one copy of the selected source
        // channel. It must not be a stereo average (which can cancel an
        // antiphase pair) and it must not come from the other channel.
        return upic::exactlyEqual (previewSlot.data->getSample (0, frame)
                 , source.data->getSample (channel, sourceFrame));
    }
    static bool sampleExtractRenderedMatchesIsolatedWave (const MainComponent& mc,
                                                          const juce::AudioBuffer<float>& rendered,
                                                          int blockSize)
    {
        const auto& published = mc.publishedSampleExtractPreview;
        if (blockSize <= 0
            || published.state.route != SampleExtractRoute::extracted
            || published.page == nullptr
            || published.waves.size() != 1
            || rendered.getNumChannels() <= 0
            || rendered.getNumSamples() < blockSize)
            return false;

        // Render an independent reference from the isolated vector. This does
        // not use wavesForSampleExtractRoute(), so a renderer that regressed to
        // the piece's same-id wave produces a different signal and fails here.
        UpicEngine reference;
        reference.prepare (mc.audioSampleRate(), blockSize);
        reference.setScrubPreview (true);

        std::vector<float> left ((size_t) blockSize, 0.0f);
        std::vector<float> right ((size_t) blockSize, 0.0f);
        reference.render (*published.page, 0.0,
                          published.waves,
                          published.envelopes,
                          published.slots,
                          left.data(), right.data(), blockSize, 1.0f, 1.0, false);

        const float mg = mc.masterGain.load (std::memory_order_relaxed);
        constexpr float tolerance = 1.0e-6f;
        for (int i = 0; i < blockSize; ++i)
        {
            if (std::abs (rendered.getSample (0, i) - left[(size_t) i] * mg) > tolerance)
                return false;
            if (rendered.getNumChannels() > 1
                && std::abs (rendered.getSample (1, i) - right[(size_t) i] * mg) > tolerance)
                return false;
        }
        return true;
    }

    // --- the overlays -----------------------------------------------------
    static void showAudioOverlay (MainComponent& mc)   { mc.showAudioSettings(); }
    static void showSettingsOverlay (MainComponent& mc) { mc.showSettings(); }
    static void showClearOverlay (MainComponent& mc)   { mc.showClearWarning(); }
    static void closeOverlays (MainComponent& mc)
    {
        mc.closeAudioSettings();
        mc.closeSettings();
        mc.closeClearWarning();
    }
    static juce::Component* overlay (MainComponent& mc, const juce::String& which)
    {
        if (which == "audio")    return &mc.audioOverlay;
        if (which == "settings") return &mc.settingsOverlay;
        if (which == "clear")    return &mc.clearOverlay;
        return nullptr;
    }
    static juce::Rectangle<int> overlayCardRect (MainComponent& mc, const juce::String& which)
    {
        if (which == "audio" || which == "settings")
            return mc.audioOverlay.cardRect();
        if (which == "clear")
            return mc.clearOverlay.cardRect();
        return {};
    }

    // --- the transport, the MIDI scrub and the audio mailbox --------------
    static double publishedPlayhead (const MainComponent& mc)
    {
        return mc.playheadPublished.load (std::memory_order_relaxed);
    }
    static int engineResetCount (const MainComponent& mc)
    {
        return mc.engineResetSerial.load (std::memory_order_relaxed);
    }
    static int seekCount (const MainComponent& mc)
    {
        return mc.seekSerial.load (std::memory_order_relaxed);
    }
    static void drainAudioMessages (MainComponent& mc) { mc.drainAudioMessages(); }
    static int pendingAudioMessages (const MainComponent& mc)
    {
        const int w = mc.audioMessageWrite.load (std::memory_order_acquire);
        const int r = mc.audioMessageRead.load (std::memory_order_acquire);
        return (w >= r) ? (w - r) : (w + MainComponent::kAudioMessageSlots - r);
    }
    static void pollMidi (MainComponent& mc)      { mc.handleMidi(); }
    static void updateMidiScrub (MainComponent& mc) { mc.updateMidiScrub(); }
    static double playRate (const MainComponent& mc)
    {
        return mc.playRate.load (std::memory_order_relaxed);
    }

    static void startPlayback (MainComponent& mc) { mc.startPlayback(); }
    static void stopPlayback (MainComponent& mc)  { mc.stopPlayback(); }
    static float inputTapPeak (const MainComponent& mc, int channel)
    {
        if (channel < 0 || channel >= mc.inScratch.getNumChannels())
            return 0.0f;

        float peak = 0.0f;
        // only the samples of the LAST block count: the scratch is prepared for
        // the largest block a host may send (M6), so the rest is stale.
        const int count = juce::jmin (mc.inScratch.getNumSamples(),
                                      mc.inScratchUsed.load (std::memory_order_relaxed));
        for (int i = 0; i < count; ++i)
            peak = juce::jmax (peak, std::abs (mc.inScratch.getSample (channel, i)));
        return peak;
    }

    // --- the toolbar cards and the role bindings --------------------------
    static int toolbarCardCount (const MainComponent& mc) { return (int) mc.toolbarGroups.size(); }
    static juce::Rectangle<int> toolbarCardBounds (const MainComponent& mc, int i)
    {
        return (i >= 0 && i < (int) mc.toolbarGroups.size())
                 ? mc.toolbarGroups[(size_t) i].area : juce::Rectangle<int>();
    }
    static juce::Rectangle<int> toolbarCardBoundsForGroup (const MainComponent& mc,
                                                           const juce::String& name)
    {
        for (auto& c : mc.toolbarGroups)
            if (c.name == name) return c.area;
        return {};
    }
    static int toolbarCardIndexForGroup (const MainComponent& mc, const juce::String& name)
    {
        for (int i = 0; i < (int) mc.toolbarGroups.size(); ++i)
            if (mc.toolbarGroups[(size_t) i].name == name) return i;
        return -1;
    }
    static int materialControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.materialControls) / sizeof (mc.materialControls[0]));
    }
    static juce::Component* materialControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= materialControlCount (mc)) return nullptr;
        return mc.materialControls[(size_t) role].control;
    }
    static juce::Component* materialControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= materialControlCount (mc)) return nullptr;
        return mc.materialControls[(size_t) role].label;
    }
    static int sieveControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.sieveControls) / sizeof (mc.sieveControls[0]));
    }
    static juce::Component* sieveControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= sieveControlCount (mc)) return nullptr;
        return mc.sieveControls[(size_t) role].control;
    }
    static juce::Component* sieveControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= sieveControlCount (mc)) return nullptr;
        return mc.sieveControls[(size_t) role].label;
    }
    static int frequencyControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.frequencyControls) / sizeof (mc.frequencyControls[0]));
    }
    static juce::Component* frequencyControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= frequencyControlCount (mc)) return nullptr;
        return mc.frequencyControls[(size_t) role].control;
    }
    static juce::Component* frequencyControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= frequencyControlCount (mc)) return nullptr;
        return mc.frequencyControls[(size_t) role].label;
    }
    static int sequenceControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.sequenceControls) / sizeof (mc.sequenceControls[0]));
    }
    static juce::Component* sequenceControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= sequenceControlCount (mc)) return nullptr;
        return mc.sequenceControls[(size_t) role].control;
    }
    static juce::Component* sequenceControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= sequenceControlCount (mc)) return nullptr;
        return mc.sequenceControls[(size_t) role].label;
    }
    static int channelControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.channelControls) / sizeof (mc.channelControls[0]));
    }
    static juce::Component* channelControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= channelControlCount (mc)) return nullptr;
        return mc.channelControls[(size_t) role].control;
    }
    static juce::Component* channelControlLabel (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= channelControlCount (mc)) return nullptr;
        return mc.channelControls[(size_t) role].label;
    }
    static int modulationControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.modulationControls) / sizeof (mc.modulationControls[0]));
    }
    static int sampleMaterialControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.sampleMaterialControls) / sizeof (mc.sampleMaterialControls[0]));
    }
    static juce::Component* sampleMaterialControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= sampleMaterialControlCount (mc)) return nullptr;
        return mc.sampleMaterialControls[(size_t) role].control;
    }
    static int liveInputControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.liveInputControls) / sizeof (mc.liveInputControls[0]));
    }
    static juce::Component* liveInputControl (const MainComponent& mc, int role)
    {
        if (role < 0 || role >= liveInputControlCount (mc)) return nullptr;
        return mc.liveInputControls[(size_t) role].control;
    }
    static int phaseModulationControlCount (const MainComponent& mc)
    {
        return (int) (sizeof (mc.phaseModulationControls) / sizeof (mc.phaseModulationControls[0]));
    }
    static juce::Rectangle<int> voiceButtonBounds (const MainComponent& mc, int i)
    {
        switch (i)
        {
            case 0: return mc.assignBtn.getBounds();
            case 1: return mc.delArcBtn.getBounds();
            case 2: return mc.muteArcBtn.getBounds();
            case 3: return mc.dupArcBtn.getBounds();
            case 4: return mc.selectAllBtn.getBounds();
            default: return {};
        }
    }
    static bool focusActive (const MainComponent& mc)
    {
        return mc.focusedPanel != MainComponent::FocusPanel::none;
    }

    // --- P5: the responsive surfaces ----------------------------------------
    // The hints panel's two places (the sidebar and the drawer), the arc
    // list's panel and the two toggles that say whether they are on.
    static bool hintsDrawerVisible (const MainComponent& mc)        { return mc.hintsDrawer.isVisible(); }
    static void openToolOptions (MainComponent& mc)                 { mc.showToolOptions(); }
    static void closeToolOptions (MainComponent& mc)                { mc.closeToolOptions(); }
    static bool toolOptionsVisible (const MainComponent& mc)        { return mc.toolOptionsPopup.isVisible(); }
    static bool hintsSidebarVisible (const MainComponent& mc)
    {
        return mc.kbdHintLab.isVisible() && mc.matHintLab.isVisible();
    }
    static bool hintsToggleOn (const MainComponent& mc)              { return mc.hintsTog.getToggleState(); }
    static bool showHintsState (const MainComponent& mc)             { return mc.showHints; }
    static void setShowHints (MainComponent& mc, bool on)
    {
        mc.showHints = on;
        mc.hintsTog.setToggleState (on, juce::dontSendNotification);
        mc.applyCanvasLayers();
        mc.resized();
    }
    // --- the collapse controls -------------------------------------------
    static bool toolsCollapsed (const MainComponent& mc)            { return mc.toolsCollapsed; }
    static bool canvasLayersHidden (const MainComponent& mc)        { return mc.canvasLayersHidden; }
    static bool snapUiState (const MainComponent& mc)                { return mc.snapUi; }
    static void setSnapUi (MainComponent& mc, bool on)
    {
        mc.snapUi = on;
        mc.resized();
    }
    static juce::String bandPin (const MainComponent& mc, int band)
    {
        return band >= 0 && band < 4 ? mc.bandPins[(size_t) band] : juce::String();
    }
    static void setBandPin (MainComponent& mc, int band, const juce::String& card)
    {
        if (band >= 0 && band < 4)
        {
            mc.bandPins[(size_t) band] = card;
            mc.resized();
        }
    }
    static std::vector<juce::String> bandHidden (const MainComponent& mc, int band)
    {
        return band >= 0 && band < 4 ? mc.bandHiddenCards[(size_t) band]
                                     : std::vector<juce::String>();
    }
    static std::vector<juce::String> tabHidden (const MainComponent& mc)
    {
        std::vector<juce::String> out;
        for (auto* c : mc.tabHiddenButtons)
            if (auto* b = dynamic_cast<juce::TextButton*> (c))
                out.push_back (b->getButtonText());
        return out;
    }
    static void invokeTabHidden (MainComponent& mc, int index)
    {
        if (index < 0 || index >= (int) mc.tabHiddenButtons.size()) return;
        if (auto* b = dynamic_cast<juce::Button*> (mc.tabHiddenButtons[(size_t) index]))
        {
            if (b->getClickingTogglesState())
                b->setToggleState (! b->getToggleState(), juce::dontSendNotification);
            b->onClick();
        }
    }
    static bool waveEditorShown (const MainComponent& mc)           { return mc.waveEditorShown(); }
    static bool envelopeEditorShown (const MainComponent& mc)       { return mc.envelopeEditorShown(); }
    static bool arcListToggleOn (const MainComponent& mc)            { return mc.arcListBtn.getToggleState(); }
    static bool arcListFits (const MainComponent& mc)                { return mc.arcListFits; }
    static void setWorkspaceSplit (MainComponent& mc, double f) { mc.workspace.setSplit (f); }

    // --- the file picker --------------------------------------------------
    static void setFileLauncher (upic::file_picker::Launcher launcher)
    {
        upic::file_picker::detail::launcherOverride() = std::move (launcher);
    }
    static void clearFileLauncher()
    {
        upic::file_picker::detail::launcherOverride() = {};
    }

    // --- U23: the master fader's ramp --------------------------------------
    // mixMasterGain itself is public (MainComponent.h:220); the state it ramps
    // is not (:1478). The store writes the same atomic the master knob writes
    // (MainComponent.cpp:1625), and the rows read the target back so that the
    // bypass is visible rather than assumed.
    static float masterSmoothed (const MainComponent& mc) { return mc.masterSmoothed; }
    static float masterTarget (const MainComponent& mc)   { return mc.masterGain.load (std::memory_order_relaxed); }
    static void setMasterTarget (MainComponent& mc, float v) { mc.masterGain.store (v); }

    // --- U24: the master's other roads, and the input fader -----------------
    // mixMonitorInput is public (MainComponent.h:216) so a row can call it, but the buffer it reads and the
    // atomic and the member it chases are all private. With no device the scratch is empty, so the fixture
    // has to fill it itself.
    static float inGainSmoothed (const MainComponent& mc) { return mc.inGainSmoothed; }
    static float inputTarget (const MainComponent& mc)    { return mc.inputGain.load (std::memory_order_relaxed); }
    static void setInputTarget (MainComponent& mc, float v) { mc.inputGain.store (v); }
    static void fillInScratch (MainComponent& mc, int samples, float v)
    {
        mc.inScratch.setSize (2, samples, false, false, true);
        for (int c = 0; c < mc.inScratch.getNumChannels(); ++c)
            for (int i = 0; i < samples; ++i)
                mc.inScratch.setSample (c, i, v);
    }

    // --- U25: the sample pool, counted the way phaseOccupancy counts the phase pool ---
    // The write needs no helper: UpicEngine::setSamplePitchMode is public (UpicEngine.cpp:227). The pool it
    // clears is private, and the existing activeVoiceCount sums four pools into one number, which is too
    // coarse for a row that is about one pool surviving while another is emptied.
    static int sampleOccupancy (const UpicEngine& engine)
    {
        int count = 0;
        for (const auto& s : engine.sampleVoices) if (s.id >= 0) ++count;
        return count;
    }

    // --- U44: the other id-keyed pools, counted the way sampleOccupancy counts the sample pool ---
    // Each render loop takes its sounding pool's slot by arc.id alone (UpicEngine.cpp:928-950), so a
    // row about one pool needs that pool's own count; activeVoiceCount sums all four into one number.
    static int pmOccupancy (const UpicEngine& engine)
    {
        int count = 0;
        for (const auto& s : engine.pmVoices) if (s.id >= 0) ++count;
        return count;
    }

    static int additiveOccupancy (const UpicEngine& engine)
    {
        int count = 0;
        for (const auto& s : engine.additiveVoices) if (s.id >= 0) ++count;
        return count;
    }

    static int liveOccupancy (const UpicEngine& engine)
    {
        int count = 0;
        for (const auto& s : engine.liveShift) if (s.id >= 0) ++count;
        return count;
    }

private:
    static const upic::Waveform* previewWaveform (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr ? &mc.sampleExtractPanel->previewWave : nullptr;
    }

    template <typename T, size_t N>
    static int arrayCount (const T (&)[N]) { return (int) N; }
};
