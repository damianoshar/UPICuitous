#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include "ArcListTheme.h"   // R5.25: the arc list's palette, at an edge of its own
#include "Page.h"           // U12: the page listing reads the arcs themselves
#include "TypeTheme.h"      // R5.26: the app's typography, at an edge of its own
#include "UpicTheme.h"      // the window's background
#include "UiMetrics.h"
#include "UpicButtonIcons.h"  // P10: the named surface roles

//==============================================================================
// The arc list: the score's inventory, on the right of the display.
//
// The canvas shows the arcs as shapes; this shows what they ARE - one row
// per arc with its page, its pitch range and its time span - grouped by
// material (osc / sample / live). The sample and the live rows carry the
// per-arc controls: a Rev box (the material backwards) and a mode dropdown
// (the pitch-shift algorithm).
//
// It is a view: the panel's visibility is session state, and the rows are
// rebuilt from the model whenever it changes.
//
// The rows are drawn by hand (not a ListBox): each row carries its own
// controls, and a variable number of child components would be awkward.
class ArcListPanel : public juce::Component
{
public:
    // One row: a group header, or an arc.
    struct Row
    {
        enum Kind { group, arc };
        Kind kind = group;
        juce::String title;      // the group name, or the arc's id
        // v1.33: the columns, each in its own field, so the header can
        // line up with them and so the space can be shown.
        juce::String hz;         // the pitch range, in Hz
        juce::String time;       // the time span, in seconds
        juce::String pageText;   // "p1"
        juce::String spaceText;  // "S2" - the frequency space the arc is in
        juce::String channelText;
        int arcId = -1;
        int page = -1;
        int mode = -1;           // the arc's pitch mode (-1 = inherit)
        bool reversed = false;
        bool showReverse = false;  // the row has a Rev box
        bool showMode = false;     // the row has a mode dropdown
        bool live = false;         // a live arc (the live mode names)
        juce::Colour colour { 0xffc9c9d4 };
    };

