#include "MainComponent.h"
#include "ApplicationAudio.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <utility>

//==============================================================================
// The live input and the capture: the input tap (lock-free, on the audio
// thread), the capture lifecycle and the device inputs.

//==============================================================================
// v1.11 VST3 plugin mode: the host's input bus count replaces the device input
// count. The process buffer itself follows the same in-place convention as a
// device callback buffer (channel k carries input k on entry), so the live tap
// below needs no special case.
void MainComponent::setPluginInputChannelCount(int numChannels)
{
    if (! pluginMode_) return;
    applicationAudio->numLiveInputs = juce::jlimit(0, 2, numChannels);
}

//==============================================================================
// v1.4 live input: input tap (audio thread, lock-free) + capture lifecycle.
// The tap copies the player buffer's input channels to inScratch BEFORE the
// clear, and advances the capture ring. Slot install happens on the message
// thread via handoffCapture -> finalizeCapture (same SafePointer pattern as
// the transport callbacks above).
void MainComponent::updateRevBuffers()
{
    // The message thread only *asks*: the duration becomes a frame count the
    // audio thread reads, and the restart flag makes it reset its state. The
    // buffers themselves are allocated once (at the maximum duration), so
    // nothing is reallocated while the audio thread may be reading them.
    applicationAudio->revBufFrames.store(juce::jmax(1024, (int) std::lround(applicationAudio->revBufSec * audioSampleRate())));
    applicationAudio->revRestart.store(true, std::memory_order_relaxed);
}

void MainComponent::requestCaptureStop(int reason)
{
    if (! applicationAudio->capturing.load()) return;
    applicationAudio->capStopReason = reason;
    applicationAudio->capStopRequested = true;
}

void MainComponent::startCapture()
{
    if (applicationAudio->capturing.load()) return;
    const double rate = audioSampleRate() > 0.0 ? audioSampleRate() : 44100.0;
    // v1.33.4 (M19): the take keeps the device rate, so a device above the
    // app's ceiling is refused: the material would not survive a save and a
    // load (the loader keeps the rate it is given).
    if (rate < 1000.0 || rate > upic::limits::kMaxSampleRate)
    {
        flash("Cannot capture at this sample rate (" + juce::String (rate / 1000.0, 1) + " kHz)");
        capBtn.setToggleState(false, juce::dontSendNotification);
        return;
    }
    const int maxFrames = (int) juce::jmin((juce::int64) (1LL << 28),
                                            (juce::int64) (ApplicationAudio::kMaxCaptureSec * rate));
    if (maxFrames < 64)
    {
        flash("Cannot capture at this sample rate");
        capBtn.setToggleState(false, juce::dontSendNotification);
        return;
    }
    applicationAudio->capBuf.setSize(2, maxFrames);
    applicationAudio->capBuf.clear();
    applicationAudio->capRate = rate;
    applicationAudio->capMax = maxFrames;
    applicationAudio->capPos = 0;
    applicationAudio->capFinalCount = 0;
    applicationAudio->capDiscard = false;
    applicationAudio->capStopReason = 0;
    applicationAudio->capFinalReason = 0;
    applicationAudio->capturing = true;
    capBtn.setButtonText(upic::live_input::stopText());
}

void MainComponent::finalizeCapture()
{
    if (! applicationAudio->capReady.exchange(false)) return;
    capBtn.setToggleState(false, juce::dontSendNotification);
    capBtn.setButtonText(upic::live_input::captureText());
    repaint();

    const int reason = applicationAudio->capFinalReason;
    if (applicationAudio->capDiscard.exchange(false) || applicationAudio->capFinalCount < 64)
    {
        flash(reason == 4 ? "Take discarded (audio device changed)"
                          : "Take too short - discarded");
        return;
    }

    juce::AudioBuffer<float> take(2, applicationAudio->capFinalCount);
    take.copyFrom(0, 0, applicationAudio->capBuf, 0, 0, applicationAudio->capFinalCount);
    take.copyFrom(1, 0, applicationAudio->capBuf, 1, 0, applicationAudio->capFinalCount);

    const int slotIndex = juce::jlimit(0, (int) sampleSlots.size() - 1, document.selection().sampleSlot);
    const int sid = sampleSlots[(size_t) slotIndex].id;
    auto slot = upic::slotFromCapture(sid, takeName(), take, applicationAudio->capRate);

    runEdit ("Capture the material", [this, slotIndex, &slot]{
        // WP7: the panel's captured take is now stale. Invalidate it before
        // the replacement is published, so no preview or save can mix the old
        // analysis with the new material.
        invalidateSampleExtractSource();

        {
            // model is read by the audio thread -> mutate under the lock
            juce::ScopedLock l(dataLock);
            // the capture replaces the material, not the slot: the reverse flag
            // (v1.19), the Ref (M5) and the level (M5) belong to the slot, so
            // they survive
            const bool wasReversed = sampleSlots[(size_t) slotIndex].reversed;
            const double wasRef = sampleSlots[(size_t) slotIndex].refFreq;
            const float wasLevel = sampleSlots[(size_t) slotIndex].level;
            sampleSlots[(size_t) slotIndex] = slot;
            sampleSlots[(size_t) slotIndex].reversed = wasReversed;
            sampleSlots[(size_t) slotIndex].refFreq = wasRef;
            sampleSlots[(size_t) slotIndex].level = wasLevel;
            // M5: the material's edits (the trim, the fades, the normalise
            // gain) belong to the material that was there - the new take has
            // none of them.
            sampleSlots[(size_t) slotIndex].resetEdits();
            markModelChanged(); // v1.15: new material -> fade across it
            publishModelSnapshot(); // v1.18: the next block renders the take
        }
    });
    refreshBoxes();
    updateSampleView();
    pushVoice();
    repaint();

    const double secs = ((double) applicationAudio->capFinalCount) / juce::jmax(1.0, applicationAudio->capRate);
    juce::String msg = "Captured " + juce::String(secs, 1) + "s into slot " + juce::String(sid);
    if (reason == 2) msg += " (take full)";
    else if (reason == 3) msg += " (input lost)";
    flash(msg);
}

