#pragma once

//==============================================================================
// U8: the tableau - the piece seen end to end.
//
// The name is ours, not the machine's. A page was a macroform - a set of arcs -
// and the piece was made by chaining pages: "Only one page can be played at a
// time. The four pages maximum in the window may be chained or not" (Xenakis,
// Formalized Music, Appendix III, p. 332). What continued across a join was the
// composition and never a curve: an arc's duration ran to "the total duration of
// the musical page" (p. 329), arcs were counted per page and inserted into one
// the moment the stroke ended, and each page re-declared its own tempo, ambitus
// and channel envelope, so the join was a hard seam (Robindoré, ZKM p. 403;
// Médigue pp. 129, 137; McCormack pp. 131-132). The word *tableau* is not the
// machine's vocabulary - in the corpus it is an electrical panel and "the table
// below" - and an earlier draft of this header claimed the opposite, that the
// pages were joined into one continuous drawing surface. Nothing says that.
//
// So this header builds what the published score already does - the pages on one
// axis with the joins marked - rather than a recovered machine behaviour. This
// clone grew `Page` as the unit: each page is its own model, its own loop and its
// own render unit, and the workspace (WP9) puts two to four of them side by side,
// each with its own zoom and its own scroll. That is a row of windows. The band
// says how long the piece is and where the player stands in it; it does not
// pretend the seam was smooth.
//
// U8's cheap version is a view, and this header is its arithmetic and nothing
// else. `Tableau` holds the pages' lengths and answers the two questions a
// continuous axis raises: where a moment of the piece falls (which page, and
// how far into it) and where a moment of the piece is on the screen. It owns no
// page, no transport and no clock, and it writes nothing: the piece stays
// page-based and the join stays where the model has it.
//
// The arithmetic is separated from the drawing because of M9 (musical time:
// beats, a ruler). A continuous surface built directly on a seconds-only axis
// would have to be migrated twice; here the axis is decided in one place, and
// `ScoreCoordinateMapper` (Source/ScoreCoordinateMapper.h) keeps its per-page
// mapping untouched - the tableau reads the piece the way the canvas reads a
// page, and neither reaches into the other.
//
// `TableauStrip` is the view: one band, every page of the piece end to end, the
// joins marked, the page the transport plays outlined the way the workspace
// outlines the canvas that shows it, and the playhead placed by the piece
// rather than clipped to the page it started in. Clipping is what the canvas
// does today (`ScoreRenderer.cpp:903`): a playhead outside the page simply
// disappears. A band on a tableau cannot afford that, because the whole point
// of the tableau is that the next page is in sight.
//
// The strip is deliberately read-only. It takes the mouse away from nothing
// (like the workspace, it intercepts no clicks), so no gesture here can edit a
// page: what it adds is a place to see the piece, not a second way to change
// it. It does speak - the piece's length and playing page as a sentence, and the
// page it crosses into as an announcement - for U11's workshops that ran without
// sight of the screen, because those are the facts here the canvas cannot say.
//==============================================================================

#include "ExactValue.h"
#include <JuceHeader.h>

#include <algorithm>
#include <functional>
#include <vector>

#include "CanvasTheme.h"
#include "ScoreChromeTheme.h"
#include "ScoreGridTheme.h"

namespace upic::tableau
{
    /** Where a moment of the piece falls. */
    struct Placement
    {
        int page = -1;            // the page it lands in (-1 when there is none)
        double localSec = 0.0;    // how far into that page
        bool inside = false;      // the moment is within the piece at all
    };

    /** The piece's continuous time surface, as far as a view needs it.
        A value: the pages' lengths in, the answers out, and nothing owned. */
    class Tableau
    {
    public:
        Tableau() = default;

        /** The pages, in order, as seconds. A negative length is taken as no
            length: a page that has not been timed yet is empty, not a way to
            make the surface run backwards. */
        void setDurations (const std::vector<double>& seconds)
        {
            lengths.clear();
            starts.clear();
            starts.push_back (0.0);
            for (const auto d : seconds)
            {
                const double len = (d > 0.0) ? d : 0.0;
                lengths.push_back (len);
                starts.push_back (starts.back() + len);
            }
        }

        int pageCount() const { return (int) lengths.size(); }

        double pageDurationSec (int i) const { return valueAt (lengths, i, 0.0); }

