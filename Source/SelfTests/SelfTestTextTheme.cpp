#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "../MainComponent.h"
#include "../ChannelPanel.h"
#include "../GroupPanel.h"
#include "../AmpTableEditor.h"
#include "../SampleExtractPanel.h"
#include "../ScoreChromeTheme.h"
#include "../TextTheme.h"

//==============================================================================
// R5.24 (the review's R055): the app's text.
//
// The app writes its text colours down as literals, over and over: the
// toolbar's labels are white, the panels' labels are 0xffc9c9d4, the hints
// are 0xff7a7a86, the status line is 0xff9a9aa5 - and the three lists draw
// their rows' text in 0xffd0d0d8.
//
// This suite is the text's contract. It reads the text through the
// components that own it:
//
//   - the labels, by their colour id;
//   - the drawn text, by its pixels.
//
// The values are the ones the app has always painted. The move adds the
// checks that the theme holds them and that each owner reads the theme's
// role.
//
// A note on the pixels: an image is read after the `Graphics` that drew into
// it has gone, and a glyph's core is the text's own colour while its edges
// are blends - so the count is made with a small tolerance, and it counts
// the pixels that carry the text, not the ones that carry its anti-aliasing.
//==============================================================================

namespace
{
    juce::Component* findByName (juce::Component& c, const juce::String& n)
    {
        if (c.getName() == n)
            return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findByName (*c.getChildComponent (i), n))
                return r;
        return nullptr;
    }

    // The label that says that and has no name of its own. The app names the
    // labels that are looked up by name; the rest are found by what they say.
    juce::Label* findUnnamedLabel (juce::Component& c, const juce::String& text)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            if (auto* l = dynamic_cast<juce::Label*> (child))
                if (l->getName().isEmpty() && l->getText() == text)
                    return l;
            if (auto* l = findUnnamedLabel (*child, text))
                return l;
        }
        return nullptr;
    }

    juce::Image render (juce::Component& c, float scale = 1.0f)
    {
        juce::Image img (juce::Image::ARGB,
                         juce::jmax (1, juce::roundToInt ((float) c.getWidth() * scale)),
                         juce::jmax (1, juce::roundToInt ((float) c.getHeight() * scale)),
                         true);
        {
            juce::Graphics g (img);
            if (! upic::exactlyEqual (scale, 1.0f))
                g.addTransform (juce::AffineTransform::scale (scale));
            c.paint (g);
        }
        return img;
    }

    // The pixels that carry the colour, within a small tolerance: a glyph's
    // core is the colour itself, its edges are blends. The lists below render
    // at 2x so the small row text keeps a core on every rasteriser.
    int countNear (const juce::Image& img, const juce::Colour& wanted, int tol = 3)
    {
        int n = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                const auto c = img.getPixelAt (x, y);
                if (c.getAlpha() == 0)
                    continue;
                if (std::abs (c.getRed()   - wanted.getRed())   <= tol
                 && std::abs (c.getGreen() - wanted.getGreen()) <= tol
                 && std::abs (c.getBlue()  - wanted.getBlue())  <= tol
                 && std::abs (c.getAlpha() - wanted.getAlpha()) <= tol)
                    ++n;
            }
        return n;
    }
}

