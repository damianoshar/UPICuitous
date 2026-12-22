#pragma once

//==============================================================================
// R5.21 (the review's R055 and R056): the theme registry.
//
// The app's look is written down in sixteen places: the card's frame, the
// canvases, the lists, the score's grid, the sieve zones, the score canvas's
// chrome, its guides, its gesture, the controls, the app's text, the arc
// list's palette, the app's type, the small plots, the window itself, the
// sample-extraction panel and the Guerrero workbench. Each of those is a
// named role, and each role has one value - but there was no single place
// that held them, and no way to hold a second set of them.
//
// This header is that place. It holds:
//
//   - the roles: what each surface paints, as a value set per surface;
//   - the themes: one value set per theme id, the modern one today;
//   - the lookup: which theme the app is painting.
//
// The review's §27 asks for "ThemeTokens.h", "ThemeRegistry.h",
// "ModernTheme.cpp" and "HistoricalTheme.cpp". This is the tokens and the
// registry in one header, because there is one theme today; the historical
// theme (the review's R056) arrives as a second value set here, and the
// split into a file per theme comes with it.
//
// It holds no widget and no document, and it is free of JUCE: the colours are
// ARGB values, the metrics are numbers and the type is a size and a weight,
// so the whole look can be checked without a window.
//
// The sixteen per-surface edges (Source/CardTheme.h, Source/CanvasTheme.h,
// Source/ListTheme.h, Source/ControlTheme.h, Source/TextTheme.h,
// Source/ArcListTheme.h, Source/TypeTheme.h, Source/PlotTheme.h,
// Source/WindowTheme.h, Source/SampleTheme.h, Source/WorkbenchTheme.h and
// the score's five) are the doors into this header. They keep their role
// names; the values live here, once, per theme.
//
// The arcs' colours are the waves' data, not the theme's: `upic::paletteColour`
// belongs to the piece, not to a theme. The arc list's group headers wear the
// groups' own accents, which are the kinds' data for the same reason. The
// app's type is named here, but the sizes that scale with their owner (the
// knob's face, the sidebar's hints, the controls) stay with their owners.
//==============================================================================

#include <cstdint>
#include <cstring>

namespace upic
{
    /** The card's look: the backdrop, the card's surface, its border and the
        border's width, the corner radius, the border's inset and the title's
        colour.

        P8: the title's colour was written at the call site in ten files - it
        is the card's own, so it belongs to the card's look. */
    struct CardLook
    {
        std::uint32_t backdrop = 0;
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
        float borderWidth = 0.0f;
        float radius = 0.0f;
        float borderInset = 0.0f;
        std::uint32_t title = 0;
    };

