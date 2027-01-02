#include "ScoreView.h"
#include "guerrero/core/DynamicMark.h"
#include "guerrero/core/EventHash.h"
#include "guerrero/core/LevelSpan.h"
#include "guerrero/generator/Generator.h"
#include "guerrero/core/PieceLimits.h"

#include "guerrero/geometry/Station3D.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace {

constexpr int kVerticalStaffHeading = 24;
constexpr int kVerticalStaffRow = 156;
constexpr int kVerticalStaffLowestLine = 2;
constexpr int kVerticalStaffHighestLine = 54;
constexpr float kTempoRulerHeight = 20.0f;
constexpr float kDynamicsRulerHeight = 18.0f;
constexpr int kDynamicLabelHeight = 13;
constexpr float kMinLabelLane = kDynamicLabelHeight + 8.0f;

bool compactLineLabels (float laneHeight)
{
    return laneHeight >= 10.0f && laneHeight < kMinLabelLane;
}

struct VerticalStaffRegister
{
    int bottomLine;
    bool bass;
    const char* transposition;
};

constexpr VerticalStaffRegister kVerticalStaffRegisters[] {
    {4, true, "15mb"}, {18, true, ""}, {30, false, ""}, {44, false, "15ma"}
};

const VerticalStaffRegister& registerForLine (int line)
{
    return *std::find_if (std::begin (kVerticalStaffRegisters), std::end (kVerticalStaffRegisters) - 1,
                          [line] (const auto& entry) { return line < entry.bottomLine + 11; });
}

struct StaffGeometry
{
    explicit StaffGeometry (float height)
        : step (std::min (5.0f, height / 58.0f)), spacing ((height - 18.0f * step) / 3.0f) {}

    float offset (const VerticalStaffRegister& staff, int line) const
    {
        const auto index = &staff - kVerticalStaffRegisters;
        return spacing * (1.5f - (float) index) + step * (float) (staff.bottomLine + 4 - line);
    }

    float step, spacing;
};

void drawClef (juce::Graphics& g, bool bass, float left, float lineY, float gap)
{
    // The paths use staff-space units, with zero on the F or G line.
    juce::Path clef;
    if (bass)
    {
        clef.startNewSubPath (0.25f, 0.0f);
        clef.cubicTo (0.15f, -0.8f, 1.65f, -1.05f, 1.65f, 0.06f);
        clef.cubicTo (1.65f, 1.0f, 0.95f, 1.82f, 0.1f, 2.12f);
        clef.cubicTo (1.14f, 1.45f, 1.24f, 0.6f, 1.17f, -0.08f);
        clef.cubicTo (1.10f, -0.62f, 0.49f, -0.58f, 0.25f, 0.0f);
        clef.closeSubPath();
        clef.addEllipse (0.05f, -0.34f, 0.61f, 0.61f);
        clef.addEllipse (1.94f, -0.66f, 0.33f, 0.33f);
        clef.addEllipse (1.94f, 0.33f, 0.33f, 0.33f);
        g.fillPath (clef, juce::AffineTransform::scale (gap).translated (left, lineY));
        return;
    }

    clef.startNewSubPath (0.92f, 0.48f);
    clef.cubicTo (0.3f, 0.27f, 0.52f, -0.56f, 1.22f, -0.52f);
    clef.cubicTo (2.34f, -0.47f, 2.04f, 1.1f, 0.91f, 1.03f);
    clef.cubicTo (-0.29f, 0.95f, -0.21f, -0.39f, 0.64f, -1.28f);
    clef.cubicTo (1.51f, -2.17f, 1.92f, -3.08f, 1.34f, -3.92f);
    clef.cubicTo (0.46f, -3.4f, 0.66f, -2.42f, 0.83f, -1.43f);
    clef.lineTo (1.35f, 1.91f);
    clef.cubicTo (1.52f, 2.89f, 0.15f, 2.96f, 0.23f, 2.19f);
    const auto placement = juce::AffineTransform::scale (gap).translated (left, lineY);
    g.strokePath (clef, juce::PathStrokeType (0.19f * gap, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded), placement);
    g.fillEllipse (left, lineY + 1.96f * gap, 0.64f * gap, 0.64f * gap);
}

const char* accidentalText (int quarters)
{
    static constexpr const char* signs[] = {"b-", "b", "-", "", "+", "#", "#+"};
    return signs[quarters + 3];
}

void drawStaffLedgerLines (juce::Graphics& g, int line, int bottomPitch,
                           float x, float bottom, float gap)
{
    const auto clip = g.getClipBounds();
    for (int ledger = bottomPitch - 2; ledger >= line; ledger -= 2)
    {
        const auto y = bottom - (float) (ledger - bottomPitch) * gap * 0.5f;
        if (y >= (float) clip.getBottom())
            break;
        g.drawHorizontalLine ((int) y, x - 8.0f, x + 8.0f);
    }
    for (int ledger = bottomPitch + 10; ledger <= line; ledger += 2)
    {
        const auto y = bottom - (float) (ledger - bottomPitch) * gap * 0.5f;
        if (y < (float) clip.getY())
            break;
        g.drawHorizontalLine ((int) y, x - 8.0f, x + 8.0f);
    }
}

void drawStaffAccidental (juce::Graphics& g, int quarters, float x, float y)
{
    if (quarters == 0)
        return;
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.drawText (accidentalText (quarters), (int) x - 16, (int) y - 7,
                12, 14, juce::Justification::centredLeft, false);
}

juce::String noteName (int quarterTone, bool preferFlats)
{
    const auto spelling = guerrero::spellQuarterTonePitch ({quarterTone}, preferFlats);
    return juce::String::charToString (spelling.letter())
         + accidentalText (spelling.accidentalQuarters) + juce::String (spelling.octave);
}

// Frames 182850, 173053 and 173035 give B4=72, F5=78 and Eb6=88.
// Interpolate half steps in N for pitches between semitones.
juce::String camposNumber (guerrero::QuarterTonePitch pitch)
{
    return "N: " + juce::String (61.0 + (pitch.value - 72) * 0.5, pitch.value % 2 == 0 ? 0 : 1);
}

juce::String pitchInformation (guerrero::QuarterTonePitch pitch, bool preferFlats)
{
    return noteName (pitch.value, preferFlats) + "   " + juce::String (pitch.value) + " q.t.   "
        + juce::String (pitch.toHz(), 2) + " Hz   " + camposNumber (pitch);
}

bool filterIncludes (const ScoreView::IdRanges& ranges, std::uint32_t id)
{
    return ranges.empty() || std::any_of (ranges.begin(), ranges.end(), [id] (const auto& range)
    {
        return range.first <= id && id <= range.second;
    });
}

} // anonymous namespace

class ScoreView::VerticalStaffWindow final : public juce::DocumentWindow
{
    class Guide final : public juce::Component
    {
    public:
        explicit Guide (ScoreView& scoreView) : score (scoreView) { setSize (110, 578); }

        void paint (juce::Graphics& g) override
        {
            score.drawVerticalStaff (g, getLocalBounds().toFloat(), firstRow, getWidth() < 148);
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (score.handleStaffHeading (getLocalBounds().toFloat(), event.position))
                repaint();
        }

        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
        {
            score.scrollStaff (getLocalBounds().toFloat(), firstRow, (double) wheel.deltaY + wheel.deltaX, getWidth() < 148);
            repaint();
        }

        int firstRow = 0;

    private:
        ScoreView& score;
    };

public:
    explicit VerticalStaffWindow (ScoreView& owner)
        : juce::DocumentWindow ("Vertical staff guide", juce::Colour (0xff151820),
                                juce::DocumentWindow::closeButton),
          score (owner)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new Guide (score), true);
        setResizable (true, false);
        setResizeLimits (110, 212, 420, 1080);
        const auto bounds = score.getScreenBounds();
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (bounds))
        {
            const auto desktop = display->userBounds.toNearestInt();
            const auto right = bounds.getRight() + 8;
            const auto left = bounds.getX() - 8 - getWidth();
            const auto x = right + getWidth() <= desktop.getRight() ? right
                         : left >= desktop.getX() ? left : desktop.getRight() - getWidth();
            setBounds (getBounds().withPosition (x, bounds.getY()).constrainedWithin (desktop));
        }
        else
            centreAroundComponent (&score, getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        setVisible (false);
        if (! score.showVerticalStaff)
            score.setShowVerticalStaff (false);
    }

    void resetScroll() { static_cast<Guide*> (getContentComponent())->firstRow = 0; }

private:
    ScoreView& score;
};

void ScoreView::setComposition (const guerrero::Composition* newComposition, bool keepView)
{
    const bool changed = newComposition != composition;
    durationTarget.reset();
    composition = newComposition;
    cacheBrownianPoints();
    cachedSelectionRange.reset();
    hoveredEvent = -1;
    if (changed && ! keepView)
    {
        playheadBeat = -1.0;
        treeFilter.clear();
        selection.clear();
        editCursor.reset();
        plotPointer.reset();
        verticalStaffHeldBeat.reset();
        verticalStaffPinnedBeat.reset();
        verticalStaffFirstRow = 0;
        if (verticalStaffWindow)
            static_cast<VerticalStaffWindow*> (verticalStaffWindow.get())->resetScroll();
        resetView();
    }
    cacheInferredMesh();
    cachePlaybackTempi();
    cachePolyphonicVoices();
    cacheMonoDynamics();
    computeExtents();
    repaint();
    if (verticalStaffWindow)
        verticalStaffWindow->getContentComponent()->repaint();
}

void ScoreView::cachePlaybackTempi()
{
    playbackTempi = {{0.0, 0.0, 120.0}};
    if (composition == nullptr)
        return;
    auto tempi = composition->tempoMap;
    std::stable_sort (tempi.begin(), tempi.end(), [] (const auto& a, const auto& b)
    {
        return a.beatPosition < b.beatPosition;
    });
    for (const auto& marker : tempi)
    {
        if (! std::isfinite (marker.bpm) || marker.bpm <= 0.0)
            continue;
        const auto beat = marker.beatPosition.toDouble();
        auto& previous = playbackTempi.back();
        // Match secondsAtBeat in OfflineRender, including duplicate tempo markers.
        if (beat <= previous.beat)
        {
            previous.bpm = marker.bpm;
            previous.explicitMarker = true;
        }
        else
            playbackTempi.push_back ({beat, previous.seconds + (beat - previous.beat) * 60.0 / previous.bpm, marker.bpm, true});
    }
}

double ScoreView::elapsedSeconds (double beat) const
{
    if (beat <= 0.0 || playbackTempi.empty())
        return 0.0;
    const auto nextTempo = std::upper_bound (playbackTempi.begin(), playbackTempi.end(), beat,
        [] (double position, const PlaybackTempo& tempo) { return position < tempo.beat; });
    const auto& tempo = *std::prev (nextTempo);
    return tempo.seconds + (beat - tempo.beat) * 60.0 / tempo.bpm;
}

bool ScoreView::saveEventTimingCsv (const juce::File& target, bool selectionOnly, bool traceLevels) const
{
    if (! composition || target.isDirectory())
        return false;

    struct Row
    {
        const guerrero::MusicalEvent* event;
        int layer;
        size_t index;
        guerrero::LevelSpan span;
    };
    std::vector<Row> rows;
    std::set<std::pair<bool, guerrero::EventId>> pending;
    if (selectionOnly)
    {
        if (selection.empty())
            return false;
        for (const auto& ref : selection)
            pending.emplace (ref.secondLayer, ref.id);
    }
    rows.reserve (selectionOnly ? pending.size() : composition->events.size() + composition->secondLayer.size());
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
            if (! selectionOnly || pending.erase ({secondLayer, event.id}))
            {
                const auto count = traceLevels ? guerrero::levelSpanCount (event) : 1;
                for (size_t i = 0; i < count; ++i)
                {
                    const auto span = count == 1 ? guerrero::LevelSpan {event.startTime, event.duration, event.dynamics}
                                                 : guerrero::levelSpan (event, i);
                    if (! span.start.isValid() || ! span.duration.isValid() || ! std::isfinite (span.level))
                        return false;
                    rows.push_back ({&event, secondLayer ? 2 : 1, i, span});
                }
            }
        return true;
    };
    if (! collect (composition->events, false) || ! collect (composition->secondLayer, true) || ! pending.empty())
        return false;
    std::stable_sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b)
    {
        return std::tie (a.span.start, a.event->voiceId, a.layer, a.event->id)
             < std::tie (b.span.start, b.event->voiceId, b.layer, b.event->id);
    });

    juce::TemporaryFile temp (target);
    {
        juce::FileOutputStream stream (temp.getFile());
        if (! stream.openedOk())
            return false;
        stream << "layer,event_id,voice,kind,onset_n,onset_d,duration_n,duration_d,onset_us,release_us,duration_us";
        if (traceLevels)
            stream << ",span,span_count,level_127";
        stream << "\n";
        for (const auto& row : rows)
        {
            const auto& event = *row.event;
            const auto start = row.span.start.canonical();
            const auto duration = row.span.duration.canonical();
            const auto end = start + duration;
            if (! end.isValid() || start.numerator < 0 || duration.numerator < 0)
                return false;
            const auto onset = elapsedSeconds (start.toDouble());
            const auto release = elapsedSeconds (end.toDouble());
            if (! std::isfinite (onset) || ! std::isfinite (release) || release < onset || release >= 9.0e12)
                return false;
            const auto from = std::llround (onset * 1.0e6);
            const auto to = std::llround (release * 1.0e6);
            const auto kind = event.isRest() ? "rest" : event.isGraceNote() ? "grace"
                              : event.chord.empty() ? "note" : "chord";
            stream << row.layer << "," << juce::String (event.id) << "," << juce::String (event.voiceId)
                   << "," << kind << "," << juce::String (start.numerator) << "," << juce::String (start.denominator)
                   << "," << juce::String (duration.numerator) << "," << juce::String (duration.denominator)
                   << "," << juce::String (from) << "," << juce::String (to) << "," << juce::String (to - from);
            if (traceLevels)
            {
                stream << "," << int (row.index + 1) << "," << int (guerrero::levelSpanCount (event)) << ",";
                if (! event.isRest())
                    stream << juce::roundToInt (juce::jlimit (0.0, 1.0, row.span.level) * 127.0);
            }
            stream << "\n";
        }
        stream.flush();
        if (stream.getStatus().failed())
            return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

void ScoreView::setPlayheadSeconds (double seconds)
{
    playheadBeat = -1.0;
    if (std::isfinite (seconds) && seconds >= 0.0 && ! playbackTempi.empty())
    {
        const auto point = std::upper_bound (playbackTempi.begin(), playbackTempi.end(), seconds,
            [] (double position, const PlaybackTempo& tempo) { return position < tempo.seconds; });
        const auto& tempo = *std::prev (point);
        playheadBeat = tempo.beat + (seconds - tempo.seconds) * tempo.bpm / 60.0;
    }
    repaint();
}

void ScoreView::setSystemVoices (std::optional<std::vector<guerrero::VoiceId>> listedVoices)
{
    if (listedVoices)
        std::sort (listedVoices->begin(), listedVoices->end());
    if (systemVoices == listedVoices)
        return;
    systemVoices = std::move (listedVoices);
    verticalStaffFirstRow = 0;
    cacheMonoDynamics();
    clearSelection();
    computeExtents();
    repaint();
}

bool ScoreView::inSystem (guerrero::VoiceId voice) const
{
    return ! systemVoices || std::binary_search (systemVoices->begin(), systemVoices->end(), voice);
}

bool ScoreView::voiceIsVisible (guerrero::VoiceId voice) const
{
    return inSystem (voice) && (voiceFilter < 0 || voice == (guerrero::VoiceId) voiceFilter)
        && (voicePeakFilter == 0 || std::binary_search (polyphonicVoices.begin(), polyphonicVoices.end(), voice))
        && (! scoreVoiceRanges || (! scoreVoiceRanges->empty() && filterIncludes (*scoreVoiceRanges, voice)))
        && (scoreInstrumentRanges.empty() || filterIncludes (scoreInstrumentRanges, instrumentForVoice (voice)));
}

std::uint32_t ScoreView::instrumentForVoice (guerrero::VoiceId voice) const
{
    if (composition != nullptr)
        if (const auto assigned = composition->voiceInstruments.find (voice); assigned != composition->voiceInstruments.end())
            return assigned->second;
    return 0;
}

void ScoreView::setColourMode (compositionlab::ScoreColourMode mode)
{
    if (colourMode == mode)
        return;
    colourMode = mode;
    cacheMonoDynamics();
    repaint();
}

void ScoreView::setVoiceFilter (int voice, int peak)
{
    if (voiceFilter == voice && voicePeakFilter == peak)
        return;
    const bool peakChanged = voicePeakFilter != peak;
    voiceFilter = voice;
    voicePeakFilter = peak;
    cachePolyphonicVoices();
    verticalStaffFirstRow = 0;
    hoveredEvent = -1;
    cacheMonoDynamics();
    if (peakChanged)
        clearSelection();
    repaint();
    if (verticalStaffWindow)
        verticalStaffWindow->getContentComponent()->repaint();
}

void ScoreView::setShowSecondLayer (bool on)
{
    if (showSecondLayer == on)
        return;
    showSecondLayer = on;
    cachePolyphonicVoices();
    cacheMonoDynamics();
    if (voicePeakFilter != 0)
    {
        verticalStaffFirstRow = 0;
        clearSelection();
        if (verticalStaffWindow)
            verticalStaffWindow->getContentComponent()->repaint();
    }
    refreshHoveredEvent();
}

void ScoreView::setScoreFilters (std::optional<IdRanges> voiceRanges, IdRanges materialRanges, IdRanges instrumentRanges)
{
    if (scoreVoiceRanges == voiceRanges && scoreMaterialRanges == materialRanges && scoreInstrumentRanges == instrumentRanges)
        return;
    scoreVoiceRanges = std::move (voiceRanges);
    scoreMaterialRanges = std::move (materialRanges);
    scoreInstrumentRanges = std::move (instrumentRanges);
    verticalStaffFirstRow = 0;
    hoveredEvent = -1;
    cacheMonoDynamics();
    clearSelection();
    repaint();
    if (verticalStaffWindow && verticalStaffWindow->isVisible())
        verticalStaffWindow->getContentComponent()->repaint();
}

static guerrero::RationalBeatTime levelBoundary (const guerrero::MusicalEvent& event, size_t i)
{
    return event.startTime + event.duration * event.sustain.boundary (i);
}

void ScoreView::cacheMonoDynamics()
{
    monoDynamics.clear();
    if (composition == nullptr || colourMode != compositionlab::ScoreColourMode::DynamicsMono)
        return;

    using Beat = guerrero::RationalBeatTime;
    struct Edge { Beat beat; double level; bool entering; };
    std::vector<Edge> edges;
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! event.pitch || event.isGraceNote() || ! eventIsVisible (event, secondLayer)
                || ! (Beat (0, 1) < event.duration))
                continue;
            const auto end = event.startTime + event.duration;
            if (! end.isValid())
                continue;
            auto level = event.dynamics;
            edges.push_back ({event.startTime, level, true});
            for (size_t i = 0; i < event.sustain.changes(); ++i)
            {
                const auto beat = levelBoundary (event, i);
                if (! beat.isValid())
                    continue;
                edges.push_back ({beat, level, false});
                level = event.sustain.level (i) / 127.0;
                edges.push_back ({beat, level, true});
            }
            edges.push_back ({end, level, false});
        }
    };
    collect (composition->events, false);
    if (showSecondLayer)
        collect (composition->secondLayer, true);
    std::sort (edges.begin(), edges.end(), [] (const Edge& a, const Edge& b) { return a.beat < b.beat; });

    // Group simultaneous releases, internal changes and attacks. Equal levels
    // can belong to distinct voices, so remove only one occurrence at a time.
    std::multiset<double> active;
    for (size_t i = 0; i < edges.size();)
    {
        const auto beat = edges[i].beat;
        do
        {
            const auto& edge = edges[i++];
            if (edge.entering)
                active.insert (edge.level);
            else if (const auto it = active.find (edge.level); it != active.end())
                active.erase (it);
        } while (i < edges.size() && edges[i].beat == beat);
        const auto peak = active.empty() ? 0.0 : *active.rbegin();
        if (monoDynamics.empty() || monoDynamics.rbegin()->second != peak)
            monoDynamics.emplace_hint (monoDynamics.end(), beat, peak);
    }
}

