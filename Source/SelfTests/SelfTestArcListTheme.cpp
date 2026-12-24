#include <JuceHeader.h>
#include "SelfTest.h"
#include "../ArcListTheme.h"
#include "../UpicTheme.h"     // before ArcListPanel.h: the panel uses uiBackground()
#include "../ArcListPanel.h"

//==============================================================================
// R5.25 (the review's R055): the arc list's palette.
//
// The arc list is the score's inventory: the panel on the right that says
// what the score holds - a group header per kind of arc, then a row per arc
// with its pitch range, its time span, its page and its frequency space.
//
// It draws everything by hand, and it wrote its colours down as literals:
//
//     g.setColour (juce::Colour (0xff24242c));   // the panel's frame
//     g.setColour (juce::Colour (0xff6a6a76));   // the column header
//     g.setColour (juce::Colour (0x30ffffff));   // the selected row
//     g.setColour (selected ? juce::Colours::white : juce::Colour (0xffd6d6e0));
//     ...
//
// This suite is the palette's contract. It paints the panel off-screen and
// reads the colours by their pixels: the frame, the column header, the
// rows' titles and their columns, the selected row's fill, and the two
// per-arc controls (the Rev box and the mode box).
//
// The panel's scale is one when it is 620 tall, so the rows land where this
// suite expects them: the column header is 14 tall, a row is 20 tall, a
// group header is 22 tall, and the first row starts at y = 20.
//
// A note on the pixels: a drawn glyph's core is the text's own colour and
// its edges are blends. The row text is read with a wide tolerance because
// Linux's font rasteriser leaves small glyphs with no fully covered core at
// this size; the tolerance reaches those darkest blends. A filled rectangle
// is read exactly, and so is a control's face.
//==============================================================================

namespace
{
    // The panel is 620 tall here, so its scale is exactly 1.0 and its rows
    // land where the probes below expect them.
    constexpr int panelW = 600;
    constexpr int panelH = 620;

    constexpr int pad      = 6;
    constexpr int headerH  = 14;
    constexpr int rowH     = 20;
    constexpr int headH    = 22;
    constexpr int firstRow = pad + headerH;   // 20

    // The columns, at that width: the id column is 30 wide, the Hz column
    // takes what is left, and the per-arc controls sit at the right.
    constexpr int idX    = pad;
    constexpr int cellX  = pad + 30;
    constexpr int revX   = panelW - pad - 96 - 6 - 18;
    constexpr int modeX  = panelW - pad - 96;

    juce::Image render (juce::Component& c)
    {
        juce::Image img (juce::Image::ARGB, juce::jmax (1, c.getWidth()),
                         juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (img);
            c.paint (g);
        }
        return img;
    }

    // The pixels that carry the colour, within a small tolerance: a glyph's
    // core is the colour itself, its edges are blends.
    int countNear (const juce::Image& img, const juce::Rectangle<int>& region,
                   const juce::Colour& wanted, int tol = 1)
    {
        int n = 0;
        for (int y = region.getY(); y < region.getBottom(); ++y)
            for (int x = region.getX(); x < region.getRight(); ++x)
            {
                if (x < 0 || y < 0 || x >= img.getWidth() || y >= img.getHeight())
                    continue;

                const auto c = img.getPixelAt (x, y);
                if (std::abs ((int) c.getRed()   - (int) wanted.getRed())   <= tol
                 && std::abs ((int) c.getGreen() - (int) wanted.getGreen()) <= tol
                 && std::abs ((int) c.getBlue()  - (int) wanted.getBlue())  <= tol
                 && std::abs ((int) c.getAlpha() - (int) wanted.getAlpha()) <= tol)
                    ++n;
            }
        return n;
    }

    // The pixels that carry the colour exactly.
    int countExact (const juce::Image& img, const juce::Rectangle<int>& region,
                    const juce::Colour& wanted)
    {
        return countNear (img, region, wanted, 0);
    }

    juce::Colour pixelAt (const juce::Image& img, int x, int y)
    {
        return img.getPixelAt (x, y);
    }

    // The darkest pixel in the region: the ink of a glyph.
    juce::Colour darkestIn (const juce::Image& img, const juce::Rectangle<int>& region)
    {
        juce::Colour darkest (0xffffffff);
        for (int y = region.getY(); y < region.getBottom(); ++y)
            for (int x = region.getX(); x < region.getRight(); ++x)
            {
                if (x < 0 || y < 0 || x >= img.getWidth() || y >= img.getHeight())
                    continue;

                const auto c = img.getPixelAt (x, y);
                if (c.getPerceivedBrightness() < darkest.getPerceivedBrightness())
                    darkest = c;
            }
        return darkest;
    }

