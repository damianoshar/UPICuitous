#include "MainComponent.h"
#include "UpicEngine.h"
#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"
#include "PieceCodec.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <utility>

//==============================================================================
// The edit transaction (the undo stack) and the long jobs: the
// page render runs on a worker thread, so the window stays alive.
//==============================================================================
// v1.33.4 (L15, part 2): the undo stack.
//
// The review asked for edit transactions and for the pointer drags to be
// coalesced into one undo action. The stack holds snapshots of the model
// (the piece): the sample audio is shared, so a snapshot costs only the
// pages - the audio is never copied again and again.
//
// R3.2: the stack itself is the document session's now (Source/
// DocumentSession.h): the steps, their labels, the open transaction, the
// two bounds and the size of a snapshot. What is left here is the shell's
// own work: the gain slider's flag, the selection, the transport and the
// messages.
//
// An edit captures the state from before it; the snapshot is kept only if
// the model really moved (a click that changed nothing is not an undo
// step). The restore goes through the normal loader, so the same checks
// and the same limits apply to an undone piece as to a loaded one.

void MainComponent::beginEdit (const juce::String& label)
{
    // A new command owns the transaction from here, so an open gesture's
    // flag cannot outlive it (the gain slider's flag would otherwise make
    // the next gain change look like part of a drag).
    channelGainEditing = false;

    document.beginCommand (label);
}

void MainComponent::endEdit()
{
    if (! document.isCommandOpen()) return;

    // the gesture is over: the flag cannot outlive the transaction
    channelGainEditing = false;

#if GUERRERO_INTEGRATION
    // A user geometry edit bakes the generated arc. Do this before the
    // DocumentSession captures the command's undo snapshot.
    markEditedGuerreroGeometry();
#endif

    document.endCommand();
}

void MainComponent::cancelEdit()
{
    if (! document.isCommandOpen()) return;

    // the gesture is over: the flag cannot outlive the transaction
    channelGainEditing = false;

    // R5.5: the command is closed and dropped - the gesture produced
    // nothing, so there is no undo step and the document's revision does not
    // move.
    document.cancelCommand();
}

void MainComponent::runEdit (const juce::String& label,
                             const std::function<void()>& fn)
{
    // A gesture already owns the transaction: its value changes are part of
    // the one command, not steps of their own.
    if (document.isCommandOpen())
    {
        fn();
        return;
    }

    beginEdit (label);
    fn();
    endEdit();
}

juce::String MainComponent::undoLabel() const
{
    return document.undoLabel();
}

juce::String MainComponent::redoLabel() const
{
    return document.redoLabel();
}

void MainComponent::undo()
{
    // nothing to undo: an open gesture stays open (its step is pushed when
    // the gesture ends, not before)
    if (! document.canUndo()) return;

    // An open gesture (a slider drag) owns a transaction. Closing it first
    // keeps the undo stack honest: the gesture's step is closed and undone
    // like any other.
    endEdit();

    juce::String label;
    switch (document.undo (label))
    {
        case upic::DocumentSession::StepResult::failed:
            flash ("The undo could not be applied");
            break;

        case upic::DocumentSession::StepResult::applied:
            flash ("Undo: " + label);
            break;

        case upic::DocumentSession::StepResult::nothing:
        default:
            break;
    }
}

void MainComponent::redo()
{
    // nothing to redo: an open gesture stays open
    if (! document.canRedo()) return;

    // an open gesture transaction is closed first (see undo())
    endEdit();

    juce::String label;
    switch (document.redo (label))
    {
        case upic::DocumentSession::StepResult::failed:
            flash ("The redo could not be applied");
            break;

        case upic::DocumentSession::StepResult::applied:
            flash ("Redo: " + label);
            break;

        case upic::DocumentSession::StepResult::nothing:
        default:
            break;
    }
}