std::vector<std::uint32_t> ScoreView::densityCounts() const
{
    std::vector<std::uint32_t> counts (measureStarts.size(), 0);
    if (composition == nullptr || counts.empty())
        return counts;

    const auto lastMeter = composition->meterForMeasure ((std::uint32_t) (counts.size() - 1));
    const double end = measureStarts.back() + 4.0 * lastMeter.numerator / lastMeter.denominator;
    for (const auto& event : composition->events)
    {
        if (! inSystem (event.voiceId))
            continue;
        const auto beat = event.startTime.toDouble();
        const auto next = std::upper_bound (measureStarts.begin(), measureStarts.end(), beat);
        if (next != measureStarts.begin() && beat < end)
            ++counts[(size_t) (next - measureStarts.begin() - 1)];
    }
    return counts;
}

std::map<guerrero::RationalBeatTime, ScoreView::ScoreMatrixRow> ScoreView::scoreMatrix() const
{
    std::map<guerrero::RationalBeatTime, ScoreMatrixRow> rows;
    if (composition == nullptr)
        return rows;
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! eventIsVisible (event, secondLayer)
                || (event.isGraceNote() && ! showGraceNotes))
                continue;
            auto& cell = rows[event.startTime.canonical()][{event.voiceId, secondLayer}];
            cell.durations.push_back (event.duration.canonical());
            if (! event.pitch)
            {
                ++cell.rests;
                continue;
            }
            cell.pitches.push_back (event.pitch->value);
            for (const auto& pitch : event.chord)
                cell.pitches.push_back (pitch.value);
            cell.low = cell.count == 0 ? event.dynamics : std::min (cell.low, event.dynamics);
            cell.high = cell.count == 0 ? event.dynamics : std::max (cell.high, event.dynamics);
            ++cell.count;
            if (! event.hasDynamicMark())
                ++cell.unmarked;
        }
    };
    collect (composition->events, false);
    if (showSecondLayer)
        collect (composition->secondLayer, true);
    const auto sortAndDeduplicate = [] (auto& values)
    {
        std::sort (values.begin(), values.end());
        values.erase (std::unique (values.begin(), values.end()), values.end());
    };
    for (auto& row : rows)
        for (auto& column : row.second)
        {
            sortAndDeduplicate (column.second.pitches);
            sortAndDeduplicate (column.second.durations);
        }
    return rows;
}

std::vector<guerrero::MusicalEvent> ScoreView::collectSoundingNotes (bool visibleOnly) const
{
    if (composition == nullptr)
        return {};
    std::vector<guerrero::MusicalEvent> notes;
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! event.pitch || event.isGraceNote() || (visibleOnly && ! eventIsVisible (event, secondLayer)))
                continue;
            auto& note = notes.emplace_back();
            note.voiceId = event.voiceId;
            note.startTime = event.startTime;
            note.duration = event.duration;
            note.pitch = event.pitch;
            note.chord = event.chord;
        }
    };
    collect (composition->events, false);
    if (showSecondLayer)
        collect (composition->secondLayer, true);
    return notes;
}

void ScoreView::cachePolyphonicVoices()
{
    polyphonicVoices.clear();
    if (voicePeakFilter == 0)
        return;

    for (const auto& [voice, peak] : voicePitchPeaks())
        if (voicePeakFilter < 0 ? peak > 1 : peak == (unsigned) voicePeakFilter)
            polyphonicVoices.push_back (voice);
}

std::map<guerrero::VoiceId, std::uint32_t> ScoreView::voicePitchPeaks() const
{
    using namespace guerrero::station;
    std::map<guerrero::VoiceId, std::uint32_t> peaks;
    for (const auto& voice : polyphonyOf (collectSoundingNotes (false), PolyphonyUnit::Pitches).voices)
        peaks.emplace (voice.voiceId, voice.peakPolyphony);
    return peaks;
}

ScoreView::VoiceAttributes ScoreView::voiceAttributes() const
{
    VoiceAttributes result;
    if (composition == nullptr)
        return result;
    // Like peak polyphony, inspect the displayed timing across all voices
    // before applying the existing score filters.
    const auto collect = [&] (const auto& events)
    {
        for (const auto& event : events)
        {
            if (! event.pitch || event.isGraceNote())
                continue;
            const auto voice = event.voiceId;
            result.pitches[event.pitch->value].insert (voice);
            for (const auto tone : event.chord)
                result.pitches[tone.value].insert (voice);
            result.durations[event.duration].insert (voice);
            result.dynamics[event.hasDynamicMark()
                ? guerrero::dynamicMarkName (event.dynamics, event.writtenDynamic()) : "Unmarked"].insert (voice);
            if (event.writtenArticulations == 0)
                result.articulations["None"].insert (voice);
            for (const auto& item : guerrero::kWrittenArticulations)
                if (event.hasWrittenArticulation (item.mark))
                    result.articulations[item.label].insert (voice);
        }
    };
    collect (composition->events);
    if (showSecondLayer)
        collect (composition->secondLayer);
    return result;
}

juce::String ScoreView::polyphonySummary() const
{
    using namespace guerrero::station;
    const auto notes = collectSoundingNotes (true);
    const auto events = polyphonyOf (notes);
    if (events.eventCount == 0)
        return {};
    const auto pitches = polyphonyOf (notes, PolyphonyUnit::Pitches);
    juce::String result = "Score peak: " + juce::String (events.peakPolyphony)
        + " events / " + juce::String (pitches.peakPolyphony) + " pitches\n\n";
    for (size_t i = 0; i < events.voices.size(); ++i)
        result << "Voice " << juce::String (events.voices[i].voiceId) << ": "
               << juce::String (events.voices[i].peakPolyphony) << " events / "
               << juce::String (pitches.voices[i].peakPolyphony) << " pitches\n";
    return result;
}

void ScoreView::cacheInferredMesh()
{
    inferredMesh.clear();
    if (composition == nullptr)
        return;
    for (const auto& event : composition->events)
    {
        if (! event.rhythmicProvenance)
            continue;
        for (const auto& component : event.rhythmicProvenance->components)
        {
            const auto key = std::make_tuple (event.voiceId, component.measure, component.beat);
            const auto [count, inserted] = inferredMesh.try_emplace (key, component.subdivisionCount);
            if (! inserted && count->second != component.subdivisionCount)
                count->second = 0;
        }
    }
}

std::optional<ScoreView::RhythmAddress> ScoreView::positionForSlot (
    guerrero::VoiceId voice, std::uint32_t slot) const
{
    return resolveRhythmAddress (voice, slot, std::nullopt);
}

std::uint32_t ScoreView::subdivisionCount (const guerrero::RhythmGrid* grid, guerrero::VoiceId voice,
                                          std::uint32_t measure, std::uint32_t beat) const
{
    if (grid != nullptr && measure < grid->measures.size()
        && beat < grid->measures[measure].subdivisions.size())
        return grid->measures[measure].subdivisions[beat];
    const auto inferred = inferredMesh.find ({voice, measure, beat});
    return inferred != inferredMesh.end() && inferred->second != 0 ? inferred->second : 4;
}

std::vector<std::uint32_t> ScoreView::subdivisionsForMeasure (guerrero::VoiceId voice, std::uint32_t measure) const
{
    if (composition == nullptr || measure >= guerrero::limits::kMaxRhythmMeasures)
        return {};

    const auto& grids = composition->rhythmGrids;
    const auto grid = std::find_if (grids.begin(), grids.end(), [voice] (const auto& g) { return g.voiceId == voice; });
    const auto count = composition->meterForMeasure (measure).numerator;
    std::vector<std::uint32_t> result;
    result.reserve (count);
    for (std::uint32_t beat = 0; beat < count; ++beat)
        result.push_back (subdivisionCount (grid != grids.end() ? &*grid : nullptr, voice, measure, beat));
    return result;
}

std::optional<ScoreView::RhythmAddress> ScoreView::positionAtBeat (
    guerrero::VoiceId voice, guerrero::RationalBeatTime time) const
{
    return resolveRhythmAddress (voice, 0, time);
}

std::optional<ScoreView::RhythmAddress> ScoreView::resolveRhythmAddress (
    guerrero::VoiceId voice, std::uint32_t slot,
    std::optional<guerrero::RationalBeatTime> time) const
{
    using guerrero::RationalBeatTime;
    if (composition == nullptr || voice == 0
        || (time ? (! time->isValid() || *time < RationalBeatTime (0, 1)) : slot == 0))
        return std::nullopt;

    const auto grid = std::find_if (composition->rhythmGrids.begin(),
                                   composition->rhythmGrids.end(),
                                   [voice] (const auto& candidate) { return candidate.voiceId == voice; });
    const auto* explicitGrid = grid != composition->rhythmGrids.end() ? &*grid : nullptr;
    RationalBeatTime measureStart (0, 1);
    std::uint32_t firstSlot = 1;
    for (std::uint32_t measure = 0; measure < guerrero::limits::kMaxRhythmMeasures; ++measure)
    {
        const auto meter = composition->meterForMeasure (measure);
        const RationalBeatTime beatDuration (4, meter.denominator);
        const auto measureEnd = measureStart + beatDuration * RationalBeatTime (meter.numerator, 1);
        const bool timeInMeasure = time && *time < measureEnd;
        for (std::uint32_t beat = 0; beat < meter.numerator; ++beat)
        {
            const auto count = subdivisionCount (explicitGrid, voice, measure, beat);

            if (timeInMeasure || (! time && slot < firstSlot + count))
            {
                const auto beatStart = measureStart + beatDuration * RationalBeatTime (beat, 1);
                if (! time || *time < beatStart + beatDuration)
                {
                    const auto step = beatDuration / RationalBeatTime (count, 1);
                    auto offset = time ? 0u : slot - firstSlot;
                    if (time)
                        while (offset + 1 < count
                               && beatStart + step * RationalBeatTime (offset + 1, 1) <= *time)
                            ++offset;
                    return RhythmAddress {firstSlot + offset, measure, beat, offset, count,
                                          beatStart + step * RationalBeatTime (offset, 1), step};
                }
            }
            firstSlot += count;
        }
        measureStart = measureEnd;
    }
    return std::nullopt;
}

void ScoreView::moveEditCursor (const RhythmAddress& position)
{
    editCursor = position;
    computeExtents();
    viewTimeOffset = position.start.toDouble() / timeEnd - 0.5 / viewTimeZoom;
    clampView();
    repaint();
}

void ScoreView::resetView()
{
    viewTimeZoom = 1.0;
    viewTimeOffset = 0.0;
    viewPitchZoom = 1.0;
    viewPitchOffset = 0.0;
    repaint();
}

bool ScoreView::frameTimeRange (guerrero::RationalBeatTime start, guerrero::RationalBeatTime duration)
{
    const auto end = start + duration;
    if (! start.isValid() || ! duration.isValid() || ! end.isValid()
        || start < guerrero::RationalBeatTime (0, 1) || ! (start < end))
        return false;

    const double centre = start.toDouble() + duration.toDouble() * 0.5;
    viewTimeZoom = juce::jlimit (1.0, 32.0, timeEnd / (duration.toDouble() * 1.1));
    viewTimeOffset = centre / timeEnd - 0.5 / viewTimeZoom;
    clampView();
    repaint();
    return true;
}

void ScoreView::clampView()
{
    viewTimeZoom = juce::jlimit (1.0, 32.0, viewTimeZoom);
    viewPitchZoom = juce::jlimit (1.0, 16.0, viewPitchZoom);
    viewTimeOffset = juce::jlimit (0.0, juce::jmax (0.0, 1.0 - 1.0 / viewTimeZoom),
                                   viewTimeOffset);
    viewPitchOffset = juce::jlimit (0.0, juce::jmax (0.0, 1.0 - 1.0 / viewPitchZoom),
                                    viewPitchOffset);
}

void ScoreView::zoomTime (double factor)
{
    if (! std::isfinite (factor) || factor <= 0.0) return;
    viewTimeZoom = juce::jlimit (1.0, 32.0, viewTimeZoom / factor);
    clampView();
    repaint();
}

void ScoreView::zoomPitch (double factor)
{
    if (! std::isfinite (factor) || factor <= 0.0) return;
    viewPitchZoom = juce::jlimit (1.0, 16.0, viewPitchZoom / factor);
    clampView();
    repaint();
}

void ScoreView::panTime (double fraction)
{
    if (! std::isfinite (fraction)) return;
    viewTimeOffset += fraction / juce::jmax (1.0, viewTimeZoom);
    clampView();
    repaint();
}

void ScoreView::panPitch (double fraction)
{
    if (! std::isfinite (fraction)) return;
    viewPitchOffset += fraction / juce::jmax (1.0, viewPitchZoom);
    clampView();
    repaint();
}

void ScoreView::clearSelection()
{
    if (selection.empty()) return;
    selection.clear();
    cachedSelectionRange.reset();
    if (onSelectionChanged) onSelectionChanged();
    repaint();
}

bool ScoreView::isSelected (bool secondLayer, guerrero::EventId id) const
{
    return std::any_of (selection.begin(), selection.end(),
                        [secondLayer, id] (const EventRef& ref)
                        {
                            return ref.secondLayer == secondLayer
                                   && ref.id == id;
                        });
}

void ScoreView::selectTreeEvents (const std::vector<EventRef>& events, bool isolate)
{
    treeFilter.clear();
    if (isolate)
        for (const auto& event : events)
            treeFilter.emplace (event.secondLayer, event.id);
    selection = events;
    cachedSelectionRange.reset();
    hoveredEvent = -1;
    cacheMonoDynamics();
    if (onSelectionChanged)
        onSelectionChanged();
    repaint();
}

bool ScoreView::eventIsVisible (const guerrero::MusicalEvent& event, bool secondLayer) const
{
    return voiceIsVisible (event.voiceId)
        && filterIncludes (scoreMaterialRanges, event.materialId)
        && (treeFilter.empty() || treeFilter.count ({secondLayer, event.id}) != 0);
}

const std::vector<guerrero::QuarterTonePitch>& ScoreView::displayedChordTones (
    const guerrero::MusicalEvent& event) const
{
    static const std::vector<guerrero::QuarterTonePitch> empty;
    return completePitchInformation ? event.chord : empty;
}

void ScoreView::setShowGraceNotes (bool on)
{
    if (showGraceNotes == on)
        return;
    showGraceNotes = on;
    refreshHoveredEvent();
}

void ScoreView::setCompletePitchInformation (bool on)
{
    if (completePitchInformation == on)
        return;
    completePitchInformation = on;
    refreshHoveredEvent();
}

void ScoreView::refreshHoveredEvent()
{
    hoveredEvent = -1;
    if (plotPointer && (plotArea().contains (*plotPointer) || durationOverviewArea().contains (*plotPointer)))
        findEventAt (*plotPointer, hoveredSecondLayer, hoveredEvent);
    repaint();
    if (verticalStaffWindow && verticalStaffWindow->isVisible())
        verticalStaffWindow->getContentComponent()->repaint();
}

bool ScoreView::findEventAt (juce::Point<float> pos, bool& secondLayer,
                             int& index) const
{
    secondLayer = false;
    index = -1;
    if (composition == nullptr)
        return false;
    const auto overview = durationOverviewArea();
    // A ring sits above the line but inside the sounding note's pick area.
    // Prefer a direct hit on the ring, even if the sustained note comes later.
    if (durationLines && showGraceNotes && (overview.contains (pos) || (! showPitch && ! showStaff)))
    {
        const auto area = overview.contains (pos) ? overview : plotArea();
        const auto hitRing = [&] (const auto& events, bool overlay)
        {
            for (int i = (int) events.size() - 1; i >= 0; --i)
            {
                const auto& event = events[(size_t) i];
                if (event.isGraceNote() && eventIsVisible (event, overlay)
                    && durationGraceRing (event, area).contains (pos))
                {
                    index = i;
                    secondLayer = overlay;
                    return true;
                }
            }
            return false;
        };
        if ((showSecondLayer && hitRing (composition->secondLayer, true)) || hitRing (composition->events, false))
            return true;
    }
    const auto contains = [this, pos, overview] (const guerrero::MusicalEvent& event)
    {
        if (overview.contains (pos))
            return durationLaneBounds (event, overview, true).contains (pos);
        const auto bounds = eventRect (event);
        if (bounds.isEmpty())
            return false;
        if (durationLines && event.isGraceNote() && ! showPitch && ! showStaff)
            return bounds.contains (pos);
        if (bounds.expanded (4.0f).contains (pos))
            return true;
        if (! showStaff && ! showPitch)
            return false;
        const auto& tones = displayedChordTones (event);
        return std::any_of (tones.begin(), tones.end(), [&] (const auto& pitch)
        {
            const float y = showStaff
                ? staffY (pitch.value, (int) event.voiceId, event.prefersFlats())
                : yForPitch (pitch.value);
            return bounds.withCentre ({bounds.getCentreX(), y})
                .expanded (4.0f).contains (pos);
        });
    };
    if (showSecondLayer)
    {
        for (int i = (int) composition->secondLayer.size() - 1; i >= 0; --i)
        {
            const auto& event = composition->secondLayer[(size_t) i];
            if (! eventIsVisible (event, true))
                continue;
            if (contains (event))
            {
                secondLayer = true;
                index = i;
                return true;
            }
        }
    }
    for (int i = (int) composition->events.size() - 1; i >= 0; --i)
    {
        const auto& event = composition->events[(size_t) i];
        if (! eventIsVisible (event, false))
            continue;
        if (contains (event))
        {
            secondLayer = false;
            index = i;
            return true;
        }
    }
    return false;
}

juce::Rectangle<float> ScoreView::eventBounds (int index, bool secondLayer) const
{
    if (composition == nullptr)
        return {};
    const auto& events = secondLayer ? composition->secondLayer
                                     : composition->events;
    if (index < 0 || index >= (int) events.size() || ! inSystem (events[(size_t) index].voiceId))
        return {};
    return eventRect (events[(size_t) index]);
}

void ScoreView::selectEvent (bool secondLayer, int index, bool toggle)
{
    if (composition == nullptr)
        return;
    const auto& list = secondLayer ? composition->secondLayer
                                   : composition->events;
    if (index < 0 || index >= (int) list.size() || ! inSystem (list[(size_t) index].voiceId))
        return;
    const EventRef ref{secondLayer, list[(size_t) index].id};
    if (toggle)
    {
        const auto it = std::find (selection.begin(), selection.end(), ref);
        if (it != selection.end())
            selection.erase (it);
        else
            selection.push_back (ref);
    }
    else
    {
        selection.clear();
        selection.push_back (ref);
    }
    cachedSelectionRange.reset();
    if (onSelectionChanged)
        onSelectionChanged();
    grabKeyboardFocus();
    repaint();
}

void ScoreView::setModulationTint (const std::vector<guerrero::EventId>& ids)
{
    modulationTint = ids;
    refreshHoveredEvent();
}