        /** Where a page begins on the piece's own axis. */
        double pageStartSec (int i) const { return valueAt (starts, clamp (i, 0, (int) starts.size() - 1), 0.0); }

        double pageEndSec (int i) const { return pageStartSec (i) + pageDurationSec (i); }

        /** The whole piece, which is the one number this clone never had: no
            page asks it and no view drew it. */
        double durationSec() const { return starts.empty() ? 0.0 : starts.back(); }

        // -- the piece's time -> a page --------------------------------------
        /** A page owns the time from its own join up to the next one, so the
            join belongs to the page it opens rather than the page it closes,
            and the last page holds the piece's end as well as its start. */
        Placement placementOf (double t) const
        {
            Placement p;
            if (lengths.empty()) return p;
            const double total = durationSec();
            p.inside = (t >= 0.0 && t <= total);
            const double at = juce::jlimit (0.0, total, t);
            int i = (int) (std::upper_bound (starts.begin(), starts.end(), at) - starts.begin()) - 1;
            i = clamp (i, 0, (int) lengths.size() - 1);
            p.page = i;
            p.localSec = at - starts[(size_t) i];
            return p;
        }

        /** The way back: a page and a time inside it, as the piece's time. */
        double pieceTime (int page, double localSec) const
        {
            if (lengths.empty()) return 0.0;
            return juce::jlimit (0.0, durationSec(), pageStartSec (page) + localSec);
        }

        /** Every page a span of the piece runs over, in order. A span of *listening*
            straddles joins; no arc does, because the machine bound an arc to its page
            (Xenakis p. 329) - so this counts the pages a moment covers while an arc's
            time stays page-local (`Arc::ArcPoint::t`, read as a span by
            `Arc::startTime` / `endTime` in Arc.h and normalised against
            `page.durationSec` in the engine). That is the faithful shape, not a gap. */
        std::vector<int> pagesBetween (double t0, double t1) const
        {
            std::vector<int> out;
            if (lengths.empty()) return out;
            const double total = durationSec();
            const double a = juce::jlimit (0.0, total, juce::jmin (t0, t1));
            const double b = juce::jlimit (0.0, total, juce::jmax (t0, t1));
            for (int i = placementOf (a).page; i <= placementOf (b).page; ++i)
                out.push_back (i);
            return out;
        }

        // -- the piece's time -> pixels --------------------------------------
        // The same shape as the canvas mapper: a position outside the plot is
        // allowed on the way out and clamped on the way in, so a playhead can
        // be painted at the very edge without the read-out inventing time.
        float timeToX (double t, float originX, float widthPx,
                       double zoom = 1.0, double scrollSec = 0.0) const
        {
            const double f = (t - scrollSec) * zoom / juce::jmax (0.001, durationSec());
            return originX + (float) f * widthPx;
        }

        double xToTime (float x, float originX, float widthPx,
                        double zoom = 1.0, double scrollSec = 0.0) const
        {
            const double f = juce::jlimit (0.0, 1.0,
                                           (double) (x - originX) / (double) juce::jmax (1.0f, widthPx));
            return f * durationSec() / juce::jmax (0.0001, zoom) + scrollSec;
        }

        /** The joins a surface has to mark: every page boundary that is neither
            the piece's beginning nor its end, with a page that has no length
            collapsing into the join before it rather than drawing two ticks in
            one place. */
        std::vector<double> joinTimes() const
        {
            std::vector<double> out;
            for (int i = 1; i < pageCount(); ++i)
            {
                const double t = starts[(size_t) i];
                if (out.empty() || ! upic::exactlyEqual (out.back(), t)) out.push_back (t);
            }
            return out;
        }

    private:
        static int clamp (int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

        static double valueAt (const std::vector<double>& v, int i, double fallback)
        {
            return (i >= 0 && i < (int) v.size()) ? v[(size_t) i] : fallback;
        }

        std::vector<double> lengths;
        std::vector<double> starts;   // one more than the pages: the piece's end too
    };

