#include "ExactValue.h"
#include "MainComponent.h"
#include "ApplicationAudio.h"
#include "PitchContour.h"
#include "UpicButtonIcons.h"   // U11: the pass that names a panel built on demand

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>
#include <vector>

//==============================================================================
// WP7 (Wave F, 2026-11-21): the sample extraction panel.
//
// The panel is deliberately in its own file: it is a self-contained WP7
// region, and the parallel WP8 branch does not touch it. Everything here runs
// on the message thread. The analysis and the preview material are prepared
// before they enter a ModelSnapshot; the audio thread only reads the
// finished snapshot and renders the isolated preview page.
namespace
{
    template <typename Bank>
    int nextId (const Bank& bank)
    {
        // Wavetable and envelope banks share the piece's id space, whose
        // first built-in asset is id 0. Reuse the same free-id rule as the
        // rest of the model instead of minting an id that may already be in
        // use.
        return upic::nextBankId (bank, 0);
    }

    template <typename Bank>
    bool hasName (const Bank& bank, const juce::String& name)
    {
        for (const auto& item : bank)
            if (item.name.equalsIgnoreCase (name)) return true;
        return false;
    }

    template <typename Bank>
    juce::String uniqueName (const Bank& bank, const juce::String& base)
    {
        if (! hasName (bank, base)) return base;
        for (int n = 2;; ++n)
        {
            const auto candidate = base + " " + juce::String (n);
            if (! hasName (bank, candidate)) return candidate;
        }
    }
}

//==============================================================================
void MainComponent::invalidatePitchTrace()
{
    ++pitchTraceGeneration;
    if (auto job = pitchTraceJob.lock()) job->cancelled.store (true, std::memory_order_relaxed);
    pitchTraceJob.reset();
    score.setPitchTracePreview ({});
    if (auto* dialog = pitchTraceDialog.getComponent())
    {
        pitchTraceDialog = nullptr;
        dialog->exitModalState (0);
    }
}

namespace
{
    struct PitchTraceChoice
    {
        size_t index;
        double start, end, rate;
        std::weak_ptr<const juce::AudioBuffer<float>> data;
    };

    double traceNumber (const juce::AlertWindow& window, const juce::String& field)
    {
        const auto text = window.getTextEditorContents (field).trim().toStdString();
        char* end = nullptr;
        const double value = std::strtod (text.c_str(), &end);
        return end != text.c_str() && *end == 0 ? value : std::numeric_limits<double>::quiet_NaN();
    }

    int traceChannel (const juce::AudioBuffer<float>& data, int first, int count, upic::Job& job)
    {
        // Analyse the strongest channel. A stereo sum can cancel a pitched
        // signal when the channels are out of phase.
        int best = 0;
        double bestEnergy = 0.0;
        for (int channel = 0; channel < data.getNumChannels(); ++channel)
        {
            const auto* signal = data.getReadPointer (channel, first);
            double sum = 0.0, sumSquares = 0.0;
            for (int i = 0; i < count; ++i)
            {
                if ((i & 4095) == 0 && job.cancelled.load (std::memory_order_relaxed)) return best;
                const double sample = signal[i];
                sum += sample;
                sumSquares += sample * sample;
            }
            const double energy = sumSquares - sum * sum / count;
            if (energy > bestEnergy) { best = channel; bestEnergy = energy; }
        }
        return best;
    }
}

