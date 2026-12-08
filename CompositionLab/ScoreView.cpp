#include "ScoreView.h"

#include <algorithm>
#include <cmath>

void ScoreView::setComposition (const guerrero::Composition* newComposition)
{
    composition = newComposition;
    hoveredEvent = -1;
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
    }
    for (const auto& mass : composition->masses)
        addTime (mass.startTime.toDouble() + mass.duration.toDouble());
    for (const auto& section : composition->sections)
        addTime (section.startTime.toDouble() + section.duration.toDouble());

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
        seen.push_back ((int) event.voiceId);
    std::sort (seen.begin(), seen.end());
    seen.erase (std::unique (seen.begin(), seen.end()), seen.end());
    voices = std::move (seen);

    double t = 0.0;
    for (uint32_t measure = 0; t < timeEnd + 1.0e-9 && measure < 100000; ++measure)
    {
        measureStarts.push_back (t);
        const guerrero::ResolvedMeter meter = composition->meterForMeasure (measure);
        t += 4.0 * (double) meter.numerator / (double) meter.denominator;
        if (measureStarts.size() > 2000)
            break;
    }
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
    return plot.getX() + (float) (beats / timeEnd) * plot.getWidth();
}

float ScoreView::yForPitch (int quarterTone) const
{
    const auto plot = plotArea();
    const float range = (float) (pitchHi - pitchLo);
    return plot.getBottom() - (float) (quarterTone - pitchLo) / range * plot.getHeight();
}

int ScoreView::voiceIndex (int voice) const
{
    const auto it = std::find (voices.begin(), voices.end(), voice);
    return it == voices.end() ? 0 : (int) (it - voices.begin());
}

juce::Rectangle<float> ScoreView::eventRect (const guerrero::MusicalEvent& event) const
{
    const auto plot = plotArea();
    const double start = event.startTime.toDouble();
    const double end = start + event.duration.toDouble();
    const float x0 = xForTime (start);
    const float x1 = xForTime (end);
    const float width = juce::jmax (2.0f, x1 - x0);

    if (showPitch)
    {
        if (! event.pitch.has_value())
            return { x0, plot.getBottom() - 5.0f, width, 3.0f };
        const float y = yForPitch (event.pitch->value);
        return { x0, y - 3.0f, width, 6.0f };
    }

    const int index = voiceIndex ((int) event.voiceId);
    const float laneHeight = plot.getHeight() / (float) juce::jmax ((size_t) 1, voices.size());
    const float laneY = plot.getY() + (float) index * laneHeight;
    const float height = juce::jmax (3.0f, laneHeight * 0.6f);
    return { x0, laneY + (laneHeight - height) * 0.5f, width, height };
}

juce::Colour ScoreView::materialColour (int material) const
{
    static const juce::Colour palette[6] = {
        juce::Colour (0xff8fd0a0), juce::Colour (0xff7fb0d0),
        juce::Colour (0xffd0b080), juce::Colour (0xffd080b0),
        juce::Colour (0xffb0d080), juce::Colour (0xffc090d0)
    };
    return palette[((material % 6) + 6) % 6];
}

juce::String ScoreView::eventText (const guerrero::MusicalEvent& event) const
{
    juce::String s;
    s << "v" << (int) event.voiceId << "  ";
    if (event.pitch.has_value())
        s << "pitch " << (int) event.pitch->value << "  ";
    else
        s << "rest  ";
    s << "start " << juce::String (event.startTime.toDouble(), 3)
      << "  dur " << juce::String (event.duration.toDouble(), 3)
      << "  dyn " << juce::String (event.dynamics, 2)
      << "  mat " << (int) event.materialId;
    if (event.rhythmicProvenance.has_value()
        && ! event.rhythmicProvenance->components.empty())
    {
        const auto& c = event.rhythmicProvenance->components.front();
        s << "  m" << (int) c.measure << " b" << (int) c.beat
          << " t" << (int) c.subdivisionCount << " p" << (int) c.firstSubdivision;
    }
    return s;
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

    if (showMeasures)
    {
        for (size_t i = 0; i < measureStarts.size(); ++i)
        {
            const float x = xForTime (measureStarts[i]);
            g.setColour (juce::Colour (i % 4 == 0 ? 0xff50525e : 0xff262832));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            if (i % 4 == 0)
            {
                g.setColour (juce::Colour (0xff8a8f9e));
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                g.drawText ("m" + juce::String ((int) i + 1),
                            (int) x + 2, (int) plot.getY() + 2, 40, 14,
                            juce::Justification::centredLeft, false);
            }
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

    for (size_t i = 0; i < composition->events.size(); ++i)
    {
        const auto& event = composition->events[i];
        if (voiceFilter >= 0 && (int) event.voiceId != voiceFilter)
            continue;

        const auto r = eventRect (event);
        if (r.isEmpty())
            continue;

        juce::Colour colour = showMaterials
                                  ? materialColour ((int) event.materialId)
                                  : juce::Colour (0xff8fd0a0);
        if (showDynamics)
            colour = colour.withMultipliedBrightness (
                0.45f + 0.55f * (float) juce::jlimit (0.0, 1.0, event.dynamics));

        g.setColour (colour);
        g.fillRect (r);
        if (event.pitch.has_value())
        {
            g.setColour (colour.darker (0.6f));
            g.drawRect (r, 0.5f);
        }
        if ((int) i == hoveredEvent)
        {
            g.setColour (juce::Colours::white);
            g.drawRect (r.expanded (2.0f), 1.5f);
        }
    }

    auto readout = getLocalBounds().removeFromBottom (34).reduced (8, 3).toFloat();
    g.setColour (juce::Colour (0xff101014));
    g.fillRect (readout);
    g.setColour (juce::Colour (0xffd8dbe4));
    g.setFont (juce::Font (juce::FontOptions (13.0f)));

    juce::String text;
    if (hoveredEvent >= 0 && hoveredEvent < (int) composition->events.size())
        text = eventText (composition->events[(size_t) hoveredEvent]);
    else
        text = "Move over a note.  "
               + juce::String ((int) composition->events.size()) + " events, "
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