    /** U11: the band as a reader hears it.
        The strip's whole claim is that the piece has a length and that one of its
        pages is playing, so that is the sentence. The moment is deliberately not
        in it: the transport moves twenty times a second and already says where it
        is, while nothing else in the app says how long the piece is. A reader who
        asks the band gets the one fact the canvas cannot give.
        (The headless self-test cannot ask for the handler -
        `Component::getAccessibilityHandler()` answers nullptr without a window
        handle - so it tests this builder, as the canvas tests its sentence
        builder for the same reason: ScoreEditor.cpp:937.) */
    inline juce::String pieceReading (const Tableau& tb, int playing)
    {
        const int n = tb.pageCount();
        if (n <= 0 || tb.durationSec() <= 0.0)
            return "The piece: no pages timed.";

        auto out = "The piece: " + juce::String (n) + (n == 1 ? " page, " : " pages, ")
                 + juce::String (tb.durationSec(), 1) + " seconds in all";
        if (playing >= 0 && playing < n)
            out += "; page " + juce::String (playing + 1) + " playing, "
                 + juce::String (tb.pageDurationSec (playing), 1)
                 + " seconds from " + juce::String (tb.pageStartSec (playing), 1);
        return out + ".";
    }

    /** U8's voice on the move: what the band says once, at the moment the playing page changes.
        One page, named by its place in the piece and its own two numbers - empty when there is
        nothing to say, which is the same test the piece's sentence makes. Whether it may be said at
        all belongs to the owner and is answered by a switch, `TableauStrip::setAnnouncementsEnabled`;
        whether one sentence per join is too much is a question for a hand on the keys with Narrator
        on, and no check can settle it. */
    inline juce::String pageAnnouncement (const Tableau& tb, int playing)
    {
        const int n = tb.pageCount();
        if (n <= 0 || tb.durationSec() <= 0.0 || playing < 0 || playing >= n)
            return {};
        return "Page " + juce::String (playing + 1) + " of " + juce::String (n) + ", "
             + juce::String (tb.pageDurationSec (playing), 1) + " seconds, from "
             + juce::String (tb.pageStartSec (playing), 1) + ".";
    }
}

//==============================================================================
// The strip: the piece's whole length in one band, read only.
//
// Fit to the width, always: the strip is the place that says how long the piece
// is and where you are in it, so it never scrolls and never zooms. The kernel
// takes both, because the surface is the same arithmetic either way.
//
// The timer is the transport's, not a second clock: the strip asks the app's own
// read-out whenever it paints, so it can only be as late as the repaint, never
// as late as a clock of its own. (This JUCE's Component is not a Timer; the
// canvas derives from both for the same reason - ScoreEditor.h:96.)
class TableauStrip : public juce::Component, public juce::Timer
{
public:
    static constexpr int kIdealHeight = 34;

    TableauStrip()
    {
        setInterceptsMouseClicks (false, false);   // the strip is not a way in
        setTitle (reading());                      // say something before anything is timed
    }

    void setDurations (const std::vector<double>& seconds)
    {
        model.setDurations (seconds);
        updateReading();
        repaint();
    }

    /** The page the transport plays - the band the workspace would mark. */
    void setPlayingPage (int page)
    {
        if (playingPage == page) return;
        playingPage = page;
        updateReading();
        announce();
        repaint();
    }

    int getPlayingPage() const { return playingPage; }

    /** What the band knows, in words: the piece's length and the page playing.
        The strip's title is kept to this string, and so is its handler, so a
        reader hears the same sentence whichever way it arrives. */
    juce::String reading() const { return upic::tableau::pieceReading (model, playingPage); }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    /** What the strip would say about the page it just crossed into - empty when the piece has
        nothing timed or no page is playing, which is the same test its sentence makes. */
    juce::String announcement() const { return upic::tableau::pageAnnouncement (model, playingPage); }

    /** The last sentence the strip chose, whether or not a window let it be said. */
    juce::String lastAnnouncement() const { return announced; }

    /** How many joins the strip put a sentence to, and how many reached the screen reader. Both are
        here for the checks: the count of decisions is the only headless witness that a join was said
        once and not twenty times a second, and the count of voices is the witness that a strip with no
        window stays silent whatever this machine's screen-reader flag says. */
    int getAnnouncements() const { return spoken; }
    int getVoiced() const { return voiced; }

