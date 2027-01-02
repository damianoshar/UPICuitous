#include "ScoreRenderer.h"
#include "FreqSpace.h"    // U9b: the grain the canvas paints is the engine's rule
#include "CanvasTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "ScoreGridTheme.h"
#include "ScoreZoneTheme.h"
#include "ScoreChromeTheme.h"
#include "ScoreGuideTheme.h"
#include "ScoreGestureTheme.h"

#include <algorithm>
#include <cmath>

//==============================================================================
// R5.1 (the review's R043): the score canvas's render.
//
// The bodies are the editor's, body for body. The colours, the order of the
// passes and the wording of the hint lines do not change by a character;
// Source/SelfTestScoreRender.cpp pins the picture.
namespace upic
{
    namespace score_render
    {
        juce::Colour paletteColour (int index)
        {
            return juce::Colour::fromHSV ((float) ((index * 5) % 12) / 12.0f, 0.62f, 0.94f, 1.0f);
        }

        juce::Colour arcColour (const Page& page, const Arc& arc, const std::vector<Waveform>* waves)
        {
            if (arc.colour) return juce::Colour (*arc.colour);
            if (arc.mode == 2) return juce::Colour (0xffeceff4);
            if (page.arcColourMode == 1) return paletteColour (page.paletteShift);
            if (page.arcColourMode == 3 || (page.arcColourMode == 2 && arc.mode == 1))
            {
                const auto key = (std::uint32_t) (page.arcColourMode == 3 ? arc.id : arc.sampleId);
                return paletteColour ((int) (key % 12) + page.paletteShift);
            }
            if (waves)
                for (const auto& w : *waves)
                    if (w.id == arc.waveformId) return w.colour;
            return juce::Colours::cyan;
        }

        // The grid's step: a round number the time lines fall on.
        static double niceStep (double raw)
        {
            double p = std::pow (10.0, std::floor (std::log10 (raw)));
            double m = raw / p;
            double s = m < 1.5 ? 1 : (m < 3.5 ? 2 : (m < 7.5 ? 5 : 10));
            return s * p;
        }

        // U9b: the grain staircase, painted.
        //
        // The page's pitch grain is a read-out: UpicEngine::arcPitch steps
        // arc.freqAt through upic::applyTemperament, so a drawn glissando is
        // heard as a ladder while the canvas used to show the smooth line.
        // This walks the same rule at paint time. Between two drawn points the
        // pitch holds at the earlier point's grain until the curve crosses the
        // next boundary, where it jumps; the boundary sits at grain index k +
        // 0.5 because that is where applyTemperament rounds up. Each crossing
        // contributes two points at one time - the tread's end and the riser's
        // start - so stroking the walk draws the ladder.
        //
        // The stored points are not moved: the drawing keeps the curve as it
        // was drawn, which is the machine's behaviour and the page's own
        // wording (Page.h:141). Crossings closer than a pixel collapse, and the
        // walk carries a budget so a page of a hundred divisions across ten
        // octaves cannot fill the path with risers the raster cannot show.
        //
        // Returns nothing when the page has no grain, which is every page
        // written before v1.32, and the canvas paints the plain polyline.
        static std::vector<ArcPoint> grainStaircase (const std::vector<ArcPoint>& pts,
                                              int divisions, double onePixelOfTime)
        {
            std::vector<ArcPoint> out;
            if (divisions <= 0 || pts.size () < 2) return out;

            const double ref = kDefaultRefFreq;
            const double d = (double) divisions;
            const auto freqAtGrain = [ref, d] (double index)
            {
                const double f = ref * std::exp2 (index / d);
                return (std::isfinite (f) && f > 0.0) ? f : 0.0;
            };

            int budget = 4096;
            out.reserve (pts.size () + 32);

            for (size_t i = 1; i < pts.size (); ++i)
            {
                const auto& a = pts[i - 1];
                const auto& b = pts[i];
                const double fa = std::isfinite (a.freq) && a.freq > 0.0 ? a.freq : 0.0;
                const double fb = std::isfinite (b.freq) && b.freq > 0.0 ? b.freq : 0.0;

                if (i == 1)
                {
                    const double start = fa > 0.0 ? freqAtGrain (std::round (std::log2 (fa / ref) * d)) : 0.0;
                    out.push_back ({ a.t, start > 0.0 ? start : a.freq, a.i });
                }

                double lastT = out.back ().t;
                if (! (b.t > a.t) || fa <= 0.0 || fb <= 0.0 || budget <= 0)
                {
                    const double end = fb > 0.0 ? freqAtGrain (std::round (std::log2 (fb / ref) * d)) : 0.0;
                    out.push_back ({ b.t, end > 0.0 ? end : b.freq, b.i });
                    continue;
                }

                const double n0 = std::log2 (fa / ref) * d;
                const double n1 = std::log2 (fb / ref) * d;
                const double dir = n1 >= n0 ? 1.0 : -1.0;
                // The lattice of boundaries is the half-integers; p is n0 shifted
                // onto it so the first one ahead of the travel direction is the
                // floor of p (going up) or of p - 1 (going down, past an exact
                // boundary).
                const double p = n0 - 0.5;
                const double fl = std::floor (p);
                double j = dir > 0 ? fl + 1.0 : (p > fl ? fl : fl - 1.0);
                double held = std::round (n0);

                while (budget-- > 0)
                {
                    const double boundary = j + 0.5;
                    if (dir > 0 ? boundary >= n1 : boundary <= n1) break;
                    const double u = (boundary - n0) / (n1 - n0);
                    const double tc = a.t + u * (b.t - a.t);
                    held += dir;
                    j += dir;
                    if (tc - lastT < onePixelOfTime) continue;   // sub-pixel tread
                    const double lvl = freqAtGrain (held - dir);
                    const double nxt = freqAtGrain (held);
                    if (lvl <= 0.0 || nxt <= 0.0) break;
                    const float press = a.i + (b.i - a.i) * (float) u;
                    out.push_back ({ tc, lvl, press });   // the tread runs to here
                    out.push_back ({ tc, nxt, press });   // and jumps here
                    lastT = tc;
                }

                const double end = freqAtGrain (std::round (n1));
                out.push_back ({ b.t, end > 0.0 ? end : b.freq, b.i });
            }

            return out;
        }