// One-dimensional Brownian readings emit one event per point. Voices
// interleave in onset order, so count positions separately within each voice.
static void findBrownianPoints (const guerrero::generator::GeneratorProvenance& recipe,
                                const std::vector<guerrero::MusicalEvent>& events,
                                const std::vector<size_t>* indices, std::vector<size_t>& result)
{
    if (recipe.generatorId != "brownian-3d")
        return;
    const auto reading = recipe.params.find ("brownianReading");
    if (reading == recipe.params.end() || (reading->second.text != "x" && reading->second.text != "y"
                                           && reading->second.text != "z"))
        return;
    const auto passes = recipe.params.find ("iterations");
    const auto depth = passes == recipe.params.end() ? 5.0
        : passes->second.kind == guerrero::generator::GeneratorParam::Kind::Integer
            ? (double) passes->second.integer : passes->second.number;
    if (! (depth >= 0 && depth <= 10) || std::floor (depth) != depth)
        return;
    const size_t divisions = size_t {1} << (int) depth;
    const auto setting = recipe.params.find ("brownianIndependentSegments");
    const bool independent = setting != recipe.params.end() && setting->second.boolean;
    std::map<guerrero::VoiceId, size_t> next;
    const auto count = indices ? indices->size() : events.size();
    for (size_t i = 0; i < count; ++i)
    {
        const auto index = indices ? (*indices)[i] : i;
        const auto offset = next[events[index].voiceId]++ % (divisions + (independent ? 1 : 0));
        if (offset == 0 || offset == divisions)
            result.push_back (index);
    }
}

void ScoreView::setShowBrownianPoints (bool on)
{
    showBrownianPoints = on;
    cacheBrownianPoints();
    repaint();
}

void ScoreView::cacheBrownianPoints()
{
    modelPoints.clear();
    if (! showBrownianPoints || ! composition || composition->generatorPassages.empty())
        return;
    const auto& events = composition->events;
    std::map<guerrero::EventId, size_t> byId;
    for (size_t i = 0; i < events.size(); ++i)
        byId.emplace (events[i].id, i);
    size_t remaining = events.size();
    for (const auto& passage : composition->generatorPassages)
    {
        if (passage.recipe.generatorId != "brownian-3d" || passage.eventCount > remaining
            || guerrero::generator::hashRecipe (passage.recipe) != passage.recipeHash)
            continue;
        // Score order can change on save. Reassemble the original ID range
        // and suppress annotations when a deletion or edit invalidates it.
        std::vector<size_t> indices;
        std::vector<guerrero::MusicalEvent> original;
        auto found = byId.lower_bound (passage.firstEventId);
        for (size_t i = 0; i < passage.eventCount && found != byId.end(); ++i, ++found)
        {
            if (found->first != passage.firstEventId + i)
                break;
            indices.push_back (found->second);
            original.push_back (events[found->second]);
        }
        if (indices.size() == passage.eventCount)
        {
            remaining -= indices.size();
            if (guerrero::hashEventList (original) == passage.eventHash)
                findBrownianPoints (passage.recipe, events, &indices, modelPoints);
        }
    }
}

void ScoreView::setPreviewEvents (
    const std::vector<guerrero::MusicalEvent>* events, bool useMaterials,
    const guerrero::generator::GeneratorProvenance* recipe)
{
    previewEvents = events;
    previewModelPoints.clear();
    if (events && recipe)
        findBrownianPoints (*recipe, *events, nullptr, previewModelPoints);
    usePreviewMaterials = useMaterials;
    computeExtents();
    repaint();
}

void ScoreView::computeExtents()
{
    timeEnd = 4.0;
    pitchLo = 0;
    pitchHi = 127;
    voices.clear();
    measureStarts.clear();
    hoveredEvent = -1;

    if (composition == nullptr)
        return;

    bool havePitch = false;
    auto addTime = [this] (double t)
    {
        if (std::isfinite (t) && t > timeEnd)
            timeEnd = t;
    };
    if (editCursor)
        addTime ((editCursor->start + editCursor->duration).toDouble());

    std::vector<int> seen;
    const auto includePitch = [&] (int value)
    {
        if (! havePitch)
        {
            pitchLo = pitchHi = value;
            havePitch = true;
        }
        else
        {
            pitchLo = std::min (pitchLo, value);
            pitchHi = std::max (pitchHi, value);
        }
    };
    const auto includeEvents = [&] (const auto& events)
    {
        for (const auto& event : events)
        {
            addTime (event.startTime.toDouble() + event.duration.toDouble());
            if (! inSystem (event.voiceId))
                continue;
            if (! systemVoices)
                seen.push_back ((int) event.voiceId);
            if (event.pitch)
                includePitch (event.pitch->value);
            for (const auto& pitch : event.chord)
                includePitch (pitch.value);
        }
    };
    includeEvents (composition->events);
    includeEvents (composition->secondLayer);
    if (previewEvents != nullptr)
        includeEvents (*previewEvents);
    for (const auto& mass : composition->masses)
        addTime (mass.startTime.toDouble() + mass.duration.toDouble());
    for (const auto& section : composition->sections)
        addTime (section.startTime.toDouble() + section.duration.toDouble());
    for (const auto& segment : composition->segmentations)
    {
        addTime (segment.sourceStart.toDouble() + segment.sourceDuration.toDouble());
        addTime (segment.destinationStart.toDouble()
                 + guerrero::resolvedDestinationDuration (segment).toDouble());
    }

    if (! havePitch)
    {
        pitchLo = 0;
        pitchHi = 127;
    }
    if (pitchHi <= pitchLo)
        pitchHi = pitchLo + 1;
    pitchLo -= 2;
    pitchHi += 2;

    if (systemVoices)
        for (const auto voice : *systemVoices)
            seen.push_back ((int) voice);
    std::sort (seen.begin(), seen.end());
    seen.erase (std::unique (seen.begin(), seen.end()), seen.end());
    voices = std::move (seen);

    const auto& targets = composition->densityTargets;
    size_t plannedMeasures = targets.empty() ? 0 : (size_t) targets.rbegin()->first + 1;
    for (const auto& grid : composition->rhythmGrids)
        plannedMeasures = std::max (plannedMeasures, grid.measures.size());
    double t = 0.0;
    for (uint32_t measure = 0; measure < guerrero::limits::kMaxRhythmMeasures
            && (t < timeEnd + 1.0e-9 || measure < plannedMeasures); ++measure)
    {
        measureStarts.push_back (t);
        const guerrero::ResolvedMeter meter = composition->meterForMeasure (measure);
        t += 4.0 * static_cast<double> (meter.numerator)
             / static_cast<double> (meter.denominator);
        if (measure + 1 == plannedMeasures)
            addTime (t);
    }

    // Drop selected events that disappeared after an edit.
    if (! selection.empty())
    {
        auto stillThere = [this] (const EventRef& ref)
        {
            const auto& list = ref.secondLayer ? composition->secondLayer
                                               : composition->events;
            return std::any_of (
                list.begin(), list.end(),
                [&ref] (const guerrero::MusicalEvent& event)
                { return event.id == ref.id; });
        };
        const auto before = selection.size();
        cachedSelectionRange.reset();
        selection.erase (
            std::remove_if (selection.begin(), selection.end(),
                            [&stillThere] (const EventRef& ref)
                            { return ! stillThere (ref); }),
            selection.end());
        if (selection.size() != before && onSelectionChanged)
            onSelectionChanged();
    }
    if (selectedSegmentId != 0)
    {
        const bool stillThere = std::any_of (
            composition->segmentations.begin(), composition->segmentations.end(),
            [this] (const guerrero::Segmentation& segment)
            { return segment.id == selectedSegmentId; });
        if (! stillThere)
            selectedSegmentId = 0;
    }
    clampView();
}

const guerrero::Segmentation* ScoreView::findSelectedSegment() const
{
    if (composition == nullptr || selectedSegmentId == 0)
        return nullptr;
    for (const auto& segment : composition->segmentations)
        if (segment.id == selectedSegmentId)
            return &segment;
    return nullptr;
}

juce::Rectangle<float> ScoreView::plotArea() const
{
    auto area = timelineArea();
    area.removeFromBottom (bottomMeasureBarArea().getHeight());
    if (const auto overview = durationOverviewArea(); ! overview.isEmpty())
        area.removeFromTop (overview.getHeight() + 4.0f);
    return area;
}

juce::Rectangle<float> ScoreView::durationOverviewArea() const
{
    auto area = timelineArea();
    area.removeFromBottom (bottomMeasureBarArea().getHeight());
    if (! showDurationOverview || ! (showPitch || showStaff) || area.getHeight() < 90.0f)
        return {};
    return area.removeFromTop (std::min (96.0f, area.getHeight() * 0.30f));
}

juce::Rectangle<float> ScoreView::bottomMeasureBarArea() const
{
    auto area = timelineArea();
    return showMeasures && measureBarBelowScore && area.getHeight() >= 78.0f
        ? area.removeFromBottom (28.0f) : juce::Rectangle<float> {};
}

void ScoreView::drawBottomMeasureBar (juce::Graphics& g, juce::Rectangle<float> ruler) const
{
    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (ruler.toNearestInt());
    g.setColour (juce::Colour (0xff0b0d11));
    g.fillRect (ruler);
    const juce::Font font (juce::FontOptions (11.0f));
    g.setFont (font);
    for (size_t i = 0; i < measureStarts.size(); ++i)
    {
        const auto barX = xForTime (measureStarts[i]);
        const auto right = i + 1 < measureStarts.size() ? std::min (ruler.getRight(), xForTime (measureStarts[i + 1]))
                                                        : ruler.getRight();
        if (right <= ruler.getX())
            continue;
        if (barX >= ruler.getRight())
            break;
        const auto left = std::max (ruler.getX(), barX);
        const auto width = (int) (right - left) - 4;
        const auto index = (std::uint32_t) i;
        const auto number = juce::String (composition->measureNumber (index));
        const auto meter = composition->meterForMeasure (index);
        const auto signature = juce::String (meter.numerator) + "/" + juce::String (meter.denominator);
        g.setColour (juce::Colour (0xff50525e));
        g.drawVerticalLine ((int) barX, ruler.getY(), ruler.getBottom());
        if (juce::GlyphArrangement::getStringWidthInt (font, number) <= width)
        {
            g.setColour (juce::Colour (0xffaeb4c4));
            g.drawText (number, (int) left + 2, (int) ruler.getY(), width, 14, juce::Justification::centredLeft);
        }
        if (juce::GlyphArrangement::getStringWidthInt (font, signature) <= width)
        {
            g.setColour (juce::Colour (0xff7fd8e8));
            g.drawText (signature, (int) left + 2, (int) ruler.getY() + 14, width, 14, juce::Justification::centredLeft);
        }
    }
}

juce::Rectangle<float> ScoreView::timelineArea() const
{
    auto r = getLocalBounds().toFloat().reduced (8.0f);
    r.removeFromBottom (38.0f);
    if (showTempi)
        r.removeFromTop (kTempoRulerHeight);
    if (showDynamics && ! dynamicsBesideNotes)
        r.removeFromTop (kDynamicsRulerHeight);
    const auto staff = verticalStaffArea();
    if (! staff.isEmpty())
        r.removeFromRight (staff.getWidth() + 6.0f);
    return r;
}

void ScoreView::setShowVerticalStaff (bool on)
{
    showVerticalStaff = on;
    if (! on && (! verticalStaffWindow || ! verticalStaffWindow->isVisible()))
    {
        verticalStaffHeldBeat.reset();
        verticalStaffPinnedBeat.reset();
        verticalStaffFirstRow = 0;
        if (verticalStaffWindow)
            static_cast<VerticalStaffWindow*> (verticalStaffWindow.get())->resetScroll();
    }
    repaint();
}

void ScoreView::resetStaffRows()
{
    verticalStaffFirstRow = 0;
    if (verticalStaffWindow)
        static_cast<VerticalStaffWindow*> (verticalStaffWindow.get())->resetScroll();
    repaint();
}

void ScoreView::setCombineStaffVoices (bool on)
{
    combineStaffVoices = on;
    resetStaffRows();
}

void ScoreView::showVerticalStaffWindow()
{
    if (composition == nullptr)
        return;
    if (! verticalStaffWindow)
        verticalStaffWindow = std::make_unique<VerticalStaffWindow> (*this);
    verticalStaffWindow->setVisible (true);
    verticalStaffWindow->toFront (true);
}

void ScoreView::setPlotTint (std::optional<juce::Colour> tint)
{
    plotTint = tint;
    repaint();
}

juce::Rectangle<float> ScoreView::verticalStaffArea() const
{
    if (! showVerticalStaff)
        return {};
    auto area = getLocalBounds().toFloat().reduced (8.0f);
    area.removeFromBottom (38.0f);
    if (area.getWidth() < 224.0f || area.getHeight() < 85.0f)
        return {};
    return area.removeFromRight (juce::jlimit (88.0f, 132.0f, area.getWidth() * 0.24f));
}

guerrero::RationalBeatTime ScoreView::verticalStaffBeat() const
{
    if (verticalStaffPinnedBeat)
        return *verticalStaffPinnedBeat;
    if (verticalStaffHeldBeat)
        return *verticalStaffHeldBeat;
    if (plotPointer)
    {
        const auto plot = plotArea();
        if (plot.contains (*plotPointer) || durationOverviewArea().contains (*plotPointer))
        {
            // Staff heads extend to both sides of their exact onset. Duration
            // bars still track time continuously across the sounding span.
            const bool overStaff = showStaff && plot.contains (*plotPointer);
            if (showGraceNotes || overStaff)
            {
                bool secondLayer = false;
                int index = -1;
                if (findEventAt (*plotPointer, secondLayer, index))
                {
                    const auto& events = secondLayer ? composition->secondLayer : composition->events;
                    const auto& event = events[(size_t) index];
                    if (event.isGraceNote() || (overStaff && event.pitch))
                        return event.startTime;
                }
            }
            const auto time = timeEnd * (viewTimeOffset
                + (plotPointer->x - plot.getX()) / (plot.getWidth() * viewTimeZoom));
            const auto ticks = std::llround (std::clamp (time, 0.0, 9.0e12) * 1.0e6);
            return {ticks, 1000000};
        }
    }
    if (editCursor)
        return editCursor->start;
    if (! selection.empty())
    {
        const auto& ref = selection.back();
        const auto& events = ref.secondLayer ? composition->secondLayer : composition->events;
        const auto event = std::find_if (events.begin(), events.end(), [&ref] (const auto& candidate)
                                         { return candidate.id == ref.id; });
        if (event != events.end())
            return event->startTime;
    }
    return {};
}

std::vector<std::pair<int, bool>> ScoreView::verticalStaffNotesAt (guerrero::RationalBeatTime beat) const
{
    std::set<std::pair<int, bool>> notes;
    for (const auto& [voice, heads] : verticalStaffVoicesAt (beat))
        for (const auto& head : heads)
            notes.insert (head.first);
    return {notes.begin(), notes.end()};
}

std::map<guerrero::VoiceId, ScoreView::StaffNoteColours> ScoreView::verticalStaffVoicesAt (
    guerrero::RationalBeatTime beat) const
{
    std::map<guerrero::VoiceId, StaffNoteColours> guideVoices;
    if (composition == nullptr)
        return {};
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! eventIsVisible (event, secondLayer) || (event.isGraceNote() && ! showGraceNotes))
                continue;
            // Voice zero is reserved for the combined snapshot. Collect both
            // layers in display order so a unison keeps its first colour.
            auto& notes = guideVoices[combineStaffVoices ? 0 : event.voiceId];
            if (! event.pitch || beat < event.startTime)
                continue;
            const bool active = event.isGraceNote() ? event.startTime == beat
                                                    : beat < event.startTime + event.duration;
            if (! active)
                continue;
            const auto spelling = event.prefersFlats();
            const auto colour = eventColour (event, juce::Colour (0xffd0d4de), secondLayer, beat);
            const auto add = [&] (guerrero::QuarterTonePitch pitch)
            {
                // Natural notes have identical spelling under either preference.
                // Keep the first visible colour but retain distinct enharmonics.
                if (notes.count ({pitch.value, ! spelling}) != 0
                    && guerrero::spellQuarterTonePitch (pitch, spelling).accidentalQuarters == 0)
                    return;
                notes.try_emplace ({pitch.value, spelling}, colour);
            };
            add (*event.pitch);
            for (const auto tone : displayedChordTones (event))
                add (tone);
        }
    };
    collect (composition->events, false);
    if (showSecondLayer)
        collect (composition->secondLayer, true);
    return guideVoices;
}

std::vector<ScoreView::VerticalStaffRow> ScoreView::verticalStaffRows (
    guerrero::RationalBeatTime beat, juce::Rectangle<float> area, bool compact) const
{
    // Use the smallest visible lane so scrolling never changes the packing.
    const auto content = area.getHeight() - kVerticalStaffHeading;
    const auto lanes = compact ? 1 : std::max (1, (int) content / kVerticalStaffRow);
    const StaffGeometry geometry (std::min (393.0f, content / (float) lanes) - 24.0f);
    const float width = area.getWidth() - 16.0f;
    std::vector<VerticalStaffRow> rows;
    for (const auto& [voice, notes] : verticalStaffVoicesAt (beat))
    {
        std::map<int, StaffNoteColours> registers;
        if (notes.empty())
            registers[0] = {};
        for (const auto& [note, colour] : notes)
        {
            const auto written = guerrero::spellQuarterTonePitch ({note.first}, note.second);
            const auto line = written.octave * 7 + written.step;
            const auto octaveOffset =
                line < kVerticalStaffLowestLine ? -((kVerticalStaffLowestLine - line + 6) / 7)
                : line > kVerticalStaffHighestLine ? (line - kVerticalStaffHighestLine + 6) / 7
                                                   : 0;
            registers[octaveOffset].emplace (note, colour);
        }
        for (const auto& [octave, registerNotes] : registers)
        {
            const auto first = rows.size();
            rows.push_back ({voice, octave, {}});
            for (const auto& [note, colour] : registerNotes)
            {
                const auto written = guerrero::spellQuarterTonePitch ({note.first}, note.second);
                const int line = (written.octave - octave) * 7 + written.step;
                const auto dy = geometry.offset (registerForLine (line), line);
                const float h = written.accidentalQuarters == 0 ? 8.0f : 15.0f;
                const float w = written.accidentalQuarters == 0 ? 12.0f : 26.0f;
                juce::Rectangle<float> slot (26.0f, dy - h * 0.5f, w, h);
                for (auto i = first; ; ++i)
                {
                    if (i == rows.size())
                        rows.push_back ({voice, octave, {}});
                    slot.setX (26.0f);
                    for (;;)
                    {
                        const auto& heads = rows[i].heads;
                        const auto overlap = std::find_if (heads.begin(), heads.end(),
                            [&] (const auto& prior) { return slot.intersects (prior.slot); });
                        if (overlap == heads.end())
                            break;
                        slot.setX (overlap->slot.getRight());
                    }
                    if (slot.getRight() <= width || rows[i].heads.empty())
                    {
                        rows[i].heads.push_back ({line, written.accidentalQuarters, colour, slot});
                        break;
                    }
                }
            }
            for (auto i = first; i < rows.size(); ++i)
            {
                rows[i].part = (int) (i - first + 1);
                rows[i].parts = (int) (rows.size() - first);
            }
        }
    }
    return rows;
}

juce::Rectangle<float> ScoreView::staffPinBounds (juce::Rectangle<float> area) const
{
    return area.withHeight ((float) kVerticalStaffHeading).toNearestInt().reduced (3, 3)
               .removeFromRight (verticalStaffPinnedBeat ? 36 : 24).toFloat();
}

juce::Rectangle<int> ScoreView::staffStepBounds (juce::Rectangle<float> area, bool forward) const
{
    const auto pin = staffPinBounds (area).toNearestInt();
    return {forward ? pin.getX() - 18 : juce::roundToInt (area.getX()) + 3, pin.getY(), 18, pin.getHeight()};
}

