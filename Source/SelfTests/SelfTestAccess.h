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
#include "../LibraryRepository.h"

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

    static int activeVoiceCount (const UpicEngine& engine)
    {
        // The oscillator phase slots are not counted: the phase is
        // free-running state that survives a reset on purpose (v1.15), so a
        // stopped piece still has one. The sounding pools - sample, PM and
        // live - are the ones a stuck voice would live in, and reset() empties
        // them.
        int count = 0;
        for (const auto& s : engine.sampleVoices) if (s.id >= 0) ++count;
        for (const auto& s : engine.pmVoices)     if (s.id >= 0) ++count;
        for (const auto& s : engine.liveShift)    if (s.id >= 0) ++count;
        return count;
    }

    static int activeVoiceCount (const MainComponent& mc)
    {
        return activeVoiceCount (mc.engine);
    }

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
    static const std::vector<upic::Channel>& channels (const MainComponent& mc)               { return mc.channels; }
    static const std::vector<upic::PerformanceSequence>& sequences (const MainComponent& mc)  { return mc.sequences; }
    static const std::vector<upic::AmplitudeTable>& ampTables (const MainComponent& mc)       { return mc.ampTables; }
    static const upic::SnapshotPublisher& snapshotPublisher (const MainComponent& mc)         { return mc.snapshotPublisher; }
    static int waveformUseCount (const MainComponent& mc, int id)   { return mc.waveUseCount (id); }
    static int envelopeUseCount (const MainComponent& mc, int id)   { return mc.envelopeUseCount (id); }
    static juce::String flashMessage (const MainComponent& mc)      { return mc.flashMsg; }
    static bool waveFromSelectedSlot (MainComponent& mc)            { return mc.waveFromSelectedSlot(); }

    // --- the OSC receiver, the audio runtime and the preview router --------
    static int oscPort (const MainComponent& mc)                    { return mc.osc.getPort(); }
    static int oscMulticastPort (const MainComponent& mc)           { return mc.osc.getMulticastPort(); }
    static juce::String oscMulticastGroup (const MainComponent& mc) { return mc.osc.getMulticastGroup(); }
    static bool oscEnabled (const MainComponent& mc)                { return mc.osc.isEnabled(); }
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
    static int transformGroup (const MainComponent& mc)             { return mc.transformGroupId; }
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
    static juce::Rectangle<int> viewBarBounds (const MainComponent& mc)         { return mc.viewBar.getBounds(); }
    static juce::Rectangle<int> voiceLabelBounds (const MainComponent& mc)      { return mc.voiceLab.getBounds(); }
    static juce::Rectangle<int> arcListPanelBounds (const MainComponent& mc)    { return mc.arcListPanel.getBounds(); }
    static juce::Rectangle<int> workspaceBounds (const MainComponent& mc)       { return mc.workspace.getBounds(); }
    static juce::Rectangle<int> workspaceSplitterBounds (const MainComponent& mc)
    {
        return mc.workspaceSplitter.getBounds();
    }
    static MainComponent::FocusPanel focusedPanel (const MainComponent& mc)                    { return mc.focusedPanel; }

private:
    static const upic::Waveform* previewWaveform (const MainComponent& mc)
    {
        return mc.sampleExtractPanel != nullptr ? &mc.sampleExtractPanel->previewWave : nullptr;
    }

    template <typename T, size_t N>
    static int arrayCount (const T (&)[N]) { return (int) N; }
};
