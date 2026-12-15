/*
    UPICuitous - the UI's design-unit metrics (P2, P3, P4).

    The card, bottom and overlay engines used to keep their own copies of the
    same row heights, gaps and paddings. This header is the one table they
    read: a role is named once in design units, and an engine that uses it
    does not keep a private literal.

    The table is deliberately free of JUCE. It is data, so the engines can
    include it without losing their headless boundary, and the boundary check
    treats it as part of the layout-engine group.

    The overlay frame's own 18/12 padding and 10 dp outer margin are not
    repeated here: OverlayCard.h owns them (kPaddingX, kPaddingY,
    kOuterMargin). P4 put the overlay contents on the frame's padding too, so
    the 12/12 and 16/16 aliases are gone: overlayContentPadX/Y name the
    frame's own roles.

    A local scale is a decision, not an accident. These axes stay with their
    owners: the shell's fit-shrink (0.55 floor), ScoreViewBar's text clamp
    (0.55-1.6), ArcListPanel's height/620 (0.8-2.0), LibraryManager's
    height/26 (0.70 floor) and Knob's height/32 disc clamp (0.5-2.0).
    UiMetrics names the shared geometry; it does not replace a component's
    own scale.
*/

#pragma once

#include "OverlayCard.h"

namespace upic::ui_metrics
{
    // --- rows and blocks (dp) ------------------------------------------------
    // The shell's own margin: the window's edge to the app's content. It is
    // the area the bottom layout gets, so the responsive budget is measured
    // against it.
    constexpr int shellMargin = 8;
    constexpr int cardHeader = 20;
    constexpr int panelTitle = 26;
    constexpr int controlRow = 26;
    constexpr int actionRow = 34;
    constexpr int compactActionRow = 26;
    constexpr int listRow = 22;
    constexpr int listButton = 28;
    constexpr int presetRow = 30;
    constexpr int tabRow = 26;
    constexpr int permanentStrip = 36;
    constexpr int voiceStrip = 34;
    constexpr int modalOverlayTitle = 28;

    // --- gaps (dp) -----------------------------------------------------------
    constexpr int inlineGap = 4;
    constexpr int rowGap = 6;
    constexpr int sectionGap = 8;
    constexpr int groupGap = 12;

    // --- the card's interior (the P2 aliases) --------------------------------
    constexpr int cardPaddingX = 4;
    constexpr int cardPaddingY = 3;
    constexpr int cellGap = 4;
    constexpr int cellRowGap = 4;
    constexpr int stripPad = 2;

    // --- shared list and label geometry --------------------------------------
    constexpr int listWidth = 220;
    constexpr int listDetailGutter = 16;
    constexpr int labelColumnNarrow = 56;
    constexpr int labelColumnMedium = 70;
    constexpr int labelColumnWide = 90;
    constexpr int closeButton = 64;
    constexpr int compactCloseButton = 32;

    // The two mute/solo roles: the compact 32 dp icon pair ("M"/"S") the
    // performance view's dense group rows use, and the wide 60 dp text pair
    // ("Mute"/"Solo") the mixer and the arc-group panel use. The same 32 dp
    // floor keeps every action button usable.
    constexpr int muteSoloCompact = 32;
    constexpr int muteSoloWide = 60;
    constexpr int actionButtonMin = 32;

    // --- the overlay contents ------------------------------------------------
    // The frame's padding is the overlay card's own constant. The contents
    // use it too now: P4 removed the 12/12 and 16/16 aliases.
    constexpr int overlayContentPadX = upic::overlay_card::kPaddingX;
    constexpr int overlayContentPadY = upic::overlay_card::kPaddingY;
    constexpr int overlayButtonRow = 40;
    constexpr int overlayClearButtonRow = 36;
    // The action buttons' own widths. P5 scales them with the layout, like
    // the rows around them.
    constexpr int overlayOkButtonWidth = 100;
    constexpr int overlayApplyButtonWidth = 110;
    constexpr int overlayAudioOkWidth = 120;
    constexpr int overlayCancelWidth = 110;
    constexpr int overlayConfirmWidth = 130;