void MainComponent::updateUndoRedoButtons()
{
    bool canU = false, canR = false;
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    if (isLabWorkspaceActive())
    {
        canU = guerreroDocument.canUndo();
        canR = guerreroDocument.canRedo();
    }
    else
#endif
    {
        canU = canUndo();
        canR = canRedo();
    }
    undoBtn.setEnabled (canU);
    redoBtn.setEnabled (canR);
    const bool hasSelection = ! score.getSelectedArcs().empty();
    cutBtn.setEnabled (hasSelection);
    copyBtn.setEnabled (hasSelection);
    pasteBtn.setEnabled (! arcClipboard.empty());
}

void MainComponent::setDrawingTool (int index)
{
    index = juce::jlimit (0, 11, index);
    score.setTool ((ScoreEditor::Tool) index);
    for (auto& c : workspaceScores)
        if (c != nullptr) c->setTool ((ScoreEditor::Tool) index);
    if (toolBox.getSelectedId() != index + 1)
        toolBox.setSelectedId (index + 1, juce::dontSendNotification);
    updateToolButtons();
}

void MainComponent::updateToolButtons()
{
    const int current = (int) score.getTool();
    for (int i = 0; i < (int) drawToolBtns.size(); ++i)
        drawToolBtns[(size_t) i].setToggleState (i == current, juce::dontSendNotification);
}

void MainComponent::copySelectedArcs()
{
    const auto ids = score.getSelectedArcs();
    if (ids.empty())
    {
        flash ("Select arcs to copy");
        updateUndoRedoButtons();
        return;
    }
    std::vector<upic::Arc> clips;
    {
        const juce::ScopedLock l (dataLock);
        for (const auto& a : curPage().arcs)
            if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                clips.push_back (a);
    }
    if (clips.empty())
    {
        flash ("Select arcs to copy");
        updateUndoRedoButtons();
        return;
    }
    arcClipboard = clips;
    flash ("Copied " + juce::String ((int) arcClipboard.size()) + " arc(s)");
    updateUndoRedoButtons();
}

void MainComponent::cutSelectedArcs()
{
    const auto ids = score.getSelectedArcs();
    if (ids.empty())
    {
        flash ("Select arcs to cut");
        updateUndoRedoButtons();
        return;
    }
    std::vector<upic::Arc> clips;
    bool changed = false;
    beginEdit ("Cut arcs");
    {
        const juce::ScopedLock l (dataLock);
        auto& page = curPage();
        for (const auto& a : page.arcs)
            if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                clips.push_back (a);
        page.arcs.erase (std::remove_if (page.arcs.begin(), page.arcs.end(),
            [&] (const upic::Arc& a)
            {
                return std::find (ids.begin(), ids.end(), a.id) != ids.end();
            }), page.arcs.end());
        changed = true;
    }
    if (! changed || clips.empty())
    {
        cancelEdit();
        flash ("Select arcs to cut");
        updateUndoRedoButtons();
        return;
    }
    arcClipboard = clips;
    markModelChanged();
    endEdit();
    score.setSelectedArcs ({});
    refreshBoxes();
    publishModelSnapshot();
    score.repaint();
    flash ("Cut " + juce::String ((int) arcClipboard.size()) + " arc(s)");
    updateUndoRedoButtons();
}

