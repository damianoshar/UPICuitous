#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include "ArcListTheme.h"   // R5.25: the arc list's palette, at an edge of its own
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
        // and the frequency space it is played in.
        const auto cols = columns();
        const int headerH = (int) std::lround (14.0f * s);

        g.setFont (tiny);
        g.setColour (juce::Colour (upic::arc_list_theme::look().header));
        {
            int cx = pad;
            const char* titles[] = { "id", "Hz", "time s", "page", "space" };
            const int widths[] = { cols.id, cols.hz, cols.time, cols.page, cols.space };
            for (int i = 0; i < 5; ++i)
            {
                g.drawText (titles[i], cx, pad - (int) std::lround (2.0f * s),
                            widths[i] - 2, headerH, juce::Justification::centredLeft);
                cx += widths[i];
            }
        }

        int y = pad + headerH;
        for (const auto& r : rows)
        {
            if (y + rowH > getHeight() - pad) break;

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
                                                               (float) (getWidth() - 2 * pad + 4), (float) rowH), 3.0f);
            }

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
                const juce::String texts[] = { r.hz, r.time, r.pageText, r.spaceText };
                const int widths[] = { cols.hz, cols.time, cols.page, cols.space };
                for (int i = 0; i < 4; ++i)
                {
                    g.drawText (texts[i], cx, y, widths[i] - 2, rowH, juce::Justification::centredLeft);
                    cx += widths[i];
                }
            }

            // the per-arc controls (right aligned)
            int x = getWidth() - pad;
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

    //--- mouse -----------------------------------------------------------
    void mouseDown (const juce::MouseEvent& e) override
    {
        const float s = uiScale();
        const int rowH = (int) std::lround (20.0f * s);
        const int headH = (int) std::lround (22.0f * s);
        const int pad   = (int) std::lround (6.0f * s);
        const int top   = pad + (int) std::lround (14.0f * s); // below the column header

        int y = top;
        for (const auto& r : rows)
        {
            if (r.kind == Row::group) { y += headH; continue; }

            if (y <= e.position.y && e.position.y < y + rowH)
            {
                // the controls first (they are on the right)
                int x = getWidth() - pad;
                if (r.showMode)
                {
                    const int w = (int) std::lround (96.0f * s);
                    x -= w;
                    if (e.position.x >= x) { chooseMode (r); return; }
                    x -= (int) std::lround (6.0f * s);
                }
                if (r.showReverse)
                {
                    const int w = (int) std::lround (18.0f * s);
                    x -= w;
                    if (e.position.x >= x)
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
            y += rowH;
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        // a double click on the page chip jumps to that page
        const float s = uiScale();
        const int rowH = (int) std::lround (20.0f * s);
        const int headH = (int) std::lround (22.0f * s);
        const int pad   = (int) std::lround (6.0f * s);
        const int top   = pad + (int) std::lround (14.0f * s); // below the column header
        int y = top;
        for (const auto& r : rows)
        {
            if (r.kind == Row::group) { y += headH; continue; }
            if (y <= e.position.y && e.position.y < y + rowH)
            {
                if (onPageClicked) onPageClicked (r.page);
                return;
            }
            y += rowH;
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
        return juce::jlimit (0.8f, 2.0f, r.getHeight() / 620.0f);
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
    struct Columns { int id, hz, time, page, space; };
    Columns columns() const
    {
        const float s = uiScale();
        const int pad = (int) std::lround (6.0f * s);
        const int avail = juce::jmax (120, getWidth() - 2 * pad - controlWidth (s));
        const int id    = 30;
        const int pageC = 24;
        const int spc   = 30;
        const int tim   = 52;
        const int hz    = juce::jmax (44, avail - id - pageC - spc - tim);
        return { id, hz, tim, pageC, spc };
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