void upic::runTextThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // The text levels the app paints today.
    const juce::Colour strong    (0xffffffff);
    const juce::Colour secondary (0xffc9c9d4);
    const juce::Colour listText  (0xffd0d0d8);
    const juce::Colour hint      (0xff9a9aa5);
    const juce::Colour dim       (0xff7a7a86);

    // One check for a group of labels: the ones that are not there are
    // reported by name, the ones with the wrong colour by their colour.
    auto checkLabels = [&] (const juce::String& what, std::initializer_list<juce::Label*> labels,
                            const juce::Colour& expected)
    {
        juce::String off;
        for (auto* l : labels)
        {
            if (l == nullptr)
            {
                off << " missing";
                continue;
            }
            const auto c = l->findColour (juce::Label::textColourId);
            if (c != expected)
                off << " " << (l->getName().isNotEmpty() ? l->getName() : l->getText())
                    << ": " << c.toDisplayString (true);
        }
        check (off.isEmpty(),
               "R5.24 " + what + " wear the " + (expected == strong ? "strong"
                                                     : expected == secondary ? "secondary"
                                                     : expected == hint ? "hint"
                                                     : "dim") + " text level",
               off.isEmpty() ? juce::String (expected.toDisplayString (true)) : off.trim());
    };

    // --- the window's labels --------------------------------------------------
    {
        auto mc = std::make_unique<MainComponent> (true);
        auto& root = *mc;
        mc->setSize (1280, 800);   // the layout sizes the view bar's fields

        // The toolbar's own labels: the scrub row, the grain, the drag
        // smoothing and the clock.
        checkLabels ("the window's toolbar labels",
                     {
                         findUnnamedLabel (root, "Scrub length"),
                         findUnnamedLabel (root, "Crossfade"),
                         findUnnamedLabel (root, "Release tail"),
                         findUnnamedLabel (root, "Hold grain"),
                         findUnnamedLabel (root, "Grain"),
                         findUnnamedLabel (root, "Intensity"),
                         findUnnamedLabel (root, "Smooth"),
                         dynamic_cast<juce::Label*> (findByName (root, "timeLab"))
                     },
                     strong);

        // The OSC and live rows.
        checkLabels ("the window's OSC and live labels",
                     {
                         dynamic_cast<juce::Label*> (findByName (root, "oscPortLab")),
                         dynamic_cast<juce::Label*> (findByName (root, "oscGroupLab")),
                         dynamic_cast<juce::Label*> (findByName (root, "oscMcPortLab")),
                         dynamic_cast<juce::Label*> (findByName (root, "liveGrainLab"))
                     },
                     strong);

        // The score view bar's readout.
        checkLabels ("the score view bar's readout",
                     { dynamic_cast<juce::Label*> (findByName (root, "readoutLab")) },
                     strong);

        // The material's labels: the slot, the reference, the pitch and the
        // gain.
        checkLabels ("the window's material labels",
                     {
                         findUnnamedLabel (root, "Slot"),
                         findUnnamedLabel (root, "Reference"),
                         dynamic_cast<juce::Label*> (findByName (root, "samplePitchLab")),
                         findUnnamedLabel (root, "Input")
                     },
                     secondary);

        // The voice label.
        checkLabels ("the window's voice label",
                     { findUnnamedLabel (root, "VOICE (new + assign)") },
                     secondary);

        // The score view bar's point labels: the "t" and the "f" beside the
        // two fields.
        auto* timeEdit = dynamic_cast<juce::TextEditor*> (findByName (root, "pointTimeEdit"));
        auto* viewBar = timeEdit != nullptr ? timeEdit->getParentComponent() : nullptr;
        checkLabels ("the score view bar's point labels",
                     {
                         viewBar != nullptr ? findUnnamedLabel (*viewBar, "t") : nullptr,
                         viewBar != nullptr ? findUnnamedLabel (*viewBar, "f") : nullptr
                     },
                     secondary);

        // The hints: the keyboard's and the material's.
        checkLabels ("the window's hints",
                     {
                         dynamic_cast<juce::Label*> (findByName (root, "kbdHintLab")),
                         dynamic_cast<juce::Label*> (findByName (root, "matHintLab"))
                     },
                     dim);

        // The status line.
        checkLabels ("the window's status line",
                     { dynamic_cast<juce::Label*> (findByName (root, "statusLab")) },
                     hint);

        // The score view bar's empty fields show their "-" in the dim level.
        // (The editor's placeholder is drawn over its children, and a
        // headless render does not draw it - so that one colour stays a
        // literal in the view bar, with the OSC status label.)
    }

    // --- the sample panel's label --------------------------------------------
    {
        SampleExtractPanel se;
        checkLabels ("the sample panel's info label",
                     { dynamic_cast<juce::Label*> (findByName (se, "extractInfoLab")) },
                     secondary);

        // The panel's empty message - "No material in this slot" - is drawn
        // in the dim level.
        se.setBounds (0, 0, 1280, 800);
        const auto img = render (se);
        const auto dimPixels = countNear (img, dim);
        check (dimPixels > 0,
               "R5.24 the sample panel's empty message wears the dim text level",
               juce::String (dimPixels) + " pixels");
    }

    // --- the lists' row text --------------------------------------------------
    // The three lists draw their rows' text in the list level: the
    // amplitude tables' bank, the mixer's channels and the group panel's
    // groups.
    {
        ChannelPanel ch;
        std::vector<upic::Channel> bank (3);
        for (auto& c : bank)
        {
            c.name = "R5.24";
            c.envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        }
        ch.setChannels (bank, 0);
        ch.setBounds (0, 0, 1280, 800);
        const auto img = render (ch, 2.0f);
        const auto pixels = countNear (img, listText);
        check (pixels > 0,
               "R5.24 the mixer's list draws its rows' text in the list text level",
               juce::String (pixels) + " pixels");
    }

    {
        AmpTableEditor ed;
        std::vector<upic::Envelope> bank (3);
        for (auto& e : bank)
        {
            e.name = "R5.24";
            e.points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        }
        ed.setBank (bank, std::vector<int> (3, 0), 0);
        ed.setBounds (0, 0, 1280, 800);
        const auto img = render (ed, 2.0f);
        const auto pixels = countNear (img, listText);
        check (pixels > 0,
               "R5.24 the amplitude tables' list draws its rows' text in the list text level",
               juce::String (pixels) + " pixels");
    }

    {
        GroupPanel gp;
        std::vector<upic::ArcGroup> groups (3);
        for (auto& g : groups)
        {
            g.name = "R5.24";
            g.colour = juce::Colour (0xff5ac8fa);
        }
        const std::vector<GroupPanel::BankItem> none;
        gp.setBank (groups, { 0, 0, 0 }, none, none, none, none, 0);
        gp.setBounds (0, 0, 1280, 800);
        const auto img = render (gp, 2.0f);
        const auto pixels = countNear (img, listText);
        check (pixels > 0,
               "R5.24 the group panel's list draws its rows' text in the list text level",
               juce::String (pixels) + " pixels");
    }

    // --- one text -------------------------------------------------------------
    // The levels are apart: the hint is not the dim, the dim is not the
    // secondary, and the strong is not the secondary. A text level that
    // could not be told from another is not a level.
    check (hint != dim && dim != secondary && strong != secondary,
           "R5.24 the text levels are different colours",
           hint.toDisplayString (true) + ", " + dim.toDisplayString (true) + ", "
               + secondary.toDisplayString (true));

    // The status line's hint is the score canvas's hint: the two are the
    // same colour today, and a theme is free to let them differ.
    check (hint == juce::Colour (upic::score_chrome_theme::look().hint),
           "R5.24 the status line's hint is the score canvas's hint",
           hint.toDisplayString (true) + " and "
               + juce::Colour (upic::score_chrome_theme::look().hint).toDisplayString (true));

    // --- the theme holds the text --------------------------------------------
    // The move adds these: the theme holds the levels the text is painted
    // in, and the levels stay apart.
    const auto& theme = upic::text_theme::look();

    check (theme.strong == strong.getARGB()
           && theme.secondary == secondary.getARGB()
           && theme.row == listText.getARGB()
           && theme.hint == hint.getARGB()
           && theme.dim == dim.getARGB(),
           "R5.24 the theme holds the app's text",
           juce::String::toHexString (theme.strong) + ", "
               + juce::String::toHexString (theme.secondary) + ", "
               + juce::String::toHexString (theme.row) + ", "
               + juce::String::toHexString (theme.hint) + ", "
               + juce::String::toHexString (theme.dim));

    check (theme.strong != theme.secondary && theme.secondary != theme.row
           && theme.hint != theme.dim && theme.dim != theme.secondary
           && theme.strong != theme.hint,
           "R5.24 the theme's text levels are apart");

    check (theme.hint == upic::score_chrome_theme::look().hint,
           "R5.24 the theme's hint is the score canvas's hint",
           juce::String::toHexString (theme.hint) + " and "
               + juce::String::toHexString (upic::score_chrome_theme::look().hint));
}