void MainComponent::pasteArcs()
{
    if (arcClipboard.empty())
    {
        flash ("The arc clipboard is empty - copy or cut arcs first");
        updateUndoRedoButtons();
        return;
    }
    std::vector<int> created;
    bool changed = false;
    beginEdit ("Paste arcs");
    {
        const juce::ScopedLock l (dataLock);
        auto& page = curPage();
        const double off = juce::jlimit (0.1, 1.0, page.durationSec * 0.05);
        int nextId = juce::jmax (1, page.nextArcId);
        for (const auto& src : arcClipboard)
        {
            if ((int) page.arcs.size() >= upic::limits::kMaxArcsPerPage
                || nextId > upic::limits::kMaxItemId)
                break;
            upic::Arc c = src;
            c.id = nextId++;
            // Pasting in another material editor (Osc, Sample, Live, PM, Bank)
            // puts the copies on that editor's layer and voice.
            if (c.mode != drawMatMode)
            {
                c.mode = drawMatMode;
                if (drawMatMode == 1)
                {
                    c.sampleId = drawSampleId;
                    c.refFreq = drawRef;
                }
                else if (drawMatMode == 2)
                    c.refFreq = drawRef;
                else if (drawMatMode == 3)
                {
                    c.pmRatio = pmRatioSlider.getValue();
                    c.pmIndex = pmIndexSlider.getValue();
                    c.pmFeedback = pmFeedbackSlider.getValue();
                    c.pmOps = upic::phase_modulation::opsCountForItemId (pmOpsBox.getSelectedId());
                }
                else if (drawMatMode == 5)
                    applyBankVoice (c);   // U9g: a copy crossing onto the bank layer takes the bank on show
            }
            for (auto& pt : c.points)
                pt.t = juce::jlimit (0.0, page.durationSec, pt.t + off);
            created.push_back (c.id);
            page.arcs.push_back (std::move (c));
            changed = true;
        }
        page.nextArcId = nextId;
    }
    if (! changed)
    {
        cancelEdit();
        flash ("This page is full - no arcs pasted");
        updateUndoRedoButtons();
        return;
    }
    markModelChanged();
    endEdit();
    score.setSelectedArcs (created);
    refreshBoxes();
    publishModelSnapshot();
    score.repaint();
    flash ("Pasted " + juce::String ((int) created.size()) + " arc(s)");
    updateUndoRedoButtons();
}

// R3.2: the document session's restore door: the shell's half of the undo.
// The piece is replaced through the normal loader, so the same checks and
// the same limits apply as to a loaded piece.
bool MainComponent::restorePieceModel (const upic::PieceModel& model)
{
    // the selection and the transport are read before the piece is replaced
    // (the loader puts the selection on the first item of the bank it loads)
    const int waveId = document.selection().wave;
    const int envelopeId = document.selection().envelope;
    const int ampTableId = document.selection().ampTable;
    const int sequenceId = document.selection().sequence;
    const int sampleSlotIndex = document.selection().sampleSlot;
    const bool wasPlaying = transportActive();

    // Use the same validation as loading a file, without marking the
    // restored snapshot as a newly opened document.
    upic::PieceModel candidate;
    upic::PieceDiagnostics diagnostics;
    if (! upic::pieceFromVar (upic::pieceToVar (model), candidate, diagnostics))
        return false;
    commitPieceModel (candidate, diagnostics);

    restoreHistorySelections (waveId, envelopeId, ampTableId, sequenceId,
                              sampleSlotIndex);

    // Advance the model revision. DocumentSession reconciles the save point.
    markModelChanged();
    // the transport was running: it starts again, so the undo does not
    // silence the app
    if (wasPlaying) startPlayback();
    return true;
}

void MainComponent::restoreHistorySelections (int waveId, int envelopeId,
                                              int ampTableId, int sequenceId,
                                              int sampleSlotIndex)
{
    const auto hasWave = [this, waveId]
    {
        for (const auto& w : waveforms) if (w.id == waveId) return true;
        return false;
    };
    const auto hasEnvelope = [this, envelopeId]
    {
        for (const auto& e : envelopes) if (e.id == envelopeId) return true;
        return false;
    };
    const auto hasAmpTable = [this, ampTableId]
    {
        for (const auto& t : ampTables) if (t.id == ampTableId) return true;
        return false;
    };
    const auto hasSequence = [this, sequenceId]
    {
        for (const auto& s : sequences) if (s.id == sequenceId) return true;
        return false;
    };

    if (hasWave() && ! waveforms.empty()) document.selection().wave = waveId;
    else if (! waveforms.empty()) document.selection().wave = waveforms.front().id;
    if (hasEnvelope() && ! envelopes.empty()) document.selection().envelope = envelopeId;
    else if (! envelopes.empty()) document.selection().envelope = envelopes.front().id;

    if (hasAmpTable()) document.selection().ampTable = ampTableId;
    else document.selection().ampTable = ampTables.empty() ? -1 : ampTables.front().id;

    if (hasSequence()) document.selection().sequence = sequenceId;
    else document.selection().sequence = sequences.empty() ? -1 : sequences.front().id;

    document.selection().sampleSlot = juce::jlimit (0, juce::jmax (0, (int) sampleSlots.size() - 1),
                                                sampleSlotIndex);
    refreshBoxes();
    refreshAmpTableEditor();
}