    // The panel's rows: a group header, a plain row, a selected row and two
    // rows that carry the per-arc controls - one reversed, one not.
    std::vector<ArcListPanel::Row> panelRows()
    {
        std::vector<ArcListPanel::Row> rows;

        ArcListPanel::Row head;
        head.kind = ArcListPanel::Row::group;
        head.title = "OSC  (1)";
        head.colour = juce::Colour (0xff64d2ff);
        rows.push_back (head);

        auto addArc = [&rows] (int id, bool withControls, bool reversed)
        {
            ArcListPanel::Row r;
            r.kind = ArcListPanel::Row::arc;
            r.arcId = id;
            r.page = 0;
            r.title = "#" + juce::String (id);
            r.hz = "220-440";
            r.time = "1.0-2.0";
            r.pageText = "p1";
            r.spaceText = "S1";
            r.showReverse = withControls;
            r.showMode = withControls;
            r.reversed = reversed;
            r.mode = 0;
            rows.push_back (r);
        };

        addArc (1, false, false);   // the first plain row
        addArc (2, false, false);   // the selected row
        addArc (3, true, true);     // the reversed row, with the controls
        addArc (4, true, false);    // the row with the controls, not reversed

        return rows;
    }

    juce::Image renderArcList()
    {
        ArcListPanel panel;
        panel.setRows (panelRows());
        panel.setSelectedArcs (0, { 2 });
        panel.setBounds (0, 0, panelW, panelH);

        return render (panel);
    }
}

