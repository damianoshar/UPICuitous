#pragma once
#include "../ExactValue.h"
#include "SelfTestAccess.h"

#include "SelfTestWP7Shared.h"

//==============================================================================
// The WP7 library checks (R8.4).
//
// The five formats' round trip, the exact file schema and the refusals.
//
// The checks are the committed ones; the split only groups them by behaviour.
namespace upic
{
inline void runWP7LibraryChecks (SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name,
                       const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };


        //======================================================================
        // 1. The five formats round-trip, and the file schema is exact.
        //======================================================================
        {

            useLibraryRoot ("format");

            juce::String error;
            check (upic::library_repository::publish (upic::UserAssetKind::Wave, 5,
                                               "Round Wave", juce::Colours::orange,
                                               wavePayload (5, "Round Wave"), error),
                   "wp7 library: a wavetable publishes", error);

            check (upic::library_repository::publish (upic::UserAssetKind::Envelope, 7,
                                               "Round Env", juce::Colours::cyan,
                                               envelopePayload (7, "Round Env"), error),
                   "wp7 library: an envelope publishes", error);

            check (upic::library_repository::publish (upic::UserAssetKind::AmpTable, 4,
                                               "Round Amp", juce::Colours::green,
                                               amplitudePayload (4, "Round Amp"), error),
                   "wp7 library: an amplitude table publishes", error);

            check (upic::library_repository::publish (upic::UserAssetKind::FreqTable, 0,
                                               "Round Freq", juce::Colours::blue,
                                               frequencyPayload (1, 0), error),
                   "wp7 library: a frequency table publishes", error);

            check (upic::library_repository::publish (upic::UserAssetKind::Sequence, 5,
                                               "Round Seq", juce::Colours::purple,
                                               sequencePayload (5, "Round Seq"), error),
                   "wp7 library: a sequence publishes", error);

            // Every kind reads back with its payload intact.
            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::Wave)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::Wave,
                                                                    "Round Wave"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::Wave, file,
                                                         asset, error);
                const auto w = upic::waveformFromVar (asset.payload, 0);
                bool sameSamples = ok && w.samples.size() == (size_t) upic::kWaveSize;
                if (sameSamples)
                {
                    const auto expected = upic::waveformFromVar (
                        wavePayload (5, "Round Wave"), 0);
                    for (size_t i = 0; i < w.samples.size(); ++i)
                        if (! upic::exactlyEqual (w.samples[i], expected.samples[i])) { sameSamples = false; break; }
                }
                check (ok && asset.id == 5 && asset.name == "Round Wave"
                       && asset.colour == juce::Colours::orange && sameSamples,
                       "wp7 library: the wavetable reads back exactly", error);
            }

            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::Envelope)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::Envelope,
                                                                    "Round Env"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::Envelope,
                                                         file, asset, error);
                const auto e = upic::envelopeFromVar (asset.payload, 0);
                check (ok && asset.id == 7 && e.points.size() == 3
                       && std::abs (e.points[1].y - 1.0f) < 1.0e-6f,
                       "wp7 library: the envelope reads back exactly", error);
            }

            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::AmpTable)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::AmpTable,
                                                                    "Round Amp"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::AmpTable,
                                                         file, asset, error);
                const auto a = upic::envelopeFromVar (asset.payload, 0);
                check (ok && asset.id == 4 && a.points.size() >= 3,
                       "wp7 library: the amplitude table reads back", error);
            }

            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::FreqTable)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::FreqTable,
                                                                    "Round Freq"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::FreqTable,
                                                         file, asset, error);
                const auto d = upic::freqSpaceDefFromVar (asset.payload);
                check (ok && d.editable && d.points.size() == 3
                       && std::abs (std::exp2 ((double) d.points[1].log2Hz) - 440.0) < 0.5
                       && (int) asset.payload.getProperty ("space", -1) == 1
                       && (int) asset.payload.getProperty ("page", -1) == 0,
                       "wp7 library: the frequency table keeps its destination", error);
            }

            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::Sequence)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::Sequence,
                                                                    "Round Seq"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::Sequence,
                                                         file, asset, error);
                const auto s = upic::performanceSequenceFromVar (asset.payload, 0);
                check (ok && s.points.size() == 3 && s.points[2].page == 1,
                       "wp7 library: the sequence reads back", error);
            }

            // Clearing a sequence is a valid model state, so the library
            // accepts an empty point list and preserves the other metadata.
            {
                upic::PerformanceSequence empty;
                empty.id = 6;
                empty.name = "Empty Seq";
                empty.loop = false;
                check (upic::library_repository::publish (upic::UserAssetKind::Sequence, 6,
                                                   empty.name, juce::Colours::purple,
                                                   upic::performanceSequenceToVar (empty), error),
                       "wp7 library: an empty sequence publishes", error);
                const auto file = upic::library_repository::folderFor (
                                      upic::UserAssetKind::Sequence)
                                      .getChildFile (firstNameFile (
                                          upic::UserAssetKind::Sequence, "Empty Seq"));
                upic::UserAsset asset;
                const bool ok = upic::library_repository::read (upic::UserAssetKind::Sequence,
                                                         file, asset, error);
                const auto s = upic::performanceSequenceFromVar (asset.payload, 0);
                check (ok && s.points.empty() && s.name == "Empty Seq" && ! s.loop,
                       "wp7 library: an empty sequence reads back without repair", error);
            }

            // The exact six-property schema (kind, id, version, name, colour,
            // payload). A future property is refused instead of being copied.
            {
                const auto file = upic::library_repository::folderFor (upic::UserAssetKind::Wave)
                                      .getChildFile (firstNameFile (upic::UserAssetKind::Wave,
                                                                    "Round Wave"));
                const auto parsed = juce::JSON::parse (file.loadFileAsString());
                const auto* obj = parsed.getDynamicObject();
                check (obj != nullptr && obj->getProperties().size() == 6,
                       "wp7 library: an asset file has exactly the six schema fields",
                       juce::String (obj != nullptr ? obj->getProperties().size() : -1));
            }

            // The two table kinds share the folder, so listing one kind sees
            // the other as a valid asset rather than as a broken file.
            {
                int skipped = 0;
                const auto amps = upic::library_repository::list (upic::UserAssetKind::AmpTable,
                                                           &skipped);
                check (amps.size() == 1 && skipped == 0,
                       "wp7 library: a table listing accepts the other table kind",
                       juce::String ((int) amps.size()) + "/" + juce::String (skipped));
            }
        }

        //======================================================================
        // 2. The refusals: broken, oversized, wrong-kind and out-of-range
        //    files are refused, never repaired.
        //======================================================================
        {

            useLibraryRoot ("refusals");

            juce::String error;
            const auto folder = upic::library_repository::folderFor (upic::UserAssetKind::Wave);
            folder.createDirectory();

            auto writeRaw = [&folder] (const juce::String& name, const juce::String& text)
            {
                return folder.getChildFile (name).replaceWithText (text);
            };
            auto readWave = [&folder] (const juce::String& name, upic::UserAsset& asset,
                                       juce::String& err)
            {
                return upic::library_repository::read (upic::UserAssetKind::Wave,
                                                folder.getChildFile (name), asset, err);
            };

            upic::UserAsset asset;

            check (! readWave ("missing.json", asset, error)
                   && error.containsIgnoreCase ("gone"),
                   "wp7 refusals: a missing file is refused", error);

            writeRaw ("malformed.json", "{not json");
            check (! readWave ("malformed.json", asset, error),
                   "wp7 refusals: malformed JSON is refused", error);
            {
                int skipped = 0;
                juce::StringArray failures;
                const auto listed = upic::library_repository::list (upic::UserAssetKind::Wave,
                                                             &skipped, &failures);
                check (listed.empty() && skipped == 1 && failures.size() == 1
                       && failures[0].contains ("malformed.json"),
                       "wp7 refusals: an invalid library file is reported, not hidden",
                       skipped == 1 && ! failures.isEmpty() ? failures[0] : juce::String());
            }
            {
                auto mcHolder = std::make_unique<MainComponent> (true);
                auto& mc = *mcHolder;
                SelfTestAccess::refreshUserLibrary (mc, upic::UserAssetKind::Wave);
                check (SelfTestAccess::lastUserLibraryFailureText (mc).contains ("malformed.json"),
                       "wp7 refusals: an invalid library file has a visible reason",
                       SelfTestAccess::lastUserLibraryFailureText (mc));
            }

            writeRaw ("empty.json", "");
            check (! readWave ("empty.json", asset, error),
                   "wp7 refusals: an empty file is refused", error);

            // A well-formed asset with an unknown top-level property.
            {
                auto v = juce::JSON::parse (juce::JSON::toString (
                    [] {
                        auto* o = new juce::DynamicObject();
                        o->setProperty ("kind", "wave");
                        o->setProperty ("id", 1);
                        o->setProperty ("version", 1);
                        o->setProperty ("name", "Future");
                        o->setProperty ("colour", (int) juce::Colours::white.getARGB());
                        o->setProperty ("payload", wavePayload (1, "Future"));
                        o->setProperty ("futureField", 2);
                        return juce::var (o);
                    }(), false));
                writeRaw ("future.json", juce::JSON::toString (v, true));
                check (! readWave ("future.json", asset, error)
                       && error.containsIgnoreCase ("unknown property"),
                       "wp7 refusals: an unknown schema property is refused", error);
            }

            // A version that is not the library's version.
            writeRaw ("version.json", R"({"kind":"wave","id":1,"version":2,)"
                                     R"("name":"V2","colour":-1,"payload":{}})");
            check (! readWave ("version.json", asset, error),
                   "wp7 refusals: an unsupported version is refused", error);

            // An id that is not an integer.
            writeRaw ("floatid.json", R"({"kind":"wave","id":1.5,"version":1,)"
                                     R"("name":"Float","colour":-1,"payload":{}})");
            check (! readWave ("floatid.json", asset, error),
                   "wp7 refusals: a fractional id is refused", error);

            // A wave payload with the wrong sample count.
            {
                auto payload = wavePayload (1, "Short");
                if (auto* obj = payload.getDynamicObject())
                {
                    juce::Array<juce::var> shortArray;
                    shortArray.add (0.0);
                    obj->setProperty ("samples", shortArray);
                }
                check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 1,
                                                     "Short", juce::Colours::white,
                                                     payload, error)
                       && error.containsIgnoreCase ("samples"),
                       "wp7 refusals: a wavetable outside the sample range is refused", error);
            }

            // The wavetable range is exactly -1..1. A tiny overshoot is
            // still an out-of-range value and must not be imported.
            {
                auto payload = wavePayload (1, "Out Of Range");
                if (auto* obj = payload.getDynamicObject())
                {
                    auto* samples = obj->getProperty ("samples").getArray();
                    if (samples != nullptr && ! samples->isEmpty())
                    {
                        samples->getReference (0) = 1.00005;
                        check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 1,
                                                            "Out Of Range", juce::Colours::white,
                                                            payload, error)
                               && error.containsIgnoreCase ("-1..1"),
                               "wp7 refusals: a wavetable value above 1 is refused", error);
                        samples->getReference (0) = -1.00005;
                        check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 1,
                                                            "Out Of Range", juce::Colours::white,
                                                            payload, error)
                               && error.containsIgnoreCase ("-1..1"),
                               "wp7 refusals: a wavetable value below -1 is refused", error);
                        samples->getReference (0) = 1.0;
                        check (upic::library_repository::publish (upic::UserAssetKind::Wave, 1,
                                                           "Exact Range", juce::Colours::white,
                                                           payload, error),
                               "wp7 refusals: the exact wavetable boundary is accepted", error);
                    }
                }
            }

            // An envelope whose points are not sorted.
            {
                auto payload = envelopePayload (1, "Unsorted");
                if (auto* obj = payload.getDynamicObject())
                {
                    juce::Array<juce::var> points;
                    auto addPoint = [&points] (double x, double y)
                    {
                        auto* p = new juce::DynamicObject();
                        p->setProperty ("x", x);
                        p->setProperty ("y", y);
                        points.add (juce::var (p));
                    };
                    addPoint (0.5, 0.0);
                    addPoint (0.1, 1.0);
                    obj->setProperty ("points", points);
                }
                check (! upic::library_repository::publish (upic::UserAssetKind::Envelope, 1,
                                                     "Unsorted", juce::Colours::white,
                                                     payload, error)
                       && error.containsIgnoreCase ("sorted"),
                       "wp7 refusals: an unsorted envelope is refused", error);
            }

            // A frequency table with an impossible point.
            {
                auto payload = frequencyPayload (0, 0);
                if (auto* obj = payload.getDynamicObject())
                {
                    juce::Array<juce::var> points;
                    auto* p = new juce::DynamicObject();
                    p->setProperty ("x", 0.5);
                    p->setProperty ("hz", 0.0);
                    points.add (juce::var (p));
                    p = new juce::DynamicObject();
                    p->setProperty ("x", 1.0);
                    p->setProperty ("hz", 440.0);
                    points.add (juce::var (p));
                    obj->setProperty ("points", points);
                }
                check (! upic::library_repository::publish (upic::UserAssetKind::FreqTable, 0,
                                                     "Zero Hz", juce::Colours::white,
                                                     payload, error),
                       "wp7 refusals: a frequency table outside the range is refused", error);
            }

            // A sequence with decreasing times.
            {
                auto payload = sequencePayload (1, "Backwards");
                if (auto* obj = payload.getDynamicObject())
                {
                    juce::Array<juce::var> points;
                    auto addPoint = [&points] (double pointTime)
                    {
                        auto* p = new juce::DynamicObject();
                        p->setProperty ("t", pointTime);
                        p->setProperty ("page", 0);
                        p->setProperty ("pos", 0.0);
                        points.add (juce::var (p));
                    };
                    addPoint (1.0);
                    addPoint (0.5);
                    obj->setProperty ("points", points);
                }
                check (! upic::library_repository::publish (upic::UserAssetKind::Sequence, 1,
                                                     "Backwards", juce::Colours::white,
                                                     payload, error)
                       && error.containsIgnoreCase ("sorted"),
                       "wp7 refusals: an unsorted sequence is refused", error);
            }

            // The publish field checks.
            check (! upic::library_repository::publish (upic::UserAssetKind::Wave, 1, "  ",
                                                 juce::Colours::white,
                                                 wavePayload (1, "No Name"), error),
                   "wp7 refusals: an empty name is refused", error);
            check (! upic::library_repository::publish (upic::UserAssetKind::Wave, -1, "Negative",
                                                 juce::Colours::white,
                                                 wavePayload (1, "Negative"), error),
                   "wp7 refusals: a negative id is refused", error);
            check (! upic::library_repository::publish (upic::UserAssetKind::Wave,
                                                 upic::limits::kMaxItemId + 1, "Too Big",
                                                 juce::Colours::white,
                                                 wavePayload (1, "Too Big"), error),
                   "wp7 refusals: an id above the limit is refused", error);

            // A file over the byte cap is refused before it is parsed.
            {
                const auto big = folder.getChildFile ("huge.json");
                const auto block = juce::String::repeatedString ("x", 65536);
                juce::FileOutputStream os (big);
                const int blocks = (int) (upic::limits::kMaxUserAssetBytes / 65536u) + 2;
                for (int i = 0; i < blocks; ++i)
                    os.writeText (block, false, false, nullptr);
                os.flush();
                check (! readWave ("huge.json", asset, error)
                       && error.containsIgnoreCase ("large"),
                       "wp7 refusals: an oversized file is refused before parsing", error);
            }

            // The wrong kind in the wrong folder.
            {
                check (upic::library_repository::publish (upic::UserAssetKind::Wave, 1,
                                                   "Kind Test", juce::Colours::white,
                                                   wavePayload (1, "Kind Test"), error),
                       "wp7 refusals: the kind fixture publishes", error);
                const auto file = folder.getChildFile (
                    firstNameFile (upic::UserAssetKind::Wave, "Kind Test"));
                check (! upic::library_repository::read (upic::UserAssetKind::Envelope, file,
                                                  asset, error)
                       && error.containsIgnoreCase ("envelope"),
                       "wp7 refusals: a wave file is refused as an envelope", error);
            }

            // Reveal accepts a plain file name in the asset's own folder.
            // A traversal or an absolute path is refused before Explorer is
            // asked to open anything.
            {
                bool allRefused = true;
                bool allResolved = true;
                for (const auto kind : { upic::UserAssetKind::Wave,
                                         upic::UserAssetKind::Envelope,
                                         upic::UserAssetKind::AmpTable,
                                         upic::UserAssetKind::FreqTable,
                                         upic::UserAssetKind::Sequence })
                {
                    const auto kindFolder = upic::library_repository::folderFor (kind);
                    kindFolder.createDirectory();
                    const auto file = kindFolder.getChildFile ("plain.json");
                    file.replaceWithText ("{}");
                    juce::File target;
                    juce::String reason;
                    allResolved = allResolved
                        && upic::library_repository::revealTarget (
                            kind, file.getFileName(), target, reason)
                        && target == file;

                    allRefused = allRefused
                        && ! upic::library_repository::reveal (kind, "../outside.json")
                        && ! upic::library_repository::reveal (kind, "sub/inside.json")
                        && ! upic::library_repository::reveal (kind, "C:\\outside.json");
                }
                check (allResolved,
                       "wp7 reveal: a plain asset name resolves inside its own folder");
                check (allRefused,
                       "wp7 refusals: reveal refuses path traversal for every asset kind");
            }
        }
}
}
