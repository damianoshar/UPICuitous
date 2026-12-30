#include <JuceHeader.h>
#include "../MainComponent.h"
#include "../BottomLayoutEngine.h"
#include "../UiMetrics.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

//==============================================================================
// R1.2: the bottom half of the layout, before its geometry moves.
//
// The card engine (R1.1) took the toolbar. The next extraction takes the
// panels below it: the editors and their library rows, the view bar, the
// voice controls, the tab strip, the arc list and the workspace. This suite
// writes down what those panels do today, in the same structural style as
// the R0.1 layout characterization: relations (inside the window, under the
// canvas, in a row or a column, no overlap), not golden pixels.
//
// Two of the viewports are portrait on purpose. The voice controls are a
// slim strip in landscape and a side column in portrait, and the two editors
// sit side by side when there is room and stack when there is not - none of
// the five R0.1 viewports reaches the portrait branches.

namespace
{
    struct BottomViewport { int w, h; const char* label; };
    const BottomViewport kBottomViewports[] = {
        { 1600, 1000, "desktop" },
        { 1280,  800, "default" },
        { 1024,  700, "compact" },
        {  800,  600, "tablet" },
        {  460,  360, "minimum" },
        {  640,  400, "small" },
        {  700,  900, "portrait" },
        {  460, 1400, "tall portrait" },
        // P5: the viewport matrix. The pair that straddles the hints
        // threshold, the pair that straddles the diagonal and the sizes
        // the plan names.
        {  819,  699, "below the hints threshold" },
        {  820,  700, "at the hints threshold" },
        { 1000, 1001, "square (tall)" },
        { 1001, 1000, "square (wide)" }
    };

    juce::Rectangle<int> windowOf (const MainComponent& mc)
    {
        return { 0, 0, mc.getWidth(), mc.getHeight() };
    }

    juce::Component* findComponentByName (juce::Component& c, const juce::String& name)
    {
        if (c.getName() == name) return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findComponentByName (*c.getChildComponent (i), name))
                return r;
        return nullptr;
    }

    /** The width the bottom layout gets: the window without the shell's own
        margin (the same area the engine is given). */
    int bottomAreaWidth (int windowWidth)
    {
        return windowWidth - 2 * upic::ui_metrics::shellMargin;
    }
}

void upic::runBottomLayoutCharacterizationChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // Two pages, so the workspace checks have something to open. The arcs
    // are there so the arc list's rows have a document to describe.
    const juce::String piece =
        "{\"master\":1,\"pages\":["
        "{\"duration\":30,\"nextArcId\":3,\"arcs\":["
        "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0.8,"
        "\"points\":[{\"t\":0,\"f\":220},{\"t\":15,\"f\":440}]},"
        "{\"id\":2,\"mode\":0,\"waveformId\":2,\"envelopeId\":2,\"intensity\":0.5,"
        "\"points\":[{\"t\":5,\"f\":110},{\"t\":25,\"f\":330}]}]},"
        "{\"duration\":20,\"nextArcId\":1,\"arcs\":[]}]}";

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    // U7m: the load and the count are sequenced, not raced - check()'s three arguments
    // have unspecified evaluation order, and a detail built inline read the model before
    // the load had run (it printed 1 page(s) over a two-page piece).
    const bool loaded = mc.loadFromVar (juce::JSON::parse (piece));
    const int pageCount = SelfTestAccess::pageCount (mc);
    check (loaded,
           "R1.2 the bottom layout's piece loads",
           juce::String (pageCount) + " page(s)");

    // --- every viewport: the panels tile the window -------------------------
    for (const auto& vp : kBottomViewports)
    {
        mc.setSize (vp.w, vp.h);
        const auto at = juce::String (vp.label);
        const auto window = windowOf (mc);
        const auto score = SelfTestAccess::scoreBounds (mc);
        const auto viewBar = SelfTestAccess::viewBarBounds (mc);
        const auto wave = SelfTestAccess::waveEditorBounds (mc);
        const auto env = SelfTestAccess::envelopeEditorBounds (mc);
        const auto voice = SelfTestAccess::voiceLabelBounds (mc);
        const auto waveLib = SelfTestAccess::waveLibraryBounds (mc);
        const auto envLib = SelfTestAccess::envelopeLibraryBounds (mc);
        const bool bothEditors = SelfTestAccess::waveEditorVisible (mc)
                              && SelfTestAccess::envelopeEditorVisible (mc);

        check (! score.isEmpty() && window.contains (score),
               "R1.2 the canvas has room at " + at + " size",
               score.toString());

        check (! viewBar.isEmpty() && window.contains (viewBar)
               && viewBar.getY() >= score.getBottom(),
               "R1.2 the view bar sits under the canvas at " + at + " size",
               score.toString() + " / " + viewBar.toString());

        check (bothEditors && ! wave.isEmpty() && window.contains (wave)
               && wave.getY() >= viewBar.getBottom()
               && ! wave.intersects (score) && ! wave.intersects (env),
               "R1.2 the wave editor sits under the view bar at " + at + " size",
               wave.toString() + " / " + env.toString());

        check (bothEditors && ! env.isEmpty() && window.contains (env)
               && env.getY() >= viewBar.getBottom()
               && ! env.intersects (score),
               "R1.2 the envelope editor sits under the view bar at " + at + " size",
               env.toString());

        check (waveLib.getWidth() == wave.getWidth()
               && waveLib.getY() < wave.getY() && waveLib.getBottom() <= wave.getY()
               && envLib.getWidth() == env.getWidth()
               && envLib.getY() < env.getY() && envLib.getBottom() <= env.getY(),
               "R1.2 each library row sits above its editor at " + at + " size",
               waveLib.toString() + " / " + wave.toString() + " / "
                 + envLib.toString() + " / " + env.toString());

        // the tab strip's controls sit directly above the canvas; a row that
        // is full hides the arc toggle rather than crushing it
        if (auto* arcToggle = findComponentByName (mc, "arcListBtn"))
        {
            const bool shown = arcToggle->isVisible();
            check (! arcToggle->getBounds().isEmpty()
                   && (! shown || arcToggle->getBounds().getBottom() <= score.getY()),
                   "R1.2 the tab strip's arc toggle sits above the canvas at " + at + " size",
                   (shown ? juce::String ("shown ") : juce::String ("hidden at this width "))
                     + arcToggle->getBounds().toString() + " / " + score.toString());
        }
        else
        {
            check (false, "R1.2 the tab strip's arc toggle sits above the canvas at " + at + " size",
                   "no arcListBtn");
        }

        // the voice controls: P5 puts them where the measured budget says,
        // not where the window's shape says. A strip is one row, a wrapped
        // strip is two rows under the editors, and a column stands beside
        // them.
        juce::Rectangle<int> vb[5];
        bool allVoice = ! voice.isEmpty() && window.contains (voice);
        for (int i = 0; i < 5; ++i)
        {
            vb[i] = SelfTestAccess::voiceButtonBounds (mc, i);
            allVoice = allVoice && ! vb[i].isEmpty() && window.contains (vb[i]);
        }

        namespace resp = upic::ui_metrics::responsive;
        const float scale = juce::jmax (0.01f, SelfTestAccess::layoutScale (mc));
        const int areaW = bottomAreaWidth (vp.w);
        const auto arrangement = upic::layout::voiceArrangementFor (
            areaW, scale);

        {
            bool ok = allVoice;
            juce::String detail;
            if (arrangement == upic::layout::VoiceArrangement::strip)
            {
                // one row: the label and the five buttons, left to right
                ok = ok && voice.getRight() <= vb[0].getX()
                     && vb[0].getY() == vb[4].getY()
                     && vb[0].getX() < vb[1].getX() && vb[1].getX() < vb[2].getX()
                     && vb[2].getX() < vb[3].getX() && vb[3].getX() < vb[4].getX();
            }
            else
            {
                // two rows: the label and three buttons, then two buttons
                ok = ok && voice.getRight() <= vb[0].getX()
                     && vb[0].getY() == vb[1].getY() && vb[1].getY() == vb[2].getY()
                     && vb[0].getX() < vb[1].getX() && vb[1].getX() < vb[2].getX()
                     && vb[3].getY() == vb[4].getY()
                     && vb[3].getX() < vb[4].getX()
                     && vb[3].getY() > vb[2].getY();
            }
            if (! ok)
                detail << "expected " << (int) arrangement << ": " << voice.toString()
                       << " / " << vb[0].toString() << " / " << vb[3].toString();
            check (ok, "P5 the voice controls follow the measured budget at " + at + " size",
                   detail.trim());
        }

        // P5: a voice button is at least 64 dp wide - the strip wraps
        // before it crushes one.
        {
            bool wide = true;
            juce::String detail;
            for (int i = 0; i < 5; ++i)
            {
                const int dp = (int) std::lround ((float) vb[i].getWidth() / scale);
                if (dp < resp::voiceButtonMin)
                {
                    wide = false;
                    detail << "button " << i << " is " << dp << " dp  ";
                }
            }
            check (wide, "P5 every voice button is at least 64 dp at " + at + " size",
                   detail.trim());
        }

        // P5: the editors always share one row, side by side, at every
        // width.
        if (bothEditors)
        {
            const bool sideBySide = wave.getY() == env.getY()
                                 && wave.getRight() <= env.getX();
            check (sideBySide,
                   "P5 the editors sit side by side at " + at + " size",
                   wave.toString() + " / " + env.toString());
        }

        // R1.2: the wide portrait window still has the room for two columns.
        //
        // P5: the narrow portrait window does not stack the editors any
        // more - the shape does not decide that, the measured budget does
        // (the check above compares the layout with the budget at every
        // viewport, and the engine's own two shapes are checked below).
        if (bothEditors && vp.w == 700 && vp.h == 900)
        {
            check (wave.getY() == env.getY() && wave.getRight() <= env.getX()
                   && wave.getHeight() == env.getHeight(),
                   "R1.2 the editors sit side by side in a wide portrait window",
                   wave.toString() + " / " + env.toString());
        }
    }

    // --- P5: the editors keep one row, from the engine's own budget -------
    // The editors always share the row side by side. When the row cannot
    // hold two columns at their minimum width they split it in half
    // instead of stacking.
    {
        upic::layout::BottomLayoutConstraints spec;
        spec.scale = 1.0f;
        spec.waveEditor = true;
        spec.envelopeEditor = true;

        spec.area = { 0, 0, 400, 600 };
        const auto narrow = upic::layout::layoutBottom (spec);
        check (narrow.editorsSideBySide
               && narrow.waveEditor.editor.getRight()
                    <= narrow.envelopeEditor.editor.x
               && narrow.waveEditor.editor.w
                    == narrow.envelopeEditor.editor.w,
               "P5 the editors split a narrow row in half instead of stacking",
               juce::String (narrow.waveEditor.editor.x) + ","
                 + juce::String (narrow.waveEditor.editor.y) + " / "
                 + juce::String (narrow.envelopeEditor.editor.x) + ","
                 + juce::String (narrow.envelopeEditor.editor.y));
        spec.area = { 0, 0, 900, 600 };
        const auto wide = upic::layout::layoutBottom (spec);
        check (wide.editorsSideBySide
               && wide.waveEditor.editor.getRight()
                    <= wide.envelopeEditor.editor.x,
               "P5 the editors stand side by side when the budget has room for two columns",
               juce::String (wide.waveEditor.editor.x) + ","
                 + juce::String (wide.waveEditor.editor.y) + " / "
                 + juce::String (wide.envelopeEditor.editor.x) + ","
                 + juce::String (wide.envelopeEditor.editor.y));
    }

    // --- P5: the square window does not flip ---------------------------------
    // The arrangement is a budget, so the two windows that straddle the
    // diagonal get the same answer.
    {
        auto shapeAt = [&] (int w, int h, upic::layout::VoiceArrangement& arrangement)
        {
            mc.setSize (w, h);
            const float scale = SelfTestAccess::layoutScale (mc);
            arrangement = upic::layout::voiceArrangementFor (
                bottomAreaWidth (w), scale);
            // the shape: how many rows the five buttons stand in
            juce::Rectangle<int> vb[5];
            for (int i = 0; i < 5; ++i)
                vb[i] = SelfTestAccess::voiceButtonBounds (mc, i);
            int rows = 1;
            for (int i = 1; i < 5; ++i)
                if (vb[i].getY() != vb[0].getY()) ++rows;
            return rows;
        };

        upic::layout::VoiceArrangement tallArrangement = {}, wideArrangement = {};
        const int tallRows = shapeAt (1000, 1001, tallArrangement);
        const int wideRows = shapeAt (1001, 1000, wideArrangement);

        check (tallArrangement == wideArrangement && tallRows == wideRows,
               "P5 the square window does not flip the voice arrangement",
               juce::String ((int) tallArrangement) + " / "
                 + juce::String ((int) wideArrangement) + ", "
                 + juce::String (tallRows) + " / " + juce::String (wideRows)
                 + " row(s)");
    }

    // --- P5: the hints panel has a place at every size ----------------------
    {
        SelfTestAccess::setShowHints (mc, true);

        mc.setSize (820, 700);
        check (SelfTestAccess::hintsSidebarVisible (mc)
               && ! SelfTestAccess::hintsDrawerVisible (mc),
               "P5 a window that can hold the column shows the hints column",
               juce::String (SelfTestAccess::hintsSidebarVisible (mc) ? 1 : 0) + " / "
                 + juce::String (SelfTestAccess::hintsDrawerVisible (mc) ? 1 : 0));

        mc.setSize (819, 699);
        check (! SelfTestAccess::hintsSidebarVisible (mc)
               && SelfTestAccess::hintsDrawerVisible (mc),
               "P5 a window that cannot hold the column shows the hints drawer",
               juce::String (SelfTestAccess::hintsSidebarVisible (mc) ? 1 : 0) + " / "
                 + juce::String (SelfTestAccess::hintsDrawerVisible (mc) ? 1 : 0));

        // the toggle never reads "on" with nothing on the screen
        bool honest = true;
        juce::String detail;
        for (const auto& vp : kBottomViewports)
        {
            mc.setSize (vp.w, vp.h);
            const bool on = SelfTestAccess::hintsToggleOn (mc);
            const bool shown = SelfTestAccess::hintsSidebarVisible (mc)
                            || SelfTestAccess::hintsDrawerVisible (mc);
            if (on && ! shown)
            {
                honest = false;
                detail << vp.label << "  ";
            }
        }
        check (honest, "P5 the hints toggle is never 'on' with no surface",
               detail.trim());

        // and the drawer can be closed: it follows the toggle
        SelfTestAccess::setShowHints (mc, false);
        check (! SelfTestAccess::hintsDrawerVisible (mc)
               && ! SelfTestAccess::hintsSidebarVisible (mc),
               "P5 turning the hints off closes the drawer");
        SelfTestAccess::setShowHints (mc, true);
    }

    // --- P5: the arc list's toggle follows its panel -------------------------
    {
        namespace resp = upic::ui_metrics::responsive;
        mc.setSize (1280, 800);
        SelfTestAccess::setArcListVisible (mc, true);
        check (SelfTestAccess::arcListPanelVisible (mc)
               && SelfTestAccess::arcListToggleOn (mc),
               "P5 the arc list shows when there is room for it",
               juce::String (SelfTestAccess::arcListPanelBounds (mc).toString()));

        // a canvas that cannot keep its minimum beside the panel turns the
        // panel (and the toggle) off. The window is tall on purpose: the
        // fit-shrink only shrinks for the height, and a shrunken layout
        // would need a narrower panel as well.
        mc.setSize (430, 3000);
        const float s = SelfTestAccess::layoutScale (mc);
        const int areaW = bottomAreaWidth (430);
        const int panelW = juce::jmin ((int) std::lround ((float) resp::arcListMaxWidth * s),
                                       juce::jmax (0, areaW
                                           - (int) std::lround ((float) resp::arcListCanvasMin * s)));
        const bool wantFits = panelW
                           >= (int) std::lround ((float) resp::arcListMinWidth * s);
        check (! wantFits,
               "P5 the arc list has no room in a narrow window",
               juce::String (panelW) + " px for the panel, scale "
                 + juce::String (s, 3));
        check (! SelfTestAccess::arcListFits (mc),
               "P5 the shell knows that the arc list does not fit");
        const bool panelHidden = ! SelfTestAccess::arcListPanelVisible (mc);
        const bool toggleOff = ! SelfTestAccess::arcListToggleOn (mc);
        check (panelHidden && toggleOff,
               "P5 the arc list's toggle is off when the panel cannot fit",
               juce::String (panelHidden ? 1 : 0) + " / "
                 + juce::String (toggleOff ? 1 : 0));
        check (! SelfTestAccess::arcListToggleOn (mc)
               || SelfTestAccess::arcListPanelVisible (mc),
               "P5 the arc list's toggle is never 'on' with no panel");

        // the engine's own answer: a canvas that is too narrow for the
        // panel's minimum says so, whether the panel was asked for or not
        {
            upic::layout::BottomLayoutConstraints spec;
            spec.area = { 0, 0, 400, 600 };
            spec.scale = 1.0f;
            spec.arcList = true;
            const auto narrow = upic::layout::layoutBottom (spec);
            check (! narrow.arcListFits && ! narrow.arcListVisible,
                   "P5 the engine says when the arc list cannot fit",
                   juce::String (narrow.arcListFits ? 1 : 0));
        }

        mc.setSize (1280, 800);
        SelfTestAccess::setArcListVisible (mc, false);
    }

    // --- the editor toggles --------------------------------------------------
    {
        mc.setSize (1280, 800);
        const auto bothScore = SelfTestAccess::scoreBounds (mc);
        const auto bothWave = SelfTestAccess::waveEditorBounds (mc);

        SelfTestAccess::setEditorsVisible (mc, false, false);
        const auto noScore = SelfTestAccess::scoreBounds (mc);
        check (noScore.getHeight() > bothScore.getHeight(),
               "R1.2 hiding both editors gives the canvas their height",
               bothScore.toString() + " -> " + noScore.toString());
        check (! SelfTestAccess::waveEditorVisible (mc) && ! SelfTestAccess::envelopeEditorVisible (mc),
               "R1.2 both editors can be hidden on their own");
        check (SelfTestAccess::voiceButtonBounds (mc, 0).getY() >= noScore.getBottom()
               && SelfTestAccess::viewBarBounds (mc).getY() >= noScore.getBottom(),
               "R1.2 with no editors the voice strip sits under the canvas",
               SelfTestAccess::voiceButtonBounds (mc, 0).toString() + " / "
                 + SelfTestAccess::viewBarBounds (mc).toString());

        SelfTestAccess::setEditorsVisible (mc, true, false);
        const auto oneWave = SelfTestAccess::waveEditorBounds (mc);
        check (SelfTestAccess::waveEditorVisible (mc) && ! SelfTestAccess::envelopeEditorVisible (mc),
               "R1.2 the envelope editor can be hidden on its own");
        check (oneWave.getWidth() > bothWave.getWidth()
               && oneWave.getX() <= bothWave.getX()
               && oneWave.getRight() >= bothWave.getRight(),
               "R1.2 one editor takes the width the two shared",
               bothWave.toString() + " -> " + oneWave.toString());

        SelfTestAccess::setEditorsVisible (mc, true, true);
    }

    // --- the focus views -----------------------------------------------------
    {
        mc.setSize (1280, 800);
        const auto normalScore = SelfTestAccess::scoreBounds (mc);
        const auto normalWave = SelfTestAccess::waveEditorBounds (mc);

        mc.setFocusedPanel (MainComponent::FocusPanel::score);
        const auto focusScore = SelfTestAccess::scoreBounds (mc);
        auto* exit = findComponentByName (mc, "scoreFocusBtn");
        check (SelfTestAccess::scoreVisible (mc) && ! focusScore.isEmpty()
               && windowOf (mc).contains (focusScore)
               && focusScore.getHeight() > normalScore.getHeight(),
               "R1.2 the score focus gives the canvas the whole area",
               normalScore.toString() + " -> " + focusScore.toString());
        check (exit != nullptr && exit->isVisible()
               && windowOf (mc).contains (exit->getBounds()),
               "P1 the score focus always has a visible Exit",
               exit != nullptr ? exit->getBounds().toString() : juce::String ("missing"));
        check (SelfTestAccess::viewBarVisible (mc)
               && SelfTestAccess::viewBarBounds (mc).getY() >= focusScore.getBottom(),
               "R1.2 the score focus keeps the view bar under the canvas",
               SelfTestAccess::viewBarBounds (mc).toString());
        check (! SelfTestAccess::waveEditorVisible (mc) && ! SelfTestAccess::envelopeEditorVisible (mc),
               "R1.2 the score focus hides the editors");

        mc.setSize (460, 360);
        exit = findComponentByName (mc, "scoreFocusBtn");
        check (exit != nullptr && exit->isVisible()
               && windowOf (mc).contains (exit->getBounds()),
               "P1 the score focus keeps an Exit at the minimum window",
               exit != nullptr ? exit->getBounds().toString() : juce::String ("missing"));

        mc.setSize (1280, 800);
        mc.setFocusedPanel (MainComponent::FocusPanel::wave);
        check (SelfTestAccess::waveEditorVisible (mc) && ! SelfTestAccess::scoreVisible (mc)
               && ! SelfTestAccess::viewBarVisible (mc),
               "R1.2 the wave focus shows only the wave editor");
        check (SelfTestAccess::waveEditorBounds (mc).getHeight() > normalWave.getHeight(),
               "R1.2 the wave focus gives the editor the whole area",
               normalWave.toString() + " -> "
                 + SelfTestAccess::waveEditorBounds (mc).toString());

        mc.setFocusedPanel (MainComponent::FocusPanel::none);
    }

    // --- P1: the Exit geometry is one rule -----------------------------------
    {
        // P3: the strip's cells are measured by the shell, so the suite
        // names them here. The focus button has the highest priority: it
        // keeps its 64 dp cell while the lower priority cells go.
        upic::layout::TabStripWidths widths;
        widths.osc = 64; widths.sample = 76; widths.live = 56; widths.pm = 64;
        widths.bank = 58;
        widths.hints = 64; widths.env = 56; widths.wave = 64;
        widths.workspace = 88; widths.arcList = 64;
        widths.close = 64; widths.closeIcon = 32;

        const auto wideTabs = upic::layout::layoutTabStrip ({ 0, 0, 800, 26 }, 1.0f,
                                                             widths);
        check (wideTabs.scoreFocusVisible && ! wideTabs.scoreFocusIconOnly
               && wideTabs.scoreFocus.w == 62,
               "P1 the tab strip reserves the 64 dp Exit",
               juce::String (wideTabs.scoreFocus.w) + " dp");

        // a row that cannot hold the 64 dp cell at all: the focus button
        // falls back to its 32 dp icon-only cell (it is never hidden).
        const auto narrowTabs = upic::layout::layoutTabStrip ({ 0, 0, 60, 26 }, 1.0f,
                                                               widths);
        check (narrowTabs.scoreFocusVisible && narrowTabs.scoreFocusIconOnly
               && narrowTabs.scoreFocus.w == 30,
               "P1 the tab strip falls back to the 32 dp icon-only Exit",
               juce::String (narrowTabs.scoreFocus.w) + " dp");

        // P3: a row that is too narrow for every cell hides them in the
        // priority order - the arc list and the workspace first, then the
        // view toggles, then the material tabs added last. The first three
        // material tabs and the focus button stay.
        const auto tightTabs = upic::layout::layoutTabStrip ({ 0, 0, 300, 26 }, 1.0f,
                                                              widths);
        check (! tightTabs.arcListVisible && ! tightTabs.workspaceVisible
               && ! tightTabs.waveVisible && ! tightTabs.envVisible
               && ! tightTabs.hintsVisible && ! tightTabs.pmVisible
               && ! tightTabs.bankVisible
               && tightTabs.oscVisible && tightTabs.sampleVisible
               && tightTabs.liveVisible && tightTabs.scoreFocusVisible
               && ! tightTabs.scoreFocusIconOnly,
               "P3 the tab strip hides the low priority cells first",
               juce::String (tightTabs.scoreFocus.w) + " dp exit");

        // U9h: the bank is the material tab the strip gives up first, so a row
        // that still shows PM shows no bank - the strip can never read as
        // "Osc, Sample, Live, Bank", which would call the bank the fourth
        // material and undo the gap the mode number 4 already keeps.
        const auto midTabs = upic::layout::layoutTabStrip ({ 0, 0, 350, 26 }, 1.0f,
                                                            widths);
        check (midTabs.pmVisible && ! midTabs.bankVisible
               && ! midTabs.hintsVisible
               && midTabs.oscVisible && midTabs.liveVisible
               && midTabs.scoreFocusVisible && ! midTabs.scoreFocusIconOnly,
               "U9h the tab strip gives up the bank tab before the PM tab",
               juce::String (midTabs.bankVisible ? "bank shown" : "bank hidden") + ", "
                 + (midTabs.pmVisible ? "PM shown" : "PM hidden"));

        const auto wideEd = upic::layout::layoutEditorColumn (
                                { 0, 0, 200, 100 }, 1.0f, { 30, 30 }, true);
        const auto narrowEd = upic::layout::layoutEditorColumn (
                                  { 0, 0, 50, 100 }, 1.0f, { 30 }, true);
        check (! wideEd.focusButtonIconOnly && wideEd.focusButton.w == 62
               && narrowEd.focusButtonIconOnly && narrowEd.focusButton.w == 30,
               "P1 the editor column follows the same 64/32 Exit rule",
               juce::String (wideEd.focusButton.w) + " / "
                 + juce::String (narrowEd.focusButton.w) + " dp");
    }

    // --- the tab strip's own 3-dot (snap mode) ------------------------------
    {
        upic::layout::TabStripWidths widths;
        widths.osc = 64; widths.sample = 76; widths.live = 56; widths.pm = 64;
        widths.bank = 58;
        widths.hints = 64; widths.env = 56; widths.wave = 64;
        widths.workspace = 88; widths.arcList = 64;
        widths.close = 64; widths.closeIcon = 32;

        const auto allFit = upic::layout::layoutTabStrip ({ 0, 0, 800, 26 }, 1.0f,
                                                            widths, true);
        check (allFit.oscVisible && allFit.sampleVisible && allFit.liveVisible
               && allFit.pmVisible && allFit.bankVisible && allFit.arcListVisible
               && allFit.workspaceVisible && allFit.waveVisible
               && allFit.envVisible && allFit.hintsVisible
               && ! allFit.overflowVisible,
               "snap: the tab strip has no 3-dot when every cell fits");

        // U9h: the bank's cell is the one right of PM's, so the strip reads
        // Osc, Sample, Live, PM, Bank - the order of the modes with the gap
        // at 4 left as the gap it is.
        {
            const auto rightOf = [] (const upic::layout::Rect& r) { return r.x + r.w; };
            check (allFit.bank.x >= rightOf (allFit.pm)
                   && allFit.pm.x >= rightOf (allFit.live)
                   && allFit.bank.w == 56,
                   "U9h the tab strip places the bank cell after the PM cell",
                   juce::String (allFit.bank.x) + " / " + juce::String (allFit.pm.x));
        }

        // 560 dp: the material tabs and the focus button stay, the two
        // high-priority view toggles stay at their measured widths, the
        // other three move behind the 3-dot, which reserves its own cell.
        const auto narrow = upic::layout::layoutTabStrip ({ 0, 0, 560, 26 }, 1.0f,
                                                          widths, true);
        check (narrow.overflowVisible && ! narrow.arcListVisible
               && ! narrow.workspaceVisible && ! narrow.waveVisible
               && narrow.envVisible && narrow.hintsVisible && narrow.pmVisible
               && narrow.bankVisible
               && narrow.oscVisible && narrow.sampleVisible && narrow.liveVisible
               && narrow.hints.w == 62 && narrow.env.w == 54
               && narrow.overflow.w == 32,
               "snap: the tab strip's 3-dot hides the low priority toggles, never shrinks them");

        const auto& ov = narrow.overflow;
        const auto rightOf = [] (const upic::layout::Rect& r) { return r.x + r.w; };
        check (ov.x >= rightOf (narrow.bank) && rightOf (ov) <= narrow.env.x
               && narrow.scoreFocusVisible && ! narrow.scoreFocusIconOnly,
               "snap: the tab strip's 3-dot sits between the tabs and the visible toggles");

        const auto tiny = upic::layout::layoutTabStrip ({ 0, 0, 60, 26 }, 1.0f,
                                                        widths, true);
        check (tiny.scoreFocusVisible && tiny.scoreFocusIconOnly
               && ! tiny.overflowVisible && ! tiny.oscVisible,
               "snap: a tab strip too narrow for the 3-dot keeps the icon-only focus");
    }

    // --- U9h: the shell places the fifth tab -------------------------------
    //
    // The engine's rect only says where a cell would go; the shell has to ask
    // for it. A tab the layout forgets to place sits at the origin and reads
    // as a button in the wrong half of the window, so the row checks the
    // button's own bounds against the PM tab's.
    {
        mc.setSize (1280, 800);

        auto* bank = findComponentByName (mc, "Bank");
        auto* pm   = findComponentByName (mc, "PM");
        const auto score = SelfTestAccess::scoreBounds (mc);
        const auto bb = bank != nullptr ? bank->getBounds() : juce::Rectangle<int>();
        const auto pb = pm   != nullptr ? pm->getBounds()   : juce::Rectangle<int>();

        check (bank != nullptr && pm != nullptr && bb.getWidth() > 0
               && bb.getX() >= pb.getRight() && bb.getY() == pb.getY()
               && bb.getBottom() <= score.getY() && bank->isVisible(),
               "U9h the shell places the bank tab after the PM tab",
               (bank == nullptr ? juce::String ("no bank tab") : bb.toString())
                 + " / " + (pm == nullptr ? juce::String ("no PM tab") : pb.toString()));
    }

    // --- the arc list --------------------------------------------------------
    {
        mc.setSize (1280, 800);
        SelfTestAccess::setArcListVisible (mc, true);
        const auto arc = SelfTestAccess::arcListPanelBounds (mc);
        const auto score = SelfTestAccess::scoreBounds (mc);
        check (SelfTestAccess::arcListPanelVisible (mc) && ! arc.isEmpty()
               && windowOf (mc).contains (arc),
               "R1.2 the arc list takes the right side of the canvas",
               arc.toString());
        check (arc.getWidth() <= 300 && arc.getX() >= score.getRight()
               && ! arc.intersects (score),
               "R1.2 the arc list does not overlap the canvas",
               arc.toString() + " / " + score.toString());
        check (score.getWidth() >= 240,
               "R1.2 the arc list leaves the canvas its minimum",
               score.toString());
        SelfTestAccess::setArcListVisible (mc, false);
    }

    // --- the workspace -------------------------------------------------------
    {
        mc.setSize (1280, 800);
        const bool opened = mc.setWorkspaceOpen (true);
        check (opened && SelfTestAccess::workspaceOpen (mc), "R1.2 the workspace opens");

        const auto ws = SelfTestAccess::workspaceBounds (mc);
        const auto splitter = SelfTestAccess::workspaceSplitterBounds (mc);
        check (SelfTestAccess::workspaceSplitterVisible (mc) && ! ws.isEmpty()
               && splitter.getWidth() == 6
               && splitter.getX() == ws.getX()
                    + juce::roundToInt ((double) ws.getWidth()
                                        * SelfTestAccess::workspaceSplit (mc))
                    - 3,
               "R1.2 the workspace splitter stands at the split",
               ws.toString() + " / " + splitter.toString());

        auto* c0 = SelfTestAccess::workspaceCanvas (mc, 0);
        auto* c1 = SelfTestAccess::workspaceCanvas (mc, 1);
        // U8: the piece's band sits above them, so the area is tiled by band +
        // canvases. The tiling itself is unchanged - same width, same split, no
        // gap, no overlap - and the band's rect is pinned rather than assumed.
        // It travels into the same space the app places the canvases in, because
        // the band is the workspace's own child and they are not.
        const auto band = SelfTestAccess::workspaceOverviewBounds (mc).translated (ws.getX(), ws.getY());
        bool canvasesOk = c0 != nullptr && c1 != nullptr
                       && c0->isVisible() && c1->isVisible();
        if (canvasesOk)
        {
            const auto a = c0->getBounds();
            const auto b = c1->getBounds();
            canvasesOk = ! a.isEmpty() && ! b.isEmpty()
                       && a.getX() == ws.getX()
                       && a.getY() == ws.getY() + band.getHeight()
                       && a.getHeight() == ws.getHeight() - band.getHeight()
                       && a.getRight() == b.getX()
                       && b.getRight() == ws.getRight()
                       && b.getHeight() == a.getHeight()
                       && band.getX() == ws.getX() && band.getY() == ws.getY()
                       && band.getWidth() == ws.getWidth()
                       && band.getBottom() == a.getY()
                       && band.getHeight() == TableauStrip::kIdealHeight;
        }
        check (canvasesOk, "R1.2 the workspace canvases tile its area",
               c0 != nullptr && c1 != nullptr
                 ? c0->getBounds().toString() + " / " + c1->getBounds().toString()
                       + " / band " + band.toString()
                 : juce::String ("missing canvas"));

        // U8: the band is the one readout that takes room off the canvas, so it
        // can be declined - through the session rather than the button, because
        // the property is what a reopened app reads and the room is what it
        // either takes or gives back.
        if (c0 != nullptr)
        {
            const auto shown = c0->getBounds();
            auto settings = mc.sessionSettingsToVar();
            const bool shownByDefault = (bool) settings.getProperty ("pieceBand", false);
            settings.getDynamicObject()->setProperty ("pieceBand", false);
            mc.sessionSettingsFromVar (settings);
            mc.resized();
            const auto declined = c0->getBounds();
            const bool savedOff = ! (bool) mc.sessionSettingsToVar().getProperty ("pieceBand", true);
            check (shownByDefault && savedOff
                       && declined.getX() == shown.getX() && declined.getY() == shown.getY() - band.getHeight()
                       && declined.getHeight() == shown.getHeight() + band.getHeight(),
                   "U8 declining the band is a session property and its room goes to the canvas",
                   "shown " + shown.toString() + " -> declined " + declined.toString()
                       + " of band " + juce::String (band.getHeight ()) + " units");

            settings = mc.sessionSettingsToVar();
            settings.getDynamicObject()->setProperty ("pieceBand", true);
            mc.sessionSettingsFromVar (settings);
            mc.resized();
            check (c0->getBounds() == shown,
                   "U8 taking the decline back leaves the canvas where it was",
                   c0->getBounds().toString());

            // U8: the voice is a different ask from the room, and the difference is the whole point.
            // Silencing the band must not take its thirty-four units back with it and must not hide
            // it either - and because it is a session property like the decline, the two survive a
            // reopen independently of each other.
            const auto voicedBand = SelfTestAccess::workspaceOverviewBounds (mc);
            settings = mc.sessionSettingsToVar();
            const bool spokenByDefault = (bool) settings.getProperty ("pieceVoice", false);
            settings.getDynamicObject()->setProperty ("pieceVoice", false);
            mc.sessionSettingsFromVar (settings);
            mc.resized();
            const bool savedQuiet = ! (bool) mc.sessionSettingsToVar().getProperty ("pieceVoice", true);
            check (spokenByDefault && savedQuiet && ! SelfTestAccess::workspaceBandSpoken (mc)
                       && c0->getBounds() == shown
                       && SelfTestAccess::workspaceOverviewBounds (mc) == voicedBand,
                   "U8 silencing the band is a session property and takes no room with it",
                   "canvas " + c0->getBounds().toString() + ", band "
                       + SelfTestAccess::workspaceOverviewBounds (mc).toString() + ", voice "
                       + (SelfTestAccess::workspaceBandSpoken (mc) ? "on" : "off"));

            settings = mc.sessionSettingsToVar();
            settings.getDynamicObject()->setProperty ("pieceVoice", true);
            mc.sessionSettingsFromVar (settings);
            check (SelfTestAccess::workspaceBandSpoken (mc) && c0->getBounds() == shown,
                   "U8 the band's voice returns on its own and the canvas never moved",
                   "voice " + juce::String (SelfTestAccess::workspaceBandSpoken (mc) ? "on" : "off")
                       + ", canvas " + c0->getBounds().toString());
        }

        SelfTestAccess::setWorkspaceSplit (mc, 0.3);
        mc.resized();
        const auto splitter2 = SelfTestAccess::workspaceSplitterBounds (mc);
        check (splitter2.getX() == ws.getX()
               + juce::roundToInt ((double) ws.getWidth() * 0.3) - 3,
               "R1.2 the workspace splitter follows the split",
               splitter2.toString());

        mc.setWorkspaceOpen (false);
        check (! SelfTestAccess::workspaceOpen (mc) && ! SelfTestAccess::workspaceSplitterVisible (mc)
               && SelfTestAccess::scoreBounds (mc).getHeight() > 0,
               "R1.2 closing the workspace restores the canvas");
    }

    // --- the layout is the same twice in a row ------------------------------
    {
        mc.setSize (1280, 800);
        const auto score = SelfTestAccess::scoreBounds (mc);
        const auto viewBar = SelfTestAccess::viewBarBounds (mc);
        const auto wave = SelfTestAccess::waveEditorBounds (mc);
        const auto voice = SelfTestAccess::voiceLabelBounds (mc);
        mc.resized();
        check (score == SelfTestAccess::scoreBounds (mc)
               && viewBar == SelfTestAccess::viewBarBounds (mc)
               && wave == SelfTestAccess::waveEditorBounds (mc)
               && voice == SelfTestAccess::voiceLabelBounds (mc),
               "R1.2 the bottom layout is the same when it is calculated again");
    }
}