bool ScoreView::handleStaffHeading (juce::Rectangle<float> area, juce::Point<float> pos)
{
    if (area.isEmpty())
        return false;
    if (staffPinBounds (area).contains (pos))
    {
        toggleStaffPin();
        return true;
    }
    if (combineStaffVoices)
        for (const bool forward : {false, true})
            if (staffStepBounds (area, forward).toFloat().contains (pos))
            {
                stepStaff (forward);
                return true;
            }
    return false;
}

void ScoreView::stepStaff (bool forward)
{
    if (! composition)
        return;
    const auto current = verticalStaffBeat();
    std::optional<guerrero::RationalBeatTime> next;
    const auto scan = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            const auto time = event.startTime;
            if (! event.pitch || (event.isGraceNote() && ! showGraceNotes)
                || ! eventIsVisible (event, secondLayer))
                continue;
            if (forward ? current < time && (! next || time < *next)
                        : time < current && (! next || *next < time))
                next = time;
        }
    };
    scan (composition->events, false);
    if (showSecondLayer)
        scan (composition->secondLayer, true);
    if (! next)
        return;
    verticalStaffHeldBeat = next;
    if (verticalStaffPinnedBeat)
        verticalStaffPinnedBeat = next;
    resetStaffRows();
}

void ScoreView::toggleStaffPin()
{
    if (composition == nullptr)
        return;
    verticalStaffHeldBeat = verticalStaffBeat();
    if (verticalStaffPinnedBeat)
        verticalStaffPinnedBeat.reset();
    else
        verticalStaffPinnedBeat = verticalStaffHeldBeat;
    plotPointer.reset();
    repaint();
}

void ScoreView::scrollStaff (juce::Rectangle<float> area, int& firstRow, double amount, bool compact) const
{
    if (composition == nullptr || std::abs (amount) < 1.0e-6)
        return;
    const auto rows = compact ? 1 : std::max (1, ((int) area.getHeight() - kVerticalStaffHeading) / kVerticalStaffRow);
    const auto staves = verticalStaffRows (verticalStaffBeat(), area, compact);
    const auto maxFirst = std::max (0, (int) staves.size() - rows);
    firstRow = std::clamp (std::min (firstRow, maxFirst) + (amount > 0.0 ? -1 : 1), 0, maxFirst);
}

void ScoreView::drawVerticalStaff (juce::Graphics& g, juce::Rectangle<float> area, int& firstRow, bool compact) const
{
    if (area.isEmpty())
        return;
    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (area.toNearestInt());
    g.setColour (juce::Colours::black);
    g.fillRect (area);
    g.setColour (juce::Colour (0xff414756));
    g.drawRect (area, 1.0f);

    if (composition == nullptr)
        return;
    const auto beat = verticalStaffBeat();
    const auto staves = verticalStaffRows (beat, area, compact);
    if (compact && ! verticalStaffPinnedBeat && hoveredEvent >= 0)
    {
        const auto& events = hoveredSecondLayer ? composition->secondLayer : composition->events;
        if ((size_t) hoveredEvent < events.size())
        {
            const auto& event = events[(size_t) hoveredEvent];
            if (event.pitch && eventIsVisible (event, hoveredSecondLayer))
            {
                auto target = *event.pitch;
                if (plotPointer && plotArea().contains (*plotPointer) && (showStaff || showPitch))
                {
                    const auto distance = [&] (guerrero::QuarterTonePitch tone)
                    {
                        const auto y = showStaff ? staffY (tone.value, (int) event.voiceId, event.prefersFlats())
                                                 : yForPitch (tone.value);
                        return std::abs (y - plotPointer->y);
                    };
                    // Identical staff positions keep the first written tone.
                    for (const auto tone : displayedChordTones (event))
                        if (distance (tone) < distance (target))
                            target = tone;
                }
                const auto pitch = guerrero::spellQuarterTonePitch (target, event.prefersFlats());
                const auto match = std::find_if (staves.begin(), staves.end(), [&] (const auto& row)
                {
                    if (! combineStaffVoices && row.voice != event.voiceId)
                        return false;
                    return std::any_of (row.heads.begin(), row.heads.end(), [&] (const auto& head)
                    {
                        return head.line + row.octaveOffset * 7 == pitch.octave * 7 + pitch.step
                            && head.accidental == pitch.accidentalQuarters;
                    });
                });
                if (match != staves.end())
                    firstRow = (int) (match - staves.begin());
            }
        }
    }
    g.setColour (juce::Colour (0xffd0d4de));
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    auto heading = area.withHeight ((float) kVerticalStaffHeading).toNearestInt().reduced (3, 3);
    const auto pin = staffPinBounds (area).toNearestInt();
    heading.setRight (pin.getX());
    if (combineStaffVoices)
    {
        for (const bool forward : {false, true})
        {
            const auto button = staffStepBounds (area, forward);
            const auto x = (float) button.getCentreX();
            const auto y = (float) button.getCentreY();
            const float dx = forward ? 2.5f : -2.5f;
            g.drawLine (x - dx, y - 4, x + dx, y, 1.5f);
            g.drawLine (x + dx, y, x - dx, y + 4, 1.5f);
        }
        heading.reduce (18, 0);
    }
    const auto prefix = combineStaffVoices ? "" : "Beat ";
    g.drawFittedText (prefix + juce::String (beat.toDouble() + 1.0, 3),
                      heading, juce::Justification::centred, 1);
    g.setColour (juce::Colour (0xff414756));
    g.fillRoundedRectangle (pin.toFloat(), 3.0f);
    g.setColour (juce::Colour (0xffd0d4de));
    g.drawText (verticalStaffPinnedBeat ? "Unpin" : "Pin", pin, juce::Justification::centred);
    auto content = area.withTrimmedTop ((float) kVerticalStaffHeading);
    const auto rows = compact ? 1 : std::max (1, (int) content.getHeight() / kVerticalStaffRow);
    const auto maxFirst = std::max (0, (int) staves.size() - rows);
    const auto first = std::min (firstRow, maxFirst);
    const auto end = std::min (first + rows, (int) staves.size());
    if (end == first)
        return;
    // Keep the number of scrollable rows stable while giving sparse guides
    // up to a ten-pixel staff space (two diatonic steps).
    const auto rowHeight = std::min (393.0f, content.getHeight() / (float) (end - first));
    if (compact)
    {
        // Frame 162637 centres the four staves 4.5 pixels below the
        // window midpoint. The voice label takes 18 pixels above them.
        const auto laneTop = area.getCentreY() + 4.5f - (rowHeight + 18.0f) * 0.5f;
        content.removeFromTop (std::max (0.0f, laneTop - content.getY()));
    }
    for (int row = first; row < end; ++row)
    {
        const auto& staff = staves[(size_t) row];
        auto lane = content.removeFromTop (rowHeight);
        g.setColour (juce::Colour (0xff414756));
        g.drawHorizontalLine (juce::roundToInt (lane.getY()), lane.getX(), lane.getRight());
        g.setColour (juce::Colour (0xffd0d4de));
        juce::String label = combineStaffVoices ? juce::String ("Combined")
                                                : "Voice " + juce::String ((int) staff.voice);
        if (staff.octaveOffset != 0)
            label << "  " << (staff.octaveOffset > 0 ? "+" : "") << staff.octaveOffset << " oct";
        if (staff.parts > 1)
            label << "  " << staff.part << "/" << staff.parts;
        g.drawFittedText (label, lane.removeFromTop (18.0f).reduced (5.0f, 0).toNearestInt(),
                          juce::Justification::centredLeft, 1);
        drawVerticalStaffVoice (g, lane.reduced (8.0f, 3.0f), staff, compact);
    }
}

void ScoreView::drawVerticalStaffVoice (juce::Graphics& g, juce::Rectangle<float> music,
                                        const VerticalStaffRow& row, bool compact) const
{
    // Frame 162637 has ten pixels per staff space and 93 between centres.
    // In short panes compress the inter-staff gaps before shrinking the notes.
    const StaffGeometry geometry (music.getHeight());
    const auto step = geometry.step;
    const auto y = [&] (const VerticalStaffRegister& staff, int line)
    {
        return music.getCentreY() + geometry.offset (staff, line);
    };
    // In the narrow guide in frame 162637 the clefs occupy about 16 px
    // and the staff lines run from x=22 through x=103 in a 110 px window.
    const auto lineStart = music.getX() + (compact ? 14.0f : step * 5.0f);
    const auto lineEnd = music.getRight() + (compact ? 2.0f : 0.0f);
    for (const auto& staff : kVerticalStaffRegisters)
    {
        g.setColour (juce::Colours::white);
        for (int line = staff.bottomLine; line <= staff.bottomLine + 8; line += 2)
            g.drawHorizontalLine (juce::roundToInt (y (staff, line)), lineStart, lineEnd);
        const auto clefLine = staff.bottomLine + (staff.bass ? 6 : 2);
        g.setColour (juce::Colours::yellow);
        drawClef (g, staff.bass, music.getX() + (compact ? -2.0f : 1.0f), y (staff, clefLine),
                  step * (compact ? 1.36f : 2.0f));
        if (staff.transposition[0] == '\0')
            continue;
        if (compact && music.getHeight() >= 360.0f)
        {
            const auto labelY = staff.bass ? y (staff, staff.bottomLine) - 2.0f
                                           : y (staff, staff.bottomLine + 8) - 16.0f;
            g.drawText (juce::String (L"15\u00aa"), (int) music.getX() - 2, juce::roundToInt (labelY),
                        16, 14, juce::Justification::centred);
        }
        else
            g.drawText (staff.transposition, (int) music.getX() + (step < 4.0f ? 16 : 0),
                        juce::roundToInt (staff.bass ? music.getBottom() - 12.0f : music.getY() - 2.0f),
                        27, 14, juce::Justification::centredLeft);
    }

    float shift = music.getWidth() * 0.5f + 8.0f - 32.0f;
    const bool centreHeads = compact && std::none_of (row.heads.begin(), row.heads.end(),
        [] (const auto& head) { return head.slot.getX() > 26.0f; });
    for (const auto& head : row.heads)
        shift = std::min (shift, music.getWidth() - head.slot.getRight());
    // Finish ledger lines before drawing signs or heads in adjacent slots.
    for (bool ledgers : {true, false})
        for (const auto& head : row.heads)
        {
            const auto& staff = registerForLine (head.line);
            const auto py = y (staff, head.line);
            const auto x = centreHeads ? music.getCentreX() : music.getX() + shift + head.slot.getRight() - 6.0f;
            if (ledgers)
            {
                g.setColour (juce::Colours::white);
                drawStaffLedgerLines (g, head.line, staff.bottomLine, x, y (staff, staff.bottomLine), step * 2.0f);
                continue;
            }
            g.setColour (juce::Colours::black);
            g.fillEllipse (x - 6.0f, py - 3.5f, 12.0f, 7.0f);
            g.setColour (head.colour);
            g.fillEllipse (x - 5.0f, py - 2.5f, 10.0f, 5.0f);
            if (head.accidental != 0)
            {
                const juce::Rectangle<int> sign (juce::roundToInt (x) - 20, juce::roundToInt (py) - 7, 14, 14);
                g.setColour (juce::Colours::black);
                g.fillRect (sign);
                g.setColour (head.colour);
                if (compact && head.accidental == -2)
                {
                    // Single flat in frame 162603, just left of the centred head.
                    g.fillRect (x - 10.0f, py - 7.0f, 1.0f, 11.0f);
                    juce::Path bowl;
                    bowl.startNewSubPath (x - 9.5f, py);
                    bowl.cubicTo (x - 6.0f, py - 4.0f, x - 5.0f, py + 1.0f, x - 9.5f, py + 3.5f);
                    g.strokePath (bowl, juce::PathStrokeType (1.25f));
                }
                else
                    g.drawFittedText (accidentalText (head.accidental), sign, juce::Justification::centred, 1);
            }
        }
}

float ScoreView::xForTime (double beats) const
{
    const auto plot = plotArea();
    const double fraction = beats / juce::jmax (1.0e-9, timeEnd);
    return plot.getX()
           + static_cast<float> ((fraction - viewTimeOffset) * viewTimeZoom)
                 * plot.getWidth();
}

float ScoreView::yForPitch (int quarterTone) const
{
    const auto plot = plotArea();
    const float range = static_cast<float> (juce::jmax (1, pitchHi - pitchLo));
    const float base = static_cast<float> (quarterTone - pitchLo) / range;
    return plot.getBottom()
           - ((base - (float) viewPitchOffset) * (float) viewPitchZoom)
                 * plot.getHeight();
}

juce::String ScoreView::pointerPitchText() const
{
    if (! showPointerPitch || (! showPitch && ! showStaff) || composition == nullptr || ! plotPointer)
        return {};
    const auto plot = plotArea();
    if (! plot.contains (*plotPointer))
        return {};
    // A selected event is not a pointer hit. Use only the hovered layer.
    const auto& events = hoveredSecondLayer ? composition->secondLayer : composition->events;
    const auto* hit = hoveredEvent >= 0 && (size_t) hoveredEvent < events.size()
        && eventIsVisible (events[(size_t) hoveredEvent], hoveredSecondLayer)
        ? &events[(size_t) hoveredEvent] : nullptr;
    if (showStaff)
    {
        if (hit == nullptr || ! hit->pitch)
            return {};
        const auto bounds = eventRect (*hit);
        if (bounds.isEmpty() || std::abs (plotPointer->x - bounds.getCentreX()) > bounds.getWidth() / 2 + 1)
            return {};
        float nearest = 4.0f;
        juce::StringArray names;
        const auto consider = [&] (guerrero::QuarterTonePitch pitch)
        {
            const auto distance = std::abs (staffY (pitch.value, (int) hit->voiceId, hit->prefersFlats()) - plotPointer->y);
            if (distance > nearest)
                return;
            if (distance < nearest)
                names.clear();
            nearest = distance;
            names.add (pitchInformation (pitch, hit->prefersFlats()));
        };
        consider (*hit->pitch);
        for (const auto pitch : displayedChordTones (*hit))
            consider (pitch);
        return names.joinIntoString (" / ");
    }
    const double position = viewPitchOffset
        + (plot.getBottom() - plotPointer->y) / (plot.getHeight() * viewPitchZoom);
    const int value = pitchLo + juce::roundToInt (position * std::max (1, pitchHi - pitchLo));
    const bool preferFlats = hit && hit->pitch && hit->prefersFlats()
        && (hit->pitch->value == value || std::any_of (displayedChordTones (*hit).begin(),
            displayedChordTones (*hit).end(), [value] (const auto& pitch) { return pitch.value == value; }));
    return pitchInformation ({value}, preferFlats);
}

ScoreView::TupletGuides ScoreView::visibleTupletGuides() const
{
    TupletGuides guides;
    if (composition == nullptr || showStaff || (! showTuplets && ! showTupletMesh))
        return guides;

    const auto add = [&] (std::uint32_t measure, std::uint32_t beat,
                          std::uint32_t count, guerrero::VoiceId voice)
    {
        if (count >= 2 && measure < measureStarts.size()
            && beat < composition->meterForMeasure (measure).numerator)
            guides.try_emplace ({measure, beat}, TupletGuide {voice, count});
    };
    for (const auto& grid : composition->rhythmGrids)
        if (voiceIsVisible (grid.voiceId))
            for (const auto& measure : grid.measures)
                for (std::uint32_t beat = 0; beat < measure.subdivisions.size(); ++beat)
                    add (measure.measure, beat, measure.subdivisions[beat], grid.voiceId);

    for (const auto& event : composition->events)
        if (event.rhythmicProvenance && eventIsVisible (event, false))
            for (const auto& component : event.rhythmicProvenance->components)
                add (component.measure, component.beat, component.subdivisionCount, event.voiceId);
    return guides;
}

juce::Rectangle<float> ScoreView::tempoRulerArea() const
{
    if (! showTempi)
        return {};
    const auto bottom = timelineArea().getY() - (showDynamics && ! dynamicsBesideNotes ? kDynamicsRulerHeight : 0.0f);
    return plotArea().withY (bottom - kTempoRulerHeight).withHeight (kTempoRulerHeight);
}

void ScoreView::drawTempoRuler (juce::Graphics& g) const
{
    const auto ruler = tempoRulerArea().toNearestInt();
    juce::Graphics::ScopedSaveState clip (g);
    if (! g.reduceClipRegion (ruler))
        return;
    const juce::Font font (juce::FontOptions (12.0f));
    g.setFont (font);
    const juce::Colour ink (0xffd0d4de);
    int freeLeft = ruler.getX();
    const auto labelFor = [] (double bpm)
    {
        return juce::String::fromUTF8 ("\xe2\x99\xa9") + " = " + juce::String (bpm, 1);
    };
    const auto first = std::lower_bound (playbackTempi.begin(), playbackTempi.end(), ruler.getX(),
        [this] (const PlaybackTempo& tempo, int x) { return xForTime (tempo.beat) < x; });
    // Show the tempo carried in from the left without inventing a change tick.
    if (first != playbackTempi.begin() && std::prev (first)->explicitMarker)
    {
        const auto label = labelFor (std::prev (first)->bpm);
        const int width = juce::GlyphArrangement::getStringWidthInt (font, label) + 4;
        if (width <= ruler.getWidth()
            && (first == playbackTempi.end() || freeLeft + width + 6 <= xForTime (first->beat)))
        {
            g.setColour (ink.withAlpha (0.7f));
            g.drawText (label, freeLeft, ruler.getY(), width, 15, juce::Justification::centredLeft, false);
            freeLeft += width + 3;
        }
    }
    g.setColour (ink);
    for (auto it = first; it != playbackTempi.end(); ++it)
    {
        if (! it->explicitMarker)
            continue;
        const auto position = xForTime (it->beat);
        if (position >= ruler.getRight())
            break;
        const int x = (int) position;
        g.drawVerticalLine (x, (float) ruler.getBottom() - 5, (float) ruler.getBottom());
        const auto label = labelFor (it->bpm);
        const int width = juce::GlyphArrangement::getStringWidthInt (font, label) + 4;
        const int left = x + 3 + width <= ruler.getRight() ? x + 3 : x - width - 3;
        if (left < freeLeft)
            continue;
        g.drawText (label, left, ruler.getY(), width, 15, juce::Justification::centredLeft, false);
        freeLeft = left + width + 3;
    }
}

