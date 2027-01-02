#include "../ExactValue.h"
#include <JuceHeader.h>
#include "TestWindow.h"
#include "../TypeTheme.h"
#include "../UpicButtonIcons.h"
#include "../UiMetrics.h"
#include "../PerformanceView.h"
#include "../UpicLookAndFeel.h"
#include "SelfTest.h"

#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <vector>

//==============================================================================
// P3: the measured widths on the 4 dp grid.
//
// The layout measures a control with the look and feel's role formula (the
// role's minimum plus the caption and the room the control's own furniture
// needs), and the paint draws the caption in the room the formula promised.
// This suite is the other half of that promise:
//
//   - every visible control is at least its role's floor (the width below
//     which the control is too narrow for the role it plays);
//   - a caption that does not fit is ellipsized, and then its tooltip
//     carries the whole caption - a caption is never clipped and never
//     wrapped onto a second line;
//   - every measured width is a whole step of the 4 dp grid.
//
// The suite drives the four viewports the plan names and walks the real
// component tree - the same tree the user sees.
//
// P6 adds the on/off grammar to the same suite: the role a control declares
// at construction decides which indicator it draws, the caption never does,
// and a row wears one type step.
//==============================================================================

namespace
{
    struct Viewport { int w, h; const char* label; };
    const Viewport kViewports[] = {
        {  460,  360, "minimum" },
        {  640,  480, "small" },
        { 1280,  800, "default" },
        { 1600, 1000, "wide" }
    };

    /** The caption a control shows, and the role it belongs to. */
    struct Caption
    {
        juce::String text;
        bool isToggle = false;
        bool isCombo = false;
        bool valid = false;
    };

    Caption captionOf (juce::Component& c)
    {
        Caption out;
        if (auto* t = dynamic_cast<juce::ToggleButton*> (&c))
        {
            out.text = t->getButtonText();
            out.isToggle = true;
            out.valid = true;
        }
        else if (auto* b = dynamic_cast<juce::TextButton*> (&c))
        {
            out.text = b->getButtonText();
            out.valid = true;
        }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (&c))
        {
            out.text = cb->getText();
            out.isCombo = true;
            out.valid = true;
        }
        return out;
    }

    juce::String tooltipOf (juce::Component& c)
    {
        if (auto* t = dynamic_cast<juce::TooltipClient*> (&c)) return t->getTooltip();
        return {};
    }

    /** A control is on the screen when it and all its parents (up to the
        shell) are visible. (A hidden card's controls keep their last bounds
        - they cannot be measured.) */
    bool onScreen (juce::Component& c, juce::Component& root)
    {
        for (auto* p = &c; p != nullptr && p != &root; p = p->getParentComponent())
            if (! p->isVisible()) return false;
        return true;
    }

    /** The name a failure carries: the control's own name when it has
        one, so a failure can be found in the tree. */
    juce::String labelOf (juce::Component& c, const juce::String& caption)
    {
        const auto name = c.getName();
        return name.isNotEmpty() ? name + " (" + caption + ")" : caption;
    }

    /** Every control in the tree, the shell first. */
    void collectAll (juce::Component& root, std::vector<juce::Component*>& out)
    {
        out.push_back (&root);
        for (int i = 0; i < root.getNumChildComponents(); ++i)
            collectAll (*root.getChildComponent (i), out);
    }

    /** The control with that name, anywhere in the tree. */
    juce::Component* findNamed (const std::vector<juce::Component*>& all,
                                 const juce::String& name)
    {
        for (auto* c : all)
            if (c->getName() == name) return c;
        return nullptr;
    }
}