        // One pixel of time on this mapper: the walk above collapses grain
        // crossings closer than this because the raster cannot show them. Both
        // the arc body and the overlays that mark an arc need the same number,
        // so it is read from the mapper here rather than written out twice.
        static double onePixelOfTime (const State& s)
        {
            return s.mapper.durationSec / juce::jmax (0.001, s.mapper.timeZoom)
                                    / juce::jmax (1.0, (double) s.mapper.plot.getWidth());
        }

        // U9b: the ladder a page's grain paints an arc as, for the overlays that
        // mark an arc instead of drawing it. The Cut tool's highlight needs this:
        // since the hit tester began answering from the painted staircase, a
        // pointer grabs the arc where its grain puts it, and a highlight left on
        // the stored curve marks a line nobody can reach. An arc too short for a
        // staircase wears its stepped pitch the way its dot does, and a page with
        // no grain hands back the stored points untouched.
        //
        // The grain is an argument because the onion skin needs a different page's:
        // a ghost is shown so a composer can hear the next page against this one,
        // and the divisions that make it are that page's own.
        static std::vector<ArcPoint> paintedArc (const State& s, const std::vector<ArcPoint>& pts, int grain)
        {
            if (grain <= 0 || pts.empty ()) return pts;

            auto steps = grainStaircase (pts, grain, onePixelOfTime (s));
            if (steps.empty ())
                for (const auto& pt : pts)
                    steps.push_back ({ pt.t,
                        upic::applyTemperament (pt.freq, grain, upic::kDefaultRefFreq), pt.i });
            return steps;
        }

        static std::vector<ArcPoint> paintedArc (const State& s, const std::vector<ArcPoint>& pts)
        {
            return paintedArc (s, pts, s.page != nullptr ? s.page->pitchGrain : 0);
        }

