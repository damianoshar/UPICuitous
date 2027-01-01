#pragma once

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

#include <JuceHeader.h>

#include <cmath>
#include <functional>
#include <memory>
#include <thread>

#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../AllocCounter.h"
#include "../MainComponent.h"
#include "../SampleAnalysis.h"
#include "../UserLibrary.h"
#include "../LibraryRepository.h"
#include "../Ids.h"
#include "../EnvelopeCodec.h"
#include "../FreqSpaceCodec.h"
#include "../PerformanceCodec.h"
#include "../WaveformCodec.h"

#if JUCE_WINDOWS
namespace juce
{
    extern HWND juce_messageWindowHandle;
}
#endif

//==============================================================================
// WP7 (Wave F, 2026-11-21): the user library and the sample extraction.
//
// The checks are split the same way the feature is:
//   - the library format: one file per asset, five kinds, strict validation;
//   - the analysis: the 441 Hz cycle and the RMS/Peak contours;
//   - the commands: publish, import, the one undo transaction per import,
//     the destination-bound frequency tables, the caps and the refusals;
//   - the panel: the A/B preview, the extraction saves and the invalidation
//     of a captured source;
//   - the realtime rule: the preview snapshot renders without an allocation.
//
// Everything runs on the message thread. The library root is redirected to a
// temp folder for the whole run, so the user's own library is never touched.
//==============================================================================
namespace
{
    //================ the temp library root ==================================
    juce::File wp7Parent()
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("upic_wp7_selftest");
    }

    void useLibraryRoot (const juce::String& name)
    {
        const auto folder = wp7Parent().getChildFile (name);
        folder.deleteRecursively();
        folder.createDirectory();
        SelfTestAccess::setLibraryRoot (folder);
    }

#if JUCE_WINDOWS
    // The app pumps the hidden message-manager window directly so an
    // off-thread destructor can acquire MessageManager::Lock while the
    // selftest remains on the message thread. The same message path is used
    // by JUCE's dispatch loop.
    //
    // A turn is bounded, and says what it dispatched. Draining the queue to
    // empty is not a bounded operation: a handler that reposts itself keeps
    // PeekMessage returning true, so the loop below can outlast any deadline
    // its caller set and nothing that depends on regaining control - the
    // reporting in 6b-3, or any wait running alongside the destruction - ever
    // happens. The counts come back so the caller can report what it saw.
    struct PumpTurn
    {
        int messages = 0;
        int distinctIds = 0;
        juce::int64 topId = 0;
        int topCount = 0;
        bool hitBudget = false;
    };

    bool pumpMessageManagerQueueOnce (PumpTurn* turn = nullptr,
                                      int maxMessages = 64, double maxMs = 25.0)
    {
        if (juce::juce_messageWindowHandle == nullptr)
            return false;

        struct IdCount { juce::int64 id; int count; };
        juce::Array<IdCount> hist;
        const auto startMs = juce::Time::getMillisecondCounterHiRes();
        PumpTurn out;
        MSG message;
        bool pumped = false;

        for (;;)
        {
            if (out.messages >= maxMessages
                || juce::Time::getMillisecondCounterHiRes() - startMs >= maxMs)
            {
                out.hitBudget = true;
                break;
            }
            if (! ::PeekMessage (&message, juce::juce_messageWindowHandle, 0, 0, PM_REMOVE))
                break;

            ::TranslateMessage (&message);
            ::DispatchMessage (&message);
            pumped = true;
            ++out.messages;

            const juce::int64 id = static_cast<juce::int64> (message.message);
            int at = -1;
            for (int i = 0; i < hist.size(); ++i)
                if (hist.getReference (i).id == id) { at = i; break; }
            if (at < 0) { const IdCount entry { id, 1 }; hist.add (entry); }
            else { hist.getReference (at).count += 1; }
        }

        out.distinctIds = hist.size();
        for (int i = 0; i < hist.size(); ++i)
        {
            if (hist.getReference (i).count > out.topCount)
            {
                out.topCount = hist.getReference (i).count;
                out.topId = hist.getReference (i).id;
            }
        }
        if (turn != nullptr)
            *turn = out;
        return pumped;
    }
