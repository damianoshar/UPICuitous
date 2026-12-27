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
// The score exports: MIDI and MusicXML.
//
// Arcs are continuous pitch contours; both file formats are discrete notes, so
// this is a projection with a report (see ExportReport in the header for the
// issue matrix). The projection is shared and pure: the self-test builds both
// files in memory and inspects them.
//==============================================================================
juce::String MainComponent::ExportReport::summary() const
{
    if (lines == 0)
        return "no playable arc on this page (Live arcs and empty contours are "
               "not exported)";

    juce::String s;
    s << lines << " line(s), " << notes << " note(s) on a "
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

bool MainComponent::projectPageToLines (const upic::Page& page, double stepSeconds,
                                        std::vector<ExportLine>& lines,
                                        ExportReport& report)
{
    lines.clear();
    report = ExportReport();
    report.arcs = (int) page.arcs.size();
    report.stepSeconds = stepSeconds;
    report.warpIgnored = std::abs (page.warp) > 1.0e-6;

    const double step = (stepSeconds > 0.0 && std::isfinite (stepSeconds))
                            ? stepSeconds : 0.125;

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

        ExportLine line;
        line.arcId = arc.id;
        line.mode = arc.mode;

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
                if (! line.notes.empty() && line.notes.back().pitch == note
                    && line.notes.back().velocity == velocity
                    && std::abs (line.notes.back().end - t) < 1.0e-9)
                {
                    line.notes.back().end = end;
                }
                else
                {
                    line.notes.push_back (ExportNote{ t, end, note, velocity });
                }
            }
        }

        if (line.notes.empty()) { ++report.skippedEmpty; continue; }

        report.notes += (int) line.notes.size();
        lines.push_back (std::move (line));
        ++report.lines;
    }

    return ! lines.empty();
}

bool MainComponent::buildMidiFile (const upic::Page& page, double stepSeconds,
                                   juce::MidiFile& out, ExportReport& report)
{
    std::vector<ExportLine> lines;
    if (! projectPageToLines (page, stepSeconds, lines, report))
        return false;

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

    for (const auto& line : lines)
    {
        juce::MidiMessageSequence track;
        // Meta type 0x03 is the track name.
        track.addEvent (juce::MidiMessage::textMetaEvent (
                            0x03, "Arc " + juce::String (line.arcId) + " ("
                            + (line.mode == 0 ? "Osc"
                               : line.mode == 1 ? "Sample" : "PM")
                            + ")"), 0.0);
        // The timbre is not represented; program 0 is a neutral place-holder.
        track.addEvent (juce::MidiMessage::programChange (1, 0), 0.0);

        int written = 0;
        for (const auto& n : line.notes)
        {
            const juce::int64 on = toTicks (n.start);
            const juce::int64 off = toTicks (n.end);
            if (off <= on) continue;

            // Insertion order keeps a note-off before the next note-on when
            // two notes abut on the same tick.
            track.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity),
                            (double) on);
            track.addEvent (juce::MidiMessage::noteOff (1, n.pitch), (double) off);
            ++written;
        }

        if (written == 0) continue;
        out.addTrack (track);
    }

    return out.getNumTracks() > 1;   // the conductor is always there
}