    // --- the width roles (P3) -----------------------------------------------
    // A control's width is measured from its caption and its role. The role
    // names the minimum and the room the control's own furniture needs: a
    // toggle's indicator, a button's icon, a combo's arrow. The result is
    // rounded up to the 4 dp grid, so two controls of the same role differ
    // by a whole step and a row of them lines up.
    //
    // The numbers below are the *design* units. The shell's scale multiplies
    // them when the layout is drawn, so the grid belongs to the design, not
    // to the pixel.
    namespace width_roles
    {
        constexpr int grid = 4;

        // The minimum width of each role.
        constexpr int textToggle = 56;
        constexpr int groupHeader = 72;
        constexpr int textButton = 64;
        constexpr int iconOnlyButton = 32;
        constexpr int combo = 72;

        // The room the furniture needs after the caption's own text: the gap
        // after the indicator, the icon and the arrow.
        constexpr int toggleIndicatorGap = 10;
        constexpr int headerIndicatorGap = 14;
        constexpr int buttonIconGap = 14;
        constexpr int comboArrowGap = 10;

        // The room the caption keeps at the right edge of its control. The
        // drawing trims the same amount, so the measurement and the paint
        // agree.
        constexpr int trailing = 2;

        // The button's own padding: three dp on each side of the caption.
        // The paint trims exactly this much, so a caption that is measured
        // without an icon still has its room.
        constexpr int buttonPadding = 6;

        // The dense row's button: its caption room is the button's own
        // padding and nothing else - a dense row has no room for an icon
        // beside the caption. The trailing room is part of that padding,
        // so the gap here is the padding less the trailing.
        constexpr int denseButtonGap = 4;

        // The furniture's own widths, where they do not depend on a font.
        constexpr int buttonIcon = 16;

        // The combo's arrow zone: the arrow itself and the room around it.
        // The look and feel puts the caption in the rest of the box, so the
        // measurement and the paint use the same two numbers.
        constexpr int comboArrow = 20;
        constexpr int comboToolIcon = 24;   // the tool box's own icon
    }

    /** The width a control of this role needs: its caption, the room its
        furniture needs and the role's minimum, rounded up to the 4 dp grid.
    */
    constexpr int roleWidth (int captionWidth, int furnitureWidth,
                             int minimum, int gap) noexcept
    {
        const int wanted = captionWidth + furnitureWidth + gap
                           + width_roles::trailing;
        const int floor = wanted > minimum ? wanted : minimum;
        return ((floor + width_roles::grid - 1) / width_roles::grid)
                 * width_roles::grid;
    }

    // --- the responsive roles (P5) -----------------------------------------
    // A responsive threshold is a named role, not a literal in the layout.
    // The rule says what the window has to be able to hold - the sidebar's
    // own width, the two editors' minimums, the arc list's panel - and the
    // number that says it lives here, with the rest of the table.
    namespace responsive
    {
        // The shell's fit-shrink: the layout may shrink to this factor
        // before it gives up and folds a group away.
        constexpr float minScale = 0.55f;
        // The factor each fit-shrink step takes off, and how many times it
        // may try before it settles.
        constexpr float scaleStep = 0.92f;
        constexpr int fitIterations = 40;

        // --- the hints panel (the sidebar beside the cards, or the drawer) ---
        // The panel's own width: it follows the window (a share of it),
        // between these two bounds.
        constexpr int hintsMinWidth = 190;
        constexpr int hintsMaxWidth = 260;
        constexpr int hintsWidthPercent = 20;
        // The window has to be able to hold the panel beside the cards.
        // Below this the panel is the drawer (an overlay over the canvas),
        // so the Hints toggle always has something to show.
        constexpr int hintsSidebarWidth = 820;
        constexpr int hintsSidebarHeight = 700;
        // The hint text's own room: a line's height, the smallest room a
        // text may have and the padding under it.
        constexpr int hintsLabelLineHeight = 16;
        constexpr int hintsLabelMinHeight = 18;
        constexpr int hintsLabelPad = 2;

