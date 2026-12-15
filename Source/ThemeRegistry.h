#pragma once

//==============================================================================
// R5.21 (the review's R055 and R056): the theme registry.
//
// The app's look is written down in twelve places: the card's frame, the
// canvases, the lists, the score's grid, the sieve zones, the score canvas's
// chrome, its guides, its gesture, the controls, the app's text, the arc
// list's palette and the app's type. Each of those is a named role, and each
// role has one value - but there was no single place that held them, and no
// way to hold a second set of them.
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
// The twelve per-surface edges (Source/CardTheme.h, Source/CanvasTheme.h,
// Source/ListTheme.h, Source/ControlTheme.h, Source/TextTheme.h,
// Source/ArcListTheme.h, Source/TypeTheme.h and the score's five) are the
// doors into this header. They keep their role names; the values live here,
// once, per theme.
//
// The arcs' colours are the waves' data, not the theme's: `upic::paletteColour`
// belongs to the piece, not to a theme. The arc list's group headers wear the
// groups' own accents, which are the kinds' data for the same reason. The
// app's type is named here, but the sizes that scale with their owner (the
// knob's face, the sidebar's hints, the controls) stay with their owners.
//==============================================================================

#include <cstdint>

namespace upic
{
    /** The card's look: the backdrop, the card's surface, its border and the
        border's width, the corner radius and the border's inset. */
    struct CardLook
    {
        std::uint32_t backdrop = 0;
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
        float borderWidth = 0.0f;
        float radius = 0.0f;
        float borderInset = 0.0f;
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

    /** The lists' look: the surface, the border, the selected row's fill and
        the border's width. */
    struct ListLook
    {
        std::uint32_t fill = 0;
        std::uint32_t border = 0;
        std::uint32_t selectedRow = 0;
        int borderWidth = 0;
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
        sieve's pitch guides and a zone's time grid. */
    struct ScoreGuideLook
    {
        std::uint32_t sieveGuide = 0;
        std::uint32_t zoneSieveGuide = 0;
        std::uint32_t zoneTimeGrid = 0;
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
        text, the status line and the hints. */
    struct TextLook
    {
        std::uint32_t strong = 0;
        std::uint32_t secondary = 0;
        std::uint32_t row = 0;
        std::uint32_t hint = 0;
        std::uint32_t dim = 0;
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
        selected row's fill, the rows' titles and their columns, and the two
        per-arc controls. */
    struct ArcListLook
    {
        std::uint32_t frame = 0;
        std::uint32_t header = 0;
        std::uint32_t selectedRow = 0;
        std::uint32_t rowTitle = 0;
        std::uint32_t rowTitleSelected = 0;
        std::uint32_t rowColumn = 0;
        std::uint32_t rowColumnSelected = 0;
        RevLook rev;
        ModeLook mode;
    };

    /** One type step: a size and a weight. */
    struct TypeStep
    {
        float size = 0.0f;
        bool bold = false;
    };

    /** The app's type: the sixteen steps it paints in, by role - the panels'
        titles, the sections' labels, the rows' text, the hints, the plots'
        captions, the score canvas' labels and tags, the arc list's column
        header, the knob's caption and the controls' two interactive steps.

        P6: the two control steps are the INTERACTIVE step - the one every
        control in an ordinary row wears - and the PRIMARY step, which the
        row that holds a primary action wears. A row never mixes the two.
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
        TypeStep scoreLabel;       // the score canvas' labels
        TypeStep knobCaption;      // the knob's caption
        TypeStep columnHeader;     // the arc list's column header
        TypeStep arcTag;           // the score canvas' arc tags
        TypeStep interactive;      // the controls' step: one per row
        TypeStep primary;          // the primary action's row's step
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
    };

    namespace theme_registry
    {
        /** The themes the app knows. The historical theme (the review's R056)
            is not built yet: there is one theme today. */
        enum class ThemeId
        {
            modern = 0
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
            CardLook         { 0xcc000000, 0xff1e1e26, 0xff34343f, 1.0f, 6.0f, 0.5f },
            CanvasLooks      { CanvasLook { 0xff14141a, 0xff3a4a6a },
                               CanvasLook { 0xff1e1e26, 0xff34343f },
                               1.0f },
            ListLook         { 0xff14141a, 0xff34343f, 0xff2c3e58, 1 },
            ScoreGridLook    { 0xff2a2a35, 0xff26262f, 0xff3a3a4d, 0xffff9f0a, 0xff8a8a99 },
            ScoreZoneLook    { 0x2a5ac8fa, 0x805ac8fa, 0xff8ad4ff, 0xffb8e0ff },
            ScoreChromeLook  { 0xffff375f, 0xff30d158, 0x5042506a, 0xcc0e0e14, 0xff9a9aa5, 0xff6f7080 },
            ScoreGuideLook   { 0x2438bdf8, 0x3048e0a0, 0x2848e0a0 },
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
                0xffffffff, 0xffc9c9d4, 0xffd0d0d8, 0xff9a9aa5, 0xff7a7a86
            },
            ArcListLook
            {
                0xff24242c, 0xff6a6a76, 0x30ffffff, 0xffd6d6e0, 0xffffffff, 0xff9a9aa8, 0xffe8e8f0,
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
                TypeStep { 10.0f, true  },   // the score canvas' labels
                TypeStep { 10.5f, true  },   // the knob's caption
                TypeStep {  9.5f, true  },   // the arc list's column header
                TypeStep {  9.0f, true  },   // the score canvas' arc tags
                TypeStep { 15.0f, false },   // the interactive step: one per row
                TypeStep { 16.0f, false }    // the primary action's row's step
            }
        };

        /** The theme with that id. There is one theme today, so every id
            gives the modern one; the historical theme adds its own case. */
        inline const Theme& forId (ThemeId)
        {
            return kModern;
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