    /** One canvas's look: its surface and its border. */
    struct CanvasLook
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
    };

    /** The canvases' look: the overlay cards' plotting surfaces, the main
        window's inspector surfaces, and the border's width they share. */
    struct CanvasLooks
    {
        CanvasLook overlay;
        CanvasLook inspector;
        float borderWidth = 0.0f;
    };

    /** The lists' look: the surface, the border, the selected row's fill, the
        border's width and the scroll bar's own three colours.

        P8: the scroll bar's background, thumb and track were written at the
        call site in every panel that has a list; they are the list's own. */
    struct ListLook
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
        std::uint32_t selectedRow = 0;
        int borderWidth = 0;
        std::uint32_t scrollBackground = 0;
        std::uint32_t scrollThumb = 0;
        std::uint32_t scrollTrack = 0;
    };

    /** The score grid's look: the time lines, the faint pitch lines, the
        strong pitch lines, the reference line and the labels. */
    struct ScoreGridLook
    {
        std::uint32_t grid = 0;
        std::uint32_t faintLine = 0;
        std::uint32_t strongLine = 0;
        std::uint32_t referenceLine = 0;
        std::uint32_t label = 0;
    };

    /** The sieve zones' look: the fill, the border, the selected zone's
        border and the zone's label. */
    struct ScoreZoneLook
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
        std::uint32_t borderSelected = 0;
        std::uint32_t label = 0;
    };

    /** The score canvas's chrome: the playhead, the workspace's mark, the
        centre scrub line, the plate under the labels and the two hint lines. */
    struct ScoreChromeLook
    {
        std::uint32_t playhead = 0;
        std::uint32_t workspaceMark = 0;
        std::uint32_t scrubGrip = 0;
        std::uint32_t labelPlate = 0;
        std::uint32_t hint = 0;
        std::uint32_t hintSub = 0;
    };

    /** The score canvas's guides: the page's sieve's pitch guides, a zone's
        sieve's pitch guides, a zone's time grid, the user's own guide
        lines (D7) and the geometry snap marker (D7). */
    struct ScoreGuideLook
    {
        std::uint32_t sieveGuide = 0;
        std::uint32_t zoneSieveGuide = 0;
        std::uint32_t zoneTimeGrid = 0;
        std::uint32_t userGuide = 0;
        std::uint32_t snapMarker = 0;
        std::uint32_t onionGhost = 0;
        std::uint32_t underlayFrame = 0;
    };

    /** The score canvas's gesture: the ink the pointer's work is drawn with,
        the selection marquee's fill and its frame. */
    struct ScoreGestureLook
    {
        std::uint32_t ink = 0;
        std::uint32_t marqueeFill = 0;
        std::uint32_t marqueeBorder = 0;
    };

    /** One slider's look: the groove, the filled track, the thumb and the
        value box's text and frame. */
    struct SliderLook
    {
        std::uint32_t background = 0;
        std::uint32_t track = 0;
        std::uint32_t thumb = 0;
        std::uint32_t text = 0;
        std::uint32_t outline = 0;
    };

    /** The knob's look: the disc's gradient at its two ends, its rim, the
        track's arc, and the value pill's fill and frame. */
    struct KnobLook
    {
        std::uint32_t bodyTop = 0;
        std::uint32_t bodyBottom = 0;
        std::uint32_t rim = 0;
        std::uint32_t track = 0;
        std::uint32_t pill = 0;
        std::uint32_t pillBorder = 0;
    };

    /** The knob's value editor: the field, its text, its frame and its
        selection. */
    struct EditorLook
    {
        std::uint32_t background = 0;
        std::uint32_t text = 0;
        std::uint32_t outline = 0;
        std::uint32_t highlight = 0;
    };

    /** The widgets' look: the sliders, the button's face, the knobs and the
        knob's value editor. */
    struct ControlLook
    {
        SliderLook slider;
        std::uint32_t buttonFace = 0;
        KnobLook knob;
        EditorLook editor;
    };

    /** The app's text: the levels the labels and the drawn text are painted
        in - the window's own labels, the panels' labels, the lists' row
        text, the status line and the hints.

        P8: seven more levels were written at the call site in several files
        each - the muted text (the empty states and the plots' captions), an
        empty field's placeholder, the text that sits on an accent plate, the
        warning, the error, the accent and the status line. */
    struct TextLook
    {
        std::uint32_t strong = 0;
        std::uint32_t secondary = 0;
        std::uint32_t row = 0;
        std::uint32_t hint = 0;
        std::uint32_t dim = 0;
        std::uint32_t muted = 0;
        std::uint32_t placeholder = 0;
        std::uint32_t onAccent = 0;
        std::uint32_t warning = 0;
        std::uint32_t error = 0;
        std::uint32_t accent = 0;
        std::uint32_t status = 0;
        std::uint32_t fieldLabel = 0;
        std::uint32_t labelBackground = 0;
    };

    /** The app's small plots and editors: the grid lines they draw, the
        curve they trace, the faint reference line, the editors' heading,
        their captions and their handles.

        P8: the wave and envelope editors drew their own guide lines,
        captions and handles, and the channel, table and performance plots
        drew their own grid lines and curves. The two are the same kind of
        thing - a small plot - so they share one look. */
    struct PlotLook
    {
        std::uint32_t gridLine = 0;       // the plot's own grid lines
        std::uint32_t curve = 0;          // the curve the plot traces
        std::uint32_t curveFaint = 0;     // the same curve, translucent
        std::uint32_t reference = 0;      // the faint reference line
        std::uint32_t diagonal = 0;       // the identity diagonal
        std::uint32_t heading = 0;        // the editors' heading
        std::uint32_t caption = 0;        // the editors' caption
        std::uint32_t captionRange = 0;   // a caption that names a range
        std::uint32_t captionWarning = 0; // a caption that warns
        std::uint32_t handle = 0;         // the editors' handles
        std::uint32_t playhead = 0;       // the playhead and the selected point
        std::uint32_t sampleInside = 0;   // the material inside its trim
        std::uint32_t sampleOutside = 0;  // the material outside its trim
        std::uint32_t zeroLine = 0;       // the wave editor's zero line
        std::uint32_t empty = 0;          // the "nothing here" text
    };

    /** The window's look: the backdrop the whole window is painted in, the
        workspace's divider and the four toolbar cards' own tints.

        P8: the backdrop was a literal in `Source/UpicTheme.h`, outside the
        registry, so no theme could change it. */
    struct WindowLook
    {
        std::uint32_t backdrop = 0;
        std::uint32_t splitter = 0;
        std::uint32_t toolbarFill[4] = {};
        std::uint32_t toolbarBorder[4] = {};
    };

    /** The sample-extraction panel's look: its own surface, the plot inside
        it, the detected cycle's band and the material's trace.

        P8: the panel wrote all four down at the call site. */
    struct SampleLook
    {
        std::uint32_t panelFill = 0;
        std::uint32_t plotFill = 0;
        std::uint32_t cycleBand = 0;
        std::uint32_t trace = 0;
    };

    /** The palette the app paints its series with: the curves, the lanes and
        the mass lines. The colours are chosen by index, not by meaning, so
        they are a palette and not roles.

        P8: the workbench wrote six colours down; the laboratory's score
        writes the same six. */
    struct SeriesLook
    {
        std::uint32_t colours[6] = {};
    };

    /** The Guerrero workbench's look: its own backdrop, its panel, the
        canvases inside it, their grid lines, the rests, the series palette
        and its own four text levels.

        P8: the workbench is part of the app now, so it reads the same table
        as the shell. */
    struct WorkbenchLook
    {
        std::uint32_t backdrop = 0;
        std::uint32_t panelFill = 0;
        std::uint32_t panelBorder = 0;
        std::uint32_t canvasFill = 0;
        std::uint32_t canvasBorder = 0;
        std::uint32_t gridLine = 0;
        std::uint32_t rest = 0;
        std::uint32_t title = 0;
        std::uint32_t body = 0;
        std::uint32_t placeholder = 0;
        std::uint32_t error = 0;
        SeriesLook series;
    };

    /** The Rev box: the arc list's direction box - its face when the arc is
        reversed and when it is not, its frame and the ink of its "R". */
    struct RevLook
    {
        std::uint32_t on = 0;
        std::uint32_t off = 0;
        std::uint32_t frame = 0;
        std::uint32_t text = 0;
    };

    /** The mode box: the arc list's pitch-mode box - its face, its frame and
        the colour of its caption. */
    struct ModeLook
    {
        std::uint32_t face = 0;
        std::uint32_t frame = 0;
        std::uint32_t text = 0;
    };

    /** The arc list's palette: the panel's frame, the column header, the
        selected row's fill, the rows' titles and their columns, the frame
        around a piece's colour swatch, and the two per-arc controls.

        P8: the swatch's frame was written at the call site in the library
        manager, which shows the same swatches the arc list shows. */
    struct ArcListLook
    {
        std::uint32_t frame = 0;
        std::uint32_t header = 0;
        std::uint32_t selectedRow = 0;
        std::uint32_t rowTitle = 0;
        std::uint32_t rowTitleSelected = 0;
        std::uint32_t rowColumn = 0;
        std::uint32_t rowColumnSelected = 0;
        std::uint32_t swatchFrame = 0;
        RevLook rev;
        ModeLook mode;
    };

    /** One type step: a size, a weight, a family, a line height and a letter
        spacing.

        P9: a step used to be a size and a weight over the platform's default
        family. It now names its family as well (an empty family means the
        platform's own, so the modern theme's pixels do not move), its line
        height as a multiple of the size and its letter spacing as the extra
        tracking factor (a multiple of the size, like JUCE's kerning factor). */
    struct TypeStep
    {
        float size = 0.0f;
        bool bold = false;
        const char* family = "";     // empty means the platform's default
        float lineHeight = 1.0f;     // leading as a multiple of the size
        float letterSpacing = 0.0f;  // extra tracking as a multiple of the size
    };

    /** The app's type: the eighteen steps it paints in, by role - the panels'
        titles, the sections' labels, the rows' text, the hints, the plots'
        captions, the two editors' heading and caption, the score canvas'
        labels and tags, the arc list's column header, the knob's caption and
        the controls' two interactive steps.

        P6: the two control steps are the INTERACTIVE step - the one every
        control in an ordinary row wears - and the PRIMARY step, which the
        row that holds a primary action wears. A row never mixes the two.

        P9: the two editors' heading and caption are steps of their own, the
        way their colours got their own plot roles in P8.
    */
    struct TypeLook
    {
        TypeStep title;            // the panels' titles
        TypeStep warningTitle;     // the clear page's warning title
        TypeStep warningCaption;   // the clear page's warning caption
        TypeStep heading;          // the MIDI and OSC headings
        TypeStep section;          // the sections' labels
        TypeStep body;             // the rows' text
        TypeStep hint;             // the hints and the status line
        TypeStep small;            // the small text
        TypeStep smallBold;        // the small labels
        TypeStep caption;          // the plots' captions
        TypeStep editorHeading;    // the wave and envelope editors' heading
        TypeStep editorCaption;    // the wave and envelope editors' caption
        TypeStep scoreLabel;       // the score canvas' labels
        TypeStep knobCaption;      // the knob's caption
        TypeStep columnHeader;     // the arc list's column header
        TypeStep arcTag;           // the score canvas' arc tags
        TypeStep interactive;      // the controls' step: one per row
        TypeStep primary;          // the primary action's row's step
    };

    /** One surface role's whole style (P10): its colour, its type step and
        its spacing (a gap in the shared design-unit table).

        The style is read from one place, so a role named on a surface and the
        look that role paints with cannot drift apart. */
    struct SurfaceRoleStyle
    {
        std::uint32_t colour = 0;
        TypeStep type;
        int spacing = 0;
    };

    /** The app's surfaces, by role (P10): the card, the section, the plot,
        the table and the header, each carrying a whole style. */
    struct SurfaceLook
    {
        SurfaceRoleStyle card;
        SurfaceRoleStyle section;
        SurfaceRoleStyle plot;
        SurfaceRoleStyle table;
        SurfaceRoleStyle header;
    };

    /** One theme's whole look: every named role, in one value set. */
    struct Theme
    {
        CardLook card;
        CanvasLooks canvas;
        ListLook list;
        ScoreGridLook grid;
        ScoreZoneLook zones;
        ScoreChromeLook chrome;
        ScoreGuideLook guides;
        ScoreGestureLook gesture;
        ControlLook controls;
        TextLook text;
        ArcListLook arcList;
        TypeLook type;
        PlotLook plot;
        WindowLook window;
        SampleLook sample;
        WorkbenchLook workbench;
        SurfaceLook surfaces;
    };

    namespace theme_registry
    {
        /** The themes the app knows: the modern one it paints by default and
            the illustrative historical one (P11, the review's R056). */
        enum class ThemeId
        {
            modern = 0,
            historical = 1
        };

        /** The modern theme: the look the app has always painted.

            The values are the ones the app painted before the registry
            existed. Some roles share a value - the card's fill is the
            inspector canvas's fill, the list's fill is the overlay canvas's
            fill, the list's border is the card's border, the slider's groove
            is its frame, and the knob's editor repeats the slider's text and
            accent. Those are facts about the look, and a theme is free to let
            them differ.

            The table is an inline variable: one table for the whole
            program, not one copy per translation unit. */
        inline constexpr Theme kModern
        {
            CardLook         { 0xcc000000, 0xff1e1e26, 0xff34343f, 1.0f, 6.0f, 0.5f, 0xffc8c8d0 },
            CanvasLooks      { CanvasLook { 0xff14141a, 0xff3a4a6a },
                               CanvasLook { 0xff1e1e26, 0xff34343f },
                               1.0f },
            ListLook         { 0xff14141a, 0xff34343f, 0xff2c3e58, 1,
                               0xff14141a, 0xff5a6a8a, 0xff24242c },
            ScoreGridLook    { 0xff2a2a35, 0xff26262f, 0xff3a3a4d, 0xffff9f0a, 0xff8a8a99 },
            ScoreZoneLook    { 0x2a5ac8fa, 0x805ac8fa, 0xff8ad4ff, 0xffb8e0ff },
            ScoreChromeLook  { 0xffff375f, 0xff30d158, 0x5042506a, 0xcc0e0e14, 0xff9a9aa5, 0xff6f7080 },
            ScoreGuideLook   { 0x2438bdf8, 0x3048e0a0, 0x2848e0a0, 0x78ffc857, 0xfffff1a8, 0xffc7a6ff, 0xff67d8c6 },
            ScoreGestureLook { 0xffffffff, 0x30ffffff, 0xff8ab0ff },
            ControlLook
            {
                SliderLook { 0xff4a4a5c, 0xff5ac8fa, 0xffe6f4ff, 0xfff2f2f7, 0xff4a4a5c },
                0xff34343f,
                KnobLook   { 0xff313146, 0xff1a1a26, 0xff3e3e58, 0xff3a3a4c, 0xff15151f, 0xff33334a },
                EditorLook { 0xff2a2a32, 0xfff2f2f7, 0xff5ac8fa, 0x335ac8fa }
            },
            TextLook
            {
                0xffffffff, 0xffc9c9d4, 0xffd0d0d8, 0xff9a9aa5, 0xff7a7a86,
                0xff7a7a88, 0xff6a6a76, 0xff000000,
                0xffe0a040, 0xffd08080, 0xff64d2ff, 0xff9a9aa6,
                0xffb8b8c2, 0x00000000
            },
            ArcListLook
            {
                0xff24242c, 0xff6a6a76, 0x30ffffff, 0xffd6d6e0, 0xffffffff, 0xff9a9aa8, 0xffe8e8f0,
                0xff000000,
                RevLook  { 0xff64d2ff, 0xff3a3a46, 0xff8a8a99, 0xff10101a },
                ModeLook { 0xff23232b, 0xff4a4a56, 0xffc7d2e0 }
            },
            TypeLook
            {
                TypeStep { 14.0f, true  },   // the panels' titles
                TypeStep { 15.0f, true  },   // the clear page's warning title
                TypeStep { 13.0f, false },   // the clear page's warning caption
                TypeStep { 13.0f, true  },   // the MIDI and OSC headings
                TypeStep { 12.0f, true  },   // the sections' labels
                TypeStep { 12.0f, false },   // the rows' text
                TypeStep { 12.5f, true  },   // the hints and the status line
                TypeStep { 11.0f, false },   // the small text
                TypeStep { 11.0f, true  },   // the small labels
                TypeStep { 10.0f, false },   // the plots' captions
                TypeStep { 11.0f, false, "", 1.25f, 0.0f }, // the editors' heading
                TypeStep { 10.0f, false, "", 1.15f, 0.0f }, // the editors' caption
                TypeStep { 10.0f, true  },   // the score canvas' labels
                TypeStep { 10.5f, true  },   // the knob's caption
                TypeStep {  9.5f, true  },   // the arc list's column header
                TypeStep {  9.0f, true  },   // the score canvas' arc tags
                TypeStep { 15.0f, false },   // the interactive step: one per row
                TypeStep { 16.0f, false }    // the primary action's row's step
            },
            PlotLook
            {
                0xff2a2a36, 0xff5ac8fa, 0x805ac8fa, 0x605ac8fa, 0x506a7a96,
                0xff8a8a99, 0xffc9c9d4, 0xff7a8aa8, 0xffc07830,
                0xffffd166, 0xffffd060, 0xff64d2ff, 0xff2a5a70, 0xff2e2e3a,
                0xff808080
            },
            WindowLook
            {
                0xff131720, 0xff30d158,
                { 0xff161a24, 0xff16161e, 0xff161f19, 0xff1e1622 },
                { 0xff2f3a4e, 0xff30303e, 0xff30493a, 0xff483048 }
            },
            SampleLook { 0xff20202a, 0xff2c2c38, 0xff5ac8fa, 0xff9a9aa5 },
            WorkbenchLook
            {
                0xdd0e0e12, 0xff1c1c22, 0xff44444e, 0xff121218, 0xff3a3a44,
                0xff50505a, 0xff808088, 0xffe8e8f0, 0xffc8c8d0, 0xffa8a8b4,
                0xffd08080,
                SeriesLook
                {
                    { 0xff8fd0a0, 0xff7fb0d0, 0xffd0b080,
                      0xffd080b0, 0xffb0d080, 0xffc090d0 }
                }
            },
            SurfaceLook
            {
                // card: the card's surface, its title step and the room
                // between groups (groupGap)
                SurfaceRoleStyle { 0xff1e1e26, TypeStep { 14.0f, true  }, 12 },
                // section: the section's frame, its label step and the gap
                // between sections (sectionGap)
                SurfaceRoleStyle { 0xff34343f, TypeStep { 12.0f, true  },  8 },
                // plot: the plot's grid line, its caption step and the gap
                // between rows (rowGap)
                SurfaceRoleStyle { 0xff2a2a36, TypeStep { 10.0f, false },  6 },
                // table: the list's surface, its row step and the gap
                // between controls in a row (inlineGap)
                SurfaceRoleStyle { 0xff14141a, TypeStep { 12.0f, false },  4 },
                // header: the column header's ink, its step and the hairline
                // gap (hairlineGap)
                SurfaceRoleStyle { 0xff6a6a76, TypeStep {  9.5f, true  },  2 }
            }
        };

        /** The historical theme (P11, the review's R056): a second value set,
            illustrative rather than a verified reproduction. It covers every
            role the modern theme names - the warm archive palette, a serif
            family with its own leading and tracking, and the five surface
            roles with their own colours, type steps and gaps.

            The values are illustrative: they show that the token set is
            complete (every role has two values), not a researched 1980s
            interface. */
        inline constexpr Theme kHistorical
        {
            CardLook         { 0xcc100c08, 0xff261e14, 0xff6b5230, 1.5f, 4.0f, 0.75f, 0xfff0dcae },
            CanvasLooks      { CanvasLook { 0xff1a140c, 0xff80663a },
                               CanvasLook { 0xff261e14, 0xff6b5230 },
                               1.5f },
            ListLook         { 0xff1a140c, 0xff6b5230, 0xff5c4524, 2,
                               0xff1a140c, 0xffa07a42, 0xff2c2216 },
            ScoreGridLook    { 0xff3a2e1c, 0xff30261a, 0xff5a4628, 0xffffb03a, 0xffc0a06a },
            ScoreZoneLook    { 0x2ae0a040, 0x80e0a040, 0xffffcf70, 0xffffe2a8 },
            ScoreChromeLook  { 0xffff7a3a, 0xffb8c04a, 0x506a5030, 0xcc140e08, 0xffc0a878, 0xff907a54 },
            ScoreGuideLook   { 0x24e0a040, 0x30c0b050, 0x28d0a838, 0x78e0a848, 0xffffe0a0, 0xffc3ad92, 0xffb5c882 },
            ScoreGestureLook { 0xfffff4d8, 0x30ffd890, 0xffffc060 },
            ControlLook
            {
                SliderLook { 0xff5a4a32, 0xffe0a848, 0xffffe8c0, 0xfffff2d6, 0xff5a4a32 },
                0xff4a3a24,
                KnobLook   { 0xff4a3a24, 0xff2a1e10, 0xff7a5e34, 0xff594428, 0xff22180c, 0xff6a5230 },
                EditorLook { 0xff33261a, 0xfffff2d6, 0xffe0a848, 0x33e0a848 }
            },
            TextLook
            {
                0xfffff2d2, 0xffe0c896, 0xffe8d4a8, 0xffbca272, 0xff9a8254,
                0xff9a8258, 0xff8a7248, 0xff1a1208,
                0xfff0a840, 0xffe08070, 0xffe8b450, 0xffbca278,
                0xffd8c090, 0x00000000
            },
            ArcListLook
            {
                0xff3a2c1a, 0xffc0a470, 0x30ffd890, 0xffeee0bc, 0xfffffbe8, 0xffc0a878, 0xfffff0cc,
                0xff1a1208,
                RevLook  { 0xffe0a848, 0xff4a3a24, 0xffa08a5c, 0xff1a1208 },
                ModeLook { 0xff33261a, 0xff6a5532, 0xffe0c898 }
            },
            TypeLook
            {
                TypeStep { 14.0f, true,  "Georgia", 1.25f, 0.02f }, // the panels' titles
                TypeStep { 15.0f, true,  "Georgia", 1.30f, 0.02f }, // the clear page's warning title
                TypeStep { 13.0f, false, "Georgia", 1.30f, 0.01f }, // the clear page's warning caption
                TypeStep { 13.0f, true,  "Georgia", 1.25f, 0.03f }, // the MIDI and OSC headings
                TypeStep { 12.0f, true,  "Georgia", 1.25f, 0.02f }, // the sections' labels
                TypeStep { 12.0f, false, "Georgia", 1.30f, 0.01f }, // the rows' text
                TypeStep { 12.5f, true,  "Georgia", 1.25f, 0.01f }, // the hints and the status line
                TypeStep { 11.0f, false, "Georgia", 1.25f, 0.01f }, // the small text
                TypeStep { 11.0f, true,  "Georgia", 1.25f, 0.02f }, // the small labels
                TypeStep { 10.0f, false, "Georgia", 1.20f, 0.01f }, // the plots' captions
                TypeStep { 11.0f, false, "Georgia", 1.35f, 0.02f }, // the editors' heading
                TypeStep { 10.0f, false, "Georgia", 1.30f, 0.01f }, // the editors' caption
                TypeStep { 10.0f, true,  "Georgia", 1.20f, 0.02f }, // the score canvas' labels
                TypeStep { 10.5f, true,  "Georgia", 1.20f, 0.02f }, // the knob's caption
                TypeStep {  9.5f, true,  "Georgia", 1.20f, 0.04f }, // the arc list's column header
                TypeStep {  9.0f, true,  "Georgia", 1.20f, 0.02f }, // the score canvas' arc tags
                TypeStep { 15.0f, false, "Georgia", 1.25f, 0.01f }, // the interactive step: one per row
                TypeStep { 16.0f, false, "Georgia", 1.25f, 0.02f }  // the primary action's row's step
            },
            PlotLook
            {
                0xff3a2e1c, 0xffe0a848, 0x80e0a848, 0x60e0a848, 0x50a08a5c,
                0xffc0a470, 0xffe8d4a8, 0xffb89a60, 0xffd88038,
                0xffffcf6a, 0xffffc050, 0xffe8b450, 0xff5a4520, 0xff40321e,
                0xffa89068
            },
            WindowLook
            {
                0xff120e09, 0xffb8c04a,
                { 0xff1c140c, 0xff1e140e, 0xff1a160c, 0xff22160e },
                { 0xff5a4526, 0xff5a4530, 0xff54481f, 0xff664428 }
            },
            SampleLook { 0xff2a2014, 0xff34281a, 0xffe0a848, 0xffc0a878 },
            WorkbenchLook
            {
                0xdd120e0a, 0xff241c12, 0xff6a5230, 0xff18120c, 0xff5a4526,
                0xff6a5a3a, 0xffa08a5c, 0xfff2e4c0, 0xffe2d0a8, 0xffc0aa80,
                0xffe08070,
                SeriesLook
                {
                    { 0xffe0b060, 0xffd89058, 0xffc8b070,
                      0xffd87868, 0xffb0c078, 0xffb88ad0 }
                }
            },
            SurfaceLook
            {
                SurfaceRoleStyle { 0xff261e14,
                                   TypeStep { 14.0f, true,  "Georgia", 1.25f, 0.02f }, 14 },
                SurfaceRoleStyle { 0xff6b5230,
                                   TypeStep { 12.0f, true,  "Georgia", 1.25f, 0.02f }, 10 },
                SurfaceRoleStyle { 0xff3a2e1c,
                                   TypeStep { 10.0f, false, "Georgia", 1.20f, 0.01f },  7 },
                SurfaceRoleStyle { 0xff1a140c,
                                   TypeStep { 12.0f, false, "Georgia", 1.30f, 0.01f },  5 },
                SurfaceRoleStyle { 0xffc0a470,
                                   TypeStep {  9.5f, true,  "Georgia", 1.20f, 0.04f },  3 }
            }
        };

        /** The theme with that id: the modern one, or the illustrative
            historical one. */
        inline const Theme& forId (ThemeId id)
        {
            return id == ThemeId::historical ? kHistorical : kModern;
        }

        /** The preference name of a theme id: "modern" or "historical". */
        inline const char* themeIdName (ThemeId id)
        {
            return id == ThemeId::historical ? "historical" : "modern";
        }

        /** The theme id a preference name stands for. An unknown or empty
            name is the modern theme - the app's default. */
        inline ThemeId themeIdFromName (const char* name)
        {
            return (name != nullptr && std::strcmp (name, "historical") == 0)
                       ? ThemeId::historical
                       : ThemeId::modern;
        }

        /** The theme the app is painting. */
        inline ThemeId& activeId()
        {
            static ThemeId id = ThemeId::modern;
            return id;
        }

        /** The theme the app is painting, chosen by id. */
        inline void setTheme (ThemeId id)
        {
            activeId() = id;
        }

        /** The theme the app is painting, as a value set. */
        inline const Theme& active()
        {
            return forId (activeId());
        }
    }
}