    /** Whether the strip may put its crossing into the API's mouth. Off is the owner's word that the
        band may be read but not spoken: the words, the title and the count of joins stay exactly as
        they were, so a muted band still knows which page of the piece is playing and says so in its
        title - only the call to the screen reader is withheld. This is not the decline. Declining the
        band is about the canvas's room and leaves the voice alone; this is about the voice and leaves
        the room alone. The two switches are independent, and a reader who wants neither has both. */
    void setAnnouncementsEnabled (bool on) { speaks = on; }
    bool getAnnouncementsEnabled() const { return speaks; }

    /** How many joins the mute held back. Here because the headless suite has no window, so `voiced`
        reads zero with the switch either way, and the only witness that a quiet band is quiet by order
        rather than by accident is the count of what it refused. */
    int getMuted() const { return muted; }

    /** The transport's own read-out, in the playing page's seconds. The strip
        asks for it while it paints, so it holds no second clock and cannot
        drift from the one that makes the sound. */
    void setLocalTimeSource (std::function<double()> source)
    {
        localTime = std::move (source);
    }

    double durationSec() const { return model.durationSec(); }
    int pageCount() const { return model.pageCount(); }

    /** The playhead, on the piece's axis rather than the page's. */
    double piecePositionSec() const
    {
        const double local = (localTime != nullptr) ? localTime() : 0.0;
        return model.pageStartSec (playingPage) + local;
    }

    /** A moment of the piece, as a pixel of this strip. */
    float atTime (double t) const
    {
        const auto r = plotRect();
        return model.timeToX (t, r.getX(), r.getWidth());
    }

    /** The playhead's pixel, and the joins' pixels, for the checks and for
        nothing else: the geometry is the strip's own, not the canvas's. */
    float playheadX() const { return atTime (piecePositionSec()); }

    std::vector<float> joinXs() const
    {
        std::vector<float> out;
        for (const auto t : model.joinTimes()) out.push_back (atTime (t));
        return out;
    }

    // The band asks for repaints only while it has room to show anything. The
    // workspace collapses to an empty rect when it is closed or a panel is
    // focused, and a timer that wakes the message thread twenty times a second
    // to paint nothing is not a view, it is a load.
    void visibilityChanged() override { updateTimer(); }

    void timerCallback() override { repaint(); }

    void resized() override
    {
        updateTimer();
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        g.setColour (juce::Colour (upic::canvas_theme::look().inspector.fill));
        g.fillRect (bounds);

        const int n = model.pageCount();
        const auto r = plotRect();
        if (n <= 0 || model.durationSec() <= 0.0 || r.getWidth() <= 0.0f)
        {
            g.setColour (juce::Colour (upic::canvas_theme::look().inspector.border));
            g.drawRect (bounds, upic::canvas_theme::look().borderWidth);
            return;   // a piece with nothing timed has no axis to draw
        }

        // The bands: pages alternate in the grid's own colour, so a join is
        // legible before anything is drawn on it. An empty page has no room,
        // which is the truth about it.
        const juce::Colour grid = juce::Colour (upic::score_grid_theme::look().grid);
        for (int i = 0; i < n; ++i)
        {
            if ((i & 1) != 0) continue;
            const float x0 = atTime (model.pageStartSec (i));
            const float x1 = atTime (model.pageEndSec (i));
            if (x1 <= x0) continue;
            g.setColour (grid.withMultipliedAlpha (0.30f));
            g.fillRect (x0, r.getY(), x1 - x0, r.getHeight());
        }

        // The joins.
        g.setColour (juce::Colour (upic::score_grid_theme::look().strongLine));
        for (const auto t : model.joinTimes())
            g.drawVerticalLine ((int) atTime (t), r.getY(), r.getBottom());

        // Which page is which, so a band on the strip is findable on the canvas.
        // Centred on the band, not at its left edge: a digit at the join reads as
        // the join's, and the playhead is drawn after this, so where they meet the
        // moment wins.
        const juce::Font number (juce::FontOptions (10.0f));
        g.setFont (number);
        g.setColour (juce::Colour (upic::score_grid_theme::look().label));
        for (int i = 0; i < n; ++i)
        {
            const float x0 = atTime (model.pageStartSec (i));
            const float x1 = atTime (model.pageEndSec (i));
            if (x1 - x0 < 18.0f) continue;   // no room for a digit is no label
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (x0 + 3.0f, r.getY(),
                                                                     x1 - x0 - 6.0f, r.getHeight()),
                        juce::Justification (juce::Justification::centred));
        }