#endif

    // The selftest runs on the message thread before JUCE's dispatch loop has
    // started, so a callback queued with MessageManager::callAsync has to be
    // dispatched by hand. This drains the queue until the predicate is true
    // (or the deadline passes) and reports whether the predicate was met.
    template <typename Predicate>
    bool drainMessageManagerQueueUntil (Predicate&& predicate, double timeoutMs = 2000.0)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        for (;;)
        {
        #if JUCE_WINDOWS
            if (pumpMessageManagerQueueOnce())
            {
                if (predicate())
                    return true;
                continue;
            }
        #elif JUCE_MODAL_LOOPS_PERMITTED
            // Unix has no hidden message window. One short dispatch turn
            // delivers the same queued callback; the app itself never opens a
            // modal loop.
            //
            // The turn is a moment, not zero: macOS hands the queued message
            // over from the main run loop's source, and a dispatch loop with
            // no time left returns before it has run the loop at all.
            if (auto* const messages =
                    juce::MessageManager::getInstanceWithoutCreating();
                messages != nullptr && messages->isThisTheMessageThread())
            {
                messages->runDispatchLoopUntil (5);
                if (predicate())
                    return true;
                continue;
            }
        #endif
            if (predicate())
                return true;
            if (juce::Time::getMillisecondCounterHiRes() >= deadline)
                return false;
            juce::Thread::sleep (1);
        }
    }

    //================ the payloads ==========================================
    juce::var wavePayload (int id, const juce::String& name)
    {
        upic::Waveform w (id, name, juce::Colours::orange);
        w.makeSine();
        return upic::waveformToVar (w);
    }

    juce::var envelopePayload (int id, const juce::String& name)
    {
        upic::Envelope e (id, name, juce::Colours::cyan);
        e.points = { { 0.0f, 0.0f }, { 0.5f, 1.0f }, { 1.0f, 0.0f } };
        return upic::envelopeToVar (e);
    }

    juce::var amplitudePayload (int id, const juce::String& name)
    {
        auto table = upic::makeAmplitudeTable (id, name, juce::Colours::green,
                                               upic::ampSquare);
        return upic::envelopeToVar (table);
    }

    upic::FreqSpaceDef frequencyDef()
    {
        upic::FreqSpaceDef def;
        def.preset = 0;
        def.editable = true;
        def.points = { { 0.0f, (float) std::log2 (220.0) },
                       { 0.5f, (float) std::log2 (440.0) },
                       { 1.0f, (float) std::log2 (880.0) } };
        return def;
    }

    juce::var frequencyPayload (int space, int page)
    {
        auto payload = upic::freqSpaceDefToVar (frequencyDef(), space);
        if (auto* object = payload.getDynamicObject())
            object->setProperty ("page", page);
        return payload;
    }

    juce::var sequencePayload (int id, const juce::String& name)
    {
        upic::PerformanceSequence s;
        s.id = id;
        s.name = name;
        s.points = { { 0.0, 0, 0.0 }, { 1.0, 0, 2.0 }, { 2.0, 1, 0.0 } };
        return upic::performanceSequenceToVar (s);
    }

    juce::var minimalPiece()
    {
        upic::PieceModel m;
        upic::Page p;
        p.durationSec = 4.0;
        m.pages.push_back (p);
        m.currentPage = 0;
        return upic::pieceToVar (m);
    }

    // A piece with one audible arc, so a route that renders really produces
    // sound and a route that was cancelled really produces silence. The
    // loader fills the empty banks with the default wave and envelope.
    juce::var audiblePiece()
    {
        upic::PieceModel m;
        upic::Page p;
        p.durationSec = 4.0;
        upic::Arc a;
        a.id = 1;
        a.waveformId = 1;   // the default saw
        a.envelopeId = 0;   // the default flat envelope
        a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 3.5, 440.0 } };
        p.arcs.push_back (a);
        m.pages.push_back (p);
        m.currentPage = 0;
        return upic::pieceToVar (m);
    }

    // A piece with the requested banks. Wave and envelope ids start at 5 and
    // 7 on purpose: the first free id of such a bank is 0, which is the case
    // that used to be refused by the import and the extraction saves.
    juce::var testPiece (bool withAmpTables, bool withSequences, int pages = 2)
    {
        upic::PieceModel m;

        for (int i = 0; i < 2; ++i)
        {
            upic::Waveform w (5 + i, "Wave " + juce::String (5 + i),
                              upic::paletteColour (i));
            w.makeSine();
            m.waveforms.push_back (w);

            upic::Envelope e (7 + i, "Env " + juce::String (7 + i),
                              upic::paletteColour (i + 1));
            e.presetFlat();
            m.envelopes.push_back (e);
        }

        if (withAmpTables)
            m.amplitudeTables.push_back (upic::makeAmplitudeTable (
                4, "Amp 4", juce::Colours::green, upic::ampLinear));

        if (withSequences)
        {
            upic::PerformanceSequence s;
            s.id = 5;
            s.name = "Seq 5";
            s.points = { { 0.0, 0, 0.0 }, { 1.0, 0, 2.0 }, { 2.0, 1, 0.0 } };
            m.sequences.push_back (s);
        }

        for (int i = 0; i < pages; ++i)
        {
            upic::Page p;
            p.durationSec = 4.0;
            p.nextArcId = 1;
            m.pages.push_back (p);
        }
        m.currentPage = 0;
        return upic::pieceToVar (m);
    }

    // An empty score whose piece bank owns wave id 0. Its constant waveform
    // is deliberately unlike the extracted sine, so a preview that falls
    // back to the piece bank cannot pass the rendered-identity check.
    juce::var pieceWithDistinctWaveZero()
    {
        upic::PieceModel m;
        upic::Waveform w (0, "Piece wave zero", upic::paletteColour (0));
        w.samples.assign ((size_t) upic::kWaveSize, 0.25f);
        m.waveforms.push_back (w);

        upic::Envelope e (0, "Flat", upic::paletteColour (0));
        e.presetFlat();
        m.envelopes.push_back (e);

        upic::Page p;
        p.durationSec = 4.0;
        m.pages.push_back (p);
        m.currentPage = 0;
        return upic::pieceToVar (m);
    }

    // A piece whose wavetable bank is exactly full. It is used to prove
    // that Slot -> Wave refuses the command without changing the bank or
    // creating an undo step.
    juce::var pieceWithFullWaveBank()
    {
        upic::PieceModel m;
        for (int i = 0; i < upic::limits::kMaxWaveforms; ++i)
        {
            upic::Waveform w (i, "Wave " + juce::String (i),
                              upic::paletteColour (i));
            w.makeSine();
            m.waveforms.push_back (std::move (w));
        }
        upic::Page p;
        p.durationSec = 4.0;
        m.pages.push_back (std::move (p));
        m.currentPage = 0;
        return upic::pieceToVar (m);
    }

    juce::AudioBuffer<float> sineBuffer (double hz, int frames, double rate,
                                         float amplitude = 0.8f)
    {
        juce::AudioBuffer<float> b (1, frames);
        for (int i = 0; i < frames; ++i)
            b.setSample (0, i, amplitude * (float) std::sin (
                2.0 * juce::MathConstants<double>::pi * hz * (double) i / rate));
        return b;
    }

    // The file a published asset gets (the first one for that name).
    juce::String firstNameFile (upic::UserAssetKind kind, const juce::String& name)
    {
        for (const auto& a : upic::library_repository::list (kind))
            if (a.name == name) return a.fileName;
        return {};
    }

    template <typename SelectFn, typename NameFn>
    bool selectUser (int count, SelectFn select, NameFn fileName,
                     const juce::String& name)
    {
        const auto wanted = upic::library_repository::slugFor (name) + ".json";
        for (int i = 0; i < count; ++i)
        {
            select (i);
            if (fileName() == wanted) return true;
        }
        return false;
    }
}

