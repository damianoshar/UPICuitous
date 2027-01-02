#pragma once

//==============================================================================
// The engine's golden checks (R8.3).
//
// The golden render and the channel routing.
//
// The checks are unchanged; the split only groups them by behaviour.
// The owning .cpp stays the one translation unit the Android source list
// names, so the split is header-only.

#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "SelfTestPageAccess.h"
#include <cstdint>
#include <cstring>
#include "../AllocCounter.h"
#include "../PageCodec.h"


//==============================================================================
// The golden render (audit 2026-11-19): one fixed piece rendered offline at
// 48 kHz, hashed sample by sample. It locks the engine's output against
// accidental change from 0.33 on; the v0.29 binary is not part of this
// archive, so the reference is the 0.32 engine (documented in the wave note).
void upic::runGoldenRenderChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    upic::Page pg;
    pg.durationSec = 2.0;
    pg.warp = 0.3;
    pg.spaces[1] = 2;

    upic::Arc a;
    a.id = 1; a.waveformId = 0; a.envelopeId = 1; a.intensity = 0.7f;
    a.points = { { 0.0, 220.0 }, { 2.0, 440.0 } };
    pg.arcs.push_back (a);

    upic::Arc b;
    b.id = 2; b.waveformId = 3; b.envelopeId = 2; b.intensity = 0.4f;
    b.space = 1;
    b.amplitudeTableId = 1;
    b.stepDivisions = 12;
    b.points = { { 0.0, 440.0 }, { 2.0, 110.0 } };
    pg.arcs.push_back (b);

    upic::Arc c;
    c.id = 3; c.mode = 3; c.waveformId = 1; c.envelopeId = 0; c.intensity = 0.3f;
    c.pmRatio = 1.5; c.pmIndex = 0.4; c.pmFeedback = 0.1;
    c.points = { { 0.0, 330.0 }, { 2.0, 330.0 } };
    pg.arcs.push_back (c);

    upic::ArcGroup g;
    g.id = 1; g.arcIds = { 1 }; g.gain = 0.8f; g.transposeSemitones = 3.0;
    pg.groups = { g };

    std::vector<upic::Envelope> tables;
    tables.push_back (upic::makeAmplitudeTable (1, "Square", juce::Colours::white,
                                                upic::ampSquare));
    const auto waves = upic::defaultWaveforms();
    const auto envs = upic::defaultEnvelopes();
    const std::vector<upic::SampleSlot> slots;

    std::uint64_t hash = 1469598103934665603ull;   // FNV-1a
    auto mix = [&hash] (float v)
    {
        std::uint32_t bits = 0;
        std::memcpy (&bits, &v, sizeof (bits));
        hash ^= bits;
        hash *= 1099511628211ull;
    };

    const int frames = 48000 * 2;
    const int blockSize = 512;
    UpicEngine eng;
    eng.prepare (48000.0, blockSize);
    const auto ov = pg.resolveArcOverrides();
    std::vector<float> l (blockSize, 0.0f), r (blockSize, 0.0f);
    bool ok = true;
    for (int offset = 0; offset < frames && ok; offset += blockSize)
    {
        const int n = juce::jmin (blockSize, frames - offset);
        const double audioT = (double) offset / 48000.0;
        const double scorePos = pg.scoreAtAudioTime (audioT);
        const double rate = pg.averageRate (scorePos, (double) n / 48000.0);
        eng.render (pg, scorePos, waves, envs, slots, l.data(), r.data(), n, 0.8f,
                    rate, false, nullptr, &tables, &ov);
        for (int i = 0; i < n; ++i) { mix (l[(size_t) i]); mix (r[(size_t) i]); }
    }

    const juce::String hex = "0x" + juce::String::toHexString ((juce::int64) hash);
    check (ok, "golden: the piece renders");
   #if JUCE_LINUX
    // The renderer uses the platform's sin/exp2/tanh; Linux's libm and code
    // generation round some operations a ULP differently from the MSVC and
    // Apple toolchains, so Linux keeps its own reference of the same render.
    // The check still guards the engine: any change to the piece's samples
    // changes the hash.
    constexpr std::uint64_t expected = 0xd84b9e6ed177b385ull;
   #else
    constexpr std::uint64_t expected = 0x6d7571bdd80e3cd9ull;
   #endif
    check (hash == expected, "golden: the render matches the reference", hex);
}