        //================ the render =========================================
        void paint (juce::Graphics& g, const State& s)
        {
            g.fillAll (upic::uiBackground());
            auto r = s.mapper.plot;

            // frame
            g.setColour(juce::Colour(upic::canvas_theme::look().inspector.fill));
            g.fillRect(r);

            if (s.showGuides && (s.underlayImage.isValid() || s.onionPage != nullptr || ! s.underlayPreview.isEmpty()))
            {
                const juce::Graphics::ScopedSaveState clip (g);
                g.reduceClipRegion (r.getSmallestIntegerContainer());
                const auto& guides = upic::score_guide_theme::look();
                if (s.underlayImage.isValid() && s.page != nullptr && s.page->underlay)
                {
                    auto underlay = *s.page->underlay;
                    underlay.clampTo (s.page->frame());
                    const juce::Rectangle<float> bounds (
                        { s.mapper.timeToX (underlay.t0), s.mapper.freqToY (underlay.f1) },
                        { s.mapper.timeToX (underlay.t1), s.mapper.freqToY (underlay.f0) });
                    if (underlay.opacity > 0.0 && ! bounds.isEmpty() && bounds.intersects (r))
                    {
                        g.setOpacity ((float) underlay.opacity);
                        g.drawImage (s.underlayImage, bounds, juce::RectanglePlacement::stretchToFit);
                        if (! underlay.locked)
                        {
                            g.setColour (juce::Colour (guides.underlayFrame));
                            g.drawRect (bounds, 1.0f);
                        }
                    }
                }
                if (! s.underlayPreview.isEmpty())
                {
                    g.setColour (juce::Colour (guides.underlayFrame));
                    g.drawRect (s.underlayPreview, 1.5f);
                }
                if (s.onionPage != nullptr)
                {
                    g.setColour (juce::Colour (guides.onionGhost).withMultipliedAlpha (s.onionOpacity));
                    // U9c: the ghost wears its own page's grain. It is that page's
                    // sound the composer is lining up, so the ladder drawn here is
                    // the one that page would paint, whatever this page reads.
                    const int ghostGrain = s.onionPage->pitchGrain;
                    for (const auto& arc : s.onionPage->arcs)
                    {
                        if (arc.mode != s.layer || arc.points.empty()) continue;
                        const auto steps = paintedArc (s, arc.points, ghostGrain);
                        const auto position = [&] (const ArcPoint& point)
                        {
                            return juce::Point<float> { s.mapper.timeToX (point.t), s.mapper.freqToY (point.freq) };
                        };
                        const auto first = position (steps.front());
                        if (steps.size() == 1)
                        {
                            g.fillEllipse (first.x - 1.5f, first.y - 1.5f, 3.0f, 3.0f);
                            continue;
                        }
                        juce::Path ghost;
                        ghost.startNewSubPath (first);
                        for (size_t i = 1; i < steps.size(); ++i) ghost.lineTo (position (steps[i]));
                        g.strokePath (ghost, juce::PathStrokeType (1.5f));
                    }
                }
            }

            // Canvas texts (grid labels, zone labels, arc tags) are collected here
            // and painted in one final pass, so they always sit above zones/arcs.
            struct OverlayText { juce::String s; upic::TypeStep type; juce::Colour c; int x, y; };
            std::vector<OverlayText> overlay;
            std::vector<juce::Point<float>> pointHighlights;

            // sieve zones: translucent magnetic regions (under the grid)
            if (s.page)
            {
                for (const auto& z : s.page->zones)
                {
                    auto rect = s.mapper.zoneRect (z);
                    g.setColour(juce::Colour(upic::score_zone_theme::look().fill));
                    g.fillRect(rect);
                    g.setColour(z.id == s.selectedZone ? juce::Colour(upic::score_zone_theme::look().borderSelected)
                                                        : juce::Colour(upic::score_zone_theme::look().border));
                    g.drawRect(rect, z.id == s.selectedZone ? 2.0f : 1.0f);
                    juce::String lab = "m" + juce::String(z.m) + "{";
                    if ((int) z.remainders.size() >= z.m)
                        lab += "all";
                    else
                        for (size_t i = 0; i < z.remainders.size(); ++i)
                            lab += (i > 0 ? "," : "") + juce::String(z.remainders[i]);
                    lab += "}";
                    if (z.timeGrid > 0) lab += " " + juce::String(z.timeGrid, 0) + "/s";
                    if (z.stickiness >= 0.0)
                        lab += " s" + juce::String((int) std::round(z.stickiness * 100.0)) + "%";
                    overlay.push_back({ lab, upic::type_theme::look().scoreLabel, juce::Colour(upic::score_zone_theme::look().label), (int) rect.getX() + 4, (int) rect.getY() + 13 });
                }
            }

            // grid: time (sec) + pitch (chromatic C0..C9 + 440 line)
            if (s.showGrid && s.page)
            {
                double dur = s.page->durationSec;
                // vertical time lines every nice step
                double step = niceStep(dur / 8.0);
                g.setColour(juce::Colour(upic::score_grid_theme::look().grid));
                for (double t = 0; t <= dur + 1e-9; t += step)
                {
                    float x = s.mapper.timeToX (t);
                    if (x < r.getX() || x > r.getRight()) continue;
                    g.drawVerticalLine((int)x, r.getY(), r.getBottom());
                    if (x + 3 + 26 <= r.getRight()) // keep the label inside the plot
                        overlay.push_back({ juce::String((int)std::round(t)) + "s", upic::type_theme::look().scoreLabel,
                                            juce::Colour(upic::score_grid_theme::look().label), (int)x + 3, (int)r.getBottom() - 4 });
                }
                // horizontal pitch lines. Osc tab: C octaves + the A440 line with
                // note names. Sample and Live tabs: the same multiply-ratio grid -
                // strong lines at Ref x 2^k (1x = unison), faint half-octaves
                // between them, labels as multipliers. The Live tab has no
                // frequency reference: 1x is the mic input as-is.
                if (s.layer == 1 || s.layer == 2)
                {
                    const double ref = s.curRef > 0.0 ? s.curRef : upic::kDefaultRefFreq;
                    auto ratioText = [](double rt)
                    {
                        juce::String t = (rt >= 1.0) ? juce::String((int) std::lround(rt))
                                                     : juce::String(rt, rt >= 0.1 ? 3 : 4);
                        while (t.endsWithChar('0')) t = t.dropLastCharacters(1);
                        if (t.endsWithChar('.')) t = t.dropLastCharacters(1);
                        return t + "x";
                    };
                    for (int k = -8; k <= 8; ++k)
                    {
                        const double f = ref * std::pow(2.0, (double) k);
                        const double fh = f * juce::MathConstants<double>::sqrt2;
                        if (fh >= upic::kMinFreq && fh <= upic::kMaxFreq)
                        {
                            float yh = s.mapper.freqToY (fh);
                            if (yh >= r.getY() && yh <= r.getBottom())
                            {
                                g.setColour(juce::Colour(upic::score_grid_theme::look().faintLine));
                                g.drawHorizontalLine((int) yh, r.getX(), r.getRight());
                            }
                        }
                        if (f < upic::kMinFreq || f > upic::kMaxFreq) continue;
                        float y = s.mapper.freqToY (f);
                        if (y < r.getY() || y > r.getBottom()) continue;
                        const bool isRef = (k == 0);
                        g.setColour(isRef ? juce::Colour(upic::score_grid_theme::look().referenceLine) : juce::Colour(upic::score_grid_theme::look().strongLine));
                        g.drawHorizontalLine((int) y, r.getX(), r.getRight());
                        juce::String lab = ratioText(f / ref);
                        if (isRef) lab += (s.layer == 2 ? " (input)" : " (Ref)");
                        overlay.push_back({ lab, upic::type_theme::look().scoreLabel, juce::Colour(upic::score_grid_theme::look().label),
                                            (int) r.getX() + 3, (int) y - 3 });
                    }
                }
                else if (s.tuning != nullptr && s.tuning->custom)
                {
                    // M4: with a tuning loaded the guide lines are the scale's
                    // own degrees - the base (1/1) is the strong line, the
                    // other degrees the faint ones.
                    const int n = s.tuning->degrees();
                    int faint = 0;
                    for (const auto& st : s.tuning->axisStepsInRange(upic::kMinFreq, upic::kMaxFreq))
                    {
                        const double f = st.freq;
                        const long long si = (long long) std::llround(st.step);
                        const bool isBase = (((si % n) + n) % n) == 0;
                        float y = s.mapper.freqToY (f);
                        if (y < r.getY() || y > r.getBottom()) continue;
                        if (! isBase)
                        {
                            // the canvas is not a hatch: a scale with many
                            // degrees keeps only the first of them
                            if (++faint > 120) continue;
                            g.setColour(juce::Colour(upic::score_grid_theme::look().faintLine));
                            g.drawHorizontalLine((int)y, r.getX(), r.getRight());
                            continue;
                        }
                        g.setColour(juce::Colour(upic::score_grid_theme::look().strongLine));
                        g.drawHorizontalLine((int)y, r.getX(), r.getRight());
                        const int octave = (int) std::floor(st.step / (double) n);
                        overlay.push_back({ juce::MidiMessage::getMidiNoteName(s.tuning->baseNote + 12 * octave,
                                                                               true, true, 4),
                                            upic::type_theme::look().scoreLabel, juce::Colour(upic::score_grid_theme::look().label), (int)r.getX() + 3, (int)y - 3 });
                    }
                }
                else
                for (int midi = 12; midi <= 120; ++midi)
                {
                    double f = upic::midiToFreq((double)midi);
                    if (f < upic::kMinFreq || f > upic::kMaxFreq) continue;
                    const bool isC = (midi % 12 == 0);
                    const bool isA440 = (midi == 69);
                    float y = s.mapper.freqToY (f);
                    if (y < r.getY() || y > r.getBottom()) continue;
                    if (isA440) g.setColour(juce::Colour(upic::score_grid_theme::look().referenceLine));
                    else if (isC) g.setColour(juce::Colour(upic::score_grid_theme::look().strongLine));
                    else if (midi % 12 == 7 || midi % 12 == 5) g.setColour(juce::Colour(upic::score_grid_theme::look().faintLine));
                    else continue; // only draw some lines to avoid clutter
                    g.drawHorizontalLine((int)y, r.getX(), r.getRight());
                    if (isC || isA440)
                    {
                        overlay.push_back({ juce::MidiMessage::getMidiNoteName(midi, true, true, 4),
                                            upic::type_theme::look().scoreLabel, juce::Colour(upic::score_grid_theme::look().label), (int)r.getX() + 3, (int)y - 3 });
                    }
                }
            }

            // v1.33.2: show the active sieve's allowed pitches as faint guides.
            // Switching the Sieve box on/off changes the page immediately, and a
            // zone's own sieve and time grid are visible inside the zone. The
            // pitch guides are Hz/MIDI, so they belong to the Osc layer only
            // (Sample and Live map the vertical axis to ratios).
            //
            // The guides are the view's, not the piece's: the Layers view
            // switch takes them down without touching the sieve or the zones.
            if (s.page && s.showGuides)
            {
                const bool pitchGuides = (s.layer == 0);
                auto drawSievePitches = [&](int m, const std::vector<int>& R,
                                            double fLo, double fHi,
                                            float x0, float x1, juce::Colour col)
                {
                    if (m < 2 || R.empty() || x1 <= x0 + 1.0f) return;
                    if (s.tuning == nullptr) return;
                    // collect first: a dense sieve (e.g. all twelve semitones
                    // across nine octaves) would be a solid hatch, not a guide
                    std::vector<float> ys;
                    // M4: the sieve's m/R works on the tuning's axis - the
                    // semitones in 12-tone equal temperament, the scale's
                    // degrees in a tuning.
                    for (const auto& st : s.tuning->axisStepsInRange(fLo, fHi))
                    {
                        const long long si = (long long) std::llround(st.step);
                        const int rr = (int) (((si % m) + m) % m);
                        if (std::find (R.begin(), R.end(), rr) == R.end()) continue;
                        const float y = s.mapper.freqToY (st.freq);
                        if (y < r.getY() || y > r.getBottom()) continue;
                        if ((int) ys.size() >= 96) return;
                        ys.push_back (y);
                    }
                    g.setColour (col);
                    for (float y : ys)
                        g.drawHorizontalLine ((int) y, x0, x1);
                };

                if (pitchGuides && s.sieveOn)
                    drawSievePitches (s.sieveM, *s.sieveR, s.mapper.pitchLo, s.mapper.pitchHi,
                                      r.getX(), r.getRight(), juce::Colour (upic::score_guide_theme::look().sieveGuide));

                for (const auto& z : s.page->zones)
                {
                    const auto clip = s.mapper.zoneRect (z).getIntersection (r);
                    if (clip.isEmpty()) continue;
                    if (pitchGuides)
                        drawSievePitches (z.m, z.remainders,
                                          juce::jmin (z.f0, z.f1), juce::jmax (z.f0, z.f1),
                                          clip.getX(), clip.getRight(), juce::Colour (upic::score_guide_theme::look().zoneSieveGuide));
                    if (z.timeGrid > 0)
                    {
                        g.setColour (juce::Colour (upic::score_guide_theme::look().zoneTimeGrid));
                        const double step = 1.0 / z.timeGrid;
                        int guard = 0;
                        for (double t = 0.0; t <= s.page->durationSec + 1e-9 && guard < 512;
                             t += step, ++guard)
                        {
                            const float x = s.mapper.timeToX (t);
                            if (x < clip.getX() || x > clip.getRight()) continue;
                            g.drawVerticalLine ((int) x, clip.getY(), clip.getBottom());
                        }
                    }
                }

                // D7: the page's user guide lines. A vertical guide fixes a
                // time, a horizontal guide a pitch; they are view-only and
                // hide with the same canvas-layers switch as the sieve guides.
                g.setColour (juce::Colour (upic::score_guide_theme::look().userGuide));
                for (const auto& guide : s.page->guides)
                {
                    if (guide.vertical)
                    {
                        const float x = s.mapper.timeToX (guide.value);
                        if (x >= r.getX() && x <= r.getRight())
                            g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
                    }
                    else
                    {
                        const float y = s.mapper.freqToY (guide.value);
                        if (y >= r.getY() && y <= r.getBottom())
                            g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
                    }
                }
            }

            // arcs (each tab draws only its own layer: osc = mode 0,
            // sample = mode 1, live = mic-input arcs, mode 2)
            if (s.page)
            {
                const auto isSel = [&s] (int id)
                {
                    if (s.selArcs == nullptr) return false;
                    return std::find (s.selArcs->begin(), s.selArcs->end(), id) != s.selArcs->end();
                };

                // U9b: the page's grains, read once. Both are off by default and
                // the read-out only ever paints: the arcs keep the points they
                // were drawn with, so a page with grain loads, saves and edits
                // exactly as the same page without it.
                const int grain = s.page->pitchGrain;
                const int levels = s.page->ampGrain > 1 ? s.page->ampGrain : 0;
                const double onePixel = onePixelOfTime (s);
                const auto stepFreq = [grain] (double hz)
                {
                    return grain > 0 ? upic::applyTemperament (hz, grain, upic::kDefaultRefFreq) : hz;
                };
                const auto stepLevel = [levels] (float i)
                {
                    return levels > 0 ? upic::applyAmplitudeGrain (i, levels) : i;
                };

                for (const auto& arc : s.page->arcs)
                {
                    if (arc.mode != s.layer) continue;
                    const bool isLive = (arc.mode == 2);
                    juce::Colour c = arcColour (*s.page, arc, s.waves);
                    const bool sel = isSel (arc.id);
                    if (sel) c = c.brighter(0.6f);
                    if (arc.muted) c = c.withAlpha(0.25f);

                    const auto* points = &arc.points;
                    if (s.selectionPreview != nullptr)
                    {
                        const auto found = s.selectionPreview->find (arc.id);
                        if (found != s.selectionPreview->end()) points = &found->second;
                    }
                    const auto pointAt = [&] (int index) -> const ArcPoint&
                    {
                        if (s.pointPreview != nullptr)
                        {
                            const auto found = s.pointPreview->find ({ arc.id, index });
                            if (found != s.pointPreview->end()) return found->second;
                        }
                        return (*points)[(size_t) index];
                    };
                    const auto ink = c.withAlpha (arc.muted ? 0.3f : 0.95f);

                    // The line this arc is drawn with: the stored points (with any
                    // drag preview applied), read through the page's grain. A page
                    // without grain keeps the plain polyline and allocates nothing.
                    std::vector<ArcPoint> drawn, steps;
                    if (grain > 0)
                    {
                        drawn.reserve (points->size ());
                        for (int i = 0; i < (int) points->size (); ++i) drawn.push_back (pointAt (i));
                        steps = grainStaircase (drawn, grain, onePixel);
                    }
                    const bool stepped = ! steps.empty ();
                    const int count = stepped ? (int) steps.size () : (int) points->size ();
                    const auto geomAt = [&] (int index) -> const ArcPoint&
                    { return stepped ? steps[(size_t) index] : pointAt (index); };

                    if (! s.showIntensity)
                    {
                        juce::Path p;
                        bool first = true;
                        for (int i = 0; i < count; ++i)
                        {
                            const auto& pt = geomAt (i);
                            const float x = s.mapper.timeToX (pt.t), y = s.mapper.freqToY (pt.freq);
                            if (first) { p.startNewSubPath (x, y); first = false; }
                            else p.lineTo (x, y);
                        }
                        g.setColour (ink);
                        g.strokePath (p, juce::PathStrokeType (sel ? 3.0f : 2.0f));
                    }
                    else
                    {
                        const float width = sel ? 3.0f : 2.0f;
                        for (int i = 1; i < count; ++i)
                        {
                            const auto& a = geomAt (i - 1);
                            const auto& b = geomAt (i);
                            const juce::Point<float> start { s.mapper.timeToX (a.t), s.mapper.freqToY (a.freq) };
                            const juce::Point<float> end { s.mapper.timeToX (b.t), s.mapper.freqToY (b.freq) };
                            const auto middle = (start + end) * 0.5f;
                            const auto stroke = [&] (juce::Point<float> from, juce::Point<float> to, float intensity)
                            {
                                const float weight = 0.25f + 0.75f * juce::jlimit (0.0f, 1.0f, intensity);
                                g.setColour (ink.withMultipliedAlpha (weight));
                                g.drawLine ({ from, to }, width * weight);
                            };
                            stroke (start, middle, stepLevel (a.i));
                            stroke (middle, end, stepLevel (b.i));
                        }
                    }

                    // dots (radius reflects the pressure-intensity curve)
                    g.setColour (c.brighter (0.3f));
                    for (int i = 0; i < (int) arc.points.size(); ++i)
                    {
                        const auto& pt = pointAt (i);
                        const juce::Point<float> pos { s.mapper.timeToX (pt.t), s.mapper.freqToY (stepFreq (pt.freq)) };
                        if (s.selectedPoints != nullptr && s.selectedPoints->count ({ arc.id, i }) != 0)
                        {
                            if (r.expanded (5.0f).contains (pos)) pointHighlights.push_back (pos);
                            continue;
                        }
                        const float rr = 2.5f * (0.35f + 0.65f * juce::jlimit (0.0f, 1.0f, stepLevel (pt.i)));
                        g.fillEllipse (pos.x - rr, pos.y - rr, rr * 2.0f, rr * 2.0f);
                    }

                    // tag at end ("live" marks mic-input arcs)
                    if (!arc.points.empty())
                    {
                        const auto& lp = pointAt ((int) arc.points.size() - 1);
                        overlay.push_back({ isLive ? "live e" + juce::String(arc.envelopeId)
                                                   : "v" + juce::String(arc.waveformId) + " e" + juce::String(arc.envelopeId),
                                        upic::type_theme::look().arcTag, c, (int)s.mapper.timeToX (lp.t) - 34,
                                        (int)s.mapper.freqToY (stepFreq (lp.freq)) - 7 });
                    }
                }
            }

            // D3: the Cut tool's preview - the hit arc, the split time or the
            // trim range, and the endpoints of a join drag.
            if (s.cutTool && s.page != nullptr)
            {
                const auto ink = juce::Colour (upic::score_gesture_theme::look().ink);
                if (s.cutArcId >= 0)
                {
                    for (const auto& arc : s.page->arcs)
                    {
                        if (arc.id != s.cutArcId || arc.mode != s.layer) continue;
                        // U9b: the highlight traces the ladder the arc body stroked
                        // above, not the curve as drawn, so it sits on the line the
                        // pointer is holding.
                        const auto painted = paintedArc (s, arc.points);
                        juce::Path p;
                        bool first = true;
                        for (const auto& pt : painted)
                        {
                            const float x = s.mapper.timeToX (pt.t), y = s.mapper.freqToY (pt.freq);
                            if (first) { p.startNewSubPath (x, y); first = false; }
                            else p.lineTo (x, y);
                        }
                        g.setColour (ink.withAlpha (0.85f));
                        g.strokePath (p, juce::PathStrokeType (3.0f));
                        break;
                    }
                }
                if (s.cutDragging && s.cutArcId >= 0)
                {
                    const float x0 = s.mapper.timeToX (s.cutTime0);
                    const float x1 = s.mapper.timeToX (s.cutTime1);
                    const auto range = juce::Rectangle<float> (juce::jmin (x0, x1), r.getY(),
                                                               juce::jmax (1.0f, std::abs (x1 - x0)),
                                                               r.getHeight());
                    g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeFill));
                    g.fillRect (range);
                    g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeBorder));
                    g.drawRect (range, 1.0f);
                }
                else if (s.cutArcId >= 0 && ! s.cutHasJoinFrom)
                {
                    const float x = s.mapper.timeToX (s.cutTime0);
                    g.setColour (ink.withAlpha (0.9f));
                    g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
                }
                if (s.cutHasJoinFrom)
                {
                    g.setColour (ink);
                    g.drawEllipse (juce::Rectangle<float> (s.cutJoinFrom.x - 6.0f, s.cutJoinFrom.y - 6.0f,
                                                           12.0f, 12.0f), 2.0f);
                }
                if (s.cutHasJoinTo)
                {
                    g.setColour (ink);
                    g.drawEllipse (juce::Rectangle<float> (s.cutJoinTo.x - 6.0f, s.cutJoinTo.y - 6.0f,
                                                           12.0f, 12.0f), 2.0f);
                }
            }

            // D4: the mirror axes and the ghost copies of the gesture in
            // progress. The ghosts wear the gesture ink at a lower alpha; the
            // axes wear the marquee border role.
            if (s.symmetryShowTimeAxis)
            {
                g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeBorder)
                                 .withAlpha (0.8f));
                g.drawVerticalLine ((int) s.symmetryTimeAxisX, r.getY(), r.getBottom());
            }
            if (s.symmetryShowPitchAxis)
            {
                g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeBorder)
                                 .withAlpha (0.8f));
                g.drawHorizontalLine ((int) s.symmetryPitchAxisY, r.getX(), r.getRight());
            }
            // U9b: the grain for the gestures in progress. A committed arc steps
            // through grainStaircase; a live gesture is already sampled every few
            // pixels, so stepping each sample's pitch draws the same ladder and
            // the ink under the pen does not change shape when it lands.
            const int penGrain = s.page != nullptr ? s.page->pitchGrain : 0;
            const auto penPoint = [&s, penGrain] (juce::Point<float> q)
            {
                if (penGrain <= 0) return q;
                const double hz = s.mapper.yToFreq (q.y);
                return juce::Point<float> { q.x, s.mapper.freqToY (
                    upic::applyTemperament (hz, penGrain, upic::kDefaultRefFreq)) };
            };

            if (s.symmetryGhostPts != nullptr)
            {
                const auto ghost = juce::Colour (upic::score_gesture_theme::look().ink)
                                       .withAlpha (0.35f);
                for (const auto& poly : *s.symmetryGhostPts)
                {
                    if (poly.size() < 2) continue;
                    juce::Path p;
                    bool first = true;
                    for (const auto& q : poly)
                    {
                        const auto at = penPoint (q);
                        if (first) { p.startNewSubPath (at); first = false; }
                        else p.lineTo (at);
                    }
                    g.setColour (ghost);
                    g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled,
                                                           juce::PathStrokeType::rounded));
                }
            }

            // in-progress stroke
            if (s.strokePts != nullptr && !s.strokePts->empty())
            {
                g.setColour(juce::Colour(upic::score_gesture_theme::look().ink).withAlpha(0.9f));
                juce::Path p; bool f = true;
                for (const auto& q : *s.strokePts) { const auto at = penPoint (q.pos); if (f) { p.startNewSubPath(at); f = false; } else p.lineTo(at); }
                g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::beveled, juce::PathStrokeType::rounded));
            }
            if (s.hasLineAnchor) // rubber band
            {
                g.setColour(juce::Colour(upic::score_gesture_theme::look().ink).withAlpha(0.7f));
                g.drawLine(s.lineAnchor.x, s.lineAnchor.y, s.lastMouse.x, s.lastMouse.y, 1.5f);
            }
            // D1: the polyline in progress - the segments placed so far and the
            // rubber band from the last vertex to the pointer.
            if (s.polylinePts != nullptr && ! s.polylinePts->empty())
            {
                juce::Path p; bool first = true;
                for (const auto& q : *s.polylinePts)
                {
                    const auto at = penPoint (q);
                    if (first) { p.startNewSubPath (at); first = false; }
                    else p.lineTo (at);
                }
                g.setColour (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.9f));
                g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled,
                                                       juce::PathStrokeType::rounded));
                if (s.hasPolylineHover)
                {
                    const auto last = s.polylinePts->back();
                    g.setColour (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.7f));
                    g.drawLine (last.x, last.y, s.polylineHover.x, s.polylineHover.y, 1.5f);
                }
            }
            // D5: the next stamp copy's outline at the pointer. It wears the
            // gesture ink at a lower alpha and never touches the model.
            if (s.stampPreviewPts != nullptr && s.stampPreviewPts->size() >= 2)
            {
                juce::Path p;
                bool first = true;
                for (const auto& q : *s.stampPreviewPts)
                {
                    if (first) { p.startNewSubPath (q); first = false; }
                    else p.lineTo (q);
                }
                g.setColour (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.35f));
                g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled,
                                                       juce::PathStrokeType::rounded));
            }
            if (s.pointIntensityLabel.isNotEmpty())
            {
                const auto pos = s.pointIntensityPosition;
                overlay.push_back ({ s.pointIntensityLabel, upic::type_theme::look().smallBold,
                    juce::Colour (upic::score_gesture_theme::look().marqueeBorder),
                    (int) juce::jlimit (r.getX(), juce::jmax (r.getX(), r.getRight() - 92.0f), pos.x + 10.0f),
                    (int) juce::jlimit (r.getY() + 14.0f, juce::jmax (r.getY() + 14.0f, r.getBottom()), pos.y - 8.0f) });
            }

            // D6: the Measure tool's overlay - the measured line, its two
            // endpoints and the readout label near the pointer. It wears the
            // gesture ink and the marquee border; the model is never touched.
            if (s.measureShown || s.measureDragging)
            {
                const auto ink = juce::Colour (upic::score_gesture_theme::look().ink);
                const auto edge = juce::Colour (upic::score_gesture_theme::look().marqueeBorder);
                g.setColour (ink.withAlpha (0.9f));
                g.drawLine (s.measureA.x, s.measureA.y, s.measureB.x, s.measureB.y, 1.5f);
                g.setColour (edge);
                for (const auto p : { s.measureA, s.measureB })
                    g.drawEllipse (juce::Rectangle<float> (p.x - 4.0f, p.y - 4.0f,
                                                           8.0f, 8.0f), 1.5f);
                if (s.measureShown && s.measureLabel.isNotEmpty())
                {
                    g.setFont (juce::Font (upic::type_theme::options (upic::type_theme::look().smallBold)));
                    const int tw = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), s.measureLabel);
                    const int tx = juce::jlimit ((int) r.getX() + 6,
                                                 juce::jmax ((int) r.getX() + 6, (int) r.getRight() - tw - 6),
                                                 (int) s.measureB.x + 12);
                    const int ty = juce::jlimit ((int) r.getY() + 44,
                                                 juce::jmax ((int) r.getY() + 44, (int) r.getBottom() - 12),
                                                 (int) s.measureB.y - 12);
                    overlay.push_back ({ s.measureLabel, upic::type_theme::look().smallBold,
                                         juce::Colour (upic::score_chrome_theme::look().hint), tx, ty });
                }
            }

            // D7: the geometry snap marker - a small ring and cross at the
            // target, with its kind in the label overlay. It shows only while
            // a drawing gesture or the Measure tool has a target in range.
            if (s.snapMarkerShown)
            {
                const auto marker = juce::Colour (upic::score_guide_theme::look().snapMarker);
                const float mx = s.snapMarkerPos.x;
                const float my = s.snapMarkerPos.y;
                g.setColour (marker);
                g.drawEllipse (juce::Rectangle<float> (mx - 6.0f, my - 6.0f, 12.0f, 12.0f), 1.5f);
                g.drawLine (mx - 9.0f, my, mx + 9.0f, my, 1.0f);
                g.drawLine (mx, my - 9.0f, mx, my + 9.0f, 1.0f);
                if (s.snapMarkerLabel.isNotEmpty())
                    overlay.push_back ({ s.snapMarkerLabel, upic::type_theme::look().scoreLabel, marker,
                                         (int) mx + 8, (int) my - 8 });
            }

            // D2: the shape in progress - the analytic curve, sampled back
            // into the screen's own coordinates.
            if (s.shapePreviewPts != nullptr && s.shapePreviewPts->size() >= 2)
            {
                juce::Path p;
                bool first = true;
                for (const auto& q : *s.shapePreviewPts)
                {
                    if (first) { p.startNewSubPath (q); first = false; }
                    else p.lineTo (q);
                }
                g.setColour (juce::Colour (upic::score_gesture_theme::look().ink).withAlpha (0.7f));
                g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::beveled,
                                                       juce::PathStrokeType::rounded));
            }
            if (s.drawingZone) // zone rubber rectangle
            {
                g.setColour(juce::Colour(upic::score_gesture_theme::look().ink).withAlpha(0.5f));
                g.drawRect(s.zoneRubberRect, 1.0f);
            }

            // marquee selection rectangle (Select tool, drag on empty space)
            if (s.selectingMarquee)
            {
                auto mr = s.marqueeRect;
                g.setColour(juce::Colour(upic::score_gesture_theme::look().marqueeFill));
                g.fillRect(mr);
                g.setColour(juce::Colour(upic::score_gesture_theme::look().marqueeBorder));
                g.drawRect(mr, 1.0f);
            }

            if (s.pitchTrace != nullptr && s.pitchTrace->size() >= 2)
            {
                const juce::Graphics::ScopedSaveState clip (g);
                g.reduceClipRegion (r.getSmallestIntegerContainer());
                juce::Path ghost;
                for (const auto& point : *s.pitchTrace)
                {
                    const auto x = s.mapper.timeToX (point.t);
                    const auto y = s.mapper.freqToY (point.freq);
                    if (&point == &s.pitchTrace->front()) ghost.startNewSubPath (x, y);
                    else ghost.lineTo (x, y);
                }
                constexpr float dashes[] { 5.0f, 3.0f };
                juce::Path dashed;
                juce::PathStrokeType (2.0f).createDashedStroke (dashed, ghost, dashes, 2);
                g.setColour (juce::Colour (upic::score_guide_theme::look().snapMarker).withMultipliedAlpha (0.8f));
                g.fillPath (dashed);
            }

            // W7: the generator sidebar's live preview. Each candidate arc is
            // drawn as a dashed ghost; the model and the undo history stay
            // untouched until the sidebar's Apply commits the generation.
            if (s.generatorPreviewArcs != nullptr && ! s.generatorPreviewArcs->empty())
            {
                const juce::Graphics::ScopedSaveState clip (g);
                g.reduceClipRegion (r.getSmallestIntegerContainer());
                constexpr float dashes[] { 5.0f, 3.0f };
                const auto ghost = juce::Colour (
                    upic::score_guide_theme::look().snapMarker).withMultipliedAlpha (0.9f);
                for (const auto& arc : *s.generatorPreviewArcs)
                {
                    if (arc.points.size() < 2) continue;
                    juce::Path path;
                    bool first = true;
                    for (const auto& point : arc.points)
                    {
                        const auto x = s.mapper.timeToX (point.t);
                        const auto y = s.mapper.freqToY (point.freq);
                        if (first) { path.startNewSubPath (x, y); first = false; }
                        else path.lineTo (x, y);
                    }
                    juce::Path dashed;
                    juce::PathStrokeType (2.0f).createDashedStroke (dashed, path, dashes, 2);
                    g.setColour (ghost);
                    g.fillPath (dashed);
                    g.fillEllipse (s.mapper.timeToX (arc.points.front().t) - 2.5f,
                                   s.mapper.freqToY (arc.points.front().freq) - 2.5f,
                                   5.0f, 5.0f);
                }
            }

            // centre scrub line (drag the top edge to move the playhead). No box
            // or time readout: the transport row already shows the playhead time.
            {
                auto grip = s.scrubGrip;
                g.setColour(juce::Colour(upic::score_chrome_theme::look().scrubGrip));
                g.fillRect(grip.getX(), grip.getY(), grip.getWidth(), 1.0f);
            }

            // final text pass: labels and tags above zones, arcs and the scrub
            // line, each on a dark plate so they stay readable; the playhead
            // still crosses over them
            for (auto& t : overlay)
            {
                g.setFont (juce::Font (upic::type_theme::options (t.type)));
                const int tw = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), t.s);
                const int asc  = (int) std::ceil (t.type.size * 0.80f) + 1;
                const int desc = (int) std::ceil (t.type.size * 0.26f) + 1;
                auto plate = juce::Rectangle<int>(t.x - 3, t.y - asc - 2, tw + 6, asc + desc + 4)
                             .toFloat().getIntersection(r.toFloat());
                g.setColour(juce::Colour(upic::score_chrome_theme::look().labelPlate));
                if (! plate.isEmpty()) g.fillRoundedRectangle(plate, 3.0f);
                g.setColour(t.c);
                g.drawSingleLineText(t.s, t.x, t.y);
            }

            // P3: the Guerrero composition's event layer. Arcs are the
            // projected layer; these are the document's own events, so the
            // notes the event renderer plays are visible on the page.
            if (s.eventMarkers != nullptr)
            {
                for (const auto& m : *s.eventMarkers)
                {
                    const float x0 = s.mapper.timeToX (m.startSec);
                    const float x1 = s.mapper.timeToX (m.endSec);
                    if (x1 < r.getX() || x0 > r.getRight())
                        continue;

                    if (m.rest)
                    {
                        g.setColour (juce::Colour (0xccb08050));
                        g.fillRect (juce::Rectangle<float> (
                            x0, r.getBottom() - 5.0f,
                            juce::jmax (2.0f, x1 - x0), 3.0f));
                        continue;
                    }

                    const float y = s.mapper.freqToY (m.hz);
                    const juce::Rectangle<float> bar (
                        x0, y - 1.5f, juce::jmax (2.5f, x1 - x0), 3.0f);
                    g.setColour (juce::Colour (0xccd0a060));
                    g.fillRect (bar);
                    g.setColour (juce::Colour (0xff2a1e10));
                    g.drawRect (bar, 0.5f);
                }
            }

            // playhead: the top triangle is always the scrub handle; the line is
            // only drawn once there is a position to show.
            if (s.hasPlayhead)
            {
                float x = s.mapper.timeToX (s.playhead);
                if (x >= r.getX() && x <= r.getRight())
                {
                    g.setColour(juce::Colour(upic::score_chrome_theme::look().playhead));
                    if (s.isPlaying || s.scrubbing || s.playhead > 0.0)
                        g.drawVerticalLine((int)x, r.getY(), r.getBottom());
                    juce::Path tri;
                    tri.addTriangle(x - 5, r.getY(), x + 5, r.getY(), x, r.getY() + 8);
                    g.fillPath(tri);
                }
            }

            if (! s.selectionBox.isEmpty() && s.selectionBox.expanded (4.0f).intersects (r))
            {
                const juce::Graphics::ScopedSaveState clip (g);
                g.reduceClipRegion (r.getSmallestIntegerContainer());
                const auto accent = juce::Colour (upic::score_gesture_theme::look().marqueeBorder);
                g.setColour (accent);
                g.drawRect (s.selectionBox, 1.0f);
                for (const auto handle : score_hit_test::selectionHandles)
                {
                    const auto pos = handle.centre (s.selectionBox);
                    g.fillRect (pos.x - 3.0f, pos.y - 3.0f, 6.0f, 6.0f);
                }
            }

            if ((s.shapePoints != nullptr && ! s.shapePoints->empty()) || s.shapeDragAnchor)
            {
                const auto mark = [&] (juce::Point<float> pos)
                {
                    if (r.contains (pos)) g.drawEllipse (pos.x - 3.5f, pos.y - 3.5f, 7.0f, 7.0f, 1.5f);
                };
                g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeBorder));
                if (s.shapePoints != nullptr)
                    for (auto pos : *s.shapePoints) mark (pos);
                if (s.shapeDragAnchor) mark (*s.shapeDragAnchor);
            }

            // Keep selected nodes visible over labels and overlapping arcs.
            if (! pointHighlights.empty())
            {
                g.setColour (juce::Colour (upic::score_gesture_theme::look().marqueeBorder));
                for (const auto& pos : pointHighlights)
                    g.fillEllipse (pos.x - 5.0f, pos.y - 5.0f, 10.0f, 10.0f);
            }

            // border + hint
            g.setColour(juce::Colour(upic::canvas_theme::look().inspector.border));
            g.drawRect(r, upic::canvas_theme::look().borderWidth);
            // WP9: the workspace's mark - this canvas shows the page the
            // transport plays. The canvas paints it, because the workspace
            // only arranges the canvases (it is not above them).
            if (s.workspaceMarked)
            {
                g.setColour(juce::Colour(upic::score_chrome_theme::look().workspaceMark));
                g.drawRect(r, 2);
                if (s.workspaceCaption.isNotEmpty())
                {
                    g.setFont (juce::Font (upic::type_theme::options (upic::type_theme::look().section)));
                    g.drawText(s.workspaceCaption, (int) r.getX() + 6, (int) r.getY() + 2,
                               juce::jmin((int) r.getWidth() - 12, 170), 16,
                               juce::Justification::centredLeft, false);
                }
            }
            juce::String hint = (s.layer == 2)
                ? juce::String("LIVE tab: arcs multiply the mic input pitch (1x = input, 2x = octave up), pitch mode in Audio  |  Del: delete  |  Tool=") + s.toolName
                : (s.layer == 1)
                    ? juce::String("SAMPLE tab: drawn arcs play the slot; Pitch sets how they transpose it  |  Del: delete  |  Tool=") + s.toolName
                    : juce::String("Draw: drag  |  R-click: menu  |  Shift-click: cycle  |  Ctrl+A: all  |  Ctrl+D: dup  |  Del: delete  |  Tool=") + s.toolName;
            if (s.zoneTool) hint = "Zone: drag a magnetic region (inherits sieve + grid + stick)  |  drag inside to move, an edge to resize  |  R-click: sieve / grid / stick  |  Del: remove  |  Tool=Zone";
            if (s.polylineTool) hint = "Polyline: click to add a point  |  double-click or Enter: finish  |  Backspace: remove last point  |  Esc / R-click: cancel  |  Shift: 0/45/90  |  Tool=Polyline";
            if (s.shapeTool) hint = "Shape: " + s.shapeKind
                + "  |  three points or a drag  |  Esc / R-click: cancel  |  Tool=Shape";
            if (s.cutTool) hint = "Cut: click an arc to split  |  drag across an arc to trim or erase  |  drag endpoint to endpoint to join  |  Tool=Cut";
            if (s.stampTool) hint = "Stamp: click to place a copy  |  drag to repeat at the spacing  |  Shift: 0/45/90 lock  |  options: spacing, follow pitch, max copies  |  Tool=Stamp";
            if (! s.selectionBox.isEmpty()) hint = "Select: drag inside to move  |  handles: scale  |  Shift: lock aspect  |  R-click: layout";
            if (s.selectedPoints != nullptr) hint = "Points: click or marquee  |  double-click: add  |  Alt-drag: intensity  |  arrows: nudge  |  Del: delete";
            if (s.measureTool) hint = "Measure: drag between two points  |  Shift: lock horizontal/vertical  |  Esc / R-click: clear  |  Tool=Measure";
            if (s.sieveOn && s.sieveR != nullptr)
            {
                hint += "  |  SIEVE (global) m" + juce::String(s.sieveM) + "{";
                for (size_t i = 0; i < s.sieveR->size(); ++i)
                    hint += (i > 0 ? "," : "") + juce::String((*s.sieveR)[i]);
                hint += "}";
            }
            if (s.timeGrid > 0) hint += "  |  GRID " + juce::String(s.timeGrid, 0) + "/s";
            if (s.stickiness < 0.999) hint += "  |  STICK " + juce::String((int) std::round(s.stickiness * 100)) + "%";
            if (s.recordPressure) hint += "  |  PRESS on";
            if (s.selectedZone >= 0) hint += "  |  ZONE #" + juce::String(s.selectedZone) + " selected (Del removes)";
            // instruction lines: right-aligned to the plot edge, slightly bold
            auto drawHintRight = [&] (const juce::String& str, const upic::TypeStep& step,
                                      juce::Colour col, int y)
            {
                g.setFont (juce::Font (upic::type_theme::options (step)));
                g.setColour(col);
                const int w = juce::GlyphArrangement::getStringWidthInt(g.getCurrentFont(), str);
                g.drawSingleLineText(str, juce::jmax((int)r.getX() + 4, (int)r.getRight() - w - 6), y);
            };
            if (s.showHints)
            {
                drawHintRight(hint, upic::type_theme::look().smallBold, juce::Colour(upic::score_chrome_theme::look().hint), (int)r.getY() + 14);
                drawHintRight("Wheel: pan pitch  |  Alt+wheel: zoom pitch  |  Ctrl+wheel: zoom time  |  Shift+wheel: pan time  |  Arrows: nudge selection  |  drag the centre line: scrub",
                              upic::type_theme::look().scoreLabel, juce::Colour(upic::score_chrome_theme::look().hintSub), (int)r.getY() + 28);
            }
        }
    }
}