juce::String MainComponent::takeName()
{
    return "Take " + juce::Time::getCurrentTime().formatted("%H%M%S");
}

void MainComponent::ensureLiveInputFor(std::function<void(bool)> done)
{
    if (inputEnabled && applicationAudio->numLiveInputs.load() > 0) { done(true); return; }
    requestLiveInput(std::move(done));
}

// v1.8: the one tab strip above the canvas - each material is a tab and its own
// canvas layer on the same page + timeline (Osc / Sample / Live / PM, and the
// Bank since U9h), so the tabs double as the old Score / Live pitch layer switch.
void MainComponent::setMaterial(int m)
{
    // U9g: the tab holds any of the five materials, and the gap at 4 closes onto
    // PM here rather than per site, so the layer, the tab and the card agree.
    drawMatMode = upic::material_inspector::canvasModeFor (m);
    score.setLayer(drawMatMode);
    // WP9: the workspace's canvases show the same material layer.
    for (auto& c : workspaceScores)
        if (c != nullptr) c->setLayer (drawMatMode);
    syncMaterialTabs();
    // R5.6: the material inspector's edge says what each material explains
    // about itself (Source/MaterialInspector.h).
    matHintLab.setText (upic::material_inspector::describe (drawMatMode).hint,
                        juce::dontSendNotification);
    resized();
    updateSampleView();
    pushVoice();
    // The mic is opened lazily, when it is actually needed: Mon/Capture on
    // the Sample tab, or Play with live arcs on the page. Opening the device
    // here blocked the message thread for seconds on the first Live-tab
    // click (the input is a device restart), which read as "the UI lags
    // when I click Live".
}

void MainComponent::syncMaterialTabs()
{
    matOscTog.setToggleState(drawMatMode == 0, juce::dontSendNotification);
    matSampleTog.setToggleState(drawMatMode == 1, juce::dontSendNotification);
    matLiveTog.setToggleState(drawMatMode == 2, juce::dontSendNotification);
    matPmTog.setToggleState (drawMatMode == 3, juce::dontSendNotification);
    // U9h: the fifth tab lights with the fifth material. Without it a bank arc's
    // own selection left all four tabs dark, which read as no material at all.
    matBankTog.setToggleState (drawMatMode == 5, juce::dontSendNotification);
}

void MainComponent::requestLiveInput(std::function<void(bool)> done)
{
    juce::Component::SafePointer<MainComponent> sp(this);
    juce::RuntimePermissions::Callback cont = [sp, done](bool granted){
        if (sp == nullptr) return;
        if (! granted) { done(false); return; }
        done(sp->enableDeviceInputs());
    };
#if JUCE_ANDROID
    // RECORD_AUDIO is dangerous: the system dialog is async.
    juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio, cont);
#else
    cont(true);
#endif
}

bool MainComponent::enableDeviceInputs()
{
    if (pluginMode_)
    {
        // no device to open here: the host's input bus is the live input
        const int nIn = applicationAudio->numLiveInputs.load();
        inputEnabled = nIn > 0;
        if (! inputEnabled)
            flash("No host input: live arcs will be silent");
        return inputEnabled;
    }
    openStandaloneAudio (2, 2);
    int nIn = 0;
    if (auto* dev = currentAudioDevice())
        nIn = dev->getActiveInputChannels().countNumberOfSetBits();
    applicationAudio->numLiveInputs = nIn;
    if (nIn > 0) { inputEnabled = true; return true; }
    openStandaloneAudio (0, 2); // restore output-only
    inputEnabled = false;
    flash("No audio input channels on this device");
    return false;
}
