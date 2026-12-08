#include <JuceHeader.h>
#include "SelfTest.h"
#include "../ListTheme.h"
#include "../AmpTableEditor.h"
#include "../ChannelPanel.h"
#include "../GroupPanel.h"

//==============================================================================
// R5.15 (the review's R055): the lists' look.
//
// The three list-based cards draw the same list: a surface, a one-pixel
// border and a selected row. The amplitude tables' bank, the mixer's channel
// list and the arc-group panel's list all paint
//
//     g.setColour (juce::Colour (0xff14141a));
//     g.fillRect (list);
//     g.setColour (juce::Colour (0xff34343f));
//     g.drawRect (list, 1);
//     ...
//     if (i == sel)
//     {
//         g.setColour (juce::Colour (0xff2c3e58));
//         g.fillRect (row);
//     }
//
// This suite is the look's contract. It paints each shell off-screen and
// reads three pixels: the list's surface below the last row, the list's
// border at its top-left corner, and the selected row's fill at its right
// edge - away from the chip and the text. No window, no device and no
// message loop are needed.
//
// The values are the ones the lists have always painted. The move adds the
// checks that the theme holds them and that each list paints the theme's
// role.
//==============================================================================

namespace
{
    template <typename Shell>
    juce::Image render (Shell& shell)
    {
        juce::Image img (juce::Image::ARGB, shell.getWidth(), shell.getHeight(), true);
        juce::Graphics g (img);
        shell.paint (g);
        return img;
    }

    juce::Colour at (const juce::Image& img, int x, int y)
    {
        if (x < 0 || y < 0 || x >= img.getWidth() || y >= img.getHeight())
            return {};
        return img.getPixelAt (x, y);
    }

    // The list's surface: below the last full row, right of the text.
    juce::Colour surfaceOf (const juce::Image& img, const juce::Rectangle<int>& list)
    {
        return at (img, list.getRight() - 6, list.getBottom() - 4);
    }

    // The list's border: the top-left pixel of the one-pixel frame.
    juce::Colour borderOf (const juce::Image& img, const juce::Rectangle<int>& list)
    {
        return at (img, list.getX(), list.getY());
    }

    // The selected row's fill: the first row, at its right edge - past the
    // text, which is left-justified.
    juce::Colour selectedRowOf (const juce::Image& img, const juce::Rectangle<int>& list)
    {
        return at (img, list.getRight() - 6, list.getY() + 12);
    }
}

