#include <JuceHeader.h>
#include "SelfTest.h"
#include "../ControlTheme.h"
#include "../MainComponent.h"
#include "../ChannelPanel.h"
#include "../GroupPanel.h"
#include "../PerformanceView.h"
#include "../AmpTableEditor.h"
#include "../FreqTableEditor.h"
#include "../SampleExtractPanel.h"
#include "../SequencePanel.h"
#include "../Knob.h"
#include "../PieceLimits.h"

//==============================================================================
// R5.23 (the review's R055): the controls' look.
//
// The app's interactive chrome is written down four times: the numeric
// sliders' five colours, the buttons' face, the knob's disc and the knob's
// value editor. The slider block is copy-pasted into the main window and into
// three panels; the button's face is set in seven panels; the knob's disc and
// its editor are literals in `Source/Knob.h`.
//
// This suite is that look's contract. It reads the controls through the
// components that own them:
//
//   - the sliders, by their colour ids, in the main window and in the three
//     panels that theme their own sliders;
//   - the buttons, by their face, in the seven panels that paint one;
//   - the knob's disc, by four pixels - the body's top and bottom, the rim
//     and the track's arc;
//   - the knob's value pill, by two pixels - its fill and its frame;
//   - the knob's value editor, by its four colour ids.
//
// The values are the ones the controls have always painted. The move adds the
// checks that the theme holds them and that each control reads the theme's
// role.
//
// A note on the pixels: the image is read after the Graphics that drew into
// it has gone. The disc's top is probed on the first row inside its rim; the
// bottom is probed on the last row before its rim, where the renderer's
// packed-byte tween has biased the gradient's dark end by a few steps - the
// role's exact value is the theme's table's business.
//==============================================================================

namespace
{
    juce::Image render (juce::Component& c)
    {
        juce::Image img (juce::Image::ARGB, juce::jmax (1, c.getWidth()),
                         juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (img);
            c.paint (g);
        }
        return img;
    }

    juce::Colour at (const juce::Image& img, int x, int y)
    {
        if (x < 0 || y < 0 || x >= img.getWidth() || y >= img.getHeight())
            return {};
        return img.getPixelAt (x, y);
    }

    bool near (juce::Colour a, juce::Colour b, int tol = 1)
    {
        return std::abs (a.getRed()   - b.getRed())   <= tol
            && std::abs (a.getGreen() - b.getGreen()) <= tol
            && std::abs (a.getBlue()  - b.getBlue())  <= tol
            && std::abs (a.getAlpha() - b.getAlpha()) <= tol;
    }

    juce::Component* findByName (juce::Component& c, const juce::String& n)
    {
        if (c.getName() == n)
            return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findByName (*c.getChildComponent (i), n))
                return r;
        return nullptr;
    }

    juce::TextEditor* firstTextEditor (juce::Component& c)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            if (auto* e = dynamic_cast<juce::TextEditor*> (child))
                return e;
            if (auto* e = firstTextEditor (*child))
                return e;
        }
        return nullptr;
    }
}

