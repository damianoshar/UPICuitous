#include <JuceHeader.h>
#include "../MainComponent.h"
#include "../UiMetrics.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <vector>

//==============================================================================
// R1.3: the overlay cards, before their geometry moves.
//
// The app has three in-app overlays: the audio device selector, the MIDI +
// OSC settings and the "clear page?" warning. Each one is a backdrop with a
// card, and MainComponent lays the card's contents out. This suite writes
// down what those cards do today: the rows are stacked in a fixed order, the
// widgets of a row share that row, and the buttons sit at the card's
// bottom.
//
// The overlays are opened the way the user opens them - the same methods the
// buttons call - so the suite sees the production layout and not a test-only
// arrangement.
//==============================================================================

namespace
{
    struct OverlayViewport { int w, h; const char* label; };
    const OverlayViewport kOverlayViewports[] = {
        { 1280, 800, "default" },
        {  800, 600, "tablet" },
        {  640, 480, "small" },
        {  460, 360, "minimum" }
    };

    juce::Component* findNamed (juce::Component& c, const juce::String& name)
    {
        if (c.getName() == name) return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findNamed (*c.getChildComponent (i), name))
                return r;
        return nullptr;
    }

    juce::Rectangle<int> boundsOf (juce::Component& root, const juce::String& name)
    {
        if (auto* c = findNamed (root, name))
            return c->getBounds();
        return {};
    }

    /** The widget with that name that sits in the row of `rowY`. The four
        MIDI Learn buttons all carry the name "Learn" (the button icons are
        chosen by the name), so the row is what tells them apart. */
    juce::Rectangle<int> boundsOfInRow (juce::Component& root, const juce::String& name, int rowY)
    {
        std::function<juce::Rectangle<int> (juce::Component&)> search =
            [&] (juce::Component& c) -> juce::Rectangle<int>
            {
                if (c.getName() == name && c.getY() == rowY)
                    return c.getBounds();
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                {
                    const auto r = search (*c.getChildComponent (i));
                    if (! r.isEmpty())
                        return r;
                }
                return {};
            };
        return search (root);
    }

    /** Two widgets share a row when their tops and their heights match. */
    bool sameRow (const juce::Rectangle<int>& a, const juce::Rectangle<int>& b)
    {
        return a.getY() == b.getY() && a.getHeight() == b.getHeight();
    }
}

void upic::runOverlayLayoutCharacterizationChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    for (const auto& vp : kOverlayViewports)
    {
        mc.setSize (vp.w, vp.h);
        const auto at = juce::String (vp.label);
        const auto window = juce::Rectangle<int> (0, 0, mc.getWidth(), mc.getHeight());

        // --- the MIDI + OSC settings card ---------------------------------
        SelfTestAccess::showSettingsOverlay (mc);
        auto* settings = SelfTestAccess::overlay (mc, "settings");
        check (settings != nullptr && settings->isVisible(),
               "R1.3 the settings overlay opens at " + at + " size");

        if (settings != nullptr)
        {
            check (settings->getBounds() == window,
                   "R1.3 the settings overlay's backdrop covers the window at " + at + " size",
                   settings->getBounds().toString());

            const auto card = SelfTestAccess::overlayCardRect (mc, "settings");
            const auto okBtn = boundsOf (*settings, "settingsOkBtn");
            const auto apply = boundsOf (*settings, "oscApplyBtn");

            check (sameRow (okBtn, apply) && okBtn.getX() >= apply.getRight(),
                   "R1.3 the settings card's OK and Apply share the bottom row at " + at + " size",
                   okBtn.toString() + " / " + apply.toString());
            check (card.contains (okBtn) && card.contains (apply),
                   "R1.3 the settings card's buttons stay inside the card at " + at + " size",
                   card.toString() + " / " + okBtn.toString() + " / " + apply.toString());

            const auto midiSection = boundsOf (*settings, "midiSectionLab");
            const auto devLab = boundsOf (*settings, "midiDevLab");
            const auto devBox = boundsOf (*settings, "midiDevBox");
            const auto act = boundsOf (*settings, "midiActLab");
            const auto gainLab = boundsOf (*settings, "midiGainLab");
            const auto gainLearn = boundsOfInRow (*settings, "Learn", gainLab.getY());
            const auto gainBind = boundsOf (*settings, "midiBindGainLab");
            const auto intLab = boundsOf (*settings, "midiIntLab");
            const auto intLearn = boundsOfInRow (*settings, "Learn", intLab.getY());
            const auto intBind = boundsOf (*settings, "midiBindIntLab");
            const auto scrubLab = boundsOf (*settings, "midiScrubLab");
            const auto scrubLearn = boundsOfInRow (*settings, "Learn", scrubLab.getY());
            const auto scrubBind = boundsOf (*settings, "midiBindScrubLab");
            const auto transportLab = boundsOf (*settings, "midiTransportLab");
            const auto transportLearn = boundsOfInRow (*settings, "Learn", transportLab.getY());
            const auto transportBind = boundsOf (*settings, "midiBindTransportLab");

            check (midiSection.getBottom() <= devLab.getY()
                   && sameRow (devLab, devBox) && devLab.getRight() <= devBox.getX(),
                   "R1.3 the MIDI section's title sits above its device row at " + at + " size",
                   midiSection.toString() + " / " + devLab.toString() + " / " + devBox.toString());

            check (devBox.getBottom() <= act.getY()
                   && act.getBottom() <= gainLab.getY()
                   && gainLab.getBottom() <= intLab.getY()
                   && intLab.getBottom() <= scrubLab.getY()
                   && scrubLab.getBottom() <= transportLab.getY(),
                   "R1.3 the MIDI rows are stacked in order at " + at + " size",
                   devBox.toString() + " / " + act.toString() + " / " + gainLab.toString()
                     + " / " + intLab.toString() + " / " + scrubLab.toString()
                     + " / " + transportLab.toString());

            check (sameRow (gainLab, gainLearn) && sameRow (gainLearn, gainBind)
                   && gainLab.getRight() <= gainLearn.getX()
                   && gainLearn.getRight() <= gainBind.getX(),
                   "R1.3 the MIDI gain row holds its label, Learn and binding at " + at + " size",
                   gainLab.toString() + " / " + gainLearn.toString() + " / " + gainBind.toString());

            check (sameRow (intLab, intLearn) && sameRow (intLearn, intBind)
                   && intLab.getRight() <= intLearn.getX()
                   && intLearn.getRight() <= intBind.getX(),
                   "R1.3 the MIDI interval row holds its label, Learn and binding at " + at + " size",
                   intLab.toString() + " / " + intLearn.toString() + " / " + intBind.toString());

            check (sameRow (scrubLab, scrubLearn) && sameRow (scrubLearn, scrubBind)
                   && scrubLab.getRight() <= scrubLearn.getX()
                   && scrubLearn.getRight() <= scrubBind.getX(),
                   "R1.3 the MIDI scrub row holds its label, Learn and binding at " + at + " size",
                   scrubLab.toString() + " / " + scrubLearn.toString() + " / " + scrubBind.toString());

            check (sameRow (transportLab, transportLearn) && sameRow (transportLearn, transportBind)
                   && transportLab.getRight() <= transportLearn.getX()
                   && transportLearn.getRight() <= transportBind.getX(),
                   "R1.3 the MIDI transport row holds its label, Learn and binding at " + at + " size",
                   transportLab.toString() + " / " + transportLearn.toString()
                     + " / " + transportBind.toString());

            const auto oscSection = boundsOf (*settings, "oscSectionLab");
            const auto oscStatus = boundsOf (*settings, "oscStatusLab");
            const auto oscOn = boundsOf (*settings, "oscOnBtn");
            const auto portLab = boundsOf (*settings, "oscPortLab");
            const auto portSlider = boundsOf (*settings, "oscPortSlider");
            const auto mcBtn = boundsOf (*settings, "oscMcBtn");
            const auto groupLab = boundsOf (*settings, "oscGroupLab");
            const auto groupEdit = boundsOf (*settings, "oscGroupEdit");
            const auto mcPortLab = boundsOf (*settings, "oscMcPortLab");
            const auto mcPortSlider = boundsOf (*settings, "oscMcPortSlider");

            check (transportBind.getBottom() <= oscSection.getY()
                   && oscSection.getBottom() <= oscStatus.getY(),
                   "R1.3 the OSC section starts below the MIDI block at " + at + " size",
                   transportBind.toString() + " / " + oscSection.toString()
                     + " / " + oscStatus.toString());

            check (oscStatus.getBottom() <= oscOn.getY()
                   && oscOn.getBottom() <= portLab.getY()
                   && sameRow (portLab, portSlider) && portLab.getRight() <= portSlider.getX()
                   && portSlider.getBottom() <= mcBtn.getY(),
                   "R1.3 the OSC rows are stacked in order at " + at + " size",
                   oscStatus.toString() + " / " + oscOn.toString() + " / " + portLab.toString()
                     + " / " + portSlider.toString() + " / " + mcBtn.toString());

            check (sameRow (mcBtn, groupLab) && sameRow (groupLab, groupEdit)
                   && sameRow (groupEdit, mcPortLab) && sameRow (mcPortLab, mcPortSlider)
                   && mcBtn.getRight() <= groupLab.getX()
                   && groupLab.getRight() <= groupEdit.getX()
                   && groupEdit.getRight() <= mcPortLab.getX()
                   && mcPortLab.getRight() <= mcPortSlider.getX(),
                   "R1.3 the OSC multicast row holds its controls in one row at " + at + " size",
                   mcBtn.toString() + " / " + groupLab.toString() + " / " + groupEdit.toString()
                     + " / " + mcPortLab.toString() + " / " + mcPortSlider.toString());

            // the card is laid out again on every resize - the same result
            const auto okBefore = boundsOf (*settings, "settingsOkBtn");
            const auto devBefore = boundsOf (*settings, "midiDevBox");
            mc.resized();
            check (boundsOf (*settings, "settingsOkBtn") == okBefore
                   && boundsOf (*settings, "midiDevBox") == devBefore,
                   "R1.3 the settings card is the same when it is calculated again at " + at + " size",
                   okBefore.toString() + " / " + devBefore.toString());
        }
        SelfTestAccess::closeOverlays (mc);

        // --- the "clear page?" card ---------------------------------------
        SelfTestAccess::showClearOverlay (mc);
        auto* clear = SelfTestAccess::overlay (mc, "clear");
        check (clear != nullptr && clear->isVisible(),
               "R1.3 the clear overlay opens at " + at + " size");

        if (clear != nullptr)
        {
            const auto card = SelfTestAccess::overlayCardRect (mc, "clear");
            const auto cancel = boundsOf (*clear, "clearCancelBtn");
            const auto confirm = boundsOf (*clear, "clearConfirmBtn");

            check (sameRow (cancel, confirm) && confirm.getRight() <= cancel.getX(),
                   "R1.3 the clear card's buttons share the bottom row at " + at + " size",
                   cancel.toString() + " / " + confirm.toString());
            check (card.contains (cancel) && card.contains (confirm),
                   "R1.3 the clear card's buttons stay inside the card at " + at + " size",
                   card.toString() + " / " + cancel.toString() + " / " + confirm.toString());
        }
        SelfTestAccess::closeOverlays (mc);

        // --- the audio device card ----------------------------------------
        SelfTestAccess::showAudioOverlay (mc);
        auto* audio = SelfTestAccess::overlay (mc, "audio");
        check (audio != nullptr && audio->isVisible(),
               "R1.3 the audio overlay opens at " + at + " size");

        if (audio != nullptr)
        {
            const auto card = SelfTestAccess::overlayCardRect (mc, "audio");
            const auto okBtn = boundsOf (*audio, "OK");

            check (card.contains (okBtn) && okBtn.getRight() <= card.getRight(),
                   "R1.3 the audio card's OK button sits at the card's bottom right at " + at + " size",
                   card.toString() + " / " + okBtn.toString());
        }
        SelfTestAccess::closeOverlays (mc);
    }

    //======================================================================
    // P4: the panels' rows. The mixer, the arc-group panel, the amplitude
    // bank, the sequence panel, the frequency table, the performance view
    // and the extraction panel now read the same roles: a 34 dp action row
    // (26 dp of control after its 4 dp inset), a 26 dp control row, a 220 dp
    // side list, a 60 dp text or 32 dp icon mute/solo pair and the 56/70/90
    // label columns. Below a row's measured width the row wraps instead of
    // clipping, so no action button leaves the card or shrinks past 32 dp.
    //======================================================================
    {
        namespace m = upic::ui_metrics;
        const auto at = juce::String ("at 1280x800");

        auto bounds = [] (juce::Component& root, std::initializer_list<const char*> names)
        {
            std::vector<juce::Rectangle<int>> out;
            for (auto* n : names) out.push_back (boundsOf (root, n));
            return out;
        };
        auto allSameTop = [] (const std::vector<juce::Rectangle<int>>& rs)
        {
            for (auto& r : rs)
                if (r.isEmpty() || r.getY() != rs.front().getY()
                    || r.getHeight() != rs.front().getHeight())
                    return false;
            return ! rs.empty();
        };
        auto heightIs = [] (const std::vector<juce::Rectangle<int>>& rs, int h)
        {
            for (auto& r : rs) if (r.isEmpty() || r.getHeight() != h) return false;
            return ! rs.empty();
        };
        auto distinctRows = [] (const std::vector<juce::Rectangle<int>>& rs)
        {
            std::vector<int> ys;
            for (auto& r : rs)
                if (! r.isEmpty()
                    && std::find (ys.begin(), ys.end(), r.getY()) == ys.end())
                    ys.push_back (r.getY());
            return (int) ys.size();
        };
        auto insideCard = [] (const juce::Rectangle<int>& card,
                              const std::vector<juce::Rectangle<int>>& rs)
        {
            for (auto& r : rs)
                if (r.isEmpty() || ! card.contains (r)) return false;
            return ! rs.empty();
        };
        auto atLeast = [] (const std::vector<juce::Rectangle<int>>& rs, int w)
        {
            for (auto& r : rs) if (r.isEmpty() || r.getWidth() < w) return false;
            return ! rs.empty();
        };
        auto text = [] (const std::vector<juce::Rectangle<int>>& rs)
        {
            juce::String s;
            for (auto& r : rs) s << " " << r.toString();
            return s;
        };

        // --- the mixer ----------------------------------------------------
        {
            ChannelPanel p;
            p.setBounds (0, 0, 1280, 800);
            check (p.listColumn().getWidth() == m::listWidth,
                   "P4 the mixer's channel list is the shared list width " + at,
                   juce::String (p.listColumn().getWidth()));
            const auto bottom = bounds (p, { "chRenameBtn", "chCloseBtn" });
            check (allSameTop (bottom) && heightIs (bottom, m::compactActionRow),
                   "P4 the mixer's bottom row is one action row " + at, text (bottom));
            const auto ms = bounds (p, { "chMuteBtn", "chSoloBtn" });
            check (heightIs (ms, m::controlRow) && atLeast (ms, m::muteSoloWide),
                   "P4 the mixer's mute/solo are the wide text role " + at, text (ms));
            const auto presets = bounds (p, { "chFlatBtn", "chRiseBtn", "chFallBtn" });
            check (allSameTop (presets),
                   "P4 the mixer's presets share one row when there is room " + at,
                   text (presets));

            p.setBounds (0, 0, 460, 360);
            const auto actions = bounds (p, { "chNewBtn", "chDelBtn", "chRenameBtn",
                                             "chCloseBtn", "chMuteBtn", "chSoloBtn",
                                             "chFlatBtn", "chRiseBtn", "chFallBtn" });
            check (insideCard (p.cardRect(), actions)
                   && atLeast (actions, m::actionButtonMin),
                   "P4 the mixer's action buttons stay inside the card at 460x360",
                   p.cardRect().toString() + text (actions));
            check (distinctRows (bounds (p, { "chFlatBtn", "chRiseBtn", "chFallBtn" })) == 2,
                   "P4 the mixer's presets wrap below their measured row width",
                   text (bounds (p, { "chFlatBtn", "chRiseBtn", "chFallBtn" })));
        }

        // --- the arc-group panel -----------------------------------------
        {
            GroupPanel p;
            p.setBounds (0, 0, 1280, 800);
            check (p.listColumn().getWidth() == m::listWidth,
                   "P4 the arc-group panel's list is the shared list width " + at,
                   juce::String (p.listColumn().getWidth()));
            const auto bottom = bounds (p, { "grpAddBtn", "grpRemoveBtn",
                                             "grpSelectBtn", "grpCloseBtn" });
            check (allSameTop (bottom) && heightIs (bottom, m::compactActionRow),
                   "P4 the arc-group panel's bottom row is one action row " + at,
                   text (bottom));
            const auto ms = bounds (p, { "grpMuteBtn", "grpSoloBtn" });
            check (heightIs (ms, m::controlRow) && atLeast (ms, m::muteSoloWide),
                   "P4 the arc-group panel's mute/solo are the wide text role " + at,
                   text (ms));

            p.setBounds (0, 0, 460, 360);
            check (insideCard (p.cardRect(), bounds (p, { "grpNewBtn", "grpDelBtn",
                                                          "grpAddBtn", "grpRemoveBtn",
                                                          "grpSelectBtn", "grpCloseBtn" }))
                   && atLeast (bounds (p, { "grpAddBtn", "grpRemoveBtn",
                                            "grpSelectBtn", "grpCloseBtn" }), m::actionButtonMin),
                   "P4 the arc-group panel's action buttons stay inside the card at 460x360",
                   p.cardRect().toString());
        }

        // --- the amplitude bank ------------------------------------------
        {
            AmpTableEditor p;
            p.setBounds (0, 0, 1280, 800);
            check (p.listColumn().getWidth() == m::listWidth,
                   "P4 the amplitude bank's list is the shared list width " + at,
                   juce::String (p.listColumn().getWidth()));
            const auto bottom = bounds (p, { "atRenameBtn", "atCloseBtn" });
            check (allSameTop (bottom) && heightIs (bottom, m::compactActionRow),
                   "P4 the amplitude bank's bottom row is one action row " + at,
                   text (bottom));
            const auto presets = bounds (p, { "atPreset0", "atPreset1", "atPreset2",
                                              "atPreset3", "atPreset4" });
            check (allSameTop (presets),
                   "P4 the amplitude bank's presets share one row when there is room " + at,
                   text (presets));

            p.setBounds (0, 0, 460, 360);
            check (insideCard (p.cardRect(), bounds (p, { "atNewBtn", "atDupBtn", "atDelBtn",
                                                          "atRenameBtn", "atCloseBtn",
                                                          "atPreset0", "atPreset1", "atPreset2",
                                                          "atPreset3", "atPreset4" }))
                   && atLeast (bounds (p, { "atPreset0", "atPreset1", "atPreset2",
                                            "atPreset3", "atPreset4" }), m::actionButtonMin),
                   "P4 the amplitude bank's action buttons stay inside the card at 460x360",
                   p.cardRect().toString());
            check (distinctRows (bounds (p, { "atPreset0", "atPreset1", "atPreset2",
                                              "atPreset3", "atPreset4" })) == 2,
                   "P4 the amplitude bank's presets wrap below their measured row width",
                   text (bounds (p, { "atPreset0", "atPreset1", "atPreset2",
                                      "atPreset3", "atPreset4" })));
        }

        // --- the sequence panel ------------------------------------------
        {
            SequencePanel p;
            p.setBounds (0, 0, 1280, 800);
            const auto bar = bounds (p, { "sqRecBtn", "sqPlayBtn", "sqLoopBtn", "sqTrimBtn",
                                          "sqReplaceBtn", "sqClearBtn", "sqCloseBtn" });
            check (allSameTop (bar) && heightIs (bar, m::compactActionRow),
                   "P4 the sequence panel's action bar is one action row " + at,
                   text (bar));

            p.setBounds (0, 0, 460, 360);
            const auto narrow = bounds (p, { "sqRecBtn", "sqPlayBtn", "sqLoopBtn", "sqTrimBtn",
                                            "sqReplaceBtn", "sqClearBtn", "sqCloseBtn" });
            check (insideCard (p.cardRect(), narrow)
                   && atLeast (narrow, m::actionButtonMin)
                   && distinctRows (narrow) == 2,
                   "P4 the sequence panel's action bar wraps and stays inside the card at 460x360",
                   text (narrow));
        }

        // --- the frequency table -----------------------------------------
        {
            FreqTableEditor p;
            p.setBounds (0, 0, 1280, 800);
            const auto bar = bounds (p, { "ftLineBtn", "ftDrawBtn", "ftInvertBtn", "ftStepBtn",
                                          "ftCutBox", "ftResetBtn", "ftCloseBtn" });
            check (allSameTop (bar) && heightIs (bar, m::compactActionRow),
                   "P4 the frequency table's action bar is one action row " + at,
                   text (bar));

            p.setBounds (0, 0, 460, 360);
            const auto narrow = bounds (p, { "ftLineBtn", "ftDrawBtn", "ftInvertBtn", "ftStepBtn",
                                            "ftCutBox", "ftResetBtn", "ftCloseBtn" });
            check (insideCard (p.cardRect(), narrow)
                   && atLeast (narrow, m::actionButtonMin)
                   && distinctRows (narrow) == 2,
                   "P4 the frequency table's action bar wraps and stays inside the card at 460x360",
                   text (narrow));
        }

        // --- the performance view ----------------------------------------
        {
            PerformanceView p;
            p.setGroups ({ { "Group 1" } });
            p.setBounds (0, 0, 1280, 800);
            const auto mute = bounds (p, { "perfGroupMuteBtn0" });
            const auto solo = bounds (p, { "perfGroupSoloBtn0" });
            check (mute.front().getWidth() == m::muteSoloCompact
                   && solo.front().getWidth() == m::muteSoloCompact,
                   "P4 the performance view's mute/solo are the compact icon role " + at,
                   mute.front().toString() + " / " + solo.front().toString());
            auto* muteBtn = dynamic_cast<juce::ToggleButton*> (findNamed (p, "perfGroupMuteBtn0"));
            auto* soloBtn = dynamic_cast<juce::ToggleButton*> (findNamed (p, "perfGroupSoloBtn0"));
            check (muteBtn != nullptr && soloBtn != nullptr
                   && muteBtn->getButtonText() == "M" && soloBtn->getButtonText() == "S",
                   "P4 the performance view's compact mute/solo wear M and S",
                   muteBtn != nullptr ? muteBtn->getButtonText() : juce::String ("no button"));
        }

        // --- the extraction panel ----------------------------------------
        {
            SampleExtractPanel p;
            p.setBounds (0, 0, 1280, 800);
            const auto bar = bounds (p, { "extractDetectBtn", "extractAlignBtn",
                                          "extractPreviewBtn", "extractToWaveBtn",
                                          "extractToEnvBtn", "extractCloseBtn" });
            check (allSameTop (bar) && heightIs (bar, m::compactActionRow - 2),
                   "P4 the extraction panel keeps its documented compact action row " + at,
                   text (bar));

            p.setBounds (0, 0, 300, 260);
            const auto inner = juce::Rectangle<int> (0, 0, 300, 260).reduced (8);
            const auto narrow = bounds (p, { "extractDetectBtn", "extractAlignBtn",
                                             "extractPreviewBtn", "extractToWaveBtn",
                                             "extractToEnvBtn", "extractCloseBtn" });
            check (insideCard (inner, narrow) && atLeast (narrow, m::actionButtonMin)
                   && distinctRows (narrow) == 2,
                   "P4 the extraction panel's compact bar wraps below its measured width",
                   text (narrow));
        }
    }
}
