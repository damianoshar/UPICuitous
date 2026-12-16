#include <JuceHeader.h>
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
#include "../ThemeRegistry.h"
#include "../UpicTheme.h"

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
           && upic::card_theme::look().borderWidth == 1.0f
           && upic::card_theme::look().radius == 6.0f
           && upic::card_theme::look().borderInset == 0.5f
           && upic::card_theme::look().title == 0xffc8c8d0u,
           "R5.21 the card's look is the one the app has always painted",
           juce::String (upic::card_theme::look().radius) + " px radius");

    check (upic::canvas_theme::look().overlay.fill == 0xff14141au
           && upic::canvas_theme::look().overlay.border == 0xff3a4a6au
           && upic::canvas_theme::look().inspector.fill == 0xff1e1e26u
           && upic::canvas_theme::look().inspector.border == 0xff34343fu
           && upic::canvas_theme::look().borderWidth == 1.0f,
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
           && upic::score_guide_theme::look().zoneTimeGrid == 0x2848e0a0u,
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

    check (upic::type_theme::look().title.size == 14.0f
           && upic::type_theme::look().title.bold
           && upic::type_theme::look().warningTitle.size == 15.0f
           && upic::type_theme::look().warningTitle.bold
           && upic::type_theme::look().warningCaption.size == 13.0f
           && ! upic::type_theme::look().warningCaption.bold
           && upic::type_theme::look().heading.size == 13.0f
           && upic::type_theme::look().heading.bold
           && upic::type_theme::look().section.size == 12.0f
           && upic::type_theme::look().section.bold
           && upic::type_theme::look().body.size == 12.0f
           && ! upic::type_theme::look().body.bold
           && upic::type_theme::look().hint.size == 12.5f
           && upic::type_theme::look().hint.bold
           && upic::type_theme::look().small.size == 11.0f
           && ! upic::type_theme::look().small.bold
           && upic::type_theme::look().smallBold.size == 11.0f
           && upic::type_theme::look().smallBold.bold
           && upic::type_theme::look().caption.size == 10.0f
           && ! upic::type_theme::look().caption.bold
           && upic::type_theme::look().scoreLabel.size == 10.0f
           && upic::type_theme::look().scoreLabel.bold
           && upic::type_theme::look().knobCaption.size == 10.5f
           && upic::type_theme::look().knobCaption.bold
           && upic::type_theme::look().columnHeader.size == 9.5f
           && upic::type_theme::look().columnHeader.bold
           && upic::type_theme::look().arcTag.size == 9.0f
           && upic::type_theme::look().arcTag.bold
           && upic::type_theme::look().interactive.size == 15.0f
           && ! upic::type_theme::look().interactive.bold
           && upic::type_theme::look().primary.size == 16.0f
           && ! upic::type_theme::look().primary.bold,
           "R5.26 the app's type is the one the app has always painted",
           juce::String (upic::type_theme::look().title.size, 1) + " px title, "
               + juce::String (upic::type_theme::look().hint.size, 1) + " px hint");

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

    check (upic::score_guide_theme::look().sieveGuide != upic::score_guide_theme::look().zoneSieveGuide
           && upic::score_guide_theme::look().zoneSieveGuide != upic::score_guide_theme::look().zoneTimeGrid,
           "R5.21 the score canvas's three guides are different colours");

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
        && &upic::workbench_theme::look()     == &upic::theme_registry::active().workbench;
    check (doorsReadTheRegistry,
           "R5.21 the sixteen doors read the registry's theme");
}