void upic::runControlThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // The look the controls paint today.
    const juce::Colour sliderBackground (0xff4a4a5c);
    const juce::Colour sliderTrack      (0xff5ac8fa);
    const juce::Colour sliderThumb      (0xffe6f4ff);
    const juce::Colour sliderText       (0xfff2f2f7);
    const juce::Colour sliderOutline    (0xff4a4a5c);

    const juce::Colour buttonFace (0xff34343f);

    const juce::Colour knobBodyTop    (0xff313146);
    const juce::Colour knobBodyBottom (0xff1a1a26);
    const juce::Colour knobRim        (0xff3e3e58);
    const juce::Colour knobTrack      (0xff3a3a4c);
    const juce::Colour knobPill       (0xff15151f);
    const juce::Colour knobPillBorder (0xff33334a);

    const juce::Colour editorBackground (0xff2a2a32);
    const juce::Colour editorText       (0xfff2f2f7);
    const juce::Colour editorOutline    (0xff5ac8fa);
    const juce::Colour editorHighlight  (0x335ac8fa);

    // The look the controls wear is the theme's. The checks below read the
    // controls; these read the theme's table, so a table that drifts from the
    // look - or a control that stops reading the table - fails here.
    const auto& theme = upic::control_theme::look();

    check (theme.slider.background == sliderBackground.getARGB()
           && theme.slider.track == sliderTrack.getARGB()
           && theme.slider.thumb == sliderThumb.getARGB()
           && theme.slider.text == sliderText.getARGB()
           && theme.slider.outline == sliderOutline.getARGB(),
           "R5.23 the slider's look is the theme's slider");

    check (theme.buttonFace == buttonFace.getARGB(),
           "R5.23 the buttons' face is the theme's face");

    check (theme.knob.bodyTop == knobBodyTop.getARGB()
           && theme.knob.bodyBottom == knobBodyBottom.getARGB()
           && theme.knob.rim == knobRim.getARGB()
           && theme.knob.track == knobTrack.getARGB()
           && theme.knob.pill == knobPill.getARGB()
           && theme.knob.pillBorder == knobPillBorder.getARGB(),
           "R5.23 the knob's look is the theme's knob");

    check (theme.editor.background == editorBackground.getARGB()
           && theme.editor.text == editorText.getARGB()
           && theme.editor.outline == editorOutline.getARGB()
           && theme.editor.highlight == editorHighlight.getARGB(),
           "R5.23 the knob's editor is the theme's editor");

    // The roles one slider does not wear, by name.
    auto sliderOff = [&] (juce::Slider& s)
    {
        juce::String off;
        if (s.findColour (juce::Slider::backgroundColourId)     != sliderBackground) off << " background";
        if (s.findColour (juce::Slider::trackColourId)          != sliderTrack)      off << " track";
        if (s.findColour (juce::Slider::thumbColourId)          != sliderThumb)      off << " thumb";
        if (s.findColour (juce::Slider::textBoxTextColourId)    != sliderText)       off << " text";
        if (s.findColour (juce::Slider::textBoxOutlineColourId) != sliderOutline)    off << " outline";
        return off.trim();
    };

    auto checkSlider = [&] (juce::Component& root, const juce::String& name,
                            const juce::String& who)
    {
        auto* s = dynamic_cast<juce::Slider*> (findByName (root, name));
        const auto off = s != nullptr ? sliderOff (*s) : juce::String ("missing");
        check (s != nullptr && off.isEmpty(),
               "R5.23 " + who + "'s slider wears the slider's look",
               off.isEmpty() ? juce::String ("the five roles") : off);
    };

    // The face one button does not wear.
    auto buttonOff = [&] (juce::Component& root, const juce::String& name)
    {
        auto* b = dynamic_cast<juce::TextButton*> (findByName (root, name));
        if (b == nullptr)
            return juce::String ("missing");
        if (b->findColour (juce::TextButton::buttonColourId) != buttonFace)
            return b->findColour (juce::TextButton::buttonColourId).toDisplayString (true);
        return juce::String();
    };

    auto checkButtons = [&] (juce::Component& root,
                             std::initializer_list<const char*> names,
                             const juce::String& who)
    {
        juce::String off;
        for (auto* n : names)
        {
            const auto one = buttonOff (root, n);
            if (one.isNotEmpty())
                off << " " << n << ":" << one;
        }
        check (off.isEmpty(),
               "R5.23 " + who + "'s buttons wear the app's face",
               off.isEmpty() ? juce::String ("the face") : off.trim());
    };

    // --- the sliders ---------------------------------------------------------
    {
        ChannelPanel ch;
        ch.themeSliders();
        checkSlider (ch, "chGainSl", "the mixer");
    }

    {
        GroupPanel gp;
        gp.themeSliders();
        checkSlider (gp, "grpGainSl", "the group panel's gain");
        checkSlider (gp, "grpTransposeSl", "the group panel's transpose");
    }

    {
        PerformanceView pv;   // the constructor themes its own tempo slider
        checkSlider (pv, "perfTempoSlider", "the performance view");
    }

    {
        auto mc = std::make_unique<MainComponent> (true);
        mc->setSize (1280, 800);
        checkSlider (*mc, "masterSlider", "the window");
        checkSlider (*mc, "oscPortSlider", "the settings overlay");
    }

    // --- the buttons ---------------------------------------------------------
    {
        ChannelPanel ch;
        checkButtons (ch, { "chNewBtn", "chFlatBtn" }, "the mixer");
    }

    {
        GroupPanel gp;
        checkButtons (gp, { "grpNewBtn" }, "the group panel");
    }

    {
        PerformanceView pv;
        checkButtons (pv, { "perfRecBtn", "perfCloseBtn" }, "the performance view");
    }

    {
        AmpTableEditor at;
        checkButtons (at, { "atNewBtn", "atPreset0" }, "the amplitude tables");
    }

    {
        FreqTableEditor ft;
        checkButtons (ft, { "ftLineBtn" }, "the frequency table");
    }

    {
        SampleExtractPanel se;
        checkButtons (se, { "extractDetectBtn" }, "the sample panel");
    }

    {
        SequencePanel sq;
        checkButtons (sq, { "sqRecBtn" }, "the sequence panel");
    }

    // --- the knob's disc -----------------------------------------------------
    // A 140x64 knob: the disc is the left 64-pixel square, so the scale is 2,
    // the disc is 48 pixels across and the track's arc runs 4 pixels wide at
    // a radius of 25.5 around the centre.
    {
        Knob knob;
        knob.setBounds (0, 0, 140, 64);
        const auto img = render (knob);

        const auto top = at (img, 32, 9);
        check (near (top, knobBodyTop),
               "R5.23 the knob's disc starts at the body's top",
               top.toDisplayString (true) + " vs " + knobBodyTop.toDisplayString (true));

        // The renderer's packed-byte tween biases the dark end of a gradient
        // by a few steps, so the bottom is pinned with a wider tolerance; the
        // role's exact value is the theme's table's business.
        const auto bottom = at (img, 32, 54);
        check (near (bottom, knobBodyBottom, 4),
               "R5.23 the knob's disc ends at the body's bottom",
               bottom.toDisplayString (true) + " vs " + knobBodyBottom.toDisplayString (true));

        const auto rim = at (img, 32, 8);
        check (near (rim, knobRim),
               "R5.23 the knob's disc has its rim",
               rim.toDisplayString (true) + " vs " + knobRim.toDisplayString (true));

        const auto track = at (img, 32, 6);
        check (near (track, knobTrack),
               "R5.23 the knob's track has its arc",
               track.toDisplayString (true) + " vs " + knobTrack.toDisplayString (true));

        const auto pill = knob.valuePillArea();
        const auto fill = at (img, pill.getX() + 3, pill.getCentreY());
        check (near (fill, knobPill),
               "R5.23 the knob's value pill is its fill",
               fill.toDisplayString (true) + " vs " + knobPill.toDisplayString (true));

        const auto frame = at (img, pill.getX(), pill.getCentreY());
        check (near (frame, knobPillBorder),
               "R5.23 the knob's value pill has its frame",
               frame.toDisplayString (true) + " vs " + knobPillBorder.toDisplayString (true));

        // --- the knob's value editor -----------------------------------------
        auto* editor = firstTextEditor (knob);
        check (editor != nullptr
               && editor->findColour (juce::TextEditor::backgroundColourId) == editorBackground,
               "R5.23 the knob's editor has its field",
               editor != nullptr ? editor->findColour (juce::TextEditor::backgroundColourId)
                                       .toDisplayString (true)
                                 : juce::String ("missing"));
        check (editor != nullptr
               && editor->findColour (juce::TextEditor::textColourId) == editorText,
               "R5.23 the knob's editor has its text",
               editor != nullptr ? editor->findColour (juce::TextEditor::textColourId)
                                       .toDisplayString (true)
                                 : juce::String ("missing"));
        check (editor != nullptr
               && editor->findColour (juce::TextEditor::outlineColourId) == editorOutline,
               "R5.23 the knob's editor has its frame",
               editor != nullptr ? editor->findColour (juce::TextEditor::outlineColourId)
                                       .toDisplayString (true)
                                 : juce::String ("missing"));
        check (editor != nullptr
               && editor->findColour (juce::TextEditor::highlightColourId) == editorHighlight,
               "R5.23 the knob's editor has its selection",
               editor != nullptr ? editor->findColour (juce::TextEditor::highlightColourId)
                                       .toDisplayString (true)
                                 : juce::String ("missing"));
    }

    // --- one look ------------------------------------------------------------
    // The slider's outline and its groove are the same colour today; the
    // knob's editor repeats the slider's text and accent. Those are facts
    // about the look, and a theme is free to let them differ.
    check (sliderBackground == sliderOutline,
           "R5.23 the slider's groove and its frame are the same colour",
           sliderBackground.toDisplayString (true));
    check (editorText == sliderText && editorOutline == sliderTrack,
           "R5.23 the knob's editor repeats the slider's text and accent",
           editorText.toDisplayString (true) + ", " + editorOutline.toDisplayString (true));
    check (juce::Colour (editorHighlight).getRed() == sliderTrack.getRed()
           && juce::Colour (editorHighlight).getGreen() == sliderTrack.getGreen()
           && juce::Colour (editorHighlight).getBlue() == sliderTrack.getBlue(),
           "R5.23 the knob's editor selection is the slider's accent",
           juce::Colour (editorHighlight).toDisplayString (true));
    check (knobBodyTop != knobBodyBottom && knobPill != knobPillBorder,
           "R5.23 the knob's body and its pill have two ends",
           knobBodyTop.toDisplayString (true) + ", " + knobPillBorder.toDisplayString (true));
}