void upic::runControlWidthChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the role table itself ---------------------------------------------
    {
        namespace wr = upic::ui_metrics::width_roles;
        check (wr::grid == 4 && wr::textToggle == 56 && wr::groupHeader == 72
               && wr::textButton == 64 && wr::iconOnlyButton == 32
               && wr::combo == 72,
               "P3 the role table names the five roles and the 4 dp grid");

        // every role's width is a whole step of the grid, whatever the
        // caption is.
        bool onGrid = true;
        for (int caption = 0; caption < 400; caption += 7)
        {
            if (upic::ui_metrics::roleWidth (caption, 16, wr::textToggle,
                                             wr::toggleIndicatorGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 16, wr::groupHeader,
                                             wr::headerIndicatorGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 16, wr::textButton,
                                             wr::buttonIconGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 20, wr::combo,
                                             wr::comboArrowGap) % wr::grid != 0)
                onGrid = false;
            if (upic::ui_metrics::roleWidth (caption, 0, wr::iconOnlyButton, 0)
                    % wr::grid != 0)
                onGrid = false;
        }
        check (onGrid, "P3 every measured width is a whole step of the 4 dp grid");

        // the role's minimum is the floor: a short caption still gets it.
        check (upic::ui_metrics::roleWidth (0, 0, wr::textToggle,
                                            wr::toggleIndicatorGap) == wr::textToggle
               && upic::ui_metrics::roleWidth (0, 0, wr::combo,
                                               wr::comboArrowGap) == wr::combo,
               "P3 the role's minimum is the floor");
    }

    // --- the exception list holds named roles only --------------------------
    {
        // P3: the per-label exceptions that only existed because of the
        // hand-tuned widths are gone. What is left names a drawing role.
        juce::TextButton shape { "Sine" };
        check (upic::buttonIcons::compactShapeButton (shape),
               "P3 the shape presets are a named role");

        juce::TextButton inlineCaption { "Osc" };
        check (upic::buttonIcons::inlineIcon (inlineCaption),
               "P3 the inline captions are a named role");

        juce::TextButton captionOnly;
        captionOnly.setName ("resetZoomBtn");
        check (upic::buttonIcons::noIcon (captionOnly),
               "P3 the caption-only control is a named role");

        // the shape presets keep their icon, the caption-only control does
        // not: the roles decide the icon, not the width.
        check (upic::buttonIcons::drawableFor (shape) != nullptr
               && ! upic::buttonIcons::drawableFor (captionOnly),
               "P3 the named roles decide the icon, not the width");

        // P3: a control that plays another role says so, and the look and
        // feel's measurement reads the name.
        juce::TextButton symbol { "+" };
        upic::buttonIcons::declareRole (symbol,
            upic::ui_metrics::control_roles::symbolButton);
        check (upic::buttonIcons::declaredRole (symbol)
                 == upic::ui_metrics::control_roles::symbolButton,
               "P3 a control can name its own role");

        juce::TextButton dense { "Publish" };
        upic::buttonIcons::declareRole (dense,
            upic::ui_metrics::control_roles::denseButton);
        check (upic::buttonIcons::declaredRole (dense)
                 == upic::ui_metrics::control_roles::denseButton,
               "P3 the dense row's controls name their role");
    }

    // --- the four viewports -------------------------------------------------
    auto mcHolder = upic::makeTestWindow (true);
    auto& mc = *mcHolder;
    auto* installed = dynamic_cast<upic::UpicLookAndFeel*> (&mc.getLookAndFeel());
    check (installed != nullptr, "P3 the plugin window installs the app style before measurement");
    if (installed == nullptr) return;
    auto& laf = *installed;

    for (const auto& vp : kViewports)
    {
        mc.setSize (vp.w, vp.h);
        const auto at = juce::String (vp.label);

        // --- the measurement, in design units -------------------------------
        struct Measured
        {
            juce::Component* control;
            juce::String caption;
            int design = 0;
        };
        std::vector<Measured> controls;

        {
            const float savedScale = laf.uiScale;
            laf.uiScale = 1.0f;

            std::function<void (juce::Component&)> walk =
                [&] (juce::Component& c)
            {
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    walk (*c.getChildComponent (i));

                if (! onScreen (c, mc)) return;
                if (c.getWidth() <= 0) return;

                const auto cap = captionOf (c);
                if (! cap.valid || cap.text.isEmpty()) return;

                const auto font = cap.isToggle ? laf.toggleFont (&c) : laf.buttonFont (&c);
                controls.push_back ({ &c, cap.text, laf.widthFor (&c, cap.text, font) });
            };

            walk (mc);
            laf.uiScale = savedScale;
        }

        // --- the widths the layout gave them --------------------------------
        const float scale = laf.uiScale;
        int tooNarrow = 0, clipped = 0, offGrid = 0, noTooltip = 0;
        juce::StringArray narrowList, clippedList, offGridList, noTooltipList;

        for (const auto& m : controls)
        {
            if (m.design % upic::ui_metrics::width_roles::grid != 0)
            {
                ++offGrid;
                if (offGridList.size() < 20)
                    offGridList.add (labelOf (*m.control, m.caption)
                                     + " -> " + juce::String (m.design) + " dp");
            }

            // A named drawing role (the shape presets) carries its caption
            // under its miniature shape: its width is its own role's, not
            // the text button's.
            const bool namedRole =
                dynamic_cast<juce::TextButton*> (m.control) != nullptr
                && upic::buttonIcons::compactShapeButton (
                    *dynamic_cast<juce::TextButton*> (m.control));

            const int floor = laf.roleMinimumFor (m.control);
            const int wantedFloor = (int) std::lround ((double) floor * (double) scale);

            // the card's own 1 px inset on each side is allowed.
            const int have = m.control->getWidth() + 2;

            if (have < wantedFloor)
            {
                ++tooNarrow;
                if (narrowList.size() < 20)
                    narrowList.add (labelOf (*m.control, m.caption)
                                    + " " + juce::String (m.control->getWidth())
                                    + " < " + juce::String (wantedFloor)
                                    + " [role "
                                    + upic::buttonIcons::declaredRole (*m.control)
                                    + "] at " + m.control->getBounds().toString()
                                    + " in "
                                    + (m.control->getParentComponent() != nullptr
                                           ? m.control->getParentComponent()->getBounds().toString()
                                           : juce::String ("-")));
                continue;
            }

            // The caption is whole, or the look and feel ellipsizes it. A
            // caption that does not fit its room and is NOT ellipsized
            // would be clipped by the paint, so that is the failure here.
            const int room = laf.captionRoomWidth (*m.control);
            const int textW = laf.captionTextWidth (*m.control);
            const bool ellipsized = laf.captionIsEllipsized (*m.control);

            if (room >= 0 && textW > room && ! ellipsized && ! namedRole)
            {
                ++clipped;
                if (clippedList.size() < 20)
                    clippedList.add (labelOf (*m.control, m.caption)
                                     + " " + juce::String (textW)
                                     + " > " + juce::String (room));
                continue;
            }

            // A caption that is ellipsized carries the whole caption in
            // the tooltip: the user has to be able to read it another way.
            if (ellipsized && ! tooltipOf (*m.control).contains (m.caption))
            {
                ++noTooltip;
                if (noTooltipList.size() < 20)
                    noTooltipList.add (labelOf (*m.control, m.caption)
                                       + " [" + tooltipOf (*m.control) + "]");
            }
        }

        check (! controls.empty(),
               "P3 the " + at + " viewport has controls to measure",
               juce::String ((int) controls.size()));

        check (tooNarrow == 0,
               "P3 every visible control is at least its role's width at the "
               + at + " viewport",
               narrowList.joinIntoString ("; "));

        check (clipped == 0,
               "P3 no caption is clipped at the " + at + " viewport",
               clippedList.joinIntoString ("; "));

        check (noTooltip == 0,
               "P3 every ellipsized control carries its caption in the tooltip "
               "at the " + at + " viewport",
               noTooltipList.joinIntoString ("; "));

        check (offGrid == 0,
               "P3 every measured width is on the 4 dp grid at the " + at
               + " viewport",
               offGridList.joinIntoString ("; "));
    }

    // =========================================================================
    // P6: one visual grammar for on/off.
    //
    // The indicator a toggle draws is the ROLE's, never the caption's. The
    // File and the Sieve group headers match the icon table by their
    // captions, and they are disclosures; the Sieve parameter switch matches
    // it too, and it is a tick box. A row wears ONE type step.
    // =========================================================================
    {
        namespace roles = upic::ui_metrics::control_roles;
        using upic::buttonIcons::ToggleIndicator;

        // --- the role table ------------------------------------------------
        {
            const char* const names[] = {
                roles::disclosure, roles::parameterSwitch, roles::modeToggle,
                roles::mixerSwitch, roles::tab, roles::primaryAction };
            bool apart = true;
            for (size_t i = 0; i < 6; ++i)
                for (size_t j = i + 1; j < 6; ++j)
                    if (juce::String (names[i]) == juce::String (names[j]))
                        apart = false;
            check (apart, "P6 the on/off roles are six different words");
        }

        // --- the real tree -------------------------------------------------
        std::vector<juce::Component*> all;
        collectAll (mc, all);

        // every group header is a disclosure
        {
            int headers = 0, wrong = 0;
            juce::String wrongList;
            for (auto* c : all)
            {
                if (! c->getName().endsWith ("FoldBtn")) continue;
                ++headers;
                if (! upic::buttonIcons::hasRole (*c, roles::disclosure)
                    || upic::buttonIcons::indicatorFor (*c)
                         != ToggleIndicator::disclosure)
                {
                    ++wrong;
                    if (wrongList.isEmpty()) wrongList = c->getName();
                }
            }
            check (headers > 0 && wrong == 0,
                   "P6 every group header is a disclosure",
                   juce::String (headers) + " headers"
                   + (wrongList.isEmpty() ? juce::String()
                                          : ", wrong: " + wrongList));
        }

        // the toggles the plan names: the role they declared, and the
        // indicator that role plays.
        {
            struct Expected
            {
                const char* name;
                const char* role;
                ToggleIndicator indicator;
            };
            const Expected expected[] = {
                // the mode toggles: the coloured icon plate
                { "loopBtn",         roles::modeToggle,      ToggleIndicator::iconPlate },
                { "seqBtn",          roles::modeToggle,      ToggleIndicator::iconPlate },
                { "revPlayBtn",      roles::modeToggle,      ToggleIndicator::iconPlate },
                { "pressBtn",        roles::modeToggle,      ToggleIndicator::iconPlate },
                { "scrubBtn",        roles::modeToggle,      ToggleIndicator::iconPlate },
                { "muteDragBtn",     roles::modeToggle,      ToggleIndicator::iconPlate },
                { "perfScrubToggle", roles::modeToggle,      ToggleIndicator::iconPlate },
                { "perfReverseToggle", roles::modeToggle,    ToggleIndicator::iconPlate },
                { "perfLoopToggle",  roles::modeToggle,      ToggleIndicator::iconPlate },
                // the parameter switches: the tick box. "Snap" is looked up
                // by its caption (JUCE names a button after its text, and the
                // app never renamed that one); the monitor switch carries its
                // own name, so its caption can say "Monitor".
                { "Snap",            roles::parameterSwitch, ToggleIndicator::tickBox },
                { "stepBtn",         roles::parameterSwitch, ToggleIndicator::tickBox },
                { "sieveBtn",        roles::parameterSwitch, ToggleIndicator::tickBox },
                { "monBtn",          roles::parameterSwitch, ToggleIndicator::tickBox },
                { "oscOnBtn",        roles::parameterSwitch, ToggleIndicator::tickBox },
                { "oscMcBtn",        roles::parameterSwitch, ToggleIndicator::tickBox }
            };

            int wrong = 0, missing = 0;
            juce::String wrongList, missingList;
            for (const auto& e : expected)
            {
                auto* c = findNamed (all, e.name);
                if (c == nullptr)
                {
                    ++missing;
                    if (missingList.isEmpty()) missingList = e.name;
                    continue;
                }
                if (! upic::buttonIcons::hasRole (*c, e.role)
                    || upic::buttonIcons::indicatorFor (*c) != e.indicator)
                {
                    ++wrong;
                    if (wrongList.isEmpty()) wrongList = e.name;
                }
            }
            check (missing == 0 && wrong == 0,
                   "P6 every on/off toggle declares the role the plan names",
                   (missingList.isEmpty() ? juce::String() : "missing: " + missingList)
                   + (wrongList.isEmpty() ? juce::String() : "wrong: " + wrongList));
        }

        // the mixer's M/S pair: the letter plate
        {
            int switches = 0, wrong = 0;
            juce::String wrongList;
            for (auto* c : all)
            {
                const auto name = c->getName();
                if (! name.startsWith ("perfGroupMuteBtn")
                    && ! name.startsWith ("perfGroupSoloBtn"))
                    continue;
                ++switches;
                if (! upic::buttonIcons::hasRole (*c, roles::mixerSwitch)
                    || upic::buttonIcons::indicatorFor (*c)
                         != ToggleIndicator::letterPlate)
                {
                    ++wrong;
                    if (wrongList.isEmpty()) wrongList = name;
                }
            }
            check (wrong == 0,
                   "P6 the mixer's M/S pair is the letter plate",
                   juce::String (switches) + " switches"
                   + (wrongList.isEmpty() ? juce::String()
                                          : ", wrong: " + wrongList));
        }

        // --- the caption table ----------------------------------------------
        {
            // The table itself: the shell's own keys are spelled out.
            struct Key { const char* key; const char* caption; };
            const Key keys[] = {
                { "amp", "Amplitude" },
                { "mod", "Modulation" },
                { "ch",  "Channels" },
                { "seq", "Sequences" },
                { "scrub", "Scrub settings" },
                { "file", "File" },
                { "drawing", "Drawing tools" },
                { "sieve", "Sieve" }
            };

            int wrong = 0;
            juce::String wrongList;
            for (const auto& k : keys)
            {
                const auto caption = upic::testWindowGroupCaption (k.key);
                if (caption != k.caption)
                {
                    ++wrong;
                    if (wrongList.isEmpty())
                        wrongList = juce::String (k.key) + " -> \"" + caption + "\"";
                }
            }
            check (wrong == 0,
                   "P6 the caption table spells the shell's own keys out",
                   wrongList);

            // ... and the real headers say the same word in the header, the
            // tooltip and the accessibility name.
            struct Entry { const char* fold; const char* caption; };
            const Entry entries[] = {
                { "ampFoldBtn",  "Amplitude" },
                { "modFoldBtn",  "Modulation" },
                { "chFoldBtn",   "Channels" },
                { "seqFoldBtn",  "Sequences" },
                { "drawingFoldBtn", "Drawing tools" },
                { "sieveFoldBtn", "Sieve" },
                { "scrubFoldBtn", "Scrub settings" }
            };

            int missing = 0;
            juce::String missingList;
            wrong = 0;
            missing = 0;
            wrongList.clear();
            missingList.clear();
            for (const auto& e : entries)
            {
                auto* c = findNamed (all, e.fold);
                if (c == nullptr)
                {
                    ++missing;
                    if (missingList.isEmpty()) missingList = e.fold;
                    continue;
                }
                auto* toggle = dynamic_cast<juce::ToggleButton*> (c);
                const auto caption = toggle != nullptr ? toggle->getButtonText() : juce::String();
                if (caption != e.caption
                    || ! tooltipOf (*c).contains (caption)
                    || c->getTitle() != caption)
                {
                    ++wrong;
                    if (wrongList.isEmpty())
                        wrongList = juce::String (e.fold) + " -> \"" + caption
                                  + "\" [" + tooltipOf (*c) + "]";
                }
            }
            check (missing == 0 && wrong == 0,
                   "P6 the group's caption is spelled out in the header, the "
                   "tooltip and the accessibility name",
                   (missingList.isEmpty() ? juce::String() : "missing: " + missingList)
                   + (wrongList.isEmpty() ? juce::String() : "wrong: " + wrongList));
        }

        // --- the role decides, the caption never does ------------------------
        {
            // The File and the Sieve headers match the icon table by their
            // captions - and they are still disclosures, with no plate.
            auto* fileHeader = dynamic_cast<juce::Button*> (findNamed (all, "drawingFoldBtn"));
            auto* sieveHeader = dynamic_cast<juce::Button*> (findNamed (all, "sieveFoldBtn"));
            auto* sieveSwitch = dynamic_cast<juce::Button*> (findNamed (all, "sieveBtn"));

            const bool headersOk =
                fileHeader != nullptr && sieveHeader != nullptr
                && upic::buttonIcons::indicatorFor (*fileHeader)
                     == ToggleIndicator::disclosure
                && upic::buttonIcons::indicatorFor (*sieveHeader)
                     == ToggleIndicator::disclosure
                && upic::buttonIcons::toggleDrawableFor (*fileHeader) == nullptr
                && upic::buttonIcons::toggleDrawableFor (*sieveHeader) == nullptr;

            // The Sieve switch matches the icon table too - and it is a tick
            // box, not a plate.
            const bool switchOk =
                sieveSwitch != nullptr
                && upic::buttonIcons::drawableFor (*sieveSwitch) != nullptr
                && upic::buttonIcons::indicatorFor (*sieveSwitch)
                     == ToggleIndicator::tickBox
                && upic::buttonIcons::toggleDrawableFor (*sieveSwitch) == nullptr;

            check (headersOk && switchOk,
                   "P6 the File and Sieve headers are disclosures and the Sieve "
                   "switch is a tick box, whatever their captions say");
        }

        // A toggle with no role wears the plain tick box, even when its
        // caption is in the icon table: the role is never guessed.
        {
            juce::ToggleButton fileHeader { "File" };
            juce::ToggleButton sieveSwitch { "Sieve" };
            juce::ToggleButton loopToggle { "Loop" };

            check (upic::buttonIcons::indicatorFor (fileHeader)
                       == ToggleIndicator::tickBox
                   && upic::buttonIcons::indicatorFor (sieveSwitch)
                       == ToggleIndicator::tickBox
                   && upic::buttonIcons::indicatorFor (loopToggle)
                       == ToggleIndicator::tickBox,
                   "P6 a toggle with no role wears the tick box, whatever its "
                   "caption says");

            // ... and the role is the only thing that changes the indicator.
            upic::buttonIcons::declareRole (fileHeader, roles::disclosure);
            upic::buttonIcons::declareRole (sieveSwitch, roles::parameterSwitch);
            upic::buttonIcons::declareRole (loopToggle, roles::modeToggle);
            check (upic::buttonIcons::indicatorFor (fileHeader)
                       == ToggleIndicator::disclosure
                   && upic::buttonIcons::indicatorFor (sieveSwitch)
                       == ToggleIndicator::tickBox
                   && upic::buttonIcons::indicatorFor (loopToggle)
                       == ToggleIndicator::iconPlate,
                   "P6 the role alone decides the indicator");
        }

        // --- one type step per row -------------------------------------------
        {
            namespace steps = upic::ui_metrics::type_steps;

            check (upic::exactlyEqual (upic::type_theme::look().interactive.size, 15.0f)
                   && upic::exactlyEqual (upic::type_theme::look().primary.size, 16.0f),
                   "P6 the two control steps are the interactive 15 and the "
                   "primary 16");

            // Every declared row wears ONE step, and a row with a primary
            // action wears the primary step.
            std::map<juce::String, std::vector<juce::Component*>> rows;
            for (auto* c : all)
            {
                const auto row = upic::buttonIcons::actionRowOf (*c);
                if (row.isEmpty()) continue;
                rows[row].push_back (c);
            }

            int mixed = 0, wrongPrimary = 0, stray = 0;
            juce::String mixedList, strayList;

            for (const auto& row : rows)
            {
                const auto step = upic::buttonIcons::declaredTypeStep (*row.second.front());
                bool hasPrimary = false;
                for (auto* c : row.second)
                {
                    if (upic::buttonIcons::declaredTypeStep (*c) != step) ++mixed;
                    if (upic::buttonIcons::hasRole (*c, roles::primaryAction))
                        hasPrimary = true;
                }
                if (hasPrimary && step != juce::String (steps::primary))
                    ++wrongPrimary;
            }

            // A control that wears the primary step is in a row that holds a
            // primary action - the primary step never appears on its own.
            for (auto* c : all)
            {
                if (upic::buttonIcons::declaredTypeStep (*c)
                    != juce::String (steps::primary))
                    continue;
                const auto row = upic::buttonIcons::actionRowOf (*c);
                bool inPrimaryRow = false;
                if (auto it = rows.find (row); it != rows.end())
                    for (auto* member : it->second)
                        if (upic::buttonIcons::hasRole (*member, roles::primaryAction))
                            inPrimaryRow = true;
                if (! inPrimaryRow)
                {
                    ++stray;
                    if (strayList.isEmpty()) strayList = c->getName();
                }
            }

            check (mixed == 0 && wrongPrimary == 0,
                   "P6 no row mixes the two type steps",
                   juce::String ((int) rows.size()) + " rows"
                   + (mixedList.isEmpty() ? juce::String() : ", mixed: " + mixedList));

            check (stray == 0,
                   "P6 the primary step only appears on a row that holds a "
                   "primary action",
                   strayList);

            // ... and the paint follows: the controls of one row draw their
            // captions at the same height.
            if (auto* controlLook = dynamic_cast<upic::UpicLookAndFeel*> (&mc.getLookAndFeel()))
            {
                int uneven = 0;
                juce::String unevenList;
                for (const auto& row : rows)
                {
                    float height = -1.0f;
                    for (auto* c : row.second)
                    {
                        const auto font = dynamic_cast<juce::ToggleButton*> (c) != nullptr
                                            ? controlLook->toggleFont (c) : controlLook->buttonFont (c);
                        if (height < 0.0f) height = font.getHeight();
                        else if (std::abs (height - font.getHeight()) > 0.01f)
                        {
                            ++uneven;
                            if (unevenList.isEmpty()) unevenList = c->getName();
                        }
                    }
                }
                check (uneven == 0,
                       "P6 a row's controls draw their captions at the same "
                       "height",
                       unevenList);
            }

            // --- U11: the tree a screen reader is handed --------------------
            // The workshops the original system served included blind children,
            // who were told what lay under their hands (Médigue :122;
            // Simon-2020 :5-10). JUCE reads a control's name from
            // Component::getTitle(); a control without one is announced as
            // "slider", "combo box", nothing - which is no use to anyone who
            // cannot see the row it sits in.
            {
                int anonymous = 0;
                juce::String who;
                for (auto* c : all)
                {
                    if (c == nullptr || ! upic::a11y::isInteractive (*c)) continue;
                    if (c->getTitle().isNotEmpty()) continue;
                    ++anonymous;
                    if (who.isNotEmpty()) who += ", ";
                    int depth = 0;
                    juce::String place = "the shell";
                    for (auto* p = c->getParentComponent(); p != nullptr;
                         p = p->getParentComponent())
                        { ++depth; if (place == "the shell" && p->getName().isNotEmpty())
                              place = p->getName(); }
                    // which panel it lives in, read off the tree: the ancestors'
                    // dynamic types, innermost last. A control with no caption
                    // anywhere near it is found by where it sits.
                    juce::String chain;
                    std::vector<juce::Component*> ups;
                    for (auto* p = c->getParentComponent(); p != nullptr;
                         p = p->getParentComponent())
                        ups.push_back (p);
                    for (auto it = ups.rbegin(); it != ups.rend(); ++it)
                    {
                        const auto* ancestor = *it;
                        juce::String typeName (typeid (*ancestor).name());
                        if (typeName.startsWith (".class")) typeName = typeName.substring (6);
                        if (typeName.endsWith ("@@")) typeName = typeName.substring (0, typeName.length() - 2);
                        chain += ">" + (typeName.isNotEmpty() ? typeName : juce::String ("?"));
                    }
                    who += (c->getName().isNotEmpty ()
                                ? c->getName()
                                : (dynamic_cast<juce::Slider*> (c) != nullptr ? "a slider"
                                   : dynamic_cast<juce::ComboBox*> (c) != nullptr ? "a combo"
                                                                                  : "a button"))
                         + " in " + place + " @" + juce::String (depth) + " " + chain
                         + " @" + juce::String (c->getX()) + "," + juce::String (c->getY())
                         + " " + juce::String (c->getWidth()) + "x" + juce::String (c->getHeight());
                    if (auto* box = dynamic_cast<juce::ComboBox*> (c))
                        who += " [" + juce::String (box->getNumItems()) + " items: "
                             + (box->getNumItems() > 0
                                    ? box->getItemText (0) + " / " + box->getItemText (
                                          juce::jmin (1, box->getNumItems() - 1))
                                    : juce::String (box->getTextWhenNothingSelected())) + "]";
                }
                check (anonymous == 0,
                       "U11 every slider, combo and button has a name a reader "
                       "can say",
                       juce::String (anonymous) + " nameless: " + who);
            }

            // --- U11: the plates whose caption is an abbreviation ------------
            // A nameless control is one problem; a control whose name is a
            // three-letter clip is another, and the sweep above cannot see it,
            // because the caption *is* a name. The shape plates are measured to
            // their caption column and their captions are pinned by name, so
            // the whole word goes to the title - which is what JUCE announces.
            {
                struct Spell { const char* name; const char* caption;
                               const char* reader; };
                const Spell spells[] = {
                    { "Saw",    "Saw",    "Sawtooth wave" },
                    { "Sqr",    "Sqr",    "Square wave" },
                    { "Tri",    "Tri",    "Triangle wave" },
                    { "Smooth", "Smooth", "Smooth the wave three times" },
                    { "Norm",   "Norm",   "Normalise the wave to full level" },
                    { "Perc",   "Perc",   "Percussive envelope" }
                };
                int wrong = 0;
                juce::String detail;
                for (const auto& e : spells)
                {
                    auto* b = dynamic_cast<juce::TextButton*> (findNamed (all, e.name));
                    if (b == nullptr)
                    {
                        ++wrong;
                        detail << e.name << ": missing  ";
                        continue;
                    }
                    if (b->getButtonText() != e.caption)
                    {
                        ++wrong;
                        detail << e.name << ": caption " << b->getButtonText() << "  ";
                    }
                    if (b->getTitle() != e.reader)
                    {
                        ++wrong;
                        detail << e.name << ": title \"" << b->getTitle() << "\"  ";
                    }
                }
                check (wrong == 0,
                       "U11 the shape plates say the whole word to a reader",
                       detail.trim());
            }

            // --- U11: the Performance page, which is its own subtree ---------
            // The acceptance the backlog names covers the performance shell,
            // not only the editor: it is built as a plain Component (no window
            // of its own) and is only in the tree while it is open, so the
            // check builds one and reads it the same way.
            {
                PerformanceView perf;
                perf.setGroups ({ { "Group 1" } });
                perf.setBounds (0, 0, 1280, 800);
                perf.setVisible (true);
                upic::a11y::nameEverything (perf);
                const int nameless = upic::a11y::countAnonymous (perf);
                juce::String detail;
                if (nameless != 0)
                {
                    std::vector<juce::Component*> tree;
                    upic::a11y::collect (perf, tree);
                    for (auto* c : tree)
                        if (c != nullptr && upic::a11y::isInteractive (*c)
                            && c->getTitle().isEmpty() && c->isVisible())
                        {
                            if (detail.isNotEmpty()) detail += ", ";
                            detail += (c->getName().isNotEmpty() ? c->getName()
                                    : (dynamic_cast<juce::Slider*> (c) != nullptr ? "a slider"
                                       : dynamic_cast<juce::ComboBox*> (c) != nullptr ? "a combo"
                                                                                      : "a button"))
                                   + " @" + juce::String (c->getX()) + ","
                                   + juce::String (c->getY());
                        }
                }
                check (nameless == 0,
                       "U11 the performance page names its controls too",
                       juce::String (nameless) + " nameless: " + detail);

                // and the mixer's letter plates are named by what they do, not
                // by the letter drawn in the plate
                std::vector<juce::Component*> tree;
                upic::a11y::collect (perf, tree);
                auto readerOf = [&tree] (const juce::String& n) -> juce::String
                {
                    auto* c = findNamed (tree, n);
                    return c != nullptr ? c->getTitle() : juce::String ("<missing>");
                };
                check (readerOf ("perfGroupMuteBtn0") == "Silence the group"
                       && readerOf ("perfGroupSoloBtn0") == "Play only this group",
                       "U11 the mixer's M/S plates say the sentence to a reader",
                       readerOf ("perfGroupMuteBtn0") + " / "
                       + readerOf ("perfGroupSoloBtn0"));
            }

            // where a name comes from, when the control shipped without one
            {
                juce::Slider tipped;
                tipped.setTooltip ("Peak level\nthe loudest the arc ever gets");
                check (upic::a11y::nameFor (tipped) == "Peak level",
                       "U11 the first line of the tooltip is the name, not the "
                       "essay",
                       upic::a11y::nameFor (tipped));

                juce::TextButton captioned;
                captioned.setButtonText ("Solo");
                juce::Slider identified;
                identified.setName ("ampGrainKnob");
                check (upic::a11y::nameFor (captioned) == "Solo"
                       && upic::a11y::nameFor (identified) == "amp Grain Knob",
                       "U11 a control's own words come before its identifier",
                       upic::a11y::nameFor (identified));

                juce::Component nothing;
                check (upic::a11y::nameEverything (nothing) == 0,
                       "U11 the pass invents a name where there are no words "
                       "to borrow");
            }

            // the canvas is not a control, so it is named by hand
            if (auto* canvas = findNamed (all, "score"))
                check (canvas->getTitle().isNotEmpty()
                       && canvas->getDescription().isNotEmpty(),
                       "U11 the drawing says what it holds and how to hear it",
                       canvas->getTitle() + " / " + canvas->getDescription());
            else
                check (false, "U11 the drawing says what it holds and how to "
                              "hear it", "no component named score");
        }
    }
}
