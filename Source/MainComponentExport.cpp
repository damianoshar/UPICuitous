#include "MainComponent.h"
#include "ApplicationPaths.h"
#include "FilePickerService.h"
#include "PickedFile.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <iterator>

//==============================================================================
// The exports: the page render, the stems and the WAV file.
//==============================================================================
// v1.33.4 (M28): the export's model - captured on the message thread, under
// the lock, so the worker thread never touches the component again.
MainComponent::ExportModel MainComponent::captureExportModel() const
{
    ExportModel m;
    {
        const juce::ScopedLock l (dataLock);
        m.page  = curPage();
        m.waves = waveforms;
        m.envs  = envelopes;
        m.ampTables = ampTables;
        m.channels = channels;
        m.slots = sampleSlots;
    }
    m.sr = exportSampleRate();
    m.masterGain = masterGain.load();
    m.samplePitchMode = engine.getSamplePitchMode();
    m.sampleGrainMs = sampleGrainMs;
    m.liveGrainMs = liveGrainMs;
    return m;
}

// The heavy work, on the calling thread (the worker in the app, the
// selftest's thread in the test). The progress callback is called with the
// percentage done and returns false to cancel the job - a cancelled export
// leaves the file that was there before alone.
bool MainComponent::exportPageToFile (const juce::File& target, const ExportModel& model,
                                      const std::function<bool (int percent)>& progress)
{
    return writePageToWavFile (target, model.page, model.waves, model.envs, model.slots,
                               model.sr, model.masterGain, model.samplePitchMode,
                               model.sampleGrainMs, model.liveGrainMs,
                               &model.ampTables, &model.channels, -1, progress);
}

StemExport MainComponent::exportStemsToDir (const juce::File& dir, const ExportModel& model,
                                            const std::function<bool (int percent)>& progress)
{
    return renderStems (model.page, model.waves, model.envs, model.slots, dir, "stem",
                        model.sr, model.masterGain, model.samplePitchMode,
                        model.sampleGrainMs, model.liveGrainMs, &model.ampTables, &model.channels, -1, progress);
}