void MainComponent::showPitchTraceDialog()
{
    if (jobRunning())
    {
        flash ("Another job is running. Wait for it or cancel it first.");
        return;
    }

    juce::StringArray names;
    std::vector<PitchTraceChoice> choices;
    int defaultChoice = 1;
    {
        const juce::ScopedLock lock (dataLock);
        for (size_t i = 0; i < sampleSlots.size(); ++i)
        {
            const auto& slot = sampleSlots[i];
            if (! slot.loaded() || ! std::isfinite (slot.sampleRate)
                || slot.sampleRate < 1000.0 || slot.sampleRate > upic::limits::kMaxSampleRate) continue;
            const auto rate = slot.sampleRate;
            choices.push_back ({ i, slot.regionStart() / rate, slot.regionEnd() / rate, rate, slot.data });
            names.add (juce::String (slot.id) + "  " + slot.name);
            if ((int) i == document.selection().sampleSlot) defaultChoice = names.size();
        }
    }
    if (choices.empty())
    {
        flash ("Load a sample before tracing its pitch");
        return;
    }

    invalidatePitchTrace();
    const auto generation = pitchTraceGeneration;
    auto* window = new juce::AlertWindow ("Trace pitch from sample",
                                          "Choose a range in the recorded sample.",
                                          juce::MessageBoxIconType::NoIcon, this);
    pitchTraceDialog = window;
    window->addComboBox ("slot", names, "Sample");
    window->addTextEditor ("start", {}, "Start (seconds)");
    window->addTextEditor ("end", {}, "End (seconds)");
    window->addTextEditor ("min", "60", "Minimum pitch (Hz)");
    window->addTextEditor ("max", "1200", "Maximum pitch (Hz)");
    window->addTextEditor ("smoothing", "1", "Smoothing (0 to 8 frames)");
    window->addTextEditor ("silence", "-50", "Silence threshold (dBFS)");
    window->addButton ("Preview", 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    const juce::Component::SafePointer<MainComponent> safe (this);
    const juce::Component::SafePointer<juce::AlertWindow> dialog (window);
    auto* slotBox = window->getComboBoxComponent ("slot");
    slotBox->onChange = [dialog, choices]
    {
        if (dialog == nullptr) return;
        const int index = dialog->getComboBoxComponent ("slot")->getSelectedItemIndex();
        if (index < 0 || index >= (int) choices.size()) return;
        const auto& choice = choices[(size_t) index];
        dialog->getTextEditor ("start")->setText (juce::String (choice.start, 9));
        dialog->getTextEditor ("end")->setText (juce::String (choice.end, 9));
        dialog->getTextEditor ("max")->setText (juce::String (std::min (1200.0, choice.rate * 0.4)));
    };
    slotBox->setSelectedId (defaultChoice, juce::dontSendNotification);
    slotBox->onChange();

    window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, dialog, choices, generation] (int action)
    {
        if (safe == nullptr || dialog == nullptr || safe->pitchTraceGeneration != generation) return;
        safe->pitchTraceDialog = nullptr;
        if (action != 1) return;
        const int index = dialog->getComboBoxComponent ("slot")->getSelectedItemIndex();
        if (index < 0 || index >= (int) choices.size()) return;
        const auto& choice = choices[(size_t) index];
        {
            const juce::ScopedLock lock (safe->dataLock);
            if (choice.index >= safe->sampleSlots.size()
                || safe->sampleSlots[choice.index].data != choice.data.lock()
                || ! upic::exactlyEqual (safe->sampleSlots[choice.index].sampleRate, choice.rate))
            {
                safe->flash ("The selected sample changed. Open the pitch trace again.");
                return;
            }
        }
        safe->startPitchTrace (choice.index, traceNumber (*dialog, "start"),
                               traceNumber (*dialog, "end"), traceNumber (*dialog, "min"),
                               traceNumber (*dialog, "max"), traceNumber (*dialog, "smoothing"),
                               traceNumber (*dialog, "silence"));
    }), true);
}