namespace {

const char* musicXmlType (int divisions)
{
    return divisions == 1920 ? "whole"
         : divisions == 960  ? "half"
         : divisions == 480  ? "quarter"
         : divisions == 240  ? "eighth"
         : divisions == 120  ? "16th"
         : divisions == 60   ? "32nd"
         : nullptr;
}

void musicXmlPitch (int pitch, juce::String& step, int& alter, int& octave)
{
    static const char* const steps[12] =
        { "C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B" };
    static const int alters[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };

    const int pc = ((pitch % 12) + 12) % 12;
    step = steps[pc];
    alter = alters[pc];
    octave = pitch / 12 - 1;
}

void musicXmlRest (juce::XmlElement& measure, int duration)
{
    auto* note = measure.createNewChildElement ("note");
    note->createNewChildElement ("rest");
    note->createNewChildElement ("duration")->addTextElement (juce::String (duration));
    note->createNewChildElement ("voice")->addTextElement ("1");
    if (const char* type = musicXmlType (duration))
        note->createNewChildElement ("type")->addTextElement (type);
}

void musicXmlNote (juce::XmlElement& measure, int pitch, int duration,
                   bool tieStart, bool tieStop)
{
    auto* note = measure.createNewChildElement ("note");

    juce::String step;
    int alter = 0, octave = 0;
    musicXmlPitch (pitch, step, alter, octave);

    auto* p = note->createNewChildElement ("pitch");
    p->createNewChildElement ("step")->addTextElement (step);
    if (alter != 0)
        p->createNewChildElement ("alter")->addTextElement (juce::String (alter));
    p->createNewChildElement ("octave")->addTextElement (juce::String (octave));

    note->createNewChildElement ("duration")->addTextElement (juce::String (duration));

    if (tieStop)
        note->createNewChildElement ("tie")->setAttribute ("type", "stop");
    if (tieStart)
        note->createNewChildElement ("tie")->setAttribute ("type", "start");

    note->createNewChildElement ("voice")->addTextElement ("1");
    if (const char* type = musicXmlType (duration))
        note->createNewChildElement ("type")->addTextElement (type);

    if (tieStart || tieStop)
    {
        auto* notations = note->createNewChildElement ("notations");
        if (tieStop)
            notations->createNewChildElement ("tied")->setAttribute ("type", "stop");
        if (tieStart)
            notations->createNewChildElement ("tied")->setAttribute ("type", "start");
    }
}

// One measure of one part: the notes clipped to [mStart, mEnd) in order, the
// gaps as rests, and the bar filled. A note that crosses the bar line is
// split and tied (the caller sees tieStop/tieStart from the note's own span).
void musicXmlMeasure (juce::XmlElement& measure,
                      const std::vector<MainComponent::ExportNote>& notes,
                      double mStart, double mEnd, double divisionsPerSecond,
                      int barDivisions)
{
    auto divisionsFrom = [divisionsPerSecond] (double seconds)
    {
        return (int) std::llround (seconds * divisionsPerSecond);
    };

    int cursor = 0;
    for (const auto& n : notes)
    {
        if (n.end <= mStart + 1.0e-9 || n.start >= mEnd - 1.0e-9)
            continue;

        const double from = std::max (n.start, mStart);
        const double to = std::min (n.end, mEnd);
        const int startDiv = divisionsFrom (from - mStart);
        const int endDiv = divisionsFrom (to - mStart);
        if (endDiv <= cursor) continue;

        if (startDiv > cursor)
        {
            musicXmlRest (measure, startDiv - cursor);
            cursor = startDiv;
        }

        const int duration = endDiv - cursor;
        if (duration > 0)
        {
            musicXmlNote (measure, n.pitch, duration,
                          n.end > mEnd + 1.0e-9,      // continues into the next bar
                          n.start < mStart - 1.0e-9); // started in the previous bar
            cursor = endDiv;
        }
    }

    if (cursor < barDivisions)
        musicXmlRest (measure, barDivisions - cursor);
}

} // namespace