void MainComponent::exportStems()
{
    // v1.33.4 (H11): the chooser can stay open while the window is closed,
    // so the callback carries a safe pointer instead of a raw `this`.
    juce::Component::SafePointer<MainComponent> sp (this);
    // R7.3: the picker owns the chooser's lifetime and reads its URL.
    upic::file_picker::chooseDirectory (
        "Export stems (one WAV per voice and per mixer channel) -- choose a folder",
        upic::paths::documentsDirectory(),
        [sp] (const juce::URL& url) {
            if (sp == nullptr) return;
            // v1.33.4 (M17): the folder can be a document tree (Android).
            // A provider folder cannot be written to directly: the stems are
            // rendered into a local temporary folder and then copied into
            // the chosen tree.
            if (! url.isWellFormed()) return;
            const bool isLocal = upic::isPlainFileURL (url);
            juce::File dir;
            if (isLocal)
            {
                dir = url.getLocalFile();
            }
            else
            {
                dir = upic::paths::tempDirectory()
                          .getChildFile ("upic_stems_export");
                dir.deleteRecursively();
                if (! dir.createDirectory())
                {
                    sp->flash ("Could not make a temporary folder for the stems");
                    return;
                }
            }
            // v1.33.4 (M28): the render runs on a worker thread, so the
            // window stays alive and the audio thread is not held up by it.
            // The model is captured here, under the lock.
            auto model = std::make_shared<ExportModel> (sp->captureExportModel());
            sp->startJob ("Rendering the stems",
                [model, dir, url, isLocal] (Job& job)
                {
                    const StemExport res = exportStemsToDir (dir, *model,
                        [&job] (int percent)
                        {
                            job.progress.store (juce::jlimit (0, 100, percent),
                                               std::memory_order_relaxed);
                            return ! job.cancelled.load (std::memory_order_relaxed);
                        });

                    // v1.33.4 (M17): the rendered stems are copied into the
                    // chosen document tree (a local folder holds them already).
                    int copied = 0;
                    juce::String copyError;
                    if (! isLocal)
                    {
                        for (auto& f : res.written)
                        {
                            juce::String error;
                            if (upic::writePickedFolderFile (f, url, f.getFileName(), error))
                                ++copied;
                            else
                                copyError = error;
                        }
                        dir.deleteRecursively();
                    }

                    // v1.33.4 (H11): only the files that were really written
                    // are counted, and a failed render is reported instead of
                    // being silently dropped (the old files are left alone).
                    // v1.33.4 (M23): what was left out (the live arcs) is
                    // said out loud, so a PM-only page is not mistaken for an
                    // empty score.
                    job.ok = ! res.written.empty() && res.failed == 0;
                    if (job.cancelled.load (std::memory_order_relaxed))
                    {
                        job.message = "Stems: cancelled";
                    }
                    else if (res.written.empty())
                    {
                        if (res.failed > 0)
                            job.message = "Stems: the export failed (" + juce::String(res.failed)
                                          + " file(s) could not be written - the old ones were kept)";
                        else if (! res.note.isEmpty())
                            job.message = "Stems: " + res.note;
                        else
                            job.message = "Stems: nothing to render (no audible arcs / voices in this page)";
                    }
                    else
                    {
                        job.message = "Wrote " + juce::String((int) res.written.size()) + " stem file(s) to "
                                    + (isLocal ? dir.getFullPathName() : upic::pickedFileName (url))
                                    + (res.failed > 0 ? " - " + juce::String(res.failed) + " failed" : juce::String())
                                    + (res.note.isEmpty() ? juce::String() : " - " + res.note)
                                    + (copyError.isEmpty() ? juce::String()
                                                           : " - " + juce::String(copied) + " copied, " + copyError);
                    }
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

void MainComponent::updateStatus() {}

//==============================================================================
// The MIDI export.
//
// Arcs are continuous pitch contours; a standard MIDI file is discrete notes,
// so this is a projection with a report (see MidiExportReport in the header
// for the issue matrix). The conversion is deliberately pure: the self-test
// builds the file in memory and inspects the events.
//==============================================================================
juce::String MainComponent::MidiExportReport::summary() const
{
    if (tracks == 0)
        return "no playable arc on this page (Live arcs and empty contours are "
               "not exported)";

    juce::String s;
    s << tracks << " track(s), " << notes << " note(s) on a "
      << juce::String (stepSeconds, 3) << " s pitch grid";

    if (quantisedSteps > 0)
        s << "; pitch rounded to semitones";
    if (clampedPitches > 0)
        s << "; " << clampedPitches << " step(s) clamped to MIDI 0-127";
    if (skippedLive > 0)
        s << "; " << skippedLive << " Live arc(s) skipped";
    if (skippedEmpty > 0)
        s << "; " << skippedEmpty << " empty arc(s) skipped";
    if (warpIgnored)
        s << "; the page's time warp is not in the file (score time was written)";

    s << "; envelope, wavetable, PM and modulators are not exported";
    return s;
}

bool MainComponent::buildMidiFile (const upic::Page& page, double stepSeconds,
                                   juce::MidiFile& out, MidiExportReport& report)
{
    report = MidiExportReport();
    report.arcs = (int) page.arcs.size();
    report.stepSeconds = stepSeconds;
    report.warpIgnored = std::abs (page.warp) > 1.0e-6;

    const double bpm = (page.tempoBpm > 1.0) ? page.tempoBpm : 120.0;
    const int ticksPerQuarter = 480;
    out.setTicksPerQuarterNote (ticksPerQuarter);

    auto toTicks = [bpm] (double seconds)
    {
        return (juce::int64) std::llround (seconds * bpm / 60.0 * 480.0);
    };

    // The conductor track: the page's tempo (or the 120 BPM default) and 4/4.
    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent (
                            juce::roundToInt (60000000.0 / bpm)), 0.0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    out.addTrack (conductor);

    const double step = (stepSeconds > 0.0 && std::isfinite (stepSeconds))
                            ? stepSeconds : 0.125;

    struct Note { double start = 0.0, end = 0.0; int note = 0; int velocity = 0; };

    for (const auto& arc : page.arcs)
    {
        // Live is a performance source for the scheduler; it is not score
        // material and has no fixed pitch to export.
        if (arc.mode == 2) { ++report.skippedLive; continue; }
        if (arc.points.size() < 2) { ++report.skippedEmpty; continue; }

        const auto& pts = arc.points;

        auto segmentFor = [&pts] (double t) -> size_t
        {
            size_t i = 0;
            while (i + 1 < pts.size() && pts[i + 1].t <= t) ++i;
            return i;
        };

        // The pitch is read linearly in log2(Hz) between the surrounding
        // points, which is how the score's y axis and the engine treat it.
        auto pitchAt = [&pts, &segmentFor] (double t)
        {
            const size_t i = segmentFor (t);
            if (i + 1 >= pts.size()) return pts.back().freq;
            const auto& a = pts[i];
            const auto& b = pts[i + 1];
            const double span = b.t - a.t;
            if (! (span > 0.0)) return a.freq;
            const double u = std::clamp ((t - a.t) / span, 0.0, 1.0);
            const double l0 = std::log2 (a.freq);
            const double l1 = std::log2 (b.freq);
            return std::exp2 (l0 + u * (l1 - l0));
        };
        auto pressureAt = [&pts, &segmentFor] (double t)
        {
            const size_t i = segmentFor (t);
            if (i + 1 >= pts.size()) return (double) pts.back().i;
            const auto& a = pts[i];
            const auto& b = pts[i + 1];
            const double span = b.t - a.t;
            if (! (span > 0.0)) return (double) a.i;
            const double u = std::clamp ((t - a.t) / span, 0.0, 1.0);
            return (double) a.i + u * ((double) b.i - (double) a.i);
        };

        std::vector<Note> notes;

        for (size_t p = 0; p + 1 < pts.size(); ++p)
        {
            const double segStart = pts[p].t;
            const double segEnd = pts[p + 1].t;
            if (! (segEnd > segStart)) continue;

            for (double t = segStart; t < segEnd - 1.0e-9; t += step)
            {
                const double end = std::min (t + step, segEnd);
                const double mid = 0.5 * (t + end);

                const double hz = pitchAt (mid);
                if (! (hz > 0.0) || ! std::isfinite (hz)) continue;

                int note = (int) std::llround (69.0 + 12.0 * std::log2 (hz / 440.0));
                ++report.quantisedSteps;
                if (note < 0) { note = 0; ++report.clampedPitches; }
                else if (note > 127) { note = 127; ++report.clampedPitches; }

                const double pressure = std::clamp (pressureAt (mid), 0.0, 1.0);
                const int velocity = std::clamp (
                    (int) std::lround (127.0
                                       * std::clamp ((double) arc.intensity, 0.0, 1.0)
                                       * pressure),
                    1, 127);

                // A continuous line that stays on one semitone is one held
                // note, not a run of identical attacks.
                if (! notes.empty() && notes.back().note == note
                    && notes.back().velocity == velocity
                    && std::abs (notes.back().end - t) < 1.0e-9)
                {
                    notes.back().end = end;
                }
                else
                {
                    notes.push_back (Note{ t, end, note, velocity });
                }
            }
        }

        if (notes.empty()) { ++report.skippedEmpty; continue; }

        juce::MidiMessageSequence track;
        // Meta type 0x03 is the track name.
        track.addEvent (juce::MidiMessage::textMetaEvent (
                            0x03, "Arc " + juce::String (arc.id) + " ("
                            + (arc.mode == 0 ? "Osc"
                               : arc.mode == 1 ? "Sample" : "PM")
                            + ")"), 0.0);
        // The timbre is not represented; program 0 is a neutral place-holder.
        track.addEvent (juce::MidiMessage::programChange (1, 0), 0.0);

        int written = 0;
        for (const auto& n : notes)
        {
            const juce::int64 on = toTicks (n.start);
            const juce::int64 off = toTicks (n.end);
            if (off <= on) continue;

            // Insertion order keeps a note-off before the next note-on when
            // two notes abut on the same tick.
            track.addEvent (juce::MidiMessage::noteOn (1, n.note, (juce::uint8) n.velocity),
                            (double) on);
            track.addEvent (juce::MidiMessage::noteOff (1, n.note), (double) off);
            ++written;
        }

        if (written == 0) { ++report.skippedEmpty; continue; }

        out.addTrack (track);
        ++report.tracks;
        report.notes += written;
    }

    return report.tracks > 0;
}

void MainComponent::exportMidiWithDialog()
{
    juce::Component::SafePointer<MainComponent> sp (this);

    upic::file_picker::saveFile ("Export the page as a MIDI file",
                                 upic::paths::documentsDirectory(),
                                 "*.mid",
        [sp] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            // Capture the page under the lock; the job never touches the
            // component's model again.
            upic::Page page;
            {
                const juce::ScopedLock l (sp->dataLock);
                page = sp->curPage();
            }

            sp->startJob ("Writing the MIDI file",
                [page, url] (Job& job)
                {
                    juce::MidiFile file;
                    MidiExportReport report;
                    if (! buildMidiFile (page, 0.125, file, report))
                    {
                        job.ok = false;
                        job.message = "MIDI export: " + report.summary();
                        return;
                    }

                    juce::MemoryOutputStream bytes;
                    if (! file.writeTo (bytes))
                    {
                        job.ok = false;
                        job.message = "MIDI export: the file could not be built";
                        return;
                    }

                    juce::String error;
                    if (! upic::writePickedBytes (url, bytes.getData(),
                                                  bytes.getDataSize(), error))
                    {
                        job.ok = false;
                        job.message = "MIDI export: " + error;
                        return;
                    }

                    job.ok = true;
                    job.message = "Exported " + upic::pickedFileName (url)
                                  + ": " + report.summary();
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