void MainComponent::startPitchTrace (size_t slotIndex, double start, double end,
                                     double minHz, double maxHz, double smoothing, double silenceDb)
{
    if (jobRunning())
    {
        flash ("Another job is running. Wait for it or cancel it first.");
        return;
    }
    upic::SampleSlot sample;
    upic::ArcFrame frame;
    {
        const juce::ScopedLock lock (dataLock);
        if (slotIndex >= sampleSlots.size()) return;
        sample = sampleSlots[slotIndex];
        frame = curPage().frame();
    }
    if (! sample.loaded() || ! std::isfinite (sample.sampleRate)
        || sample.sampleRate < 1000.0 || sample.sampleRate > upic::limits::kMaxSampleRate)
    {
        flash ("The selected sample is unavailable");
        return;
    }
    const auto rate = sample.sampleRate;
    const int size = sample.totalFrames();
    const auto bytes = (std::uint64_t) size * (std::uint64_t) sample.data->getNumChannels() * sizeof (float);
    if (bytes > upic::limits::kMaxTotalSampleBytes)
    {
        flash ("The selected sample exceeds the sample memory limit");
        return;
    }
    if (! std::isfinite (start) || ! std::isfinite (end) || start < 0.0 || end <= start
        || end > ((double) size + 0.5) / rate)
    {
        flash ("Choose a start and end within the sample");
        return;
    }
    if (! std::isfinite (minHz) || ! std::isfinite (maxHz) || minHz < 20.0 || maxHz <= minHz
        || maxHz > std::min (8000.0, rate * 0.4) || ! std::isfinite (smoothing)
        || smoothing < 0.0 || smoothing > 8.0 || ! upic::exactlyEqual (std::floor (smoothing), smoothing)
        || ! std::isfinite (silenceDb) || silenceDb < -100.0 || silenceDb > 0.0)
    {
        flash ("Check the pitch limits, smoothing (0 to 8), and silence threshold (-100 to 0 dBFS)");
        return;
    }

    const int first = std::min (size, (int) std::lround (start * rate));
    const int count = std::min (size, (int) std::lround (end * rate)) - first;
    const upic::pitch_contour::Options options { minHz, maxHz, silenceDb, (int) smoothing };
    invalidatePitchTrace();
    const auto generation = pitchTraceGeneration;
    auto result = std::make_shared<std::vector<upic::ArcPoint>>();
    const juce::Component::SafePointer<MainComponent> safe (this);
    const auto inputsMatch = [safe, frame, slotIndex, rate, data = std::weak_ptr (sample.data)]
    {
        const juce::ScopedLock lock (safe->dataLock);
        const auto current = safe->curPage().frame();
        const auto source = data.lock();
        return source && slotIndex < safe->sampleSlots.size() && safe->sampleSlots[slotIndex].data == source
            && upic::exactlyEqual (safe->sampleSlots[slotIndex].sampleRate, rate) && upic::exactlyEqual (current.duration, frame.duration)
            && upic::exactlyEqual (current.pitchLo, frame.pitchLo) && upic::exactlyEqual (current.pitchHi, frame.pitchHi);
    };
    startJob ("Tracing pitch", [sampleData = std::move (sample.data), rate, first, count, options, frame, result] (Job& job)
    {
        const auto progress = [&job] (int percent)
        {
            job.progress.store (percent, std::memory_order_relaxed);
            return ! job.cancelled.load (std::memory_order_relaxed);
        };
        if (count >= 16)
        {
            const int channel = traceChannel (*sampleData, first, count, job);
            if (! progress (0)) return;
            const auto frames = upic::pitch_contour::analyse (sampleData->getReadPointer (channel, first),
                                                                count, rate, options, progress);
            if (job.cancelled.load (std::memory_order_relaxed)) return;
            *result = upic::pitch_contour::toArc (frames, count / rate, frame.duration, frame.pitchLo, frame.pitchHi);
        }
        job.progress.store (100, std::memory_order_relaxed);
        job.ok = true;
    },
    [safe, generation, inputsMatch, result] (Job& job)
    {
        if (safe == nullptr || generation != safe->pitchTraceGeneration) return;
        safe->pitchTraceJob.reset();
        if (job.cancelled.load (std::memory_order_relaxed))
        {
            safe->flash ("Pitch trace cancelled");
            return;
        }
        if (! inputsMatch())
        {
            safe->flash ("The score or sample changed during the pitch trace");
            return;
        }
        if (! job.ok || result->size() < 2)
        {
            safe->flash (job.ok ? "No confident pitch was found in the selected range" : "Pitch analysis failed");
            return;
        }

        safe->score.setPitchTracePreview (*result);
        auto* confirm = new juce::AlertWindow ("Pitch contour preview",
                                               "Apply to add the contour as an arc on this page.",
                                               juce::MessageBoxIconType::NoIcon, safe.getComponent());
        safe->pitchTraceDialog = confirm;
        confirm->addButton ("Apply", 1, juce::KeyPress (juce::KeyPress::returnKey));
        confirm->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        confirm->enterModalState (true, juce::ModalCallbackFunction::create ([safe, generation, inputsMatch, result] (int action)
        {
            if (safe == nullptr || safe->pitchTraceGeneration != generation) return;
            safe->pitchTraceDialog = nullptr;
            safe->score.setPitchTracePreview ({});
            if (action != 1) return;
            if (inputsMatch()) safe->score.commitPitchTrace (std::move (*result));
            else safe->flash ("The score or sample changed. Open the pitch trace again.");
        }), true);
        const auto bounds = safe->getScreenBounds();
        confirm->setCentrePosition (bounds.getCentreX(), bounds.getY() + confirm->getHeight() / 2 + 12);
    });
    pitchTraceJob = jobs.current();
}