    ArcListPanel()
    {
        // P10: this panel is a table (its column header and rows).
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::table);
    }

    void setRows (std::vector<Row> newRows)
    {
        rows = std::move (newRows);
        // keep the selection for rows that still exist (a rebuild must not
        // collapse a multi-selection); arc ids repeat across pages, so the
        // page has to match too
        std::vector<int> keep;
        for (int id : selectedArcs)
            for (const auto& r : rows)
                if (r.kind == Row::arc && r.page == selectionPage && r.arcId == id)
                { keep.push_back (id); break; }
        selectedArcs = std::move (keep);
        selectedArc = selectedArcs.empty() ? -1 : selectedArcs.front();
        clampScroll();
        repaint();
    }

    void setSelectedArcs (int page, const std::vector<int>& ids)
    {
        if (selectionPage == page && selectedArcs == ids) return;
        selectionPage = page;
        selectedArcs = ids;
        selectedArc = ids.empty() ? -1 : ids.front();
        repaint();
    }

    void setSelectedArc (int page, int arcId)
    {
        setSelectedArcs (page, arcId >= 0 ? std::vector<int> { arcId } : std::vector<int> {});
    }

    const std::vector<int>& getSelectedArcs() const { return selectedArcs; }
    bool isArcSelected (int page, int arcId) const
    {
        return page == selectionPage
               && std::find (selectedArcs.begin(), selectedArcs.end(), arcId)
                      != selectedArcs.end();
    }
    const std::vector<Row>& getRows() const { return rows; }

    // Scrolling: the panel scrolls its rows below the fixed column header.
    void scrollBy (int delta)
    {
        if (delta == 0) return;
        scrollOffset += delta;
        clampScroll();
        repaint();
    }
    int scrollPosition() const noexcept { return scrollOffset; }
    int scrollRange() const noexcept { return maxScroll(); }

    //--- the callbacks ---------------------------------------------------
    // additive = Ctrl/Cmd/Shift-click: toggle this arc in the selection
    std::function<void (int arcId, int page, bool additive)> onArcClicked;
    std::function<void (int page, int arcId, bool reversed)> onReverseToggled;
    std::function<void (int page, int arcId, int mode)> onModeChosen;
    std::function<void (int page)> onPageClicked;

    //--- painting --------------------------------------------------------
    void paint (juce::Graphics& g) override
    {
        g.fillAll (upic::uiBackground());
        g.setColour (juce::Colour (upic::arc_list_theme::look().frame));
        g.drawRect (getLocalBounds(), 1);

        const float s = uiScale();
        const int rowH = (int) std::lround (20.0f * s);
        const int headH = (int) std::lround (22.0f * s);
        const int pad   = (int) std::lround (6.0f * s);

        const auto& type = upic::type_theme::look();
        juce::Font body  = upic::type_theme::font (type.body);
        juce::Font bold  = upic::type_theme::font (type.section);
        juce::Font small = upic::type_theme::font (type.small);
        juce::Font tiny  = upic::type_theme::font (type.columnHeader);

        // v1.33: the column header. The columns are: the arc's id, its
        // pitch range in Hz, its time span in seconds, the page it is on
        // the frequency space and the arc's mixer channel assignment.
        const auto cols = columns();
        const int headerH = (int) std::lround (14.0f * s);
        const int listTop = pad + headerH;

        g.setFont (tiny);
        g.setColour (juce::Colour (upic::arc_list_theme::look().header));
        {
            int cx = pad;
            const char* titles[] = { "id", "ch", "Hz", "time s", "page", "space" };
            const int widths[] = { cols.id, cols.channel, cols.hz, cols.time, cols.page, cols.space };
            for (int i = 0; i < 6; ++i)
            {
                g.drawText (titles[i], cx, pad - (int) std::lround (2.0f * s),
                            widths[i] - 2, headerH, juce::Justification::centredLeft);
                cx += widths[i];
            }
        }

        // The rows scroll below the fixed column header.
        {
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (0, listTop, getWidth(),
                                juce::jmax (0, getHeight() - listTop));
            int y = listTop - scrollOffset;
            for (const auto& r : rows)
            {
            if (r.kind == Row::group)
            {
                g.setFont (bold);
                g.setColour (r.colour.withAlpha (0.9f));
                g.drawText (r.title, pad, y, getWidth() - 2 * pad, headH, juce::Justification::centredLeft);
                y += headH;
                continue;
            }

            const bool selected = isSelected (r);
            if (selected)
            {
                g.setColour (juce::Colour (upic::arc_list_theme::look().selectedRow));
                g.fillRoundedRectangle (juce::Rectangle<float> ((float) (pad - 2), (float) y,
                                                               (float) (viewWidth() - 2 * pad + 4), (float) rowH), 3.0f);
            }

            g.setColour (r.colour);
            g.fillRect (juce::jmax (0, pad - 5), y + 3, 3, rowH - 6);
            g.setFont (body);
            g.setColour (selected ? juce::Colour (upic::arc_list_theme::look().rowTitleSelected)
                                  : juce::Colour (upic::arc_list_theme::look().rowTitle));
            g.drawText (r.title, pad, y, cols.id - 2, rowH, juce::Justification::centredLeft);

            // v1.33: the columns, lined up with the header
            g.setFont (small);
            g.setColour (selected ? juce::Colour (upic::arc_list_theme::look().rowColumnSelected)
                                  : juce::Colour (upic::arc_list_theme::look().rowColumn));
            {
                int cx = pad + cols.id;
                const juce::String texts[] = { r.channelText, r.hz, r.time, r.pageText, r.spaceText };
                const int widths[] = { cols.channel, cols.hz, cols.time, cols.page, cols.space };
                for (int i = 0; i < 5; ++i)
                {
                    g.drawFittedText (texts[i], cx, y, widths[i] - 2, rowH,
                                      juce::Justification::centredLeft, 1);
                    cx += widths[i];
                }
            }

            // the per-arc controls (right aligned)
            int x = viewWidth() - pad;
            if (r.showMode)
            {
                const int w = (int) std::lround (96.0f * s);
                x -= w;
                modeBox (g, r, juce::Rectangle<int> (x, y + 2, w, rowH - 4), body);
                x -= (int) std::lround (6.0f * s);
            }
            if (r.showReverse)
            {
                const int w = (int) std::lround (18.0f * s);
                x -= w;
                revBox (g, r, juce::Rectangle<int> (x, y + 3, w, rowH - 6));
                x -= (int) std::lround (6.0f * s);
            }

            y += rowH;
            }
        }
        drawScrollBar (g);
    }

    //--- mouse -----------------------------------------------------------
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails& wheel) override
    {
        if (maxScroll() <= 0) return;
        const auto m = metrics();
        scrollOffset -= (int) std::lround ((double) (wheel.deltaY + wheel.deltaX)
                                           * (double) m.rowH * 3.0);
        clampScroll();
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (maxScroll() <= 0) return;
        if (! draggingScroll)
        {
            // Touch/background drag: start scrolling once the press moves.
            if (! pressedInList) return;
            const float dy = e.position.y - scrollDragStartY;
            const float dx = e.position.x - scrollDragStartX;
            if (std::abs (dy) < 4.0f || std::abs (dy) < std::abs (dx)) return;
            draggingScroll = true;
            dragContent = true;
        }
        const float dy = e.position.y - scrollDragStartY;
        if (dragContent)
        {
            scrollOffset = scrollDragStartOffset - (int) std::lround ((double) dy);
        }
        else
        {
            const auto track = scrollTrack();
            const auto thumb = scrollThumb();
            const auto travel = juce::jmax (1.0f, track.getHeight() - thumb.getHeight());
            scrollOffset = scrollDragStartOffset
                           + (int) std::lround ((double) dy * (double) maxScroll() / (double) travel);
        }
        clampScroll();
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        draggingScroll = false;
        dragContent = false;
        pressedInList = false;
    }

    void resized() override { clampScroll(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto m = metrics();
        const auto pos = e.position;

        // Scrollbar first: track / thumb drag. The thumb is usable on touch.
        if (maxScroll() > 0 && scrollTrack().expanded (3.0f).contains (pos))
        {
            if (! scrollThumb().expanded (3.0f).contains (pos))
            {
                const auto track = scrollTrack();
                const auto thumb = scrollThumb();
                const float rel = juce::jlimit (0.0f, 1.0f,
                    (pos.y - track.getY() - thumb.getHeight() * 0.5f)
                    / juce::jmax (1.0f, track.getHeight() - thumb.getHeight()));
                scrollOffset = (int) std::lround ((double) rel * (double) maxScroll());
                clampScroll();
                repaint();
            }
            draggingScroll = true;
            dragContent = false;
            scrollDragStartY = pos.y;
            scrollDragStartX = pos.x;
            scrollDragStartOffset = scrollOffset;
            return;
        }

        if (e.position.y < (float) m.listTop) return;
        pressedInList = true;
        dragContent = false;
        scrollDragStartY = pos.y;
        scrollDragStartX = pos.x;
        scrollDragStartOffset = scrollOffset;
        const float localY = e.position.y + (float) scrollOffset;

        int y = m.listTop;
        for (const auto& r : rows)
        {
            if (r.kind == Row::group) { y += m.headH; continue; }

            if ((float) y <= localY && localY < (float) (y + m.rowH))
            {
                // the controls first (they are on the right)
                int x = viewWidth() - m.pad;
                if (r.showMode)
                {
                    const int w = (int) std::lround (96.0f * m.s);
                    x -= w;
                    if (e.position.x >= (float) x) { chooseMode (r); return; }
                    x -= (int) std::lround (6.0f * m.s);
                }
                if (r.showReverse)
                {
                    const int w = (int) std::lround (18.0f * m.s);
                    x -= w;
                    if (e.position.x >= (float) x)
                    {
                        if (onReverseToggled) onReverseToggled (r.page, r.arcId, ! r.reversed);
                        return;
                    }
                }
                // otherwise: select the arc (Ctrl/Cmd/Shift = add to selection)
                if (onArcClicked)
                    onArcClicked (r.arcId, r.page,
                                  e.mods.isCommandDown() || e.mods.isShiftDown()
                                      || e.mods.isCtrlDown());
                return;
            }
            y += m.rowH;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // a double click on the page chip jumps to that page
        const auto m = metrics();
        if (e.position.y < (float) m.listTop) return;
        const float localY = e.position.y + (float) scrollOffset;
        int y = m.listTop;
        for (const auto& r : rows)
        {
            if (r.kind == Row::group) { y += m.headH; continue; }
            if ((float) y <= localY && localY < (float) (y + m.rowH))
            {
                if (onPageClicked) onPageClicked (r.page);
                return;
            }
            y += m.rowH;
        }
    }

    //--- helpers ---------------------------------------------------------
    static juce::String modeName (int mode, bool live)
    {
        if (mode < 0) return "Follow tab";
        if (live)
            return mode == 0 ? "Granular" : mode == 1 ? "Tape" : "Vocoder";
        return mode == 0 ? "Varispeed" : mode == 1 ? "Granular" : "Vocoder";
    }

private:
    std::vector<Row> rows;
    std::vector<int> selectedArcs;
    int selectionPage = -1;
    int selectedArc = -1;

    int scrollOffset = 0;
    bool draggingScroll = false;
    bool dragContent = false;
    bool pressedInList = false;
    float scrollDragStartY = 0.0f;
    float scrollDragStartX = 0.0f;
    int scrollDragStartOffset = 0;

    struct Metrics { float s; int pad, headH, rowH, headerH, listTop; };
    Metrics metrics() const
    {
        const float s = uiScale();
        const int pad = (int) std::lround (6.0f * s);
        const int headerH = (int) std::lround (14.0f * s);
        return { s, pad, (int) std::lround (22.0f * s),
                 (int) std::lround (20.0f * s), headerH, pad + headerH };
    }

    int scrollBarWidth() const
    {
        return juce::jmax (8, (int) std::lround (10.0f * uiScale()));
    }

    int contentHeight() const
    {
        const auto m = metrics();
        int h = m.listTop;
        for (const auto& r : rows)
            h += (r.kind == Row::group ? m.headH : m.rowH);
        return h + m.pad;
    }

    int maxScroll() const
    {
        return juce::jmax (0, contentHeight() - getHeight());
    }

    void clampScroll()
    {
        scrollOffset = juce::jlimit (0, maxScroll(), scrollOffset);
    }

    int viewWidth() const
    {
        return juce::jmax (0, getWidth() - (maxScroll() > 0 ? scrollBarWidth() : 0));
    }

    juce::Rectangle<float> scrollTrack() const
    {
        const auto m = metrics();
        const float w = (float) scrollBarWidth();
        return { (float) (getWidth() - (int) std::lround (w)), (float) m.listTop,
                 w, (float) juce::jmax (0, getHeight() - m.listTop - m.pad) };
    }

    juce::Rectangle<float> scrollThumb() const
    {
        const auto track = scrollTrack();
        const int maxS = maxScroll();
        if (maxS <= 0 || track.getHeight() <= 0.0f) return {};
        const float h = juce::jmax ((float) std::lround (24.0f * uiScale()),
                                    track.getHeight() * (float) getHeight()
                                        / (float) juce::jmax (1, contentHeight()));
        const float hh = juce::jmin (track.getHeight(), h);
        const float travel = juce::jmax (1.0f, track.getHeight() - hh);
        const float t = (float) scrollOffset / (float) maxS;
        return { track.getX(), track.getY() + travel * juce::jlimit (0.0f, 1.0f, t),
                 track.getWidth(), hh };
    }

    void drawScrollBar (juce::Graphics& g) const
    {
        if (maxScroll() <= 0) return;
        const auto& look = upic::arc_list_theme::look();
        g.setColour (juce::Colour (look.frame).withAlpha (0.5f));
        g.fillRoundedRectangle (scrollTrack(), 3.0f);
        g.setColour (juce::Colour (look.header).withAlpha (0.85f));
        g.fillRoundedRectangle (scrollThumb(), 3.0f);
    }

    bool isSelected (const Row& r) const
    {
        return r.page == selectionPage
               && std::find (selectedArcs.begin(), selectedArcs.end(), r.arcId)
                      != selectedArcs.end();
    }

    float uiScale() const
    {
        const auto r = getLocalBounds();
        // v1.33: the floor is 0.8 - the list lives beside the canvas, which is
        // short in landscape, and a smaller scale clipped the column text
        return juce::jlimit (0.8f, 2.0f, (float) r.getHeight() / 620.0f);
    }

    int controlWidth (float s) const
    {
        int w = 0;
        for (const auto& r : rows)
        {
            int rw = 0;
            if (r.showMode)  rw += (int) std::lround (96.0f * s) + (int) std::lround (6.0f * s);
            if (r.showReverse) rw += (int) std::lround (18.0f * s) + (int) std::lround (6.0f * s);
            w = juce::jmax (w, rw);
        }
        return w;
    }

    // v1.33: the shared column layout - the header and the rows must agree.
    // The widths are in design units (fonts are not scaled either); the Hz
    // column takes whatever the fixed columns and the per-arc controls
    // leave, so the table still fits when the list is narrow.
    struct Columns { int id, channel, hz, time, page, space; };
    Columns columns() const
    {
        const float s = uiScale();
        const int pad = (int) std::lround (6.0f * s);
        const int avail = juce::jmax (60, viewWidth() - 2 * pad - controlWidth (s));
        const float scale = juce::jmin (1.0f, (float) avail / 212.0f);
        const int id    = juce::roundToInt (30.0f * scale);
        const int ch    = juce::roundToInt (32.0f * scale);
        const int pageC = juce::roundToInt (24.0f * scale);
        const int spc   = juce::roundToInt (30.0f * scale);
        const int tim   = juce::roundToInt (52.0f * scale);
        const int hz    = avail - id - ch - pageC - spc - tim;
        return { id, ch, hz, tim, pageC, spc };
    }

    void revBox (juce::Graphics& g, const Row& r, juce::Rectangle<int> bounds)
    {
        const auto& look = upic::arc_list_theme::look();
        g.setColour (juce::Colour (r.reversed ? look.rev.on : look.rev.off));
        g.fillRoundedRectangle (bounds.toFloat(), 2.0f);
        g.setColour (juce::Colour (look.rev.frame));
        g.drawRoundedRectangle (bounds.toFloat(), 2.0f, 1.0f);
        if (r.reversed)
        {
            g.setColour (juce::Colour (look.rev.text));
            g.drawText ("R", bounds.reduced (1), juce::Justification::centred);
        }
    }

    void modeBox (juce::Graphics& g, const Row& r, juce::Rectangle<int> bounds,
                  const juce::Font& f)
    {
        const auto& look = upic::arc_list_theme::look();
        g.setColour (juce::Colour (look.mode.face));
        g.fillRoundedRectangle (bounds.toFloat(), 2.0f);
        g.setColour (juce::Colour (look.mode.frame));
        g.drawRoundedRectangle (bounds.toFloat(), 2.0f, 1.0f);
        g.setFont (f);
        g.setColour (juce::Colour (look.mode.text));
        g.drawText (modeName (r.mode, r.live), bounds.reduced (3, 0),
                    juce::Justification::centredLeft);
    }

    void chooseMode (const Row& r)
    {
        if (! onModeChosen) return;
        const bool live = r.live;
        juce::PopupMenu menu;
        menu.addItem (1, "Follow the tab");
        if (live)
        {
            menu.addItem (2, "Granular");
            menu.addItem (3, "Tape");
            menu.addItem (4, "Phase vocoder");
        }
        else
        {
            menu.addItem (2, "Varispeed");
            menu.addItem (3, "Granular");
            menu.addItem (4, "Phase vocoder");
        }
        menu.showMenuAsync (juce::PopupMenu::Options()
                                .withTargetComponent (this),
                            [this, r] (int id)
                            {
                                int m = -1;
                                if (id == 2) m = 0;
                                else if (id == 3) m = 1;
                                else if (id == 4) m = 2;
                                if (onModeChosen) onModeChosen (r.page, r.arcId, m);
                            });
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArcListPanel)
};

//==============================================================================
// U12: the page listing. The machine printed a list of the page's arcs
// beside the bank sheets, one row per arc with six columns - "Arc / Env /
// Int / X0 / Y0 / Canal" (McCormack :132-135). Every one of them is already
// on the arc, so this is a report rather than a new part of the model.
//
// X0 and Y0 are the stroke's first point: the time across the page and the
// pitch up it, which is what the tablet's two axes were. Int is the level
// read as a name (U10) when it is one of the list's own, and as a percentage
// when the level was set by hand.
namespace upic
{
    struct ListingRow
    {
        juce::String arc, env, inten, x0, y0, canal;
    };

    inline const char* const* listingHeads (int& count)
    {
        static const char* const heads[6] = { "Arc", "Env", "Int", "X0", "Y0", "Canal" };
        count = 6;
        return heads;
    }

    inline std::vector<ListingRow> listingRows (const upic::Page& page)
    {
        std::vector<ListingRow> out;
        out.reserve (page.arcs.size());
        for (const auto& a : page.arcs)
        {
            ListingRow r;
            r.arc   = juce::String (a.id);
            r.env   = juce::String (a.envelopeId);
            r.inten = juce::String (upic::dynamics::reading (a.intensity).c_str());
            r.x0    = a.points.empty() ? juce::String ("-")
                                       : juce::String (a.points.front().t, 2);
            r.y0    = a.points.empty() ? juce::String ("-")
                                       : juce::String (a.points.front().freq, 1);
            r.canal = juce::String (a.channelId);
            out.push_back (r);
        }
        return out;
    }

    /** The listing as it prints: a title, the column heads, then one padded
        row per arc. The text is the same text the sheet carries and the same
        reading the accessibility tree gives (U11), so the paper, the screen
        and the voice cannot disagree about a page. */
    inline juce::String arcListing (const upic::Page& page)
    {
        int cols = 0;
        const char* const* heads = listingHeads (cols);
        const auto rows = listingRows (page);
        std::vector<juce::String> values[6];
        for (const auto& r : rows)
        {
            values[0].push_back (r.arc);   values[1].push_back (r.env);
            values[2].push_back (r.inten); values[3].push_back (r.x0);
            values[4].push_back (r.y0);    values[5].push_back (r.canal);
        }

        int width[6];
        juce::String line;
        for (int c = 0; c < cols; ++c)
        {
            const juce::String head = heads[c];
            width[c] = head.length();
            for (const auto& v : values[c])
                width[c] = juce::jmax (width[c], v.length());
        }
        auto pad = [] (const juce::String& text, int w)
        {
            juce::String s = text;
            while (s.length() < w) s += " ";
            return s;
        };

        juce::String out = "Page listing - " + juce::String ((int) rows.size())
                         + " arc(s)\n";
        for (int c = 0; c < cols; ++c)
            out += pad (heads[c], width[c] + 2);
        out += "\n";
        for (int c = 0; c < cols; ++c)
            line += juce::String::repeatedString ("-", width[c] + 2);
        out += line + "\n";

        for (size_t i = 0; i < rows.size(); ++i)
        {
            for (int c = 0; c < cols; ++c)
                out += pad (values[c][i], width[c] + 2);
            out += "\n";
        }
        if (rows.empty())
            out += "No arcs on this page.\n";
        return out;
    }
}