void upic::runListThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // The look the lists paint today: the surface, the border and the
    // selected row.
    const juce::Colour listFill (0xff14141a);
    const juce::Colour listBorder (0xff34343f);
    const juce::Colour listSelected (0xff2c3e58);

    auto checkThemed = [&] (const juce::String& name, const juce::Image& img,
                            const juce::Rectangle<int>& list)
    {
        const auto surface = surfaceOf (img, list);
        const auto border = borderOf (img, list);
        const auto selected = selectedRowOf (img, list);
        check (surface == juce::Colour (upic::list_theme::look().fill),
               "R5.15 the theme's surface is " + name + "'s surface",
               surface.toDisplayString (true));
        check (border == juce::Colour (upic::list_theme::look().border),
               "R5.15 the theme's border is " + name + "'s border",
               border.toDisplayString (true));
        check (selected == juce::Colour (upic::list_theme::look().selectedRow),
               "R5.15 the theme's selected row is " + name + "'s selected row",
               selected.toDisplayString (true));
    };

    juce::Colour ampFill, ampBorder, ampSelected;
    juce::Colour chFill, chBorder, chSelected;
    juce::Colour gpFill, gpBorder, gpSelected;

    // --- the amplitude tables' bank -----------------------------------------
    {
        AmpTableEditor ed;
        std::vector<upic::Envelope> bank (3);
        for (auto& e : bank)
        {
            e.name = "R5.15";
            e.points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        }
        ed.setBank (bank, std::vector<int> (3, 0), 0);
        ed.setBounds (0, 0, 1280, 800);
        const auto img = render (ed);
        const auto list = ed.listRect();
        ampFill = surfaceOf (img, list);
        ampBorder = borderOf (img, list);
        ampSelected = selectedRowOf (img, list);
        check (ampFill == listFill,
               "R5.15 the amplitude tables' list paints the list surface",
               ampFill.toDisplayString (true));
        check (ampBorder == listBorder,
               "R5.15 the amplitude tables' list paints the list border",
               ampBorder.toDisplayString (true));
        check (ampSelected == listSelected,
               "R5.15 the amplitude tables' list paints the selected row",
               ampSelected.toDisplayString (true));
        checkThemed ("the amplitude tables", img, list);
    }

    // --- the mixer's channel list -------------------------------------------
    {
        ChannelPanel ch;
        std::vector<upic::Channel> bank (3);
        for (auto& c : bank)
        {
            c.name = "R5.15";
            c.envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        }
        ch.setChannels (bank, 0);
        ch.setBounds (0, 0, 1280, 800);
        const auto img = render (ch);
        const auto list = ch.listRect();
        chFill = surfaceOf (img, list);
        chBorder = borderOf (img, list);
        chSelected = selectedRowOf (img, list);
        check (chFill == listFill,
               "R5.15 the mixer's list paints the list surface",
               chFill.toDisplayString (true));
        check (chBorder == listBorder,
               "R5.15 the mixer's list paints the list border",
               chBorder.toDisplayString (true));
        check (chSelected == listSelected,
               "R5.15 the mixer's list paints the selected row",
               chSelected.toDisplayString (true));
        checkThemed ("the mixer", img, list);
    }

    // --- the arc-group panel's list -----------------------------------------
    {
        GroupPanel gp;
        std::vector<upic::ArcGroup> groups (3);
        for (auto& g : groups)
        {
            g.name = "R5.15";
            g.colour = juce::Colour (0xff5ac8fa);
        }
        const std::vector<GroupPanel::BankItem> none;
        gp.setBank (groups, { 0, 0, 0 }, none, none, none, none, 0);
        gp.setBounds (0, 0, 1280, 800);
        const auto img = render (gp);
        const auto list = gp.listRect();
        gpFill = surfaceOf (img, list);
        gpBorder = borderOf (img, list);
        gpSelected = selectedRowOf (img, list);
        check (gpFill == listFill,
               "R5.15 the group panel's list paints the list surface",
               gpFill.toDisplayString (true));
        check (gpBorder == listBorder,
               "R5.15 the group panel's list paints the list border",
               gpBorder.toDisplayString (true));
        check (gpSelected == listSelected,
               "R5.15 the group panel's list paints the selected row",
               gpSelected.toDisplayString (true));
        checkThemed ("the group panel", img, list);
    }

    // --- one look ------------------------------------------------------------
    check (ampFill == chFill && chFill == gpFill,
           "R5.15 the three lists paint the same surface",
           ampFill.toDisplayString (true) + ", " + chFill.toDisplayString (true)
               + ", " + gpFill.toDisplayString (true));
    check (ampBorder == chBorder && chBorder == gpBorder,
           "R5.15 the three lists paint the same border",
           ampBorder.toDisplayString (true) + ", " + chBorder.toDisplayString (true)
               + ", " + gpBorder.toDisplayString (true));
    check (ampSelected == chSelected && chSelected == gpSelected,
           "R5.15 the three lists paint the same selected row",
           ampSelected.toDisplayString (true) + ", " + chSelected.toDisplayString (true)
               + ", " + gpSelected.toDisplayString (true));

    // The selected row is a third colour: not the surface and not the frame.
    check (ampSelected != ampFill && ampSelected != ampBorder,
           "R5.15 the selected row is not the list's surface or border",
           ampSelected.toDisplayString (true));

    // --- the theme holds the look the lists have always painted ------------
    check (upic::list_theme::look().fill == 0xff14141au
           && upic::list_theme::look().border == 0xff34343fu
           && upic::list_theme::look().selectedRow == 0xff2c3e58u
           && upic::list_theme::look().borderWidth == 1,
           "R5.15 the theme holds the lists' look",
           juce::String (upic::list_theme::look().borderWidth) + " px border");

    check (upic::list_theme::look().selectedRow != upic::list_theme::look().fill
           && upic::list_theme::look().selectedRow != upic::list_theme::look().border,
           "R5.15 the theme keeps the selected row apart");
}
