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
    // The six gaps the whole application uses. The two surfaces the
    // stabilization branch brought in (the workbench and the composition
    // laboratory) had their own 2/4/6/8/10 - the same six numbers under
    // six private names. They read these now.
    constexpr int hairlineGap = 2;   // between two rows of the same kind
    constexpr int inlineGap = 4;     // between two controls in one row
    constexpr int rowGap = 6;        // between two rows
    constexpr int sectionGap = 8;    // between two sections
    constexpr int wideGap = 10;      // between two controls that need room
    constexpr int groupGap = 12;     // between two groups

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

    // --- the named control roles (P3, P6) -----------------------------------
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

        // --- P6: the on/off grammar -----------------------------------------
        // A control says which indicator it plays. The indicator is never
        // guessed from the caption: the File and the Sieve group headers
        // are disclosures, whatever their titles say, and the Sieve
        // parameter switch is a tick box, whatever its icon table says.

        // the disclosure: a group's header. It draws a chevron and the
        // group's title.
        constexpr const char* disclosure = "disclosure";

        // the parameter switch: a setting that is on or off (Snap,
        // Stepped, Sieve, Mon, OSC on, Multicast). It draws the tick box.
        constexpr const char* parameterSwitch = "parameterSwitch";

        // the mode toggle: a transport or a mode (Loop, Seq, Rev,
        // Pressure, Scrub, Mute drag). It draws the coloured icon plate.
        constexpr const char* modeToggle = "modeToggle";

        // the mixer switch: the performance view's compact M/S pair. It
        // draws its own letter in a small plate.
        constexpr const char* mixerSwitch = "mixerSwitch";

        // the tab: the material layers and the view toggles. It draws the
        // filled segmented button.
        constexpr const char* tab = "tab";

        // the primary action: OK / Apply / Confirm. The row it is in wears
        // the primary type step.
        constexpr const char* primaryAction = "primaryAction";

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

    // --- the named surface roles (P10) --------------------------------------
    // A surface names what it IS the way a control names its role: a card, a
    // section, a plot, a table, a header. The name travels in the component's
    // own property set, and the role's whole style (colour, type step and
    // spacing) lives in the theme registry's SurfaceLook.
    namespace surface_roles
    {
        // the component property that carries the role's name
        constexpr const char* property = "upic.surfaceRole";

        // the five surface roles
        constexpr const char* card = "card";
        constexpr const char* section = "section";
        constexpr const char* plot = "plot";
        constexpr const char* table = "table";
        constexpr const char* header = "header";
    }

    // --- the type steps (P6) -----------------------------------------------
    // A row's interactive controls wear ONE type step. The step is the
    // interactive one - the theme's 15 - unless the row holds a primary
    // action, and then the whole row wears the primary step (16). A row
    // therefore never mixes the two sizes.
    //
    // The step travels in the control's own property set, like the role:
    // the paint, the measurement and the self-tests read the same one.
    namespace type_steps
    {
        // the component property that carries the step's name
        constexpr const char* property = "upic.typeStep";

        // the interactive step: every control in an ordinary row.
        constexpr const char* interactive = "interactive";
        // the primary step: the row that holds a primary action.
        constexpr const char* primary = "primary";
    }

    // --- the on/off indicators (P6) ----------------------------------------
    // The indicators' own sizes, in design units. The tick box and the
    // chevron follow the type (they are a step high), so these are the
    // floors and the caps they are measured against.
    namespace indicator_roles
    {
        // the tick box: the parameter switch's own square. It is a step
        // high, so the measurement and the paint agree.
        constexpr int tickBox = 16;
        // the icon plate: the icon's own size, and the plate's padding
        // around it.
        constexpr int iconPlate = 18;
        constexpr int iconPlatePad = 2;
        // the disclosure's chevron: the triangle's own width.
        constexpr int chevron = 12;
        // the mixer's letter plate: the square that holds the M or the S.
        constexpr int letterPlate = 20;
    }

    // --- the standalone surfaces (P7) --------------------------------------
    // The stabilization branch brought two surfaces with the application:
    // the Guerrero workbench and the composition laboratory. They were
    // built with their own literals, so they looked like a different
    // program. They read the same table now: a row, a gap, a padding and
    // an action width are named once, and the surface's own code says
    // which role it uses.
    //
    // A role's name says what the thing IS, not how big it is: the
    // workbench has a "panel margin" and a "content padding", not a "24"
    // and a "12". The two surfaces share the six gaps above; the rows and
    // the widths below are their own, because their panels are their own.
    //
    // The editors' own widths (a text field's width, a selector's width)
    // stay where they are: they say how much room a field needs for its
    // own text, and they are the content's widths rather than the
    // surface's metrics.
    namespace surfaces
    {
        // === the workbench ==================================================
        //
        // --- its paddings ---
        // The panel's own margin: the window's edge to the panel.
        constexpr int workbenchPanelMargin = 24;
        // The panel's interior padding.
        constexpr int workbenchPanelPadX = 12;
        constexpr int workbenchPanelPadY = 10;
        // The content's own padding inside the panel.
        constexpr int workbenchContentPad = 12;
        // The controls' own insets: the tab buttons', the editors' and the
        // close button's.
        constexpr int workbenchInset = 2;
        constexpr int workbenchFieldInsetX = 1;
        constexpr int workbenchCloseInsetY = 4;
        constexpr int workbenchLayerInsetY = 1;

        // --- its rows ---
        // The header: the title and the close button.
        constexpr int workbenchHeaderRow = 34;
        // The tab row.
        constexpr int workbenchTabRow = 32;
        // The status block: the document line, the projection line and the
        // autosave line.
        constexpr int workbenchStatusBlock = 74;
        constexpr int workbenchStatusLine = 24;
        // The two action rows: the document row and the projection row.
        constexpr int workbenchActionRow = 30;
        // The rows the tabs' editors sit in: the tall one and the short one.
        constexpr int workbenchEditorRow = 28;
        constexpr int workbenchCompactRow = 24;
        // The layers tab's own rows: the summary block, the label line and
        // the apply button's row.
        constexpr int workbenchSummaryRow = 110;
        constexpr int workbenchLabelRow = 18;

        // --- its widths ---
        // The tab buttons and the close button.
        constexpr int workbenchTabWidth = 130;
        constexpr int workbenchCloseButtonWidth = 88;
        // The sidebar's width band and the shell room it must leave. A window
        // too narrow to hold both uses the workbench as a full-window sheet.
        constexpr int workbenchOpenInLabButtonWidth = 120;
        constexpr int workbenchSidebarMinWidth = 220;
        constexpr int workbenchSidebarMaxWidth = 640;
        constexpr int workbenchShellMinWidth = 420;
        // W7: the Performance generator sidebar follows the same policy with
        // its own band; a window too narrow for both uses a full-window sheet.
        constexpr int generatorSidebarMinWidth = 240;
        constexpr int generatorSidebarMaxWidth = 560;
        constexpr int generatorShellMinWidth = 420;
        // The action buttons' floor and cap. A button in an action row
        // never falls below the floor and never grows past the cap, so a
        // row of them lines up and a narrow window says so instead of
        // drawing a sliver.
        constexpr int workbenchActionWidthMin = 90;
        constexpr int workbenchActionWidthMax = 200;
        // The document row's buttons and the projection row's: the caps the
        // two rows share their width under.
        constexpr int workbenchDocumentActionWidth = 160;
        constexpr int workbenchProjectionActionWidth = 150;

        // === the composition laboratory ====================================
        //
        // --- its paddings ---
        // The shell's own margin: the window's edge to the lab's content.
        constexpr int labShellMargin = 8;
        // The side panel (the tabbed panel) and the gap beside it.
        constexpr int labSidePanelWidth = 420;

        // --- its rows ---
        // The title row.
        constexpr int labTitleRow = 26;
        // The command row: the file commands, the transport and the lists.
        constexpr int labCommandRow = 28;
        // The playhead row.
        constexpr int labPlayheadRow = 22;
        // The two layer rows: the score's layers and the view's layers.
        constexpr int labLayerRow = 22;
        // The source row (the measures, the slot and the voices) and the
        // action row (the sample commands).
        constexpr int labSourceRow = 24;
        constexpr int labActionRow = 24;
        // The segment list: its caption and the scrollable rows.
        constexpr int labSegmentHeaderRow = 20;
        constexpr int labSegmentListHeight = 96;

        // --- its widths ---
        // The action buttons' floor and cap.
        constexpr int labActionWidthMin = 80;
        constexpr int labActionWidthMax = 200;
        // The action row's own buttons.
        constexpr int labTakeSampleWidth = 110;
        constexpr int labDumpWidth = 160;
        constexpr int labUndoPouredWidth = 110;
        constexpr int labPreviewWidth = 90;
        constexpr int labRemoveSegmentWidth = 80;

        // --- its responsive layout ---
        // The narrowest score grid that still shares the body with the tab
        // panel. Below it the grid takes the body and the Tabs/Grid button
        // switches to the tab panel instead of squeezing the grid away.
        constexpr int labMinSplitGridWidth = 380;
        // The narrowest content a tab page lays out at; below it the page
        // scrolls sideways as well as up and down.
        constexpr int labTabMinContentWidth = 420;
        // The narrowest body (grid or tabs) kept when the window is short;
        // the laboratory then scrolls vertically as a whole.
        constexpr int labMinBodyHeight = 300;
        constexpr int labMinStartHeight = 430;
    }
}
