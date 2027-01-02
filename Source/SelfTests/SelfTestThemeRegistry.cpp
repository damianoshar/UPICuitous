#include "../ExactValue.h"
#include <JuceHeader.h>
#include <vector>
#include "SelfTest.h"
#include "../CardTheme.h"
#include "../CanvasTheme.h"
#include "../ListTheme.h"
#include "../ScoreGridTheme.h"
#include "../ScoreZoneTheme.h"
#include "../ScoreChromeTheme.h"
#include "../ScoreGuideTheme.h"
#include "../ScoreGestureTheme.h"
#include "../ControlTheme.h"
#include "../TextTheme.h"
#include "../ArcListTheme.h"
#include "../TypeTheme.h"
#include "../PlotTheme.h"
#include "../WindowTheme.h"
#include "../SampleTheme.h"
#include "../WorkbenchTheme.h"
#include "../SurfaceTheme.h"
#include "../ThemeRegistry.h"
#include "../UpicButtonIcons.h"
#include "../UpicTheme.h"
#include "../MainComponent.h"
#include "../OverlayPanels.h"
#include "../HintsDrawer.h"
#include "../WaveformEditor.h"
#include "../EnvelopeEditor.h"
#include "../LibraryManager.h"
#include "../ArcListPanel.h"
#include "SelfTestAccess.h"
#include <memory>
#include <vector>

//==============================================================================
// R5.21 (the review's R055 and R056): the theme registry.
//
// The app's look is written down in sixteen places: the card's frame, the
// canvases, the lists, the score's grid, the sieve zones, the score canvas's
// chrome, its guides, its gesture, the controls, the app's text, the arc
// list's palette, the app's type, the small plots, the window itself, the
// sample-extraction panel and the Guerrero workbench. Each of
// those is a named role, and each role has one value - but there is no
// single place that holds them.
//
// This suite is the palette's contract. It writes the whole named palette
// down as one table, and it writes down the two kinds of relationship
// between the roles:
//
//   - the coincidences: some roles happen to share a value today (the card's
//     fill is the inspector canvas's fill, the list's fill is the overlay
//     canvas's fill, the list's border is the card's border). Those are
//     facts about the look, and a theme may want them to differ.
//
//   - the separations: some roles must stay apart (the selected row is
//     neither the list's surface nor its border, the two canvases are
//     different surfaces, a zone's fill is not its border).
//
// The arcs' colours are the waves' data, not the theme's: the palette of a
// piece belongs to the piece.
//
// The move rewires these checks at the registry and adds the checks that pin
// the registry against the app: the registry's theme is the theme the app
// paints, and every edge reads it.
//==============================================================================

