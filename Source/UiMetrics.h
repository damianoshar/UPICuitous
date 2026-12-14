/*
    UPICuitous - the UI's design-unit metrics (P2, P4).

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
}