juce::String ScoreView::pointerTimeText() const
{
    if (! showPointerTime || composition == nullptr || ! plotPointer || playbackTempi.empty())
        return {};
    const auto plot = plotArea();
    if (! plot.contains (*plotPointer) && ! durationOverviewArea().contains (*plotPointer)
        && ! bottomMeasureBarArea().contains (*plotPointer) && ! tempoRulerArea().contains (*plotPointer))
        return {};
    auto x = plotPointer->x;
    if (tempoRulerArea().contains (*plotPointer))
    {
        // A tick occupies the pixel containing its fractional beat position.
        const auto nextPixel = std::floor (x) + 1.0f;
        const auto after = std::lower_bound (playbackTempi.begin(), playbackTempi.end(), nextPixel,
            [this] (const PlaybackTempo& tempo, float edge) { return xForTime (tempo.beat) < edge; });
        if (after != playbackTempi.begin() && std::prev (after)->explicitMarker)
        {
            const auto tick = xForTime (std::prev (after)->beat);
            if (tick >= nextPixel - 1.0f)
                x = tick;
        }
    }
    const auto nextMeasure = std::upper_bound (measureStarts.begin(), measureStarts.end(), x,
        [this] (float pointerX, double start) { return pointerX < xForTime (start); });
    if (nextMeasure == measureStarts.begin() || plot.getWidth() <= 0.0f)
        return {};
    const auto measure = (std::uint32_t) (nextMeasure - measureStarts.begin() - 1);
    const auto meter = composition->meterForMeasure (measure);
    const auto beat = std::clamp (timeEnd * (viewTimeOffset + (x - plot.getX()) / (plot.getWidth() * viewTimeZoom)),
                                 0.0, timeEnd);
    // Resolve the marker on the same pixel grid as the measure ruler.
    // Inverting a zoomed float x can put the pointer just before a marker.
    const auto nextTempo = std::upper_bound (playbackTempi.begin(), playbackTempi.end(), x,
        [this] (float pointerX, const PlaybackTempo& tempo) { return pointerX < xForTime (tempo.beat); });
    const auto& active = nextTempo == playbackTempi.begin() ? playbackTempi.front() : *std::prev (nextTempo);
    const auto seconds = elapsedSeconds (x == xForTime (active.beat) ? active.beat : beat);
    if (! std::isfinite (seconds) || seconds >= 9.0e15)
        return {};
    const auto ms = (juce::int64) std::llround (seconds * 1000.0);
    const auto bpm = active.bpm < 0.001 || active.bpm > 1.0e6 ? juce::String (active.bpm)
        : juce::String (active.bpm, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    return "m" + juce::String (composition->measureNumber (measure)) + "  "
        + juce::String (meter.numerator) + "/" + juce::String (meter.denominator) + "  "
        + juce::String (ms / 60000) + ":" + juce::String ((ms / 1000) % 60).paddedLeft ('0', 2)
        + "." + juce::String (ms % 1000).paddedLeft ('0', 3) + "  " + bpm + " BPM";
}

juce::String ScoreView::pointerTupletText (const TupletGuides& guides) const
{
    if (guides.empty() || ! plotPointer || ! plotArea().contains (*plotPointer))
        return {};

    const float x = plotPointer->x;
    const auto nextMeasure = std::upper_bound (measureStarts.begin(), measureStarts.end(), x,
        [this] (float pointerX, double start) { return pointerX < xForTime (start); });
    if (nextMeasure == measureStarts.begin())
        return {};
    const auto measure = static_cast<std::uint32_t> (nextMeasure - measureStarts.begin() - 1);
    const auto meter = composition->meterForMeasure (measure);
    const auto measureStart = measureStarts[measure];
    const double beatLength = 4.0 / meter.denominator;
    std::uint32_t beat = 0;
    while (beat < meter.numerator && x >= xForTime (measureStart + (beat + 1) * beatLength))
        ++beat;
    const auto guide = guides.find ({measure, beat});
    if (guide == guides.end())
        return {};

    const auto count = guide->second.count;
    const auto beatStart = measureStart + beat * beatLength;
    std::uint32_t position = 1;
    while (position < count
           && x >= xForTime (beatStart + static_cast<double> (position) / count * beatLength))
        ++position;
    return "Voice " + juce::String (guide->second.voice)
        + "  Measure " + juce::String (composition->measureNumber (measure))
        + "  Beat " + juce::String (beat + 1)
        + "  Tuplet " + juce::String (count)
        + "  Position " + juce::String (position);
}

juce::String ScoreView::selectionRangeText() const
{
    if (composition == nullptr || selection.size() < 2)
        return {};
    if (cachedSelectionRange)
        return *cachedSelectionRange;

    // Slot numbers belong to a voice. Resolve the outer onsets separately
    // for each grid, even when two voices start at precisely the same beat.
    using namespace guerrero;
    std::set<std::pair<bool, EventId>> selected;
    for (const auto& ref : selection)
        selected.emplace (ref.secondLayer, ref.id);
    std::map<VoiceId, std::pair<RationalBeatTime, RationalBeatTime>> spans;
    const auto collect = [&] (const auto& events, bool second)
    {
        for (const auto& event : events)
        {
            if (! selected.count ({second, event.id}))
                continue;
            auto& span = spans.try_emplace (event.voiceId, event.startTime, event.startTime).first->second;
            span.first = std::min (span.first, event.startTime);
            span.second = std::max (span.second, event.startTime);
        }
    };
    collect (composition->events, false);
    collect (composition->secondLayer, true);
    if (spans.empty())
        return {};
    juce::String text;
    text << "Y voices " << juce::String (spans.begin()->first) << "-" << juce::String (spans.rbegin()->first);
    std::uint32_t low = 0, high = 0;
    for (const auto& [voice, span] : spans)
    {
        const auto first = positionAtBeat (voice, span.first);
        const auto last = span.first == span.second ? first : positionAtBeat (voice, span.second);
        if (! first || ! last)
        {
            high = 0;
            break;
        }
        low = low == 0 ? first->slot : std::min (low, first->slot);
        high = std::max (high, last->slot);
    }
    if (high != 0)
        text << "  X slots " << juce::String (low) << "-" << juce::String (high);
    cachedSelectionRange = text;
    return text;
}

juce::String ScoreView::selectedPitchInformation() const
{
    if (composition == nullptr || selection.empty())
        return {};

    struct SelectedNote
    {
        const guerrero::MusicalEvent* event;
        bool secondLayer;
    };
    std::vector<SelectedNote> notes;
    std::set<std::pair<bool, guerrero::EventId>> selected;
    for (const auto& ref : selection)
        selected.emplace (ref.secondLayer, ref.id);
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
            if (event.pitch && selected.count ({secondLayer, event.id}) != 0)
                notes.push_back ({&event, secondLayer});
    };
    collect (composition->events, false);
    collect (composition->secondLayer, true);
    std::stable_sort (notes.begin(), notes.end(), [] (const auto& a, const auto& b)
    {
        return std::tie (a.event->startTime, a.event->voiceId, a.secondLayer, a.event->id)
             < std::tie (b.event->startTime, b.event->voiceId, b.secondLayer, b.event->id);
    });

    juce::StringArray lines;
    for (const auto& note : notes)
    {
        const auto& event = *note.event;
        juce::String position;
        position << "Beat " << juce::String (event.startTime.toDouble(), 3)
                 << "   Voice " << juce::String (event.voiceId)
                 << (note.secondLayer ? "   Layer 2" : "   Layer 1");
        if (event.isGraceNote())
            position << "   Grace";
        lines.add (position);
        lines.add ("    " + pitchInformation (*event.pitch, event.prefersFlats()));
        for (const auto& pitch : event.chord)
            lines.add ("    " + pitchInformation (pitch, event.prefersFlats()));
        lines.add (juce::String());
    }
    return lines.joinIntoString ("\n");
}

int ScoreView::voiceIndex (int voice) const
{
    const auto it = std::find (voices.begin(), voices.end(), voice);
    return it == voices.end() ? 0 : static_cast<int> (it - voices.begin());
}

float ScoreView::staffBandHeight() const
{
    return plotArea().getHeight()
           / static_cast<float> (juce::jmax (static_cast<size_t> (1), voices.size()));
}

float ScoreView::staffLineGap() const
{
    return juce::jmin (10.0f, staffBandHeight() / 8.0f);
}

float ScoreView::staffBottomLine (int voice) const
{
    const auto plot = plotArea();
    const float top = plot.getY() + static_cast<float> (voiceIndex (voice)) * staffBandHeight();
    return top + staffBandHeight() * 0.72f;
}

float ScoreView::staffY (int quarterTone, int voice, bool preferFlats) const
{
    const auto d = guerrero::spellQuarterTonePitch ({quarterTone}, preferFlats);
    const int diatonic = d.octave * 7 + d.step;
    return staffBottomLine (voice)
           - static_cast<float> (diatonic - staffBottomPitch()) * (staffLineGap() * 0.5f);
}

juce::Rectangle<float> ScoreView::eventRect (const guerrero::MusicalEvent& event) const
{
    const auto plot = plotArea();
    const double start = event.startTime.toDouble();
    const double end = start + event.duration.toDouble();
    const float x0 = xForTime (start);
    const float x1 = xForTime (end);
    const float width = juce::jmax (2.0f, x1 - x0);

    if (event.isGraceNote())
    {
        if (! showGraceNotes || event.isRest() || x0 < plot.getX() || x0 > plot.getRight())
            return {};
        if (! showPitch && ! showStaff)
            if (const auto ring = durationGraceRing (event, plot); ! ring.isEmpty())
                return ring;
        const int voice = (int) event.voiceId;
        const float laneHeight = plot.getHeight() / (float) juce::jmax (size_t {1}, voices.size());
        const float y = showStaff ? staffY (event.pitch->value, voice, event.prefersFlats())
            : showPitch ? yForPitch (event.pitch->value)
                        : plot.getY() + ((float) voiceIndex (voice) + 0.5f) * laneHeight;
        const float left = x0 >= plot.getX() + 10.0f ? x0 - 10.0f : x0 + 1.0f;
        return {left, y - 6.0f, 9.0f, 10.0f};
    }

    if (showStaff)
    {
        const int voice = static_cast<int> (event.voiceId);
        const float y = event.pitch.has_value()
                            ? staffY (event.pitch->value, voice, event.prefersFlats())
                            : staffBottomLine (voice) - 2.0f * staffLineGap();
        return { x0 - 5.0f, y - 4.0f, 10.0f, 8.0f };
    }

    if (showPitch)
    {
        if (! event.pitch.has_value())
            return { x0, plot.getBottom() - 5.0f, width, 3.0f };
        const float y = yForPitch (event.pitch->value);
        return { x0, y - 3.0f, width, 6.0f };
    }

    return durationLaneBounds (event, plot, false);
}

juce::Rectangle<float> ScoreView::durationGraceRing (const guerrero::MusicalEvent& event,
                                                     juce::Rectangle<float> area) const
{
    if (! durationLines || ! showGraceNotes || ! event.isGraceNote() || ! event.pitch || area.getWidth() < 6.0f)
        return {};
    const auto x = xForTime (event.startTime.toDouble());
    if (x < area.getX() || x > area.getRight())
        return {};
    const auto height = area.getHeight() / (float) std::max (size_t {1}, voices.size());
    const bool labels = showDynamics && dynamicsBesideNotes;
    const auto available = labels ? height - kDynamicLabelHeight - 3.0f : height;
    if (available < 14.0f)
        return {};
    const auto top = area.getY() + (float) voiceIndex ((int) event.voiceId) * height;
    const auto y = std::max (top, std::floor (top + available * 0.5f) - 9.0f);
    return {std::min (std::floor (x), area.getRight() - 6.0f), y, 6.0f, 6.0f};
}

static void drawGraceRing (juce::Graphics& g, juce::Rectangle<float> ring)
{
    g.setColour (juce::Colour (0xff61d879));
    g.drawEllipse (ring.reduced (0.6f), 1.2f);
}

juce::Rectangle<float> ScoreView::durationLaneBounds (const guerrero::MusicalEvent& event,
                                                      juce::Rectangle<float> area, bool compact) const
{
    if (event.isGraceNote() && ! showGraceNotes)
        return {};
    if (const auto ring = durationGraceRing (event, area); ! ring.isEmpty())
        return ring;
    const auto start = event.startTime.toDouble();
    const auto x0 = xForTime (start);
    const auto x1 = xForTime (start + event.duration.toDouble());
    const int index = voiceIndex (static_cast<int> (event.voiceId));
    const float laneHeight = area.getHeight()
                             / static_cast<float> (juce::jmax (static_cast<size_t> (1), voices.size()));
    const float laneY = area.getY() + static_cast<float> (index) * laneHeight;
    if (showDynamics && dynamicsBesideNotes && laneHeight >= kMinLabelLane)
    {
        // Reserve the same strip for every onset, even when a mark is erased.
        const float barArea = laneHeight - kDynamicLabelHeight - 3.0f;
        const float height = juce::jlimit (2.0f, laneHeight * 0.6f, barArea - 3.0f);
        return {x0, laneY + (barArea - height) * 0.5f, juce::jmax (2.0f, x1 - x0), height};
    }
    const float height = compact ? std::min (laneHeight, juce::jmax (1.0f, laneHeight * 0.6f))
                                 : juce::jmax (3.0f, laneHeight * 0.6f);
    return { x0, laneY + (laneHeight - height) * 0.5f, juce::jmax (2.0f, x1 - x0), height };
}

void ScoreView::drawPitchLines (juce::Graphics& g, const guerrero::MusicalEvent& event) const
{
    // Use the sounding interval, independent of the minimum width for picking.
    const double start = event.startTime.toDouble();
    const int left = (int) std::floor (xForTime (start));
    const int right = (int) std::floor (xForTime (start + event.duration.toDouble()));
    const auto stroke = [&] (int pitch)
    {
        g.fillRect (left, (int) std::floor (yForPitch (pitch)), std::max (1, right - left), 1);
    };
    stroke (event.pitch->value);
    for (const auto& tone : displayedChordTones (event))
        stroke (tone.value);
}

static void drawDurationStroke (juce::Graphics& g, juce::Rectangle<float> area, float start, float end,
                                int y, int radius, bool overlay)
{
    if (end < area.getX() || start >= area.getRight())
        return;
    const auto left = (int) std::floor (start);
    const auto right = (int) std::floor (end);
    const int x0 = std::max (left, (int) std::ceil (area.getX()));
    const int x1 = std::min (right, (int) std::ceil (area.getRight()) - 1);
    if (x1 < x0)
        return;
    if (overlay && radius >= 2)
    {
        g.fillRect (x0, y - 1, x1 - x0 + 1, 1);
        g.fillRect (x0, y + 1, x1 - x0 + 1, 1);
    }
    else
        g.fillRect (x0, y, x1 - x0 + 1, 1);
    if (left == x0)
        g.fillRect (left, y - radius, 1, radius * 2 + 1);
    // A release at the exact right edge belongs to the last visible
    // pixel. A note continuing past the viewport has no release tick here.
    if (end <= area.getRight() && x1 != left)
        g.fillRect (x1, y - radius, 1, radius * 2 + 1);
}

void ScoreView::drawDurationLine (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                  juce::Rectangle<float> bounds, juce::Rectangle<float> area, bool overlay) const
{
    // Selection bounds have a minimum width. Use the actual release here
    // so adjacent short notes share a tick even at low zoom.
    const float start = bounds.getX();
    const float end = xForTime (event.startTime.toDouble() + event.duration.toDouble());
    if (end < area.getX() || start >= area.getRight())
        return;
    const auto laneHeight = area.getHeight() / (float) std::max (size_t {1}, voices.size());
    // Keep the original hit area while reserving the lower part of a dense lane for text.
    const bool compact = showDynamics && dynamicsBesideNotes && compactLineLabels (laneHeight);
    const int y = (int) std::floor (compact ? bounds.getY() : bounds.getCentreY());
    const int radius = compact ? 2 : juce::jlimit (0, 3, (int) ((laneHeight - 1.0f) * 0.5f));
    drawDurationStroke (g, area, start, end, y, radius, overlay);
}

// Clip the original geometry so a change of colour never adds an onset,
// a release tick or an extra chord outline.
template <typename Draw>
void ScoreView::drawLevelSpans (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                juce::Colour attack, bool secondLayer, bool owned, Draw draw) const
{
    const auto changes = event.sustain.changes();
    if (! changes || ! compositionlab::usesDynamicsColour (colourMode) || owned)
    {
        g.setColour (attack);
        draw (attack);
        return;
    }
    const auto clip = g.getClipBounds();
    int left = clip.getX();
    auto ink = attack;
    const auto span = [&] (int right)
    {
        if (right <= left)
            return;
        juce::Graphics::ScopedSaveState save (g);
        if (g.reduceClipRegion (left, clip.getY(), right - left, clip.getHeight()))
        {
            g.setColour (ink);
            draw (ink);
        }
        left = right;
    };
    for (size_t i = 0; i < changes; ++i)
    {
        const auto beat = levelBoundary (event, i);
        if (! beat.isValid())
            continue;
        const auto x = (int) std::floor (xForTime (beat.toDouble()));
        if (x >= clip.getRight())
            break;
        span (x);
        ink = eventColour (event, attack, secondLayer, beat);
    }
    span (clip.getRight());
}

void ScoreView::drawDurationOverview (juce::Graphics& g, juce::Rectangle<float> area) const
{
    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (area.toNearestInt());
    const juce::Colour background (0xff0b0d11);
    g.setColour (plotTint ? background.interpolatedWith (*plotTint, 0.12f) : background);
    g.fillRect (area);
    g.setColour (juce::Colour (0xff303440));
    g.drawRect (area, 1.0f);
    if (showMeasures)
        for (const auto start : measureStarts)
        {
            const auto x = xForTime (start);
            if (x >= area.getX() && x < area.getRight())
                g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
        }
    const auto drawEvents = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! eventIsVisible (event, secondLayer))
                continue;
            const auto bounds = durationLaneBounds (event, area, true);
            if (! area.intersects (bounds))
                continue;
            drawLevelSpans (g, event, eventColour (event, juce::Colour (0xffd0d4de), secondLayer), secondLayer, false, [&] (juce::Colour)
            {
                if (event.isGraceNote() && ! durationGraceRing (event, area).isEmpty())
                    drawGraceRing (g, bounds);
                else if (durationLines && event.pitch && ! event.isGraceNote())
                    drawDurationLine (g, event, bounds, area, secondLayer);
                else if (secondLayer && bounds.getHeight() > 2.0f)
                    g.drawRect (bounds, 1.0f);
                else
                    g.fillRect (bounds);
            });
            if (isSelected (secondLayer, event.id))
            {
                g.setColour (juce::Colour (0xffffd060));
                g.drawRect (bounds.expanded (1.0f), 1.0f);
            }
        }
    };
    drawEvents (composition->events, false);
    if (showSecondLayer)
        drawEvents (composition->secondLayer, true);
    if (showDynamics && dynamicsBesideNotes)
        drawDynamicMarks (g, area, DynamicPlacement::Overview);
    if (playheadBeat >= 0.0)
    {
        g.setColour (juce::Colour (0xffffa040));
        const auto x = xForTime (playheadBeat);
        if (x < area.getX() || x >= area.getRight())
            return;
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
    }
}

void ScoreView::drawPitchLabels (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                 juce::Rectangle<float> bounds, juce::Colour ink) const
{
    if (! showNoteNames || ! showPitch || showStaff || ! event.pitch)
        return;
    const auto visible = bounds.getIntersection (plotArea().withY (bounds.getY()).withHeight (bounds.getHeight()));
    if (visible.getWidth() < 12.0f)
        return;
    const juce::Font font (juce::FontOptions (10.0f));
    g.setFont (font);
    g.setColour (ink);
    const auto draw = [&] (guerrero::QuarterTonePitch pitch)
    {
        const auto label = noteName (pitch.value, event.prefersFlats());
        const auto width = juce::GlyphArrangement::getStringWidthInt (font, label) + 2;
        if ((float) width <= visible.getWidth())
            g.drawText (label, (int) visible.getX() + 1, (int) yForPitch (pitch.value) - 14,
                        width, 11, juce::Justification::centredLeft, false);
    };
    draw (*event.pitch);
    for (const auto& pitch : displayedChordTones (event))
        draw (pitch);
}