void MainComponent::openSampleExtractPanel()
{
    // The preview engine is prepared only by prepareToPlay()/the host's
    // preparation lifecycle. Preparing it here could race the audio callback
    // that reads the same engine - prepare() releases every voice pool and
    // grows buffers.
    if (! sampleExtractPanel)
    {
        sampleExtractPanel = std::make_unique<SampleExtractPanel>();
        // The panel is added hidden: the material is captured (and analysed)
        // below, and that analysis is a message-thread autocorrelation - the
        // window must not show a frozen panel while it runs.
        addChildComponent (*sampleExtractPanel);
        sampleExtractPanel->setBounds (getLocalBounds());
        // U11: the panel is built when it is opened, after the shell's naming
        // pass, so its own controls are named here.
        upic::a11y::nameEverything (*sampleExtractPanel);

        sampleExtractPanel->onDetect = [this]
        {
            sampleExtractPanel->analyse();
            if (sampleExtractPanel->isPreviewOn())
            {
                // Detect refreshes the current A/B side; it never toggles it.
                // The restart publishes the new analysis and a new transport
                // generation as one snapshot.
                restartSampleExtractPreview();
            }
        };
        sampleExtractPanel->onAlign = [this]
        {
            sampleExtractPanel->alignCycle();
            if (sampleExtractPanel->isPreviewOn())
            {
                // Align refreshes the current A/B side; it never toggles it.
                restartSampleExtractPreview();
            }
        };
        sampleExtractPanel->onChannelChanged = [this]
        {
            // The panel has already re-analysed the chosen mono channel.
            // Republish the current A/B side so the original preview, the
            // extracted cycle and the saved asset all name that channel.
            if (sampleExtractPanel->isPreviewOn())
                restartSampleExtractPreview();
        };
        sampleExtractPanel->onPreview = [this] { previewSampleExtract(); };
        sampleExtractPanel->onToWave = [this] { saveSampleCycleToWave(); };
        sampleExtractPanel->onToEnv = [this] { saveSampleEnvelope(); };
        sampleExtractPanel->onClose = [this] { closeSampleExtractPanel(); };
    }

    // Capture the source slot. The panel keeps this immutable context, so a
    // later selection, load or undo cannot pair old analysis with new audio.
    upic::SampleSlot material;
    {
        const juce::ScopedLock l (dataLock);
        if (document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size())
            material = sampleSlots[(size_t) document.selection().sampleSlot];
    }

    sampleExtractPanel->setMaterial (&material);
    const bool canPreview = sampleExtractPanel->hasMaterial();
    // Opening the panel never arms a preview that would start later by
    // itself. While the transport is running the A/B route stays idle.
    const bool autoPreview = canPreview && ! transportActive();
    sampleExtractPanel->setPreviewState (autoPreview, false);
    sampleExtractPanel->setVisible (true);
    sampleExtractPanel->toFront (true);
    sampleExtractPanel->grabKeyboardFocus();
    raiseCollapseControls();

    if (autoPreview)
        restartSampleExtractPreview();
    else
        cancelSampleExtractPreview();
}