void upic::runArcListThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the palette, as the panel has always painted it ---------------------
    const juce::Colour frame       (0xff24242c);
    const juce::Colour header      (0xff6a6a76);
    const juce::Colour selectedRow (0x30ffffff);
    const juce::Colour rowTitle    (0xffd6d6e0);
    const juce::Colour rowTitleSel (0xffffffff);
    const juce::Colour rowCell     (0xff9a9aa8);
    const juce::Colour rowCellSel  (0xffe8e8f0);
    const juce::Colour revOn       (0xff64d2ff);
    const juce::Colour revOff      (0xff3a3a46);
    const juce::Colour revFrame    (0xff8a8a99);
    const juce::Colour revText     (0xff10101a);
    const juce::Colour modeFace    (0xff23232b);
    const juce::Colour modeFrame   (0xff4a4a56);
    const juce::Colour modeText    (0xffc7d2e0);

    // The palette the panel paints is the theme's. The checks below read the
    // panel; this one reads the theme's table, so a table that drifts from
    // the palette - or a panel that stops reading the table - fails here.
    const auto& theme = upic::arc_list_theme::look();

    check (theme.frame == frame.getARGB()
           && theme.header == header.getARGB()
           && theme.selectedRow == selectedRow.getARGB()
           && theme.rowTitle == rowTitle.getARGB()
           && theme.rowTitleSelected == rowTitleSel.getARGB()
           && theme.rowColumn == rowCell.getARGB()
           && theme.rowColumnSelected == rowCellSel.getARGB()
           && theme.rev.on == revOn.getARGB()
           && theme.rev.off == revOff.getARGB()
           && theme.rev.frame == revFrame.getARGB()
           && theme.rev.text == revText.getARGB()
           && theme.mode.face == modeFace.getARGB()
           && theme.mode.frame == modeFrame.getARGB()
           && theme.mode.text == modeText.getARGB(),
           "R5.25 the arc list's palette is the theme's palette",
           juce::String::toHexString (theme.frame) + ", "
               + juce::String::toHexString (theme.header) + ", "
               + juce::String::toHexString (theme.selectedRow));

    const auto img = renderArcList();

    // The rows, at the scale the panel is drawn at here: the group header
    // takes 22, and each arc row takes 20.
    const int groupY  = firstRow;                     // 20
    const int plainY  = firstRow + headH;             // 42 - the first arc row
    const int chosenY = firstRow + headH + rowH;      // 62 - the selected row
    const int revY    = firstRow + headH + rowH * 2;  // 82 - the reversed row
    const int lastY   = firstRow + headH + rowH * 3;  // 102 - the row with the controls

    // --- the panel's frame ---------------------------------------------------

    check (pixelAt (img, 0, 0) == frame
           && pixelAt (img, panelW / 2, 0) == frame
           && pixelAt (img, 0, panelH / 2) == frame
           && pixelAt (img, panelW - 1, panelH - 1) == frame,
           "R5.25 the arc list's frame is 0xff24242c",
           pixelAt (img, 0, 0).toDisplayString (true));

    // --- the column header ---------------------------------------------------

    {
        const auto region = juce::Rectangle<int> (0, 0, panelW, firstRow);
        const auto pixels = countNear (img, region, header, 1);
        check (pixels > 0,
               "R5.25 the arc list's column header is 0xff6a6a76",
               juce::String (pixels) + " pixels");
    }

    // --- the rows ------------------------------------------------------------
    // The first row is plain and unselected; the second one is selected.

    {
        const auto region = juce::Rectangle<int> (idX, plainY, 28, rowH);
        const auto pixels = countNear (img, region, rowTitle, 64);
        check (pixels > 0,
               "R5.25 an unselected row's title is 0xffd6d6e0",
               juce::String (pixels) + " pixels");
    }

    {
        const auto region = juce::Rectangle<int> (idX, chosenY, 28, rowH);
        const auto pixels = countNear (img, region, rowTitleSel, 64);
        check (pixels > 0,
               "R5.25 a selected row's title is white",
               juce::String (pixels) + " pixels");
    }

    {
        const auto region = juce::Rectangle<int> (cellX, plainY, 100, rowH);
        const auto pixels = countNear (img, region, rowCell, 64);
        check (pixels > 0,
               "R5.25 an unselected row's columns are 0xff9a9aa8",
               juce::String (pixels) + " pixels");
    }

    {
        const auto region = juce::Rectangle<int> (cellX, chosenY, 100, rowH);
        const auto pixels = countNear (img, region, rowCellSel, 64);
        check (pixels > 0,
               "R5.25 a selected row's columns are 0xffe8e8f0",
               juce::String (pixels) + " pixels");
    }

    // The selected row's fill is white at 19% over the background. The
    // rasteriser's rounding is one step away from the blend arithmetic, so
    // the blend is read with a tolerance of one.
    {
        const auto background = upic::uiBackground();
        const auto expected = background.overlaidWith (selectedRow);
        const auto plain = pixelAt (img, cellX + 200, plainY + rowH / 2);
        const auto chosen = pixelAt (img, cellX + 200, chosenY + rowH / 2);
        check (plain == background
               && countNear (img, juce::Rectangle<int> (cellX + 200, chosenY + rowH / 2, 1, 1),
                             expected, 1) == 1,
               "R5.25 the selected row's fill is white at 0x30 over the background",
               plain.toDisplayString (true) + " and " + chosen.toDisplayString (true));
    }

    // --- the Rev box ---------------------------------------------------------

    {
        const auto region = juce::Rectangle<int> (revX, revY + 3, 18, rowH - 6);
        const auto pixels = countExact (img, region, revOn);
        check (pixels > 0,
               "R5.25 the Rev box's face is 0xff64d2ff when the arc is reversed",
               juce::String (pixels) + " pixels");
    }

    {
        const auto region = juce::Rectangle<int> (revX, lastY + 3, 18, rowH - 6);
        const auto pixels = countExact (img, region, revOff);
        check (pixels > 0,
               "R5.25 the Rev box's face is 0xff3a3a46 when the arc is not reversed",
               juce::String (pixels) + " pixels");
    }

    // The Rev box's frame is a one-pixel stroke in 0xff8a8a99, drawn over
    // its own face at half coverage.
    {
        const auto expected = revOff.overlaidWith (revFrame.withAlpha (0.5f));
        const auto edge = pixelAt (img, revX, lastY + 3 + (rowH - 6) / 2);
        check (countNear (img, juce::Rectangle<int> (revX, lastY + 3, 18, rowH - 6),
                          expected, 2) > 0,
               "R5.25 the Rev box's frame is 0xff8a8a99",
               edge.toDisplayString (true) + " and " + expected.toDisplayString (true));
    }

    // The Rev box's "R" is a dark ink on the accent - the one dark thing in
    // the box.
    {
        const auto region = juce::Rectangle<int> (revX + 2, revY + 5, 14, rowH - 10);
        const auto ink = darkestIn (img, region);
        check (ink.getPerceivedBrightness() < revOn.getPerceivedBrightness() * 0.25f,
               "R5.25 the Rev box's R is drawn in the dark ink 0xff10101a",
               ink.toDisplayString (true));
    }

    // --- the mode box --------------------------------------------------------

    {
        const auto region = juce::Rectangle<int> (modeX + 1, revY + 3, 94, rowH - 6);
        const auto pixels = countExact (img, region, modeFace);
        check (pixels > 0,
               "R5.25 the mode box's face is 0xff23232b",
               juce::String (pixels) + " pixels");
    }

    {
        const auto expected = modeFace.overlaidWith (modeFrame.withAlpha (0.5f));
        const auto edge = pixelAt (img, modeX, revY + 3 + (rowH - 6) / 2);
        check (countNear (img, juce::Rectangle<int> (modeX, revY + 2, 96, rowH - 4),
                          expected, 2) > 0,
               "R5.25 the mode box's frame is 0xff4a4a56",
               edge.toDisplayString (true) + " and " + expected.toDisplayString (true));
    }

    {
        const auto region = juce::Rectangle<int> (modeX + 4, revY + 4, 60, rowH - 8);
        const auto pixels = countNear (img, region, modeText, 64);
        check (pixels > 0,
               "R5.25 the mode box's caption is 0xffc7d2e0",
               juce::String (pixels) + " pixels");
    }

    // --- the group's accent is data ------------------------------------------
    // The group header wears the group's own colour - the OSC group's blue,
    // the sample group's amber - not one of the list's roles. The arcs'
    // colours are the waves' data, and the groups' are the kinds' data.
    {
        const auto accent = juce::Colour (0xff64d2ff).withAlpha (0.9f);
        const auto expected = upic::uiBackground().overlaidWith (accent);
        const auto region = juce::Rectangle<int> (idX, groupY, 120, headH);
        const auto pixels = countNear (img, region, expected, 2);
        check (pixels > 0
               && countNear (img, region, rowTitle, 1) == 0
               && countNear (img, region, rowTitleSel, 1) == 0,
               "R5.25 the group header wears the group's own accent",
               juce::String (pixels) + " pixels of " + expected.toDisplayString (true));
    }

    // --- scrolling -----------------------------------------------------------
    // The list is taller than the panel here, so the rows must scroll below
    // the fixed column header instead of being clipped away.
    {
        ArcListPanel many;
        std::vector<ArcListPanel::Row> rows;
        for (int i = 0; i < 40; ++i)
        {
            ArcListPanel::Row r;
            r.kind = ArcListPanel::Row::arc;
            r.arcId = i;
            r.page = 0;
            r.title = "#" + juce::String (i);
            r.hz = "220-440";
            r.time = "1.0-2.0";
            r.pageText = "p1";
            r.spaceText = "S1";
            rows.push_back (r);
        }
        many.setRows (rows);
        many.setBounds (0, 0, panelW, 160);
        check (many.scrollRange() > 0,
               "the arc list scrolls when the rows do not fit",
               juce::String (many.scrollRange()) + " px");

        const int before = many.scrollPosition();
        many.scrollBy (many.scrollRange() / 2);
        check (many.scrollPosition() > before,
               "the arc list's scroll position moves",
               juce::String (before) + " -> "
                   + juce::String (many.scrollPosition()));
        many.scrollBy (many.scrollRange() * 2);
        check (many.scrollPosition() == many.scrollRange(),
               "the arc list clamps at the end");
        many.scrollBy (-many.scrollRange() * 2);
        check (many.scrollPosition() == 0,
               "the arc list clamps at the start");
    }

    // --- the palette's own relationships -------------------------------------
    // The rows' two levels are apart, the selected row's fill is a wash over
    // the background rather than a colour of its own, and the two boxes wear
    // different faces.
    check (rowTitle != rowTitleSel && rowCell != rowCellSel && rowTitle != rowCell,
           "R5.25 the arc list's text levels are apart",
           rowTitle.toDisplayString (true) + ", " + rowCell.toDisplayString (true) + ", "
               + rowTitleSel.toDisplayString (true) + ", " + rowCellSel.toDisplayString (true));

    check (selectedRow.getAlpha() < 0xff && selectedRow != frame,
           "R5.25 the selected row's fill is a wash, not a colour of its own",
           selectedRow.toDisplayString (true));

    check (revOn != revOff && modeFace != revOff,
           "R5.25 the two per-arc controls wear different faces",
           revOn.toDisplayString (true) + ", " + revOff.toDisplayString (true) + ", "
               + modeFace.toDisplayString (true));
}