void ScoreView::drawEventMarks (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                juce::Rectangle<float> bounds) const
{
    if (showArticulations && event.pitch && event.writtenArticulations != 0)
    {
        using guerrero::WrittenArticulation;
        g.setColour (juce::Colour (0xffd0b080));
        float x = bounds.getX() + 3.0f;
        const auto y = bounds.getBottom() + 7.0f;
        for (const auto& item : guerrero::kWrittenArticulations)
        {
            if (! event.hasWrittenArticulation (item.mark))
                continue;
            switch (item.mark)
            {
                case WrittenArticulation::Accent:
                    g.drawLine (x, y - 2, x + 5, y, 1.0f);
                    g.drawLine (x + 5, y, x, y + 2, 1.0f);
                    break;
                case WrittenArticulation::Staccato:
                    g.fillEllipse (x + 1, y - 1.5f, 3, 3);
                    break;
                case WrittenArticulation::Staccatissimo:
                {
                    juce::Path wedge;
                    wedge.addTriangle (x, y + 2, x + 2, y - 3, x + 4, y + 2);
                    g.fillPath (wedge);
                    break;
                }
                case WrittenArticulation::Marcato:
                    g.drawLine (x, y + 2, x + 2.5f, y - 2, 1.0f);
                    g.drawLine (x + 2.5f, y - 2, x + 5, y + 2, 1.0f);
                    break;
                case WrittenArticulation::Tenuto:
                    g.drawLine (x, y, x + 5, y, 1.3f);
                    break;
                case WrittenArticulation::Trill:
                    g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::italic)));
                    g.drawText ("tr", juce::Rectangle<float> (x, y - 5, 9, 10), juce::Justification::centredLeft);
                    break;
                case WrittenArticulation::Tremolo:
                    for (int i = -2; i <= 2; i += 2)
                        g.drawLine (x, y + i + 1, x + 5, y + i - 1, 1.0f);
                    break;
                case WrittenArticulation::Fermata:
                {
                    juce::Path arc;
                    arc.startNewSubPath (x, y);
                    arc.quadraticTo (x + 3.5f, y - 7, x + 7, y);
                    g.strokePath (arc, juce::PathStrokeType (1.0f));
                    g.fillEllipse (x + 2.5f, y - 1.0f, 2, 2);
                    break;
                }
            }
            x += item.mark == WrittenArticulation::Trill ? 10.0f : 8.0f;
        }
    }
    if (showArticulations && event.articulation != 0)
    {
        g.setColour (juce::Colour (0xffd0b080));
        g.fillRect (bounds.getX(), bounds.getBottom() + 1.0f, bounds.getWidth(), 1.5f);
    }
    if (showTechniques && event.pitch && event.writtenTechnique != 0)
    {
        const float gap = showArticulations && event.writtenArticulations != 0 ? 13.0f : 6.0f;
        g.setColour (juce::Colour (0xffa4cbee));
        g.setFont (juce::FontOptions (11.0f, juce::Font::italic));
        g.drawText (event.techniqueName(), juce::Rectangle<float> (bounds.getX(), bounds.getBottom() + gap, 92, 13),
                    juce::Justification::centredLeft);
    }
    if (showTechniques && event.flags != 0)
    {
        g.setColour (juce::Colour (0xffa4cbee));
        g.fillRect (bounds.getX(), bounds.getBottom() + 4.0f, bounds.getWidth(), 1.5f);
    }
}

void ScoreView::drawGraceNote (juce::Graphics& g, const guerrero::MusicalEvent& event,
                               juce::Colour colour, bool selected) const
{
    const auto box = eventRect (event);
    if (box.isEmpty())
        return;

    const auto drawHead = [&] (float y, const guerrero::QuarterTonePitch& pitch)
    {
        g.fillEllipse (box.getX(), y - 1.5f, 6.0f, 4.0f);
        g.drawLine (box.getX() + 5.0f, y + 1.0f, box.getX() + 5.0f, y - 5.0f, 1.0f);
        g.drawLine (box.getX() + 2.0f, y, box.getX() + 8.0f, y - 4.0f, 1.0f);
        if (showStaff)
        {
            const auto spelling = guerrero::spellQuarterTonePitch (pitch, event.prefersFlats());
            if (spelling.accidentalQuarters != 0)
            {
                g.setFont (juce::Font (juce::FontOptions (10.0f)));
                g.drawText (accidentalText (spelling.accidentalQuarters),
                            (int) box.getX() - 13, (int) y - 6, 12, 12,
                            juce::Justification::centredRight, false);
            }
        }
    };
    g.setColour (colour);
    if (! showStaff && ! showPitch && ! durationGraceRing (event, plotArea()).isEmpty())
        drawGraceRing (g, box);
    else
        drawHead (box.getCentreY() + 1.0f, *event.pitch);
    if (showStaff || showPitch)
        for (const auto& pitch : displayedChordTones (event))
            drawHead (showStaff ? staffY (pitch.value, (int) event.voiceId, event.prefersFlats())
                                : yForPitch (pitch.value), pitch);
    if (selected)
    {
        g.setColour (juce::Colour (0xffffd060));
        g.drawRect (box, 1.0f);
    }
    drawEventMarks (g, event, box);
}

void ScoreView::drawStaffOverlayEvent (juce::Graphics& g, const guerrero::MusicalEvent& event,
                                       juce::Colour colour, float strokeWidth) const
{
    const auto bounds = eventRect (event);
    g.setColour (colour);
    if (event.isRest())
    {
        g.drawRect (bounds.reduced (1.0f, 2.0f), strokeWidth);
        return;
    }

    const auto drawHead = [&] (guerrero::QuarterTonePitch pitch)
    {
        const auto note = guerrero::spellQuarterTonePitch (pitch, event.prefersFlats());
        const auto line = note.octave * 7 + note.step;
        const auto bottom = staffBottomLine ((int) event.voiceId);
        const auto gap = staffLineGap();
        const auto x = bounds.getCentreX();
        const auto y = bottom - (float) (line - staffBottomPitch()) * gap * 0.5f;
        drawStaffLedgerLines (g, line, staffBottomPitch(), x, bottom, gap);
        g.drawEllipse (bounds.withCentre ({x, y}).reduced (0.0f, 1.0f), strokeWidth);
        drawStaffAccidental (g, note.accidentalQuarters, x, y);
    };
    drawHead (*event.pitch);
    for (const auto& pitch : displayedChordTones (event))
        drawHead (pitch);
}

juce::Colour ScoreView::eventColour (const guerrero::MusicalEvent& event,
                                     juce::Colour fallback, bool secondLayer,
                                     std::optional<guerrero::RationalBeatTime> at) const
{
    if (showSealed && event.isSealed())
        return juce::Colours::white;
    if (! secondLayer && std::binary_search (modulationTint.begin(), modulationTint.end(), event.id))
        return juce::Colour (0xff44ebdf);
    double dynamics = event.dynamics;
    if (compositionlab::usesDynamicsColour (colourMode) && event.pitch && ! event.isGraceNote())
    {
        if (colourMode == compositionlab::ScoreColourMode::DynamicsMono)
        {
            const auto next = monoDynamics.upper_bound (at.value_or (event.startTime));
            if (next != monoDynamics.begin())
                dynamics = std::prev (next)->second;
        }
        else if (at)
            for (size_t i = 0; i < event.sustain.changes(); ++i)
            {
                const auto beat = levelBoundary (event, i);
                if (beat.isValid() && beat <= *at)
                    dynamics = event.sustain.level (i) / 127.0;
            }
    }
    const auto instrument = colourMode == compositionlab::ScoreColourMode::Instrument
        ? instrumentForVoice (event.voiceId) : 0;
    if (instrument != 0 && composition != nullptr)
        if (const auto colour = composition->instrumentColours.find (instrument); colour != composition->instrumentColours.end())
            return juce::Colour (0xff000000u | colour->second);
    return compositionlab::scoreEventColour (
        colourMode, (int) event.materialId,
        event.pitch.has_value() ? (int) event.pitch->value : -1,
        (int) event.voiceId, dynamics, event.duration.toDouble(),
        showMaterials, fallback, instrument, event.flavour);
}

juce::Colour ScoreView::primaryNoteColour (const guerrero::MusicalEvent& event) const
{
    const auto colour = eventColour (event, juce::Colour (showStaff ? 0xffd0d4de : 0xff8fd0a0));
    if ((showSealed && event.isSealed()) || ! showDynamics || ! event.hasDynamicMark()
        || compositionlab::usesDynamicsColour (colourMode) || colourMode == compositionlab::ScoreColourMode::Flavour)
        return colour;
    const float minimum = showStaff ? 0.5f : 0.45f;
    return colour.withMultipliedBrightness (
        minimum + (1.0f - minimum) * (float) juce::jlimit (0.0, 1.0, event.dynamics));
}

juce::String ScoreView::eventText (const guerrero::MusicalEvent& event) const
{
    const auto exact = [] (guerrero::RationalBeatTime time)
    {
        return time.denominator == 1 ? juce::String (time.numerator)
            : juce::String (time.numerator) + "/" + juce::String (time.denominator);
    };
    juce::String s;
    s << "Start " << exact (event.startTime)
      << "  dur " << exact (event.duration)
      << "  dyn " << juce::String (event.dynamics, 2);
    if (event.pitch && ! event.isGraceNote())
        s << " [" << (event.dynamics > 0 ? std::max (1, (int) std::lround (127.0 * event.dynamics)) : 0) << "/127]";
    if (event.sustain.changes())
    {
        s << (event.sustain.retrograde ? " retrograde" : " forward");
        for (size_t i = 0; i < event.sustain.changes(); ++i)
            s << " > " << (int) event.sustain.level (i);
    }
    if (! event.hasDynamicMark())
        s << " (unmarked)";
    else if (event.pitch)
        s << " (" << guerrero::dynamicMarkName (event.dynamics, event.writtenDynamic()) << ")";
    if (event.articulation != 0 || event.flags != 0)
        s << "  art " << (int) event.articulation << " flags " << (int) event.flags;

    if (const auto address = positionAtBeat (event.voiceId, event.startTime))
    {
        s << "  m" << composition->measureNumber (address->measure) << " b" << (int) address->beat + 1
          << " figu " << (int) address->subdivisions
          << " pos " << (int) address->subdivision + 1;
    }
    if (event.pitch && ! displayedChordTones (event).empty())
    {
        s << "  q.t. " << event.pitch->value;
        for (const auto& pitch : displayedChordTones (event))
            s << ", " << pitch.value;
    }
    return s;
}

juce::String ScoreView::eventSummary (const guerrero::MusicalEvent& event, bool secondLayer) const
{
    juce::String text;
    text << "Voice " << juce::String (event.voiceId);
    if (const auto address = positionAtBeat (event.voiceId, event.startTime))
        text << "  Slot " << juce::String (address->slot);
    if (event.isGraceNote())
        text << "  Grace";
    if (event.pitch && ! displayedChordTones (event).empty())
    {
        text << "  " << noteName (event.pitch->value, event.prefersFlats());
        for (const auto& tone : displayedChordTones (event))
            text << " " << noteName (tone.value, event.prefersFlats());
    }
    else if (event.pitch)
        text << "  " << noteName (event.pitch->value, event.prefersFlats()) << " (" << event.pitch->value << ")";
    else
        text << "  Rest";
    if (event.pitch)
        text << "  " << camposNumber (*event.pitch);
    if (! event.chord.empty())
        text << "  Chord (" << (int) event.chord.size() + 1 << ")";
    text << "  Material " << juce::String (event.materialId);
    if (event.isSealed())
        text << "  Sealed";
    if (colourMode == compositionlab::ScoreColourMode::Flavour)
        text << "  Flavour " << (event.flavour == 0 ? juce::String ("unassigned") : juce::String ((int) event.flavour));
    if (secondLayer)
        text << "  Layer 2";
    return text;
}

const guerrero::MusicalEvent* ScoreView::inspectedEvent (bool& secondLayer) const
{
    if (composition == nullptr)
        return nullptr;
    if (hoveredEvent >= 0 && (! hoveredSecondLayer || showSecondLayer))
    {
        secondLayer = hoveredSecondLayer;
        const auto& events = secondLayer ? composition->secondLayer : composition->events;
        if ((size_t) hoveredEvent < events.size()
            && eventIsVisible (events[(size_t) hoveredEvent], secondLayer))
            return &events[(size_t) hoveredEvent];
    }
    if (selection.size() != 1)
        return nullptr;
    const auto& ref = selection.front();
    secondLayer = ref.secondLayer;
    const auto& events = secondLayer ? composition->secondLayer : composition->events;
    const auto found = std::find_if (events.begin(), events.end(),
                                    [&] (const auto& event) { return event.id == ref.id; });
    return found == events.end() ? nullptr : &*found;
}

juce::String ScoreView::eventReadoutForTest() const
{
    bool secondLayer = false;
    const auto* event = inspectedEvent (secondLayer);
    return event == nullptr ? juce::String() : eventSummary (*event, secondLayer) + "  " + eventText (*event);
}

void ScoreView::drawStaff (juce::Graphics& g) const
{
    const auto plot = plotArea();
    const float gap = staffLineGap();
    const int bottomPitch = staffBottomPitch();

    for (size_t vi = 0; vi < voices.size(); ++vi)
    {
        const int voice = voices[vi];
        if (! voiceIsVisible ((guerrero::VoiceId) voice))
            continue;

        const float bottom = staffBottomLine (voice);
        const float top = bottom - 4.0f * gap;

        g.setColour (juce::Colour (0xff50525e));
        for (int line = 0; line < 5; ++line)
            g.drawHorizontalLine ((int) (bottom - (float) line * gap),
                                  plot.getX(), plot.getRight());

        g.setColour (juce::Colour (0xffd0d4de));
        drawClef (g, bassClef, plot.getX() + 2.0f, bottom - (bassClef ? 3.0f : 1.0f) * gap,
                  std::min (gap, 6.0f));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("v" + juce::String (voice), (int) plot.getX() + 18,
                    (int) (top - 14.0f), 50, 12,
                    juce::Justification::centredLeft, false);

        const auto meter = composition->meterForMeasure (0);
        g.drawText (juce::String (meter.numerator) + "/"
                        + juce::String (meter.denominator),
                    (int) plot.getX() + 34, (int) (top + gap * 1.2f),
                    44, (int) (gap * 2.0f), juce::Justification::centredLeft, false);

        for (size_t i = 0; i < composition->events.size(); ++i)
        {
            const auto& event = composition->events[i];
            if (static_cast<int> (event.voiceId) != voice || ! eventIsVisible (event, false))
                continue;

            if (event.isGraceNote())
            {
                drawGraceNote (g, event, eventColour (event, juce::Colour (0xffd0d4de)),
                               isSelected (false, event.id));
                continue;
            }

            const float x = xForTime (event.startTime.toDouble());
            if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                continue;

            if (! event.pitch.has_value())
            {
                const float middle = bottom - 2.0f * gap;
                g.setColour (juce::Colour (0xffa0a4b0));
                g.fillRect (x - 3.0f, middle - 1.5f, 6.0f, 3.0f);
                drawEventMarks (g, event, {x - 3.0f, middle - 1.5f, 6.0f, 3.0f});
                continue;
            }

            const auto d = guerrero::spellQuarterTonePitch (*event.pitch, event.prefersFlats());
            const int diatonic = d.octave * 7 + d.step;
            const float y = bottom - static_cast<float> (diatonic - bottomPitch) * (gap * 0.5f);

            const auto colour = primaryNoteColour (event);

            auto drawHead = [&] (int quarterTone, bool chordNote)
            {
                const auto note = guerrero::spellQuarterTonePitch ({quarterTone}, event.prefersFlats());
                const int line = note.octave * 7 + note.step;
                const float headY =
                    bottom - static_cast<float> (line - bottomPitch) * (gap * 0.5f);

                g.setColour (colour);
                drawStaffLedgerLines (g, line, bottomPitch, x, bottom, gap);
                g.fillEllipse (x - 4.0f, headY - 2.5f, 9.0f, 5.0f);
                if (! chordNote)
                    g.drawLine (x + 4.0f, headY, x + 4.0f,
                                headY - gap * 2.6f, 1.2f);

                drawStaffAccidental (g, note.accidentalQuarters, x, headY);
            };

            drawHead (event.pitch->value, false);
            for (const auto& chordPitch : displayedChordTones (event))
                drawHead (chordPitch.value, true);

            drawEventMarks (g, event, {x - 4.0f, y - 2.5f, 9.0f, 5.0f});
            if (! hoveredSecondLayer && (int) i == hoveredEvent)
            {
                g.setColour (juce::Colours::white);
                g.drawEllipse (x - 6.0f, y - 4.5f, 13.0f, 9.0f, 1.2f);
            }
        }
    }
}

void ScoreView::drawDynamicMarks (juce::Graphics& g, juce::Rectangle<float> area, DynamicPlacement placement) const
{
    const auto clip = area.toNearestInt();
    const bool ruler = placement == DynamicPlacement::Ruler;
    const bool lanes = placement == DynamicPlacement::Duration || placement == DynamicPlacement::Overview;
    const float laneHeight = area.getHeight() / (float) std::max (size_t {1}, voices.size());
    const bool compact = lanes && durationLines && compactLineLabels (laneHeight);
    const bool rulerLines = ruler && durationLines;
    const int height = ruler ? clip.getHeight() - (rulerLines ? 5 : 3)
                     : compact ? std::min (kDynamicLabelHeight, (int) (laneHeight * 0.8f) - 1) : kDynamicLabelHeight;
    if (clip.isEmpty() || height <= 0)
        return;
    juce::Graphics::ScopedSaveState clipState (g);
    g.reduceClipRegion (clip);
    g.setColour (juce::Colour (0xffd0d4de));
    struct Mark
    {
        juce::StringArray labels;
        int voice = 0;
        bool overlay = false;
        int level = 0;
        bool ambiguous = false;
    };
    std::map<std::pair<int, int>, Mark> marks;
    const auto collect = [&] (const auto& events, bool secondLayer)
    {
        for (const auto& event : events)
        {
            if (! event.pitch || event.isGraceNote() || (! rulerLines && ! event.hasDynamicMark())
                || ! eventIsVisible (event, secondLayer))
                continue;
            const auto start = event.startTime.toDouble();
            const auto x = xForTime (start);
            if (rulerLines)
            {
                // A held note can enter from the left without a visible onset or written mark.
                const auto end = xForTime (start + event.duration.toDouble());
                if (end >= area.getX() && x < area.getRight())
                {
                    drawLevelSpans (g, event, eventColour (event, juce::Colour (0xffd0d4de), secondLayer), secondLayer, false, [&] (juce::Colour)
                    {
                        drawDurationStroke (g, area, x, end, clip.getY() + 2, 2, secondLayer);
                    });
                }
            }
            if (! event.hasDynamicMark() || (x < area.getX() && ! event.sustain.changes()) || x >= area.getRight())
                continue;
            int y = clip.getY() + (rulerLines ? 5 : 0);
            if (lanes)
            {
                const auto bar = durationLaneBounds (event, area, placement == DynamicPlacement::Overview);
                const auto laneEnd = area.getY() + (float) (voiceIndex ((int) event.voiceId) + 1) * laneHeight;
                if (! durationLines)
                    g.drawVerticalLine ((int) x, std::max (laneEnd - laneHeight, bar.getY() - 1.0f),
                                        std::min (laneEnd, bar.getBottom() + 1.0f));
                if (! compact && laneHeight < kMinLabelLane)
                    continue;
                y = (int) std::floor (laneEnd) - height - (compact ? 0 : 1);
                if (durationLines && ! compact)
                    y = std::min (y, (int) std::floor (bar.getCentreY()) + 4);
                if (y < clip.getY() || y + height > clip.getBottom())
                    continue;
            }
            else if (! ruler)
            {
                const auto note = eventRect (event);
                if (! note.intersects (area))
                    continue;
                const int gap = (showArticulations && event.writtenArticulations != 0 ? 13 : 6)
                              + (showTechniques && event.writtenTechnique != 0 ? 13 : 0);
                y = (int) std::ceil (note.getBottom()) + gap;
                if (y + height > clip.getBottom())
                    y = (int) std::floor (note.getY()) - height - 2;
                if (y < clip.getY() || y + height > clip.getBottom())
                    continue;
            }
            const auto addMark = [&] (float at, double dynamics, guerrero::WrittenDynamic written)
            {
                if (at < area.getX() || at >= area.getRight())
                    return;
                auto& mark = marks[{(int) at, y}];
                const int level = (int) std::lround (dynamics * 127.0);
                if (! mark.labels.isEmpty() && (mark.voice != (int) event.voiceId
                    || mark.overlay != secondLayer || mark.level != level))
                    mark.ambiguous = true;
                mark.voice = (int) event.voiceId;
                mark.overlay = secondLayer;
                mark.level = level;
                mark.labels.addIfNotAlreadyThere (guerrero::dynamicMarkName (dynamics, written));
            };
            addMark (x, event.dynamics, event.writtenDynamic());
            for (size_t i = 0; i < event.sustain.changes(); ++i)
                addMark (xForTime (event.sustainBeat (i)), event.sustain.level (i) / 127.0,
                         guerrero::WrittenDynamic::Automatic);
        }
    };
    collect (composition->events, false);
    if (showSecondLayer)
        collect (composition->secondLayer, true);

    g.setColour (juce::Colour (0xffd0d4de));
    const juce::Font font (juce::FontOptions (compact ? std::min (12.0f, (float) height) : 12.0f, juce::Font::italic));
    g.setFont (font);
    std::vector<int> nextLabel ((size_t) clip.getHeight(), clip.getX());
    struct LastLabel { const Mark* mark; int right, centre; };
    std::map<int, LastLabel> previous;
    for (const auto& [position, mark] : marks)
    {
        const auto [x, y] = position;
        if (ruler && ! rulerLines)
            g.drawVerticalLine (x, area.getBottom() - 3.0f, area.getBottom());
        const auto label = mark.labels.joinIntoString (" / ");
        const int width = juce::GlyphArrangement::getStringWidthInt (font, label) + 2;
        const auto first = nextLabel.begin() + (y - clip.getY());
        const auto last = first + height;
        const bool fits = x + width + 2 <= clip.getRight() && x >= *std::max_element (first, last);
        if (dynamicHairpins)
        {
            // The ruler and pitch plot share horizontal space across voices.
            // A suppressed or conflicting label breaks the path.
            auto& prior = previous[lanes ? y : 0];
            const int centre = y + height / 2;
            if (! fits || mark.ambiguous || mark.level <= 0)
                prior = {};
            else
            {
                if (prior.mark && prior.mark->voice == mark.voice && prior.mark->overlay == mark.overlay
                    && prior.mark->level != mark.level && x - prior.right >= 18)
                {
                    const bool rising = prior.mark->level < mark.level;
                    const float left = (float) prior.right, right = (float) x - 4.0f;
                    for (float side : {-3.0f, 3.0f})
                        g.drawLine (left, (float) prior.centre + (rising ? 0.0f : side),
                                    right, (float) prior.centre + (rising ? side : 0.0f), 1.0f);
                }
                prior = {&mark, x + width + 6, centre};
            }
        }
        if (fits)
        {
            g.drawText (label, x + 2, y, width, height, juce::Justification::centredLeft);
            std::fill (first, last, x + width + 6);
        }
    }
}