//==============================================================================
void MainComponent::closeSampleExtractPanel()
{
    // Clear the panel first, then cancel and publish: the snapshot that goes
    // out must contain neither the route nor the old payload.
    if (sampleExtractPanel)
    {
        sampleExtractPanel->setPreviewState (false, false);
        sampleExtractPanel->setVisible (false);
        sampleExtractPanel->clearMaterial();
    }
    cancelSampleExtractPreview();
}

void MainComponent::advanceSampleExtractPreviewGeneration()
{
    ++sampleExtractPreviewState.generation;
    applicationAudio->sampleExtractPreviewGenerationPublished.store (
        sampleExtractPreviewState.generation, std::memory_order_release);
}

void MainComponent::resetSampleExtractRoute()
{
    // Bumping the generation makes an old audio block harmless even if it
    // is already inside the renderer. The message thread alone writes this
    // state; the audio thread never writes it back.
    const auto cancelledGeneration = sampleExtractPreviewState.generation;
    advanceSampleExtractPreviewGeneration();
    sampleExtractPreviewState.route = SampleExtractRoute::none;
    sampleExtractPreviewState.durationFrames = 0;
    // Release only the exact extraction token this cancellation owns. An
    // ordinary route, or a newer extraction generation, must not be stolen.
    applicationAudio->previewRouter.releaseRouteTokenIf (makeAudioPreviewRouteToken (
        AudioPreviewRoute::sampleExtract, cancelledGeneration));
}

void MainComponent::cancelSampleExtractPreview()
{
    resetSampleExtractRoute();
    if (sampleExtractPanel)
        sampleExtractPanel->setPreviewState (false, false);
    // Cancellation is published immediately by every caller: a stale active
    // route in the last snapshot would revive the old preview on the audio
    // thread even though the panel is already closed.
    publishModelSnapshot();
}

void MainComponent::cancelSampleExtractPreviewGeneration (
    std::uint64_t generation)
{
    // Message thread only. The exact generation check is the ownership
    // rule: a lifecycle request for an old preview must leave a newer one
    // armed and untouched.
    if (sampleExtractPreviewState.generation == generation)
        cancelSampleExtractPreview();
}

void MainComponent::invalidateSampleExtractSource()
{
    if (! sampleExtractPanel && sampleExtractPreviewState.route == SampleExtractRoute::none)
        return;

    // A captured source is useful only while it still describes material in
    // the current piece. Closing it on replacement/load/undo avoids saving
    // a result derived from an older take.
    //
    // The caller publishes the model change that invalidated this source, so
    // the route and the new material travel in the same snapshot.
    resetSampleExtractRoute();
    if (sampleExtractPanel)
    {
        sampleExtractPanel->setPreviewState (false, false);
        sampleExtractPanel->setVisible (false);
        sampleExtractPanel->clearMaterial();
    }
}

//==============================================================================
void MainComponent::restartSampleExtractPreview()
{
    if (! sampleExtractPanel || ! sampleExtractPanel->isPreviewOn()
        || ! sampleExtractPanel->hasMaterial() || transportActive())
    {
        cancelSampleExtractPreview();
        return;
    }

    // R6.3: the router owns the table. It clears the ordinary record under
    // its own lock and takes the token; this lambda prepares the extraction
    // material and returns the generation the token must carry. A claim that
    // captured an epoch from the other side of a host boundary is refused.
    const bool claimed = applicationAudio->previewRouter.claimExtraction (
        applicationAudio->previewRouter.captureEpoch(), [this]
        {
            advanceSampleExtractPreviewGeneration();
            sampleExtractPreviewState.route = sampleExtractPanel->isPreviewExtracted()
                ? SampleExtractRoute::extracted : SampleExtractRoute::original;
            sampleExtractPreviewState.durationFrames = juce::jmax (256,
                (int) (audioSampleRate() * 2.0));
            return sampleExtractPreviewState.generation;
        });
    if (! claimed)
        return;

    // The extraction route won the arbitration inside the router; its
    // generation is part of the token, so an older snapshot cannot render
    // this request (or render beside an ordinary route).
    publishModelSnapshot();
}

