#include "MainComponent.h"
#include "ApplicationAudio.h"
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
    m.masterGain = applicationAudio->masterGain.load();
    m.samplePitchMode = applicationAudio->engine.getSamplePitchMode();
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
        // Meta type 0x03 is the track name. The material is read from the
        // edge that names the tab, so a track cannot be called something the
        // interface no longer uses.
        track.addEvent (juce::MidiMessage::textMetaEvent (
                            0x03, "Arc " + juce::String (line.arcId) + " ("
                            + juce::String (upic::material_inspector::describe (line.mode).name)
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
                    juce::XmlElement xmlScore ("score-partwise");
                    ExportReport report;
                    if (! buildMusicXmlFile (page, 0.125, xmlScore, report))
                    {
                        job.ok = false;
                        job.message = "MusicXML export: " + report.summary();
                        return;
                    }

                    const auto text = musicXmlText (xmlScore);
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

        // The same name the tab shows, so the inspector, the MIDI track and
        // the strip cannot disagree about what a line is.
        s << "  Arc " << line.arcId << " ("
          << upic::material_inspector::describe (line.mode).name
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
namespace
{
    // U12b: the sheet's own furniture, shared by every sheet of a run. A4
    // portrait at 150 dpi, the same margins the single sheet used.
    constexpr int kSheetW = 1240, kSheetH = 1754, kSheetMargin = 78;
    constexpr int kSheetBandW = kSheetW - 2 * kSheetMargin;
    constexpr int kSheetBandTop = kSheetMargin + 74;
    constexpr int kSheetBandH = juce::jmax (60, (int) (kSheetH * 0.50) - kSheetBandTop);
    constexpr int kSheetFooterTop = kSheetH - kSheetMargin - 26;

    juce::Image beginSheet()
    {
        juce::Image img (juce::Image::ARGB, kSheetW, kSheetH, true);
        juce::Graphics g (img);
        g.fillAll (juce::Colours::white);
        return img;
    }

    // The same paper again. Dropping a sheet does not give its eight megabytes
    // back to the process - the debug heap keeps the block hot and the run's
    // memory ceiling is a high-water mark, not a live total - so a run that
    // allocated one sheet per page moved that mark by the number of pages. One
    // reused sheet makes the mark flat, which is what a booklet is made of.
    void clearSheet (juce::Image& img)
    {
        juce::Graphics g (img);
        g.fillAll (juce::Colours::white);
    }

    // The foot says which sheet this is, so a stack on the desk can be put
    // back in order. A one-sheet run keeps the sentence it always had.
    void footSheet (juce::Graphics& g, const juce::String& note, int sheetno, int sheetTotal)
    {
        g.setColour (juce::Colours::black);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText (note + (sheetTotal > 1
                                ? "  -  sheet " + juce::String (sheetno) + " of "
                                      + juce::String (sheetTotal)
                                : juce::String ()),
                    kSheetMargin, kSheetFooterTop, kSheetBandW, 20, juce::Justification::left);
    }

    // ---------------------------------------------------------- U12d: the PDF
    //
    // JUCE 8 has no PDF writer to go through, so the booklet's container is
    // written here: a catalog, a page tree, and one RGB image per sheet the run
    // painted. The image is carried losslessly because a sheet is a drawing -
    // hairlines, flat chips, type - and a lossy codec rings a halo around every
    // one of them at print size. The filter is RunLengthDecode, which needs no
    // codec from outside this file. Its codes count bytes, not pixels: 0..127
    // copies the next code+1 bytes as they stand, 129..255 repeats the next byte
    // 257-code times, and 128 ends the data. White paper is three equal bytes to
    // the pixel, so a sheet of it costs about two bytes per 128 it covers.

    size_t countEqualBytes (const juce::uint8* src, size_t n, size_t at, size_t cap)
    {
        size_t k = 1;
        while (k < cap && at + k < n && src [at + k] == src [at]) ++k;
        return k;
    }

    // Below this a repeat costs two code bytes to save fewer than five, and a
    // literal would have carried the same bytes inside a run already open.
    constexpr size_t kMinRepeat = 5;

    void appendRunLength (const juce::uint8* src, size_t n, juce::MemoryBlock& out)
    {
        for (size_t i = 0; i < n;)
        {
            const size_t rep = countEqualBytes (src, n, i, 128);
            if (rep >= kMinRepeat)
            {
                const juce::uint8 code = (juce::uint8) (257 - rep);
                out.append (&code, 1);
                out.append (src + i, 1);
                i += rep;
                continue;
            }

            // A literal runs up to the byte before wherever a repeat would earn
            // its own code, so the two kinds never disagree about a byte - and
            // the first byte always joins, because a long enough repeat starting
            // here was taken by the branch above.
            size_t lit = 0;
            while (lit < 128 && i + lit < n
                   && countEqualBytes (src, n, i + lit, kMinRepeat) < kMinRepeat)
                ++lit;

            const juce::uint8 code = (juce::uint8) (lit - 1);
            out.append (&code, 1);
            out.append (src + i, lit);
            i += lit;
        }
    }

    // The sheet's pixels as packed RGB, a row at a time. Encoding row by row is
    // what keeps the raster from needing a second home: at 150 dots to the inch
    // an A4 sheet is six and a half megabytes of pixels, and the booklet's
    // memory ceiling is already spent on the paper itself. A run that would
    // cross a row edge is cut in two, which costs a code byte a row and no more.
    void appendSheetRunLength (const juce::Image& sheet, juce::MemoryBlock& out)
    {
        std::vector<juce::uint8> row ((size_t) sheet.getWidth() * 3);

        for (int y = 0; y < sheet.getHeight(); ++y)
        {
            // The pixel is read through the image's own accessor rather than off
            // its row pointer, which is what keeps this from caring how JUCE
            // orders a pixel in memory. A sheet begins as white paper and every
            // mark on it is laid over that, so its pixels are opaque and the
            // colour's bytes are the ones a printer sees: nothing is composited
            // here, because the paper was composited when it was painted.
            for (int x = 0; x < sheet.getWidth(); ++x)
            {
                const juce::Colour c = sheet.getPixelAt (x, y);
                row [(size_t) x * 3] = c.getRed();
                row [(size_t) x * 3 + 1] = c.getGreen();
                row [(size_t) x * 3 + 2] = c.getBlue();
            }
            appendRunLength (row.data(), row.size(), out);
        }

        const juce::uint8 eod = 128;
        out.append (&eod, 1);
    }

    // PDF syntax is ASCII, so a String's UTF-8 bytes are the file's bytes.
    void appendPdfText (juce::MemoryBlock& out, const juce::String& text)
    {
        out.append (text.toRawUTF8(), text.getNumBytesAsUTF8());
    }

    // A literal string is the bytes between two parentheses: these three
    // characters need a backslash, and anything the app's own name could not
    // print has no business in the file's title.
    juce::String pdfLiteral (const juce::String& text)
    {
        juce::String out;
        for (const juce::juce_wchar c : text)
        {
            if (c == '\\' || c == '(' || c == ')') out += "\\";
            if (c >= 32 && c < 127) out += juce::String::charToString (c);
        }
        return out;
    }

    // The page's drawing cut into as many bands as the sheet's width needs.
    // One band means the drawing was never too wide, and it prints exactly as
    // it did before: fitted to the band, upscaled or not as the old rule chose.
    int bandCount (const juce::Image& drawing)
    {
        if (drawing.getWidth () <= 0 || drawing.getHeight () <= 0) return 1;
        return juce::jmax (1, (drawing.getWidth () + kSheetBandW - 1) / kSheetBandW);
    }

    // The listing as the sheet sees it: the machine's own rows, minus the empty
    // line its joining leaves at the end.
    juce::StringArray listingLines (const upic::Page& page)
    {
        juce::StringArray lines = juce::StringArray::fromTokens (upic::arcListing (page), "\n", "");
        while (! lines.isEmpty() && lines[lines.size() - 1].isEmpty ())
            lines.remove (lines.size() - 1);
        return lines;
    }

    // The run's arithmetic, settled before any pixels: how many bands the
    // drawing is cut into, the scale each band prints at, how many listing rows
    // each kind of sheet carries, and how many sheets the page needs. A plain
    // sheet spends its first two rows on the listing's own heads and their rule,
    // so its numbers stand under the same columns as the sheet before.
    // The painter reads this and the count reads this, so a sheet count cannot
    // disagree with the sheets it promises.
    struct SheetPace
    {
        int bands = 1;
        int sliceW = 0;
        double fit = 1.0;
        int lineH = 12;
        int listTopBand = kSheetBandTop + 8;   // under the band, or where it would be
        int linesOnBand = 0;
        int linesPlain = 1;
        int total = 1;
    };

    SheetPace paceSheet (const upic::Page&, const juce::Image& pageDrawing, int listLines)
    {
        SheetPace pace;
        const bool drawn = pageDrawing.getWidth () > 0 && pageDrawing.getHeight () > 0;
        pace.bands = bandCount (pageDrawing);
        pace.sliceW = drawn ? (pageDrawing.getWidth () + pace.bands - 1) / pace.bands : 0;
        pace.fit = ! drawn ? 1.0
                 : (pace.bands == 1
                      ? juce::jmin ((double) kSheetBandW / (double) pageDrawing.getWidth (),
                                    (double) kSheetBandH / (double) pageDrawing.getHeight ())
                      : juce::jmin (1.0, (double) kSheetBandH / (double) pageDrawing.getHeight ()));

        // The sheet's own font sets the row height; the paper left under the
        // band, over the foot, is what a sheet carries.
        const juce::Font listFont (juce::FontOptions ("Courier new", "", 17.0f));
        pace.lineH = juce::jmax (12, (int) std::ceil (listFont.getHeight ()));
        pace.listTopBand = drawn ? (int) std::lround (kSheetBandTop
                                        + pageDrawing.getHeight () * pace.fit) + 34
                                 : kSheetBandTop + 8;
        pace.linesOnBand = juce::jmax (0, (kSheetFooterTop - 12 - pace.listTopBand) / pace.lineH);
        pace.linesPlain  = juce::jmax (1, (kSheetFooterTop - 12 - kSheetBandTop) / pace.lineH - 2);

        int left = listLines - pace.linesOnBand * pace.bands;
        if (left < 0) left = 0;
        pace.total = pace.bands + (left > 0 ? (left + pace.linesPlain - 1) / pace.linesPlain : 0);
        return pace;
    }
}

void MainComponent::forEachScoreSheet (const upic::Page& page, const juce::Image& pageDrawing,
                                       const std::function<bool (const juce::Image&, int, int)>& onSheet)
{
    // The machine's imager copied the screen at its own size, so a page wider
    // than the sheet got more than one sheet. Shrinking it to fit was the
    // shortcut this row names as still open: a long page printed at a quarter
    // of its scale is a page whose steps cannot be read off the paper.
    //
    // One sheet of paper is painted, handed over, cleared and painted again, so
    // the run costs a sheet rather than a stack of them: a sheet is eight
    // megabytes of pixels and a page of ten bands would otherwise put eighty on
    // the desk at once, which is more than the app's whole memory budget. The
    // painter owns the sheet: a caller reads or encodes it inside the call, and
    // stops the run by returning false when it has what it came for.
    const juce::StringArray lines = listingLines (page);
    const SheetPace pace = paceSheet (page, pageDrawing, lines.size());
    const bool drawn = pageDrawing.getWidth () > 0 && pageDrawing.getHeight () > 0;
    const int bands = pace.bands;
    const int sliceW = pace.sliceW;
    const double fit = pace.fit;
    const int lineH = pace.lineH;
    const int sheetTotal = juce::jmax (1, pace.total);
    const juce::Font listFont (juce::FontOptions ("Courier new", "", 17.0f));

    int next = 0;   // the next listing line to place
    int index = 0;  // the sheet handed over so far, counted from one
    juce::Image sheet = beginSheet();
    for (int b = 0; b < juce::jmax (1, bands); ++b)
    {
        clearSheet (sheet);
        // The painter dies before the sheet goes out: a live Graphics means an
        // unflushed canvas, and a caller that reads or encodes the pixels it is
        // handed would see a blank sheet.
        {
            juce::Graphics g (sheet);
            g.setColour (juce::Colours::black);

            g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
            g.drawText (bands > 1
                            ? "The page as drawn - band " + juce::String (b + 1) + " of " + juce::String (bands)
                            : juce::String ("The page as drawn"),
                        kSheetMargin, kSheetMargin, kSheetBandW, 34, juce::Justification::left);

            // The sub-line says what this band holds: its own span of the page's
            // time, so a sheet on the desk can be placed in the piece.
            const double span = page.durationSec > 0.0 ? page.durationSec : 1.0;
            const double from = drawn ? span * (double) b / (double) bands : 0.0;
            const double to   = drawn ? span * (double) (b + 1) / (double) bands : span;
            g.setFont (juce::Font (juce::FontOptions (15.0f)));
            g.drawText (juce::String (from, 2) + " - " + juce::String (to, 2) + " s    "
                        + juce::String (page.durationSec, 2) + " s total    "
                        + juce::String ((page.tempoBpm > 1.0) ? page.tempoBpm : 120.0, 1) + " BPM    "
                        + juce::String ((int) page.arcs.size()) + " arc(s)    "
                        + juce::String (page.pitchLo, 1) + " - " + juce::String (page.pitchHi, 1) + " Hz",
                        kSheetMargin, kSheetMargin + 38, kSheetBandW, 22, juce::Justification::left);

            if (drawn)
            {
                const int sw = juce::jmin (sliceW, pageDrawing.getWidth () - b * sliceW);
                const int dw = juce::jmax (1, (int) std::lround (sw * fit));
                const int dh = juce::jmax (1, (int) std::lround (pageDrawing.getHeight () * fit));
                const juce::Rectangle<int> bounds ((kSheetW - dw) / 2, kSheetBandTop, dw, dh);
                g.setColour (juce::Colour (0xff191922));
                g.fillRect (bounds);
                // This JUCE's drawImage takes the source rectangle as four ints.
                g.drawImage (pageDrawing, bounds.getX(), bounds.getY(), dw, dh,
                             b * sliceW, 0, sw, pageDrawing.getHeight(), false);
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.drawRect (bounds, 1);
                g.setColour (juce::Colours::black);
            }

            // Every band sheet starts its report at the same height, so the rows
            // line up across the run; the count already decided how many fit.
            const int listTop = pace.listTopBand;
            const int canFit = pace.linesOnBand;
            g.setFont (listFont);
            for (int i = 0; i < canFit && next < lines.size(); ++i, ++next)
                g.drawText (lines[next], kSheetMargin, listTop + i * lineH, kSheetBandW, lineH,
                            juce::Justification::left);

            footSheet (g, "UPICuitous - the page's arcs in the machine's own columns "
                         "(Arc / Env / Int / X0 / Y0 / Canal)",
                       index + 1, sheetTotal);
            ++index;
        }
        if (! onSheet (sheet, index, sheetTotal)) return;
    }

    // What the bands could not carry goes on plain listing sheets, each with the
    // listing's own heads and rule again so a reader never has to look back for
    // the first page.
    while (next < lines.size())
    {
        clearSheet (sheet);
        {
            juce::Graphics g (sheet);
            g.setColour (juce::Colours::black);
            g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
            g.drawText ("The page listing, continued", kSheetMargin, kSheetMargin, kSheetBandW, 34,
                        juce::Justification::left);
            g.setFont (juce::Font (juce::FontOptions (15.0f)));
            g.drawText (juce::String ((int) page.arcs.size()) + " arc(s)    "
                        + juce::String (page.durationSec, 2) + " s",
                        kSheetMargin, kSheetMargin + 38, kSheetBandW, 22, juce::Justification::left);

            // Rows 1 and 2 of the listing are its heads and their rule; copying them
            // keeps every sheet's numbers under the same columns as the sheet before.
            g.setFont (listFont);
            int row = 0;
            for (int k = 1; k <= 2 && k < lines.size(); ++k, ++row)
                g.drawText (lines[k], kSheetMargin, kSheetBandTop + row * lineH, kSheetBandW, lineH,
                            juce::Justification::left);
            for (; row < pace.linesPlain + 2 && next < lines.size(); ++row, ++next)
                g.drawText (lines[next], kSheetMargin, kSheetBandTop + row * lineH, kSheetBandW, lineH,
                            juce::Justification::left);

            footSheet (g, "UPICuitous - the listing continues from the previous sheet",
                       index + 1, sheetTotal);
            ++index;
        }
        if (! onSheet (sheet, index, sheetTotal)) return;
    }
}

juce::Image MainComponent::scoreSheetImage (const upic::Page& page,
                                           const juce::Image& pageDrawing)
{
    // The single sheet is still the first sheet of a run: a page that fits
    // one band returns the sheet it always returned, and one that does not
    // returns the band it leads with. The run is stopped there rather than
    // painted and thrown away.
    juce::Image first;
    forEachScoreSheet (page, pageDrawing, [&first] (const juce::Image& sheet, int, int)
        { first = sheet; return false; });   // the run stops, so nothing repaints it
    return first;
}

int MainComponent::scoreSheetCount (const upic::Page& page, const juce::Image& pageDrawing)
{
    // The same arithmetic the run is painted from, without the paper: a sheet is
    // eight megabytes of pixels, so counting them is not free of cost either way
    // and it is done here a hundred times cheaper.
    return paceSheet (page, pageDrawing, listingLines (page).size()).total;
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
    // nothing else paints it. How many sheets the page wants is counted before any
    // paper exists - one sheet is cheap enough to encode here, where the file it
    // names is already picked, and a run of them is neither cheap nor one file.
    const juce::Image drawing = score.createComponentSnapshot (score.getLocalBounds());
    const int sheets = scoreSheetCount (page, drawing);
    const juce::String listed = juce::String ((int) page.arcs.size()) + " arc(s) listed"
        + (sheets > 1
               ? " across " + juce::String (sheets) + " sheets"
               : juce::String());

    // One sheet is still a file the user names; a run of them is a folder.
    if (sheets > 1)
        saveSheetRun (page, drawing, "page-sheet", listed);
    else
        saveSheetImage (scoreSheetImage (page, drawing),
                        "Save the page as a sheet to print", listed);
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

void MainComponent::saveSheetRun (int count, const juce::String& stem,
                                  const juce::String& writtenLine, const SheetDriver& run)
{
    // U12b: a run of sheets is a booklet, and a save dialog names one file. The
    // sheets therefore go to a folder the user picks, by the route the stems
    // already use: written locally, and copied into the chosen document tree
    // when the pick is not a plain path (Android, M17). The run is painted,
    // encoded and written on the job thread one sheet at a time, because a sheet
    // is eight megabytes of pixels and a long page is a dozen sheets of paper.
    // U12c: the painter arrives as a driver, so the page's run and the banks' run
    // share the folder, the job, and the tally of what was really written.
    juce::Component::SafePointer<MainComponent> sp (this);
    upic::file_picker::chooseDirectory (
            "Save the sheets - " + juce::String (count) + " sheets - choose a folder",
            upic::paths::documentsDirectory(),
        [sp, stem, writtenLine, count, run] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            const bool isLocal = upic::isPlainFileURL (url);
            juce::File dir;
            if (isLocal)
            {
                dir = url.getLocalFile();
            }
            else
            {
                dir = upic::paths::tempDirectory().getChildFile ("upic_sheet_export");
                dir.deleteRecursively();
                if (! dir.createDirectory())
                {
                    sp->flash ("Could not make a temporary folder for the sheets");
                    return;
                }
            }

            sp->startJob ("Writing the sheets",
                [run, stem, url, writtenLine, count, dir, isLocal] (Job& job)
                {
                    juce::PNGImageFormat png;
                    int written = 0;
                    juce::String error;

                    // Each sheet is encoded and written while it is in hand, then
                    // the same paper is painted again: the run costs a sheet, not
                    // a stack of them.
                    run ([&] (const juce::Image& sheet, int index, int) -> bool
                    {
                        const juce::String name = stem + "-sheet-"
                                + juce::String (index) + ".png";
                        juce::MemoryBlock bytes;
                        juce::MemoryOutputStream encoded (bytes, false);
                        if (! png.writeImageToStream (sheet, encoded))
                        {
                            error = "sheet " + juce::String (index) + " could not be encoded";
                            return false;
                        }

                        const juce::File f = dir.getChildFile (name);
                        bool streamOk = false;
                        if (auto os = f.createOutputStream())
                        {
                            os->write (bytes.getData(), bytes.getSize());
                            os->flush();
                            streamOk = true;
                        }
                        if (! streamOk)
                        {
                            error = "sheet " + juce::String (index) + " could not be written";
                            return false;
                        }

                        if (! isLocal)
                        {
                            juce::String copyError;
                            if (! upic::writePickedFolderFile (f, url, name, copyError))
                            {
                                error = "sheet " + juce::String (index) + ": " + copyError;
                                return false;
                            }
                        }
                        ++written;
                        return true;
                    });

                    if (! isLocal) dir.deleteRecursively();

                    // Only the sheets that were really written are counted, and
                    // a failure names the sheet it stopped on.
                    job.ok = written > 0 && error.isEmpty();
                    job.message = error.isNotEmpty()
                        ? "The sheets: " + error + " (" + juce::String (written)
                          + " of " + juce::String (count) + " written)"
                        : juce::String (written) + " sheet(s) written - " + writtenLine;
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

void MainComponent::saveSheetRun (const upic::Page& page, const juce::Image& pageDrawing,
                                  const juce::String& stem, const juce::String& writtenLine)
{
    // The page's own painter, handed to the booklet route. Copies rather than
    // references: the driver runs on the job thread, long after this returned.
    saveSheetRun (scoreSheetCount (page, pageDrawing), stem, writtenLine,
        [page, pageDrawing] (const std::function<bool (const juce::Image&, int, int)>& onSheet)
        { forEachScoreSheet (page, pageDrawing, onSheet); });
}

int MainComponent::bookToPdf (const SheetDriver& run, const juce::String& title,
                              juce::MemoryBlock& pdf, juce::String& error)
{
    // U12d: the booklet as one PDF. The sheets become objects as they arrive, so
    // the run can still stream them and still cost one sheet of paper. Object
    // numbers are assigned in the order the bytes go out, which is what lets the
    // pages tree - the one object every page has to have a number from before any
    // of them exists - be written last, when the count is known rather than
    // promised. A PDF's cross-reference table lists objects by number, not by
    // position, so writing the page dictionaries after their images costs nothing.
    pdf.reset();
    error.clear();

    const double wpt = (double) kSheetW * 72.0 / 150.0;   // 150 dpi to the 72 points
    const double hpt = (double) kSheetH * 72.0 / 150.0;   // of an inch a viewer draws
    const juce::String wText (wpt, 2, false), hText (hpt, 2, false);

    appendPdfText (pdf, "%PDF-1.4\n");
    // Four bytes above ASCII tell a transport the file is binary, so it arrives
    // with its pixels unfolded. As far as PDF is concerned they are a comment.
    static const juce::uint8 kBinary[] = { '%', 0xE2, 0xE3, 0xCF, 0xD3, '\n' };
    pdf.append (kBinary, sizeof (kBinary));

    std::vector<size_t> offsets;   // object n's byte position at offsets[n - 1]

    int sheets = 0;
    run ([&] (const juce::Image& sheet, int, int) -> bool
    {
        juce::MemoryBlock payload;
        appendSheetRunLength (sheet, payload);

        const int imageObj = 2 * sheets + 1, contentObj = 2 * sheets + 2;
        ++sheets;
        offsets.resize ((size_t) contentObj, 0);

        offsets [(size_t) imageObj - 1] = pdf.getSize();
        appendPdfText (pdf, juce::String (imageObj) + " 0 obj\n"
                                 + "<< /Type /XObject /Subtype /Image /Width "
                                 + juce::String (kSheetW) + " /Height " + juce::String (kSheetH)
                                 + " /ColorSpace /DeviceRGB /BitsPerComponent 8"
                                 + " /Filter /RunLengthDecode /Length "
                                 + juce::String ((int) payload.getSize()) + " >>\nstream\n");
        pdf.append (payload.getData(), payload.getSize());
        appendPdfText (pdf, "\nendstream\nendobj\n");

        // A page is the sheet scaled to A4 and drawn whole; the image carries the
        // paper's own furniture, so nothing here has to know what is on it.
        const juce::String ops = "q " + wText + " 0 0 " + hText + " 0 0 cm /Im0 Do Q";
        offsets [(size_t) contentObj - 1] = pdf.getSize();
        appendPdfText (pdf, juce::String (contentObj) + " 0 obj\n<< /Length "
                                 + juce::String ((int) ops.getNumBytesAsUTF8())
                                 + " >>\nstream\n" + ops + "\nendstream\nendobj\n");
        return true;
    });

    if (sheets <= 0)
    {
        error = "the booklet painted no sheets";
        return -1;
    }

    const int infoObj = 3 * sheets + 1, catalogObj = infoObj + 1, pagesObj = catalogObj + 1;
    offsets.resize ((size_t) pagesObj, 0);

    juce::String kids;
    for (int k = 1; k <= sheets; ++k)
    {
        const int obj = 2 * sheets + k;
        offsets [(size_t) obj - 1] = pdf.getSize();
        kids += " " + juce::String (obj) + " 0 R";
        appendPdfText (pdf, juce::String (obj) + " 0 obj\n"
                                 + "<< /Type /Page /Parent " + juce::String (pagesObj) + " 0 R"
                                 + " /MediaBox [0 0 " + wText + " " + hText + "]"
                                 + " /Resources << /XObject << /Im0 " + juce::String (2 * k - 1)
                                 + " 0 R >> >> /Contents " + juce::String (2 * k)
                                 + " 0 R >>\nendobj\n");
    }

    offsets [(size_t) infoObj - 1] = pdf.getSize();
    appendPdfText (pdf, juce::String (infoObj) + " 0 obj\n<< /Title (" + pdfLiteral (title)
                                 + ") /Producer (UPICuitous) >>\nendobj\n");

    offsets [(size_t) catalogObj - 1] = pdf.getSize();
    appendPdfText (pdf, juce::String (catalogObj) + " 0 obj\n<< /Type /Catalog /Pages "
                                 + juce::String (pagesObj) + " 0 R >>\nendobj\n");

    offsets [(size_t) pagesObj - 1] = pdf.getSize();
    appendPdfText (pdf, juce::String (pagesObj) + " 0 obj\n<< /Type /Pages /Count "
                                 + juce::String (sheets) + " /Kids [" + kids + "] >>\nendobj\n");

    // Every object is numbered from 1 up, so the table is one line each, in
    // order, and the offset has to be the byte the object's own number starts on.
    const int size = pagesObj + 1;
    const size_t xrefAt = pdf.getSize();
    appendPdfText (pdf, "xref\n0 " + juce::String (size) + "\n"
                            + "0000000000 65535 f \n");   // object 0 heads the free list
    for (int obj = 1; obj < size; ++obj)
        appendPdfText (pdf, juce::String ((juce::int64) offsets [(size_t) obj - 1])
                            .paddedLeft ('0', 10) + " 00000 n \n");

    appendPdfText (pdf, "trailer\n<< /Size " + juce::String (size) + " /Root "
                            + juce::String (catalogObj) + " 0 R /Info "
                            + juce::String (infoObj) + " 0 R >>\nstartxref\n"
                            + juce::String ((juce::int64) xrefAt) + "\n%%EOF\n");
    return sheets;
}

void MainComponent::saveSheetPdf (const juce::String& title, const juce::String& suggestedName,
                                  const juce::String& writtenLine, const SheetDriver& run)
{
    // U12d: a booklet is one file, so it takes the save dialog a sheet takes
    // rather than the folder a run of PNGs needs. The name is chosen before
    // anything is painted, because the alternative is making the user wait
    // through a booklet they then decide not to keep; the bytes are small enough
    // to hold, so the job paints, encodes and writes in one go.
    juce::Component::SafePointer<MainComponent> sp (this);
    upic::file_picker::saveFile ("Save the booklet as a PDF to print",
                                 upic::paths::documentsDirectory().getChildFile (suggestedName),
                                 "*.pdf",
        [sp, title, writtenLine, run] (const juce::URL& url)
        {
            if (sp == nullptr || ! url.isWellFormed())
                return;

            sp->startJob ("Writing the booklet",
                [title, writtenLine, url, run] (Job& job)
                {
                    juce::MemoryBlock pdf;
                    juce::String error;
                    const int pageCount = bookToPdf (run, title, pdf, error);
                    if (pageCount <= 0)
                    {
                        job.ok = false;
                        job.message = "The booklet: " + error;
                        return;
                    }

                    juce::String writeError;
                    if (! upic::writePickedBytes (url, pdf.getData(), pdf.getSize(), writeError))
                    {
                        job.ok = false;
                        job.message = "The booklet: " + writeError;
                        return;
                    }

                    job.ok = true;
                    job.message = "Booklet written: " + upic::pickedFileName (url)
                                + " - " + juce::String (pageCount) + " page(s) - " + writtenLine;
                },
                [sp] (Job& job) { sp->flash (job.message); });
        });
}

void MainComponent::saveBookAsPdf()
{
    upic::Page page;
    std::vector<upic::Waveform> waves;
    std::vector<upic::Envelope> envs;
    {
        const juce::ScopedLock l (dataLock);
        page = curPage();
        waves = waveforms;
        envs = envelopes;
    }

    // Photographed on the message thread, as the page's own route is: the canvas
    // is the drawing, and nothing else paints it while this runs.
    const juce::Image drawing = score.createComponentSnapshot (score.getLocalBounds());
    const juce::String listed = juce::String ((int) page.arcs.size()) + " arc(s), "
            + juce::String ((int) waves.size()) + " waveform(s), "
            + juce::String ((int) envs.size()) + " envelope(s)";

    saveSheetPdf ("UPIC booklet", "upic-booklet.pdf", listed,
        [page, drawing, waves, envs] (const std::function<bool (const juce::Image&, int, int)>& onSheet)
        {
            // One file, read in the order the machine worked: the page drawn,
            // then the banks its arcs are labelled from. Whichever run the caller
            // stops, the other does not start behind its back.
            bool keepGoing = true;
            forEachScoreSheet (page, drawing, [&] (const juce::Image& sheet, int index, int total)
                { keepGoing = onSheet (sheet, index, total); return keepGoing; });
            if (keepGoing)
                forEachBankSheet (waves, envs, onSheet);
        });
}

//==============================================================================
// U12: the banks on a sheet - the tables the page's arcs are labelled with.
//==============================================================================
namespace
{
    // The bank grid: the same paper and margins as the page's sheets, so a
    // booklet of the page and a booklet of the banks are one stack.
    constexpr int kBankCols = 3, kBankGap = 22, kBankPlotH = 118;
    constexpr int kBankCellW = (kSheetW - 2 * kSheetMargin - kBankGap * (kBankCols - 1)) / kBankCols;
    constexpr int kBankCellH = kBankPlotH + 44;
    constexpr int kBankHeadH = 34;
    constexpr int kBankFirstTop = kSheetMargin + 80;    // under the title and its sub-line
    constexpr int kBanknextTop = kSheetMargin + 40;     // under the continued line

    const juce::String& bankSectionname (int section)
    {
        static const juce::String names[2] = { "Waveforms - one cycle",
                                               "Envelopes - over the arc's life" };
        return names[section == 0 ? 0 : 1];
    }

    // One thing that goes on the paper: a section heading or a cell.
    struct BankOp
    {
        bool heading = false;
        int section = 0;        // 0 waveforms, 1 envelopes
        int x = 0, y = 0;
        int index = 0;          // item within its own bank
    };

    // U12c: where the items land is worked out before any paper exists. The plan
    // is a few hundred small records against eight megabytes a sheet, and it
    // settles the two things a run has to get right: how many sheets there are,
    // so the foot of sheet one can name the last, and which items are whose.
    struct BankPlan
    {
        std::vector<BankOp> ops;
        std::vector<int> sheetBegin;    // one entry per sheet, plus the end
    };

    BankPlan planBankSheets (const std::vector<upic::Waveform>& waves,
                             const std::vector<upic::Envelope>& envs)
    {
        BankPlan plan;
        plan.sheetBegin.push_back (0);

        int top = kBankFirstTop;        // where this sheet's first heading sits
        int blockTop = -1, blockCells = 0;
        int emptyHeadBottom = -1;       // a heading that has no cells under it

        const auto flowTop = [&]
        {
            if (blockCells > 0)
                return blockTop + ((blockCells + kBankCols - 1) / kBankCols)
                                    * (kBankCellH + kBankGap) + 8;
            return juce::jmax (top, emptyHeadBottom);
        };
        const auto newSheet = [&]
        {
            plan.sheetBegin.push_back ((int) plan.ops.size());
            top = kBanknextTop;
            blockTop = -1; blockCells = 0; emptyHeadBottom = -1;
        };

        for (int s = 0; s < 2; ++s)
        {
            const int n = (s == 0) ? (int) waves.size() : (int) envs.size();
            int i = 0;
            bool headed = false;

            while (i < n)
            {
                if (! headed)
                {
                    const int hy = flowTop();
                    if (hy + kBankHeadH + kBankCellH > kSheetFooterTop) { newSheet(); continue; }
                    plan.ops.push_back ({ true, s, kSheetMargin, hy, -1 });
                    blockTop = hy + kBankHeadH; blockCells = 0; headed = true;
                }

                const int rowTop = blockTop + (blockCells / kBankCols) * (kBankCellH + kBankGap);
                if (rowTop + kBankCellH > kSheetFooterTop)
                {
                    newSheet();
                    headed = false;
                    continue;    // the section's title is repeated on the fresh sheet
                }

                plan.ops.push_back ({ false, s,
                    kSheetMargin + (blockCells % kBankCols) * (kBankCellW + kBankGap),
                    rowTop, i });
                ++blockCells; ++i;
            }

            // A table with nothing in it is still one of the machine's tables:
            // the sheet says what the section was, the way the single sheet did.
            if (n == 0)
            {
                if (flowTop() + kBankHeadH > kSheetFooterTop) newSheet();
                const int hy = flowTop();
                plan.ops.push_back ({ true, s, kSheetMargin, hy, -1 });
                blockTop = -1; blockCells = 0; emptyHeadBottom = hy + kBankHeadH;
            }
        }

        plan.sheetBegin.push_back ((int) plan.ops.size());
        return plan;
    }

    // A cell's furniture: the frame, the colour chip, the two caption lines. The
    // plot rectangle comes back, because the two banks trace differently (a cycle
    // about a centre line, an envelope above a floor).
    juce::Rectangle<int> bankCellFrame (juce::Graphics& g, int x, int top,
                                        const juce::String& name, const juce::String& sub,
                                        const juce::Colour& chip)
    {
        const juce::Rectangle<int> box (x, top, kBankCellW, kBankPlotH);
        g.setColour (juce::Colours::black.withAlpha (0.28f));
        g.drawRect (box, 1);

        g.setColour (chip);
        g.fillRoundedRectangle ((float) x, (float) (top + kBankPlotH + 5), 13.0f, 13.0f, 2.0f);
        g.setColour (juce::Colours::black);
        g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        g.drawText (name, x + 20, top + kBankPlotH + 1, kBankCellW - 20, 20, juce::Justification::left);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText (sub, x, top + kBankPlotH + 22, kBankCellW, 18, juce::Justification::left);
        return box;
    }

    void bankCellHeading (juce::Graphics& g, int y, const juce::String& text)
    {
        g.setColour (juce::Colours::black);
        g.setFont (juce::Font (juce::FontOptions (19.0f, juce::Font::bold)));
        g.drawText (text, kSheetMargin, y, kSheetW - 2 * kSheetMargin, 26, juce::Justification::left);
    }

    // The traces are ink, not the screen's colours, because a workshop prints in
    // black and white; each caption carries the item's own colour as a chip so the
    // paper keys to the screen.
    void drawWaveCell (juce::Graphics& g, const upic::Waveform& wf, int x, int top)
    {
        const auto box = bankCellFrame (g, x, top, "#" + juce::String (wf.id) + "  " + wf.name,
                                        juce::String ((int) wf.samples.size()) + " samples", wf.colour);
        const int n = (int) wf.samples.size();
        if (n < 2) return;

        g.setColour (juce::Colours::black.withAlpha (0.20f));
        g.drawHorizontalLine (box.getCentreY(), (float) box.getX(), (float) box.getRight());

        const double half = 0.5 * (box.getHeight() - 8.0);
        const int steps = juce::jmax (2, box.getWidth());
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

    void drawEnvCell (juce::Graphics& g, const upic::Envelope& en, int x, int top)
    {
        const auto box = bankCellFrame (g, x, top, "#" + juce::String (en.id) + "  " + en.name,
                                        juce::String ((int) en.points.size()) + " point(s)", en.colour);

        const double usable = box.getHeight() - 10.0;
        const int steps = juce::jmax (2, box.getWidth());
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
}

void MainComponent::forEachBankSheet (const std::vector<upic::Waveform>& waves,
                                      const std::vector<upic::Envelope>& envs,
                                      const std::function<bool (const juce::Image&, int, int)>& onSheet)
{
    // U12c: the banks paginate the way the page listing does. One sheet of paper
    // is painted, handed over, cleared and painted again, so the run costs a
    // sheet whatever the banks hold - and, as on the page, the painter goes out
    // of scope before the sheet does, because a live Graphics is an unflushed
    // canvas and a caller handed one would read blank paper.
    const BankPlan plan = planBankSheets (waves, envs);
    const int total = (int) plan.sheetBegin.size() - 1;

    juce::Image sheet = beginSheet();
    for (int s = 0; s < juce::jmax (1, total); ++s)
    {
        clearSheet (sheet);
        {
            juce::Graphics g (sheet);
            g.setColour (juce::Colours::black);

            if (s == 0)
            {
                g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
                g.drawText ("The banks", kSheetMargin, kSheetMargin,
                            kSheetW - 2 * kSheetMargin, 34, juce::Justification::left);
                g.setFont (juce::Font (juce::FontOptions (15.0f)));
                g.drawText (juce::String ((int) waves.size()) + " waveform(s)    "
                            + juce::String ((int) envs.size()) + " envelope(s)    "
                            + "the tables the page's arcs are labelled with",
                            kSheetMargin, kSheetMargin + 40, kSheetW - 2 * kSheetMargin, 22,
                            juce::Justification::left);
            }
            else
            {
                g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
                g.drawText ("The banks, continued", kSheetMargin, kSheetMargin,
                            kSheetW - 2 * kSheetMargin, 34, juce::Justification::left);
            }

            const int begin = plan.sheetBegin[(size_t) s];
            const int end = plan.sheetBegin[(size_t) juce::jmin (s + 1, total)];
            for (int o = begin; o < end; ++o)
            {
                const BankOp& op = plan.ops[(size_t) o];
                if (op.heading)
                {
                    bankCellHeading (g, op.y, bankSectionname (op.section));
                    continue;
                }
                if (op.section == 0 && op.index < (int) waves.size())
                    drawWaveCell (g, waves[(size_t) op.index], op.x, op.y);
                else if (op.section == 1 && op.index < (int) envs.size())
                    drawEnvCell (g, envs[(size_t) op.index], op.x, op.y);
            }

            // The pen is still the trace's ink after the last cell, and a footline
            // is type, not drawing: it goes back to the sheet's black.
            footSheet (g, "UPICuitous - the banks, one cycle and one curve each", s + 1, total);
        }

        if (! onSheet (sheet, s + 1, total)) return;
    }
}

int MainComponent::bankSheetCount (const std::vector<upic::Waveform>& waves,
                                   const std::vector<upic::Envelope>& envs)
{
    return juce::jmax (1, (int) planBankSheets (waves, envs).sheetBegin.size() - 1);
}

juce::Image MainComponent::bankSheetImage (const std::vector<upic::Waveform>& waves,
                                          const std::vector<upic::Envelope>& envs)
{
    // The sheet the run leads with. Callers that want the whole booklet walk the
    // run; this one stays for the single-sheet path and for the print previews.
    juce::Image first;
    forEachBankSheet (waves, envs, [&first] (const juce::Image& sheet, int, int)
        { first = sheet; return false; });
    return first;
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

    // Counted before any paper exists, exactly as the page's sheets are: one
    // sheet is a file the user names, a run of them is a folder.
    const int sheets = bankSheetCount (waves, envs);
    const juce::String listed = juce::String ((int) waves.size()) + " waveform(s), "
            + juce::String ((int) envs.size()) + " envelope(s)"
            + (sheets > 1
                   ? " across " + juce::String (sheets) + " sheets"
                   : juce::String());

    if (sheets > 1)
    {
        const std::vector<upic::Waveform> w (waves);
        const std::vector<upic::Envelope> e (envs);
        saveSheetRun (sheets, "bank-sheet", listed,
            [w, e] (const std::function<bool (const juce::Image&, int, int)>& onSheet)
            { forEachBankSheet (w, e, onSheet); });
    }
    else
    {
        saveSheetImage (bankSheetImage (waves, envs), "Save the banks as a sheet to print",
                        listed);
    }
}