        // --- the editors ---
        // The narrowest an editor column can be and still be an editor.
        constexpr int editorMinWidth = 260;
        // The room the two editor columns keep between them. It is the
        // slack the side-by-side decision needs, not a drawn gap.
        constexpr int editorGap = 6;
        // The wave editor's share of the row, and the most it may take.
        constexpr int waveSharePercent = 42;
        constexpr int waveMaxSharePercent = 55;
        // The heights: the score's minimum, the editor's minimum, the
        // height the editors want (one editor or two), and the cap that
        // keeps the canvas its own room.
        constexpr int scoreMinHeight = 150;
        constexpr int editorMinHeight = 110;
        constexpr int editorWantHeight = 300;
        constexpr int editorHeightCapPercent = 42;

        // --- the voice controls ---
        constexpr int voiceLabelWidth = 140;
        constexpr int voiceButtonMin = 64;
        // The strip's own padding and a button's own inset. They are
        // pixels, not scaled design units, so the strip's budget has to
        // name them - and they are the insets on ONE side, which the
        // budget counts twice.
        constexpr int voiceStripPad = 4;
        constexpr int voiceButtonMargin = 2;
        // The column's label row (the column's own header).
        constexpr int voiceColumnLabelHeight = 20;
        constexpr int voiceColumnMin = 150;
        constexpr int voiceColumnPercent = 12;

        // --- the arc list ---
        // The panel's own width, and the canvas's minimum beside it.
        constexpr int arcListMinWidth = 180;
        constexpr int arcListMaxWidth = 300;
        constexpr int arcListCanvasMin = 240;
    }

    /** The width the voice strip needs at a given scale: the label and the
        five buttons at their minimum width, with the margins between them.
        This is the budget the strip/column decision is made from (P5).

        The button minimum is rounded *up*, so a button in a strip that
        just fits is never a sliver of its minimum: the strip is only
        chosen when five whole buttons fit.
    */
    constexpr int voiceStripWidth (float scale) noexcept
    {
        const float labelF = (float) responsive::voiceLabelWidth * scale;
        const float buttonF = (float) responsive::voiceButtonMin * scale;
        const int label = (int) labelF + (labelF > (float) (int) labelF ? 1 : 0);
        const int button = (int) buttonF + (buttonF > (float) (int) buttonF ? 1 : 0);
        return label + 5 * (button + 2 * responsive::voiceButtonMargin)
                 + 2 * responsive::voiceStripPad;
    }

    // --- the named control roles (P3) ---------------------------------------
    // A control that plays a role other than the one its type implies says
    // so, and the look and feel's measurement reads the name. The name says
    // what the control IS, not which text it happens to carry: the symbol
    // button is "+" today and would be anything else tomorrow without
    // changing its role.
    //
    // The name travels in the component's own property set, so a control
    // declares its role and every reader - the measurement, the paint and
    // the self-tests - reads the same one.
    namespace control_roles
    {
        // the component property that carries the role's name
        constexpr const char* property = "upic.controlRole";

        // the symbol button: a small square whose caption is a symbol
        // ("+", "-") rather than a word. It plays the icon-only role's
        // width, and it draws its mark.
        constexpr const char* symbolButton = "symbolButton";

        // the dense row: a row that shares its width between its controls
        // (the library manager's command row, the editors' preset row).
        // The row's controls keep their captions whole when the row has
        // room and give way when it does not - they never fall below the
        // floors below, and the caption that does not fit is ellipsized
        // with the whole caption in the tooltip.
        constexpr const char* denseButton = "denseButton";
        constexpr const char* denseCombo = "denseCombo";

        // The dense row's floors, in design units: the width below which a
        // control is a sliver rather than a control. The command row's
        // floor is the one the narrowest editor column can still keep:
        // the row holds the source switch, the commands, the swatch and
        // the asset selector at the same time.
        constexpr int denseButtonMin = 20;
        constexpr int denseComboMin = 40;

        // The compact shape preset: a small button that draws its
        // miniature shape with the caption under it. Its floor is the
        // narrowest width the miniature shape still reads at.
        constexpr int compactShapeMin = 16;
    }
}