bool MainComponent::buildMusicXmlFile (const upic::Page& page, double stepSeconds,
                                       juce::XmlElement& out, ExportReport& report)
{
    std::vector<ExportLine> lines;
    if (! projectPageToLines (page, stepSeconds, lines, report))
        return false;

    const double bpm = (page.tempoBpm > 1.0) ? page.tempoBpm : 120.0;
    const int divisions = 480;
    const double divisionsPerSecond = bpm / 60.0 * divisions;
    const int barDivisions = 4 * divisions;   // 4/4

    double endSeconds = 0.0;
    for (const auto& line : lines)
        for (const auto& n : line.notes)
            endSeconds = std::max (endSeconds, n.end);

    const int endDivisions = (int) std::ceil (endSeconds * divisionsPerSecond);
    const int measureCount = std::max (1, (endDivisions + barDivisions - 1) / barDivisions);

    out.deleteAllChildElements();
    out.removeAllAttributes();
    out.setTagName ("score-partwise");
    out.setAttribute ("version", "4.0");

    auto* partList = out.createNewChildElement ("part-list");
    for (size_t i = 0; i < lines.size(); ++i)
    {
        auto* scorePart = partList->createNewChildElement ("score-part");
        scorePart->setAttribute ("id", "P" + juce::String ((int) i + 1));
        scorePart->createNewChildElement ("part-name")->addTextElement (
            "Arc " + juce::String (lines[i].arcId));
    }

    for (size_t i = 0; i < lines.size(); ++i)
    {
        auto* part = out.createNewChildElement ("part");
        part->setAttribute ("id", "P" + juce::String ((int) i + 1));

        const auto& line = lines[i];

        for (int m = 0; m < measureCount; ++m)
        {
            auto* measure = part->createNewChildElement ("measure");
            measure->setAttribute ("number", juce::String (m + 1));

            if (m == 0)
            {
                auto* attributes = measure->createNewChildElement ("attributes");
                attributes->createNewChildElement ("divisions")
                    ->addTextElement (juce::String (divisions));

                auto* time = attributes->createNewChildElement ("time");
                time->createNewChildElement ("beats")->addTextElement ("4");
                time->createNewChildElement ("beat-type")->addTextElement ("4");

                auto* clef = attributes->createNewChildElement ("clef");
                clef->createNewChildElement ("sign")->addTextElement ("G");
                clef->createNewChildElement ("line")->addTextElement ("2");

                auto* sound = measure->createNewChildElement ("sound");
                sound->setAttribute ("tempo", bpm);
            }

            const double mStart = (double) (m * barDivisions) / divisionsPerSecond;
            const double mEnd = (double) ((m + 1) * barDivisions) / divisionsPerSecond;

            musicXmlMeasure (*measure, line.notes, mStart, mEnd,
                             divisionsPerSecond, barDivisions);
        }
    }

    return true;
}

juce::String MainComponent::musicXmlText (const juce::XmlElement& score)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 "
           "Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
           + score.toString (juce::XmlElement::TextFormat().withoutHeader())
           + "\n";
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
                    ExportReport report;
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

