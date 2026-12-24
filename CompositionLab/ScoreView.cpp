#include "ScoreView.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace {

const char* chromaticName (int pitchClass)
{
    static const char* names[12] = {"C", "C#", "D", "D#", "E", "F",
                                    "F#", "G", "G#", "A", "A#", "B"};
    return names[pitchClass];
}

int naturalSemitone (int pitchClass)
{
    static const int natural[12] = {0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11};
    return natural[pitchClass];
}

int stepForNatural (int natural)
{
    switch (natural)
    {
        case 0:  return 0;   // C
        case 2:  return 1;   // D
        case 4:  return 2;   // E
        case 5:  return 3;   // F
        case 7:  return 4;   // G
        case 9:  return 5;   // A
        case 11: return 6;   // B
    }
    return 0;
}

int positiveMod (int value, int modulus)
{
    const int r = value % modulus;
    return r < 0 ? r + modulus : r;
}

juce::String noteName (int quarterTone)
{
    const double midi = 60.0 + (quarterTone - 72) / 2.0;
    const int note = static_cast<int> (std::floor (midi));
    const double fraction = midi - static_cast<double> (note);
    juce::String name = chromaticName (positiveMod (note, 12));
    if (fraction >= 0.25)
        name << "+";
    name << juce::String (note / 12 - 1);
    return name;
}

struct Diatonic
{
    int step = 0;
    int octave = 4;
    double alter = 0.0;
};

Diatonic diatonicOf (int quarterTone)
{
    const double midi = 60.0 + (quarterTone - 72) / 2.0;
    const int note = static_cast<int> (std::floor (midi));
    const double fraction = midi - static_cast<double> (note);
    const int pitchClass = positiveMod (note, 12);
    const int natural = naturalSemitone (pitchClass);
    const int base = note - (pitchClass - natural);

    Diatonic d;
    d.step = stepForNatural (natural);
    d.octave = base / 12 - 1;
    d.alter = static_cast<double> (pitchClass - natural) + fraction;
    return d;
}

} // anonymous namespace

void ScoreView::setComposition (const guerrero::Composition* newComposition)
{
    const bool changed = newComposition != composition;
    composition = newComposition;
    hoveredEvent = -1;
    if (changed)
    {
        selection.clear();
        resetView();
    }
    computeExtents();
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

int ScoreView::hitEventAt (float x, float y) const
{
    if (composition == nullptr) return -1;
    const juce::Point<float> pos (x, y);
    if (showSecondLayer)
    {
        for (int i = (int) composition->secondLayer.size() - 1; i >= 0; --i)
        {
            const auto& event = composition->secondLayer[(size_t) i];
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter) continue;
            if (eventRect (event).expanded (2.0f).contains (pos)) return i;
        }
    }
    for (int i = (int) composition->events.size() - 1; i >= 0; --i)
    {
        const auto& event = composition->events[(size_t) i];
        if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter) continue;
        if (eventRect (event).expanded (2.0f).contains (pos)) return i;
    }
    return -1;
}

