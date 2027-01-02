#pragma once

#include "HostTestAccess.h"
#include "SelfTestWP7Shared.h"
#include "SelfTestAccess.h"

//==============================================================================
// The WP7 panel checks (R8.4).
//
// The extraction panel: capture, the A/B preview, the saves and the invalidation of a captured source.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7PanelChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 4. The extraction panel: capture, A/B preview, the saves and the
        //    invalidation of a source that no longer matches the piece.
        //======================================================================
        {

            useLibraryRoot ("extract");

            constexpr double sr = 44100.0;
            const auto sine = sineBuffer (441.0, 88200, sr);

            auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;

            check (! SelfTestAccess::sampleExtractPanelOpen (mc),
                   "wp7 panel: the panel is not built before it is opened");
            check (! mc.saveSampleCycleToWave() && ! mc.saveSampleEnvelope(),
                   "wp7 panel: saving without material is refused");

            check (SelfTestAccess::setSampleSlot (mc, 0, sine, sr),
                   "wp7 panel: the synthetic material is installed");
            check (SelfTestAccess::sampleExtractSourceSlotId (mc) == -1,
                   "wp7 panel: the captured slot is empty before the panel opens");

            SelfTestAccess::openSampleExtract (mc);
            check (SelfTestAccess::sampleExtractPanelOpen (mc),
                   "wp7 panel: the panel opens");
            check (SelfTestAccess::sampleExtractSourceSlotId (mc) == 1,
                   "wp7 panel: the panel captures the selected slot",
                   juce::String (SelfTestAccess::sampleExtractSourceSlotId (mc)));

            const uint64_t openGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (openGeneration > 0,
                   "wp7 panel: opening publishes a preview generation",
                   juce::String (openGeneration));

            SelfTestAccess::sampleExtractDetect (mc);
            const uint64_t detectGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (detectGeneration > openGeneration,
                   "wp7 panel: a new analysis advances the preview generation",
                   juce::String (detectGeneration));
            const int cycleLength = SelfTestAccess::sampleExtractCycleLength (mc);
            const double cycleHz = cycleLength > 0 ? sr / (double) cycleLength : 0.0;
            check (cycleLength > 0 && std::abs (cycleHz - 441.0) <= 441.0 * 0.01,
                   "wp7 panel: the detected cycle is within 1%",
                   juce::String (cycleHz, 2) + " Hz, " + juce::String (cycleLength)
                   + " frames");
            check ((int) SelfTestAccess::sampleExtractEnvelopePoints (mc).size() == 256,
                   "wp7 panel: the panel extracts a 256-point contour",
                   juce::String ((int) SelfTestAccess::sampleExtractEnvelopePoints (mc).size()));

            SelfTestAccess::sampleExtractSetEnvelopeMode (mc, upic::EnvelopeMode::Peak);
            check ((int) SelfTestAccess::sampleExtractEnvelopePoints (mc).size() == 256,
                   "wp7 panel: the Peak mode also produces a contour");
            SelfTestAccess::sampleExtractAlign (mc);
            const uint64_t alignGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (alignGeneration > detectGeneration,
                   "wp7 panel: a new alignment advances the preview generation",
                   juce::String (alignGeneration));
            check (SelfTestAccess::sampleExtractCycleStart (mc) >= 0
                   && SelfTestAccess::sampleExtractCycleStart (mc) + SelfTestAccess::sampleExtractCycleLength (mc)
                      <= sine.getNumSamples(),
                   "wp7 panel: Align keeps the cycle inside the material");

            // The A/B preview: opening arms the original side; the A/B
            // button toggles to the cycle and back.
            check (SelfTestAccess::sampleExtractPreviewActive (mc),
                   "wp7 panel: opening arms the A/B preview");
            check (! SelfTestAccess::sampleExtractPreviewUsesCycle (mc),
                   "wp7 panel: the preview starts on the original side");
            SelfTestAccess::sampleExtractPreview (mc);
            const uint64_t extractedGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (SelfTestAccess::sampleExtractPreviewActive (mc)
                   && SelfTestAccess::sampleExtractPreviewUsesCycle (mc),
                   "wp7 panel: the A/B button switches to the cycle");
            check (extractedGeneration > alignGeneration,
                   "wp7 panel: switching sides advances the preview generation",
                   juce::String (extractedGeneration));
            SelfTestAccess::sampleExtractPreview (mc);
            const uint64_t originalGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (SelfTestAccess::sampleExtractPreviewActive (mc)
                   && ! SelfTestAccess::sampleExtractPreviewUsesCycle (mc),
                   "wp7 panel: the A/B button switches back to the original");
            check (originalGeneration > extractedGeneration,
                   "wp7 panel: every A/B switch advances the preview generation",
                   juce::String (originalGeneration));

            SelfTestAccess::closeSampleExtract (mc);
            const uint64_t closedGeneration = SelfTestAccess::sampleExtractPreviewGeneration (mc);
            check (! SelfTestAccess::sampleExtractPanelOpen (mc)
                   && ! SelfTestAccess::sampleExtractPreviewActive (mc),
                   "wp7 panel: closing stops the preview and releases the material");
            check (closedGeneration > originalGeneration,
                   "wp7 panel: closing advances the cancelled generation",
                   juce::String (closedGeneration));
            check (SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
                   "wp7 panel: closing publishes no extraction route or payload");

            // A source replacement closes the panel: an old analysis can
            // never be saved against new audio.
            SelfTestAccess::openSampleExtract (mc);
            check (SelfTestAccess::sampleExtractPanelOpen (mc), "wp7 panel: the panel reopens");
            const auto other = sineBuffer (220.0, 44100, sr);
            check (SelfTestAccess::setSampleSlot (mc, 0, other, sr),
                   "wp7 panel: the material can be replaced");
            check (! SelfTestAccess::sampleExtractPanelOpen (mc)
                   && ! SelfTestAccess::sampleExtractPreviewActive (mc)
                   && SelfTestAccess::sampleExtractPublishedRouteIsNone (mc),
                   "wp7 panel: replacing the material invalidates the captured source");
            check (! mc.saveSampleCycleToWave(),
                   "wp7 panel: a save after invalidation is refused");

            // Saving the cycle and the contour: each is one undo transaction.
            SelfTestAccess::openSampleExtract (mc);
            const int waves0 = (int) SelfTestAccess::waveforms (mc).size();
            const int depth0 = mc.undoDepth();
            check (mc.saveSampleCycleToWave(),
                   "wp7 panel: the cycle saves as a wavetable");
            check (SelfTestAccess::sampleExtractPreviewMatchesWave (mc, SelfTestAccess::document (mc).selection().wave),
                   "wp7 panel: the saved wavetable is bit-identical to the A/B preview");
            check ((int) SelfTestAccess::waveforms (mc).size() == waves0 + 1
                   && mc.undoDepth() == depth0 + 1,
                   "wp7 panel: saving the cycle is one undo step",
                   juce::String ((int) SelfTestAccess::waveforms (mc).size()) + " waves, "
                   + juce::String (mc.undoDepth()) + " steps");
            mc.undo();
            check ((int) SelfTestAccess::waveforms (mc).size() == waves0,
                   "wp7 panel: undo removes the extracted wavetable");

            SelfTestAccess::openSampleExtract (mc);
            const int envs0 = (int) SelfTestAccess::envelopes (mc).size();
            const int depth1 = mc.undoDepth();
            check (mc.saveSampleEnvelope(),
                   "wp7 panel: the contour saves as an envelope");
            check ((int) SelfTestAccess::envelopes (mc).size() == envs0 + 1
                   && mc.undoDepth() == depth1 + 1,
                   "wp7 panel: saving the contour is one undo step");
            mc.undo();
            check ((int) SelfTestAccess::envelopes (mc).size() == envs0,
                   "wp7 panel: undo removes the extracted envelope");

            // The panel analyses each channel independently: a signal that
            // lives only in the right channel is found. The score is empty
            // here, so every measured sample belongs to the A/B route.
            {
                juce::AudioBuffer<float> stereo (2, 44100);
                stereo.clear();
                for (int i = 0; i < stereo.getNumSamples(); ++i)
                    stereo.setSample (1, i, 0.6f * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 441.0 * (double) i / sr));

                auto parityHolder = std::make_unique<MainComponent> (true);
                auto& parity = *parityHolder;
                check (parity.loadFromVar (pieceWithDistinctWaveZero()),
                       "wp7 panel: the empty score with a distinct piece wave loads");
                check (SelfTestAccess::setSampleSlot (parity, 0, stereo, sr),
                       "wp7 panel: the stereo fixture is installed");
                parity.prepareToPlay (512, sr);
                SelfTestAccess::openSampleExtract (parity);

                const int len = SelfTestAccess::sampleExtractCycleLength (parity);
                check (len > 0 && std::abs (sr / (double) len - 441.0) <= 441.0 * 0.01,
                       "wp7 panel: a right-channel-only signal is analysed",
                       juce::String (len) + " frames");
                check (SelfTestAccess::sampleExtractAnalysisChannel (parity) == 1,
                       "wp7 panel: the detector selects the channel that carries the signal",
                       juce::String (SelfTestAccess::sampleExtractAnalysisChannel (parity)));

                juce::AudioBuffer<float> out (2, 512);
                juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
                const auto rmsOf = [] (const juce::AudioBuffer<float>& b, int channel)
                {
                    double sum = 0.0;
                    for (int i = 0; i < b.getNumSamples(); ++i)
                    {
                        const double v = b.getSample (channel, i);
                        sum += v * v;
                    }
                    return std::sqrt (sum / (double) juce::jmax (1, b.getNumSamples()));
                };

                out.clear();
                parity.getNextAudioBlock (info);
                const double originalLeft = rmsOf (out, 0);
                const double originalRight = rmsOf (out, 1);
                check (originalLeft > 0.001 && originalRight > 0.001
                       && std::abs (originalLeft - originalRight)
                              <= juce::jmax (1.0e-5, 0.01 * juce::jmax (originalLeft, originalRight)),
                       "wp7 panel: the original side renders the selected mono channel on both outputs",
                       juce::String (originalLeft, 4) + " / "
                       + juce::String (originalRight, 4));
                check (SelfTestAccess::sampleExtractSnapshotUsesSourceChannel (parity, 1, 123),
                       "wp7 panel: the original snapshot is the selected source channel, not an average");

                SelfTestAccess::sampleExtractPreview (parity);
                out.clear();
                parity.getNextAudioBlock (info);
                const double extractedLeft = rmsOf (out, 0);
                const double extractedRight = rmsOf (out, 1);
                check (extractedLeft > 0.001 && extractedRight > 0.001
                       && std::abs (extractedLeft - extractedRight)
                              <= juce::jmax (1.0e-5, 0.01 * juce::jmax (extractedLeft, extractedRight)),
                       "wp7 panel: the extracted side renders the same mono comparison on both outputs",
                       juce::String (extractedLeft, 4) + " / "
                       + juce::String (extractedRight, 4));
                check (SelfTestAccess::sampleExtractSnapshotMatchesPreview (parity),
                       "wp7 panel: the extracted route snapshots the exact preview wavetable");
                check (SelfTestAccess::sampleExtractRenderedMatchesIsolatedWave (parity, out, 512),
                       "wp7 panel: the rendered extracted side uses the isolated preview wavetable");
                SelfTestAccess::closeSampleExtract (parity);
            }

            // The user can select the source channel. That choice is
            // authoritative even when another channel carries a stronger
            // cycle, and it governs detection, the A/B original side and the
            // saved wavetable together.
            {
                juce::AudioBuffer<float> stereo (2, 88200);
                for (int i = 0; i < stereo.getNumSamples(); ++i)
                {
                    stereo.setSample (0, i, 0.7f * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 330.0 * (double) i / sr));
                    stereo.setSample (1, i, 0.5f * (float) std::sin (
                        2.0 * juce::MathConstants<double>::pi * 441.0 * (double) i / sr));
                }

                auto selectedHolder = std::make_unique<MainComponent> (true);
                auto& selected = *selectedHolder;
                check (selected.loadFromVar (pieceWithDistinctWaveZero()),
                       "wp7 channels: the channel-selection piece loads");
                check (SelfTestAccess::setSampleSlot (selected, 0, stereo, sr),
                       "wp7 channels: the two-channel fixture is installed");
                SelfTestAccess::openSampleExtract (selected);
                check (SelfTestAccess::sampleExtractSourceChannelCount (selected) == 2,
                       "wp7 channels: both source channels are offered");

                SelfTestAccess::sampleExtractSelectChannel (selected, 0);
                const int leftLength = SelfTestAccess::sampleExtractCycleLength (selected);
                check (SelfTestAccess::sampleExtractAnalysisChannel (selected) == 0
                       && leftLength > 0
                       && std::abs (sr / (double) leftLength - 330.0) <= 330.0 * 0.01,
                       "wp7 channels: the selected left channel is analysed",
                       juce::String (leftLength) + " frames");
                check (SelfTestAccess::sampleExtractSnapshotUsesSourceChannel (selected, 0, 123),
                       "wp7 channels: the original preview uses the selected left channel");

                SelfTestAccess::sampleExtractPreview (selected);
                const int selectedWaveCount = (int) SelfTestAccess::waveforms (selected).size();
                check (selected.saveSampleCycleToWave()
                       && (int) SelfTestAccess::waveforms (selected).size() == selectedWaveCount + 1
                       && SelfTestAccess::sampleExtractPreviewMatchesWave (selected, SelfTestAccess::document (selected).selection().wave),
                       "wp7 channels: the saved wave uses the selected channel's cycle");

                SelfTestAccess::sampleExtractSelectChannel (selected, 1);
                const int rightLength = SelfTestAccess::sampleExtractCycleLength (selected);
                check (SelfTestAccess::sampleExtractAnalysisChannel (selected) == 1
                       && rightLength > 0
                       && std::abs (sr / (double) rightLength - 441.0) <= 441.0 * 0.01,
                       "wp7 channels: selecting the right channel replaces the analysis",
                       juce::String (rightLength) + " frames");
            }

            // A bank whose first free id is 0 must accept the extracted
            // assets: the built-in banks start at 0, so `nextBankId()`
            // legitimately returns it.
            {
                auto zeroHolder = std::make_unique<MainComponent> (true);
                auto& zero = *zeroHolder;
                check (zero.loadFromVar (testPiece (false, false)),
                       "wp7 ids: the bank-without-zero piece loads");
                check (! SelfTestAccess::waveforms (zero)[(size_t) (0)].id == false
                       || (int) SelfTestAccess::waveforms (zero).size() == 2,
                       "wp7 ids: the wave bank has the two loaded waves");
                check (SelfTestAccess::setSampleSlot (zero, 0, sine, sr),
                       "wp7 ids: the material is installed");

                SelfTestAccess::openSampleExtract (zero);
                const int waveCount = (int) SelfTestAccess::waveforms (zero).size();
                check (zero.saveSampleCycleToWave(),
                       "wp7 ids: a cycle can mint id 0 in a wave bank");
                check ((int) SelfTestAccess::waveforms (zero).size() == waveCount + 1
                       && SelfTestAccess::document (zero).selection().wave == 0,
                       "wp7 ids: the extracted wavetable got the free id 0",
                       juce::String (SelfTestAccess::document (zero).selection().wave));
                zero.undo();

                SelfTestAccess::openSampleExtract (zero);
                const int envCount = (int) SelfTestAccess::envelopes (zero).size();
                check (zero.saveSampleEnvelope(),
                       "wp7 ids: a contour can mint id 0 in an envelope bank");
                check ((int) SelfTestAccess::envelopes (zero).size() == envCount + 1
                       && SelfTestAccess::document (zero).selection().envelope == 0,
                       "wp7 ids: the extracted envelope got the free id 0",
                       juce::String (SelfTestAccess::document (zero).selection().envelope));
            }

            // A failed detection must not invent a cycle or an extracted
            // preview. Aligning that failed result is equally a no-op.
            {
                auto failedHolder = std::make_unique<MainComponent> (true);
                auto& failed = *failedHolder;
                juce::AudioBuffer<float> silence (1, 44100);
                silence.clear();
                check (SelfTestAccess::setSampleSlot (failed, 0, silence, sr),
                       "wp7 panel: the silent fixture is installed");
                SelfTestAccess::openSampleExtract (failed);
                SelfTestAccess::sampleExtractDetect (failed);
                check (SelfTestAccess::sampleExtractCycleLength (failed) == 0
                       && SelfTestAccess::sampleExtractPreviewRoute (failed)
                            == SampleExtractRoute::original,
                       "wp7 panel: a failed detection refuses to claim an extracted cycle");
                SelfTestAccess::sampleExtractAlign (failed);
                check (SelfTestAccess::sampleExtractCycleLength (failed) == 0
                       && SelfTestAccess::sampleExtractPreviewRoute (failed)
                            == SampleExtractRoute::original,
                       "wp7 panel: alignment after a failed detection does not invent a cycle");
                SelfTestAccess::sampleExtractPreview (failed);
                check (SelfTestAccess::sampleExtractPreviewRoute (failed)
                           == SampleExtractRoute::original
                       && ! failed.saveSampleCycleToWave(),
                       "wp7 panel: a failed analysis cannot be previewed or saved as a cycle");
            }

            // Every edit that changes the captured material invalidates the
            // source. A stale cycle must never survive a trim, direction,
            // reference or level change.
            {
                auto invalidHolder = std::make_unique<MainComponent> (true);
                auto& invalid = *invalidHolder;
                check (SelfTestAccess::setSampleSlot (invalid, 0, sine, sr),
                       "wp7 panel: the invalidation fixture is installed");
                SelfTestAccess::sampleMaterialMode (invalid);

                SelfTestAccess::openSampleExtract (invalid);
                const uint64_t trimGeneration = SelfTestAccess::sampleExtractPreviewGeneration (invalid);
                check (SelfTestAccess::trimSample (invalid, 100, 80000),
                       "wp7 panel: the material can be trimmed");
                check (! SelfTestAccess::sampleExtractPanelOpen (invalid)
                       && ! SelfTestAccess::sampleExtractPreviewActive (invalid)
                       && SelfTestAccess::sampleExtractPreviewGeneration (invalid) > trimGeneration
                       && SelfTestAccess::sampleExtractPublishedRouteIsNone (invalid)
                       && ! invalid.saveSampleCycleToWave()
                       && ! invalid.saveSampleEnvelope(),
                       "wp7 panel: a trim invalidates the captured extraction source and refuses its saves");

                SelfTestAccess::openSampleExtract (invalid);
                const uint64_t reverseGeneration = SelfTestAccess::sampleExtractPreviewGeneration (invalid);
                SelfTestAccess::sampleReverse (invalid);
                check (! SelfTestAccess::sampleExtractPanelOpen (invalid)
                       && ! SelfTestAccess::sampleExtractPreviewActive (invalid)
                       && SelfTestAccess::sampleExtractPreviewGeneration (invalid) > reverseGeneration
                       && SelfTestAccess::sampleExtractPublishedRouteIsNone (invalid)
                       && ! invalid.saveSampleCycleToWave()
                       && ! invalid.saveSampleEnvelope(),
                       "wp7 panel: reversing the material invalidates the captured source and refuses its saves");

                SelfTestAccess::openSampleExtract (invalid);
                const uint64_t refGeneration = SelfTestAccess::sampleExtractPreviewGeneration (invalid);
                SelfTestAccess::sampleRef (invalid, 330.0);
                check (! SelfTestAccess::sampleExtractPanelOpen (invalid)
                       && ! SelfTestAccess::sampleExtractPreviewActive (invalid)
                       && SelfTestAccess::sampleExtractPreviewGeneration (invalid) > refGeneration
                       && SelfTestAccess::sampleExtractPublishedRouteIsNone (invalid)
                       && ! invalid.saveSampleCycleToWave()
                       && ! invalid.saveSampleEnvelope(),
                       "wp7 panel: changing the sample Ref invalidates the captured source and refuses its saves");

                SelfTestAccess::openSampleExtract (invalid);
                const uint64_t levelGeneration = SelfTestAccess::sampleExtractPreviewGeneration (invalid);
                SelfTestAccess::sampleLevel (invalid, 0.5);
                check (! SelfTestAccess::sampleExtractPanelOpen (invalid)
                       && ! SelfTestAccess::sampleExtractPreviewActive (invalid)
                       && SelfTestAccess::sampleExtractPreviewGeneration (invalid) > levelGeneration
                       && SelfTestAccess::sampleExtractPublishedRouteIsNone (invalid)
                       && ! invalid.saveSampleCycleToWave()
                       && ! invalid.saveSampleEnvelope(),
                       "wp7 panel: changing the sample level invalidates the captured source and refuses its saves");
            }

            // --- audit M5: the overlay's own conventions --------------------
            // The panel was built visible and had no close of its own: it
            // appeared on the screen while the (message-thread) analysis ran,
            // and Escape did nothing. It is now hidden at construction, and
            // it closes with Escape like the other editors.
            {
                SampleExtractPanel bare;
                check (! bare.isOpen(),
                       "M5 the extraction panel is hidden when it is built");

                auto escHolder = std::make_unique<MainComponent> (true);
                auto& esc = *escHolder;
                check (SelfTestAccess::setSampleSlot (esc, 0, sine, sr),
                       "M5 the material is installed");
                SelfTestAccess::openSampleExtract (esc);
                check (SelfTestAccess::sampleExtractPanelOpen (esc),
                       "M5 the panel opens");
                check (SelfTestAccess::sampleExtractEscape (esc),
                       "M5 the panel takes the Escape key");
                check (! SelfTestAccess::sampleExtractPanelOpen (esc),
                       "M5 Escape closes the panel");
                check (! SelfTestAccess::sampleExtractPreviewActive (esc),
                       "M5 Escape also stops the preview");
            }
        }

        //======================================================================
        // 4b. Stable ids, the Slot -> Wave transaction, and refused gestures.
        //======================================================================
        {
            // The allocator always chooses the first free id. A high valid id
            // does not make the allocator jump past the hole, and an invalid
            // id is repaired into the first free slot.
            {
                std::vector<upic::Waveform> bank;
                auto add = [&bank] (int id)
                {
                    bank.emplace_back (id, "Wave " + juce::String (id),
                                       juce::Colours::white);
                };
                add (0);
                add (5);
                add (upic::limits::kMaxItemId);
                check (upic::nextBankId (bank, 0) == 1,
                       "wp7 ids: the allocator reuses the first free id below the maximum",
                       juce::String (upic::nextBankId (bank, 0)));
                check (upic::nextBankId (bank, 1) == 1,
                       "wp7 ids: the allocator respects a bank's minimum id");

                std::vector<upic::Waveform> repair;
                repair.emplace_back (7, "First", juce::Colours::white);
                repair.emplace_back (7, "Duplicate", juce::Colours::white);
                repair.emplace_back (upic::limits::kMaxItemId + 1,
                                     "Too high", juce::Colours::white);
                repair.emplace_back (-1, "Negative", juce::Colours::white);
                const int changed = upic::uniquifyIds (repair, 0);
                check (changed == 3 && repair[0].id == 7
                       && repair[1].id == 0 && repair[2].id == 1
                       && repair[3].id == 2,
                       "wp7 ids: duplicate and out-of-range ids are repaired first-free",
                       juce::String (changed) + " repaired");
            }

            // The manager borrows its selector. Some owners declare the
            // selector after the manager, so the selector is destroyed first.
            // The manager must survive that order without touching the freed
            // combo box's listener list.
            {
                struct SelectorOwner
                {
                    LibraryManager manager { "lifetime" };
                    juce::ComboBox selector;

                    SelectorOwner() { manager.setSelector (selector); }
                };

                {
                    SelectorOwner owner;
                    check (SelfTestAccess::libraryItemCount (owner.manager) == 0,
                           "wp7 lifetime: a manager can outlive its borrowed selector");
                }
            }

            // Slot -> Wave is one labelled transaction. Its refusals (no
            // material, a full bank) add neither an asset nor an undo step.
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
                auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (false, false)),
                       "wp7 slot-to-wave: the fixture piece loads");
                check (SelfTestAccess::setSampleSlot (mc, 0, sineBuffer (220.0, 8192, 44100.0), 44100.0),
                       "wp7 slot-to-wave: the source material is installed");

                const int waves0 = (int) SelfTestAccess::waveforms (mc).size();
                const int depth0 = mc.undoDepth();
                check (SelfTestAccess::waveFromSelectedSlot (mc),
                       "wp7 slot-to-wave: the material digitises into a wavetable");
                check ((int) SelfTestAccess::waveforms (mc).size() == waves0 + 1
                       && SelfTestAccess::document (mc).selection().wave == 0,
                       "wp7 slot-to-wave: the new wavetable gets the first free id",
                       juce::String (SelfTestAccess::document (mc).selection().wave));
                check (mc.undoDepth() == depth0 + 1
                       && mc.undoLabel() == "Digitise the wavetable",
                       "wp7 slot-to-wave: success is one labelled undo step",
                       mc.undoLabel());
                mc.undo();
                check ((int) SelfTestAccess::waveforms (mc).size() == waves0,
                       "wp7 slot-to-wave: undo removes the digitised wavetable");

                auto emptyHolder = std::make_unique<MainComponent> (true);
                auto& empty = *emptyHolder;
                const int emptyDepth = empty.undoDepth();
                check (! SelfTestAccess::waveFromSelectedSlot (empty)
                       && empty.undoDepth() == emptyDepth,
                       "wp7 slot-to-wave: an empty slot is refused without an undo step");

                auto fullHolder = std::make_unique<MainComponent> (true);
                auto& full = *fullHolder;
                check (full.loadFromVar (pieceWithFullWaveBank()),
                       "wp7 slot-to-wave: the full-bank fixture loads");
                check (SelfTestAccess::setSampleSlot (full, 0, sineBuffer (220.0, 8192, 44100.0), 44100.0),
                       "wp7 slot-to-wave: the full-bank material is installed");
                const int fullWaves = (int) SelfTestAccess::waveforms (full).size();
                const int fullDepth = full.undoDepth();
                check (! SelfTestAccess::waveFromSelectedSlot (full)
                       && (int) SelfTestAccess::waveforms (full).size() == fullWaves
                       && full.undoDepth() == fullDepth,
                       "wp7 slot-to-wave: a full bank is refused without an undo step");
            }

            // A refused stroke or line changes neither the next arc id nor
            // the undo stack. A successful stroke advances both exactly once.
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
                auto& mc = *mcHolder;
                mc.setSize (1600, 1000);
                check (mc.loadFromVar (minimalPiece()),
                       "wp7 gestures: the empty-score fixture loads");
                auto& editor = SelfTestAccess::scoreEditor (mc);

                const int next0 = HostTestAccess::page (mc).nextArcId;
                const int depth0 = mc.undoDepth();
                editor.onEditStart ("Draw");
                const bool shortStroke = SelfTestAccess::commitStroke (editor, { { 100.0f, 200.0f } });
                editor.onEditEnd();
                check (! shortStroke && HostTestAccess::page (mc).nextArcId == next0
                       && (int) HostTestAccess::page (mc).arcs.size() == 0 && mc.undoDepth() == depth0,
                       "wp7 gestures: a refused stroke advances neither the id nor undo");

                editor.onEditStart ("Draw a line");
                const bool shortLine = SelfTestAccess::commitLine (editor, { 100.0f, 200.0f }, { 100.0f, 200.0f });
                editor.onEditEnd();
                check (! shortLine && HostTestAccess::page (mc).nextArcId == next0
                       && (int) HostTestAccess::page (mc).arcs.size() == 0 && mc.undoDepth() == depth0,
                       "wp7 gestures: a refused line advances neither the id nor undo");

                editor.onEditStart ("Draw");
                const bool added = SelfTestAccess::commitStroke (editor, {
                    { 100.0f, 200.0f }, { 500.0f, 300.0f } });
                editor.onEditEnd();
                check (added && HostTestAccess::page (mc).nextArcId == next0 + 1
                       && (int) HostTestAccess::page (mc).arcs.size() == 1 && mc.undoDepth() == depth0 + 1,
                       "wp7 gestures: a successful stroke advances the id and undo once",
                       juce::String (HostTestAccess::page (mc).nextArcId) + " / "
                       + juce::String (mc.undoDepth()));
            }
        }
}
}
