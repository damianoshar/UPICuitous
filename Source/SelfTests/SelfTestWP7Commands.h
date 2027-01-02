#pragma once

#include "HostTestAccess.h"
#include "SelfTestWP7Shared.h"
#include "SelfTestAccess.h"

//==============================================================================
// The WP7 commands checks (R8.4).
//
// Publish, import, the one undo transaction per import, the destination-bound frequency tables, the caps and the refusals.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7CommandsChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 5. The commands: publish changes nothing; import mints a NEW local
        //    id, is exactly one transaction and respects the caps.
        //======================================================================
        {

            useLibraryRoot ("commands");

            juce::String error;

            // --- wave publish / import ------------------------------------
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                const auto piece = testPiece (false, false);
                check (mc.loadFromVar (piece), "wp7 import: the wave piece loads");
                SelfTestAccess::selectWaveform (mc, 5);

                const auto before = juce::JSON::toString (mc.pieceToVar(), false);
                const int depth0 = mc.undoDepth();
                const int waves0 = (int) SelfTestAccess::waveforms (mc).size();

                check (SelfTestAccess::libraryPublishWave (mc),
                       "wp7 publish: the wavetable publishes");
                check (mc.undoDepth() == depth0
                       && juce::JSON::toString (mc.pieceToVar(), false) == before,
                       "wp7 publish: publishing changes neither the piece nor the undo stack");

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Wave, true);
                check (SelfTestAccess::libraryUserItemCount (mc, upic::UserAssetKind::Wave) == 1,
                       "wp7 import: the user list holds the published wavetable",
                       juce::String (SelfTestAccess::libraryUserItemCount (mc, upic::UserAssetKind::Wave)));
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Wave),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Wave, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Wave); },
                                   "Wave 5"),
                       "wp7 import: the published wavetable can be selected");

                check (SelfTestAccess::libraryImportWaveTransaction (mc),
                       "wp7 import: the wavetable imports");
                check ((int) SelfTestAccess::waveforms (mc).size() == waves0 + 1
                       && mc.undoDepth() == depth0 + 1,
                       "wp7 import: a wavetable import is one undo step",
                       juce::String ((int) SelfTestAccess::waveforms (mc).size()) + " waves, "
                       + juce::String (mc.undoDepth()) + " steps");

                bool id0 = false, id5Reused = false;
                for (int i = 0; i < (int) SelfTestAccess::waveforms (mc).size(); ++i)
                {
                    const int id = SelfTestAccess::waveforms (mc)[(size_t) (i)].id;
                    if (id == 0) id0 = true;
                    if (i == (int) SelfTestAccess::waveforms (mc).size() - 1 && id == 5) id5Reused = true;
                }
                check (id0 && ! id5Reused,
                       "wp7 import: the library id never becomes the local id");

                mc.undo();
                check ((int) SelfTestAccess::waveforms (mc).size() == waves0,
                       "wp7 import: undo restores the wavetable bank");

                // Importing the same asset twice gives two distinct names.
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Wave, true);
                selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Wave),
                            [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Wave, i); },
                            [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Wave); },
                            "Wave 5");
                check (SelfTestAccess::libraryImportWaveTransaction (mc),
                       "wp7 import: the same wavetable imports twice");
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Wave, true);
                selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Wave),
                            [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Wave, i); },
                            [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Wave); },
                            "Wave 5");
                check (SelfTestAccess::libraryImportWaveTransaction (mc),
                       "wp7 import: the second copy imports");
                int sameNameCount = 0;
                for (int i = 0; i < (int) SelfTestAccess::waveforms (mc).size(); ++i)
                    if (SelfTestAccess::waveforms (mc)[(size_t) (i)].name.startsWith ("Wave 5")) ++sameNameCount;
                check (sameNameCount >= 3,
                       "wp7 import: a duplicate name is made unique",
                       juce::String (sameNameCount) + " names");

                // A refusal is not an undo step.
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Wave, true);
                const int depth1 = mc.undoDepth();
                check (! SelfTestAccess::libraryImportWaveTransaction (mc)
                       && mc.undoDepth() == depth1,
                       "wp7 import: a refused import adds no undo step");
            }

            // --- envelope publish / import --------------------------------
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (false, false)),
                       "wp7 import: the envelope piece loads");
                SelfTestAccess::selectEnvelope (mc, 7);

                const int depth0 = mc.undoDepth();
                const int envs0 = (int) SelfTestAccess::envelopes (mc).size();
                check (SelfTestAccess::libraryPublishEnvelope (mc),
                       "wp7 publish: the envelope publishes");
                check (mc.undoDepth() == depth0,
                       "wp7 publish: publishing an envelope adds no undo step");

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Envelope, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Envelope),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Envelope, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Envelope); },
                                   "Env 7"),
                       "wp7 import: the published envelope can be selected");
                check (SelfTestAccess::libraryImportEnvelopeTransaction (mc),
                       "wp7 import: the envelope imports");
                check ((int) SelfTestAccess::envelopes (mc).size() == envs0 + 1
                       && mc.undoDepth() == depth0 + 1,
                       "wp7 import: an envelope import is one undo step");
                check (SelfTestAccess::document (mc).selection().envelope == 0,
                       "wp7 import: the envelope got the free id 0",
                       juce::String (SelfTestAccess::document (mc).selection().envelope));
                mc.undo();
                check ((int) SelfTestAccess::envelopes (mc).size() == envs0,
                       "wp7 import: undo restores the envelope bank");
            }

            // --- amplitude tables -----------------------------------------
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (true, false)),
                       "wp7 import: the amplitude-table piece loads");
                SelfTestAccess::openAmpTableEditor (mc);
                SelfTestAccess::ampTableSelect (mc, 0);

                const int depth0 = mc.undoDepth();
                const int count0 = (int) SelfTestAccess::ampTables (mc).size();
                check (SelfTestAccess::libraryPublishAmpTable (mc),
                       "wp7 publish: the amplitude table publishes");
                check (mc.undoDepth() == depth0,
                       "wp7 publish: publishing a table adds no undo step");

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::AmpTable, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::AmpTable),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::AmpTable, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::AmpTable); },
                                   "Amp 4"),
                       "wp7 import: the published table can be selected");
                check (SelfTestAccess::libraryImportAmpTableTransaction (mc),
                       "wp7 import: the amplitude table imports");
                check ((int) SelfTestAccess::ampTables (mc).size() == count0 + 1
                       && mc.undoDepth() == depth0 + 1,
                       "wp7 import: a table import is one undo step");
                check (SelfTestAccess::ampTables (mc)[(size_t) ((int) SelfTestAccess::ampTables (mc).size() - 1)].id == 1,
                       "wp7 import: the table got the first free id",
                       juce::String (SelfTestAccess::ampTables (mc)[(size_t) ((int) SelfTestAccess::ampTables (mc).size() - 1)].id));
                mc.undo();
                check ((int) SelfTestAccess::ampTables (mc).size() == count0,
                       "wp7 import: undo restores the table bank");
            }

            // --- frequency tables are destination-bound -------------------
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (false, false)),
                       "wp7 freq: the two-page piece loads");

                SelfTestAccess::setCurrentPage (mc, 0);
                SelfTestAccess::openFreqTable (mc, 1);
                check (SelfTestAccess::freqTablePage (mc) == 0
                       && SelfTestAccess::freqTableSpace (mc) == 1,
                       "wp7 freq: the destination is captured when the editor opens");

                SelfTestAccess::freqTableCommitCurve (mc, { { 0.0f, (float) std::log2 (220.0) },
                      { 0.5f, (float) std::log2 (440.0) },
                      { 1.0f, (float) std::log2 (880.0) } });
                check (HostTestAccess::page (mc).spaceDefs[(size_t) (1)].editable
                       && (int) HostTestAccess::page (mc).spaceDefs[(size_t) (1)].points.size() == 3,
                       "wp7 freq: the drawn curve reaches the model");

                const int depth0 = mc.undoDepth();
                check (SelfTestAccess::libraryPublishFreqTable (mc),
                       "wp7 publish: the frequency table publishes");
                check (mc.undoDepth() == depth0,
                       "wp7 publish: publishing a frequency table adds no undo step");

                // The file records its source destination.
                {
                    const auto file = upic::library_repository::folderFor (
                                          upic::UserAssetKind::FreqTable)
                                          .getChildFile (firstNameFile (
                                              upic::UserAssetKind::FreqTable,
                                              "Page 1 space 2"));
                    const auto parsed = juce::JSON::parse (file.loadFileAsString());
                    const auto& payload = parsed.getProperty ("payload", juce::var());
                    check ((int) payload.getProperty ("page", -1) == 0
                           && (int) payload.getProperty ("space", -1) == 1,
                           "wp7 freq: the library file records its source page/space");
                }

                // A frequency table has no bank in the piece, so the library
                // gives it a real id of its own: the first free one in the
                // library's frequency-table bank. The id never becomes a
                // model id (the import lands in the captured destination).
                {
                    const auto file = upic::library_repository::folderFor (
                                          upic::UserAssetKind::FreqTable)
                                          .getChildFile (firstNameFile (
                                              upic::UserAssetKind::FreqTable,
                                              "Page 1 space 2"));
                    const auto parsed = juce::JSON::parse (file.loadFileAsString());
                    check ((int) parsed.getProperty ("id", -1) == 0
                           && upic::library_repository::nextLibraryId (
                                  upic::UserAssetKind::FreqTable) == 1,
                           "wp7 freq: the published table takes the first free library id",
                           juce::String ((int) parsed.getProperty ("id", -1)));
                }

                // Move the current page after the editor captured its
                // destination: the import must still land on page 0, space 1.
                SelfTestAccess::setCurrentPage (mc, 1);
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::FreqTable, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::FreqTable),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::FreqTable, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::FreqTable); },
                                   "Page 1 space 2"),
                       "wp7 freq: the published table can be selected");
                // The file and the destination now say the same thing: an
                // import here would write the same values the model already
                // carries, and the close books no step for a command whose
                // undo would restore the piece to itself (SelfTestCommands
                // keeps that contract). The row's question - is an import
                // undoable - needs an import that changes something, so the
                // destination is redrawn with another curve first, through
                // the editor's own commit: the library table then has a
                // real state to take the destination back to.
                SelfTestAccess::freqTableCommitCurve (mc, { { 0.0f, (float) std::log2 (330.0) },
                      { 1.0f, (float) std::log2 (660.0) } });

                const int depth1 = mc.undoDepth();
                check (SelfTestAccess::libraryImportFreqTableTransaction (mc),
                       "wp7 freq: the table imports into the captured destination");
                check (mc.undoDepth() == depth1 + 1,
                       "wp7 freq: a frequency-table import is one undo step");
                check (HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].editable
                       && (int) HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].points.size() == 3,
                       "wp7 freq: the import landed on the captured page/space",
                       juce::String ((int) HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].points.size()));
                check (! HostTestAccess::page (mc, 1).spaceDefs[(size_t) (0)].editable,
                       "wp7 freq: the current page was not the destination");

                mc.undo();
                // the previous table is the redrawn curve the import replaced
                check (HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].editable
                       && (int) HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].points.size() == 2,
                       "wp7 freq: undo restores the destination's previous table",
                       juce::String ((int) HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].points.size()));

                // A second destination is filled from the same file, and the
                // first one is left alone.
                SelfTestAccess::setCurrentPage (mc, 1);
                SelfTestAccess::openFreqTable (mc, 2);
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::FreqTable, true);
                selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::FreqTable),
                            [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::FreqTable, i); },
                            [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::FreqTable); },
                            "Page 1 space 2");
                check (SelfTestAccess::libraryImportFreqTableTransaction (mc),
                       "wp7 freq: a second destination imports");
                check (HostTestAccess::page (mc, 1).spaceDefs[(size_t) (2)].editable
                       && (int) HostTestAccess::page (mc, 1).spaceDefs[(size_t) (2)].points.size() == 3,
                       "wp7 freq: the second destination holds the table");
                check (HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].editable
                       && (int) HostTestAccess::page (mc, 0).spaceDefs[(size_t) (1)].points.size() == 2,
                       "wp7 freq: the first destination is unchanged");

                // A refusal (no user row) is not a transaction.
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::FreqTable, true);
                const int depth2 = mc.undoDepth();
                check (! SelfTestAccess::libraryImportFreqTableTransaction (mc)
                       && mc.undoDepth() == depth2,
                       "wp7 freq: a refused import adds no undo step");
            }

            // A model replacement closes the captured frequency-table
            // destination. Undo and redo restore through the same loader, so
            // neither can revive an editor that belongs to another piece.
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
                auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (false, false)),
                       "wp7 freq stale: the source piece loads");
                SelfTestAccess::setCurrentPage (mc, 0);
                SelfTestAccess::openFreqTable (mc, 1);
                SelfTestAccess::freqTableCommitCurve (mc, { { 0.0f, (float) std::log2 (220.0) },
                      { 1.0f, (float) std::log2 (880.0) } });
                check (SelfTestAccess::libraryPublishFreqTable (mc),
                       "wp7 freq stale: the source table publishes");
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::FreqTable, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::FreqTable),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::FreqTable, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::FreqTable); },
                                   "Page 1 space 2"),
                       "wp7 freq stale: the source table can be selected");

                check (mc.loadFromVar (minimalPiece()),
                       "wp7 freq stale: the replacement piece loads");
                check (! SelfTestAccess::freqTableOpen (mc)
                       && SelfTestAccess::freqTablePage (mc) == -1
                       && SelfTestAccess::freqTableSpace (mc) == -1,
                       "wp7 freq stale: loading another piece closes the frequency editor");

                const int depth0 = mc.undoDepth();
                SelfTestAccess::freqTableCommitCurve (mc, { { 0.0f, (float) std::log2 (330.0) },
                      { 1.0f, (float) std::log2 (660.0) } });
                check (! SelfTestAccess::libraryImportFreqTableTransaction (mc)
                       && mc.undoDepth() == depth0,
                       "wp7 freq stale: a stale commit and import are both refused");

                mc.undo();
                check (! SelfTestAccess::freqTableOpen (mc)
                       && SelfTestAccess::freqTablePage (mc) == -1,
                       "wp7 freq stale: undo does not revive the old destination");
                SelfTestAccess::freqTableCommitCurve (mc, { { 0.0f, (float) std::log2 (440.0) },
                      { 1.0f, (float) std::log2 (880.0) } });
                check (mc.undoDepth() == depth0 - 1,
                       "wp7 freq stale: an undo-restored destination still refuses a commit");

                mc.redo();
                check (! SelfTestAccess::freqTableOpen (mc)
                       && SelfTestAccess::freqTablePage (mc) == -1,
                       "wp7 freq stale: redo does not revive the old destination");
                check (! SelfTestAccess::libraryImportFreqTableTransaction (mc)
                       && mc.undoDepth() == depth0,
                       "wp7 freq stale: a redo-restored destination still refuses an import");
            }

            // --- sequences -------------------------------------------------
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                check (mc.loadFromVar (testPiece (false, true)),
                       "wp7 import: the sequence piece loads");
                check ((int) SelfTestAccess::sequences (mc).size() == 1 && SelfTestAccess::document (mc).selection().sequence == 5,
                       "wp7 import: the loaded sequence is selected");

                const int depth0 = mc.undoDepth();
                const int count0 = (int) SelfTestAccess::sequences (mc).size();
                check (SelfTestAccess::libraryPublishSequence (mc),
                       "wp7 publish: the sequence publishes");
                check (mc.undoDepth() == depth0,
                       "wp7 publish: publishing a sequence adds no undo step");

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Sequence, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Sequence),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Sequence, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Sequence); },
                                   "Seq 5"),
                       "wp7 import: the published sequence can be selected");
                check (SelfTestAccess::libraryImportSequenceTransaction (mc),
                       "wp7 import: the sequence imports");
                check ((int) SelfTestAccess::sequences (mc).size() == count0 + 1
                       && mc.undoDepth() == depth0 + 1,
                       "wp7 import: a sequence import is one undo step");
                check (SelfTestAccess::sequences (mc)[(size_t) (1)].id == 1,
                       "wp7 import: the sequence got the first free id",
                       juce::String (SelfTestAccess::sequences (mc)[(size_t) (1)].id));
                mc.undo();
                check ((int) SelfTestAccess::sequences (mc).size() == count0,
                       "wp7 import: undo restores the sequence bank");

                // An empty sequence is a valid model state and must survive
                // the complete publish/import round trip.
                {
                    upic::PerformanceSequence empty;
                    empty.id = 9;
                    empty.name = "Empty Import";
                    empty.loop = false;
                    check (upic::library_repository::publish (
                               upic::UserAssetKind::Sequence, empty.id,
                               empty.name, juce::Colours::purple,
                               upic::performanceSequenceToVar (empty), error),
                           "wp7 import: the empty sequence publishes", error);
                    SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Sequence, true);
                    check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Sequence),
                                       [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Sequence, i); },
                                       [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Sequence); },
                                       "Empty Import"),
                           "wp7 import: the empty sequence can be selected");
                    const int emptyDepth = mc.undoDepth();
                    check (SelfTestAccess::libraryImportSequenceTransaction (mc),
                           "wp7 import: the empty sequence imports", error);
                    const int importedIndex = (int) SelfTestAccess::sequences (mc).size() - 1;
                    check ((int) SelfTestAccess::sequences (mc).size() == count0 + 1
                           && (int) SelfTestAccess::sequences (mc)[(size_t) (importedIndex)].points.size() == 0
                           && SelfTestAccess::sequences (mc)[(size_t) (importedIndex)].name == "Empty Import"
                           && mc.undoDepth() == emptyDepth + 1,
                           "wp7 import: the empty sequence round-trips without repair",
                           SelfTestAccess::sequences (mc)[(size_t) (importedIndex)].name);
                    mc.undo();
                }
            }

            // A sequence's page and position references belong to the
            // destination piece. A missing page or a position beyond that
            // page is refused instead of being silently clamped in playback.
            {
                upic::PerformanceSequence badPage;
                badPage.id = 20;
                badPage.name = "Bad Page";
                badPage.points = { { 0.0, 1, 0.0 } };
                check (upic::library_repository::publish (
                           upic::UserAssetKind::Sequence, badPage.id,
                           badPage.name, juce::Colours::purple,
                           upic::performanceSequenceToVar (badPage), error),
                       "wp7 import: the missing-page sequence publishes", error);

                upic::PerformanceSequence badPosition;
                badPosition.id = 21;
                badPosition.name = "Bad Position";
                badPosition.points = { { 0.0, 0, 99.0 } };
                check (upic::library_repository::publish (
                           upic::UserAssetKind::Sequence, badPosition.id,
                           badPosition.name, juce::Colours::purple,
                           upic::performanceSequenceToVar (badPosition), error),
                       "wp7 import: the invalid-position sequence publishes", error);

                auto mcHolder = std::make_unique<MainComponent> (true);
                auto& mc = *mcHolder;
                check (mc.loadFromVar (minimalPiece()),
                       "wp7 import: the one-page destination loads");
                const int count0 = (int) SelfTestAccess::sequences (mc).size();
                const int depth0 = mc.undoDepth();

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Sequence, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Sequence),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Sequence, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Sequence); },
                                   "Bad Page"),
                       "wp7 import: the missing-page sequence can be selected");
                check (! SelfTestAccess::libraryImportSequenceTransaction (mc)
                       && (int) SelfTestAccess::sequences (mc).size() == count0
                       && mc.undoDepth() == depth0,
                       "wp7 import: a sequence naming a missing page is refused");

                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Sequence, true);
                check (selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Sequence),
                                   [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Sequence, i); },
                                   [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Sequence); },
                                   "Bad Position"),
                       "wp7 import: the invalid-position sequence can be selected");
                check (! SelfTestAccess::libraryImportSequenceTransaction (mc)
                       && (int) SelfTestAccess::sequences (mc).size() == count0
                       && mc.undoDepth() == depth0,
                       "wp7 import: a sequence pointing past its destination page is refused");
            }

            // --- the caps refuse instead of truncating --------------------
            {
                // The sequence bank holds two; a third import is refused.
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                auto piece = testPiece (false, true);
                if (auto* pages = piece.getProperty ("pages", juce::var()).getArray())
                    (void) pages;
                {
                    upic::PieceModel m;
                    for (int i = 0; i < upic::limits::kMaxSequences; ++i)
                    {
                        upic::PerformanceSequence s;
                        s.id = i + 1;
                        s.name = "Seq " + juce::String (i + 1);
                        s.points = { { 0.0, 0, 0.0 } };
                        m.sequences.push_back (s);
                    }
                    upic::Page p;
                    m.pages.push_back (p);
                    piece = upic::pieceToVar (m);
                }
                check (mc.loadFromVar (piece),
                       "wp7 caps: the full sequence piece loads");
                check ((int) SelfTestAccess::sequences (mc).size() == upic::limits::kMaxSequences,
                       "wp7 caps: the sequence bank is full");
                SelfTestAccess::openSeqPanel (mc);
                const int depth0 = mc.undoDepth();
                SelfTestAccess::libraryPublishSequence (mc); // the first sequence
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::Sequence, true);
                selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::Sequence),
                            [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::Sequence, i); },
                            [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::Sequence); },
                            "Seq 1");
                check (! SelfTestAccess::libraryImportSequenceTransaction (mc)
                       && mc.undoDepth() == depth0,
                       "wp7 caps: a full sequence bank refuses the import");
            }

            {
                // The amplitude-table bank is capped at 16.
                upic::PieceModel m;
                for (int i = 0; i < upic::limits::kMaxAmplitudeTables; ++i)
                    m.amplitudeTables.push_back (upic::makeAmplitudeTable (
                        i + 1, "Amp " + juce::String (i + 1),
                        upic::paletteColour (i), upic::ampLinear));
                upic::Page p;
                m.pages.push_back (p);
                auto mcHolder = std::make_unique<MainComponent> (true);
            auto& mc = *mcHolder;
                check (mc.loadFromVar (upic::pieceToVar (m)),
                       "wp7 caps: the full table piece loads");
                SelfTestAccess::openAmpTableEditor (mc);
                SelfTestAccess::ampTableSelect (mc, 0);
                const int depth0 = mc.undoDepth();
                SelfTestAccess::libraryPublishAmpTable (mc);
                SelfTestAccess::librarySetSource (mc, upic::UserAssetKind::AmpTable, true);
                selectUser (SelfTestAccess::libraryItemCount (mc, upic::UserAssetKind::AmpTable),
                            [&mc] (int i) { SelfTestAccess::librarySelectIndex (mc, upic::UserAssetKind::AmpTable, i); },
                            [&mc] { return SelfTestAccess::librarySelectedFileName (mc, upic::UserAssetKind::AmpTable); },
                            "Amp 1");
                check (! SelfTestAccess::libraryImportAmpTableTransaction (mc)
                       && mc.undoDepth() == depth0,
                       "wp7 caps: a full table bank refuses the import");
            }
        }
}
}
