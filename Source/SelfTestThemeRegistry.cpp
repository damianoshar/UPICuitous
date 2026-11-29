#include <JuceHeader.h>
#include "SelfTest.h"
#include "CardTheme.h"
#include "CanvasTheme.h"
#include "ListTheme.h"
#include "ScoreGridTheme.h"
#include "ScoreZoneTheme.h"
#include "ScoreChromeTheme.h"
#include "ScoreGuideTheme.h"
#include "ScoreGestureTheme.h"
#include "UpicTheme.h"

//==============================================================================
// R5.21 (the review's R055 and R056): the theme registry.
//
// The app's look is written down in nine places: the card's frame, the two
// canvases, the lists, the score's grid, the sieve zones, the score canvas's
// chrome, its guides and its gesture. Each of those is a named role, and
// each role has one value - but there is no single place that holds them.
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

    check (upic::card_theme::kBackdrop == 0xcc000000u
           && upic::card_theme::kFill == 0xff1e1e26u
           && upic::card_theme::kBorder == 0xff34343fu
           && upic::card_theme::kBorderWidth == 1.0f
           && upic::card_theme::kRadius == 6.0f
           && upic::card_theme::kBorderInset == 0.5f,
           "R5.21 the card's look is the one the app has always painted",
           juce::String (upic::card_theme::kRadius) + " px radius");

    check (upic::canvas_theme::kOverlay.fill == 0xff14141au
           && upic::canvas_theme::kOverlay.border == 0xff3a4a6au
           && upic::canvas_theme::kInspector.fill == 0xff1e1e26u
           && upic::canvas_theme::kInspector.border == 0xff34343fu
           && upic::canvas_theme::kBorderWidth == 1.0f,
           "R5.21 the canvases' look is the one the app has always painted",
           juce::String (upic::canvas_theme::kBorderWidth) + " px border");

    check (upic::list_theme::kFill == 0xff14141au
           && upic::list_theme::kBorder == 0xff34343fu
           && upic::list_theme::kSelectedRow == 0xff2c3e58u
           && upic::list_theme::kBorderWidth == 1,
           "R5.21 the lists' look is the one the app has always painted",
           juce::String (upic::list_theme::kBorderWidth) + " px border");

    check (upic::score_grid_theme::kGrid == 0xff2a2a35u
           && upic::score_grid_theme::kFaintLine == 0xff26262fu
           && upic::score_grid_theme::kStrongLine == 0xff3a3a4du
           && upic::score_grid_theme::kReferenceLine == 0xffff9f0au
           && upic::score_grid_theme::kLabel == 0xff8a8a99u,
           "R5.21 the score grid's look is the one the app has always painted");

    check (upic::score_zone_theme::kFill == 0x2a5ac8fau
           && upic::score_zone_theme::kBorder == 0x805ac8fau
           && upic::score_zone_theme::kBorderSelected == 0xff8ad4ffu
           && upic::score_zone_theme::kLabel == 0xffb8e0ffu,
           "R5.21 the sieve zones' look is the one the app has always painted");

    check (upic::score_chrome_theme::kPlayhead == 0xffff375fu
           && upic::score_chrome_theme::kWorkspaceMark == 0xff30d158u
           && upic::score_chrome_theme::kScrubGrip == 0x5042506au
           && upic::score_chrome_theme::kLabelPlate == 0xcc0e0e14u
           && upic::score_chrome_theme::kHint == 0xff9a9aa5u
           && upic::score_chrome_theme::kHintSub == 0xff6f7080u,
           "R5.21 the score canvas's chrome is the one the app has always painted");

    check (upic::score_guide_theme::kSieveGuide == 0x2438bdf8u
           && upic::score_guide_theme::kZoneSieveGuide == 0x3048e0a0u
           && upic::score_guide_theme::kZoneTimeGrid == 0x2848e0a0u,
           "R5.21 the score canvas's guides are the one the app has always painted");

    check (upic::score_gesture_theme::kInk == 0xffffffffu
           && upic::score_gesture_theme::kMarqueeFill == 0x30ffffffu
           && upic::score_gesture_theme::kMarqueeBorder == 0xff8ab0ffu,
           "R5.21 the score canvas's gesture is the one the app has always painted");

    // --- the coincidences: roles that share a value today ---------------------
    // These are facts about the look, not accidents to be tidied away: a
    // theme may want the card's fill and the inspector canvas's fill to
    // differ, and the registry has to be able to say so.

    check (upic::card_theme::kFill == upic::canvas_theme::kInspector.fill,
           "R5.21 the card's fill and the inspector canvas's fill are the same colour",
           juce::String::toHexString (upic::card_theme::kFill));

    check (upic::list_theme::kFill == upic::canvas_theme::kOverlay.fill,
           "R5.21 the list's fill and the overlay canvas's fill are the same colour",
           juce::String::toHexString (upic::list_theme::kFill));

    check (upic::list_theme::kBorder == upic::card_theme::kBorder,
           "R5.21 the list's border and the card's border are the same colour",
           juce::String::toHexString (upic::list_theme::kBorder));

    // --- the separations: roles that must stay apart -------------------------

    check (upic::list_theme::kSelectedRow != upic::list_theme::kFill
           && upic::list_theme::kSelectedRow != upic::list_theme::kBorder,
           "R5.21 the selected row is neither the list's surface nor its border",
           juce::String::toHexString (upic::list_theme::kSelectedRow));

    check (upic::canvas_theme::kOverlay.fill != upic::canvas_theme::kInspector.fill
           && upic::canvas_theme::kOverlay.border != upic::canvas_theme::kInspector.border,
           "R5.21 the two canvases are different surfaces",
           juce::String::toHexString (upic::canvas_theme::kOverlay.fill) + ", "
               + juce::String::toHexString (upic::canvas_theme::kInspector.fill));

    check (upic::score_zone_theme::kFill != upic::score_zone_theme::kBorder
           && upic::score_zone_theme::kBorder != upic::score_zone_theme::kBorderSelected,
           "R5.21 a zone's fill, its border and its selected border are different colours");

    check (upic::score_grid_theme::kFaintLine != upic::score_grid_theme::kStrongLine
           && upic::score_grid_theme::kStrongLine != upic::score_grid_theme::kGrid,
           "R5.21 the score grid's lines are different colours");

    check (upic::score_chrome_theme::kPlayhead != upic::score_chrome_theme::kWorkspaceMark
           && upic::score_chrome_theme::kHint != upic::score_chrome_theme::kHintSub,
           "R5.21 the score canvas's chrome roles are different colours");

    check (upic::score_gesture_theme::kMarqueeFill != upic::score_gesture_theme::kMarqueeBorder
           && upic::score_gesture_theme::kMarqueeFill != upic::score_gesture_theme::kInk,
           "R5.21 the marquee's fill, its frame and the gesture's ink are different colours");

    check (upic::score_guide_theme::kSieveGuide != upic::score_guide_theme::kZoneSieveGuide
           && upic::score_guide_theme::kZoneSieveGuide != upic::score_guide_theme::kZoneTimeGrid,
           "R5.21 the score canvas's three guides are different colours");

    // --- the arcs' colours are the waves' data -------------------------------

    check (upic::paletteColour (0).getARGB() != upic::score_zone_theme::kFill
           && upic::paletteColour (0).getARGB() != upic::card_theme::kFill,
           "R5.21 the arcs' colours are the waves' data, not the theme's",
           upic::paletteColour (0).toDisplayString (true));
}