//==============================================================================
// v1.33.4 (M28): the page render as a job.
//
// The file chooser calls this, and so does the selftest (the report needs a
// message loop, but the file is written either way). The destination can be
// a document-provider document (Android): it is rendered into a local
// temporary file and then copied into the chosen document.
void MainComponent::exportPageAsJob (const juce::URL& url)
{
    if (! url.isWellFormed()) return;
    const bool isLocal = upic::isPlainFileURL (url);
    juce::File temp;
    if (! isLocal)
    {
        temp = juce::File::createTempFile (".wav");
        if (temp == juce::File())
        {
            flash ("Could not make a temporary file for the render");
            return;
        }
    }

    // the model is captured here, under the lock - the worker never touches
    // the component again
    auto model = std::make_shared<ExportModel> (captureExportModel());
    juce::Component::SafePointer<MainComponent> sp (this);
    startJob ("Rendering the page",
        [model, url, isLocal, temp] (Job& job)
        {
            // v1.33.4 (H8): the page is rendered straight into the file,
            // block by block: the file is as long as the page's own time
            // needs (a warped page used to be cut off at the end) and the
            // memory stays flat. The session's pitch algorithm and grain
            // sizes come with it, so the file sounds like the session.
            const juce::File target = isLocal ? url.getLocalFile() : temp;
            // WP10: a page may last an hour now, but a WAV file cannot hold
            // more than 4 GB - at a high sample rate (or warped, which makes
            // the audio longer than the score) the hour does not fit. Say so
            // instead of writing a file whose header cannot describe it.
            const double framesWanted = std::ceil (model->page.audioDurationSec() * model->sr);
            const bool fitsAWav = wavLengthFits (framesWanted, 2, 16);
            const bool rendered = fitsAWav && exportPageToFile (target, *model,
                [&job] (int percent)
                {
                    job.progress.store (juce::jlimit (0, 100, percent),
                                       std::memory_order_relaxed);
                    return ! job.cancelled.load (std::memory_order_relaxed);
                });

            bool ok = rendered;
            juce::String error;
            if (ok && ! isLocal)
                ok = upic::copyLocalFileToPicked (temp, url, error);
            if (! isLocal)
                temp.deleteFile();

            job.ok = ok;
            if (job.cancelled.load (std::memory_order_relaxed))
                job.message = "Render cancelled - " + upic::pickedFileName (url) + " was not written";
            else if (! fitsAWav)
                job.message = "Render refused - RIFF WAV size limit exceeded at "
                            + juce::String (model->sr / 1000.0, 1) + " kHz. Lower the sample rate or shorten the page. File unchanged.";
            else if (ok)
                job.message = "Rendered " + upic::pickedFileName (url);
            else
                job.message = error.isNotEmpty()
                    ? error
                    : ("Render failed - " + upic::pickedFileName (url) + " was not written");
        },
        [sp] (Job& job) { if (sp != nullptr) sp->flash (job.message); });
}

void MainComponent::renderWav()
{
    // v1.33.4 (H11): the chooser can stay open while the window is closed,
    // so the callback carries a safe pointer instead of a raw `this`.
    juce::Component::SafePointer<MainComponent> sp (this);
    // R7.3: the picker owns the chooser's lifetime and reads its URL.
    upic::file_picker::saveFile ("Render current page to WAV",
                                 upic::paths::documentsDirectory()
                                     .getChildFile ("upic-page.wav"),
                                 "*.wav",
        [sp] (const juce::URL& picked) {
            if (sp == nullptr) return;
            // v1.33.4 (M17): the destination can be a document-provider URL
            // (Android). A local destination is rendered straight into the
            // file; a provider document is rendered into a local temporary
            // file and then copied into the chosen document.
            const auto url = upic::pickedURLWithExtension (picked, "wav");
            if (! url.isWellFormed()) return;
            // v1.33.4 (M28): the render runs on a worker thread, so the
            // window stays alive and the audio thread is not held up by it.
            sp->exportPageAsJob (url);
        });
}