void upic::runThemeRegistryChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the palette, as one table -------------------------------------------

    check (upic::card_theme::look().backdrop == 0xcc000000u
           && upic::card_theme::look().fill == 0xff1e1e26u
           && upic::card_theme::look().border == 0xff34343fu
           && upic::exactlyEqual (upic::card_theme::look().borderWidth, 1.0f)
           && upic::exactlyEqual (upic::card_theme::look().radius, 6.0f)
           && upic::exactlyEqual (upic::card_theme::look().borderInset, 0.5f)
           && upic::card_theme::look().title == 0xffc8c8d0u,
           "R5.21 the card's look is the one the app has always painted",
           juce::String (upic::card_theme::look().radius) + " px radius");

    check (upic::canvas_theme::look().overlay.fill == 0xff14141au
           && upic::canvas_theme::look().overlay.border == 0xff3a4a6au
           && upic::canvas_theme::look().inspector.fill == 0xff1e1e26u
           && upic::canvas_theme::look().inspector.border == 0xff34343fu
           && upic::exactlyEqual (upic::canvas_theme::look().borderWidth, 1.0f),
           "R5.21 the canvases' look is the one the app has always painted",
           juce::String (upic::canvas_theme::look().borderWidth) + " px border");

    check (upic::list_theme::look().fill == 0xff14141au
           && upic::list_theme::look().border == 0xff34343fu
           && upic::list_theme::look().selectedRow == 0xff2c3e58u
           && upic::list_theme::look().borderWidth == 1
           && upic::list_theme::look().scrollBackground == 0xff14141au
           && upic::list_theme::look().scrollThumb == 0xff5a6a8au
           && upic::list_theme::look().scrollTrack == 0xff24242cu,
           "R5.21 the lists' look is the one the app has always painted",
           juce::String (upic::list_theme::look().borderWidth) + " px border");

    check (upic::score_grid_theme::look().grid == 0xff2a2a35u
           && upic::score_grid_theme::look().faintLine == 0xff26262fu
           && upic::score_grid_theme::look().strongLine == 0xff3a3a4du
           && upic::score_grid_theme::look().referenceLine == 0xffff9f0au
           && upic::score_grid_theme::look().label == 0xff8a8a99u,
           "R5.21 the score grid's look is the one the app has always painted");

    check (upic::score_zone_theme::look().fill == 0x2a5ac8fau
           && upic::score_zone_theme::look().border == 0x805ac8fau
           && upic::score_zone_theme::look().borderSelected == 0xff8ad4ffu
           && upic::score_zone_theme::look().label == 0xffb8e0ffu,
           "R5.21 the sieve zones' look is the one the app has always painted");

    check (upic::score_chrome_theme::look().playhead == 0xffff375fu
           && upic::score_chrome_theme::look().workspaceMark == 0xff30d158u
           && upic::score_chrome_theme::look().scrubGrip == 0x5042506au
           && upic::score_chrome_theme::look().labelPlate == 0xcc0e0e14u
           && upic::score_chrome_theme::look().hint == 0xff9a9aa5u
           && upic::score_chrome_theme::look().hintSub == 0xff6f7080u,
           "R5.21 the score canvas's chrome is the one the app has always painted");

    check (upic::score_guide_theme::look().sieveGuide == 0x2438bdf8u
           && upic::score_guide_theme::look().zoneSieveGuide == 0x3048e0a0u
           && upic::score_guide_theme::look().zoneTimeGrid == 0x2848e0a0u
           && upic::score_guide_theme::look().userGuide == 0x78ffc857u
           && upic::score_guide_theme::look().snapMarker == 0xfffff1a8u,
           "R5.21 the score canvas's guides are the one the app has always painted");

    check (upic::score_gesture_theme::look().ink == 0xffffffffu
           && upic::score_gesture_theme::look().marqueeFill == 0x30ffffffu
           && upic::score_gesture_theme::look().marqueeBorder == 0xff8ab0ffu,
           "R5.21 the score canvas's gesture is the one the app has always painted");

    check (upic::control_theme::look().slider.background == 0xff4a4a5cu
           && upic::control_theme::look().slider.track == 0xff5ac8fau
           && upic::control_theme::look().slider.thumb == 0xffe6f4ffu
           && upic::control_theme::look().slider.text == 0xfff2f2f7u
           && upic::control_theme::look().slider.outline == 0xff4a4a5cu
           && upic::control_theme::look().buttonFace == 0xff34343fu
           && upic::control_theme::look().knob.bodyTop == 0xff313146u
           && upic::control_theme::look().knob.bodyBottom == 0xff1a1a26u
           && upic::control_theme::look().knob.rim == 0xff3e3e58u
           && upic::control_theme::look().knob.track == 0xff3a3a4cu
           && upic::control_theme::look().knob.pill == 0xff15151fu
           && upic::control_theme::look().knob.pillBorder == 0xff33334au
           && upic::control_theme::look().editor.background == 0xff2a2a32u
           && upic::control_theme::look().editor.text == 0xfff2f2f7u
           && upic::control_theme::look().editor.outline == 0xff5ac8fau
           && upic::control_theme::look().editor.highlight == 0x335ac8fau,
           "R5.23 the controls' look is the one the app has always painted");

    check (upic::text_theme::look().strong == 0xffffffffu
           && upic::text_theme::look().secondary == 0xffc9c9d4u
           && upic::text_theme::look().row == 0xffd0d0d8u
           && upic::text_theme::look().hint == 0xff9a9aa5u
           && upic::text_theme::look().dim == 0xff7a7a86u
           && upic::text_theme::look().muted == 0xff7a7a88u
           && upic::text_theme::look().placeholder == 0xff6a6a76u
           && upic::text_theme::look().onAccent == 0xff000000u
           && upic::text_theme::look().warning == 0xffe0a040u
           && upic::text_theme::look().error == 0xffd08080u
           && upic::text_theme::look().accent == 0xff64d2ffu
           && upic::text_theme::look().status == 0xff9a9aa6u
           && upic::text_theme::look().fieldLabel == 0xffb8b8c2u
           && upic::text_theme::look().labelBackground == 0x00000000u,
           "R5.24 the app's text is the one the app has always painted");

    check (upic::arc_list_theme::look().frame == 0xff24242cu
           && upic::arc_list_theme::look().header == 0xff6a6a76u
           && upic::arc_list_theme::look().selectedRow == 0x30ffffffu
           && upic::arc_list_theme::look().rowTitle == 0xffd6d6e0u
           && upic::arc_list_theme::look().rowTitleSelected == 0xffffffffu
           && upic::arc_list_theme::look().rowColumn == 0xff9a9aa8u
           && upic::arc_list_theme::look().rowColumnSelected == 0xffe8e8f0u
           && upic::arc_list_theme::look().swatchFrame == 0xff000000u
           && upic::arc_list_theme::look().rev.on == 0xff64d2ffu
           && upic::arc_list_theme::look().rev.off == 0xff3a3a46u
           && upic::arc_list_theme::look().rev.frame == 0xff8a8a99u
           && upic::arc_list_theme::look().rev.text == 0xff10101au
           && upic::arc_list_theme::look().mode.face == 0xff23232bu
           && upic::arc_list_theme::look().mode.frame == 0xff4a4a56u
           && upic::arc_list_theme::look().mode.text == 0xffc7d2e0u,
           "R5.25 the arc list's palette is the one the app has always painted");

    // P9: a step is a size, a weight, a family, a line height and a letter
    // spacing. The modern steps keep the platform family (empty), no extra
    // tracking and the font's own leading, except the two editor steps whose
    // leading is their own; their size and weight keep the pixels the
    // editors have always painted.
    {
        auto stepIs = [] (const upic::TypeStep& s, float size, bool bold,
                          float lineHeight = 1.0f)
        {
            const juce::String family = s.family != nullptr
                                      ? juce::String::fromUTF8 (s.family) : juce::String();
            return upic::exactlyEqual (s.size, size) && s.bold == bold && family.isEmpty()
                && upic::exactlyEqual (s.lineHeight, lineHeight) && upic::exactlyEqual (s.letterSpacing, 0.0f);
        };
        const auto& tl = upic::type_theme::look();

        check (stepIs (tl.title, 14.0f, true)
               && stepIs (tl.warningTitle, 15.0f, true)
               && stepIs (tl.warningCaption, 13.0f, false)
               && stepIs (tl.heading, 13.0f, true)
               && stepIs (tl.section, 12.0f, true)
               && stepIs (tl.body, 12.0f, false)
               && stepIs (tl.hint, 12.5f, true)
               && stepIs (tl.small, 11.0f, false)
               && stepIs (tl.smallBold, 11.0f, true)
               && stepIs (tl.caption, 10.0f, false)
               && stepIs (tl.editorHeading, 11.0f, false, 1.25f)
               && stepIs (tl.editorCaption, 10.0f, false, 1.15f)
               && stepIs (tl.scoreLabel, 10.0f, true)
               && stepIs (tl.knobCaption, 10.5f, true)
               && stepIs (tl.columnHeader, 9.5f, true)
               && stepIs (tl.arcTag, 9.0f, true)
               && stepIs (tl.interactive, 15.0f, false)
               && stepIs (tl.primary, 16.0f, false),
               "R5.26 the app's type is the one the app has always painted",
               juce::String (tl.title.size, 1) + " px title, "
                   + juce::String (tl.hint.size, 1) + " px hint");

        bool modernDefaults = true;
        juce::String off;
        const std::vector<upic::TypeStep> all = {
            tl.title, tl.warningTitle, tl.warningCaption, tl.heading, tl.section,
            tl.body, tl.hint, tl.small, tl.smallBold, tl.caption,
            tl.editorHeading, tl.editorCaption, tl.scoreLabel, tl.knobCaption,
            tl.columnHeader, tl.arcTag, tl.interactive, tl.primary };
        for (const auto& s : all)
        {
            const juce::String family = s.family != nullptr
                                      ? juce::String::fromUTF8 (s.family) : juce::String();
            if (! family.isEmpty() || ! upic::exactlyEqual (s.letterSpacing, 0.0f))
            {
                modernDefaults = false;
                off << " " << family << "/" << juce::String (s.letterSpacing, 3);
            }
        }
        check (modernDefaults,
               "P9 the modern type keeps the platform family and no tracking",
               modernDefaults ? juce::String ((int) all.size()) + " steps" : off.trim());

        check (upic::exactlyEqual (tl.editorHeading.size, tl.small.size)
               && tl.editorHeading.bold == tl.small.bold
               && ! upic::exactlyEqual (tl.editorHeading.lineHeight, tl.small.lineHeight)
               && upic::exactlyEqual (tl.editorCaption.size, tl.caption.size)
               && tl.editorCaption.bold == tl.caption.bold
               && ! upic::exactlyEqual (tl.editorCaption.lineHeight, tl.caption.lineHeight),
               "P9 the editors' heading and caption are steps of their own",
               juce::String (tl.editorHeading.lineHeight, 2) + " / "
                 + juce::String (tl.editorCaption.lineHeight, 2) + " leading");
    }

    // --- P8: the colours that were written at the call site -------------------

    check (upic::plot_theme::look().gridLine == 0xff2a2a36u
           && upic::plot_theme::look().curve == 0xff5ac8fau
           && upic::plot_theme::look().curveFaint == 0x805ac8fau
           && upic::plot_theme::look().reference == 0x605ac8fau
           && upic::plot_theme::look().diagonal == 0x506a7a96u
           && upic::plot_theme::look().heading == 0xff8a8a99u
           && upic::plot_theme::look().caption == 0xffc9c9d4u
           && upic::plot_theme::look().captionRange == 0xff7a8aa8u
           && upic::plot_theme::look().captionWarning == 0xffc07830u
           && upic::plot_theme::look().handle == 0xffffd166u
           && upic::plot_theme::look().playhead == 0xffffd060u
           && upic::plot_theme::look().sampleInside == 0xff64d2ffu
           && upic::plot_theme::look().sampleOutside == 0xff2a5a70u
           && upic::plot_theme::look().zeroLine == 0xff2e2e3au
           && upic::plot_theme::look().empty == 0xff808080u,
           "P8 the plots' look is the one the app has always painted",
           juce::String::toHexString (upic::plot_theme::look().curve));

    check (upic::window_theme::look().backdrop == 0xff131720u
           && upic::window_theme::look().splitter == 0xff30d158u
           && upic::window_theme::look().toolbarFill[0] == 0xff161a24u
           && upic::window_theme::look().toolbarFill[1] == 0xff16161eu
           && upic::window_theme::look().toolbarFill[2] == 0xff161f19u
           && upic::window_theme::look().toolbarFill[3] == 0xff1e1622u
           && upic::window_theme::look().toolbarBorder[0] == 0xff2f3a4eu
           && upic::window_theme::look().toolbarBorder[1] == 0xff30303eu
           && upic::window_theme::look().toolbarBorder[2] == 0xff30493au
           && upic::window_theme::look().toolbarBorder[3] == 0xff483048u,
           "P8 the window's look is the one the app has always painted",
           juce::String::toHexString (upic::window_theme::look().backdrop));

    check (upic::sample_theme::look().panelFill == 0xff20202au
           && upic::sample_theme::look().plotFill == 0xff2c2c38u
           && upic::sample_theme::look().cycleBand == 0xff5ac8fau
           && upic::sample_theme::look().trace == 0xff9a9aa5u,
           "P8 the sample panel's look is the one the app has always painted");

    check (upic::workbench_theme::look().backdrop == 0xdd0e0e12u
           && upic::workbench_theme::look().panelFill == 0xff1c1c22u
           && upic::workbench_theme::look().panelBorder == 0xff44444eu
           && upic::workbench_theme::look().canvasFill == 0xff121218u
           && upic::workbench_theme::look().canvasBorder == 0xff3a3a44u
           && upic::workbench_theme::look().gridLine == 0xff50505au
           && upic::workbench_theme::look().rest == 0xff808088u
           && upic::workbench_theme::look().title == 0xffe8e8f0u
           && upic::workbench_theme::look().body == 0xffc8c8d0u
           && upic::workbench_theme::look().placeholder == 0xffa8a8b4u
           && upic::workbench_theme::look().error == 0xffd08080u
           && upic::workbench_theme::series().colours[0] == 0xff8fd0a0u
           && upic::workbench_theme::series().colours[1] == 0xff7fb0d0u
           && upic::workbench_theme::series().colours[2] == 0xffd0b080u
           && upic::workbench_theme::series().colours[3] == 0xffd080b0u
           && upic::workbench_theme::series().colours[4] == 0xffb0d080u
           && upic::workbench_theme::series().colours[5] == 0xffc090d0u,
           "P8 the workbench's look is the one it has always painted",
           juce::String::toHexString (upic::workbench_theme::look().canvasFill));

    // The window's backdrop is the registry's: the app's own door reads the
    // registry, so a theme can change the surface the whole window is
    // painted in.
    check (upic::uiBackground().getARGB() == upic::window_theme::look().backdrop,
           "P8 the window's backdrop is the registry's",
           upic::uiBackground().toDisplayString (true));

    // --- the coincidences: roles that share a value today ---------------------
    // These are facts about the look, not accidents to be tidied away: a
    // theme may want the card's fill and the inspector canvas's fill to
    // differ, and the registry has to be able to say so.

    check (upic::card_theme::look().fill == upic::canvas_theme::look().inspector.fill,
           "R5.21 the card's fill and the inspector canvas's fill are the same colour",
           juce::String::toHexString (upic::card_theme::look().fill));

    check (upic::list_theme::look().fill == upic::canvas_theme::look().overlay.fill,
           "R5.21 the list's fill and the overlay canvas's fill are the same colour",
           juce::String::toHexString (upic::list_theme::look().fill));

    check (upic::list_theme::look().border == upic::card_theme::look().border,
           "R5.21 the list's border and the card's border are the same colour",
           juce::String::toHexString (upic::list_theme::look().border));

    // --- the separations: roles that must stay apart -------------------------

    check (upic::list_theme::look().selectedRow != upic::list_theme::look().fill
           && upic::list_theme::look().selectedRow != upic::list_theme::look().border,
           "R5.21 the selected row is neither the list's surface nor its border",
           juce::String::toHexString (upic::list_theme::look().selectedRow));

    check (upic::canvas_theme::look().overlay.fill != upic::canvas_theme::look().inspector.fill
           && upic::canvas_theme::look().overlay.border != upic::canvas_theme::look().inspector.border,
           "R5.21 the two canvases are different surfaces",
           juce::String::toHexString (upic::canvas_theme::look().overlay.fill) + ", "
               + juce::String::toHexString (upic::canvas_theme::look().inspector.fill));

    check (upic::score_zone_theme::look().fill != upic::score_zone_theme::look().border
           && upic::score_zone_theme::look().border != upic::score_zone_theme::look().borderSelected,
           "R5.21 a zone's fill, its border and its selected border are different colours");

    check (upic::score_grid_theme::look().faintLine != upic::score_grid_theme::look().strongLine
           && upic::score_grid_theme::look().strongLine != upic::score_grid_theme::look().grid,
           "R5.21 the score grid's lines are different colours");

    check (upic::score_chrome_theme::look().playhead != upic::score_chrome_theme::look().workspaceMark
           && upic::score_chrome_theme::look().hint != upic::score_chrome_theme::look().hintSub,
           "R5.21 the score canvas's chrome roles are different colours");

    check (upic::score_gesture_theme::look().marqueeFill != upic::score_gesture_theme::look().marqueeBorder
           && upic::score_gesture_theme::look().marqueeFill != upic::score_gesture_theme::look().ink,
           "R5.21 the marquee's fill, its frame and the gesture's ink are different colours");

    {
        const std::uint32_t guideRoles[] = {
            upic::score_guide_theme::look().sieveGuide,
            upic::score_guide_theme::look().zoneSieveGuide,
            upic::score_guide_theme::look().zoneTimeGrid,
            upic::score_guide_theme::look().userGuide,
            upic::score_guide_theme::look().snapMarker,
            upic::score_guide_theme::look().onionGhost,
            upic::score_guide_theme::look().underlayFrame };
        bool guidesApart = true;
        for (size_t i = 0; i < std::size (guideRoles); ++i)
            for (size_t j = i + 1; j < std::size (guideRoles); ++j)
                guidesApart = guidesApart && guideRoles[i] != guideRoles[j];
        check (guidesApart,
               "D10 the score canvas guide and reference roles are distinct");
    }

    // --- the arcs' colours are the waves' data -------------------------------

    check (upic::paletteColour (0).getARGB() != upic::score_zone_theme::look().fill
           && upic::paletteColour (0).getARGB() != upic::card_theme::look().fill,
           "R5.21 the arcs' colours are the waves' data, not the theme's",
           upic::paletteColour (0).toDisplayString (true));

    // --- the registry, against the app ---------------------------------------

    check (upic::theme_registry::activeId() == upic::theme_registry::ThemeId::modern,
           "R5.21 the registry's active theme is the modern theme");

    check (&upic::theme_registry::active() == &upic::theme_registry::kModern,
           "R5.21 the registry's active theme is the modern theme's table");

    check (&upic::theme_registry::forId (upic::theme_registry::ThemeId::modern)
               == &upic::theme_registry::kModern,
           "R5.21 the registry's lookup gives the modern theme");

    // --- P10: one role vocabulary, a whole style per role ---------------------
    {
        namespace sr = upic::ui_metrics::surface_roles;
        const char* names[] = { sr::card, sr::section, sr::plot, sr::table, sr::header };
        bool namesDistinct = juce::String (sr::property).isNotEmpty();
        for (int i = 0; i < 5; ++i)
            for (int j = i + 1; j < 5; ++j)
                if (juce::String (names[i]) == juce::String (names[j]))
                    namesDistinct = false;
        check (namesDistinct
               && juce::String (sr::card) == "card"
               && juce::String (sr::section) == "section"
               && juce::String (sr::plot) == "plot"
               && juce::String (sr::table) == "table"
               && juce::String (sr::header) == "header",
               "P10 the surface role vocabulary names the five distinct roles",
               juce::String (sr::property));

        auto sameStep = [] (const upic::TypeStep& a, const upic::TypeStep& b)
        {
            const juce::String af = a.family != nullptr ? juce::String::fromUTF8 (a.family) : juce::String();
            const juce::String bf = b.family != nullptr ? juce::String::fromUTF8 (b.family) : juce::String();
            return upic::exactlyEqual (a.size, b.size) && a.bold == b.bold && af == bf
                && upic::exactlyEqual (a.lineHeight, b.lineHeight) && upic::exactlyEqual (a.letterSpacing, b.letterSpacing);
        };

        const auto& surfaces = upic::surface_theme::look();
        struct Entry { const char* role; const upic::SurfaceRoleStyle* style; };
        const Entry entries[] = {
            { sr::card, &surfaces.card },
            { sr::section, &surfaces.section },
            { sr::plot, &surfaces.plot },
            { sr::table, &surfaces.table },
            { sr::header, &surfaces.header }
        };

        bool complete = true;
        bool distinctStyles = true;
        for (const auto& e : entries)
            if (e.style->colour == 0 || e.style->type.size <= 0.0f || e.style->spacing <= 0)
                complete = false;
        for (int i = 0; i < 5; ++i)
            for (int j = i + 1; j < 5; ++j)
                if (entries[i].style->colour == entries[j].style->colour
                    && entries[i].style->spacing == entries[j].style->spacing
                    && sameStep (entries[i].style->type, entries[j].style->type))
                    distinctStyles = false;

        check (complete, "P10 every surface role's style is complete (colour, type and spacing)");
        check (distinctStyles, "P10 the five surface role styles are distinct");

        check (surfaces.card.colour == 0xff1e1e26u
               && sameStep (surfaces.card.type, upic::type_theme::look().title)
               && surfaces.card.spacing == 12,
               "P10 the modern card role carries the card's surface, title step and gap",
               juce::String::toHexString (surfaces.card.colour));

        check (&upic::surface_theme::styleFor (sr::card) == &surfaces.card
               && &upic::surface_theme::styleFor (sr::section) == &surfaces.section
               && &upic::surface_theme::styleFor (sr::plot) == &surfaces.plot
               && &upic::surface_theme::styleFor (sr::table) == &surfaces.table
               && &upic::surface_theme::styleFor (sr::header) == &surfaces.header,
               "P10 the surface role lookup reads each role's style from one table");

        // The representative surfaces claim their roles: a card, a section, a
        // plot, a table and a header. Two surfaces of the same kind may share
        // a role (two cards are both cards); the five kinds never do.
        HintsDrawer hints;
        AudioOverlay audio;
        ClearOverlay clear;
        ToolOptionsPopup toolOptions;
        WaveformEditor wave;
        EnvelopeEditor env;
        LibraryManager table ("amp");
        ArcListPanel arcs;

        check (upic::buttonIcons::hasSurfaceRole (hints, sr::card)
               && upic::buttonIcons::hasSurfaceRole (audio, sr::card)
               && upic::buttonIcons::hasSurfaceRole (clear, sr::card)
               && upic::buttonIcons::hasSurfaceRole (toolOptions, sr::card),
               "P10 the card shells claim the card role");
        check (upic::buttonIcons::hasSurfaceRole (wave, sr::plot)
               && upic::buttonIcons::hasSurfaceRole (env, sr::plot),
               "P10 the plot editors claim the plot role");
        check (upic::buttonIcons::hasSurfaceRole (table, sr::table)
               && upic::buttonIcons::hasSurfaceRole (arcs, sr::table),
               "P10 the asset list and the arc list claim the table role");

        auto mc = std::make_unique<MainComponent> (true);
        mc->setSize (1280, 800);
        juce::Component* sectionSurface = nullptr;
        juce::Component* headerSurface = nullptr;
        std::vector<juce::Component*> all;
        {
            std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
            {
                all.push_back (&c);
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    collect (*c.getChildComponent (i));
            };
            collect (*mc);
        }
        for (auto* c : all)
        {
            if (sectionSurface == nullptr && c->getName().endsWith ("FoldBtn"))
                sectionSurface = c;
            if (headerSurface == nullptr && c->getName() == "midiSectionLab")
                headerSurface = c;
        }

        check (sectionSurface != nullptr
               && upic::buttonIcons::hasSurfaceRole (*sectionSurface, sr::section),
               "P10 a group header claims the section role",
               sectionSurface != nullptr ? sectionSurface->getName() : juce::String ("missing"));
        check (headerSurface != nullptr
               && upic::buttonIcons::hasSurfaceRole (*headerSurface, sr::header),
               "P10 the MIDI settings heading claims the header role",
               headerSurface != nullptr ? headerSurface->getName() : juce::String ("missing"));

        const std::vector<juce::String> claimed = {
            upic::buttonIcons::declaredSurfaceRole (hints),
            sectionSurface != nullptr ? upic::buttonIcons::declaredSurfaceRole (*sectionSurface) : juce::String(),
            upic::buttonIcons::declaredSurfaceRole (wave),
            upic::buttonIcons::declaredSurfaceRole (table),
            headerSurface != nullptr ? upic::buttonIcons::declaredSurfaceRole (*headerSurface) : juce::String()
        };
        bool allNamed = true;
        bool noShared = true;
        for (size_t i = 0; i < claimed.size(); ++i)
        {
            if (claimed[i].isEmpty()) allNamed = false;
            for (size_t j = i + 1; j < claimed.size(); ++j)
                if (claimed[i] == claimed[j]) noShared = false;
        }
        check (allNamed && noShared,
               "P10 no two of the five representative surfaces claim the same role",
               claimed[0] + ", " + claimed[1] + ", " + claimed[2] + ", "
                 + claimed[3] + ", " + claimed[4]);
    }

    // The sixteen doors read the registry: each edge's look is the registry's
    // slice of the active theme, not a copy of it. A copy would drift the
    // moment a second theme arrived.
    const bool doorsReadTheRegistry =
           &upic::card_theme::look()          == &upic::theme_registry::active().card
        && &upic::canvas_theme::look()        == &upic::theme_registry::active().canvas
        && &upic::list_theme::look()          == &upic::theme_registry::active().list
        && &upic::score_grid_theme::look()    == &upic::theme_registry::active().grid
        && &upic::score_zone_theme::look()    == &upic::theme_registry::active().zones
        && &upic::score_chrome_theme::look()  == &upic::theme_registry::active().chrome
        && &upic::score_guide_theme::look()   == &upic::theme_registry::active().guides
        && &upic::score_gesture_theme::look() == &upic::theme_registry::active().gesture
        && &upic::control_theme::look()       == &upic::theme_registry::active().controls
        && &upic::text_theme::look()          == &upic::theme_registry::active().text
        && &upic::arc_list_theme::look()      == &upic::theme_registry::active().arcList
        && &upic::type_theme::look()          == &upic::theme_registry::active().type
        && &upic::plot_theme::look()          == &upic::theme_registry::active().plot
        && &upic::window_theme::look()        == &upic::theme_registry::active().window
        && &upic::sample_theme::look()        == &upic::theme_registry::active().sample
        && &upic::workbench_theme::look()     == &upic::theme_registry::active().workbench
        && &upic::surface_theme::look()       == &upic::theme_registry::active().surfaces;
    check (doorsReadTheRegistry,
           "R5.21 the seventeen doors read the registry's theme");

    // --- P11: a second theme ----------------------------------------------
    {
        namespace tr = upic::theme_registry;
        const tr::ThemeId previousTheme = tr::activeId();

        check (juce::String (tr::themeIdName (tr::ThemeId::modern)) == "modern"
               && juce::String (tr::themeIdName (tr::ThemeId::historical)) == "historical"
               && tr::themeIdFromName ("modern") == tr::ThemeId::modern
               && tr::themeIdFromName ("historical") == tr::ThemeId::historical
               && tr::themeIdFromName ("") == tr::ThemeId::modern
               && tr::themeIdFromName (nullptr) == tr::ThemeId::modern
               && tr::themeIdFromName ("other") == tr::ThemeId::modern,
               "P11 the theme preference names round-trip and default to modern");

        const auto& modern = tr::forId (tr::ThemeId::modern);
        const auto& historical = tr::forId (tr::ThemeId::historical);
        check (&modern == &tr::kModern && &historical == &tr::kHistorical
               && &modern != &historical,
               "P11 the registry holds two distinct theme tables");

        // Both themes carry every role: every colour role has a value (the
        // label's backing may be transparent), every type step has a size and
        // a leading, and every surface role has a colour, a type step and a
        // gap.
        auto complete = [] (const upic::Theme& th)
        {
            bool ok = true;

            ok = ok && th.card.backdrop != 0 && th.card.fill != 0
                 && th.card.border != 0 && th.card.borderWidth > 0.0f
                 && th.card.radius > 0.0f && th.card.borderInset > 0.0f
                 && th.card.title != 0;

            ok = ok && th.canvas.overlay.fill != 0 && th.canvas.overlay.border != 0
                 && th.canvas.inspector.fill != 0 && th.canvas.inspector.border != 0
                 && th.canvas.borderWidth > 0.0f;

            ok = ok && th.list.fill != 0 && th.list.border != 0
                 && th.list.selectedRow != 0 && th.list.borderWidth > 0
                 && th.list.scrollBackground != 0 && th.list.scrollThumb != 0
                 && th.list.scrollTrack != 0;

            ok = ok && th.grid.grid != 0 && th.grid.faintLine != 0
                 && th.grid.strongLine != 0 && th.grid.referenceLine != 0
                 && th.grid.label != 0;

            ok = ok && th.zones.fill != 0 && th.zones.border != 0
                 && th.zones.borderSelected != 0 && th.zones.label != 0;

            ok = ok && th.chrome.playhead != 0 && th.chrome.workspaceMark != 0
                 && th.chrome.scrubGrip != 0 && th.chrome.labelPlate != 0
                 && th.chrome.hint != 0 && th.chrome.hintSub != 0;

            ok = ok && th.guides.sieveGuide != 0 && th.guides.zoneSieveGuide != 0
                 && th.guides.zoneTimeGrid != 0 && th.guides.userGuide != 0
                 && th.guides.snapMarker != 0 && th.guides.onionGhost != 0
                 && th.guides.underlayFrame != 0;

            ok = ok && th.gesture.ink != 0 && th.gesture.marqueeFill != 0
                 && th.gesture.marqueeBorder != 0;

            ok = ok && th.controls.slider.background != 0
                 && th.controls.slider.track != 0 && th.controls.slider.thumb != 0
                 && th.controls.slider.text != 0 && th.controls.slider.outline != 0
                 && th.controls.buttonFace != 0
                 && th.controls.knob.bodyTop != 0 && th.controls.knob.bodyBottom != 0
                 && th.controls.knob.rim != 0 && th.controls.knob.track != 0
                 && th.controls.knob.pill != 0 && th.controls.knob.pillBorder != 0
                 && th.controls.editor.background != 0 && th.controls.editor.text != 0
                 && th.controls.editor.outline != 0 && th.controls.editor.highlight != 0;

            ok = ok && th.text.strong != 0 && th.text.secondary != 0
                 && th.text.row != 0 && th.text.hint != 0 && th.text.dim != 0
                 && th.text.muted != 0 && th.text.placeholder != 0
                 && th.text.onAccent != 0 && th.text.warning != 0
                 && th.text.error != 0 && th.text.accent != 0
                 && th.text.status != 0 && th.text.fieldLabel != 0;

            ok = ok && th.arcList.frame != 0 && th.arcList.header != 0
                 && th.arcList.selectedRow != 0 && th.arcList.rowTitle != 0
                 && th.arcList.rowTitleSelected != 0 && th.arcList.rowColumn != 0
                 && th.arcList.rowColumnSelected != 0 && th.arcList.swatchFrame != 0
                 && th.arcList.rev.on != 0 && th.arcList.rev.off != 0
                 && th.arcList.rev.frame != 0 && th.arcList.rev.text != 0
                 && th.arcList.mode.face != 0 && th.arcList.mode.frame != 0
                 && th.arcList.mode.text != 0;

            const upic::TypeStep* steps[] = {
                &th.type.title, &th.type.warningTitle, &th.type.warningCaption,
                &th.type.heading, &th.type.section, &th.type.body, &th.type.hint,
                &th.type.small, &th.type.smallBold, &th.type.caption,
                &th.type.editorHeading, &th.type.editorCaption,
                &th.type.scoreLabel, &th.type.knobCaption, &th.type.columnHeader,
                &th.type.arcTag, &th.type.interactive, &th.type.primary };
            for (auto* s : steps)
                if (s->size <= 0.0f || s->lineHeight <= 0.0f) ok = false;

            ok = ok && th.plot.gridLine != 0 && th.plot.curve != 0
                 && th.plot.curveFaint != 0 && th.plot.reference != 0
                 && th.plot.diagonal != 0 && th.plot.heading != 0
                 && th.plot.caption != 0 && th.plot.captionRange != 0
                 && th.plot.captionWarning != 0 && th.plot.handle != 0
                 && th.plot.playhead != 0 && th.plot.sampleInside != 0
                 && th.plot.sampleOutside != 0 && th.plot.zeroLine != 0
                 && th.plot.empty != 0;

            ok = ok && th.window.backdrop != 0 && th.window.splitter != 0;
            for (int i = 0; i < 4; ++i)
                if (th.window.toolbarFill[i] == 0 || th.window.toolbarBorder[i] == 0)
                    ok = false;

            ok = ok && th.sample.panelFill != 0 && th.sample.plotFill != 0
                 && th.sample.cycleBand != 0 && th.sample.trace != 0;

            ok = ok && th.workbench.backdrop != 0 && th.workbench.panelFill != 0
                 && th.workbench.panelBorder != 0 && th.workbench.canvasFill != 0
                 && th.workbench.canvasBorder != 0 && th.workbench.gridLine != 0
                 && th.workbench.rest != 0 && th.workbench.title != 0
                 && th.workbench.body != 0 && th.workbench.placeholder != 0
                 && th.workbench.error != 0;
            for (int i = 0; i < 6; ++i)
                if (th.workbench.series.colours[i] == 0) ok = false;

            const upic::SurfaceRoleStyle* surfaces[] = {
                &th.surfaces.card, &th.surfaces.section, &th.surfaces.plot,
                &th.surfaces.table, &th.surfaces.header };
            for (auto* s : surfaces)
                if (s->colour == 0 || s->type.size <= 0.0f
                    || s->type.lineHeight <= 0.0f || s->spacing <= 0)
                    ok = false;

            return ok;
        };

        check (complete (modern) && complete (historical),
               "P11 both themes carry a value for every role");

        auto sameStep = [] (const upic::TypeStep& a, const upic::TypeStep& b)
        {
            const juce::String af = a.family != nullptr ? juce::String::fromUTF8 (a.family) : juce::String();
            const juce::String bf = b.family != nullptr ? juce::String::fromUTF8 (b.family) : juce::String();
            return upic::exactlyEqual (a.size, b.size) && a.bold == b.bold && af == bf
                && upic::exactlyEqual (a.lineHeight, b.lineHeight) && upic::exactlyEqual (a.letterSpacing, b.letterSpacing);
        };
        auto sameType = [&sameStep] (const upic::TypeLook& a, const upic::TypeLook& b)
        {
            return sameStep (a.title, b.title)
                && sameStep (a.warningTitle, b.warningTitle)
                && sameStep (a.warningCaption, b.warningCaption)
                && sameStep (a.heading, b.heading)
                && sameStep (a.section, b.section)
                && sameStep (a.body, b.body)
                && sameStep (a.hint, b.hint)
                && sameStep (a.small, b.small)
                && sameStep (a.smallBold, b.smallBold)
                && sameStep (a.caption, b.caption)
                && sameStep (a.editorHeading, b.editorHeading)
                && sameStep (a.editorCaption, b.editorCaption)
                && sameStep (a.scoreLabel, b.scoreLabel)
                && sameStep (a.knobCaption, b.knobCaption)
                && sameStep (a.columnHeader, b.columnHeader)
                && sameStep (a.arcTag, b.arcTag)
                && sameStep (a.interactive, b.interactive)
                && sameStep (a.primary, b.primary);
        };
        auto sameSurface = [&sameStep] (const upic::SurfaceRoleStyle& a,
                                        const upic::SurfaceRoleStyle& b)
        {
            return a.colour == b.colour && a.spacing == b.spacing
                && sameStep (a.type, b.type);
        };

        // Every role has two values: the historical theme differs from the
        // modern one in each of the seventeen looks (a theme can only be a
        // second value set if every role has two).
        bool everyRoleDiffers = true;
        juce::String sameRoles;
        auto noteSame = [&] (bool differs, const char* role)
        {
            if (! differs)
            {
                everyRoleDiffers = false;
                sameRoles << " " << role;
            }
        };

        noteSame (modern.card.backdrop != historical.card.backdrop
                  || modern.card.fill != historical.card.fill
                  || modern.card.border != historical.card.border
                  || ! upic::exactlyEqual (modern.card.borderWidth, historical.card.borderWidth)
                  || ! upic::exactlyEqual (modern.card.radius, historical.card.radius)
                  || ! upic::exactlyEqual (modern.card.borderInset, historical.card.borderInset)
                  || modern.card.title != historical.card.title, "card");
        noteSame (modern.canvas.overlay.fill != historical.canvas.overlay.fill
                  || modern.canvas.overlay.border != historical.canvas.overlay.border
                  || modern.canvas.inspector.fill != historical.canvas.inspector.fill
                  || modern.canvas.inspector.border != historical.canvas.inspector.border
                  || ! upic::exactlyEqual (modern.canvas.borderWidth, historical.canvas.borderWidth), "canvas");
        noteSame (modern.list.fill != historical.list.fill
                  || modern.list.border != historical.list.border
                  || modern.list.selectedRow != historical.list.selectedRow
                  || modern.list.borderWidth != historical.list.borderWidth
                  || modern.list.scrollBackground != historical.list.scrollBackground
                  || modern.list.scrollThumb != historical.list.scrollThumb
                  || modern.list.scrollTrack != historical.list.scrollTrack, "list");
        noteSame (modern.grid.grid != historical.grid.grid
                  || modern.grid.faintLine != historical.grid.faintLine
                  || modern.grid.strongLine != historical.grid.strongLine
                  || modern.grid.referenceLine != historical.grid.referenceLine
                  || modern.grid.label != historical.grid.label, "grid");
        noteSame (modern.zones.fill != historical.zones.fill
                  || modern.zones.border != historical.zones.border
                  || modern.zones.borderSelected != historical.zones.borderSelected
                  || modern.zones.label != historical.zones.label, "zones");
        noteSame (modern.chrome.playhead != historical.chrome.playhead
                  || modern.chrome.workspaceMark != historical.chrome.workspaceMark
                  || modern.chrome.scrubGrip != historical.chrome.scrubGrip
                  || modern.chrome.labelPlate != historical.chrome.labelPlate
                  || modern.chrome.hint != historical.chrome.hint
                  || modern.chrome.hintSub != historical.chrome.hintSub, "chrome");
        noteSame (modern.guides.sieveGuide != historical.guides.sieveGuide
                  || modern.guides.zoneSieveGuide != historical.guides.zoneSieveGuide
                  || modern.guides.zoneTimeGrid != historical.guides.zoneTimeGrid
                  || modern.guides.userGuide != historical.guides.userGuide
                  || modern.guides.snapMarker != historical.guides.snapMarker
                  || modern.guides.onionGhost != historical.guides.onionGhost
                  || modern.guides.underlayFrame != historical.guides.underlayFrame, "guides");
        noteSame (modern.gesture.ink != historical.gesture.ink
                  || modern.gesture.marqueeFill != historical.gesture.marqueeFill
                  || modern.gesture.marqueeBorder != historical.gesture.marqueeBorder, "gesture");
        noteSame (modern.controls.slider.background != historical.controls.slider.background
                  || modern.controls.slider.track != historical.controls.slider.track
                  || modern.controls.slider.thumb != historical.controls.slider.thumb
                  || modern.controls.slider.text != historical.controls.slider.text
                  || modern.controls.slider.outline != historical.controls.slider.outline
                  || modern.controls.buttonFace != historical.controls.buttonFace
                  || modern.controls.knob.bodyTop != historical.controls.knob.bodyTop
                  || modern.controls.knob.bodyBottom != historical.controls.knob.bodyBottom
                  || modern.controls.knob.rim != historical.controls.knob.rim
                  || modern.controls.knob.track != historical.controls.knob.track
                  || modern.controls.knob.pill != historical.controls.knob.pill
                  || modern.controls.knob.pillBorder != historical.controls.knob.pillBorder
                  || modern.controls.editor.background != historical.controls.editor.background
                  || modern.controls.editor.text != historical.controls.editor.text
                  || modern.controls.editor.outline != historical.controls.editor.outline
                  || modern.controls.editor.highlight != historical.controls.editor.highlight,
                  "controls");
        noteSame (modern.text.strong != historical.text.strong
                  || modern.text.secondary != historical.text.secondary
                  || modern.text.row != historical.text.row
                  || modern.text.hint != historical.text.hint
                  || modern.text.dim != historical.text.dim
                  || modern.text.muted != historical.text.muted
                  || modern.text.placeholder != historical.text.placeholder
                  || modern.text.onAccent != historical.text.onAccent
                  || modern.text.warning != historical.text.warning
                  || modern.text.error != historical.text.error
                  || modern.text.accent != historical.text.accent
                  || modern.text.status != historical.text.status
                  || modern.text.fieldLabel != historical.text.fieldLabel
                  || modern.text.labelBackground != historical.text.labelBackground, "text");
        noteSame (modern.arcList.frame != historical.arcList.frame
                  || modern.arcList.header != historical.arcList.header
                  || modern.arcList.selectedRow != historical.arcList.selectedRow
                  || modern.arcList.rowTitle != historical.arcList.rowTitle
                  || modern.arcList.rowTitleSelected != historical.arcList.rowTitleSelected
                  || modern.arcList.rowColumn != historical.arcList.rowColumn
                  || modern.arcList.rowColumnSelected != historical.arcList.rowColumnSelected
                  || modern.arcList.swatchFrame != historical.arcList.swatchFrame
                  || modern.arcList.rev.on != historical.arcList.rev.on
                  || modern.arcList.rev.off != historical.arcList.rev.off
                  || modern.arcList.rev.frame != historical.arcList.rev.frame
                  || modern.arcList.rev.text != historical.arcList.rev.text
                  || modern.arcList.mode.face != historical.arcList.mode.face
                  || modern.arcList.mode.frame != historical.arcList.mode.frame
                  || modern.arcList.mode.text != historical.arcList.mode.text, "arcList");
        noteSame (! sameType (modern.type, historical.type), "type");
        noteSame (modern.plot.gridLine != historical.plot.gridLine
                  || modern.plot.curve != historical.plot.curve
                  || modern.plot.curveFaint != historical.plot.curveFaint
                  || modern.plot.reference != historical.plot.reference
                  || modern.plot.diagonal != historical.plot.diagonal
                  || modern.plot.heading != historical.plot.heading
                  || modern.plot.caption != historical.plot.caption
                  || modern.plot.captionRange != historical.plot.captionRange
                  || modern.plot.captionWarning != historical.plot.captionWarning
                  || modern.plot.handle != historical.plot.handle
                  || modern.plot.playhead != historical.plot.playhead
                  || modern.plot.sampleInside != historical.plot.sampleInside
                  || modern.plot.sampleOutside != historical.plot.sampleOutside
                  || modern.plot.zeroLine != historical.plot.zeroLine
                  || modern.plot.empty != historical.plot.empty, "plot");
        {
            bool windowDiffers = modern.window.backdrop != historical.window.backdrop
                              || modern.window.splitter != historical.window.splitter;
            for (int i = 0; i < 4; ++i)
                if (modern.window.toolbarFill[i] != historical.window.toolbarFill[i]
                    || modern.window.toolbarBorder[i] != historical.window.toolbarBorder[i])
                    windowDiffers = true;
            noteSame (windowDiffers, "window");
        }
        noteSame (modern.sample.panelFill != historical.sample.panelFill
                  || modern.sample.plotFill != historical.sample.plotFill
                  || modern.sample.cycleBand != historical.sample.cycleBand
                  || modern.sample.trace != historical.sample.trace, "sample");
        {
            bool workbenchDiffers =
                   modern.workbench.backdrop != historical.workbench.backdrop
                || modern.workbench.panelFill != historical.workbench.panelFill
                || modern.workbench.panelBorder != historical.workbench.panelBorder
                || modern.workbench.canvasFill != historical.workbench.canvasFill
                || modern.workbench.canvasBorder != historical.workbench.canvasBorder
                || modern.workbench.gridLine != historical.workbench.gridLine
                || modern.workbench.rest != historical.workbench.rest
                || modern.workbench.title != historical.workbench.title
                || modern.workbench.body != historical.workbench.body
                || modern.workbench.placeholder != historical.workbench.placeholder
                || modern.workbench.error != historical.workbench.error;
            for (int i = 0; i < 6; ++i)
                if (modern.workbench.series.colours[i]
                    != historical.workbench.series.colours[i])
                    workbenchDiffers = true;
            noteSame (workbenchDiffers, "workbench");
        }
        noteSame (! sameSurface (modern.surfaces.card, historical.surfaces.card)
                  || ! sameSurface (modern.surfaces.section, historical.surfaces.section)
                  || ! sameSurface (modern.surfaces.plot, historical.surfaces.plot)
                  || ! sameSurface (modern.surfaces.table, historical.surfaces.table)
                  || ! sameSurface (modern.surfaces.header, historical.surfaces.header),
                  "surfaces");

        check (everyRoleDiffers,
               "P11 the historical theme differs from the modern one in every role",
               everyRoleDiffers ? juce::String ("17 roles") : sameRoles.trim());

        // The historical type names its family on every step, so the type
        // scale's P9 fields are exercised by a second value set.
        {
            const upic::TypeLook& tl = historical.type;
            const upic::TypeStep* steps[] = {
                &tl.title, &tl.warningTitle, &tl.warningCaption, &tl.heading,
                &tl.section, &tl.body, &tl.hint, &tl.small, &tl.smallBold,
                &tl.caption, &tl.editorHeading, &tl.editorCaption, &tl.scoreLabel,
                &tl.knobCaption, &tl.columnHeader, &tl.arcTag, &tl.interactive,
                &tl.primary };
            bool named = true;
            for (auto* s : steps)
                if (s->family == nullptr || s->family[0] == '\0'
                    || upic::exactlyEqual (s->letterSpacing, 0.0f) || s->lineHeight <= 1.0f)
                    named = false;
            check (named,
                   "P11 the historical type names its family, leading and tracking");
        }

        // --- switching themes is view state only --------------------------
        //
        // Two fresh components play the same piece for the same eight blocks:
        // the first switches to the historical theme after its fourth block,
        // the second renders all eight in the modern theme. The document, the
        // model, the undo history and the audio must be identical.
        auto renderInto = [] (MainComponent& m, int blocks, std::vector<float>* dst)
        {
            juce::AudioBuffer<float> out (2, 512);
            juce::AudioSourceChannelInfo info (&out, 0, out.getNumSamples());
            for (int b = 0; b < blocks; ++b)
            {
                out.clear();
                m.getNextAudioBlock (info);
                if (dst != nullptr)
                    for (int c = 0; c < out.getNumChannels(); ++c)
                        for (int i = 0; i < out.getNumSamples(); ++i)
                            dst->push_back (out.getSample (c, i));
            }
        };
        const juce::String piece =
            "{\"master\":1,\"pages\":[{\"duration\":4,\"nextArcId\":2,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":4,\"f\":440}]}]}]}";

        {
            tr::setTheme (tr::ThemeId::modern);
            auto mc = std::make_unique<MainComponent> (true);
            mc->setSize (1280, 800);
            check (mc->loadFromVar (juce::JSON::parse (piece)),
                   "P11 the switching check's piece loads");
            mc->prepareToPlay (512, 44100.0);
            renderInto (*mc, 1, nullptr);       // absorb the load
            SelfTestAccess::clickPlay (*mc);

            std::vector<float> switchedAudio;
            renderInto (*mc, 4, &switchedAudio);

            const auto pieceBefore = juce::JSON::toString (mc->pieceToVar());
            const int undoBefore = mc->undoDepth();
            const auto revisionBefore = SelfTestAccess::document (*mc).revision();
            const auto epochBefore = SelfTestAccess::document (*mc).epoch();
            const int publishBefore = mc->modelSnapshotPublishCount();
            const auto lastEpochBefore = SelfTestAccess::snapshotPublisher (*mc).lastEpoch();
            const bool playingBefore = SelfTestAccess::transportState (*mc)
                                       == MainComponent::TransportState::playing;

            mc->selectTheme (tr::ThemeId::historical);

            const bool switched =
                tr::activeId() == tr::ThemeId::historical
                && &tr::active() == &tr::kHistorical
                && &upic::card_theme::look() == &tr::kHistorical.card
                && &upic::canvas_theme::look() == &tr::kHistorical.canvas
                && &upic::text_theme::look() == &tr::kHistorical.text
                && &upic::type_theme::look() == &tr::kHistorical.type
                && &upic::surface_theme::look() == &tr::kHistorical.surfaces
                && mc->currentThemeChoice() == tr::ThemeId::historical;
            check (switched,
                   "P11 choosing the historical theme moves the registry and its doors");

            const bool stateKept =
                juce::JSON::toString (mc->pieceToVar()) == pieceBefore
                && mc->undoDepth() == undoBefore
                && SelfTestAccess::document (*mc).revision() == revisionBefore
                && SelfTestAccess::document (*mc).epoch() == epochBefore
                && mc->modelSnapshotPublishCount() == publishBefore
                && SelfTestAccess::snapshotPublisher (*mc).lastEpoch() == lastEpochBefore
                && SelfTestAccess::transportState (*mc)
                       == MainComponent::TransportState::playing
                && playingBefore;
            check (stateKept,
                   "P11 switching themes leaves the document, the model and the undo history untouched",
                   juce::String (undoBefore) + " undo steps, revision "
                     + juce::String ((int) revisionBefore));

            renderInto (*mc, 4, &switchedAudio);

            // The modern control: the same piece and the same eight blocks
            // without a theme switch.
            tr::setTheme (tr::ThemeId::modern);
            auto control = std::make_unique<MainComponent> (true);
            control->setSize (1280, 800);
            const bool controlLoaded = control->loadFromVar (juce::JSON::parse (piece));
            control->prepareToPlay (512, 44100.0);
            renderInto (*control, 1, nullptr);
            SelfTestAccess::clickPlay (*control);
            std::vector<float> modernAudio;
            renderInto (*control, 8, &modernAudio);

            float peak = 0.0f;
            for (float v : switchedAudio) peak = juce::jmax (peak, std::abs (v));
            check (controlLoaded && peak > 0.001f
                   && switchedAudio.size() == modernAudio.size()
                   && switchedAudio == modernAudio,
                   "P11 switching to the historical theme does not change the audio",
                   juce::String (peak, 4) + " peak, "
                     + juce::String ((int) switchedAudio.size()) + " samples");
        }

        // Restore the theme this suite found, and check the doors follow it
        // back to the modern table.
        tr::setTheme (previousTheme);
        check (tr::activeId() == previousTheme
               && &tr::active() == &tr::forId (previousTheme)
               && &upic::surface_theme::look() == &tr::forId (previousTheme).surfaces,
               "P11 the theme checks leave the active theme as they found it");
    }
}