//==============================================================================
void MainComponent::previewSampleExtract()
{
    if (! sampleExtractPanel || ! sampleExtractPanel->hasMaterial())
    {
        flash ("There is no material to preview");
        return;
    }

    if (transportActive())
    {
        flash ("Stop the transport to hear the sample extraction preview");
        return;
    }

    const bool extracted = ! sampleExtractPanel->isPreviewExtracted();
    if (extracted && ! sampleExtractPanel->hasCycle())
    {
        flash ("No repeating loop was found - there is no cycle to preview");
        return;
    }

    sampleExtractPanel->setPreviewState (true, extracted);
    restartSampleExtractPreview();

    flash (extracted ? "A/B preview: the extracted cycle"
                      : "A/B preview: the original material");
}

//==============================================================================
bool MainComponent::saveSampleCycleToWave()
{
    if (! sampleExtractPanel || ! sampleExtractPanel->hasCycle()
        || ! sampleExtractPanel->hasPreviewWave())
    {
        flash ("No repeating loop was found - there is no cycle to save");
        return false;
    }
    if ((int) waveforms.size() >= upic::limits::kMaxWaveforms)
    {
        flash ("A piece holds at most " + juce::String (upic::limits::kMaxWaveforms)
               + " wavetables (the limit) - delete one before extracting another");
        return false;
    }

    beginEdit ("Extract the wavetable");
    bool ok = false;
    {
        const juce::ScopedLock l (dataLock);
        const int id = nextId (waveforms);
        // A fresh bank may legitimately mint id 0 (the built-in wave space
        // starts there); only -1 means that no free id is left.
        if (id < 0 || id > upic::limits::kMaxItemId)
        {
            flash ("The wavetable bank has no free id left");
        }
        else
        {
            juce::String base = "Extracted cycle";
            const auto sourceName = sampleExtractPanel->sourceName();
            if (sourceName.isNotEmpty()) base = sourceName + " cycle";

            // Save the EXACT vector the A/B preview auditioned. Converting
            // again here would resample or normalise differently from what
            // the user heard.
            upic::Waveform wave = sampleExtractPanel->previewWaveform();
            wave.id = id;
            wave.name = uniqueName (waveforms, base);
            wave.colour = upic::paletteColour (id);
            waveforms.push_back (wave);
            document.selection().wave = id;
            ok = true;
        }
    }

    if (ok)
    {
        waveLib.setSource (LibraryManager::Source::Piece);
        afterLibraryChange();
    }
    endEdit();

    if (ok)
        flash ("Saved the extracted cycle as wavetable " + juce::String (document.selection().wave));
    return ok;
}

//==============================================================================
bool MainComponent::saveSampleEnvelope()
{
    if (! sampleExtractPanel || sampleExtractPanel->envelopePoints().empty())
    {
        flash ("There is no material to extract an envelope from");
        return false;
    }
    if ((int) envelopes.size() >= upic::limits::kMaxEnvelopes)
    {
        flash ("A piece holds at most " + juce::String (upic::limits::kMaxEnvelopes)
               + " envelopes (the limit) - delete one before extracting another");
        return false;
    }

    beginEdit ("Extract the envelope");
    bool ok = false;
    {
        const juce::ScopedLock l (dataLock);
        const int id = nextId (envelopes);
        // As with the wave bank, id 0 is a valid envelope id.
        if (id < 0 || id > upic::limits::kMaxItemId)
        {
            flash ("The envelope bank has no free id left");
        }
        else
        {
            juce::String base = "Extracted envelope";
            const auto sourceName = sampleExtractPanel->sourceName();
            if (sourceName.isNotEmpty()) base = sourceName + " envelope";

            upic::Envelope envelope (id, uniqueName (envelopes, base),
                                     upic::paletteColour (id));
            envelope.points = sampleExtractPanel->envelopePoints();
            if (envelope.points.size() < 2) envelope.presetFlat();
            envelopes.push_back (envelope);
            document.selection().envelope = id;
            ok = true;
        }
    }

    if (ok)
    {
        envLib.setSource (LibraryManager::Source::Piece);
        afterLibraryChange();
    }
    endEdit();

    if (ok)
        flash ("Saved the extracted contour as envelope " + juce::String (document.selection().envelope));
    return ok;
}