void MainComponent::exportMusicXmlWithDialog()
{
    juce::Component::SafePointer<MainComponent> sp (this);

    upic::file_picker::saveFile ("Export the page as a MusicXML file",
                                 upic::paths::documentsDirectory(),
                                 "*.musicxml",
        [sp] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            upic::Page page;
            {
                const juce::ScopedLock l (sp->dataLock);
                page = sp->curPage();
            }

            sp->startJob ("Writing the MusicXML file",
                [page, url] (Job& job)
                {
                    juce::XmlElement score ("score-partwise");
                    ExportReport report;
                    if (! buildMusicXmlFile (page, 0.125, score, report))
                    {
                        job.ok = false;
                        job.message = "MusicXML export: " + report.summary();
                        return;
                    }

                    const auto text = musicXmlText (score);
                    juce::String error;
                    if (! upic::writePickedBytes (url, text.toRawUTF8(),
                                                  (size_t) text.getNumBytesAsUTF8(),
                                                  error))
                    {
                        job.ok = false;
                        job.message = "MusicXML export: " + error;
                        return;
                    }

                    job.ok = true;
                    job.message = "Exported " + upic::pickedFileName (url)
                                  + ": " + report.summary();
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

//==============================================================================
// The export inspector: the same projection, shown before anything is written.
//==============================================================================
juce::String MainComponent::exportInspectorText (const upic::Page& page,
                                                 double stepSeconds,
                                                 const std::vector<ExportLine>& lines,
                                                 const ExportReport& report)
{
    juce::String s;
    s << "Page: " << report.arcs << " arc(s), "
      << juce::String ((page.tempoBpm > 1.0) ? page.tempoBpm : 120.0, 1) << " BPM, "
      << juce::String (stepSeconds, 3) << " s pitch grid\n";

    if (lines.empty())
        s << "No playable arc: Live arcs are a performance source, and an arc "
             "needs at least two points.\n";
    else
        s << report.lines << " line(s), " << report.notes << " note(s) to export\n";

    for (const auto& line : lines)
    {
        double from = 0.0, to = 0.0;
        if (! line.notes.empty())
        {
            from = line.notes.front().start;
            to = line.notes.back().end;
        }

        s << "  Arc " << line.arcId << " ("
          << (line.mode == 0 ? "Osc" : line.mode == 1 ? "Sample" : "PM")
          << "): " << (int) line.notes.size() << " note(s), "
          << juce::String (from, 3) << "-" << juce::String (to, 3) << " s\n";
    }

    if (report.skippedLive > 0 || report.skippedEmpty > 0)
        s << "Skipped: " << report.skippedLive << " Live arc(s), "
          << report.skippedEmpty << " empty arc(s)\n";

    if (report.clampedPitches > 0)
        s << "Clamped: " << report.clampedPitches << " of "
          << report.quantisedSteps << " step(s) to MIDI 0-127\n";

    if (report.warpIgnored)
        s << "Time: score time; the page's audio warp is not represented\n";

    s << "\nWhat the files cannot say:\n"
         "- pitch is rounded to the nearest semitone\n"
         "- a glide becomes a run of notes on the grid\n"
         "- the envelope, wavetable, PM and modulators are not written\n"
         "- Live arcs are not written (a performance source)\n"
         "- a warped page's audio timing is not written\n"
         "- MIDI: one track per arc, program 0; MusicXML: one part per arc, 4/4\n";
    return s;
}

void MainComponent::showExportInspector()
{
    upic::Page page;
    {
        const juce::ScopedLock l (dataLock);
        page = curPage();
    }

    const double step = 0.125;
    std::vector<ExportLine> lines;
    ExportReport report;
    projectPageToLines (page, step, lines, report);

    auto* window = new juce::AlertWindow ("Export issues", "",
                                          juce::MessageBoxIconType::NoIcon);
    window->addTextBlock (exportInspectorText (page, step, lines, report));
    window->addButton ("Export MIDI...", 1);
    window->addButton ("Export MusicXML...", 2);
    window->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> sp (this);
    window->enterModalState (true,
        juce::ModalCallbackFunction::create ([sp] (int result)
        {
            if (sp == nullptr)
                return;

            if (result == 1) sp->exportMidiWithDialog();
            else if (result == 2) sp->exportMusicXmlWithDialog();
        }), true);
}

//==============================================================================
// U12: the hard copy - the page as drawn, and its listing, on one sheet.
//==============================================================================
juce::Image MainComponent::scoreSheetImage (const upic::Page& page,
                                           const juce::Image& pageDrawing)
{
    // A4 portrait at 150 dpi. The drawing sits in the upper band as it was
    // drawn - the machine's imager copied the screen, dark and all - and the
    // listing is typeset under it in the tablet's own columns.
    constexpr int w = 1240, h = 1754, margin = 78;

    juce::Image sheet (juce::Image::ARGB, w, h, true);
    juce::Graphics g (sheet);
    g.fillAll (juce::Colours::white);
    g.setColour (juce::Colours::black);

    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText ("The page as drawn", margin, margin, w - 2 * margin, 34,
                juce::Justification::left);

    g.setFont (juce::Font (juce::FontOptions (15.0f)));
    g.drawText (juce::String (page.durationSec, 2) + " s    "
                + juce::String ((page.tempoBpm > 1.0) ? page.tempoBpm : 120.0, 1) + " BPM    "
                + juce::String ((int) page.arcs.size()) + " arc(s)    "
                + juce::String (page.pitchLo, 1) + " - " + juce::String (page.pitchHi, 1) + " Hz",
                margin, margin + 38, w - 2 * margin, 22, juce::Justification::left);

    const int bandTop = margin + 74;
    const int bandH = juce::jmax (60, (int) (h * 0.50) - bandTop);
    int listTop = bandTop + bandH + 34;
    if (pageDrawing.getWidth() > 0 && pageDrawing.getHeight() > 0)
    {
        const double scale = juce::jmin ((double) (w - 2 * margin) / (double) pageDrawing.getWidth(),
                                         (double) bandH / (double) pageDrawing.getHeight());
        const int dw = juce::jmax (1, (int) std::lround (pageDrawing.getWidth() * scale));
        const int dh = juce::jmax (1, (int) std::lround (pageDrawing.getHeight() * scale));
        const juce::Rectangle<int> bounds ((w - dw) / 2, bandTop, dw, dh);
        g.setColour (juce::Colour (0xff191922));
        g.fillRect (bounds);
        g.drawImage (pageDrawing, bounds.toFloat(),
                     juce::RectanglePlacement::stretchToFit);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRect (bounds, 1);
        g.setColour (juce::Colours::black);
        // The listing follows the drawing, not the band the drawing was allowed
        // to take. A wide page fills the band's width and a third of its
        // height, and the white between them reads, on paper, as a sheet that
        // stopped early.
        listTop = bounds.getBottom() + 34;
    }
    g.setFont (juce::Font (juce::FontOptions ("Courier New", "", 17.0f)));
    g.drawMultiLineText (upic::arcListing (page), margin, listTop + 18,
                         (float) (w - 2 * margin));

    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.drawText ("UPICuitous - the page's arcs in the machine's own columns "
                "(Arc / Env / Int / X0 / Y0 / Canal)",
                margin, h - margin - 20, w - 2 * margin, 20,
                juce::Justification::left);
    return sheet;
}

void MainComponent::showScoreListing()
{
    upic::Page page;
    {
        const juce::ScopedLock l (dataLock);
        page = curPage();
    }

    auto* window = new juce::AlertWindow ("The page listing", "",
                                          juce::MessageBoxIconType::NoIcon);
    window->addTextBlock (upic::arcListing (page));
    window->addButton ("Print the sheet...", 1);
    window->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> sp (this);
    window->enterModalState (true,
        juce::ModalCallbackFunction::create ([sp] (int result)
        {
            if (sp != nullptr && result == 1)
                sp->printScoreWithDialog();
        }), true);
}

void MainComponent::printScoreWithDialog()
{
    upic::Page page;
    {
        const juce::ScopedLock l (dataLock);
        page = curPage();
    }

    // Photographed here, on the message thread: the canvas is the drawing, and
    // nothing else paints it. The encode is cheap enough to do here too, so the
    // job only moves bytes.
    const juce::Image sheet = scoreSheetImage (page,
                                               score.createComponentSnapshot (score.getLocalBounds()));
    saveSheetImage (sheet, "Save the page as a sheet to print",
                    juce::String ((int) page.arcs.size()) + " arc(s) listed");
}

void MainComponent::saveSheetImage (const juce::Image& sheet, const juce::String& pickerTitle,
                                    const juce::String& writtenLine)
{
    // The encode is cheap enough to do on the message thread, so the job only
    // moves bytes. JUCE 8 has no printing API: the sheet is a PNG the user
    // sends to any printer from there.
    juce::MemoryBlock bytes;
    juce::MemoryOutputStream encoded (bytes, false);
    juce::PNGImageFormat png;
    if (! png.writeImageToStream (sheet, encoded))
    {
        flash ("The sheet could not be encoded as an image.");
        return;
    }
    const size_t length = bytes.getSize();

    juce::Component::SafePointer<MainComponent> sp (this);
    upic::file_picker::saveFile (pickerTitle,
                                 upic::paths::documentsDirectory(), "*.png",
        [sp, bytes, length, writtenLine] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            sp->startJob ("Writing the sheet",
                [bytes, length, url, writtenLine] (Job& job)
                {
                    juce::String error;
                    if (! upic::writePickedBytes (url, bytes.getData(), length, error))
                    {
                        job.ok = false;
                        job.message = "The sheet: " + error;
                        return;
                    }
                    job.ok = true;
                    job.message = "Sheet written: " + upic::pickedFileName (url)
                                + " - " + writtenLine;
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

//==============================================================================
// U12: the banks on a sheet - the tables the page's arcs are labelled with.
//==============================================================================
juce::Image MainComponent::bankSheetImage (const std::vector<upic::Waveform>& waves,
                                          const std::vector<upic::Envelope>& envs)
{
    // The same A4 and the same margins as the page sheet, so the two are one
    // booklet. Cells sit three across. The traces are ink, not the screen's
    // colours, because a workshop prints in black and white; each caption
    // carries the item's own colour as a chip so the paper keys to the screen.
    constexpr int w = 1240, h = 1754, margin = 78;
    constexpr int cols = 3, gap = 22;
    constexpr int cellW = (w - 2 * margin - gap * (cols - 1)) / cols;
    constexpr int plotH = 118, cellH = plotH + 44;
    const int footerTop = h - margin - 26;

    juce::Image sheet (juce::Image::ARGB, w, h, true);
    juce::Graphics g (sheet);
    g.fillAll (juce::Colours::white);
    g.setColour (juce::Colours::black);

    int y = margin;
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText ("The banks", margin, y, w - 2 * margin, 34, juce::Justification::left);
    y += 40;
    g.setFont (juce::Font (juce::FontOptions (15.0f)));
    g.drawText (juce::String ((int) waves.size()) + " waveform(s)    "
                + juce::String ((int) envs.size()) + " envelope(s)    "
                + "the tables the page's arcs are labelled with",
                margin, y, w - 2 * margin, 22, juce::Justification::left);
    y += 40;

    // A cell's furniture: the frame, the colour chip, the two caption lines.
    // The plot rectangle comes back, because the two banks trace differently
    // (a cycle about a centre line, an envelope above a floor).
    const auto cell = [&g, cellW, plotH] (int x, int top, const juce::String& name,
                                          const juce::String& sub, const juce::Colour& chip)
    {
        const juce::Rectangle<int> box (x, top, cellW, plotH);
        // Paper ruled in the sheet's own black, just paler: a bank cell is a
        // rule and a trace, not a panel.
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.drawRect (box, 1);

        g.setColour (chip);
        g.fillRoundedRectangle ((float) x, (float) (top + plotH + 5), 13.0f, 13.0f, 2.0f);
        g.setColour (juce::Colours::black);
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText (name, x + 20, top + plotH + 1, cellW - 20, 20, juce::Justification::left);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText (sub, x, top + plotH + 22, cellW, 18, juce::Justification::left);
        return box;
    };

    const auto heading = [&g, margin, w] (int top, const juce::String& text)
    {
        g.setColour (juce::Colours::black);
        g.setFont (juce::Font (juce::FontOptions (19.0f, juce::Font::bold)));
        g.drawText (text, margin, top, w - 2 * margin, 26, juce::Justification::left);
        return top + 34;
    };

    int omitted = 0;

    y = heading (y, "Waveforms - one cycle");
    for (size_t i = 0; i < waves.size(); ++i)
    {
        const int x = margin + (int) (i % cols) * (cellW + gap);
        const int top = y + (int) (i / cols) * (cellH + gap);
        if (top + cellH > footerTop) { omitted += (int) (waves.size () - i); break; }

        const auto& wf = waves[i];
        const int n = (int) wf.samples.size();
        const auto box = cell (x, top, "#" + juce::String (wf.id) + "  " + wf.name,
                               juce::String (n) + " samples", wf.colour);

        if (n >= 2)
        {
            g.setColour (juce::Colours::black.withAlpha (0.20f));
            g.drawHorizontalLine (box.getCentreY(), (float) box.getX(), (float) box.getRight());

            const double half = 0.5 * (box.getHeight() - 8.0);
            const int steps = juce::jmax (2, box.getWidth ());
            juce::Path p;
            for (int px = 0; px < steps; ++px)
            {
                const int idx = (int) ((long long) px * (n - 1) / (steps - 1));
                const float v = juce::jlimit (-1.0f, 1.0f, wf.samples[(size_t) idx]);
                const float py = (float) box.getCentreY() - (float) half * v;
                if (px == 0) p.startNewSubPath ((float) box.getX(), py);
                else p.lineTo ((float) box.getX() + (float) px, py);
            }
            g.setColour (juce::Colour (0xff22252b));
            g.strokePath (p, juce::PathStrokeType (1.5f));
        }
    }
    const int waveRows = (int) ((waves.size () + cols - 1) / cols);
    y += waveRows * (cellH + gap) + 8;

    // A heading with no room under it would print over the footer, so the
    // section is dropped whole and its items join the count in the foot.
    if (y + 34 > footerTop) { omitted += (int) envs.size(); }
    else y = heading (y, "Envelopes - over the arc's life");
    for (size_t i = 0; i < envs.size(); ++i)
    {
        const int x = margin + (int) (i % cols) * (cellW + gap);
        const int top = y + (int) (i / cols) * (cellH + gap);
        if (top + cellH > footerTop)
        {
            omitted += (int) (envs.size () - i);
            break;
        }

        const auto& en = envs[i];
        const auto box = cell (x, top, "#" + juce::String (en.id) + "  " + en.name,
                               juce::String ((int) en.points.size ()) + " point(s)", en.colour);

        const double usable = box.getHeight () - 10.0;
        const int steps = juce::jmax (2, box.getWidth ());
        juce::Path p;
        for (int px = 0; px < steps; ++px)
        {
            const float t = (float) px / (float) (steps - 1);
            const float v = juce::jlimit (0.0f, 1.0f, en.valueAt (t));
            const float px2 = (float) box.getX() + t * (float) (box.getWidth () - 1);
            const float py = (float) box.getBottom () - 5.0f - (float) usable * v;
            if (px == 0) p.startNewSubPath (px2, py);
            else p.lineTo (px2, py);
        }
        g.setColour (juce::Colour (0xff22252b));
        g.strokePath (p, juce::PathStrokeType (1.5f));
        for (const auto& pt : en.points)
        {
            const float v = juce::jlimit (0.0f, 1.0f, pt.y);
            const float cx = (float) box.getX() + pt.x * (float) (box.getWidth () - 1);
            const float cy = (float) box.getBottom () - 5.0f - (float) usable * v;
            g.setColour (juce::Colours::white);
            g.fillEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
            g.setColour (juce::Colour (0xff22252b));
            g.drawEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f, 1.0f);
        }
    }

    // The pen is still the trace's ink after the last cell, and a footline is
    // type, not drawing: it goes back to the sheet's black.
    g.setColour (juce::Colours::black);
    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.drawText (omitted > 0
                    ? "UPICuitous - the banks, one cycle and one curve each. "
                      + juce::String (omitted) + " item(s) did not fit this sheet."
                    : "UPICuitous - the banks, one cycle and one curve each.",
                margin, footerTop, w - 2 * margin, 20, juce::Justification::left);
    return sheet;
}

void MainComponent::printBankSheet()
{
    std::vector<upic::Waveform> waves;
    std::vector<upic::Envelope> envs;
    {
        const juce::ScopedLock l (dataLock);
        waves = waveforms;
        envs = envelopes;
    }
    saveSheetImage (bankSheetImage (waves, envs), "Save the banks as a sheet to print",
                    juce::String ((int) waves.size ()) + " waveform(s), "
                    + juce::String ((int) envs.size ()) + " envelope(s)");
}