void ScoreView::paint (juce::Graphics& g)
{
    if (verticalStaffWindow && verticalStaffWindow->isVisible())
        verticalStaffWindow->getContentComponent()->repaint();
    g.fillAll (juce::Colour (0xff16161a));

    if (composition == nullptr)
    {
        g.setColour (juce::Colour (0xff8a8f9e));
        g.setFont (juce::Font (juce::FontOptions (16.0f)));
        g.drawText ("Load a composition to see the score.",
                    getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    const auto plot = plotArea();
    const juce::Colour background (0xff0b0d11);
    g.setColour (plotTint ? background.interpolatedWith (*plotTint, 0.12f) : background);
    g.fillRect (plot);
    g.setColour (juce::Colour (0xff2a2b35));
    g.drawRect (plot, 1.0f);

    const auto tupletGuides = visibleTupletGuides();
    const auto bottomRuler = bottomMeasureBarArea();

    // M41: keep zoomed/panned drawing inside the plot rectangle.
    {
    juce::Graphics::ScopedSaveState clipState (g);
    g.reduceClipRegion (plot.toNearestInt());

    if (showMeasures)
    {
        const juce::Font font (juce::FontOptions (12.0f));
        g.setFont (font);
        std::optional<guerrero::ResolvedMeter> lastLabelledMeter;
        for (size_t i = 0; i < measureStarts.size(); ++i)
        {
            const float x = xForTime (measureStarts[i]);
            if (x < plot.getX())
                continue;
            if (x >= plot.getRight())
                break;
            g.setColour (juce::Colour (i % 4 == 0 ? 0xff50525e : 0xff262832));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            if (! bottomRuler.isEmpty())
                continue;
            const auto barRight = i + 1 < measureStarts.size()
                ? std::min (plot.getRight(), xForTime (measureStarts[i + 1]))
                : plot.getRight();
            const int labelWidth = (int) barRight - (int) x - 4;
            if (labelWidth <= 0)
                continue;
            const auto measure = (std::uint32_t) i;
            const auto number = "m" + juce::String (composition->measureNumber (measure));
            const auto meter = composition->meterForMeasure (measure);
            auto label = number;
            if (! lastLabelledMeter || lastLabelledMeter->numerator != meter.numerator
                || lastLabelledMeter->denominator != meter.denominator)
            {
                const auto withMeter = number + "  " + juce::String (meter.numerator)
                                            + "/" + juce::String (meter.denominator);
                if (juce::GlyphArrangement::getStringWidthInt (font, withMeter) <= labelWidth)
                {
                    label = withMeter;
                    lastLabelledMeter = meter;
                }
            }
            if (juce::GlyphArrangement::getStringWidthInt (font, label) > labelWidth)
                continue;
            g.setColour (juce::Colour (0xffaeb4c4));
            g.drawText (label, (int) x + 2, (int) plot.getY() + 2, labelWidth, 14,
                        juce::Justification::centredLeft, false);
        }
    }

    if (showNoteNames && showPitch && ! showStaff)
    {
        for (int q = pitchLo; q <= pitchHi; ++q)
        {
            if ((q - 72) % 24 != 0)
                continue;
            const int octave = (q - 72) / 24 + 4;
            const float y = yForPitch (q);
            g.setColour (juce::Colour (0x22ffffff));
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
            g.setColour (juce::Colour (0xffaeb4c4));
            g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawText ("C" + juce::String (octave), (int) plot.getX() + 2,
                        (int) y - 12, 30, 11,
                        juce::Justification::centredLeft, false);
        }
    }

    for (const auto& [address, guide] : tupletGuides)
    {
        const auto [measure, beat] = address;
        const auto meter = composition->meterForMeasure (measure);
        const double beatLength = 4.0 / static_cast<double> (meter.denominator);
        const double beatStart = measureStarts[measure] + beat * beatLength;
        if (showTupletMesh)
        {
            g.setColour (juce::Colour (0x44ffffff));
            for (std::uint32_t s = 1; s < guide.count; ++s)
            {
                const double t = beatStart + static_cast<double> (s) / guide.count * beatLength;
                g.drawVerticalLine ((int) xForTime (t), plot.getBottom() - 14.0f,
                                    plot.getBottom() - 2.0f);
            }
        }
        if (showTuplets)
        {
            g.setColour (juce::Colour (0x88d8dbe4));
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.drawText (juce::String (guide.count), (int) xForTime (beatStart) + 2,
                        (int) plot.getY() + 22, 24, 11,
                        juce::Justification::centredLeft, false);
        }
    }

    if (showMasses)
    {
        for (const auto& mass : composition->masses)
        {
            const float x0 = xForTime (mass.startTime.toDouble());
            const float x1 = xForTime (mass.startTime.toDouble()
                                       + mass.duration.toDouble());
            g.setColour (juce::Colour (0x338fd0a0));
            g.fillRect (x0, plot.getBottom() - 7.0f,
                        juce::jmax (1.0f, x1 - x0), 7.0f);
        }
    }

    if (showSections)
    {
        for (const auto& section : composition->sections)
        {
            const float x = xForTime (section.startTime.toDouble());
            g.setColour (juce::Colour (0xffffb454));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            if (! section.name.empty())
            {
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                g.drawText (juce::String (section.name),
                            (int) x + 3, (int) plot.getY() + 18, 120, 14,
                            juce::Justification::centredLeft, true);
            }
        }
    }

    if (showSegments)
    {
        for (const auto& segment : composition->segmentations)
        {
            const float sourceX0 = xForTime (segment.sourceStart.toDouble());
            const float sourceX1 = xForTime (segment.sourceStart.toDouble()
                                             + segment.sourceDuration.toDouble());
            const float destX0 = xForTime (segment.destinationStart.toDouble());
            const float destX1 = xForTime (
                segment.destinationStart.toDouble()
                + guerrero::resolvedDestinationDuration (segment).toDouble());
            const bool selected = selectedSegmentId != 0
                                  && segment.id == selectedSegmentId;

            g.setColour (juce::Colour (selected ? 0xffffc060 : 0x99ff9060));
            g.fillRect (sourceX0, plot.getY() + 2.0f,
                        juce::jmax (1.0f, sourceX1 - sourceX0), 4.0f);

            g.setColour (juce::Colour (selected ? 0xff9cc8ff : 0x9980b0ff));
            g.fillRect (destX0, plot.getY() + 8.0f,
                        juce::jmax (1.0f, destX1 - destX0), 4.0f);

            if (selected)
            {
                g.setColour (juce::Colour (0xffffd060));
                g.drawRect (juce::Rectangle<float> (
                                sourceX0 - 1.0f, plot.getY() + 1.0f,
                                juce::jmax (2.0f, sourceX1 - sourceX0) + 2.0f, 6.0f),
                            1.0f);
                g.drawRect (juce::Rectangle<float> (
                                destX0 - 1.0f, plot.getY() + 7.0f,
                                juce::jmax (2.0f, destX1 - destX0) + 2.0f, 6.0f),
                            1.0f);
            }

            const auto destinationSlots = segment.encapsulationSource ? 1u : segment.slotCount;
            const double slot = (destX1 - destX0) / (double) juce::jmax (1u, destinationSlots);
            for (uint32_t s = 0; s < destinationSlots; ++s)
            {
                const float x = destX0 + (float) s * (float) slot;
                g.setColour (juce::Colour (selected ? 0xcc9cc8ff : 0x6680b0ff));
                g.drawVerticalLine ((int) x, plot.getY() + 12.0f,
                                    plot.getY() + 20.0f);
            }
        }
    }

    if (showArchitecturalPhrases || showArticulationPhrases)
    {
        for (const auto& phrase : composition->phrases)
        {
            const bool architectural =
                phrase.kind == guerrero::PhraseKind::Architectural;
            if (architectural ? ! showArchitecturalPhrases : ! showArticulationPhrases)
                continue;

            const double start = phrase.startMeasure < measureStarts.size()
                                     ? measureStarts[phrase.startMeasure] : timeEnd;
            const double end = phrase.endMeasure < measureStarts.size()
                                   ? measureStarts[phrase.endMeasure] : timeEnd;
            const float x0 = xForTime (start);
            const float x1 = xForTime (end);
            const float h = architectural ? 6.0f : 4.0f;
            const float y = plot.getBottom() - (architectural ? 21.0f : 13.0f);
            g.setColour (juce::Colour (architectural ? 0x66ffd080 : 0x6680d0ff));
            g.fillRect (x0, y, juce::jmax (1.0f, x1 - x0), h);
            if (! phrase.name.empty())
            {
                g.setColour (juce::Colour (0xffe0e0e6));
                g.setFont (juce::Font (juce::FontOptions (11.0f)));
                g.drawText (juce::String (phrase.name),
                            (int) x0 + 2, (int) y, 90, (int) h,
                            juce::Justification::centredLeft, true);
            }
        }
    }

    if (showDensity)
    {
        const auto counts = densityCounts();
        const auto& targets = composition->densityTargets;
        std::uint32_t maxCount = 1;
        for (const auto count : counts)
            maxCount = std::max (maxCount, count);
        for (const auto& target : targets)
            maxCount = std::max (maxCount, target.second);
        const auto heightPerEvent = plot.getHeight() * 0.18f / (float) maxCount;
        for (size_t m = 0; m < counts.size(); ++m)
        {
            const float x0 = xForTime (measureStarts[m]);
            const float x1 = xForTime (m + 1 < measureStarts.size() ? measureStarts[m + 1] : timeEnd);
            if (x1 <= x0 || x1 < plot.getX() || x0 > plot.getRight())
                continue;
            g.setColour (juce::Colour (0x5560a0ff));
            g.fillRect (x0, plot.getY(), x1 - x0, (float) counts[m] * heightPerEvent);
            if (const auto target = targets.find ((std::uint32_t) m); target != targets.end())
            {
                const float y = plot.getY() + (float) target->second * heightPerEvent;
                g.setColour (juce::Colours::orange);
                g.drawHorizontalLine (juce::roundToInt (y), x0, x1);
            }
        }
    }

    if (showStaff)
    {
        drawStaff (g);
    }
    else
    {
        for (size_t i = 0; i < composition->events.size(); ++i)
        {
            const auto& event = composition->events[i];
            if (! eventIsVisible (event, false))
                continue;

            if (event.isGraceNote())
            {
                drawGraceNote (g, event, eventColour (event, juce::Colour (0xff8fd0a0)),
                               isSelected (false, event.id));
                continue;
            }

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;

            const auto colour = primaryNoteColour (event);

            drawLevelSpans (g, event, colour, false, false, [&] (juce::Colour spanColour)
            {
                if (pitchLines && showPitch && event.pitch)
                    drawPitchLines (g, event);
                else if (durationLines && ! showPitch && event.pitch)
                    drawDurationLine (g, event, r, plot, false);
                else
                {
                    g.fillRect (r);
                    if (event.pitch.has_value())
                    {
                        g.setColour (spanColour.darker (0.6f));
                        g.drawRect (r, 0.5f);
                    }
                }
                if (showPitch && ! pitchLines)
                {
                    for (const auto& chordPitch : displayedChordTones (event))
                    {
                        const juce::Rectangle<float> chordRect (
                            r.getX(), yForPitch (chordPitch.value) - 3.0f,
                            r.getWidth(), 6.0f);
                        g.setColour (spanColour);
                        g.fillRect (chordRect);
                        g.setColour (spanColour.darker (0.6f));
                        g.drawRect (chordRect, 0.5f);
                    }
                }
            });
            drawEventMarks (g, event, r);
            drawPitchLabels (g, event, r, juce::Colour (0xffd0d4de));
            if (! hoveredSecondLayer && (int) i == hoveredEvent)
            {
                g.setColour (juce::Colours::white);
                g.drawRect (r.expanded (2.0f), 1.5f);
            }
            if (isSelected (false, event.id))
            {
                g.setColour (juce::Colour (0xffffd060));
                g.drawRect (r.expanded (3.0f), 2.0f);
            }
        }
    }

    if (playheadBeat >= 0.0)
    {
        const auto playheadArea = plotArea();
        const auto x = xForTime (playheadBeat);
        if (x >= playheadArea.getX() && x < playheadArea.getRight())
        {
            g.setColour (juce::Colour (0xffffa040));
            g.drawVerticalLine ((int) x, playheadArea.getY(), playheadArea.getBottom());
            g.fillRect (x - 3.0f, playheadArea.getY(), 6.0f, 5.0f);
        }
    }

    if (showSecondLayer)
    {
        const juce::Colour layerColour (0xff7fd8e8);
        const auto* highlightedSegment = findSelectedSegment();
        auto ownedBySelected = [highlightedSegment] (guerrero::EventId id)
        {
            return highlightedSegment != nullptr
                && std::find (highlightedSegment->pouredEventIds.begin(),
                              highlightedSegment->pouredEventIds.end(), id)
                       != highlightedSegment->pouredEventIds.end();
        };
        for (const auto& event : composition->secondLayer)
        {
            if (! eventIsVisible (event, true))
                continue;
            const bool owned = ownedBySelected (event.id);
            const auto ink = owned ? juce::Colour (0xffffc060) : eventColour (event, layerColour, true);
            if (event.isGraceNote())
            {
                drawGraceNote (g, event, ink, isSelected (true, event.id));
                continue;
            }

            if (showStaff)
            {
                const float x = xForTime (event.startTime.toDouble());
                if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                    continue;
                drawStaffOverlayEvent (g, event, ink, owned ? 2.0f : 1.4f);
                const auto bounds = eventRect (event);
                if (isSelected (true, event.id))
                {
                    g.setColour (juce::Colour (0xffffd060));
                    g.drawRect (bounds.expanded (3.0f), 1.5f);
                }
                drawEventMarks (g, event, bounds);
                continue;
            }

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;
            drawLevelSpans (g, event, ink, true, owned, [&] (juce::Colour)
            {
                if (pitchLines && showPitch && event.pitch)
                    drawPitchLines (g, event);
                else if (durationLines && ! showPitch && event.pitch)
                    drawDurationLine (g, event, r, plot, true);
                else
                    g.drawRect (r, owned ? 2.5f : 1.5f);
                if (showPitch && ! pitchLines)
                    for (const auto& chordPitch : displayedChordTones (event))
                        g.drawRect (juce::Rectangle<float> (
                                        r.getX(), yForPitch (chordPitch.value) - 3.0f,
                                        r.getWidth(), 6.0f),
                                    1.0f);
            });
            if (isSelected (true, event.id))
            {
                g.setColour (juce::Colour (0xffffd060));
                g.drawRect (r.expanded (3.0f), 2.0f);
            }
            drawEventMarks (g, event, r);
            drawPitchLabels (g, event, r, ink);
        }
    }

    if (previewEvents != nullptr && treeFilter.empty())
    {
        for (const auto& event : *previewEvents)
        {
            if (! eventIsVisible (event, false))
                continue;

            // Preview IDs are local to the generator. Never use them to
            // look up a modulation tint on an unrelated score event.
            auto previewColour = juce::Colour (0xffff78c8);
            if (showSealed && event.isSealed())
                previewColour = juce::Colours::white;
            else if (colourMode == compositionlab::ScoreColourMode::Flavour)
                previewColour = compositionlab::flavourColour (event.flavour);
            else if (usePreviewMaterials && showMaterials)
                previewColour = compositionlab::materialColour ((int) event.materialId);

            if (event.isGraceNote())
            {
                drawGraceNote (g, event, previewColour, false);
                continue;
            }

            if (showStaff)
            {
                const float x = xForTime (event.startTime.toDouble());
                if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                    continue;
                drawStaffOverlayEvent (g, event, previewColour, 1.2f);
                continue;
            }

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;
            g.setColour (previewColour);
            if (pitchLines && showPitch && event.pitch)
                drawPitchLines (g, event);
            else if (durationLines && ! showPitch && event.pitch)
                drawDurationLine (g, event, r, plot, true);
            else
                g.drawRect (r, 1.0f);
            if (showPitch && ! pitchLines)
                for (const auto& chordPitch : displayedChordTones (event))
                    g.drawRect (juce::Rectangle<float> (
                                    r.getX(), yForPitch (chordPitch.value) - 3.0f,
                                    r.getWidth(), 6.0f),
                                1.0f);
            drawPitchLabels (g, event, r, previewColour);
        }
    }

    if (showBrownianPoints)
    {
        const auto mark = [&] (const auto& events, const auto& indices)
        {
            g.setColour (juce::Colour (0xffffd060));
            for (const auto index : indices)
            {
                if (index >= events.size() || ! eventIsVisible (events[index], false))
                    continue;
                const auto box = eventRect (events[index]);
                if (! box.intersects (plot))
                    continue;
                const float x = box.getX() + 2.0f;
                const float y = box.getY() >= plot.getY() + 9.0f ? box.getY() - 5.0f : box.getBottom() + 5.0f;
                g.drawLine (x + 6, y - 2.5f, x, y, 1.5f);
                g.drawLine (x, y, x + 6, y + 2.5f, 1.5f);
            }
        };
        mark (composition->events, modelPoints);
        if (previewEvents && treeFilter.empty())
            mark (*previewEvents, previewModelPoints);
    }

    if (editCursor)
    {
        const auto x = xForTime (editCursor->start.toDouble());
        g.setColour (juce::Colour (0xff80baff));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.fillRect (x - 3.0f, plot.getBottom() - 6.0f, 7.0f, 6.0f);
    }

    if (showDynamics && dynamicsBesideNotes)
        drawDynamicMarks (g, plot, showPitch || showStaff ? DynamicPlacement::Notes : DynamicPlacement::Duration);

    } // M41 view clip

    if (! bottomRuler.isEmpty())
        drawBottomMeasureBar (g, bottomRuler);

    if (showVerticalStaff)
        drawVerticalStaff (g, verticalStaffArea(), verticalStaffFirstRow);

    const bool showDynamicsRuler = showDynamics && ! dynamicsBesideNotes;
    const auto overview = durationOverviewArea();
    if (! overview.isEmpty())
        drawDurationOverview (g, overview);
    const auto headerBottom = timelineArea().getY() - (showDynamicsRuler ? kDynamicsRulerHeight : 0.0f);
    if (showDynamicsRuler)
        drawDynamicMarks (g, plot.withY (headerBottom).withHeight (kDynamicsRulerHeight), DynamicPlacement::Ruler);

    if (showTempi)
        drawTempoRuler (g);

    auto readout = getLocalBounds().removeFromBottom (34).reduced (8, 3).toFloat();
    g.setColour (juce::Colour (0xff101014));
    g.fillRect (readout);
    if (compositionlab::usesDynamicsColour (colourMode) && readout.getWidth() >= 280.0f)
    {
        auto legend = readout.removeFromRight (112.0f).reduced (4.0f, 2.0f);
        const auto bar = legend.removeFromTop (7.0f);
        g.setGradientFill ({compositionlab::dynamicsColour (0.0), bar.getTopLeft(),
                            compositionlab::dynamicsColour (1.0), bar.getTopRight(), false});
        g.fillRect (bar);
        g.setColour (juce::Colour (0xffd8dbe4));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("Soft", legend.toNearestInt(), juce::Justification::centredLeft);
        g.drawText ("Loud", legend.toNearestInt(), juce::Justification::centredRight);
    }
    g.setColour (juce::Colour (0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (13.0f)));

    juce::String text;
    bool secondLayer = false;
    const auto* inspected = inspectedEvent (secondLayer);
    if (durationTarget)
        text << "Duration change requested  " << (durationSteps > 0 ? "+" : "") << durationSteps
             << " slots    Drag horizontally, release to apply";
    else if (inspected != nullptr)
        text = eventSummary (*inspected, secondLayer);
    else if (selection.size() > 1)
    {
        const auto secondCount = std::count_if (selection.begin(), selection.end(),
                                               [] (const auto& ref) { return ref.secondLayer; });
        text = juce::String ((int) selection.size())
               + " events selected (" + juce::String (secondCount)
               + " in layer 2)   " + selectionRangeText() + "   [Del: delete selection, Esc: clear]";
    }
    else if (const auto* segment = findSelectedSegment())
    {
        text = "Segment " + juce::String (segment->name) + ": src "
               + juce::String (segment->sourceStart.toDouble(), 2) + "-"
               + juce::String ((segment->sourceStart + segment->sourceDuration)
                                   .toDouble(), 2)
               + " -> "
               + juce::String (segment->destinationStart.toDouble(), 2) + "-"
               + juce::String ((segment->destinationStart
                                + guerrero::resolvedDestinationDuration (*segment))
                                   .toDouble(), 2)
               + ", " + juce::String ((int) segment->pouredEventIds.size())
               + " poured   [Del: delete segment]";
    }
    if (text.isEmpty())
        text = "Click a note to select.  Drag: pan, Ctrl+wheel: zoom time, "
               "Alt+wheel: zoom pitch, Home: reset.  "
               + juce::String ((int) composition->events.size()) + " events, "
               + juce::String ((int) composition->secondLayer.size()) + " in the 2nd layer, "
               + (previewEvents != nullptr
                      ? juce::String ((int) previewEvents->size())
                            + " previewed, "
                      : juce::String())
               + juce::String ((int) voices.size()) + " voices, "
               + juce::String ((int) measureStarts.size()) + " measures";
    auto readoutText = readout.reduced (4.0f, 0.0f).toNearestInt();
    const auto pointerPitch = pointerPitchText();
    auto details = pointerPitch;
    const auto appendDetail = [&details] (const juce::String& value)
    {
        if (value.isEmpty())
            return;
        if (details.isNotEmpty())
            details << "   |   ";
        details << value;
    };
    if (inspected != nullptr && selection.size() > 1)
        appendDetail (selectionRangeText());
    appendDetail (pointerTimeText());
    appendDetail (pointerTupletText (tupletGuides));
    if (inspected != nullptr)
        appendDetail (eventText (*inspected));
    if (details.isNotEmpty())
    {
        // Give long chords both rows before sacrificing any written pitches.
        if (pointerPitch.isEmpty() && inspected != nullptr && ! displayedChordTones (*inspected).empty()
            && juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) * 0.75f > readoutText.getWidth())
        {
            g.drawFittedText (text, readoutText, juce::Justification::centredLeft, 2, 0.75f);
            return;
        }
        g.drawFittedText (text, readoutText.removeFromTop (readoutText.getHeight() / 2),
                          juce::Justification::centredLeft, 1, 0.75f);
        g.drawText (details, readoutText, juce::Justification::centredLeft, true);
    }
    else
        g.drawText (text, readoutText, juce::Justification::centredLeft, true);
}

void ScoreView::mouseMove (const juce::MouseEvent& e)
{
    const auto plot = plotArea();
    const bool overTime = plot.contains (e.position) || durationOverviewArea().contains (e.position);
    const auto staff = verticalStaffArea();
    const auto staffApproach = staff.withLeft (plot.getRight());
    const bool floating = verticalStaffWindow && verticalStaffWindow->isVisible();
    if ((! staff.isEmpty() && staffApproach.contains (e.position)) || (floating && ! overTime))
    {
        if (plotPointer && ! verticalStaffPinnedBeat)
            verticalStaffHeldBeat = verticalStaffBeat();
    }
    else
    {
        verticalStaffHeldBeat.reset();
    }
    const bool overRuler = showPointerTime && (bottomMeasureBarArea().contains (e.position)
                                              || tempoRulerArea().contains (e.position));
    plotPointer = overTime || overRuler ? std::optional {e.position} : std::nullopt;
    hoveredEvent = -1;
    if (overTime)
        findEventAt (*plotPointer, hoveredSecondLayer, hoveredEvent);
    repaint();
}

void ScoreView::mouseExit (const juce::MouseEvent&)
{
    if (verticalStaffWindow && verticalStaffWindow->isVisible())
    {
        if (plotPointer)
            verticalStaffHeldBeat = verticalStaffBeat();
    }
    else
        verticalStaffHeldBeat.reset();
    plotPointer.reset();
    hoveredEvent = -1;
    repaint();
}

void ScoreView::mouseDown (const juce::MouseEvent& e)
{
    pointerDown (e.source.getIndex(), e.getPosition().toFloat(), e.mods);
}

void ScoreView::mouseDrag (const juce::MouseEvent& e)
{
    pointerMove (e.source.getIndex(), e.getPosition().toFloat());
}

void ScoreView::mouseUp (const juce::MouseEvent& e)
{
    pointerUp (e.source.getIndex(), e.getPosition().toFloat());
}

void ScoreView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! verticalStaffArea().contains (e.position))
        resetView();
}