//==============================================================================
void MainComponent::addSampleExtractPreview (ModelSnapshot& snap)
{
    snap.samplePreviewPage.reset();
    snap.samplePreviewSlots.clear();
    snap.samplePreviewWaves.clear();
    snap.samplePreviewEnvelopes.clear();
    snap.sampleExtractPreview = sampleExtractPreviewState;

    const auto route = sampleExtractPreviewState.route;
    if (route == SampleExtractRoute::none || ! sampleExtractPanel
        || ! sampleExtractPanel->isVisible() || ! sampleExtractPanel->isPreviewOn())
        return;

    // The panel's captured cycle is the one and only source of the pitch of
    // the comparison. Both sides are auditioned at the same reference, so
    // the A/B toggle changes the material, not the pitch.
    const double cycleHz = sampleExtractPanel->cycle().ok
                             ? sampleExtractPanel->cycle().frequencyHz : 0.0;
    double ref = cycleHz > 0.0 ? cycleHz : sampleExtractPanel->sourceSlot().refFreq;
    if (! (ref > 0.0)) ref = 440.0;
    ref = upic::limits::clampFinite (ref, 1.0, 20000.0);

    upic::Page page;
    page.durationSec = 4.0;

    upic::Arc arc;
    arc.id = 1;
    arc.refFreq = ref;
    arc.intensity = 1.0f;
    arc.amplitudeTableId = -1;
    arc.envelopeId = 0;         // the isolated flat envelope below
    arc.points = { { 0.0, ref }, { 4.0, ref } };

    if (route == SampleExtractRoute::extracted && sampleExtractPanel->hasPreviewWave())
    {

        // Preview the exact converted wavetable "To wave" saves. It lives
        // in the snapshot's own vector, outside the piece's wave bank.
        snap.samplePreviewWaves.push_back (sampleExtractPanel->previewWaveform());
        arc.mode = 0;              // the oscillator path
        arc.waveformId = snap.samplePreviewWaves.front().id;
    }
    else
    {
        // Use the same mono channel as the detector for the original side.
        // This avoids an antiphase recording averaging to silence in one
        // side of the A/B comparison.
        upic::SampleSlot slot = sampleExtractPanel->sourceSlot();
        if (! slot.loaded()) return;

        auto original = sampleExtractPanel->originalPreviewBuffer();
        if (original.getNumSamples() <= 0) return;

        slot.data = std::make_shared<const juce::AudioBuffer<float>> (std::move (original));
        // One explicit neutral comparison policy: no inherited direction,
        // fades, level or gain from the piece's slot.
        slot.reversed = false;
        slot.fadeInSec = 0.0;
        slot.fadeOutSec = 0.0;
        slot.level = 1.0f;
        slot.gain = 1.0f;
        slot.loopStart = 0;
        slot.loopEnd = slot.data->getNumSamples();
        slot.refFreq = ref;

        // The preview material is kept out of snap.slots. Normal playback
        // and freeze therefore continue to use the real material.
        snap.samplePreviewSlots.push_back (slot);

        arc.mode = 1;              // the material path
        arc.pitchMode = 0;         // varispeed: the preview allocates nothing
        arc.sampleId = slot.id;
    }

    page.arcs.push_back (arc);
    snap.samplePreviewPage = std::make_shared<const upic::Page> (std::move (page));

    // The preview owns a flat envelope. It cannot inherit an edited or
    // deleted envelope from the piece's global bank.
    upic::Envelope flat (0, "Flat", juce::Colours::white);
    flat.presetFlat();
    snap.samplePreviewEnvelopes.push_back (std::move (flat));
}

//==============================================================================

//==============================================================================