bool ScoreView::findEventAt (juce::Point<float> pos, bool& secondLayer,
                             int& index) const
{
    secondLayer = false;
    index = -1;
    if (composition == nullptr)
        return false;
    if (showSecondLayer)
    {
        for (int i = (int) composition->secondLayer.size() - 1; i >= 0; --i)
        {
            const auto& event = composition->secondLayer[(size_t) i];
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
                continue;
            if (eventRect (event).expanded (4.0f).contains (pos))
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
        if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
            continue;
        if (eventRect (event).expanded (4.0f).contains (pos))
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
    if (index < 0 || index >= (int) events.size())
        return {};
    return eventRect (events[(size_t) index]);
}

void ScoreView::selectEvent (bool secondLayer, int index, bool toggle)
{
    if (composition == nullptr)
        return;
    const auto& list = secondLayer ? composition->secondLayer
                                   : composition->events;
    if (index < 0 || index >= (int) list.size())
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
    if (onSelectionChanged)
        onSelectionChanged();
    grabKeyboardFocus();
    repaint();
}

void ScoreView::setPreviewEvents (
    const std::vector<guerrero::MusicalEvent>* events)
{
    previewEvents = events;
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

    for (const auto& event : composition->events)
    {
        addTime (event.startTime.toDouble() + event.duration.toDouble());
        auto includePitch = [&] (int value)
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
        if (event.pitch.has_value())
            includePitch (event.pitch->value);
        for (const auto& chordPitch : event.chord)
            includePitch (chordPitch.value);
    }
    for (const auto& event : composition->secondLayer)
    {
        addTime (event.startTime.toDouble() + event.duration.toDouble());
        if (event.pitch.has_value())
        {
            if (! havePitch)
            {
                pitchLo = pitchHi = event.pitch->value;
                havePitch = true;
            }
            else
            {
                pitchLo = std::min (pitchLo, event.pitch->value);
                pitchHi = std::max (pitchHi, event.pitch->value);
            }
        }
        for (const auto& chordPitch : event.chord)
        {
            if (! havePitch)
            {
                pitchLo = pitchHi = chordPitch.value;
                havePitch = true;
            }
            else
            {
                pitchLo = std::min (pitchLo, chordPitch.value);
                pitchHi = std::max (pitchHi, chordPitch.value);
            }
        }
    }
    if (previewEvents != nullptr)
    {
        for (const auto& event : *previewEvents)
        {
            addTime (event.startTime.toDouble() + event.duration.toDouble());
            if (event.pitch.has_value())
            {
                if (! havePitch)
                {
                    pitchLo = pitchHi = event.pitch->value;
                    havePitch = true;
                }
                else
                {
                    pitchLo = std::min (pitchLo, event.pitch->value);
                    pitchHi = std::max (pitchHi, event.pitch->value);
                }
            }
            for (const auto& chordPitch : event.chord)
            {
                pitchLo = std::min (pitchLo, chordPitch.value);
                pitchHi = std::max (pitchHi, chordPitch.value);
            }
        }
    }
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

    std::vector<int> seen;
    for (const auto& event : composition->events)
        seen.push_back (static_cast<int> (event.voiceId));
    for (const auto& event : composition->secondLayer)
        seen.push_back (static_cast<int> (event.voiceId));
    if (previewEvents != nullptr)
        for (const auto& event : *previewEvents)
            seen.push_back (static_cast<int> (event.voiceId));
    std::sort (seen.begin(), seen.end());
    seen.erase (std::unique (seen.begin(), seen.end()), seen.end());
    voices = std::move (seen);

    double t = 0.0;
    for (uint32_t measure = 0; t < timeEnd + 1.0e-9 && measure < 100000; ++measure)
    {
        measureStarts.push_back (t);
        const guerrero::ResolvedMeter meter = composition->meterForMeasure (measure);
        t += 4.0 * static_cast<double> (meter.numerator)
             / static_cast<double> (meter.denominator);
        if (measureStarts.size() > 2000)
            break;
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
    auto r = getLocalBounds().toFloat().reduced (8.0f);
    r.removeFromBottom (38.0f);
    return r;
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

float ScoreView::staffY (int quarterTone, int voice) const
{
    const Diatonic d = diatonicOf (quarterTone);
    const int diatonic = d.octave * 7 + d.step;
    return staffBottomLine (voice)
           - static_cast<float> (diatonic - 30) * (staffLineGap() * 0.5f);
}

juce::Rectangle<float> ScoreView::eventRect (const guerrero::MusicalEvent& event) const
{
    const auto plot = plotArea();
    const double start = event.startTime.toDouble();
    const double end = start + event.duration.toDouble();
    const float x0 = xForTime (start);
    const float x1 = xForTime (end);
    const float width = juce::jmax (2.0f, x1 - x0);

    if (showStaff)
    {
        const int voice = static_cast<int> (event.voiceId);
        const float y = event.pitch.has_value()
                            ? staffY (event.pitch->value, voice)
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

    const int index = voiceIndex (static_cast<int> (event.voiceId));
    const float laneHeight = plot.getHeight()
                             / static_cast<float> (juce::jmax (static_cast<size_t> (1), voices.size()));
    const float laneY = plot.getY() + static_cast<float> (index) * laneHeight;
    const float height = juce::jmax (3.0f, laneHeight * 0.6f);
    return { x0, laneY + (laneHeight - height) * 0.5f, width, height };
}

juce::Colour ScoreView::eventColour (const guerrero::MusicalEvent& event,
                                     juce::Colour fallback) const
{
    return compositionlab::scoreEventColour (
        colourMode, (int) event.materialId,
        event.pitch.has_value() ? (int) event.pitch->value : -1,
        (int) event.voiceId, event.dynamics, event.duration.toDouble(),
        showMaterials, fallback);
}

juce::String ScoreView::eventText (const guerrero::MusicalEvent& event) const
{
    juce::String s;
    s << "v" << static_cast<int> (event.voiceId) << "  ";
    if (event.pitch.has_value())
    {
        s << noteName (event.pitch->value) << " (" << (int) event.pitch->value << ")";
        for (const auto& chordPitch : event.chord)
            s << " + " << noteName (chordPitch.value)
              << " (" << (int) chordPitch.value << ")";
        s << "  ";
    }
    else
        s << "rest  ";
    s << "start " << juce::String (event.startTime.toDouble(), 3)
      << "  dur " << juce::String (event.duration.toDouble(), 3)
      << "  dyn " << juce::String (event.dynamics, 2)
      << "  mat " << (int) event.materialId;
    if (event.articulation != 0 || event.flags != 0)
        s << "  art " << (int) event.articulation << " flags " << (int) event.flags;

    // The rhythmic address: measure, beat, the beat's subdivision count, the
    // position inside it, and the mesh-wide slot. The mesh comes from the
    // voice's persisted rhythm grid; without one a 4-per-beat mesh is assumed.
    if (! measureStarts.empty() && event.startTime.isValid())
    {
        const double start = event.startTime.toDouble();
        size_t measure = 0;
        while (measure + 1 < measureStarts.size()
               && measureStarts[measure + 1] <= start + 1.0e-9)
            ++measure;

        const auto meter = composition->meterForMeasure ((uint32_t) measure);
        const double beatLength = 4.0 / (double) meter.denominator;
        const double intoMeasure = start - measureStarts[measure];
        int beat = (int) std::floor (intoMeasure / beatLength);
        beat = juce::jlimit (0, (int) meter.numerator - 1, beat);
        const double intoBeat = intoMeasure - (double) beat * beatLength;

        const guerrero::RhythmGrid* grid = nullptr;
        for (const auto& candidate : composition->rhythmGrids)
            if (candidate.voiceId == event.voiceId)
                grid = &candidate;

        std::vector<int> counts ((size_t) meter.numerator, 4);
        if (grid != nullptr)
        {
            for (const auto& measureGrid : grid->measures)
                if (measureGrid.measure == (uint32_t) measure)
                    for (size_t i = 0;
                         i < counts.size() && i < measureGrid.subdivisions.size();
                         ++i)
                        counts[i] = (int) measureGrid.subdivisions[i];
        }
        else if (event.rhythmicProvenance.has_value())
        {
            for (const auto& component : event.rhythmicProvenance->components)
                if (component.measure == (uint32_t) measure
                    && component.beat < counts.size())
                    counts[component.beat] = (int) component.subdivisionCount;
        }

        const int count = counts[(size_t) beat];
        int subdivision = (int) std::floor (intoBeat / beatLength * count);
        subdivision = juce::jlimit (0, count - 1, subdivision);

        int accumulated = 0;
        for (size_t m = 0; m < measure; ++m)
        {
            int total = 0;
            bool haveTotal = false;
            if (grid != nullptr)
                for (const auto& measureGrid : grid->measures)
                    if (measureGrid.measure == (uint32_t) m)
                    {
                        for (const uint32_t value : measureGrid.subdivisions)
                            total += (int) value;
                        haveTotal = true;
                    }
            if (! haveTotal)
                total = (int) composition->meterForMeasure ((uint32_t) m).numerator * 4;
            accumulated += total;
        }
        for (int b = 0; b < beat; ++b)
            accumulated += counts[(size_t) b];

        s << "  m" << (int) measure << " b" << beat << " figu " << count
          << " pos " << (subdivision + 1) << "  slot " << (subdivision + 1)
          << "/" << count << "  acc " << accumulated
          << "  gral " << (accumulated + 1);
    }
    return s;
}

void ScoreView::drawStaff (juce::Graphics& g) const
{
    const auto plot = plotArea();
    const float gap = staffLineGap();

    for (size_t vi = 0; vi < voices.size(); ++vi)
    {
        const int voice = voices[vi];
        if (voiceFilter >= 0 && voice != voiceFilter)
            continue;

        const float bottom = staffBottomLine (voice);
        const float top = bottom - 4.0f * gap;

        g.setColour (juce::Colour (0xff50525e));
        for (int line = 0; line < 5; ++line)
            g.drawHorizontalLine ((int) (bottom - (float) line * gap),
                                  plot.getX(), plot.getRight());

        g.setColour (juce::Colour (0xffd0d4de));
        g.setFont (juce::Font (juce::FontOptions (gap * 2.4f)));
        g.drawText ("G", (int) plot.getX() + 2, (int) (top + gap),
                    16, (int) (gap * 4.0f), juce::Justification::centredLeft, false);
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
            if (static_cast<int> (event.voiceId) != voice)
                continue;
            if (voiceFilter >= 0 && voice != voiceFilter)
                continue;

            const float x = xForTime (event.startTime.toDouble());
            if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                continue;

            if (! event.pitch.has_value())
            {
                const float middle = bottom - 2.0f * gap;
                g.setColour (juce::Colour (0xffa0a4b0));
                g.fillRect (x - 3.0f, middle - 1.5f, 6.0f, 3.0f);
                continue;
            }

            const Diatonic d = diatonicOf (event.pitch->value);
            const int diatonic = d.octave * 7 + d.step;
            const float y = bottom - static_cast<float> (diatonic - 30) * (gap * 0.5f);

            juce::Colour colour = eventColour (event,
                                               juce::Colour (0xffd0d4de));
            if (showDynamics
                && colourMode != compositionlab::ScoreColourMode::Dynamics)
                colour = colour.withMultipliedBrightness (
                    0.5f + 0.5f * (float) juce::jlimit (0.0, 1.0, event.dynamics));

            auto drawHead = [&] (int quarterTone, bool chordNote)
            {
                const Diatonic note = diatonicOf (quarterTone);
                const int line = note.octave * 7 + note.step;
                const float headY =
                    bottom - static_cast<float> (line - 30) * (gap * 0.5f);

                if (line < 30)
                    for (int l = 28; l >= line; l -= 2)
                        g.drawHorizontalLine (
                            (int) (bottom - (float) (l - 30) * gap * 0.5f),
                            x - 8.0f, x + 8.0f);
                if (line > 38)
                    for (int l = 40; l <= line; l += 2)
                        g.drawHorizontalLine (
                            (int) (bottom - (float) (l - 30) * gap * 0.5f),
                            x - 8.0f, x + 8.0f);

                g.setColour (colour);
                g.fillEllipse (x - 4.0f, headY - 2.5f, 9.0f, 5.0f);
                if (! chordNote)
                    g.drawLine (x + 4.0f, headY, x + 4.0f,
                                headY - gap * 2.6f, 1.2f);

                if (note.alter > 0.0)
                {
                    const juce::String accidental =
                        note.alter >= 1.5 ? "#+"
                        : note.alter >= 1.0 ? "#" : "+";
                    g.setFont (juce::Font (juce::FontOptions (11.0f)));
                    g.drawText (accidental, (int) x - 16, (int) headY - 7,
                                12, 14, juce::Justification::centredLeft, false);
                }
            };

            drawHead (event.pitch->value, false);
            for (const auto& chordPitch : event.chord)
                drawHead (chordPitch.value, true);

            if (showTechniques && (event.articulation != 0 || event.flags != 0))
            {
                g.setColour (juce::Colour (0xffd0b080));
                g.fillEllipse (x - 1.5f, y - 7.0f, 3.0f, 3.0f);
            }
            if ((int) i == hoveredEvent)
            {
                g.setColour (juce::Colours::white);
                g.drawEllipse (x - 6.0f, y - 4.5f, 13.0f, 9.0f, 1.2f);
            }
        }
    }
}

void ScoreView::paint (juce::Graphics& g)
{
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
    g.setColour (juce::Colour (0xff0b0d11));
    g.fillRect (plot);
    g.setColour (juce::Colour (0xff2a2b35));
    g.drawRect (plot, 1.0f);

    // M41: keep zoomed/panned drawing inside the plot rectangle.
    {
    juce::Graphics::ScopedSaveState clipState (g);
    g.reduceClipRegion (plot.toNearestInt());

    if (showMeasures)
    {
        for (size_t i = 0; i < measureStarts.size(); ++i)
        {
            const float x = xForTime (measureStarts[i]);
            g.setColour (juce::Colour (i % 4 == 0 ? 0xff50525e : 0xff262832));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            if (i % 4 == 0)
            {
                g.setColour (juce::Colour (0xffaeb4c4));
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                g.drawText ("m" + juce::String ((int) i + 1),
                            (int) x + 2, (int) plot.getY() + 2, 40, 14,
                            juce::Justification::centredLeft, false);
            }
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

    if (showTuplets && ! showStaff)
    {
        std::set<std::pair<uint32_t, uint32_t>> drawn;
        auto drawBeat = [&] (uint32_t measure, uint32_t beat, uint32_t count)
        {
            if (count < 2 || measure >= measureStarts.size())
                return;
            if (! drawn.insert ({measure, beat}).second)
                return;
            const auto meter = composition->meterForMeasure (measure);
            if (beat >= meter.numerator)
                return;
            const double beatLength = 4.0 / static_cast<double> (meter.denominator);
            const double beatStart =
                measureStarts[measure]
                + static_cast<double> (beat) * beatLength;
            for (uint32_t s = 1; s < count; ++s)
            {
                const double t = beatStart
                    + static_cast<double> (s) / (double) count * beatLength;
                g.setColour (juce::Colour (0x44ffffff));
                g.drawVerticalLine ((int) xForTime (t),
                                    plot.getBottom() - 14.0f,
                                    plot.getBottom() - 2.0f);
            }
            g.setColour (juce::Colour (0x88d8dbe4));
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.drawText (juce::String ((int) count),
                        (int) xForTime (beatStart) + 2,
                        (int) plot.getY() + 22, 24, 11,
                        juce::Justification::centredLeft, false);
        };

        for (const auto& grid : composition->rhythmGrids)
            for (const auto& measureGrid : grid.measures)
                for (size_t beat = 0; beat < measureGrid.subdivisions.size(); ++beat)
                    drawBeat (measureGrid.measure, (uint32_t) beat,
                              measureGrid.subdivisions[beat]);

        for (const auto& event : composition->events)
        {
            if (! event.rhythmicProvenance.has_value())
                continue;
            for (const auto& component : event.rhythmicProvenance->components)
                drawBeat (component.measure, component.beat,
                          component.subdivisionCount);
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

            const double slot = (destX1 - destX0)
                                / (double) juce::jmax (1u, segment.slotCount);
            for (uint32_t s = 0; s < segment.slotCount; ++s)
            {
                const float x = destX0 + (float) s * (float) slot;
                g.setColour (juce::Colour (selected ? 0xcc9cc8ff : 0x6680b0ff));
                g.drawVerticalLine ((int) x, plot.getY() + 12.0f,
                                    plot.getY() + 20.0f);
            }
        }
    }

    if (showPhrases)
    {
        for (const auto& phrase : composition->phrases)
        {
            const double start = phrase.startMeasure < measureStarts.size()
                                     ? measureStarts[phrase.startMeasure] : timeEnd;
            const double end = phrase.endMeasure < measureStarts.size()
                                   ? measureStarts[phrase.endMeasure] : timeEnd;
            const float x0 = xForTime (start);
            const float x1 = xForTime (end);
            const bool architectural =
                phrase.kind == guerrero::PhraseKind::Architectural;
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
        std::vector<size_t> counts (measureStarts.size(), 0);
        size_t maxCount = 0;
        for (const auto& event : composition->events)
        {
            const double t = event.startTime.toDouble();
            for (size_t m = 0; m < measureStarts.size(); ++m)
            {
                const double next = (m + 1 < measureStarts.size())
                                        ? measureStarts[m + 1] : timeEnd;
                if (t >= measureStarts[m] && t < next)
                {
                    ++counts[m];
                    maxCount = std::max (maxCount, counts[m]);
                    break;
                }
            }
        }
        if (maxCount > 0)
        {
            for (size_t m = 0; m < counts.size(); ++m)
            {
                const float x0 = xForTime (measureStarts[m]);
                const float x1 = xForTime ((m + 1 < measureStarts.size())
                                               ? measureStarts[m + 1] : timeEnd);
                const float h = (float) counts[m] / (float) maxCount
                                * plot.getHeight() * 0.18f;
                g.setColour (juce::Colour (0x5560a0ff));
                g.fillRect (x0, plot.getY(), juce::jmax (1.0f, x1 - x0), h);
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
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
                continue;

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;

            juce::Colour colour = eventColour (event,
                                               juce::Colour (0xff8fd0a0));
            if (showDynamics
                && colourMode != compositionlab::ScoreColourMode::Dynamics)
                colour = colour.withMultipliedBrightness (
                    0.45f + 0.55f * (float) juce::jlimit (0.0, 1.0, event.dynamics));

            g.setColour (colour);
            g.fillRect (r);
            if (event.pitch.has_value())
            {
                g.setColour (colour.darker (0.6f));
                g.drawRect (r, 0.5f);
                for (const auto& chordPitch : event.chord)
                {
                    const juce::Rectangle<float> chordRect (
                        r.getX(), yForPitch (chordPitch.value) - 3.0f,
                        r.getWidth(), 6.0f);
                    g.setColour (colour);
                    g.fillRect (chordRect);
                    g.setColour (colour.darker (0.6f));
                    g.drawRect (chordRect, 0.5f);
                }
            }
            if (showTechniques && (event.articulation != 0 || event.flags != 0))
            {
                g.setColour (juce::Colour (0xffd0b080));
                g.fillRect (r.getX(), r.getBottom() + 1.0f, r.getWidth(), 1.5f);
            }
            if ((int) i == hoveredEvent)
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

    if (playhead >= 0.0)
    {
        const auto playheadArea = plotArea();
        const float x = playheadArea.getX()
            + (float) juce::jlimit (0.0, 1.0, playhead) * playheadArea.getWidth();
        g.setColour (juce::Colour (0xffffa040));
        g.drawVerticalLine ((int) x, playheadArea.getY(), playheadArea.getBottom());
        g.fillRect (x - 3.0f, playheadArea.getY(), 6.0f, 5.0f);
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
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
                continue;
            const bool owned = ownedBySelected (event.id);

            if (showStaff)
            {
                const float x = xForTime (event.startTime.toDouble());
                if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                    continue;
                const int voice = (int) event.voiceId;
                if (event.pitch.has_value())
                {
                    const float y = staffY (event.pitch->value, voice);
                    g.setColour (owned ? juce::Colour (0xffffc060) : layerColour);
                    g.drawEllipse (x - 4.5f, y - 3.0f, 10.0f, 6.0f,
                                   owned ? 2.0f : 1.4f);
                }
                else
                {
                    const float middle = staffBottomLine (voice) - 2.0f * staffLineGap();
                    g.setColour (owned ? juce::Colour (0xffffc060) : layerColour);
                    g.drawRect (x - 4.0f, middle - 2.0f, 8.0f, 4.0f,
                                owned ? 1.8f : 1.2f);
                }
                continue;
            }

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;
            g.setColour (owned ? juce::Colour (0xffffc060) : layerColour);
            g.drawRect (r, owned ? 2.5f : 1.5f);
            if (isSelected (true, event.id))
            {
                g.setColour (juce::Colour (0xffffd060));
                g.drawRect (r.expanded (3.0f), 2.0f);
            }
            if (event.pitch.has_value())
                for (const auto& chordPitch : event.chord)
                    g.drawRect (juce::Rectangle<float> (
                                    r.getX(), yForPitch (chordPitch.value) - 3.0f,
                                    r.getWidth(), 6.0f),
                                1.0f);
        }
    }

    if (previewEvents != nullptr)
    {
        const juce::Colour previewColour (0xffff78c8);
        for (const auto& event : *previewEvents)
        {
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
                continue;

            if (showStaff)
            {
                const float x = xForTime (event.startTime.toDouble());
                if (x < plot.getX() - 10.0f || x > plot.getRight() + 10.0f)
                    continue;
                if (event.pitch.has_value())
                {
                    const float y = staffY (event.pitch->value,
                                            (int) event.voiceId);
                    g.setColour (previewColour);
                    g.drawEllipse (x - 4.5f, y - 3.0f, 10.0f, 6.0f, 1.2f);
                }
                continue;
            }

            const auto r = eventRect (event);
            if (r.isEmpty())
                continue;
            g.setColour (previewColour);
            g.drawRect (r, 1.0f);
            if (event.pitch.has_value())
                for (const auto& chordPitch : event.chord)
                    g.drawRect (juce::Rectangle<float> (
                                    r.getX(), yForPitch (chordPitch.value) - 3.0f,
                                    r.getWidth(), 6.0f),
                                1.0f);
        }
    }

    } // M41 view clip

    auto readout = getLocalBounds().removeFromBottom (34).reduced (8, 3).toFloat();
    g.setColour (juce::Colour (0xff101014));
    g.fillRect (readout);
    g.setColour (juce::Colour (0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (13.0f)));

    juce::String text;
    if (hoveredEvent >= 0 && hoveredEvent < (int) composition->events.size())
        text = eventText (composition->events[(size_t) hoveredEvent]);
    else if (! selection.empty())
    {
        if (selection.size() == 1)
        {
            const auto& ref = selection.back();
            const auto& list = ref.secondLayer ? composition->secondLayer
                                               : composition->events;
            for (const auto& event : list)
            {
                if (event.id != ref.id) continue;
                text = (ref.secondLayer ? "2nd layer  " : juce::String())
                       + eventText (event)
                       + "   [Del: delete, Shift/Ctrl+tap: add, drag: pan, wheel: zoom]";
                break;
            }
        }
        else
        {
            int secondCount = 0;
            for (const auto& ref : selection)
                if (ref.secondLayer) ++secondCount;
            text = juce::String ((int) selection.size())
                   + " events selected (" + juce::String (secondCount)
                   + " in the 2nd layer)   [Del: delete selection, Esc: clear]";
        }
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
    g.drawText (text, readout.reduced (4.0f, 0.0f).toNearestInt(),
                juce::Justification::centredLeft, true);
}

void ScoreView::mouseMove (const juce::MouseEvent& e)
{
    hoveredEvent = -1;
    if (composition != nullptr)
    {
        const auto pos = e.getPosition().toFloat();
        for (size_t i = 0; i < composition->events.size(); ++i)
        {
            const auto& event = composition->events[i];
            if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
                continue;
            if (eventRect (event).contains (pos))
            {
                hoveredEvent = (int) i;
                break;
            }
        }
    }
    repaint();
}

void ScoreView::mouseExit (const juce::MouseEvent&)
{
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

void ScoreView::mouseDoubleClick (const juce::MouseEvent&)
{
    resetView();
}

void ScoreView::pointerDown (int pointerIndex, juce::Point<float> pos,
                             juce::ModifierKeys mods)
{
    if (composition == nullptr)
        return;
    const auto plot = plotArea();
    if (! plot.contains (pos))
        return;

    activePointers[pointerIndex] = pos;
    if (activePointers.size() == 1)
    {
        gestureMoved = false;
        longPressFired = false;
        longPressEventValid = false;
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
    const bool wasSingle = activePointers.size() == 1;
    const bool moved = gestureMoved;
    const bool fired = longPressFired;
    const bool wasEvent = longPressEventValid;
    activePointers.erase (it);
    stopTimer();

    if (wasSingle)
    {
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
    if (onLongPressEvent)
        onLongPressEvent (second, id);

    juce::Component::SafePointer<ScoreView> safeThis (this);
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
    if (! plotArea().contains (pos)) return;
    const double amount = (double) wheel.deltaY + (double) wheel.deltaX;
    if (std::abs (amount) < 1.0e-6) return;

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