//==============================================================================
// WP6.3: the channel MIXER in the engine. The buckets, the gain curve, mute,
// solo and Main. Legacy pieces (no channels) take the old path unchanged.
void upic::runChannelRoutingChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto makePage = [] (int channelId)
    {
        upic::Page pg;
        pg.durationSec = 1.0;
        upic::Arc a;
        a.id = 1;
        a.waveformId = 0;
        a.envelopeId = 0;
        a.intensity = 0.05f;       // linear region of the output clip
        a.channelId = channelId;
        a.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        pg.arcs.push_back (a);
        return pg;
    };

    const auto waves = upic::defaultWaveforms();
    const auto envs = upic::defaultEnvelopes();
    const std::vector<upic::SampleSlot> slots;

    auto render = [&] (const upic::Page& pg, const std::vector<upic::Channel>* ch,
                       std::vector<float>* out = nullptr)
    {
        auto ov = pg.resolveArcOverrides();
        UpicEngine e;
        e.prepare (48000.0, 512);
        std::vector<float> l (1024, 0.0f), r (1024, 0.0f);
        // WP6.4: the mix is resolved off the audio thread (the 64-point LUT)
        const std::vector<upic::Channel> emptyBank;
        const auto mix = upic::buildChannelMix (ch != nullptr ? *ch : emptyBank);
        e.render (pg, 0.0, waves, envs, slots, l.data(), r.data(), 1024, 0.8f,
                  1.0, false, nullptr, nullptr, &ov, mix.empty() ? nullptr : &mix);
        if (out != nullptr) *out = l;
        double sum = 0.0;
        for (float v : l) sum += (double) v * v;
        return std::sqrt (sum / 1024.0);
    };

    // a bank with nothing routed is bit-identical to no bank
    {
        const auto pg = makePage (0);
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 1;
        c.name = "A";
        bank.push_back (c);
        std::vector<float> a, b;
        const double ra = render (pg, nullptr, &a);
        const double rb = render (pg, &bank, &b);
        check (upic::exactlyEqual (ra, rb) && a == b,
               "channels: a bank with no routing is bit-identical to legacy",
               juce::String (ra, 6) + " vs " + juce::String (rb, 6));
    }

    // gain scales the channel's contribution
    {
        const auto pg = makePage (1);
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 1;
        c.name = "A";
        c.gain = 0.5f;
        bank.push_back (c);
        const double base = render (makePage (1), nullptr);
        const double half = render (pg, &bank);
        check (std::abs (half / base - 0.5) < 0.01,
               "channels: the channel gain scales its arcs",
               juce::String (half / base, 4));
    }

    // the page-long gain curve is applied once, per block
    {
        const auto pg = makePage (1);
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 1;
        c.name = "A";
        c.envelope = { { 0.0f, 0.5f }, { 1.0f, 0.5f } };
        bank.push_back (c);
        const double base = render (makePage (1), nullptr);
        const double curved = render (pg, &bank);
        check (std::abs (curved / base - 0.5) < 0.01,
               "channels: the channel curve scales its arcs",
               juce::String (curved / base, 4));
    }

    // mute silences the channel, Main included via solo
    {
        const auto pg = makePage (1);
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 1;
        c.name = "A";
        c.muted = true;
        bank.push_back (c);
        check (upic::exactlyEqual (render (pg, &bank), 0.0), "channels: a muted channel is silent");

        bank[0].muted = false;
        bank[0].solo = true;
        std::vector<float> soloBuf, mutedBuf;
        const double solo = render (makePage (1), &bank, &soloBuf);
        auto mutedPage = makePage (0);
        std::vector<upic::Channel> soloBank = bank;
        const double mainOnly = render (mutedPage, &soloBank, &mutedBuf);
        check (solo > 0.0 && upic::exactlyEqual (mainOnly, 0.0),
               "channels: a solo silences Main",
               juce::String (mainOnly, 6));
    }

    // WP6.4: a stem per mixer channel
    {
        upic::Page pg = makePage (1);
        pg.durationSec = 0.2;
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 7;
        c.name = "Stem";
        bank.push_back (c);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("upic_channel_stems");
        dir.deleteRecursively();
        const auto res = renderStems (pg, waves, envs, slots, dir, "t", 48000.0, 0.8f,
                                      0, 0, 0, nullptr, &bank);
        bool found = false;
        for (auto& f : res.written) if (f.getFileName().contains ("_ch7")) found = true;
        check (found, "channels: a mixer channel gets its own stem");
        dir.deleteRecursively();
    }

    // WP6.4 (audit M1): the stems honour the mixer. `renderStems`'s
    // `onlyChannel` was ignored, and the channel stems were written as
    // stereo files of the WHOLE mix - the plan asks for one MONO WAV per
    // mixer channel, and a caller could never narrow the export down to a
    // single channel.
    {
        upic::Page pg;
        pg.durationSec = 0.2;
        upic::Arc a1;
        a1.id = 1;
        a1.waveformId = 0;
        a1.envelopeId = 0;
        a1.intensity = 0.05f;     // quiet, so the two channels differ
        a1.channelId = 4;         // the ids are NOT the mix buckets
        a1.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        upic::Arc a2 = a1;
        a2.id = 2;
        a2.waveformId = 1;        // a second voice, so there are two stems
        a2.intensity = 0.5f;
        a2.channelId = 7;
        pg.arcs.push_back (a1);
        pg.arcs.push_back (a2);

        std::vector<upic::Channel> bank;
        for (int id : { 4, 7 })
        {
            upic::Channel c;
            c.id = id;
            c.name = "C" + juce::String (id);
            bank.push_back (c);
        }

        // the RMS the engine produces for one mix bucket (bucket = the
        // bank's index + 1; the bucket 0 is Main)
        auto filteredRms = [&] (int bucket) -> double
        {
            UpicEngine e;
            e.setChannelFilter (bucket);
            const int frames = (int) std::ceil (pg.audioDurationSec() * 48000.0);
            double sum = 0.0;
            juce::int64 count = 0;
            // WP6.4: the engine renders from the resolved mix (the LUT)
            const auto mix = upic::buildChannelMix (bank);
            e.renderPageBlocks (pg, waves, envs, slots, nullptr, &mix, 48000.0, 0.8f, frames,
                [&] (const juce::AudioBuffer<float>& block, int n)
                {
                    for (int i = 0; i < n; ++i)
                    {
                        const double v = block.getSample (0, i);
                        sum += v * v;
                    }
                    count += n;
                    return true;
                });
            return count > 0 ? std::sqrt (sum / (double) count) : 0.0;
        };

        // the RMS of a written WAV file, and how many channels it has
        auto fileRms = [&] (const juce::File& f, int& channelsOut) -> double
        {
            channelsOut = 0;
            if (f == juce::File()) return 0.0;
            std::unique_ptr<juce::FileInputStream> in (f.createInputStream());
            if (in == nullptr) return 0.0;
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::AudioFormatReader> reader (fmt.createReaderFor (in.release(), true));
            if (reader == nullptr) return 0.0;
            channelsOut = (int) reader->numChannels;
            juce::AudioBuffer<float> buf ((int) reader->numChannels,
                                          (int) reader->lengthInSamples);
            reader->read (&buf, 0, (int) reader->lengthInSamples, 0, true, true);
            double sum = 0.0;
            const int n = buf.getNumSamples();
            for (int i = 0; i < n; ++i)
            {
                const double v = buf.getSample (0, i);
                sum += v * v;
            }
            return n > 0 ? std::sqrt (sum / (double) n) : 0.0;
        };

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("upic_m1_stems");
        dir.deleteRecursively();
        const auto res = renderStems (pg, waves, envs, slots, dir, "t", 48000.0, 0.8f,
                                      0, 0, 0, nullptr, &bank);
        check (res.written.size() == 4 && res.failed == 0,
               "M1 the export writes a stem per voice and per mixer channel",
               juce::String ((int) res.written.size()) + " written, "
                 + juce::String (res.failed) + " failed");

        juce::File ch4, ch7;
        for (auto& f : res.written)
        {
            if (f.getFileName() == "t_ch4.wav") ch4 = f;
            if (f.getFileName() == "t_ch7.wav") ch7 = f;
        }
        check (ch4 != juce::File() && ch7 != juce::File(),
               "M1 the channel stems are named after the channel's id");

        int chans4 = 0, chans7 = 0;
        const double rms4 = fileRms (ch4, chans4);
        const double rms7 = fileRms (ch7, chans7);
        check (chans4 == 1 && chans7 == 1,
               "M1 a channel stem is a mono WAV",
               juce::String (chans4) + " and " + juce::String (chans7) + " channels");

        const double expect4 = filteredRms (1);   // the bank's first channel
        const double expect7 = filteredRms (2);   // the bank's second channel
        const double tol4 = std::max (1e-4, expect4 * 0.01);
        const double tol7 = std::max (1e-4, expect7 * 0.01);
        check (expect4 > 0.0 && expect7 > 0.0 && rms4 > 0.0 && rms7 > 0.0
               && std::abs (rms4 - expect4) <= tol4
               && std::abs (rms7 - expect7) <= tol7,
               "M1 a channel stem holds that channel's own signal",
               juce::String (rms4, 5) + " vs " + juce::String (expect4, 5)
                 + ", " + juce::String (rms7, 5) + " vs " + juce::String (expect7, 5));
        check (std::abs (rms4 - rms7) > 0.01,
               "M1 the channel stems are not the same mix",
               juce::String (rms4, 5) + " vs " + juce::String (rms7, 5));

        // a single channel can be asked for on its own
        auto oneDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("upic_m1_stems_one");
        oneDir.deleteRecursively();
        const auto resOne = renderStems (pg, waves, envs, slots, oneDir, "t", 48000.0, 0.8f,
                                         0, 0, 0, nullptr, &bank, 7);
        check (resOne.written.size() == 1
               && resOne.written[0].getFileName() == "t_ch7.wav",
               "M1 the export can be narrowed to one mixer channel",
               juce::String ((int) resOne.written.size()) + " file(s)");
        int oneChans = 0;
        const double oneRms = resOne.written.empty() ? 0.0
                                                      : fileRms (resOne.written[0], oneChans);
        check (oneChans == 1 && std::abs (oneRms - expect7) <= tol7,
               "M1 the narrowed export holds the channel that was asked for",
               juce::String (oneRms, 5) + " vs " + juce::String (expect7, 5));

        // an unknown channel says so instead of writing nothing silently
        auto badDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("upic_m1_stems_bad");
        badDir.deleteRecursively();
        const auto resBad = renderStems (pg, waves, envs, slots, badDir, "t", 48000.0, 0.8f,
                                         0, 0, 0, nullptr, &bank, 99);
        check (resBad.written.empty() && ! resBad.note.isEmpty(),
               "M1 an unknown mixer channel is reported", resBad.note);

        dir.deleteRecursively();
        oneDir.deleteRecursively();
        badDir.deleteRecursively();
    }

    // WP6.4 (audit M7): a group's channel override routes the group's arcs.
    // The override was in the model and in the engine, but no control could
    // write it: the group panel had no channel combo at all.
    {
        upic::Page pg;
        pg.durationSec = 0.2;
        upic::Arc a;
        a.id = 1;
        a.waveformId = 0;
        a.envelopeId = 0;
        a.intensity = 0.05f;
        a.channelId = 0;             // Main, its own routing
        a.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        pg.arcs.push_back (a);
        upic::ArcGroup g;
        g.id = 1;
        g.name = "G";
        g.arcIds = { 1 };
        g.channelId = 5;             // the group's channel
        pg.groups.push_back (g);

        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 5;
        c.name = "C5";
        bank.push_back (c);

        const auto ov = pg.resolveArcOverrides();
        check (ov.size() == 1 && ov[0].channelId == 5,
               "M7 the group carries the channel override",
               juce::String ((int) ov.size()) + " override(s)");

        // the engine routes the arc into the group's channel, not into Main
        auto rmsWithFilter = [&] (int bucket) -> double
        {
            UpicEngine e;
            e.setChannelFilter (bucket);
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f), r (512, 0.0f);
            // WP6.4: the engine renders from the resolved mix (the LUT)
            const auto mix = upic::buildChannelMix (bank);
            e.render (pg, 0.0, waves, envs, slots, l.data(), r.data(), 512, 0.8f,
                      1.0, false, nullptr, nullptr, &ov, &mix);
            double sum = 0.0;
            for (float v : l) sum += (double) v * v;
            return std::sqrt (sum / 512.0);
        };
        const double inChannel = rmsWithFilter (1);   // the bank's first channel
        const double inMain = rmsWithFilter (0);      // Main
        check (inChannel > 0.0 && upic::exactlyEqual (inMain, 0.0),
               "M7 the group's channel override routes its arcs",
               juce::String (inChannel, 6) + " in the channel, "
                 + juce::String (inMain, 6) + " in Main");
    }
    // WP6.3 (audit H2): the LAST channel of the bank is audible. The mix
    // buckets are the bank's channels PLUS the implicit Main bucket, so a
    // bank of kMaxChannels needs kMaxChannels + 1 of them. Sizing them for
    // the bank alone silently dropped the bank's last channel.
    {
        std::vector<upic::Channel> bank;
        for (int i = 1; i <= upic::limits::kMaxChannels; ++i)
        {
            upic::Channel c;
            c.id = i;
            c.name = "C" + juce::String (i);
            bank.push_back (c);
        }
        const int lastId = upic::limits::kMaxChannels;
        const double base = render (makePage (lastId), nullptr);
        const double last = render (makePage (lastId), &bank);
        check (base > 0.0 && std::abs (last / base - 1.0) < 0.01,
               "channels: the last channel of the bank is audible",
               juce::String (last / base, 4));
    }

    // WP6.3 (audit H1): the LIVE path honours the mixer. The live render
    // used to drop the channel bank, so mute, solo, gain and the gain curve
    // were silent in the app and in the plugin while the WAV export (which
    // passes the bank) honoured them.
    {
        auto mcHolder = std::make_unique<MainComponent> (true);
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        mc.prepareToPlay (512, 44100.0);

        const juce::String json =
            "{\"channels\":[{\"id\":1,\"name\":\"A\"}],"
            "\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"intensity\":1,\"ch\":1,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":3,\"f\":220}]}]}]}";
        check (mc.loadFromVar (juce::JSON::parse (json)),
               "live mixer: the piece with a channel loads");
        check ((int) SelfTestAccess::channels (mc).size() == 1 && upic::selftest::arcChannel (mc, 1) == 1,
               "live mixer: the bank and the arc's routing load",
               juce::String ((int) SelfTestAccess::channels (mc).size()) + " channels, arc on "
                   + juce::String (upic::selftest::arcChannel (mc, 1)));

        bool clicked = false;
        for (auto* c : mc.getChildren())
            if (auto* b = dynamic_cast<juce::Button*> (c))
                if (b->getButtonText() == "Play") { b->onClick(); clicked = true; break; }
        check (clicked, "live mixer: found the Play button");

        juce::AudioBuffer<float> out (2, 2048);
        juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
        auto peak = [&]
        {
            float p = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < out.getNumSamples(); ++i)
                    p = juce::jmax (p, std::abs (out.getSample (c, i)));
            return p;
        };
        // A model change fades the OLD score out over the next block (a
        // click-free handover), so the measurement has to start after that
        // block - otherwise the fade, not the mixer, is what is measured.
        auto renderSome = [&] (int warmup, int blocks)
        {
            for (int i = 0; i < warmup; ++i)
            {
                out.clear();
                mc.getNextAudioBlock (info);
            }
            float p = 0.0f;
            for (int block = 0; block < blocks; ++block)
            {
                out.clear();
                mc.getNextAudioBlock (info);
                p = juce::jmax (p, peak());
            }
            return p;
        };

        const float audible = renderSome (2, 2);
        check (audible > 0.01f,
               "live mixer: the channel's arc sounds in the live path",
               juce::String (audible, 3) + " peak");

        // the mixer's mute must silence the live output
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::channelSelect (mc, 0);
        SelfTestAccess::channelMute (mc, true);
        check (SelfTestAccess::channels (mc)[(size_t) (0)].muted,
               "live mixer: the mixer's mute reaches the model");
        const float muted = renderSome (2, 2);
        check (muted < 0.001f,
               "live mixer: a muted channel is silent in the live path",
               juce::String (muted, 3) + " peak");

        // ... and the undo restores it
        mc.undo();
        const float unmuted = renderSome (2, 2);
        check (unmuted > 0.01f,
               "live mixer: undo brings the channel back",
               juce::String (unmuted, 3) + " peak");
        SelfTestAccess::closeChannelPanel (mc);
    }

    // the render allocates nothing on the audio path
    {
        const auto pg = makePage (1);
        std::vector<upic::Channel> bank;
        upic::Channel c;
        c.id = 1;
        c.name = "A";
        c.envelope = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
        bank.push_back (c);

        auto ov = pg.resolveArcOverrides();
        UpicEngine e;
        e.prepare (48000.0, 512);
        std::vector<float> l (512, 0.0f), r (512, 0.0f);
        // WP6.4: the engine renders from the resolved mix (the LUT), which
        // is built off the audio thread
        const auto mix = upic::buildChannelMix (bank);
        e.render (pg, 0.0, waves, envs, slots, l.data(), r.data(), 512, 0.8f,
                  1.0, false, nullptr, nullptr, &ov, &mix); // warm the buffers

        upic::allocCount = 0;
        upic::allocCounting = true;
        e.render (pg, 0.25, waves, envs, slots, l.data(), r.data(), 512, 0.8f,
                  1.0, false, nullptr, nullptr, &ov, &mix);
        upic::allocCounting = false;
        check (upic::allocCount == 0, "channels: the mixer does not allocate per block",
               juce::String (upic::allocCount));
    }

    // WP6.4 (audit M2): the plan's RESOLVED mixer. The gain curve becomes a
    // 64-point LUT and the engine samples it once per block (the plan's
    // "block-quantised, <= 1 block" rule), so the curve's value at x = 0,
    // 0.5 and 1 has to survive the LUT.
    {
        upic::Channel c;
        c.id = 3;
        c.name = "Curve";
        c.envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        std::vector<upic::Channel> bank;
        bank.push_back (c);

        const auto mix = upic::buildChannelMix (bank);
        check (mix.size() == 1 && mix[0].id == 3 && mix[0].bucket == 1,
               "M2 the mix carries the channel's id and the engine's bucket",
               juce::String ((int) mix.size()) + " mix entry/entries");
        check (std::abs (mix[0].envLut[0] - 0.0f) < 1.0e-6f
               && std::abs (mix[0].envLut[upic::ChannelMix::kLutPoints - 1] - 1.0f) < 1.0e-6f,
               "M2 the gain curve is sampled into the 64-point LUT",
               juce::String (mix[0].envLut[0], 6) + " .. "
                 + juce::String (mix[0].envLut[upic::ChannelMix::kLutPoints - 1], 6));
        check (std::abs (mix[0].curveAt (0.0f) - 0.0f) < 1.0e-5f
               && std::abs (mix[0].curveAt (0.5f) - 0.5f) < 1.0e-5f
               && std::abs (mix[0].curveAt (1.0f) - 1.0f) < 1.0e-5f,
               "M2 the LUT reads the curve at x = 0, 0.5 and 1",
               juce::String (mix[0].curveAt (0.0f), 6) + ", "
                 + juce::String (mix[0].curveAt (0.5f), 6) + ", "
                 + juce::String (mix[0].curveAt (1.0f), 6));

        // the rendered gain follows the curve's value at the block's page
        // position (the block-quantised rule)
        upic::Page pg;
        pg.durationSec = 1.0;
        upic::Arc a;
        a.id = 1;
        a.waveformId = 0;
        a.envelopeId = 0;
        a.intensity = 0.05f;
        a.channelId = 3;
        a.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        pg.arcs.push_back (a);

        auto rmsAt = [&] (const std::vector<upic::Channel>* bankIn,
                          double playhead) -> double
        {
            auto ov = pg.resolveArcOverrides();
            UpicEngine e;
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f), r (512, 0.0f);
            const std::vector<upic::Channel> emptyBank;
            const auto m = upic::buildChannelMix (bankIn != nullptr ? *bankIn : emptyBank);
            e.render (pg, playhead, waves, envs, slots, l.data(), r.data(), 512, 0.8f,
                      1.0, false, nullptr, nullptr, &ov, m.empty() ? nullptr : &m);
            double sum = 0.0;
            for (float v : l) sum += (double) v * v;
            return std::sqrt (sum / 512.0);
        };

        const double plain = rmsAt (nullptr, 0.5);
        const double curved = rmsAt (&bank, 0.5);
        check (plain > 0.0 && std::abs (curved / plain - 0.5) < 0.02,
               "M2 the channel's gain follows the curve at the block's position",
               juce::String (curved / plain, 4));
        check (upic::exactlyEqual (rmsAt (&bank, 0.0), 0.0),
               "M2 the curve's value at x = 0 silences the channel",
               juce::String (rmsAt (&bank, 0.0), 6));
    }

    // WP6.4 (audit M2): the SUM IDENTITY. The stereo mix is the weighted
    // sum of the channels' contributions. The output stage's tanh is the
    // only non-linearity in the path, so the check uses a signal small
    // enough for the tanh to be linear to well within 1e-6.
    {
        upic::Page pg;
        pg.durationSec = 1.0;
        upic::Arc mainArc;
        mainArc.id = 1;
        mainArc.waveformId = 0;
        mainArc.envelopeId = 0;
        mainArc.intensity = 0.001f;
        mainArc.channelId = 0;
        mainArc.points = { { 0.0, 440.0 }, { 1.0, 440.0 } };
        upic::Arc a4 = mainArc;
        a4.id = 2;
        a4.channelId = 4;
        upic::Arc a7 = mainArc;
        a7.id = 3;
        a7.waveformId = 1;
        a7.channelId = 7;
        pg.arcs.push_back (mainArc);
        pg.arcs.push_back (a4);
        pg.arcs.push_back (a7);

        std::vector<upic::Channel> bank;
        for (int id : { 4, 7 })
        {
            upic::Channel c;
            c.id = id;
            c.name = "C" + juce::String (id);
            c.gain = (id == 4) ? 0.5f : 0.25f;
            bank.push_back (c);
        }

        auto renderAt = [&] (int bucket) -> std::vector<float>
        {
            UpicEngine e;
            e.setChannelFilter (bucket);
            e.prepare (48000.0, 512);
            std::vector<float> l (512, 0.0f), r (512, 0.0f);
            const auto mix = upic::buildChannelMix (bank);
            const auto ov = pg.resolveArcOverrides();
            e.render (pg, 0.0, waves, envs, slots, l.data(), r.data(), 512, 0.8f,
                      1.0, false, nullptr, nullptr, &ov, &mix);
            return l;
        };
        const auto mixed  = renderAt (-1);   // the whole mix
        const auto inMain = renderAt (0);    // Main's bucket
        const auto inCh4  = renderAt (1);    // the bank's first channel
        const auto inCh7  = renderAt (2);    // the bank's second channel
        double maxErr = 0.0;
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            const double expected = (double) inMain[i] + (double) inCh4[i]
                                  + (double) inCh7[i];
            maxErr = std::max (maxErr, std::abs ((double) mixed[i] - expected));
        }
        check (maxErr < 1.0e-6,
               "M2 the stereo mix is the weighted sum of the channels",
               juce::String (maxErr, 9));
    }
}