void ScoreView::pointerDown (int pointerIndex, juce::Point<float> pos,
                             juce::ModifierKeys mods)
{
    if (composition == nullptr)
        return;
    const auto staff = verticalStaffArea();
    if (handleStaffHeading (staff, pos))
        return;
    const auto plot = plotArea();
    if (durationOverviewArea().contains (pos))
    {
        const bool toggle = mods.isShiftDown() || mods.isCtrlDown() || mods.isCommandDown();
        bool second = false;
        int hit = -1;
        if (findEventAt (pos, second, hit))
            selectEvent (second, hit, toggle);
        else if (! toggle)
            clearSelection();
        grabKeyboardFocus();
        return;
    }
    if (! plot.contains (pos))
        return;

    durationTarget.reset();
    activePointers[pointerIndex] = pos;
    if (activePointers.size() == 1)
    {
        gestureMoved = false;
        longPressFired = false;
        longPressEventValid = false;
        plainPress = ! mods.isAnyModifierKeyDown() && ! mods.isRightButtonDown() && ! mods.isMiddleButtonDown();
        pressStart = pos;
        pressTimeStart = viewTimeOffset;
        pressPitchStart = viewPitchOffset;
        const bool toggle = mods.isShiftDown() || mods.isCtrlDown()
                            || mods.isCommandDown();

        bool second = false;
        int hit = -1;
        if (findEventAt (pos, second, hit))
        {
            selectEvent (second, hit, toggle);
            if (! toggle)
            {
                const auto& note = (second ? composition->secondLayer : composition->events)[(size_t) hit];
                if (mods.isAltDown() && ! mods.isRightButtonDown() && ! mods.isMiddleButtonDown()
                    && onDurationDrag && note.pitch && ! note.isGraceNote())
                {
                    durationTarget = EventRef {second, note.id};
                    durationSteps = 0;
                    grabKeyboardFocus();
                    repaint();
                    return;
                }
                longPressEventValid = true;
                longPressEventSecond = second;
                longPressEventId =
                    second ? composition->secondLayer[(size_t) hit].id
                           : composition->events[(size_t) hit].id;
                longPressPos = pos;
                startTimer (500);
            }
        }
        else if (! toggle)
        {
            clearSelection();
        }
        grabKeyboardFocus();
    }
    else if (activePointers.size() == 2)
    {
        stopTimer();
        longPressEventValid = false;
        gestureMoved = true;
        beginPinch();
    }
}

void ScoreView::beginPinch()
{
    if (activePointers.size() < 2)
        return;
    auto it = activePointers.begin();
    const auto p1 = it->second;
    ++it;
    const auto p2 = it->second;
    pinchStartCentroid = (p1 + p2) * 0.5f;
    pinchStartDx = juce::jmax (1.0f, std::abs (p1.x - p2.x));
    pinchStartDy = juce::jmax (1.0f, std::abs (p1.y - p2.y));
    pinchStartTimeZoom = viewTimeZoom;
    pinchStartPitchZoom = viewPitchZoom;
    pinchStartTimeOffset = viewTimeOffset;
    pinchStartPitchOffset = viewPitchOffset;
}

void ScoreView::updatePinch()
{
    if (activePointers.size() < 2)
        return;
    auto it = activePointers.begin();
    const auto p1 = it->second;
    ++it;
    const auto p2 = it->second;
    const auto centroid = (p1 + p2) * 0.5f;
    const float dx = std::abs (p1.x - p2.x);
    const float dy = std::abs (p1.y - p2.y);
    const auto plot = plotArea();
    const double ratioX = (double) dx / (double) juce::jmax (1.0f, pinchStartDx);
    const double ratioY = (double) dy / (double) juce::jmax (1.0f, pinchStartDy);
    const double newTimeZoom = juce::jlimit (1.0, 32.0,
                                             pinchStartTimeZoom * ratioX);
    const double newPitchZoom = juce::jlimit (1.0, 16.0,
                                              pinchStartPitchZoom * ratioY);
    if (plot.getWidth() > 1.0f)
    {
        const double startF = pinchStartTimeOffset
            + (double) (pinchStartCentroid.x - plot.getX())
                  / (double) plot.getWidth() / pinchStartTimeZoom;
        viewTimeZoom = newTimeZoom;
        viewTimeOffset = startF
            - (double) (centroid.x - plot.getX())
                  / (double) plot.getWidth() / viewTimeZoom;
    }
    else
    {
        viewTimeZoom = newTimeZoom;
    }
    if (plot.getHeight() > 1.0f)
    {
        const double startBase = pinchStartPitchOffset
            + (double) (plot.getBottom() - pinchStartCentroid.y)
                  / (double) plot.getHeight() / pinchStartPitchZoom;
        viewPitchZoom = newPitchZoom;
        viewPitchOffset = startBase
            - (double) (plot.getBottom() - centroid.y)
                  / (double) plot.getHeight() / viewPitchZoom;
    }
    else
    {
        viewPitchZoom = newPitchZoom;
    }
    clampView();
    repaint();
}

void ScoreView::pointerMove (int pointerIndex, juce::Point<float> pos)
{
    auto it = activePointers.find (pointerIndex);
    if (it == activePointers.end())
        return;
    it->second = pos;
    if (composition == nullptr)
        return;

    if (activePointers.size() == 1)
    {
        const auto plot = plotArea();
        if (! gestureMoved)
        {
            if (pos.getDistanceFrom (pressStart) < 6.0f)
                return;
            gestureMoved = true;
            stopTimer();
            longPressEventValid = false;
        }
        if (durationTarget)
        {
            // Fixed sensitivity lets short slots stay editable even at full-score zoom.
            durationSteps = juce::roundToInt ((pos.x - pressStart.x) / 16.0f);
            repaint();
            return;
        }
        if (plot.getWidth() > 1.0f)
            viewTimeOffset = pressTimeStart
                - (double) (pos.x - pressStart.x)
                      / (double) plot.getWidth() / viewTimeZoom;
        if (plot.getHeight() > 1.0f)
            viewPitchOffset = pressPitchStart
                + (double) (pos.y - pressStart.y)
                      / (double) plot.getHeight() / viewPitchZoom;
        clampView();
        repaint();
    }
    else if (activePointers.size() >= 2)
    {
        gestureMoved = true;
        updatePinch();
    }
}

void ScoreView::pointerUp (int pointerIndex, juce::Point<float> pos)
{
    auto it = activePointers.find (pointerIndex);
    if (it == activePointers.end())
        return;
    it->second = pos;
    if (durationTarget)
    {
        pointerMove (pointerIndex, pos);
        const auto target = *durationTarget;
        durationTarget.reset();
        activePointers.erase (it);
        gestureMoved = false;
        lastTapTime = 0.0;
        repaint();
        if (durationSteps != 0 && selection.size() == 1 && selection.front() == target && onDurationDrag)
            onDurationDrag (durationSteps);
        return;
    }
    const bool wasSingle = activePointers.size() == 1;
    const bool moved = gestureMoved;
    const bool fired = longPressFired;
    const bool wasEvent = longPressEventValid;
    activePointers.erase (it);
    stopTimer();

    if (wasSingle)
    {
        if (! moved && ! fired && wasEvent && plainPress && pos.getDistanceFrom (pressStart) < 6.0f
            && selection.size() == 1 && selection.front() == EventRef {longPressEventSecond, longPressEventId}
            && onNoteTap)
        {
            longPressEventValid = false;
            lastTapTime = 0.0;
            auto tap = onNoteTap;
            tap();
            return;
        }
        if (! moved && ! fired && ! wasEvent)
        {
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            if (lastTapTime > 0.0 && now - lastTapTime < 0.35
                && pos.getDistanceFrom (lastTapPos) < 30.0f)
            {
                resetView();
                lastTapTime = 0.0;
            }
            else
            {
                lastTapTime = now;
                lastTapPos = pos;
            }
        }
        gestureMoved = false;
        longPressEventValid = false;
        longPressFired = false;
    }
    else if (activePointers.size() == 1)
    {
        auto rest = activePointers.begin();
        pressStart = rest->second;
        pressTimeStart = viewTimeOffset;
        pressPitchStart = viewPitchOffset;
        gestureMoved = true;
        longPressEventValid = false;
        longPressFired = false;
    }
    else if (activePointers.empty())
    {
        gestureMoved = false;
        longPressEventValid = false;
        longPressFired = false;
    }
}

void ScoreView::timerCallback()
{
    stopTimer();
    if (! longPressEventValid || gestureMoved || activePointers.size() != 1)
        return;
    longPressFired = true;
    const bool second = longPressEventSecond;
    const auto id = longPressEventId;
    juce::Component::SafePointer<ScoreView> safeThis (this);
    if (onLongPressEvent)
        onLongPressEvent (second, id);
    if (safeThis == nullptr || ! isShowing())
        return;

    juce::PopupMenu menu;
    menu.addItem (1, "Delete event");
    menu.addItem (2, "Show info");
    const auto screenPos = localPointToGlobal (longPressPos.toInt());
    menu.showMenuAsync (
        juce::PopupMenu::Options().withTargetScreenArea (
            juce::Rectangle<int> (screenPos.x, screenPos.y, 1, 1)),
        [safeThis, second, id] (int result)
        {
            if (safeThis == nullptr)
                return;
            if (result == 1 && safeThis->onDeleteEvent != nullptr)
                safeThis->onDeleteEvent (second, id);
        });
}

void ScoreView::mouseWheelMove (const juce::MouseEvent& e,
                                const juce::MouseWheelDetails& wheel)
{
    if (composition == nullptr) return;
    const auto pos = e.getPosition().toFloat();
    const double amount = (double) wheel.deltaY + (double) wheel.deltaX;
    if (std::abs (amount) < 1.0e-6) return;

    const auto side = verticalStaffArea();
    if (side.contains (pos))
    {
        scrollStaff (side, verticalStaffFirstRow, amount);
        repaint();
        return;
    }
    if (! plotArea().contains (pos)) return;

    // Ctrl/Cmd + wheel = zoom time, Alt + wheel = zoom pitch,
    // Shift + wheel = pan time, plain wheel = pan pitch.
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        zoomTime (amount > 0.0 ? 1.25 : 0.8);
    else if (e.mods.isAltDown())
        zoomPitch (amount > 0.0 ? 1.25 : 0.8);
    else if (e.mods.isShiftDown())
        panTime (amount > 0.0 ? -0.15 : 0.15);
    else
        panPitch (amount > 0.0 ? -0.10 : 0.10);
}

bool ScoreView::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    const auto mods = key.getModifiers().getRawFlags() & juce::ModifierKeys::allKeyboardModifiers;
    if ((code == 'M' || code == 'm') && mods == juce::ModifierKeys::commandModifier
        && onToggleMeasures != nullptr)
    {
        onToggleMeasures();
        return true;
    }
    if (mods == juce::ModifierKeys::ctrlModifier && onRedrawScore != nullptr)
    {
        if (code == 'R' || code == 'r' || code == 'A' || code == 'a')
        {
            onRedrawScore (code == 'A' || code == 'a');
            return true;
        }
    }
    if (onToolShortcut != nullptr && onToolShortcut (key))
        return true;
    if (key.getModifiers().isCommandDown())
    {
        if ((code == 'C' || code == 'c') && hasSelection() && onCopySelection != nullptr)
        {
            onCopySelection();
            return true;
        }
        if ((code == 'V' || code == 'v') && onPasteSelection != nullptr)
        {
            onPasteSelection();
            return true;
        }
    }
    if (code == juce::KeyPress::escapeKey && hasSelection())
    {
        clearSelection();
        return true;
    }
    if ((code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        && hasSelection())
    {
        if (selection.size() > 1 && onDeleteSelection != nullptr)
        {
            onDeleteSelection();
            return true;
        }
        if (onDeleteEvent != nullptr)
        {
            const auto ref = selection.back();
            onDeleteEvent (ref.secondLayer, ref.id);
            return true;
        }
    }
    if (code == juce::KeyPress::homeKey)
    {
        resetView();
        return true;
    }
    return false;
}