        // The page the transport plays, marked the way the workspace marks its
        // canvas - the same role, drawn where the piece is rather than where a
        // window is.
        if (playingPage >= 0 && playingPage < n)
        {
            const float x0 = atTime (model.pageStartSec (playingPage));
            const float x1 = atTime (model.pageEndSec (playingPage));
            g.setColour (juce::Colour (upic::score_chrome_theme::look().workspaceMark));
            g.drawRect (juce::Rectangle<float> (x0, r.getY(),
                                                juce::jmax (1.0f, x1 - x0), r.getHeight()), 2.0f);
        }

        // The playhead, placed by the piece. This is the line the canvas cannot
        // draw: it stands wherever the moment falls, including in the next
        // page's band.
        const float x = atTime (piecePositionSec());
        if (x >= r.getX() && x <= r.getRight())
        {
            g.setColour (juce::Colour (upic::score_chrome_theme::look().playhead));
            g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        }

        g.setColour (juce::Colour (upic::canvas_theme::look().inspector.border));
        g.drawRect (bounds, upic::canvas_theme::look().borderWidth);
    }

    /** The plot inside the frame, so a check places a pixel the way the strip
        does instead of hard-coding its inset. */
    juce::Rectangle<float> plotRect() const
    {
        return getLocalBounds().toFloat().reduced (3.0f, 3.0f);
    }

private:
    void updateReading() { setTitle (reading()); }

    // Only ever called from the branch that changed the page, so a transport tick repeats nothing.
    // The priority is the canvas's: a join is news, but not more urgent than where a note landed.
    // Not gated on the band being shown - a reader who declined it to get the canvas back loses
    // nothing by still hearing which page of the piece is playing.
    //
    // It is gated on having a window, which is the condition JUCE itself uses before it will hand
    // out an accessibility handler (juce_Component.cpp:3325). The reason is not tidiness: whether
    // `postAnnouncement` returns at once is a machine setting (`SPI_GETSCREENREADER`), not an intent,
    // and a headless suite that spoke would be heard by the room. `spoken` counts the joins the strip
    // put a sentence to; `voiced` counts what reached the API, which is what a window buys. The owner's
    // word comes first and cheapest: a muted strip never reaches the window question, and `muted` is the
    // count that shows the silence was ordered.
    void announce()
    {
        const auto words = announcement();
        if (words.isEmpty()) return;   // untimed piece, or no page playing: there is no join to name
        announced = words;
        ++spoken;
        if (! speaks) { ++muted; return; }
        if (getWindowHandle() == nullptr) return;
        ++voiced;
        juce::AccessibilityHandler::postAnnouncement (
            words, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }

    void updateTimer()
    {
        if (isVisible() && getWidth() > 0 && getHeight() > 0) startTimerHz (20);
        else stopTimer();
    }

    upic::tableau::Tableau model;
    std::function<double()> localTime;
    int playingPage = -1;
    juce::String announced;
    int spoken = 0;
    int voiced = 0;
    int muted = 0;
    bool speaks = true;     // the band is heard until its owner says otherwise, and says so in the session

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TableauStrip)
};

//==============================================================================
namespace upic::tableau
{
// U11, at the strip: the canvas handler puts its live sentence in the
// description and keeps a short name as the title (ScoreEditor.cpp:941). Here
// the live sentence is the name, because it *is* the band's one fact - and a
// plain component with no handler is read as its title alone, which is why
// TableauStrip keeps its title current through its setters rather than leaving
// the handler to be the only place the sentence exists.
struct StripHandler : juce::AccessibilityHandler
{
    explicit StripHandler (TableauStrip& s)
        : juce::AccessibilityHandler (s, juce::AccessibilityRole::image), strip (s) {}

    juce::String getTitle() const override { return strip.reading(); }

    juce::String getDescription() const override
    {
        return "Every page of the piece in one band, the joins marked, the "
               "playing page outlined, and the moment placed by the piece.";
    }

    juce::String getHelp() const override
    {
        return "Read only - the band changes nothing. A page is drawn on the "
               "canvas, not here.";
    }

    TableauStrip& strip;
};
}

inline std::unique_ptr<juce::AccessibilityHandler> TableauStrip::createAccessibilityHandler()
{
    return std::make_unique<upic::tableau::StripHandler> (*this);
}