//==============================================================================
// 2026-12-01: the bank cards' New / Dup / Del row.
//
// The row used to follow the last row: `resized()` took the bank's height off
// the top of the column before placing the buttons, and `setBank()` only
// repaints. After New the fresh row was painted where the buttons were - the
// buttons sat in front of it - and a bank that filled the column squeezed the
// buttons to no height at all. The row now sits at the bottom of the column,
// and the painted list stops above it.
void upic::runOverlayListChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto findButton = [] (juce::Component& panel, const juce::String& name) -> juce::TextButton*
    {
        for (auto* child : panel.getChildren())
            if (child->getName() == name)
                return dynamic_cast<juce::TextButton*> (child);
        return nullptr;
    };

    // The row grid the paint loops use, cut where the list ends.
    auto paintedRows = [] (const juce::Rectangle<int>& list, int count, int rowH)
    {
        std::vector<juce::Rectangle<int>> rows;
        for (int i = 0; i < count; ++i)
        {
            auto row = juce::Rectangle<int> (list.getX() + 2, list.getY() + 2 + i * rowH,
                                             list.getWidth() - 4, rowH);
            if (! list.contains (row)) break;
            rows.push_back (row);
        }
        return rows;
    };

    auto clearOfButtons = [] (const std::vector<juce::Rectangle<int>>& rows,
                              const std::vector<juce::TextButton*>& buttons)
    {
        for (auto* b : buttons)
            if (b == nullptr) return false;
        for (const auto& row : rows)
            for (auto* b : buttons)
                if (row.intersects (b->getBounds()))
                    return false;
        return true;
    };

    auto staysInCard = [] (const auto& panel,
                           const std::vector<juce::TextButton*>& buttons, int height)
    {
        for (auto* b : buttons)
            if (b == nullptr || b->getHeight() != height
                || ! panel.cardRect().contains (b->getBounds()))
                return false;
        return true;
    };

    // --- the amplitude tables' bank -----------------------------------------
    {
        AmpTableEditor at;
        std::vector<upic::Envelope> bank (3);
        for (int i = 0; i < 3; ++i)
        {
            bank[(size_t) i].name = "Table " + juce::String (i + 1);
            bank[(size_t) i].points = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
        }
        std::vector<int> uses (3, 0);
        at.open (bank, uses, 0);
        at.setBounds (0, 0, 780, 570);   // the app sizes the panel after open

        const std::vector<juce::TextButton*> buttons
            { findButton (at, "atNewBtn"), findButton (at, "atDupBtn"),
              findButton (at, "atDelBtn") };
        check (clearOfButtons (paintedRows (at.listRect(), 3, 22), buttons),
               "the amplitude tables' list stays above its buttons");

        // New grows the bank and only repaints: the fourth row must not land
        // where the buttons are.
        auto fourth = bank.back();
        fourth.name = "Table 4";
        bank.push_back (fourth);
        uses.push_back (0);
        at.setBank (bank, uses, 3);
        check (clearOfButtons (paintedRows (at.listRect(), 4, 22), buttons),
               "a new amplitude table does not land under the buttons");
        check (staysInCard (at, buttons, 28),
               "the amplitude tables' buttons stay inside the card");
        check (buttons[0] != nullptr
               && at.listRect().getBottom() <= buttons[0]->getY(),
               "the amplitude tables' list stops above the buttons",
               buttons[0] != nullptr
                   ? "list bottom " + juce::String (at.listRect().getBottom())
                       + ", buttons " + juce::String (buttons[0]->getY())
                   : juce::String ("no buttons"));

        // A full bank in a small window: the column is shorter than the bank,
        // so the buttons used to be squeezed to nothing.
        AmpTableEditor small;
        std::vector<upic::Envelope> fullBank (upic::limits::kMaxAmplitudeTables);
        for (auto& e : fullBank)
        {
            e.name = "Table";
            e.points = { { 0.0f, 0.0f }, { 1.0f, 1.0f } };
        }
        std::vector<int> fullUses (fullBank.size(), 0);
        small.open (fullBank, fullUses, 0);
        small.setBounds (0, 0, 500, 360);   // the card shrinks with the window

        const std::vector<juce::TextButton*> smallButtons
            { findButton (small, "atNewBtn"), findButton (small, "atDupBtn"),
              findButton (small, "atDelBtn") };
        check (staysInCard (small, smallButtons, 28),
               "the amplitude tables' buttons survive a small window");
        check (clearOfButtons (paintedRows (small.listRect(),
                                            upic::limits::kMaxAmplitudeTables, 22),
                               smallButtons),
               "the amplitude tables' full bank stays above the buttons");
    }

    // --- the arc groups' bank ------------------------------------------------
    {
        GroupPanel gp;
        std::vector<upic::ArcGroup> groups (3);
        for (int i = 0; i < 3; ++i)
        {
            groups[(size_t) i].id = i + 1;
            groups[(size_t) i].name = "Group " + juce::String (i + 1);
        }
        std::vector<int> counts (3, 0);
        const std::vector<GroupPanel::BankItem> none;
        gp.open (groups, counts, none, none, none, none, 0);
        gp.setBounds (0, 0, 840, 600);   // the app sizes the panel after open

        const std::vector<juce::TextButton*> buttons
            { findButton (gp, "grpNewBtn"), findButton (gp, "grpDelBtn") };
        check (clearOfButtons (paintedRows (gp.listRect(), 3, 22), buttons),
               "the group panel's list stays above its buttons");

        auto fourth = groups.back();
        fourth.id = 4;
        fourth.name = "Group 4";
        groups.push_back (fourth);
        counts.push_back (0);
        gp.setBank (groups, counts, none, none, none, none, 3);
        check (clearOfButtons (paintedRows (gp.listRect(), 4, 22), buttons),
               "a new group does not land under the buttons");
        check (staysInCard (gp, buttons, 28),
               "the group panel's buttons stay inside the card");
        check (buttons[0] != nullptr
               && gp.listRect().getBottom() <= buttons[0]->getY(),
               "the group panel's list stops above the buttons",
               buttons[0] != nullptr
                   ? "list bottom " + juce::String (gp.listRect().getBottom())
                       + ", buttons " + juce::String (buttons[0]->getY())
                   : juce::String ("no buttons"));

        // A full page of groups: 64 rows cannot fit the column, so the
        // buttons used to be squeezed to nothing.
        GroupPanel full;
        std::vector<upic::ArcGroup> many (upic::limits::kMaxGroupsPerPage);
        for (int i = 0; i < (int) many.size(); ++i)
        {
            many[(size_t) i].id = i + 1;
            many[(size_t) i].name = "G" + juce::String (i + 1);
        }
        std::vector<int> manyCounts (many.size(), 0);
        full.open (many, manyCounts, none, none, none, none, 0);
        full.setBounds (0, 0, 840, 600);

        const std::vector<juce::TextButton*> fullButtons
            { findButton (full, "grpNewBtn"), findButton (full, "grpDelBtn") };
        check (staysInCard (full, fullButtons, 28),
               "the group panel's buttons survive a full page");
        check (clearOfButtons (paintedRows (full.listRect(),
                                            upic::limits::kMaxGroupsPerPage, 22),
                               fullButtons),
               "the group panel's full page stays above the buttons");
    }
}
