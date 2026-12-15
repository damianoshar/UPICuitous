#include <JuceHeader.h>
#include "../MainComponent.h"
#include "../BottomLayoutEngine.h"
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
        {  700,  900, "portrait" },
        {  460, 1400, "tall portrait" }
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
    check (mc.loadFromVar (juce::JSON::parse (piece)),
           "R1.2 the bottom layout's piece loads",
           juce::String (SelfTestAccess::pageCount (mc)) + " page(s)");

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

        // the voice controls: a row in landscape, a column in portrait
        juce::Rectangle<int> vb[5];
        bool allVoice = ! voice.isEmpty() && window.contains (voice);
        for (int i = 0; i < 5; ++i)
        {
            vb[i] = SelfTestAccess::voiceButtonBounds (mc, i);
            allVoice = allVoice && ! vb[i].isEmpty() && window.contains (vb[i]);
        }

        if (vp.w > vp.h)
        {
            check (allVoice
                   && voice.getRight() <= vb[0].getX()
                   && vb[0].getY() == vb[1].getY() && vb[1].getY() == vb[2].getY()
                   && vb[2].getY() == vb[3].getY() && vb[3].getY() == vb[4].getY()
                   && vb[0].getX() < vb[1].getX() && vb[1].getX() < vb[2].getX()
                   && vb[2].getX() < vb[3].getX() && vb[3].getX() < vb[4].getX(),
                   "R1.2 the voice controls form one strip at " + at + " size",
                   voice.toString() + " / " + vb[0].toString() + " / "
                     + vb[4].toString());
        }
        else
        {
            check (allVoice
                   && wave.getRight() <= voice.getX()
                   && vb[0].getY() == vb[1].getY() && vb[1].getY() == vb[2].getY()
                   && vb[0].getX() < vb[1].getX() && vb[1].getX() < vb[2].getX()
                   && vb[0].getY() >= voice.getBottom()
                   && vb[3].getY() == vb[4].getY()
                   && vb[3].getX() < vb[4].getX()
                   && vb[3].getY() >= vb[0].getBottom(),
                   "R1.2 the voice controls form a column at " + at + " size",
                   voice.toString() + " / " + vb[0].toString() + " / "
                     + vb[3].toString());
        }

        // the editors share or stack by the room the voice column leaves
        if (bothEditors && vp.w == 700 && vp.h == 900)
        {
            check (wave.getY() == env.getY() && wave.getRight() <= env.getX()
                   && wave.getHeight() == env.getHeight(),
                   "R1.2 the editors sit side by side in a wide portrait window",
                   wave.toString() + " / " + env.toString());
        }
        else if (bothEditors && vp.w == 460 && vp.h == 1400)
        {
            check (wave.getBottom() <= env.getY()
                   && wave.getX() == env.getX()
                   && wave.getWidth() == env.getWidth(),
                   "R1.2 the editors stack in a narrow portrait window",
                   "scale " + juce::String (SelfTestAccess::layoutScale (mc), 3) + "  "
                     + wave.toString() + " / " + env.toString());
        }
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
        // view toggles, then the phase modulation tab. The material tabs
        // and the focus button stay.
        const auto tightTabs = upic::layout::layoutTabStrip ({ 0, 0, 300, 26 }, 1.0f,
                                                              widths);
        check (! tightTabs.arcListVisible && ! tightTabs.workspaceVisible
               && ! tightTabs.waveVisible && ! tightTabs.envVisible
               && ! tightTabs.hintsVisible && ! tightTabs.pmVisible
               && tightTabs.oscVisible && tightTabs.sampleVisible
               && tightTabs.liveVisible && tightTabs.scoreFocusVisible
               && ! tightTabs.scoreFocusIconOnly,
               "P3 the tab strip hides the low priority cells first",
               juce::String (tightTabs.scoreFocus.w) + " dp exit");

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
        bool canvasesOk = c0 != nullptr && c1 != nullptr
                       && c0->isVisible() && c1->isVisible();
        if (canvasesOk)
        {
            const auto a = c0->getBounds();
            const auto b = c1->getBounds();
            canvasesOk = ! a.isEmpty() && ! b.isEmpty()
                       && a.getX() == ws.getX() && a.getY() == ws.getY()
                       && a.getHeight() == ws.getHeight()
                       && a.getRight() == b.getX()
                       && b.getRight() == ws.getRight()
                       && b.getHeight() == ws.getHeight();
        }
        check (canvasesOk, "R1.2 the workspace canvases tile its area",
               c0 != nullptr && c1 != nullptr
                 ? c0->getBounds().toString() + " / " + c1->getBounds().toString()
                 : juce::String ("missing canvas"));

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
